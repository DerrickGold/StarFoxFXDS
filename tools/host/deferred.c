/* Exercise the actual scheduler without putting test hooks in the cartridge.
 * Link this translation unit in place of port/game.o in the host harness. */
#define cpu_yield_execution simulate_frame
#define main sf_cartridge_main
#include "game.c"
#undef main
#undef cpu_yield_execution

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "Deferred drawing check failed at line %d: %s\n", __LINE__, #expr); \
    exit(1); \
} } while (0)

/* Simulate a driver that keeps the sound command pending across every NMI.
 * The game must still resume the upload at the original deadline. */
static unsigned frames;
void simulate_frame(void (*yield_to_host)(void *), void *context)
{
    REQUIRE(yield_to_host == suspend && !context);
#if SF_UPLOAD
    REQUIRE(++frames <= SF_UP_CLIP);
    sf_up_command = ++g_sf.ticks;
#else
    REQUIRE(0);
#endif
}

#if SF_UPLOAD
static void check_upload_wait(uint32_t command, uint32_t now, unsigned expected)
{
    frames = 0;
    g_sf.ticks = now;
    sf_up_command = command;
    sf_up_finish_clip(0x03b109);
    REQUIRE(frames == expected && !sf_up_command);
    if (expected) REQUIRE(resume_pc == 0x03b109);
    g_sf.ticks = 0;
}
#endif

enum { usable = SR_GSU_LINE_CLOCKS - SR_GSU_REFRESH };

static void start_drawing(unsigned pace, unsigned cost)
{
    static Snes snes;
    g_snes = &snes;
    g_sf.done = 0;
    gsu = (SrGsu){ .sfr = SR_GSU_GO, .scmr = SR_GSU_RON, .clsr = pace == 925 };
    timing = (SrGsuTiming){ .last_line = UINT32_MAX };
    pending.charge = EMPTY_BLOCK;
    sr_gsu_calendar(&timing, 0, NULL, 0);
    sf_g3.stop = 0xb602;  /* A drawing with a plain STOP, no scene upload. */
    sf_g3.active = true;
    sf_g3.remaining = cost;
    run_grant(pace, false, false, false);
    REQUIRE(timing.issued == pace && gsu.instructions == pace && timing.defer_for);
}

static void finished(unsigned cost)
{
    REQUIRE(!sf_g3.active && !sf_g3.remaining && !timing.running);
    REQUIRE(!(gsu.sfr & SR_GSU_GO) && (gsu.sfr & SR_GSU_IRQ));
    REQUIRE(g_sf.done == 1 && gsu.instructions == cost);
    settle_drawing();
    REQUIRE(g_sf.done == 1 && gsu.instructions == cost);
}

int main(void)
{
#if SF_UPLOAD
    check_upload_wait(0, 2, 0);
    check_upload_wait(5, 65, 0);
    check_upload_wait(5, 50, 15);
    check_upload_wait(5, 5, 60);
    check_upload_wait(UINT32_MAX - 9, 5, 45);
    puts("Voice upload wait passed with a pending command and tick wrap");
#endif
    const unsigned rates[] = {370, 925};
    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
        const unsigned pace = rates[i];
        /* One launch line plus the 16384-unit poll alone is insufficient.
         * Credit from the skipped lines makes this poll complete the job. */
        const unsigned cost = pace == 925 ? 20000 : 18000;
        start_drawing(pace, cost);
        timing.concurrent = 9u * usable;
        REQUIRE(sr_gsu_deferred(&timing, pace));
        run_grant(pace, true, false, false);
        finished(cost);
        REQUIRE(timing.issued == cost);

        /* Credit alone can reach STOP. A second grant would run past it. */
        start_drawing(pace, 4u * pace);
        timing.concurrent = 5u * usable;
        run_grant(pace, true, true, false);
        finished(4u * pace);

        start_drawing(pace, cost);
        timing.concurrent = 9u * usable;
        end_period(23);
        REQUIRE(gsu.instructions == 9u * pace && timing.running && !timing.issued);
        finish_scanout();
        REQUIRE(gsu.instructions == 9u * pace && !g_sf.done);
        run_grant(pace, true, false, false);
        finished(cost);
    }

    /* A lower new rate must not erase work earned at the old rate. */
    start_drawing(925, 20000);
    timing.concurrent = 9u * usable;
    gsu.clsr = 0;
    run_grant(370, false, false, false);
    REQUIRE(timing.charged == 9u * 925 && gsu.instructions == timing.charged);
    run_grant(370, true, false, false);
    finished(20000);
    puts("Deferred Super FX drawings passed at both rates, early polls, STOP and period changes");
    return 0;
}
