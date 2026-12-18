#!/bin/sh
# Differential check of port/contact.h (tools/contact/check.h) on the
# Corneria route. Run from the game root after a CONTACT=1 make debug or
# make regen and sh tools/host/check.sh. Every admitted call runs natively
# on the live state, is undone, and must then equal the generated code at
# its next to last head. The guest only runs generated code, so the log
# must equal BASE, the Corneria log of the same flags with CONTACT=0.
# Usage: sh tools/contact/check.sh BASE.log
set -eu
cd "$(dirname "$0")/../.."
base=${1:?base log of a CONTACT=0 build}
grep -q '^#define SF_CONTACT 1$' build/gen/sf_draw.h || {
    echo 'Regenerate with CONTACT=1 first.' >&2
    exit 1
}
test -s build/host/build/gsu/program.o || { echo 'Run sh tools/host/check.sh first.' >&2; exit 1; }
d=$(mktemp -d build/host/contact.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -j"${JOBS:-4}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" check <<'MAKE'
.PHONY: check
check:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CC) $(FLAGS) -DSF_CONTACT_CHECK=1 -c port/game.c -o $(D)/game.o
	$(CXX) $(RUNTIME) $(D)/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/check
MAKE
mkdir -p build/contact
ticks=$(grep -c '^tick=' "$base")
SF_CONTACT_STATS=build/contact/check.txt SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 \
    "$d/check" >"$d/log" 2>&1 || {
    cp "$d/log" build/contact/check-failed.log
    grep -E '^contact check|^WRAM|^native|^generated|^  ' "$d/log" | tail -n 60 >&2
    echo "Full log in build/contact/check-failed.log" >&2
    exit 1
}
cat build/contact/check.txt
cmp "$base" "$d/log"
echo "Contact check passed; host log identical to $base over $ticks ticks"
