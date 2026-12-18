/* Host only. Use the same input driver and face/row checks as fan_capture.sh.
 * The generated program alone redirects scalar PLOT and RPIX to this file.
 * No returned RPIX value, LOOP, register update or instruction is forged. */
#define SF_CORNERIA 1
#define SF_FAN_CHECK 1
#define SF_SPAN_CHECK 1
#define SF_FAN_DEPENDENCIES 1
static void dependency_boundary(void);
#include "../host/main.c"

static unsigned consumed, suppressed, reads, keep, bottom;

void dependency_plot(SrGsu *g) {
    /* Each observed LOOP selects precisely its upcoming PLOT, possibly
     * across a grant break. Do not suppress other commands on this surface. */
    if (consumed != plots) {
        if (++consumed != plots || !nr || g->pc != 0x01a75d)
            fan_fail("missing or reordered scalar PLOT");
        CaptureRow row = runs[nr - 1];
        if (row.x + row.n - remaining - 1 != g->r[1] ||
            row.y != g->r[2] || row.ink != g->colr)
            fan_fail("PLOT disagrees with captured run");
        if (g->r[1] >= keep && g->r[2] < 192 - bottom && (g->colr & 15)) {
            ++suppressed;
            return;  /* Generated code still increments R1. */
        }
    }
    sr_gsu_plot(g);
}

uint8_t dependency_rpix(SrGsu *g) {
    uint8_t value = sr_gsu_rpix(g);  /* Includes the real pixel queue flush. */
    printf("read %d %u %u %u %02x %02x %02x %02x\n", (int)tick, ++reads,
           (uint8_t)g->r[1], (uint8_t)g->r[2], g->scmr, g->scbr, g->por, value);
    return value;
}

static void dependency_boundary(void) {
    /* The measured interval always starts after tick 1. */
    if (tick == 1) {
        keep = option("SF_KEEP_X", 224);
        bottom = option("SF_KEEP_BOTTOM", 0);
        if (keep > 224 || bottom >= 192 || gsu->ram_size != 32768) fan_fail("layout or band");
    }
    /* Hash registers only, excluding pointers, alignment padding and pixel
     * slots. The ordinary host report covers PC, steps, slots and video. */
    const uint32_t cpu[] = {
        g_cpu.A, g_cpu.X, g_cpu.Y, g_cpu.S, g_cpu.D, g_cpu.DB, g_cpu.PB,
        g_cpu.host_return_valid, g_cpu.P, g_cpu.m_flag, g_cpu.x_flag, g_cpu.emulation,
        g_cpu._flag_N, g_cpu._flag_V, g_cpu._flag_Z, g_cpu._flag_C, g_cpu._flag_I, g_cpu._flag_D
    };
    const uint32_t extra[] = {
        gsu->cbr, gsu->ramaddr, gsu->pbr, gsu->rombr, gsu->rambr, gsu->scbr,
        gsu->scmr, gsu->colr, gsu->por, gsu->cfgr, gsu->clsr, gsu->bramr,
        gsu->src, gsu->dst, gsu->romdr, gsu->starting, gsu->jump
    };
    printf("state tick=%d cpu=%08x wram=%08x latches=%08x scratch=%08x\n", (int)tick,
           crc32_compute((const uint8_t *)cpu, sizeof cpu), crc32_compute(g_ram, sizeof g_ram),
           crc32_compute((const uint8_t *)extra, sizeof extra), crc32_compute(gsu->ram, 0x2c00));
    reads = 0;
    if ((unsigned)tick == fan_last) {
        if (plots != consumed || (keep < 224 && !suppressed)) fan_fail("unused suppression");
        printf("runs %u %08x %u %08x %u %u\n", nf,
               crc32_compute((const uint8_t *)captured, nf * sizeof *captured), nr,
               crc32_compute((const uint8_t *)runs, nr * sizeof *runs), inked, suppressed);
    }
}
