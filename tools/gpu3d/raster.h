/* Host-only reference rasterizer for a G3Scene (port/gpu3d.h). Draws the
 * primitives in order into a 224x192 picture of colour indices with the
 * GSU's projection (focal length 256, z clamped to $2FFF) and its dither,
 * so the result can sit next to the Super FX picture. Not exact: it
 * clips at the near plane instead of using the GSU's clipper. Textured
 * primitives sample the sheets like the DS: nearest texel at the pixel
 * centre, perspective correct, texel 0 transparent (g3r_load first). */
#ifndef STARFOXDS_GPU3D_RASTER_H
#define STARFOXDS_GPU3D_RASTER_H

#include <math.h>
#include "gpu3d.h"

enum { G3R_W = 224, G3R_H = 192 };

static uint8_t g3r_sheet[G3_SHEETS][G3_SHEET_H][G3_SHEET_W];

/* The texture sheets from the ROM, as the DS decodes them at boot. */
static bool g3r_load(const SrGsu *g)
{
    uint32_t low[32], high[32];
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned row = 0; row < G3_SHEET_H; ++row) {
            if (!g3_sheet_row(g, bank, row, low, high)) return false;
            for (unsigned x = 0; x < G3_SHEET_W; ++x) {
                g3r_sheet[2 * bank][row][x] = (uint8_t)(low[x / 8] >> (4 * (x & 7)) & 15u);
                g3r_sheet[2 * bank + 1][row][x] = (uint8_t)(high[x / 8] >> (4 * (x & 7)) & 15u);
            }
        }
    return true;
}

/* Nearest texel; t wraps like the GSU's bank, s clamps like the DS. */
static uint8_t g3r_texel(unsigned sheet, double s, double t)
{
    int x = (int)floor(s), y = (int)floor(t);
    if (x < 0) x = 0;
    if (x >= G3_SHEET_W) x = G3_SHEET_W - 1;
    return g3r_sheet[sheet & 3][(unsigned)y & (G3_SHEET_H - 1)][x];
}

static void g3r_plot(uint8_t *pic, int x, int y, uint8_t color, bool dither)
{
    if (x < 0 || y < 0 || x >= G3R_W || y >= G3R_H) return;
    uint8_t v = color & 15;
    if (dither && ((x ^ y) & 1)) v = color >> 4;
    pic[y * G3R_W + x] = v;
}

typedef struct { double x, y, z; } G3RPoint;

static void g3r_screen(const G3Scene *s, G3RPoint p, double *sx, double *sy)
{
    const double z = p.z > 0x2fff ? 0x2fff : p.z;
    *sx = s->cx + p.x * 256.0 / z;
    *sy = s->cy + p.y * 256.0 / z;
}

static unsigned g3r_clip(const G3RPoint *in, unsigned n, G3RPoint *out, double near)
{
    unsigned m = 0;
    for (unsigned i = 0; i < n; ++i) {
        const G3RPoint a = in[i], b = in[(i + 1) % n];
        const bool ia = a.z >= near, ib = b.z >= near;
        if (ia) out[m++] = a;
        if (ia != ib) {
            const double t = (near - a.z) / (b.z - a.z);
            out[m++] = (G3RPoint){a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), near};
        }
    }
    return m;
}

