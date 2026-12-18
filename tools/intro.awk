# Report like-for-like no-input Star Fox windows from the melonds-stock
# display counter. The guest may advance twice in one display interval.
BEGIN {
    FS = ","
    hz = 33513982 / 560190
    n = split("48 226 400 842 1276 1277 1278 1320 1444", boundary, " ")
    nextTick = 1
}
NR == 1 {
    if ($1 != "display_frame" || $2 != "counter") bad = 1
    next
}
{
    if (NF != 12 || $1 != NR - 1 || $2 !~ /^[0-9]+$/ || $2+0 < last) bad = 1
    last = $2+0
    while (nextTick <= n && last >= boundary[nextTick]) {
        reached[boundary[nextTick]] = $1
        ++nextTick
    }
}
function report(a, b,   frames) {
    frames = reached[b] - reached[a]
    printf "%4d..%4d   %6d refreshes  %7.2f ms/tick  %5.2f ticks/s\n", \
        a, b, frames, 1000*frames/(hz*(b-a)), hz*(b-a)/frames
}
END {
    if (bad || nextTick <= n) {
        print "Use one complete no-input --cache-csv capture through tick 1444." >"/dev/stderr"
        exit 1
    }
    for (i = 1; i <= n; ++i)
        printf "tick %4d reached on refresh %d\n", boundary[i], reached[boundary[i]]
    report(48, 1276)
    report(842, 1276)
    printf "Title sound upload took %d refreshes\n", reached[1278] - reached[1277]
}
