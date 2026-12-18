#!/bin/sh
# For the installed ARM9 ELF, print the step entry, SrGsu instance, byte
# offsets of pc/starting/sfr, and GO mask. Regenerate after every link.
set -eu
cd "$(dirname "$0")/../.."
elf=build/game/game.elf
test -s "$elf" || { echo 'Missing build/game/game.elf' >&2; exit 1; }
export CLOCKS=1 CLIP_HEIGHT=1
. tools/env.sh

d=$(mktemp -d build/gsu-probe.XXXXXXXX)
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM
# Encode constants as symbol sizes. Cross-compile only the layout probe,
# using the same ARM ABI and runtime headers as the board object.
arm-none-eabi-gcc -mcpu=arm946e-s+nofp -marm -std=gnu11 \
    -specs="$BLOCKSDS/sys/crts/ds_arm9.specs" $SNESDS_RUNTIME_DEFS \
    -I"$SNESDS_ROOT/include" -I"$SNESDS_RUNTIME/include" \
    -x c -c -o "$d/layout.o" - <<'C'
#include <stddef.h>
#include "snesrecomp/gsu.h"
_Static_assert(sizeof(((SrGsu *)0)->pc) == 4 &&
               sizeof(((SrGsu *)0)->starting) == 1 &&
               sizeof(((SrGsu *)0)->sfr) == 2, "unsupported probe fields");
char probe_pc[1 + offsetof(SrGsu, pc)];
char probe_starting[1 + offsetof(SrGsu, starting)];
char probe_sfr[1 + offsetof(SrGsu, sfr)];
char probe_go[SR_GSU_GO];
char probe_size[sizeof(SrGsu)];
C

# The game passes &gsu to sr_gsu_step. The symbol board is a descriptor
# containing this pointer, and g_sf is a separate telemetry snapshot.
arm-none-eabi-nm -S -t d "$elf" >"$d/elf"
arm-none-eabi-nm -S -t d "$d/layout.o" >"$d/layout"
awk '
    NR==FNR {
        if ($4=="sr_gsu_step" && $3=="T") { entry=$1; steps++ }
        if ($4=="gsu" && $3=="b") { board=$1; size=$2; boards++ }
        next
    }
    $4~/^probe_/ { field[$4]=$2+0 }
    END {
        if (steps!=1 || boards!=1 || size+0!=field["probe_size"] ||
            !field["probe_pc"] || !field["probe_starting"] ||
            !field["probe_sfr"] || !field["probe_go"]) exit 1
        printf "0x%08x 0x%08x %d %d %d %d\n",entry,board,field["probe_pc"]-1,
            field["probe_starting"]-1,field["probe_sfr"]-1,field["probe_go"]
    }
' "$d/elf" "$d/layout" || { echo 'Missing or mismatched ARM9 GSU symbols' >&2; exit 1; }
