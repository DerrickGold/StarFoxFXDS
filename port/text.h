#pragma once

/* Native message text (with GPU3D=1). The Super FX programs entered at
 * $01:B4EE, B509, B529, B53F and B54B print one string into the picture,
 * a pixel at a time, and the game runs them again for every picture while
 * a message is open: twice in flight (shadow, then letters) and once per
 * picture in a briefing. The routine here leaves the same picture, the
 * same board RAM and the same COLOR, CMODE and banks, and reports the same
 * number of Super FX instructions for the clock. Registers R0 to R14 are
 * left alone; every program of the game loads its own.
 *
 * The string at ($00A6) starts with a color. Characters index a table of
 * glyph numbers ($01:E696), which index the widths ($01:D90A) and the
 * glyphs ($01:D996), 12 rows of 16 bits. A line ends at the last space before ($00A8)
 * pixels; lines are 13 pixels apart. ($00BC) limits the letters shown. */

enum {
    SF_TEXT_GLYPH = 0xe696, SF_TEXT_WIDTH = 0xd90a, SF_TEXT_FONT = 0xd996,
    SF_TEXT_CODES = 0x07c2, SF_TEXT_WIDTHS = 0x05c2, SF_TEXT_LIMIT = 4096,
};

static inline void sf_text_put(uint8_t *ram, uint16_t at, uint16_t v)
{
    ram[at] = (uint8_t)v;
    ram[at + 1u] = (uint8_t)(v >> 8);
}

/* The tile rows the last launch drew in, from and past. */
static uint8_t sf_text_rows[2];

/* One glyph at (x, y), clipped to the 256 x rows picture at $2C00. Rows
 * hold the leftmost pixel in the top bit. A set pixel takes the color. */
static void sf_text_glyph(uint8_t *ram, const uint8_t *rows, unsigned width, unsigned x, unsigned y,
                          unsigned color, unsigned tiles)
{
    const uint32_t keep = width < 16u ? 0xffffu << (16u - width) : 0xffffu;
    const uint16_t low = (uint16_t)((color & 1u ? 0xffu : 0u) | (color & 2u ? 0xff00u : 0u));
    const uint16_t high = (uint16_t)((color & 4u ? 0xffu : 0u) | (color & 8u ? 0xff00u : 0u));
    for (unsigned i = 0; i < 12u; ++i, ++y) {
        const uint32_t bits = (uint32_t)(rows[2u * i] | rows[2u * i + 1u] << 8) & keep;
        if (!bits || (y & 255u) >= 8u * tiles) continue;
        uint32_t span = (bits << 16) >> (x & 7u);  /* pixels 0..7 of column x / 8 in the top byte */
        uint32_t at = 0x2c00u + ((x >> 3) * tiles + ((y & 255u) >> 3)) * 32u + 2u * (y & 7u);
        for (; span && at < 0x8000u; span <<= 8, at += 32u * tiles) {
            const uint32_t m = (span >> 24) * 0x101u;
            if (!m) continue;
            uint16_t *p = (uint16_t *)(void *)(ram + at);
            p[0] = (uint16_t)((p[0] & ~m) | (m & low));
            p[8] = (uint16_t)((p[8] & ~m) | (m & high));
        }
    }
}

/* The whole program from its entry. Returns the instructions the original
 * runs, or 0 (nothing done) for a launch it does not cover. */
