/* Experimental CPU/board accounting. Included by the game adapter only.
 * Use the emitted estimates for both native and compact block entries.
 * No guest instruction fetch or timer lookup by scene or frame. */
#define SR_CLOCK_DIRECT_COSTS 1
/* Keep the hot checkpoint and its inlined arithmetic in the same
 * instruction set. The general scheduling path can stay in Thumb. */
#if SNESRECOMP_BLOCK_CLOCK_INLINE && SF_CLOCK_ITCM && !SNESDS_ITCM_EXECUTOR
#define SF_ARM_CHECKPOINT 1
#pragma GCC push_options
#pragma GCC target ("arm")
#pragma GCC optimize ("O2")
#endif
#include "snesrecomp/game/clock_inline.h"
typedef struct PendingBlock PendingBlock;
#if SF_ARM_CHECKPOINT && SR_CLOCK_INLINE_ENABLED
static bool estimate_pending(const PendingBlock *, uint32_t, uint32_t *)
    __attribute__((section(".itcm.estimate_pending"), long_call, noinline, target("arm"), optimize("O2")));
void cpu_trace_block_clocked(CpuState *, uint32_t)
    __attribute__((section(".itcm.cpu_trace_block_clocked"), long_call));
#if SF_COARSE
void sr_clock_checkpoint_try(CpuState *, uint32_t)
    __attribute__((section(".itcm.sr_clock_checkpoint_try"), long_call, noinline));
#endif
#endif
#include "sf_clocks.h"
#include "snes/dma.h"
#include "snes/snes.h"
#include "snesrecomp/gsu_timing.h"
#if SF_ARM_CHECKPOINT
#pragma GCC pop_options
#endif
#include "snesrecomp/hdma_clocks.h"

extern Snes *g_snes;

/* The entry and retirement callbacks run for every CPU block. The fit pass
 * sees these sections in its trial link before placing any extra functions.
 * With the shapes drawn natively (GPU3D=1) the Super FX pixel helpers leave
 * this memory (tools/env.sh), and the grant code has room here too. */
#if defined(SF_CLOCK_ITCM) && SF_CLOCK_ITCM && !SNESDS_ITCM_EXECUTOR
static void checkpoint(CpuState *, uint32_t) __attribute__((section(".itcm.checkpoint"), long_call));
static void retire_block(uint32_t) __attribute__((section(".itcm.retire_block"), long_call));
#if SF_GPU3D
static void run_grant(unsigned, bool, bool, bool) __attribute__((section(".itcm.run_grant"), long_call));
static void coarse_arm(void) __attribute__((section(".itcm.coarse_arm"), long_call));
static void interrupt(uint32_t) __attribute__((section(".itcm.interrupt"), long_call));
#endif
#endif

/* A pending charge matches GO directly. Neither EMPTY nor an asserted
 * IRQ can pass the same test, including while a handler is suspended. */
enum { CPU_BLOCK = 0, OVERLAPPED_BLOCK = SR_GSU_GO, EMPTY_BLOCK = 255 };
struct PendingBlock {
    uint32_t token;
    uint8_t mx, dp, db, charge;
};

static PendingBlock pending SNESRECOMP_HOT_BSS;
static SrGsuDeadline deadline SNESRECOMP_HOT_BSS;
static SrGsuTiming timing = { .last_line = UINT32_MAX };
static unsigned raster_line;
static bool calendar_due;

/* For a failure report: the common checkpoint leaves g_sf.pc alone, a store
 * to main memory for every block. */
static void current_block(void) {
    if (pending.charge != EMPTY_BLOCK) g_sf.pc = pending.token & 0xffffffu;
}

static void clock_dma(unsigned channel, const DmaChannel *c) {
    (void)channel;
#if SF_GPU3D && defined(SF_HOST)
    if (!c->fromB) sf_pic_check(&gsu, (uint32_t)c->aBank << 16 | c->aAdr, c->size);
#endif
    coarse_settle();
    if (!(gsu.sfr & SR_GSU_GO)) {
        deadline.limit = 0;
        timing.dma += 8u * (1u + (c->size ? c->size : 65536u));
    }
}

static inline unsigned current_pace(void) {
    return gsu.clsr ? 925u : 370u;
}

static inline PendingBlock capture_block(const CpuState *c, uint32_t token, uint8_t charge) {
    return (PendingBlock){token, 2 * c->m_flag + c->x_flag, (uint8_t)c->D, c->DB, charge};
}

