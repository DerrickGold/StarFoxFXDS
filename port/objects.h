/* OBJECTS=1: native passes over the list of live objects. Included by the
 * game adapter after schedule.h. Star Fox US rev 2 walks that list (head
 * $121D, link at object+0, about 17 objects in flight) several times a
 * tick, each pass at its own moment:
 *
 *   $02:F58F  before the shapes are drawn: one draw node per object in
 *             Super FX RAM ($70:0EF2, 30 bytes each), relative to the camera
 *   $02:F4FF  after they are drawn: mark what lies behind the camera or off
 *             the near side, remove objects that may go
 *   $03:B3D2  the nearest object with an engine sound ($1F3D, $1F3F)
 *   $03:B350  the first object that starts a fly-by sound
 *   $1F:C03D  the table of objects that can collide ($7E:2EC4)
 *
 * They cannot share one walk: the scripts move the objects before the first
 * and the third, and $02:F4FF reads what the drawing left. What they cost is
 * not the walk but the translated blocks, each with its own timekeeping.
 *
 * A pass runs here when nothing can fall inside it (no interrupt due, no
 * Super FX program running) and every object lies in low work RAM. Otherwise
 * the predicate declines and the translated code runs. The draw list, by far
 * the longest pass, instead takes the interrupt itself between two objects.
 *
 * Work RAM, Super FX RAM and the registers the callers use end up as in the
 * original; bytes below the stack pointer do not. The CPU time is charged as
 * a fixed amount per pass and per object, fitted to the generated estimates.
 * tools/objects/check.sh compares both on the host. */
#if !SF_CLOCKS
#error "OBJECTS=1 needs CLOCKS=1"
#endif
#include "snesrecomp/game/compiled_entry.h"

enum { SF_OB_MAX = 96, SF_OB_NODES = 0x0ef2, SF_OB_NODE = 0x1e };
enum { SF_OB_DRAW, SF_OB_AFTER, SF_OB_SOUND, SF_OB_FLYBY, SF_OB_TABLE, SF_OB_PASSES, SF_OB_CONTACT = SF_OB_PASSES };

/* CPU clocks of each pass: fixed, per object, per object that takes the
 * long path (drawn, drawn, has a sound, may start one, can collide). Fitted
 * to the translated code with the log of tools/objects/check.sh. */
static const struct { uint16_t base, object, extra; } sf_ob_cost[SF_OB_PASSES] = {
    {426, 829, 1518}, {0, 290, 500}, {314, 622, 307}, {43, 110, 700}, {88, 312, 829},
};

static uint16_t sf_ob_list[SF_OB_MAX];
static unsigned sf_ob_count, sf_ob_extra;
static bool sf_ob_near;  /* an interrupt may fall inside this pass */

