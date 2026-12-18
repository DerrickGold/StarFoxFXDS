#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
export LC_ALL=C
p=${1:?supply archive prefix}-flight
sh tools/cadence/grant-costs.sh --verify "$p" >/dev/null
d=$(mktemp -d build/measure/join.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
for name in frame render collision;do
    gzip -dc "$p-$name-spans.csv.gz" >"$d/$name.csv"
done
gzip -dc "$p-pc/spans.csv.gz" >"$d/gsu.csv"
awk -v report="$p-grants.csv" -f tools/cadence/cpu-overlap.awk "$p-guest.csv" \
    "$d/frame.csv" "$d/render.csv" "$d/collision.csv" "$d/gsu.csv"
