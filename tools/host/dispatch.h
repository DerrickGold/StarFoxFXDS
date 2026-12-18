/* Only called for the original board in a host work probe. Capture the
 * previous retired unit, not g->pc, which can lag a linked native region.
 * A PAGE is immediately followed by a DISPATCH. A local restart has only
 * the latter. Do not count a resumed grant as a cross-function jump. */
typedef struct {
    uint32_t entry, from, target;
    SrGsuWork previous, next;
    bool page;
    uint64_t visits, tail, instructions;
} DispatchRow;

static DispatchRow dispatch_rows[1u << 16];
static struct {
    uint32_t from, target;
    SrGsuWork previous;
    bool page, pending;
} edge;

static void dispatch_begin(void) {
    memset(&edge, 0, sizeof edge);
    edge.previous = SR_GSU_WORK_KINDS;
}

static void dispatch_end(SrGsuWork next, unsigned count) {
    if (edge.page && !edge.pending) abort();
    if (!edge.pending) return;
    const unsigned mask = sizeof dispatch_rows / sizeof *dispatch_rows - 1;
    unsigned i = (edge.from * 2654435761u + edge.target * 97u + launch * 23u + next) & mask;
    for (unsigned n = 0; n <= mask; n++, i = (i + 1) & mask) {
        DispatchRow *r = &dispatch_rows[i];
        if (!r->visits)
            *r = (DispatchRow){launch, edge.from, edge.target, edge.previous, next, edge.page};
        if (r->entry != launch || r->from != edge.from || r->target != edge.target ||
            r->previous != edge.previous || r->next != next || r->page != edge.page)
            continue;
        ++r->visits;
        r->tail += left <= 4;
        r->instructions += count;
        edge.page = edge.pending = false;
        return;
    }
    fprintf(stderr, "Too many dispatch edges in the host report\n");
    abort();
}

static void dispatch_event(uint32_t pc, SrGsuWork kind, unsigned count) {
    if (kind == SR_GSU_WORK_PAGE) {
        if (edge.page || edge.pending) abort();
        edge.page = true;
        edge.target = pc;
    } else if (kind == SR_GSU_WORK_DISPATCH) {
        if (edge.pending || (edge.page && edge.target != pc)) abort();
        edge.pending = true;
        edge.target = pc;
    } else if (count) {
        dispatch_end(kind, count);
        edge.from = pc;
        edge.previous = kind;
    }
}

static bool dispatch_save(const char *const *names) {
    const char *path = getenv("SF_EDGE_CSV");
    if (!path) return true;
    FILE *out = fopen(path, "w");
    if (!out) return false;
    fputs("launch,from,previous,target,next,route,visits,left_le_4,first_instructions\n", out);
    for (size_t i = 0; i < sizeof dispatch_rows / sizeof *dispatch_rows; i++) {
        const DispatchRow *r = &dispatch_rows[i];
        if (!r->visits) continue;
        bool first = r->previous == SR_GSU_WORK_KINDS;
        fprintf(out, "%06x,%06x,%s,%06x,%s,%s,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                r->entry, r->from, first ? "start" : names[r->previous], r->target,
                r->next == SR_GSU_WORK_KINDS ? "empty" : names[r->next],
                !r->page ? "restart" : first ? "grant" : "cross",
                r->visits, r->tail, r->instructions);
    }
    int error = ferror(out);
    return fclose(out) == 0 && !error;
}
