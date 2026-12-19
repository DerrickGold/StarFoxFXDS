/* US revision 2. The main CPU retains its C and guest stacks across
 * video ticks. Both interrupt entries execute the code copied at reset. */
#include "sf_timing.h"
#include <stdio.h>
#include <stdlib.h>
#include "snesds.h"
#include "snesds_shared.h"
#include "snesrecomp/game/bootstrap.h"
#include "snesrecomp/game/cpu.h"
#include "snesrecomp/game/generated_support.h"
#include "snesrecomp/game/runtime.h"
#include "snesrecomp/game/trace.h"
#include "snesrecomp/game_runtime.h"
#include "snesrecomp/runner.h"
#include "funcs.h"
#include "ipl.h"
#include "sf_draw.h"
#if SF_POLYGONS
#include "polygon.h"
#endif
#if SF_CAMERA_PROBE && !defined(SF_HOST)
#include "../tools/gpu/early-live.h"
/* Observation is independent of acceptance by the existing renderer.
 * Never report any extra retired instructions to the GSU scheduler. */
static unsigned camera_offer(void *context, SrGsu *g, unsigned budget)
{
    sf_camera_observe(g);
    return sf_polygon(context, g, budget);
}
#endif

extern bool g_fail;
static const SnesRunnerApi *api;
static void *game_sp, *host_sp;
/* ARM9-only bookkeeping. Keep the board RAM and external watch block
 * in main memory for cartridge transfers and diagnostics. */
static SrGsu gsu SNESRECOMP_HOT_BSS;
/* Preserve naturally aligned transfers from the cartridge to VRAM. */
_Alignas(32) static uint8_t work[32768];
static const SnesDsGsu board = { &gsu, &g_sr_gsu_program, work, sizeof work };
static bool inside_irq SNESRECOMP_HOT_BSS;
static uint32_t resume_pc SNESRECOMP_HOT_BSS;
enum { kIrq = 0x010c, kNmi = 0x0108 };

/* Also readable via melonds-stock --dump without changing the guest ABI. */
volatile struct {
    uint32_t ticks, irq, done, pc, failure, source, target, error;
    uint32_t gsu_pc, gsu_fault, gsu_steps, phase, flip, stack, mx, display;
} g_sf;

static void status(void)
{
    g_sf.gsu_pc = gsu.fault ? gsu.fault_pc : gsu.pc;
    g_sf.gsu_fault = gsu.fault;
    g_sf.gsu_steps = (uint32_t)gsu.instructions;
    g_sf.phase = g_ram[0] | (g_ram[0x18bb] << 8) | (g_ram[0x1f10] << 16);
    g_sf.flip = g_ram[0x4a] | (g_ram[0x4b] << 8);
    g_sf.stack = g_cpu.S;
    g_sf.mx = 2 * g_cpu.m_flag + g_cpu.x_flag;
    g_sf.display = RtlGamePpuDisplayState();
}

#if SF_CLOCKS
static void current_block(void);
#else
#define current_block() ((void)0)
#endif

static _Noreturn void fail(unsigned reason)
{
    current_block();
    status();
    g_sf.failure = reason;
    printf("SF error %u at %lu PC %06lx\n%06lx -> %06lx M/X %lu S %04lx\n"
           "GSU %06lx fault %lu phase %lx\n", reason, (unsigned long)g_sf.ticks,
           (unsigned long)g_sf.pc, (unsigned long)g_sf.source, (unsigned long)g_sf.target,
           (unsigned long)g_sf.mx, (unsigned long)g_sf.stack, (unsigned long)g_sf.gsu_pc,
           (unsigned long)g_sf.gsu_fault, (unsigned long)g_sf.phase);
    fflush(stdout);
    abort();
}

static void observe(void *context, SrRunnerHandle *runner, const SrRunnerEvent *event)
{
    (void)context;
    (void)runner;
    if (event->type != SR_EVENT_ERROR) return;
    g_sf.source = event->source_pc24;
    g_sf.target = event->pc24;
    g_sf.error = event->error_code;
#ifdef SF_HOST
    fprintf(stderr, "Runner error %u (%s) at %06lx -> %06lx\n",
        (unsigned)event->error_code, event->label ? event->label : "no label",
        (unsigned long)g_sf.source, (unsigned long)g_sf.target);
#endif
    fail(1);
}

