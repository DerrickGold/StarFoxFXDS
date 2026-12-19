#!/bin/sh
set -e
if [ ! . -ef "$(dirname "$0")/.." ]; then
    echo "Use make from the StarFoxDS root." >&2
    exit 2
fi
case "$1" in
    regen|debug|release) mode=$1 ;;
    *) exit 2 ;;
esac
case "$JOBS" in ''|0*|*[!0-9]*) echo "JOBS must be a positive integer." >&2; exit 2 ;; esac
case "$GUEST_OPT" in O1|O2|O3) ;; *) echo "Expected GUEST_OPT=O1, O2 or O3." >&2; exit 2 ;; esac
case "$CAMERA_PROBE:$mode:$POLYGONS" in
    0:*|1:debug:1) ;;
    *) echo "CAMERA_PROBE=1 requires make debug with POLYGONS=1." >&2; exit 2 ;;
esac
# GPU3D=1 leaves the whole polygon program out, and the hook with it.
if [ "${GPU3D:-0}" = 1 ]; then
    POLYGONS=0
    if [ "$CAMERA_PROBE" = 1 ]; then echo "CAMERA_PROBE=1 requires GPU3D=0." >&2; exit 2; fi
fi
case "$POLYGONS" in 0|1) ;; *) echo "POLYGONS must be 0 or 1." >&2; exit 2 ;; esac
# Diagnostic upper bounds for a GPU handoff. GPU_BOUND=1: the polygon hook
# keeps its walker, instruction count and registers but writes no pixels.
# GPU_BOUND=2 also leaves VRAM stale for uploads from the Super FX picture
# area. Guest VRAM and RPIX can differ. Never a correct image or a release.
case "${GPU_BOUND:-0}:$mode:$POLYGONS" in
    0:*|[12]:debug:1|[12]:regen:1) ;;
    *) echo "GPU_BOUND=1 or 2 requires make debug with POLYGONS=1." >&2; exit 2 ;;
esac
case "$CLOCKS:$CLIP_HEIGHT" in [01]:[01]) ;; *) echo "Expected CLOCKS=0 or 1 and CLIP_HEIGHT=0 or 1." >&2; exit 2 ;; esac
case "$CLOCK_LOOPS:$CLOCK_WINDOWS" in 0:0|1:0|1:1) ;; *) echo "CLOCK_WINDOWS=1 needs CLOCK_LOOPS=1." >&2; exit 2 ;; esac
case "$CLOCKS:$CLOCK_LOOPS" in 0:0|1:0|1:1) ;; *) echo "CLOCK_LOOPS=1 needs CLOCKS=1." >&2; exit 2 ;; esac
# Coarse CPU timing (port/schedule.h): checkpoint tokens carry a constant
# block cost, and only blocks that may touch a device settle the clock.
case "${COARSE:-0}:$CLOCKS:$CLOCK_WINDOWS" in 0:*|1:1:0) ;; *) echo "COARSE=1 needs CLOCKS=1 and CLOCK_WINDOWS=0." >&2; exit 2 ;; esac
case "$GSU_MATH" in 0|1) ;; *) echo "Expected GSU_MATH=0 or 1." >&2; exit 2 ;; esac
case "$GSU_LAYOUT:$HDMA_STABLE" in [01]:[01]) ;; *) echo "Expected GSU_LAYOUT=0 or 1 and HDMA_STABLE=0 or 1." >&2; exit 2 ;; esac
case "$FIT" in 0|1) ;; *) echo "FIT must be 0 or 1." >&2; exit 2 ;; esac
# GPU3D prototype: the native renderer and the DS 3D layer replace the
# Super FX shape renderer from the Corneria flight on. The oracle pace
# replays durations recorded by tools/gpu3d/dev.sh and never ships.
case "${GPU3D:-0}:${GPU3D_PACE:-model}:$mode" in
    0:*|1:model:*|1:oracle:debug|1:oracle:regen) ;;
    *) echo "Expected GPU3D=0 or 1 and GPU3D_PACE=model, or oracle with make debug." >&2; exit 2 ;;
esac
# AUDIO_STATS=1 (make debug, measurement only): sample cache and ARM7
# load counters in the shared header (SNESDS_ARM7_PCM_STATS).
case "${GPU3D_TEXTURES:-1}" in
    0|1) ;;
    *) echo "Expected GPU3D_TEXTURES=0 or 1." >&2; exit 2 ;;
