# Group actual scheduler grants by Super FX entry, without assuming a
# launch is atomic. A partial launch at either boundary counts toward work
# but never toward a completed single-grant or synchronous request.
function fail(msg) { print msg > "/dev/stderr"; bad = 1; exit 1 }
FILENAME == ARGV[1] {
    if (FNR == 1) {
        if ($1 != "launch" || $5 != "instructions") fail("Missing Super FX work data")
        next
    }
    expected[$1] += $5
    if ($3 == "launch") starts[$1] += $4
    if ($3 == "region") regions[$1] += $5
    if ($3 == "scalar") scalar[$1] += $5
    next
}
{
    if (NF != 6 || $4 <= 0 || $3 < 0 || $3 > 3) fail("Invalid grant")
    key = $1
    if ($5) {
        if (open) fail("New launch before previous STOP")
        begun[key]++
        first = $2
        trips = 0
        allsync = 1
    }
    if (open && active != key) fail("Launch changed without start")
    active = key
    open = 1
    trips++
    grants[key]++
    total[key] += $4
    phase[key,$3] += $4
    if ($3 != 1) allsync = 0
    if ($6) {
        if (first) {
            complete[key]++
            sync[key] += allsync
            single[key] += (trips == 1)
            multitick[key] += ($2 != first)
        }
        first = 0
        open = 0
    }
}
END {
    if (bad) exit 1
    print "launch,starts,complete,single_grant,sync_only,cross_tick,grants,instructions,before_poll,sync_poll,deferred_poll,after_poll,region,scalar"
    for (k in total) if (!(k in expected)) fail("Unknown launch " k)
    for (k in expected) {
        if (expected[k] != total[k] || starts[k] != begun[k]) fail("Grant mismatch for " k)
        printf "%s,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n", k, starts[k], complete[k], single[k], sync[k], multitick[k], grants[k], total[k], phase[k,0], phase[k,1], phase[k,2], phase[k,3], regions[k], scalar[k]
    }
}
