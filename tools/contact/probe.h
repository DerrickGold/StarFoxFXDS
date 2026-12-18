/* Host-only measurement of the object contact job ($7E:4F4C, called by the
 * renderer wrapper before its GO poll). Included by port/game.c before
 * schedule.h when SF_CONTACT_PROBE is defined (tools/contact/probe.sh).
 * The guest runs unchanged: the host log must equal build/host/corneria.log.
 *
 * Per job (first non-nested checkpoint at $7E:4F4C up to the first one
 * outside the job's code at $7E:4F4C..$7E:5C71) and per pair loop call
 * ($7E:52C4 or the $7E:52A6 fall-through, up to the $7E:579C RTS block)
 * it counts checkpoints,
 * Super FX grants, GSU stops, interrupts and host yields. A pair loop call
 * with an interrupt, a yield or a stop inside is one the native loop
 * (port/contact.h) must leave to the generated code. Interrupt handlers that
 * run inside a job are diffed against a WRAM snapshot to list the bytes they
 * change. Output: SF_CONTACT_JOBS (CSV, one line per job) and a summary on
 * stderr. */
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t tick0, tick1, blocks, nested, grants, granted, stops, irqs, nmis, yields;
    uint32_t calls, busy_calls, call_blocks, call_grants;
    uint8_t i_flag, go, native;
} ContactProbeJob;

static struct {
    bool init, in_job, in_call, call_busy;
    ContactProbeJob job;
    FILE *csv;
    uint64_t jobs, straddle, with_irq, with_nmi, with_yield, with_stop, blocks, grants;
    uint64_t calls, busy_calls, call_blocks, call_grants, call_irq, call_yield, call_stop;
    uint64_t i_set, outside_irqs, handler_runs;
    uint32_t call_tick;
    uint8_t before[0x20000];
    uint8_t changed[0x20000];
} cp;

static void contact_probe_finish(void)
{
    if (cp.csv) fclose(cp.csv);
    fflush(stdout);
    fprintf(stderr, "contact jobs %llu, ticks crossed %llu, with IRQ %llu, NMI %llu, yield %llu, "
                    "GSU stop %llu, I set %llu\n",
            (unsigned long long)cp.jobs, (unsigned long long)cp.straddle,
            (unsigned long long)cp.with_irq, (unsigned long long)cp.with_nmi,
            (unsigned long long)cp.with_yield, (unsigned long long)cp.with_stop,
            (unsigned long long)cp.i_set);
    fprintf(stderr, "contact blocks %llu, grants inside jobs %llu, handlers run inside jobs %llu\n",
            (unsigned long long)cp.blocks, (unsigned long long)cp.grants,
            (unsigned long long)cp.handler_runs);
    fprintf(stderr, "pair loop calls %llu, with an event %llu (IRQ %llu, yield %llu, stop %llu), "
                    "blocks %llu, grants %llu\n",
            (unsigned long long)cp.calls, (unsigned long long)cp.busy_calls,
            (unsigned long long)cp.call_irq, (unsigned long long)cp.call_yield,
            (unsigned long long)cp.call_stop, (unsigned long long)cp.call_blocks,
            (unsigned long long)cp.call_grants);
    fprintf(stderr, "WRAM bytes changed by handlers inside jobs:");
    for (unsigned a = 0; a < sizeof cp.changed; ) {
        if (!cp.changed[a]) { ++a; continue; }
        unsigned b = a;
        while (b < sizeof cp.changed && cp.changed[b]) ++b;
        fprintf(stderr, " %05x-%05x", a, b - 1);
        a = b;
    }
    fprintf(stderr, "\n");
}

static void contact_probe_close_call(void)
{
    if (!cp.in_call) return;
    cp.in_call = false;
    ++cp.calls;
    ++cp.job.calls;
    if (cp.call_busy) { ++cp.busy_calls; ++cp.job.busy_calls; }
}