static void reset(void)
{
    CpuReturnScope scope;
    cpu_reset_scope_begin(&scope, &g_cpu);
    RecompReturn result = I_RESET_M1X1(&g_cpu);
    if (result == RECOMP_RETURN_TAILCALL)
        cpu_dispatch_pc_from(&g_cpu, g_tailcall_pc24, g_tailcall_miss_s, g_tailcall_src24);
    cpu_return_scope_end(&scope);
    fail(2);
}

#ifndef SF_COARSE
#define SF_COARSE 0
#endif
#if SF_CLOCKS && SF_COARSE
/* COARSE=1 (port/schedule.h): blocks charge a constant against this budget
 * instead of the live counter. Settle it into the counter before anything
 * reads or moves time, including every switch back to the host. */
static struct { uint32_t *counter; uint32_t start, left; } coarse SNESRECOMP_HOT_BSS;
static inline void coarse_settle(void)
{
    if (coarse.counter) {
        *coarse.counter += coarse.start - coarse.left;
        coarse.counter = NULL;
        coarse.left = 0;
    }
}
#else
#define coarse_settle() ((void)0)
#endif

static void suspend(void *context)
{
    (void)context;
    coarse_settle();
    SnesDs_CoroutineSwitch(&game_sp, host_sp);
}

#if SF_GPU3D
#include "gpu3d_run.h"
#else
#define sf_gsu_step sr_gsu_step
#endif
#if defined(SF_CONTACT_PROBE)
#include "../tools/contact/probe.h"
#else
#define SF_CONTACT_PROBE_IRQ(vector, begin) ((void)0)
#endif
#if SF_CLOCKS
#include "schedule.h"
#endif
#if SF_UPLOAD
#include "upload.h"
#endif
#if SF_OBJECTS
#include "objects.h"
#endif
#if SF_CONTACT
#include "contact.h"
#endif
#include "loading.h"
#ifndef SF_WARP
#define SF_WARP 0
#endif
#if SF_WARP || defined(SF_HOST)
#include "warp.h"
#else
#define sf_warp_pad NULL
#endif

static void interrupt(uint32_t vector)
{
    const uint16_t stack = g_cpu.S;
    const uint8_t bank = g_cpu.PB;
    const unsigned hint = g_cpu.host_return_valid;
#if SF_CLOCKS
    PendingBlock saved = enter_handler();
#endif
    SF_CONTACT_PROBE_IRQ(vector, true);
    inside_irq = true;
    cpu_mirrors_to_p(&g_cpu);
    cpu_push_interrupt_frame(&g_cpu);
    cpu_write16(&g_cpu, 0, (uint16_t)(g_cpu.S + 2), (uint16_t)resume_pc);
    g_cpu.PB = 0;
    g_cpu.host_return_valid = 0;
    g_cpu.P = (g_cpu.P | CPU_P_I) & ~CPU_P_D;
    cpu_p_to_mirrors(&g_cpu);
    RecompReturn result = cpu_dispatch_pc_from(&g_cpu, vector, stack, resume_pc);
    g_cpu.PB = bank;
    g_cpu.host_return_valid = hint;
    cpu_mirrors_to_p(&g_cpu);
    if (result != RECOMP_RETURN_NORMAL || g_cpu.S != stack || g_fail) fail(4);
#if SF_CLOCKS
    retire_block(0);
    pending = saved;
#endif
    inside_irq = false;
    SF_CONTACT_PROBE_IRQ(vector, false);
}

/* Fast negative check for idle blocks: the middle byte of the site that
 * has this low byte, or zero. The hot path only tests for zero. The next
 * step, wait_site(), also compares the middle byte. A collision in both can
 * only cause an extra visit. The exact 24-bit cases below still decide what
 * to do. Keep the site list in one place for the filter and dispatch. */
