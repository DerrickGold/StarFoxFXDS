#!/bin/sh
# Run the existing debug image with only normal keypad input. Requires
# a matching guest-watch build of the stock, timed interpreter.
set -eu
cd "$(dirname "$0")/../.."
elf=build/game/game.elf
cart=build/debug/StarFoxDS.nds
test -s "$elf" && test -s "$cart" && test ! "$elf" -nt "$cart" || {
    echo 'Build the current image with make debug first.' >&2; exit 1
}
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null; then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm; fi
symbol() {
    "$nm" "$elf" | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'
}
pc=$(symbol RtlRunFrame)
sf=$(symbol g_sf)
ram=$(symbol g_ram)
dir=build/measure
mkdir -p "$dir"
keys="$dir/flight-keys.csv"
guest="$dir/flight-guest.csv"
host=build/host/corneria.log
# GPU3D=1 draws the Super FX picture with the DS 3D engine from power-on, so
# the picture VRAM at the window's ends differs from the GSU program's.
gpu3d=0
if grep -q '^#define SF_GPU3D 1$' build/gen/sf_draw.h 2>/dev/null; then gpu3d=1; fi
window=$(awk -v windowOnly=1 -v gpu3d=$gpu3d -f tools/cadence/flight.awk "$host")
first=${window% *}
last=${window#* }
awk '/^Corneria Start/ {
    if ($3!=++n || $7<=last) exit 1
    printf "%d,8\n%d,0\n", $7-1,$7+8
    last=$7+8
} END{if(n!=8)exit 1}' "$host" >"$keys" || {
    echo 'Need all eight inputs from sh tools/host/corneria.sh.' >&2; exit 1
}
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner";; *) runner=$(command -v "$runner");; esac
if [ "${PROFILE_GSU:-0}" = 1 ]; then
    shasum -a 256 "$runner" >"$dir/flight-runner.sha256"
fi
shasum -a 256 "$cart" "$elf" "$host" "$keys" >"$dir/flight.sha256"
(
    cd build/debug
    set --
    if [ "${PROFILE:-0}" = 1 ]; then
        test ! -e ../measure/flight-pc || { echo "Archive build/measure/flight-pc first." >&2; exit 1; }
        # The optional profiler window never changes the scored flight.
        set -- --arm9-profile ../measure/flight-pc --profile-window "${PROFILE_WINDOW:-$first:$last}"
        if [ -n "${PROFILE_CALLERS:-}" ]; then
            set -- "$@" --profile-callers "$PROFILE_CALLERS"
        fi
    fi
    if [ "${PROFILE_GSU:-0}" = 1 ]; then . ../../tools/cadence/gsu-spans.sh; fi
    # GPU3D=1 builds: also keep the prototype's counters (port/gpu3d_run.h).
    g3=$(cd ../.. && "$nm" -S "$elf" | awk '$4=="g_sf_gpu3d" {print "0x"$1":"0+("0x"$2)}')
    if [ -n "$g3" ]; then set -- "$@" --dump "$g3:../measure/flight-gpu3d.bin"; fi
    "$runner" StarFoxDS.nds --ram 0 --headless --fast --no-jit --arm9-cache timed \
        --frames "${FRAMES:-22000}" --cache-counter "$sf" --guest-frame-pc "$pc" \
        --expect "$((sf+16))=0" --expect "$((sf+36))=0" \
        --guest-keys ../measure/flight-keys.csv --guest-csv ../measure/flight-guest.csv \
        --guest-watch "$ram" --guest-watch "$((ram+0x15bb))" --guest-watch "$((ram+0x4a))" \
        --guest-watch "$((sf+16))" --guest-watch "$((sf+36))" --guest-watch "$((sf+40))" \
        --display-csv ../measure/flight-display.csv --dump "$sf:64:flight.bin" --shot flight.png "$@"
)
shasum -a 256 "$guest" "$dir/flight-display.csv" >>"$dir/flight.sha256"
if [ "${PROFILE_GSU:-0}" = 1 ]; then
    shasum -a 256 -c "$dir/flight-runner.sha256" >/dev/null
    shasum -a 256 "$dir/flight-pc/profile.csv" "$dir/flight-pc/spans.csv" "$dir/flight-runner.sha256" >>"$dir/flight.sha256"
fi
awk -v a="$first" -v b="$last" -v expected=225 -f tools/cadence/pictures.awk "$guest" "$dir/flight-display.csv"
ref=build/reference-video/corneria.csv
exact=0
if test -s "$ref"; then shasum -a 256 "$ref" >>"$dir/flight.sha256"; fi
if test -s "$ref" && awk -f tools/cadence/reference.awk "$ref" "$host"; then
    exact=1
fi
awk -v exact="$exact" -v gpu3d=$gpu3d -f tools/cadence/flight.awk "$host" "$guest"
