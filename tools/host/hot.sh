#!/bin/sh
# Write recomp/compact-hot-pcs.txt: the blocks that stay ordinary C in the
# compact translation. Counts every guest block in all 19 campaign stages
# (tools/host/tour.sh) and keeps those that ran RATE times per SNES frame,
# averaged over the busiest 600 frames of any stage. Run after make debug or
# make regen; build again afterwards. A lower RATE is faster and larger.
# Usage: sh tools/host/hot.sh [rate, default 1] [ticks per stage] [jobs]
set -eu
cd "$(dirname "$0")/../.."
rate=${1:-1}
TOUR_HOT=1 sh tools/host/tour.sh "${2:-9000}" "${3:-6}"
out=recomp/compact-hot-pcs.txt
sed '/^#/!d' "$out" >build/host/tour/hot.txt
# Passes with a native version in port/objects.h stay compact.
cat build/host/tour/*.hot | awk -v rate="$rate" '
    $1 >= "02f4ff" && $1 < "02f6d5" || $1 >= "03b350" && $1 < "03b449" || $1 >= "1fc03d" && $1 < "1fc09f" { next }
    $2 > peak[$1] { peak[$1] = $2 }
    END { for (pc in peak) if (peak[pc] >= rate) print pc }' | sort >>build/host/tour/hot.txt
mv build/host/tour/hot.txt "$out"
echo "$(grep -vc '^#' "$out") blocks in $out"
