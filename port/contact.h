/* CONTACT=1: native object contact pairs. Included by the game adapter
 * after schedule.h. Star Fox US rev 2 copies this job to WRAM at reset;
 * the renderer wrapper ($7E:4F10) calls it through $7E:4F4C after it
 * launches the Super FX and before it polls GO.
 *
 * $7E:4FAD handles entry i of the object table at $7E:2EC4 (10 bytes an
 * entry: object, hitbox list, three half extents). Without a hitbox list
 * it falls into the pair loop at $7E:52C4, otherwise it calls the pair
 * loop once per rotated hitbox. The pair loop tests i against every later
 * entry j and stops at the first contact, which marks both objects.
 *
 * Both entries run here when the whole call is provably invisible to
 * everything but its result: no interrupt, host yield or Super FX stop can
 * fall inside it, and no object it reads shares a byte with its scratch.
 * Otherwise the predicate declines and the generated code runs unchanged.
 * Calls with a hitbox list for i ($7E:4FD4), or with a three-axis overlap
 * against a hitbox list for j ($7E:53B0), are also left to it.
 *
 * Memory, stack bytes and registers are those of the original at its last
 * two blocks. The guest pace is unchanged: the CPU time of every skipped
 * block is charged with the generated estimates, and the last two blocks
 * pass through the real checkpoint. The first of them settles the Super FX
 * grants the skipped blocks would have issued (none of which can stop or
 * yield), the second may meet any event, exactly as the original does.
 * tools/contact/check.sh compares every admitted call with the generated
 * code on the host. */
#if !SF_CLOCKS
#error "CONTACT=1 needs CLOCKS=1"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Edges (start, successor, M/X at start) of the replaced paths. Every
 * start is a block head of the generated code and every edge ends at the
 * next head on that path, so the costs add up as the generated ones do.
 * An axis test: start, negate, compare, miss, hit, and where a miss goes. */
#define SF_CT_AXIS_EDGES(X, s, n, c, f, hit, out) \
    X(s, n, 0) X(s, c, 0) X(n, c, 0) X(c, hit, 0) X(c, f, 0) X(f, out, 0)
#define SF_CT_EDGES(X) \
    X(0x4fad, 0x4fbe, 2) X(0x4fad, 0x4fbb, 2) X(0x4fbb, 0x52a3, 2) \
    X(0x4fbe, 0x4fd1, 2) X(0x4fd1, 0x52a6, 0) X(0x52a6, 0x5788, 0) \
    X(0x52c4, 0x5788, 0) X(0x5788, 0x5797, 0) X(0x5788, 0x579a, 0) \
    X(0x5797, 0x52d2, 0) X(0x52d2, 0x52ec, 0) X(0x52d2, 0x52e9, 0) \
    X(0x52e9, 0x5788, 0) X(0x52ec, 0x52f9, 0) X(0x52ec, 0x52f6, 0) \
    X(0x52f6, 0x5788, 0) X(0x52f9, 0x5301, 0) X(0x52f9, 0x52fe, 0) \
    X(0x52fe, 0x5788, 0) X(0x5301, 0x530a, 0) X(0x5301, 0x5307, 0) \
    X(0x5307, 0x5788, 0) X(0x530a, 0x532c, 0) X(0x530a, 0x531f, 0) \
    X(0x531f, 0x532c, 0) X(0x531f, 0x5327, 0) X(0x5327, 0x5337, 0) \
    X(0x532c, 0x5337, 0) X(0x532c, 0x5334, 0) X(0x5334, 0x5788, 0) \
    X(0x5337, 0x5342, 0) X(0x5337, 0x533f, 0) X(0x533f, 0x570c, 0) \
    SF_CT_AXIS_EDGES(X, 0x5342, 0x5363, 0x5367, 0x536d, 0x5370, 0x53ac) \
    SF_CT_AXIS_EDGES(X, 0x5370, 0x5381, 0x5385, 0x538b, 0x538e, 0x53ac) \
    SF_CT_AXIS_EDGES(X, 0x538e, 0x539f, 0x53a3, 0x53a9, 0x53b0, 0x53ac) \
    X(0x53ac, 0x5788, 0) \
    SF_CT_AXIS_EDGES(X, 0x570c, 0x571d, 0x5721, 0x5727, 0x572a, 0x5788) \
    SF_CT_AXIS_EDGES(X, 0x572a, 0x573b, 0x573f, 0x5745, 0x5748, 0x5788) \
    SF_CT_AXIS_EDGES(X, 0x5748, 0x5759, 0x575d, 0x5763, 0x5766, 0x5788) \
    X(0x5766, 0x579a, 0)

