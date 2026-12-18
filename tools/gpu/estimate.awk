# Load after tools/cadence/costs.awk on the same timed flight profile.
# Each alternative charges submission once per captured picture. Shared
# video, device clocks and composition are deliberately left unchanged.
function scenario(name, saved,   rate) {
    if (perTick <= saved) fail("Impossible drawing budget")
    rate = 1000 * pictures / ticks / (perTick - saved)
    printf "%-24s %9.4f %8.2f%% %10.3f\n", name, saved, 100 * saved / gap, rate
}
# Join the separate guest-case breakdown to the matching site report.
# Grant intervals are a second view of the same work. Never add them to it.
function early(   line,n,f,total,seen,group,cost,k,geometry,submitFlat,main,starts,cross,grants) {
    while ((getline line < geometryTable)>0) {
        n=split(line,f," ")
        if (line ~ /^GSU pages total /) total=f[4]+0
        else if (line !~ /^Guest work / && n==4) cost[f[1]]=f[3]+0
    }
    close(geometryTable)
    if (total<=0 || (total-buckets["GSU pages"]/ms)^2 > 0.001^2)
        fail("Guest cases do not match the flight site totals")
    n=split("transform projection facing clip assemble walk",group," ")
    for(k=1;k<=n;k++) {
        if (!(group[k] in cost)) fail("Missing geometry group " group[k])
        geometry+=cost[group[k]]
    }
    if ((getline line < grantTable)!=1 || line !~ /^launch,model_ms_per_tick,elapsed_ms_per_tick,irq_model_ms_per_tick,starts,complete,single_grant,cross_tick,calls,grants,/)
        fail("Expected a matching launch report")
    while ((getline line < grantTable)>0) {
        if (split(line,f,",")!=22) fail("Invalid launch row")
        if (f[1]!="01ac1d") continue
        if (++seen!=1 || f[5]!=pictures || f[6]!=pictures || f[8]>pictures || f[10]<pictures || f[2]<=0)
            fail("Unexpected render launch counts")
        starts=f[5]; cross=f[8]; grants=f[10]; main=f[2] # Spans already report hardware IRQ cycles separately.
    }
    close(grantTable)
    if (!seen) fail("Missing main render launch")
    submitFlat=submit["fans-flat"]/ticks
    printf "Earlier geometry cases %.4f ms/tick, flat submission %.4f ms/tick\n",geometry,submitFlat
    printf "Main launch %d starts, %d cross-tick, %d grants, IRQ excluded\n",starts,cross,grants
    print "Independent sensitivity estimates, unchanged remainder and no recovery costs"
    print "Scope                          saved ms  left ms  gap ms   gap cut  pictures/s"
    bound("Measured",0)
    bound("Flat pixel replacement",pixels/ms-submitFlat)
    bound("Flat named drawing",(pixels+walker)/ms-submitFlat)
    bound("Flat drawing + earlier cases",(pixels+walker)/ms+geometry-submitFlat)
    bound("Also remove shared DMA/video",(pixels+walker+presentation)/ms+geometry-submitFlat)
    bound("Free main command",main)
    bound("Free Super FX group",(buckets["GSU pages"]+buckets["GSU runtime and helpers"]+buckets["Polygon callback"])/ms)
}
function bound(label,saved,   left) {
    left=perTick-saved
    if (left<=0) fail("Impossible projected cost")
    printf "%-30s %8.4f %8.3f %7.3f %7.2f%% %10.3f\n",label,saved,left,gap-saved,100*saved/gap,1000*pictures/ticks/left
}
END {
    if (bad) exit 1
    if (a!=4951 || b!=5851 || ticks!=900 || referenceSeconds!=14.975 || gap<=0 || !pixels)
        fail("Expected the 900-tick Corneria flight with referenceSeconds=14.975 and a positive gap")
    if (fans=="") fail("Pass the capture CSV with -v fans=FILE")
    if ((getline line < fans)!=1 || line !~ /^pass,tick,primitives,submit_ms,idle_ms,/)
        fail("Expected a GPU capture CSV")
    pictures=225
    while ((getline line < fans)>0) {
        if (split(line, col, ",")!=15 || col[4]+0<=0 || col[5]+0<col[4]+0)
            fail("Invalid submission interval")
        method=col[1]
        if (!(method in nframes)) order[++methods]=method
        i=++nframes[method]
        if (i>pictures || col[2]<=a || col[2]>b || col[2]+0<=prior[method]+0)
            fail("Invalid picture boundary for " method)
        prior[method]=col[2]
        if (method==order[1]) captured[i]=col[2]
        if (captured[i]!=col[2]) fail("Mismatched GPU picture lists")
        submit[method]+=col[4]
        if (method=="exact-checker" && col[10]+col[11]+col[12])
            fail("Checker control lost coverage")
    }
    close(fans)
    if (!("fans-flat" in submit) || !("exact-checker" in submit))
        fail("Missing baseline or control")
    for (i=1;i<=methods;i++)
        if (nframes[order[i]]!=pictures || prior[order[i]]!=b)
            fail("Incomplete capture for " order[i])
    perTick=(ts[b]-ts[a])/ms
    print "Optimistic drawing scenarios assuming all pixel writes disappear"
    print "Method                    ms saved   gap cut   pictures/s"
    scenario("CPU measured",0)
    for (i=1;i<=methods;i++) {
        method=order[i]
        scenario(method,pixels/ms-submit[method]/ticks)
    }
    scenario("flat, all named work",(walker+pixels)/ms-submit["fans-flat"]/ticks)
    if (geometryTable!="") early()
}
