/* Host-only accounting. Attribute linked regions to their explicit entry
 * even when the generated code has not yet committed its PC to the board. */
typedef struct {
    uint32_t launch, pc;
    SrGsuWork kind;
    uint64_t visits, instructions;
} WorkRow;
static WorkRow work_rows[1u << 16];
static uint32_t launch;
static uint64_t retired, previous;
static int after_tick, through_tick;

/* The probes rename only the board's implementation. Keep the actual
 * scheduler, requested budget and step result unchanged. Account at the
 * call boundary, since GO at a CPU checkpoint need not imply a grant. */
unsigned sf_board_step(SrGsu *, unsigned);
#include "split.h"
typedef struct {
    unsigned budget;
    uint64_t calls, full, empty, instructions, dispatches, regions, scalar;
    uint64_t first_scalar, last_scalar, tail_scalar, tail_dispatch, pages;
} GrantWork;
/* Near the raster deadline the diagnostic can request many distinct
 * partial grants. Keep the actual budget for each, without rounding. */
static GrantWork *grants, *grant;
static size_t grant_count;
static unsigned left;
#include "dispatch.h"

unsigned sr_gsu_step(SrGsu *g, unsigned budget) {
    if (tick <= after_tick || tick > through_tick) return sf_board_step(g, budget);
    if (grant || g != gsu) abort();
    size_t i = 0;
    while (i < grant_count && grants[i].budget != budget) ++i;
    if (i == grant_count) {
        if (grant_count >= SIZE_MAX / sizeof *grants) abort();
        GrantWork *grown = realloc(grants, (grant_count + 1) * sizeof *grants);
        if (!grown) abort();
        grants = grown;
        grants[grant_count++] = (GrantWork){.budget = budget};
    }
    grant = &grants[i];
    left = budget;
    dispatch_begin();
    ++grant->calls;
    if (split_cap) split_begin(g);
    unsigned n = sf_board_step(g, budget);
    dispatch_end(SR_GSU_WORK_KINDS, 0);
    if (split_cap) split_check(g, budget, n);
    if (budget - left != n) abort();
    grant->full += n == budget && n != 0;
    grant->empty += n == 0;
    grant->instructions += n;
    grant = NULL;
    return n;
}

/* Charge by the actual reason for issuing this grant. A later line grant
 * after the first poll does not count as hiding work behind the CPU. */
static bool polled, launched;
static FILE *request_log;
static struct {
    uint64_t grants, instructions, starts;
} phases[4];

void sf_profile_grant(bool polling, bool synchronous, unsigned issued) {
    unsigned kind = polling ? (synchronous ? 1 : 2) : (polled ? 3 : 0);
    if (tick > after_tick && tick <= through_tick) {
        if (split_cap) split_phase(kind, issued);
        if (issued) {
            const char *path = getenv("SF_REQUEST_LOG");
            if (path && !request_log && !(request_log = fopen(path, "wx"))) abort();
            if (request_log && fprintf(request_log, "%06x,%u,%u,%u,%u,%u\n",
                    (unsigned)launch, (unsigned)tick, kind, issued, (unsigned)launched,
                    (unsigned)!(gsu->sfr & SR_GSU_GO)) < 0) abort();
        }
        phases[kind].grants += issued != 0;
        phases[kind].instructions += issued;
        phases[kind].starts += polling && !polled;
    }
    if (issued) launched = false;
    polled |= polling;
}

static bool write_grants(void) {
    const char *path = getenv("SF_GRANT_CSV");
    if (!path) return true;
    FILE *out = fopen(path, "w");
    if (!out) return false;
    fputs("budget,calls,full,empty,instructions,dispatches,regions,scalar,"
          "first_scalar,last_scalar,scalar_left_le_4,dispatch_left_le_4,pages\n", out);
    for (size_t i = 0; i < grant_count; ++i) {
        const GrantWork *r = &grants[i];
        fprintf(out, "%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n", r->budget, r->calls, r->full,
                r->empty, r->instructions, r->dispatches, r->regions, r->scalar,
                r->first_scalar, r->last_scalar, r->tail_scalar, r->tail_dispatch, r->pages);
    }
    int error = ferror(out);
    if (fclose(out) || error) return false;
    path = getenv("SF_PHASE_CSV");
    if (!path) return true;
    if (!(out = fopen(path, "w"))) return false;
    fputs("phase,grants,instructions,first_polls\n", out);
    const char *names[] = {"before_poll", "sync_poll", "deferred_poll", "after_poll"};
    uint64_t total = 0, observed = 0;
    for (unsigned i = 0; i < 4; ++i) {
        fprintf(out, "%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n", names[i],
                phases[i].grants, phases[i].instructions, phases[i].starts);
        total += phases[i].instructions;
    }
    for (size_t i = 0; i < grant_count; ++i) observed += grants[i].instructions;
    error = ferror(out);
    return fclose(out) == 0 && !error && total == observed;
}

static bool save_grants(void) {
    bool ok = write_grants();
    if (request_log && fclose(request_log)) ok = false;
    request_log = NULL;
    free(grants);
    grants = NULL;
    grant_count = 0;
    return ok;
}

