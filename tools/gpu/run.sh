#!/bin/sh
# From the StarFoxDS root, after make regen or make debug.
set -eu
if [ ! . -ef "$(dirname "$0")/../.." ] || [ -L build ] || [ -L build/gpu ]; then
    echo "Run from StarFoxDS with a local build/gpu directory." >&2
    exit 2
fi
if [ ! -x build/tools/v2regen ] || [ ! -s build/gen/funcs.h ] || [ ! -s build/gen/sf_draw.h ]; then
    echo "Run make regen or make debug first." >&2
    exit 2
fi
tick=${1:-254}
case "$tick" in ''|0*|*[!0-9]*) echo "Expected a positive guest tick." >&2; exit 2 ;; esac
. tools/env.sh
mkdir -p build/gpu
export TMPDIR="$PWD/build/gpu"
export ROM=${ROM:-sf.sfc} SF_TICKS="$tick" SF_INTERVAL="$tick" SF_CAPTURE=0 SF_START=0
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner" ;; esac
build/tools/v2regen gsu --rom "$ROM" --hook 01:A681 --hook 01:A75C --out build/gpu/marked.c
make -s -j"${JOBS:-6}" -f tools/gpu/host.mk OUT=build/gpu build/gpu/grab
build/gpu/grab >build/gpu/host.log
arm-none-eabi-gcc -mthumb -mcpu=arm946e-s+nofp -std=gnu23 -O2 -Wall -Wextra -Werror \
    -specs="$SNESDS_ROOT/arm9/ds_arm9_4mb.specs" -Ibuild/gpu -I"$BLOCKSDS/libs/libnds/include" \
    tools/gpu/probe.c -L"$BLOCKSDS/libs/libnds/lib" -Wl,--start-group -lnds9 -lc -Wl,--end-group \
    -o build/gpu/probe.elf
cd build/gpu
"$BLOCKSDS/tools/ndstool/ndstool" -c probe.nds -9 probe.elf -7 "$BLOCKSDS/sys/arm7/main_core/arm7_minimal.elf"
addr=$(arm-none-eabi-nm probe.elf | awk '$3=="g_probe" {print $1}')
test -n "$addr"
"$runner" probe.nds --ram 0 --no-jit --arm9-cache timed --headless --fast --frames 96 \
    --dump "0x$addr:216:report.bin" --shot polygons.png --expect "0x$addr=1"
od -An -v -tu4 report.bin | awk '
    { for (i=1; i<=NF; ++i) w[++n]=$i }
    function show(label, base) {
        printf "%s, %d vertices, %d polygons stored, %.3f ms submit, %.3f ms through idle\n", label, w[base+2], w[base+3], 1000*w[base]/w[2]/w[3], 1000*w[base+1]/w[2]/w[3]
        printf "  Ref %d painted, hardware %d, %d missing, %d extra, %d wrong color\n", w[base+4], w[base+5], w[base+6], w[base+7], w[base+8]
        printf "  %d differences vs scalar, %d vs flat scalar, %d changed by flattening alone\n", w[base+6]+w[base+7]+w[base+8], w[base+9], w[base+10]
    }
    END {
        if (n!=54 || w[1]!=1 || !w[2] || !w[3]) exit 1
        printf "Guest tick %d, %d faces (%d dithered), %d PLOT samples, %d fan triangles, %d spans\n", w[4], w[5], w[7], w[6], w[8], w[9]
        printf "%d warm passes, capture errors 0x%x\n", w[3], w[10]
        show("Triangle fans", 11)
        if (w[25]) show("Span quads", 22)
        else print "Span control exceeds one geometry bank"
        show("Textured fans", 33)
        if (w[47]) show("Textured quads", 44)
        if (w[10]) exit 1
    }
'
