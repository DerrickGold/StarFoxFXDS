/* Check the shared product and Q15 extraction against separate arithmetic.
 * A diagnostic only. This does not model GSU execution, memory, or timing. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "snesrecomp/dsp1_program.h"

static int32_t signed16(uint32_t x) {
    return (int32_t)(x & 0x7fffu) - (int32_t)(x & 0x8000u);
}

/* FMULT leaves product bit 15 in carry. TO can select a different
 * destination for ROL while leaving its source and carry untouched. */
static uint16_t gsu_pair(uint32_t product, unsigned *carry) {
    uint16_t high = (uint16_t)(product >> 16);
    unsigned incoming = (product >> 15) & 1u;
    *carry = high >> 15;
    return (uint16_t)((high << 1) | incoming);
}

int main(void) {
    /* Low product bits 0..14 are discarded by both operations. Enumerate
     * every possible combination of all the remaining bits. */
    for (uint32_t i = 0; i < (1u << 17); ++i) {
        const uint32_t p = i << 15;
        unsigned carry;
        if (gsu_pair(p, &carry) != (uint16_t)(p >> 15) || carry != p >> 31)
            return EXIT_FAILURE;
    }
    const uint16_t edge[] = {0, 1, 2, 0x3fff, 0x4000, 0x7ffe, 0x7fff,
                             0x8000, 0x8001, 0xbfff, 0xc000, 0xfffe, 0xffff};
    unsigned count = 0;
    for (uint32_t x = 0; x <= UINT16_MAX; ++x) {
        for (unsigned j = 0; j < sizeof edge / sizeof *edge; ++j) {
            uint16_t y = edge[j];
            uint32_t p = (uint32_t)(signed16(x) * signed16(y));
            unsigned carry;
            uint16_t result = gsu_pair(p, &carry);
            uint32_t dsp = sr_upd77c25_product((uint16_t)x, y);
            if (p != sr_product16((uint16_t)x, y) || result != sr_product_q15(p) ||
                result != dsp >> 16 || carry != p >> 31) {
                fprintf(stderr, "mismatch at x=%04x y=%04x\n", (unsigned)x, (unsigned)y);
                return EXIT_FAILURE;
            }
            ++count;
        }
    }
    printf("PASS  131072 product classes and %u signed DSP-1 comparisons\n", count);
    return EXIT_SUCCESS;
}