esac
case "${AUDIO_STATS:-0}:$mode" in
    0:*|1:debug|1:regen) ;;
    *) echo "AUDIO_STATS=1 is a measurement option for make debug." >&2; exit 2 ;;
esac
gpu3d_oracle=0
if [ "${GPU3D:-0}" = 1 ] && [ "${GPU3D_PACE:-model}" = oracle ]; then
    gpu3d_oracle=1
    test -s build/gpu3d/pace.csv || {
        echo "GPU3D_PACE=oracle needs build/gpu3d/pace.csv from sh tools/gpu3d/dev.sh." >&2
        exit 1
    }
fi
# Native object contact checks (port/contact.h). The hook goes into a
# private copy of the bank cfgs, so CONTACT=0 generates the same code.
# The native code charges the clock model, so it needs CLOCKS=1.
case "${CONTACT:-0}:${CLOCKS:-0}" in
    0:*|1:1) ;;
    *) echo "Expected CONTACT=0, or CONTACT=1 with CLOCKS=1." >&2; exit 2 ;;
esac
# Native SPC sound uploads (port/upload.h). The hook goes into a private
# copy of the bank cfgs, so UPLOAD=0 generates the same code. The native
# code charges the clock model, so it needs CLOCKS=1.
case "${UPLOAD:-0}:${CLOCKS:-0}" in
    0:*|1:1) ;;
    *) echo "Expected UPLOAD=0, or UPLOAD=1 with CLOCKS=1." >&2; exit 2 ;;
esac
# Present on change (snesrecomp-nds SNESDS_PRESENT_ON_CHANGE): a scanout that
# shows nothing new is not converted or published, and guest frames are
# capped at the SNES rate. DS-only: the host replays are unchanged.
case "${PRESENT:-0}" in 0|1) ;; *) echo "Expected PRESENT=0 or 1." >&2; exit 2 ;; esac
# Background tilt (snesrecomp-nds SNESDS_VIDEO_MODE2_TILT): DS only as well.
case "${TILT:-0}" in 0|1) ;; *) echo "Expected TILT=0 or 1." >&2; exit 2 ;; esac
# Native passes over the list of live objects (port/objects.h). Like CONTACT:
# hooks in a private copy of the bank cfgs, time charged to the clock model.
case "${OBJECTS:-0}:${CLOCKS:-0}" in
    0:*|1:1) ;;
    *) echo "Expected OBJECTS=0, or OBJECTS=1 with CLOCKS=1." >&2; exit 2 ;;
esac
# Check the presentation settings before generating any code or building ARM7.
if [ "${GLIDE:-0}" != 0 ]; then
    case "$GLIDE:${GPU3D:-0}:${TILT:-0}:${OBJECTS:-0}:${PRESENT:-0}" in
        [12]:1:1:1:1) ;;
        *) echo 'GLIDE=1 or 2 needs GPU3D=1, TILT=1, OBJECTS=1 and PRESENT=1.' >&2; exit 2 ;;
    esac
fi
case "${MENU:-0}:${LIMIT:-0}:${GPU3D:-0}" in
    0:0:*|[01]:1[0-9]:1|[01]:20:1) ;;
    *) echo 'MENU=1 needs GPU3D=1 and LIMIT=10 to 20. With MENU=0, LIMIT=0 means no limit.' >&2; exit 2 ;;
esac
if [ "${GPU3D_PACE:-model}" = oracle ] && [ "${LIMIT:-0}" != 0 ]; then
    echo "GPU3D_PACE=oracle requires MENU=0 and LIMIT=0 to preserve the recorded timings." >&2
    exit 2
fi
case "${DISCOVERY:-0}" in
    0|1) ;;
    *) echo "Expected DISCOVERY=0 or 1." >&2; exit 2 ;;
esac
if [ ! -f snesrecomp-nds/tools/env.sh ] || [ ! -f snesrecomp-go/go.mod ]; then
    echo "Initialize the pinned dependencies with git submodule update --init --recursive." >&2
    exit 1
