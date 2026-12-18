# Map the measured ARM instruction to its enclosing guest switch case.
# A shared epilogue, scalar target or switch has no single guest owner.
function fail(msg) { print msg > "/dev/stderr"; bad=1; exit 1 }
function hex(s,  n,i,d) {
    for(i=1;i<=length(s);i++) {
        d=index("0123456789abcdef",tolower(substr(s,i,1)))-1
        if (d<0) fail("Invalid hex " s)
        n=16*n+d
    }
    return n
}
FILENAME==ARGV[1] {
    if(NF==4 && $3~/^[tT]$/ && $4 ~ /^page_(cycle_)?[[:xdigit:]]+$/) {
        base[$4]=hex($1); size[$4]=hex($2)
    }
    next
}
FILENAME==ARGV[2] {
    if ($1=="#define" && $2=="SR_GSU_DISPATCH_BIAS") {
        bias=$3+0
        if (bias<0 || bias>=1024 || bias%256) fail("Invalid dispatch bias")
    }
    if ($1=="static" && $3~/^page_/) {
        name=$3; sub(/\(.*/,"",name)
        component=(name ~ /^page_cycle_/)
        page=component ? 0 : hex(substr(name,6))*1024-bias
        shared=1
    }
    if (component && $1=="case" && $5=="guest" && $6=="PC") {
        shared=0; guest=hex($7)
    }
    if ($1=="case" && $2~/^0x/) {
        # Merged dispatch functions switch on the full unmodified PC.
        origin=($4=="/*" && $5=="guest" && $6=="PC" ? 0 : page)
        shared=0; guest=origin+hex(substr($2,3,length($2)-3))
    }
    if ($1~/^(scalar_.*:|invoke_.*:|default:|restart:)$/ || $0=="}") shared=1
    owner[FNR]=shared ? 0 : guest
    next
}
FILENAME==ARGV[3] {
    if ($1=="Disassembly") {
        name=$4; sub(/^\.text\./,"",name); sub(/:$/,"",name); line=0
    }
    if (!(name in base)) next
    if (match($0,/\/program\.c:[0-9]+/)) line=substr($0,RSTART+11,RLENGTH-11)+0
    else if ($0~/\.[ch]:[0-9]+/) line=0
    if ($1~/^[[:xdigit:]]+:$/ && $2~/^[[:xdigit:]]+$/) {
        offset=hex(substr($1,1,length($1)-1))
        if(offset>=size[name]) fail("Page layout changed " name)
        pc=base[name]+offset
        arm[pc]=name
        label[pc]=owner[line]+0
    }
    next
}
FILENAME==ARGV[4] {
    if ($2~/^<page_(cycle_)?[[:xdigit:]]+>:$/) {inside=1; next}
    if (!$0 || $2~/^<.*>:$/) inside=0
    if (inside && $1~/^[[:xdigit:]]+:$/ && $2~/^[[:xdigit:]]+$/) {
        pc=hex(substr($1,1,length($1)-1))
        binary[pc]=hex($2)
    }
    next
}
FNR==1 {
    FS=","; $0=$0
    if (FILENAME==ARGV[5] && $1!="start") fail("Missing profile.csv")
    if (FILENAME==ARGV[6] && ($1!="phase" || $4!="opcode" || $10!="model" || $17!="ifill")) fail("Missing sites.csv")
    next
}
FILENAME==ARGV[5] {
    ticks=$2-$1
    if (FNR!=2 || ticks<=0 || ticks!=$3 || ticks!=$4) fail("Incomplete window")
    next
}
$1=="frame" && ($2 in binary) {
    if (!($2 in arm) || $4!=binary[$2]) fail("Measured code mismatch at " $2)
    k=arm[$2] "," sprintf("%06x",label[$2])
    cycles[k]+=$10; steps[k]+=$5; fills[k]+=$17; count++
}
END {
    if (bad) exit 1
    if (!ticks || !count) fail("No sampled GSU pages")
    print "page,guest_case,steps_per_tick,ms_per_tick,ifill_ms_per_tick"
    for(k in cycles) printf "%s,%.6f,%.9f,%.9f\n",k,steps[k]/ticks,cycles[k]/(ticks*67027.964),fills[k]/(ticks*67027.964)
}