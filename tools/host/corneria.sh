#!/bin/sh
# Run from the game checkout with current host objects. See CORNERIA.md.
# Only the diagnostic main is compiled. Do not replace any saved intro files.
set -eu
cd "$(dirname "$0")/../.."
test -s build/host/build/gsu/program.o && test -s build/host/port/game.o || {
    echo 'Run make debug and sh tools/host/check.sh first.' >&2
    exit 1
}
d=$(mktemp -d build/host/corneria.XXXXXXXX)
trap 'rm -rf "$d"' EXIT
make -s -f tools/host/core.mk -f - D="$d" corneria <<'MAKE'
.PHONY: corneria
corneria:
	$(CC) $(FLAGS) -DSF_CORNERIA=1 -c tools/host/main.c -o $(D)/main.o
	$(CXX) $(RUNTIME) $(OUT)/port/game.o $(D)/main.o $(GSU) $(GUEST) -lz -o $(D)/probe
MAKE

# Preserve the timed run when extending coverage beyond the flight window.
log=build/host/corneria.log
if [ "${SF_EXTENDED_LOG:-0}" = 1 ]; then log=build/host/corneria-extended.log; fi
rc=0
ticks=4470
if grep -q '^#define SF_CLOCKS 1$' build/gen/sf_timing.h; then ticks=6400; fi
SF_TICKS=${1:-$ticks} SF_INTERVAL=1 SF_START=0 SF_CAPTURE=0 "$d/probe" >"$log" 2>&1 || rc=$?
grep '^Corneria Start' "$log" || true
if [ "$rc" -ne 0 ]; then
    grep -m 1 '^\[unresolved-' "$log" >&2 || true
    tail -n 12 "$log" >&2
    echo "Corneria host run failed, see $log" >&2
    exit "$rc"
fi

# Original US Rev 2 ticks 6000 through 6900 contain 225 updates. Check
# the picture count and page changes separately from the guest counter.
# GPU3D=1 draws the picture with the DS 3D engine from power-on: VRAM and
# the host picture then hold only the overlays, so only the guest fields
# (mode, GAMEFRAME, page pair, CGRAM) are checked.
gpu3d=0
if grep -q '^#define SF_GPU3D 1$' build/gen/sf_draw.h 2>/dev/null; then gpu3d=1; fi
awk -v gpu3d="$gpu3d" '
/^Corneria Start/ { pulses++ }
/^\[(unresolved-|missing-mx-variant)|^SF error/ { fault=1; print >"/dev/stderr" }
/^tick=/ && pulses == 8 && !finished {
    for (i=1; i<=NF; i++) {
        split($i, part, "=")
        state[part[1]] = part[2]
    }
    if (!first) {
        if (state["mode"] != 2 || state["frame"] != "0192" || state["phase"] != "06") next
        first=state["tick"]
        if (state["buffers"] != "3000/0000" || (state["vram"] != "158e5de5" && !gpu3d)) mismatch=1
    } else {
        if (state["frame"] != frame) updates++
        if (state["frame"] != sprintf("%04x", 402+updates)) mismatch=1
        if (state["buffers"] != buffers) flips++
        if (state["pixels"] != pixels) changes++
    }
    if (state["mode"] != 2 || state["cgram"] != "3815bb71") mismatch=1
    frame=state["frame"]; buffers=state["buffers"]; pixels=state["pixels"]
    if (frame == "0273" && state["phase"] == "06") {
        finished=state["tick"]
        if (buffers != "0000/3000" || (state["vram"] != "402364f2" && !gpu3d)) mismatch=1
    }
}
END {
    print "Corneria host window", first+0, "to", finished+0, "updates", updates+0, "page flips", flips+0, "picture changes", changes+0
    if (fault || !first || !finished || mismatch || updates!=225 || flips!=225 || (changes!=225 && !gpu3d)) {
        print "Did not match the Corneria reference. Inspect " FILENAME >"/dev/stderr"
        exit 1
    }
}' "$log" || rc=$?
if [ "$gpu3d" = 1 ]; then
    echo "GPU3D=1: the picture comparison with the original video does not apply"
else
    awk -f tools/cadence/reference.awk build/reference-video/corneria.csv "$log" || rc=$?
fi
exit "$rc"
