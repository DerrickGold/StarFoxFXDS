#pragma once

/* Native planets and pictures of the campaign map (with GPU3D=1). Three
 * Super FX programs draw them into the 8bpp map picture, one per launch:
 *
 *   $01:B807  a round planet: a lit, turning, textured ball of any radius,
 *             on the map and in the zoom before a level
 *   $01:CC59  the zoom into a stop that is not round (asteroids, sectors):
 *             a 32x32 picture scaled to any size
 *   $01:CBF6  the same 32x32 pictures on the map, unscaled
 *
 * They leave the original's picture, pixel for pixel, and its work fields
 * in board RAM, except the ball's tables for each row ($05C2, $0982 and
 * $0B52), which every launch fills before it reads them. The instruction
 * count for the clock is an estimate. tools/gpu3d/planet.sh compares all of
 * this with the original programs. */

enum {
    SF_BALL_LAUNCH = 0x01b807, SF_ICON_LAUNCH = 0x01cbf6, SF_SCALE_LAUNCH = 0x01cc59,
    SF_MAP_PICTURES = 0x8918,  /* bank 3: address and bank by picture number */
    SF_BALL_ARC = 0xbbf6,      /* bank 1: how far a texture row bends, 8.8, by |u| / 16 */
    SF_BALL_RECIP = 0x9647,    /* bank 0: 7FFF / n */
    SF_BALL_ARCS = 2049, SF_BALL_MAX = 127, SF_ICON = 32,
};

static struct {
    uint32_t key;             /* what texels holds */
    uint8_t texels[32 * 64];  /* color nibbles: a ball's 32x64 texture or a 32x32 picture */
    uint16_t arc[SF_BALL_ARCS + 1];
    bool arcs;
    uint8_t row[256] __attribute__((aligned(4)));  /* pixel x at x ^ 7, color 0 is clear */
    struct { uint32_t low, high, mask; } planes[32];
    struct { int16_t u, v, depth, light; } column[SF_BALL_MAX / 2 + 4];
    struct { uint16_t u, v, light, pad; } edge[SF_BALL_MAX / 2 + 4];
} sf_map;

/* Tile rows of the picture at $2C00, or 0 if this is not the map's. */
static unsigned sf_map_tiles(const SrGsu *g)
{
    if (g->scbr != 0x0b || (g->scmr & 3u) != 3u) return 0;
    return (g->scmr & 0x24u) == 0x20u ? 24u : (g->scmr & 0x24u) == 0u ? 16u : 0u;
}

/* Turn sf_map.row[from..to] into bit planes and clear it. */
static void sf_map_planes(unsigned from, unsigned to)
{
    for (unsigned i = from >> 3; i <= to >> 3; ++i) {
        uint32_t *src = (uint32_t *)(void *)(sf_map.row + 8u * i);
        uint32_t a = src[0], b = src[1], mask = 0xffffu;
        src[0] = src[1] = 0;
        if ((((a - 0x01010101u) & ~a) | ((b - 0x01010101u) & ~b)) & 0x80808080u) {
            /* Some pixels are clear: one mask bit for each that is not. */
            uint32_t m = a | a >> 4, n = b | b >> 4;
            m |= m >> 2; n |= n >> 2;
            m |= m >> 1; n |= n >> 1;
            m = (m & 0x01010101u) * 0x01020408u >> 24;
            n = (n & 0x01010101u) * 0x01020408u >> 24;
            mask = (m | n << 4) * 0x101u;
        }
        uint32_t t = (a ^ a >> 7) & 0x00aa00aau;
        a ^= t ^ t << 7;
        t = (b ^ b >> 7) & 0x00aa00aau;
        b ^= t ^ t << 7;
        t = (a ^ a >> 14) & 0x0000ccccu;
        a ^= t ^ t << 14;
        t = (b ^ b >> 14) & 0x0000ccccu;
        b ^= t ^ t << 14;
        sf_map.planes[i].low = (a & 0x0f0f0f0fu) | (b & 0x0f0f0f0fu) << 4;
        sf_map.planes[i].high = (b & 0xf0f0f0f0u) | (a >> 4 & 0x0f0f0f0fu);
        sf_map.planes[i].mask = mask;
    }
}

