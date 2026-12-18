/* Host-only feasibility check for a DS renderer. The measured entry is
 * LOOP with PLOT in its delay slot. It exposes a horizontal run of pixels,
 * not vertices. Keep every actual RAM and pixel-queue effect in this test. */
#pragma once

static uint64_t spans, plotted, declined;

static unsigned draw_span(void *ctx, SrGsu *g, unsigned budget) {
    (void)ctx;
    unsigned count = g->r[12];
    if (g->pc != 0x01a75c || g->r[13] != (uint16_t)g->pc ||
        !count || count > budget / 2) {
        ++declined;
        return 0;
    }

    /* Each LOOP retires a PLOT, including the final untaken branch.
     * LOOP clears ALT/WITH before the pixel, leaving R1 as its only
     * changing coordinate. No CPU or DMA can run inside this offer. */
    ++spans;
    plotted += count;
    g->src = g->dst = 0;
    g->r[12] = 0;
    g->sfr = (g->sfr & ~(SR_GSU_WITH | SR_GSU_ALT1 | SR_GSU_ALT2 | SR_GSU_S)) | SR_GSU_Z;
    for (unsigned i = 0; i < count; ++i) {
        sr_gsu_plot(g);
        ++g->r[1];
    }
    g->pc += 2;
    g->r[15] += 2;
    return count * 2;
}

static void span_report(void) {
    fprintf(stderr, "Completed %" PRIu64 " spans, %" PRIu64 " PLOT operations, "
            "%" PRIu64 " offers declined\n", spans, plotted, declined);
    if (!spans || !plotted) exit(1);
}
