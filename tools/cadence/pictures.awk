# Count changes on the top LCD between completed scanouts. Guest entry
# reporting display frame d occurs between completed scans d and d+1.
function fail(msg) {bad=1; print msg >"/dev/stderr"; exit 1}
BEGIN { FS=","; if (ARGC!=3 || b<=a || a<0) fail("need -v a=first -v b=last, guest CSV and display CSV") }
FILENAME==ARGV[1] {
    if (FNR==1) {
        if($1!="boundary" || $2!="display_frame") fail("need --guest-csv first")
    } else if ($1<=b) {
        if ($1!=FNR-2 || $1!=$3 || $2<prev) fail("invalid guest boundaries")
        if ($1==a) from=$2+0
        if ($1==b) to=$2+0
        prev=$2+0
    }
    next
}
FNR==1 { if($1!="display_frame" || $4!="top_changed" || $6!="top_fnv64" || to<=from) fail("invalid display CSV or missing guest boundaries"); next }
{
    if (NF!=6 || $1!=++scans || $4!~/^[01]$/ || $5!~/^[01]$/ || length($6)!=16) fail("invalid display sample " scans)
    if ($1>from && $1<=to) {
        changes+=$4; black+=$5
        hashes["h" $6]=1
    }
    if ($1>from+1 && $1<=to+1) shifted+=$4
}
END {
    if (bad) exit 1
    if (scans<to+1) fail("incomplete output window")
    for (k in hashes) unique++
    printf "%d..%d, scans (%d,%d], %d changes (%d shifted by one), %d distinct hashes, %d black scans\n",a,b,from,to,changes,shifted,unique,black
    if (expected && (changes!=expected || unique!=expected+1 || black))
        fail("expected " expected " changes, " expected+1 " distinct images and no black scans")
}
