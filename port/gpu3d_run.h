/* GPU3D prototype (make GPU3D=1, off by default). Included once by the
 * game adapter. From power-on, every launch of the Super FX shape
 * renderer at $01:AC1D runs the native renderer (gpu3d.h) instead of the
 * GSU program, which the cartridge does not hold. The launch keeps its place in the schedule: it
 * retires a number of Super FX instructions chosen by the pace, then
 * stops with the renderer's guest-visible RAM results in place. The scene
 * goes to the DS geometry engine at the picture flip (the page swap), or
 * at the next launch if that comes first, with the colours CGRAM holds
 * then, and the library swaps it in with the frame that shows the flip
 * (SnesDs_VideoHwQueue3dSwap), so the 3D picture and the other layers
 * change at the same VBlank. It shows on
 * DS BG0, shifted by BG1's scroll, just behind BG1's low half: the library
 * keeps that half on DS BG3, so what the game draws into the picture after
 * the scene (comm-box faces) stays in front.
 *
 * Pace: GPU3D_PACE=model (default) uses a duration fitted on the host
 * from the scene size (tools/gpu3d/README.md). GPU3D_PACE=oracle, a
 * debug-only measurement aid, replays the instruction count of each
 * launch recorded by the host probe for the Corneria flight replay.
 *
 * The 3D layer is off after a picture flip that no launch of $01:AC1D
 * drew (another Super FX program's picture on BG1) and while the screen
 * is in a mode other than 1 or 2 (the map, the briefing).
 *
 * Textures (explosions, sparks): at boot the four texture sheets are
 * decoded from the ROM into DS VRAM bank D, the 3D texture slot the
 * library lends with SNESDS_3D_TEXTURES (the ARM7 sample cache keeps bank
 * C). Textured faces and billboards draw as 16-colour textures whose
 * palette is CGRAM palette 7 at the flip, like the flat colours, staged
 * into texture palette memory (bank G) for the next VBlank. */
#ifndef STARFOXDS_GPU3D_RUN_H
#define STARFOXDS_GPU3D_RUN_H

#if !defined(SF_HOST) && SNESRECOMP_ROM_PAGING && !SNESRECOMP_ROM_SHADOW
/* The Super FX reader's physical offsets are the pager's (gsu.c). */
#include "snesrecomp/platform_hooks.h"
#define G3_ROM_COPY(offset, dest, size) sr_platform_rom_copy(offset, dest, size)
#endif
#if !defined(SF_HOST)
/* The adapter is built small, in Thumb. The renderer runs once per picture
 * over every point and face: ARM code has the long multiplies it needs. */
#pragma GCC push_options
#pragma GCC target("arm")
#pragma GCC optimize("O2")
#include "gpu3d.h"
#include "text.h"
#include "planet.h"
#include "wipe.h"
#include "picture.h"
#if SF_GLIDE
#include "glide.h"
#endif
#pragma GCC pop_options
#else
#include "gpu3d.h"
#include "text.h"
#include "planet.h"
#include "wipe.h"
#include "picture.h"
#endif
#if SF_GPU3D_ORACLE
#include "sf_gpu3d_oracle.h"
#endif
#include "snes/ppu.h"
#include "snes/snes.h"
extern Snes *g_snes;
#if !defined(SF_HOST)
#include <nds.h>
#if SF_GLIDE
#include <stdio.h>
#endif
extern u32 SnesDs_Clock(void);
void SnesDs_VideoHwSet3dLayer(int bg1_half);
void SnesDs_VideoHwQueue3dSwap(uint32_t flush_mode);
void SnesDs_VideoHwIssue3dSwap(void);
bool SnesDs_VideoHwWrite3dMemory(int target, uint32_t offset, const void *src, uint32_t bytes);
void *SnesDs_VideoHwStage3dUpload(int target, uint32_t offset, uint32_t bytes);
void SnesDs_VideoHwCommit3dUploads(void);
#if SF_GLIDE
void SnesDs_VideoHwSet3dRefresh(void (*hook)(bool scene));
void SnesDs_VideoHwGlide(int part);
#endif
#if SF_PRESENT
/* PRESENT=1: the library publishes a frame only when SNES state changes.
 * The 3D scene is the game's own drawing, so ask for its frames. */
void SnesDs_VideoHwRequestPresent(void);
#define SF_G3_PRESENT() SnesDs_VideoHwRequestPresent()
#endif
#else
#include <stdio.h>
#include <stdlib.h>
#endif
#ifndef SF_G3_PRESENT
#define SF_G3_PRESENT() ((void)0)
#endif

/* Readable with melonds-stock --dump, like g_sf. */
volatile struct {
    uint32_t launches, native, incomplete, skipped, fail_bits, flips, submitted;
    uint32_t prims, peak_prims, peak_words, billboards, textured;
    uint32_t render_ticks, peak_render_ticks, submit_ticks, peak_submit_ticks, owed, modelled;
    uint32_t early_swaps, odd_screens, foreign_flips;
    /* Drawn billboards and textured faces, texture palette uploads and
     * scenes that kept an older palette (staging full). */
    uint32_t sprites, texfaces, palettes, palette_misses;
    uint32_t texts;  /* message text programs run natively */
    uint32_t pictures;  /* planets and pictures of the map (planet.h) */
    uint32_t picture_ticks, peak_picture_ticks;
    uint32_t held;  /* instructions waited for the picture limit */
} g_sf_gpu3d __attribute__((used));

/* Scenes drawn and not sent yet, oldest first. Sending one while the swap of
 * the picture before it waits for a VBlank would block the CPU until then,
 * so a scene is sent at its own flip and the next one uses the other buffer. */
#if SF_GLIDE && !defined(SF_HOST)
/* GLIDE=1 draws the scene on screen again and again (glide.h), so that one
 * stays untouched as well, and so does the one that replaces it next. */
