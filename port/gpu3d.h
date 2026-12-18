/* US rev. 2: a native replacement for the Super FX shape renderer at
 * $01:AC1D, for the GPU3D prototype. It reads the same inputs as the GSU
 * program (board RAM and ROM), walks the object list, transforms and
 * culls exactly like the GSU, then records the visible primitives in
 * painter's order instead of plotting pixels. Nothing here is generic.
 *
 * gpu3d_render() never writes guest memory. It returns false on any path
 * the prototype does not translate; the caller then runs the original
 * program for that launch. gpu3d_commit() applies the renderer's guest
 * visible side effects (particle ageing, HUD counters, ground dot state,
 * the cleared picture half) once the caller has accepted the scene.
 *
 * Mirrored routines (all bank $01):
 *   AC1D  entry       B0BB right-half clear   A789 ground dots
 *   AC97  object walk (shadow pass, then main pass)
 *   8456  shape setup: depth cue, matrix ($829F, $94FE, $952E), light
 *   86E4  command dispatch through $01:0000; commands $00..$54
 *   8938/89AF/8709/8790/881F/88AF  vertex transforms (exact arithmetic)
 *   8A4B  projection outcodes and object cull (rendering is on the GPU)
 *   919A  face visibility (camera space determinant, same sign)
 *   8D14/904F  faces, lines and their colours
 *   8B81..8C30, 8BA4, 8C31  group lists, BSP nodes, depth sort
 *   AF81/AFB8/AFED  HUD boxes and bars       D624  particle ageing
 *   A8A6  starfield (negative $019E): 120 stars, respawn generator
 *   8D14/904F  textured faces: texture $03:8918, (u, v) sets $03:8A3E
 *   CCA8  billboards: a square of texture scaled to its projected size
 * Not translated (fallback): D76B lines, objects with flags $10 or $40,
 * face mode $48 and shaded faces ($42 = $FFFE). Textured faces and
 * billboards fall back too when the textures are not on the DS
 * (g3_textures) or their texels cross a row of the texture sheet. */
#ifndef STARFOXDS_GPU3D_H
#define STARFOXDS_GPU3D_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "snesrecomp/gsu.h"

/* One scene must fit the ARM9 heap budget. The largest scene of the
 * Corneria replay has 729 vertices and 258 primitives (567 and 196 in
 * the flight window); a larger one falls back to the GSU program. */
enum {
    G3_MAX_VERTS = 768,
    G3_MAX_PRIMS = 272,
    G3_SHAPE_VERTS = 128,
};

/* Primitive kinds. Camera vertices are the GSU's translated camera space
 * (x right, y down, z forward, focal length 256). Screen vertices are
 * picture pixels (0..223, 0..191).
 *
 * Textures: banks $12 and $13 hold every texel of the GSU's textures, two
 * per byte. Each bank and nibble is one sheet of 256 x 128 texels (row =
 * (address - $8000) >> 8, column = address & $FF): sheet 2 (bank & 1) +
 * (high nibble). Texel 0 is transparent. A textured primitive's color is
 * its sheet.
 *   G3_TEXPOLY (camera): count positions, then count (s, t, 0) sheet
 *              texel coordinates of the same corners.
 *   G3_SPRITE  (screen): (left, top, size) of the square on the picture,
 *              then (s, t, width) of the square of texels it shows. */
enum { G3_POLY = 0, G3_LINE = 1, G3_RECT = 2, G3_DOT = 3, G3_TEXPOLY = 4, G3_SPRITE = 5 };
enum { G3_SHEET_W = 256, G3_SHEET_H = 128, G3_SHEETS = 4, G3_SHEET_BANK = 0x12 };
enum { G3_CAMERA = 0, G3_SCREEN = 1 };

typedef struct {
    int16_t x, y, z;
} G3Vert;

typedef struct {
    uint16_t first;
    uint8_t count, color;  /* color: COLR byte, two nibbles when dithered */
    uint8_t kind, space;
    uint8_t dither, pad;
} G3Prim;

/* Why a launch fell back to the GSU program. */
enum {
    G3_FAIL_DOTS = 1u << 0, G3_FAIL_D76B = 1u << 1, G3_FAIL_FLAGS = 1u << 2,
    G3_FAIL_MODE48 = 1u << 3, G3_FAIL_TEXTURE = 1u << 4, G3_FAIL_BILLBOARD = 1u << 5,
    G3_FAIL_COMMAND = 1u << 6, G3_FAIL_STACK = 1u << 7, G3_FAIL_FULL = 1u << 8,
    G3_FAIL_COLOUR = 1u << 9, G3_FAIL_RAM = 1u << 10,
    G3_FAIL_SCREEN = 1u << 11,  /* set by the caller: no picture layer to replace */
};

typedef struct {
    G3Vert vert[G3_MAX_VERTS];
    G3Prim prim[G3_MAX_PRIMS];
    unsigned verts, prims;
    int16_t cx, cy;
    uint32_t fail;
    /* Scene size, for the duration model and the report. */
    unsigned objects, shapes, vertices, faces, hidden, lines, dots, rects;
    unsigned culled, billboards, textured;
    /* Billboards and textured faces in the picture (the rest are culled). */
    unsigned sprites, texfaces;
    /* Screen pixels and rows covered by polygons (overlaps counted). */
    unsigned area, rows;
    uint16_t texture;
    /* Side effects for gpu3d_commit. */
    bool clear_right, dots_ran, hud_ran, particles, stars_ran, stars_moved;
    uint16_t dot_x, dot_y, dot_z, star_seed;
    uint16_t star[120][3];
} G3Scene;

