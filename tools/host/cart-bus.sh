#!/bin/sh
# Measure actual CPU-side cartridge interactions in the paired host run.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
ticks=$(grep -c '^tick=' "$ref")
job=$(awk '/^RecompReturn bank_7E_4F4C_M1X0.*\{$/{getline; split($2,x,"("); print x[1]}' build/gen/bank7e_v2.c)
case "$job" in sr_compact_function_*) ;; *) echo 'Check the overlapping 65816 routine in the generated CPU output' >&2;exit 1;;esac
d=$(mktemp -d build/host/bus.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
make -s -j4 -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" JOB="$job" bus <<'MAKE'
.PHONY: bus
bus: FLAGS += -include build/gen/sf_timing.h
bus:
	$(CC) $(FLAGS) -Dcpu_yield_execution=probe_yield -c port/game.c -o $(D)/game.o
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -DJOB=$(JOB) -c tools/host/cart-bus.c -o $(D)/main.o
	$(CC) $(FLAGS) -D$(JOB)=probe_contact -c build/gen/bank7e_v2.c -o $(D)/bank.o
	$(CC) $(FLAGS) -O1 -Dsr_gsu_step=board_step -Dsr_gsu_read=board_read -Dsr_gsu_write=board_write \
	  -Dsr_gsu_rom_owned=board_owned -Dsr_gsu_blocked_rom=board_blocked -Dsr_gsu_ram_span=board_span \
	  -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CC) $(FLAGS) -O1 -Dcpu_read8=bus_read8 -Dcpu_read16=bus_read16 -Dcpu_write8=bus_write8 \
	  -Dcpu_write16=bus_write16 -c $(RT)/src/core/cpu_state.c -o $(D)/cpu.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o $(OUT)/src/core/cpu_state.o,$(RUNTIME)) \
	   $(D)/game.o $(GSU) $(filter-out $(OUT)/build/gen/bank7e_v2.o,$(GUEST)) \
	   $(D)/main.o $(D)/board.o $(D)/bank.o $(D)/cpu.o -lz -o $(D)/probe
MAKE
SF_IO_CSV="$d/io" SF_BUS_CSV="$d/report" SF_AFTER=${window% *} SF_THROUGH=${window#* } \
 SF_INTERVAL=1 SF_TICKS="$ticks" SF_START=0 SF_CAPTURE=0 "$d/probe" >"$d/log" 2>&1 || {
    tail -6 "$d/log" >&2;exit 1
}
cmp "$ref" "$d/log"
cat "$d/io" >build/host/flight-bus-io.csv
cat "$d/report"