/* Keep one copy of the complete table walk in the selected fast section.
 * A second consumer of the header can make GCC outline the walk into
 * ordinary text. Count is private so the op table can still be discarded. */
static bool estimate_pending(const PendingBlock *block, uint32_t next, uint32_t *clocks) {
#if SF_COARSE
    /* A coarse token carries its block's constant. Loop heads, contact
     * plans and unhinted checkpoints pass a plain PC: walk those. */
    if (block->token >> 24) {
        *clocks = sr_clock_coarse_clocks(block->token);
        return true;
    }
#endif
    uint32_t ops;
    return sr_clock_estimate_token(block->token, next, block->mx, block->dp,
                                   block->db, clocks, &ops);
}

static void retire_block(uint32_t next) {
    coarse_settle();
    if (pending.charge == EMPTY_BLOCK) return;
    uint32_t clocks;
    if (!estimate_pending(&pending, next, &clocks)) {
        g_sf.source = pending.token & 0xffffffu;
        g_sf.target = next;
        g_sf.error = pending.mx;
        fail(12);
    }
    if (pending.charge == OVERLAPPED_BLOCK) timing.concurrent += clocks;
    else timing.cpu += clocks;
    pending.charge = EMPTY_BLOCK;
}

static inline void begin_block(const CpuState *c, uint32_t pc) {
    /* The callback gets an ordinary PC. Hints live only for its duration
     * and nested interrupt callbacks restore the suspended token. */
#if SNESRECOMP_BLOCK_CLOCK_HINTS
    const uint32_t token = g_sr_clock_token;
    (void)pc;
#else
    const uint32_t token = pc;
#endif
    pending = capture_block(c, token, (gsu.sfr & SR_GSU_GO) ? OVERLAPPED_BLOCK : CPU_BLOCK);
}

/* CPU callbacks cannot re-enter the guest scheduler during IRQ service.
 * The nested observer only charges time. */
static void wait_for_line(void);
static void interrupt_block(const CpuState *cpu, uint32_t pc) {
    if (!inside_irq) return;
    retire_block(pc);
    begin_block(cpu, pc);
    if (pc == 0x03bd97) wait_for_line();
#if SF_COARSE && SR_CLOCK_INLINE_ENABLED
    /* No event can take the processor from a handler, so its time is only
     * counted: arm without a deadline. interrupt() settles at the end. */
    if (!(g_sr_runner_event_mask & SR_EVENT_MASK_EXECUTION_BLOCK)) {
        coarse.counter = pending.charge ? &timing.concurrent : &timing.cpu;
        coarse.start = coarse.left = INT32_MAX;
    }
#endif
}

static PendingBlock enter_handler(void) {
    coarse_settle();
    deadline.limit = 0;
    PendingBlock saved = pending;
    pending.charge = EMPTY_BLOCK;
    if (!(gsu.sfr & SR_GSU_GO)) timing.cpu += 58;
    return saved;
}

static void account_grant(unsigned pace, unsigned n, bool polling, bool synchronous, unsigned until) {
#if SF_HOST && defined(SF_GRANT_PROFILE)
    extern void sf_profile_grant(bool, bool, unsigned);
    sf_profile_grant(polling, synchronous, n);
#else
    (void)synchronous;
#endif
    const bool done = !(gsu.sfr & SR_GSU_GO);
    sr_gsu_retire_run(&timing, pace, n, done, polling, until);
    if (done) ++g_sf.done;
}

/* Lines earned by a native job belong to the old clock and calendar.
 * A STOP here completes the job before the interrupted poll gets a turn. */
static void settle_drawing(void) {
#if SF_GPU3D
    if (!sf_g3.active || !timing.running || !(gsu.sfr & SR_GSU_GO)) return;
    const unsigned pace = timing.defer_for ? timing.defer_pace : current_pace();
    const unsigned credit = sr_gsu_credit(&timing, pace);
    if (!credit) return;
    const unsigned until = sr_gsu_overlap_end(&timing);
    const unsigned n = sf_gsu_step(&gsu, credit);
    if (n) account_grant(pace, n, false, false,
                         until < SR_GSU_PERIOD ? until : SR_GSU_PERIOD - 1u);
#endif
}

static void end_period(unsigned line) {
    retire_block(0);
    deadline.limit = 0;
    settle_drawing();
    sr_gsu_next_period(&timing, g_snes->vIrqEnabled);
    raster_line = line;
    calendar_due = true;
}

