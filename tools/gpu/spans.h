/* Included in a private copy of the host runner through SF_SPAN_CHECK.
 * Capture one guest tick. Both offers decline, so reference coverage comes
 * from the original LOOP/PLOT, independently of how the GPU fills triangles. */
enum { width = 224, height = 192, max_faces = 256, max_points = 8 };
static struct {
    unsigned count, ink;
    uint8_t x[max_points], y[max_points];
} face[max_faces];
static uint8_t shade[height][width], flat[height][width];
static unsigned target_tick, faces, pixels, triangles, dithered, rows, rects, remaining;
enum { max_quads = 6144 / 4 };
typedef struct { unsigned left, right, y0, y1, ink; } Rect;
static Rect run[max_quads];

static unsigned coord(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static unsigned draw_span(void *ctx, SrGsu *g, unsigned budget) {
    (void)ctx;
    (void)budget;
    if (!target_tick) target_tick = (unsigned)atoi(getenv("SF_TICKS"));
    if ((unsigned)tick != target_tick) return 0;
    if (g->scmr != 0x39 || g->por != 2 || g->scbr != 11) {
        fprintf(stderr, "Unexpected screen or plot mode at tick %u\n", target_tick);
        exit(1);
    }
    if (g->pc == 0x01a681) {
        unsigned n = g->r[0] + 2u;
        if (n < 3 || n > max_points || faces == max_faces) abort();
        face[faces].count = n;
        face[faces].ink = g->colr;
        for (unsigned i = 0; i < n; ++i) {
            const uint8_t *v = g->ram + 0x982 + i * 4;
            unsigned x = coord(v), y = coord(v + 2);
            if (x >= width || y >= height) abort();
            face[faces].x[i] = x;
            face[faces].y[i] = y;
        }
        ++faces;
        if (g->colr & 15u) triangles += n - 2;
        dithered += (g->colr >> 4) != (g->colr & 15u);
    } else if (g->pc == 0x01a75c) {
        unsigned x = g->r[1], y = g->r[2];
        if (!faces || x >= width || y >= height || face[faces-1].ink != g->colr) abort();
        // Reconstruct runs only for a separate hardware raster control.
        // The reference below still observes each individual pixel.
        if (!remaining) {
            remaining = g->r[12];
            if (!remaining || remaining > width - x) abort();
            if (g->colr & 15u) {
                // Adjacent identical runs can occupy a single quad.
                Rect *prev = rects && rects <= max_quads ? &run[rects-1] : NULL;
                if (prev && prev->left == x && prev->right == x + remaining &&
                    prev->ink == g->colr && prev->y1 == y) {
                    ++prev->y1;
                } else {
                    if (rects < max_quads)
                        run[rects] = (Rect){x, x + remaining, y, y + 1, g->colr};
                    ++rects;
                }
                ++rows;
            }
        }
        if (remaining-- != g->r[12]) abort();
        ++pixels;
        if (g->colr & 15u) {
            flat[y][x] = g->colr & 15u;
            shade[y][x] = ((x ^ y) & 1) ? g->colr >> 4 : g->colr & 15u;
        }
    }
    return 0;
}

static void span_report(void) {
    if (!faces || !pixels || remaining || !triangles || triangles > 2048) {
        fprintf(stderr, "Tick %u has no usable polygons or exceeds GPU capacity\n", target_tick);
        exit(1);
    }
    FILE *f = fopen("build/gpu/scene.h", "w");
    if (!f) exit(1);
    fprintf(f, "enum { tick=%u, faces=%u, plotted=%u, triangles=%u, dithered=%u };\n",
            target_tick, faces, pixels, triangles, dithered);
    fprintf(f, "static const Face scene[faces] = {\n");
    for (unsigned i = 0; i < faces; i++) {
        fprintf(f, "{%u,%u,{", face[i].count, face[i].ink);
        for (unsigned j = 0; j < face[i].count; j++)
            fprintf(f, "{%u,%u},", face[i].x[j], face[i].y[j]);
        fprintf(f, "}},\n");
    }
    fprintf(f, "};\nenum { rows = %u, rects = %u };\n", rows, rects <= max_quads ? rects : 0);
    fprintf(f, "static const Row spans[rects ? rects : 1] = {\n");
    if (rects <= max_quads) {
        for (unsigned i = 0; i < rects; ++i)
            fprintf(f, "{%u,%u,%u,%u,%u},\n", run[i].left, run[i].right, run[i].y0,
                    run[i].y1, run[i].ink);
    } else fprintf(f, "{0},\n");
    fprintf(f, "};\nstatic const unsigned char reference[192][224] = {\n");
    for (unsigned y = 0; y < height; ++y) {
        fputc('{', f);
        for (unsigned x = 0; x < width; ++x)
            fprintf(f, "%u,", shade[y][x] | (flat[y][x] << 4));
        fprintf(f, "},\n");
    }
    fprintf(f, "};\n");
    if (ferror(f) || fclose(f)) exit(1);
}
