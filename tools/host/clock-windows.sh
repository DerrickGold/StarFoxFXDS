#!/bin/sh
# Use the existing timed host objects. Only the temporary adapter wraps the
# windows. The Corneria replay, CPU, GSU, runtime and generated files stay put.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
if ! test -s "$ref" || ! grep -q '^#define SNESRECOMP_BLOCK_CLOCK_WINDOWS 1$' build/gen/sf_timing.h; then
    echo 'Run make debug CLOCKS=1 CLOCK_LOOPS=1 CLOCK_WINDOWS=1, refresh host objects and run sh tools/host/corneria.sh first.' >&2
    exit 1
fi
win=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")
d=$(mktemp -d build/host/clock-windows.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
make -s -f tools/host/core.mk -f - D="$d" AFTER="${win% *}" THROUGH="${win#* }" profile <<'MAKE'
.PHONY: profile
profile:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CC) $(FLAGS) -DSF_AFTER=$(AFTER) -DSF_THROUGH=$(THROUGH) -c tools/host/clock-windows.c -o $(D)/profile.o
	$(CXX) $(RUNTIME) $(D)/profile.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
export SF_TICKS="$ticks" SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0
check_run() {
    "$d/probe" >"$d/$1" 2>&1 || { tail -n 12 "$d/$1" >&2; exit 1; }
    cmp "$ref" "$d/$1"
    echo "All $ticks $1 reports match Corneria."
}
export SF_WINDOW_LOG="$d/counts"
check_run measured
if ! test -s "$d/counts"; then
    echo "No window callers in flight. Check the generated helpers and host build." >&2
    exit 1
fi
if [ "${SF_WINDOW_COMPARE:-1}" = 1 ]; then
    unset SF_WINDOW_LOG
    check_run declined
fi
awk -v after="${win% *}" -v through="${win#* }" '
    { attempts+=$2; opens+=$3; edges+=$4; sites+=$5; deadlines+=$6; exits+=$7; clocks+=$8 }
    END {
        printf "Ticks (%d,%d] %d attempts, %d accepted, %d edges, %d heads, %d site refusals, %d deadline refusals, %.0f internal clocks\n", after, through, attempts, opens, edges, opens+edges, sites, deadlines, clocks
        if (opens != exits || !edges) exit 2
    }' "$d/counts"
echo "pc attempts opens outgoing_edges blocked_site deadline closes internal_clocks"
LC_ALL=C sort -k4,4nr -k2,2nr -k1,1 "$d/counts"