#define SF_CT_NAME(from, to, mx) SF_CT_E_##from##_##to,
enum { SF_CT_EDGES(SF_CT_NAME) SF_CT_EDGE_COUNT };
#undef SF_CT_NAME
#define SF_CT_ROW(from, to, mx) { from, to, mx },
static const struct { uint16_t from, to; uint8_t mx; } sf_ct_edges[] = { SF_CT_EDGES(SF_CT_ROW) };
#undef SF_CT_ROW
static uint16_t sf_ct_costs[SF_CT_EDGE_COUNT];
static int8_t sf_ct_state; /* 0 not yet estimated, 1 ready, -1 unusable */
#define SF_CT_COST(from, to) ((uint32_t)sf_ct_costs[SF_CT_E_##from##_##to])

/* Through the adapter's single estimator: a second caller of the generated
 * walk would outline it from the checkpoint and link the op count table. */
static bool sf_ct_estimate(void)
{
    if (sf_ct_state) return sf_ct_state > 0;
    sf_ct_state = -1;
    for (unsigned i = 0; i < SF_CT_EDGE_COUNT; ++i) {
        const PendingBlock block = {
            0x7e0000u | sf_ct_edges[i].from, sf_ct_edges[i].mx, 0, 0x7e, CPU_BLOCK,
        };
        uint32_t clocks;
        if (!estimate_pending(&block, 0x7e0000u | sf_ct_edges[i].to, &clocks) || clocks > 0xffffu)
            return false;
        sf_ct_costs[i] = (uint16_t)clocks;
    }
    sf_ct_state = 1;
    return true;
}

enum { SF_CT_TRIVIAL, SF_CT_COUNT, SF_CT_CONTACT };
enum { SF_CT_MAX_PAIRS = 1024 };

/* Everything the call does, from live state, before anything changes. */
typedef struct {
    uint8_t kind, prefix, wrote_f8, wrote_3a, wrote_f2, wrote_1250, pushed;
    uint8_t n, z, c, v, m;          /* flags and M at the next to last head */
    uint16_t a, x, y;               /* registers there */
    uint16_t last, final, end;      /* last skipped head, next to last head, last head */
    uint8_t last_mx;
    uint32_t clocks;                /* charge up to the last skipped head */
    uint32_t horizon;               /* charge up to the next to last head */
    uint16_t index, obji, f03, ext[3], pos[3];  /* $7E:4FAD prefix */
    uint16_t count, slot, s3a[3], sf2[3], s1250, push, objj;
} SfCtPlan;
static SfCtPlan sf_ct;

/* Inputs of the pair loop that the caller set in WRAM ($7E:4FD4) or the
 * native prefix computed: i's object, $1F03, centre and half extents. */
typedef struct {
    unsigned obji, f03, centre[3], extent[3];
} SfCtSelf;

#if defined(SF_HOST)
/* Host counters for the whole replay and for the scored Corneria window. */
enum {
    SF_CT_NO_STATE, SF_CT_NO_HITBOX_I, SF_CT_NO_HITBOX_J, SF_CT_NO_OBJECT,
    SF_CT_NO_COUNT, SF_CT_NO_HORIZON, SF_CT_NO_COSTS, SF_CT_NO_PROGRAM,
    SF_CT_NO_SCENE, SF_CT_REASONS
};
static struct {
    uint64_t calls[2], admitted[2], declined[SF_CT_REASONS], kinds[3];
} sf_ct_stats[2];
#define SF_CT_COUNT(field) do { \
    ++sf_ct_stats[0].field; \
    if (g_sf.ticks >= 4951u && g_sf.ticks < 5851u) ++sf_ct_stats[1].field; \
} while (0)
#define SF_CT_DECLINE(reason) do { SF_CT_COUNT(declined[reason]); return false; } while (0)
/* Host runs write the counters to $SF_CONTACT_STATS at exit. */
static void sf_ct_report(void);
static void sf_ct_host_init(void)
{
    static bool done;
    if (!done) {
        done = true;
        atexit(sf_ct_report);
    }
}
#else
#define SF_CT_DECLINE(reason) return false
#endif

