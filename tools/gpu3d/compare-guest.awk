# tools/gpu/compare-camera.awk without the image check, for GPU3D=1: the
# picture comes from the DS 3D engine, so the LCD differs from the
# control. Compares the completed guest watches over ticks a..b and
# counts the ordered top-screen image changes of each run.
#   awk -v a=4951 -v b=5851 -f tools/gpu3d/compare-guest.awk \
#       control-guest.csv control-display.csv guest.csv display.csv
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
        scans[file/2]=stop-start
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
    images[file/2]++
}
END {
    if (bad) exit 1
    if (file!=4 || !(a<b)) fail("incomplete comparison")
    print b-a+1 " matching guest boundaries; top-screen images " images[1] " control, " images[2] \
        " candidate; scans " scans[1] " control, " scans[2] " candidate"
}