fi
. tools/env.sh
if [ ! -f "$ROM" ] || [ "$(shasum -a 256 <"$ROM" | cut -d ' ' -f1)" != 82e39dfbb3e4fe5c28044e80878392070c618b298dd5a267e5ea53c8f72cc548 ]; then
    echo "Set ROM to a headerless Star Fox US revision 2 dump." >&2
    exit 1
fi

mkdir -p build/tools build/gsu
tmp=$(mktemp -d "$PWD/build/.nds-tmp/work.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' INT TERM HUP
unset SF_CFG_DIR
if [ "${DISCOVERY:-0}" = 1 ] || [ "${CONTACT:-0}" = 1 ] || [ "${UPLOAD:-0}" = 1 ] ||
   [ "${OBJECTS:-0}" = 1 ]; then
    mkdir "$tmp/cfg"
    cp recomp/bank*.cfg recomp/compact-code.json recomp/compact-hot-pcs.txt "$tmp/cfg/"
    export SF_CFG_DIR="$tmp/cfg"
fi
if [ "${DISCOVERY:-0}" = 1 ]; then
    # Exclude only the explicitly marked manual command and coverage lists.
    # Leave the checked-in configuration usable by the default compiler.
    for file in recomp/bank*.cfg; do
        awk '
            /^# BEGIN manual discovery roots$/ { if (skip) exit 1; skip=1; next }
            /^# END manual discovery roots$/ { if (!skip) exit 1; skip=0; next }
            !skip
            END { if (skip) exit 1 }
        ' "$file" >"$tmp/cfg/${file##*/}"
    done
    for file in recomp/discovery/bank*.cfg; do
        cat "$file" >>"$tmp/cfg/${file##*/}"
    done
fi
if [ "${CONTACT:-0}" = 1 ]; then
    printf '%s\n' '' '# CONTACT=1: native object contact checks (port/contact.h).' \
        'func ContactEntry 4FAD entry_mx:1,0' \
        'hle_func_if 4FAD SfContactEntry SfContactEntryReady source entry=standalone' \
        >>"$tmp/cfg/bank7e.cfg"
fi
if [ "${UPLOAD:-0}" = 1 ]; then
    printf '%s\n' '' '# UPLOAD=1: native SPC sound uploads (port/upload.h).' \
        'func SpcUpload B109 entry_mx:0,0' \
        'hle_func_if B109 SfSpcUpload SfSpcUploadReady source entry=standalone' \
        >>"$tmp/cfg/bank03.cfg"
fi
if [ "${OBJECTS:-0}" = 1 ]; then
    printf '%s\n' '' '# OBJECTS=1: native passes over the live objects (port/objects.h).' \
        'func ObjectDraw F58F entry_mx:1,0' \
        'hle_func_if F58F SfObDraw SfObDrawReady source entry=standalone' \
        'func ObjectAfter F4FF entry_mx:1,0' \
        'hle_func_if F4FF SfObAfter SfObAfterReady source entry=standalone' \
        >>"$tmp/cfg/bank02.cfg"
    printf '%s\n' '' '# OBJECTS=1: native passes over the live objects (port/objects.h).' \
        'func ObjectSound B3D2 entry_mx:1,0' \
        'hle_func_if B3D2 SfObSound SfObSoundReady source entry=standalone' \
        'func ObjectSoundTarget B449 entry_mx:0,0' \
        'func ObjectSoundOwn B4CD entry_mx:0,0' \
        'func ObjectFlyby B350 entry_mx:1,0' \
        'hle_func_if B350 SfObFlyby SfObFlybyReady source entry=standalone' \
        'func ObjectFlybyStart B39B entry_mx:0,0' \
        >>"$tmp/cfg/bank03.cfg"
    printf '%s\n' '' '# OBJECTS=1: native passes over the live objects (port/objects.h).' \
        'func ObjectTable C03D entry_mx:1,0' \
        'hle_func_if C03D SfObTable SfObTableReady source entry=standalone' \
        >>"$tmp/cfg/bank1f.cfg"
fi
log="$PWD/build/build.log"
: >"$log"
stage() { printf '%s\n' "$*"; printf '\n%s\n' "$*" >>"$log"; }
run() {
    "$@" >>"$log" 2>&1 || {
        tail -n 18 "$log" >&2
        echo "Failed running $1. Details in $log" >&2
        exit 1
    }
}

stage "CLOCKS=$CLOCKS COARSE=$COARSE GPU3D=$GPU3D PRESENT=$PRESENT TILT=${TILT:-0} GLIDE=${GLIDE:-0} MENU=${MENU:-0} LIMIT=${LIMIT:-0} CONTACT=$CONTACT UPLOAD=$UPLOAD OBJECTS=${OBJECTS:-0} DISCOVERY=$DISCOVERY"
stage "Translating Super FX code"
run go -C snesrecomp-go build -o "$PWD/build/tools/v2regen" ./cmd/v2regen
set --
if [ "$POLYGONS" = 1 ]; then set -- --hook 01:a681; fi
# Read-only capture of the source array and index stream. All guest
# instructions, including the ordinary polygon handler, still run.
if [ "$CAMERA_PROBE" = 1 ]; then
    set -- "$@" --hook 01:8a4b --hook 01:8d7e --hook 01:8de4
fi
# GPU3D=1 draws the shapes ($01:AC1D and $01:840A, port/gpu3d.h), the map's
# planets and pictures ($01:B807, $01:CBF6 and $01:CC59, port/planet.h) and
# the outlines of the scene wipe ($01:D68B, port/wipe.h) natively, and
# clears the picture ($01:B0CB and $01:B0E2, port/picture.h).
# Translate every other launch of the Super FX.
if [ "${GPU3D:-0}" = 1 ]; then
    run build/tools/v2regen gsu --rom "$ROM" --out /dev/null --report "$tmp/launches.json"
    entries=$(sed -n '/"entries"/,/]/s/^ *\([0-9][0-9]*\),*$/\1/p' "$tmp/launches.json")
    left=0
    for entry in $entries; do
        case $entry in
            99338|109597|110795|110818|112647|117750|117849|120459) left=$((left + 1)) ;;
            *) set -- "$@" --entry "$(printf '%02x:%04x' $((entry / 65536)) $((entry % 65536)))" ;;
        esac
    done
    if [ $left != 8 ]; then echo "The Super FX launches that the port replaces were not all found in $ROM." >&2; exit 1; fi