enum { SF_G3_SCENES = 4 };
static SfShow sf_g3_shows[SF_G3_SCENES];
static SfGlide sf_g3_glide;
static uint16_t sf_g3_steps[37];
static volatile uint8_t sf_g3_mode = SF_GLIDE_START;
static const SfShow *volatile sf_g3_flipped;  /* the scene of the last flip */
static volatile bool sf_g3_blank;  /* the layer is off: draw an empty picture */
static void sf_g3_refresh(bool scene);
/* Readable with melonds-stock --dump. */
volatile struct {
    uint32_t drawn, starts, cuts, dropped, ticks, peak_ticks, step;
} g_sf_glide __attribute__((used));
#else
enum { SF_G3_SCENES = 2 };
#endif
static G3Scene sf_g3_scenes[SF_G3_SCENES];
static struct {
    uint32_t ordinal, remaining;
    bool enabled, active, layer_on;
    uint8_t next, pending;  /* the buffer to draw into, finished scenes */
    int8_t due;  /* a flip seen after a scanout, applied at the next call */
    uint16_t page;
    /* fin: a launch has finished. ready: the one the guest handed over at
     * phase 6 ($18, $1E), which the next flip shows. */
    bool fin, ready;
    bool one;  /* the active scene is the Continue screen's model */
    /* The STOP of the active program, bank 1, or 0 for a 3D scene. Its
     * picture is already drawn: message text or a picture of the map. */
    uint16_t stop;
} sf_g3;

static uint32_t sf_g3_model(const G3Scene *s)
{
    /* $01:840A does not clear pictures or walk the object list. */
    const uint32_t fixed = sf_g3.one ? 1800u : 42270u;
    /* Fitted to every native launch of two host replays from power-on
     * (tools/gpu3d/README.md). */
    return fixed + 187u * s->vertices + 383u * s->faces + 627u * s->lines + s->area * 277u / 128u +
           51u * s->rows + 4975u * s->culled + 2900u * s->flown + (s->stars_ran ? 9796u : 0u) +
           s->extra;
}

/* LIMIT: at most this many pictures a second in flight, 0 for no limit. The
 * game moves everything once per picture, so this is also its speed. */
#ifndef SF_LIMIT
#define SF_LIMIT 0
#endif
enum { SF_LIMIT_LEAST = 10, SF_LIMIT_MOST = 20 };
static uint8_t sf_g3_limit = SF_LIMIT;

/* The Super FX instructions this drawing takes longer, so that drawings end
 * at most once per period on average. One that ends late by up to a tick does
 * not move the next one. Only pictures with the status bars count: scenes that
 * follow their music keep their own pace. */
static uint32_t sf_g3_hold(const SrGsu *g, const G3Scene *s, uint32_t length)
{
    if (!sf_g3_limit) return 0;
    static uint32_t due;  /* in 1/256 ticks */
    /* 262 lines a tick, and the instructions of a line as in schedule.h. */
    const uint32_t tick = 262u * (g->clsr ? 925u : 370u);
    const uint32_t end = (g_sf.ticks << 8) + (length << 5) / (tick >> 3);
    const uint32_t period = 15386u / sf_g3_limit;  /* 60.1 ticks a second */
    const int32_t early = (int32_t)(due - end);
    if (!s->hud_ran || sf_g3.one || early > (int32_t)period) {
        due = end + period;
        return 0;
    }
    if (early <= 0) {
        due = (early < -256 ? end - 256u : due) + period;
        return 0;
    }
    due += period;
    return (uint32_t)early * (tick >> 3) >> 5;
}

/* The picture the game shows on BG1: 224x192, 4bpp, at $2C00, in a mode
 * where the DS 3D layer can take BG1's place. */
static bool sf_g3_screen_ok(const SrGsu *g)
{
    const unsigned mode = PPU_mode(g_snes->ppu);
    return (mode == 1 || mode == 2) && g->scbr == 0x0b && (g->scmr & 0x27u) == 0x21u;
}

#if defined(SF_HOST)
/* SF_GPU3D_LOG: one line per launch (host diagnostics only). */
static void sf_g3_log(const G3Scene *s, bool native)
{
    static FILE *log;
    static int open = -1;
    if (open < 0) {
        const char *p = getenv("SF_GPU3D_LOG");
        open = p && *p && (log = fopen(p, "w")) != NULL;
        if (open) fputs("launch,tick,mode,native,fail,prims,model\n", log);
    }
    if (open)
        fprintf(log, "%u,%u,%u,%d,%#x,%u,%u\n", sf_g3.ordinal, (unsigned)g_sf.ticks, PPU_mode(g_snes->ppu),
                native, s->fail, s->prims, native ? sf_g3_model(s) : 0u);
}
#else
#define sf_g3_log(s, native) ((void)0)
#endif

#if !defined(SF_HOST)
#if SF_GLIDE
static void sf_g3_hand_over(const G3Scene *s, SfShow *show);
#else
static void sf_g3_submit(const G3Scene *s);
#endif
#endif

/* Texture memory after the sheets, and texture palette memory after the
 * ring of sf_g3_palette. */
enum { SF_G3_PALETTES = 16, SF_G3_FONT_AT = G3_SHEETS * 16384, SF_G3_INK_AT = SF_G3_PALETTES * 32 };

/* At boot, before any scene: the four sheets into texture memory. Each
 * takes 16 KiB (256 x 128 texels, 4 bits), sheet k at k * 16 KiB. */
static void sf_g3_textures(const SrGsu *g)
{
#if defined(SF_HOST)
    (void)g;
    g3_textures = true;
#elif !SNESDS_3D_TEXTURES
    (void)g;  /* GPU3D_TEXTURES=0: no texture memory, no textured objects */
#else
    uint32_t low[32], high[32];
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned row = 0; row < G3_SHEET_H; ++row) {
            if (!g3_sheet_row(g, bank, row, low, high)) return;
            const uint32_t at = row * (G3_SHEET_W / 2u);
            if (!SnesDs_VideoHwWrite3dMemory(0, (2u * bank) * 16384u + at, low, sizeof low) ||
                !SnesDs_VideoHwWrite3dMemory(0, (2u * bank + 1u) * 16384u + at, high, sizeof high))
                return;
        }
    /* The font after the sheets, with one ink that the text colors. */
    for (unsigned row = 0; row < G3_GLYPH_ROWS; ++row)
        if (!g3_glyph_row(g, row, low) ||
            !SnesDs_VideoHwWrite3dMemory(0, SF_G3_FONT_AT + row * 64u, low, 64u))
            return;
    const uint32_t ink[2] = {0x7fffu << 16, 0};
    if (!SnesDs_VideoHwWrite3dMemory(1, SF_G3_INK_AT, ink, sizeof ink)) return;
    g3_textures = true;
