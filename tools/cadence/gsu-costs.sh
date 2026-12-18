#!/bin/sh
# Per-case costs from the existing ARM9 profile. No change to either DS CPU.
set -eu
cd "$(dirname "$0")/../.."
profile=${1:?provide a profile directory from PROFILE=1}
export CLOCKS=1 CLIP_HEIGHT=1
. tools/env.sh
d=$(mktemp -d build/measure/gsu-lines.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
for f in sites profile; do
    if test -s "$profile/$f.csv"; then
        cp "$profile/$f.csv" "$d/$f"
    else
        gzip -dc "$profile/$f.csv.gz" >"$d/$f"
    fi
done
make -s -f tools/core.mk -f - D="$d" line-data <<'MAKE'
.PHONY: line-data
line-data: ISA := -marm -Os
line-data:
	$(CC) $(FLAGS) -std=gnu11 -g1 -c build/gsu/program.c -o $(D)/program.o
MAKE
# A new compiler, headers or different debug optimization could change
# instruction locations. Compare the whole disassembly with relocations.
arm-none-eabi-objdump -dr "$d/program.o" | sed '1,3d' >"$d/debug"
arm-none-eabi-objdump -dr build/core/gsu/program.o | sed '1,3d' >"$d/original"
test -s "$d/original"
cmp "$d/debug" "$d/original" >&2
arm-none-eabi-nm -n -S build/game/game.elf >"$d/nm"
arm-none-eabi-objdump -dl --inlines "$d/program.o" >"$d/line"
arm-none-eabi-objdump -d build/game/game.elf >"$d/bin"
awk -f tools/cadence/gsu-costs.awk "$d/nm" build/gsu/program.c "$d/line" "$d/bin" "$d/profile" "$d/sites" >"$d/rows"
head -1 "$d/rows"
tail -n +2 "$d/rows" | LC_ALL=C sort -t, -k4,4nr -k1,1 -k2,2
