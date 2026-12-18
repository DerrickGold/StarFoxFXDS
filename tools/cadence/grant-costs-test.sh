#!/bin/sh
# Synthetic ARM9 calls only. No game image or emulator is required.
set -eu
export LC_ALL=C
cd "$(dirname "$0")"
d=$(mktemp -d "${TMPDIR:-/tmp}/grant-costs.XXXXXXXX")
trap 'rm -rf "$d"' 0
trap 'exit 1' HUP INT TERM

cat >"$d/requests" <<'EOF'
launch,starts,complete,single_grant,sync_only,cross_tick,grants,instructions,before_poll,sync_poll,deferred_poll,after_poll,region,scalar
000100,2,2,1,1,1,3,14,5,5,4,0,12,2
000abc,1,1,1,1,0,1,44,0,44,0,0,40,4
EOF

# Idle, a split request with an empty call, a blocked start followed by
# one grant, then a costlier single grant. Watch words have noisy high bits.
cat >"$d/spans" <<'EOF'
tick,lr,arg0,arg1,result,begin,end,steps,model,imiss,rmiss,wmiss,ifill,rfill,irq_steps,irq_model,in0,out0,in1,out1,in2,out2
5,33,33600000,48,0,1,121,55,100,4,3,2,2,3,10,20,16777472,33554688,256,512,65536,524288
6,33,33600000,48,5,150,270,55,100,4,3,2,2,3,10,20,16777472,33554691,257,512,65568,524320
6,33,33600000,48,0,300,420,55,100,4,3,2,2,3,10,20,16777475,33554691,256,512,65568,524320
7,33,33600000,48,4,450,570,55,100,4,3,2,2,3,10,20,16777475,33554432,256,512,65568,524288
8,33,33600000,48,0,600,720,55,100,4,3,2,2,3,10,20,16777472,33554688,257,512,65568,524320
8,33,33600000,48,5,750,870,55,100,4,3,2,2,3,10,20,16777472,33554432,256,512,65568,524288
9,33,33600000,48,44,900,1920,55,1000,4,3,2,2,3,10,20,16779964,33554432,257,512,65568,524288
EOF

cat >"$d/expected" <<'EOF'
launch,model_ms_per_tick,elapsed_ms_per_tick,irq_model_ms_per_tick,starts,complete,single_grant,cross_tick,calls,grants,budget,retired,steps,imiss,rmiss,wmiss,ifill,rfill,irq_steps,model,elapsed,irq_model
000abc,0.001491915,0.001521753,0.000029838,1,1,1,0,1,1,48,44,55,4,3,2,2,3,10,1000,1020,20
000100,0.000447574,0.000537089,0.000089515,2,2,1,1,3,3,144,14,165,12,9,6,6,9,30,300,360,60
empty,0.000447574,0.000537089,0.000089515,0,0,0,0,3,0,144,0,165,12,9,6,6,9,30,300,360,60
EOF

grant_costs() {
    awk -F, -v board=33600000 -v go=32 -v ticks=10 -f grant-costs.awk "$d/requests" "$1"
}
grant_costs "$d/spans" >"$d/actual"
diff -u "$d/expected" "$d/actual"

# Mutate one span field. Reject silent truncation or a partially printed report.
reject_span() {
    awk -F, -v OFS=, -v row="$1" -v col="$2" -v value="$3" \
        'NR == row { $col = value } 1' "$d/spans" >"$d/bad"
    if grant_costs "$d/bad" >"$d/actual" 2>"$d/error" ||
       test -s "$d/actual" || ! grep -Fq "$4" "$d/error"; then
        echo "Expected rejection for row $1 field $2 ($4)" >&2
        cat "$d/error" >&2
        exit 1
    fi
}
reject_span 3 3 0 'board'
reject_span 3 5 49 'budget'
reject_span 3 5 6 'instructions'
reject_span 3 19 0 'missing start'
reject_span 4 18 0 'empty call'
reject_span 5 17 0 'continuation'
reject_span 5 1 6 'cross_tick'
reject_span 7 17 0 'overlapping launch'
reject_span 8 6 800 'unordered'
reject_span 8 22 32 'unfinished launch'
cat >"$d/sequence" <<'EOF'
000100,6,0,5,1,0
000100,7,2,4,0,1
000100,8,1,5,1,1
000abc,9,1,44,1,1
EOF
check_order() {
    awk -F, -v board=33600000 -v go=32 -v ticks=10 -v start=4 \
        -v sequence="$d/sequence" -v phases="$d/phases" \
        -f grant-costs.awk "$d/requests" "$d/spans" >"$d/actual"
}
check_order
diff -u "$d/expected" "$d/actual"
grep -q '^000100,deferred_poll,1,4,0.000149191,' "$d/phases"
sed 's/000100,6,0/000100,7,0/' "$d/sequence" >"$d/wrong"
mv "$d/wrong" "$d/sequence"
if check_order 2>"$d/error" || test -s "$d/actual"; then exit 1; fi
grep -q 'grant order' "$d/error"
echo 'grant-costs tests passed'