enum { kSyncWait = 0x7e4efd, kDeferredWait = 0x7e4f3a, kLineWait = 0x03bd97 };
#define SF_IPL_SITES(X) X(0x03b15e) X(0x03b226)
#define SF_SYNC_SITES(X) X(0x1ff524) X(0x1ff532)
#define SF_DELAY_SITES(X) X(SF_DELAY_LOOP)
#define SF_CLEAR_SITES(X) X(SF_CLEAR_LOOP) X(SF_CLEAR_BYTES_LOOP)
#define SF_ALL_SITES(X) X(kSyncWait) X(kDeferredWait) X(kLineWait) \
    SF_IPL_SITES(X) SF_SYNC_SITES(X) SF_DELAY_SITES(X) SF_CLEAR_SITES(X)
#define MARK_SITE(addr) [(addr) & 255] = (addr) >> 8 & 255,
static const uint8_t scheduled[256] SNESRECOMP_HOT_DATA = { SF_ALL_SITES(MARK_SITE) };
#undef MARK_SITE
/* Two sites with one low byte, or a middle byte of zero, do not compile. */
#define CHECK_SITE(addr) case (addr) & 255: (void)sizeof(char[(addr) >> 8 & 255 ? 1 : -1]);
static inline __attribute__((unused)) void check_sites(void) { switch (0) { default: SF_ALL_SITES(CHECK_SITE) } }
#undef CHECK_SITE
static inline bool wait_site(uint32_t pc)
{
    const unsigned middle = scheduled[pc & 255u];
    return middle && middle == (pc >> 8 & 255u);
}

/* $03:BD97, the loop of WaitV: read the beam until its line (low byte) is
 * the one in $16DB. The map, the briefing and every fade wait here, often
 * for most of a frame. The runtime moves the beam 32 clocks per read, so
 * a wait took up to 11,000 laps. Put the beam just before that line and
 * charge the clocks instead. The guest's own read then ends the loop. A
 * line that already went by takes a display frame, as on the console. */
static uint32_t beam_clock;

/* Guest clocks since the period began, with the CPU's part of a launch
 * that is still running. */
static uint32_t guest_clock(void)
{
#if SF_CLOCKS
    return sr_gsu_elapsed(&timing) + (timing.running ? timing.concurrent - timing.overlap_start : 0u);
#else
    return 0;
#endif
}

static __attribute__((noinline)) void wait_for_line(void)
{
#if defined(SF_HOST)
    static int off = -1;
    if (off < 0) off = getenv("SF_LINE_WAIT_OFF") != NULL;
    if (off) return;
#endif
    enum { LINE = SR_GSU_LINE_CLOCKS, LINES = SR_GSU_LINES, READ = 32 };
    const unsigned want = g_ram[0x16db];
    /* The beam moves with the code that ran since it was last set. */
    const uint32_t clock = guest_clock();
    const uint32_t ran = clock >= beam_clock ? clock - beam_clock : 0u;
    unsigned now = (g_snes->vPos * LINE + g_snes->hPos + ran) % (LINE * LINES);
    for (bool waited = false;; waited = true) {
        for (unsigned line = want; line < LINES; line += 256) {
            const unsigned first = line * LINE;
            if (now + READ >= first + LINE) continue;
            /* The next read samples the beam one step further on. */
            const unsigned at = now + READ < first ? first - READ : now;
            snes_setBeamPosition(g_snes, (uint16_t)(at % LINE), (uint16_t)(at / LINE));
#if SF_CLOCKS
            *(pending.charge == OVERLAPPED_BLOCK ? &timing.concurrent : &timing.cpu) += at - now;
#endif
            beam_clock = guest_clock();
            return;
        }
        /* An interrupt cannot wait for a display frame. */
        if (!waited && !inside_irq && !g_cpu.emulation) cpu_yield_execution(suspend, NULL);
        now = 0;
        if (waited) return;
    }
}

/* The common launch immediately polls GO. The renderer instead calls
 * $7E:4F4C for CPU work before its poll. Interleave small slices until
 * the CPU reaches either wait. STOP raises a distinct IRQ which the
 * guest acknowledges with a 16-bit read of $3030 in the IRQ stub. */
