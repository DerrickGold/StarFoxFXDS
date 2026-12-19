/* US rev. 2: a native replacement for the Super FX shape renderer at
 * $01:AC1D, for the GPU3D prototype. It reads the same inputs as the GSU
 * program (board RAM and ROM), walks the object list, finds the visible
 * faces and their colours, then records the primitives in painter's order
 * instead of plotting pixels. Nothing here is generic.
 *
 * The points stay in the model's own coordinates. The scene holds one
 * matrix per shape, and the DS engine turns, moves, projects and clips the
 * points. The CPU works out a depth only where the guest sorts by it, and
 * tests faces against the eye in model space.
 *
 * gpu3d_render() never writes guest memory. It returns false on any path
 * the prototype does not translate; the caller then runs the original
 * program for that launch. gpu3d_commit() applies the renderer's guest
 * visible side effects (particle ageing, HUD counters, ground dot state)
 * once the caller has accepted the scene. The caller clears the right half
 * of the picture when clear_right is set.
 *
 * Mirrored routines (all bank $01):
 *   AC1D  entry       B0BB right-half clear   A789 ground dots
 *   AC97  object walk (shadow pass, then main pass)
 *   8456  shape setup: depth cue, matrix ($829F, $94FE, $952E), light
 *   86E4  command dispatch through $01:0000; commands $00..$54
 *   8938/89AF/8709/8790/881F/88AF  vertex lists (transformed on the GPU)
 *   8A4B  object cull, by the shape's radius instead of its vertices
 *   919A  face visibility (sign of the camera space determinant)
 *   8D14/904F  faces, lines and their colours
 *   8B81..8C30, 8BA4, 8C31  group lists, BSP nodes, depth sort
 *   AF81/AFB8/AFED  HUD boxes and bars       D624  particle ageing
 *   A8A6  starfield (negative $019E): 120 stars, respawn generator
 *   8D14/904F  textured faces: texture $03:8918, (u, v) sets $03:8A3E
 *   CCA8  billboards: a square of texture scaled to its projected size
 *   8ECE/8F3A/8FBD  burst shapes: faces flying off along their normals
 *   CEF0  scaled text       D198/D471  particles      D76B  marker lines
 * This is the only renderer: the cartridge does not hold the GSU program.
 * An object that cannot be drawn is left out (G3Scene.fail). That takes a
 * shaded face ($42 = $FFFE), a texture outside the four sheets or a scene
 * past the limits below. tools/gpu3d/models.sh draws every model of the
 * ROM in many states and finds none. */
#ifndef STARFOXDS_GPU3D_H
#define STARFOXDS_GPU3D_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "snesrecomp/gsu.h"

/* One scene must fit the ARM9 heap budget. Objects past it are left out
 * (tools/gpu3d/README.md has the peaks of the recorded scenes). */
enum {
    G3_MAX_WORDS = 2048,
    G3_MAX_PRIMS = 448,
    G3_MAX_OBJECTS = 64,
    G3_SHAPE_VERTS = 128,
    G3_NO_OBJECT = 255,
};

/* Primitive kinds and their words.
 *   G3_POLY    count corners of `object`, a convex face.
 *   G3_LINE    two corners of `object`.
 *   G3_POINTS  count pixels: x | y << 16, then z | height << 16 |
 *              color << 24. `object` is wide. Height is 1 or 2 pixels.
 *   G3_TEXPOLY count corners, then s | t << 16 for each: a textured face.
 *   G3_RECT    picture pixels: left | top << 16, right | bottom << 16.
 *   G3_SPRITE  left | top << 16, size, s | t << 16, width: a square of
 *              texels scaled over a square of the picture. With GLIDE=1 the
 *              record in G3Scene.object that holds its place follows.
 *   G3_TEXT    left | top << 16, pitch, then count characters, four per
 *              word. Each is a square glyph, pitch / 256 pixels wide. With
 *              GLIDE=1 the first word is the record that holds its place.
 *   G3_SPARKS  count squares of 2 x 2 picture pixels, one word each:
 *              x | y << 8 | color << 16. With GLIDE=1 three words, a point
 *              of `object`, which is wide: x | y << 16, then
 *              z | color << 16, and the last step in x, y and z, a byte each.
 * A corner of a narrow object is one word, x | y << 10 | z << 20 with ten
 * signed bits each (the DS engine's VTX_10). A wide object takes two, like
 * a point. The picture is 224 x 192 pixels. Camera space has x to the
 * right, y down and z forward with a focal length of 256.
 *
 * Textures: banks $12 and $13 hold every texel of the GSU's textures, two
 * per byte. Each bank and nibble is one sheet of 256 x 128 texels (row =
 * (address - $8000) >> 8, column = address & $FF): sheet 2 (bank & 1) +
 * (high nibble). Texel 0 is transparent. A textured primitive's color is
 * its sheet. */
enum { G3_POLY = 0, G3_LINE = 1, G3_RECT = 2, G3_POINTS = 3, G3_TEXPOLY = 4, G3_SPRITE = 5,
       G3_TEXT = 6, G3_SPARKS = 7 };
/* GLIDE=1 (glide.h) finds each object again in the next scene. */
#ifndef SF_GLIDE
#define SF_GLIDE 0
#endif
enum { G3_SHEET_W = 256, G3_SHEET_H = 128, G3_SHEETS = 4, G3_SHEET_BANK = 0x12 };
/* The scaled text's font, $14:BEBA: 16 x 16 pixels, one bit each, the left
 * one highest. One sheet holds 128 glyphs, 16 in a row. */
enum { G3_FONT = 0x14 * 32768 + 0x3eba, G3_GLYPHS = 128, G3_GLYPH_ROWS = G3_GLYPHS };
/* The particles at $1AAC in board RAM. */
enum { G3_PARTICLE_RAM = 0x1aac, G3_PARTICLES = 300, G3_PARTICLE = 14, G3_SPARK_WORDS = SF_GLIDE ? 3 : 1 };

typedef struct {
    int16_t x, y, z;
} G3Vert;

/* Camera = scale * (x, y, z) * C / 32768 + t / 2. The rows of C belong to
 * the model's x, y and z. The half units in t stand for the GSU's rounding:
 * it always rounds a turned point down. */
typedef struct {
    int16_t C[9];
    int16_t scale;
    int32_t t[3];
    bool wide;
#if SF_GLIDE
    /* The game object and its shape, or 0 for points that stand still in the
     * world: the ground dots, and the stars with G3_STARS as shape, which have
     * their own camera. A scale of 0: fixed to the picture. The marker lines, or a
     * billboard or a text, whose t is its left and top edge and its size (a
     * character's width) in 1/256 of a picture pixel. */
    uint16_t key, shape;
    int16_t burst;  /* 256 * how far the faces of a burst shape have flown */
#endif
} G3Object;

typedef struct {
    uint16_t first;  /* in G3Scene.word */
    uint8_t count, color;  /* color: COLR byte, two nibbles when dithered */
    uint8_t kind, object;
    uint8_t dither;
    bool moved;  /* two more words at the end: x | y << 16 and z, how far
                  * the face has flown from its shape (camera space). With
                  * GLIDE=1 its normal instead, a byte each, and nothing. */
} G3Prim;

/* Why something was left out of a scene. There is no second renderer: an
 * object that cannot be drawn is skipped and counted. */
enum {
    /* Bits 0 to 2 stood for launches that are drawn now. */
    G3_FAIL_MODE48 = 1u << 3, G3_FAIL_TEXTURE = 1u << 4, G3_FAIL_BILLBOARD = 1u << 5,
    G3_FAIL_COMMAND = 1u << 6, G3_FAIL_STACK = 1u << 7, G3_FAIL_FULL = 1u << 8,
    G3_FAIL_COLOUR = 1u << 9,
};
/* Room that objects leave for the status bars and the marker lines. */
enum { G3_SPARE_WORDS = 80, G3_SPARE_PRIMS = 28 };

typedef struct {
    uint32_t word[G3_MAX_WORDS];
    G3Prim prim[G3_MAX_PRIMS];
    G3Object object[G3_MAX_OBJECTS];
    unsigned words, prims, instances;
    int16_t cx, cy;
    /* fail: the current object's trouble, at the end everything's. */
    uint32_t fail, lost;
    unsigned skipped;  /* objects left out */
    unsigned spare_words, spare_prims;
    /* Scene size, for the duration model and the report. */
    unsigned objects, shapes, vertices, faces, hidden, lines, dots, rects;
    unsigned culled, billboards, textured;
    /* Billboards and textured faces in the picture (the rest are culled). */
    unsigned sprites, texfaces;
    /* Faces flying off a burst shape (counted in faces too). */
    unsigned flown;
    /* Picture pixels and rows covered by polygons (overlaps counted). */
    unsigned area, rows;
    /* Characters and particles drawn, and the instructions the GSU program
     * spends on them and on the marker lines. */
    unsigned letters, sparks, extra;
    uint16_t texture;
    /* Side effects for gpu3d_commit. */
    bool clear_right, dots_ran, hud_ran, particles, stars_ran, stars_moved, sparked;
    uint16_t dot_x, dot_y, dot_z, star_seed, spark_seed;
    uint16_t star[120][3];
#if SF_GLIDE
    uint16_t camera[3];  /* the camera in the world, and the world's axes */
    int16_t view[9];     /* in camera space */
    /* The stars' camera, at $C6 in board RAM. In flight it is the same one. In
     * the intro it moves 16 a picture, and the ships' camera 62. */
    uint16_t star_camera[3];
#endif
} G3Scene;

#if SF_GLIDE
/* The draw list: 30-byte nodes from $0EF2 on. The pass that writes the list
 * keeps the game object (its address in work RAM) that each was made from,
 * and the camera's position. */
enum { G3_STARS = 1 };
enum { G3_NODES = 0x0ef2, G3_NODE = 0x1e, G3_MAX_NODES = 96 };
static uint16_t g3_node_object[G3_MAX_NODES], g3_node_camera[3];
#endif

typedef struct {
    const SrGsu *g;
    const uint8_t *ram;
    G3Scene *s;
#if SF_GLIDE
    uint16_t key, shape;  /* for G3Object */
#endif
    /* Per object, as the GSU keeps them in RAM. */
    uint16_t w54, w4a, w4c, w52, w4e, w46, w44, w48, w1c, lod16, lod18;
    int16_t tx, ty, tz;
    unsigned scale;
    int16_t C[9];
    int8_t f4, f6, f8;
    bool pass1;
    /* Shape state. point: the vertex list in model units. C8: the matrix
     * for byte points, cut to high bytes like the GSU's for scales < 3. */
    int16_t m, C8[9];
    G3Vert point[G3_SHAPE_VERTS];
    unsigned nv;
    bool wide, eyed;
    uint8_t object;
    int32_t eye[4];
    uint32_t stream, stream_mask;
    uint8_t vis[256];
    uint16_t list[34];
    unsigned p56;
    int16_t keys[34];
    unsigned sort_n, sort_left;
    uint16_t sort_base;
    struct { uint16_t value; uint8_t token; } stack[64];
    unsigned sp;
} G3Ctx;

/* Set when the four texture sheets are where the 3D engine reads them.
 * Without them an object with a texture is left out. */
static bool g3_textures;

/* Return addresses the shape interpreter pushes on the R10 stack. */
enum {
    G3_RET_END = 1, G3_RET_GROUPS = 2, G3_RET_GROUP_NEXT = 3,
    G3_RET_BSP_BACK = 4, G3_RET_BSP_FRONT = 5, G3_RET_SORT = 6, G3_DATA = 0
};

/* ROM through two direct-mapped caches of short lines, so that reading a
 * record takes no call per byte. ROM never changes, so lines stay valid
 * across launches. A tag of 0 is empty. Each line also holds the bytes
 * that follow it: a record may start anywhere in a line. A pointer into
 * the shape stream stays valid while only tables are read. */
