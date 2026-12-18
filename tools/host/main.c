/* Run the same generated CPU, GSU and game callbacks on the desktop. The
 * differences from the DS are a resident ROM, software PPU, local SPC700,
 * and a host-sized stack. This is a diagnostic, never a timing reference. */
#define _XOPEN_SOURCE 700
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#include "gsu_adapter.h"
#include "snes/ppu.h"
#include "snes/snes.h"
#include "snesrecomp/game/bootstrap.h"
#include "snesrecomp/game/cpu.h"
#include "snesrecomp/game/runtime.h"
#include "snesrecomp/game_runtime.h"
#include "snesrecomp/support/crc32.h"
#include "support/sha256.h"

static ucontext_t host, guest;
static _Alignas(16) unsigned char stack[8 * 1024 * 1024];
static uint32_t surface[SR_PPU_NATIVE_HEIGHT][SR_PPU_NATIVE_WIDTH];
static uint8_t rom[1024 * 1024];
static SrGsu *gsu;
static Apu *apu;
static volatile sig_atomic_t tick;
#if SNESRECOMP_GSU_PROFILE
#include "work.h"
#endif

#if defined(SF_FAN_CHECK)
#include "../gpu/fan_capture.h"
#elif defined(SF_SPAN_CHECK)
#include "spans.h"
#elif defined(SF_POLYGON_CHECK)
#include "polygon_check.h"
#endif

void RtlApuLock(void) {}
void RtlApuUnlock(void) {}

bool SnesDs_ResolveLaunchPath(const char *argument, char *path, size_t capacity) {
    (void)argument; (void)path; (void)capacity;
    return false;
}

#ifdef __APPLE__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
void *SnesDs_CoroutinePrepare(void *ds_stack, size_t ds_size, void (*entry)(void)) {
    (void)ds_stack; (void)ds_size;
    if (getcontext(&guest)) return NULL;
    guest.uc_stack.ss_sp = stack;
    guest.uc_stack.ss_size = sizeof stack;
    guest.uc_stack.ss_flags = 0;
    guest.uc_link = &host;
    makecontext(&guest, entry, 0);
    return &guest;
}

void SnesDs_CoroutineSwitch(void **save, void *load) {
    if (load != &guest && load != &host) abort();
    *save = load == &guest ? &host : &guest;
    if (swapcontext(*save, load)) abort();
}
#ifdef __APPLE__
#pragma clang diagnostic pop
#endif

/* Keep the failure path independent of stdio locks, including on SIGALRM. */
static void hex(unsigned n) {
    char buf[9];
    for (int i = 7; i >= 0; --i, n >>= 4) buf[i] = "0123456789abcdef"[n & 15];
    buf[8] = ' ';
    (void)write(STDERR_FILENO, buf, sizeof buf);
}
#define MESSAGE(s) (void)write(STDERR_FILENO, s, sizeof(s) - 1)
static void failure(int sig) {
    uint32_t pcs[32];
    int count = sr_block_history(pcs, 32);
    MESSAGE("\nSignal/tick/PB/DB/A/X/Y/S/D/M/X/I (hex) ");
    hex(sig); hex(tick); hex(g_cpu.PB); hex(g_cpu.DB); hex(g_cpu.A);
    hex(g_cpu.X); hex(g_cpu.Y); hex(g_cpu.S); hex(g_cpu.D);
    hex(g_cpu.m_flag); hex(g_cpu.x_flag); hex(g_cpu._flag_I);
    MESSAGE("\nPhase/$1200/$18BB/$1F10/GSU/SFR/SCMR/fault/address ");
    hex(g_ram[0]); hex(g_ram[0x1200]); hex(g_ram[0x18bb]); hex(g_ram[0x1f10]);
    hex(gsu->pc); hex(gsu->sfr); hex(gsu->scmr); hex(gsu->fault); hex(gsu->fault_pc);
    MESSAGE("\nAPU PC/A/X/Y/port0-in/out/port1-in/out/ipl/cycles ");
    hex(apu->spc->pc); hex(apu->spc->a); hex(apu->spc->x); hex(apu->spc->y);
    hex(apu->inPorts[0]); hex(apu->outPorts[0]); hex(apu->inPorts[1]); hex(apu->outPorts[1]);
    hex(apu->romReadable); hex(apu->cycles);
    MESSAGE("\nStack bytes ");
    for (unsigned i = 1; i <= 8; ++i) hex(g_ram[(g_cpu.S + i) & 65535]);
    MESSAGE("\nLast guest blocks ");
    for (int i = 0; i < count; ++i) hex(pcs[i]);
    MESSAGE("\n");
    _exit(128 + sig);
}

