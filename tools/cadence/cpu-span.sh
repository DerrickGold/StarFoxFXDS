#!/bin/sh
# Re-profile ONE built image. Verify the guest clocks and site totals before
# pairing nested ARM9 spans from different runs of the timed interpreter.
set -eu
cd "$(dirname "$0")/../.."
export LC_ALL=C
root=${1:?usage: sh tools/cadence/cpu-span.sh build/measure/NAME LABEL ARM_SYMBOL}
label=${2:?supply a short diagnostic label}
target=${3:?supply the entry symbol in the matching ARM9 image}
p=$root-flight
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; */*) runner="$PWD/$runner";; *) runner=$(command -v "$runner");; esac
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null;then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm;fi
symbol() {
    "$nm" build/game/game.elf | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'
}
case "$label" in ''|*[!A-Za-z0-9_-]*) echo "Invalid label" >&2; exit 2;; esac
start=$(symbol "$target")
gzip -dc "$p-pc/sites.csv.gz" | awk -F, -v wanted="$((start))" '
    $1=="frame" && $2==wanted {visits+=$5}
    END {if (!visits) {print "Entry never executed in this flight" >"/dev/stderr";exit 1}}'
pc=$(symbol RtlRunFrame)
sf=$(symbol g_sf)
ram=$(symbol g_ram)
shasum -a 256 -c "$p.sha256" >/dev/null
test "$(shasum -a 256 "$runner" |cut -d' ' -f1)" = "$(cut -d' ' -f1 <"$p-runner.sha256")"
d=$(mktemp -d build/measure/span.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
"$runner" build/debug/StarFoxDS.nds --ram 0 --headless --fast --no-jit --arm9-cache timed \
    --frames 15100 --cache-counter "$sf" --guest-frame-pc "$pc" --expect "$((sf+16))=0" --expect "$((sf+36))=0" \
    --guest-keys "$p-keys.csv" --guest-csv "$d/guest.csv" \
    --guest-watch "$ram" --guest-watch "$((ram+0x15bb))" --guest-watch "$((ram+0x4a))" \
    --guest-watch "$((sf+16))" --guest-watch "$((sf+36))" --guest-watch "$((sf+40))" \
    --display-csv "$d/display.csv" --arm9-profile "$d/pc" --profile-window 4951:5851 \
    --profile-spans "$start" --span-watch "$((sf))" --span-watch "$((sf+8))" --span-watch "$((sf+12))"
for file in guest display;do
    test -s "$d/$file.csv"
    head -n "$(wc -l <"$d/$file.csv" |tr -d ' ')" "$p-$file.csv" | cmp - "$d/$file.csv"
done
gzip -dc "$p-pc/sites.csv.gz" |cmp - "$d/pc/sites.csv"
awk -F, -v name="$target" 'NR>1 {if ($7<=$6 || $6<prev) exit 1;prev=$7;cycles+=$9;cross+=($18!=$17)}
    END {if(NR<=1)exit 1;printf "%s %d calls, %d cross-tick, %.5f modeled ms/tick excluding hardware IRQs\n",name,NR-1,cross,cycles/900/67027.964}' "$d/pc/spans.csv"
gzip -c "$d/pc/spans.csv" >"$p-$label-spans.csv.gz"
