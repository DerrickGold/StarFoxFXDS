#!/bin/sh
# Caller supplies the scratch directory. Never replace the game image.
set -eu
cd "$(dirname "$0")/../.."
d=${1:?need scratch directory}
ref=build/host/corneria.log
if [ ! -s "$ref" ] || ! grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    echo 'Run the clocked build and host Corneria check first.' >&2
    exit 1
fi
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" --hook 01:a681 --hook 01:a75c --out "$d/marked.c"
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" fan-capture <<'MAKE'
.PHONY: fan-capture
fan-capture:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -DSF_FAN_CHECK=1 -DSF_SPAN_CHECK=1 -c tools/host/main.c -o $(D)/capture.o
	$(CC) $(FLAGS) -c $(D)/marked.c -o $(D)/marked.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/capture.o $(D)/marked.o $(GUEST) -lz -o $(D)/capture
MAKE
SF_TICKS=$(grep -c '^tick=' "$ref") SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0 \
 SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_SCENE_HEADER="$d/scene.h" \
 "$d/capture" >"$d/ticks" 2>&1 || { tail -10 "$d/ticks" >&2; exit 1; }
grep -v -e '^Peak ' -e ' pictures, .* faces (' "$d/ticks" >"$d/control"
cmp "$ref" "$d/control"
tail -2 "$d/ticks"
