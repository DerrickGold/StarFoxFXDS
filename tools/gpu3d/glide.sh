#!/bin/sh
# Check the pictures between two scenes (port/glide.h). Needs no ROM.
# Run from the game root: sh tools/gpu3d/glide.sh
set -e
test -f port/glide.h || { echo "Run from the game root." >&2; exit 2; }
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
rt=snesrecomp-go/runtime
${CC:-cc} -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -fsanitize=address,undefined \
    -DSNESRECOMP_SUPERFX=1 -DSNESRECOMP_GSU_ALIGNED_RAM=1 -I$rt/include -I$rt/src -I$rt/src/snes -Iport \
    tools/gpu3d/glide.c -lm -o "$d/glide"
"$d/glide"
