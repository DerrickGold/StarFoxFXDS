#!/bin/sh
# Host-only. Use the same generated files and Corneria inputs as the timed ROM.
set -eu
cd "$(dirname "$0")/../.."
ref=build/host/corneria.log
grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h && test -s "$ref" || {
    echo 'First run the clocked build and host Corneria check.' >&2
    exit 1
}
window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$ref")
d=$(mktemp -d build/host/gpu-flight.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" census <<'MAKE'
.PHONY: census
census:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -DSF_DRAW_CENSUS=1 -c tools/host/main.c -o $(D)/census.o
	$(CC) $(FLAGS) -Dsr_gsu_plot=census_plot -Dsr_gsu_plot_span=census_plot_span \
	    -Dsr_gsu_plot_rows=census_plot_rows -Dsr_gsu_rpix=census_rpix \
	    -include build/gen/sf_timing.h -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o,$(RUNTIME)) $(OUT)/port/game.o $(D)/census.o $(D)/board.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
SF_TICKS=$(grep -c '^tick=' "$ref") SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 \
 SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_DRAW_CSV="$d/pictures.csv" \
 "$d/probe" >"$d/ticks" 2>&1 || { tail -10 "$d/ticks" >&2; exit 1; }
cmp "$ref" "$d/ticks"
awk -F, -v first="${window% *}" -v last="${window#* }" '
NR>1 {
    if ($1 <= first || $1 > last || $1 <= prev) { bad=1; exit 1 }
    prev=$1
    pixels+=$2; rows+=$3; quads+=$4; other+=$5; reads+=$6; touched+=$7
    if ($4>peak) peak=$4
    if ($4>1536) ++over
    if ($7) ++dependent
}
END {
    if (bad || NR!=226 || prev!=last) { print "Unexpected flight picture boundaries" > "/dev/stderr"; exit 1 }
    printf "%d pictures, %d pixels in %d rows, %d quads (mean %.1f, max %d), %d over limit\n", NR-1,pixels,rows,quads,quads/(NR-1),peak,over
    printf "Other plot attempts %d, RPIX %d, previously written coordinates %d across %d pictures\n",other,reads,touched,dependent
}' "$d/pictures.csv"
mv "$d/pictures.csv" build/host/flight-pictures.csv
