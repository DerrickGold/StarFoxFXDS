# Inputs are guest.csv, RtlRunFrame, RenderGSU, the overlapping 65816
# routine and sr_gsu_step. Match identical timed runs by ARM9 timestamp.
# Include hardware IRQ cost when subtracting whole suspended periods.
function fail(msg) { print msg >"/dev/stderr"; bad=1; exit 1 }
function inside(k,t,u) { return t>=enter[k] && u<=leave[k] }
function residual(k,   result,i) {
    # The whole inclusive call may cross game updates. Remove the gap
    # from each RtlRunFrame return up to the next entry exactly once.
    result=cost[k]
    for(i=first[k];i<=last;i++) {
        if (inside("frame" i,leave[k],leave[k])) return result
        if (leave[k]<enter["frame" (i+1)]) fail("CPU return outside update")
        result-=outside[i]
    }
    fail("CPU call has no matching return")
}
function output(name,cycles) {
    if (cycles<0) fail("negative residual for " name)
    printf "%-46s %9.5f\n", name,cycles/ms
}
BEGIN { idx=1; FS=","; start=4951;last=5851;ms=(last-start)*67027.964
    while ((getline record < report)>0) {
        if (split(record,col,",")==22 && col[1]=="01ac1d") {
            wanted=col[10]; expected=col[12]; expectedCycles=col[20]
        }
    }
    close(report)
    if (!wanted) fail("missing renderer grant report")
}
FNR==1 {
    if (FILENAME==ARGV[1]) {
        if ($4!="arm9_timestamp" || $6!="model_cycles") fail("wrong guest data")
    } else if ($6!="begin" || $7!="end" || $9!="model" || $16!="irq_model")
        fail("wrong spans header")
    prev=0
    next
}
FILENAME==ARGV[1] {
    stamp[$1]=$4; model[$1]=$6
    next
}
{
    if (NF!=22 || $7<=$6 || $6<prev || $1<=start || $1>last) fail("invalid call order")
    prev=$7
    if (FILENAME==ARGV[2]) {
        k="frame" $1
        if ($1!=start+(++frames) || stamp[$1-1]!=$6 || stamp[$1]<$7)
            fail("mismatched update boundaries")
        outside[$1]=model[$1]-model[$1-1]-$9-$16
        if (outside[$1]<0) fail("negative outside cost")
    } else if (FILENAME==ARGV[3]) {
        k="render" (++renders)
    } else if (FILENAME==ARGV[4]) {
        k="work" (++jobs)
        if (!inside("render" jobs,$6,$7)) fail("CPU job outside renderer")
    } else {
        while (idx<=renders && $6>=leave["render" idx]) idx++
        if (idx>renders || $7<=enter["render" idx]) next
        if (!inside("render" idx,$6,$7)) fail("partial grant in outer call")
        if (inside("work" idx,$6,$7)) {
            nested++; jobGSU+=$9+$16
        } else if ($7>enter["work" idx] && $6<leave["work" idx])
            fail("partial grant in CPU job")
        if ($5>0) { grants++; retired+=$5 }
        gsu+=$9+$16; modelGSU+=$9
        next
    }
    enter[k]=$6;leave[k]=$7;cost[k]=$9+$16;first[k]=$1
    if (!inside("frame" $1,$6,$6)) fail("call starts outside game update")
}
END {
    if (bad) exit 1
    if (frames!=last-start || jobs!=225 || renders!=jobs ||
        grants!=wanted || retired!=expected || modelGSU!=expectedCycles) fail("unexpected flight workload")
    for (i=1;i<=jobs;i++) {
        r="render" i; j="work" i
        render+=residual(r);work+=residual(j)
        all+=cost[r]; cross+=(leave[j]>leave["frame" first[j]])
    }
    printf "%d render calls, %d CPU jobs crossing ticks, %d nested grants of %d\n",renders,cross,nested,grants
    print "Disjoint modeled ms/tick including hardware IRQs"
    output("Super FX instructions within CPU job",jobGSU)
    output("Super FX instructions elsewhere in renderer",gsu-jobGSU)
    output("Overlapping CPU job and its scheduling",work-jobGSU)
    output("Wrapper, polls and remaining CPU work",render-work-(gsu-jobGSU))
    output("Outside update while renderer was suspended",all-render)
    print "Cross-checks only, already included above"
    output("All nested GSU calls without hardware IRQs",modelGSU)
    output("Renderer within updates",render)
}