static void checkpoint(CpuState *cpu, uint32_t pc)
{
    g_sf.pc = pc;
    if (inside_irq) {
#if SF_CLOCKS
        interrupt_block(cpu, pc);
#endif
        return;
    }
    resume_pc = pc;
    if (g_fail) fail(3);
    const bool synchronous = pc == kSyncWait;
    const bool polling = synchronous || pc == kDeferredWait;
#if SF_CLOCKS
    timed_checkpoint(cpu, pc, polling, synchronous);
#else
    if (gsu.sfr & SR_GSU_GO) {
        unsigned n = sf_gsu_step(&gsu, polling ? 16384 : 32);
        if (polling && !n) fail(10);
        if (!(gsu.sfr & SR_GSU_GO)) ++g_sf.done;
    }
#endif
    if (gsu.fault) fail(11);
    const bool site = scheduled[pc & 255];
#define SITE(addr) case addr:
    if (site) {
        switch (pc) {
        SF_IPL_SITES(SITE)
            if (!(gsu.sfr & SR_GSU_GO)) sf_ipl_checkpoint(cpu, pc);
            break;
        SF_SYNC_SITES(SITE)
            RtlFinishSynchronousApuTransfer();
            break;
        case kLineWait:
            wait_for_line();
            break;
        SF_DELAY_SITES(SITE)
            /* Let the SPC initialize between reset tokens. */
            if (!(cpu->X & (SF_DELAY_LAPS - 1u))) {
                cpu_yield_execution(suspend, NULL);
                sf_delay_loop(cpu);
            }
            break;
        SF_CLEAR_SITES(SITE)
            sf_clear_loop(cpu);
            break;
        }
    }
#if SF_CLOCKS && SF_COARSE && SR_CLOCK_INLINE_ENABLED
    coarse_arm();
#endif
    if (cpu->_flag_I || cpu->emulation) return;
    if (gsu.sfr & SR_GSU_IRQ) interrupt(kIrq);
#undef SITE
}

#if SF_CLOCKS && SR_CLOCK_INLINE_ENABLED
#if SF_ARM_CHECKPOINT
#pragma GCC push_options
#pragma GCC target ("arm")
#pragma GCC optimize ("O2")
#endif
/* Stable, unobserved CPU or overlap time. A hash collision, any device
 * transition or a deadline goes to the original checkpoint with the prior
 * block still pending. No guest instruction or callback boundary is skipped. */
/* A second caller in the window adapter otherwise makes GCC outline
 * this from the resident checkpoint into ordinary text. Keep the common
 * call path intact when fit measures instruction memory. */
#if SF_ARM_CHECKPOINT && SR_CLOCK_WINDOWS_ENABLED
__attribute__((always_inline))
#endif
static inline bool try_checkpoint(const CpuState *cpu, uint32_t token)
{
    const uint32_t pc = token & 0xffffffu;
    if (wait_site(pc)) return false;
    const unsigned device = gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ);
#if SF_COARSE
    /* The short path with a low byte that it left to this one: charge the
     * pending block's constant against the rest of the budget. */
    if (pending.charge == device && (token & 0x7f000000u) &&
        (!device || current_pace() == deadline.pace)) {
        const uint32_t clocks = sr_clock_coarse_clocks(pending.token);
        if (clocks - 1u < coarse.left) {
            coarse.left -= clocks;
            pending.token = token;  /* current_block() reads the PC here */
            return true;
        }
    }
    coarse_settle();
#endif
    if (inside_irq || g_fail || gsu.fault) return false;
    uint8_t charge = pending.charge;
#if SF_COARSE
    /* A native routine charged its own time and left no block behind. */
    if (charge == EMPTY_BLOCK && !(device & SR_GSU_IRQ)) charge = (uint8_t)device;
#endif
    if (charge != device) return false;
    uint32_t clocks;
#if SF_COARSE
    if (pending.charge == EMPTY_BLOCK) clocks = 0;
    /* Most pending blocks carry their constant: skip the call. */
    else if (pending.token >> 24) clocks = sr_clock_coarse_clocks(pending.token);
    else if (!estimate_pending(&pending, pc, &clocks))
        return false;
#else
    /* The generated timing index can follow proved continuations.
     * A miss leaves the charge intact for the complete estimator. */
    if (!sr_clock_try_span(pending.token, pc, pending.mx, pending.dp, pending.db, &clocks) &&
        !estimate_pending(&pending, pc, &clocks))
        return false;