typedef struct {
    const SrGsu *g;
    const uint8_t *ram;
    G3Scene *s;
    /* Per object, as the GSU keeps them in RAM. */
    uint16_t w54, w4a, w4c, w52, w4e, w46, w44, w48, w1c, lod16, lod18;
    int16_t tx, ty, tz;
    unsigned scale;
    int16_t C[9];
    int8_t Ch[9];
    int8_t f4, f6, f8;
    bool pass1;
    /* Shape state. */
    int16_t vx[G3_SHAPE_VERTS], vy[G3_SHAPE_VERTS], vz[G3_SHAPE_VERTS];
    G3Vert cam[G3_SHAPE_VERTS];  /* translated (camera space) */
    unsigned nv;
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
 * Without them a launch with a textured face or a billboard in the
 * picture falls back to the GSU program. */
static bool g3_textures;

/* Return addresses the shape interpreter pushes on the R10 stack. */
enum {
    G3_RET_END = 1, G3_RET_GROUPS = 2, G3_RET_GROUP_NEXT = 3,
    G3_RET_BSP_BACK = 4, G3_RET_BSP_FRONT = 5, G3_RET_SORT = 6, G3_DATA = 0
};

/* ROM bytes through a direct-mapped cache of short lines: one block
 * copy per line instead of a reader call per byte. ROM never changes,
 * so lines stay valid across launches. A tag of 0 is empty. */
#ifndef G3_ROM_LINES
#define G3_ROM_LINES 32
#endif
#ifndef G3_ROM_SHIFT
#define G3_ROM_SHIFT 5
#endif
static struct {
    uint32_t tag[G3_ROM_LINES];
    uint8_t line[G3_ROM_LINES][1u << G3_ROM_SHIFT];
} g3_rom;

static __attribute__((noinline)) void g3_rom_fill(const SrGsu *g, unsigned set, uint32_t p)
{
    const uint32_t size = 1u << G3_ROM_SHIFT, base = p & ~(size - 1u);
#if defined(G3_ROM_COPY)
    G3_ROM_COPY(base, g3_rom.line[set], size);
#else
    for (unsigned i = 0; i < size; ++i) g3_rom.line[set][i] = g->read(g->context, base + i);
#endif
    g3_rom.tag[set] = (p >> G3_ROM_SHIFT) + 1u;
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

static inline uint8_t g3_rb(const G3Ctx *c, unsigned bank, uint16_t a)
{
    bank &= 0x7f;
    const uint32_t p = (bank < 0x40 ? bank * 32768u + (a & 32767u) : bank * 65536u + a) &
                       (c->g->program->rom_size - 1u);
    const unsigned set = (p >> G3_ROM_SHIFT) & (G3_ROM_LINES - 1u);
    if (g3_rom.tag[set] != (p >> G3_ROM_SHIFT) + 1u) g3_rom_fill(c->g, set, p);
    return g3_rom.line[set][p & ((1u << G3_ROM_SHIFT) - 1u)];
}

static inline uint16_t g3_rw(const G3Ctx *c, unsigned bank, uint16_t a)
{
    return (uint16_t)(g3_rb(c, bank, a) | g3_rb(c, bank, (uint16_t)(a + 1)) << 8);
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

static G3Prim *g3_prim(G3Ctx *c, unsigned kind, unsigned space, unsigned count, uint8_t color)
{
    G3Scene *s = c->s;
    if (s->prims >= G3_MAX_PRIMS || s->verts + count > G3_MAX_VERTS) {
        s->fail |= G3_FAIL_FULL;
        return NULL;
    }
    G3Prim *p = &s->prim[s->prims++];
    p->first = (uint16_t)s->verts;
    p->count = (uint8_t)count;
    p->color = color;
    p->kind = (uint8_t)kind;
    p->space = (uint8_t)space;
    p->dither = 0;
    p->pad = 0;
    s->verts += count;
    return p;
}

/* Screen rectangle x..x+w-1, y..y+h-1 in picture pixels. */
static void g3_rect(G3Ctx *c, int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0 || !(color & 15)) return;
    G3Prim *p = g3_prim(c, G3_RECT, G3_SCREEN, 2, color);
    if (!p) return;
    G3Vert *v = &c->s->vert[p->first];
    v[0] = (G3Vert){(int16_t)x, (int16_t)y, 0};
    v[1] = (G3Vert){(int16_t)(x + w), (int16_t)(y + h), 0};
    ++c->s->rects;
}

/* One or two picture pixels at (x, y), (x, y + 1): one vertex, z = h. */
static void g3_dot(G3Ctx *c, int x, int y, int h, uint8_t color)
{
    if (!(color & 15)) return;
    G3Prim *p = g3_prim(c, G3_DOT, G3_SCREEN, 1, color);
    if (!p) return;
    c->s->vert[p->first] = (G3Vert){(int16_t)x, (int16_t)y, (int16_t)h};
}

/* $B06C: outline of w x h at (x, y). */
static void g3_outline(G3Ctx *c, int x, int y, int w, int h, uint8_t color)
{
    g3_rect(c, x, y, w, 1, color);
    for (int r = 1; r + 1 < h; ++r) {
        g3_rect(c, x, y + r, 1, 1, color);
        g3_rect(c, x + w - 1, y + r, 1, 1, color);
    }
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
    for (unsigned i = 0; i < 9; ++i) c->Ch[i] = (int8_t)((uint16_t)c->C[i] >> 8);
}

/* ---- Vertices -------------------------------------------------------- */

static inline int16_t g3_fast(int8_t a, int8_t b, int8_t cc, int x, int y, int z, int m)
{
    uint16_t s = (uint16_t)(a * x + b * y + cc * z);
    s = (uint16_t)(s * 2u);
    return (int16_t)(g3_s8(s >> 8) * m);
}

static inline int16_t g3_slow(int16_t a, int16_t b, int16_t cc, int x, int y, int z)
{
    const uint32_t s = (uint32_t)((int32_t)a * x + (int32_t)b * y + (int32_t)cc * z);
    return (int16_t)(uint16_t)(s >> 15);
}

static bool g3_vertex(G3Ctx *c, int16_t x, int16_t y, int16_t z)
{
    if (c->nv >= G3_SHAPE_VERTS) {
        c->s->fail |= G3_FAIL_FULL;
        return false;
    }
    c->vx[c->nv] = x;
    c->vy[c->nv] = y;
    c->vz[c->nv] = z;
    ++c->nv;
    return true;
}

/* $8938 (scale < 3, high bytes of the matrix) and $881F (scale >= 3). */
static uint16_t g3_v8(G3Ctx *c, uint16_t r14, bool mirrored)
{
    const unsigned bank = c->w1c;
    unsigned n = g3_rb(c, bank, r14++);
    const int m = g3_s8(c->scale < 8 ? 1u << c->scale : 0u);
    for (unsigned i = 0; i < n; ++i) {
        const int x = g3_s8(g3_rb(c, bank, r14)), y = g3_s8(g3_rb(c, bank, (uint16_t)(r14 + 1)));
        const int z = g3_s8(g3_rb(c, bank, (uint16_t)(r14 + 2)));
        r14 = (uint16_t)(r14 + 3);
        if (c->scale < 3) {
            const int8_t *h = c->Ch;
            if (!mirrored) {
                g3_vertex(c, g3_fast(h[0], h[3], h[6], x, y, z, m),
                          g3_fast(h[1], h[4], h[7], x, y, z, m),
                          g3_fast(h[2], h[5], h[8], x, y, z, m));
            } else {
                /* $89AF: B + A, then B - A, with 16 bit sums. */
                int16_t a[3], b[3];
                for (unsigned k = 0; k < 3; ++k) {
                    a[k] = (int16_t)(h[k] * x);
                    b[k] = (int16_t)(h[3 + k] * y + h[6 + k] * z);
                }
                int16_t p[3], q[3];
                for (unsigned k = 0; k < 3; ++k) {
                    uint16_t s = (uint16_t)((uint16_t)(b[k] + a[k]) * 2u);
                    p[k] = (int16_t)(g3_s8(s >> 8) * m);
                    s = (uint16_t)((uint16_t)(b[k] - a[k]) * 2u);
                    q[k] = (int16_t)(g3_s8(s >> 8) * m);
                }
                g3_vertex(c, p[0], p[1], p[2]);
                g3_vertex(c, q[0], q[1], q[2]);
            }
        } else {
            const int xs = (int16_t)(x * m), ys = (int16_t)(y * m), zs = (int16_t)(z * m);
            const int16_t *C = c->C;
            if (!mirrored) {
                g3_vertex(c, g3_slow(C[0], C[3], C[6], xs, ys, zs),
                          g3_slow(C[1], C[4], C[7], xs, ys, zs),
                          g3_slow(C[2], C[5], C[8], xs, ys, zs));
            } else {
                /* $88AF: the same 32 bit sums, B + A and B - A. */
                int16_t p[3], q[3];
                for (unsigned k = 0; k < 3; ++k) {
                    const int32_t a = (int32_t)C[k] * xs;
                    const int32_t b = (int32_t)C[3 + k] * ys + (int32_t)C[6 + k] * zs;
                    p[k] = (int16_t)(uint16_t)((uint32_t)(b + a) >> 15);
                    q[k] = (int16_t)(uint16_t)((uint32_t)(b - a) >> 15);
                }
                g3_vertex(c, p[0], p[1], p[2]);
                g3_vertex(c, q[0], q[1], q[2]);
            }
        }
    }
    return r14;
}

/* $8709 and $8790: 16 bit vertices, unscaled. */
static uint16_t g3_v16(G3Ctx *c, uint16_t r14, bool mirrored)
{
    const unsigned bank = c->w1c;
    unsigned n = g3_rb(c, bank, r14++);
    const int16_t *C = c->C;
    for (unsigned i = 0; i < n; ++i) {
        const int16_t x = (int16_t)g3_rw(c, bank, r14), y = (int16_t)g3_rw(c, bank, (uint16_t)(r14 + 2));
        const int16_t z = (int16_t)g3_rw(c, bank, (uint16_t)(r14 + 4));
        r14 = (uint16_t)(r14 + 6);
        if (!mirrored) {
            g3_vertex(c, (int16_t)(g3_fm(x, C[0]) + g3_fm(y, C[3]) + g3_fm(z, C[6])),
                      (int16_t)(g3_fm(x, C[1]) + g3_fm(y, C[4]) + g3_fm(z, C[7])),
                      (int16_t)(g3_fm(x, C[2]) + g3_fm(y, C[5]) + g3_fm(z, C[8])));
        } else {
            int16_t p[3], q[3];
            for (unsigned k = 0; k < 3; ++k) {
                const int16_t a = g3_fm(x, C[k]);
                const int16_t b = (int16_t)(g3_fm(y, C[3 + k]) + g3_fm(z, C[6 + k]));
                p[k] = (int16_t)(b + a);
                q[k] = (int16_t)(b - a);
            }
            g3_vertex(c, p[0], p[1], p[2]);
            g3_vertex(c, q[0], q[1], q[2]);
        }
    }
    return r14;
}

/* $8A4B: the GSU's clip code for one translated vertex. */
static unsigned g3_outcode(const G3Ctx *c, int16_t sx16, int16_t sy16, int16_t sz16,
                           uint16_t limit_x, uint16_t limit_y)
{
    uint16_t x = (uint16_t)sx16, y = (uint16_t)sy16, z = (uint16_t)sz16;
    unsigned code = 0;
    if ((uint16_t)(0x3000 - z) & 0x8000) z = 0x2fff;
    if (!((uint16_t)(0x100 - z) & 0x8000)) {
        if (z & 0x8000) {
            code = 4;
            x = (uint16_t)-x;
            y = (uint16_t)-y;
            z = (uint16_t)-z;
        }
        z = (uint16_t)(z << 4);
        if (!(x & 0x8000)) {
            if ((uint16_t)(0x400 - x) & 0x8000) x = 0x400;
        } else if (!((uint16_t)(0xfc00 - x) & 0x8000)) {
            x = 0xfc00;
        }
        if (!(y & 0x8000)) {
            if ((uint16_t)(0x400 - y) & 0x8000) y = 0x400;
        } else if (!((uint16_t)(0xfc00 - y) & 0x8000)) {
            y = 0xfc00;
        }
        x = (uint16_t)(x << 4);
        y = (uint16_t)(y << 4);
    }
    z &= 0xfffe;
    const int16_t r = (int16_t)g3_rw(c, 0x14, (uint16_t)(0x896c + z));
    x = (uint16_t)(g3_fm((int16_t)x, r) + c->s->cx);
    y = (uint16_t)(g3_fm((int16_t)y, r) + c->s->cy);
    if (x & 0x8000) code += 1;
    else if (!((uint16_t)(x - limit_x) & 0x8000)) code += 2;
    code *= 4;
    if (y & 0x8000) code += 1;
    else if (!((uint16_t)(y - limit_y) & 0x8000)) code += 2;
    return code;
}

/* Translate, then cull the object when every vertex shares a code bit. */
static bool g3_project(G3Ctx *c)
{
    G3Scene *s = c->s;
    const uint16_t lx = g3_w(c, 0x3a), ly = g3_w(c, 0x3e);
    unsigned all = 0x1f;
    for (unsigned i = 0; i < c->nv; ++i) {
        const int16_t x = (int16_t)(c->vx[i] + c->tx), y = (int16_t)(c->vy[i] + c->ty);
        const int16_t z = (int16_t)(c->vz[i] + c->tz);
        all &= g3_outcode(c, x, y, z, lx, ly);
        c->cam[i] = (G3Vert){x, y, z};
    }
    if (all) {
        ++s->culled;
        return false;
    }
    s->vertices += c->nv;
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

/* $9076 for colour index `index`. base is the face record (its normal
 * lights the face). Returns false for paths the prototype does not
 * translate. */
static bool g3_colour_index(G3Ctx *c, unsigned index, uint16_t base, G3Colour *out)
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
        const int nx = g3_s8(g3_rb(c, c->w1c, (uint16_t)(base + 1)));
        const int ny = g3_s8(g3_rb(c, c->w1c, (uint16_t)(base + 2)));
        const int nz = g3_s8(g3_rb(c, c->w1c, (uint16_t)(base + 3)));
        uint16_t light = (uint16_t)(nx * c->f4 + ny * c->f6 + nz * c->f8);
        light = (uint16_t)((int16_t)light >> 2);
        int shade = g3_s8(light >> 8);
        if (shade < 6) shade = 6;
        else if (shade >= 16) shade = 15;
        out->flat = g3_rb(c, 3, (uint16_t)(p + shade - 6));
    }
    return true;
}

/* $904F: the colour of the face record at base. */
static bool g3_colour(G3Ctx *c, uint16_t base, G3Colour *out)
{
    if ((c->w54 & 0x3000) == 0x2000) {
        out->kind = G3_FLAT;
        out->flat = 9;
        return true;
    }
    return g3_colour_index(c, g3_rb(c, c->w1c, base), base, out);
}

/* Clip code bit $10 of $8A4B: the vertex is behind the eye. */
static inline bool g3_behind(int16_t z16)
{
    const uint16_t z = (uint16_t)z16;
    if ((uint16_t)(0x3000 - z) & 0x8000) return false;  /* clamped to $2FFF */
    return !((uint16_t)(0x100 - z) & 0x8000) && (z & 0x8000);
}

/* $8D14 with $42 = $FFFF: one (u, v) pair per corner from $82. The GSU
 * leaves out a textured face with a corner behind the eye ($8E56). */
static bool g3_texface(G3Ctx *c, uint16_t rec, unsigned count, const G3Colour *col)
{
    G3Scene *s = c->s;
    const unsigned bank = c->w1c;
    ++s->textured;
    if (col->kind != G3_TEXTURE || count < 3 || count > 16) {
        G3_TEX_NOTE(c, "face-unsupported", col, (int)count, 0);
        s->fail |= G3_FAIL_TEXTURE;
        return false;
    }
    uint8_t k[16], u[16], v[16];
    unsigned umax = 0, vmax = 0;
    bool behind = false;
    for (unsigned i = 0; i < count; ++i) {
        k[i] = g3_rb(c, bank, (uint16_t)(rec + 6 + i));
        if (k[i] >= c->nv) {
            s->fail |= G3_FAIL_COMMAND;
            return false;
        }
        behind |= g3_behind(c->cam[k[i]].z);
        u[i] = g3_rb(c, 3, (uint16_t)(col->uv + 2u * i));
        v[i] = g3_rb(c, 3, (uint16_t)(col->uv + 2u * i + 1u));
        if (u[i] > umax) umax = u[i];
        if (v[i] > vmax) vmax = v[i];
    }
    if (behind) {
        G3_TEX_NOTE(c, "face-behind", col, (int)count, 0);
        return true;
    }
    /* Corners inside the masks need no masking in between. A texel past
     * the sheet's right edge is on the next row for the GSU. */
    if (!g3_textures || col->sheet >= G3_SHEETS || (umax & ~(unsigned)col->mu) ||
        (vmax & ~(unsigned)col->mv) || col->s0 + umax >= G3_SHEET_W) {
        G3_TEX_NOTE(c, "face-fallback", col, (int)umax, (int)vmax);
        s->fail |= G3_FAIL_TEXTURE;
        return false;
    }
    G3Prim *p = g3_prim(c, G3_TEXPOLY, G3_CAMERA, 2 * count, col->sheet);
    if (!p) return false;
    p->count = (uint8_t)count;
    for (unsigned i = 0; i < count; ++i) {
        s->vert[p->first + i] = c->cam[k[i]];
        s->vert[p->first + count + i] =
            (G3Vert){(int16_t)(col->s0 + u[i]), (int16_t)(col->t0 + v[i]), 0};
    }
    ++s->texfaces;
    G3_TEX_NOTE(c, "face", col, (int)umax, (int)vmax);
    return true;
}

/* $8D14: returns the stream position for the next dispatch, or 0 to return. */
static uint16_t g3_faces(G3Ctx *c, uint16_t r14, bool *ret)
{
    const unsigned bank = c->w1c;
    G3Scene *s = c->s;
    *ret = false;
    for (;;) {
        const uint16_t rec = r14;
        const uint8_t h = g3_rb(c, bank, rec);
        if (h & 0x80) {
            if (h == 0xff) {
                *ret = true;
                return (uint16_t)(rec + 1);
            }
            return (uint16_t)(rec + 1);  /* the next byte is a command */
        }
        const unsigned count = h & 0x3f;
        if (count != 2) {
            const uint8_t idx = g3_rb(c, bank, (uint16_t)(rec + 1));
            if (!(c->vis[idx] & 0x80)) {
                if (c->w48) {
                    s->fail |= G3_FAIL_MODE48;
                    return 0;
                }
                ++s->hidden;
                r14 = (uint16_t)(rec + 6 + count);
                continue;
            }
        }
        G3Colour col;
        if (!g3_colour(c, (uint16_t)(rec + 2), &col)) return 0;
        if (c->w48) {
            s->fail |= G3_FAIL_MODE48;
            return 0;
        }
        r14 = (uint16_t)(rec + 6 + count);
        if (col.kind != G3_FLAT) {
            if (!g3_texface(c, rec, count, &col)) return 0;
            continue;
        }
        const uint8_t colour = col.flat;
        if (!(colour & 15) || count < 2) continue;  /* PLOT skips a zero low nibble */
        if (count > 16) {
            s->fail |= G3_FAIL_FULL;
            return 0;
        }
        G3Prim *p = g3_prim(c, count == 2 ? G3_LINE : G3_POLY, G3_CAMERA, count, colour);
        if (!p) return 0;
        p->dither = 1;
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t k = g3_rb(c, bank, (uint16_t)(rec + 6 + i));
            if (k >= c->nv) {
                s->fail |= G3_FAIL_COMMAND;
                return 0;
            }
            s->vert[p->first + i] = c->cam[k];
        }
        if (count == 2) ++s->lines;
        else ++s->faces;
    }
}