static void contact_probe_close_job(void)
{
    contact_probe_close_call();
    cp.in_job = false;
    cp.job.tick1 = g_sf.ticks;
    ++cp.jobs;
    cp.straddle += cp.job.tick1 != cp.job.tick0;
    cp.with_irq += cp.job.irqs != 0;
    cp.with_nmi += cp.job.nmis != 0;
    cp.with_yield += cp.job.yields != 0;
    cp.with_stop += cp.job.stops != 0;
    cp.i_set += cp.job.i_flag;
    cp.blocks += cp.job.blocks;
    cp.grants += cp.job.grants;
    if (cp.csv) {
        const ContactProbeJob *j = &cp.job;
        fprintf(cp.csv, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
                j->tick0, j->tick1, j->blocks, j->nested, j->grants, j->granted, j->stops,
                j->irqs, j->nmis, j->yields, j->calls, j->busy_calls, j->call_blocks,
                j->call_grants, j->i_flag, j->go, j->native);
    }
}

static void contact_probe_block(const CpuState *cpu, uint32_t token)
{
    const uint32_t pc = token & 0xffffffu;
    if (!cp.init) {
        cp.init = true;
        const char *path = getenv("SF_CONTACT_JOBS");
        if (path && (cp.csv = fopen(path, "w")))
            fputs("tick0,tick1,blocks,nested,grants,granted,stops,irqs,nmis,yields,"
                  "calls,busy_calls,call_blocks,call_grants,i_flag,go,native\n", cp.csv);
        atexit(contact_probe_finish);
    }
    if (inside_irq) {
        if (cp.in_job) ++cp.job.nested;
        return;
    }
    if (!cp.in_job) {
        if (pc != 0x7e4f4c) return;
        memset(&cp.job, 0, sizeof cp.job);
        cp.in_job = true;
        cp.job.tick0 = g_sf.ticks;
        cp.job.i_flag = cpu->_flag_I;
        cp.job.go = (gsu.sfr & SR_GSU_GO) != 0;
    } else if (pc < 0x7e4f4c || pc >= 0x7e5c72) {
        contact_probe_close_job();
        return;
    }
    ++cp.job.blocks;
#if SF_GPU3D
    cp.job.native |= sf_g3.active;
#endif
    if (pc == 0x7e52c4 || pc == 0x7e52a6) {
        contact_probe_close_call();
        cp.in_call = true;
        cp.call_busy = false;
        cp.call_tick = g_sf.ticks;
    }
    if (cp.in_call) {
        ++cp.call_blocks;
        ++cp.job.call_blocks;
        if (pc == 0x7e579c) contact_probe_close_call();
    }
}

static void contact_probe_grant(unsigned n, bool done)
{
    if (!cp.in_job) return;
    ++cp.job.grants;
    cp.job.granted += n;
    if (cp.in_call) {
        ++cp.call_grants;
        ++cp.job.call_grants;
    }
    if (done) {
        ++cp.job.stops;
        if (cp.in_call) { cp.call_busy = true; ++cp.call_stop; }
    }
}

static void contact_probe_yield(void)
{
    if (!cp.in_job) return;
    ++cp.job.yields;
    if (cp.in_call) { cp.call_busy = true; ++cp.call_yield; }
}

/* Rename the scheduler's grant and yield entry points for the rest of the
 * adapter. Registering another checkpoint keeps every block on the
 * ordinary path, which the fast paths only shortcut. */
static unsigned contact_probe_step(SrGsu *g, unsigned budget)
{
    const unsigned n = sf_gsu_step(g, budget);
    contact_probe_grant(n, !(g->sfr & SR_GSU_GO));
    return n;
}
#undef sf_gsu_step
#define sf_gsu_step contact_probe_step

static void contact_probe_suspend(void *context)
{
    contact_probe_yield();
    suspend(context);
}
#define suspend contact_probe_suspend

static void checkpoint(CpuState *cpu, uint32_t pc);
static void contact_probe_checkpoint(CpuState *cpu, uint32_t pc)
{
    contact_probe_block(cpu, pc);
    checkpoint(cpu, pc);
}

#define SF_CONTACT_PROBE_IRQ(vector, begin) contact_probe_interrupt(vector, begin)
static void contact_probe_interrupt(uint32_t vector, bool begin)
{
    if (!cp.in_job) {
        if (begin) ++cp.outside_irqs;
        return;
    }
    if (begin) {
        if (vector == 0x0108) ++cp.job.nmis; else ++cp.job.irqs;
        if (cp.in_call) { cp.call_busy = true; ++cp.call_irq; }
        memcpy(cp.before, g_ram, sizeof cp.before);
        return;
    }
    ++cp.handler_runs;
    for (unsigned a = 0; a < sizeof cp.before; ++a)
        if (g_ram[a] != cp.before[a]) cp.changed[a] = 1;
}
