#!/bin/sh
# Host replay of the campaign route (tools/host/campaign.h) from power-on
# to the first level. Run after make debug or make regen and
# sh tools/host/check.sh (any GPU3D setting). Writes build/host/campaign.log
# and the matching DS input, build/host/campaign-keys.csv, in the runner's
# --guest-keys format. Usage: sh tools/host/campaign.sh [ticks]
# SF_SHOTS and SF_SHOT_DIR (tools/host/main.c) save pictures on the way.
set -eu
cd "$(dirname "$0")/../.."
test -s build/host/build/gsu/program.o && test -s build/host/port/game.o || {
    echo 'Run make debug and sh tools/host/check.sh first.' >&2
    exit 1
}
d=$(mktemp -d build/host/campaign.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -f tools/host/core.mk -f - D="$d" campaign <<'MAKE'
.PHONY: campaign
campaign:
	$(CC) $(FLAGS) -DSF_CAMPAIGN=1 -c tools/host/main.c -o $(D)/main.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
log=build/host/campaign.log
rc=0
SF_TICKS=${1:-7200} SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 "$d/probe" >"$log" 2>&1 || rc=$?
grep '^Route step\|^Route level\|^Route restart' "$log" || true
if [ "$rc" -ne 0 ] || grep -Eq '^\[(unresolved-|missing-mx-variant)|^SF error' "$log"; then
    tail -n 12 "$log" >&2
    echo "Campaign host run failed, see $log" >&2
    exit 1
fi
steps=7
if [ "${SF_CAMPAIGN_MODE:-}" = training ]; then steps=4; fi
test "$(grep -c '^Route step' "$log")" -ge "$steps" && grep -q '^Route level 1' "$log" || {
    echo "The route did not reach the first level, see $log" >&2
    exit 1
}
# A mask from host tick T applies from runner boundary T-1 (flight.sh).
awk '/^Route keys/ { printf "%d,%d\n", $7 - 1, $3 }' "$log" >build/host/campaign-keys.csv
echo "Campaign input: build/host/campaign-keys.csv ($(wc -l <build/host/campaign-keys.csv | tr -d ' ') changes)"
