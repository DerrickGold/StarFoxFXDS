#!/bin/sh
# Compare ROM page sizes against the current host log using the shared pager.
# Generate only private runtime objects. Reuse all compiled CPU and GSU code.
set -eu
cd "$(dirname "$0")/../.."
page=${1:-8}
budget=${2:-152}
case ${3:-sweep} in
    sweep) export SF_PAGER_ACTUAL=0 ;;
    actual) export SF_PAGER_ACTUAL=1 ;;
    *) echo 'Use sweep for predictions or actual to verify just this layout' >&2; exit 2 ;;
esac
case "$page" in 2|4|8|16) ;; *) echo 'Page size must be 2, 4, 8 or 16 KiB' >&2; exit 2 ;; esac
case "$budget" in ''|*[!0-9]*|0*) echo 'Expected a positive cache size in KiB' >&2; exit 2 ;; esac
slots=$((budget / page))
if [ "$slots" -lt 1 ] || [ "$slots" -gt 254 ]; then
    echo 'Choose a budget that fits 1 to 254 whole pages' >&2
    exit 2
fi
log=build/host/corneria.log
test -s "$log" || { echo 'Run sh tools/host/corneria.sh first' >&2; exit 1; }
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$log")
ticks=$(grep -c '^tick=' "$log")
d=$(mktemp -d "$PWD/build/host/rom-pager.XXXXXXXX")
trap 'rm -rf "$d"' EXIT
export TMPDIR="$d"
# Paging affects private runtime layouts. Recompile those in isolation.
# Select the split ROM hit path, including paired word reads from the GSU.
make -s -j2 -f tools/host/core.mk -f - OUT="$d" PAGE="$((page * 1024))" SLOTS="$slots" replay <<'MAKE'
FLAGS += -DSNESRECOMP_PLATFORM_HOOKS=1 -DSNESRECOMP_ROM_PAGING=1 -DSNESRECOMP_ROM_WORD_ACCESS=1 \
         -DSNESRECOMP_ROM_PEEK=1 -DSNESRECOMP_HDMA_REPEAT_FAST=1 \
         -DSNESDS_ROM_PAGING=1 -DSNESDS_ROM_PAGE_BYTES=$(PAGE)
.PHONY: replay
replay: $(RUNTIME) $(OUT)/port/game.o
	$(CC) $(FLAGS) -DSF_PAGER=1 -DSF_CORNERIA=1 -c tools/host/main.c -o $(OUT)/main.o
	$(CC) $(FLAGS) -O2 -DSNESDS_STOCK_RAM=0 -DSNESDS_ROM_CACHE_SLOTS=$(SLOTS) \
	    -DSNESDS_SPLIT_ROM_HITS=1 -DSNESDS_DTCM_ROM_INDEX=128 \
	    -Dsr_platform_rom_read8=pager_read8 -Dsr_platform_rom_read16=pager_read16 \
	    -Dsr_platform_rom_copy=pager_copy -Dsr_platform_rom_peek=pager_peek \
	    -c $(DS)/arm9/rom_shadow.c -o $(OUT)/pager.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(OUT)/main.o $(OUT)/pager.o \
	    build/host/build/gsu/program.o $(patsubst build/gen/%.c,build/host/build/gen/%.o,$(GENERATED)) \
	    -lz -o $(OUT)/probe
MAKE
SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_TICKS="$ticks" SF_PAGER_RESULTS="$d/results" \
    SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 "$d/probe" >"$d/log" 2>&1 || {
        tail -12 "$d/log" >&2
        exit 1
    }
cmp "$log" "$d/log"
echo "All $ticks guest ticks and input markers match."
cat "$d/results"