enum {
    G3_TABLE_LINES = 32, G3_TABLE_SHIFT = 5, G3_TABLE_TAIL = 4,
    G3_STREAM_LINES = 16, G3_STREAM_SHIFT = 6, G3_STREAM_TAIL = 24,
};
static struct {
    uint32_t table_tag[G3_TABLE_LINES], stream_tag[G3_STREAM_LINES];
    uint8_t table[G3_TABLE_LINES][(1u << G3_TABLE_SHIFT) + G3_TABLE_TAIL];
    uint8_t stream[G3_STREAM_LINES][(1u << G3_STREAM_SHIFT) + G3_STREAM_TAIL];
} g3_rom;

static __attribute__((noinline)) void g3_rom_fill(const SrGsu *g, uint8_t *line, uint32_t base, uint32_t size)
{
    const uint32_t end = g->program->rom_size;
    const uint32_t some = end - base < size ? end - base : size;
#if defined(G3_ROM_COPY)
    G3_ROM_COPY(base, line, some);
#else
    for (uint32_t i = 0; i < some; ++i) line[i] = g->read(g->context, base + i);
#endif
    for (uint32_t i = some; i < size; ++i) line[i] = 0;
}

/* size bytes of ROM from physical offset p (at boot: texture sheets). */
static void g3_rom_block(const SrGsu *g, uint32_t p, uint8_t *dest, uint32_t size)
{
#if defined(G3_ROM_COPY)
    (void)g;
    G3_ROM_COPY(p, dest, size);
#else
    for (uint32_t i = 0; i < size; ++i) dest[i] = g->read(g->context, p + i);
#endif
}

/* One row of two texture sheets (low and high nibbles of a bank) in the
 * DS 4-bit texture layout: texel x in bits 4 * (x & 7) to 4 * (x & 7) + 3
 * of word x / 8. */
static bool g3_sheet_row(const SrGsu *g, unsigned bank, unsigned row, uint32_t low[32], uint32_t high[32])
{
    const uint32_t p = (G3_SHEET_BANK + bank) * 32768u + row * 256u;
    if (p + 256u > g->program->rom_size) return false;
    uint8_t bytes[256];
    g3_rom_block(g, p, bytes, sizeof bytes);
    for (unsigned w = 0; w < 32; ++w) {
        uint32_t lo = 0, hi = 0;
        for (unsigned k = 0; k < 8; ++k) {
            const uint8_t b = bytes[w * 8 + k];
            lo |= (uint32_t)(b & 15u) << (4 * k);
            hi |= (uint32_t)(b >> 4) << (4 * k);
        }
        low[w] = lo;
        high[w] = hi;
    }
    return true;
}

/* One row of the glyph sheet in the DS 2-bit texture layout: texel 1 is
 * ink, one word per glyph. */
static bool g3_glyph_row(const SrGsu *g, unsigned row, uint32_t out[16])
{
    for (unsigned i = 0; i < 16; ++i) {
        const uint32_t p = G3_FONT + 32u * ((row & ~15u) + i) + 2u * (row & 15u);
        if (p + 2u > g->program->rom_size) return false;
        uint8_t b[2];
        g3_rom_block(g, p, b, sizeof b);
        out[i] = 0;
        for (unsigned x = 0; x < 16; ++x) out[i] |= (uint32_t)((b[0] | b[1] << 8) >> (15u - x) & 1u) << (2 * x);
    }
    return true;
}

static inline const uint8_t *g3_table(const G3Ctx *c, unsigned bank, uint16_t a)
{
    bank &= 0x7f;
    const uint32_t p = (bank < 0x40 ? bank * 32768u + (a & 32767u) : bank * 65536u + a) &
                       (c->g->program->rom_size - 1u);
    const uint32_t tag = (p >> G3_TABLE_SHIFT) + 1u;
    const unsigned set = (p >> G3_TABLE_SHIFT) & (G3_TABLE_LINES - 1u);
    if (g3_rom.table_tag[set] != tag) {
        g3_rom_fill(c->g, g3_rom.table[set], p & ~((1u << G3_TABLE_SHIFT) - 1u), sizeof g3_rom.table[0]);
        g3_rom.table_tag[set] = tag;
    }
    return &g3_rom.table[set][p & ((1u << G3_TABLE_SHIFT) - 1u)];
}

static inline uint8_t g3_rb(const G3Ctx *c, unsigned bank, uint16_t a)
{
    return *g3_table(c, bank, a);
}

static inline uint16_t g3_rw(const G3Ctx *c, unsigned bank, uint16_t a)
{
    const uint8_t *p = g3_table(c, bank, a);
    return (uint16_t)(p[0] | p[1] << 8);
}

/* The shape's program and data: at least G3_STREAM_TAIL bytes from a. */
static inline const uint8_t *g3_at(const G3Ctx *c, uint16_t a)
{
    const uint32_t p = c->stream + (a & c->stream_mask);
    const uint32_t tag = (p >> G3_STREAM_SHIFT) + 1u;
    const unsigned set = (p >> G3_STREAM_SHIFT) & (G3_STREAM_LINES - 1u);
    if (g3_rom.stream_tag[set] != tag) {
        g3_rom_fill(c->g, g3_rom.stream[set], p & ~((1u << G3_STREAM_SHIFT) - 1u), sizeof g3_rom.stream[0]);
        g3_rom.stream_tag[set] = tag;
    }
    return &g3_rom.stream[set][p & ((1u << G3_STREAM_SHIFT) - 1u)];
}

static inline uint16_t g3_at16(const G3Ctx *c, uint16_t a)
{
    const uint8_t *p = g3_at(c, a);
    return (uint16_t)(p[0] | p[1] << 8);
}

static inline void g3_stream_bank(G3Ctx *c, unsigned bank)
{
    bank &= 0x7f;
    c->stream = (bank < 0x40 ? bank * 32768u : bank * 65536u) & (c->g->program->rom_size - 1u);
    c->stream_mask = bank < 0x40 ? 32767u : 65535u;
}

/* LDW and LMS: an odd address swaps the lanes like the GSU. */
static inline uint16_t g3_w(const G3Ctx *c, uint16_t a)
{
    return (uint16_t)(c->ram[a & 32767u] | c->ram[(a ^ 1u) & 32767u] << 8);
}

static inline uint8_t g3_b(const G3Ctx *c, uint16_t a)
{
    return c->ram[a & 32767u];
}

/* FMULT then ROL: bits 30..15 of the signed product. */
static inline int16_t g3_fm(int16_t a, int16_t b)
{
    return (int16_t)(uint16_t)((uint32_t)((int32_t)a * b) >> 15);
}

static inline int8_t g3_s8(unsigned v)
{
    return (int8_t)(uint8_t)v;
}

static inline void g3_push(G3Ctx *c, uint16_t value, uint8_t token)
{
    if (c->sp >= 64) {
        c->s->fail |= G3_FAIL_STACK;
        return;
    }
    c->stack[c->sp].value = value;
    c->stack[c->sp++].token = token;
}

static inline bool g3_pop(G3Ctx *c, uint8_t want, uint16_t *value, uint8_t *token)
{
    if (!c->sp) {
        c->s->fail |= G3_FAIL_STACK;
        return false;
    }
    --c->sp;
    *value = c->stack[c->sp].value;
    *token = c->stack[c->sp].token;
    if ((want == G3_DATA) != (*token == G3_DATA)) {
        c->s->fail |= G3_FAIL_STACK;
        return false;
    }
    return true;
}

static inline uint32_t g3_pair(int x, int y)
{
    return (uint16_t)x | (uint32_t)(uint16_t)y << 16;
}

static inline G3Prim *g3_prim(G3Ctx *c, unsigned kind, unsigned words, unsigned count, uint8_t color)
{
    G3Scene *s = c->s;
    if (s->prims + s->spare_prims >= G3_MAX_PRIMS || s->words + words + s->spare_words > G3_MAX_WORDS) {
        s->fail |= G3_FAIL_FULL;
        return NULL;
    }
    G3Prim *p = &s->prim[s->prims++];
    *p = (G3Prim){(uint16_t)s->words, (uint8_t)count, color, (uint8_t)kind, G3_NO_OBJECT, 0, false};
    s->words += words;
    return p;
}

/* Screen rectangle x..x+w-1, y..y+h-1 in picture pixels. */
static void g3_rect(G3Ctx *c, int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0 || !(color & 15)) return;
    G3Prim *p = g3_prim(c, G3_RECT, 2, 2, color);
    if (!p) return;
    c->s->word[p->first] = g3_pair(x, y);
    c->s->word[p->first + 1] = g3_pair(x + w, y + h);
    ++c->s->rects;
}

/* A wide object for points whose positions are already in camera axes
 * (C NULL) or turned by C. Returns its index. */
static unsigned g3_points_object(G3Ctx *c, const int16_t *C)
{
    static const int16_t identity[9] = {32767, 0, 0, 0, 32767, 0, 0, 0, 32767};
    G3Scene *s = c->s;
    if (s->instances >= G3_MAX_OBJECTS) {
        s->fail |= G3_FAIL_FULL;
        return 0;
    }
    G3Object *o = &s->object[s->instances];
    memcpy(o->C, C ? C : identity, sizeof o->C);
    o->t[0] = o->t[1] = o->t[2] = 0;
    o->scale = 1;
    o->wide = true;
#if SF_GLIDE
    o->key = o->shape = 0;
    o->burst = 0;
#endif
    return s->instances++;
}

/* One or two picture pixels, the second below the first, at a point. All
 * points of a run share one primitive. */
static inline void g3_point(G3Ctx *c, G3Prim **run, unsigned object, int x, int y, int z, int h, uint8_t color)
{
    G3Scene *s = c->s;
    if (!(color & 15)) return;
    if (!*run || (*run)->count == 255) {
        *run = g3_prim(c, G3_POINTS, 0, 0, 0);
        if (!*run) return;
        (*run)->object = (uint8_t)object;
    }
    if (s->words + 2 > G3_MAX_WORDS) {
        s->fail |= G3_FAIL_FULL;
        return;
    }
    s->word[s->words++] = g3_pair(x, y);
    s->word[s->words++] = (uint16_t)z | (uint32_t)h << 16 | (uint32_t)color << 24;
    ++(*run)->count;
    ++s->dots;
}

/* $B06C: outline of w x h at (x, y). */
static void g3_outline(G3Ctx *c, int x, int y, int w, int h, uint8_t color)
{
    g3_rect(c, x, y, w, 1, color);
    g3_rect(c, x, y + 1, 1, h - 2, color);
    g3_rect(c, x + w - 1, y + 1, 1, h - 2, color);
    if (h > 1) g3_rect(c, x, y + h - 1, w, 1, color);
}

/* ---- Shape setup ($8456) --------------------------------------------- */

static int16_t g3_sin(const G3Ctx *c, uint16_t a)
{
    return (int16_t)g3_rw(c, 0, (uint16_t)(0x99e5 + 2u * (a >> 8)));
}

