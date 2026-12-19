#!/bin/sh
# Render recorded Super FX launches again on the host and compare the
# pictures (bench.c). Run from the game root:
#   sh tools/gpu3d/bench.sh sf.sfc launches.rec... >scenes.csv
set -e
test -f port/gpu3d.h || { echo "Run from the game root." >&2; exit 2; }
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
${CC:-cc} -O2 -Wall -Wextra -Wno-unused-function -Wno-unknown-attributes -fsanitize=address,undefined \
    -Isnesrecomp-go/runtime/include -Iport -Itools/gpu3d tools/gpu3d/bench.c -lm -o "$d/bench"
"$d/bench" "$@"
