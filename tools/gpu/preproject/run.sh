#!/bin/sh
# Private display test. Checks both camera-space submission and a reference
# using the same faces. Neither game build output nor profile is changed.
set -eu
cd "$(dirname "$0")/../../.."
export CLOCKS=1 LC_ALL=C
. tools/env.sh
src=tools/gpu/preproject
mkdir -p build/measure
d=$(mktemp -d build/measure/preproject.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
export TMPDIR="$PWD/$d"
case ${1:-} in
    smoke)
        cp "$src/smoke.h" "$d/early-scene.h"
        scans=280
        trial=smoke
        ;;
    flight)
        cp "${2:?supply the path to the early-scene.h capture}" "$d/early-scene.h"
        scans=7300
        trial=flight
        ;;
    *) echo "Usage: sh $src/run.sh smoke | flight path/to/early-scene.h" >&2; exit 2 ;;
esac
arm-none-eabi-gcc -mthumb -mcpu=arm946e-s+nofp -std=gnu23 -O2 -Wall -Wextra -Werror \
    -specs="$SNESDS_ROOT/arm9/ds_arm9_4mb.specs" -I"$d" -I"$BLOCKSDS/libs/libnds/include" \
    "$src/probe.c" -L"$BLOCKSDS/libs/libnds/lib" -Wl,--start-group -lnds9 -lc -Wl,--end-group \
    -o "$d/probe.elf"
arm-none-eabi-size "$d/probe.elf"
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner" ;; *) runner=$(command -v "$runner");; esac
(
    cd "$d"
    "$BLOCKSDS/tools/ndstool/ndstool" -c probe.nds -9 probe.elf -7 "$BLOCKSDS/sys/arm7/main_core/arm7_minimal.elf"
    report=$(arm-none-eabi-nm -S probe.elf | awk '$4=="g_projection" {print $1 ":" $2}')
    test -n "$report"
    addr=${report%:*}
    size=$((0x${report#*:}))
    "$runner" probe.nds --ram 0 --no-jit --arm9-cache timed --headless --fast --frames "$scans" \
        --dump "0x$addr:$size:report.bin" --expect "0x$addr=1"
)
od -An -v -tu4 "$d/report.bin" | awk -v csv="$d/rows.csv" -v trial="$trial" -f "$src/results.awk" >"$d/summary"
cat "$d/summary"
if [ "$trial" = flight ];then
    (cd "$d"; shasum -a 256 early-scene.h probe.nds) >>"$d/summary"
    mv "$d/summary" build/measure/flight-preproject.txt
    mv "$d/rows.csv" build/measure/flight-preproject.csv
    shasum -a 256 "tools/gpu/early-geometry.h" "$src/camera.h" "$src/probe.c" "$src/results.awk" "$src/run.sh" "$runner" \
        build/measure/flight-preproject.txt build/measure/flight-preproject.csv >build/measure/flight-preproject.sha256
fi
