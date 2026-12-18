/* Standalone display-capture probe. Only the supplied projected faces go to
 * the 3D engine. The reference is rebuilt independently from the GSU runs. */
#include <nds.h>
#include <string.h>

typedef struct { u8 x, y; } Point;
typedef struct { u8 count, ink; Point point[8]; } Face;
typedef struct { u8 x, y, n, ink; } Row;
typedef struct { u32 tick, face_start, face_count, row_start, row_count; } Packet;
#include "scene.h"

enum { width = 224, height = 192, margin = 16, passes = 10 };
enum {
    bad_tag = 1, stale = 2, bad_packet = 4, late = 8, incomplete = 16,
    gfx_faults = GL_COLOR_UNDERFLOW | GL_POLY_OVERFLOW
};

typedef struct {
    u32 tick, primitives, send, drain, vertices, polygons;
    u32 covered, drawn, missing, extra, wrong, flat_diff, dither_diff, collapsed;
    u32 marker, errors;
} Result;

/* Each method runs flat then checker. All fields are little-endian words.
 * send and drain are both elapsed timer ticks from the same starting point. */
volatile struct {
    u32 done, bus, pictures, passes_run, errors, completed;
    Result result[passes][frames];
} g_probe;
_Static_assert(sizeof(Result) == 64 && sizeof g_probe == 24 + passes * 64 * frames,
               "Unexpected probe report layout");

static u8 reference[height][width];
static unsigned triangles[frames];

static u32 clock_ticks(void) {
    u32 hi, lo;
    do {
        hi = TIMER1_DATA;
        lo = TIMER0_DATA;
    } while (hi != TIMER1_DATA);
    return hi * 65536u + lo;
}

/* Validate the complete fixture once, outside the replay. Reserve space for
 * a separate four-vertex capture marker, including for an empty picture. */
static bool valid_packet(const Packet *p, unsigned *count) {
    if (p->row_count > 1535u || p->face_start > faces || p->face_count > faces - p->face_start ||
        p->row_start > rows || p->row_count > rows - p->row_start)
        return false;
    unsigned n = 0;
    for (unsigned i = 0; i < p->face_count; ++i) {
        const Face *f = &scene[p->face_start + i];
        if (f->count < 3 || f->count > 8) return false;
        for (unsigned j = 0; j < f->count; ++j)
            if (f->point[j].x >= width || f->point[j].y >= height) return false;
        if (f->ink & 15u) n += f->count - 2u;
        if (n > (6144u - 4u) / 3u) return false;
    }
    for (unsigned i = 0; i < p->row_count; ++i) {
        Row s = spans[p->row_start + i];
        if (!s.n || s.x + s.n > width || s.y >= height) return false;
    }
    *count = n;
    return true;
}

/* Low nibble = checker reference, high nibble = low-color-only reference.
 * A transparent run leaves the earlier paint alone. An odd pixel whose
 * selected high color is zero still overwrites the earlier index. */
static void reconstruct(const Packet *p) {
    memset(reference, 0, sizeof reference);
    for (unsigned i = 0; i < p->row_count; ++i) {
        Row s = spans[p->row_start + i];
        unsigned lo = s.ink & 15u;
        if (!lo) continue;
        for (unsigned x = s.x, end = x + s.n; x < end; ++x) {
            unsigned c = ((x ^ s.y) & 1u) ? s.ink >> 4 : lo;
            reference[s.y][x] = (lo << 4) | c;
        }
    }
}

static inline u16 tag(unsigned c) {
    return RGB15(c, 31 - c, c);
}

static void textures(void) {
    vramSetBankB(VRAM_B_LCD);
    for (unsigned ink = 0; ink < 256; ++ink)
        for (unsigned p = 0; p < 64; ++p) {
            unsigned c = ((p ^ (p >> 3)) & 1u) ? ink >> 4 : ink & 15u;
            VRAM_B[ink * 64 + p] = 0x8000 | tag(c);
        }
    vramSetBankB(VRAM_B_TEXTURE_SLOT0);
}

/* The same row input can also come straight from a generic span writer.
 * Keep order, merge only consecutive rows, and charge all merging to ARM9.
 * With a one-pixel allowance both endpoints are compared to the anchor
 * rather than to the preceding row, so edge movement cannot accumulate. */
static inline int viewport_y(unsigned y) {
    return 4096 - (int)(43 * y - ((171 * y) >> 9));
}