#endif
}

/* Send the oldest scene to the geometry engine. */
static void sf_g3_send(void)
{
#if !defined(SF_HOST)
#if SF_GLIDE
    const unsigned at = (sf_g3.next - sf_g3.pending) & (SF_G3_SCENES - 1u);
    sf_g3_hand_over(&sf_g3_scenes[at], &sf_g3_shows[at]);
#else
    /* A swap queued at an earlier flip and not yet published goes first. */
    SnesDs_VideoHwIssue3dSwap();
    sf_g3_submit(&sf_g3_scenes[(sf_g3.next - sf_g3.pending) & 1u]);
#endif
#endif
    --sf_g3.pending;
}

/* A launch at $01:AC1D, or at $01:840A for one model alone. The cartridge
 * holds neither program. */
enum { SF_G3_SCENE = 0x01ac1d, SF_G3_ONE = 0x01840a };
static void sf_g3_launch(SrGsu *g)
{
    sf_g3.one = g->pc == SF_G3_ONE;
    ++sf_g3.ordinal;
    sf_g3.enabled = true;
    ++g_sf_gpu3d.launches;
    /* The picture flip that shows the previous scene often comes in the
     * same tick as this launch. Two without a flip: show the older now. */
    if (sf_g3.pending == 2) {
        sf_g3_send();
#if SF_GLIDE && !defined(SF_HOST)
        SnesDs_VideoHwQueue3dSwap(GL_TRANS_MANUALSORT);
        SF_G3_PRESENT();
#elif !defined(SF_HOST)
        glFlush(GL_TRANS_MANUALSORT);
#endif
        ++g_sf_gpu3d.early_swaps;
    }
    G3Scene *s = &sf_g3_scenes[sf_g3.next];
#if SF_GLIDE && !defined(SF_HOST)
    if (sf_g3_glide.show == &sf_g3_shows[sf_g3.next]) {
        /* Three scenes without a frame on screen: the picture stays as it
         * is until the next one. */
        const int irq = enterCriticalSection();
        sf_g3_glide.show = NULL;
        leaveCriticalSection(irq);
        ++g_sf_glide.dropped;
    }
#endif
    if (!sf_g3_screen_ok(g)) ++g_sf_gpu3d.odd_screens;
#if !defined(SF_HOST)
    const u32 start = SnesDs_Clock();
#endif
    const bool ok = sf_g3.one ? gpu3d_render_one(g, g->ram, s) : gpu3d_render(g, g->ram, s);
#if !defined(SF_HOST)
    const u32 ticks = SnesDs_Clock() - start;
    g_sf_gpu3d.render_ticks += ticks;
    if (ticks > g_sf_gpu3d.peak_render_ticks) g_sf_gpu3d.peak_render_ticks = ticks;
#endif
    sf_g3_log(s, ok);
    if (!ok) {
        ++g_sf_gpu3d.incomplete;
        g_sf_gpu3d.skipped += s->skipped;
        g_sf_gpu3d.fail_bits |= s->fail;
    }
    sf_g3.remaining = sf_g3_model(s);
#if SF_GPU3D_ORACLE
    if (sf_g3.ordinal >= SF_GPU3D_ORACLE_FIRST &&
        sf_g3.ordinal - SF_GPU3D_ORACLE_FIRST < sizeof sf_gpu3d_oracle / sizeof *sf_gpu3d_oracle)
        sf_g3.remaining = sf_gpu3d_oracle[sf_g3.ordinal - SF_GPU3D_ORACLE_FIRST];
#endif
    if (!sf_g3.remaining) sf_g3.remaining = 1;
    g_sf_gpu3d.owed += sf_g3.remaining;
    g_sf_gpu3d.modelled += sf_g3_model(s);
    const uint32_t hold = sf_g3_hold(g, s, sf_g3.remaining);
    sf_g3.remaining += hold;
    g_sf_gpu3d.held += hold;
    ++g_sf_gpu3d.native;
    g_sf_gpu3d.billboards += s->billboards;
    g_sf_gpu3d.textured += s->textured;
    g_sf_gpu3d.sprites += s->sprites;
    g_sf_gpu3d.texfaces += s->texfaces;
    if (s->prims > g_sf_gpu3d.peak_prims) g_sf_gpu3d.peak_prims = s->prims;
    if (s->words > g_sf_gpu3d.peak_words) g_sf_gpu3d.peak_words = s->words;
}

/* The STOP at $01:AC95 ($01:8454 for one model), with the state the program
 * leaves there. */
static void sf_g3_stop(SrGsu *g)
{
    const G3Scene *s = &sf_g3_scenes[sf_g3.next];
    if (!sf_g3.one) gpu3d_commit(g, s);
    if (s->clear_right) sf_pic_clear(g, 1);
    sf_g3.next = (sf_g3.next + 1u) & (SF_G3_SCENES - 1u);
    ++sf_g3.pending;  /* sent at its flip */
    g->pc = sf_g3.one ? 0x018455 : 0x01ac96;
    g->r[15] = (uint16_t)(g->pc + 1u);
    g->sfr = (uint16_t)((g->sfr & (SR_GSU_GO | SR_GSU_IRQ)) | SR_GSU_Z);
    g->por = 0;
    g->rambr = 0;
    if (s->particles) g->rombr = 0x14;
    sr_gsu_stop(g);
    sf_g3.active = false;
    sf_g3.fin = true;
}

/* The STOP of a program whose picture is drawn ($01:B602 for text). */
static void sf_g3_plain_stop(SrGsu *g)
{
    g->pc = 0x010000u | (uint16_t)(sf_g3.stop + 1u);
    g->r[15] = (uint16_t)(sf_g3.stop + 2u);
    g->sfr = (uint16_t)((g->sfr & (SR_GSU_GO | SR_GSU_IRQ)) | SR_GSU_Z);
    sr_gsu_stop(g);
    sf_g3.active = false;
    sf_g3.stop = 0;
}