static inline unsigned sf_ct_word(uint32_t address)
{
    return g_ram[address] | (unsigned)g_ram[address + 1] << 8;
}

static inline void sf_ct_put(uint32_t address, unsigned value)
{
    g_ram[address] = (uint8_t)value;
    g_ram[address + 1] = (uint8_t)(value >> 8);
}

/* An object's fields $00..$35 through bank 0 must be WRAM and must not
 * share a byte with the scratch or stack bytes this call writes. */
static inline bool sf_ct_object(unsigned p, unsigned s)
{
    const unsigned e = p + 0x36u;
    return p >= 0x100u && e <= 0x2000u &&
           !(p < 0x125eu && e > 0x1250u) && !(p < 0x1f05u && e > 0x1ef2u) &&
           !(p <= s && e >= s);
}

/* SBC with carry set, 16 bits. */
static inline unsigned sf_ct_sbc(unsigned a, unsigned m, uint8_t *c, uint8_t *v)
{
    const unsigned r = (a - m) & 0xffffu;
    *c = a >= m;
    *v = ((a ^ m) & (a ^ r) & 0x8000u) != 0;
    return r;
}

/* One axis: $1250 = sum of half extents, A = |j - i| - $1250, BMI. */
static inline bool sf_ct_axis(SfCtPlan *p, unsigned pos, unsigned centre, unsigned extent,
                              uint32_t *clocks, uint32_t straight, uint32_t negated,
                              uint32_t hit, uint32_t miss, unsigned *a)
{
    p->wrote_1250 = 1;
    p->s1250 = (uint16_t)extent;
    unsigned d = (pos - centre) & 0xffffu;
    if (d & 0x8000u) {
        d = (~d + 1u) & 0xffffu;
        *clocks += negated;
    } else {
        *clocks += straight;
    }
    *a = sf_ct_sbc(d, extent, &p->c, &p->v);
    const bool overlap = (*a & 0x8000u) != 0;
    *clocks += overlap ? hit : miss;
    return overlap;
}
#define SF_CT_AXIS(k, pos, s, n, c, f, hit, out, tail) \
    sf_ct_axis(p, pos, self->centre[k], (sf_ct_word(sf_ct_table[k] + slot) + self->extent[k]) & 0xffffu, \
               &clocks, SF_CT_COST(s, c), SF_CT_COST(s, n) + SF_CT_COST(n, c), SF_CT_COST(c, hit), \
               SF_CT_COST(c, f) + SF_CT_COST(f, out) + (tail), &a)
/* Table extents per axis, in test order: $2ECC (with $3E), $2EC8 ($3A), $2ECA ($3C). */
static const uint16_t sf_ct_table[3] = { 0x2ecc, 0x2ec8, 0x2eca };

