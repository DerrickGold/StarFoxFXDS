#!/bin/sh
# Probe only. Never modifies a source, host binary or game launcher.
set -eu
cd "$(dirname "$0")/../../.."
base=tools/cadence/irq
test -s build/reference-video/corneria.csv || { echo "Capture the Corneria reference first." >&2; exit 1; }
test -s "$base/cpu.patch" && test -s build/host/build/gsu/program.o
d=$(mktemp -d "build/host/cpu.XXXXXXXX")
trap 'rm -rf "$d"' EXIT
patch -s -o "$d/diag.c" port/game.c <"$base/cpu.patch"
python3 -B "$base/timing.py" "$d"
printf '%s\n' '#include "main.c"' 'const uint8_t *diagrom(void) {return rom;}' > "$d/main2.c"
if [ "${SF_CHECK_HEIGHT:-0}" = 1 ]; then
    echo 'Host diagnostic only. Clipping writes at the configured screen height.'
fi
rt=${RT:-snesrecomp-go/runtime}
printf '#define SNESRECOMP_GSU_CLIP_PLOT_HEIGHT %s\n' "${SF_CHECK_HEIGHT:-0}" > "$d/gsu.c"
cat "$rt/src/snes/gsu.c" >> "$d/gsu.c"
# The independent live decoder replaces the adapter and requires all
# execution events. Give it the ordinary runtime dispatch implementation,
# keeping the same token, nested observer and HDMA settings as the build.
sed '/^#define SNESRECOMP_BLOCK_CLOCK_INLINE /d' build/gen/sf_timing.h >"$d/diag_timing.h"
profile=${SF_CHECK_GRANTS:-0}
make -s -f tools/host/core.mk -f - D="$d" PROFILE="$profile" compare <<'MAKE'
.PHONY: compare
BOARD := $(RT)/src/snes/gsu.c
BASE_RUNTIME := $(filter-out $(OUT)/src/snes/gsu.o $(OUT)/src/core/common_cpu_infra.o,$(RUNTIME)) $(D)/infra.o
$(D)/infra.o: $(RT)/src/core/common_cpu_infra.c
	$(CC) $(FLAGS) -O1 -include $(D)/diag_timing.h -c $< -o $@
compare: $(D)/infra.o
ifneq ($(wildcard $(D)/gsu.c),)
BOARD := $(D)/gsu.c
RUNTIME := $(BASE_RUNTIME) $(D)/gsu.o
$(D)/gsu.o: $(D)/gsu.c
	$(CC) $(FLAGS) -O2 -c $< -o $@
compare: $(D)/gsu.o
endif
compare:
	$(CC) $(FLAGS) -O2 -DSF_CORNERIA=1 -iquote tools/host -c $(D)/main2.c -o $(D)/main2.o
	$(CC) $(FLAGS) -O2 -iquote tools/cadence/irq -iquote $(D) -c $(D)/diag.c -o $(D)/diag.o
	$(CXX) $(D)/diag.o $(D)/main2.o $(GSU) $(RUNTIME) $(GUEST) -lz -o $(D)/diag
ifeq ($(PROFILE),1)
	$(CC) $(FLAGS) -O2 -DSNESRECOMP_GSU_PROFILE=1 -DSF_CORNERIA=1 -iquote tools/host -c $(D)/main2.c -o $(D)/account.o
	$(CC) $(FLAGS) -O2 -DSNESRECOMP_GSU_PROFILE=1 -Dsr_gsu_step=sf_board_step -c $(BOARD) -o $(D)/board.o
	$(CC) $(FLAGS) -DSNESRECOMP_GSU_PROFILE=1 -c build/gsu/program.c -o $(D)/program.o
	$(CXX) $(D)/diag.o $(D)/account.o $(D)/program.o $(D)/board.o $(BASE_RUNTIME) $(GUEST) -lz -o $(D)/profile
endif
MAKE
export SF_TICKS=${1:-6010} SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0
SF_CLOCK_LOG="$d/clocks.txt" SF_EVENTS="$d/events.csv" "$d/diag" >"$d/ticks.log" 2>&1 || {
    tail -12 "$d/ticks.log"
    exit 1
}
grep -E '^Corneria Start|^map VRAM' "$d/ticks.log"
if [ "$profile" = 1 ]; then
    # Use the uninstrumented diagnostic's own flight anchors. Comparing
    # both full outputs catches a changed grant or interrupt before flight.
    window=$(awk -v windowOnly=1 -f tools/cadence/flight.awk "$d/ticks.log")
    SF_AFTER=${window% *} SF_THROUGH=${window#* } SF_EVENTS="$d/profile.csv" \
        SF_GRANT_CSV="$d/grants.csv" SF_BLOCK_CSV="$d/blocks.csv" SF_WORK_CSV="$d/work.csv" \
        SF_CLOCK_LOG="$d/profile-clocks.txt" "$d/profile" >"$d/profile.log" 2>&1 || {
        tail -12 "$d/profile.log"
        exit 1
    }
    cmp "$d/ticks.log" "$d/profile.log"
    cmp "$d/events.csv" "$d/profile.csv"
    if [ -n "${SF_CLOCK_REPORT:-}" ]; then
        cmp "$d/clocks.txt" "$d/profile-clocks.txt"
    fi
    echo "All $SF_TICKS diagnostic ticks and IRQ events match. Host work after ${window% *} through ${window#* }"
    awk -F, 'NR>1 {v+=$2; g+=$3}
        END {print "CPU checkpoints", v, "with GO", g}' "$d/blocks.csv"
    awk -F, 'NR>1 {for (i=2; i<=NF; ++i) sum[i]+=$i}
        END {if (NR<=1) exit 1
             print "Distinct budgets",NR-1,"calls",sum[2],"full",sum[3],"empty",sum[4],"instructions",sum[5]
             print "Dispatches",sum[6],"regions",sum[7],"scalar",sum[8],"pages",sum[13]}' "$d/grants.csv"
    echo "Top 10 budgets by calls"
    head -1 "$d/grants.csv"
    tail -n +2 "$d/grants.csv" | sort -t, -k2,2nr | head -10
fi
if [ -n "${SF_CLOCK_REPORT:-}" ]; then
    cat "$d/clocks.txt"
fi
if [ -n "${SF_KEEP_DIAGNOSTIC:-}" ]; then
    out=$(mktemp -d "build/host/observations.XXXXXXXX")
    echo "Saving CPU and GSU timing observations under $out"
    cp "$d/events.csv" "$d/ticks.log" "$out"
    if [ -n "${SF_CLOCK_REPORT:-}" ]; then
        cp "$d/clocks.txt" "$out"
    fi
    if [ "$profile" = 1 ]; then
        cp "$d/grants.csv" "$d/work.csv" "$d/blocks.csv" "$out"
    fi
fi
awk -f tools/cadence/reference.awk build/reference-video/corneria.csv "$d/ticks.log"
if [ -n "${SF_CLOCK_REPORT:-}" ]; then
    grep -Eq '^checkpoints=[1-9][0-9]* matches=[1-9][0-9]* misses=0 differences=0 ' "$d/clocks.txt" || {
        echo 'Compiler timing coverage failed. The live decoder supplied missing or different costs.' >&2
        exit 1
    }
fi
