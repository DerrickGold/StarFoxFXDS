/* CONTACT=1: native object contact checks. Included by the game adapter
 * after schedule.h and objects.h. Star Fox US rev 2 copies this job to WRAM
 * at reset; the renderer wrapper ($7E:4F10) calls it through $7E:4F4C after
 * it launches the Super FX and before it polls GO.
 *
 * $7E:4FAD tests entry i of the object table at $7E:2EC4 (10 bytes an
 * entry: object, hitbox list, three half extents) against every later entry
 * j and stops at the first contact, which marks both objects. An object is
 * one box around its centre or a list of boxes, each with an offset that
 * turns with the object about one axis:
 *
 *   +0 next box   +2 number of frames, 18 bytes apart   +3 offset x, y, z
 *   +9 bits 4-6: axis z, y or x, bits 0-3: left shift of a turned offset
 *   +$0A half extents x, y, z   +$10 bits to report
 *
 * The whole call runs here when no object shares a byte with its scratch or
 * the stack and the Super FX is idle or draws natively. Otherwise the
 * predicate declines and the translated code runs. An interrupt or the end
 * of a drawing that falls inside the call comes at its own time, but after
 * the work is done: the handlers neither read nor write what it uses.
 * Work RAM ends up as in the original, scratch included, except for bytes
 * below the stack pointer; the caller reads no register. The CPU time is
 * charged from the number of boxes and pairs, fitted to the generated
 * estimates. tools/objects/check.sh compares both on the host. */
#if !SF_CLOCKS
#error "CONTACT=1 needs CLOCKS=1"
#endif
#include <string.h>

enum { SF_CT_MAX_PAIRS = 128, SF_CT_MAX_BOXES = 64 };
enum { SF_CT_SINE = 0x5c72, SF_CT_COSINE = 0x5cb2 }; /* relocated table, one byte each */

/* What a call did, and the CPU clocks of each kind of step: the call, a box
 * of i, turning it, a pair tested, one that gets to the positions, a box of
 * j, turning it. Fitted with the log of tools/objects/check.sh. */
enum { SF_CT_CALL, SF_CT_BOX, SF_CT_TURN, SF_CT_PAIR, SF_CT_NEAR, SF_CT_BOX_J, SF_CT_TURN_J, SF_CT_STEPS };
static uint16_t sf_ct_did[SF_CT_STEPS];
static const uint16_t sf_ct_cost[SF_CT_STEPS] = {1290, 1060, 3780, 680, 1085, 1900, 2650};

