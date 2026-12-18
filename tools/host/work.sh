#!/bin/sh
# Profile guest work without perturbing the ARM9 image or its cache layout.
set -eu
cd "$(dirname "$0")/../.."
test -s build/host/intro.log && grep -q 'SR_GSU_ACCOUNT' build/gsu/program.c || {
    echo 'Run make debug and sh tools/host/check.sh with the current compiler first.' >&2
    exit 1
}
mode=${3:-intro}
case $mode in
    intro) ref=build/host/intro.log; through=1276; after=48; flag=; csv=build/host/work.csv ;;
    flight) ref=build/host/corneria.log; through=4469; after=3794; flag=-DSF_CORNERIA=1; csv=build/host/flight-work.csv ;;
    *) echo "Use $0 [after [through [intro|flight]]]" >&2; exit 1 ;;
esac
test -s "$ref"
out=build/host
program=build/gsu/program.c
# A paired host trial owns both its input and all its report files.
if [ -n "${SF_WORK_TRIAL:-}" ]; then
    case "$SF_WORK_TRIAL" in
        build/host/math.????????/on|build/host/math.????????/off) ;;
        *) echo 'Use tools/host/math.sh to compare generated programs.' >&2; exit 2 ;;
    esac
    out=$SF_WORK_TRIAL
    program=$out/program.c
    test -s "$program"
    csv=$out/$mode-work.csv
fi
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    if [ "$mode" = intro ]; then
        window=$(awk -v windowOnly=1 -f tools/cadence/intro-progress.awk build/reference-video/boot.csv "$ref")
        after=${window%% *}
        rest=${window#* }
        rest=${rest#* }
        through=${rest%% *}
    else
        window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
        after=${window% *}
        through=${window#* }
    fi
fi
ticks=$(grep -c '^tick=' "$ref")
d=$(mktemp -d build/host/work.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" MODE_FLAG="$flag" PROGRAM="$program" account <<'MAKE'
.PHONY: account
account:
	$(CC) $(FLAGS) -DSF_GRANT_PROFILE=1 -c port/game.c -o $(D)/game.o
	$(CC) $(FLAGS) -DSNESRECOMP_GSU_PROFILE=1 $(MODE_FLAG) -c tools/host/main.c -o $(D)/account.o
	$(CC) $(FLAGS) -DSNESRECOMP_GSU_PROFILE=1 -Dsr_gsu_step=sf_board_step -include build/gen/sf_timing.h -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CC) $(FLAGS) -DSNESRECOMP_GSU_PROFILE=1 -c $(PROGRAM) -o $(D)/program.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o,$(RUNTIME)) $(D)/game.o $(D)/account.o $(D)/board.o $(D)/program.o $(GUEST) -lz -o $(D)/probe
MAKE
export SF_INTERVAL=1 SF_TICKS="$ticks" SF_CAPTURE=0 SF_START=0
export SF_AFTER=${1:-$after} SF_THROUGH=${2:-$through}
test "$SF_AFTER" -ge 0 && test "$SF_AFTER" -lt "$SF_THROUGH" && test "$SF_THROUGH" -le "$ticks" || exit 1
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    export SF_PHASE_CSV="$d/phases.csv" SF_REQUEST_LOG="$d/requests.log"
    export SF_PHASE_WORK_CSV="$d/phase-work.csv"
fi
export SF_SPLIT_CAP=${SF_SPLIT_CAP:-0} SF_SPLIT_CSV="$d/split.csv"
case "$SF_SPLIT_CAP" in ''|*[!0-9]*|??????*) echo 'Expected a slice cap from 0 to 99999' >&2; exit 2 ;; esac
SF_EDGE_CSV="$d/edges.csv" SF_GRANT_CSV="$d/grants.csv" SF_BLOCK_CSV="$d/blocks.csv" SF_WORK_CSV="$d/work.csv" "$d/probe" >"$d/ticks" 2>&1 ||
    { tail -4 "$d/ticks" >&2; exit 1; }
cmp "$ref" "$d/ticks"
LC_ALL=C awk -f tools/host/dispatch.awk "$d/work.csv" "$d/edges.csv"
mv "$d/edges.csv" "$out/$mode-edges.csv"
if [ "$SF_SPLIT_CAP" -gt 0 ]; then
    mv "$d/split.csv" "$out/$mode-split-$SF_SPLIT_CAP.csv"
    if [ -f "$d/phase-work.csv" ]; then
        mv "$d/phase-work.csv" "$out/$mode-phase-work.csv"
    fi
    cat "$out/$mode-split-$SF_SPLIT_CAP.csv"
fi
mv "$d/work.csv" "$csv"
blocks=$out/$mode-blocks.csv
mv "$d/blocks.csv" "$blocks"
grants=$out/$mode-grants.csv
mv "$d/grants.csv" "$grants"
cat "$grants"
if [ -e "$d/phases.csv" ]; then
    mv "$d/phases.csv" "$out/$mode-phases.csv"
    cat "$out/$mode-phases.csv"
    if ! test -e "$d/requests.log"; then : >"$d/requests.log"; fi
    LC_ALL=C awk -F, -f tools/host/requests.awk "$csv" "$d/requests.log" >"$d/requests.csv"
    {
        head -1 "$d/requests.csv"
        tail -n +2 "$d/requests.csv" | LC_ALL=C sort -t, -k8,8nr -k1,1
    } >"$out/$mode-requests.csv"
    mv "$d/requests.log" "$out/$mode-grants.log"
    cat "$out/$mode-requests.csv"
fi
awk -F, 'NR>1 {v+=$2; a+=$3; r+=$4}
    END {print "CPU checkpoints",v,"with GO",a,"consecutive repeats",r}' "$blocks"
echo "Top 10 CPU blocks, counts only (visits, GO active, consecutive repeats)"
sort -t, -k2,2nr "$blocks" | head -10
echo "All $SF_TICKS ticks match. Guest work after $SF_AFTER through $SF_THROUGH in $csv"
awk -F, 'NR>1 { v[$3]+=$4; n[$3]+=$5; total+=$5 }
    END { for(k in v) printf "%-10s %10d visits %12d instructions\n", k, v[k], n[k]
          printf "total                        %12d instructions\n", total }' "$csv"
echo "Launch entries by guest instructions"
awk -F, 'NR>1 { n[$1]+=$5; if($3=="launch") v[$1]+=$4 }
    END { for(k in n) printf "%s %10d launches %12d instructions\n", k,v[k],n[k] }' "$csv" | sort -k4,4nr
echo "Top 15 compiled regions by guest instructions"
awk -F, '$3=="region" {print}' "$csv" | sort -t, -k5,5nr | head -15
