#!/bin/sh
# The IRQ trampoline and dispatch code execute from WRAM after reset.
# Both copy loops count down through zero, including the last byte.
set -eu
out=$1
shift
if [ -n "${SF_CLOCK_REPORT:-}" ]; then
    set -- --clock-report "$SF_CLOCK_REPORT" "$@"
fi
if [ "${CLOCKS:-0}" = 1 ]; then
    set -- -fcomposed-ir "$@"
    if [ "${CLOCK_WINDOWS:-0}" = 1 ]; then set -- --clock-windows "$@"; fi
    if [ "${CLOCK_LOOPS:-0}" = 1 ]; then set -- -floops "$@"; fi
fi
if [ "${DISCOVERY:-0}" = 1 ]; then
    mkdir -p build/fit
    set -- --experimental-callback-records --experimental-command-streams \
        --experimental-direct-width-demand --experimental-sparse-dispatch \
        --indirect-target-report build/fit/targets.json \
        -fpacked-flow -fpacked-narrow -fpacked-literals -fpacked-families -fdirect-routes "$@"
fi
build/tools/v2regen regen --rom "$ROM" --cfg-dir "${SF_CFG_DIR:-recomp}" \
    --out-dir "$out" --funcs-out "$out/funcs.h" \
    --superfx --relocate 1f:fe1e,00:0101,0x61 --relocate 02:8000,7e:3193,0x59c2 \
    --compact-code "-$GUEST_OPT" -fno-entries -fpacked-runs -fnative-relocated-loops \
    --allow-stubs --jobs "$JOBS" "$@"