static void g3r_fill(uint8_t *pic, const double *x, const double *y, unsigned n, uint8_t color,
                     bool dither)
{
    double top = 1e9, bottom = -1e9;
    for (unsigned i = 0; i < n; ++i) {
        if (y[i] < top) top = y[i];
        if (y[i] > bottom) bottom = y[i];
    }
    int y0 = (int)ceil(top - 0.5), y1 = (int)floor(bottom - 0.5);
    if (y0 < 0) y0 = 0;
    if (y1 >= G3R_H) y1 = G3R_H - 1;
    for (int row = y0; row <= y1; ++row) {
        const double cy = row + 0.5;
        double lo = 1e9, hi = -1e9;
        for (unsigned i = 0; i < n; ++i) {
            const unsigned j = (i + 1) % n;
            const double ya = y[i], yb = y[j];
            if ((cy < ya) == (cy < yb)) continue;
            const double t = (cy - ya) / (yb - ya);
            const double cx = x[i] + t * (x[j] - x[i]);
            if (cx < lo) lo = cx;
            if (cx > hi) hi = cx;
        }
        if (lo > hi) continue;
        int a = (int)ceil(lo - 0.5), b = (int)floor(hi - 0.5);
        if (a < 0) a = 0;
        if (b >= G3R_W) b = G3R_W - 1;
        for (int col = a; col <= b; ++col) g3r_plot(pic, col, row, color, dither);
    }
}

static void g3r_line(uint8_t *pic, double xa, double ya, double xb, double yb, uint8_t color,
                     bool dither)
{
    const double dx = xb - xa, dy = yb - ya;
    const double len = fmax(fabs(dx), fabs(dy));
    const int steps = len > 4096 ? 4096 : (int)ceil(len);
    for (int i = 0; i <= steps; ++i) {
        const double t = steps ? (double)i / steps : 0;
        g3r_plot(pic, (int)floor(xa + t * dx), (int)floor(ya + t * dy), color, dither);
    }
}

typedef struct { double x, y, z, s, t; } G3RTex;

/* One triangle in screen space; s and t interpolate over 1/z. */
static void g3r_textri(uint8_t *pic, const double *x, const double *y, const double *iz,
                       const double *s, const double *t, unsigned sheet)
{
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabs(area) < 1e-9) return;
    double lo = fmin(x[0], fmin(x[1], x[2])), hi = fmax(x[0], fmax(x[1], x[2]));
    double top = fmin(y[0], fmin(y[1], y[2])), bottom = fmax(y[0], fmax(y[1], y[2]));
    int x0 = (int)floor(lo), x1 = (int)ceil(hi), y0 = (int)floor(top), y1 = (int)ceil(bottom);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= G3R_W) x1 = G3R_W - 1;
    if (y1 >= G3R_H) y1 = G3R_H - 1;
    for (int row = y0; row <= y1; ++row)
        for (int col = x0; col <= x1; ++col) {
            const double px = col + 0.5, py = row + 0.5;
            const double w0 = ((x[1] - px) * (y[2] - py) - (x[2] - px) * (y[1] - py)) / area;
            const double w1 = ((x[2] - px) * (y[0] - py) - (x[0] - px) * (y[2] - py)) / area;
            const double w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            const double q = w0 * iz[0] + w1 * iz[1] + w2 * iz[2];
            const double u = (w0 * s[0] * iz[0] + w1 * s[1] * iz[1] + w2 * s[2] * iz[2]) / q;
            const double v = (w0 * t[0] * iz[0] + w1 * t[1] * iz[1] + w2 * t[2] * iz[2]) / q;
            const uint8_t texel = g3r_texel(sheet, u, v);
            if (texel) pic[row * G3R_W + col] = texel;
        }
}

