#!/bin/sh
# Host-only. Use the objects from the current CLOCKS=1 build, without
# regenerating game code, relinking either DS image or replacing any log.
# CORE=/path/to/snes9x_libretro.dylib sh tools/cadence/irq/phase.sh
# SF_DETAILS=1 also prints one CSV row per phase-06 interval. A zero exit
# means the probe reproduced both runs. Use intro.sh as the timing gate.
set -eu
cd "$(dirname "$0")/../../.."
base=tools/cadence/irq
ref=build/reference-video/boot.csv
: "${CORE:?set CORE to the Snes9x 1.63 libretro core used for boot.csv}"
test -s "$ref" && test -x build/host/probe && grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h || {
    echo 'Need boot.csv, the clocked host probe and matching host objects.' >&2
    exit 1
}
d=$(mktemp -d "$PWD/build/phase-irq.XXXXXXXX")
trap 'rm -rf "$d"' EXIT
export TMPDIR="$d" CLANG_MODULE_CACHE_PATH="$d/clang"

# Snes9x state v12 serializes Cycles and V_Counter as big-endian u32s
# at CPU+0 and CPU+8. Read them at the very same snapshot as each CRC.
# Never reconstruct a scanline from a GAMEFRAME, phase or tick number.
awk '
    /state_row\(trace, state, state_size, wram\)/ {
        print "const uint8_t *cpu = block(state, state_size, \"CPU\", 48);"
        print "if (be16(cpu) || be16(cpu+8)) fail(\"unexpected CPU counters\");"
        print "printf(\"raster,%u,%u,%u\\n\", tick, be16(cpu+10), be16(cpu+2));"
        ++matches
    }
    { print }
    END { if (matches != 1) exit 1 }
' tools/cadence/cadence.c >"$d/raster.c"
${CC:-cc} -std=c11 -O2 -Itools/cadence "$d/raster.c" -o "$d/reference" -lz -ldl
"$d/reference" "$CORE" sf.sfc attract "$d/boot.csv" "$d" >"$d/reference.log"
cmp "$ref" "$d/boot.csv"
grep '^raster,' "$d/reference.log" >"$d/raster.csv"

make -s -f tools/host/core.mk -f - D="$d" phase <<'MAKE'
.PHONY: phase
phase:
	$(CC) $(FLAGS) -O1 -c tools/cadence/irq/phase.c -o $(D)/phase.o
	$(CXX) $(D)/phase.o $(OUT)/tools/host/main.o $(GSU) $(RUNTIME) $(GUEST) -lz -o $(D)/phase
MAKE
export SF_TICKS=${SF_TICKS:-2400} SF_START=0 SF_INTERVAL=1 SF_CAPTURE=0
build/host/probe >"$d/control.log"
"$d/phase" >"$d/ticks.log" 2>"$d/events.csv" || { tail -n 10 "$d/events.csv" >&2; exit 1; }
cmp "$d/control.log" "$d/ticks.log"
window=$(awk -v windowOnly=1 -f tools/cadence/intro-progress.awk "$ref" "$d/ticks.log")
set -- $window
echo "Reference replay and all $SF_TICKS host ticks matched their uninstrumented traces."
awk -v first="$1" -v last="$3" -v details="${SF_DETAILS:-0}" -f "$base/phase.awk" \
    "$ref" "$d/raster.csv" "$d/ticks.log" "$d/events.csv"
