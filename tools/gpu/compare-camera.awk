# Compare completed guest watches and the ordered visible LCD sequence.
# Feed guest then display CSV for the control and again for the candidate.
function fail(why) {bad=1; print why > "/dev/stderr";exit 1}
BEGIN {FS=","}
FNR==1 {
    ++file
    if (file%2) {
        if (NF!=18 || $1!="boundary" || $11!="guest_keys") fail("expected a flight guest CSV")
        start=stop=0
    } else {
        if ($1!="display_frame" || $6!="top_fnv64" || stop<=start) fail("missing flight boundaries")
        previous=""
    }
    next
}
file%2 {
    if (NF!=18 || $1!=FNR-2 || $1!=$3) fail("invalid guest tick")
    if ($1==a) start=$2
    if ($1==b) stop=$2
    if ($1<a || $1>b) next
    for (i=11;i<=18;i++) {
        if (file==1) state[$1,i]=$i
        else if (state[$1,i]!=$i) fail("guest mismatch at tick " $1 ", field " i)
    }
    next
}
{
    if ($1!=FNR-1 || NF!=6) fail("invalid scan")
    if ($1<=start || $1>stop || previous=="h" $6) next
    previous="h" $6
    if (file==2) lcd[++n]=previous
    else if (lcd[++m]!=previous) fail("visible image mismatch at picture " m)
}
END {
    if (bad) exit 1
    if (file!=4 || !(a<b) || !n || n!=m || (expected && n!=expected+1)) fail("incomplete comparison")
    print b-a+1 " matching guest boundaries and " n " matching ordered top-screen images"
}
