/* Debug builds only: start the campaign at stage N of the route picked on
 * the map. Once stage 1 runs, the stage counter $16D6 is set
 * just below the wanted stage and $1FD2 reports the stage as won, as the
 * game does after a boss. The stage loop at $02:E3CB then counts up and
 * goes to the map, so the zoom, the briefing, the sound uploads and the
 * level script are the game's own. Writes guest state: never for a
 * release or a comparison with the original.
 *
 * Stage 255 ends stage 1 as a game over with two continues left, which
 * leads to the Continue screen.
 *
 * tools/warp.sh writes the settings into a debug cartridge. On the host
 * SF_WARP sets N, SF_COURSE the route (0 to 2), SF_SHIELD=1 keeps the
 * shield ($0396) full and SF_STAGE_TICKS wins every stage after that many
 * ticks (tools/host/tour.sh). */
static volatile struct {
    char tag[8];
    uint8_t stage, course, shield, spare;
    uint32_t ticks;
} sf_warp __attribute__((used)) = {"SFWARP1", 0, 255, 0, 0, 0};

static uint32_t sf_warp_pad(uint32_t pad, uint32_t frame)
{
    (void)frame;
    static unsigned running;
#ifdef SF_HOST
    static bool ready;
    if (!ready) {
        const char *s = getenv("SF_WARP"), *c = getenv("SF_COURSE"), *t = getenv("SF_STAGE_TICKS");
        ready = true;
        if (s) sf_warp.stage = (uint8_t)atoi(s);
        if (c) sf_warp.course = (uint8_t)atoi(c);
        if (t) sf_warp.ticks = (uint32_t)atoi(t);
        sf_warp.shield = getenv("SF_SHIELD") != NULL;
    }
#endif
    const unsigned stage = sf_warp.stage, course = sf_warp.course, ticks = sf_warp.ticks;
    /* $1FF9 is the bank of the stage script the map looked up. */
    const bool level = g_ram[0x1ff9] && PPU_mode(g_snes->ppu) == 2 && g_ram[0x1ff4] == g_ram[0x1ff9];
    running = level ? running + 1 : 0;
    /* The map shows its route choice as stage 10. */
    if (course < 3 && (!g_ram[0x16d6] || g_ram[0x16d6] == 10)) g_ram[0x16d8] = (uint8_t)course;
    if (sf_warp.shield && running > 300 && g_ram[0x396]) g_ram[0x396] = 40;
    if (stage == 255 && running == 60) {
        g_ram[0x1898] = 2;
        g_ram[0x1fd2] = 10;
    } else if (stage > 1 && running == 60 && !g_ram[0x16d6] && !g_ram[0x1fd2]) {
        g_ram[0x16d6] = (uint8_t)(stage - 2);
        g_ram[0x1fd2] = 1;
    } else if (ticks && running == ticks && !g_ram[0x1fd2])
        g_ram[0x1fd2] = 1;
    return pad;
}
