/* Host-only comparison of port/objects.h and port/contact.h with the
 * translated code (tools/objects/check.sh). Included by port/objects.h when
 * SF_OBJECTS_CHECK is defined.
 *
 * For every pass the predicate admits, run the native one on the live
 * state, keep the result, restore the state and decline. The translated
 * code then runs the same pass. At the block where the native one would go
 * on, all of work RAM, the Super FX RAM and the registers must be equal,
 * except for the bytes below the stack pointer. The guest itself only ever
 * runs translated code. Each pass also logs its size and CPU clocks, from
 * which sf_ob_cost is fitted. */
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint8_t ram[0x20000], fx[0x10000];
    CpuState cpu;
    uint8_t stored;
} SfObState;

static SfObState sf_ob_before, sf_ob_expect;
static struct {
    bool armed, dirty;
    uint32_t at, start, tick;
    unsigned pass, count, extra, stack, declared;
    uint64_t compared[SF_OB_PASSES + 1], skipped;
    uint16_t did[7];
    FILE *log;
} sf_ob_chk;

static bool sf_ob_check(CpuState *cpu, unsigned pass);
#if SF_CONTACT
static void sf_ct_run(CpuState *cpu);
static uint16_t sf_ct_did[7];
#endif

static void sf_ob_save(SfObState *s, const CpuState *cpu)
{
    memcpy(s->ram, g_ram, sizeof s->ram);
    memcpy(s->fx, gsu.ram, sizeof s->fx);
    s->cpu = *cpu;
    s->stored = gsu.ram_stored;
}

static void sf_ob_load(const SfObState *s, CpuState *cpu)
{
    memcpy(g_ram, s->ram, sizeof s->ram);
    memcpy(gsu.ram, s->fx, sizeof s->fx);
    *cpu = s->cpu;
    gsu.ram_stored = s->stored;
}

static void sf_ob_report(void)
{
    static const char *const names[] = {"draw list", "after drawing", "nearest sound", "fly-by", "contact table", "contacts"};
    for (unsigned i = 0; i <= SF_OB_PASSES; ++i)
        fprintf(stderr, "objects check: %s equal %llu times\n", names[i], (unsigned long long)sf_ob_chk.compared[i]);
    fprintf(stderr, "objects check: %llu not compared (an event fell inside)\n", (unsigned long long)sf_ob_chk.skipped);
    if (sf_ob_chk.log) fclose(sf_ob_chk.log);
}

static bool sf_ob_check(CpuState *cpu, unsigned pass)
{
    static bool ready;
    if (!ready) {
        ready = true;
        const char *path = getenv("SF_OBJECTS_LOG");
        sf_ob_chk.log = path ? fopen(path, "w") : NULL;
        atexit(sf_ob_report);
    }
    if (sf_ob_chk.armed) ++sf_ob_chk.skipped;
    const SrGsuTiming clock = timing;
    const PendingBlock block = pending;
    const SrGsuDeadline limit = deadline;
    uint32_t incoming = 0;
    static const uint32_t heads[] = {0x02f58f, 0x02f4ff, 0x03b3d2, 0x03b350, 0x1fc03d, 0x7e4fad};
    if (pending.charge != EMPTY_BLOCK) estimate_pending(&pending, heads[pass], &incoming);
    const unsigned s = cpu->S, count = sf_ob_count;
    sf_ob_save(&sf_ob_before, cpu);
    sf_ob_dry = true;
    sf_ob_next = 0;
    switch (pass) {
    case SF_OB_DRAW: sf_ob_draw(cpu); break;
    case SF_OB_AFTER: sf_ob_after(cpu); sf_ob_charge(heads[pass], pass); break;
    case SF_OB_SOUND: sf_ob_sound(cpu); break;
    case SF_OB_FLYBY: sf_ob_flyby(cpu); break;
#if SF_CONTACT
    case SF_OB_CONTACT:
        sf_ct_run(cpu);
        memcpy(sf_ob_chk.did, sf_ct_did, sizeof sf_ob_chk.did);
        break;
#endif
    default: sf_ob_table(cpu); sf_ob_charge(heads[pass], pass); break;
    }
    sf_ob_dry = false;
    sf_ob_chk.armed = true;
    sf_ob_chk.dirty = false;
    sf_ob_chk.pass = pass;
    sf_ob_chk.count = sf_ob_count;
    sf_ob_chk.extra = sf_ob_extra;
    sf_ob_chk.stack = s;
    sf_ob_chk.tick = g_sf.ticks;
    sf_ob_chk.start = clock.cpu + clock.concurrent + incoming;
    sf_ob_chk.declared = timing.cpu + timing.concurrent - sf_ob_chk.start;
    if (!sf_ob_next) { /* the caller pops the return address */
        sf_ob_next = g_cpu_return_scope->continuation;
        cpu->S = (uint16_t)(s + g_cpu_return_scope->frame_bytes);
    }
    sf_ob_chk.at = sf_ob_next;
    sf_ob_save(&sf_ob_expect, cpu);
    sf_ob_load(&sf_ob_before, cpu);
    timing = clock;
    pending = block;
    deadline = limit;
    sf_ob_count = count;
    return false;
}
#define SF_OB_ADMIT(cpu, pass) sf_ob_check(cpu, pass)

