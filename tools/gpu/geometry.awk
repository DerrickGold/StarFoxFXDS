# Diagnostic grouping for the US revision 2 image. Never used by generation.
NR==1 {
    if ($2!="guest_case" || $4!="ms_per_tick") {bad=1; exit 1}
    next
}
{
 pc="x"$2
 if(pc>="x018938" && pc<="x018a4a") k="transform"
 else if(pc>="x018a4b" && pc<="x018b80") k="projection"
 else if(pc>="x01919a" && pc<="x019255") k="facing"
 else if(pc>="x018d14" && pc<="x018eb8") k="assemble"
 else if(pc>="x01a010" && pc<="x01a354") k="clip"
 else if(pc>="x01a681" && pc<="x01a783") k="walk"
 else if(pc=="x000000") k="shared"
 else k="other"
 ms[k]+=$4; steps[k]+=$3; fill[k]+=$5
}
END {
    if (bad || NR<2) exit 1
    print "Guest work   steps/tick    ms/tick  I-fill ms"
    for(k in ms) {
        printf "%-11s %10.3f %10.4f %10.4f\n",k,steps[k],ms[k],fill[k]
        t+=ms[k]
    }
    printf "GSU pages total %.4f ms/tick\n",t
}
