#!/bin/sh
# Local ARM9 verification only. All ROM-derived inputs and the test cartridge
# live under this project's build directory. The cartridge is never published.
set -eu
cd "$(dirname "$0")/../.."
root=$PWD
rt=$(cd "${SNESDS_RUNTIME:-snesrecomp-go/runtime}" && pwd)
SNESDS_ROOT=$(cd "${SNESDS_ROOT:-snesrecomp-nds}" && pwd)
SNESDS_RUNTIME=$rt
SNESDS_STOCK_RAM=1
. "$SNESDS_ROOT/tools/env.sh"
ds=$SNESDS_ROOT
runner=${MELONDS:-"$root/../melonDS-bigram/build-core/melonds-stock"}
mkdir -p build
dir=$(mktemp -d "$root/build/gsu-arm9.XXXXXX")
trap 'rm -rf "$dir"' EXIT
mkdir "$dir/nitro"
cp sf.sfc "$dir/nitro/rom.sfc"
for site in unpack basis matrix1 matrix2 overlap word v81aa; do
    for stage in before after; do
        cp "build/reference-$site-$stage.bin" "$dir/nitro/"
    done
done
go -C "$rt/.." run ./cmd/v2regen gsu --rom "$root/sf.sfc" --out "$dir/program.c"
inc="-I$ds/include -I$ds/arm9 -I$rt/include -I$rt/src -I$rt/src/core -I$rt/src/snes -I$rt/src/support -I$rt/src/runner"
arm="-mthumb -mcpu=arm946e-s+nofp -std=gnu23 -specs=$ds/arm9/ds_arm9_4mb.specs -I$BLOCKSDS/libs/libnds/include"
# Keep a single portable board and reuse the actual platform's page cache.
arm-none-eabi-gcc $arm $inc $SNESDS_RUNTIME_DEFS -Os -ffunction-sections -fdata-sections \
    -DSNESRECOMP_SUPERFX=1 -DSNESDS_ROM_PAGING=1 -DSNESRECOMP_ROM_PAGING=1 \
    tools/reference/verify.c "$dir/program.c" "$rt/src/snes/gsu.c" \
    "$ds/arm9/runtime_shims.c" "$ds/arm9/rom_shadow.c" "$rt/src/snes/cart.c" "$rt/src/snes/rom.c" "$rt/src/runner/runner.c" \
    -L"$BLOCKSDS/libs/libnds/lib" -Wl,--start-group -lnds9 -lc -Wl,--end-group -o "$dir/probe.elf"
cd "$dir"
arm-none-eabi-size probe.elf
addr=$(arm-none-eabi-nm probe.elf | awk '$3 == "gsu_result" {print $1}')
test -n "$addr"
sh "$ds/tools/pack_cartridge.sh" probe.nds probe.elf "$BLOCKSDS/sys/default_arm7/arm7.elf" nitro >pack.log 2>&1 || { cat pack.log; exit 1; }
"$runner" probe.nds --ram 0 --no-jit --arm9-cache timed --fast --headless --frames 900 \
    --dump "0x$addr:16:result.bin" >run.log 2>&1 || { tail -30 run.log; exit 1; }
set -- $(od -An -tu4 result.bin)
echo "GSU on ARM9, stage $1, passed $2 of $3, ROM page loads $4"
if [ "$1" != 100 ] || [ "$2" != 14 ] || [ "$3" != 14 ] || [ "$4" -eq 0 ]; then
    tail -20 run.log
    exit 1
fi
