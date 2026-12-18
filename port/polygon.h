/* US rev. 2, $01:A681..A782 flat polygon walker. The GSU has already
 * clipped and projected the vertices. Preserve its edge rounding, draw
 * order and scheduling. */
#ifndef STARFOXDS_POLYGON_H
#define STARFOXDS_POLYGON_H

#include "snesrecomp/gsu.h"

/* ROMBR=0, table at 00:9647. The GSU multiplies by the 15-bit reciprocal,
 * doubles the product then takes bits 23..8. Keep the two other results of
 * the multiply visible in R4 and R6. */
static inline uint16_t sf_slope(SrGsu *g, int dx, unsigned dy)
{
    unsigned offset = 0x1647 + 2 * dy;
    unsigned low = g->read(g->context, offset);
    g->r[14] = 0x8000 + offset + 1;
    g->romdr = g->read(g->context, offset + 1);
    g->r[6] = low | (g->romdr << 8);
    uint16_t step = ((uint32_t)(dx * g->r[6])) >> 7;
    g->r[4] = (uint8_t)step;
    return step;
}

/* If a negative step crosses the origin by at most eight pixels, clamp
 * to zero. Otherwise the 8.8 accumulator wraps just like the GSU. */
static inline uint16_t sf_advance(uint16_t x, uint16_t dx, unsigned *used)
{
    x += dx;
    if (x >= 0x8000) {
        *used += 4;
        if (x >= 0xf800) {
            ++*used;
            x = 0;
        }
    }
    return x;
}

/* Called via sr_gsu_offer_region, which supplies a staged register file.
 * A rejected offer must leave RAM untouched. Delay committing all spans
 * until a complete instruction boundary fits the supplied budget. */
