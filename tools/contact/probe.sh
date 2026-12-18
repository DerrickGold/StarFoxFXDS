#!/bin/sh
# Host-only measurement of the object contact job (tools/contact/probe.h).
# Run from the game root after make debug or make regen, sh tools/host/check.sh
# and sh tools/host/corneria.sh. The guest runs unchanged: the host log must
# equal build/host/corneria.log. Writes build/contact/jobs.csv.
set -eu
cd "$(dirname "$0")/../.."
test -s build/host/corneria.log && test -s build/host/port/game.o || {
    echo 'Run make regen, sh tools/host/check.sh and sh tools/host/corneria.sh first.' >&2
    exit 1
}
d=$(mktemp -d build/host/contact.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -j"${JOBS:-4}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" probe <<'MAKE'
.PHONY: probe
probe:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CC) $(FLAGS) -DSF_CONTACT_PROBE=1 -c port/game.c -o $(D)/game.o
	$(CXX) $(RUNTIME) $(D)/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
mkdir -p build/contact
ticks=$(grep -c '^tick=' build/host/corneria.log)
SF_CONTACT_JOBS=build/contact/jobs.csv SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 \
    "$d/probe" >"$d/log" 2>&1 || { tail -5 "$d/log" >&2; exit 1; }
# The summary is printed at exit, after everything the base log holds.
pattern='^contact |^pair loop |^WRAM bytes '
grep -E "$pattern" "$d/log" | tee build/contact/summary.txt
grep -Ev "$pattern" "$d/log" >"$d/guest.log"
cmp build/host/corneria.log "$d/guest.log"
echo "Host log identical over $ticks ticks"
