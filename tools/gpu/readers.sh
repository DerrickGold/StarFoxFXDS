#!/bin/sh
# Host-only census of guest reads of the Super FX picture area, never a
# speed test or a renderer. See readers.h. Requires the clocked build and
# the host Corneria log. The census always uses the normal drawing path
# and must reproduce every tick of that log before reporting anything.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
if [ ! -s "$ref" ] || ! grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h ||
   ! grep -q '^#define SF_POLYGONS 1$' build/gen/sf_draw.h; then
    echo 'First run the clocked POLYGONS=1 build and host Corneria check.' >&2
    exit 1
fi
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")
d=$(mktemp -d build/host/readers.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
mkdir -p "$d/inc/snesrecomp" "$d/gen"
python3 tools/gpu/readers_ops.py snesrecomp-go/runtime/include/snesrecomp/gsu_ops.h \
    "$d/inc/snesrecomp/gsu_ops.h"
cp tools/gpu/readers_ram.h "$d/inc/"
sed -e 's/^#define SF_GPU_BOUND .*/#define SF_GPU_BOUND 0/' \
    -e '/SNESRECOMP_DIAG_SKIP_GSU_VRAM_DMA/d' build/gen/sf_draw.h >"$d/gen/sf_draw.h"
build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" --hook 01:a681 --out "$d/plain.c"
# Report every inline board RAM access as well as the helpers. An index
# may itself contain one level of brackets, such as g->r[2].
perl -pe 's/ram_bank\[((?:[^\[\]]|\[[^\[\]]*\])*)\] = ([^;]*);/readers_st8(ram_bank, $1, $2);/g;
          s/ram_bank\[((?:[^\[\]]|\[[^\[\]]*\])*)\]/readers_ld8(ram_bank, $1)/g' \
    "$d/plain.c" >"$d/census.c"
if grep -q -e 'ram_bank\[' -e 'g->ram\[' -e 'g->ram +' "$d/census.c"; then
    echo 'Unconverted board RAM access in the generated program' >&2
    exit 1
fi
clip=$(sed -n 's/^#define SNESRECOMP_GSU_CLIP_PLOT_HEIGHT \([01]\)$/\1/p' build/gen/sf_timing.h)
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" CLIP="${clip:-0}" readers <<'MAKE'
.PHONY: readers
readers:
	$(CC) -I$(D)/gen $(FLAGS) -c port/game.c -o $(D)/game.o
	$(CC) -I$(D)/gen $(FLAGS) -DSF_CORNERIA=1 -DSF_READ_CENSUS=1 -DSF_READERS_CLIP=$(CLIP) \
	    -c tools/host/main.c -o $(D)/main.o
	$(CC) -I$(D)/inc $(FLAGS) -include readers_ram.h -c $(D)/census.c -o $(D)/census.o
	$(CC) -I$(D)/inc $(FLAGS) -O1 -include build/gen/sf_timing.h -include readers_ram.h \
	    -Dsr_gsu_read=readers_orig_read -Dsr_gsu_write=readers_orig_write \
	    -Dsr_gsu_ram_span=readers_orig_span -Dsr_gsu_plot=readers_orig_plot \
	    -Dsr_gsu_plot_span=readers_orig_plot_span -Dsr_gsu_plot_rows=readers_orig_plot_rows \
	    -Dsr_gsu_rpix=readers_orig_rpix -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CC) $(FLAGS) -O1 -Dppu_read=readers_orig_ppu_read -c $(RT)/src/snes/ppu.c -o $(D)/video.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o $(OUT)/src/snes/ppu.o,$(RUNTIME)) $(D)/game.o \
	    $(D)/main.o $(D)/census.o $(D)/board.o $(D)/video.o $(GUEST) -lz -o $(D)/probe
MAKE
# The polygon LOOP address only labels spans the hook did not take.
SF_POLYGON_LOOP=$((0x01a75c)) SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 SF_AFTER=${window% *} \
    SF_THROUGH=${window#* } SF_READERS_CSV="$d/readers.csv" "$d/probe" >"$d/out" 2>&1 || {
    tail -n 12 "$d/out" >&2
    exit 1
}
grep -v '^readers ' "$d/out" | cmp - "$ref"
echo "Census matched all $ticks host ticks. Window (${window% *}, ${window#* }]:"
grep '^readers ' "$d/out"
mv "$d/readers.csv" build/host/readers.csv