static void g3r_texpoly(const G3Scene *s, const G3Prim *p, uint8_t *pic)
{
    const G3Vert *v = &s->vert[p->first], *tc = v + p->count;
    G3RTex in[16], out[40];
    unsigned n = 0;
    for (unsigned i = 0; i < p->count; ++i)
        in[i] = (G3RTex){v[i].x, v[i].y, v[i].z, tc[i].x, tc[i].y};
    const double near = 16;
    for (unsigned i = 0; i < p->count; ++i) {
        const G3RTex a = in[i], b = in[(i + 1) % p->count];
        const bool ia = a.z >= near, ib = b.z >= near;
        if (ia) out[n++] = a;
        if (ia != ib) {
            const double f = (near - a.z) / (b.z - a.z);
            out[n++] = (G3RTex){a.x + f * (b.x - a.x), a.y + f * (b.y - a.y), near,
                                a.s + f * (b.s - a.s), a.t + f * (b.t - a.t)};
        }
    }
    if (n < 3) return;
    double x[40], y[40], iz[40];
    for (unsigned i = 0; i < n; ++i) {
        g3r_screen(s, (G3RPoint){out[i].x, out[i].y, out[i].z}, &x[i], &y[i]);
        iz[i] = 1.0 / (out[i].z > 0x2fff ? 0x2fff : out[i].z);
    }
    for (unsigned i = 2; i < n; ++i) {
        const unsigned k[3] = {0, i - 1, i};
        double tx[3], ty[3], tz[3], ts[3], tt[3];
        for (unsigned j = 0; j < 3; ++j) {
            tx[j] = x[k[j]];
            ty[j] = y[k[j]];
            tz[j] = iz[k[j]];
            ts[j] = out[k[j]].s;
            tt[j] = out[k[j]].t;
        }
        g3r_textri(pic, tx, ty, tz, ts, tt, p->color);
    }
}

/* G3_SPRITE: texel (s + (i + 0.5) w / size, ...) at picture pixel (left + i, ...). */
static void g3r_sprite(const G3Scene *s, const G3Prim *p, uint8_t *pic)
{
    const G3Vert a = s->vert[p->first], t = s->vert[p->first + 1];
    for (int j = 0; j < a.z; ++j)
        for (int i = 0; i < a.z; ++i) {
            const int x = a.x + i, y = a.y + j;
            if (x < 0 || y < 0 || x >= G3R_W || y >= G3R_H) continue;
            const uint8_t texel = g3r_texel(p->color, t.x + (i + 0.5) * t.z / a.z, t.y + (j + 0.5) * t.z / a.z);
            if (texel) pic[y * G3R_W + x] = texel;
        }
}

static void g3r_draw(const G3Scene *s, uint8_t *pic)
{
    memset(pic, 0, G3R_W * G3R_H);
    for (unsigned k = 0; k < s->prims; ++k) {
        const G3Prim *p = &s->prim[k];
        const G3Vert *v = &s->vert[p->first];
        if (p->kind == G3_DOT) {
            for (int h = 0; h < v[0].z; ++h) g3r_plot(pic, v[0].x, v[0].y + h, p->color, p->dither);
            continue;
        }
        if (p->kind == G3_TEXPOLY) {
            g3r_texpoly(s, p, pic);
            continue;
        }
        if (p->kind == G3_SPRITE) {
            g3r_sprite(s, p, pic);
            continue;
        }
        if (p->kind == G3_RECT) {
            for (int y = v[0].y; y < v[1].y; ++y)
                for (int x = v[0].x; x < v[1].x; ++x) g3r_plot(pic, x, y, p->color, p->dither);
            continue;
        }
        G3RPoint in[20], out[40];
        for (unsigned i = 0; i < p->count; ++i) in[i] = (G3RPoint){v[i].x, v[i].y, v[i].z};
        double x[40], y[40];
        if (p->kind == G3_LINE) {
            G3RPoint a = in[0], b = in[1];
            const double near = 16;
            if (a.z < near && b.z < near) continue;
            if (a.z < near || b.z < near) {
                const double t = (near - a.z) / (b.z - a.z);
                const G3RPoint m = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), near};
                if (a.z < near) a = m;
                else b = m;
            }
            g3r_screen(s, a, &x[0], &y[0]);
            g3r_screen(s, b, &x[1], &y[1]);
            g3r_line(pic, x[0], y[0], x[1], y[1], p->color, p->dither);
            continue;
        }
        const unsigned n = g3r_clip(in, p->count, out, 16);
        if (n < 3) continue;
        for (unsigned i = 0; i < n; ++i) g3r_screen(s, out[i], &x[i], &y[i]);
        g3r_fill(pic, x, y, n, p->color, p->dither);
    }
}

#endif
