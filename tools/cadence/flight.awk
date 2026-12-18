# Compare post-scanout ARM9 WRAM with the matching host replay. Read at
# RtlRunFrame entry, when the previous tick has completed. Start in R0
# belongs to the tick about to run. The scoreboard checks both clocks.
function fail(msg) { bad=1; print msg > "/dev/stderr"; exit 1 }
function hex(s,     i,n,k) {
    for(i=1;i<=length(s);i++) {
        k=index("0123456789abcdef",tolower(substr(s,i,1)))
        if(!k) fail("bad host number " s)
        n=n*16+k-1
    }
    return n
}
FILENAME == ARGV[1] {
    if ($1=="Corneria" && $2=="Start") {
        pulses++
        for(i=$7-1;i<$7+8;i++) pressed[i]=8
    }
    if ($1 ~ /^tick=/) {
        for(i=1;i<=NF;i++){ split($i,q,"="); field[q[1]]=q[2] }
        t=field["tick"]+0
        if(t!=++ticks) fail("host tick sequence broken")
        phase[t]=hex(field["phase"])
        frame[t]=hex(field["frame"])
        split(field["buffers"],b,"/")
        pair[t]=hex(b[1])+65536*hex(b[2])
        steps[t]=field["ins"]%4294967296
        if(pulses==8 && field["mode"]==2 && phase[t]==6) {
            if(!first && frame[t]==402) {
                first=t
                # GPU3D builds (-v gpu3d=1) draw the picture outside VRAM.
                if((field["vram"]!="158e5de5" && !gpu3d) || field["cgram"]!="3815bb71") fail("wrong flight start")
            }
            if(first && !last && frame[t]==627) {
                last=t
                if((field["vram"]!="402364f2" && !gpu3d) || field["cgram"]!="3815bb71") endMismatch=1
            }
        }
    }
    next
}
FNR==1 {
    FS=","
    if(!first || !last || pulses!=8) fail("host never matched Corneria")
    if($0 !~ /guest_keys,entry_r0,watch_/) fail("guest trace needs input and state observations")
    next
}
{
    t=FNR-2
    # Faults after the score window still invalidate the run.
    if(NF!=18 || $1!=t || $3!=t || (t && $4<=clock)) fail("missing guest boundary " t)
    if($11!=pressed[t]+0 || int($12/8)%2!=int($11/8)%2) fail("wrong input at boundary " t)
    if($16 || $17) fail("runtime or Super FX fault at " t)
    if(t && t<=ticks && ($13%256!=phase[t] || $14%65536!=frame[t] || $15!=pair[t] || $18!=steps[t])) {
        fail(sprintf("host/ARM9 mismatch at %d, phase %02x/%02x frame %d/%d buffers %08x/%08x steps %.0f/%.0f",
          t,phase[t],$13%256,frame[t],$14%65536,pair[t],$15,steps[t],$18))
    }
    clock=$4
    if(t>last) next
    if(t==0) origin=$4
    if(t==first) begin=$4
    # Use completed picture boundaries to show sustained progress. These
    # splits are diagnostic and never substitute for the 225-update score.
    if(t>first && phase[t]==6) {
        if(frame[t]==477 && !split1) split1=$4
        if(frame[t]==552 && !split2) split2=$4
    }
    if(t>first && frame[t]!=frame[t-1]) changes++
    if(t>first && pair[t]!=pair[t-1]) flips++
    finish=$4; seen=t
}
END {
    if(bad) exit 1
    if(windowOnly) {
        if(!first || !last || pulses!=8) fail("missing host flight anchors")
        print first, last
        exit 0
    }
    if(seen!=last || !last || changes!=225 || flips!=225) fail("incomplete Corneria window")
    seconds=(finish-begin)/67027964
    reference=900/60.098811862
    if (requireThrough && (ticks<requireThrough || FNR-2<requireThrough))
        fail("incomplete post-flight check through " requireThrough)
    printf "Checked host and ARM9 through tick %d, checked faults through tick %d\n", (ticks<FNR-2?ticks:FNR-2), FNR-2
    printf "Excluded before flight, guest tick 0..%d (startup, audio loading, menus and approach) %.3f s\n",first,(begin-origin)/67027964
    if(begin<split1 && split1<split2 && split2<finish)
        printf "Flight only, successive groups of 75 updates %.3f / %.3f / %.3f s\n", (split1-begin)/67027964,(split2-split1)/67027964,(finish-split2)/67027964
    if(endMismatch || exact!=1) printf "Unverified timing only. "
    printf "Corneria %d..%d, %d updates and %d flips, %.3f s vs %.3f s original, %.2f updates/s, %.2f%% speed\n",
        first,last,changes,flips,seconds,reference,changes/seconds,100*reference/seconds
    if(endMismatch) fail("wrong flight end VRAM or palette")
    if(exact!=1) fail("missing or mismatched full Corneria reference")
}