/* Draw the planes into row y. Rows below the picture are left out, like
 * PLOT's with CLIP_HEIGHT=1 (tools/build.sh). */
static void sf_map_draw(uint8_t *ram, unsigned tiles, unsigned from, unsigned to, unsigned y)
{
    if (y >= 8u * tiles) return;
    uint32_t at = 0x2c00u + ((from >> 3) * tiles + (y >> 3)) * 64u + 2u * (y & 7u);
    for (unsigned i = from >> 3; i <= to >> 3; ++i, at += 64u * tiles) {
        const uint32_t a = sf_map.planes[i].low, b = sf_map.planes[i].high, mask = sf_map.planes[i].mask;
        uint16_t *p = (uint16_t *)(void *)(ram + (at & 0x7ffeu));
        if (mask == 0xffffu) {
            p[0] = (uint16_t)a;
            p[8] = (uint16_t)(a >> 16);
            p[16] = (uint16_t)b;
            p[24] = (uint16_t)(b >> 16);
        } else if (mask) {
            p[0] = (uint16_t)((p[0] & ~mask) | (a & mask));
            p[8] = (uint16_t)((p[8] & ~mask) | (a >> 16 & mask));
            p[16] = (uint16_t)((p[16] & ~mask) | (b & mask));
            p[24] = (uint16_t)((p[24] & ~mask) | (b >> 16 & mask));
        }
    }
}

/* Load `rows` rows of `width` texels, 256 apart in ROM, at `width` apart. */
static void sf_map_texels(const SrGsu *g, unsigned bank, uint16_t at, unsigned width, bool high)
{
    const uint32_t key = 1u << 31 | (uint32_t)(width == 64u) << 25 | (uint32_t)high << 24 | (bank & 0xffu) << 16 | at;
    if (sf_map.key == key) return;
    sf_map.key = key;
    uint8_t *p = sf_map.texels;
    for (unsigned i = 0; i < 32u; ++i, at = (uint16_t)(at + 256u)) {
        g3_rom_block(g, ((bank & 0x3fu) << 15 | (at & 0x7fffu)) & (g->program->rom_size - 1u), p, width);
        for (unsigned k = 0; k < width; ++k, ++p) *p = high ? *p >> 4 : *p & 15u;
    }
}

/* Scale a vector to length $7FFF ($80C5). The square root works in 16 bits
 * like the original's, which is wrong for very long vectors. */
static void sf_ball_unit(int16_t v[3])
{
    uint32_t sum = (uint32_t)(v[0] * v[0]) + (uint32_t)(v[1] * v[1]) + (uint32_t)(v[2] * v[2]);
    if (!sum) return;
    uint16_t root = 0, rest = 0;
    for (unsigned i = 0; i < 16u; ++i, sum <<= 2) {
        rest = (uint16_t)(rest << 2 | sum >> 30);
        root = (uint16_t)(root << 1);
        const uint16_t twice = (uint16_t)(root << 1);
        if (twice < rest) {
            rest = (uint16_t)(rest - twice - 1u);
            ++root;
        }
    }
    unsigned shift = 0;
    while (root >> (shift + 1u)) ++shift;
    uint32_t one = 0x7fffu << shift, by = root;
    if (by >= 0x8000u) one >>= 1, by >>= 1;
    const int32_t q = (int16_t)(one / (by ? by : 1u));
    for (unsigned i = 0; i < 3u; ++i) v[i] = (int16_t)(v[i] * q >> shift);
}

