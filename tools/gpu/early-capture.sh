#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
d=${1:?supply private scratch directory}
ref=build/host/corneria.log
if [ ! -s "$ref" ] || ! grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    echo 'Run the clocked build and host Corneria check first.' >&2
    exit 1
fi
"${CC:-cc}" -std=c11 -Werror -Wall -Wextra -pedantic tools/gpu/early-geometry-test.c -o "$d/unit"
"$d/unit"
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
cp "$ref" "$d/reference"
build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" --hook 01:8a4b --hook 01:8b57 --hook 01:8de4 --hook 01:8d7e \
    --hook 01:a681 --hook 01:a75c --out "$d/marked.c"
make -s -f tools/host/core.mk -f - D="$d" early-capture <<'MAKE'
.PHONY: early-capture
early-capture:
	$(CC) $(FLAGS) -c tools/gpu/early-capture.c -o $(D)/capture.o
	$(CC) $(FLAGS) -c $(D)/marked.c -o $(D)/marked.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/capture.o $(D)/marked.o $(GUEST) -lz -o $(D)/capture
MAKE
SF_TICKS=$(grep -c '^tick=' "$d/reference") SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0 \
 SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_SCENE_HEADER="$d/scene.h" SF_EARLY_CAPTURE="$d/events" \
 "$d/capture" >"$d/ticks" 2>&1 || { tail -10 "$d/ticks" >&2; exit 1; }
grep -v -e '^Peak ' -e ' pictures, .* faces (' "$d/ticks" >"$d/control"
cmp "$d/reference" "$d/control"
tail -2 "$d/ticks"

awk -f tools/gpu/early-stages.awk "$d/events"
awk -f tools/gpu/early-scene.awk "$d/events" >"$d/early-scene.h"