fi
case "${GSU_CLUSTERS:-0}" in
    0) ;;
    1) set -- "$@" --experimental-page-clusters ;;
    *) echo "Expected GSU_CLUSTERS=0 or 1." >&2; exit 2 ;;
esac
if [ "$GSU_MATH" = 1 ]; then set -- "$@" --experimental-math; fi
case "${GSU_GUARDED:-0}" in
    0) ;;
    1) set -- "$@" --experimental-guarded-loops ;;
    *) echo "Expected GSU_GUARDED=0 or 1." >&2; exit 2 ;;
esac
if [ "$GSU_LAYOUT" = 1 ]; then set -- "$@" --experimental-region-layout; fi
case "${GSU_BRANCHES:-0}" in
    0) ;;
    1) set -- "$@" --experimental-paired-branches ;;
    *) echo "Expected GSU_BRANCHES=0 or 1." >&2; exit 2 ;;
esac
case "${GSU_MASKS:-0}" in
    0) ;;
    1) set -- "$@" --experimental-mask-loops ;;
    *) echo "Expected GSU_MASKS=0 or 1." >&2; exit 2 ;;
esac
case "${GSU_CYCLES:-0}" in
    0) ;;
    1) set -- "$@" --experimental-loop-components ;;
    *) echo "Expected GSU_CYCLES=0 or 1." >&2; exit 2 ;;
esac
case "${GSU_EDGE_LOCALS:-0}" in
    0) ;;
    1) set -- "$@" --experimental-edge-locals ;;
    *) echo "Expected GSU_EDGE_LOCALS=0 or 1." >&2; exit 2 ;;
esac
run build/tools/v2regen gsu --rom "$ROM" --out "$tmp/program.c" --report build/gsu/program.json "$@"
# Keep the large GSU object across changes to CPU entry points and bank splits.
if ! cmp -s "$tmp/program.c" build/gsu/program.c; then
    mv "$tmp/program.c" build/gsu/program.c
fi
unset SNESDS_FIT_REPORT
if [ "$FIT" = 1 ]; then
    mkdir -p build/fit
    export SNESDS_FIT_REPORT=build/fit/program.json
fi

