/* A reference for individual Super FX work units. See README.md. */
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "sites.h"

struct game_info { const char *path; const void *data; size_t size; const char *meta; };
struct variable { const char *key, *value; };

static void fail(const char *msg) {
    fprintf(stderr, "reference error %s\n", msg);
    exit(1);
}

static bool speed_set, start;

static bool environment(unsigned command, void *data) {
    if (command == 3) { *(bool *)data = true; return true; }
    if (command == 8) return true;
    if (command == 10) return *(int *)data == 2;
    if (command == 17) { *(bool *)data = false; return true; }
    if (command != 15) return false;
    struct variable *v = data;
    if (!strcmp(v->key, "snes9x_overclock_superfx")) {
        v->value = "100%";
        speed_set = true;
        return true;
    }
    if (!strcmp(v->key, "snes9x_overclock_cycles")) {
        v->value = "disabled";
        return true;
    }
    return false;
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch) {
    (void)p; (void)w; (void)h; (void)pitch;
}
static void audio(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t batch(const int16_t *p, size_t n) { (void)p; return n; }
static void poll(void) {}
static int16_t input(unsigned p, unsigned d, unsigned index, unsigned id) {
    return p == 0 && d == 1 && !index && id == 3 && start;
}

static void install(uint8_t *rom, const struct checkpoint *site, bool after) {
    /* Stop the CPU on either side of one launch. The CPU copies the
     * exposed GSU registers and shared RAM into observable WRAM.
     * The GSU program and its inputs stay intact. */
    static const uint8_t probe[] = {
        0x78,0xc2,0x30,                    /* SEI, REP #$30 */
        0xa9,0x3f,0x00,0xa2,0x00,0x30,0xa0,0x00,0x10,
        0x54,0x7e,0x00,                    /* $00:3000 -> $7E:1000 */
        0xa9,0xff,0x7f,0xa2,0x00,0x00,0xa0,0x00,0x80,
        0x54,0x7e,0x70,                    /* $70:0000 -> $7E:8000 */
        0xa9,0x81,0x65,0x8d,0x00,0x11,   /* signal completion */
        0xa9,0xef,0xbe,0x8d,0x02,0x11,
        0x80,0xfe                         /* BRA to self */
    };
    const unsigned base = 0xfbd00;
    const uint8_t *p = rom + site->offset;
    if (p[-5] != 0xa9 || p[-4] != (site->entry >> 16) || p[-3] != 0xa2 ||
        word(p - 2) != (uint16_t)site->entry || (site->entry == 0x01ac1d
            ? word(p) != 0x348d || p[2] != 0x30
            : word(p) != 0xe922 || word(p + 2) != 0x7e4e))
        fail("launch site does not match");
    for (unsigned i = 0; i < sizeof probe; ++i)
        if (rom[base + i] != 0xff) fail("probe storage is occupied");
    memcpy(rom + base, probe, sizeof probe);
    unsigned at = after ? site->after : site->offset;
    const uint8_t jump[] = {0x5c, 0x00, 0xbd, 0x1f}; /* JML $1F:BD00 */
    memcpy(rom + at, jump, sizeof jump);
}

#define BIND(ret, name, signature) \
    ret (*name) signature = (ret (*) signature)dlsym(core, "retro_" #name); \
    if (!name) fail("missing retro_" #name)

static bool done(const uint8_t *wram) {
    return word(wram + 0x1100) == 0x6581 && word(wram + 0x1102) == 0xbeef;
}

int main(int argc, char **argv) {
    if ((argc != 5 && argc != 6) || (strcmp(argv[4], "before") && strcmp(argv[4], "after")))
        fail("usage: reference snes9x_libretro sf.sfc site before|after [new_dump.bin]");
    const struct checkpoint *site = NULL;
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i)
        if (!strcmp(argv[3], sites[i].name)) site = sites + i;
    if (!site) fail("unknown site");
    bool after = !strcmp(argv[4], "after");
    static uint8_t rom[ROM_BYTES];
    FILE *fp = fopen(argv[2], "rb");
    if (!fp || fread(rom, 1, sizeof rom, fp) != sizeof rom || fgetc(fp) != EOF || ferror(fp) ||
        crc32(0, rom, sizeof rom) != 0x8fc4e6d0u) fail("need 1 MiB Star Fox US rev 2");
    fclose(fp);
    install(rom, site, after);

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
    BIND(bool, load_game, (const struct game_info *));
    BIND(void, set_controller_port_device, (unsigned, unsigned));
    BIND(size_t, get_memory_size, (unsigned));
    BIND(void *, get_memory_data, (unsigned));
    BIND(void, run, (void));
    BIND(void, unload_game, (void));
    BIND(void, deinit, (void));
    if (api_version() != 1) fail("need libretro v1");
    set_environment(environment);
    set_video_refresh(video);
    set_audio_sample(audio);
    set_audio_sample_batch(batch);
    set_input_poll(poll);
    set_input_state(input);
    init();
    struct game_info game = {argv[2], rom, sizeof rom, NULL};
    if (!load_game(&game) || !speed_set) fail("could not initialize core");
    set_controller_port_device(0, 1);
    const uint8_t *wram = get_memory_data(2);
    if (!wram || get_memory_size(2) != 131072) fail("unexpected WRAM size");
    unsigned tick = 0;
    while (tick < 600 && !done(wram)) {
        start = tick >= 300 && tick < 309; /* First cadence probe input pulse. */
        ++tick;
        run();
    }
    if (!done(wram)) fail("launch site not reached");
    const uint8_t *regs = wram + 0x1000, *ram = wram + 0x8000;
    printf("%06x %s tick %u  RAM %08lx", site->entry, argv[4], tick, crc32(0, ram, RAM_BYTES));
    if (site->entry == 0x01b301 && after) {
        if (memcmp(ram + 0x1000, wram + 65536, 8192))
            fail("CPU copy differs from GSU output");
        printf("  8 KiB copy %08lx", crc32(0, ram + 0x1000, 8192));
    }
    printf("\nR0..15");
    for (unsigned i = 0; i < 16; ++i) printf(" %04x", word(regs + 2 * i));
    printf("  SFR=%04x\n", word(regs + 0x30));
    if (argc == 6) {
        FILE *out = fopen(argv[5], "wbx");
        if (!out || fwrite(regs, 1, REG_BYTES, out) != REG_BYTES ||
            fwrite(ram, 1, RAM_BYTES, out) != RAM_BYTES || fclose(out))
            fail("cannot write new dump");
    }
    unload_game();
    deinit();
    dlclose(core);
}