static void g3_matrix(G3Ctx *c, uint16_t a20, uint16_t a22, uint16_t a24)
{
    int16_t K[9];
    for (unsigned i = 0; i < 9; ++i) K[i] = (int16_t)g3_w(c, (uint16_t)(0xd2 + 2 * i));
    const bool shadow = (c->w54 & 0x2000) != 0;
    const uint16_t n20 = (uint16_t)-(a20 << 8 & 0xff00);
    const uint16_t n22 = (uint16_t)-(a22 << 8 & 0xff00);
    const uint16_t n24 = (uint16_t)-(a24 << 8 & 0xff00);
    if (!(n20 | n24) && (!n22 || n22 == 0x8000)) {
        if (!n22) {
            memcpy(c->C, K, sizeof K);
        } else {
            /* $8585: half turn about Y. */
            for (unsigned i = 0; i < 3; ++i) {
                c->C[i] = (int16_t)-K[i];
                c->C[3 + i] = K[3 + i];
                c->C[6 + i] = (int16_t)-K[6 + i];
            }
        }
        if (shadow) c->C[3] = c->C[4] = c->C[5] = 0;
    } else {
        /* $829F with interpolation weight zero, $94FE, $952E. */
        const int16_t sa = g3_sin(c, n20), ca = g3_sin(c, (uint16_t)(n20 + 0x4000));
        const int16_t sb = g3_sin(c, n22), cb = g3_sin(c, (uint16_t)(n22 + 0x4000));
        const int16_t sc = g3_sin(c, n24), cc = g3_sin(c, (uint16_t)(n24 + 0x4000));
        const int16_t r1 = g3_fm(sb, cc), r2 = g3_fm(cb, cc);
        const int16_t r13 = g3_fm(sb, sc), r14 = g3_fm(cb, sc);
        int16_t O[9];
        O[0] = (int16_t)(g3_fm(r13, sa) + r2);
        O[1] = (int16_t)(g3_fm(r1, sa) - r14);
        O[2] = g3_fm(sb, ca);
        O[3] = g3_fm(sc, ca);
        O[4] = g3_fm(cc, ca);
        O[5] = (int16_t)-sa;
        O[6] = (int16_t)(g3_fm(r14, sa) - r1);
        O[7] = (int16_t)(g3_fm(r2, sa) + r13);
        O[8] = g3_fm(cb, ca);
        int16_t t;
        t = O[1]; O[1] = O[3]; O[3] = t;
        t = O[2]; O[2] = O[6]; O[6] = t;
        t = O[5]; O[5] = O[7]; O[7] = t;
        if (shadow) O[1] = O[4] = O[7] = 0;
        for (unsigned r = 0; r < 3; ++r)
            for (unsigned k = 0; k < 3; ++k)
                c->C[3 * r + k] = (int16_t)(g3_fm(O[3 * r], K[k]) + g3_fm(O[3 * r + 1], K[3 + k]) +
                                            g3_fm(O[3 * r + 2], K[6 + k]));
    }
    /* $8615: light direction ($49E5, $49E5, $49E5) through each row. */
    const int16_t L = 0x49e5;
    c->f4 = (int8_t)((uint16_t)(g3_fm(L, c->C[0]) + g3_fm(L, c->C[1]) + g3_fm(L, c->C[2])) >> 8);
    c->f6 = (int8_t)((uint16_t)(g3_fm(L, c->C[3]) + g3_fm(L, c->C[4]) + g3_fm(L, c->C[5])) >> 8);
    c->f8 = (int8_t)((uint16_t)(g3_fm(L, c->C[6]) + g3_fm(L, c->C[7]) + g3_fm(L, c->C[8])) >> 8);
}

/* ---- Vertices -------------------------------------------------------- */

/* Points larger than VTX_10 takes: give every point of the shape 16 bits.
 * Later primitives need a wide matrix. */
static void g3_widen(G3Ctx *c)
{
    for (unsigned i = 0; i < c->nv; ++i) {
        G3Vert *v = &c->point[i];
        v->x = (int16_t)(v->x * c->m);
        v->y = (int16_t)(v->y * c->m);
        v->z = (int16_t)(v->z * c->m);
    }
    c->wide = true;
    c->eyed = false;
    c->object = G3_NO_OBJECT;
}

static inline G3Vert *g3_take(G3Ctx *c, unsigned n)
{
    if (c->nv + n > G3_SHAPE_VERTS) {
        c->s->fail |= G3_FAIL_FULL;
        return NULL;
    }
    G3Vert *v = &c->point[c->nv];
    c->nv += n;
    return v;
}

/* $8938, $881F: n points of three signed bytes, in units of 1 << scale.
 * $89AF, $88AF: the same, each followed by its mirror image in x. */
static uint16_t g3_v8(G3Ctx *c, uint16_t r14, bool mirrored)
{
    unsigned n = *g3_at(c, r14++);
    const int m = c->wide ? c->m : 1;
    G3Vert *v = g3_take(c, mirrored ? 2 * n : n);
    if (!v) return r14;
    while (n) {
        const unsigned some = n < G3_STREAM_TAIL / 3 ? n : G3_STREAM_TAIL / 3;
        const int8_t *q = (const int8_t *)g3_at(c, r14);
        for (unsigned i = 0; i < some; ++i, q += 3) {
            const int x = q[0] * m, y = q[1] * m, z = q[2] * m;
            *v++ = (G3Vert){(int16_t)x, (int16_t)y, (int16_t)z};
            if (mirrored) *v++ = (G3Vert){(int16_t)-x, (int16_t)y, (int16_t)z};
        }
        r14 = (uint16_t)(r14 + 3 * some);
        n -= some;
    }
    return r14;
}

/* $8709 and $8790: 16 bit points, unscaled. */
static uint16_t g3_v16(G3Ctx *c, uint16_t r14, bool mirrored)
{
    unsigned n = *g3_at(c, r14++);
    if (!c->wide) g3_widen(c);
    G3Vert *v = g3_take(c, mirrored ? 2 * n : n);
    if (!v) return r14;
    while (n) {
        const unsigned some = n < G3_STREAM_TAIL / 6 ? n : G3_STREAM_TAIL / 6;
        const uint8_t *q = g3_at(c, r14);
        for (unsigned i = 0; i < some; ++i, q += 6) {
            const int16_t x = (int16_t)(q[0] | q[1] << 8), y = (int16_t)(q[2] | q[3] << 8);
            const int16_t z = (int16_t)(q[4] | q[5] << 8);
            *v++ = (G3Vert){x, y, z};
            if (mirrored) *v++ = (G3Vert){(int16_t)-x, y, z};
        }
        r14 = (uint16_t)(r14 + 6 * some);
        n -= some;
    }
    return r14;
}

static inline const int16_t *g3_turn(const G3Ctx *c)
{
    return c->wide ? c->C : c->C8;
}

/* Depth of a point from the shape's origin. */
static int32_t g3_depth(const G3Ctx *c, unsigned k)
{
    const G3Vert v = c->point[k];
    const int16_t *C = g3_turn(c);
    const int32_t z = (int32_t)(((int64_t)C[2] * v.x + (int64_t)C[5] * v.y + (int64_t)C[8] * v.z) >> 15);
    return c->wide ? z : z * c->m;
}

/* $8A4B leaves out a shape when all its points lie beyond the same edge of
 * the picture. Here the sphere around the origin has to. */
static bool g3_outside(const G3Ctx *c, int32_t r)
{
    const int32_t z = c->tz > 0x2fff ? 0x2fff : c->tz;
    if (z + r < 16) return true;
    const int32_t cx = c->s->cx, cy = c->s->cy;
    const int32_t wx = (int16_t)g3_w(c, 0x3a) - cx, wy = (int16_t)g3_w(c, 0x3e) - cy;
    const int32_t x = 256 * c->tx, y = 256 * c->ty;
    /* max + min / 2 is at least the length of an edge's normal. */
    return cx * z + x + r * (256 + cx / 2) < 0 || wx * z - x + r * (256 + wx / 2) < 0 ||
           cy * z + y + r * (256 + cy / 2) < 0 || wy * z - y + r * (256 + wy / 2) < 0;
}

/* The scene's record of the current shape. */
static unsigned g3_object(G3Ctx *c)
{
    G3Scene *s = c->s;
    if (c->object != G3_NO_OBJECT) return c->object;
    if (s->instances >= G3_MAX_OBJECTS) {
        s->fail |= G3_FAIL_FULL;
        return 0;
    }
    G3Object *o = &s->object[s->instances];
    memcpy(o->C, g3_turn(c), sizeof o->C);
    const int32_t round = c->wide ? 3 : c->scale < 3 ? c->m : 1;
    o->t[0] = 2 * c->tx - round;
    o->t[1] = 2 * c->ty - round;
    o->t[2] = 2 * (c->tz > 0x2fff ? 0x2fff : c->tz) - round;
    o->scale = c->wide ? 1 : c->m;
    o->wide = c->wide;
#if SF_GLIDE
    o->key = c->key;
    o->shape = c->shape;
    o->burst = (int16_t)(g3_s8(c->w48) * 256);
#endif
    return c->object = (uint8_t)s->instances++;
}

/* Corner words of `object` for points k[0..n-1]. */
static inline bool g3_corners(G3Ctx *c, uint32_t *w, const uint8_t *k, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        if (k[i] >= c->nv) {
            c->s->fail |= G3_FAIL_COMMAND;
            return false;
        }
        const G3Vert *v = &c->point[k[i]];
        if (c->wide) {
            *w++ = g3_pair(v->x, v->y);
            *w++ = (uint16_t)v->z;
        } else {
            *w++ = ((uint32_t)v->x & 1023u) | ((uint32_t)v->y & 1023u) << 10 | ((uint32_t)v->z & 1023u) << 20;
        }
    }
    return true;
}

/* ---- Faces ----------------------------------------------------------- */

/* What $904F and $9076 leave for a face or a billboard: a COLR byte, or
 * with $42 set a texture ($FFFF) or a shaded face ($FFFE). */
enum { G3_FLAT = 0, G3_TEXTURE = 1, G3_SHADED = 2 };
typedef struct {
    uint8_t kind, flat;
    /* Texture: the sheet (0xff: not in banks $12/$13), the texel of its
     * address, the masks of $C2 and the bank 3 address of the face's
     * first (u, v) pair ($82). */
    uint8_t sheet, s0, t0, mu, mv;
    uint16_t word, uv;
} G3Colour;

#if !defined(G3_TEX_NOTE)
#define G3_TEX_NOTE(c, what, col, a, b) ((void)0)
#endif

/* $9076 for colour index `index`. The normal lights the face. Returns false for paths the prototype does not
 * translate. */
static bool g3_colour_index(G3Ctx *c, unsigned index, const int8_t *normal, G3Colour *out)
{
    const uint16_t w54 = c->w54;
    *out = (G3Colour){0};
    uint16_t v14 = (uint16_t)(2u * index + c->w4a);
    uint16_t w;
    for (unsigned hop = 0;; ++hop) {
        w = g3_rw(c, 3, v14);
        v14 = (uint16_t)(v14 + 2);
        if (!(w & 0x8000)) break;
        if (w & 0x4000) break;
        if (hop == 8) {
            c->s->fail |= G3_FAIL_COLOUR;
            return false;
        }
        v14 = w & 0x3fff;
        const uint16_t m = (uint16_t)(g3_rb(c, 3, v14) - 1u);
        v14 = (uint16_t)(v14 + 2u * (c->w46 & m) + 1u);
    }
    out->word = w;
    if (w & 0x4000) {
        c->s->texture = w;
        if (w & 0x8000) {
            out->kind = G3_SHADED;  /* $90AA..: per-vertex shade, dithered */
            return true;
        }
        /* $90CC: texture w & $7F, nibble w bit 7, (u, v) set (w >> 8) & $3F. */
        out->kind = G3_TEXTURE;
        const uint16_t at = (uint16_t)(0x8918u + 3u * (w & 0x7fu));
        const uint16_t addr = g3_rw(c, 3, at);
        const unsigned bank = g3_rb(c, 3, (uint16_t)(at + 2)) & 0x7fu;
        const uint16_t set = g3_rw(c, 3, (uint16_t)(0x8a3eu + 2u * ((w >> 8) & 0x3fu)));
        const uint16_t mask = g3_rw(c, 3, set);
        out->sheet = (bank & 0x7eu) == G3_SHEET_BANK ? (uint8_t)((bank & 1u) * 2u + ((w >> 7) & 1u)) : 0xffu;
        out->s0 = (uint8_t)addr;
        out->t0 = (uint8_t)((addr >> 8) & 0x7fu);
        out->mu = (uint8_t)mask;
        out->mv = (uint8_t)(mask >> 8);
        out->uv = (uint16_t)(set + 2u);
        return true;
    }
    const unsigned high = (w >> 8) & 0x3f;
    if (high == 0x3f) {
        out->flat = (uint8_t)w;
    } else if (high == 0x3e) {
        out->flat = g3_rb(c, 3, (uint16_t)(c->w52 + (w & 0xff)));
    } else if (!(w54 & 0x8000)) {
        out->flat = (uint8_t)high;
    } else {
        const uint16_t p = g3_rw(c, 3, (uint16_t)(c->w4c + 2u * high));
        uint16_t light = (uint16_t)(normal[0] * c->f4 + normal[1] * c->f6 + normal[2] * c->f8);
        light = (uint16_t)((int16_t)light >> 2);
        int shade = g3_s8(light >> 8);
        if (shade < 6) shade = 6;
        else if (shade >= 16) shade = 15;
        out->flat = g3_rb(c, 3, (uint16_t)(p + shade - 6));
    }
    return true;
}

