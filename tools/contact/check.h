/* Host-only differential check of port/contact.h (tools/contact/check.sh).
 * Included at the end of contact.h when SF_CONTACT_CHECK is defined.
 *
 * For every call the predicate admits, run the native plan on the live
 * state through its next to last head (where no event can occur), save
 * the result, restore the state and decline. The generated code then runs
 * the same call. When it reaches that head, its whole state must equal the
 * saved one: all 128 KiB of WRAM, the CPU registers and flags, the clock
 * and Super FX schedule (timing, pending block, deadline), the Super FX
 * board, the GPU3D launch and the adapter's counters. The guest itself
 * only ever runs the generated code, so the host log must also equal the
 * base log of a CONTACT=0 build. */
static void checkpoint(CpuState *cpu, uint32_t pc);

typedef struct {
    uint8_t ram[0x20000];
    CpuState cpu;
    SrGsuTiming timing;
    PendingBlock pending;
    SrGsuDeadline deadline;
    SrGsu gsu;
#if SF_GPU3D
    uint8_t g3[sizeof sf_g3];
#endif
    uint8_t sf[sizeof g_sf];
    uint32_t resume_pc;
} SfCtState;

static SfCtState sf_ct_before, sf_ct_expect, sf_ct_actual;
/* The generated path of the armed call, for diagnostics. */
static struct { uint32_t from, to, mx, clocks; } sf_ct_path[8192];
static unsigned sf_ct_steps;
static struct {
    bool armed, dry;
    uint32_t at, events;
    uint64_t admitted, compared, kinds[3], blocks, window_compared, window_blocks;
} sf_ct_chk;

static void sf_ct_save(SfCtState *s, const CpuState *cpu)
{
    memcpy(s->ram, g_ram, sizeof s->ram);
    s->cpu = *cpu;
    s->timing = timing;
    s->pending = pending;
    s->deadline = deadline;
    s->gsu = gsu;
#if SF_GPU3D
    memcpy(s->g3, &sf_g3, sizeof s->g3);
#endif
    memcpy(s->sf, (const void *)(uintptr_t)&g_sf, sizeof s->sf);
    s->resume_pc = resume_pc;
}

static void sf_ct_load(const SfCtState *s, CpuState *cpu)
{
    memcpy(g_ram, s->ram, sizeof s->ram);
    *cpu = s->cpu;
    timing = s->timing;
    pending = s->pending;
    deadline = s->deadline;
    gsu = s->gsu;
#if SF_GPU3D
    memcpy(&sf_g3, s->g3, sizeof s->g3);
#endif
    memcpy((void *)(uintptr_t)&g_sf, s->sf, sizeof s->sf);
    resume_pc = s->resume_pc;
}

static void sf_ct_dump(void)
{
    uint32_t total = 0, mine = 0;
    for (unsigned i = 0; i < sf_ct_steps && i < sizeof sf_ct_path / sizeof *sf_ct_path; ++i) {
        unsigned k = 0;
        while (k < SF_CT_EDGE_COUNT && !(0x7e0000u + sf_ct_edges[k].from == sf_ct_path[i].from &&
                                         0x7e0000u + sf_ct_edges[k].to == sf_ct_path[i].to)) ++k;
        total += sf_ct_path[i].clocks;
        fprintf(stderr, "  %06x -> %06x mx %u: %u", sf_ct_path[i].from, sf_ct_path[i].to,
                sf_ct_path[i].mx, sf_ct_path[i].clocks);
        if (k < SF_CT_EDGE_COUNT) {
            mine += sf_ct_costs[k];
            fprintf(stderr, " table %u mx %u%s\n", sf_ct_costs[k], sf_ct_edges[k].mx,
                    sf_ct_costs[k] != sf_ct_path[i].clocks ? " DIFFERENT" : "");
        } else {
            fprintf(stderr, " (no table edge)\n");
        }
    }
    fprintf(stderr, "  generated %u clocks over %u blocks, table %u, plan %u + last\n",
            total, sf_ct_steps, mine, sf_ct.clocks);
}

static void sf_ct_fatal(const char *what)
{
    sf_ct_dump();
    fprintf(stderr, "contact check: %s at tick %u (pc %06x)\n", what, (unsigned)g_sf.ticks,
            (unsigned)sf_ct_chk.at);
    sf_ct_report();
    abort();
}

