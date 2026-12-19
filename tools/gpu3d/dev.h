/* Host-only development probe for the GPU3D prototype. Included by
 * tools/host/main.c under SF_GPU3D_DEV. The board's step is renamed
 * sf_board_step at compile time, so this wrapper sees every grant.
 *
 * - Every launch of the renderer ($01:AC1D) appends one line to
 *   SF_GPU3D_PACE: ordinal, launch tick, stop tick, retired instructions.
 *   That is the oracle pace table (a measurement aid, never shipped).
 * - For launches whose ordinal is listed in SF_GPU3D_DUMP (comma list),
 *   the board RAM at launch, the board RAM at STOP, CGRAM and VRAM are
 *   written to SF_GPU3D_DIR as launch-N.{in,out,cgram,vram}.
 * - With SF_GPU3D_NATIVE, the native renderer (port/gpu3d.h) runs on
 *   every launch snapshot. SF_GPU3D_SCENE gets one line per launch: the
 *   scene size, the fallback reason, the share of picture pixels the
 *   reference rasterizer matches and the number of guest visible bytes
 *   (outside the picture and the renderer's scratch) that gpu3d_commit
 *   gets wrong. Dumped launches also get launch-N.native.
 * - SF_GPU3D_TEXLOG: one line per textured face or billboard the native
 *   renderer meets (drawn, behind the eye or fallback) with its texture.
 * - SF_GPU3D_DUMP_TEX=K also dumps every K-th launch whose native scene
 *   draws a billboard or a textured face.
 * - SF_GPU3D_RECORD=file (with SF_GPU3D_NATIVE) appends every
 *   SF_GPU3D_EVERY-th launch for tools/gpu3d/bench.c: ordinal, tick, retired
 *   instructions and 0 (32-bit little endian), the board RAM at launch and
 *   the Super FX picture, 224x192 colour indices, two per byte. Player ROM
 *   data: never commit a record.
 * All guest work runs unchanged, so the host log must match the control. */
#include <stdlib.h>
#include <string.h>
#include "snes/snes.h"
#include "snes/ppu.h"

extern Snes *g_snes;
unsigned sf_board_step(SrGsu *, unsigned);

static uint8_t dev_in[32768];
static bool dev_active;
static unsigned dev_calls, dev_short, dev_shortfall;
static unsigned dev_ordinal, dev_tick0;
static uint64_t dev_ins0;
static FILE *dev_pace;
static const char *dev_dir;
static char dev_list[4096];

#if defined(SF_GPU3D_NATIVE)
static FILE *dev_tex;
static void dev_tex_note(const char *what, const void *col, int a, int b);
#define G3_TEX_NOTE(c, what, col, a, b) dev_tex_note(what, col, a, b)
#include "gpu3d.h"
#include "../tools/gpu3d/raster.h"

static void dev_tex_note(const char *what, const void *colour, int a, int b) {
    const G3Colour *col = colour;
    if (dev_tex)
        fprintf(dev_tex, "%u,%s,%04x,%u,%u,%u,%u,%u,%u,%u,%d,%d\n", dev_ordinal, what, col->word, col->word & 0x7fu,
                (col->word >> 8) & 0x3fu, col->sheet, col->s0, col->t0, col->mu, col->mv, a, b);
}
static G3Scene dev_scene;
static bool dev_ok;
static FILE *dev_scene_csv;
static uint8_t dev_commit[32768];

/* Picture pixel (x, y) of board RAM at SCBR 11: column-major 4bpp tiles. */
static unsigned dev_pixel(const uint8_t *ram, unsigned x, unsigned y) {
    const uint8_t *t = ram + 0x2c00 + ((x >> 3) * 24 + (y >> 3)) * 32 + 2 * (y & 7);
    const unsigned b = 7 - (x & 7);
    return (t[0] >> b & 1) | (t[1] >> b & 1) << 1 | (t[16] >> b & 1) << 2 | (t[17] >> b & 1) << 3;
}

/* Renderer scratch: bytes the GSU program uses for itself. */
static bool dev_scratch(unsigned a) {
    if (a >= 0x2c00) return true;
    if (a >= 0x16 && a < 0x100) return !(a == 0x2c || a == 0x2d || a == 0x2e || a == 0x2f || a == 0x62 || a == 0x63);
    if (a >= 0x104 && a < 0x13a) return true;
    if (a >= 0x0400 && a < 0x0f80) return true;
    return false;
}

static SrGsu dev_launch_state;

