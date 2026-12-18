#!/bin/sh
# Compare independent ways of moving the rendering handoff on an archived flight.
set -eu
export LC_ALL=C
cd "$(dirname "$0")/../.."
root=${1:?Usage: sh tools/gpu/early.sh build/measure/RUN}
p=$root-flight
sh tools/cadence/grant-costs.sh --verify "$p" >/dev/null
d=$(mktemp -d build/measure/early.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
gzip -dc "$root.nm.gz" >"$d/symbols"
gzip -dc "$p-pc/profile.csv.gz" >"$d/profile"
gzip -dc "$p-pc/sites.csv.gz" >"$d/sites"
awk -F, -f tools/gpu/geometry.awk "$p-gsu.csv" >"$d/parts"
awk -v geometryTable="$d/parts" -v grantTable="$p-grants.csv" \
    -v referenceSeconds=14.975 -v fans=build/measure/flight-fans.csv \
    -f tools/cadence/costs.awk -f tools/gpu/estimate.awk \
    "$d/symbols" "$d/profile" "$p-guest.csv" "$d/sites"
