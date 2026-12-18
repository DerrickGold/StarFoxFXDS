#!/bin/sh
# Host-only GPU3D development probe (tools/gpu3d/dev.h). Run from the game
# root after make debug, sh tools/host/check.sh and sh tools/host/corneria.sh.
# The guest runs unchanged: the host log must equal build/host/corneria.log.
#   SF_GPU3D_DUMP=1100,1150   launch ordinals to dump into build/gpu3d/dev
#   SF_GPU3D_NATIVE=1         also run the native renderer on those launches
#   SF_GPU3D_ROUTE=campaign   replay tools/host/campaign.sh's route instead
#                             (needs build/host/campaign.log); the CSVs then
#                             start with campaign-
# Always writes build/gpu3d/pace.csv (per-launch retired instructions).
set -eu
cd "$(dirname "$0")/../.."
route=${SF_GPU3D_ROUTE:-corneria}
case "$route" in
    corneria) flag=-DSF_CORNERIA=1 out=build/gpu3d/ ;;
    campaign) flag=-DSF_CAMPAIGN=1 out=build/gpu3d/campaign- ;;
    *) echo 'SF_GPU3D_ROUTE must be corneria or campaign.' >&2; exit 2 ;;
esac
test -s "build/host/$route.log" && test -s build/host/port/game.o || {
    echo "Run make debug, sh tools/host/check.sh and sh tools/host/$route.sh first." >&2
    exit 1
}
d=$(mktemp -d build/host/gpu3d.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
extra=
if [ "${SF_GPU3D_NATIVE:-0}" = 1 ]; then extra="-DSF_GPU3D_NATIVE=1"; fi
make -s -j"${JOBS:-6}" -f tools/host/core.mk
make -s -f tools/host/core.mk -f - D="$d" EXTRA="$extra $flag" probe <<'MAKE'
.PHONY: probe
probe:
	$(CC) $(FLAGS) $(EXTRA) -DSF_GPU3D_DEV=1 -c tools/host/main.c -o $(D)/main.o
	$(CC) $(FLAGS) -Dsr_gsu_step=sf_board_step -include build/gen/sf_timing.h -c $(RT)/src/snes/gsu.c -o $(D)/board.o
	$(CXX) $(filter-out $(OUT)/src/snes/gsu.o,$(RUNTIME)) $(OUT)/port/game.o $(D)/main.o $(D)/board.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE
mkdir -p build/gpu3d/dev
ticks=$(grep -c '^tick=' "build/host/$route.log")
# SF_GPU3D_CONTEXT=1 adds build/gpu3d/context.csv (screen setup per launch)
# and SF_PPU_REPORT=1 per-tick BG1 lines; the full log is build/gpu3d/dev.log.
ctx=
if [ "${SF_GPU3D_CONTEXT:-0}" = 1 ]; then ctx=${out}context.csv; fi
# SF_GPU3D_NATIVE=1 also writes ${out}textures.csv: every textured face
# and billboard the native renderer met (tools/gpu3d/dev.h).
tex=
if [ "${SF_GPU3D_NATIVE:-0}" = 1 ]; then tex=${out}textures.csv; fi
SF_GPU3D_PACE=${out}pace.csv SF_GPU3D_DIR=build/gpu3d/dev SF_GPU3D_SCENE=${out}scene.csv \
SF_GPU3D_CONTEXT=$ctx SF_GPU3D_TEXLOG=$tex SF_TICKS=$ticks SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 "$d/probe" >"$d/log" 2>&1 || {
    tail -5 "$d/log" >&2; exit 1
}
grep '^bisect' "$d/log" >&2 || :
cp "$d/log" ${out}dev.log
grep -v '^bisect\|^ppu ' "$d/log" >"$d/log2"
cmp "build/host/$route.log" "$d/log2"
echo "Host log identical over $ticks ticks; $(($(wc -l <${out}pace.csv) - 1)) renderer launches in ${out}pace.csv"
