/* Host-only cross-check. The live-byte decoder always runs and remains the
 * sole owner of the diagnostic's operation and unknown-instruction counters. */
#include "clock_rows.h"

static struct {
    FILE *log;
    unsigned long long total, matches, misses, differences, wrong_cost, wrong_ops;
    unsigned long long uncertain, visits, chained, reference_ops, matched_ops;
    unsigned unique, entries, variable;
    unsigned long long visits_to_variable;
    struct {
        unsigned end, visits;
        bool variable;
    } spans[sizeof clock_rows / sizeof clock_rows[0]];
    unsigned char used[sizeof clock_rows / sizeof clock_rows[0]];
} clock_check;

static void clock_finish(void)
{
    FILE *out = clock_check.log;
    fprintf(out, "checkpoints=%llu matches=%llu misses=%llu differences=%llu "
                 "cost_differences=%llu ops_differences=%llu uncertain=%llu\n",
            clock_check.total, clock_check.matches, clock_check.misses,
            clock_check.differences, clock_check.wrong_cost, clock_check.wrong_ops,
            clock_check.uncertain);
    fprintf(out, "unique_rows=%u used_rows=%u row_visits=%llu chained=%llu "
                 "reference_ops=%llu matched_ops=%llu\n",
            clock_row_count, clock_check.unique, clock_check.visits,
            clock_check.chained, clock_check.reference_ops, clock_check.matched_ops);
    for (unsigned i = 0; i < clock_row_count; ++i) {
        if (!clock_check.spans[i].visits) continue;
        ++clock_check.entries;
        if (clock_check.spans[i].variable) {
            ++clock_check.variable;
            clock_check.visits_to_variable += clock_check.spans[i].visits;
        }
    }
    fprintf(out, "entry_keys=%u variable_end_keys=%u variable_end_visits=%llu\n",
            clock_check.entries, clock_check.variable, clock_check.visits_to_variable);
    if (ferror(out) || fclose(out)) abort();
}

static const struct clock_row *clock_lookup(unsigned pc, unsigned mx)
{
    unsigned lo = 0, hi = clock_row_count;
    while (lo < hi) {
        unsigned i = lo + (hi - lo) / 2;
        const struct clock_row *r = &clock_rows[i];
        if (r->pc < pc || (r->pc == pc && r->mx < mx)) lo = i + 1;
        else if (r->pc != pc || r->mx != mx) hi = i;
        else {
            ++clock_check.visits;
            if (!clock_check.used[i]) {
                clock_check.used[i] = 1;
                ++clock_check.unique;
            }
            return r;
        }
    }
    return NULL;
}

static unsigned measure(unsigned pc, unsigned next, unsigned mx, unsigned dp, unsigned db)
{
    if (!clock_check.log) {
        const char *path = getenv("SF_CLOCK_LOG");
        if (!path || !(clock_check.log = fopen(path, "w")) || atexit(clock_finish)) abort();
    }
    unsigned long long before = ops;
    unsigned expected = measure_decode(pc, next, mx, dp, db);
    unsigned long long decoded = ops - before;
    ++clock_check.total;
    clock_check.reference_ops += decoded;

    unsigned here = pc, mode = mx, limit = (pc | 65535u) + 1;
    unsigned first = 0, end = 0;
    unsigned long long cost = 0, count = 0;
    bool uncertain = false;
    while (here < limit) {
        const struct clock_row *r = clock_lookup(here, mode);
        if (!r || r->end > limit) {
            if (++clock_check.misses <= 6)
                fprintf(clock_check.log, "miss %s pc=%06x mx=%u next=%06x at=%06x mx=%u "
                         "expected_cost=%u expected_ops=%llu\n",
                        r ? "bank" : "missing", pc, mx, next, here, mode, expected, decoded);
            return expected;
        }
        if (r->uncertain && !uncertain) {
            uncertain = true;
            ++clock_check.uncertain;
        }
        if (here == pc) first = (unsigned)(r - clock_rows);
        end = r->end;
        cost += r->base;
        if (dp) cost += r->direct_page;
        if ((db & 127u) < 64) cost -= r->io_rebate;
        count += r->ops;
        if (r->stop || r->end == next) {
            if (r->end != next) cost += r->taken;
            break;
        }
        if (here == pc && r->end < limit) ++clock_check.chained;
        here = r->end;
        mode = r->exit_mx;
    }
    if (expected != cost || decoded != count) {
        clock_check.wrong_cost += expected != cost;
        clock_check.wrong_ops += decoded != count;
        if (++clock_check.differences <= 6)
            fprintf(clock_check.log, "difference pc=%06x mx=%u next=%06x dp=%02x db=%02x "
                     "uncertain=%d cost=%llu expected_cost=%u ops=%llu expected_ops=%llu\n",
                    pc, mx, next, dp, db, uncertain, cost, expected, count, decoded);
        return expected;
    }
    /* Ignore the direction of a terminating branch. Count distinct
     * charged spans at a single entry, before successor adjustments. */
    if (!clock_check.spans[first].visits++) clock_check.spans[first].end = end;
    else if (clock_check.spans[first].end != end) clock_check.spans[first].variable = true;
    ++clock_check.matches;
    clock_check.matched_ops += decoded;
    return (unsigned)cost;
}