static unsigned strips(const Packet *p, bool checker, bool relaxed) {
    if (checker) glColor(RGB15(31, 31, 31));
    glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(31));
    GFX_TEX_FORMAT = 0;
    glBegin(GL_QUADS);
    unsigned previous = 256, count = 0;
    const Row *s = spans + p->row_start, *end = s + p->row_count;
    while (s != end) {
        Row a = *s++;
        if (!(a.ink & 15u)) continue;
        unsigned right = a.x + a.n, bottom = a.y + 1;
        while (s != end && s->ink == a.ink && s->y == bottom) {
            if (s->x != a.x || s->n != a.n) {
                if (!relaxed || a.n < 5 || s->n < 5 ||
                    (unsigned)(s->x + 1 - a.x) > 2 ||
                    s->x + s->n + 1 - right > 2) break;
            }
            ++bottom;
            ++s;
        }
        if (previous != a.ink) {
            previous = a.ink;
            if (checker)
                GFX_TEX_FORMAT = ((unsigned)GL_RGBA << 26) | GL_TEXTURE_WRAP_S |
                                 GL_TEXTURE_WRAP_T | (a.ink * 16u);
            else glColor(tag(a.ink & 15u));
        }
        int l = -4096 + (margin + a.x) * 32, r = -4096 + (margin + right) * 32;
        int t = viewport_y(a.y), b = viewport_y(bottom);
        if (checker) glTexCoord2t16(a.x * 16 + 8, a.y * 16 + 8);
        glVertex3v16(l, t, 2048 - 2 * (int)count);
        if (checker) glTexCoord2t16(right * 16 + 8, a.y * 16 + 8);
        glVertex2v16(r, t);
        if (checker) glTexCoord2t16(right * 16 + 8, bottom * 16 + 8);
        glVertex2v16(r, b);
        if (checker) glTexCoord2t16(a.x * 16 + 8, bottom * 16 + 8);
        glVertex2v16(l, b);
        ++count;
    }
    glEnd();
    return count;
}

static inline void vertex(Point p, int z, bool checker) {
    if (checker) glTexCoord2t16(p.x * 16 + 8, p.y * 16 + 8);
    /* ceil(128*y/3) before viewport truncation, as in probe.c. */
    int y = 43 * p.y - ((171 * p.y) >> 9);
    glVertex3v16(-4096 + (margin + p.x) * 32, 4096 - y, z);
}

/* PLOT includes the right endpoint. The ascending chain in screen Y
 * (from bottom towards the top) runs along the right of these faces.
 * Compare keeping a shared apex fixed with including it in the extension.
 * Neither approximation has access to the original spans or their colors. */
static inline void expand_right(const Face *f, Point *out, bool tips) {
    unsigned prev = f->point[f->count - 1].y;
    for (unsigned j = 0; j < f->count; ++j) {
        Point v = f->point[j];
        unsigned next = f->point[j + 1 == f->count ? 0 : j + 1].y;
        bool rising = prev > v.y || v.y > next;
        if (rising && (tips || (prev >= v.y && v.y >= next))) ++v.x;
        out[j] = v;
        prev = v.y;
    }
}

static void submit(const Packet *p, bool checker, unsigned pass) {
    if (checker) glColor(RGB15(31, 31, 31));
    glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(31));
    GFX_TEX_FORMAT = 0;
    glBegin(GL_TRIANGLES);
    int z = 2048;
    for (unsigned i = 0; i < p->face_count; ++i) {
        const Face *f = &scene[p->face_start + i];
        if (!(f->ink & 15u)) continue;
        if (checker)
            GFX_TEX_FORMAT = ((unsigned)GL_RGBA << 26) | GL_TEXTURE_WRAP_S |
                             GL_TEXTURE_WRAP_T | (f->ink * 16u);
        else
            glColor(tag(f->ink & 15u));
        Point points[8];
        const Point *v = f->point;
        if (pass >= 6) {
            expand_right(f, points, pass >= 8);
            v = points;
        }
        for (unsigned j = 2; j < f->count; ++j) {
            vertex(v[0], z, checker);
            vertex(v[j-1], z, checker);
            vertex(v[j], z, checker);
        }
        z -= 2;  // Later faces win, including at the full vertex budget.
    }
    glEnd();
}

/* The left margin is outside the guest surface. Use geometry from this
 * exact list to detect a stale swap even when neighboring pictures match. */
static void stamp(u16 marker) {
    GFX_TEX_FORMAT = 0;
    glColor(marker);
    glBegin(GL_QUADS);
    glVertex3v16(-4096, 4096, 0);
    glVertex3v16(-3840, 4096, 0);
    glVertex3v16(-3840, 3840, 0);
    glVertex3v16(-4096, 3840, 0);
    glEnd();
}