static unsigned sf_polygon(void *context, SrGsu *g, unsigned budget)
{
    enum { base = 0x982, max_vertices = 8, width = 224, height = 192 };
    (void)context;
    const unsigned count = g->r[0] + 2u;
    /* SCBR=11 leaves exactly 224x192 pixels at 4bpp after the work
     * area. Check earlier pending writes too, so none can wrap around and
     * alias the copied vertices or the $005A scratch word. */
    if (g->pc != 0x01a681 || count < 3 || count > max_vertices ||
        g->rambr || g->rombr || g->ram_size != 32768 ||
        g->scmr != 0x39 || g->scbr != 11 || g->por != 2 ||
        g->src || g->dst || (g->sfr & (SR_GSU_ALT1 | SR_GSU_ALT2 | SR_GSU_WITH)))
        return 0;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned b = g->pixels[i].block;
        if (g->pixels[i].pending && (b / 32 >= height || b % 32 >= width / 8))
            return 0;
    }

    /* $A681..$A6D1. Only the low byte of each coordinate is read and
     * duplicated. Prefer the first topmost vertex on a horizontal edge. */
    uint8_t vx[max_vertices * 2], vy[max_vertices * 2];
    unsigned top = 0, ymin = height, ymax = 0;
    unsigned used = 16 + 22 * count + 4 + 18;
    const uint8_t *vertices = g->ram + base;
    for (unsigned i = 0; i < count; ++i) {
        unsigned x = vertices[4 * i], y = vertices[4 * i + 2];
        if (x >= width || y >= height) return 0;
        vx[i] = vx[i + count] = x;
        vy[i] = vy[i + count] = y;
        if (y < ymin) {
            top = i;
            ymin = y;
            used += 4;
        }
        if (y >= ymax) {
            ymax = y;
            used += 2;
        }
    }
    if (ymin == ymax) return 0;

    uint8_t start[height], length[height];
    unsigned rows = 0;
    unsigned a = top + 1, b = top + count;
    uint16_t left = vx[top] << 8, right = left, dl = 0, dr = 0;
    uint16_t ldy = 0, rdy = 0, left_next = 0;
    uint16_t *r = g->r;
    unsigned y = ymin;
    g->pc = 0x01a783;
    g->sfr &= ~(SR_GSU_Z | SR_GSU_S | SR_GSU_C | SR_GSU_V);
    g->sfr |= SR_GSU_S;  /* Negative SUB R2 terminates either chain. */

    for (;;) {
        /* $A6D2..$A714. Ascending vertex indices form the left side. */
        if (!ldy) {
            unsigned x = ((uint16_t)(left + 127)) >> 8;
            for (;;) {
                if (a >= 2 * count) return 0;
                left = vx[a];
                r[0] = vy[a++];
                r[6] = base + 4 * a;
                g->ramaddr = r[6] - 2;
                ldy = r[0] - y;
                used += 15;
                if (ldy & 0x8000) {
                    dl = x;  /* R8 still holds the rounded start X. */
                    goto commit;
                }
                if (ldy) break;
                x = left;
                used += 2;
            }
            left_next = r[6];
            g->ramaddr = 0x5a;
            dl = sf_slope(g, left - (int)x, ldy);
            left = x << 8;
            used += 28;
        }
        /* $A715..$A751. Traverse the duplicate in reverse for the right. */
        used += 4;
        if (!rdy) {
            unsigned x = ((uint16_t)(right + 127)) >> 8;
            used += 4;
            for (;;) {
                if (!b) return 0;
                right = vx[--b];
                r[0] = vy[b];
                g->ramaddr = base + 4 * b;
                rdy = r[0] - y;
                used += 17;
                if (rdy & 0x8000) {
                    dr = x;  /* Likewise for R10. */
                    goto commit;
                }
                if (rdy) break;
                x = right;
            }
            dr = sf_slope(g, right - (int)x, rdy);
            right = x << 8;
            used += 26;
        }

        for (;;) {
            /* $A752..$A75D. The final horizontal pixel is included. */
            unsigned lo = left >> 8, hi = right >> 8;
            if (lo >= width || hi >= width || y >= height) return 0;
            unsigned n = lo <= hi ? hi + 1 - lo : 0;
            used += 9 + 2 * n;
            if (used > budget) return 0;
            start[rows] = lo;
            length[rows++] = n;
            r[1] = lo + n;
            r[12] = n ? 0 : hi + 1 - lo;
            /* If the next row might straddle a scheduling boundary,
             * continue with the original code directly after LOOP/PLOT.
             * Allow two instructions per pixel plus space for edge changes.
             * The exact budget check at commit remains authoritative. */
            if (budget - used < 2 * width + 352) {
                g->pc = 0x01a75e;
                g->sfr &= ~SR_GSU_S;
                g->sfr |= (n ? SR_GSU_C : 0) | (r[12] ? SR_GSU_S : SR_GSU_Z);
                r[0] = hi;
                goto commit;
            }
            /* $A75E..$A782. The branch really does use a bitwise AND. */
            left = sf_advance(left, dl, &used);
            right = sf_advance(right, dr, &used);
            used += 12;
            ++y;
            --ldy;
            --rdy;
            if (!(ldy & rdy)) break;
        }
        used += 2 + 4;
        if (!ldy) used += 8;
    }

commit:
    if (used > budget || !left_next) return 0;
    for (unsigned i = 0; i < count * 4; i += 2)
        g->ram[base + count * 4 + i] = vertices[i];
    g->ram[0x5a] = left_next;
    g->ram[0x5b] = left_next >> 8;
    uint16_t final_x = r[1];
#if defined(SF_GPU_BOUND) && SF_GPU_BOUND
    /* Diagnostic upper bound only: a renderer elsewhere would own these
     * pixels. Registers, the instruction count and the vertex copy stay
     * exact. Guest RAM, VRAM, RPIX values and the pixel queue do not. */
    (void)start;
    (void)length;
#else
    sr_gsu_plot_rows(g, ymin, start, length, rows);
#endif
    r[1] = final_x;
    r[2] = y;
    r[3] = rdy;
    r[5] = base + 4 * b;
    r[7] = left;
    r[8] = dl;
    r[9] = right;
    r[10] = dr;
    r[11] = ldy;
    r[13] = 0xa75c;
    r[15] = (uint16_t)(g->pc + 1);
    return used;
}

#endif
