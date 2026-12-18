# Observe one transition per completed picture in the no-input opening.
# Align each interval on the previous first phase 06. The final observation
# before phase 04 is the place to check the deadline-sensitive write to 02.
BEGIN { FS=","; lines=262; width=1364; period=lines*width }
function fail(s) { bad=1; print "phase: " s >"/dev/stderr"; exit 1 }
FILENAME==ARGV[1] {
    if (FNR==1) {
        for(i=1;i<=NF;i++) col[$i]=i
        next
    }
    t=$(col["tick"])+0
    if (t<197 || t>1958) next
    ref[t]=$(col["phase_00"])+0
    irq[t]=$(col["vtime"])+0
    if (ref[t]==6 && !ro[$(col["gameframe"])]++) {
        rt[++rn]=t
        frame[rn]=$(col["gameframe"])+0
    }
    next
}
FILENAME==ARGV[2] {
    if ($1!="raster" || $2!=FNR || NF!=4) fail("missing serialized raster counters")
    v[$2]=$3; h[$2]=$4
    next
}
FILENAME==ARGV[3] {
    if (FNR<first || FNR>last) next
    n=split($0,fields," ")
    for(i=1;i<=n;i++) {
        split(fields[i],item,"=")
        x[item[1]]=item[2]
    }
    host[FNR]=x["phase"]+0
    if (host[FNR]==6 && !ho[x["frame"]]++) {
        ht[++hn]=FNR
        if ("f" x["frame"]!=sprintf("f%04x",frame[hn])) fail("phase 06 alignment at tick " FNR)
    }
    next
}
$1=="probe" {
    t=$2+0
    if ($4=="B") line[t]=$3
    if ($4=="P") stop[t]=$6
    if ($4=="S") sync[t]=$6
    if ($4=="T" && $7==2) {
        if ($16 || $17 || t in lo) unsafe[t]=1
        lo[t]=$5; hi[t]=$6; pc[t]=$9
    }
}
END {
    if (bad) exit 1
    if (rn!=408 || hn!=rn) fail("incomplete phase 06 progression")
    if (details) print "frame,ref_tick,host_tick,interval_error,ref_phase,ref_clock,phase02_block,earliest,latest,poll_stop,sync_stop"
    for(i=2;i<=rn;i++) {
        a=rt[i]-2; b=ht[i]-2
        d=(ht[i]-ht[i-1])-(rt[i]-rt[i-1])
        # The scanout API numbers the callback vTimer+1. Use the actual
        # SNES timer line as origin and wrap through line zero as needed.
        if (host[b]!=0 || ref[a+1]!=4 || host[b+1]!=4 || (ref[a]!=0 && ref[a]!=2) ||
            v[a]!=225 || h[a]>=width || line[b]!=irq[a]+1) fail("unexpected raster at reference tick " a)
        if (!(b in lo) || unsafe[b] || lo[b]>hi[b]) fail("ambiguous phase 02 block at host tick " b)
        sample=((v[a]-irq[a]+lines)%lines)*width+h[a]
        if (details) printf "%d,%d,%d,%d,%02d,%d,%s,%d,%d,%s,%s\n", \
            frame[i],a,b,d,ref[a],sample,pc[b],lo[b],hi[b],stop[b],sync[b]
        key=d<0?"early":(d>0?"late":"same")
        if (!(key in count) || low[key]>lo[b]) low[key]=lo[b]
        count[key]++
        if (high[key]<hi[b]) high[key]=hi[b]
        # Re-anchor at the preceding phase 06. Only equal intervals put
        # both observations in the same period. Crossing the estimated
        # sample within a CPU block leaves the exact write time unknown.
        if (d) continue
        raw+=(host[b]==ref[a])
        if (lo[b]<=sample && hi[b]>sample) uncertain++
        else {
            projected=(hi[b]<=sample ? 2 : 0)
            aligned+=(projected==ref[a])
            if (projected!=ref[a]) {
                if (projected==2) tooSoon++
                else tooLate++
            }
        }
    }
    for(i=1;i<=3;i++) {
        key=(i==1?"same":(i==2?"early":"late"))
        if (count[key]) printf "Phase 06 interval %-5s %3d, phase 02 block at %d..%d of %d clocks after its raster\n", \
            key,count[key],low[key],high[key],period
    }
    printf "Equal intervals only, phase before 04 at V=225. Raw %d/%d, estimated at serialized V/H %d/%d, early %d, late %d, uncertain %d\n", \
        raw,count["same"],aligned,count["same"],tooSoon,tooLate,uncertain
}
