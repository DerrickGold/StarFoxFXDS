# Compare guest work for an identical replay. Attribute extra fast paths to
# launch sites, even if the same compiled code has more than one caller.
function reject(message) {
    bad = 1
    print "work comparison: " message >"/dev/stderr"
    exit 1
}
FNR == 1 {
    if ($0 != "launch,pc,kind,visits,instructions") reject("unknown work columns")
    ++side
    next
}
{
    if (NF != 5 || $4 !~ /^[0-9]+$/ || $5 !~ /^[0-9]+$/) reject("bad row in " FILENAME)
    launch = $1
    if (!(launch in seen)) {
        seen[launch] = 1
        order[++sites] = launch
    }
    count[side,$3] += $4
    count[side,"retired"] += $5
    work[side,launch] += $5
    if ($3 == "math" || $3 == "dot" || $3 == "scale" || $3 == "signed" || $3 == "guarded") {
        enabled = guardedOnly ? $3 == "guarded" : (signedOnly ? $3 == "signed" : $3 != "guarded")
        if ($5 != 0 || (side == 1 && enabled))
            reject("unexpected " $3 " event at " $2)
        if (side == 2) hits[launch,$3] += $4
    }
}
END {
    if (bad) exit 1
    if (side != 2 || !count[1,"retired"]) reject("expected two nonempty work tables")
    for (i=1; i<=sites; ++i) {
        launch = order[i]
        if (work[1,launch] != work[2,launch]) reject("retired work differs at " launch)
    }
    label = guardedOnly ? "guarded" : (signedOnly ? "signed" : "math")
    printf "%-14s %12s %12s %12s\n", "event",label " off",label " on","difference"
    n = split("retired region dispatch page scalar local math dot scale signed guarded", names," ")
    for (i=1; i<=n; ++i) {
        k = names[i]
        printf "%-14s %12d %12d %+12d\n", k,count[1,k],count[2,k],count[2,k]-count[1,k]
    }
    if (guardedOnly) {
        printf "%-14s %12s\n", "launch","guarded"
        for (i=1; i<=sites; ++i) {
            launch = order[i]
            if (hits[launch,"guarded"]) printf "%-14s %12d\n", launch,hits[launch,"guarded"]
        }
        exit 0
    }
    printf "%-14s %12s %12s %12s %12s\n", "launch","extended","dot","scale","signed"
    for (i=1; i<=sites; ++i) {
        launch = order[i]
        if (hits[launch,"math"]+hits[launch,"dot"]+hits[launch,"scale"]+hits[launch,"signed"])
            printf "%-14s %12d %12d %12d %12d\n", launch,hits[launch,"math"],hits[launch,"dot"],hits[launch,"scale"],hits[launch,"signed"]
    }
}