static bool bind_picture(void) {
    const SnesRunnerApi *api = sr_runner_get_api(SR_RUNNER_ABI_VERSION);
    SrRunnerHandle *runner = RtlGameRunner();
    SrGenerationSnapshot gen = {.struct_size = SR_GENERATION_SNAPSHOT_V2_SIZE};
    if (!api || api->query_generations(runner, &gen) != SR_RESULT_OK) return false;
    SrPpuOutputBindingRequest b = {
        .struct_size = SR_PPU_OUTPUT_BINDING_REQUEST_V2_SIZE,
        .lifetime_generation = gen.lifetime_generation,
        .kind = SR_PPU_OUTPUT_MAIN, .pixels = (uint8_t *)surface,
        .pitch_bytes = sizeof surface[0], .height_pixels = SR_PPU_NATIVE_HEIGHT,
        .pixel_byte_size = sizeof surface
    };
    return api->bind_ppu_output_surface(runner, &b) == SR_RESULT_OK;
}

static int option(const char *name, int fallback) {
    const char *val = getenv(name);
    return val ? atoi(val) : fallback;
}

static bool save_ppm(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%u %u\n255\n", SR_PPU_NATIVE_WIDTH, SR_PPU_NATIVE_HEIGHT);
    for (unsigned y = 0; y < SR_PPU_NATIVE_HEIGHT; ++y)
        for (unsigned x = 0; x < SR_PPU_NATIVE_WIDTH; ++x) {
            const uint32_t p = surface[y][x];
            fputc((p >> 16) & 255, f); fputc((p >> 8) & 255, f); fputc(p & 255, f);
        }
    return fclose(f) == 0;
}

static bool save_picture(void) { return save_ppm("build/host/frame.ppm"); }

static uint16_t word(unsigned i) { return g_ram[i] | (g_ram[i+1] << 8); }

/* Optional scripted input and pictures, for any host replay:
 *   SF_KEYS=file   "boundary,keys" lines in the runner's --guest-keys
 *                  format (zero-based entry, DS key mask). The mask set at
 *                  boundary B applies from host tick B+1 on.
 *   SF_SHOTS=list  host ticks (comma list, or "every:N") whose picture is
 *                  saved as SF_SHOT_DIR/tick-NNNNN.ppm (default build/host). */
static struct { uint32_t boundary, mask; } *keys_list;
static unsigned keys_count, keys_next;
static uint32_t keys_mask;
static const char *shots_list, *shots_dir;
static int shots_every;

/* RtlRunFrame's packed pad from a DS key mask (snesrecomp-nds main.c). */
static uint32_t snes_pad(uint32_t ds) {
    static const struct { uint16_t ds; uint8_t bit; } map[] = {
        {0x002, 0}, {0x800, 1}, {0x004, 2}, {0x008, 3}, {0x040, 4}, {0x080, 5},
        {0x020, 6}, {0x010, 7}, {0x001, 8}, {0x400, 9}, {0x200, 10}, {0x100, 11},
    };
    uint32_t pad = 0;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; ++i)
        if (ds & map[i].ds) pad |= 1u << map[i].bit;
    return pad;
}

static bool keys_load(void) {
    const char *path = getenv("SF_KEYS");
    shots_list = getenv("SF_SHOTS");
    shots_dir = getenv("SF_SHOT_DIR") ? getenv("SF_SHOT_DIR") : "build/host";
    if (shots_list && !strncmp(shots_list, "every:", 6)) shots_every = atoi(shots_list + 6);
    if (!path) return true;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[128];
    unsigned cap = 0;
    while (fgets(line, sizeof line, f)) {
        unsigned b, m;
        if (sscanf(line, "%u,%u", &b, &m) != 2) continue;  /* header */
        if (keys_count == cap) {
            cap = cap ? 2 * cap : 64;
            keys_list = realloc(keys_list, cap * sizeof *keys_list);
            if (!keys_list) return false;
        }
        if (keys_count && keys_list[keys_count - 1].boundary >= b) return false;
        keys_list[keys_count].boundary = b;
        keys_list[keys_count++].mask = m;
    }
    fclose(f);
    return keys_count > 0;
}

