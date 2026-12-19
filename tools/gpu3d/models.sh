#!/bin/sh
# Render every model of the player's ROM with the native renderer (models.c).
# Run from the game root:
#   sh tools/gpu3d/models.sh sf.sfc
set -e
test -f port/gpu3d.h || { echo "Run from the game root." >&2; exit 2; }
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
${CC:-cc} -O2 -Wall -Wextra -Wno-unused-function -Wno-unknown-attributes -fsanitize=address,undefined \
    -Isnesrecomp-go/runtime/include -Iport -Itools/gpu3d tools/gpu3d/models.c -lm -o "$d/models"
"$d/models" "$@"