/* Sine with interpolation, as in $829F. */
static int16_t sf_ball_sin(const G3Ctx *c, uint16_t a)
{
    const uint16_t at = (uint16_t)(0x99e5u + 2u * (a >> 8));
    const int16_t s = (int16_t)g3_rw(c, 0, at), t = (int16_t)g3_rw(c, 0, (uint16_t)(at + 2u));
    return (int16_t)(s + g3_fm((int16_t)((a & 255u) << 7), (int16_t)(t - s)));
}

/* Texture position and light at every other pixel of half a row ($BA9A).
 * q is the row's offset and d the step to the next column of two pixels. */
static void sf_ball_edges(unsigned count, const int16_t q[4], const int16_t d[4])
{
    int u0 = q[0], v0 = q[1], z0 = q[2], l0 = q[3];
    for (unsigned i = 0; i < count; ++i) {
        const int u = (int16_t)(sf_map.column[i].u + u0);
        const int v = (int16_t)(sf_map.column[i].v + v0);
        const int bend = (int16_t)sf_map.arc[(u < 0 ? -u : u) >> 4];
        int t = ((int16_t)(bend * v >> 8) >> 1) + 0x4000;
        if ((int16_t)(sf_map.column[i].depth + z0) < 0) t = -t;
        sf_map.edge[i].u = (uint16_t)((u >> 1) + 0x4000);
        sf_map.edge[i].v = (uint16_t)t;
        sf_map.edge[i].light = (uint16_t)(sf_map.column[i].light + l0);
        u0 += d[0];
        v0 += d[1];
        z0 += d[2];
        l0 += d[3];
    }
}

/* Half a row from the middle out ($BB18): two pixels per edge, the first
 * half way to the next one. Dither comes from a shift register. Returns
 * the last color. */
static unsigned sf_ball_half(unsigned x, int step, unsigned count, unsigned dither, const uint8_t shade[32])
{
    const uint8_t *texels = sf_map.texels;
    uint8_t *row = sf_map.row;
    unsigned u = sf_map.edge[0].u, v = sf_map.edge[0].v, light = sf_map.edge[0].light, color = 0;
    for (unsigned i = 1; count; ++i) {
        const unsigned u1 = sf_map.edge[i].u, v1 = sf_map.edge[i].v, l1 = sf_map.edge[i].light;
        const unsigned v2 = (v1 + (unsigned)((int16_t)(v - v1) >> 1)) & 0xffffu;
        const unsigned l2 = (l1 + (unsigned)((int16_t)(light - l1) >> 1)) & 0xffffu;
        dither <<= 1;
        if (dither & 0x10000u) dither ^= 0x1a63du;
        color = texels[((u + u1) >> 5 & 0x7c0u) | v >> 10] | shade[((light + ((dither & 255u) << 3)) & 0xffffu) >> 11];
        row[x ^ 7u] = (uint8_t)color;
        x += (unsigned)step;
        if (!--count) break;
        dither <<= 1;
        if (dither & 0x10000u) dither ^= 0x1a63du;
        color = texels[(u1 >> 4 & 0x7c0u) | v2 >> 10] | shade[((l2 + ((dither & 255u) << 3)) & 0xffffu) >> 11];
        row[x ^ 7u] = (uint8_t)color;
        x += (unsigned)step;
        --count;
        u = u1;
        v = v2;
        light = l2;
    }
    return color;
}