static void compare(Result *r) {
    for (unsigned y = 0; y < height; ++y) {
        const volatile u16 *line = VRAM_A + y * 256 + margin;
        for (unsigned x = 0; x < width; ++x) {
            unsigned ref = reference[y][x];
            unsigned pixel = line[x] & 0x7fffu;
            if (!(ref | pixel)) continue;
            unsigned expected = ref & 15u, flat = ref >> 4, c = pixel & 31u;
            if (c > 15 || (pixel && pixel != tag(c))) r->errors |= bad_tag;
            r->covered += expected != 0;
            r->drawn += c != 0;
            r->missing += expected && !c;
            r->extra += !expected && c;
            r->wrong += expected && c && expected != c;
            r->flat_diff += flat != c;
            r->dither_diff += flat != expected;
            r->collapsed += flat == c && flat != expected;
        }
    }
}

static void measure(const Packet *p, unsigned pass, unsigned id, Result *r) {
    bool checker = pass & 1u;
    const u16 marker = RGB15(16 + (id >> 10), id & 31u, (id >> 5) & 31u);
    volatile u16 *stamp_pixel = VRAM_A + 3 * 256 + 4;
    *stamp_pixel = 0;
    GFX_CONTROL |= gfx_faults; // Clear sticky status before each sample.

    /* Always issue commands at the beginning of a fresh visible scan.
     * A slow comparison can only delay this rendezvous, never a swap. */
    swiWaitForVBlank();
    while (REG_VCOUNT >= height) {}
    u32 start = clock_ticks();
    if (pass < 2 || pass >= 6) submit(p, checker, pass);
    else r->primitives = strips(p, checker, pass >= 4);
    u32 sent = clock_ticks();
    while (GFX_BUSY) {}
    u32 end = clock_ticks();
    r->send = sent - start;
    r->drain = end - start;
    r->vertices = GFX_VERTEX_RAM_USAGE;
    r->polygons = GFX_POLYGON_RAM_USAGE;

    stamp(marker);
    while (GFX_BUSY) {}
    if (REG_VCOUNT >= height || clock_ticks() - start >= BUS_CLOCK / 60u)
        r->errors |= late;
    glFlush(0);
    swiWaitForVBlank(); // swap the completed list
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_SIZE(DCAP_SIZE_256x192) |
        DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_3DONLY) | DCAP_BANK(DCAP_BANK_VRAM_A);
    swiWaitForVBlank(); // capture the complete next scan before CPU readback
    r->errors |= GFX_CONTROL & gfx_faults;
    if (REG_DISPCAPCNT & DCAP_ENABLE) {
        REG_DISPCAPCNT = 0;
        r->errors |= incomplete;
        return;
    }
    r->marker = *stamp_pixel & 0x7fffu;
    if (r->marker != marker) {
        r->errors |= stale;
        return;
    }
    reconstruct(p);
    compare(r);
}

int main(void) {
    videoSetMode(MODE_0_3D);
    vramSetBankA(VRAM_A_LCD);
    if (!glInit()) return 1;
    glViewport(0, 0, 255, 191);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0, 0, 0, 0);
    glClearDepth(0x7fff);
    glDisable(GL_ANTIALIAS | GL_TEXTURE_2D | GL_BLEND);
    textures();
    TIMER0_DATA = TIMER1_DATA = 0;
    TIMER1_CR = TIMER_ENABLE | TIMER_CASCADE;
    TIMER0_CR = TIMER_ENABLE | TIMER_DIV_1;
    g_probe.bus = BUS_CLOCK;
    g_probe.pictures = frames;
    g_probe.passes_run = passes;
    for (unsigned i = 0; i < frames; ++i)
        if (!valid_packet(&packets[i], &triangles[i]))
            g_probe.result[0][i].errors = g_probe.errors = bad_packet;

    for (unsigned pass = 0; pass < passes && !(g_probe.errors & bad_packet); ++pass) {
        if (pass & 1u) glEnable(GL_TEXTURE_2D);
        else glDisable(GL_TEXTURE_2D);
        for (unsigned i = 0; i < frames; ++i) {
            Result r = {.tick = packets[i].tick, .primitives = triangles[i]};
            measure(&packets[i], pass, pass * frames + i + 1, &r);
            g_probe.result[pass][i] = r;
            g_probe.errors |= r.errors;
            ++g_probe.completed;
        }
    }
    DC_FlushAll();
    g_probe.done = 1;
    DC_FlushAll();
    while (1) swiWaitForVBlank();
}