/* The pair loop from $7E:5788 (M=0) to its exit at $7E:579A. */
static bool sf_ct_pairs(SfCtPlan *p, const SfCtSelf *self, unsigned s, uint32_t clocks,
                        unsigned x, unsigned y)
{
    const unsigned obji = self->obji;
    if (!sf_ct_object(obji, s)) SF_CT_DECLINE(SF_CT_NO_OBJECT);
    /* $7E:52C4: $1EFD = $1EFB, $1EFF = $78 */
    unsigned count = sf_ct_word(0x1efb);
    if (!count || count > SF_CT_MAX_PAIRS) SF_CT_DECLINE(SF_CT_NO_COUNT);
    unsigned slot = y;
    const unsigned i_flags = g_ram[obji + 0x1d] & 0x80u;
    const unsigned i_mask = sf_ct_word(obji + 0x2e);
    const unsigned i_link = sf_ct_word(obji + 0x19);
    const unsigned i_top = g_ram[obji + 0x1f] & 0x80u;
    unsigned a = 0;
    for (;;) {
        /* $7E:5788: REP, LDA $1EFF, CLC, ADC #10, TAY, DEC $1EFD, BEQ $579A */
        const unsigned sum = slot + 10u;
        a = y = sum & 0xffffu;
        p->c = sum > 0xffffu;
        p->v = (~(slot ^ 10u) & (slot ^ a) & 0x8000u) != 0;
        if (!--count) {
            p->kind = SF_CT_COUNT;
            p->last = 0x5788;
            p->n = 0; p->z = 1; p->m = 0;
            p->a = (uint16_t)a; p->x = (uint16_t)x; p->y = (uint16_t)y;
            p->slot = (uint16_t)slot;
            p->count = 0;
            p->clocks = clocks;
            p->horizon = clocks + SF_CT_COST(0x5788, 0x579a);
            return true;
        }
        clocks += SF_CT_COST(0x5788, 0x5797) + SF_CT_COST(0x5797, 0x52d2);
        /* $7E:52D2: STY $1EFF, LDX $2EC4,Y, STZ $1EF8, LDY $76, test i */
        slot = y;
        p->wrote_f8 = 1;
        const unsigned objj = sf_ct_word(0x2ec4u + slot);
        x = objj;
        y = obji;
        if (i_flags) {
            clocks += SF_CT_COST(0x52d2, 0x52e9) + SF_CT_COST(0x52e9, 0x5788);
            continue;
        }
        clocks += SF_CT_COST(0x52d2, 0x52ec);
        if (!sf_ct_object(objj, s)) SF_CT_DECLINE(SF_CT_NO_OBJECT);
        /* $7E:52EC: no shared class bits */
        if (i_mask & sf_ct_word(objj + 0x2e) & 0xf8u) {
            clocks += SF_CT_COST(0x52ec, 0x52f6) + SF_CT_COST(0x52f6, 0x5788);
            continue;
        }
        clocks += SF_CT_COST(0x52ec, 0x52f9);
        /* $7E:52F9 and $7E:5301: neither links to the other */
        if (obji == sf_ct_word(objj + 0x19)) {
            clocks += SF_CT_COST(0x52f9, 0x52fe) + SF_CT_COST(0x52fe, 0x5788);
            continue;
        }
        clocks += SF_CT_COST(0x52f9, 0x5301);
        if (objj == i_link) {
            x = obji;
            clocks += SF_CT_COST(0x5301, 0x5307) + SF_CT_COST(0x5307, 0x5788);
            continue;
        }
        clocks += SF_CT_COST(0x5301, 0x530a);
        /* $7E:530A: $3A/$3C/$3E = j's position, then the owner test */
        p->wrote_3a = 1;
        p->s3a[0] = (uint16_t)sf_ct_word(objj + 0x0c);
        p->s3a[1] = (uint16_t)sf_ct_word(objj + 0x0e);
        p->s3a[2] = (uint16_t)sf_ct_word(objj + 0x10);
        y = objj;
        const unsigned j_top = g_ram[objj + 0x1f] & 0x80u;
        if (j_top && i_top) {
            clocks += SF_CT_COST(0x530a, 0x531f) + SF_CT_COST(0x531f, 0x5327) +
                      SF_CT_COST(0x5327, 0x5337);
        } else {
            clocks += j_top ? SF_CT_COST(0x530a, 0x531f) + SF_CT_COST(0x531f, 0x532c)
                            : SF_CT_COST(0x530a, 0x532c);
            if (sf_ct_word(objj + 0x04) == self->f03) {
                clocks += SF_CT_COST(0x532c, 0x5334) + SF_CT_COST(0x5334, 0x5788);
                continue;
            }
            clocks += SF_CT_COST(0x532c, 0x5337);
        }
        /* $7E:5337: LDX $1EFF, LDA $2EC6,X */
        x = slot;
        const unsigned list = sf_ct_word(0x2ec6u + slot);
        if (list) {
            /* $7E:5342: PHA, $1EF2.. = $3A.., axes, PLA at $7E:53AC */
            clocks += SF_CT_COST(0x5337, 0x5342);
            p->wrote_f2 = 1;
            memcpy(p->sf2, p->s3a, sizeof p->sf2);
            p->pushed = 1;
            p->push = (uint16_t)list;
            const uint32_t tail = SF_CT_COST(0x53ac, 0x5788);
            if (SF_CT_AXIS(0, p->s3a[2], 0x5342, 0x5363, 0x5367, 0x536d, 0x5370, 0x53ac, tail) &&
                SF_CT_AXIS(1, p->s3a[0], 0x5370, 0x5381, 0x5385, 0x538b, 0x538e, 0x53ac, tail) &&
                SF_CT_AXIS(2, p->s3a[1], 0x538e, 0x539f, 0x53a3, 0x53a9, 0x53b0, 0x53ac, tail))
                SF_CT_DECLINE(SF_CT_NO_HITBOX_J);
            continue;
        }
        clocks += SF_CT_COST(0x5337, 0x533f) + SF_CT_COST(0x533f, 0x570c);
        if (!(SF_CT_AXIS(0, p->s3a[2], 0x570c, 0x571d, 0x5721, 0x5727, 0x572a, 0x5788, 0) &&
              SF_CT_AXIS(1, p->s3a[0], 0x572a, 0x573b, 0x573f, 0x5745, 0x5748, 0x5788, 0) &&
              SF_CT_AXIS(2, p->s3a[1], 0x5748, 0x5759, 0x575d, 0x5763, 0x5766, 0x5788, 0)))
            continue;
        /* $7E:5766: PHX, mark both objects, PLX, JMP $579A with M=1. */
        p->kind = SF_CT_CONTACT;
        p->last = 0x5766;
        p->pushed = 1;
        p->push = (uint16_t)slot;
        p->objj = (uint16_t)objj;
        p->n = (slot & 0x8000u) != 0; p->z = slot == 0; p->m = 1;
        p->a = (uint16_t)a; p->x = (uint16_t)slot; p->y = (uint16_t)objj;
        p->slot = (uint16_t)slot;
        p->count = (uint16_t)count;
        p->clocks = clocks;
        p->horizon = clocks + SF_CT_COST(0x5766, 0x579a);
        return true;
    }
}

