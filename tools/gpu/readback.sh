#!/bin/sh
# Host-only census of what Star Fox reads back from each Super FX launch,
# never a speed test or a renderer. See readback.h and readers.h.
#
#   sh tools/gpu/readback.sh                 build, then run the census
#   sh tools/gpu/readback.sh build           build only
#   sh tools/gpu/readback.sh scramble MASK.. scramble Super FX state after
#                                            every STOP of $SCRAMBLE_PC
#   SCRAMBLE_AT=launch sh tools/gpu/readback.sh scramble MASK..
#                                            scramble when the CPU launches
#                                            $SCRAMBLE_PC instead (no R15, PBR)
#   DUMP=T1,T2 sh tools/gpu/readback.sh scramble 0 MASK
#                                            also dump board RAM and its
#                                            last writers at those ticks
#   python3 tools/gpu/readback.py report build/readback/census
#
# Requires the clocked POLYGONS=1 build and the host Corneria log. The
# census must reproduce all lines of that log. A scramble run is compared
# with it field by field, and with the census run's WRAM, OAM and CPU
# registers on every tick (readback.py compare). Mask bits: 0-15 R0-R15,
# 16-19 Z C S V, 20 PBR, 21 ROMBR, 22 RAMBR, 23 CBR, 24 COLR, 25 POR,
# 26 ROMDR, 27 RAM address latch. Outputs stay under build/readback.
# Addresses only label the measurement.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
d=build/readback
if [ ! -s "$ref" ] || ! grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h ||
   ! grep -q '^#define SF_POLYGONS 1$' build/gen/sf_draw.h; then
    echo 'First run the clocked POLYGONS=1 build and host Corneria check.' >&2
    exit 1
fi
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")