/* $904F: the colour of a face, from its index and normal. */
static bool g3_colour(G3Ctx *c, const uint8_t *q, G3Colour *out)
{
    if ((c->w54 & 0x3000) == 0x2000) {
        out->kind = G3_FLAT;
        out->flat = 9;
        return true;
    }
    return g3_colour_index(c, q[0], (const int8_t *)q + 1, out);
}

/* Clip code bit $10 of $8A4B: the vertex is behind the eye. */
static inline bool g3_behind(int16_t z16)
{
    const uint16_t z = (uint16_t)z16;
    if ((uint16_t)(0x3000 - z) & 0x8000) return false;  /* clamped to $2FFF */
    return !((uint16_t)(0x100 - z) & 0x8000) && (z & 0x8000);
}

/* $8FBD: how far a face of a burst shape has flown: along its turned
 * normal, in height always upwards. $48 is the distance. */
static G3Vert g3_flown(const G3Ctx *c, const int8_t *normal)
{
    int32_t v[3];
    for (unsigned i = 0; i < 3; ++i) {
        v[i] = (-normal[0] * c->C[i] >> 15) + (normal[1] * c->C[3 + i] >> 15) + (-normal[2] * c->C[6 + i] >> 15);
        if (i == 1 && v[i] > 0) v[i] = -v[i];
        v[i] = g3_s8((unsigned)v[i]) * g3_s8(c->w48) >> 2;
    }
    return (G3Vert){(int16_t)v[0], (int16_t)v[1], (int16_t)v[2]};
}

static inline void g3_move(G3Scene *s, G3Prim *p, unsigned at, const G3Vert *off, const uint8_t *normal)
{
    if (!off) return;
    p->moved = true;
    ++s->flown;
#if SF_GLIDE
    s->word[p->first + at] = normal[0] | (uint32_t)normal[1] << 8 | (uint32_t)normal[2] << 16;
    s->word[p->first + at + 1] = 0;
#else
    (void)normal;
    s->word[p->first + at] = g3_pair(off->x, off->y);
    s->word[p->first + at + 1] = (uint16_t)off->z;
#endif
}

/* $8D14 with $42 = $FFFF: one (u, v) pair per corner from $82. The GSU
 * leaves out a textured face with a corner behind the eye ($8E56). */
static bool g3_texface(G3Ctx *c, const uint8_t *k, unsigned count, const G3Colour *col)
{
    G3Scene *s = c->s;
    ++s->textured;
    if (count < 3) return true;  /* a line with the colour table of another model */
    if (col->kind != G3_TEXTURE || count > 16) {
        G3_TEX_NOTE(c, "face-unsupported", col, (int)count, 0);
        s->fail |= G3_FAIL_TEXTURE;
        return false;
    }
    uint8_t u[16], v[16];
    unsigned umax = 0, vmax = 0;
    bool behind = false;
    for (unsigned i = 0; i < count; ++i) {
        if (k[i] >= c->nv) {
            s->fail |= G3_FAIL_COMMAND;
            return false;
        }
        behind |= g3_behind((int16_t)(g3_depth(c, k[i]) + c->tz));
        u[i] = g3_rb(c, 3, (uint16_t)(col->uv + 2u * i));
        v[i] = g3_rb(c, 3, (uint16_t)(col->uv + 2u * i + 1u));
        if (u[i] > umax) umax = u[i];
        if (v[i] > vmax) vmax = v[i];
    }
    if (behind) {
        G3_TEX_NOTE(c, "face-behind", col, (int)count, 0);
        return true;
    }
    /* Corners inside the masks need no masking in between. Only the last
     * color of the model at $BE74, which blinks, has corners outside them:
     * its (u, v) set is past the end of the table. A texel past the
     * sheet's right edge is on the next row for the GSU. */
    for (unsigned i = 0; i < count; ++i) {
        u[i] &= col->mu;
        v[i] &= col->mv;
        if (u[i] >= G3_SHEET_W - col->s0) u[i] = (uint8_t)(G3_SHEET_W - 1 - col->s0);
    }
    if (!g3_textures || col->sheet >= G3_SHEETS) {
        G3_TEX_NOTE(c, "face-skipped", col, (int)umax, (int)vmax);
        s->fail |= G3_FAIL_TEXTURE;
        return false;
    }
    const unsigned corners = c->wide ? 2 * count : count, object = g3_object(c);
    G3Prim *p = g3_prim(c, G3_TEXPOLY, corners + count, count, col->sheet);
    if (!p || s->fail) return false;
    p->object = (uint8_t)object;
    uint32_t *w = &s->word[p->first];
    if (!g3_corners(c, w, k, count)) return false;
    for (unsigned i = 0; i < count; ++i) w[corners + i] = g3_pair(col->s0 + u[i], col->t0 + v[i]);
    ++s->texfaces;
    G3_TEX_NOTE(c, "face", col, (int)umax, (int)vmax);
    return true;
}

/* $8D14: returns the stream position for the next dispatch, or 0 to return. */
static uint16_t g3_faces(G3Ctx *c, uint16_t r14, bool *ret)
{
    G3Scene *s = c->s;
    *ret = false;
    for (;;) {
        /* Count, visibility index, colour index, normal, corners. */
        const uint8_t *q = g3_at(c, r14);
        if (q[0] & 0x80) {
            *ret = q[0] == 0xff;
            return (uint16_t)(r14 + 1);  /* otherwise the next byte is a command */
        }
        const unsigned count = q[0] & 0x3f;
        r14 = (uint16_t)(r14 + 6 + count);
        /* The model at $BFFC names points it does not have. The GSU takes
         * whatever an earlier model left there: leave those faces out. */
        unsigned top = 0;
        for (unsigned i = 0; i < count; ++i) top = q[6 + i] > top ? q[6 + i] : top;
        if (top >= c->nv) continue;
        G3Vert flown;
        const G3Vert *off = NULL;
        if (c->w48) {
            /* A burst shape shows its faces from both sides. */
            flown = g3_flown(c, (const int8_t *)q + 3);
            off = &flown;
        } else if (count != 2 && !(c->vis[q[1]] & 0x80)) {
            ++s->hidden;
            continue;
        }
        G3Colour col;
        if (!g3_colour(c, q + 2, &col)) return 0;
        if (col.kind != G3_FLAT) {
            /* A burst shape has no textured faces. */
            if (!off && !g3_texface(c, q + 6, count, &col)) return 0;
            continue;
        }
        if (!(col.flat & 15) || count < 2) continue;  /* PLOT skips a zero low nibble */
        if (count > 16) {
            s->fail |= G3_FAIL_FULL;
            return 0;
        }
        const unsigned object = g3_object(c);
        const unsigned corners = c->wide ? 2 * count : count;
        G3Prim *p = g3_prim(c, count == 2 ? G3_LINE : G3_POLY, corners + (off ? 2u : 0u), count, col.flat);
        if (!p || s->fail) return 0;
        g3_move(s, p, corners, off, q + 3);
        p->object = (uint8_t)object;
        p->dither = 1;
        if (!g3_corners(c, &s->word[p->first], q + 6, count)) return 0;
        if (count == 2) ++s->lines;
        else ++s->faces;
    }
}

/* The sign test at $919A, moved into the model. For corners p, q and r with
 * N = (q - p) x (r - p), the determinant of the camera space corners has
 * the sign of N . (cof(C) t + scale det(C) p), also for the flattened
 * matrix of a shadow. eye holds cof(C) t and the factor of p, both with
 * ten fraction bits. */
static void g3_eye(G3Ctx *c)
{
    const int16_t *C = g3_turn(c);
    int64_t det = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const int16_t *a = &C[3 * ((i + 1) % 3)], *b = &C[3 * ((i + 2) % 3)];
        int32_t k[3];
        for (unsigned j = 0; j < 3; ++j) {
            const unsigned u = (j + 1) % 3, v = (j + 2) % 3;
            k[j] = (int32_t)((uint32_t)((int32_t)a[u] * b[v]) - (uint32_t)((int32_t)a[v] * b[u]));
        }
        c->eye[i] = (int32_t)(((int64_t)k[0] * c->tx + (int64_t)k[1] * c->ty + (int64_t)k[2] * c->tz) >> 20);
        if (!i) det = (int64_t)k[0] * C[0] + (int64_t)k[1] * C[1] + (int64_t)k[2] * C[2];
    }
    c->eye[3] = (int32_t)(det >> 35) * (c->wide ? 1 : c->m);
    c->eyed = true;
}

/* $919A: face visibility from three vertices. The GSU tests the screen
 * cross product; for vertices in front of the eye its sign equals the
 * sign of det(v0, v1, v2) in camera space, which also holds behind it. */
static uint16_t g3_visibility(G3Ctx *c, uint16_t r14)
{
    const unsigned n = *g3_at(c, r14++);
    if (!c->eyed) g3_eye(c);
    const int32_t ex = c->eye[0], ey = c->eye[1], ez = c->eye[2], scale = c->eye[3];
    const uint8_t *k = NULL;
    for (unsigned i = 0, left = 0; i < n; ++i, --left, k += 3) {
        if (!left) {
            left = G3_STREAM_TAIL / 3;
            k = g3_at(c, r14);
            r14 = (uint16_t)(r14 + G3_STREAM_TAIL);
        }
        if (k[0] >= c->nv || k[1] >= c->nv || k[2] >= c->nv) {
            /* The beam at $BFE0 has two points but tests five. */
            c->vis[i & 255u] = 0;
            continue;
        }
        const G3Vert *p = &c->point[k[0]], *q = &c->point[k[1]], *r = &c->point[k[2]];
        const int32_t ax = q->x - p->x, ay = q->y - p->y, az = q->z - p->z;
        const int32_t bx = r->x - p->x, by = r->y - p->y, bz = r->z - p->z;
        const int32_t wx = ex + scale * p->x, wy = ey + scale * p->y, wz = ez + scale * p->z;
        int64_t det;
        if (!c->wide) {
            det = (int64_t)(ay * bz - az * by) * wx + (int64_t)(az * bx - ax * bz) * wy +
                  (int64_t)(ax * by - ay * bx) * wz;
        } else {
            det = ((int64_t)ay * bz - (int64_t)az * by) * wx + ((int64_t)az * bx - (int64_t)ax * bz) * wy +
                  ((int64_t)ax * by - (int64_t)ay * bx) * wz;
        }
        c->vis[i & 255] = det < 0 ? 0x80 : 0;
    }
    return (uint16_t)(r14 - (n % (G3_STREAM_TAIL / 3) ? G3_STREAM_TAIL - 3 * (n % (G3_STREAM_TAIL / 3)) : 0));
}

