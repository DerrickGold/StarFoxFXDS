#!/bin/sh
# One timed DS flight of the current debug image, as tools/cadence/flight.sh,
# that also profiles a window of load ticks. Question: where does the DS time
# of a scene load go (ARM9 sites, ARM7 sites, APU round trips, card reads)?
#
#   NAME=ld1 WINDOW=3158:3164 sh tools/loading/profile.sh
#
# WINDOW is START:END in guest boundaries; host tick N runs between
# boundaries N-1 and N. Extra per-boundary watches follow the 18 columns
# that flight.awk reads: ARM9 APU link counters (scalar port reads, packet
# round trips, bytes and polls), the ARM7 busy clock and the SPC700 cycle
# count. The trimmed CSV is the one to compare with other flights.
# Writes build/measure/$NAME-*. Run through the shared heavy-job lock.
set -eu
cd "$(dirname "$0")/../.."
name=${NAME:?set NAME to a new measurement prefix}
window=${WINDOW:-3158:3164}
elf=build/game/game.elf
cart=build/debug/StarFoxDS.nds
test -s "$elf" && test -s "$cart" && test ! "$elf" -nt "$cart" || {
    echo 'Build the current image with make debug first.' >&2; exit 1
}
nm=${NM:-arm-none-eabi-nm}
if ! command -v "$nm" >/dev/null; then nm=/opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm; fi
symbol() { "$nm" "$elf" | awk -v n="$1" '$3==n {v="0x"$1; count++} END{if(count!=1) exit 1;print v}'; }
pc=$(symbol RtlRunFrame); sf=$(symbol g_sf); ram=$(symbol g_ram)
# The shared audio header (snesds_shared.h, stock RAM without packed IR).
shared=${SHARED:-0x0233E000}
dir=build/measure
mkdir -p "$dir"
test ! -e "$dir/$name-pc" || { echo "Archive $dir/$name-pc first." >&2; exit 1; }
host=build/host/corneria.log
awk '/^Corneria Start/ {
    if ($3!=++n || $7<=last) exit 1
    printf "%d,8\n%d,0\n", $7-1,$7+8
    last=$7+8
} END{if(n!=8)exit 1}' "$host" >"$dir/$name-flight-keys.csv" || {
    echo 'Need all eight inputs from sh tools/host/corneria.sh.' >&2; exit 1
}
runner=${MELONDS:-../melonDS-bigram/build-core/melonds-stock}
case "$runner" in /*) ;; *) runner="$PWD/$runner";; esac
set --
for v in g_snesds_apu7_live_reads g_snesds_apu7_packet_chunks g_snesds_apu7_packet_words \
         g_snesds_apu7_packet_polls g_snesds_apu7_stalls; do
    a=$(symbol "$v") || { echo "missing $v" >&2; exit 1; }
    set -- "$@" --guest-watch "$a"
done
# busy_ticks (ARM7 Clock7 ticks, 523,656 Hz) and the SPC700 cycle count.
set -- "$@" --guest-watch "$((shared+48))" --guest-watch "$((shared+40))"
echo "watches: live_reads packet_chunks packet_words packet_polls stalls arm7_busy spc_cycles (shared $shared)" \
    >"$dir/$name-watches.txt"
shasum -a 256 "$cart" "$elf" "$host" "$dir/$name-flight-keys.csv" "$runner" >"$dir/$name-flight.sha256"
(
    cd build/debug
    "$runner" StarFoxDS.nds --ram 0 --headless --fast --no-jit --arm9-cache timed \
        --frames "${FRAMES:-17000}" --cache-counter "$sf" --guest-frame-pc "$pc" \
        --expect "$((sf+16))=0" --expect "$((sf+36))=0" \
        --guest-keys "../measure/$name-flight-keys.csv" --guest-csv "../measure/$name-flight-guest-full.csv" \
        --guest-watch "$ram" --guest-watch "$((ram+0x15bb))" --guest-watch "$((ram+0x4a))" \
        --guest-watch "$((sf+16))" --guest-watch "$((sf+36))" --guest-watch "$((sf+40))" "$@" \
        --display-csv "../measure/$name-flight-display.csv" --dump "$sf:64:../measure/$name-flight.bin" \
        --arm9-profile "../measure/$name-pc" --profile-window "$window" --profile-arm7 \
        --profile-spans "$pc" --span-watch "$sf" --span-watch "$ram"
) >"$dir/$name-flight-result" 2>&1
cut -d, -f1-18 "$dir/$name-flight-guest-full.csv" >"$dir/$name-flight-guest.csv"
shasum -a 256 "$dir/$name-flight-guest.csv" "$dir/$name-flight-guest-full.csv" "$dir/$name-flight-display.csv" \
    "$dir/$name-pc/profile.csv" "$dir/$name-pc/spans.csv" >>"$dir/$name-flight.sha256"
"$nm" -n -S "$elf" >"$dir/$name.nm"
awk -v exact=0 -f tools/cadence/flight.awk "$host" "$dir/$name-flight-guest.csv" | tail -n 2
