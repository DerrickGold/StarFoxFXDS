# Fail if the stage events no longer describe exactly the same captures.
function fail(msg) {
    print "early-stages: event " NR ": " msg >"/dev/stderr"
    bad=1
    exit 1
}
function finish(    key,n) {
    if (!objects) return
    if (!projected || remaining) fail("unfinished object")
    key=object SUBSEP sequence
    if (!(key in seen)) {
        seen[key]=1
        if (++seqs[object]>max) max=seqs[object]
    }
    if (flags==7936 && !(key in inView)) {
        inView[key]=1
        if (++visible[object]>vmax) vmax=visible[object]
    }
}
$1=="a" {
    finish()
    beginTick=$2
    beginGrant=$3
    bank=$4
    stream=$5
    start=$7
    candidates+=$8
    projected=0
    sequence=""
    objects++
}
$1=="o" {
    object=bank SUBSEP stream SUBSEP start SUBSEP $3
    types[object]++
}
$1=="b" {
    if (projected || bank!=$4 || stream!=$5) fail("changed stream")
    projected=1
    flags=$7
    if (int(flags/256)!=31) rejected++
    else if (flags%256!=0) partial++
    else inside++
    if ($2!=beginTick) crossTick++
    if ($3!=beginGrant) crossGrant++
}
$1=="c" {
    if (!projected || $4!=bank) fail("index stage")
    if (flags!=$7) changed[objects]=1
    indexByte=$6
    cursor=$5
    if (!indices || cursor-stream<lo) lo=cursor-stream
    if (!indices || cursor-stream>hi) hi=cursor-stream
    indices++
}
$1=="i" {
    if ($5!=indexByte) fail("early byte mismatch")
    if ($2==2434) {
        if (remaining) fail("missing index")
        remaining=$3
        entry=cursor
        sequence=sequence "," entry
        gathers++
        clip=0
    }
    if (remaining!=$3 || remaining<=0) fail("remaining indices")
    remaining--
    if ($8!=7936) clip=1
}
$1=="d" {
    if ($2!=beginTick) crossFace++
    if ($3!=beginGrant) crossFaceGrant++
}
$1=="f" {
    if (remaining || int(flags/256)!=31) fail("rejected object drawn")
    if (clip) clipped[faces+0]=1
    address=bank SUBSEP entry
    if (address in color && color[address]!=$4) variant[address]=1
    color[address]=$4
    faces++
}
$1=="s" {
    if (!spans) finish()
    if ($2!=spans+0) fail("missing row statistics")
    if (!($2 in clipped)) {
        coveredRows+=$4
        coveredPlots+=$3
    }
    rows+=$4
    plots+=$3
    spans++
}
END {
    if (bad) exit 1
    if (!objects || !faces || spans!=faces) fail("incomplete statistics")
    for (key in changed) nd++
    for (key in types) nt++
    for (key in variant) nc++
    for (key in color) nf++
    printf "%d objects, %d fully visible, %d partially visible, %d group rejected\n",objects,inside,partial,rejected
    printf "%d crossed a grant and %d crossed a tick before group visibility, %d/%d faces reached the walker in a later grant, %d in a later tick\n",crossGrant,crossTick,crossFaceGrant,faces,crossFace
    printf "%d object visibility words changed before the last gather\n",nd
    printf "%d candidates at entry, %d gathers, %d verified ROM indices at relative offsets %d..%d\n",candidates,gathers,indices,lo,hi
    printf "%d source keys, up to %d distinct gather sequences per key (%d for fully visible objects), %d/%d face addresses had multiple inks\n",nt,max,vmax,nc,nf
    printf "Unclipped work: %d/%d rows, %d/%d PLOT\n",coveredRows,rows,coveredPlots,plots
}
