#!/bin/sh
# Compare the selected build with scalar PLOTs and with a checked polygon
# implementation. No game code, object or cartridge is replaced.
set -eu
cd "$(dirname "$0")/../.."
test -x build/tools/v2regen && test -s build/gsu/program.c || {
    echo 'Run make regen or make debug first.' >&2
    exit 1
}
mkdir -p build/host
d=$(mktemp -d build/host/span.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
export SF_INTERVAL=1 SF_TICKS=1444 SF_CAPTURE=0 SF_START=0
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then SF_TICKS=2400; fi
make -s -j"${JOBS:-6}" -f tools/host/core.mk
build/host/probe >"$d/selected"

check_hook() {
    build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" --hook "$1" --out "$d/marked.c"
    make -s -f tools/host/core.mk -f - D="$d" CHECK="$2" check-hook <<'MAKE'
.PHONY: check-hook
check-hook:
	$(CC) $(FLAGS) -D$(CHECK)=1 -c tools/host/main.c -o $(D)/check.o
	$(CC) $(FLAGS) -c $(D)/marked.c -o $(D)/gsu.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/check.o $(D)/gsu.o $(GUEST) -lz -o $(D)/probe
MAKE
    "$d/probe" >"$d/hooked"
    cmp "$d/selected" "$d/hooked"
    echo "All $SF_TICKS reports match the selected build with $2"
}
check_hook 01:a75c SF_SPAN_CHECK
check_hook 01:a681 SF_POLYGON_CHECK