/* Could any head up to the next to last one meet a grant that yields or
 * stops the Super FX, or a due period? Grants alone are invisible: the
 * Super FX cannot see WRAM, and a native GPU3D launch only counts down. */
static bool sf_ct_quiet(uint32_t clocks)
{
    if (gsu.sfr & SR_GSU_GO) {
#if SF_GPU3D
        const unsigned pace = current_pace();
        if (!sf_g3.active || !timing.running) SF_CT_DECLINE(SF_CT_NO_PROGRAM);
        const uint32_t delta = timing.concurrent - timing.overlap_start + clocks;
        if (timing.defer_pace == pace && delta < timing.defer_for) return true;
        const uint32_t limit = timing.ceiling * pace;
        if (timing.charged >= limit) SF_CT_DECLINE(SF_CT_NO_HORIZON);
        const uint32_t until = sr_gsu_master(&timing, sr_gsu_available(&timing, timing.start) + delta);
        if (until >= SR_GSU_PERIOD) SF_CT_DECLINE(SF_CT_NO_HORIZON);
        const unsigned budget = sr_gsu_line_budget(&timing, pace, until, 0);
        if (timing.charged + budget < limit && budget < sf_g3.remaining) return true;
        SF_CT_DECLINE(SF_CT_NO_HORIZON);
#else
        SF_CT_DECLINE(SF_CT_NO_PROGRAM);
#endif
    }
#if SF_GPU3D
    if (sf_g3.active) SF_CT_DECLINE(SF_CT_NO_SCENE);
#endif
    if (!sr_gsu_period_due_at(&timing, sr_gsu_elapsed(&timing) + clocks)) return true;
    SF_CT_DECLINE(SF_CT_NO_HORIZON);
}

/* Both hooks: a synchronous JSR inside the renderer job, with its usual
 * widths and banks, no observer and no interrupt waiting. */
static bool sf_ct_entry(CpuState *cpu, RecompCompiledEntry source, uint32_t pc, unsigned m)
{
    const CpuReturnScope *scope = g_cpu_return_scope;
    const int top = g_recomp_stack_top;
    const unsigned s = cpu->S;
    if (source.entry_pc24 != pc || cpu != &g_cpu || inside_irq || g_fail || gsu.fault ||
        cpu->emulation || cpu->_flag_D || cpu->_flag_I || cpu->m_flag != m || cpu->x_flag ||
        cpu->D || cpu->DB != 0x7e || cpu->PB != 0x7e || !cpu->host_return_valid ||
        s < 0x102u || s > 0x1ffdu || (s >= 0x1250u && s <= 0x125eu) || (s >= 0x1ef2u && s <= 0x1f05u) ||
        !scope || scope->cpu != cpu || scope->entry_stack != s ||
        scope->frame_bytes != 2 || scope->adjusted_return ||
        top <= 0 || !g_cpu_entry_hrv[top - 1] || g_cpu_entry_s[top - 1] != s ||
        (gsu.sfr & SR_GSU_IRQ) || !sr_unobserved_wram(0) ||
        (pending.charge != EMPTY_BLOCK &&
         pending.charge != ((gsu.sfr & SR_GSU_GO) ? OVERLAPPED_BLOCK : CPU_BLOCK)))
        return false;
    const unsigned resume = (sf_ct_word(s + 1u) + 1u) & 0xffffu;
    return scope->continuation == (0x7e0000u | resume) && sf_ct_estimate();
}

