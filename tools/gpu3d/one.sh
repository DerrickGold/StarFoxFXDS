#!/bin/sh
# Compare the Continue screen's model (gpu3d_render_one in port/gpu3d.h)
# with the original Super FX program, which the cartridge leaves out:
# translate it from the player's ROM into a temporary folder and run both.
# Run from the game root after a build (make debug):
#   sh tools/gpu3d/one.sh sf.sfc [VIEWS]
set -e
test -f port/gpu3d.h || { echo "Run from the game root." >&2; exit 2; }
test -x build/tools/v2regen || { echo "Build first (make debug)." >&2; exit 2; }
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
# Every program: the interpreter is found only next to $01:AC1D.
build/tools/v2regen gsu --rom "$1" --out "$d/program.c" >/dev/null 2>&1
rt=snesrecomp-go/runtime
flags="-O2 -Wno-unknown-attributes -DSNESRECOMP_SUPERFX=1 -DSNESRECOMP_GSU_ALIGNED_RAM=1 -DSNESRECOMP_GSU_CLIP_PLOT_HEIGHT=1 -I$rt/include -I$rt/src -I$rt/src/snes -I$d"
${CC:-cc} -std=gnu11 $flags -c "$d/program.c" -o "$d/program.o"
${CC:-cc} -std=gnu11 $flags -c $rt/src/snes/gsu.c -o "$d/gsu.o"
${CC:-cc} -std=gnu11 $flags -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -Iport -Itools/gpu3d \
    tools/gpu3d/one.c "$d/program.o" "$d/gsu.o" -lm -o "$d/one"
"$d/one" "$@"