static void dev_native_launch(const SrGsu *g) {
    if (!g3_textures) {
        if (!g3r_load(g)) abort();
        g3_textures = true;
    }
    dev_launch_state = *g;
    dev_ok = gpu3d_render(g, dev_in, &dev_scene);
}

/* SF_GPU3D_BISECT=N: rerun launch N on RAM copies with one input changed
 * each time and print the picture pixels that differ from the real run.
 * A development aid to find which routine draws what. */
static void dev_bisect(SrGsu *g) {
    static const struct { const char *what; unsigned at, size; uint16_t value; } v[] = {
        {"none", 0, 0, 0}, {"no particles $1A28", 0x1a28, 2, 0}, {"no dots $019E", 0x019e, 2, 0},
        {"no objects $021E", 0x021e, 2, 0}, {"no hud $021C", 0x021c, 1, 0}, {"no shadows $01A0", 0x01a0, 2, 0},
    };
    static uint8_t ram[32768];
    for (unsigned k = 0; k < sizeof v / sizeof *v; ++k) {
        memcpy(ram, dev_in, sizeof ram);
        if (v[k].size) {
            ram[v[k].at] = (uint8_t)v[k].value;
            if (v[k].size == 2) ram[v[k].at + 1] = (uint8_t)(v[k].value >> 8);
        }
        SrGsu h = dev_launch_state;
        h.ram = ram;
        h.irq = NULL;
        unsigned guard = 0;
        while ((h.sfr & SR_GSU_GO) && ++guard < 100000) sf_board_step(&h, 4096);
        unsigned diff = 0, left = 0;
        for (unsigned y = 0; y < 192; ++y)
            for (unsigned x = 0; x < 224; ++x)
                if (dev_pixel(ram, x, y) != dev_pixel(g->ram, x, y)) {
                    ++diff;
                    left += x < 112;
                }
        fprintf(stderr, "bisect %u %-22s differs in %u pixels (%u left)\n", dev_ordinal, v[k].what, diff, left);
    }
    /* Each object unlinked in turn. */
    unsigned prev = 0x021e;
    for (unsigned node = dev_in[0x021e] | dev_in[0x021f] << 8, n = 0; node && n < 64; ++n) {
        memcpy(ram, dev_in, sizeof ram);
        ram[prev] = ram[node];
        ram[prev + 1] = ram[node + 1];
        SrGsu h = dev_launch_state;
        h.ram = ram;
        h.irq = NULL;
        unsigned guard = 0;
        while ((h.sfr & SR_GSU_GO) && ++guard < 100000) sf_board_step(&h, 4096);
        unsigned diff = 0, spark = 0;
        for (unsigned y = 0; y < 192; ++y)
            for (unsigned x = 0; x < 224; ++x)
                if (dev_pixel(ram, x, y) != dev_pixel(g->ram, x, y)) {
                    ++diff;
                    spark += x >= 40 && x < 100 && y >= 95 && y < 130;
                }
        fprintf(stderr, "bisect %u node %04x flags %02x hdr %04x differs in %u pixels (%u in the spark box)\n",
                dev_ordinal, node, dev_in[node + 7], dev_in[node + 8] | dev_in[node + 9] << 8, diff, spark);
        prev = node;
        node = dev_in[node] | dev_in[node + 1] << 8;
    }
}

static void dev_native_stop(SrGsu *g, uint64_t instructions, uint8_t *picture) {
    const G3Scene *s = &dev_scene;
    unsigned same = 0, sidefx = 0, first = 0;
    g3r_draw(s, picture);
    for (unsigned y = 0; y < 192; ++y)
        for (unsigned x = 0; x < 224; ++x) same += picture[y * 224 + x] == dev_pixel(g->ram, x, y);
    memcpy(dev_commit, dev_in, sizeof dev_commit);
    SrGsu copy = *g;
    copy.ram = dev_commit;
    gpu3d_commit(&copy, s);
    for (unsigned a = 0; a < 32768; ++a)
        if (!dev_scratch(a) && dev_commit[a] != g->ram[a] && !sidefx++) first = a;
    if (dev_scene_csv)
        fprintf(dev_scene_csv, "%u,%u,%d,%#x,%u,%u,%u,%u,%u,%#x,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu,%.4f,%u,%#x,%u,%u\n", dev_ordinal,
                dev_tick0, dev_ok, s->fail, s->objects, s->shapes, s->culled, s->billboards, s->textured, s->texture, s->vertices, s->faces, s->hidden,
                s->lines, s->dots, s->rects, s->prims, s->words, s->area, s->rows, (unsigned long long)instructions,
                same / (224.0 * 192.0), sidefx, first, s->sprites, s->texfaces);
}

