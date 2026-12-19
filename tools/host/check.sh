#!/bin/sh
# Run after make debug or make regen. Compare guest state, independently
# of the host and DS wall clocks and the number of polls per transfer.
set -eu
cd "$(dirname "$0")/../.."
export SF_INTERVAL=1 SF_CAPTURE=1
run() {
    SF_START="$1" sh tools/host/run.sh "$2" >build/host-check.log 2>&1 || {
        tail -n 15 build/host-check.log >&2
        exit 1
    }
    cp build/host/run.log "build/host/$3.log"
    if grep -E '^\[(unresolved-|missing-mx-variant)|^SF error' "build/host/$3.log" >&2; then
        exit 1
    fi
    cp build/host/frame.ppm "build/host/$3.ppm"
}

ticks=1444
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then ticks=2400; fi
# GPU3D=1 draws the Super FX picture with the DS 3D engine from power-on:
# VRAM then holds only the overlays, so checkpoints drop the VRAM hash
# and the title check counts game updates instead of pictures.
gpu3d=0
if grep -q '^#define SF_GPU3D 1$' build/gen/sf_draw.h 2>/dev/null; then gpu3d=1; fi
run 0 "$ticks" intro
if [ "$gpu3d" = 1 ] && grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    make -j"${JOBS:-6}" -f tools/host/core.mk build/host/deferred
    build/host/deferred
fi
# Independently sampled by tools/cadence at reference ticks 197, 292,
# 400, 1250, 2076 and 2200. Require ordered milestones on the same run.
awk -v gpu3d="$gpu3d" '
BEGIN {
    n = 0
    checkpoint[1] = "2 000d d21bccca de224e34"
    checkpoint[2] = "2 0024 421c0eed 61c6d525"
    checkpoint[3] = "2 0048 5bfdf709 61c6d525"
    checkpoint[4] = "2 0115 8a310c1e 61c6d525"
    checkpoint[5] = "1 000f aabc39f4 acc0718e"
    checkpoint[6] = "1 0038 1ab56529 acc0718e"
}
/^tick=/ {
    for (i = 1; i <= NF; i++) {
        split($i, kv, "=")
        value[kv[1]] = kv[2]
    }
    key = value["mode"] " " value["frame"] " " value["vram"] " " value["cgram"]
    want = checkpoint[n+1]
    if (gpu3d) {
        split(want, part, " ")
        want = part[1] " " part[2] " " part[4]
        key = value["mode"] " " value["frame"] " " value["cgram"]
    }
    if (key == want && value["pixels"] != "aa8e0d21") {
        ++n
        print "intro", n, $1, key
    }
}
END {
    if (n != 6) {
        print "Missing visible checkpoint", checkpoint[n+1]
        exit 1
    }
}' build/host/intro.log

# A Start press changes timing and the position of the animated ship.
# Check a visible Mode 1 title and continued presentation after the skip.
press=90
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then
    # At both earlier points the reference ignores Start. Check that
    # the entire host trace still matches the unpressed run.
    for early in 90 120; do
        run "$early" 650 early
        head -n 650 build/host/intro.log | cmp - build/host/early.log
        echo "Early Start at host tick $early stayed on the opening"
    done
    # Same phase, frame, palette and VRAM as reference tick 300 and the
    # first Corneria pulse. Reject a missing or ambiguous landmark.
    press=$(awk -v gpu3d="$gpu3d" '/mode=2 / && /phase=04 / && /frame=0027 / && (gpu3d || /vram=9a097d7c /) && /cgram=61c6d525 / {
        where=NR+1; ++seen
    } END{if (seen != 1) exit 1; print where}' build/host/intro.log)
fi
run "$press" 650 skip
awk -v gpu3d="$gpu3d" '
/^tick=/ && /mode=1 / && /cgram=acc0718e / && !/pixels=aa8e0d21/ {
    if (!first) first = NR
    for (i = 1; i <= NF; ++i) if ($i ~ (gpu3d ? "^frame=" : "^pixels=")) {
        if ($i != prev) changes++
        prev = $i
    }
}
END {
    if (!first || first > 250 || changes < 30) {
        print "Start did not lead to an animated title"
        exit 1
    }
    print "Start reached the title at host tick", first, "with", changes, "visible changes"
}' build/host/skip.log