static inline unsigned ob_word(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static inline void ob_put(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* Follow the list. Every object must lie in the low 8 KB of work RAM, which
 * all data banks used here show at the same addresses. */
static bool sf_ob_walk(unsigned limit)
{
    unsigned n = 0;
    for (unsigned o = ob_word(g_ram + 0x121d); o; o = ob_word(g_ram + o)) {
        if (n == SF_OB_MAX || o < 0x100u || o > 0x2000u - 0x36u || (o <= limit && o + 0x36u > limit - 16u))
            return false;
        sf_ob_list[n++] = (uint16_t)o;
    }
    sf_ob_count = n;
    return true;
}

/* No pass may meet an event: charge its longest form and ask. Every pass
 * sets its own register widths. Those that restore the caller's at the end
 * are only taken with wide index registers, which the caller gets back. */
static bool sf_ob_ready(const CpuState *cpu, RecompCompiledEntry source, uint32_t pc, unsigned pass,
                        unsigned frame)
{
    coarse_settle();
    const CpuReturnScope *scope = g_cpu_return_scope;
    const int top = g_recomp_stack_top;
    const unsigned s = cpu->S;
    if (source.entry_pc24 != pc || cpu != &g_cpu || inside_irq || g_fail || gsu.fault ||
        cpu->emulation || cpu->_flag_D || cpu->_flag_I || cpu->D ||
        !cpu->host_return_valid || s < 0x120u || s > 0x1ffdu ||
        !scope || scope->cpu != cpu || scope->entry_stack != s || scope->frame_bytes != frame ||
        scope->adjusted_return || top <= 0 || !g_cpu_entry_hrv[top - 1] || g_cpu_entry_s[top - 1] != s ||
        (gsu.sfr & (SR_GSU_GO | SR_GSU_IRQ)) || !sr_unobserved_wram(0) ||
        (pending.charge != EMPTY_BLOCK && pending.charge != CPU_BLOCK))
        return false;
#if SF_GPU3D
    if (sf_g3.active) return false;
#endif
    if (cpu->x_flag && pass != SF_OB_SOUND && pass != SF_OB_FLYBY) return false;
    if (!sf_ob_walk(s)) return false;
    uint32_t incoming = 0;
    if (pending.charge != EMPTY_BLOCK && !estimate_pending(&pending, pc, &incoming)) return false;
    const uint32_t clocks = incoming + sf_ob_cost[pass].base +
                            sf_ob_count * (uint32_t)(sf_ob_cost[pass].object + sf_ob_cost[pass].extra);
    sf_ob_near = sr_gsu_period_due_at(&timing, sr_gsu_elapsed(&timing) + clocks + clocks / 4u);
#if !defined(SF_OBJECTS_CHECK)
    if (pass == SF_OB_DRAW) return true;
#endif
    return !sf_ob_near;
}

static void sf_ob_charge(uint32_t pc, unsigned pass)
{
    retire_block(pc);
    timing.cpu += sf_ob_cost[pass].base + sf_ob_count * (uint32_t)sf_ob_cost[pass].object +
                  sf_ob_extra * (uint32_t)sf_ob_cost[pass].extra;
}

/* Absolute addresses below $2000 reach work RAM. */
static inline bool sf_ob_low_bank(const CpuState *cpu) { return !(cpu->DB & 0x40u) || cpu->DB == 0x7eu; }

#if defined(SF_OBJECTS_CHECK)
static bool sf_ob_dry;       /* a trial run: no port writes, no transfer */
static uint32_t sf_ob_next;  /* where the trial run would have continued */
#define SF_OB_DRY sf_ob_dry
#else
#define SF_OB_DRY false
#endif

/* Go on in the translated code at a declared function. */
static RecompReturn sf_ob_continue(uint32_t to, uint32_t from)
{
#if defined(SF_OBJECTS_CHECK)
    if (sf_ob_dry) {
        sf_ob_next = to;
        return RECOMP_RETURN_NORMAL;
    }
#endif
    if (!cpu_hle_tailcall_request(to, from)) fail(14);
    return RECOMP_RETURN_TAILCALL;
}

/* $02:F5AF, the head of the original loop, with its registers: an interrupt
 * that is due runs here. The time of the pass is charged by the pass. */
static void sf_ob_draw_head(CpuState *cpu, unsigned node, unsigned object, uint32_t clocks)
{
    timing.cpu += clocks;
    cpu->X = (uint16_t)node;
    cpu->Y = (uint16_t)object;
    cpu_trace_block_clocked(cpu, 0x02f5af);
    coarse_settle();
    pending.charge = EMPTY_BLOCK;
}

/* $02:F58F (JSR from $02:F4E7): returns A = nodes, X = end of the list. */
static void sf_ob_draw(CpuState *cpu)
{
    uint8_t *const ram = g_ram, *const fx = gsu.ram;
    uint8_t *q = fx + SF_OB_NODES;
    unsigned drawn = 0, o = 0;
    const bool stop = sf_ob_near;
    const uint16_t s = cpu->S;
    const uint8_t bank = cpu->DB;
    uint32_t clocks = sf_ob_cost[SF_OB_DRAW].base;
    cpu_mirrors_to_p(cpu);
    const uint8_t flags = cpu->P;
    ob_put(fx + 0x0220, ob_word(ram + 0x195f));
    ob_put(fx + 0x00c8, ob_word(ram + 0xc3));
#if SF_GPU3D && SF_GLIDE
    for (unsigned i = 0; i < 3; ++i) g3_node_camera[i] = (uint16_t)ob_word(ram + 0xc1 + 2 * i);
#endif
    retire_block(0x02f58f);
    if (stop) { /* PHP, PHB, the data bank, REP #$30 */
        ram[s] = flags;
        ram[s - 1u] = bank;
        cpu->S = (uint16_t)(s - 2u);
        cpu->DB = 0x7e;
        cpu->m_flag = cpu->x_flag = 0;
        cpu_mirrors_to_p(cpu);
    }
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        o = sf_ob_list[i];
        uint8_t *const p = ram + o;
        if (stop) {
            sf_ob_draw_head(cpu, (unsigned)(q - fx), o, clocks);
            clocks = 0;
        }
        clocks += sf_ob_cost[SF_OB_DRAW].object;
        const unsigned spin = ob_word(ram + 0x15bb), still = ob_word(ram + 0x1777);
        const unsigned cx = ob_word(ram + 0xc1), cy = ob_word(ram + 0xc3), cz = ob_word(ram + 0xc5);
        p[0x08] = (uint8_t)((p[0x08] & 0xe1u) | 0x08u);
        if (p[0x20] & 0x08u) continue;
        clocks += sf_ob_cost[SF_OB_DRAW].extra;
        const uint8_t *const e = ram + 0x1cd0 + o;
        const unsigned state = p[0x1d];
        ob_put(q + 0x02, p[0x09] & 1u ? 0x3a98u : 0u);
        q[0x04] = p[0x12];
        q[0x05] = p[0x13];
        q[0x06] = p[0x14];
        q[0x07] = (uint8_t)state;
        q[0x08] = p[0x04];
        q[0x09] = p[0x05];
        ob_put(q + 0x10, ob_word(p + 0x0e) - cy);
        ob_put(q + 0x12, ob_word(p + 0x0c) - cx);
        ob_put(q + 0x14, ob_word(p + 0x10) - cz);
        ob_put(q + 0x16, o != still ? ob_word(e + 0x1a) : (spin & 7u) < 4u ? 0x807cu : 0x800cu);
        if (p[0x08] & 1u) {
            q[0x18] = p[0x0a];
            if (state & 0x10u) {
                ob_put(q + 0x0a, o);
                q[0x0c] = p[0x22];
                q[0x0d] = p[0x23];
                q[0x0e] = p[0x24];
            }
        } else {
            q[0x18] = 0;
        }
        p[0x1d] = (uint8_t)(state & 0xfdu);
        q[0x19] = (e[0x17] & 0x80u ? e[0x17] : spin) & 0x7fu;
        q[0x1a] = (e[0x16] & 0x80u ? e[0x16] : spin) & 0x7fu;
        q[0x1b] = e[0x0f];
        q[0x1c] = e[0x24];
        q[0x1d] = e[0x25];
#if SF_GPU3D && SF_GLIDE
        g3_node_object[drawn] = (uint16_t)o;
#endif
        q += SF_OB_NODE;
        ++drawn;
    }
    ob_put(ram + 0x123a, o);
    ob_put(ram + 0x1ee5, drawn);
    ob_put(fx + 0x01b6, drawn);
    if (gsu.ram_watch && (uint32_t)(q - fx) > gsu.ram_watch) gsu.ram_stored = true;
    sf_ob_extra = drawn;
    timing.cpu += clocks;
    cpu->S = s;
    cpu->DB = bank;
    cpu->P = flags;
    cpu_p_to_mirrors(cpu);
    cpu->A = (uint16_t)drawn;
    cpu->X = (uint16_t)(q - fx);
    cpu->Y = 0;
}

/* $02:F4FF (JSL). The first drawn object adds the caller's carry to its
 * depth test, the others add none. Objects to remove need $1F:BFDC, so a
 * pass that finds one is left to the translated code. */
static bool sf_ob_behind(const CpuState *cpu, unsigned o, const uint8_t *q, unsigned carry)
{
    const unsigned shape = ob_word(g_ram + o + 4u);
    return (cpu_read16((CpuState *)cpu, 0, (uint16_t)(shape + 0x0eu)) + ob_word(q + 0x14) + carry) & 0x8000u;
}

static uint32_t sf_ob_gone[(SF_OB_MAX + 31u) / 32u];

static bool sf_ob_after_plan(const CpuState *cpu)
{
    const uint8_t *q = gsu.ram + SF_OB_NODES;
    unsigned carry = cpu->_flag_C;
    memset(sf_ob_gone, 0, sizeof sf_ob_gone);
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        const unsigned o = sf_ob_list[i];
        const uint8_t *const p = g_ram + o;
        if (p[0x20] & 0x08u) continue;
        if (ob_word(p + 4) + 0x0eu > 0xfffeu) return false;
        if (sf_ob_behind(cpu, o, q, carry)) {
            if (!(g_ram[0x14d0] & 1u) && !(p[0x2e] & 4u) && (p[0x09] & 8u)) return false;
            sf_ob_gone[i / 32u] |= 1u << (i & 31u);
        }
        carry = 0;
        q += SF_OB_NODE;
    }
    return true;
}

