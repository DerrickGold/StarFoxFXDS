# Join complete host Super FX requests to ARM9 sr_gsu_step calls from the
# same window. One row per launch PC, sorted by exclusive modeled cost.
# Elapsed includes IRQs and stalls. Never add it to either modeled column.
function fail(msg) {
    print "grant-costs: " FILENAME ":" FNR ": " msg > "/dev/stderr"
    bad = 1
    exit 1
}
function check(k, col, value) {
    if (expected[k,col] != value+0)
        fail(sprintf("%s %s: host %.0f, spans %.0f", k, label[col], expected[k,col], value))
}
# Optional ordered host grants let us measure exactly when work is issued.
# Budget alone cannot distinguish a synchronous poll from a deferred one.
function match_grant(key, begin, stop,    row, fields, phase, tag) {
    if ((getline row < sequence) != 1 || split(row,fields,",") != 6 ||
        length(fields[1]) != 6 || tolower(fields[1]) != key || fields[2] !~ /^[0-9]+$/ ||
        fields[2] != $1 || fields[3] !~ /^[0-3]$/ || fields[4] !~ /^[0-9]+$/ ||
        fields[5] !~ /^[01]$/ || fields[6] !~ /^[01]$/ ||
        fields[4] != $5 || fields[5] != begin || fields[6] != stop)
        fail("grant order, tick, count or launch boundary differs at tick " $1)
    phase = fields[3]+0
    tag = key SUBSEP phase
    ++phaseCalls[tag]
    phaseRetired[tag] += $5
    phaseModel[tag] += $9
    phaseSteps[tag] += $8
    phaseIFill[tag] += $13
    phaseDFill[tag] += $14
    if (begin) synchronous = 1
    if (phase != 1) synchronous = 0
    if (stop) syncCount[key] += synchronous
}
BEGIN {
    if (phases != "" && sequence == "") fail("phase output requires ordered host grants")
    if (start != "" && start !~ /^[0-9]+$/) fail("invalid starting boundary")
    split("before_poll,sync_poll,deferred_poll,after_poll", phaseName, ",")
    if (ARGC != 3 || board !~ /^[0-9]+$/ || !board || board > 4294967295 ||
        go !~ /^[0-9]+$/ || !go || go > 32768 || ticks !~ /^[0-9]+$/ || !ticks)
        fail("expected -v board=... -v go=... -v ticks=... requests.csv spans.csv")
    for (bit=1; bit<go; bit*=2) {}
    if (bit != go) fail("GO must be one status bit")
    requestHeader = "launch,starts,complete,single_grant,sync_only,cross_tick,grants,instructions,before_poll,sync_poll,deferred_poll,after_poll,region,scalar"
    spanHeader = "tick,lr,arg0,arg1,result,begin,end,steps,model,imiss,rmiss,wmiss,ifill,rfill,irq_steps,irq_model,in0,out0,in1,out1,in2,out2"
    split(requestHeader, label, ",")
    ms = 67027.964 * ticks
}
FILENAME == ARGV[1] {
    if (FNR == 1) {
        if ($0 != requestHeader) fail("expected host requests.csv header")
        next
    }
    k = tolower($1)
    if (NF != 14 || length(k) != 6 || k ~ /[^0-9a-f]/ || k in host) fail("invalid or duplicate launch " k)
    for (i=2; i<=NF; ++i) {
        if ($i !~ /^[0-9]+$/) fail("invalid host " label[i])
        expected[k,i] = $i+0
    }
    if (!$2 || $2 != $3 || $4+$6 > $3 || $5 > $3 || $7 < 2*$3-$4 ||
        $7 > $8 || $9+$10+$11+$12 != $8 || $13+$14 > $8)
        fail("partial or inconsistent host totals for " k)
    host[k] = 1
    ++entries
    next
}
FNR == 1 {
    if (!entries || $0 != spanHeader) fail("expected host data followed by spans.csv header")
    next
}
{
    if (NF != 22) fail("expected 22 span fields")
    for (i=1; i<=NF; ++i)
        if ($i !~ /^[0-9]+$/ || $i > 9007199254740991) fail("invalid decimal field " i)
    if ($3 != board || $5 > $4 || $4 > 4294967295) fail("wrong board or invalid budget/result")
    if (!rows) firstTick = start == "" ? $1 : start+1
    if ($1 < lastTick || $1-firstTick >= ticks || $6 < lastEnd || $7 <= $6)
        fail("out-of-window, overlapping or unordered calls")
    ++rows
    lastTick = $1
    lastEnd = $7

    # The emulator watches machine words starting at the field address.
    pc = $17 % 16777216
    post = $18 % 16777216
    starting = $19 % 256
    started = $20 % 256
    running = int(($21 % 65536) / go) % 2
    remains = int(($22 % 65536) / go) % 2
    if (starting > 1 || started > 1 || (active && (starting || !running || pc != resume)))
        fail(sprintf("broken continuation at tick %.0f PC %06x, expected %06x", $1, pc, resume))
    if (!$5) {
        # An empty call contributes time but no host grant. A blocked
        # first instruction can consume starting without retiring it.
        if (pc != post || running != remains || started > starting)
            fail("empty call changed PC, GO or introduced a launch")
        if (starting && !started) {
            if (!$4 || !running || pending) fail("invalid blocked launch")
            pending = 1
            pendingPC = pc
        }
        k = "empty"
    } else {
        if (!running || started) fail("retired work without GO or still starting")
        if (starting || pending) {
            if (active || (pending && (starting || pc != pendingPC))) fail("overlapping launch")
            active = 1
            pending = 0
            entry = sprintf("%06x", pc)
            if (!(entry in host)) fail("unknown launch " entry)
            ++starts[entry]
            first = $1
            trips = 0
        }
        if (!active) fail(sprintf("missing start before PC %06x", pc))
        k = entry
        ++trips
        ++grants[k]
        if (sequence != "") match_grant(k, trips == 1, !remains)
        resume = post
        if (!remains) {
            ++complete[k]
            single[k] += (trips == 1)
            cross[k] += ($1 != first)
            active = 0
        }
    }
    ++calls[k]
    budget[k] += $4
    retired[k] += $5
    elapsed[k] += $7-$6
    steps[k] += $8
    cycles[k] += $9
    imiss[k] += $10
    rmiss[k] += $11
    wmiss[k] += $12
    ifill[k] += $13
    rfill[k] += $14
    irqSteps[k] += $15
    irqModel[k] += $16
}
END {
    if (bad) exit 1
    if (!rows || active || pending) fail("empty window or unfinished launch " entry)
    if (sequence != "") {
        if ((getline extra < sequence) != 0) fail("unmatched ordered host grants")
        close(sequence)
    }
    for (k in host) {
        if (sequence != "") {
            for (i=0; i<4; ++i) check(k, 9+i, phaseRetired[k,i])
            check(k, 5, syncCount[k])
        }
        check(k, 2, starts[k])
        check(k, 3, complete[k])
        check(k, 4, single[k])
        check(k, 6, cross[k])
        check(k, 7, grants[k])
        check(k, 8, retired[k])
    }
    if (phases != "") print "launch,phase,grants,retired,model_ms_per_tick,ifill_ms_per_tick,rfill_ms_per_tick,arm9_steps_per_retired,model_cycles_per_retired" > phases
    print "launch,model_ms_per_tick,elapsed_ms_per_tick,irq_model_ms_per_tick,starts,complete,single_grant,cross_tick,calls,grants,budget,retired,steps,imiss,rmiss,wmiss,ifill,rfill,irq_steps,model,elapsed,irq_model"
    while (1) {
        best = ""
        for (k in calls) if (!(k in shown) && (best == "" || cycles[k] > cycles[best] ||
                 (cycles[k] == cycles[best] && k < best))) best = k
        if (best == "") break
        k = best
        shown[k] = 1
        if (phases != "") for (i=0; i<4; ++i) {
            tag = k SUBSEP i
            if (phaseCalls[tag])
                printf "%s,%s,%.0f,%.0f,%.9f,%.9f,%.9f,%.6f,%.6f\n", k, phaseName[i+1],
                    phaseCalls[tag], phaseRetired[tag], phaseModel[tag]/ms, phaseIFill[tag]/ms,
                    phaseDFill[tag]/ms, phaseSteps[tag]/phaseRetired[tag],
                    phaseModel[tag]/phaseRetired[tag] > phases
        }
        printf "%s,%.9f,%.9f,%.9f", k, cycles[k]/ms, elapsed[k]/ms, irqModel[k]/ms
        printf ",%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f", starts[k], complete[k], single[k], cross[k], calls[k], grants[k], budget[k], retired[k]
        printf ",%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f\n", steps[k], imiss[k], rmiss[k], wmiss[k], ifill[k], rfill[k], irqSteps[k], cycles[k], elapsed[k], irqModel[k]
    }
}