/* $919A: face visibility from three vertices. The GSU tests the screen
 * cross product; for vertices in front of the eye its sign equals the
 * sign of det(v0, v1, v2) in camera space, which also holds behind it. */
static uint16_t g3_visibility(G3Ctx *c, uint16_t r14)
{
    const unsigned bank = c->w1c;
    unsigned n = g3_rb(c, bank, r14++);
    for (unsigned i = 0; i < n; ++i) {
        const uint8_t a = g3_rb(c, bank, r14), b = g3_rb(c, bank, (uint16_t)(r14 + 1));
        const uint8_t d = g3_rb(c, bank, (uint16_t)(r14 + 2));
        r14 = (uint16_t)(r14 + 3);
        if (a >= c->nv || b >= c->nv || d >= c->nv) {
            c->s->fail |= G3_FAIL_COMMAND;
            return r14;
        }
        const G3Vert *p = &c->cam[a], *q = &c->cam[b], *r = &c->cam[d];
        const int64_t cx = (int64_t)q->y * r->z - (int64_t)q->z * r->y;
        const int64_t cy = (int64_t)q->z * r->x - (int64_t)q->x * r->z;
        const int64_t cz = (int64_t)q->x * r->y - (int64_t)q->y * r->x;
        const int64_t det = p->x * cx + p->y * cy + p->z * cz;
        c->vis[i & 255] = det < 0 ? 0x80 : 0;
    }
    return r14;
}

