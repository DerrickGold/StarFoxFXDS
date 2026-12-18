# Rank profiled sites by symbol. Inputs: `nm -n -S` of the matching ELF,
# then a runner sites file: ARM9 sites.csv (model cycles at 67.028 MHz,
# phases frame/outside) or ARM7 arm7-sites.csv (cycles at 33.514 MHz).
#   awk -f tools/loading/symbols.awk build/measure/ld1.nm build/measure/ld1-pc/sites.csv
# Prints seconds, share and steps per symbol and phase, largest first.
function hex(s,    i,n,d) {
    n=0
    for(i=1;i<=length(s);i++) { d=index("0123456789abcdef",tolower(substr(s,i,1)))-1; n=16*n+d }
    return n
}
function symbol(pc,    lo,hi,mid) {
    lo=0; hi=count+1
    while(lo+1<hi) { mid=int((lo+hi)/2); if(addr[mid]<=pc) lo=mid; else hi=mid }
    return (lo && pc<limit[lo]) ? name[lo] : sprintf("[unmapped %08x]", int(pc/4096)*4096)
}
FILENAME==ARGV[1] {
    if(NF==4 && $3~/^[tTwW]$/ && hex($2)>0) { addr[++count]=hex($1); limit[count]=hex($1)+hex($2); name[count]=$4 }
    next
}
FNR==1 { FS=","; $0=$0; arm7=($1=="pc"); next }
{
    if(arm7) { key=symbol($1+0); c=$6; s=$4 }
    else { key=$1 " " symbol($2+0); c=$10; s=$5 }
    cyc[key]+=c; steps[key]+=s; total+=c
}
END {
    hz=arm7 ? 33513982 : 67027964
    printf "total %.3f s (%s)\n", total/hz, arm7 ? "ARM7 cycles" : "ARM9 model"
    sorter="sort -rn | head -n " (top ? top : 45)
    for(k in cyc) printf "%9.3f s %6.2f%% %12d steps  %s\n", cyc[k]/hz, 100*cyc[k]/total, steps[k], k | sorter
    close(sorter)
}