#endif
    if (!sr_gsu_try_deadline(&timing, &deadline, clocks, charge ? current_pace() : 0u))
        return false;
    g_sf.pc = pc;
    /* This path never interrupts or yields. checkpoint() or poll() sets
     * resume_pc before any IRQ or switch back to the host. */
    pending = capture_block(cpu, token, charge);
#if SF_COARSE
    /* coarse_arm() for the state just checked: the same guards held, and
     * the charge left the counter before the deadline. */
    {
        uint32_t *counter = pending.charge ? &timing.concurrent : &timing.cpu;
        coarse.counter = counter;
        coarse.start = coarse.left = deadline.limit - (*counter + deadline.bias) - 1u;
    }
#endif
    return true;
}

#if SF_COARSE
/* Every way out of the armed state settles the budget, and so does every
 * reader of the clock: suspend(), the interrupt handlers (enter_handler),
 * DMA, grants, polls and the native routines. So a flagged block needs no
 * settling before it, only the test for a device change after it. */
#if defined(SF_CONTACT_PROBE)
/* The probe owns the execution callback and must see every block. */
#define SF_CLOCK_CHECKPOINT SR_DEFINE_COARSE_CLOCK_CHECKPOINT
#else
#define SF_CLOCK_CHECKPOINT SR_DEFINE_OWNED_COARSE_CLOCK_CHECKPOINT
#endif
SF_CLOCK_CHECKPOINT(checkpoint, try_checkpoint, pending.token, coarse.left, scheduled,
    (gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ)) == pending.charge &&
    (!pending.charge || inside_irq || current_pace() == deadline.pace), (void)0)
#undef SF_CLOCK_CHECKPOINT
#else
SR_DEFINE_CLOCK_CHECKPOINT(checkpoint, try_checkpoint)
#endif
#if SF_ARM_CHECKPOINT
#pragma GCC pop_options
#endif
#endif

#if SF_CLOCKS && SR_CLOCK_WINDOWS_ENABLED
#if SF_ARM_CHECKPOINT
#pragma GCC push_options
#pragma GCC target ("arm")
#pragma GCC optimize ("O2")
int sr_clock_window_next(SrClockWindow *, uint32, unsigned, uint32)
    __attribute__((section(".itcm.sr_clock_window_next"), long_call));
#endif
/* try_checkpoint settles the incoming edge, including all scheduling
 * guards. In a CPU-only region the counter and its bias cannot change
 * until we close. Keep the deadline itself for the ordinary checkpoint. */
static bool open_clock_window(const CpuState *cpu, uint32_t token, SrClockWindow *window)
{
    if (!try_checkpoint(cpu, token)) return false;
    uint32_t now = pending.charge ? timing.concurrent : timing.cpu;
    window->available = deadline.limit - (now + deadline.bias) - 1u;
    window->blocked = scheduled;
    return true;
}

static void close_clock_window(const SrClockWindow *window)
{
    if (pending.charge) timing.concurrent += window->used;
    else timing.cpu += window->used;
    pending.token = window->token;
    pending.mx = (uint8_t)window->mx;
    g_sf.pc = window->token & 0xffffffu;
}
SR_DEFINE_CLOCK_WINDOW(checkpoint, open_clock_window, close_clock_window)
#if SF_ARM_CHECKPOINT
#pragma GCC pop_options
#endif
#endif

#if SF_CLOCKS && SR_CLOCK_INLINE_ENABLED && SNESRECOMP_BLOCK_CLOCK_LOOPS
/* Reserve only laps fully inside this scheduling window. The compiler
 * has proved a fixed path through WRAM with stable widths, D and DB.
 * No external transfer can occur between these heads. The next real
 * checkpoint settles the final branch using its actual destination. */