/* The caller's block up to the hook, as retire_block would charge it. */
static bool sf_ct_incoming(uint32_t pc, uint32_t *clocks)
{
    *clocks = 0;
    return pending.charge == EMPTY_BLOCK || estimate_pending(&pending, pc, clocks);
}

#if defined(SF_CONTACT_CHECK)
static bool sf_ct_check(CpuState *cpu, const SfCtPlan *p);
#endif

static bool sf_ct_admit(CpuState *cpu, SfCtPlan *p)
{
    if (!sf_ct_quiet(p->horizon)) return false;
    const bool trivial = p->kind == SF_CT_TRIVIAL;
    p->final = trivial ? 0x52a3 : 0x579a;
    p->end = trivial ? 0x52a5 : 0x579c;
    p->last_mx = trivial ? 2 : 0;
#if defined(SF_CONTACT_CHECK)
    return sf_ct_check(cpu, p);
#else
    (void)cpu;
    return true;
#endif
}

bool SfContactEntryReady(CpuState *cpu, RecompCompiledEntry source)
{
    coarse_settle();
#if defined(SF_HOST)
    sf_ct_host_init();
    SF_CT_COUNT(calls[0]);
#endif
    if (!sf_ct_entry(cpu, source, 0x7e4fad, 1)) SF_CT_DECLINE(SF_CT_NO_STATE);
    SfCtPlan *p = &sf_ct;
    memset(p, 0, sizeof *p);
    uint32_t clocks;
    if (!sf_ct_incoming(0x7e4fad, &clocks)) SF_CT_DECLINE(SF_CT_NO_COSTS);
    /* $7E:4FAD: STX $78, LDY $2EC4,X, TYX, STX $76, LDA $1D,X, AND #$80 */
    const unsigned index = cpu->X;
    const unsigned obji = sf_ct_word(0x2ec4u + index);
    if (!sf_ct_object(obji, cpu->S)) SF_CT_DECLINE(SF_CT_NO_OBJECT);
    p->prefix = 1;
    p->index = (uint16_t)index;
    p->obji = (uint16_t)obji;
    if (g_ram[obji + 0x1d] & 0x80u) {
        /* BRL $52A3: SEP #$20, RTS */
        p->kind = SF_CT_TRIVIAL;
        p->last = 0x4fbb;
        p->n = 1; p->z = 0; p->c = cpu->_flag_C; p->v = cpu->_flag_V; p->m = 1;
        p->a = (uint16_t)((cpu->A & 0xff00u) | 0x80u);
        p->x = p->y = (uint16_t)obji;
        p->clocks = clocks + SF_CT_COST(0x4fad, 0x4fbb);
        p->horizon = p->clocks + SF_CT_COST(0x4fbb, 0x52a3);
        return sf_ct_admit(cpu, p);
    }
    /* $7E:4FBE: $1F03 = object $04, $1EF9 = $F7 = 0, LDA $2EC6,Y, BNE $4FD4 */
    if (sf_ct_word(0x2ec6u + index)) SF_CT_DECLINE(SF_CT_NO_HITBOX_I);
    /* $7E:52A6: half extents from the table, centre from the object */
    p->f03 = (uint16_t)sf_ct_word(obji + 0x04);
    p->ext[0] = (uint16_t)sf_ct_word(0x2ec8u + index);   /* $1258 */
    p->ext[1] = (uint16_t)sf_ct_word(0x2ecau + index);   /* $125A */
    p->ext[2] = (uint16_t)sf_ct_word(0x2eccu + index);   /* $125C */
    p->pos[0] = (uint16_t)sf_ct_word(obji + 0x0c);       /* $6C */
    p->pos[1] = (uint16_t)sf_ct_word(obji + 0x10);       /* $6E */
    p->pos[2] = (uint16_t)sf_ct_word(obji + 0x0e);       /* $74 */
    const SfCtSelf self = { obji, p->f03, { p->pos[1], p->pos[0], p->pos[2] },
                            { p->ext[2], p->ext[0], p->ext[1] } };
    clocks += SF_CT_COST(0x4fad, 0x4fbe) + SF_CT_COST(0x4fbe, 0x4fd1) +
              SF_CT_COST(0x4fd1, 0x52a6) + SF_CT_COST(0x52a6, 0x5788);
    return sf_ct_pairs(p, &self, cpu->S, clocks, obji, index) && sf_ct_admit(cpu, p);
}

