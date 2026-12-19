# Source only from the game root. Use the pinned compiler and DS runtime.
export GOWORK=off SNESDS_ROOT=snesrecomp-nds SNESDS_RUNTIME=snesrecomp-go/runtime
export SNESDS_STOCK_RAM=1 SNESDS_ROM_PAGING=1 SNESDS_ROM_SHADOW=0
export SNESDS_SPC_BATCHING=upload
export SNESDS_ARM7_LOCAL_IRQ=1
# Stop upload polling at the first observable SPC output. Playback uses
# ordinary lockstep, and the boot ROM has its own checked byte path.
case "${FAST_BOOT:-1}" in
    1) upload="-DSNESDS_ARM7_IPL_HANDSHAKE=2 -DSNESDS_ARM7_UPLOAD_VRAM=1" ;;
    0) upload="-DSNESDS_ARM7_IPL_HANDSHAKE=1" ;;
    *) echo 'FAST_BOOT must be 0 or 1.' >&2; exit 2 ;;
esac
export SNESDS_ARM7_CFLAGS="$upload -DSNESDS_ARM7_PACKET_BURST=1 -DSNESDS_ARM7_INPUT_LINE=224 -DSNESDS_DSP_FILTER_PCM=1 -DSNESDS_ARM7_LOCAL_BRR=1"
. "$SNESDS_ROOT/tools/env.sh"

export SNESDS_TOOL="$PWD/build/tools/snesds"
export SNESDS_CORE_LIB=build/core/libgame.a
export SNESDS_PORT_DIR=port SNESDS_PORT_INC="-Ibuild/gen -Iport"
if [ "${GPU3D:-0}" = 1 ]; then superfx=port/itcm.txt; else superfx="$SNESDS_ROOT/itcm_superfx.txt"; fi
export SNESDS_ITCM_LIST="$SNESDS_ROOT/itcm_runtime.txt,$SNESDS_ROOT/itcm_compact.txt,$superfx"
# The execution_checkpoint scheduler needs the full block callback. Keep it
# enabled independently of CPU trace recording and generated function names.
export SNESDS_RUNTIME_DEFS="$SNESDS_RUNTIME_DEFS \
    -DSNESRECOMP_SPARSE_DISPATCH=${DISCOVERY:-0} -DSNESRECOMP_COMPACT_SHIPPING=1 -DSNESRECOMP_FAST_BUS=2 -DSNESRECOMP_SUPERFX=1 -DSNESRECOMP_GSU_ALIGNED_RAM=1 \
    -DSNESRECOMP_BLOCK_TRACE_MODE=SNESRECOMP_BLOCK_TRACE_FULL -DSNESRECOMP_BLOCK_TRACE_AUX=0 \
    -DSNESRECOMP_BLOCK_CLOCK_HINTS=$CLOCKS -DSNESRECOMP_BLOCK_CLOCK_INLINE=$CLOCKS \
    -DSNESRECOMP_BLOCK_CLOCK_LOOPS=${CLOCK_LOOPS:-0} \
    -DSNESDS_FAST_RESIDENT=1 -DSNESRECOMP_FAST_WRAM_CALLS=1 \
    -DSNESDS_SPLIT_ROM_HITS=1 -DSNESRECOMP_PPU_HARDWARE_ONLY=1"
# Keep one index entry per ROM page. Raster storage reduces the primary
# cache on the clocked path. Smaller pages avoid fetching unused neighbors.
secondary=0
page_bytes=8192
if [ "$CLOCKS" = 1 ]; then
    secondary=16384
    page_bytes=4096
fi
rom_pages=$((1048576 / page_bytes))
export SNESDS_CFLAGS="-DSNESDS_SCANOUT_ITCM=1 -DSNESDS_DTCM_ROM_INDEX=$rom_pages -DSNESDS_ROM_PAGE_BYTES=$page_bytes \
    -DSNESDS_ARM7_LOCAL_IRQ=$SNESDS_ARM7_LOCAL_IRQ -DSNESDS_DSP_MIX_GUARD=1 \
    -DSNESDS_LTO_ITCM=1 -DSNESDS_RASTER_ROW_INDEX=1 -DSNESDS_SCANOUT_SPANS=1 \
    -DSNESDS_STOCK_ROM_CACHE2_SIZE=$secondary -DSNESDS_VIDEO_MODE0=1 -DSNESDS_VIDEO_MODE2=1 -DSNESDS_VIDEO_MODE3=1 \
    -DSNESDS_VIDEO_SPARSE_UPDATES=1"
export SNESDS_BANNER_TITLE='Star Fox DS;Experimental Super FX port'
