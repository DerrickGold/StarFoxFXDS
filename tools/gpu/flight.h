/* Host-only census of the real write stream, including generated PLOT and
 * the polygon replacement. Forward every call to the selected runtime.
 * This measures command demand, never assumes a GPU can own these pixels. */
void census_plot(SrGsu *);
void census_plot_span(SrGsu *, unsigned);
void census_plot_rows(SrGsu *, unsigned, const uint8_t *, const uint8_t *, unsigned);
uint8_t census_rpix(SrGsu *);

typedef struct {
    unsigned x, end, y, ink;
    bool valid;
} CensusRow;

static struct {
    CensusRow current, previous;
    unsigned rows, quads, pixels, other, reads, touched;
    uint8_t written[192][224];
} picture;
static unsigned watch_first, watch_last;
static FILE *census_output;

static bool census_active(void) {
    return (unsigned)tick > watch_first && (unsigned)tick <= watch_last;
}

static void census_finish_row(void) {
    CensusRow row = picture.current, prev = picture.previous;
    if (!row.valid) return;
    ++picture.rows;
    if (!prev.valid || prev.end != row.end || prev.x != row.x ||
        prev.ink != row.ink || prev.y + 1 != row.y)
        ++picture.quads;
    picture.previous = row;
    picture.current.valid = false;
}

static void census_writes(const SrGsu *g, uint8_t x, uint8_t y, unsigned count) {
    if (!census_active() || !count) return;
    if (g->scmr != 0x39 || g->scbr != 11 || g->por != 2 ||
        x >= 224 || count > 224 - x || y >= 192) {
        picture.other += count;
        census_finish_row();
        picture.previous.valid = false;
        return;
    }
    if (!(g->colr & 15u)) return;
    picture.pixels += count;
    memset(&picture.written[y][x], 1, count);
    CensusRow *row = &picture.current;
    if (row->valid && row->y == y && row->end == x && row->ink == g->colr) {
        row->end += count;
        return;
    }
    census_finish_row();
    *row = (CensusRow){x, x+count, y, g->colr, true};
}

void sr_gsu_plot(SrGsu *g) {
    census_writes(g, g->r[1], g->r[2], 1);
    census_plot(g);
}
void sr_gsu_plot_span(SrGsu *g, unsigned count) {
    census_writes(g, g->r[1], g->r[2], count);
    census_plot_span(g, count);
}
void sr_gsu_plot_rows(SrGsu *g, unsigned first_y, const uint8_t *x,
                      const uint8_t *length, unsigned rows) {
    // Observe immutable inputs. Only the runtime advances the registers and
    // pixel queue, including empty rows and any internal span fallbacks.
    if (census_active())
        for (unsigned i = 0; i < rows; ++i)
            census_writes(g, x[i], first_y + i, length[i]);
    census_plot_rows(g, first_y, x, length, rows);
}
uint8_t sr_gsu_rpix(SrGsu *g) {
    if (census_active()) {
        unsigned x = (uint8_t)g->r[1], y = (uint8_t)g->r[2];
        ++picture.reads;
        if (g->scmr == 0x39 && g->scbr == 11 && x < 224 && y < 192)
            picture.touched += picture.written[y][x];
        census_finish_row();
        picture.previous.valid = false;
    }
    return census_rpix(g);
}

static void census_boundary(void) {
    if (!census_active() || g_ram[0] != 6) return;
    census_finish_row();
    fprintf(census_output, "%d,%u,%u,%u,%u,%u,%u\n", (int)tick,
        picture.pixels, picture.rows, picture.quads, picture.other,
        picture.reads, picture.touched);
    memset(&picture, 0, sizeof picture);
}