bool SfContactPairsReady(CpuState *cpu, RecompCompiledEntry source)
{
    coarse_settle();
#if defined(SF_HOST)
    sf_ct_host_init();
    SF_CT_COUNT(calls[1]);
#endif
    if (!sf_ct_entry(cpu, source, 0x7e52c4, 0)) SF_CT_DECLINE(SF_CT_NO_STATE);
    SfCtPlan *p = &sf_ct;
    memset(p, 0, sizeof *p);
    uint32_t clocks;
    if (!sf_ct_incoming(0x7e52c4, &clocks)) SF_CT_DECLINE(SF_CT_NO_COSTS);
    clocks += SF_CT_COST(0x52c4, 0x5788);
    const SfCtSelf self = {
        sf_ct_word(0x76), sf_ct_word(0x1f03),
        { sf_ct_word(0x6e), sf_ct_word(0x6c), sf_ct_word(0x74) },
        { sf_ct_word(0x125c), sf_ct_word(0x1258), sf_ct_word(0x125a) },
    };
    return sf_ct_pairs(p, &self, cpu->S, clocks, cpu->X, sf_ct_word(0x78)) && sf_ct_admit(cpu, p);
}

/* Commit the plan's writes. Only $7E:5766 can alias (both objects may
 * be one record), so it runs in the original order on live memory. */
static void sf_ct_store(CpuState *cpu, SfCtPlan *p)
{
    if (p->prefix) {
        sf_ct_put(0x78, p->index);
        sf_ct_put(0x76, p->obji);
        if (p->kind != SF_CT_TRIVIAL) {
            sf_ct_put(0x1f03, p->f03);
            g_ram[0x1ef9] = 0;
            g_ram[0xf7] = 0;
            sf_ct_put(0x1258, p->ext[0]);
            sf_ct_put(0x125a, p->ext[1]);
            sf_ct_put(0x125c, p->ext[2]);
            sf_ct_put(0x6c, p->pos[0]);
            sf_ct_put(0x6e, p->pos[1]);
            sf_ct_put(0x74, p->pos[2]);
        }
    }
    if (p->kind == SF_CT_TRIVIAL) return;
    sf_ct_put(0x1efd, p->count);
    sf_ct_put(0x1eff, p->slot);
    if (p->wrote_f8) g_ram[0x1ef8] = 0;
    if (p->wrote_3a) {
        sf_ct_put(0x3a, p->s3a[0]);
        sf_ct_put(0x3c, p->s3a[1]);
        sf_ct_put(0x3e, p->s3a[2]);
    }
    if (p->wrote_f2) {
        sf_ct_put(0x1ef2, p->sf2[0]);
        sf_ct_put(0x1ef4, p->sf2[1]);
        sf_ct_put(0x1ef6, p->sf2[2]);
    }
    if (p->wrote_1250) sf_ct_put(0x1250, p->s1250);
    if (p->pushed) {
        g_ram[cpu->S] = (uint8_t)(p->push >> 8);
        g_ram[cpu->S - 1u] = (uint8_t)p->push;
    }
    if (p->kind == SF_CT_CONTACT) {
        const unsigned obji = sf_ct_word(0x76), objj = p->objj;
        g_ram[obji + 0x1d] |= 0x80u;
        sf_ct_put(obji + 0x1b, objj);
        g_ram[objj + 0x1d] |= 0x80u;
        sf_ct_put(objj + 0x1b, obji);
        const uint8_t low = g_ram[obji + 0x35] | g_ram[0x1ef9];
        g_ram[obji + 0x35] = low;
        p->a = (uint16_t)((p->a & 0xff00u) | low);
    }
}