/* A launch of planet.h, if this is one. */
static bool sf_g3_map_launch(SrGsu *g)
{
    if (g->pc != SF_BALL_LAUNCH && g->pc != SF_SCALE_LAUNCH && g->pc != SF_ICON_LAUNCH) return false;
#if !defined(SF_HOST)
    const uint32_t start = SnesDs_Clock();
#endif
    if (g->pc == SF_BALL_LAUNCH) {
        sf_g3.remaining = sf_ball_run(g);
        sf_g3.stop = 0xb99f;
    } else if (g->pc == SF_SCALE_LAUNCH) {
        sf_g3.remaining = sf_scale_run(g);
        sf_g3.stop = 0xcca6;
    } else {
        sf_g3.remaining = sf_icon_run(g);
        sf_g3.stop = 0xcc57;
    }
    ++g_sf_gpu3d.pictures;
#if !defined(SF_HOST)
    const uint32_t ticks = SnesDs_Clock() - start;
    g_sf_gpu3d.picture_ticks += ticks;
    if (ticks > g_sf_gpu3d.peak_picture_ticks) g_sf_gpu3d.peak_picture_ticks = ticks;
#endif
    return true;
}

/* In place of sr_gsu_step at the scheduler's call sites. */
static unsigned sf_gsu_step(SrGsu *g, unsigned budget)
{
    if (sf_g3.active) {
        if (!budget || g->fault || !(g->sfr & SR_GSU_GO) || !(g->scmr & SR_GSU_RON)) return 0;
        const unsigned n = budget < sf_g3.remaining ? budget : sf_g3.remaining;
        g->instructions += n;
        sf_g3.remaining -= n;
        if (!sf_g3.remaining) {
            if (sf_g3.stop) sf_g3_plain_stop(g);
            else sf_g3_stop(g);
        }
        return n;
    }
    if (budget && g->starting && (g->sfr & SR_GSU_GO) && (g->scmr & SR_GSU_RON) && !g->fault) {
        if (g->pc == SF_G3_SCENE || g->pc == SF_G3_ONE) {
            sf_g3_launch(g);
        } else if (g->pc == SF_WIPE_LAUNCH) {
            sf_g3.remaining = sf_wipe_run(g);
            sf_g3.stop = 0xd6e6;
        } else if (g->pc == SF_PIC_LEFT || g->pc == SF_PIC_RIGHT) {
            sf_g3.stop = g->pc == SF_PIC_LEFT ? 0xb0e0 : 0xb0f7;
            sf_g3.remaining = sf_pic_clear_run(g);
        } else if (g->pc - 0x01b4ee <= 0x01b54b - 0x01b4ee) {
            const uint32_t n = sf_text_run(g);
            if (!n) {
                sf_pic_launch(g);
                return sr_gsu_step(g, budget);
            }
            /* A picture of another height has other columns. */
            if ((g->scmr & 0x24u) == 0x20u) sf_pic_add(sf_text_rows[0], sf_text_rows[1]);
            else sf_pic_add(0, SF_PIC_ROWS);
            sf_g3.remaining = n;
            sf_g3.stop = 0xb602;
            ++g_sf_gpu3d.texts;
        } else if (sf_g3_map_launch(g)) {
            sf_pic_add(0, SF_PIC_ROWS);
        } else {
            sf_pic_launch(g);
            return sr_gsu_step(g, budget);
        }
        g->starting = false;
        sf_g3.active = true;
        return sf_gsu_step(g, budget);
    }
    return sr_gsu_step(g, budget);
}

#if !defined(SF_HOST)
#pragma GCC push_options
#pragma GCC target("arm")
#pragma GCC optimize("O2")
/* BG1's scroll at the flip, as a signed offset of the picture. */
static int sf_g3_hofs, sf_g3_vofs;

/* Matrices are for row vectors, with 12 fraction bits. The position matrix
 * takes a point to camera space in units of 8, and the projection to the
 * 256x192 DS viewport: x = 16 + cx + 256 x / z, y = cy + 256 y / z. Clip z
 * puts the near plane at z = 16. */
static void sf_g3_project(const m4x4 *m)
{
    MATRIX_CONTROL = GL_PROJECTION;
    for (unsigned i = 0; i < 16; ++i) MATRIX_LOAD4x4 = m->m[i];
    MATRIX_CONTROL = GL_POSITION;
}

static void sf_g3_camera(const G3Scene *s)
{
    const int32_t cx = 16 + s->cx - sf_g3_hofs, cy = s->cy - sf_g3_vofs;
    const m4x4 m = {{
        6144, 0, 0, 0,
        0, -8192, 0, 0,
        24 * (cx - 128), 32 * (96 - cy), 3072, 3072,
        0, 0, -768 * 16, 0,
    }};
    sf_g3_project(&m);
}

/* Picture pixels, for VTX_XY: x + 16 and y on the DS screen. */
static void sf_g3_screen(void)
{
    const m4x4 m = {{
        32 * 4096, 0, 0, 0,
        0, -(4096 * 4096 / 96), 0, 0,
        0, 0, 0, 0,
        -32 * (112 + sf_g3_hofs), 4096 + sf_g3_vofs * 128 / 3, 0, 4096,
    }};
    sf_g3_project(&m);
    MATRIX_IDENTITY = 0;
}

/* VTX_10 has 6 fraction bits and VTX_16 has 12. flown: the two words of a
 * face that left its shape, or NULL. */
static void sf_g3_model_matrix(const G3Object *o, const uint32_t *flown)
{
    const int32_t k = o->wide ? 64 : o->scale;
    for (unsigned i = 0; i < 9; ++i) MATRIX_LOAD4x3 = k * o->C[i];
#if SF_GLIDE
    int32_t off[3] = {0, 0, 0};
    if (flown) sf_glide_flown(o, flown[0], off);
    for (unsigned i = 0; i < 3; ++i) MATRIX_LOAD4x3 = (o->t[i] + off[i]) * 256;
}
#else
    static const uint32_t still[2];
    if (!flown) flown = still;
    MATRIX_LOAD4x3 = (o->t[0] + 2 * (int16_t)flown[0]) * 256;
    MATRIX_LOAD4x3 = (o->t[1] + 2 * ((int32_t)flown[0] >> 16)) * 256;
    MATRIX_LOAD4x3 = (o->t[2] + 2 * (int16_t)flown[1]) * 256;
}
#endif