# fit can call this again with the layout flags derived from the trial
# report and ELF. Use a fresh output set and the same core dependencies.
build_core() {
    stage "Generating compact 65C816 code ($GUEST_OPT, fit $FIT)"
    gen=$(mktemp -d "$tmp/gen.XXXXXXXX")
    if [ "$FIT" = 1 ]; then
        set -- --program-report "$SNESDS_FIT_REPORT" "$@"
    fi
    if [ "$CLOCKS" = 1 ]; then
        set -- --clock-hints --clock-header "$gen/sf_clocks.h" "$@"
    fi
    if [ "${COARSE:-0}" = 1 ]; then set -- --clock-coarse "$@"; fi
    run sh tools/regen.sh "$gen" "$@"
    if [ "${DISCOVERY:-0}" = 1 ]; then
        run awk -f tools/check-discovery.awk recomp/bank*.cfg \
            recomp/static-callbacks.txt "$gen/dispatch_v2.c"
    fi
    # The scheduler, generated heads and runtime must agree on the checkpoint
    # ABI. The header dependencies also invalidate objects when switching back.
    echo "#define SNESRECOMP_SPARSE_DISPATCH ${DISCOVERY:-0}" >"$gen/sf_dispatch.h"
    cat >"$gen/sf_timing.h" <<EOF
#define SF_CLOCKS $CLOCKS
#define SNESRECOMP_NESTED_BLOCK_OBSERVER $CLOCKS
#define SNESRECOMP_BLOCK_CLOCK_HINTS $CLOCKS
#define SNESRECOMP_BLOCK_CLOCK_INLINE $CLOCKS
#define SNESRECOMP_BLOCK_CLOCK_LOOPS $CLOCK_LOOPS
#undef SNESRECOMP_BLOCK_CLOCK_WINDOWS
#define SNESRECOMP_BLOCK_CLOCK_WINDOWS $CLOCK_WINDOWS
#define SNESRECOMP_HDMA_CLOCKS $CLOCKS
#undef SNESRECOMP_HDMA_STABLE_SPANS
#define SNESRECOMP_HDMA_STABLE_SPANS $HDMA_STABLE
#define SNESRECOMP_GSU_CLIP_PLOT_HEIGHT $CLIP_HEIGHT
EOF
    if [ "${COARSE:-0}" = 1 ]; then echo "#define SF_COARSE 1" >>"$gen/sf_timing.h"; fi
    # The host probe and both DS cartridges must agree on the selected entry.
    echo "#define SF_POLYGONS $POLYGONS" >"$gen/sf_draw.h"
    echo "#define SF_CAMERA_PROBE $CAMERA_PROBE" >>"$gen/sf_draw.h"
    echo "#define SF_GPU_BOUND ${GPU_BOUND:-0}" >>"$gen/sf_draw.h"
    if [ "${GPU3D:-0}" = 1 ]; then
        echo "#define SF_GPU3D 1" >>"$gen/sf_draw.h"
        echo "#define SF_GPU3D_ORACLE $gpu3d_oracle" >>"$gen/sf_draw.h"
    fi
    if [ "$gpu3d_oracle" = 1 ]; then
        sh tools/gpu3d/oracle.sh build/gpu3d/pace.csv >"$gen/sf_gpu3d_oracle.h"
    fi
    if [ "${CONTACT:-0}" = 1 ]; then
        echo "#define SF_CONTACT 1" >>"$gen/sf_draw.h"
    fi
    if [ "${GPU_BOUND:-0}" = 2 ]; then
        echo "#define SNESRECOMP_DIAG_SKIP_GSU_VRAM_DMA 1" >>"$gen/sf_draw.h"
    fi
    echo "#define SF_UPLOAD ${UPLOAD:-0}" >>"$gen/sf_draw.h"
    if [ "${OBJECTS:-0}" = 1 ]; then
        echo "#define SF_OBJECTS 1" >>"$gen/sf_draw.h"
    fi
    # Replace the generated set atomically at the file level and remove stale
    # translation units. Make's dependency files track generated headers.
    mkdir -p build/gen
    for f in build/gen/*; do
        if [ -f "$f" ] && [ ! -f "$gen/${f##*/}" ]; then
            rm -f "$f" "$SNESDS_CORE_LIB"
        fi
    done
    for f in "$gen/"*; do
        if ! cmp -s "$f" "build/gen/${f##*/}"; then mv "$f" build/gen/; fi
    done
    grep -E ' banks, .* variants,|unresolved indirect sites|STUB LINT' "$log" | tail -3 || true
    if [ "$mode" != regen ]; then run make -f tools/core.mk -j"$JOBS"; fi
}
if [ "$mode" = regen ]; then build_core; exit 0; fi

