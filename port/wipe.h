#pragma once

/* The outline tables behind the window that opens and closes scenes (with
 * GPU3D=1), in place of the Super FX program at $01:D68B.
 *
 * $0028 points at a list in ROM bank $14: one byte that goes to $0026, then
 * lines of five bytes (x, y, x, y, table) up to an $FF. Each line writes
 * its x + 16 for every row it crosses into the table at $0EF2 or $10B2.
 * After the list comes a word: $FFFF for the last picture, which leaves 1 in
 * $0028, or the next picture's first byte, where $0028 then points. At the
 * end each of the 224 rows is put in order: the larger x in $0EF2, and 1
 * less than $10B2 (an empty window) when both are equal.
 *
 * Board RAM is equal to the original's after every launch and the
 * instruction count within 5% (tools/gpu3d/planet.sh checks both). */

enum { SF_WIPE_LAUNCH = 0x01d68b, SF_WIPE_A = 0x0ef2, SF_WIPE_B = 0x10b2, SF_WIPE_ROWS = 224 };

static uint32_t sf_wipe_run(SrGsu *g)
{
    uint16_t at = (uint16_t)(g->ram[0x28] | g->ram[0x29] << 8);
    const uint32_t bank = 0x14u << 15, mask = g->program->rom_size - 1u;
#define SF_WIPE_ROM() g->read(g->context, (bank | (at & 0x7fffu)) & mask)
#define SF_WIPE_W(a) (*(uint16_t *)(void *)(g->ram + ((a) & 0x7ffeu)))
    uint32_t count = 44;
    SF_WIPE_W(0x26) = SF_WIPE_ROM();
    ++at;
    for (;;) {
        uint8_t q[5];
        for (unsigned i = 0; i < 5u; ++i) {
            q[i] = SF_WIPE_ROM();
            ++at;
            if (!i && q[0] == 0xffu) goto done;
        }
        const unsigned table = q[4] ? SF_WIPE_B : SF_WIPE_A;
        uint16_t x = (uint16_t)(q[0] + 16u);
        unsigned y = q[1];
        int dx = q[2] - q[0], dy = q[3] - q[1];
        const int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        const bool flat = dx >= dy;
        const int step = flat ? dy : dx, whole = flat ? dx : dy;
        int rest = (whole - step) >> 1;
        for (int n = whole; n >= 0; --n) {
            SF_WIPE_W(table + 2u * y) = x;
            rest -= step;
            const bool both = rest < 0;
            if (both) {
                rest += whole;
                count += 3;
            }
            if (flat || both) x = (uint16_t)(x + sx);
            if (!flat || both) y = (unsigned)((int)y + sy);
        }
        count += 55u + (q[4] ? 2u : 0u) + (sx < 0 ? 4u : 0u) + (sy < 0 ? 4u : 0u) + (flat ? 6u : 9u) +
                 14u * (unsigned)(whole + 1);
    }
done:
    SF_WIPE_W(0x28) = at;
    {
        unsigned next = SF_WIPE_ROM();
        ++at;
        next |= (unsigned)SF_WIPE_ROM() << 8;
        if (next == 0xffffu) {
            SF_WIPE_W(0x28) = 1;
            count += 3;
        }
    }
    for (unsigned i = 0; i < SF_WIPE_ROWS; ++i) {
        uint16_t *a = &SF_WIPE_W(SF_WIPE_A + 2u * i), *b = &SF_WIPE_W(SF_WIPE_B + 2u * i);
        const uint16_t p = *a, q = *b;
        count += 14;
        if (p == q) {
            *a = (uint16_t)(p - 1u);
            count += 2;
        } else if ((uint16_t)(p - q) & 0x8000u) {
            *a = q;
            *b = p;
            count += 5;
        }
    }
#undef SF_WIPE_W
#undef SF_WIPE_ROM
    g->por = 0;
    g->rambr = 0;
    g->rombr = 0x14;
    return count;
}
