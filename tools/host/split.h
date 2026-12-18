/* Host test only. Replay one real scheduler grant in smaller slices,
 * starting from the same device and RAM. Never schedule extra CPU work.
 * The resident ROM reader and the current polygon callback have no
 * external effects. This test is unsuitable for mutable readers or hooks.
 * Suppress host IRQ delivery on the copy but compare the latched IRQ. */
static SrGsu split_board;
static unsigned split_cap;
static uint8_t *split_ram;
static uint64_t split_grants, split_calls, split_instructions;
typedef struct {
    uint64_t events[SR_GSU_WORK_KINDS], ops[SR_GSU_WORK_KINDS];
} SplitWork;
static SplitWork ordinary_work, sliced_work, current_work, phase_work[4];

static void split_phase(unsigned phase, unsigned issued) {
    uint64_t count = 0;
    for (unsigned i = 0; i < SR_GSU_WORK_KINDS; ++i) {
        phase_work[phase].events[i] += current_work.events[i];
        phase_work[phase].ops[i] += current_work.ops[i];
        count += current_work.ops[i];
    }
    if (count != issued) abort();
    memset(&current_work, 0, sizeof current_work);
}

static bool split_init(unsigned cap) {
    if (!cap) return true;
    if (gsu->region_context || !gsu->ram_size) return false;
    split_cap = cap;
    split_ram = malloc(gsu->ram_size);
    return split_ram != NULL;
}

static void split_begin(const SrGsu *g) {
    memcpy(&split_board, g, sizeof *g);
    memcpy(split_ram, g->ram, g->ram_size);
    split_board.ram = split_ram;
    split_board.irq = NULL;
}

static void split_check(const SrGsu *g, unsigned budget, unsigned retired_count) {
    unsigned total = 0;
    const uint32_t start = split_board.pc;
    while (total < budget) {
        unsigned want = budget-total;
        if (want > split_cap) want = split_cap;
        unsigned n = sf_board_step(&split_board, want);
        if (n > want) abort();
        ++split_calls;
        total += n;
        if (n != want || !(split_board.sfr & SR_GSU_GO)) break;
    }
    split_board.irq = g->irq;
    split_board.ram = g->ram;
    if (total != retired_count || memcmp(g, &split_board, sizeof *g) ||
        memcmp(split_ram, g->ram, g->ram_size)) {
        size_t byte = 0, addr = 0;
        while (byte < sizeof *g &&
               ((const unsigned char *)g)[byte] == ((const unsigned char *)&split_board)[byte]) ++byte;
        while (addr < g->ram_size && g->ram[addr] == split_ram[addr]) ++addr;
        fprintf(stderr, "GSU split mismatch tick %d PC %06x cap %u budget %u retired %u/%u "
                "next %06x/%06x device offset %zu/%zu RAM offset %zu/%u\n",
                (int)tick, start, split_cap, budget, retired_count, total, g->pc, split_board.pc,
                byte, sizeof *g, addr, g->ram_size);
        exit(10);
    }
    ++split_grants;
    split_instructions += total;
}

static bool split_save(const char *const *names) {
    if (!split_cap) return true;
    free(split_ram);
    const char *path = getenv("SF_SPLIT_CSV");
    if (!path || !split_grants) return false;
    FILE *out = fopen(path, "wx");
    if (!out) return false;
    fputs("kind,original_events,sliced_events,original_instructions,sliced_instructions\n", out);
    fprintf(out, "step,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
            split_grants, split_calls, split_instructions, split_instructions);
    uint64_t normal = 0, sliced = 0;
    for (unsigned i=0; i < SR_GSU_WORK_KINDS; ++i) {
        normal += ordinary_work.ops[i];
        sliced += sliced_work.ops[i];
        fprintf(out, "%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                names[i], ordinary_work.events[i], sliced_work.events[i],
                ordinary_work.ops[i], sliced_work.ops[i]);
    }
    int error = ferror(out);
    if (fclose(out) || error || normal != split_instructions || sliced != normal) return false;
    path = getenv("SF_PHASE_WORK_CSV");
    if (!path) return true;
    out = fopen(path, "wx");
    if (!out) return false;
    fputs("phase,kind,events,instructions\n", out);
    const char *phase_names[] = {"before_poll", "sync_poll", "deferred_poll", "after_poll"};
    for (unsigned p = 0; p < 4; ++p)
        for (unsigned i = 0; i < SR_GSU_WORK_KINDS; ++i)
            fprintf(out, "%s,%s,%" PRIu64 ",%" PRIu64 "\n",
                    phase_names[p], names[i], phase_work[p].events[i], phase_work[p].ops[i]);
    error = ferror(out);
    return fclose(out) == 0 && !error;
}