static void sf_ct_compare(void)
{
    const SfCtState *e = &sf_ct_expect, *a = &sf_ct_actual;
    for (unsigned i = 0; i < sizeof e->ram; ++i)
        if (e->ram[i] != a->ram[i]) {
            fprintf(stderr, "WRAM $%05x native %02x generated %02x\n", i, e->ram[i], a->ram[i]);
            sf_ct_fatal("memory differs");
        }
    const CpuState *x = &e->cpu, *y = &a->cpu;
    if (x->A != y->A || x->X != y->X || x->Y != y->Y || x->S != y->S || x->D != y->D ||
        x->DB != y->DB || x->PB != y->PB || x->m_flag != y->m_flag || x->x_flag != y->x_flag ||
        x->emulation != y->emulation || x->_flag_N != y->_flag_N || x->_flag_V != y->_flag_V ||
        x->_flag_Z != y->_flag_Z || x->_flag_C != y->_flag_C || x->_flag_I != y->_flag_I ||
        x->_flag_D != y->_flag_D) {
        fprintf(stderr, "native A %04x X %04x Y %04x S %04x m%u NVZC %u%u%u%u\n",
                x->A, x->X, x->Y, x->S, x->m_flag, x->_flag_N, x->_flag_V, x->_flag_Z, x->_flag_C);
        fprintf(stderr, "generated A %04x X %04x Y %04x S %04x m%u NVZC %u%u%u%u\n",
                y->A, y->X, y->Y, y->S, y->m_flag, y->_flag_N, y->_flag_V, y->_flag_Z, y->_flag_C);
        sf_ct_fatal("registers differ");
    }
    if (memcmp(&e->timing, &a->timing, sizeof e->timing)) {
        fprintf(stderr, "native cpu %u concurrent %u charged %u issued %u defer %u\n",
                e->timing.cpu, e->timing.concurrent, e->timing.charged, e->timing.issued,
                e->timing.defer_for);
        fprintf(stderr, "generated cpu %u concurrent %u charged %u issued %u defer %u\n",
                a->timing.cpu, a->timing.concurrent, a->timing.charged, a->timing.issued,
                a->timing.defer_for);
        sf_ct_fatal("schedule differs");
    }
    if ((e->pending.token ^ a->pending.token) & 0xffffffu || e->pending.mx != a->pending.mx ||
        e->pending.dp != a->pending.dp || e->pending.db != a->pending.db ||
        e->pending.charge != a->pending.charge)
        sf_ct_fatal("pending block differs");
    if (memcmp(&e->deadline, &a->deadline, sizeof e->deadline)) sf_ct_fatal("deadline differs");
    if (memcmp(&e->gsu, &a->gsu, sizeof e->gsu)) sf_ct_fatal("Super FX differs");
#if SF_GPU3D
    if (memcmp(e->g3, a->g3, sizeof e->g3)) sf_ct_fatal("GPU3D launch differs");
#endif
    if (memcmp(e->sf, a->sf, sizeof e->sf)) sf_ct_fatal("adapter counters differ");
    if (e->resume_pc != a->resume_pc) sf_ct_fatal("resume PC differs");
}

static bool sf_ct_check(CpuState *cpu, const SfCtPlan *p)
{
    if (sf_ct_chk.armed) sf_ct_fatal("previous call never reached its head");
    ++sf_ct_chk.admitted;
    ++sf_ct_chk.kinds[p->kind];
    sf_ct_save(&sf_ct_before, cpu);
    const unsigned events = sf_ct_events;
    const bool running = (gsu.sfr & SR_GSU_GO) != 0;
    SfCtPlan plan = *p;
    sf_ct_chk.dry = true;
    sf_ct_store(cpu, &plan);
    sf_ct_finish(cpu, &plan, false);
    sf_ct_chk.dry = false;
    if (sf_ct_events != events) sf_ct_fatal("event in native run");
    if (running && !(gsu.sfr & SR_GSU_GO)) sf_ct_fatal("Super FX stopped in native run");
    sf_ct_save(&sf_ct_expect, cpu);
    sf_ct_load(&sf_ct_before, cpu);
    sf_ct_chk.armed = true;
    sf_ct_steps = 0;
    sf_ct_chk.at = 0x7e0000u | p->final;
    sf_ct_chk.events = sf_ct_events;
    return false;
}

static void sf_ct_check_checkpoint(CpuState *cpu, uint32_t pc)
{
    if (sf_ct_chk.armed && !sf_ct_chk.dry && !inside_irq &&
        sf_ct_steps < sizeof sf_ct_path / sizeof *sf_ct_path) {
        uint32_t clocks = 0;
        if (pending.charge != EMPTY_BLOCK) estimate_pending(&pending, pc, &clocks);
        sf_ct_path[sf_ct_steps].from = pending.token & 0xffffffu;
        sf_ct_path[sf_ct_steps].to = pc;
        sf_ct_path[sf_ct_steps].mx = pending.mx;
        sf_ct_path[sf_ct_steps].clocks = clocks;
        ++sf_ct_steps;
    }
    checkpoint(cpu, pc);
    if (!sf_ct_chk.armed || sf_ct_chk.dry || inside_irq || pc != sf_ct_chk.at) return;
    sf_ct_chk.armed = false;
    if (sf_ct_events != sf_ct_chk.events) sf_ct_fatal("event in generated run");
    sf_ct_save(&sf_ct_actual, cpu);
    sf_ct_compare();
    ++sf_ct_chk.compared;
    sf_ct_chk.blocks += sf_ct_steps;
    if (g_sf.ticks >= 4951u && g_sf.ticks < 5851u) {
        ++sf_ct_chk.window_compared;
        sf_ct_chk.window_blocks += sf_ct_steps;
    }
}
