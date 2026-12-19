/* Opt-in host replay only (tools/host/campaign.sh). The campaign from
 * power-on: opening, title, controls screen (Start shows the TRAINING /
 * GAME selector, Down picks GAME, Start), the mission map, the Corneria
 * intro and launch, then the first level with some play: the ship
 * steered left and right. Hand-written test input.
 *
 * SF_CAMPAIGN_PLAY=fire or both also taps the blaster (Y). The object
 * handlers that shots install ($06:A21D, $06:8783 from $1F:D32F with m=1
 * x=0) are now listed statically in recomp/bank06.cfg. SF_CAMPAIGN_PLAY=all
 * adds Up and Down to the steering and holds one of A, B, X, L and R in
 * turn for 16 ticks of every 240. After a game over the route is taken
 * once more from the controls screen.
 *
 * Each step waits for a guest state (display mode, phase byte $00 and
 * GAMEFRAME $15BB) rather than a tick, so the same route works when the
 * schedule moves (GPU3D=1). Returns a DS key mask (A=1, B=2, Select=4,
 * Start=8, Right=$10, Left=$20, Up=$40, Down=$80, R=$100, L=$200, X=$400,
 * Y=$800) and prints every change, which tools/host/campaign.sh turns
 * into the runner's --guest-keys file. No writes to guest state. */
enum { CAMPAIGN_START = 0x008, CAMPAIGN_DOWN = 0x080, CAMPAIGN_LEFT = 0x020,
       CAMPAIGN_RIGHT = 0x010, CAMPAIGN_FIRE = 0x800, CAMPAIGN_UP = 0x040 };

static uint32_t campaign_keys(const Ppu *p) {
    static const struct {
        unsigned mode, phase, frame, keys;
        const char *what;
    } step[] = {
        {2, 0x04, 39, CAMPAIGN_START, "opening: Start"},
        {1, 0x00, 170, CAMPAIGN_START, "title: Start"},
        {1, 0x18, 43, CAMPAIGN_START, "controls: Start shows TRAINING / GAME"},
        {1, 0x18, 69, CAMPAIGN_DOWN, "controls: Down picks GAME"},
        {1, 0x00, 102, CAMPAIGN_START, "controls: Start enters the game"},
        {3, 0x08, 191, CAMPAIGN_START, "map: Start picks Corneria"},
        {3, 0x22, 191, CAMPAIGN_START, "Corneria intro: Start launches"},
    };
    enum { STEPS = sizeof step / sizeof step[0] };
    static unsigned next, left, swaps, since_swap, level_tick;
    static int last_page = -1;
    static bool scramble, restarted;
    /* SF_CAMPAIGN_MODE=training keeps TRAINING selected: skip Down, then
     * play from the first mode 2 screen after the controls screen. */
    static int training = -1;
    if (training < 0) {
        const char *route = getenv("SF_CAMPAIGN_MODE");
        training = route && !strcmp(route, "training");
    }
    const unsigned mode = PPU_mode(p), phase = g_ram[0], frame = word(0x15bb);
    uint32_t keys = 0;
    if (training) {
        if (next == 3 && !left) next = 4;
        if (next == 5 && !left) {
            next = STEPS;
            scramble = true;
        }
    }
    /* After a game over the game returns to the controls screen. Take the
     * route from there once more, from step 3. */
    if (level_tick && !restarted && mode == 1 && phase == 0x18 && frame < 43) {
        fprintf(stderr, "Route restart at host tick %d\n", (int)tick);
        restarted = true;
        next = 2;
        left = swaps = since_swap = level_tick = 0;
        last_page = -1;
        scramble = false;
    }
    /* After a game over Start on the controls screen can go straight to
     * the map. Skip ahead when a later step's state appears. */
    if (restarted && !left)
        for (unsigned k = next + 1; k < STEPS; ++k)
            if (mode == step[k].mode && phase == step[k].phase && frame == step[k].frame) {
                next = k;
                break;
            }
    if (left) {
        --left;
        keys = step[next - 1].keys;
    } else if (next < STEPS && mode == step[next].mode && phase == step[next].phase &&
               frame == step[next].frame) {
        /* The launch is taken once the intro has drawn its 41 pictures. */
        bool ready = true;
        if (next == STEPS - 1) {
            const int page = word(0x4a);
            if (last_page >= 0 && page != last_page) {
                ++swaps;
                since_swap = 0;
            }
            last_page = page;
            ready = swaps >= 41 && ++since_swap >= 3;
        }
        if (ready) {
            fprintf(stderr, "Route step %u at host tick %d: %s\n", next + 1, (int)tick, step[next].what);
            keys = step[next++].keys;
            left = 8;
        }
    } else if (next == STEPS) {
        /* Launch cutscene (mode 1), then the level (mode 2). */
        if (mode == 1) scramble = true;
        if (scramble && mode == 2 && !level_tick) {
            level_tick = (unsigned)tick;
            fprintf(stderr, "Route level 1 at host tick %d\n", (int)tick);
        }
        /* Later stages: the map and the zoom wait for Start (port/warp.h). */
        static unsigned waiting;
        waiting = level_tick && mode == 3 ? waiting + 1 : 0;
        if (waiting && waiting % 120 >= 111) keys |= CAMPAIGN_START;
        static unsigned stage;
        if (level_tick && mode == 2 && g_ram[0x16d6] != stage) {
            stage = g_ram[0x16d6];
            fprintf(stderr, "Route stage %u at host tick %d\n", stage + 1, (int)tick);
            level_tick = (unsigned)tick;
        }
        /* SF_CAMPAIGN_PLAY=steer (default), fire, both, all or none. */
        static int fire = -1, steer, all;
        if (fire < 0) {
            const char *play = getenv("SF_CAMPAIGN_PLAY");
            if (!play) play = "steer";
            all = !strcmp(play, "all");
            fire = all || !strcmp(play, "fire") || !strcmp(play, "both");
            steer = all || !strcmp(play, "steer") || !strcmp(play, "both");
        }
        if (level_tick && mode != 3 && (unsigned)tick >= level_tick + 200) {
            const unsigned t = (unsigned)tick - level_tick - 200;
            if (fire && t % 12 < 6) keys |= CAMPAIGN_FIRE;
            if (steer && t >= 200) {
                const unsigned s = (t - 200) % 240;
                if (s < 30) keys |= CAMPAIGN_LEFT;
                else if (s >= 120 && s < 150) keys |= CAMPAIGN_RIGHT;
            }
            if (all && t >= 200) {
                static const uint32_t extra[] = {0x001, 0x002, 0x400, 0x200, 0x100}; /* A B X L R */
                const unsigned s = (t - 200) % 240, cycle = (t - 200) / 240;
                if (s >= 60 && s < 76) keys |= extra[cycle % 5];
                if (s >= 90 && s < 105) keys |= CAMPAIGN_DOWN;
                if (s >= 200 && s < 215) keys |= CAMPAIGN_UP;
            }
        }
    }
    static uint32_t previous;
    if (keys != previous) {
        fprintf(stderr, "Route keys %u from host tick %d\n", (unsigned)keys, (int)tick);
        previous = keys;
    }
    return keys;
}