static void sf_ob_after(CpuState *cpu)
{
    const uint8_t *q = gsu.ram + SF_OB_NODES;
    unsigned drawn = 0;
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        uint8_t *const p = g_ram + sf_ob_list[i];
        if (p[0x20] & 0x08u) continue;
        if (sf_ob_gone[i / 32u] >> (i & 31u) & 1u) p[0x08] &= 0xf7u;
        p[0x08] |= q[0x13] & 0x80u ? 0x14u : 0x10u;
        q += SF_OB_NODE;
        ++drawn;
    }
    if (drawn) ob_put(g_ram + 0x14c5, (unsigned)(q - gsu.ram) - SF_OB_NODE);
    sf_ob_extra = drawn;
    cpu->A = 0;
    cpu->X = (uint16_t)(q - gsu.ram);
    cpu->Y = 0;
}

/* $03:B3D2 (JSR). Five shapes have a sound of their own ($03:B4CD) and end
 * the search. Otherwise the nearest object ahead or behind wins; the code
 * from $03:B449 turns a target that stayed the same into a sound command. */
static RecompReturn sf_ob_sound(CpuState *cpu)
{
    uint8_t *const ram = g_ram;
    const unsigned player = ob_word(ram + ob_word(ram + 0x1238) + 0x10);
    unsigned nearest = 0x7fff, best = 0, special = 0, distance = 0, loud = 0, found = 0, shape = 0;
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        const unsigned o = sf_ob_list[i];
        const uint8_t *const p = ram + o;
        shape = ob_word(p + 4);
        if (shape == 0xc7c0u || shape == 0xd9b0u || shape == 0xd994u || shape == 0xd95cu || shape == 0xc050u) {
            special = o;
            sf_ob_count = i + 1u;
            break;
        }
        if (p[0x08] & 1u || !(ram[0x1ce8 + o] | ram[0x1ce9 + o])) continue;
        ++loud;
        distance = (ob_word(p + 0x10) - player) & 0xffffu;
        if (distance & 0x8000u) distance = (0u - distance) & 0xffffu;
        if (nearest < distance) continue;
        nearest = distance;
        best = o;
        ++found;
    }
    ob_put(ram + 0x1f3d, best);
    if (found) ob_put(ram + 0x1f3f, nearest);
    if (loud) ob_put(ram + 0x1250, distance);
    sf_ob_extra = loud;
    sf_ob_charge(0x03b3d2, SF_OB_SOUND);
    cpu->x_flag = 0; /* REP #$30 */
    cpu->A = (uint16_t)nearest;
    cpu->X = (uint16_t)special;
    cpu->Y = (uint16_t)(special ? shape : 0u);
    cpu->_flag_Z = !special;
    cpu->_flag_N = 0;
    cpu->_flag_C = 1;
    if (special || (best && best == ob_word(ram + 0x1f66))) {
        cpu->m_flag = 0;
        cpu_mirrors_to_p(cpu);
        return sf_ob_continue(special ? 0x03b4cdu : 0x03b449u, 0x03b447u);
    }
    cpu->X = (uint16_t)best;
    cpu->m_flag = 1; /* SEP #$20 */
    cpu_mirrors_to_p(cpu);
    if (!SF_OB_DRY) cpu_write8(cpu, cpu->DB, 0x2142, 0);
    ob_put(ram + 0x1f66, best);
    return RECOMP_RETURN_NORMAL;
}