/* Charge the skipped blocks with the last one pending, then pass the
 * next to last head (no event possible) and, with last, the last head. */
static void sf_ct_finish(CpuState *cpu, const SfCtPlan *p, bool last)
{
    const uint8_t charge = (gsu.sfr & SR_GSU_GO) ? OVERLAPPED_BLOCK : CPU_BLOCK;
    if (charge == OVERLAPPED_BLOCK) timing.concurrent += p->clocks;
    else timing.cpu += p->clocks;
    pending = (PendingBlock){0x7e0000u | p->last, p->last_mx, 0, 0x7e, charge};
    cpu->A = p->a;
    cpu->X = p->x;
    cpu->Y = p->y;
    cpu->m_flag = p->m;
    cpu->_flag_N = p->n;
    cpu->_flag_Z = p->z;
    cpu->_flag_C = p->c;
    cpu->_flag_V = p->v;
    cpu_mirrors_to_p(cpu);
    cpu_trace_block_clocked(cpu, 0x7e0000u | p->final);
    if (!last) return;
    cpu->m_flag = 1; /* SEP #$20 */
    cpu_mirrors_to_p(cpu);
    cpu_trace_block_clocked(cpu, 0x7e0000u | p->end);
}

static RecompReturn sf_ct_run(CpuState *cpu)
{
#if defined(SF_HOST)
    SF_CT_COUNT(kinds[sf_ct.kind]);
#endif
    sf_ct_store(cpu, &sf_ct);
    sf_ct_finish(cpu, &sf_ct, true);
    return RECOMP_RETURN_NORMAL;
}

RecompReturn SfContactEntry(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
#if defined(SF_HOST)
    SF_CT_COUNT(admitted[0]);
#endif
    return sf_ct_run(cpu);
}

RecompReturn SfContactPairs(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
#if defined(SF_HOST)
    SF_CT_COUNT(admitted[1]);
#endif
    return sf_ct_run(cpu);
}

#if defined(SF_CONTACT_CHECK)
#include "../tools/contact/check.h"
#endif

#if defined(SF_HOST)
static void sf_ct_report(void)
{
    const char *path = getenv("SF_CONTACT_STATS");
    FILE *out = path ? fopen(path, "w") : NULL;
    if (!out) return;
    static const char *const names[SF_CT_REASONS] = {
        "state", "hitbox-i", "hitbox-j", "object", "count", "horizon", "costs",
        "gsu-program", "scene-without-go",
    };
    for (unsigned w = 0; w < 2; ++w) {
        const unsigned long long *c = (const unsigned long long *)&sf_ct_stats[w];
        fprintf(out, "%s: calls 4FAD %llu 52C4 %llu, admitted 4FAD %llu 52C4 %llu "
                     "(trivial %llu, count %llu, contact %llu)\n  declined",
                w ? "ticks 4951..5850" : "all ticks", c[0], c[1], c[2], c[3],
                (unsigned long long)sf_ct_stats[w].kinds[0], (unsigned long long)sf_ct_stats[w].kinds[1],
                (unsigned long long)sf_ct_stats[w].kinds[2]);
        for (unsigned r = 0; r < SF_CT_REASONS; ++r)
            fprintf(out, " %s %llu", names[r], (unsigned long long)sf_ct_stats[w].declined[r]);
        fputc('\n', out);
    }
#if defined(SF_CONTACT_CHECK)
    fprintf(out, "check admitted %llu compared %llu (trivial %llu, count %llu, contact %llu), "
                 "generated blocks %llu; ticks 4951..5850: compared %llu, generated blocks %llu\n",
            (unsigned long long)sf_ct_chk.admitted, (unsigned long long)sf_ct_chk.compared,
            (unsigned long long)sf_ct_chk.kinds[0], (unsigned long long)sf_ct_chk.kinds[1],
            (unsigned long long)sf_ct_chk.kinds[2], (unsigned long long)sf_ct_chk.blocks,
            (unsigned long long)sf_ct_chk.window_compared, (unsigned long long)sf_ct_chk.window_blocks);
#endif
    fclose(out);
}
#endif