static unsigned reserve_loop(const CpuState *cpu, const uint32 *heads,
                             unsigned length, unsigned trips)
{
    coarse_settle();
    if (inside_irq || g_fail || gsu.fault || !deadline.limit ||
        (gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ)) != pending.charge)
        return 0;
    const unsigned pace = pending.charge ? current_pace() : 0u;
    for (unsigned i = 0; i < length; ++i)
        if (wait_site(heads[i])) return 0;

    uint32_t incoming;
    if (!estimate_pending(&pending, heads[0], &incoming)) return 0;
    PendingBlock last = capture_block(cpu, heads[length-1], pending.charge);
    uint32_t interior = 0, back = 0;
    for (unsigned i = 0; i < length; ++i) {
        uint32_t cost;
        last.token = heads[i];
        const uint32_t to = i+1 < length ? heads[i+1] : heads[0];
        if (!estimate_pending(&last, to, &cost)) return 0;
        if (i+1 == length) back = cost;
        else if (cost <= UINT32_MAX - interior) interior += cost;
        else return 0;
    }
    if (incoming > UINT32_MAX - interior || back > UINT32_MAX - interior) return 0;
    unsigned accepted = sr_gsu_try_repeats(&timing, &deadline, pace,
                                           incoming + interior, back + interior, trips);
    if (accepted) {
        pending = last;
        g_sf.pc = last.token;
#if SF_COARSE
        coarse_arm();
#endif
    }
    return accepted;
}
SR_DEFINE_CLOCK_LOOP(checkpoint, reserve_loop)
#endif

/* The compiler recognizes the load/compare backedges, including the
 * two-way loader waits. Yield only when a device-owned WRAM byte is
 * actually being polled. All guest loads and tests still execute. */
static void poll(CpuState *cpu, uint32_t pc, uint32_t address, uint32_t width)
{
    (void)width;
    if (inside_irq || cpu->_flag_I || cpu->emulation) return;
    switch ((uint16_t)address) {
    case 0: case 0x1200: case 0x18bb: case 0x1f10:
    case 0x1fe5: /* DMA request acknowledged by the display interrupt */
        resume_pc = pc;
        cpu_yield_execution(suspend, NULL);
        break;
    }
}

static void run_frame(void)
{
    if (g_sf.ticks && RtlGameBeginActiveDisplay() < 0) fail(9);
    beam_clock = guest_clock();
    SnesDs_CoroutineSwitch(&host_sp, game_sp);
    if (RtlGameFrameBegin() < 0) fail(5);
    int flags = RtlGameFrameComplete(RTL_GAME_FRAME_DISPATCH_NMI_IF_ENABLED);
    if (flags < 0) fail(6);
    if (flags & RTL_GAME_FRAME_NMI_ENTERED) interrupt(kNmi);
    ++g_sf.ticks;
#if SF_UPLOAD
    sf_up_tick();
#endif
    status();
}

static void raster(void *context, uint32_t line)
{
    (void)context;
#if SF_CLOCKS
    end_period(line);
#else
    (void)line;
#endif
    if (!g_cpu._flag_I) {
        interrupt(kIrq);
        ++g_sf.irq;
    }
}

static void draw_frame(void)
{
#if SF_GPU3D
    sf_g3_frame(false);
#endif
    SrRunnerHandle *runner = RtlGameRunner();
    SrGenerationSnapshot gen = { .struct_size = SR_GENERATION_SNAPSHOT_V2_SIZE };
    const SrPpuFramePolicy policy = { .struct_size = SR_PPU_FRAME_POLICY_V2_SIZE };
    if (api->query_generations(runner, &gen) != SR_RESULT_OK ||
        RtlGameApplyPpuFramePolicy(&policy) != SR_RESULT_OK) fail(7);
    const SrPpuScanoutRequest request = {
        .struct_size = SR_PPU_SCANOUT_REQUEST_V2_SIZE,
        .lifetime_generation = gen.lifetime_generation,
        .flags = SR_PPU_SCANOUT_VBLANK_IRQ,
        .irq_callback = raster,
    };
    SrPpuScanoutResult result = { .struct_size = SR_PPU_SCANOUT_RESULT_V2_SIZE };
#if SF_CLOCKS
    begin_scanout();
#endif
    if (api->run_ppu_scanout(runner, &request, &result) != SR_RESULT_OK) fail(8);
#if SF_CLOCKS
    finish_scanout();
#endif
#if SF_GPU3D
    /* A raster interrupt can reach the flip during the scanout. */
    sf_g3_frame(true);
#endif
#if SF_CAMERA_PROBE && !defined(SF_HOST)
    /* The polygon list may span several guest ticks. Use the same
     * completed-picture boundary as the host capture. */
    if (g_ram[0] == 6) sf_camera_flush();
#endif
}

