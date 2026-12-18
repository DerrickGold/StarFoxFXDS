#!/bin/sh
# Measure the actual pre-projection observer with the visible renderer intact.
# Only trace data goes in this subdirectory. The normal debug image is used.
set -eu
cd "$(dirname "$0")/../.."
export LC_ALL=C
dir=build/measure/camera
mkdir -p "$dir"
elf=build/game/game.elf
cart=build/debug/StarFoxDS.nds
host=build/host/corneria.log
ref=build/reference-video/corneria.csv
test -s "$cart" && test ! "$elf" -nt "$cart" &&
    grep -qx '#define SF_CAMERA_PROBE 1' build/gen/sf_draw.h || {
    echo 'Build with make debug CAMERA_PROBE=1 and the same clock flags first.' >&2
    exit 1
}
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null; then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm; fi
symbol() {
    "$nm" "$elf" | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'
}
pc=$(symbol RtlRunFrame)
sf=$(symbol g_sf)
ram=$(symbol g_ram)
camera=$(symbol g_sf_camera)
gpu=$(symbol g_sf_camera_gpu)
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner";; *) runner=$(command -v "$runner");; esac
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$host")
first=${window% *}
last=${window#* }
awk '/^Corneria Start/ {
    if ($3!=++n || $7<=last) exit 1
    printf "%d,8\n%d,0\n", $7-1,$7+8
    last=$7+8
} END{if(n!=8)exit 1}' "$host" >"$dir/keys.csv"
shasum -a 256 "$cart" "$elf" "$runner" "$dir/keys.csv" "$host" "$ref" >"$dir/inputs.sha256"
(
    cd build/debug
    set --
    for i in 0 1 2 3 4 5 6 7 8; do set -- "$@" --guest-watch "$((camera+4*i))"; done
    for i in 0 1 2 3 4 5 6 7 8 9 10 11 12 13; do set -- "$@" --guest-watch "$((gpu+4*i))"; done
    "$runner" StarFoxDS.nds --ram 0 --no-jit --headless --fast --arm9-cache timed \
        --frames "${FRAMES:-17000}" --cache-counter "$sf" --guest-frame-pc "$pc" \
        --expect "$((sf+16))=0" --expect "$((sf+36))=0" \
        --guest-keys ../measure/camera/keys.csv --guest-csv ../measure/camera/all.csv \
        --guest-watch "$ram" --guest-watch "$((ram+0x15bb))" --guest-watch "$((ram+0x4a))" \
        --guest-watch "$((sf+16))" --guest-watch "$((sf+36))" --guest-watch "$((sf+40))" \
        --display-csv ../measure/camera/display.csv "$@"
)
shasum -a 256 -c "$dir/inputs.sha256" >/dev/null
cut -d, -f1-18 "$dir/all.csv" >"$dir/guest.csv"
awk -f tools/cadence/reference.awk "$ref" "$host"
awk -v exact=1 -f tools/cadence/flight.awk "$host" "$dir/guest.csv"
awk -F, -v a="$first" -v b="$last" '
    NF!=41 { bad=1; exit 1 }
    $1==a { for(i=19;i<=41;i++) start[i]=$i; begin=1 }
    $1==b {
        end=1
        for(i=19;i<=41;i++) v[i]=$i-start[i]
        printf "Objects %d staged %d unavailable %d gathered indices %d\n", v[19],v[20],v[21],v[22]
        printf "Faces %d clipped %d rejected %d queued %d dropped %d\n",v[23],v[24],v[25],v[26],v[27]
        printf "GPU flushes %d queued %d submitted %d lists / %d faces / %d triangles, peak since boot %d faces\n",v[28],v[29],v[30],v[31],v[32],$33
        printf "GPU rejected %d overflow %d busy %d partial %d errors %d later idle %d\n",v[34],v[35],v[36],v[37],v[38],v[41]
        printf "List submission %.5f ms/tick, %.5f ms/picture (excludes observation, staging and rasterization)\n",v[39]*1000/523656/(b-a),v[39]*1000/523656/225
        if (!v[19] || !v[30] || !v[31] || v[19]!=v[20]+v[21] || v[23]!=v[24]+v[25]+v[26]+v[27] || v[26]!=v[29] || v[35] || v[36] || v[37] || v[38]) bad=1
    }
    END {if (!begin || !end || bad) exit 1}
' "$dir/all.csv"
awk -v a="$first" -v b="$last" -v expected=225 -f tools/cadence/pictures.awk "$dir/guest.csv" "$dir/display.csv"
if [ -n "${CAMERA_CONTROL:-}" ]; then
    awk -v a="$first" -v b="$last" -v expected=225 -f tools/gpu/compare-camera.awk \
        "$CAMERA_CONTROL-guest.csv" "$CAMERA_CONTROL-display.csv" "$dir/guest.csv" "$dir/display.csv"
fi
