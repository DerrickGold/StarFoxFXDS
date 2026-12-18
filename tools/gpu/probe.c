/* Host-generated vertices only. No game, cartridge or software PPU here. */
#include <nds.h>

typedef struct { u8 x, y; } Point;
typedef struct { u8 count, ink; Point point[8]; } Face;
typedef struct { u8 left, right, y0, y1, ink; } Row;
#include "scene.h"

enum { samples = 12 };
typedef struct {
    u32 send, drain, vertices, polygons;
    u32 covered, drawn, missing, extra, wrong, flat_diff, dither_diff;
} Result;
volatile struct {
    u32 done, bus, rounds, guest_tick, commands, writes, checker, submitted, rows;
    u32 errors;
    Result results[4];
} g_probe;
_Static_assert(sizeof g_probe == 216, "Report byte size must match run.sh");

static u32 clock_ticks(void) {
    u32 hi, lo;
    do {
        hi = TIMER1_DATA;
        lo = TIMER0_DATA;
    } while (hi != TIMER1_DATA);
    return hi * 65536u + lo;
}

// Preserve palette indices even where actual CGRAM colors coincide. An
// opaque zero tag overwrites previous indices (not SNES transparency).
static inline u16 tag(unsigned c) {
    return RGB15(c, 31 - c, c);
}

// Probe-only. The game uses bank B for 2D tiles. Preload one 8x8 RGBA
// checker for each two-nibble color. Even X xor Y selects the low nibble.
static void textures(void) {
    vramSetBankB(VRAM_B_LCD);
    for (unsigned ink = 0; ink < 256; ++ink)
        for (unsigned p = 0; p < 64; ++p) {
            unsigned c = ((p ^ (p >> 3)) & 1u) ? ink >> 4 : ink & 15;
            VRAM_B[ink * 64 + p] = 0x8000 | tag(c);
        }
    vramSetBankB(VRAM_B_TEXTURE_SLOT0);
}

static inline void color(unsigned ink, bool checker) {
    if (checker) {
        // Texture offsets count 8-byte units. Each 8x8 texture takes 128.
        GFX_TEX_FORMAT = ((unsigned)GL_RGBA << 26) | GL_TEXTURE_WRAP_S |
                         GL_TEXTURE_WRAP_T | (ink * 16);
    } else glColor(tag(ink & 15));
}

static inline void vertex(Point p, int z, bool checker) {
    if (checker) glTexCoord2t16(p.x * 16 + 8, p.y * 16 + 8);
    /* Round up before the viewport truncates to a pixel. For y in 0..192,
     * ceil(128*y/3) = 43*y - floor(y/3). Multiplying by 171/512 adds
     * <= 1/8 to y/3, so its floor is exact, with no Thumb divide helper. */
    int y = 43 * p.y - ((171 * p.y) >> 9);
    glVertex3v16(-4096 + (16 + p.x) * 32, 4096 - y, z);
}

static void submit(bool quads, bool checker) {
    if (checker) glColor(RGB15(31, 31, 31));
    glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(31));
    GFX_TEX_FORMAT = 0;
    if (quads) {
        glBegin(GL_QUADS);
        for (unsigned i = 0; i != rects; ++i) {
            Row s = spans[i];
            int z = 2048 - 2 * (int)i;
            color(s.ink, checker);
            vertex((Point){s.left, s.y0}, z, checker);
            vertex((Point){s.right, s.y0}, z, checker);
            vertex((Point){s.right, s.y1}, z, checker);
            vertex((Point){s.left, s.y1}, z, checker);
        }
        glEnd();
        return;
    }
    glBegin(GL_TRIANGLES);
    for (unsigned i = 0; i < faces; ++i) {
        const Face *f = &scene[i];
        if (!(f->ink & 15u)) continue;
        color(f->ink, checker);
        int z = 2048 - 8 * (int)i;
        for (unsigned j = 2; j < f->count; ++j) {
            vertex(f->point[0], z, checker);
            vertex(f->point[j-1], z, checker);
            vertex(f->point[j], z, checker);
        }
    }
    glEnd();
}

/* Read the hardware's actual 3D output, outside both timed intervals.
 * Ignore other GSU drawing, the SNES map, crop, color math and sprites.
 * Use the same zero point for both local 224 x 192 drawing surfaces. */
static void compare(volatile Result *r) {
    unsigned ref = 0, drawn = 0, miss = 0, extra = 0, wrong = 0, flat_diff = 0, dith = 0;
    for (unsigned y = 0; y < 192; ++y)
        for (unsigned x = 0; x < 256; ++x) {
            unsigned expected = (x >= 16 && x < 240) ? reference[y][x-16] : 0;
            unsigned flat = expected >> 4;
            expected &= 15;
            u16 pixel = VRAM_A[y*256 + x];
            unsigned c = pixel & 31;
            if (c && (pixel & 0x7fff) != tag(c)) g_probe.errors |= 1;
            ref += expected != 0;
            drawn += c != 0;
            miss += expected && !c;
            extra += !expected && c;
            wrong += expected && c && expected != c;
            flat_diff += flat != c;
            dith += flat != expected;
        }
    r->covered = ref;
    r->drawn = drawn;
    r->missing = miss;
    r->extra = extra;
    r->wrong = wrong;
    r->flat_diff = flat_diff;
    r->dither_diff = dith;
    if (!ref || !drawn) g_probe.errors |= 2;
}

static void measure(volatile Result *r, bool quads, bool checker) {
    if (checker) glEnable(GL_TEXTURE_2D);
    else glDisable(GL_TEXTURE_2D);
    for (unsigned i = 0; i <= samples; ++i) {
        swiWaitForVBlank();
        while (REG_VCOUNT >= 192) {}
        u32 start = clock_ticks();
        submit(quads, checker);
        u32 sent = clock_ticks();
        while (GFX_BUSY) {}
        u32 end = clock_ticks();
        if (i) { // first pass warms code, vertex data and the 3D pipeline
            r->send += sent - start;
            r->drain += end - start;
            g_probe.errors |= GFX_CONTROL & (GL_COLOR_UNDERFLOW | GL_POLY_OVERFLOW);
            if (REG_VCOUNT >= 192) g_probe.errors |= 4;
        }
        r->vertices = GFX_VERTEX_RAM_USAGE;
        r->polygons = GFX_POLYGON_RAM_USAGE;
        glFlush(0);
    }
    swiWaitForVBlank(); // swap final polygon list
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_SIZE(DCAP_SIZE_256x192) |
        DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_3DONLY) | DCAP_BANK(DCAP_BANK_VRAM_A);
    swiWaitForVBlank(); // display capture took a complete scanout
    if (REG_DISPCAPCNT & DCAP_ENABLE) g_probe.errors |= 8;
    compare(r);
    if (!r->polygons || !r->vertices) g_probe.errors |= 16;
    if (quads && (checker ? r->missing + r->extra + r->wrong : r->flat_diff))
        g_probe.errors |= 32;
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
    g_probe.rounds = samples;
    g_probe.guest_tick = tick;
    g_probe.commands = faces;
    g_probe.writes = plotted;
    g_probe.checker = dithered;
    g_probe.submitted = triangles;
    g_probe.rows = rows;
    // Submit a separate control only when every row fits one geometry bank.
    if (rects) measure(&g_probe.results[1], true, false);
    measure(&g_probe.results[0], false, false);
    if (rects) measure(&g_probe.results[3], true, true);
    measure(&g_probe.results[2], false, true);
    g_probe.done = 1;
    DC_FlushAll();
    while (1) swiWaitForVBlank();
}