/* $01:B807. Returns the instructions to charge. */
static uint32_t sf_ball_run(SrGsu *g)
{
    uint8_t *ram = g->ram;
    const unsigned tiles = sf_map_tiles(g);
    G3Ctx c = { .g = g, .ram = ram };
    const unsigned radius = g3_w(&c, 0x1f2);
    uint32_t n = 4100;
    if (!tiles || !radius || radius > SF_BALL_MAX) return n;

    /* The light's direction in the ball's own space. */
    int16_t light[3], m[9], q[4], d[4], down[4];
    for (unsigned i = 0; i < 3u; ++i) light[i] = (int16_t)(g3_w(&c, (uint16_t)(0x1d6u + 2u * i)) - g3_w(&c, (uint16_t)(0x26u + 2u * i)));
    sf_ball_unit(light);
    for (unsigned i = 0; i < 3u; ++i) {
        light[i] >>= 8;
        sf_text_put(ram, 0xf4u + 2u * i, (uint16_t)light[i]);
    }
    const uint16_t entry = (uint16_t)(SF_MAP_PICTURES + 3u * g3_b(&c, 0x98));
    const uint16_t texture = g3_rw(&c, 3, entry);
    sf_text_put(ram, 0x96, texture);
    sf_map_texels(g, 0x12, texture, 64, true);
    if (!sf_map.arcs) {
        g3_rom_block(g, 0x8000u + (SF_BALL_ARC & 0x7fffu), (uint8_t *)sf_map.arc, 2u * SF_BALL_ARCS);
        sf_map.arcs = true;
    }

    /* The turn, $829F, with each row scaled back to length 1. */
    const uint16_t ax = g3_w(&c, 0x20), ay = g3_w(&c, 0x22), az = g3_w(&c, 0x24);
    const int16_t sx = sf_ball_sin(&c, ax), cx = sf_ball_sin(&c, (uint16_t)(ax + 0x4000u));
    const int16_t sy = sf_ball_sin(&c, ay), cy = sf_ball_sin(&c, (uint16_t)(ay + 0x4000u));
    const int16_t sz = sf_ball_sin(&c, az), cz = sf_ball_sin(&c, (uint16_t)(az + 0x4000u));
    const int16_t ss = g3_fm(sy, sz), sc = g3_fm(sy, cz), cs = g3_fm(cy, sz), cc = g3_fm(cy, cz);
    m[0] = (int16_t)(g3_fm(ss, sx) + cc);
    m[1] = (int16_t)(g3_fm(sc, sx) - cs);
    m[2] = g3_fm(sy, cx);
    m[3] = g3_fm(sz, cx);
    m[4] = g3_fm(cz, cx);
    m[5] = (int16_t)-sx;
    m[6] = (int16_t)(g3_fm(cs, sx) - sc);
    m[7] = (int16_t)(g3_fm(cc, sx) + ss);
    m[8] = g3_fm(cy, cx);
    for (unsigned i = 0; i < 9u; i += 3u) sf_ball_unit(m + i);
    for (unsigned i = 0; i < 9u; ++i) sf_text_put(ram, 0x120u + 2u * i, (uint16_t)m[i]);
    sf_text_put(ram, 0x4c2, 0xb89c);

    /* Steps per pixel: the turn and the light over the radius. */
    sf_text_put(ram, 0x1f4, (uint16_t)(radius * radius));
    const int16_t by = (int16_t)g3_rw(&c, 0, (uint16_t)(SF_BALL_RECIP + 2u * radius));
    sf_text_put(ram, 0x1f6, (uint16_t)by);
    for (unsigned i = 0; i < 9u; ++i) {
        m[i] = g3_fm(m[i], by);
        if (m[i] < 0) ++m[i];
    }
    const int16_t bright = g3_fm((int16_t)g3_w(&c, 0x30), by);
    for (unsigned i = 0; i < 3u; ++i) {
        /* SWAP of the sign-extended byte: the sign fills the low half. */
        light[i] = g3_fm((int16_t)(light[i] * 256 + (light[i] < 0 ? 255 : 0)), bright);
        sf_text_put(ram, 0x1d0u + 2u * i, (uint16_t)light[i]);
    }
    /* u is the second row of the turn, v the first, the side the third. */
    d[0] = (int16_t)(2 * m[3]);
    d[1] = (int16_t)(2 * m[0]);
    d[2] = (int16_t)(2 * m[6]);
    d[3] = (int16_t)(2 * light[0]);
    const int16_t back[4] = { (int16_t)-d[0], (int16_t)-d[1], (int16_t)-d[2], (int16_t)-d[3] };
    down[0] = m[4];
    down[1] = m[1];
    down[2] = m[7];
    down[3] = light[1];
    for (unsigned i = 0; i < 9u; ++i) sf_text_put(ram, 0x1beu + 2u * i, (uint16_t)m[i]);
    sf_text_put(ram, 0x1c4, (uint16_t)d[0]);
    sf_text_put(ram, 0x1be, (uint16_t)d[1]);
    sf_text_put(ram, 0x1ca, (uint16_t)d[2]);
    sf_text_put(ram, 0x1d0, (uint16_t)d[3]);

    uint8_t shade[32];
    for (unsigned i = 0; i < 32u; ++i) {
        const unsigned s = 2u * ((i < 16u ? i << 3 : 0u) ^ 0x78u);
        shade[i] = (uint8_t)(s == 0xf0u ? 0xe0u : s);
    }
    const int px = (int16_t)g3_w(&c, 0x1f8), py = (int16_t)g3_w(&c, 0x1fa);
    const int top = (int16_t)g3_w(&c, 0x3c), bottom = (int16_t)g3_w(&c, 0x3e);
    unsigned width = radius, color = 0, drawn = 0, columns = 0;
    int16_t at[4] = { 0, 0, 0, 0 };
    for (unsigned k = 0; k < radius; ++k) {
        while (width * width > radius * radius - k * k) --width;
        /* The ball's depth in every second column, times the turn. */
        uint16_t left = (uint16_t)(radius * radius - k * k), depth = (uint16_t)width;
        columns = ((width + 1u) >> 1) + 1u;
        for (unsigned i = 0; i < columns; ++i) {
            const int z = (int16_t)depth;
            sf_map.column[i].u = (int16_t)(m[5] * z);
            sf_map.column[i].v = (int16_t)(m[2] * z);
            sf_map.column[i].depth = (int16_t)(m[8] * z);
            sf_map.column[i].light = (int16_t)(light[2] * z);
            left = (uint16_t)(left - 4u * (2u * i + 2u) - 4u);
            uint16_t over;
            do {
                over = (uint16_t)(left - (depth & 255u) * (depth & 255u));
                --depth;
            } while (over & 0x8000u);
            ++depth;
        }
        n += 338u + 59u * columns;
        drawn = width > 111u ? 111u : width;
        /* Both halves draw the middle row, the same way. */
        for (unsigned half = k || py > bottom ? 0u : 1u; half < 2u; ++half) {
            const int y = half ? py + (int)k : py - (int)k;
            if (half ? y > bottom : y < top) continue;
            for (unsigned i = 0; i < 4u; ++i) {
                q[i] = half ? at[i] : (int16_t)-at[i];
                sf_text_put(ram, 0x1dcu + 2u * i, (uint16_t)q[i]);
            }
            sf_text_put(ram, 0x2c, (uint16_t)y);
            sf_text_put(ram, 0x1ee, half ? 0xb967 : 0xb94f);
            sf_text_put(ram, 0x1f0, 0xbb0f);
            n += 104u + 199u * columns + 110u * drawn;
            if ((unsigned)y > 255u || (unsigned)px > 255u) continue;
            const uint16_t seed = (uint16_t)((int8_t)(4 * y) * 13 + y);
            const unsigned dither = (uint16_t)((uint16_t)(seed << 8 | seed >> 8) + (unsigned)px);
            const unsigned right = drawn > 256u - (unsigned)px ? 256u - (unsigned)px : drawn;
            const unsigned back_count = drawn > (unsigned)px + 1u ? (unsigned)px + 1u : drawn;
            sf_ball_edges(columns, q, d);
            color = sf_ball_half((unsigned)px, 1, right, dither, shade);
            const uint8_t middle = sf_map.row[(unsigned)px ^ 7u];
            sf_ball_edges(columns, q, back);
            color = sf_ball_half((unsigned)px, -1, back_count, dither ^ 0x8000u, shade);
            if (!sf_map.row[(unsigned)px ^ 7u]) sf_map.row[(unsigned)px ^ 7u] = middle;
            const unsigned from = (unsigned)px + 1u - back_count, to = (unsigned)px + right - 1u;
            sf_map_planes(from, to);
            sf_map_draw(ram, tiles, from, to, (unsigned)y);
        }
        for (unsigned i = 0; i < 4u; ++i) at[i] = (int16_t)(at[i] + down[i]);
    }
    for (unsigned i = 0; i < 4u; ++i) sf_text_put(ram, 0x1e4u + 2u * i, (uint16_t)at[i]);
    sf_text_put(ram, 0x1fc, (uint16_t)(radius - 1u));
    sf_text_put(ram, 0x198, (uint16_t)drawn);
    sf_text_put(ram, 0x1ec, (uint16_t)columns);
    g->colr = (uint8_t)color;
    g->por = 0;
    g->rombr = 0;
    g->rambr = 0;
    return n;
}