static void dev_record(const SrGsu *g, uint32_t instructions) {
    static FILE *file;
    static unsigned every, count;
    if (!every) {
        const char *p = getenv("SF_GPU3D_RECORD"), *e = getenv("SF_GPU3D_EVERY");
        every = e && atoi(e) > 0 ? (unsigned)atoi(e) : 1u;
        if (p && *p && !(file = fopen(p, "wb"))) abort();
    }
    if (!file || count++ % every) return;
    static uint8_t picture[G3R_W * G3R_H / 2];
    for (unsigned i = 0; i < sizeof picture; ++i) {
        const unsigned x = 2 * i % G3R_W, y = 2 * i / G3R_W;
        picture[i] = (uint8_t)(dev_pixel(g->ram, x, y) | dev_pixel(g->ram, x + 1, y) << 4);
    }
    const uint32_t head[4] = {dev_ordinal, dev_tick0, instructions, 0};
    if (fwrite(head, sizeof head, 1, file) != 1 || fwrite(dev_in, sizeof dev_in, 1, file) != 1 ||
        fwrite(picture, sizeof picture, 1, file) != 1 || fflush(file)) abort();
}
#endif

/* SF_GPU3D_CONTEXT: one line per renderer launch with the screen and
 * picture setup at launch, and the other launch PCs that ran since the
 * previous renderer launch (overlays such as $01:D15B). */
static FILE *dev_context;
static uint32_t dev_others[8];
static unsigned dev_other_count;

static void dev_note_launch(const SrGsu *g) {
    const uint32_t pc = g->pc;
    if (pc == 0x01ac1d) return;
    for (unsigned i = 0; i < dev_other_count; ++i)
        if (dev_others[i] == pc) return;
    if (dev_other_count < 8) dev_others[dev_other_count++] = pc;
}

static void dev_context_line(const SrGsu *g) {
    if (!dev_context) return;
    const Ppu *p = g_snes->ppu;
    const uint8_t *r = g->ram;
#define DEV_W(a) (unsigned)(r[(a)] | r[(a) + 1] << 8)
    fprintf(dev_context, "%u,%u,%02x,%u,%02x,%02x,%02x,%02x,%02x,%04x,%u,%u,%02x,%02x,%02x,%04x,%04x,%04x,%04x,%04x,%04x,%02x,%02x,%04x,%04x,", dev_ordinal,
            dev_tick0, g_ram[0], PPU_mode(p), p->bgmode, p->inidisp, g->scmr, g->scbr, p->bgXsc[0], p->bgTileAdr,
            p->hScroll[0] & 0x3ff, p->vScroll[0] & 0x3ff, p->screenEnabled[0], p->screenEnabled[1], p->cgadsub,
            DEV_W(0x34), DEV_W(0x36), DEV_W(0x3a), DEV_W(0x3e), DEV_W(0x019e), DEV_W(0x01a0), r[0x021c], r[0x01b2],
            DEV_W(0x2b22), DEV_W(0x1a28));
#undef DEV_W
    for (unsigned i = 0; i < dev_other_count; ++i) fprintf(dev_context, "%s%06x", i ? " " : "", dev_others[i]);
    fputc('\n', dev_context);
    dev_other_count = 0;
}

static bool dev_wanted(unsigned n) {
    if (!dev_list[0]) return false;
    char key[16];
    snprintf(key, sizeof key, "%u", n);
    size_t k = strlen(key);
    for (const char *p = dev_list; *p;) {
        if (!strncmp(p, key, k) && (p[k] == ',' || !p[k])) return true;
        p = strchr(p, ',');
        if (!p) break;
        ++p;
    }
    return false;
}

static void dev_write(const char *suffix, const void *data, size_t size) {
    char path[512];
    snprintf(path, sizeof path, "%s/launch-%u.%s", dev_dir, dev_ordinal, suffix);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size || fclose(f)) abort();
}

