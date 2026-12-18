#!/bin/sh
# Find the same original frames even when two schedulers disagree on tick count.
# The six direct ARM9 watches verify the compiled replay against its host log.
set -eu
cd "$(dirname "$0")/../.."
elf=build/game/game.elf
cart=build/debug/StarFoxDS.nds
test -s "$elf" && test -s "$cart" && test ! "$elf" -nt "$cart" || {
    echo 'Build the current debug cartridge first.' >&2; exit 1
}
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null; then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm; fi
symbol() {
    "$nm" "$elf" | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'
}
pc=$(symbol RtlRunFrame)
sf=$(symbol g_sf)
ram=$(symbol g_ram)
apu=$(symbol g_snesds_apu7_packet_polls)
dir=build/measure
mkdir -p "$dir"
ref=build/reference-video/boot.csv
host=${INTRO_HOST:-$dir/intro-host.log}
if [ -z "${INTRO_HOST:-}" ]; then
    make -s -j"${JOBS:-6}" -f tools/host/core.mk
    SF_TICKS=${SF_TICKS:-2400} SF_INTERVAL=1 SF_CAPTURE=0 SF_START=0 build/host/probe >"$host"
fi
window=$(awk -v windowOnly=1 -f tools/cadence/intro-progress.awk "$ref" "$host")
set -- $window
first=$1
fly=$2
end=$3
title=$4
last=$5
guest="$dir/intro-guest.csv"
display="$dir/intro-display.csv"
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner";; *) runner=$(command -v "$runner");; esac
if [ "${PROFILE_GSU:-0}" = 1 ]; then
    shasum -a 256 "$runner" >"$dir/intro-runner.sha256"
fi
shasum -a 256 "$cart" "$elf" "$host" "$ref" >"$dir/intro.sha256"
(
    cd build/debug
    set --
    if [ "${PROFILE:-0}" = 1 ]; then
        test ! -e ../measure/intro-pc || { echo 'Archive build/measure/intro-pc first.' >&2; exit 1; }
        set -- --arm9-profile ../measure/intro-pc --profile-window "$first:$end"
    fi
    if [ "${PROFILE_GSU:-0}" = 1 ]; then . ../../tools/cadence/gsu-spans.sh; fi
    "$runner" StarFoxDS.nds --ram 0 --headless --fast --no-jit --arm9-cache timed \
        --frames "${FRAMES:-8500}" --cache-counter "$sf" --guest-frame-pc "$pc" \
        --expect "$((sf+16))=0" --expect "$((sf+36))=0" \
        --guest-csv ../measure/intro-guest.csv --display-csv ../measure/intro-display.csv \
        --guest-watch "$ram" --guest-watch "$((ram+0x15bb))" --guest-watch "$((ram+0x4a))" \
        --guest-watch "$((sf+16))" --guest-watch "$((sf+36))" --guest-watch "$((sf+40))" \
        --dump "$sf:64:../measure/intro.bin" --dump "$apu:28:../measure/intro.apu" "$@"
)
shasum -a 256 "$guest" "$display" >>"$dir/intro.sha256"
if [ "${PROFILE_GSU:-0}" = 1 ]; then
    shasum -a 256 -c "$dir/intro-runner.sha256" >/dev/null
    shasum -a 256 "$dir/intro-pc/profile.csv" "$dir/intro-pc/spans.csv" "$dir/intro-runner.sha256" >>"$dir/intro.sha256"
fi
awk -v a="$first" -v b="$end" -f tools/cadence/pictures.awk "$guest" "$display"
awk -v a="$fly" -v b="$end" -f tools/cadence/pictures.awk "$guest" "$display"
awk -v a="$title" -v b="$last" -f tools/cadence/pictures.awk "$guest" "$display"
awk -v watches=1 -f tools/cadence/intro-progress.awk "$ref" "$host" "$guest"