/* The picture's texels and color for $CBF6 and $CC59. */
static uint8_t sf_map_icon(SrGsu *g, const G3Ctx *c, uint16_t *address, uint8_t *bank)
{
    const unsigned number = g3_b(c, 0x98);
    const bool high = (number & 0x20u) != 0;
    const uint16_t entry = (uint16_t)(SF_MAP_PICTURES + 3u * number);
    *address = g3_rw(c, 3, entry);
    *bank = g3_rb(c, 3, (uint16_t)(entry + 2u));
    sf_map_texels(g, *bank, *address, SF_ICON, high);
    g->por = high ? 0x0c : 0x08;
    g->rombr = *bank;
    return (uint8_t)(g3_b(c, 0x9a) << 4);
}

/* $01:CBF6. */
static uint32_t sf_icon_run(SrGsu *g)
{
    const unsigned tiles = sf_map_tiles(g);
    G3Ctx c = { .g = g, .ram = g->ram };
    uint16_t address;
    uint8_t bank;
    const uint8_t color = sf_map_icon(g, &c, &address, &bank);
    const int x = (int16_t)g3_w(&c, 0x1f8) - 16, y = (int16_t)g3_w(&c, 0x1fa) - 16;
    g->colr = color | sf_map.texels[SF_ICON * SF_ICON - 1];
    if (!tiles || x < -31 || x > 255) return 4540;
    const unsigned from = x < 0 ? 0u : (unsigned)x, to = x > 224 ? 255u : (unsigned)(x + 31);
    for (unsigned i = 0; i < SF_ICON; ++i) {
        const uint8_t *texels = sf_map.texels + SF_ICON * i - x;
        if ((unsigned)(y + (int)i) > 255u) continue;
        for (unsigned k = from; k <= to; ++k)
            if (texels[k]) sf_map.row[k ^ 7u] = color | texels[k];
        sf_map_planes(from, to);
        sf_map_draw(g->ram, tiles, from, to, (unsigned)(y + (int)i));
    }
    return 4540;
}