static inline unsigned ct_word(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static inline void ct_put(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* High byte of a product as $4202/$4203 give it for 2|a| and |b|. */
static inline unsigned sf_ct_mul(unsigned a, unsigned b)
{
    const unsigned high = ((((a & 0x80u ? 0u - a : a) << 1) & 0xffu) * ((b & 0x80u ? 0u - b : b) & 0xffu)) >> 8;
    return (a ^ b) & 0x80u ? 0u - high : high;
}

static inline void sf_ct_sign(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = v & 0x80u ? 0xffu : 0u;
}

/* $7E:593D, $7E:579D and $7E:5ADA: turn one pair of offsets. */
static void sf_ct_turn(uint8_t *ram, unsigned angle, unsigned from_a, unsigned from_b, unsigned to_a, unsigned to_b)
{
    const unsigned sine = ram[SF_CT_SINE + angle], cosine = ram[SF_CT_COSINE + angle];
    const unsigned a = ram[from_a], b = ram[from_b];
    ram[0x15f3] = (uint8_t)sine;
    ram[0x15f4] = (uint8_t)cosine;
    sf_ct_sign(ram + to_a, sf_ct_mul(a, cosine) + sf_ct_mul(b, sine));
    sf_ct_sign(ram + to_b, sf_ct_mul(b, cosine) - sf_ct_mul(a, sine));
}

static inline unsigned sf_ct_wide(unsigned byte) { return byte & 0x80u ? byte | 0xff00u : byte; }

/* The box an animated list shows now: object+$1CE7 picks it, or the tick. */
static unsigned sf_ct_frame(uint8_t *ram, unsigned box, unsigned object)
{
    const unsigned frames = ram[box + 2];
    if (!frames) return box;
    unsigned at = (frames - 1u) & 0xffu;
    ram[0x02] = (uint8_t)at;
    const unsigned own = ram[0x1ce7 + object];
    at &= own & 0x80u ? own : ram[0x15bb];
    if (!at) return box;
    at &= 0x7fu;
    ct_put(ram + 0x02, at);
    return (box + 0x12u * at) & 0xffffu;
}

/* Centre of a box: its offset, turned with the object, plus the object's
 * position. The scratch is that of the original's separate paths. */
static void sf_ct_centre(uint8_t *ram, unsigned box, unsigned object, unsigned saved, unsigned turned,
                         const uint8_t *px, const uint8_t *py, const uint8_t *pz,
                         uint8_t *to_x, uint8_t *to_y, uint8_t *to_z)
{
    const uint8_t *const b = ram + box, *const o = ram + object;
    const unsigned kind = b[0x09], shift = kind & 15u;
    unsigned x = ct_word(b + 3), y = ct_word(b + 5), z = ct_word(b + 7);
    ram[0xf6] = (uint8_t)kind;
    if (kind & 0x70u) {
        unsigned last;
        ++sf_ct_did[turned];
        if (kind & 0x10u) {
            ram[0x02] = ram[0x04] = b[3];
            ram[0x08] = ram[0x0a] = b[5];
            if (o[0x14]) sf_ct_turn(ram, o[0x14], 0x02, 0x08, 0x04, 0x0a);
            last = sf_ct_wide(ram[0x0a]);
            x = sf_ct_wide(ram[0x04]) << shift;
            y = last << shift;
        } else {
            ram[0x90] = ram[0x15c2] = b[7];
            if (kind & 0x20u) {
                ram[0x02] = ram[0x04] = b[3];
                if (o[0x13]) sf_ct_turn(ram, (0u - o[0x13]) & 0xffu, 0x02, 0x90, 0x04, 0x15c2);
                x = sf_ct_wide(ram[0x04]) << shift;
            } else {
                ram[0x08] = ram[0x0a] = b[5];
                if (o[0x12]) sf_ct_turn(ram, o[0x12], 0x08, 0x90, 0x0a, 0x15c2);
                y = sf_ct_wide(ram[0x0a]) << shift;
            }
            last = sf_ct_wide(ram[0x15c2]);
            z = last << shift;
        }
        ct_put(ram + 0x02, last);
        if (shift) ct_put(ram + 0xf8, saved);
    }
    ct_put(to_x, x + ct_word(px));
    ct_put(to_y, y + ct_word(py));
    ct_put(to_z, z + ct_word(pz));
}

/* One axis: $1250 = sum of the half extents, overlap if |a - b| is less. */
static inline bool sf_ct_axis(uint8_t *ram, const uint8_t *a, const uint8_t *b, const uint8_t *ea, const uint8_t *eb)
{
    const unsigned extent = (ct_word(ea) + ct_word(eb)) & 0xffffu;
    unsigned d = (ct_word(a) - ct_word(b)) & 0xffffu;
    ct_put(ram + 0x1250, extent);
    if (d & 0x8000u) d = (0u - d) & 0xffffu;
    return (d - extent) & 0x8000u;
}

/* i's box is at $6C, $74, $6E with half extents $1258, $125A, $125C; the
 * other one at $3A, $3C, $3E. The original tests z, x, y. */
static bool sf_ct_overlap(uint8_t *ram, const uint8_t *half)
{
    return sf_ct_axis(ram, ram + 0x3e, ram + 0x6e, half + 4, ram + 0x125c) &&
           sf_ct_axis(ram, ram + 0x3a, ram + 0x6c, half, ram + 0x1258) &&
           sf_ct_axis(ram, ram + 0x3c, ram + 0x74, half + 2, ram + 0x125a);
}

static void sf_ct_mark(uint8_t *ram, unsigned i, unsigned j)
{
    ram[i + 0x1d] |= 0x80u;
    ct_put(ram + i + 0x1b, j);
    ram[j + 0x1d] |= 0x80u;
    ct_put(ram + j + 0x1b, i);
}

/* $7E:53B0: the boxes of j, after the one around all of them overlapped. */
static bool sf_ct_boxes(uint8_t *ram, unsigned i, unsigned j, unsigned box)
{
    for (unsigned n = 0; box && n < SF_CT_MAX_BOXES; ++n) {
        box = sf_ct_frame(ram, box, j);
        ++sf_ct_did[SF_CT_BOX_J];
        sf_ct_centre(ram, box, j, j, SF_CT_TURN_J, ram + 0x1ef2, ram + 0x1ef4, ram + 0x1ef6,
                     ram + 0x3a, ram + 0x3c, ram + 0x3e);
        if (sf_ct_overlap(ram, ram + box + 0x0a)) ram[0x1ef8] |= ram[box + 0x10];
        box = ct_word(ram + box);
    }
    if (!ram[0x1ef8]) return false;
    sf_ct_mark(ram, i, j);
    ram[j + 0x35] |= ram[0x1ef8];
    ram[i + 0x35] |= ram[0x1ef9];
    return true;
}

/* $7E:52C4: i's current box against every later entry. */
static void sf_ct_pairs(uint8_t *ram, unsigned i)
{
    const unsigned mask = ct_word(ram + i + 0x2e), top = ram[i + 0x1f], owner = ct_word(ram + 0x1f03);
    const unsigned first = ct_word(ram + 0x78);
    unsigned left = ct_word(ram + 0x1efb), slot = first;
    for (;;) {
        if (!--left) break;
        slot += 10u;
        ++sf_ct_did[SF_CT_PAIR];
        ram[0x1ef8] = 0;
        if (ram[i + 0x1d] & 0x80u) continue;
        const uint8_t *const entry = ram + 0x2ec4 + slot;
        const unsigned j = ct_word(entry);
        const uint8_t *const o = ram + j;
        if ((mask & o[0x2e] & 0xf8u) || ct_word(o + 0x19) == i || ct_word(ram + i + 0x19) == j) continue;
        memcpy(ram + 0x3a, o + 0x0c, 6);
        if (!(o[0x1f] & top & 0x80u) && ct_word(o + 4) == owner) continue;
        ++sf_ct_did[SF_CT_NEAR];
        const unsigned boxes = ct_word(entry + 2);
        if (boxes) memcpy(ram + 0x1ef2, ram + 0x3a, 6);
        if (!sf_ct_overlap(ram, entry + 4)) continue;
        if (boxes) {
            if (!sf_ct_boxes(ram, i, j, boxes)) continue;
        } else {
            sf_ct_mark(ram, i, j);
            ram[i + 0x35] |= ram[0x1ef9];
        }
        break;
    }
    ct_put(ram + 0x1efd, left);
    ct_put(ram + 0x1eff, slot);
}

/* The call itself, from the entry at X. */
static void sf_ct_call(uint8_t *ram, unsigned index)
{
    const uint8_t *const entry = ram + 0x2ec4 + index;
    const unsigned i = ct_word(entry);
    const uint8_t *const o = ram + i;
    ct_put(ram + 0x78, index);
    ct_put(ram + 0x76, i);
    if (o[0x1d] & 0x80u) return;
    ct_put(ram + 0x1f03, ct_word(o + 4));
    ram[0x1ef9] = 0;
    ram[0xf7] = 0;
    unsigned box = ct_word(entry + 2);
    if (!box) {
        memcpy(ram + 0x1258, entry + 4, 6);
        memcpy(ram + 0x6c, o + 0x0c, 2);
        memcpy(ram + 0x6e, o + 0x10, 2);
        memcpy(ram + 0x74, o + 0x0e, 2);
        sf_ct_pairs(ram, i);
        return;
    }
    for (unsigned n = 0; box && n < SF_CT_MAX_BOXES; ++n) {
        ram[0x1efa] = 0;
        box = sf_ct_frame(ram, box, i);
        ++sf_ct_did[SF_CT_BOX];
        sf_ct_centre(ram, box, i, box, SF_CT_TURN, o + 0x0c, o + 0x0e, o + 0x10,
                     ram + 0x6c, ram + 0x74, ram + 0x6e);
        memcpy(ram + 0x1258, ram + box + 0x0a, 6);
        ram[0x1ef9] = ram[box + 0x10];
        sf_ct_pairs(ram, i);
        box = ct_word(ram + box);
    }
}

/* An object's fields $00..$35 through bank 0 must be WRAM and must not
 * share a byte with the scratch or stack bytes this call writes. */
static inline bool sf_ct_object(unsigned p, unsigned s)
{
    const unsigned e = p + 0x36u;
    return p >= 0x100u && e <= 0x2000u &&
           !(p < 0x125eu && e > 0x1250u) && !(p < 0x15f5u && e > 0x15c2u) && !(p < 0x1f05u && e > 0x1ef2u) &&
           !(p <= s && e >= s - 16u);
}

/* Does everything fit, and about how long does the original take? */
static bool sf_ct_plan(unsigned index, unsigned s, uint32_t *clocks)
{
    const uint8_t *const ram = g_ram;
    const unsigned left = ct_word(ram + 0x1efb);
    if (!left || left > SF_CT_MAX_PAIRS || index > 10u * SF_CT_MAX_PAIRS) return false;
    for (unsigned k = 0; k < left; ++k)
        if (!sf_ct_object(ct_word(ram + 0x2ec4 + index + 10u * k), s)) return false;
    unsigned boxes = 0;
    for (unsigned box = ct_word(ram + 0x2ec6 + index); box; box = ct_word(ram + box))
        if (++boxes == SF_CT_MAX_BOXES) return false;
    const uint32_t pairs = (left - 1u) * (uint32_t)(sf_ct_cost[SF_CT_PAIR] + sf_ct_cost[SF_CT_NEAR]);
    *clocks = sf_ct_cost[SF_CT_CALL] +
              (boxes ? boxes * (pairs + sf_ct_cost[SF_CT_BOX] + sf_ct_cost[SF_CT_TURN]) : pairs);
    return true;
}

/* Could an event fall within that time: an interrupt, a host yield or the
 * end of a Super FX program? Grants alone are invisible: the Super FX cannot
 * see WRAM, and a native GPU3D launch only counts down. */
static bool sf_ct_quiet(uint32_t clocks)
{
    if (gsu.sfr & SR_GSU_GO) {
#if SF_GPU3D
        const unsigned pace = current_pace();
        if (!sf_g3.active || !timing.running) return false;
        const uint32_t delta = timing.concurrent - timing.overlap_start + clocks;
        if (timing.defer_pace == pace && delta < timing.defer_for) return true;
        const uint32_t limit = timing.ceiling * pace;
        if (timing.charged >= limit) return false;
        const uint32_t until = sr_gsu_master(&timing, sr_gsu_available(&timing, timing.start) + delta);
        if (until >= SR_GSU_PERIOD) return false;
        const unsigned budget = sr_gsu_line_budget(&timing, pace, until, 0);
        return timing.charged + budget < limit && budget < sf_g3.remaining;
#else
        return false;
#endif
    }
#if SF_GPU3D
    if (sf_g3.active) return false;
#endif
    return !sr_gsu_period_due_at(&timing, sr_gsu_elapsed(&timing) + clocks);
}

/* Is the Super FX idle, or only counting down a native drawing? */
static bool sf_ct_super_fx(void)
{
#if SF_GPU3D
    return gsu.sfr & SR_GSU_GO ? sf_g3.active && timing.running : !sf_g3.active;
#else
    return !(gsu.sfr & SR_GSU_GO);
#endif
}

static bool sf_ct_near; /* an event may fall inside this call */

/* Let the time of the call pass. After a checkpoint the coarse budget says
 * how long nothing can happen, so each step ends at the next event. The
 * block is $7E:5788, the head of the original's loop over the pairs. */
static void sf_ct_spend(CpuState *cpu, uint32_t clocks)
{
    uint32_t step = sf_ct_near ? 1u : clocks;
    while (clocks) {
        if (step > clocks) step = clocks;
        if (gsu.sfr & SR_GSU_GO) timing.concurrent += step;
        else timing.cpu += step;
        clocks -= step;
        if (!sf_ct_near) break;
        cpu_trace_block_clocked(cpu, 0x7e5788);
        step = coarse.counter && coarse.left >= 512u ? coarse.left + 1u : 512u;
        coarse_settle();
        pending.charge = EMPTY_BLOCK;
    }
}

static void sf_ct_run(CpuState *cpu)
{
    memset(sf_ct_did, 0, sizeof sf_ct_did);
    sf_ct_did[SF_CT_CALL] = 1;
    sf_ct_call(g_ram, cpu->X);
    uint32_t clocks = 0;
    for (unsigned i = 0; i < SF_CT_STEPS; ++i) clocks += sf_ct_did[i] * (uint32_t)sf_ct_cost[i];
    retire_block(0x7e4fad);
    sf_ct_spend(cpu, clocks);
    cpu->m_flag = 1; /* SEP #$20 before every RTS */
    cpu_mirrors_to_p(cpu);
}

/* A synchronous JSR inside the renderer job, with its usual widths and
 * banks, no observer and no interrupt waiting. */
bool SfContactEntryReady(CpuState *cpu, RecompCompiledEntry source)
{
    coarse_settle();
    const CpuReturnScope *scope = g_cpu_return_scope;
    const int top = g_recomp_stack_top;
    const unsigned s = cpu->S;
    if (source.entry_pc24 != 0x7e4fadu || cpu != &g_cpu || inside_irq || g_fail || gsu.fault ||
        cpu->emulation || cpu->_flag_D || cpu->_flag_I || !cpu->m_flag || cpu->x_flag ||
        cpu->D || cpu->DB != 0x7e || cpu->PB != 0x7e || !cpu->host_return_valid ||
        s < 0x120u || s > 0x1ffdu || (s >= 0x1250u && s <= 0x126eu) || (s >= 0x1ef2u && s <= 0x1f15u) ||
        !scope || scope->cpu != cpu || scope->entry_stack != s ||
        scope->frame_bytes != 2 || scope->adjusted_return ||
        top <= 0 || !g_cpu_entry_hrv[top - 1] || g_cpu_entry_s[top - 1] != s ||
        (gsu.sfr & SR_GSU_IRQ) || !sr_unobserved_wram(0) ||
        (pending.charge != EMPTY_BLOCK &&
         pending.charge != ((gsu.sfr & SR_GSU_GO) ? OVERLAPPED_BLOCK : CPU_BLOCK)))
        return false;
    uint32_t clocks, incoming = 0;
    if (!sf_ct_super_fx() || !sf_ct_plan(cpu->X, s, &clocks) ||
        (pending.charge != EMPTY_BLOCK && !estimate_pending(&pending, 0x7e4fad, &incoming)))
        return false;
    sf_ct_near = !sf_ct_quiet(incoming + clocks);
#if defined(SF_OBJECTS_CHECK)
    return !sf_ct_near && sf_ob_check(cpu, SF_OB_CONTACT);
#else
    return true;
#endif
}

RecompReturn SfContactEntry(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    sf_ct_run(cpu);
    return RECOMP_RETURN_NORMAL;
}