/* $03:B350 (JSR). An object near enough continues at $03:B39B. A and its
 * width are left as the last object tested leaves them. */
static RecompReturn sf_ob_flyby(CpuState *cpu)
{
    uint8_t *const ram = g_ram;
    const unsigned player = ob_word(ram + 0x1238), px = ob_word(ram + 0x14f6), pz = ob_word(ram + player + 0x10);
    unsigned a = cpu->A, o = 0, i = 0, m = 1, tested = 0;
    bool found = false;
    for (; i < sf_ob_count && !found; ++i) {
        o = sf_ob_list[i];
        const uint8_t *const p = ram + o;
        unsigned low = p[0x2a];
        if (low == 0xffu) {
            ++tested;
            low = p[0x1f] & 0x08u;
            if (low) {
                low = p[0x20] & 0x02u;
                if (!low) {
                    m = 0;
                    a = (px - ob_word(p + 0x0c)) & 0xffffu;
                    if (a & 0x8000u ? a < 0xfed4u : a >= 0x012cu) continue;
                    a = (ob_word(p + 0x10) - pz) & 0xffffu;
                    found = a < 0x0064u;
                    continue;
                }
            }
        }
        m = 1;
        a = (a & 0xff00u) | low;
    }
    sf_ob_extra = tested;
    sf_ob_count = i;
    sf_ob_charge(0x03b350, SF_OB_FLYBY);
    cpu->A = (uint16_t)a;
    cpu->X = (uint16_t)(found ? o : 0u);
    cpu->Y = (uint16_t)(found ? player : 0u);
    cpu->m_flag = (uint8_t)m;
    cpu->x_flag = 0;
    cpu->_flag_C = 0;
    cpu->_flag_N = found;
    cpu->_flag_Z = !found;
    cpu_mirrors_to_p(cpu);
    if (!found) return RECOMP_RETURN_NORMAL;
    return sf_ob_continue(0x03b39bu, 0x03b393u);
}

