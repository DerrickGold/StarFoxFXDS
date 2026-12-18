# Inputs in order: arm-none-eabi-nm -n -S, profile.csv, guest.csv, sites.csv.
# Verify the model total against both guest boundaries before ranking sites.
function fail(msg) { bad=1; print msg >"/dev/stderr"; exit 1 }
function hex(s,    i,n,d) {
    for(i=1;i<=length(s);i++) {
        d=index("0123456789abcdef",tolower(substr(s,i,1)))-1
        if(d<0) fail("Expected hexadecimal nm addresses")
        n=16*n+d
    }
    return n
}
function symbol(pc,    lo,hi,mid) {
    lo=0; hi=count+1
    while(lo+1<hi) {
        mid=int((lo+hi)/2)
        if(addr[mid]<=pc) lo=mid
        else hi=mid
    }
    return (lo && pc<limit[lo]) ? name[lo] : "[unmapped]"
}
# Counterfactuals on disjoint modeled samples. Leave all other costs and
# the elapsed/model difference fixed. This is a screening estimate, not a
# claim about the effect of changing layout, overlap or display phase.
function budget_row(scope, clocks, elapsed,    cost,need) {
    cost=clocks/ms
    need=cost>gap ? sprintf("%.2fx",cost/(cost-gap)) : "insufficient"
    printf "%8.3f %9.3f %10.3f %13s  %s\n",cost,elapsed-cost/2,elapsed-cost,need,scope
}
function show_budget(    elapsed,gsu,cpu,schedule) {
    elapsed=(ts[b]-ts[a])/ms
    printf "Time budget, target %.3f ms/tick, elapsed minus modeled %+.3f ms/tick\n",referenceSeconds*1000/ticks,elapsed-total/ms
    if (gap<=0) {
        printf "Target met in this window with %.3f ms/tick spare.\n",-gap
        return
    }
    gsu=buckets["GSU pages"]+buckets["GSU runtime and helpers"]+buckets["Polygon callback"]
    cpu=buckets["Native CPU bodies and compact helpers"]+buckets["Compact CPU executor"]+buckets["Dispatch, calls and returns"]
    schedule=buckets["CPU and GSU scheduling"]
    print "Independent scenarios, remaining elapsed ms/tick at 2x or zero cost for each scope"
    print "    cost     at 2x    at zero   needed rate  scope"
    budget_row("Super FX pages",buckets["GSU pages"],elapsed)
    budget_row("Super FX pages + runtime + polygon callback",gsu,elapsed)
    budget_row("CPU bodies + compact executor + dispatch",cpu,elapsed)
    budget_row("CPU and Super FX scheduling",schedule,elapsed)
    budget_row("Super FX group + scheduling",gsu+schedule,elapsed)
    budget_row("Super FX + CPU groups + scheduling",gsu+cpu+schedule,elapsed)
    budget_row("Outside game update",cycles["outside"],elapsed)
    budget_row("All modeled ARM9 work",total,elapsed)
}
function group(n) {
    if(n ~ /^page_/) return "GSU pages"
    if(n ~ /^(sr_clock_|try_checkpoint|estimate_pending|begin_block|retire_block|checkpoint$|interrupt_block|timed_checkpoint|run_grant|cpu_trace_block|sr_gsu_(master|retire_run|line_budget|begin_run|available|unavailable|deferred|line[.]))/) return "CPU and GSU scheduling"
    if(n ~ /^(sr_gsu_|fx_|gsu_|rom_stream([.]|$))/) return "GSU runtime and helpers"
    if(n == "sf_polygon") return "Polygon callback"
    if(n == "sr_compact_run" || n ~ /^sr_compact_wide(_[0-9]+)?([.]|$)/) return "Compact CPU executor"
    if(n == "cardRead") return "Card read"
    if(n ~ /^(bank_|sr_compact_)/) return "Native CPU bodies and compact helpers"
    if(n ~ /^(cpu_(read|write)(8|16)|sr_bus|sr_platform_rom_|cart_|chip_window|rom_half_offset|Page$|Read(Word|Byte)Miss)/) return "Bus and mapped ROM"
    if(n ~ /^(sr_(dispatch|return|tail|call|function)_|cpu_dispatch_|paired_tail_)/) return "Dispatch, calls and returns"
    if(n == "[unmapped]") return "Unmapped"
    return "Other"
}
# Include both execution phases here. An address bucket is a distinct
# line of executed code in the whole window, even if it lives in ITCM.
# The optional groups can overlap the ordinary exclusive breakdown.
function record_arch(label,    k) {
    if(!(label in archModel)) archGroups[++na]=label
    archModel[label]+=$10
    archSteps[label]+=$5
    archSkip[label]+=$6
    if($11+$12) archMemory[label]+=$5-$6
    else archOther[label]+=$5-$6
    archLoads[label]+=$11
    archStores[label]+=$12
    archMiss[label]+=$14
    archFill[label]+=$17
    archData[label]+=$18
    k=label SUBSEP int($2/32)
    if($5 && !(k in archSeen)) {
        archSeen[k]=1
        archLines[label]++
    }
}
function show_arch(    i,label) {
    print "Architecture totals across both phases. Code lines cover the whole window. Other columns are per tick."
    print " lines      steps     reads   stores   I-miss  I-fill   D-fill   model ms   scope"
    for(i=1;i<=na;i++) {
        label=archGroups[i]
        printf "%6d %10.1f %9.1f %8.1f %8.1f %7.3f %8.3f %10.3f   %s\n", archLines[label],archSteps[label]/ticks,archLoads[label]/ticks,archStores[label]/ticks,archMiss[label]/ticks,archFill[label]/ms,archData[label]/ms,archModel[label]/ms,label
    }
    print "ARM9 step breakdown per tick by observed site and condition"
    print " memory sites   others   skipped   scope"
    for(i=1;i<=na;i++) {
        label=archGroups[i]
        printf "%13.1f %8.1f %9.1f   %s\n",archMemory[label]/ticks,archOther[label]/ticks,archSkip[label]/ticks,label
    }
}
BEGIN { if(ARGC!=5) fail("Expected symbols, profile, guest and sites files") }
FILENAME==ARGV[1] {
    if(NF==4 && $3~/^[tTwW]$/ && hex($2)>0) {
        start=hex($1)
        if(count && start<addr[count]) fail("Use nm -n -S on the matching ARM9 ELF")
        addr[++count]=start; limit[count]=start+hex($2); name[count]=$4
    }
    next
}
FNR==1 {
    FS=","
    $0=$0
    if(FILENAME==ARGV[2] && $1!="start") fail("Expected profile.csv")
    if(FILENAME==ARGV[3] && ($1!="boundary" || $4!="arm9_timestamp" || $6!="model_cycles")) fail("Expected guest CSV")
    if(FILENAME==ARGV[4]) hasFill=($17=="ifill" && $29=="target_fill")
    if(architecture && FILENAME==ARGV[4] && ($6!="skipped" || $11!="reads" || $12!="stores" || $18!="rfill" || !hasFill))
        fail("Architecture totals require named memory and fill counters")
    if(FILENAME==ARGV[4] && ($1!="phase" || $2!="pc" || $5!="steps" || $10!="model" || $14!="imiss")) fail("Expected sites.csv")
    next
}
FILENAME==ARGV[2] {
    a=$1+0; b=$2+0; ticks=b-a
    if(FNR!=2 || ticks<=0 || $3!=ticks || $4!=ticks) fail("Incomplete profile window")
    next
}
FILENAME==ARGV[3] {
    if($1==a || $1==b) { ts[$1]=$4; model[$1]=$6; seen++ }
    next
}
{
    if($1!="frame" && $1!="outside") fail("Unknown execution phase")
    n=symbol($2+0)
    if(architecture) {
        if($6>$5 || $18 !~ /^[0-9]+$/) fail("Bad skip or fill counters")
        record_arch("All code")
        if(n ~ /^page_/) record_arch("Generated Super FX pages")
        else if(n ~ /^sr_gsu_run_indexed([.]|$)/) record_arch("Super FX indexed dispatch")
        else if(n ~ /^sr_compact_clock_window_/) record_arch("Clocked loops")
        else if(n ~ /^(cpu_trace_block_clocked|try_checkpoint|sr_clock_window_(open|next|close)|estimate_pending|sr_clock_lookup|sr_clock_estimate|sr_clock_try_loop|reserve_loop)([.]|$)/) record_arch("Clock checkpoint and estimator")
        else if(n ~ /^(sr_gsu_linear_rom|sr_gsu_linear_rom_pair)([.]|$)/) record_arch("Super FX ROM fetch")
        else if(n ~ /^(sr_gsu_linear_rom_stream|sr_gsu_peek_rom_stream|rom_stream)([.]|$)/) record_arch("Super FX ROM spans")
        else if(n ~ /^sr_platform_rom_peek([.]|$)/) record_arch("Resident ROM peek (all callers)")
    }
    key=$1 " " n
    byName[key]+=$10; miss[key]+=$14
    cycles[$1]+=$10; total+=$10
    # Cross-cut of the same exclusive samples. Direct vertex submission
    # could affect only part of this group. No sample is charged twice.
    if (referenceSeconds>0) {
        if (n ~ /^(gsu_pixel|gsu_plane|gsu_span|sr_gsu_plot|sr_gsu_flush_pixels)/) pixels+=$10
        else if (n ~ /^(sf_polygon|sf_slope|sf_advance|sr_gsu_offer_region|sr_gsu_rpix)/) walker+=$10
        else if (n ~ /^(ppu_dmaVram|PrepareBg|SnesDs_VideoHwPrepare|PrepareMode|ConvertTile)/) presentation+=$10
    }
    if($1=="frame") {
        g=group(n)
        if(!(g in buckets)) groups[++nb]=g
        buckets[g]+=$10; steps[g]+=$5; imiss[g]+=$14
        if(hasFill) { fill[g]+=$17; target[g]+=$29 }
    }
}
END {
    if(bad) exit 1
    if(!count || !ticks || seen!=2 || !total || total!=model[b]-model[a])
        fail("Missing symbols or mismatched profile and guest boundaries")
    ms=ticks*67027.964
    printf "%d..%d, %d guest ticks, %.3f elapsed ms/tick, %.3f modeled inside and %.3f outside RtlRunFrame\n",a,b,ticks,(ts[b]-ts[a])/ms,cycles["frame"]/ms,cycles["outside"]/ms
    print "Exclusive modeled ms/tick inside RtlRunFrame"
    printf " ms/tick     ARM9 steps/tick   I-misses/tick%s  group\n",hasFill?"  I-fill ms  target ms":""
    for(i=1;i<=nb;i++) {
        g=groups[i]
        printf "%8.3f  %17.1f  %14.1f", buckets[g]/ms,steps[g]/ticks,imiss[g]/ticks
        if(hasFill) printf "  %9.3f  %9.3f", fill[g]/ms,target[g]/ms
        print "  " g
    }
    if(architecture) show_arch()
    if (budget && !(referenceSeconds>0)) fail("Pass -v referenceSeconds for the measured guest window")
    if (referenceSeconds>0) {
        gap=(ts[b]-ts[a])/ms-referenceSeconds*1000/ticks
        if (budget) show_budget()
        print "Drawing sensitivity (subset of costs above, including outside samples)"
        printf "Target %.3f ms/tick, gap %.3f ms/tick, pixel writes %.3f, walker/hooks/RPIX %.3f, shared DMA and video %.3f\n", referenceSeconds*1000/ticks, gap, pixels/ms, walker/ms, presentation/ms
        if (gap>0) printf "Named drawing work %.3f ms/tick, %.2f%% of gap at zero cost. Shared DMA and video excluded.\n", (pixels+walker)/ms, 100*(pixels+walker)/ms/gap
    }
    print "ms/tick  I-misses/tick  phase and symbol"
    for(i=0;i<15;i++) {
        best=""
        for(k in byName) if(!best || byName[k]>byName[best] || (byName[k]==byName[best] && k<best)) best=k
        if(!best) break
        printf "%7.3f  %13.1f  %s\n",byName[best]/ms,miss[best]/ticks,best
        delete byName[best]
    }
}
