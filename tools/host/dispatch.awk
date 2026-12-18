# Cross-check every destination, including empty dispatches, against the
# existing independently accumulated PC totals. Input work.csv, edges.csv.
BEGIN { FS = "," }
NR == FNR {
    if (FNR == 1 && $0 != "launch,pc,kind,visits,instructions") exit 1
    if ($3 == "dispatch" || $3 == "page") {
        target[$1,$2,$3] += $4
        total += $4
    }
    next
}
FNR == 1 {
    if ($0 != "launch,from,previous,target,next,route,visits,left_le_4,first_instructions") exit 1
    header = 1
    next
}
{
    if (NF != 9 || $6 !~ /^(grant|cross|restart)$/ || $7 < 1 || $8 > $7) exit 1
    target[$1,$4,"dispatch"] -= $7
    if ($6 != "restart") target[$1,$4,"page"] -= $7
    hits[$6] += $7
    if ($5 == "scalar") scalar[$6] += $7
    tail[$6] += $8
}
END {
    if (!header || !total) exit 1
    for (k in target) if (target[k]) {
        print "Dispatch and PC counts differ", k, target[k] > "/dev/stderr"
        exit 1
    }
    n = split("grant cross restart", kind, " ")
    for (i = 1; i <= n; i++) {
        k = kind[i]
        printf "%-8s %10d dispatches %10d scalar %10d with <=4 credits\n", k, hits[k], scalar[k], tail[k]
    }
}