/* The command interpreter, from $86E4. */
static void g3_shape(G3Ctx *c, uint16_t start)
{
    const unsigned bank = c->w1c;
    G3Scene *s = c->s;
    uint16_t r14 = start, value;
    uint8_t token;
    unsigned guard = 0;
    c->nv = 0;
    c->sp = 0;
    g3_push(c, 0, G3_RET_END);
    for (;;) {
        if (s->fail || ++guard > 4096) {
            if (guard > 4096) s->fail |= G3_FAIL_COMMAND;
            return;
        }
        const uint8_t cmd = g3_rb(c, bank, r14++);
        switch (cmd) {
        case 0x00: goto ret;
        case 0x04: r14 = g3_v8(c, r14, false); continue;
        case 0x38: r14 = g3_v8(c, r14, true); continue;
        case 0x08: case 0x4c: r14 = g3_v16(c, r14, false); continue;
        case 0x34: r14 = g3_v16(c, r14, true); continue;
        case 0x0c:
            if (!g3_project(c)) goto ret;
            r14 = c->lod18;  /* the face program at ($18) */
            continue;
        case 0x10: {
            /* $8C31: draw the listed sub-programs farthest first. */
            const unsigned n = g3_rb(c, bank, r14++);
            if (!n || n > 32) {
                s->fail |= G3_FAIL_COMMAND;
                return;
            }
            c->sort_n = n;
            c->sort_left = n;
            c->sort_base = (uint16_t)(r14 + n);
            for (unsigned i = 0; i < n; ++i) {
                const uint8_t k = g3_rb(c, bank, r14++);
                c->keys[i] = k < c->nv ? c->vz[k] : 0;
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
            const unsigned n = g3_rb(c, bank, r14++);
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
            const uint16_t w = g3_rw(c, bank, r14);
            r14 = (uint16_t)(r14 + 1 + w);
            continue;
        }
        case 0x28: {
            /* $8BA4 */
            const uint8_t idx = g3_rb(c, bank, r14++);
            if (!(c->vis[idx] & 0x80)) {
                r14 = (uint16_t)(r14 + 2);
                const uint16_t P = r14;
                g3_push(c, P, G3_DATA);
                const uint8_t b = g3_rb(c, bank, P);
                if (!b) {
                    if (!g3_pop(c, G3_DATA, &value, &token)) return;
                    r14 = (uint16_t)(value + 1);
                    continue;
                }
                r14 = (uint16_t)(P + b);
                g3_push(c, 0, G3_RET_BSP_BACK);
                continue;
            }
            const uint16_t w = g3_rw(c, bank, r14);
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
            const uint16_t w = g3_rw(c, bank, r14);
            if (c->p56 >= 32) {
                s->fail |= G3_FAIL_STACK;
                return;
            }
            c->list[c->p56++] = (uint16_t)(w + r14 + 1);
            goto ret;
        }
        case 0x54: {
            const uint8_t idx = g3_rb(c, bank, r14++);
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
            const uint8_t b = g3_rb(c, bank, P);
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
        r14 = g3_rw(c, bank, (uint16_t)(c->sort_base + 2 * best));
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
    ++c->s->shapes;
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
    if (!g3_colour_index(c, g3_b(c, (uint16_t)(node + 27)), 0, &col)) return;
    if (col.kind == G3_FLAT) return;  /* $42 = 0: nothing */
    const unsigned w = col.mu + 1u;
    const uint16_t half = (uint16_t)((n >> 1) + (n & 1u));
    const uint16_t left = (uint16_t)(sx - half), top = (uint16_t)(sy - half);
    if ((uint16_t)(left - (uint16_t)(1u - n)) & 0x8000) return;  /* left of the picture */
    if (!((uint16_t)(left - 0xdf) & 0x8000)) return;               /* right of it */
    if (col.kind != G3_TEXTURE || (int16_t)n < 0 || !g3_textures || col.sheet >= G3_SHEETS ||
        col.s0 + w > G3_SHEET_W) {
        G3_TEX_NOTE(c, "sprite-fallback", &col, (int)(int16_t)n, (int)w);
        s->fail |= G3_FAIL_BILLBOARD;
        return;
    }
    G3Prim *p = g3_prim(c, G3_SPRITE, G3_SCREEN, 2, col.sheet);
    if (!p) return;
    G3Vert *v = &s->vert[p->first];
    v[0] = (G3Vert){(int16_t)left, (int16_t)top, (int16_t)n};
    v[1] = (G3Vert){col.s0, col.t0, (int16_t)w};
    ++s->sprites;
    G3_TEX_NOTE(c, "sprite", &col, (int)n, (int)w);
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
    while (node && !s->fail) {
        if (++guard > 256) {
            s->fail |= G3_FAIL_COMMAND;
            return;
        }
        const uint8_t a20 = g3_b(c, (uint16_t)(node + 4)), a22 = g3_b(c, (uint16_t)(node + 5));
        const uint8_t a24 = g3_b(c, (uint16_t)(node + 6)), flags = g3_b(c, (uint16_t)(node + 7));
        uint16_t hdr = g3_w(c, (uint16_t)(node + 8));
        int16_t x, y, z;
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
            s->fail |= G3_FAIL_FLAGS;
            return;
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
            /* $AEC2: a nonzero ($01A2) low byte draws the shape instead. */
            if (g3_b(c, 0x01a2)) {
                s->fail |= G3_FAIL_BILLBOARD;
                return;
            }
            if (c->lod16) g3_billboard(c, node, hdr);
            if (s->fail) return;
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
            ++s->objects;
            g3_draw(c, a20, a22, a24, depth_cue);
        }
    next:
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
    for (unsigned row = 0; row < 15; ++row) {
        uint16_t x = x0, y = y0, z = z0;
        for (unsigned k = 0; k < 15; ++k, x = (uint16_t)(x + dx), y = (uint16_t)(y + dy),
                      z = (uint16_t)(z + dz)) {
            if (z & 0x8000) continue;
            uint16_t zz = z;
            if ((uint16_t)(0x3000 - zz) & 0x8000) zz = 0x2fff;
            if (!((uint16_t)(0x100 - zz) & 0x8000)) continue;
            const int16_t r = (int16_t)g3_rw(c, 0x14, (uint16_t)(0x896c + (zz & 0xfffe)));
            const uint16_t sx = (uint16_t)(g3_fm((int16_t)x, r) + 0x70);
            if (sx >= 0xe0) continue;
            const uint16_t sy = (uint16_t)(g3_fm((int16_t)y, r) + 0x60);
            if (sy >= 0xc0) continue;
            /* Nearer than $200: a second pixel below. */
            g3_dot(c, sx, sy, z < 0x200 ? 2 : 1, 0x0e);
            ++s->dots;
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
    G3Vert cam[120];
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
                cam[i].z = z;
                cam[i].x = (int16_t)(g3_fm((int16_t)dx, M[0]) + g3_fm((int16_t)dy, M[3]) + g3_fm((int16_t)dz, M[6]));
                cam[i].y = (int16_t)(g3_fm((int16_t)dx, M[1]) + g3_fm((int16_t)dy, M[4]) + g3_fm((int16_t)dz, M[7]));
                if (!keep) cam[i].z = -1;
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
    /* $AA09: project and plot, colour by distance. */
    const uint8_t tint = g3_b(c, 0x1a26);
    for (unsigned i = 0; i < 120; ++i) {
        const G3Vert v = cam[i];
        if (v.z < 0) continue;
        uint16_t z = (uint16_t)v.z;
        if (z > 0x3000) z = 0x2fff;
        if (z < 0x100) continue;
        const int16_t r = (int16_t)g3_rw(c, 0x14, (uint16_t)(0x896c + (z & 0xfffe)));
        const uint16_t sx = (uint16_t)(g3_fm(v.x, r) + s->cx);
        if (sx >= 0xe0) continue;
        const uint16_t sy = (uint16_t)(g3_fm(v.y, r) + s->cy);
        if (sy >= 0xc0) continue;
        unsigned hi = (uint16_t)v.z >> 8;
        if (hi >= 16) hi = 0;
        uint8_t colour;
        if (tint == 0)
            colour = g3_rb(c, 0x14, (uint16_t)(0xbc6c + 16u * ((120u - i) & 3u) + hi));
        else if (tint == 1)
            colour = g3_rb(c, 0x14, (uint16_t)(0xbcac + hi));
        else
            colour = 3;
        g3_dot(c, sx, sy, (uint16_t)v.z < 0x400 ? 2 : 1, colour);
        ++s->dots;
    }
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

static G3P g3_screen(const G3Scene *s, int32_t x, int32_t y, int32_t z)
{
    if (z > 0x2fff) z = 0x2fff;
    int32_t sx = s->cx + x * 256 / z, sy = s->cy + y * 256 / z;
    if (sx < -4096) sx = -4096;
    if (sx > 4096) sx = 4096;
    if (sy < -4096) sy = -4096;
    if (sy > 4096) sy = 4096;
    return (G3P){sx, sy};
}

/* Projected area and height of each polygon, clipped to the picture,
 * as inputs for the duration model. Integer only, for the ARM9. */
static void g3_measure(G3Scene *s)
{
    unsigned area2 = 0, rows = 0;
    for (unsigned k = 0; k < s->prims; ++k) {
        const G3Prim *p = &s->prim[k];
        if (p->kind != G3_POLY || p->count < 3) continue;
        const G3Vert *v = &s->vert[p->first];
        G3P a[48], b[48];
        unsigned n = 0;
        /* In front of the near plane and inside the picture, clipping
         * returns the polygon unchanged: skip it. */
        bool front = true, inside = true;
        for (unsigned i = 0; i < p->count && front; ++i) front = v[i].z >= 16;
        if (front) {
            for (unsigned i = 0; i < p->count; ++i) {
                const G3P q = a[i] = g3_screen(s, v[i].x, v[i].y, v[i].z);
                inside &= q.x >= 0 && q.x <= 224 && q.y >= 0 && q.y <= 192;
            }
            n = p->count;
        }
        if (front && inside) goto measured;
        if (!front) for (unsigned i = 0; i < p->count; ++i) {
            const G3Vert u = v[i], w = v[i + 1 < p->count ? i + 1 : 0];
            const bool iu = u.z >= 16, iw = w.z >= 16;
            if (iu) a[n++] = g3_screen(s, u.x, u.y, u.z);
            if (iu != iw) {
                const int32_t t = 16 - u.z, d = w.z - u.z;
                a[n++] = g3_screen(s, (int32_t)(u.x + (int64_t)(w.x - u.x) * t / d),
                                   (int32_t)(u.y + (int64_t)(w.y - u.y) * t / d), 16);
            }
        }
        n = g3_clip_edge(a, n, b, 0, 0, false);
        n = g3_clip_edge(b, n, a, 0, 224, true);
        n = g3_clip_edge(a, n, b, 1, 0, false);
        n = g3_clip_edge(b, n, a, 1, 192, true);
        if (n < 3) continue;
    measured:;
        int32_t sum = 0, top = a[0].y, bottom = a[0].y;
        for (unsigned i = 0; i < n; ++i) {
            const G3P c = a[i], d = a[i + 1 < n ? i + 1 : 0];
            sum += c.x * d.y - d.x * c.y;
            if (c.y < top) top = c.y;
            if (c.y > bottom) bottom = c.y;
        }
        area2 += (unsigned)(sum < 0 ? -sum : sum);
        rows += (unsigned)(bottom - top);
    }
    s->area = area2 / 2;
    s->rows = rows;
}

/* ---- Entry ------------------------------------------------------------ */

/* Translate one launch of $01:AC1D. ram is the board RAM at launch. */
static bool gpu3d_render(const SrGsu *g, const uint8_t *ram, G3Scene *s)
{
    static G3Ctx ctx;
    G3Ctx *c = &ctx;
    c->g = g;
    c->ram = ram;
    c->s = s;
    s->verts = s->prims = 0;
    s->fail = 0;
    s->objects = s->shapes = s->vertices = s->faces = s->hidden = 0;
    s->lines = s->dots = s->rects = s->culled = s->billboards = s->textured = 0;
    s->sprites = s->texfaces = 0;
    s->texture = 0;
    s->clear_right = s->dots_ran = s->hud_ran = s->particles = false;
    s->stars_ran = s->stars_moved = false;
    s->cx = (int16_t)g3_w(c, 0x34);
    s->cy = (int16_t)g3_w(c, 0x36);
    memcpy(c->vis, ram + 0x0e72, sizeof c->vis);
    if (g->ram_size != 32768) {
        s->fail |= G3_FAIL_RAM;
        return false;
    }
    s->clear_right = g3_b(c, 0x01b2) != 0;
    const uint16_t trail = g3_w(c, 0x019e);
    if (trail & 0x8000) g3_stars(c);
    else if (trail) g3_dots(c);
    if (g3_w(c, 0x01a0) & 8) {
        c->pass1 = true;
        g3_objects(c);
    }
    c->pass1 = false;
    if (!s->fail) g3_objects(c);
    if (g3_b(c, 0x021c)) g3_hud(c);
    if (g3_w(c, 0x2b22) & 0x8000) s->fail |= G3_FAIL_D76B;
    s->particles = g3_w(c, 0x1a28) != 0;
    if (!s->fail) g3_measure(s);
    return !s->fail;
}

/* Guest visible side effects of the translated launch, in RAM. */
static void gpu3d_commit(SrGsu *g, const G3Scene *s)
{
    uint8_t *ram = g->ram;
#define G3_STW(a, v) (ram[(a)] = (uint8_t)(v), ram[(a) + 1] = (uint8_t)((v) >> 8))
    if (s->clear_right) memset(ram + 0x5600, 0, 0x2a00);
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
