/* Host-only differential check. Rename the real adapter functions so that
 * the unchanged generated callers enter these wrappers. The shadow schedule
 * uses the full emitted estimator, independent of the compiled edge costs. */
#define sr_clock_window_open real_open
#define sr_clock_window_next real_next
#define sr_clock_window_close real_close
#include "game.c"
#undef sr_clock_window_open
#undef sr_clock_window_next
#undef sr_clock_window_close

#if !SR_CLOCK_WINDOWS_ENABLED
#error "Rebuild the host callers with clock windows enabled"
#endif

typedef struct {
    unsigned key, attempts, opens, advances, sites, deadlines, exits;
    uint64_t clocks;
} Counts;

static Counts counts[16384];
static FILE *log_file;
static SrClockWindow *active;
static PendingBlock head;
static SrGsuTiming shadow;
static unsigned index_before, charged;
static bool scoring;

static void mismatch(const char *what, unsigned target, unsigned actual, unsigned expected) {
    fprintf(stderr, "Clock window %s at tick %u, %08x -> %08x M/X %u D %02x DB %02x, "
            "observed %u expected %u\n", what, (unsigned)g_sf.ticks + 1u,
            (unsigned)head.token, target, head.mx, head.dp, head.db, actual, expected);
    _Exit(2);
}

static Counts *row(uint32 token) {
    unsigned key = (token & 0xffffffu) + 1u;
    const unsigned n = sizeof(counts) / sizeof(*counts);
    for (unsigned probe = 0; probe < n; ++probe) {
        Counts *r = &counts[(key + probe) % n];
        if (!r->key || r->key == key) {
            r->key = key;
            return r;
        }
    }
    mismatch("profile capacity", token, n, 0);
    return NULL;
}

static void save_counts(void) {
    if (active) mismatch("unfinished", head.token, 1, 0);
    for (unsigned i = 0; i < sizeof(counts) / sizeof(*counts); ++i) {
        const Counts *r = &counts[i];
        if (r->key)
            fprintf(log_file, "%06x %u %u %u %u %u %u %llu\n", r->key - 1u,
                    r->attempts, r->opens, r->advances, r->sites, r->deadlines,
                    r->exits, (unsigned long long)r->clocks);
    }
    if (ferror(log_file) || fclose(log_file)) _Exit(3);
}

/* Settle the preceding head using the same token and entry widths an
 * ordinary checkpoint would see. The next head stays pending. */
static unsigned advance(uint32 token, unsigned mx, const uint32 *cost) {
    uint32 clocks, ops, pc = token & 0xffffffu;
    if (!sr_clock_estimate_token(head.token, pc, head.mx, head.dp, head.db, &clocks, &ops))
        mismatch("missing estimator row", token, 0, 1);
    if (cost && *cost != clocks) mismatch("edge cost", token, *cost, clocks);
    if (scheduled[pc & 255u] ||
        !sr_gsu_try_deadline(&shadow, &deadline, clocks, head.charge ? current_pace() : 0u))
        mismatch("crossed scheduler boundary", token, 1, 0);
    if (g_sr_block_ring[index_before++ & kRuntimeBlockTraceRingMask] != pc ||
        g_sr_block_index != index_before)
        mismatch("history", token, g_sr_block_index, index_before);
    head.token = token;
    head.mx = mx;
    return clocks;
}

int sr_clock_window_open(CpuState *cpu, uint32 token, SrClockWindow *w) {
    static bool initialized;
    if (!initialized) {
        initialized = true;
        const char *path = getenv("SF_WINDOW_LOG");
        if (path && (!(log_file = fopen(path, "wx")) || atexit(save_counts))) _Exit(3);
    }
    if (!log_file) return 0;
    if (active) mismatch("nested open", token, 1, 0);
    unsigned tick = g_sf.ticks + 1u;
    scoring = tick > SF_AFTER && tick <= SF_THROUGH;
    if (scoring) row(token)->attempts++;
    head = pending;
    shadow = timing;
    index_before = g_sr_block_index;
    if (!real_open(cpu, token, w)) return 0;
    if (scoring) row(token)->opens++;
    active = w;
    charged = 0;
    advance(token, 2u * cpu->m_flag + cpu->x_flag, NULL);
    return 1;
}

int sr_clock_window_next(SrClockWindow *w, uint32 token, unsigned mx, uint32 clocks) {
    if (active != w) mismatch("inactive edge", token, 0, 1);
    Counts *r = scoring ? row(head.token) : NULL;
    if (!real_next(w, token, mx, clocks)) {
        if (r) {
            if (scheduled[token & 255u]) ++r->sites;
            else ++r->deadlines;
        }
        return 0;
    }
    uint32 previous = head.token;
    unsigned expected = advance(token, mx, &clocks);
    charged += expected;
    if (w->used != charged) mismatch("accumulated clocks", previous, w->used, charged);
    if (r) {
        ++r->advances;
        r->clocks += clocks;
    }
    return 1;
}

void sr_clock_window_close(SrClockWindow *w) {
    if (active != w) mismatch("inactive close", 0, 0, 1);
    real_close(w);
    if (pending.token != head.token || pending.mx != head.mx ||
        pending.dp != head.dp || pending.db != head.db || pending.charge != head.charge ||
        g_sf.pc != (head.token & 0xffffffu) || g_sr_block_index != index_before)
        mismatch("pending head", pending.token, pending.mx, head.mx);
    if (timing.cpu != shadow.cpu) mismatch("CPU clocks", head.token, timing.cpu, shadow.cpu);
    if (timing.concurrent != shadow.concurrent)
        mismatch("overlap clocks", head.token, timing.concurrent, shadow.concurrent);
    if (scoring) row(head.token)->exits++;
    active = NULL;
}
