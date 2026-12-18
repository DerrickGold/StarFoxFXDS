/* Original-game timing probe. Build with -std=c11 -lz -ldl.
 * Only the libretro v1 ABI declarations used here are required. */
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

struct game_info { const char *path; const void *data; size_t size; const char *meta; };
struct system_info { const char *name, *version, *extensions; bool fullpath, block_extract; };
struct av_info {
    struct { unsigned width, height, max_width, max_height; float aspect; } geometry;
    struct { double fps, sample_rate; } timing;
};
struct variable { const char *key, *value; };

static void fail(const char *msg) {
    fprintf(stderr, "cadence: %s\n", msg);
    exit(1);
}

static unsigned word(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8);
}

#include "checkpoints.h"

static bool detailed;
static bool superfx_set, rgb565, start_held;
static unsigned video_crc, video_callbacks;

static bool environment(unsigned cmd, void *data) {
    switch (cmd) {
    case 3:  /* GET_CAN_DUPE */
        *(bool *)data = true;
        return true;
    case 8:  /* SET_PERFORMANCE_LEVEL */
        return true;
    case 10: /* SET_PIXEL_FORMAT */
        rgb565 = *(int *)data == 2;
        return rgb565;
    case 15: { /* GET_VARIABLE */
        struct variable *v = data;
        if (!strcmp(v->key, "snes9x_overclock_superfx")) {
            v->value = "100%";
            superfx_set = true;
            return true;
        }
        if (!strcmp(v->key, "snes9x_overclock_cycles")) {
            v->value = "disabled";
            return true;
        }
        return false;
    }
    case 17: /* GET_VARIABLE_UPDATE */
        *(bool *)data = false;
        return true;
    default:
        return false;
    }
}

static void video(const void *buf, unsigned width, unsigned height, size_t pitch) {
    ++video_callbacks;
    if (!buf) return;  /* duplicate display */
    if (!rgb565 || width != 256 || height != 224 || pitch < 512)
        fail("expected 256x224 RGB565 output");
    if (detailed)
        for (unsigned y = 0; y < height; ++y)
            memcpy(screen[y], (const uint8_t *)buf + y * pitch, 512);
    video_crc = 0;
    for (unsigned y = 0; y < height; ++y)
        video_crc = crc32(video_crc, (const uint8_t *)buf + y * pitch, width * 2);
}