static bool keys_active(void) { return keys_list != NULL; }

static uint32_t keys_pad(int t) {
    while (keys_next < keys_count && keys_list[keys_next].boundary + 1 <= (uint32_t)t)
        keys_mask = keys_list[keys_next++].mask;
    return snes_pad(keys_mask);
}

static bool shot_wanted(int t) {
    if (!shots_list) return false;
    if (shots_every > 0) return t % shots_every == 0;
    char key[16];
    snprintf(key, sizeof key, "%d", t);
    const size_t k = strlen(key);
    for (const char *p = shots_list; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL)
        if (!strncmp(p, key, k) && (p[k] == ',' || !p[k])) return true;
    return false;
}

static bool save_shot(int t) {
    char path[512];
    snprintf(path, sizeof path, "%s/tick-%05d.ppm", shots_dir, t);
    return save_ppm(path);
}

#if defined(SF_PAGER)
#include "pager.h"
#endif
#if defined(SF_CORNERIA)
#include "corneria.h"
#endif
#if defined(SF_CAMPAIGN)
#include "campaign.h"
#endif
#if defined(SF_DRAW_CENSUS)
#include "../gpu/flight.h"
#endif
#if defined(SF_READ_CENSUS)
#include "../gpu/readers.h"
#endif
#if defined(SF_GPU3D_DEV)
#include "../gpu3d/dev.h"
#endif

static void report(const Snes *snes) {
    const Ppu *p = snes->ppu;
    uint32_t pc = 0;
    sr_block_history(&pc, 1);
    printf("tick=%d pc=%06x phase=%02x irq=%02x done=%02x ready=%02x "
           "frame=%04x buffers=%04x/%04x gsu=%06x ins=%" PRIu64 " "
           "display=%02x mode=%u vram=%08x cgram=%08x pixels=%08x gsuram=%08x regs=%08x sfr=%04x queue=%08x\n",
           (int)tick, pc, g_ram[0], g_ram[0x1200], g_ram[0x18bb], g_ram[0x1f10],
           word(0x15bb), word(0x4a), word(0x4c), gsu->pc, gsu->instructions,
           p->inidisp, PPU_mode(p), crc32_compute((const uint8_t *)p->vram, sizeof p->vram),
           crc32_compute((const uint8_t *)p->cgram, sizeof p->cgram),
           crc32_compute((const uint8_t *)surface, sizeof surface),
           crc32_compute(gsu->ram, gsu->ram_size),
           crc32_compute((const uint8_t *)gsu->r, sizeof gsu->r), gsu->sfr,
           crc32_compute((const uint8_t *)gsu->pixels, sizeof gsu->pixels));
    /* Optional: all 128 KiB of WRAM at the tick boundary (tools/contact). */
    static int wram = -1;
    if (wram < 0) wram = getenv("SF_WRAM_CRC") != NULL;
    if (wram) printf("wram tick=%d crc=%08x\n", (int)tick, crc32_compute(g_ram, 0x20000));
    /* Optional: the BG1 setup the scanout used (tools/gpu3d). */
    static int bg = -1;
    if (bg < 0) bg = getenv("SF_PPU_REPORT") != NULL;
    unsigned high[2] = {0, 0};
    if (bg)
        for (int l = 0; l < 2; ++l)
            for (unsigned i = 0; i < 32u * 32u; ++i)
                high[l] += (p->vram[((p->bgXsc[l] & 0xfcu) << 8 | i) & 0x7fffu] >> 13) & 1u;
    if (bg)
        printf("ppu tick=%d phase=%02x mode=%u bg1sc=%02x nba=%04x hofs1=%u vofs1=%u hofs2=%u vofs2=%u tm=%02x "
               "ts=%02x bgmode=%02x mid=%04x high1=%u high2=%u\n", (int)tick, g_ram[0], PPU_mode(p), p->bgXsc[0], p->bgTileAdr,
               p->hScroll[0] & 0x3ff, p->vScroll[0] & 0x3ff, p->hScroll[1] & 0x3ff, p->vScroll[1] & 0x3ff,
               p->screenEnabled[0], p->screenEnabled[1], p->bgmode,
               p->vram[((p->bgXsc[0] & 0xfcu) << 8 | (12u * 32u + 16u)) & 0x7fffu], high[0], high[1]);
}

