#!/bin/sh
# Recover executed ARM instruction counts from saved page profiles, including
# runs whose original ELF has already been replaced by the next debug build.
set -eu
cd "$(dirname "$0")/../.."
export CLOCKS=1 CLIP_HEIGHT=1 LC_ALL=C
. tools/env.sh
p=${1:?supply the archived profile prefix}
base=${p%-flight}
d=$(mktemp -d build/measure/gsu-opcodes.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
shasum -a 256 -c "$p-grants.sha256" >/dev/null
gzip -dc "$base.nm.gz" >"$d/nm"
gzip -dc "$p-pc/profile.csv.gz" >"$d/profile"
gzip -dc "$p-pc/sites.csv.gz" >"$d/sites"
# Reuse the timing report's validation, symbol resolution and guest window.
# No guest data is executed. The assembler receives numeric ARM words only.
cat >"$d/words.awk" <<'AWK'
$1=="frame" && n ~ /^page_/ {
    if ($3 || $4 !~ /^[0-9]+$/ || $4+0 > 4294967295 || $6>$5) fail("Bad ARM instruction site")
    wordSteps[$4]+=$5
    stepTotal+=$5
    cycleTotal+=$10
    executed[$4]+=$5-$6
    modelled[$4]+=$10
}
END {
    if (bad) exit 1
    if (!stepTotal || stepTotal!=steps["GSU pages"] || cycleTotal!=buckets["GSU pages"])
        fail("Missing or inconsistent ARM page samples")
    print ".arm" >source
    for (op in executed) {
        printf ".inst 0x%08x\n", op >source
        printf "%08x %.0f %.0f %.0f\n",op,wordSteps[op],executed[op],modelled[op] >counts
    }
}
AWK
awk -v architecture=1 -v source="$d/words.s" -v counts="$d/counts" \
    -f tools/cadence/costs.awk -f "$d/words.awk" \
    "$d/nm" "$d/profile" "$p-guest.csv" "$d/sites" >"$d/budget"
test -s "$d/counts"
arm-none-eabi-as -mcpu=arm946e-s -o "$d/words.o" "$d/words.s"
arm-none-eabi-objdump -d "$d/words.o" >"$d/decode"
awk '
NR==FNR { step[$1]=$2; ran[$1]=$3; cost[$1]=$4; expected++; next }
$1~/^[[:xdigit:]]+:$/ && $2~/^[[:xdigit:]]+$/ {
    if (!($2 in ran) || seen[$2]++) {bad=1; exit 1}
    decoded++
    op=$3
    s[op]+=step[$2]; r[op]+=ran[$2]; c[op]+=cost[$2]
}
END {
    if (bad || !decoded || decoded!=expected) exit 1
    for (op in r) printf "%s,%.0f,%.0f,%.0f\n",op,s[op],r[op],c[op]
}' "$d/counts" "$d/decode" >"$d/summary"
echo 'mnemonic,steps,executed,model_cycles'
sort "$d/summary"
