#!/bin/sh
# Confirm the linked ARM9 leaves enough heap for the runtime to start.
set -eu
cd "$(dirname "$0")/../.."
elf=build/game/game.elf
cart=build/debug/StarFoxDS.nds
test -s "$elf" && test -s "$cart" && test ! "$elf" -nt "$cart" || {
    echo 'Run make debug first.' >&2; exit 1
}
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null; then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm; fi
symbol() {
    "$nm" "$elf" | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'
}
runtime=$(symbol g_snesds_debug)
guest=$(symbol g_sf)
pc=$(symbol RtlRunFrame)
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner";; esac
cd build/debug
dir=$(mktemp -d boot.XXXXXXXX)
trap 'rm -rf "$dir"' EXIT
"$runner" StarFoxDS.nds --ram 0 --no-jit --fast --headless --arm9-cache timed \
    --frames "${FRAMES:-500}" --guest-frame-pc "$pc" --cache-counter "$guest" \
    --guest-csv "$dir/guest.csv" --expect "$runtime=0xA4DA0001" \
    --expect "$((runtime+16))=0" --expect "$((guest+16))=0" --expect "$((guest+36))=0"
awk -F, 'NR>1 && $1>0 && $3==$1 {n=$1}
    END{if(!n){print "No completed guest tick" >"/dev/stderr"; exit 1}
        print "Runtime initialized,",n,"completed guest ticks"}' "$dir/guest.csv"