/* SF_APU_LOG=path: every CPU port write and S-DSP register write with
 * its host tick, for comparing sequences by value across builds. */
static FILE *apu_log;
static void apu_event(void *context, SrRunnerHandle *runner, const SrAudioTraceEvent *e)
{
    (void)context;
    (void)runner;
    if (e->type == SR_AUDIO_TRACE_CPU_PORT_WRITE)
        fprintf(apu_log, "%d w%u %02x\n", tick, e->port, e->value);
    else if (e->type == SR_AUDIO_TRACE_DSP_WRITE)
        fprintf(apu_log, "%d d%02x %02x\n", tick, e->dsp_address, e->value);
}

/* SF_ARAM_DUMP=prefix: ARAM after each tick listed in SF_ARAM_TICKS
 * (comma separated), as prefix-TICK.aram. */
static void dump_aram(const Apu *a)
{
    const char *prefix = getenv("SF_ARAM_DUMP"), *list = getenv("SF_ARAM_TICKS");
    if (!prefix || !list) return;
    for (const char *p = list; *p; ) {
        char *end;
        const long t = strtol(p, &end, 10);
        if (end == p) return;
        if (t == tick) {
            char path[512];
            snprintf(path, sizeof path, "%s-%d.aram", prefix, (int)tick);
            FILE *out = fopen(path, "wb");
            if (out) { fwrite(a->ram, 1, 0x10000, out); fclose(out); }
            return;
        }
        p = *end == ',' ? end + 1 : end;
    }
}

static bool log_apu(void)
{
    const char *path = getenv("SF_APU_LOG");
    if (!path) return true;
    const SnesRunnerApi *api = sr_runner_get_api(SR_RUNNER_ABI_VERSION);
    const SrAudioTraceSubscription sub = {
        .struct_size = SR_AUDIO_TRACE_SUBSCRIPTION_V2_SIZE, .callback = apu_event,
        .event_mask = SR_AUDIO_TRACE_MASK_CPU_PORT_WRITE | SR_AUDIO_TRACE_MASK_DSP_WRITE,
    };
    uint64_t id;
    return (apu_log = fopen(path, "w")) && api &&
           api->subscribe_audio_trace(RtlGameRunner(), &sub, &id) == SR_RESULT_OK;
}

int SnesDs_Run(const SnesDsGame *game) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const int ticks = option("SF_TICKS", 300), interval = option("SF_INTERVAL", 10);
    int pulse = option("SF_START", 0), timeout = option("SF_TIMEOUT", 10);
    if (ticks < 1 || interval < 1 || timeout < 1 || !game->gsu) return 2;
    const char *rom_path = getenv("ROM") ? getenv("ROM") : "sf.sfc";
    FILE *fp = fopen(rom_path, "rb");
    if (!fp || fread(rom, 1, sizeof rom, fp) != sizeof rom || fgetc(fp) != EOF || ferror(fp)) {
        fprintf(stderr, "Supply a 1 MiB input via ROM=path\n");
        return 2;
    }
    fclose(fp);
    uint8_t digest[32];
    char hash[65];
    sha256_compute(rom, sizeof rom, digest);
    for (unsigned i = 0; i < sizeof digest; ++i) snprintf(hash + 2*i, 3, "%02x", digest[i]);
    if (strcmp(hash, game->gsu->program->image_sha256)) {
        fprintf(stderr, "Wrong ROM for generated GSU\n");
        return 2;
    }
    const RtlGameModule *module = game->module;
#if SNESRECOMP_GSU_PROFILE
    static RtlGameModule measured;
    static RtlGameExecutionApi execution;
    measured = *module;
    execution = *module->execution;
    guest_checkpoint = execution.execution_checkpoint;
    if (!guest_checkpoint) return 3;
    execution.execution_checkpoint = profile_checkpoint;
    measured.execution = &execution;
    module = &measured;
#endif
    if (RtlRegisterGame(module) != SR_RESULT_OK) return 3;
#if defined(SF_PAGER)
    Snes *snes = pager_init(rom_path);