static void audio(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audio_batch(const int16_t *buf, size_t n) { (void)buf; return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) {
    return port == 0 && device == 1 && index == 0 && id == 3 && start_held;
}

static bool corneria_start(unsigned index) {
    static const unsigned pulses[] = {300, 900, 1200, 1600, 2000, 2400, 3300, 4000};
    for (unsigned j = 0; j < sizeof pulses / sizeof *pulses; ++j)
        if (index >= pulses[j] && index < pulses[j] + 9) return true;
    return false;
}

struct sample { unsigned game, video, vram, page; };
static struct sample samples[6901]; /* indexed by completed retro_run calls */

static void report(unsigned first, unsigned last, double hz) {
    unsigned increments = 0, changes = 0, uploads = 0, flips = 0, previous = 0;
    unsigned intervals[8] = {0};
    for (unsigned i = first + 1; i <= last; ++i) {
        struct sample a = samples[i-1], b = samples[i];
        if (a.game != b.game) {
            if (b.game != ((a.game + 1) & 0xffff))
                fail("counter reset or skipped an update in a measurement window");
            ++increments;
        }
        if (a.video != b.video) {
            ++changes;
            if (previous) {
                unsigned gap = i - previous;
                ++intervals[gap < 7 ? gap : 7];
            }
            previous = i;
        }
        uploads += a.vram != b.vram;
        flips += a.page != b.page;
    }
    double scale = hz / (last - first);
    printf("%4u..%4u  game %3u->%3u  %3u (%5.2f/s)  images %3u (%5.2f/s)"
           "  VRAM changes %4u  page changes %3u  image gaps:", first, last,
           samples[first].game, samples[last].game, increments, increments * scale,
           changes, changes * scale, uploads, flips);
    for (unsigned k = 1; k < 8; ++k)
        if (intervals[k]) printf(" %u%s:%u", k, k == 7 ? "+" : "", intervals[k]);
    putchar('\n');
}

/* dlsym provides function addresses on POSIX. */
#define BIND(result, name, args) \
    result (*name) args = (result (*) args)dlsym(core, "retro_" #name); \
    if (!name) fail("missing retro_" #name)

int main(int argc, char **argv) {
    if (argc < 4 || (strcmp(argv[3], "corneria") && strcmp(argv[3], "attract")))
        fail("usage: cadence <snes9x_libretro> <sf.sfc> corneria|attract [new_trace.csv [frame_dir [tick ...]]]");
    detailed = argc >= 6;
    bool play = !strcmp(argv[3], "corneria");
    unsigned end = play ? 6900 : 4500;
    bool selected[6901] = {false};
    for (int j = 6; j < argc; ++j) {
        char *tail;
        unsigned long tick = strtoul(argv[j], &tail, 10);
        if (*tail || !tick || tick > end) fail("invalid screenshot tick");
        selected[tick] = true;
    }
    static uint8_t rom[1048576];
    FILE *in = fopen(argv[2], "rb");
    if (!in) fail("cannot open ROM");
    if (fread(rom, 1, sizeof rom, in) != sizeof rom || fgetc(in) != EOF ||
        ferror(in) || crc32(0, rom, sizeof rom) != 0x8fc4e6d0u)
        fail("expected unheadered Star Fox (USA) Rev 2, CRC32 8FC4E6D0");
    fclose(in);
    void *core = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!core) fail(dlerror());
    BIND(unsigned, api_version, (void));
    BIND(void, set_environment, (bool (*)(unsigned, void *)));
    BIND(void, set_video_refresh, (void (*)(const void *, unsigned, unsigned, size_t)));
    BIND(void, set_audio_sample, (void (*)(int16_t, int16_t)));
    BIND(void, set_audio_sample_batch, (size_t (*)(const int16_t *, size_t)));
    BIND(void, set_input_poll, (void (*)(void)));
    BIND(void, set_input_state, (int16_t (*)(unsigned, unsigned, unsigned, unsigned)));
    BIND(void, init, (void));
    BIND(void, get_system_info, (struct system_info *));
    BIND(bool, load_game, (const struct game_info *));
    BIND(void, set_controller_port_device, (unsigned, unsigned));
    BIND(void, get_system_av_info, (struct av_info *));
    BIND(size_t, get_memory_size, (unsigned));
    BIND(void *, get_memory_data, (unsigned));
    BIND(void, run, (void));
    BIND(void, unload_game, (void));
    BIND(void, deinit, (void));

    if (api_version() != 1) fail("requires libretro API 1");
    set_environment(environment);
    set_video_refresh(video);
    set_audio_sample(audio);
    set_audio_sample_batch(audio_batch);
    set_input_poll(poll);
    set_input_state(input);
    init();
    struct system_info info;
    get_system_info(&info);
    struct game_info game = {argv[2], rom, sizeof rom, NULL};
    if (!load_game(&game)) fail("core rejected ROM");
    if (!superfx_set) fail("core did not query snes9x_overclock_superfx");
    set_controller_port_device(0, 1);
    struct av_info av;
    get_system_av_info(&av);
    double hz = av.timing.fps;
    printf("%s %s  SuperFX 100%%  %.9f Hz  %s\n", info.name, info.version, hz, argv[3]);

    const uint8_t *wram = get_memory_data(2), *vram = get_memory_data(3);
    if (!wram || !vram || get_memory_size(2) != 131072 || get_memory_size(3) != 65536)
        fail("expected SNES WRAM and VRAM");
    FILE *trace = NULL;
    size_t state_size = 0;
    uint8_t *state = NULL;
    bool (*snapshot)(void *, size_t) = NULL;
    if (detailed) {
        BIND(size_t, serialize_size, (void));
        BIND(bool, serialize, (void *, size_t));
        state_size = serialize_size();
        if (!state_size || !(state = malloc(state_size))) fail("cannot allocate state buffer");
        snapshot = serialize;
    }
    if (argc >= 5) {
        trace = fopen(argv[4], "wx");
        if (!trace) fail("cannot create new trace (file already exists or path unavailable)");
        fputs("tick,start,gameframe,phase_00,word_004a,word_004c,word_18bb,video_crc32,vram_crc32,wram_crc32", trace);
        if (detailed)
            fputs(",pc,p,a,x,y,s,d,db,irq_line,irq_external,nmitimen,htime,vtime,"
                  "inidisp,bgmode,bg12nba,tm,scbr,scmr,sfr,irq_1200,shadow_1260,"
                  "mode_1f0d,ready_1f10,cgram_crc32,oam_crc32,"
                  "bg1sc,bg1x,bg1y,bg2sc,bg2x,bg2y,bg3sc,bg3x,bg3y,"
                  "bg4sc,bg34nba,ts,tmw,tsw,cgwsel,cgadsub,dmap0,bbad0,a1b0,hdmaen,"
                  "vram_page0_crc32,vram_page1_crc32,vram_5800_crc32,vram_e000_crc32,"
                  "gsu_picture_crc32,gsu_ram_crc32,"
                  "vram_5f00,distinct_5f00,vram_5f40,distinct_5f40", trace);
        fputc('\n', trace);
    }
    for (unsigned tick = 1; tick <= end; ++tick) {
        start_held = play && corneria_start(tick - 1);
        video_callbacks = 0;
        run();
        if (video_callbacks != 1) fail("expected one video callback per tick");
        struct sample s = {word(wram + 0x15bb), video_crc, crc32(0, vram, 65536), word(wram + 0x4a)};
        samples[tick] = s;
        if (trace) {
            fprintf(trace, "%u,%u,%u,%u,%04x,%04x,%04x,%08x,%08x,%08lx",
                    tick, (unsigned)start_held, s.game, wram[0], s.page, word(wram + 0x4c),
                    word(wram + 0x18bb), s.video, s.vram, crc32(0, wram, 131072));
            if (detailed) {
                if (!snapshot(state, state_size)) fail("snapshot failed");
                state_row(trace, state, state_size, wram);
                if (selected[tick]) picture(argv[5], tick);
            }
            fputc('\n', trace);
        }
    }
    free(state);
    if (trace && (ferror(trace) || fclose(trace))) fail("trace write failed");
    if (play) {
        report(600, 900, hz);
        report(4200, 4800, hz);
        report(6000, 6900, hz);
    } else {
        report(600, 1200, hz);
        report(1200, 1800, hz);
        report(2100, 4500, hz);
    }
    printf("Final checksums  image %08x  VRAM %08x  WRAM %08lx\n",
           video_crc, samples[end].vram, crc32(0, wram, 131072));
    unload_game();
    deinit();
    dlclose(core);
    return 0;
}
