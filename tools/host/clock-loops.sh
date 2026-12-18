#!/bin/sh
# Compare the authorized clock path with the exact same generated callers
# forced to decline. Only this temporary host probe records reservations.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
if ! test -s "$ref" || ! grep -q '^#define SNESRECOMP_BLOCK_CLOCK_LOOPS 1$' build/gen/sf_timing.h; then
    echo 'Run make debug CLOCKS=1 CLOCK_LOOPS=1 and the host intro and Corneria checks first.' >&2
    exit 1
fi
win=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")
d=$(mktemp -d build/host/clock-loops.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
cat >"$d/profile.c" <<'SOURCE'
#define sr_clock_try_loop observed_loop
#include "game.c"
#undef sr_clock_try_loop
unsigned sr_clock_try_loop(CpuState *cpu, const uint32 *heads, unsigned n, unsigned trips) {
    static FILE *out;
    if (!out) {
        const char *path = getenv("LOOP_LOG");
        if (!path) return 0;
        if (!(out = fopen(path, "wx"))) abort();
    }
    unsigned count = observed_loop(cpu, heads, n, trips);
    /* run_frame increments its count on return from the game coroutine. */
    fprintf(out, "%u,%06x,%u,%u,%u\n", (unsigned)g_sf.ticks+1, (unsigned)heads[0], n, trips, count);
    return count;
}
SOURCE
make -s -f tools/host/core.mk -f - D="$d" profile <<'MAKE'
.PHONY: profile
profile:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CC) $(FLAGS) -c $(D)/profile.c -o $(D)/profile.o
	$(CXX) $(RUNTIME) $(D)/profile.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
export SF_TICKS="$ticks" SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0
unset LOOP_LOG
"$d/probe" >"$d/declined" 2>&1
cmp "$ref" "$d/declined"
LOOP_LOG="$d/loops" "$d/probe" >"$d/measured" 2>&1
cmp "$ref" "$d/measured"
echo "All $ticks host reports match with reservations enabled and forced off."
awk -F, -v after="${win% *}" -v through="${win#* }" '
    $1 > after && $1 <= through {
        n++
        if (!$5) next
        if ($5 < 2 || $5 > $4) exit 2
        ok++; partial+=($5<$4); laps+=$5; heads+=$5*$3
        cnt[$2]+=$5*$3
    }
    END {
        printf "Ticks (%d,%d] %d attempts, %d accepted, %d partial, %d iterations, %d heads\n", after, through, n, ok, partial, laps, heads
        for (pc in cnt) print pc,cnt[pc]
    }' "$d/loops"