#else
    Snes *snes = SnesInit(rom, sizeof rom);
#endif
    if (!snes || !SnesDs_GsuAttach(snes->cart, game->gsu)) return 4;
    gsu = game->gsu->state;
    apu = snes->apu;
    signal(SIGABRT, failure);
    signal(SIGALRM, failure);
    alarm((unsigned)timeout);
    if (!game->boot() || !bind_picture() || !log_apu()) return 5;
    if (!keys_load()) return 2;
#if defined(SF_SPAN_CHECK)
    sr_gsu_set_region_hook(gsu, draw_span, NULL);
#elif defined(SF_POLYGON_CHECK)
    sr_gsu_set_region_hook(gsu, check_polygon, NULL);
#endif
#if SNESRECOMP_GSU_PROFILE
    int cap = option("SF_SPLIT_CAP", 0);
    if (cap < 0 || !split_init((unsigned)cap)) return 2;
    after_tick = option("SF_AFTER", 48);
    through_tick = option("SF_THROUGH", 1276);
    if (after_tick < 0 || after_tick >= through_tick || through_tick > ticks) return 2;
    previous = gsu->instructions;
#endif
#if defined(SF_FAN_CHECK)
    fan_first = option("SF_AFTER", 0);
    fan_last = option("SF_THROUGH", 0);
    if (!fan_first || fan_first >= fan_last || fan_last > (unsigned)ticks) return 2;
#endif
#if defined(SF_DRAW_CENSUS)
    watch_first = option("SF_AFTER", 0);
    watch_last = option("SF_THROUGH", 0);
    const char *path = getenv("SF_DRAW_CSV");
    if (!path || !(census_output = fopen(path, "w"))) return 9;
    fputs("tick,pixel_writes,rows,quads,other_attempts,reads,reads_after_write\n", census_output);
#endif
#if defined(SF_READ_CENSUS)
    if (!readers_init()) return 9;
#endif
#if defined(SF_GPU3D_DEV)
    dev_init();
#endif
    for (tick = 1; tick <= ticks; ++tick) {
        alarm((unsigned)timeout);
        uint32_t pad = pulse > 0 && tick >= pulse && tick - pulse < 9 ? 8u : 0;
#if defined(SF_CORNERIA)
        pad = corneria_pad(snes->ppu);
#elif defined(SF_CAMPAIGN)
        pad = snes_pad(campaign_keys(snes->ppu));
#endif
        if (keys_active()) pad = keys_pad(tick);
        if (game->pad) pad = game->pad(pad, tick - 1);
        (void)RtlRunFrame(pad);
        dump_aram(snes->apu);
        if (!RtlGameDrawPpuFrame()) return 6;
        if (game->frame_end) game->frame_end();
        if (gsu->fault) abort();
        if (shot_wanted(tick) && !save_shot(tick)) return 7;
#if defined(SF_FAN_CHECK)
        fan_boundary();
#endif
#if defined(SF_DRAW_CENSUS)
        census_boundary();
#endif
#if defined(SF_READ_CENSUS)
        readers_boundary();
#endif
#if defined(SF_PAGER)
        pager_boundary();
#endif
#if SNESRECOMP_GSU_PROFILE
        work_tick();
#endif
#if defined(SF_READ_CENSUS)
        readers_report_begin();
#endif
        if (tick == 1 || tick == ticks || tick % interval == 0) report(snes);
#if defined(SF_READ_CENSUS)
        readers_report_end();
#endif
    }
    alarm(0);
#if defined(SF_GPU3D_DEV)
    dev_finish();
#endif
#if defined(SF_DRAW_CENSUS)
    if (ferror(census_output) || fclose(census_output)) return 9;
#endif
#if defined(SF_READ_CENSUS)
    if (!readers_finish()) return 9;
#endif
    if (option("SF_CAPTURE", 0) && !save_picture()) return 7;
#if defined(SF_SPAN_CHECK)
    span_report();
#elif defined(SF_POLYGON_CHECK)
    polygon_report();
#endif
#if SNESRECOMP_GSU_PROFILE
    if (!save_work() || !save_blocks() || !save_grants()) return 8;
#endif
#if defined(SF_PAGER)
    if (!pager_report()) return 9;
#endif
    SnesShutdown();
    return 0;
}
