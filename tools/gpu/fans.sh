#!/bin/sh
# Reuse the current clocked build and its host reference. The diagnostic
# image contains only projected faces and reference rows, never a game ROM.
set -eu
cd "$(dirname "$0")/../.."
export CLOCKS=1
. tools/env.sh
mkdir -p build/gpu build/measure
d=$(mktemp -d build/gpu/fans.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
export TMPDIR="$PWD/$d"
sh tools/gpu/fan_capture.sh "$d"
grep -q '^enum { frames=225,' "$d/scene.h"
arm-none-eabi-gcc -mthumb -mcpu=arm946e-s+nofp -std=gnu23 -O2 -Wall -Wextra -Werror \
    -specs="$SNESDS_ROOT/arm9/ds_arm9_4mb.specs" -I"$d" -I"$BLOCKSDS/libs/libnds/include" \
    tools/gpu/fans.c -L"$BLOCKSDS/libs/libnds/lib" -Wl,--start-group -lnds9 -lc -Wl,--end-group \
    -o "$d/probe.elf"
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner" ;; esac
(
    cd "$d"
    "$BLOCKSDS/tools/ndstool/ndstool" -c probe.nds -9 probe.elf -7 "$BLOCKSDS/sys/arm7/main_core/arm7_minimal.elf"
    report=$(arm-none-eabi-nm -S probe.elf | awk '$4=="g_probe" {print $1 ":" $2}')
    test -n "$report"
    addr=${report%:*}
    size=$((0x${report#*:}))
    "$runner" probe.nds --ram 0 --no-jit --arm9-cache timed --headless --fast --frames 22500 \
        --dump "0x$addr:$size:report.bin" --expect "0x$addr=1"
)
od -An -v -tu4 "$d/report.bin" | awk -v csv="$d/rows.csv" -f tools/gpu/fans.awk >"$d/summary"
cat "$d/summary"
mv "$d/rows.csv" build/measure/flight-fans.csv
mv "$d/summary" build/measure/flight-fans.txt