/* $1F:C03D (JSL): object, then words $08, $0A, $0C and $0E of its shape,
 * read through the caller's data bank. */
static void sf_ob_table(CpuState *cpu)
{
    uint8_t *const ram = g_ram;
    unsigned y = 0, n = 0;
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        const unsigned o = sf_ob_list[i];
        const uint8_t *const p = ram + o;
        if (p[0x2e] & 4u || p[0x1e] & 1u || !p[0x2a] || p[0x08] & 1u) continue;
        const unsigned shape = ob_word(p + 4);
        uint8_t *const t = ram + 0x2ec4 + y;
        ob_put(t, o);
        for (unsigned k = 0; k < 4; ++k)
            ob_put(t + 2 + 2 * k, cpu_read16(cpu, cpu->DB, (uint16_t)(shape + 8u + 2u * k)));
        y += 10;
        ++n;
    }
    ob_put(ram + 0x1efb, n);
    sf_ob_extra = n;
    if (sf_ob_count) {
        cpu->A = 0;
        cpu->Y = (uint16_t)y;
    }
    cpu->X = 0;
}

static bool sf_ob_table_plan(const CpuState *cpu)
{
    if (!sf_ob_low_bank(cpu) || cpu->DB == 0x7eu) return false;
    for (unsigned i = 0; i < sf_ob_count; ++i) {
        const unsigned shape = ob_word(g_ram + sf_ob_list[i] + 4u);
        if (shape < 0x8000u || shape > 0xffeeu) return false;
    }
    return true;
}

static bool sf_ob_player(const CpuState *cpu)
{
    const unsigned player = ob_word(g_ram + 0x1238);
    return sf_ob_low_bank(cpu) && cpu->DB != 0x7eu && player <= 0x2000u - 0x12u;
}

#if defined(SF_OBJECTS_CHECK)
#include "../tools/objects/check.h"
#else
#define SF_OB_ADMIT(cpu, pass) true
#endif

bool SfObDrawReady(CpuState *cpu, RecompCompiledEntry source)
{
    return sf_ob_ready(cpu, source, 0x02f58f, SF_OB_DRAW, 2) && sf_ob_count && SF_OB_ADMIT(cpu, SF_OB_DRAW);
}

RecompReturn SfObDraw(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    sf_ob_draw(cpu);
    return RECOMP_RETURN_NORMAL;
}

bool SfObAfterReady(CpuState *cpu, RecompCompiledEntry source)
{
    return sf_ob_ready(cpu, source, 0x02f4ff, SF_OB_AFTER, 3) && sf_ob_count && sf_ob_after_plan(cpu) &&
           SF_OB_ADMIT(cpu, SF_OB_AFTER);
}

RecompReturn SfObAfter(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    sf_ob_after(cpu);
    sf_ob_charge(0x02f4ff, SF_OB_AFTER);
    return RECOMP_RETURN_NORMAL;
}

bool SfObSoundReady(CpuState *cpu, RecompCompiledEntry source)
{
    return sf_ob_ready(cpu, source, 0x03b3d2, SF_OB_SOUND, 2) && sf_ob_count && sf_ob_player(cpu) &&
           SF_OB_ADMIT(cpu, SF_OB_SOUND);
}

RecompReturn SfObSound(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    return sf_ob_sound(cpu);
}

bool SfObFlybyReady(CpuState *cpu, RecompCompiledEntry source)
{
    return sf_ob_ready(cpu, source, 0x03b350, SF_OB_FLYBY, 2) && sf_ob_count && sf_ob_player(cpu) &&
           SF_OB_ADMIT(cpu, SF_OB_FLYBY);
}

RecompReturn SfObFlyby(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    return sf_ob_flyby(cpu);
}

bool SfObTableReady(CpuState *cpu, RecompCompiledEntry source)
{
    return sf_ob_ready(cpu, source, 0x1fc03d, SF_OB_TABLE, 3) && sf_ob_table_plan(cpu) &&
           SF_OB_ADMIT(cpu, SF_OB_TABLE);
}

RecompReturn SfObTable(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    sf_ob_table(cpu);
    sf_ob_charge(0x1fc03d, SF_OB_TABLE);
    return RECOMP_RETURN_NORMAL;
}