static void dev_init(void) {
    const char *p = getenv("SF_GPU3D_PACE");
    if (p && !(dev_pace = fopen(p, "w"))) abort();
    if (dev_pace) fputs("launch,tick,stop_tick,instructions,calls,short,shortfall\n", dev_pace);
    dev_dir = getenv("SF_GPU3D_DIR");
    p = getenv("SF_GPU3D_DUMP");
    if (p) snprintf(dev_list, sizeof dev_list, "%s", p);
    if (dev_list[0] && !dev_dir) abort();
    p = getenv("SF_GPU3D_CONTEXT");
    if (p && *p && !(dev_context = fopen(p, "w"))) abort();
    if (dev_context)
        fputs("launch,tick,phase,mode,bgmode,inidisp,scmr,scbr,bg1sc,bgnba,hofs1,vofs1,tm,ts,cgadsub,cx,cy,lx,ly,"
              "w019e,w01a0,b021c,b01b2,w2b22,w1a28,others\n", dev_context);
#if defined(SF_GPU3D_NATIVE)
    p = getenv("SF_GPU3D_SCENE");
    if (p && !(dev_scene_csv = fopen(p, "w"))) abort();
    if (dev_scene_csv)
        fputs("launch,tick,ok,fail,objects,shapes,culled,billboards,textured,texture,vertices,faces,hidden,lines,dots,rects,prims,words,area,rows,"
              "instructions,match,sidefx,first,sprites,texfaces\n", dev_scene_csv);
    p = getenv("SF_GPU3D_TEXLOG");
    if (p && *p && !(dev_tex = fopen(p, "w"))) abort();
    if (dev_tex) fputs("launch,what,word,texture,set,sheet,s0,t0,mu,mv,a,b\n", dev_tex);
#endif
}

unsigned sr_gsu_step(SrGsu *g, unsigned budget) {
    if (g->starting && (g->sfr & SR_GSU_GO)) dev_note_launch(g);
    if (g->starting && g->pc == 0x01ac1d && (g->sfr & SR_GSU_GO)) {
        if (dev_active) abort();
        dev_active = true;
        ++dev_ordinal;
        dev_tick0 = (unsigned)tick;
        dev_ins0 = g->instructions;
        dev_context_line(g);
#if defined(SF_GPU3D_NATIVE)
        memcpy(dev_in, g->ram, sizeof dev_in);
        dev_native_launch(g);
#else
        if (dev_wanted(dev_ordinal)) memcpy(dev_in, g->ram, sizeof dev_in);
#endif
    }
    unsigned n = sf_board_step(g, budget);
    if (dev_active) {
        ++dev_calls;
        if (n < budget && (g->sfr & SR_GSU_GO)) {
            ++dev_short;
            dev_shortfall += budget - n;
        }
    }
    if (dev_active && !(g->sfr & SR_GSU_GO)) {
        dev_active = false;
        if (dev_pace)
            fprintf(dev_pace, "%u,%u,%u,%llu,%u,%u,%u\n", dev_ordinal, dev_tick0, (unsigned)tick,
                    (unsigned long long)(g->instructions - dev_ins0), dev_calls, dev_short, dev_shortfall);
        dev_calls = dev_short = dev_shortfall = 0;
#if defined(SF_GPU3D_NATIVE)
        static uint8_t picture[224 * 192];
        dev_native_stop(g, g->instructions - dev_ins0, picture);
        dev_record(g, (uint32_t)(g->instructions - dev_ins0));
        const char *b = getenv("SF_GPU3D_BISECT");
        if (b && (unsigned)atoi(b) == dev_ordinal) dev_bisect(g);
#endif
        bool dump = dev_wanted(dev_ordinal);
#if defined(SF_GPU3D_NATIVE)
        static unsigned every = ~0u, seen;
        if (every == ~0u) every = getenv("SF_GPU3D_DUMP_TEX") ? (unsigned)atoi(getenv("SF_GPU3D_DUMP_TEX")) : 0;
        if (every && dev_dir && (dev_scene.sprites || dev_scene.texfaces) && ++seen % every == 0) dump = true;
#endif
        if (dump) {
            dev_write("in", dev_in, sizeof dev_in);
            dev_write("out", g->ram, 32768);
            dev_write("cgram", g_snes->ppu->cgram, sizeof g_snes->ppu->cgram);
            dev_write("vram", g_snes->ppu->vram, sizeof g_snes->ppu->vram);
#if defined(SF_GPU3D_NATIVE)
            dev_write("native", picture, sizeof picture);
#endif
        }
    }
    return n;
}

static void dev_finish(void) {
    if (dev_pace && fclose(dev_pace)) abort();
    if (dev_context && fclose(dev_context)) abort();
#if defined(SF_GPU3D_NATIVE)
    if (dev_scene_csv && fclose(dev_scene_csv)) abort();
    if (dev_tex && fclose(dev_tex)) abort();
#endif
}