# GPU3D=1 also lends VRAM bank D to the 3D engine as texture memory and
# bank G as texture palettes (SNESDS_3D_TEXTURES); the ARM7 sample cache
# keeps bank C. The ARM7 build reads the same flags. GPU3D_TEXTURES=0
# keeps both banks as before, without any textured object.
if [ "${GPU3D:-0}" = 1 ] && [ "${GPU3D_TEXTURES:-1}" = 1 ]; then export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_3D_TEXTURES=1"; fi
# The only $2143 poll ($02:8EB9) compares against the last command
# ($1F51) and retries next tick on mismatch. ARM7 can verify a direct
# echo of that write. Keep $2140 synchronous because it resends on mismatch.
export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_RELAXED_PORTS=1 -DSNESDS_EARLY_ECHO_MASK=0x08"
if [ "${AUDIO_STATS:-0}" = 1 ]; then export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_ARM7_PCM_STATS=1"; fi
stage "Compiling the stock ARM9 core and ARM7 audio"
run go -C "$SNESDS_ROOT" build -o "$SNESDS_TOOL" ./cmd/snesds
run sh "$SNESDS_ROOT/tools/build_arm7.sh"
# The optional clock index shares the stock memory budget with general
# ROM pages. Keep the same audio ring, GSU RAM and stack allocations.
if [ "${GPU3D:-0}" = 1 ]; then export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_3D_LAYER=1"; fi
if [ "${GLIDE:-0}" != 0 ]; then
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_3D_REFRESH=1"
    export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_GLIDE=1 -DSF_GLIDE_START=$((GLIDE % 2))"
fi
if [ "${MENU:-0}" = 1 ]; then
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_TOUCH_MENU=1"
    export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_MENU=1"
fi
export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_LIMIT=${LIMIT:-0}"
if [ "${TILT:-0}" = 1 ]; then export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_VIDEO_MODE2_TILT=1"; fi
if [ "${PRESENT:-0}" = 1 ]; then
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_PRESENT_ON_CHANGE=1 -DSNESDS_PRESENT_DEFER_VRAM=3"
    export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_PRESENT=1"
fi
if [ "$CLOCKS" = 1 ]; then
    export SNESDS_CFLAGS="$SNESDS_CFLAGS -DSNESDS_STOCK_RASTER_RESERVE=1"
    if [ -z "${SNESDS_NO_ITCM:-}" ]; then
        export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_CLOCK_ITCM=1"
    fi
fi
# Stage warp for test cartridges (port/warp.h, tools/warp.sh). Off until patched.
if [ "$mode" = debug ]; then export SNESDS_PORT_DEFS="${SNESDS_PORT_DEFS:-} -DSF_WARP=1"; fi
stage "Linking the 4 MiB ARM9 image"
. "$SNESDS_ROOT/tools/fit_arm9.sh"
snesds_fit_arm9 build_core
run "$SNESDS_TOOL" check-separation "$SNESDS_ROOT" build/game/snesds \
    build/game/port:build/core/gen:build/core/gsu build/core/runtime '[Ss]tar[ _-]?[Ff]ox'
arm-none-eabi-size build/game/game.elf build/arm7-stock/arm7.elf
mkdir "$tmp/nitrofs"
echo 'StarFoxDS' >"$tmp/nitrofs/port.txt"
if [ "$mode" = debug ]; then
    stage "Packaging the private cartridge with embedded ROM"
    cp "$ROM" "$tmp/nitrofs/rom.sfc"
else
    stage "Packaging for external sf.sfc on DLDI"
fi
run sh "$SNESDS_ROOT/tools/pack_cartridge.sh" "$tmp/game.nds" \
    build/game/game.elf build/arm7-stock/arm7.elf "$tmp/nitrofs"
mkdir -p "build/$mode"
mv "$tmp/game.nds" "build/$mode/StarFoxDS.nds"
echo "Built build/$mode/StarFoxDS.nds"