/* The device can be active across thousands of CPU blocks. Count real
 * scheduling opportunities without changing the ARM9 image or guest. */
static struct {
    uint32_t pc;
    uint64_t visits, running, repeated;
} blocks[1u << 16];
static RtlGameExecutionCheckpointFunc *guest_checkpoint;
static uint32_t last_pc = UINT32_MAX;

static void profile_checkpoint(CpuState *cpu, uint32_t pc) {
    if (tick > after_tick && tick <= through_tick) {
        const unsigned mask = sizeof blocks / sizeof blocks[0] - 1;
        unsigned i = pc * 2654435761u & mask;
        while (blocks[i].visits && blocks[i].pc != pc) {
            i = (i + 1) & mask;
            if (i == (pc * 2654435761u & mask)) abort();
        }
        blocks[i].pc = pc;
        blocks[i].visits++;
        blocks[i].running += !!(gsu->sfr & SR_GSU_GO);
        blocks[i].repeated += pc == last_pc;
        last_pc = pc;
    }
    guest_checkpoint(cpu, pc);
}

static bool save_blocks(void) {
    const char *path = getenv("SF_BLOCK_CSV");
    if (!path) return true;
    FILE *out = fopen(path, "w");
    if (!out) return false;
    fputs("pc,visits,gsu_running,consecutive\n", out);
    for (unsigned i=0; i < sizeof blocks / sizeof blocks[0]; i++)
        if (blocks[i].visits)
            fprintf(out, "%06x,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                blocks[i].pc, blocks[i].visits, blocks[i].running, blocks[i].repeated);
    int error = ferror(out);
    return fclose(out) == 0 && !error;
}


void sr_gsu_account(const SrGsu *instance, uint32_t pc, SrGsuWork kind, unsigned count) {
    if (split_cap && tick > after_tick && tick <= through_tick) {
        SplitWork *work = instance == &split_board ? &sliced_work : &ordinary_work;
        if ((unsigned)kind >= SR_GSU_WORK_KINDS) abort();
        work->events[kind]++;
        work->ops[kind] += count;
        if (instance == &split_board) return;
        current_work.events[kind]++;
        current_work.ops[kind] += count;
    }
    if (instance != gsu) abort();
    if (kind == SR_GSU_WORK_LAUNCH) {
        launch = pc;
        launched = true;
        polled = false;
    }
    if (tick <= after_tick || tick > through_tick) return;
    if (!grant || count > left) abort();
    dispatch_event(pc, kind, count);
    if (kind == SR_GSU_WORK_PAGE) {
        ++grant->pages;
    } else if (kind == SR_GSU_WORK_DISPATCH) {
        ++grant->dispatches;
        grant->tail_dispatch += left <= 4;
    } else if (kind == SR_GSU_WORK_SCALAR) {
        ++grant->scalar;
        grant->first_scalar += left == grant->budget;
        grant->last_scalar += left == 1;
        grant->tail_scalar += left <= 4;
    } else if (kind == SR_GSU_WORK_REGION) {
        ++grant->regions;
    }
    left -= count;
    const unsigned mask = sizeof work_rows / sizeof *work_rows - 1;
    unsigned i = (pc * 2654435761u + launch * 23u + kind * 31u) & mask;
    for (unsigned probe = 0; probe <= mask; ++probe, i = (i + 1) & mask) {
        WorkRow *row = work_rows + i;
        if (!row->visits) *row = (WorkRow){launch, pc, kind, 0, 0};
        if (row->launch != launch || row->pc != pc || row->kind != kind) continue;
        ++row->visits;
        row->instructions += count;
        retired += count;
        return;
    }
    fprintf(stderr, "Too many distinct guest sites for the host report\n");
    abort();
}

static void work_tick(void) {
    if (tick > after_tick && tick <= through_tick && retired != gsu->instructions - previous) {
        fprintf(stderr, "Tick %d accounted for %" PRIu64 " of %" PRIu64 " instructions\n",
                (int)tick, retired, gsu->instructions - previous);
        abort();
    }
    previous = gsu->instructions;
    retired = 0;
}

static bool save_work(void) {
    static const char *const names[] = {
        "launch", "dispatch", "region", "scalar", "hook", "fill", "plot", "q15", "division",
        "local", "rom_pair", "read_pair", "copy_pair", "page", "loop_tail", "rom_stream", "mask",
        "math", "dot", "scale", "signed", "guarded"
    };
    _Static_assert(sizeof names / sizeof names[0] == SR_GSU_WORK_KINDS, "Update work names");
    if (!split_save(names) || !dispatch_save(names)) return false;
    const char *path = getenv("SF_WORK_CSV");
    FILE *f = path ? fopen(path, "w") : NULL;
    if (!f) return false;
    fputs("launch,pc,kind,visits,instructions\n", f);
    for (unsigned i = 0; i < sizeof work_rows / sizeof work_rows[0]; ++i) {
        const WorkRow *r = work_rows + i;
        if (r->visits)
            fprintf(f, "%06x,%06x,%s,%" PRIu64 ",%" PRIu64 "\n", r->launch,
                    r->pc, names[r->kind], r->visits, r->instructions);
    }
    int error = ferror(f);
    return fclose(f) == 0 && !error;
}
