# Usage: awk -f tools/cadence/score.awk build/host/intro.log guest.csv
# The host trace identifies game state. Only melonDS provides elapsed time.
BEGIN {
    if (ARGC != 3) fail("expected a no-input host log followed by a melonDS --guest-csv")
    snesHz = 60.098811862
    arm9Hz = 67027964
    phase[0] = "04"; phase[1] = "06"; phase[2] = "00"
    # Original US Rev 2 attract-mode endpoints, keyed by port tick.
    anchor(48,   197,  "d21bccca", "de224e34")
    anchor(840,  1246, "ee4dfdf7", "61c6d525")
    anchor(1272, 1958, "154d5892", "61c6d525")
    anchor(1320, 2076, "aabc39f4", "acc0718e")
    anchor(1444, 2200, "1ab56529", "acc0718e")
}
function anchor(t, original, vram, cgram) {
    ref[t] = original
    hashes[t] = vram "/" cgram
}
function fail(message) {
    print "score: " message > "/dev/stderr"
    bad = 1
    exit 1
}
FILENAME == ARGV[1] {
    if ($1 != "tick=" (lastHost + 1)) fail("missing or out-of-order host tick " (lastHost + 1))
    t = ++lastHost
    if (t < 48 || (t > 1272 && t < 1320) || t > 1444) next
    split("", field, " ")
    for (i = 2; i <= NF; i++) {
        split($i, part, "=")
        field[part[1]] = part[2]
    }
    title = (t >= 1320)
    offset = t - (title ? 1320 : 48)
    frame = (title ? 15 : 13) + int(offset / 3)
    buffers = int((offset + 1) / 3) % 2 ? "3000/0000" : "0000/3000"
    if (field["mode"] != (title ? 1 : 2) || "p" field["phase"] != "p" phase[offset % 3] ||
        "f" field["frame"] != sprintf("f%04x", frame) || field["buffers"] != buffers)
        fail("unexpected game frame, mode, phase or buffer pair at host tick " t)
    if (t in ref && field["vram"] "/" field["cgram"] != hashes[t])
        fail("wrong VRAM or CGRAM at host tick " t)
    pixels = field["pixels"]
    if (length(pixels) != 8 || pixels !~ /^[[:xdigit:]]+$/ ||
        (offset && ("p" pixels != "p" previous) != (offset % 3 == 0)))
        fail("unexpected picture cadence at host tick " t)
    previous = pixels
    next
}
FNR == 1 {
    if ($0 !~ /^boundary,display_frame,counter,arm9_timestamp,/) fail("expected melonDS --guest-csv")
    FS = ","
    next
}
{
    n = FNR - 2
    if ($1 !~ /^[0-9]+$/ || $1 + 0 != n || $3 !~ /^[0-9]+$/ || $3 + 0 != n)
        fail("missing boundary or wrong g_sf.ticks at boundary " n)
    if ($2 !~ /^[0-9]+$/ || (n && $2 + 0 < display) ||
        $4 !~ /^[0-9]+$/ || (n && $4 + 0 <= stamp))
        fail("invalid display frame or ARM9 timestamp at boundary " n)
    display = $2 + 0
    stamp = $4 + 0
    if (n in ref) clockAt[n] = stamp
}
function score(name, a, b,   target, elapsed) {
    target = (ref[b] - ref[a]) / snesHz
    elapsed = (clockAt[b] - clockAt[a]) / arm9Hz
    printf "%-10s %4d..%-4d %4d..%-4d %9.3f %9.3f %8.3f %8.3f %7.2f%%\n", \
        name, a, b, ref[a], ref[b], target, elapsed, 1000*target/(b-a), 1000*elapsed/(b-a), 100*target/elapsed
}
END {
    if (bad) exit 1
    if (lastHost < 1272 || !(1272 in clockAt)) fail("both captures must reach tick 1272")
    print "Window       DS ticks  SNES ticks    SNES s      DS s   Budget  ms/tick   Speed"
    score("Opening", 48, 1272)
    score("Flyover", 840, 1272)
    if (lastHost >= 1444 && 1444 in clockAt) {
        score("Title", 1320, 1444)
        score("Overall", 48, 1444)
    }
}