static inline uint16_t sf_g3_mix(uint16_t a, uint16_t b)
{
    /* Average two BGR555 colours channel by channel. */
    return (uint16_t)(((a & 0x7bdeu) >> 1) + ((b & 0x7bdeu) >> 1) + (a & b & 0x0421u));
}

/* The texture palette (CGRAM palette 7) for a scene. Texture palette
 * memory holds a ring of 16 palettes of 32 bytes; a new one is staged
 * only when the colours change, for the VBlank before the scene can show.
 * A slot is overwritten 16 changes later, long after its scene left the
 * screen (the screen is at most two scenes behind the latest submit). */
static unsigned sf_g3_palette(const uint16_t *cgram)
{
    static uint16_t current[16];
    static unsigned slot;
    static bool valid;
    if (valid && !memcmp(current, cgram, sizeof current)) return slot;
    const unsigned next = (slot + 1u) % SF_G3_PALETTES;
#if SNESDS_3D_TEXTURES
    uint16_t *dst = SnesDs_VideoHwStage3dUpload(1, next * 32u, 32u);
#else
    uint16_t *dst = NULL;  /* never reached: no textured primitives */
#endif
    if (!dst) {
        ++g_sf_gpu3d.palette_misses;
        return slot;
    }
    memcpy(dst, cgram, 32u);
#if SNESDS_3D_TEXTURES
    SnesDs_VideoHwCommit3dUploads();
#endif
    memcpy(current, cgram, sizeof current);
    slot = next;
    valid = true;
    ++g_sf_gpu3d.palettes;
    return slot;
}

/* Polygon attributes and colour of a COLR byte. With blending off, a
 * translucent polygon over one with the same ID is skipped, which matters
 * only for a different colour: every byte in use has its own ID, 1..47 in
 * order of use. Each textured primitive takes the next of IDs 48..63 in
 * turn, so it is drawn over an overlapping textured one. */
enum {
    G3_FLAT_IDS = 47,
    G3_TEXTURE_ID = 48,
    G3_FORMAT = POLY_CULL_NONE | POLY_RENDER_FAR_POLYS | POLY_RENDER_1DOT_POLYS,
};
typedef struct {
    uint32_t format, colour;
} G3Style;
typedef struct {
    const uint16_t *cgram;
    unsigned used;
    G3Style style[G3_FLAT_IDS + 1];
    uint8_t of[256];  /* 0: not seen yet, else the index in style */
    /* What the geometry engine holds. */
    uint32_t type, format, colour, texture, palette;
} G3Pen;

static G3Style *sf_g3_new_style(G3Pen *pen, unsigned byte)
{
    const unsigned lo = byte & 15u, hi = byte >> 4;
    /* Two nibbles are a checkerboard: their average, or half alpha when
     * every other pixel is transparent. */
    const uint16_t colour = lo == hi || !hi ? pen->cgram[lo] : sf_g3_mix(pen->cgram[lo], pen->cgram[hi]);
    const unsigned id = pen->used++ % G3_FLAT_IDS + 1u;
    pen->of[byte] = (uint8_t)id;
    pen->style[id] = (G3Style){G3_FORMAT | POLY_ALPHA(hi ? 30 : 16) | POLY_ID(id), colour & 0x7fffu};
    return &pen->style[id];
}

/* Start polygons of one type. Attributes take effect at BEGIN, and a
 * strip always needs its own. */
static inline void sf_g3_begin(G3Pen *pen, uint32_t type, uint32_t format)
{
    if (type == pen->type && format == pen->format && type != GL_TRIANGLE_STRIP) return;
    if (format != pen->format) GFX_POLY_FORMAT = format;
    GFX_BEGIN = type;
    pen->type = type;
    pen->format = format;
}

static inline void sf_g3_flat(G3Pen *pen, uint32_t type, unsigned byte)
{
    const unsigned at = pen->of[byte];
    const G3Style *style = at ? &pen->style[at] : sf_g3_new_style(pen, byte);
    if (pen->texture) GFX_TEX_FORMAT = pen->texture = 0;
    sf_g3_begin(pen, type, style->format);
    if (style->colour != pen->colour) GFX_COLOR = pen->colour = style->colour;
}

static inline void sf_g3_corner(const uint32_t *w, bool wide, unsigned i)
{
    if (wide) {
        GFX_VERTEX16 = w[2 * i];
        GFX_VERTEX16 = w[2 * i + 1];
    } else {
        GFX_VERTEX10 = w[i];
    }
}

static inline uint32_t sf_g3_xy(int x, int y)
{
    return (uint16_t)x | (uint32_t)(uint16_t)y << 16;
}

/* Pixels of a run: upright segments one or two pixels long. */
static void sf_g3_points(G3Pen *pen, const G3Object *o, const uint32_t *w, unsigned count)
{
    for (; count; --count, w += 2) {
        sf_g3_flat(pen, GL_TRIANGLES, (w[1] >> 24 & 15u) * 17u);
        const int32_t x = (int16_t)w[0], y = (int32_t)w[0] >> 16, z = (int16_t)w[1];
        const int32_t depth = ((x * o->C[2] + y * o->C[5] + z * o->C[8]) >> 15) + (o->t[2] >> 1);
        const int32_t size = (depth * (int32_t)(w[1] >> 16 & 255u) + 128) >> 8;
        uint32_t down = 0;
        for (unsigned i = 0; i < 3; ++i)
            down |= ((uint32_t)((size * o->C[3 * i + 1] + 16384) >> 15) & 1023u) << (10 * i);
        GFX_VERTEX16 = w[0];
        GFX_VERTEX16 = w[1];
        GFX_VERTEX_DIFF = 0;
        GFX_VERTEX_DIFF = down;
    }
}

static void sf_g3_square(int x0, int y0, int x1, int y1)
{
    GFX_VERTEX_XY = sf_g3_xy(x0, y0);
    GFX_VERTEX_XY = sf_g3_xy(x1, y0);
    GFX_VERTEX_XY = sf_g3_xy(x1, y1);
    GFX_VERTEX_XY = sf_g3_xy(x0, y1);
}

