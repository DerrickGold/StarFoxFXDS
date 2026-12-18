# From StarFoxDS, after capturing the detailed US Rev 2 reference and host route:
# awk -f tools/cadence/reference.awk build/reference-video/corneria.csv build/host/corneria.log
# Compare phase 06 at each GAMEFRAME, including the starting sample. Differences
# in guest tick intervals are scheduling errors here. Use flight.awk separately
# for elapsed DS time. Neither file is used to drive the game.
BEGIN {
    if (ARGC != 3) fail("expected a detailed reference CSV and a host Corneria log")
    first = 402; last = 627
}
function fail(msg) {
    print "reference: " msg > "/dev/stderr"
    bad = 1
    exit 1
}
function hex(s, width,     n,i) {
    if (length(s) != width || s !~ /^[[:xdigit:]]+$/) fail("invalid hex field at " FILENAME " line " FNR)
    for (i = 1; i <= width; i++) n = n*16 + index("0123456789abcdef", tolower(substr(s,i,1))) - 1
    return n
}
function crc(s) {
    if (length(s) != 8 || s !~ /^[[:xdigit:]]+$/) fail("invalid checksum at " FILENAME " line " FNR)
    return tolower(s)
}
function compare(key, n, a, b) {
    if ("v" a == "v" b) {
        hits[key]++
        return
    }
    if (!(key in begin)) {
        begin[key] = n
        printf "First %s mismatch at GAMEFRAME %d (original tick %d, host tick %d), original %s, host %s\n", \
            key, n, rt[n], t, a, b
    }
    if (!(key in endAt) || n != endAt[key]+1) {
        if (key in endAt) ranges[key] = ranges[key] rangeText(key) ", "
        from[key] = n
    }
    endAt[key] = n
}
function rangeText(key) {
    return from[key] (endAt[key] == from[key] ? "" : "-" endAt[key])
}
function report(key, count) {
    printf "%-12s %d/%d exact", key, hits[key], count
    if (key in begin) printf "  differing GAMEFRAMEs %s%s", ranges[key], rangeText(key)
    print ""
    if (hits[key] != count) bad = 1
}
FILENAME == ARGV[1] {
    cols = split($0, row, ",")
    if (FNR == 1) {
        width = cols
        for (i=1; i<=cols; i++) col[row[i]] = i
        split("tick gameframe phase_00 word_004a word_004c vram_crc32 cgram_crc32 video_crc32", names, " ")
        for (i in names) if (!(names[i] in col)) fail("missing reference column " names[i])
        next
    }
    t = row[col["tick"]]
    if (cols != width || t !~ /^[0-9]+$/ || t+0 != FNR-1) fail("broken reference at line " FNR)
    if (t+0 < 6000 || t+0 > 6900) next
    n = row[col["gameframe"]]
    phase = row[col["phase_00"]]
    if (n !~ /^[0-9]+$/ || phase !~ /^[0-9]+$/) fail("bad reference counters at tick " t)
    if (refs && n+0 != prev && n+0 != prev+1) fail("broken reference progression at tick " t)
    prev = n+0
    # Keep the intervening ticks too. An endpoint or an update-only
    # comparison can hide a transient page flip or tile replacement.
    refImage[t] = "i" crc(row[col["video_crc32"]])
    refFrame[t] = n+0
    refPhase[t] = phase+0
    refVRAM[t] = crc(row[col["vram_crc32"]])
    refCGRAM[t] = crc(row[col["cgram_crc32"]])
    refPage[t] = sprintf("%04x/%04x", hex(row[col["word_004a"]],4), hex(row[col["word_004c"]],4))
    if ("gsu_ram_crc32" in col) refGSU[t] = crc(row[col["gsu_ram_crc32"]])
    if (phase+0 != 6) next
    if (n+0 != first+refs || n+0 > last) fail("unexpected reference GAMEFRAME at tick " t)
    refs++
    rt[n] = t+0
    rv[n] = refVRAM[t]
    rc[n] = refCGRAM[t]
    rp[n] = refPage[t]
    next
}
FNR == 1 {
    if (rt[first] != 6000 || rt[last] != 6900) fail("incomplete Corneria reference")
}
/^\[unresolved-|^SF error/ {
    if (!(last in ht)) fail($0)
    print "reference: host fault after window, " $0 > "/dev/stderr"
    fault = 1
    next
}
/^Corneria Start / {
    pulses++
    if ($3 != pulses || $7 != ticks+1 || pulses > 8) fail("unexpected Start pulse at line " FNR)
    next
}
/^tick=/ {
    t = ++ticks
    if ($1 != "tick=" t) fail("missing or repeated host tick " t)
    if (pulses != 8) next
    split("", field, " ")
    for (i=2; i<=NF; i++) {
        split($i, q, "=")
        field[q[1]] = q[2]
    }
    n = hex(field["frame"],4)
    phase = hex(field["phase"],2)
    if (samples && !(last in ht) && n != prev && n != prev+1) fail("broken host progression at tick " t)
    prev = n
    if ((first in ht || (phase == 6 && n == first)) && !(last in ht)) {
        hostImage[t] = "i" crc(field["pixels"])
        hostFrame[t] = n
        hostPhase[t] = phase
        hostVRAM[t] = crc(field["vram"])
        hostCGRAM[t] = crc(field["cgram"])
        hostPage[t] = tolower(field["buffers"])
        if ("gsu_ram_crc32" in col) hostGSU[t] = crc(field["gsuram"])
    }
    if (phase != 6 || n < first || n > last) next
    if (field["mode"] != 2 || n != first+samples) fail("unexpected host mode or GAMEFRAME at tick " t)
    samples++
    ht[n] = t
    compare("VRAM", n, rv[n], crc(field["vram"]))
    compare("CGRAM", n, rc[n], crc(field["cgram"]))
    compare("Page pair", n, rp[n], tolower(field["buffers"]))
    if (n > first) compare("Interval", n, rt[n]-rt[n-1], t-ht[n-1])
}
END {
    if (bad) exit 1
    if (pulses != 8 || samples != last-first+1) fail("incomplete host window, got " samples+0 " samples")
    printf "Corneria phase 06 GAMEFRAME %d..%d, %d updates, original %d..%d (%d ticks), host %d..%d (%d ticks)\n", \
        first, last, samples-1, rt[first], rt[last], rt[last]-rt[first], ht[first], ht[last], ht[last]-ht[first]
    report("VRAM", samples)
    report("CGRAM", samples)
    report("Page pair", samples)
    report("Interval", samples-1)
    if (rt[last]-rt[first] == ht[last]-ht[first]) {
        count = rt[last]-rt[first]+1
        for (k=0; k<count; ++k) {
            a = rt[first]+k
            b = ht[first]+k
            if (!(a in refFrame) || !(b in hostFrame)) fail("missing aligned tick " a "/" b)
            # Different renderers produce different checksums. Compare
            # change positions, including duplicate pictures and holds.
            refSet[refImage[a]]=1
            hostSet[hostImage[b]]=1
            if (k) {
                rd=(refImage[a] != refImage[a-1])
                hd=(hostImage[b] != hostImage[b-1])
                transitions += (rd==hd)
                origChanges += rd
                hostChanges += hd
            }
            frames += (refFrame[a] == hostFrame[b])
            images += ("x" refVRAM[a] == "x" hostVRAM[b])
            palettes += ("x" refCGRAM[a] == "x" hostCGRAM[b])
            pages += (refPage[a] == hostPage[b])
            phases += (refPhase[a] == hostPhase[b])
            if (a in refGSU) devices += ("x" refGSU[a] == "x" hostGSU[b])
        }
        printf "All %d aligned ticks, exact GAMEFRAME %d, VRAM %d, CGRAM %d, page pair %d\n", count, frames, images, palettes, pages
        if (frames != count || images != count || palettes != count || pages != count) bad = 1
        for (picture in refSet) origUnique++
        for (picture in hostSet) hostUnique++
        printf "Host/reference picture changes %d/%d, distinct pictures %d/%d, matching changes or holds %d/%d\n", hostChanges, origChanges, hostUnique, origUnique, transitions, count-1
        if (origChanges != last-first || hostUnique != origUnique || transitions != count-1) bad=1
        # The runners sample at different scanlines. Keep these visible
        # separately until the observation instants can be aligned.
        printf "Unaligned raster observations, exact phases %d", phases
        if ("gsu_ram_crc32" in col) printf ", Super FX RAM %d", devices
        print ""
    }
    if (bad || fault) exit 1
}