/* $01:CC59 and its routine $01:CD23. */
static uint32_t sf_scale_run(SrGsu *g)
{
    uint8_t *ram = g->ram;
    const unsigned tiles = sf_map_tiles(g);
    G3Ctx c = { .g = g, .ram = ram };
    uint16_t address;
    uint8_t bank;
    const uint8_t color = sf_map_icon(g, &c, &address, &bank);
    g->colr = color;
    const int size = (int16_t)g3_w(&c, 0xbc);
    const int left = (int16_t)g3_w(&c, 0x1f8) - ((size + 1) >> 1);
    const int top = (int16_t)g3_w(&c, 0x1fa) - ((size + 1) >> 1);
    sf_text_put(ram, 0x94, bank);
    sf_text_put(ram, 0x96, address);
    sf_text_put(ram, 0xa0, (uint16_t)-size);
    sf_text_put(ram, 0xa2, (uint16_t)(0xdf - size));
    sf_text_put(ram, 0xa8, (uint16_t)left);
    sf_text_put(ram, 0xaa, g3_w(&c, 0x1fa));
    sf_text_put(ram, 0x4c2, 0xcca4);
    uint32_t n = 164;
    if (!tiles || size < 1 || size > 1023 || left < 1 - size || left >= 0xdf) return n;
    sf_text_put(ram, 0xaa, (uint16_t)top);

    /* The texel of every pixel of a row, the same in each row. */
    static uint8_t across[0xe0];
    unsigned from = left < 0 ? 0u : (unsigned)left, to = from;
    if (size < SF_ICON) {
        const unsigned step = (uint16_t)g3_fm(SF_ICON << 8, (int16_t)g3_rw(&c, 0, (uint16_t)(SF_BALL_RECIP + 2u * (unsigned)size)));
        /* Clipping at the left edge drops the fraction of a texel. */
        const unsigned first = ((unsigned)((int)from - left) * step & 0xffffu) >> 8;
        for (; (int)to < left + size && to < 0xe0u; ++to) across[to] = (uint8_t)(first + ((to - from) * step >> 8));
        if (to == from) return n;
        --to;
        uint32_t v = 0;
        for (int y = top; y < top + size; ++y, v += step) {
            n += 9;
            if ((unsigned)y > 0xc0u) continue;
            const uint8_t *texels = sf_map.texels + SF_ICON * (v >> 8);
            for (unsigned x = from; x <= to; ++x) {
                const uint8_t t = texels[across[x]];
                g->colr = color | t;
                if (t) sf_map.row[x ^ 7u] = color | t;
            }
            sf_map_planes(from, to);
            sf_map_draw(ram, tiles, from, to, (unsigned)y);
            n += 8u + 8u * (to - from + 1u);
        }
        return n;
    }
    const uint32_t step = (size == SF_ICON ? 0xffffu : ((uint32_t)SF_ICON << 16) / (unsigned)size) & ~1u;
    unsigned columns = SF_ICON, first = 0;
    uint32_t start = 0;
    const int edge = g3_fm((int16_t)(step >> 1), (int16_t)(0xdf - left));
    if (SF_ICON - 1 - edge >= 0) columns = (unsigned)edge;
    if (left < 0) {
        start = step * (unsigned)-left;
        first = start >> 16;
        start &= 0xffffu;
        if (first >= columns) return n;
    }
    if (!columns) return n;
    uint32_t sum = start;
    for (unsigned t = first;; ++t) {
        const bool last = t + 1u >= columns;
        do {
            if (last && to > 0xdfu) break;
            sum += step;
            if (to < 0xe0u) across[to] = (uint8_t)t;
            ++to;
        } while (sum < 0x10000u);
        sum &= 0xffffu;
        if (last) break;
    }
    if (to > 0xe0u) to = 0xe0u;
    if (to == from) return n;
    --to;
    uint16_t down = 0;
    int y = top;
    for (unsigned v = 0; v < SF_ICON; ++v) {
        bool ready = false, more;
        do {
            n += 8;
            if (y > 0xbf) return n;
            if (y >= 0) {
                if (!ready) {
                    const uint8_t *texels = sf_map.texels + SF_ICON * v;
                    for (unsigned x = from; x <= to; ++x) {
                        const uint8_t t = texels[across[x]];
                        if (t) sf_map.row[x ^ 7u] = color | t;
                    }
                    g->colr = color | texels[across[to]];
                    sf_map_planes(from, to);
                    ready = true;
                }
                sf_map_draw(ram, tiles, from, to, (unsigned)y);
                n += 21u + 4u * (columns - first) + 3u * (to - from + 1u);
            }
            more = down >= step;
            down = (uint16_t)(down - step);
            ++y;
        } while (more);
    }
    return n;
}