static uint32_t sf_text_run(SrGsu *g)
{
    uint8_t *ram = g->ram;
    const unsigned tiles = (g->scmr & 0x24u) == 0x20u ? 24u : (g->scmr & 0x24u) ? 0u : 16u;
    if (g->scbr != 0x0b || !tiles || (g->scmr & 3u) != 1u) return 0;
    G3Ctx c = { .g = g, .ram = ram };
    const uint16_t left = g3_w(&c, 0x62);
    uint16_t string = (uint16_t)(g3_w(&c, 0xa6) + 1u), room = g3_w(&c, 0xa8), count = 0xffff;
    uint32_t n;
    uint8_t color = 9;
    switch (g->pc) {
    case 0x01b4ee: room = (uint16_t)(0xafu - left); n = 38; break;  /* the shadow */
    case 0x01b529: room = (uint16_t)(0xaeu - left); color = g3_rb(&c, 1, (uint16_t)(string - 1u)); n = 38; break;
    case 0x01b54b: room = 0xe0; color = g3_rb(&c, 1, (uint16_t)(string - 1u)); n = 33; break;
    case 0x01b53f: color = g3_rb(&c, 1, (uint16_t)(string - 1u)); n = 32; break;
    case 0x01b509: room = (uint16_t)(room - left); color = g3_b(&c, 0x0206); count = g3_w(&c, 0xbc); n = 37; break;
    default: return 0;
    }
    if (string < 0x8000u) return 0;  /* not in ROM */
    uint16_t y = g3_w(&c, 0x2c), line = string, width = 0;
    uint16_t space_at = g3_w(&c, 0x9c), space_width = g3_w(&c, 0x9a), last = 0, next = 0;
    unsigned steps = 0;
    bool broke = false;
    sf_text_rows[0] = 32;
    sf_text_rows[1] = 0;
    for (;;) {
        /* $B604: codes and widths up to the last space that fits. */
        uint16_t at = line, letters = 0;
        width = 0;
        next = 0;
        n += 3 + 13;
        for (;;) {
            const uint8_t ch = g3_rb(&c, 1, at);
            ++at;
            n += 4;
            if (!ch) { n += 2; break; }
            n += 7;
            if (room < width) {
                n += 18;
                next = line;
                letters = space_at;
                width = space_width;
                broke = true;
                break;
            }
            n += 5 + 23;
            if (ch == 0x20) {
                n += 10;
                line = at;
                space_at = letters;
                space_width = width;
            }
            if (letters >= 0x200u) return 0;  /* never in this game */
            const uint8_t code = g3_rb(&c, 1, (uint16_t)(SF_TEXT_GLYPH + ch));
            const uint8_t w = g3_rb(&c, 1, (uint16_t)(SF_TEXT_WIDTH + code));
            ram[SF_TEXT_CODES + letters] = code;
            ram[SF_TEXT_WIDTHS + letters] = w;
            width = (uint16_t)(width + w);
            ++letters;
        }
        n += 4;
        if (!letters) { n += 2; break; }
        n += 8;
        uint16_t x = left;
        unsigned i = 0;
        do {
            n += 6;
            if (!count) {
                last = ram[SF_TEXT_CODES + i];
                n += 7;
                goto done;
            }
            --count;
            n += 10;
            const uint8_t code = ram[SF_TEXT_CODES + i], w = ram[SF_TEXT_WIDTHS + i];
            if (++i > 0x200u || ++steps > SF_TEXT_LIMIT) goto done;
            if (!code) {  /* a space: the original does not test the count here */
                x = (uint16_t)(x + 5u);
                --letters;
                n += 7;
                continue;
            }
            n += 14;
            if (w) {
                uint8_t rows[24];
                g3_rom_block(g, 0x8000u + ((SF_TEXT_FONT + 24u * code) & 0x7fffu), rows, sizeof rows);
                sf_text_glyph(ram, rows, w, x & 255u, y, color & 15u, tiles);
                const unsigned top = (y & 255u) >> 3, past = (((y & 255u) + 11u) >> 3) + 1u;
                if (past > 32u) sf_text_rows[0] = 0;  /* wrapped to the top */
                else if (top < sf_text_rows[0]) sf_text_rows[0] = (uint8_t)top;
                if (past > sf_text_rows[1]) sf_text_rows[1] = (uint8_t)past;
                width = w;
                unsigned set = 0;
                for (unsigned k = 0; k < 24u; k += 2) {
                    uint32_t bits = (uint32_t)(rows[k] | rows[k + 1u] << 8);
                    if (w < 16u) bits &= 0xffffu << (16u - w);
                    for (; bits; bits &= bits - 1u) ++set;
                }
                n += 5 + 12 * (9 + 2) + 72u * w + 2u * set;
            }
            x = (uint16_t)(x + width);
            --letters;
            n += 8;
            if (!letters) break;
        } while (1);
        n += 6;
        if (!next) break;
        n += 5;
        y = (uint16_t)(y + 13u);
    }
done:
    n += 3;
    sf_text_put(ram, 0xa8, room);
    sf_text_put(ram, 0xbc, count);
    sf_text_put(ram, 0xbe, last);
    sf_text_put(ram, 0x98, line);
    sf_text_put(ram, 0x9a, space_width);
    sf_text_put(ram, 0x9c, space_at);
    sf_text_put(ram, 0x9e, SF_TEXT_GLYPH);
    sf_text_put(ram, 0xa0, SF_TEXT_WIDTH);
    sf_text_put(ram, 0x94, next);
    if (broke) {
        sf_text_put(ram, 0xa2, SF_TEXT_GLYPH);
        sf_text_put(ram, 0xa4, SF_TEXT_WIDTH);
    }
    g->colr = color;
    g->por = 0;
    g->rombr = 1;
    g->rambr = 0;
    return n;
}