static void sf_ob_fatal(const char *what)
{
    fprintf(stderr, "objects check: pass %u, %s at tick %u, going on at %06x\n", sf_ob_chk.pass, what,
            (unsigned)g_sf.ticks, (unsigned)sf_ob_chk.at);
    fflush(NULL);
    abort();
}

/* Called for every block head before the adapter sees it. */
void sf_ob_check_block(CpuState *cpu, uint32_t pc)
{
    if (!sf_ob_chk.armed) return;
    if (inside_irq || g_sf.ticks != sf_ob_chk.tick) sf_ob_chk.dirty = true;
    if (inside_irq || (pc & 0xffffffu) != sf_ob_chk.at) return;
    const CpuState *const e = &sf_ob_expect.cpu;
    if (cpu->S != e->S) return;
    sf_ob_chk.armed = false;
    if (sf_ob_chk.dirty) {
        ++sf_ob_chk.skipped;
        return;
    }
    const unsigned s = sf_ob_chk.stack, pass = sf_ob_chk.pass;
    for (unsigned i = 0; i < sizeof sf_ob_expect.ram; ++i)
        if (g_ram[i] != sf_ob_expect.ram[i] && !(i <= s && i + 32u > s)) {
            fprintf(stderr, "WRAM $%05x native %02x translated %02x before %02x\n", i, sf_ob_expect.ram[i],
                    g_ram[i], sf_ob_before.ram[i]);
            sf_ob_fatal("work RAM differs");
        }
    for (unsigned i = 0; i < sizeof sf_ob_expect.fx; ++i)
        if (gsu.ram[i] != sf_ob_expect.fx[i]) {
            fprintf(stderr, "$70:%04x native %02x translated %02x before %02x\n", i, sf_ob_expect.fx[i],
                    gsu.ram[i], sf_ob_before.fx[i]);
            sf_ob_fatal("Super FX RAM differs");
        }
    const bool restores = pass == SF_OB_DRAW || pass == SF_OB_AFTER || pass == SF_OB_TABLE;
    if ((pass != SF_OB_CONTACT && (cpu->A != e->A || cpu->X != e->X || cpu->Y != e->Y)) || cpu->DB != e->DB || cpu->m_flag != e->m_flag ||
        cpu->x_flag != e->x_flag ||
        (restores && (cpu->_flag_C != e->_flag_C || cpu->_flag_Z != e->_flag_Z || cpu->_flag_N != e->_flag_N ||
                      cpu->_flag_V != e->_flag_V))) {
        fprintf(stderr, "native A %04x X %04x Y %04x DB %02x m%u NVZC %u%u%u%u\n", e->A, e->X, e->Y, e->DB,
                e->m_flag, e->_flag_N, e->_flag_V, e->_flag_Z, e->_flag_C);
        fprintf(stderr, "translated A %04x X %04x Y %04x DB %02x m%u NVZC %u%u%u%u\n", cpu->A, cpu->X, cpu->Y,
                cpu->DB, cpu->m_flag, cpu->_flag_N, cpu->_flag_V, cpu->_flag_Z, cpu->_flag_C);
        sf_ob_fatal("registers differ");
    }
    coarse_settle();
    uint32_t last = 0;
    if (pending.charge != EMPTY_BLOCK) estimate_pending(&pending, pc & 0xffffffu, &last);
    if (sf_ob_chk.log)
        fprintf(sf_ob_chk.log, "%u %u %u %u %u", pass, sf_ob_chk.count, sf_ob_chk.extra,
                timing.cpu + timing.concurrent + last - sf_ob_chk.start, sf_ob_chk.declared);
    for (unsigned i = 0; sf_ob_chk.log && pass == SF_OB_CONTACT && i < 7; ++i)
        fprintf(sf_ob_chk.log, " %u", sf_ob_chk.did[i]);
    if (sf_ob_chk.log) fputc('\n', sf_ob_chk.log);
    ++sf_ob_chk.compared[pass];
}
