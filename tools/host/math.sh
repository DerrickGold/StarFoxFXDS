#!/bin/sh
# Compare one Super FX pass at a time. Neither temporary program enters
# the measured image. Verify the copy to rule out changed layout switches.
set -eu
cd "$(dirname "$0")/../.."
case ${SF_WORK_PASS:-math} in
    math) option=experimental-math; guarded=0 ;;
    guarded) option=experimental-guarded-loops; guarded=1 ;;
    *) echo 'Set SF_WORK_PASS to math or guarded.' >&2; exit 2 ;;
esac
if ! grep -qs '^#define SF_CLOCKS 1$' build/gen/sf_timing.h ||
    ! test -s build/host/intro.log || ! test -s build/host/corneria.log; then
    echo "Run a clocked debug build with --$option and both host checks first." >&2
    exit 1
fi
d=$(mktemp -d build/host/math.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
trap 'exit 1' HUP INT TERM
for arg do
    # Compare full option names. "region-layout" also ends in "out".
    key=${arg%%=*}
    key=${key#-}
    case ${key#-} in
        "$option"|out|report|rom)
            echo 'Supply the other GSU switches only' >&2
            exit 2 ;;
    esac
done
for side in on off; do
    dir="$d/$side"
    mkdir "$dir"
    extra=
    if [ "$side" = on ]; then extra=--$option; fi
    build/tools/v2regen gsu --rom "${ROM:-sf.sfc}" "$@" $extra --out "$dir/program.c"
    if [ "$side" = on ]; then
        cmp build/gsu/program.c "$dir/program.c" || {
            echo "Expected the installed program with --$option and identical GSU options." >&2
            exit 1
        }
    fi
    for mode in intro flight; do
        SF_WORK_TRIAL="$dir" SF_SPLIT_CAP=0 sh tools/host/work.sh '' '' "$mode" >"$dir/$mode.log" 2>&1 || {
            tail -10 "$dir/$mode.log" >&2
            exit 1
        }
    done
done

for mode in intro flight; do
    # Byte-identical grants check the sequence of launch PCs, ticks,
    # phases, retired instructions and STOP boundaries, including partials.
    test -s "$d/on/$mode-grants.log"
    cmp "$d/off/$mode-grants.log" "$d/on/$mode-grants.log"
    echo "$mode (identical guest tick reports and ordered grants)"
    LC_ALL=C awk -F, -v guardedOnly="$guarded" -f tools/host/math.awk "$d/off/$mode-work.csv" "$d/on/$mode-work.csv"
done