# Run the probe once. $1 names the output folder, $2 the scramble mask.
run() {
    out="$d/$1"
    rm -rf "$out"
    mkdir -p "$out"
    SF_POLYGON_LOOP=$((0x01a75c)) SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 \
        SF_TIMEOUT=120 SF_AFTER=${window% *} SF_THROUGH=${window#* } \
        SF_READERS_CSV="$out/readers.csv" SF_READBACK_DIR="$out" SF_SCRAMBLE="$2" \
        SF_SCRAMBLE_PC="${SCRAMBLE_PC:-0x01ac1d}" SF_SCRAMBLE_AT="${SCRAMBLE_AT:-stop}" \
        SF_READBACK_DUMP="${DUMP:-}" \
        "$d/probe" >"$out/log" 2>&1 || {
        tail -n 12 "$out/log" >&2
        return 1
    }
    grep -v -e '^readers ' -e '^readback ' "$out/log" >"$out/host.log"
    grep '^readback state ' "$out/log" >"$out/state" || true
}

if [ "${1:-}" = scramble ]; then
    shift
    test -x "$d/probe" && test -s "$d/census/state" || {
        echo 'Run sh tools/gpu/readback.sh first.' >&2
        exit 1
    }
    for mask in "$@"; do
        name=scramble-$mask
        [ "${SCRAMBLE_AT:-stop}" = stop ] || name=scramble-$SCRAMBLE_AT-$mask
        if ! run "$name" "$mask"; then
            echo "scramble $mask: probe failed"
            continue
        fi
        result=$(python3 tools/gpu/readback.py compare "$ref" "$d/$name/host.log" \
            "$d/census/state" "$d/$name/state" $window)
        echo "scramble $mask: $result ($(grep -c . "$d/$name/state") ticks," \
             "$(awk -F, '$1=="scrambles"{print $2}' "$d/$name/anomalies.csv") scrambles)"
        rm -f "$d/$name"/*.csv "$d/$name/log"
    done
    exit 0
fi

case "${1:-}" in
''|build) ;;
*) echo 'Usage: sh tools/gpu/readback.sh [build | scramble MASK...]' >&2; exit 2 ;;
esac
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
# The polygon hook reads the vertex list, copies it and stores $5A
# directly. Its copy reports those accesses and its slope table reads.
perl -pe 's/g->ram\[([^\]]*)\] = ([^;]*);/readers_st8(g->ram, $1, $2);/g;
          s/vertices\[([^\]]*)\]/readers_ld8(vertices, $1)/g;
          s/g->read\(g->context, /readers_rom_read(g, /g' port/polygon.h >"$d/inc/polygon.h"
if grep -q -e 'g->ram\[' -e 'vertices\[' -e 'g->read(' "$d/inc/polygon.h" ||
   [ "$(grep -o 'readers_[a-z_0-9]*(' "$d/inc/polygon.h" | sort | uniq -c | awk '{printf "%s%s", $1, $2}')" != \
     '3readers_ld8(2readers_rom_read(3readers_st8(' ]; then
    echo 'The polygon hook changed. Check its census copy.' >&2
    exit 1
fi
clip=$(sed -n 's/^#define SNESRECOMP_GSU_CLIP_PLOT_HEIGHT \([01]\)$/\1/p' build/gen/sf_timing.h)
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" CLIP="${clip:-0}" readback <<'MAKE'
.PHONY: readback
readback:
	$(CC) -I$(D)/gen $(FLAGS) -include $(D)/inc/readers_ram.h -include $(D)/inc/polygon.h \
	    -c port/game.c -o $(D)/game.o
	$(CC) -I$(D)/gen $(FLAGS) -DSF_CORNERIA=1 -DSF_READ_CENSUS=1 -DSF_READBACK=1 \
	    -DSF_READERS_CLIP=$(CLIP) -c tools/host/main.c -o $(D)/main.o
	$(CC) -I$(D)/inc $(FLAGS) -include readers_ram.h -c $(D)/census.c -o $(D)/census.o
	$(CC) -I$(D)/inc $(FLAGS) -O1 -include build/gen/sf_timing.h -include readers_ram.h \
	    -Dsr_gsu_read=readers_orig_read -Dsr_gsu_write=readers_orig_write \
	    -Dsr_gsu_ram_span=readers_orig_span -Dsr_gsu_plot=readers_orig_plot \
	    -Dsr_gsu_plot_span=readers_orig_plot_span -Dsr_gsu_plot_rows=readers_orig_plot_rows \
	    -Dsr_gsu_rpix=readers_orig_rpix -Dsr_gsu_step=readers_orig_step \
	    -Dsr_gsu_linear_rom=readers_orig_linear_rom -Dsr_gsu_latch_rom=readers_orig_latch_rom \
	    -Dsr_gsu_linear_rom_pair=readers_orig_rom_pair \
	    -Dsr_gsu_linear_rom_stream=readers_orig_rom_stream \
	    -Dsr_gsu_peek_rom_stream=readers_orig_peek_stream \
	    -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CC) $(FLAGS) -O1 -Dppu_read=readers_orig_ppu_read -c $(RT)/src/snes/ppu.c -o $(D)/video.o
	$(CC) $(FLAGS) -O1 -DReadRegWord=readers_read_reg_word \
	    -Dsr_bus0_read16_dp=readers_orig_bus0_read16_dp -c $(RT)/src/core/cpu_state.c -o $(D)/cpu.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o $(OUT)/src/snes/ppu.o $(OUT)/src/core/cpu_state.o,$(RUNTIME)) \
	    $(D)/game.o $(D)/main.o $(D)/census.o $(D)/board.o $(D)/video.o $(D)/cpu.o $(GUEST) -lz -o $(D)/probe
MAKE
[ "${1:-}" = build ] && exit 0
run census 0
cmp "$d/census/host.log" "$ref"
echo "Census matched all $ticks host ticks. Window (${window% *}, ${window#* }]:"
grep -e '^readers ' -e '^readback launches' "$d/census/log"