/* The command interpreter, from $86E4. */
static void g3_shape(G3Ctx *c, uint16_t start)
{
    G3Scene *s = c->s;
    uint16_t r14 = start, value;
    uint8_t token;
    unsigned guard = 0;
    c->nv = 0;
    c->sp = 0;
    c->wide = c->eyed = false;
    c->object = G3_NO_OBJECT;
    g3_stream_bank(c, c->w1c);
    g3_push(c, 0, G3_RET_END);
    for (;;) {
        if (s->fail || ++guard > 4096) {
            if (guard > 4096) s->fail |= G3_FAIL_COMMAND;
            return;
        }
        const uint8_t cmd = *g3_at(c, r14++);
        switch (cmd) {
        case 0x00: goto ret;
        case 0x04: r14 = g3_v8(c, r14, false); continue;
        case 0x38: r14 = g3_v8(c, r14, true); continue;
        case 0x08: case 0x4c: r14 = g3_v16(c, r14, false); continue;
        case 0x34: r14 = g3_v16(c, r14, true); continue;
        case 0x0c:
            s->vertices += c->nv;
            r14 = c->lod18;  /* the face program at ($18) */
            continue;
        case 0x10: {
            /* $8C31: draw the listed sub-programs farthest first. */
            const unsigned n = *g3_at(c, r14++);
            if (!n || n > 32) {
                s->fail |= G3_FAIL_COMMAND;
                return;
            }
            c->sort_n = n;
            c->sort_left = n;
            c->sort_base = (uint16_t)(r14 + n);
            for (unsigned i = 0; i < n; ++i) {
                const uint8_t k = *g3_at(c, r14++);
                c->keys[i] = k < c->nv ? (int16_t)g3_depth(c, k) : 0;
            }
            goto sort_next;
        }
        case 0x14: {
            bool returned;
            const uint16_t next = g3_faces(c, r14, &returned);
            if (!next) return;
            r14 = next;
            if (returned) goto ret;
            continue;
        }
        case 0x18: case 0x24: case 0x2c: case 0x40: case 0x48: goto ret;
        case 0x1c: {
            const unsigned n = *g3_at(c, r14++);
            if (!n) {
                s->fail |= G3_FAIL_COMMAND;
                return;
            }
            int f = c->w44 & 0x3f;
            while (f - (int)n >= 0) f -= (int)n;
            r14 = (uint16_t)(r14 + 2 * f);
        }
            /* fall through: $8700 */
        case 0x20: {
            const uint16_t w = g3_at16(c, r14);
            r14 = (uint16_t)(r14 + 1 + w);
            continue;
        }
        case 0x28: {
            /* $8BA4 */
            const uint8_t idx = *g3_at(c, r14++);
            if (!(c->vis[idx] & 0x80)) {
                r14 = (uint16_t)(r14 + 2);
                const uint16_t P = r14;
                g3_push(c, P, G3_DATA);
                const uint8_t b = *g3_at(c, P);
                if (!b) {
                    if (!g3_pop(c, G3_DATA, &value, &token)) return;
                    r14 = (uint16_t)(value + 1);
                    continue;
                }
                r14 = (uint16_t)(P + b);
                g3_push(c, 0, G3_RET_BSP_BACK);
                continue;
            }
            const uint16_t w = g3_at16(c, r14);
            const uint16_t r12 = (uint16_t)(w + r14 + 1);
            const uint16_t P = (uint16_t)(r14 + 2);
            g3_push(c, P, G3_DATA);
            g3_push(c, r12, G3_DATA);
            g3_push(c, 0, G3_RET_BSP_FRONT);
            r14 = (uint16_t)(P + 1);
            continue;
        }
        case 0x30: r14 = g3_visibility(c, r14); continue;
        case 0x3c:
            c->p56 = 0;
            g3_push(c, 0, G3_RET_GROUPS);
            continue;
        case 0x44: {
            const uint16_t w = g3_at16(c, r14);
            if (c->p56 >= 32) {
                s->fail |= G3_FAIL_STACK;
                return;
            }
            c->list[c->p56++] = (uint16_t)(w + r14 + 1);
            goto ret;
        }
        case 0x54: {
            const uint8_t idx = *g3_at(c, r14++);
            r14 = (uint16_t)(r14 + 3);
            (void)idx;  /* both paths skip vertex, colour and size; $A787 draws nothing */
            continue;
        }
        case 0x50: r14 = (uint16_t)(r14 + 3); continue;
        default:
            s->fail |= G3_FAIL_COMMAND;
            return;
        }
    ret:
        if (!g3_pop(c, 0xff, &value, &token)) return;
        switch (token) {
        case G3_RET_END:
            return;
        case G3_RET_GROUPS:
            /* $8C08: terminate the list and dispatch each entry. */
            c->list[c->p56] = 0;
            c->p56 = 0;
            goto group_next;
        case G3_RET_GROUP_NEXT:
        group_next: {
            const uint16_t e = c->list[c->p56++];
            if (!e || c->p56 > 33) goto ret;
            g3_push(c, 0, G3_RET_GROUP_NEXT);
            r14 = e;
            continue;
        }
        case G3_RET_BSP_BACK:
            if (!g3_pop(c, G3_DATA, &value, &token)) return;
            r14 = (uint16_t)(value + 1);
            continue;
        case G3_RET_BSP_FRONT: {
            uint16_t r12, P;
            if (!g3_pop(c, G3_DATA, &r12, &token) || !g3_pop(c, G3_DATA, &P, &token)) return;
            if (c->p56 >= 32) {
                s->fail |= G3_FAIL_STACK;
                return;
            }
            c->list[c->p56++] = r12;
            const uint8_t b = *g3_at(c, P);
            if (!b) goto ret;
            r14 = (uint16_t)(P + b);
            continue;
        }
        case G3_RET_SORT:
            if (--c->sort_left) goto sort_next;
            goto ret;
        default:
            s->fail |= G3_FAIL_STACK;
            return;
        }
    sort_next: {
        /* $8C54: the last entry with the largest key; used ones hold $8000. */
        int best = -1;
        int16_t top = (int16_t)0x8000;
        for (unsigned i = 0; i < c->sort_n; ++i) {
            if (c->keys[i] < top) continue;
            top = c->keys[i];
            best = (int)i;
        }
        c->keys[best] = (int16_t)0x8000;
        r14 = g3_at16(c, (uint16_t)(c->sort_base + 2 * best));
        g3_push(c, 0, G3_RET_SORT);
        continue;
    }
    }
}

/* $8456 for one object whose header and position are already decoded. */
static void g3_draw(G3Ctx *c, uint16_t a20, uint16_t a22, uint16_t a24, unsigned depth_cue)
{
    c->w54 = c->pass1 ? (uint16_t)((c->w54 & 0x1000) | 0x2000) : 0x8000;
    /* Depth cue: the lit palette ($4C) and table ($52) by distance. */
    uint16_t r14 = g3_w(c, 0x50);
    if (depth_cue) r14 = (uint16_t)(0x8f9a + 4u * (depth_cue - 1u));
    static const uint16_t pal[4] = {0x8b2a, 0x8b42, 0x8b5a, 0x8b72};
    unsigned k = 0;
    for (; k < 3; ++k)
        if ((int16_t)(uint16_t)((g3_rb(c, 3, (uint16_t)(r14 + k)) << 8) + (uint16_t)c->tz) < 0) break;
    c->w4c = pal[k];
    c->w4e = g3_w(c, 0x4e);
    c->w52 = (uint16_t)(c->w4e + 0x20u * k);
    g3_matrix(c, a20, a22, a24);
    for (unsigned i = 0; i < 9; ++i) c->C8[i] = c->scale < 3 ? (int16_t)(c->C[i] & ~0xff) : c->C[i];
    G3Scene *s = c->s;
    ++s->shapes;
    g3_shape(c, c->lod16);
}

/* ---- Billboards ($CCA8) ------------------------------------------------ */

/* A square of texture scaled to the projected size of the object:
 * explosions. The square's texels are rows of the sheet from the
 * texture's address; its width is the (u, v) set's mask + 1. */
static void g3_billboard(G3Ctx *c, uint16_t node, uint16_t hdr)
{
    G3Scene *s = c->s;
    ++s->billboards;
    uint16_t z = (uint16_t)c->tz;
    if (!((uint16_t)(0x80 - z) & 0x8000)) return;  /* z <= $80 */
    uint16_t size = (uint16_t)(int16_t)g3_s8(g3_b(c, (uint16_t)(node + 28)));
    size = c->scale >= 16 ? 0 : (uint16_t)(size << c->scale);
    size = (uint16_t)(size + 2u * g3_rw(c, 0, (uint16_t)(hdr + 0x10)));
    if (!size) size = 1;
    /* $CDFA */
    uint16_t x = (uint16_t)c->tx, y = (uint16_t)c->ty;
    if ((uint16_t)(0x3000 - z) & 0x8000) z = 0x2fff;
    while (!((uint16_t)(0x100 - z) & 0x8000)) {
        size = (uint16_t)(size << 1);
        x = (uint16_t)(x << 1);
        y = (uint16_t)(y << 1);
        z = (uint16_t)(z << 1);
    }
    const int16_t r = (int16_t)g3_rw(c, 0x14, (uint16_t)(0x896c + (z & 0xfffe)));
    const uint16_t sx = (uint16_t)(g3_fm((int16_t)x, r) + s->cx);
    const uint16_t sy = (uint16_t)(g3_fm((int16_t)y, r) + s->cy);
    uint16_t n = (uint16_t)g3_fm((int16_t)size, r);
    if (!n) return;
    if ((uint16_t)(0xf0 - n) & 0x8000) n = 0xf0;
    G3Colour col;
    static const int8_t flat[3];
    if (!g3_colour_index(c, g3_b(c, (uint16_t)(node + 27)), flat, &col)) return;
    if (col.kind == G3_FLAT) return;  /* $42 = 0: nothing */
    const unsigned w = col.mu + 1u;
    const uint16_t half = (uint16_t)((n >> 1) + (n & 1u));
    const uint16_t left = (uint16_t)(sx - half), top = (uint16_t)(sy - half);
    if ((uint16_t)(left - (uint16_t)(1u - n)) & 0x8000) return;  /* left of the picture */
    if (!((uint16_t)(left - 0xdf) & 0x8000)) return;               /* right of it */
    if (col.kind != G3_TEXTURE || (int16_t)n < 0 || !g3_textures || col.sheet >= G3_SHEETS ||
        col.s0 + w > G3_SHEET_W) {
        G3_TEX_NOTE(c, "sprite-skipped", &col, (int)(int16_t)n, (int)w);
        s->fail |= G3_FAIL_BILLBOARD;
        return;
    }
    G3Prim *p = g3_prim(c, G3_SPRITE, SF_GLIDE ? 5 : 4, 1, col.sheet);
    if (!p) return;
    uint32_t *out = &s->word[p->first];
#if SF_GLIDE
    const unsigned place = g3_points_object(c, NULL);
    if (s->fail) return;
    G3Object *o = &s->object[place];
    o->t[0] = (int16_t)left * 256;
    o->t[1] = (int16_t)top * 256;
    o->t[2] = n * 256;
    o->scale = 0;
    o->key = c->key;
    o->shape = c->shape;
    out[4] = place;
#endif
    out[0] = g3_pair(left, top);
    out[1] = n;
    out[2] = g3_pair(col.s0, col.t0);
    out[3] = w;
    ++s->sprites;
    G3_TEX_NOTE(c, "sprite", &col, (int)n, (int)w);
}

/* ---- Scaled text ($CEF0) ----------------------------------------------- */

/* $942F: 256 v / z toward zero. */
static inline int g3_over(int v, unsigned z)
{
    const unsigned q = ((unsigned)(v < 0 ? -v : v) << 8) / z;
    return v < 0 ? -(int)q : (int)q;
}

/* An object with flag $40 is a line of text that always faces the camera:
 * the opening credits, and the number of a ring in Training. */