static bool boot(void)
{
    api = sr_runner_get_api(SR_RUNNER_ABI_VERSION);
    if (!api) return false;
    RtlReset(1);
#if SF_CLOCKS
    if (g_dma_start_trace_hook && g_dma_start_trace_hook != clock_dma) return false;
    pending.charge = EMPTY_BLOCK;
    deadline.limit = 0;
    g_dma_start_trace_hook = clock_dma;
    g_sr_nested_block_observer = interrupt_block;
#endif
#if SF_CAMERA_PROBE && !defined(SF_HOST)
    sr_gsu_set_region_hook(&gsu, camera_offer, NULL);
#elif SF_POLYGONS
    sr_gsu_set_region_hook(&gsu, sf_polygon, NULL);
#endif
    cpu_state_init(&g_cpu, g_ram);
#if SF_GPU3D
    sf_g3_textures(&gsu);
    sf_pic_start(&gsu);
#endif
    const SrEventSubscription events = {
        .struct_size = SR_EVENT_SUBSCRIPTION_V2_SIZE,
        .event_mask = SR_EVENT_MASK_ERROR,
        .callback = observe,
    };
    uint64_t token;
    if (api->subscribe_events(RtlGameRunner(), &events, &token) != SR_RESULT_OK) return false;
    game_sp = SnesDs_CoroutinePrepare((void *)SNESDS_STOCK_GAME_STACK_ADDR,
                                      SNESDS_STOCK_GAME_STACK_SIZE, reset);
    return game_sp != NULL;
}

static const RtlGameIdentity identity = {
    .struct_size = RTL_GAME_IDENTITY_V1_SIZE,
    .game_id = "starfox", .display_name = "Star Fox", .save_name_prefix = "sf",
};
static const RtlGameExecutionApi execution = {
    .struct_size = RTL_GAME_EXECUTION_API_V4_SIZE,
    .run_frame = run_frame,
    .draw_ppu_frame = draw_frame,
#if defined(SF_CONTACT_PROBE)
    .execution_checkpoint = contact_probe_checkpoint,
#else
    .execution_checkpoint = checkpoint,
#endif
    .poll_wait = poll,
};
#if !SNESRECOMP_APU_IPL_BYTES
/* IPL token and data are written as one little-endian pair. The game
 * already waits for each preceding token to be echoed at $2140. */
static bool handshaked(uint8_t port, uint8_t value)
{
    (void)value;
    return port < 2 && g_sf.pc >= 0x03b13b && g_sf.pc <= 0x03b267;
}
static const RtlGameAudioApi audio = {
    .struct_size = RTL_GAME_AUDIO_API_V5_SIZE,
    .capabilities = RTL_GAME_AUDIO_CAP_PRESENTATION,
    .apu_port_write_is_handshaked = handshaked,
};
#endif
static const RtlGameModule module = {
    .abi_version = RTL_GAME_MODULE_ABI_VERSION,
    .struct_size = RTL_GAME_MODULE_V2_SIZE,
    .capabilities = RTL_GAME_MODULE_CAP_IDENTITY | RTL_GAME_MODULE_CAP_EXECUTION
#if !SNESRECOMP_APU_IPL_BYTES
                  | RTL_GAME_MODULE_CAP_AUDIO,
    .audio = &audio,
#else
                  ,
#endif
    .identity = &identity, .execution = &execution,
};

#if SF_MENU
#include "menu.h"
#endif

int main(int argc, char **argv)
{
    static char path[kSnesDsLaunchPathCapacity];
    static SnesDsGame game = {
        .title = "Star Fox DS", .module = &module,
        .boot = boot, .gsu = &board, .crop_top = 16,
        .spc_live_ports = true, .external_rom = "fat:/sf.sfc",
        .pad = sf_warp_pad,
#if SF_MENU
        .menu = &sf_menu,
#endif
    };
    if (argc > 0 && SnesDs_ResolveLaunchPath(argv[0], path, sizeof path))
        game.launch_path = path;
    return SnesDs_Run(&game);
}