/* Sample the HDMA estimate every eighth display frame in stable mode.
 * A moved raster interrupt also needs a new calendar at the new origin. */
static bool calendar_sample = true;
static void begin_scanout(void) {
#if SNESRECOMP_HDMA_STABLE_SPANS
    static unsigned frames;
    calendar_sample = !(frames++ & 7u);
#endif
    sr_hdma_clocks_hold(!calendar_sample);
}

static void finish_scanout(void) {
    static unsigned line = UINT32_MAX;
    coarse_settle();
    if (calendar_due && (calendar_sample || line != raster_line)) {
        deadline.limit = 0;
        settle_drawing();
        line = raster_line;
        sr_gsu_calendar(&timing, line, sr_hdma_line_clocks(), 225);
    }
    calendar_due = false;
}

/* The grant, suspension and completion path needs far more scratch
 * space than the common deferred or idle checkpoint. Keep that work
 * out of the caller's stack frame when the compiler supports it. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void run_grant(unsigned pace, bool polling, bool synchronous, bool irq_allowed) {
    deadline.limit = 0;
#if SF_GPU3D
    if (polling || (timing.defer_for && timing.defer_pace != pace)) {
        settle_drawing();
        if (!(gsu.sfr & SR_GSU_GO)) return;
    }
#endif
    sr_gsu_begin_run(&timing);
    unsigned until = sr_gsu_overlap_end(&timing);
    if (irq_allowed && !synchronous &&
        (timing.charged >= timing.ceiling * pace ||
         (!polling && until >= SR_GSU_PERIOD))) {
        cpu_yield_execution(suspend, NULL);
        if (!(gsu.sfr & SR_GSU_GO)) return;
        pace = current_pace();
        until = sr_gsu_overlap_end(&timing);
    }
    unsigned budget = sr_gsu_line_budget(&timing, pace, until, polling ? 16384u : 0u);
    unsigned n = budget ? sf_gsu_step(&gsu, budget) : 0;
    account_grant(pace, n, polling, synchronous, until);
#if SF_GPU3D
    /* A native drawing only counts down its time. Grant the rest at its end. */
    if (!polling && sf_g3.active) sr_gsu_defer(&timing, pace, sf_g3.remaining);
#endif
    if (polling && !n) fail(10);
}

/* The pre-existing guest poll sites distinguish a synchronous launch
 * wait from a wait after concurrent CPU work. Keep the former atomic
 * until the suspended DMA/GO protocol has an independent reference. */
static void timed_checkpoint(CpuState *cpu, uint32_t pc, bool polling, bool synchronous) {
    retire_block(pc);
    bool irq_allowed = !cpu->_flag_I && !cpu->emulation;
    if (!(gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ)) && irq_allowed &&
        g_snes->vIrqEnabled && g_sf.irq && sr_gsu_period_due(&timing))
        cpu_yield_execution(suspend, NULL);
    /* A suspension may have changed GO. Sample it again on return. */
    if (gsu.sfr & SR_GSU_GO) {
        const unsigned pace = current_pace();
        if (polling || !sr_gsu_deferred(&timing, pace))
            run_grant(pace, polling, synchronous, irq_allowed);
    }
    /* A suspended checkpoint has not executed the incoming block yet.
     * Refresh only after the final grant or suspension. Fast charges update
     * the live counter directly, so observers never see deferred time. */
    begin_block(cpu, pc);
#if SR_CLOCK_INLINE_ENABLED
    deadline = sr_gsu_deadline(&timing, pending.charge ? current_pace() : 0u);
#endif
}

#if SF_COARSE && SR_CLOCK_INLINE_ENABLED
/* COARSE=1: give try_checkpoint the room before the deadline that its
 * ordinary path would accept, in the counter that path would charge.
 * Leave it empty in any state the ordinary path refuses. */
static void coarse_arm(void) {
    coarse_settle();
    if (inside_irq || g_fail || gsu.fault || pending.charge == EMPTY_BLOCK ||
        (g_sr_runner_event_mask & SR_EVENT_MASK_EXECUTION_BLOCK) ||
        (gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ)) != pending.charge)
        return;
    const unsigned pace = pending.charge ? current_pace() : 0u;
    if (deadline.pace != pace) return;
    uint32_t *counter = pace ? &timing.concurrent : &timing.cpu;
    const uint32_t elapsed = *counter + deadline.bias;
    if (elapsed >= deadline.limit) return;
    coarse.counter = counter;
    coarse.start = coarse.left = deadline.limit - elapsed - 1u;
}
#endif