static void g3_text(G3Ctx *c, uint16_t node)
{
    G3Scene *s = c->s;
    const uint16_t z = (uint16_t)c->tz, text = g3_w(c, (uint16_t)(node + 22));
    if (!((uint16_t)(0x80 - z) & 0x8000)) return;  /* z <= $80 */
    const int side = g3_s8(g3_b(c, (uint16_t)(node + 28))) + 0x7f;
    uint8_t color = g3_b(c, (uint16_t)(node + 27));
    if (color == 15) {  /* darker with distance */
        const unsigned far = z >> 10;
        color = (uint8_t)(14u - (far < 5 ? far : 5u));
    }
    unsigned n = 0;
    while (n < 255 && g3_rb(c, 0x14, (uint16_t)(text + n))) ++n;
    const int total = g3_over((int)(((unsigned)side & 255u) * n), z) + s->cy - 0x60;
    const int high = (g3_over(side, z) + s->cx - 0x70) & 255;
    if (!n || total <= 0) return;
    const bool shrunk = total < (int)(16 * n);
    int left = g3_over(c->tx, z) + s->cx - ((total + 1) >> 1);
    const int top = g3_over(c->ty, z) + s->cy - ((high + 1) >> 1);
    const int pitch = total * 256 / (int)n, tall = (pitch + 255) >> 8;
    s->extra += 900u;
    if (!(color & 15) || top >= 192 || top + tall <= 0) return;
    /* Characters beyond an edge are left out. A shrunk one is not drawn
     * across the right edge either. */
    unsigned first = 0, last = n;
    while (first < n && left + ((int)(first + 1) * pitch >> 8) <= 0) ++first;
    while (last > first && left + ((int)(last - 1) * pitch >> 8) > (shrunk ? 0xde - high : 223)) --last;
    /* Instructions: rows of the picture times the characters or pixels. */
    const unsigned rows = (unsigned)((top + tall < 192 ? top + tall : 192) - (top > 0 ? top : 0));
    s->extra += rows * (shrunk ? 85u * n + 80u * (last - first) : 120u * (last - first) +
                                     6u * (unsigned)(total < 224 ? total : 224));
    if (first == last) return;
    if (!g3_textures) {
        s->fail |= G3_FAIL_TEXTURE;
        return;
    }
    left += (int)first * pitch >> 8;
    n = last - first;
    G3Prim *p = g3_prim(c, G3_TEXT, 2 + (n + 3) / 4, n, color);
    if (!p) return;
    uint32_t *out = &s->word[p->first];
    out[0] = g3_pair(left, top);
    out[1] = (uint32_t)pitch;
#if SF_GLIDE
    const unsigned place = g3_points_object(c, NULL);
    if (s->fail) return;
    G3Object *o = &s->object[place];
    o->t[0] = left * 256;
    o->t[1] = top * 256;
    o->t[2] = pitch;
    o->scale = 0;
    o->key = c->key;
    o->shape = (uint16_t)(text + first);
    out[0] = place;
#endif
    for (unsigned i = 0; i < n; ++i) {
        if (!(i & 3)) out[2 + i / 4] = 0;
        out[2 + i / 4] |= (uint32_t)g3_rb(c, 0x14, (uint16_t)(text + first + i)) << (8 * (i & 3));
    }
    s->letters += n;
}

/* ---- Particles ($D198, $D471) ------------------------------------------ */

/* 300 records of 14 bytes: life, flags (bit 0 moved in this launch, bit 1
 * falls, bit 2 never drawn, bit 4 fades), color, three signed velocities,
 * three positions from the object that owns them and that object's key. A
 * working copy: gpu3d_commit puts it back when the launch ends. */
static uint8_t g3_particle[G3_PARTICLES * G3_PARTICLE];

