#!/bin/sh
# Host tour of every campaign stage (port/warp.h): each of the 19 stages of
# the three routes is entered through the map, flown with the shield held
# full and left again. Finds jumps to code that is not in the cartridge.
# Run after make debug or make regen. Writes build/host/tour/*.log.
# Usage: sh tools/host/tour.sh [ticks per stage, default 9000] [jobs]
set -eu
cd "$(dirname "$0")/../.."
ticks=${1:-9000} jobs=${2:-6} d=build/host/tour
rm -rf "$d" && mkdir -p "$d"
make -s -j"$jobs" -f tools/host/core.mk all
# TOUR_OBJECTS=1 also compares the native object passes (tools/objects),
# TOUR_HOT=1 counts the guest blocks (tools/host/hot.sh). Both see every
# block before the adapter, whose callback gets another name.
main=tools/host/main.c extra=
if [ "${TOUR_OBJECTS:-0}" = 1 ]; then
    main=tools/objects/main.c extra="-DSF_OBJECTS_CHECK=1 -Dcpu_trace_block_clocked=sf_ob_block"
elif [ "${TOUR_HOT:-0}" = 1 ]; then
    main=tools/host/hot.c extra=-Dcpu_trace_block_clocked=sf_ob_block
fi
make -s -f tools/host/core.mk -f - D="$d" main="$main" extra="$extra" tour <<'MAKE'
.PHONY: tour
tour:
	$(CC) $(FLAGS) -DSF_CAMPAIGN=1 -c $(main) -o $(D)/main.o
	$(CC) $(FLAGS) $(extra) -c port/game.c -o $(D)/game.o
	$(CXX) $(RUNTIME) $(D)/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
cat >"$d/one.sh" <<'ONE'
c=${1%-*} s=${1#*-}
env SF_COURSE="$c" SF_WARP="$s" SF_SHIELD=1 SF_STAGE_TICKS="$2" SF_TICKS=$(($2 + 8000)) SF_INTERVAL=100 \
    SF_OBJECTS_LOG="$3/$1.csv" SF_HOT="$3/$1.hot" SF_CAMPAIGN_PLAY=all SF_START=0 SF_CAPTURE=0 SF_SHOTS="${SF_SHOTS:-every:500}" SF_SHOT_DIR="$3/$1" \
    "$3/probe" >"$3/$1.log" 2>&1 && r=ok || r=FAILED
printf 'course %s stage %s %s, entered at %s, %s\n' "$c" "$s" "$r" \
    "$(awk -v s="$s" '$1 == "Route" && ($2 == "stage" && $3 == s || s == 1 && $2 == "level") { print $NF; exit }' "$3/$1.log")" \
    "$(grep -a -m1 '^Runner error\|unresolved-\|missing-mx\|^SF error' "$3/$1.log" || tail -n 1 "$3/$1.log" | cut -c1-20)"
ONE
list='0-1 0-2 0-3 0-4 0-5 0-6 1-1 1-2 1-3 1-4 1-5 1-6 2-1 2-2 2-3 2-4 2-5 2-6 2-7'
for k in $list; do mkdir -p "$d/$k"; done
printf '%s\n' $list | xargs -P "$jobs" -I{} sh "$d/one.sh" {} "$ticks" "$d" | sort | tee "$d/summary.txt"
! grep -q FAILED "$d/summary.txt"
