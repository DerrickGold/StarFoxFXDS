#!/bin/sh
# Check a matching pair of stock and host runs before publishing any costs.
set -eu
export LC_ALL=C
cd "$(dirname "$0")/../.."
d=$(mktemp -d build/measure/grant-costs.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
case ${1:-} in
    intro|flight)
        prefix=build/measure/$1
        host=build/host/$1
        profile=$prefix-pc
        shasum -a 256 -c "$prefix.sha256" >/dev/null
        for file in profile spans; do
            grep -Fqx "$(shasum -a 256 "$profile/$file.csv")" "$prefix.sha256" || {
                echo "Use PROFILE=1 PROFILE_GSU=1 for this replay" >&2
                exit 1
            }
        done
        probe=$(sh tools/cadence/gsu-probe.sh)
        ;;
    --verify)
        prefix=${2:?supply a saved profile prefix}
        shasum -a 256 -c "$prefix-grants.sha256" >/dev/null
        profile=$d
        host=$d/host
        probe=$(cat "$prefix-grant-probe.txt")
        gzip -dc "$prefix-pc/profile.csv.gz" >"$profile/profile.csv"
        gzip -dc "$prefix-pc/spans.csv.gz" >"$profile/spans.csv"
        gzip -dc "$prefix-grants.log.gz" >"$host-grants.log"
        cp "$prefix-requests.csv" "$host-requests.csv"
        ;;
    *) echo "Usage: $0 intro|flight or $0 --verify PREFIX" >&2; exit 2 ;;
esac
read -r step board pc_off starting_off sfr_off go <<EOF
$probe
EOF
bounds=$(awk -F, '
    NR == 1 && $1=="start" && $2=="end" && $3=="entries" && $4=="returns" { next }
    NR == 2 && $1~/^[0-9]+$/ && $2~/^[0-9]+$/ && $2>$1 &&
        $3==$2-$1 && $4==$3 { print $1,$3; good=1 }
    END { if (!good || NR!=2) exit 1 }
' "$profile/profile.csv")
read -r start ticks <<EOF
$bounds
EOF

# Each tick names the right boundary. Check both timestamps against
# guest entry events to catch shifted profiles and callers crossing ticks.
awk -F, -v start="$start" -v ticks="$ticks" '
    NR==FNR {
        if (FNR==1) { if ($1!="boundary" || $4!="arm9_timestamp") exit 1; next }
        if ($1>=start && $1<=start+ticks) {
            if ($1!=start+n || $4!~/^[0-9]+$/) exit 1
            time[$1]=$4
            ++n
        }
        next
    }
    FNR>1 && (!($1 in time) || !(($1-1) in time) || $6<time[$1-1] || $7>time[$1]) {
        print "grant outside guest tick " $1 > "/dev/stderr"; exit 1
    }
    END { if (n!=ticks+1) exit 1 }
' "$prefix-guest.csv" "$profile/spans.csv"

awk -F, -v board="$((board))" -v go="$go" -v start="$start" -v ticks="$ticks" \
    -v sequence="$host-grants.log" -v phases="$d/phases.csv" \
    -f tools/cadence/grant-costs.awk "$host-requests.csv" "$profile/spans.csv" >"$d/launch.csv"
if [ "$1" = --verify ]; then
    cmp "$d/launch.csv" "$prefix-grants.csv"
    cmp "$d/phases.csv" "$prefix-grant-phases.csv"
    echo "Verified $prefix"
    exit
fi
printf '%s\n' "$probe" >"$d/probe.txt"
mv "$d/launch.csv" "$prefix-grants.csv"
mv "$d/phases.csv" "$prefix-grant-phases.csv"
mv "$d/probe.txt" "$prefix-grant-probe.txt"
shasum -a 256 "$prefix.sha256" "$host-requests.csv" "$host-grants.log" \
    "$profile/profile.csv" "$profile/spans.csv" "$prefix-grant-probe.txt" \
    "$prefix-grants.csv" "$prefix-grant-phases.csv" >"$prefix-grants.sha256"
cat "$prefix-grants.csv"