#if SF_GLIDE
/* Sparks: squares of two picture pixels, so larger with their depth. */
static void sf_g3_sparks(G3Pen *pen, const G3Object *o, const uint32_t *w, unsigned count, int behind)
{
    for (; count; --count, w += G3_SPARK_WORDS) {
        int32_t at[3];
        sf_glide_spark(w, behind, at);
        const int32_t depth = (o->t[2] >> 1) + at[2];
        if (depth < 0x100) continue;
        const uint32_t size = (uint32_t)(depth < 0x3000 ? depth + 127 : 0x3000) >> 7;
        sf_g3_flat(pen, GL_QUADS, (w[1] >> 16 & 15u) * 17u);
        GFX_VERTEX16 = sf_g3_xy(at[0], at[1]);
        GFX_VERTEX16 = (uint16_t)at[2];
        GFX_VERTEX_DIFF = size;
        GFX_VERTEX_DIFF = size << 10;
        GFX_VERTEX_DIFF = -size & 1023u;
    }
}
#endif

/* One textured square per character, in the line's color. */
static void sf_g3_text(G3Pen *pen, const G3Prim *p, const uint32_t *w, const G3Object *places, unsigned id)
{
    const uint32_t font = (uint32_t)(SF_G3_FONT_AT >> 3) | (5u << 20) | (4u << 23) | (2u << 26) | (1u << 29);
    const uint32_t colour = pen->cgram[p->color & 15u] & 0x7fffu;
#if SF_GLIDE
    const G3Object *const place = &places[w[0]];
    const int left = (int)((place->t[0] + 128) >> 8), top = (int)((place->t[1] + 128) >> 8);
    const int pitch = (int)place->t[2], bottom = top + (pitch >> 8);
#else
    (void)places;
    const int left = (int16_t)w[0], top = (int32_t)w[0] >> 16, pitch = (int)w[1], bottom = top + (pitch >> 8);
#endif
    GFX_TEX_FORMAT = pen->texture = font;
    GFX_PAL_FORMAT = pen->palette = SF_G3_INK_AT / 8;  /* 8-byte units for four colors */
    if (pen->colour != colour) GFX_COLOR = pen->colour = colour;
    sf_g3_begin(pen, GL_QUADS, G3_FORMAT | POLY_ALPHA(30) | POLY_ID(id));
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned glyph = w[2 + i / 4] >> (8 * (i & 3)) & (G3_GLYPHS - 1u);
        const int x0 = left + ((int)i * pitch >> 8), x1 = left + ((int)(i + 1) * pitch >> 8);
        const int s0 = (int)(glyph & 15u) * 256, t0 = (int)(glyph >> 4) * 256;
        GFX_TEX_COORD = TEXTURE_PACK(s0, t0);
        GFX_VERTEX_XY = sf_g3_xy(x0, top);
        GFX_TEX_COORD = TEXTURE_PACK(s0 + 256, t0);
        GFX_VERTEX_XY = sf_g3_xy(x1, top);
        GFX_TEX_COORD = TEXTURE_PACK(s0 + 256, t0 + 256);
        GFX_VERTEX_XY = sf_g3_xy(x1, bottom);
        GFX_TEX_COORD = TEXTURE_PACK(s0, t0 + 256);
        GFX_VERTEX_XY = sf_g3_xy(x0, bottom);
    }
}

/* Send one scene to the geometry engine, which transforms, projects and
 * clips it. Colours come from CGRAM now (at the flip). */