static inline void g3_put(uint8_t *p, int v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* $D234: the program's random numbers. Every caller comes with a clear carry. */
static uint16_t g3_random(uint16_t *seed)
{
    const uint16_t r = (uint16_t)(*seed << 8 | *seed >> 8);
    const uint32_t a = (uint32_t)(r >> 1) + *seed;
    *seed = (uint16_t)((a & 0xffffu) + *seed + (a >> 16));
    return *seed;
}

static void g3_spawn(G3Ctx *c, unsigned type, uint16_t key, unsigned count, unsigned life)
{
    uint16_t *seed = &c->s->spark_seed;
    for (unsigned left = G3_PARTICLES; left; --left) {
        uint8_t *p = &g3_particle[(G3_PARTICLES - left) * G3_PARTICLE];
        if (p[0]) continue;
        memset(p + 6, 0, 6);
        g3_put(p + 12, key);
        p[0] = (uint8_t)life;
        if (type == 2 || type == 3) {
            p[1] = type == 2 ? 2 : 0;
            p[3] = (uint8_t)((g3_random(seed) & 15) - 7);
            p[4] = (uint8_t)((g3_random(seed) & 7) + (type == 2 ? 0xd8 : 0x32));
            p[5] = (uint8_t)((g3_random(seed) & 15) - 7);
            const unsigned tint = g3_random(seed) & 3u;
            p[2] = (uint8_t)((tint ? tint : 1u) + 1u);
        } else if (type == 4 || type >= 6) {
            p[0] = (uint8_t)((count & 15u) + life - 7u);
            p[1] = 0x10;
            for (unsigned k = 0; k < 2; ++k) {
                int v = g3_s8(g3_rb(c, 0x14, (uint16_t)(0xbcdc + 2 * (count - 1) + k)));
                if (type == 6) v = v == -1 ? 0 : v >> 1;
                p[3 + k] = (uint8_t)v;
                g3_put(p + 6 + 2 * k, v);
            }
            const int v = type == 6 ? (g3_random(seed) & 31) - 15 : (g3_random(seed) & 63) - 31;
            p[5] = (uint8_t)v;
            g3_put(p + 10, v);
            p[2] = left & 1 ? 14 : 4;
        }
        count = (count - 1) & 0xffffu;
        if (!count) return;
    }
}

/* An object with flag $10 adds particles (a nonzero type), then moves and
 * draws all that carry its key. */
static void g3_sparks(G3Ctx *c, uint16_t node)
{
    G3Scene *s = c->s;
    if (!g3_w(c, 0x1a28)) return;
    const uint16_t key = g3_w(c, (uint16_t)(node + 10));
    const unsigned type = g3_b(c, (uint16_t)(node + 14)) & 7u;
    if (!s->sparked) {
        memcpy(g3_particle, c->ram + G3_PARTICLE_RAM, sizeof g3_particle);
        s->spark_seed = g3_w(c, 0x01fe);
        s->sparked = true;
    }
    s->extra += 6400u;
    if (type) {
        g3_spawn(c, type, key, g3_b(c, (uint16_t)(node + 12)), g3_b(c, (uint16_t)(node + 13)));
        s->extra += 250u * g3_b(c, (uint16_t)(node + 12));
    }
    G3Prim *run = NULL;
#if SF_GLIDE
    const unsigned place = g3_points_object(c, NULL);
    if (s->fail) return;
    G3Object *o = &s->object[place];
    o->t[0] = 2 * c->tx;
    o->t[1] = 2 * c->ty;
    o->t[2] = 2 * c->tz;
    o->key = c->key;
    o->shape = 1;  /* no shape is there: its axes are the camera's */
#endif
    for (uint8_t *p = g3_particle, *end = p + sizeof g3_particle; p < end; p += G3_PARTICLE) {
        if ((uint16_t)(p[12] | p[13] << 8) != key) continue;
        int at[3];
        for (unsigned k = 0; k < 3; ++k) {
            at[k] = (int16_t)(p[6 + 2 * k] | p[7 + 2 * k] << 8) + g3_s8(p[3 + k]);
            g3_put(p + 6 + 2 * k, at[k]);
        }
        const unsigned flags = p[1] |= 1;
#if SF_GLIDE
        const uint32_t step = p[3] | (uint32_t)p[4] << 8 | (uint32_t)p[5] << 16;
#endif
        if (flags & 2) p[4] = (uint8_t)(p[4] + 2);
        s->extra += 150u;
        const int16_t x = (int16_t)(at[0] + c->tx), y = (int16_t)(at[1] + c->ty);
        int16_t z = (int16_t)(at[2] + c->tz);
        if (z < 0x100 || flags & 4 || !(p[2] & 15)) continue;
        if (z > 0x3000) z = 0x2fff;
        const int16_t r = (int16_t)g3_rw(c, 0x14, (uint16_t)(0x896c + (z & 0xfffe)));
        const uint16_t sx = (uint16_t)(g3_fm(x, r) + 0x70), sy = (uint16_t)(g3_fm(y, r) + 0x60);
        if (sx >= 0xde || sy >= 0xbe) continue;
        if (!run || run->count == 255 || s->words + G3_SPARK_WORDS > G3_MAX_WORDS) {
            run = g3_prim(c, G3_SPARKS, 0, 0, 0);
            if (!run) return;
            if (s->words + G3_SPARK_WORDS > G3_MAX_WORDS) {
                s->fail |= G3_FAIL_FULL;
                return;
            }
#if SF_GLIDE
            run->object = (uint8_t)place;
#endif
        }
#if SF_GLIDE
        s->word[s->words++] = g3_pair(at[0], at[1]);
        s->word[s->words++] = (uint16_t)at[2] | (uint32_t)p[2] << 16;
        s->word[s->words++] = step;
#else
        s->word[s->words++] = sx | (uint32_t)sy << 8 | (uint32_t)p[2] << 16;
#endif
        ++run->count;
        ++s->sparks;
    }
}

/* ---- Marker lines ($D76B) ---------------------------------------------- */

/* A frame of four lines and its mirror image turned about the middle of
 * the picture. Board RAM $2B22 has the angle and, in bit 15, the switch. */
static void g3_marker(G3Ctx *c)
{
    static const int16_t line[4][4] = {{200, 0, 265, 0}, {0, 250, -32, 315}, {-32, 315, 32, 315}, {0, 250, 32, 315}};
    G3Scene *s = c->s;
    const unsigned angle = g3_w(c, 0x2b22);
    if (!(angle & 0x8000)) return;
    const int a = g3_s8(g3_rb(c, 0, (uint16_t)(0x98a5 + (angle & 255))));
    const int b = g3_s8(g3_rb(c, 0, (uint16_t)(0x98e5 + (angle & 255))));
    const unsigned lit = g3_w(c, 0x2b26), object = g3_points_object(c, NULL);
#if SF_GLIDE
    if (!s->fail) s->object[object].scale = 0;
#endif
    uint8_t color[2];
    color[0] = color[1] = g3_b(c, 0x2b24);
    for (unsigned i = 0; i < 4 && !s->fail; ++i) {
        for (unsigned side = 0; side < 2; ++side) {
            if (i == 1 && (lit >> side & 1)) color[1 - side] = 2;
        }
        for (unsigned side = 0; side < 2; ++side) {
            if (!(color[side] & 15)) continue;
            G3Prim *p = g3_prim(c, G3_LINE, 4, 2, (uint8_t)((color[side] & 15) * 17));
            if (!p) return;
            p->object = (uint8_t)object;
            for (unsigned k = 0; k < 2; ++k) {
                const int x = line[i][2 * k], y = line[i][2 * k + 1];
                int sx = (x * a + y * b) >> 9, sy = (x * b - y * a) >> 9;
                if (side) {
                    sx = -sx;
                    sy = -sy;
                }
                /* One unit is one pixel at z = 256. */
                s->word[p->first + 2 * k] = g3_pair(0x70 + sx - s->cx, 0x60 + sy - s->cy);
                s->word[p->first + 2 * k + 1] = 256;
            }
        }
    }
    s->extra += 2600u;
}

/* ---- Object list ($AC97) --------------------------------------------- */

typedef struct {
    uint16_t v16, v18;
    uint8_t v1c;
} G3Lod;

static void g3_objects(G3Ctx *c)
{
    G3Scene *s = c->s;
    uint16_t node = g3_w(c, 0x021e);
    unsigned guard = 0;
    while (node) {
        if (++guard > 256) {
            s->lost |= G3_FAIL_COMMAND;
            return;
        }
        const unsigned words = s->words, prims = s->prims, instances = s->instances;
        const uint8_t a20 = g3_b(c, (uint16_t)(node + 4)), a22 = g3_b(c, (uint16_t)(node + 5));
        const uint8_t a24 = g3_b(c, (uint16_t)(node + 6)), flags = g3_b(c, (uint16_t)(node + 7));
        uint16_t hdr = g3_w(c, (uint16_t)(node + 8));
        int16_t x, y, z;
#if SF_GLIDE
        const unsigned place = (uint16_t)(node - G3_NODES) / G3_NODE;
        c->key = place < G3_MAX_NODES ? (uint16_t)(g3_node_object[place] << 1 | c->pass1) : 0;
        c->shape = hdr;
#endif
        if (c->pass1) {
            c->w54 = (flags & 4) ? 0x1000 : 0;
            if (!(flags & 0x0c)) goto next;
            hdr = g3_rw(c, 0, (uint16_t)(hdr + 0x14));
            y = (int16_t)g3_w(c, (uint16_t)(node + 10));
            x = (int16_t)g3_w(c, (uint16_t)(node + 12));
            z = (int16_t)g3_w(c, (uint16_t)(node + 14));
        } else {
            if (flags & 4) goto next;
            y = (int16_t)g3_w(c, (uint16_t)(node + 16));
            x = (int16_t)g3_w(c, (uint16_t)(node + 18));
            z = (int16_t)g3_w(c, (uint16_t)(node + 20));
        }
        c->tx = x;
        c->ty = y;
        c->tz = z;
        if (flags & 0x50) {
            if (flags & 0x10) g3_sparks(c, node);
            else g3_text(c, node);
            goto next;
        }
        if ((flags & 2) && !(flags & 0x20)) {
            c->w4a = (flags & 1) ? 0x80fc : 0x800c;
        } else if (!(flags & 2) && (flags & 1)) {
            c->w4a = 0x82ed;
        } else {
            uint16_t colours = g3_w(c, (uint16_t)(node + 22));
            if (!colours) {
                colours = g3_rw(c, 0, (uint16_t)(hdr + 0x12));
                if (colours == 0x8213 && g3_w(c, 0x1a2a)) colours = g3_w(c, 0x1a2a);
            }
            c->w4a = colours;
        }
        c->scale = g3_rb(c, 0, (uint16_t)(hdr + 7));
        c->m = g3_s8(c->scale < 8 ? 1u << c->scale : 0u);
        {
            uint16_t lod = hdr;
            const uint16_t uz = (uint16_t)z;
            if (uz >= 3000) lod = g3_rw(c, 0, (uint16_t)(hdr + 0x1a));
            else if (uz >= 2000) lod = g3_rw(c, 0, (uint16_t)(hdr + 0x18));
            else if (uz >= 1000) lod = g3_rw(c, 0, (uint16_t)(hdr + 0x16));
            c->w1c = g3_rb(c, 0, (uint16_t)(lod + 2));
            /* ($16) and ($18) live in RAM for the interpreter. */
            c->lod16 = g3_rw(c, 0, lod);
            c->lod18 = g3_rw(c, 0, (uint16_t)(lod + 3));
        }
        c->w48 = g3_b(c, (uint16_t)(node + 24));
        c->w44 = g3_b(c, (uint16_t)(node + 25));
        c->w46 = g3_b(c, (uint16_t)(node + 26));
        if ((flags & 0x20) && !c->pass1) {
            /* $AEC2. The first pass draws the shape instead. */
            if (c->lod16) g3_billboard(c, node, hdr);
            goto next;
        }
        {
            const unsigned depth_cue = g3_b(c, (uint16_t)(node + 27));
            if (!c->lod18) goto next;
            const int16_t r = (int16_t)g3_rw(c, 0, (uint16_t)(hdr + 0x10));
            if ((int16_t)(uint16_t)(z + r) < 0) goto next;
            const int16_t r2 = (int16_t)(2 * r), zh = (int16_t)(z >> 1);
            if (x >= 0 ? (int16_t)(uint16_t)(x - r2 - zh) >= 0 : (int16_t)(uint16_t)(-r2 - x - zh) >= 0)
                goto next;
            if (y >= 0 ? (int16_t)(uint16_t)(y - r2 - zh) >= 0 : (int16_t)(uint16_t)(-r2 - y - zh) >= 0)
                goto next;
            if (g3_outside(c, r)) {
                ++s->culled;
                goto next;
            }
            ++s->objects;
            g3_draw(c, a20, a22, a24, depth_cue);
        }
    next:
        if (s->fail) {
            s->lost |= s->fail;
            s->fail = 0;
            ++s->skipped;
            s->words = words;
            s->prims = prims;
            s->instances = instances;
        }
        node = g3_w(c, node);
    }
}

/* ---- Ground dots ($A789) ----------------------------------------------- */

static void g3_dots(G3Ctx *c)
{
    G3Scene *s = c->s;
    uint16_t x0 = g3_w(c, 0x62), y0 = g3_w(c, 0x2c), z0 = g3_w(c, 0x2e);
    const uint16_t dx = g3_w(c, 0x142), dy = g3_w(c, 0x144), dz = g3_w(c, 0x146);
    const uint16_t rx = g3_w(c, 0x148), ry = g3_w(c, 0x14a), rz = g3_w(c, 0x14c);
    const unsigned object = g3_points_object(c, NULL);
    G3Prim *run = NULL;
    for (unsigned row = 0; row < 15; ++row) {
        uint16_t x = x0, y = y0, z = z0;
        for (unsigned k = 0; k < 15; ++k, x = (uint16_t)(x + dx), y = (uint16_t)(y + dy),
                      z = (uint16_t)(z + dz)) {
            if (z & 0x8000) continue;
            const int zz = z > 0x3000 ? 0x2fff : z;
            if (zz <= 0x100) continue;
            /* 112 pixels to each side of the centre, 96 above and below. */
            int sx = (int16_t)x, sy = (int16_t)y;
            if ((sx < 0 ? -sx : sx) * 16 > zz * 7 || (sy < 0 ? -sy : sy) * 8 > zz * 3) continue;
            if (s->cx != 0x70) sx += (0x70 - s->cx) * zz / 256;
            if (s->cy != 0x60) sy += (0x60 - s->cy) * zz / 256;
            /* Nearer than $200: a second pixel below. */
            g3_point(c, &run, object, sx, sy, zz, z < 0x200 ? 2 : 1, 0x0e);
        }
        x0 = (uint16_t)(x0 + rx);
        y0 = (uint16_t)(y0 + ry);
        z0 = (uint16_t)(z0 + rz);
    }
    s->dots_ran = true;
    s->dot_x = x0;
    s->dot_y = y0;
    s->dot_z = z0;
}

/* ---- Starfield ($A8A6) ------------------------------------------------- */

/* One step of the star generator at $A973 with the carry it starts with.
 * SWAP, ROR, ADD, ADC and INC as the GSU computes them. */
static uint16_t g3_star_step(uint16_t r7, unsigned *carry)
{
    const uint16_t s = (uint16_t)(r7 << 8 | r7 >> 8);
    const uint16_t r = (uint16_t)(s >> 1 | (*carry & 1u) << 15);
    const uint32_t a = (uint32_t)r + r7;
    const uint32_t b = (a & 0xffffu) + r7 + (a >> 16);
    *carry = b >> 16;
    return (uint16_t)(b + 1u);
}

/* 120 stars of 6 bytes at $0B52 (world x, y, z) around the camera at
 * $00C6. A star outside the camera box, or behind the camera, is placed
 * again in front of it from the generator at $0140 and tested again.
 * Each visible star is one pixel, or two above each other when near. */
static void g3_stars(G3Ctx *c)
{
    G3Scene *s = c->s;
    int16_t M[9];
    for (unsigned i = 0; i < 9; ++i) M[i] = (int16_t)g3_w(c, (uint16_t)(0xd2 + 2 * i));
    const uint16_t camx = g3_w(c, 0xc6), camy = g3_w(c, 0xc8), camz = g3_w(c, 0xca);
    uint16_t seed = g3_w(c, 0x0140);
    /* $AA09: colour by distance. The DS engine turns and projects them. */
    const uint8_t tint = g3_b(c, 0x1a26);
    const unsigned object = g3_points_object(c, M);
#if SF_GLIDE
    if (!s->fail) s->object[object].shape = G3_STARS;
#endif
    G3Prim *run = NULL;
    for (unsigned i = 0; i < 120; ++i) {
        uint16_t w[3];
        for (unsigned k = 0; k < 3; ++k) w[k] = g3_w(c, (uint16_t)(0x0b52 + 6 * i + 2 * k));
        for (unsigned tries = 0;; ++tries) {
            const uint16_t dx = (uint16_t)(w[0] - camx), dy = (uint16_t)(w[1] - camy);
            const uint16_t dz = (uint16_t)(w[2] - camz);
            bool keep = (dx < 0x800 || dx >= 0xf800) && (dy < 0x800 || dy >= 0xf800) &&
                        (dz < 0xa00 || dz >= 0xf600);
            int16_t z = 0;
            if (keep) {
                z = (int16_t)(g3_fm((int16_t)dx, M[2]) + g3_fm((int16_t)dy, M[5]) + g3_fm((int16_t)dz, M[8]));
                keep = z >= 0;
            }
            if (keep || tries == 16) {
                if (keep && z >= 0x100) {
                    unsigned hi = (unsigned)z >> 8;
                    if (hi >= 16) hi = 0;
                    const uint8_t colour =
                        tint == 0   ? g3_rb(c, 0x14, (uint16_t)(0xbc6c + 16u * ((120u - i) & 3u) + hi))
                        : tint == 1 ? g3_rb(c, 0x14, (uint16_t)(0xbcac + hi))
                                    : 3;
                    g3_point(c, &run, object, (int16_t)dx, (int16_t)dy, (int16_t)dz, z < 0x400 ? 2 : 1, colour);
                }
                break;
            }
            /* $A96F: SUB #6 leaves carry set. */
            unsigned carry = 1;
            seed = g3_star_step(seed, &carry);
            const int16_t r1 = (int16_t)((int16_t)seed >> 6);
            carry = (unsigned)(seed >> 5) & 1u;
            seed = g3_star_step(seed, &carry);
            const int16_t r2 = (int16_t)((int16_t)seed >> 6);
            carry = (unsigned)(seed >> 5) & 1u;
            seed = g3_star_step(seed, &carry);
            const int16_t r3 = (int16_t)((seed >> 5) + 0x200u);
            w[0] = (uint16_t)(g3_fm(r1, M[0]) + g3_fm(r2, M[1]) + g3_fm(r3, M[2]) + camx);
            w[1] = (uint16_t)(g3_fm(r1, M[3]) + g3_fm(r2, M[4]) + g3_fm(r3, M[5]) + camy);
            w[2] = (uint16_t)(g3_fm(r1, M[6]) + g3_fm(r2, M[7]) + g3_fm(r3, M[8]) + camz);
            s->stars_moved = true;
        }
        for (unsigned k = 0; k < 3; ++k) s->star[i][k] = w[k];
    }
    s->star_seed = seed;
    s->stars_ran = true;
}

/* ---- HUD ($AF81, $AFB8, $AFED) --------------------------------------- */

static void g3_bar(G3Ctx *c, int x, int y, unsigned w, unsigned h, uint8_t color)
{
    if (!w || !h) return;
    g3_rect(c, x, y, (int)w, (int)h, color);
}

static void g3_hud(G3Ctx *c)
{
    unsigned w;
    g3_outline(c, 0xb0, 0xb0, 0x28, 8, 0x0d);
    w = g3_b(c, 0x01bc);
    if ((int16_t)(0x24 - w) < 0) w = 0x24;
    g3_bar(c, 0xb2, 0xb2, w, 4, 7);
    g3_outline(c, 8, 0xb0, 0x28, 8, 0x0d);
    w = g3_b(c, 0x01b8);
    if ((int16_t)(0x24 - w) < 0) w = 0x24;
    g3_bar(c, 0x0a, 0xb2, w, 4, 4);
    /* $AFED: the right-hand meter at the top. */
    const uint8_t a = g3_b(c, 0x019a);
    uint8_t b = g3_b(c, 0x019c);
    if (b >= (uint8_t)(a + 10)) b = 0;
    if (a) {
        unsigned r3 = a & 0x80 ? (unsigned)(a >> 1) : a;
        r3 += 4;
        g3_outline(c, (int)(0xde - r3), 2, (int)r3, 6, 0x0e);
        unsigned fill = a & 0x80 ? (unsigned)(b >> 1) : b;
        g3_bar(c, (int)(0xde - r3 + 2), 4, fill, 2, 2);
    }
    c->s->hud_ran = true;
}

/* ---- Scene size --------------------------------------------------------- */

typedef struct { int32_t x, y; } G3P;

/* Keep the part of a polygon on one side of an axis-aligned edge. */
static unsigned g3_clip_edge(const G3P *in, unsigned n, G3P *out, int axis, int32_t at, bool keep_less)
{
    unsigned m = 0;
    for (unsigned i = 0; i < n; ++i) {
        const G3P a = in[i], b = in[i + 1 < n ? i + 1 : 0];
        const int32_t va = axis ? a.y : a.x, vb = axis ? b.y : b.x;
        const bool ia = keep_less ? va <= at : va >= at, ib = keep_less ? vb <= at : vb >= at;
        if (ia) out[m++] = a;
        if (ia != ib) {
            const int32_t d = vb - va;
            G3P p;
            if (axis) {
                p.y = at;
                p.x = a.x + (b.x - a.x) * (at - va) / d;
            } else {
                p.x = at;
                p.y = a.y + (b.y - a.y) * (at - va) / d;
            }
            out[m++] = p;
        }
    }
    return m;
}

static inline int32_t g3_bound(int32_t v)
{
    return v < -4096 ? -4096 : v > 4096 ? 4096 : v;
}

static G3P g3_screen(const G3Scene *s, int32_t x, int32_t y, int32_t z)
{
    const int32_t inverse = (1 << 24) / (z > 0x2fff ? 0x2fff : z);
    return (G3P){g3_bound(s->cx + (int32_t)((int64_t)x * inverse >> 16)),
                 g3_bound(s->cy + (int32_t)((int64_t)y * inverse >> 16))};
}

/* A corner of a primitive in camera space. */
static void g3_camera(const G3Scene *s, const G3Prim *p, unsigned i, int32_t at[3])
{
    const G3Object *o = &s->object[p->object];
    const uint32_t *w = &s->word[p->first];
    int32_t x, y, z;
    if (o->wide) {
        x = (int16_t)w[2 * i];
        y = (int32_t)w[2 * i] >> 16;
        z = (int16_t)w[2 * i + 1];
    } else {
        x = (int32_t)(w[i] << 22) >> 22;
        y = (int32_t)(w[i] << 12) >> 22;
        z = (int32_t)(w[i] << 2) >> 22;
    }
    for (unsigned k = 0; k < 3; ++k) {
        const int32_t turned = o->wide ? (int32_t)(((int64_t)o->C[k] * x + (int64_t)o->C[3 + k] * y +
                                                    (int64_t)o->C[6 + k] * z) >> 15)
                                       : ((o->C[k] * x + o->C[3 + k] * y + o->C[6 + k] * z) >> 8) * o->scale >> 7;
        at[k] = turned + (o->t[k] >> 1);
    }
    if (p->moved) {
        w += o->wide ? 2u * p->count : p->count;  /* G3_POLY */
        at[0] += (int16_t)w[0];
        at[1] += (int32_t)w[0] >> 16;
        at[2] += (int16_t)w[1];
    }
}

/* Projected area and height of a polygon, clipped to the picture. */
static void g3_extent(const G3Scene *s, const G3Prim *p, unsigned *area2, unsigned *rows)
{
    int32_t v[16][3];
    G3P a[48], b[48];
    unsigned n = 0;
    bool front = true, inside = true;
    for (unsigned i = 0; i < p->count; ++i) {
        g3_camera(s, p, i, v[i]);
        front &= v[i][2] >= 16;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const int32_t *u = v[i], *w = v[i + 1 < p->count ? i + 1 : 0];
        if (u[2] >= 16) {
            const G3P q = a[n++] = g3_screen(s, u[0], u[1], u[2]);
            inside &= q.x >= 0 && q.x <= 224 && q.y >= 0 && q.y <= 192;
        }
        if ((u[2] >= 16) != (w[2] >= 16)) {
            const int32_t t = 16 - u[2], d = w[2] - u[2];
            a[n++] = g3_screen(s, (int32_t)(u[0] + (int64_t)(w[0] - u[0]) * t / d),
                               (int32_t)(u[1] + (int64_t)(w[1] - u[1]) * t / d), 16);
        }
    }
    /* In front of the near plane and inside the picture, clipping returns
     * the polygon unchanged. */
    if (!front || !inside) {
        n = g3_clip_edge(a, n, b, 0, 0, false);
        n = g3_clip_edge(b, n, a, 0, 224, true);
        n = g3_clip_edge(a, n, b, 1, 0, false);
        n = g3_clip_edge(b, n, a, 1, 192, true);
    }
    if (n < 3) return;
    int32_t sum = 0, top = a[0].y, bottom = a[0].y;
    for (unsigned i = 0; i < n; ++i) {
        const G3P c = a[i], d = a[i + 1 < n ? i + 1 : 0];
        sum += c.x * d.y - d.x * c.y;
        if (c.y < top) top = c.y;
        if (c.y > bottom) bottom = c.y;
    }
    *area2 += (unsigned)(sum < 0 ? -sum : sum);
    *rows += (unsigned)(bottom - top);
}

/* The size of the scene's polygons on the picture, for the duration model
 * alone: the DS engine projects for itself. Each launch measures every
 * fourth polygon, and the last four launches together stand for the whole.
 * A scene of another size is measured in full. */
static void g3_measure(G3Scene *s)
{
    enum { PARTS = 4 };
    static struct { unsigned area2[PARTS], rows[PARTS], part, prims; } seen;
    const unsigned last = seen.prims;
    unsigned parts = 1;
    if (s->prims * 4 > last * 5 + 16 || s->prims * 5 + 16 < last * 4) parts = PARTS;
    seen.prims = s->prims;
    while (parts--) {
        seen.part = (seen.part + 1) % PARTS;
        unsigned area2 = 0, rows = 0;
        for (unsigned k = seen.part; k < s->prims; k += PARTS)
            if (s->prim[k].kind == G3_POLY && s->prim[k].count >= 3) g3_extent(s, &s->prim[k], &area2, &rows);
        seen.area2[seen.part] = area2;
        seen.rows[seen.part] = rows;
    }
    s->area = (seen.area2[0] + seen.area2[1] + seen.area2[2] + seen.area2[3]) / 2;
    s->rows = seen.rows[0] + seen.rows[1] + seen.rows[2] + seen.rows[3];
}

/* ---- Entry ------------------------------------------------------------ */

/* An empty scene. ram is the board RAM at launch, 32 KiB. */
static G3Ctx *g3_begin(const SrGsu *g, const uint8_t *ram, G3Scene *s)
{
    static G3Ctx ctx;
    G3Ctx *c = &ctx;
    c->g = g;
    c->ram = ram;
    c->s = s;
    s->words = s->prims = s->instances = 0;
    s->fail = s->lost = 0;
    s->skipped = 0;
    s->spare_words = s->spare_prims = 0;
    s->objects = s->shapes = s->vertices = s->faces = s->hidden = 0;
    s->lines = s->dots = s->rects = s->culled = s->billboards = s->textured = 0;
    s->sprites = s->texfaces = s->flown = s->area = s->rows = 0;
    s->letters = s->sparks = s->extra = 0;
    s->texture = 0;
    s->clear_right = s->dots_ran = s->hud_ran = s->particles = s->sparked = false;
    s->stars_ran = s->stars_moved = false;
    s->cx = (int16_t)g3_w(c, 0x34);
    s->cy = (int16_t)g3_w(c, 0x36);
    c->pass1 = false;
#if SF_GLIDE
    c->key = c->shape = 1;
    for (unsigned i = 0; i < 3; ++i) s->camera[i] = g3_node_camera[i];
    for (unsigned i = 0; i < 3; ++i) s->star_camera[i] = g3_w(c, (uint16_t)(0xc6 + 2 * i));
    for (unsigned i = 0; i < 9; ++i) s->view[i] = (int16_t)g3_w(c, (uint16_t)(0xd2 + 2 * i));
#endif
    memcpy(c->vis, ram + 0x0e72, sizeof c->vis);
    return c;
}

/* Translate one launch of $01:840A, the model on the Continue screen. The
 * program is the shape setup at $8456 for one model in the middle of the
 * view: header at $1A, angles at $20 to $24, distance at $2A. The player
 * turns the model and picks others, so every model can come. */
static bool gpu3d_render_one(const SrGsu *g, const uint8_t *ram, G3Scene *s)
{
    G3Ctx *c = g3_begin(g, ram, s);
    const uint16_t hdr = g3_w(c, 0x1a);
    c->tx = (int16_t)g3_w(c, 0x26);
    c->ty = (int16_t)g3_w(c, 0x28);
    c->tz = (int16_t)g3_w(c, 0x2a);
    c->w4a = g3_rw(c, 0, (uint16_t)(hdr + 0x12));
    c->scale = g3_rb(c, 0, (uint16_t)(hdr + 7));
    c->m = g3_s8(c->scale < 8 ? 1u << c->scale : 0u);
    c->w1c = g3_rb(c, 0, (uint16_t)(hdr + 2));
    c->lod16 = g3_rw(c, 0, hdr);
    c->lod18 = g3_rw(c, 0, (uint16_t)(hdr + 3));
    c->w48 = g3_w(c, 0x48);
    c->w44 = g3_w(c, 0x44);
    c->w46 = g3_w(c, 0x46);
    ++s->objects;
    g3_draw(c, g3_w(c, 0x20), g3_w(c, 0x22), g3_w(c, 0x24), g3_b(c, 0x01a4));
    g3_measure(s);
    return !s->fail;
}

/* Translate one launch of $01:AC1D. Returns false when something was left
 * out of the scene (fail). */
static bool gpu3d_render(const SrGsu *g, const uint8_t *ram, G3Scene *s)
{
    G3Ctx *c = g3_begin(g, ram, s);
    s->spare_words = G3_SPARE_WORDS;
    s->spare_prims = G3_SPARE_PRIMS;
    s->clear_right = g3_b(c, 0x01b2) != 0;
    const uint16_t trail = g3_w(c, 0x019e);
    if (trail & 0x8000) g3_stars(c);
    else if (trail) g3_dots(c);
    s->lost = s->fail;
    s->fail = 0;
    if (g3_w(c, 0x01a0) & 8) {
        c->pass1 = true;
        g3_objects(c);
    }
    c->pass1 = false;
    g3_objects(c);
    s->spare_words = s->spare_prims = 0;
    if (g3_b(c, 0x021c)) g3_hud(c);
    g3_marker(c);
    s->particles = g3_w(c, 0x1a28) != 0;
    g3_measure(s);
    s->fail |= s->lost;
    return !s->fail;
}

/* Guest visible side effects of the translated launch, in RAM. */
static void gpu3d_commit(SrGsu *g, const G3Scene *s)
{
    uint8_t *ram = g->ram;
#define G3_STW(a, v) (ram[(a)] = (uint8_t)(v), ram[(a) + 1] = (uint8_t)((v) >> 8))
    if (s->dots_ran) {
        G3_STW(0x62, s->dot_x);
        G3_STW(0x2c, s->dot_y);
        G3_STW(0x2e, s->dot_z);
        G3_STW(0x014e, 0);
        G3_STW(0x019e, 0xac3c);
    }
    if (s->stars_ran) {
        /* $A8A6: the return address, the star table and the generator. */
        G3_STW(0x019e, 0xac44);
        G3_STW(0x0040, 0);
        if (s->stars_moved)
            for (unsigned i = 0; i < 120; ++i)
                for (unsigned k = 0; k < 3; ++k) G3_STW(0x0b52 + 6 * i + 2 * k, s->star[i][k]);
        G3_STW(0x0140, s->star_seed);
    }
    G3_STW(0x01a2, 0);
    if (s->hud_ran) G3_STW(0x019c, 0);
    if (s->sparked) {
        memcpy(ram + G3_PARTICLE_RAM, g3_particle, sizeof g3_particle);
        G3_STW(0x01fe, s->spark_seed);
    }
    if (s->particles) {
        /* $D624: age the 300 records of 14 bytes at $1AAC. */
        for (unsigned i = 0; i < 300; ++i) {
            uint8_t *p = ram + 0x1aac + 14u * i;
            if (!p[0]) {
                p[12] = p[13] = 0;
                continue;
            }
            const uint8_t life = --p[0];
            if ((p[1] & 0x10) && (int16_t)(uint16_t)(life - 0x20) < 0) {
                const SrGsu *cg = g;
                const uint32_t at = 0x14u * 32768u + ((0xbcbcu + life) & 32767u);
                p[2] = cg->read(cg->context, at & (cg->program->rom_size - 1u));
            }
            if (p[1] & 1) {
                p[1] = (uint8_t)(p[1] & ~1u);
            } else {
                p[0] = 0;
                p[12] = p[13] = 0;
            }
        }
    }
#undef G3_STW
}

#endif
