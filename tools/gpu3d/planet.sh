#!/bin/sh
# Compare the native map pictures (port/planet.h) and the wipe outlines
# (port/wipe.h) with the original Super FX programs, which the cartridge leaves out: translate them from the player's
# ROM into a temporary folder and run both. Run from the game root after a
# build (make debug):
#   sh tools/gpu3d/planet.sh sf.sfc [LAUNCHES]
set -e
test -f port/planet.h || { echo "Run from the game root." >&2; exit 2; }
test -x build/tools/v2regen || { echo "Build first (make debug)." >&2; exit 2; }
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
build/tools/v2regen gsu --rom "$1" --out "$d/program.c" --entry 01:b807 --entry 01:cbf6 --entry 01:cc59 --entry 01:d68b >/dev/null
rt=snesrecomp-go/runtime
# CLIP_HEIGHT=1, like the cartridge (tools/build.sh).
flags="-O2 -Wno-unknown-attributes -DSNESRECOMP_SUPERFX=1 -DSNESRECOMP_GSU_ALIGNED_RAM=1 -DSNESRECOMP_GSU_CLIP_PLOT_HEIGHT=1 -I$rt/include -I$rt/src -I$rt/src/snes -I$d"
${CC:-cc} -std=gnu11 $flags -c "$d/program.c" -o "$d/program.o"
${CC:-cc} -std=gnu11 $flags -c $rt/src/snes/gsu.c -o "$d/gsu.o"
${CC:-cc} -std=gnu11 $flags -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -Iport -Itools/gpu3d \
    tools/gpu3d/planet.c "$d/program.o" "$d/gsu.o" -lm -o "$d/planet"
"$d/planet" "$@"
