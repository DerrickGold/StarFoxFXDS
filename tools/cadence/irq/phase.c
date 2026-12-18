/* Host-only observers. Include the real adapter, with its normal clock headers
 * already defined. Measure grants at retirement and bracket visible changes
 * by the charged block. No event can change the clocks or request a grant. */
#include "sf_timing.h"
#if !SF_HOST || !SF_CLOCKS
#error "needs clocked host objects"
#endif
#define SR_CLOCK_DIRECT_COSTS 1
#include "sf_clocks.h"
#include "snesrecomp/gsu_timing.h"

static bool probe_span(uint32_t, uint32_t, unsigned, unsigned, unsigned, uint32_t *, uint32_t *);
static void probe_period(unsigned tick, unsigned line);
static void probe_stop(bool poll, bool sync);
/* Observe even a single hinted row through the same span observer. */
#define sr_clock_try_single(...) false
#define sr_clock_estimate_token probe_span
#define sr_gsu_next_period(t, enabled) do { \
    sr_gsu_next_period(t, enabled); \
    probe_period(g_sf.ticks, line); \
} while (0)
#define sr_gsu_retire_run(t, pace, n, done, poll, until) do { \
    sr_gsu_retire_run(t, pace, n, done, poll, until); \
    if (done) probe_stop(poll, synchronous); \
} while (0)
#include "game.c"
#undef sr_clock_try_single
#undef sr_clock_estimate_token
#undef sr_gsu_next_period
#undef sr_gsu_retire_run

static unsigned period, previous_phase, previous_ready;
static void probe_event(char kind, unsigned line, unsigned before, unsigned after, unsigned pc) {
    fprintf(stderr, "probe,%u,%u,%c,%u,%u,%u,%u,%06x,%06x,%u,%u,%u,%u,%u,%u,%u\n",
            period, line, kind, before, after, g_ram[0], g_ram[0x1f10], pc, gsu.pc,
            timing.issued, timing.cpu, timing.dma, timing.serialized, timing.carry,
            timing.running, inside_irq);
}

static void probe_period(unsigned tick, unsigned line) {
    period = tick;
    previous_phase = g_ram[0];
    previous_ready = g_ram[0x1f10];
    probe_event('B', line, 0, 0, g_sf.pc);
}

static void probe_stop(bool poll, bool sync) {
    unsigned now = sr_gsu_master(&timing, sr_gsu_elapsed(&timing));
    probe_event(sync ? 'S' : poll ? 'P' : 'G', raster_line, now, now, g_sf.pc);
}

static bool probe_span(uint32_t token, uint32_t next, unsigned mx, unsigned dp, unsigned db,
                       uint32_t *clocks, uint32_t *ops) {
    if (!sr_clock_estimate_token(token, next, mx, dp, db, clocks, ops)) return false;
    /* The callback has not added this block to the timing ledger yet. */
    unsigned phase = g_ram[0], ready = g_ram[0x1f10];
    if (phase != previous_phase || ready != previous_ready) {
        unsigned spent = timing.running ?
            sr_gsu_available(&timing, timing.start) + timing.concurrent - timing.overlap_start :
            sr_gsu_elapsed(&timing);
        probe_event(phase != previous_phase ? 'T' : 'R', raster_line,
                sr_gsu_master(&timing, spent), sr_gsu_master(&timing, spent + *clocks),
                token & 0xffffffu);
        previous_phase = phase;
        previous_ready = ready;
    }
    return true;
}
