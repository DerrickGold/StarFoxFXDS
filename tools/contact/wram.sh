#!/bin/sh
# Corneria host replay with a WRAM checksum after every tick line. Run
# from the game root after make debug or make regen and sh tools/host/check.sh.
# Usage: sh tools/contact/wram.sh OUT.log
# Compare two builds with cmp: CONTACT=1 must match CONTACT=0 byte for byte.
set -eu
cd "$(dirname "$0")/../.."
out=${1:?output log}
test -s build/host/build/gsu/program.o && test -s build/host/port/game.o || {
    echo 'Run make regen and sh tools/host/check.sh first.' >&2
    exit 1
}
d=$(mktemp -d build/host/wram.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -j"${JOBS:-4}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" wram <<'MAKE'
.PHONY: wram
wram:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
ticks=4470
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then ticks=6010; fi
SF_WRAM_CRC=1 SF_CONTACT_STATS="${SF_CONTACT_STATS:-}" SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 \
    "$d/probe" >"$out" 2>&1 || { tail -5 "$out" >&2; exit 1; }
echo "$(grep -c '^wram tick=' "$out") WRAM checksums in $out"