#if SF_GLIDE
/* An empty picture without a show. */
static void sf_g3_submit(const SfShow *show, const G3Object *places)
#else
static void sf_g3_submit(const G3Scene *s)
#endif
{
    static bool powered;
    if (!powered) {
        powerOn(POWER_3D_CORE | POWER_MATRIX);
        GFX_CONTROL = GL_TEXTURE_2D;
        GFX_CLEAR_COLOR = 0;
        GFX_CLEAR_DEPTH = 0x7fff;
        powered = true;
    }
    const u32 start = SnesDs_Clock();
    static G3Pen pen;
#if SF_GLIDE
    const G3Scene *s = show ? show->scene : NULL;
    pen.cgram = show ? show->cgram : NULL;
#else
    pen.cgram = g_snes->ppu->cgram + 112;
#endif
    pen.used = 0;
    memset(pen.of, 0, sizeof pen.of);
    pen.type = pen.format = pen.colour = pen.texture = ~0u;
    glViewport(0, 0, 255, 191);
#if SF_GLIDE
    sf_g3_hofs = show ? show->hofs : 0;
    sf_g3_vofs = show ? show->vofs : 0;
    const uint32_t sheets = show ? show->sheets : 0u;
#else
    /* The 3D layer follows BG1's scroll (one value per frame, wrapping at
     * the 256-pixel map). */
    sf_g3_hofs = (int)((g_snes->ppu->hScroll[0] + 128u) & 255u) - 128;
    sf_g3_vofs = (int)((g_snes->ppu->vScroll[0] + 128u) & 255u) - 128;
    const uint32_t sheets = s->sprites | s->texfaces ? sf_g3_palette(pen.cgram) * 2u : 0u;  /* 16-byte units */
    const G3Object *const places = s->object;
#endif
    pen.palette = ~0u;
    /* Else the loaded object; FLOWN is a matrix for one face. */
    enum { NOTHING = -2, SCREEN = -1, FLOWN = G3_NO_OBJECT + 1 };
    int space = NOTHING;
    unsigned texture_ids = 0;
#if SF_GLIDE
    for (const G3Prim *p = s ? s->prim : NULL, *end = s ? p + s->prims : p; p != end; ++p) {
#else
    for (const G3Prim *p = s->prim, *end = p + s->prims; p < end; ++p) {
#endif
        const uint32_t *w = &s->word[p->first];
        const G3Object *o = NULL;
        const int want = p->object == G3_NO_OBJECT ? SCREEN : p->object;
        const unsigned n = p->count;
        if (want != SCREEN) o = &places[want];
        if (want != space || p->moved) {
            if (want == SCREEN) sf_g3_screen();
            else if (space < 0) sf_g3_camera(s);
            const uint32_t *flown = NULL;
            if (p->moved) flown = w + (o->wide ? 2u * n : n) + (p->kind == G3_TEXPOLY ? n : 0u);
            if (o) sf_g3_model_matrix(o, flown);
            space = p->moved ? FLOWN : want;
            pen.type = ~0u;
        }
        if (p->kind == G3_TEXPOLY || p->kind == G3_SPRITE) {
            /* Sheet p->color at p->color * 16 KiB of slot 0: 256 x 128
             * texels, 4 bits, texel 0 transparent; rows wrap like the
             * GSU's bank. */
            const uint32_t sheet = (uint32_t)p->color * (16384u >> 3) | (1u << 17) | (5u << 20) |
                                   (4u << 23) | (3u << 26) | (1u << 29);
            if (sheet != pen.texture) GFX_TEX_FORMAT = pen.texture = sheet;
            if (sheets != pen.palette) GFX_PAL_FORMAT = pen.palette = sheets;
            /* White keeps the texel colour. */
            if (pen.colour != 0x7fff) GFX_COLOR = pen.colour = 0x7fff;
            const unsigned id = G3_TEXTURE_ID + texture_ids++ % (64u - G3_TEXTURE_ID);
            sf_g3_begin(&pen, n == 4 || !o ? GL_QUADS : GL_TRIANGLE_STRIP, G3_FORMAT | POLY_ALPHA(30) | POLY_ID(id));
        }
        switch (p->kind) {
        case G3_POLY:
            if (n <= 4) {
                sf_g3_flat(&pen, n == 4 ? GL_QUADS : GL_TRIANGLES, p->color);
                for (unsigned i = 0; i < n; ++i) sf_g3_corner(w, o->wide, i);
                break;
            }
            /* Around both sides from corner 0: 0, 1, n - 1, 2, ... */
            sf_g3_flat(&pen, GL_TRIANGLE_STRIP, p->color);
            sf_g3_corner(w, o->wide, 0);
            for (unsigned a = 1, b = n - 1; a <= b; ++a, --b) {
                sf_g3_corner(w, o->wide, a);
                if (a < b) sf_g3_corner(w, o->wide, b);
            }
            break;
        case G3_LINE:
            sf_g3_flat(&pen, GL_TRIANGLES, p->color);
            sf_g3_corner(w, o->wide, 0);
            sf_g3_corner(w, o->wide, 1);
            sf_g3_corner(w, o->wide, 1);
            break;
        case G3_POINTS:
            sf_g3_points(&pen, o, w, n);
            break;
        case G3_RECT:
            sf_g3_flat(&pen, GL_QUADS, (p->color & 15u) * 17u);
            sf_g3_square((int16_t)w[0], (int32_t)w[0] >> 16, (int16_t)w[1], (int32_t)w[1] >> 16);
            break;
        case G3_SPRITE: {
            /* Texels (s, t)..(s + w, t + w) over the size x size square. */
#if SF_GLIDE
            const G3Object *place = &places[w[4]];
            const int x0 = (int)((place->t[0] + 128) >> 8), y0 = (int)((place->t[1] + 128) >> 8);
            const int x1 = (int)((place->t[0] + place->t[2] + 128) >> 8), y1 = (int)((place->t[1] + place->t[2] + 128) >> 8);
#else
            const int x0 = (int16_t)w[0], y0 = (int32_t)w[0] >> 16, x1 = x0 + (int)w[1], y1 = y0 + (int)w[1];
#endif
            const int s0 = (int16_t)w[2] * 16, t0 = ((int32_t)w[2] >> 16) * 16;
            const int s1 = s0 + (int)w[3] * 16, t1 = t0 + (int)w[3] * 16;
            GFX_TEX_COORD = TEXTURE_PACK(s0, t0);
            GFX_VERTEX_XY = sf_g3_xy(x0, y0);
            GFX_TEX_COORD = TEXTURE_PACK(s1, t0);
            GFX_VERTEX_XY = sf_g3_xy(x1, y0);
            GFX_TEX_COORD = TEXTURE_PACK(s1, t1);
            GFX_VERTEX_XY = sf_g3_xy(x1, y1);
            GFX_TEX_COORD = TEXTURE_PACK(s0, t1);
            GFX_VERTEX_XY = sf_g3_xy(x0, y1);
            break;
        }
        case G3_TEXT:
            sf_g3_text(&pen, p, w, places, G3_TEXTURE_ID + texture_ids++ % (64u - G3_TEXTURE_ID));
            break;
        case G3_SPARKS:
#if SF_GLIDE
            sf_g3_sparks(&pen, o, w, n, sf_g3_glide.behind);
#else
            for (unsigned i = 0; i < n; ++i) {
                const int x = (int)(w[i] & 255u), y = (int)(w[i] >> 8 & 255u);
                sf_g3_flat(&pen, GL_QUADS, (w[i] >> 16 & 15u) * 17u);
                sf_g3_square(x, y, x + 2, y + 2);
            }
#endif
            break;
        case G3_TEXPOLY: {
            const uint32_t *t = w + (o->wide ? 2 * n : n);
            for (unsigned i = 0; i < n; ++i) {
                const unsigned k = n == 4 || !i ? i : i & 1 ? (i + 1) / 2 : n - i / 2;
                GFX_TEX_COORD = TEXTURE_PACK((int16_t)t[k] * 16, ((int32_t)t[k] >> 16) * 16);
                sf_g3_corner(w, o->wide, k);
            }
            break;
        }
        default:
            break;
        }
    }
    /* The black side borders of the picture layer (BG1 high). */
    if (space != SCREEN) sf_g3_screen();
    if (pen.texture) GFX_TEX_FORMAT = 0;
    GFX_POLY_FORMAT = G3_FORMAT | POLY_ALPHA(30) | POLY_ID(0);
    GFX_BEGIN = GL_QUADS;
    GFX_COLOR = 0;
    sf_g3_square(-16, 0, 0, 192);
    sf_g3_square(224, 0, 240, 192);
    GFX_END = 0;
    const u32 ticks = SnesDs_Clock() - start;
    g_sf_gpu3d.submit_ticks += ticks;
    if (ticks > g_sf_gpu3d.peak_submit_ticks) g_sf_gpu3d.peak_submit_ticks = ticks;
#if SF_GLIDE
    if (s) g_sf_gpu3d.prims += s->prims;
#else
    g_sf_gpu3d.prims += s->prims;
#endif
    ++g_sf_gpu3d.submitted;
}

#if SF_GLIDE
/* At the flip: keep what the picture shows with it, for the interrupt. */
static void sf_g3_hand_over(const G3Scene *s, SfShow *show)
{
    const Ppu *ppu = g_snes->ppu;
    static bool hooked;
    if (!hooked) {
        /* Half a refresh over the mean of the last four pictures: most moves
         * end just as the next begins. No division in the interrupt. */
        for (unsigned n = 1; n < 37; ++n) sf_g3_steps[n] = (uint16_t)(SF_GLIDE_WHOLE * 4 / (n + 2));
    }
    show->scene = s;
    memcpy(show->cgram, ppu->cgram + 112, sizeof show->cgram);
    /* The 3D layer follows BG1's scroll (one value per frame, wrapping at
     * the 256-pixel map). */
    show->hofs = (int)((ppu->hScroll[0] + 128u) & 255u) - 128;
    show->vofs = (int)((ppu->vScroll[0] + 128u) & 255u) - 128;
    show->sheets = s->sprites | s->texfaces ? sf_g3_palette(show->cgram) * 2u : 0u;  /* 16-byte units */
    sf_glide_link(show, sf_g3_flipped);
    sf_g3_flipped = show;
    if (!hooked) {
        SnesDs_VideoHwSet3dRefresh(sf_g3_refresh);
    }
    hooked = true;
}

/* In the VBlank interrupt, once per refresh. scene: the frame of the last
 * flip was published. The picture drawn here shows at the next VBlank, with
 * the background as far on its way. */
static void sf_g3_refresh(bool scene)
{
    SfGlide *const g = &sf_g3_glide;
    const u32 start = SnesDs_Clock();
    ++g->age;
    if (scene && sf_g3_flipped) {
        sf_glide_start(g, sf_g3_flipped, sf_g3_mode, sf_g3_steps);
        sf_g3_blank = false;
        ++g_sf_glide.starts;
        if (g->part) ++g_sf_glide.cuts;
        g_sf_glide.step = (uint32_t)g->step;
    } else if (sf_g3_blank) {
        sf_g3_blank = false;
        g->show = NULL;
        sf_g3_submit(NULL, NULL);
        glFlush(GL_TRANS_MANUALSORT);
        return;
    } else if (!g->show || g->done) {
        return;
    }
    sf_glide_next(g);
    SnesDs_VideoHwGlide(g->part);
    sf_g3_submit(g->show, g->now);
    glFlush(GL_TRANS_MANUALSORT);
    const u32 ticks = SnesDs_Clock() - start;
    g_sf_glide.ticks += ticks;
    if (ticks > g_sf_glide.peak_ticks) g_sf_glide.peak_ticks = ticks;
    ++g_sf_glide.drawn;
}
#endif
#pragma GCC pop_options
#endif

static void sf_g3_show(bool native)
{
    if (native) {
        /* The oldest scene not shown yet. */
        if (sf_g3.pending) {
            sf_g3_send();
#if !defined(SF_HOST)
            SnesDs_VideoHwQueue3dSwap(GL_TRANS_MANUALSORT);
#endif
            SF_G3_PRESENT();  /* the flip: this frame shows the new scene */
        }
    }
#if !defined(SF_HOST)
    if (native != sf_g3.layer_on) {
#if SF_GLIDE
        /* Its pictures start one refresh after the layer. */
        if (!native) {
            sf_g3_blank = true;
            sf_g3_flipped = NULL;
        }
#endif
        SnesDs_VideoHwSet3dLayer(native ? 0 : -1);
        SF_G3_PRESENT();  /* the layer turns on or off */
    }
#endif
    sf_g3.layer_on = native;
}

/* A picture flip: 1 shows a native scene, 2 a picture that another Super
 * FX program drew. */
static void sf_g3_flip(int kind)
{
    if (kind == 2) {
        if (sf_g3.layer_on) {
            ++g_sf_gpu3d.foreign_flips;
            sf_g3_show(false);
        }
        return;
    }
    ++g_sf_gpu3d.flips;
    sf_g3_show(true);
}

/* Before (scanned false) and after (true) the scanout of each video tick.
 * The picture flip is the raster interrupt that swaps the picture pages
 * ($4A/$4C) and BG1's tile base, one tick after phase 6 ($18 on the
 * controls screen, $1E on the Continue screen). The launch finished at
 * phase 6 is the one it shows. A swap during the scanout reaches the screen with the next tick's
 * frame, so the 3D swap is queued for that frame too. */
static void sf_g3_frame(bool scanned)
{
    if (!sf_g3.enabled) return;
    if (sf_g3.due) {
        sf_g3_flip(sf_g3.due);
        sf_g3.due = 0;
    }
    const uint16_t page = (uint16_t)(g_ram[0x4a] | g_ram[0x4b] << 8);
    if (page != sf_g3.page) {
        sf_g3.page = page;
#if defined(SF_HOST)
        static int flips = -1;
        if (flips < 0) flips = getenv("SF_GPU3D_FLIPS") != NULL;
        if (flips) printf("flip tick=%u scanned=%d\n", (unsigned)g_sf.ticks, scanned);
#endif
        const int kind = sf_g3.ready || sf_g3.fin ? 1 : 2;
        if (!sf_g3.ready) sf_g3.fin = false;
        sf_g3.ready = false;
        if (scanned) sf_g3.due = (int8_t)kind;
        else sf_g3_flip(kind);
    }
    if ((g_ram[0] == 6 || g_ram[0] == 0x18 || g_ram[0] == 0x1e) && sf_g3.fin && !sf_g3.ready) {
        /* The guest has the finished picture and flips it next, in a
         * raster interrupt of a later scanout. The next launch can finish
         * before that, while the phase still reads 6: keep the first. */
        sf_g3.ready = true;
        sf_g3.fin = false;
    }
    if (sf_g3.layer_on && !sf_g3.due) {
        /* A screen without the picture layout (the map and the briefing
         * use mode 3): no stale scene when the 3D screens come back. */
        const unsigned mode = PPU_mode(g_snes->ppu);
        if (mode != 1 && mode != 2) {
            ++g_sf_gpu3d.foreign_flips;
            sf_g3_show(false);
        }
    }
}

#endif
