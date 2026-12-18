/* GPU3D prototype (make GPU3D=1, off by default). Included once by the
 * game adapter. From power-on, every launch of the Super FX shape
 * renderer at $01:AC1D runs the native renderer (gpu3d.h) instead of the
 * GSU program when it can. The launch keeps its place in the schedule: it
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
 * A launch the prototype cannot translate runs the GSU program, and its
 * picture is shown on BG1 with the 3D layer off. So does a launch while
 * the screen is not in mode 1 or 2 or the picture is not the usual
 * 224x192 4bpp one at $2C00, and any picture flip that no launch of
 * $01:AC1D drew (another Super FX program's picture). The layer is also
 * off while the screen is in another mode (the map, the briefing).
 *
 * Textures (explosions, sparks): at boot the four texture sheets are
 * decoded from the ROM into DS VRAM bank D, the 3D texture slot the
 * library lends with SNESDS_3D_TEXTURES (the ARM7 sample cache keeps bank
 * C). Textured faces and billboards draw as 16-colour textures whose
 * palette is CGRAM palette 7 at the flip, like the flat colours, staged
 * into texture palette memory (bank G) for the next VBlank. If the sheets
 * are not there, such launches fall back to the GSU program. */
#ifndef STARFOXDS_GPU3D_RUN_H
#define STARFOXDS_GPU3D_RUN_H

#if !defined(SF_HOST) && SNESRECOMP_ROM_PAGING && !SNESRECOMP_ROM_SHADOW
/* The Super FX reader's physical offsets are the pager's (gsu.c). */
#include "snesrecomp/platform_hooks.h"
#define G3_ROM_COPY(offset, dest, size) sr_platform_rom_copy(offset, dest, size)
#endif
#include "gpu3d.h"
#if SF_GPU3D_ORACLE
#include "sf_gpu3d_oracle.h"
#endif
#include "snes/ppu.h"
#include "snes/snes.h"
extern Snes *g_snes;
#if !defined(SF_HOST)
#include <nds.h>
extern u32 SnesDs_Clock(void);
void SnesDs_VideoHwSet3dLayer(int bg1_half);
void SnesDs_VideoHwQueue3dSwap(uint32_t flush_mode);
void SnesDs_VideoHwIssue3dSwap(void);
bool SnesDs_VideoHwWrite3dMemory(int target, uint32_t offset, const void *src, uint32_t bytes);
void *SnesDs_VideoHwStage3dUpload(int target, uint32_t offset, uint32_t bytes);
void SnesDs_VideoHwCommit3dUploads(void);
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
    uint32_t launches, native, fallbacks, fail_bits, flips, submitted, hidden_flips;
    uint32_t prims, peak_prims, peak_verts, billboards, textured;
    uint32_t render_ticks, peak_render_ticks, submit_ticks, peak_submit_ticks, owed, modelled;
    uint32_t early_swaps, screen_fallbacks, foreign_flips;
    /* Drawn billboards and textured faces, texture palette uploads and
     * scenes that kept an older palette (staging full). */
    uint32_t sprites, texfaces, palettes, palette_misses;
} g_sf_gpu3d __attribute__((used));

static G3Scene sf_g3_scene;
static struct {
    uint32_t ordinal, remaining;
    /* pending: a native scene in sf_g3_scene not sent yet. waiting: sent
     * geometry whose swap is not queued yet. */
    bool enabled, active, real, layer_on, pending, waiting;
    int8_t due;  /* a flip seen after a scanout, applied at the next call */
    uint16_t page;
    /* fin: the latest finished launch, native or not. ready: the one the
     * guest handed over at phase 6 ($18), which the next flip shows. */
    struct { bool native, valid; } fin, ready;
} sf_g3;

static uint32_t sf_g3_model(const G3Scene *s)
{
    /* Fitted to the 1282 native launches of the host training replay from
     * power-on (tools/gpu3d/README.md); within 6% per scene. */
    return 39876u + 57u * s->vertices + 511u * s->faces + 1060u * s->lines +
           s->area * 9u / 4u + 65u * s->rows + 4900u * s->culled + (s->stars_ran ? 9512u : 0u);
}

static bool sf_g3_wanted(void)
{
#if SF_GPU3D_ORACLE
    return sf_g3.ordinal >= SF_GPU3D_ORACLE_FIRST &&
           sf_g3.ordinal - SF_GPU3D_ORACLE_FIRST < sizeof sf_gpu3d_oracle / sizeof *sf_gpu3d_oracle;
#else
    return true;
#endif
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
static void sf_g3_submit(const G3Scene *s);
#endif

/* At boot, before any scene: the four sheets into texture memory. Each
 * takes 16 KiB (256 x 128 texels, 4 bits), sheet k at k * 16 KiB. */
static void sf_g3_textures(const SrGsu *g)
{
#if defined(SF_HOST)
    (void)g;
    g3_textures = true;
#elif !SNESDS_3D_TEXTURES
    (void)g;  /* GPU3D_TEXTURES=0: no texture memory, textured launches fall back */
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
    g3_textures = true;
#endif
}

/* Send the pending scene to the geometry engine. Its swap waits for the
 * picture flip. */
static void sf_g3_send(void)
{
#if !defined(SF_HOST)
    /* A swap queued at an earlier flip and not yet published goes first. */
    SnesDs_VideoHwIssue3dSwap();
    if (sf_g3.waiting) glFlush(GL_TRANS_MANUALSORT);  /* never flipped: show it now */
    sf_g3_submit(&sf_g3_scene);
#endif
    if (sf_g3.waiting) ++g_sf_gpu3d.early_swaps;
    sf_g3.waiting = true;
    sf_g3.pending = false;
}

static void sf_g3_finished(bool native)
{
    sf_g3.fin.native = native;
    sf_g3.fin.valid = true;
}

/* A launch at $01:AC1D. Returns true when the native scene replaces it. */
static bool sf_g3_launch(SrGsu *g)
{
    ++sf_g3.ordinal;
    if (!sf_g3_wanted()) return false;
    sf_g3.enabled = true;
    ++g_sf_gpu3d.launches;
    G3Scene *s = &sf_g3_scene;
    /* The picture flip that shows the previous scene often comes in the
     * same tick as this launch, which reuses sf_g3_scene: send it first. */
    if (sf_g3.pending) sf_g3_send();
    if (!sf_g3_screen_ok(g)) {
        ++g_sf_gpu3d.fallbacks;
        ++g_sf_gpu3d.screen_fallbacks;
        g_sf_gpu3d.fail_bits |= G3_FAIL_SCREEN;
        s->fail = G3_FAIL_SCREEN;
        sf_g3_log(s, false);
        return false;
    }
#if !defined(SF_HOST)
    const u32 start = SnesDs_Clock();
#endif
    const bool ok = gpu3d_render(g, g->ram, s);
#if !defined(SF_HOST)
    const u32 ticks = SnesDs_Clock() - start;
    g_sf_gpu3d.render_ticks += ticks;
    if (ticks > g_sf_gpu3d.peak_render_ticks) g_sf_gpu3d.peak_render_ticks = ticks;
#endif
    sf_g3_log(s, ok);
    if (!ok) {
        ++g_sf_gpu3d.fallbacks;
        g_sf_gpu3d.fail_bits |= s->fail;
        return false;
    }
#if SF_GPU3D_ORACLE
    sf_g3.remaining = sf_gpu3d_oracle[sf_g3.ordinal - SF_GPU3D_ORACLE_FIRST];
#else
    sf_g3.remaining = sf_g3_model(s);
#endif
    if (!sf_g3.remaining) sf_g3.remaining = 1;
    g_sf_gpu3d.owed += sf_g3.remaining;
    g_sf_gpu3d.modelled += sf_g3_model(s);
    ++g_sf_gpu3d.native;
    g_sf_gpu3d.billboards += s->billboards;
    g_sf_gpu3d.textured += s->textured;
    g_sf_gpu3d.sprites += s->sprites;
    g_sf_gpu3d.texfaces += s->texfaces;
    if (s->prims > g_sf_gpu3d.peak_prims) g_sf_gpu3d.peak_prims = s->prims;
    if (s->verts > g_sf_gpu3d.peak_verts) g_sf_gpu3d.peak_verts = s->verts;
    return true;
}

/* The STOP at $01:AC95, with the state the program leaves there. */
static void sf_g3_stop(SrGsu *g)
{
    const G3Scene *s = &sf_g3_scene;
    gpu3d_commit(g, s);
    sf_g3.pending = true;  /* submitted at its flip */
    g->pc = 0x01ac96;
    g->r[15] = 0xac97;
    g->sfr = (uint16_t)((g->sfr & (SR_GSU_GO | SR_GSU_IRQ)) | SR_GSU_Z);
    g->por = 0;
    g->rambr = 0;
    if (s->particles) g->rombr = 0x14;
    sr_gsu_stop(g);
    sf_g3.active = false;
    sf_g3_finished(true);
}

/* In place of sr_gsu_step at the scheduler's call sites. */
static unsigned sf_gsu_step(SrGsu *g, unsigned budget)
{
    if (sf_g3.active) {
        if (!budget || g->fault || !(g->sfr & SR_GSU_GO) || !(g->scmr & SR_GSU_RON)) return 0;
        const unsigned n = budget < sf_g3.remaining ? budget : sf_g3.remaining;
        g->instructions += n;
        sf_g3.remaining -= n;
        if (!sf_g3.remaining) sf_g3_stop(g);
        return n;
    }
    if (budget && g->starting && g->pc == 0x01ac1d && (g->sfr & SR_GSU_GO) &&
        (g->scmr & SR_GSU_RON) && !g->fault) {
        if (sf_g3_launch(g)) {
            g->starting = false;
            sf_g3.active = true;
            return sf_gsu_step(g, budget);
        }
        sf_g3.real = sf_g3.enabled;
    }
    const unsigned n = sr_gsu_step(g, budget);
    if (sf_g3.real && !(g->sfr & SR_GSU_GO)) {
        /* A launch left to the GSU program: show its picture on BG1. */
        sf_g3.real = false;
        sf_g3_finished(false);
    }
    return n;
}

#if !defined(SF_HOST)
/* BG1's scroll at the flip, as a signed offset of the picture. */
static int sf_g3_hofs, sf_g3_vofs;

/* Camera space, row vectors: screen x = 16 + cx + 256 x / z and
 * y = cy + 256 y / z on the 256x192 DS viewport. A multiplier of 384
 * keeps both axes integral. Clip z puts the near plane at z = 16. */
static void sf_g3_camera(const G3Scene *s)
{
    const int32_t f = 256, cx = 16 + s->cx - sf_g3_hofs, cy = s->cy - sf_g3_vofs;
    const m4x4 m = {{
        3 * f * 4096, 0, 0, 0,
        0, -4 * f * 4096, 0, 0,
        3 * (cx - 128) * 4096, 4 * (96 - cy) * 4096, 384 * 4096, 384 * 4096,
        0, 0, -768 * 16, 0,
    }};
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&m);
}

/* Picture pixels: x + 16 and y on the DS screen. */
static void sf_g3_screen(void)
{
    const m4x4 m = {{
        32 * 4096, 0, 0, 0,
        0, -(4096 * 4096 / 96), 0, 0,
        0, 0, 0, 0,
        -3584, 4096, 0, 4096,
    }};
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&m);
}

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
enum { SF_G3_PALETTES = 16 };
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

/* Send one scene to the geometry engine. Colours come from CGRAM now
 * (at the flip). */
static void sf_g3_submit(const G3Scene *s)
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
    const uint16_t *cgram = g_snes->ppu->cgram + 112;
    /* The 3D layer follows BG1's scroll (one value per frame, wrapping at
     * the 256-pixel map). */
    sf_g3_hofs = (int)((g_snes->ppu->hScroll[0] + 128u) & 255u) - 128;
    sf_g3_vofs = (int)((g_snes->ppu->vScroll[0] + 128u) & 255u) - 128;
    glViewport(0, 0, 255, 191);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    GFX_TEX_FORMAT = 0;
    uint32_t texture = 0;
    unsigned palette = 0;
    for (unsigned k = 0; k < s->prims; ++k)
        if (s->prim[k].kind == G3_TEXPOLY || s->prim[k].kind == G3_SPRITE) {
            palette = sf_g3_palette(cgram);
            break;
        }
    /* One polygon ID per colour: with blending off, a translucent
     * polygon over the same ID is skipped, which matters only for a
     * different colour. IDs 1..47 are handed out in order of use. Each
     * textured primitive takes the next of IDs 48..63 in turn, so it is
     * drawn over an overlapping textured one. */
    enum { FLAT_IDS = 47, FIRST_TEXTURE_ID = 48 };
    uint16_t key_of[FLAT_IDS];
    unsigned ids = 0, texture_ids = 0;
    int space = -1;
    uint32_t last_fmt = 0;
    uint16_t last_colour = 0;
    bool open = false;
    unsigned sent = 0;
    for (unsigned k = 0; k < s->prims + 2u; ++k) {
        G3Prim p;
        G3Vert v[16];
        if (k < s->prims) {
            p = s->prim[k];
            memcpy(v, &s->vert[p.first], p.count * sizeof *v);
            if (p.kind == G3_DOT) {
                /* One or two pixels: a 1 x h rectangle. */
                v[1] = (G3Vert){(int16_t)(v[0].x + 1), (int16_t)(v[0].y + v[0].z), 0};
                v[0].z = 0;
                p.kind = G3_RECT;
            }
        } else {
            /* The black side borders of the picture layer (BG1 high). */
            p = (G3Prim){0, 2, 0, G3_RECT, G3_SCREEN, 0, 0};
            v[0] = (G3Vert){(int16_t)(k == s->prims ? -16 : 224), 0, 0};
            v[1] = (G3Vert){(int16_t)(k == s->prims ? 0 : 240), 192, 0};
        }
        const bool textured = p.kind == G3_TEXPOLY || p.kind == G3_SPRITE;
        const unsigned lo = p.color & 15u, hi = p.color >> 4;
        uint16_t colour;
        unsigned alpha = 30;
        if (textured) {
            colour = 0x7fff;  /* modulation by white: the texel colour */
        } else if (k >= s->prims) {
            colour = 0;
        } else if (!p.dither || lo == hi) {
            colour = cgram[lo];
        } else if (hi) {
            colour = sf_g3_mix(cgram[lo], cgram[hi]);
        } else {
            colour = cgram[lo];  /* every other pixel transparent */
            alpha = 16;
        }
        colour &= 0x7fffu;
        const uint16_t key = (uint16_t)(colour | (alpha < 30 ? 0x8000u : 0u));
        unsigned id = 0;
        if (textured) {
            id = FIRST_TEXTURE_ID + texture_ids++ % (64u - FIRST_TEXTURE_ID);
        } else {
            for (unsigned i = 0; i < ids && !id; ++i)
                if (key_of[i] == key) id = i + 1;
            if (!id) {
                if (ids < FLAT_IDS) key_of[ids++] = key;
                id = ids;
            }
        }
        if ((int)p.space != space) {
            if (open) glEnd();
            open = false;
            if (p.space == G3_CAMERA) sf_g3_camera(s);
            else sf_g3_screen();
            space = p.space;
        }
        const uint32_t fmt = POLY_CULL_NONE | POLY_ALPHA(alpha) | POLY_ID(id) |
                             POLY_RENDER_FAR_POLYS | POLY_RENDER_1DOT_POLYS;
        if (!open || fmt != last_fmt) {
            if (open) glEnd();
            glPolyFmt(fmt);
            glBegin(GL_TRIANGLES);
            open = true;
            last_fmt = fmt;
            last_colour = (uint16_t)~colour;
        }
        /* Sheet p.color at p.color * 16 KiB of slot 0: 256 x 128 texels,
         * 4 bits, texel 0 transparent; rows wrap like the GSU's bank. */
        const uint32_t want = textured ? (uint32_t)p.color * (16384u >> 3) | (1u << 17) | (5u << 20) |
                                             (4u << 23) | (3u << 26) | (1u << 29)
                                       : 0u;
        if (want != texture) {
            GFX_TEX_FORMAT = want;
            texture = want;
        }
        if (textured) GFX_PAL_FORMAT = palette * 2u;  /* 16-byte units */
        if (colour != last_colour) {
            glColor(colour);
            last_colour = colour;
        }
        if (p.space == G3_CAMERA) {
            for (unsigned i = 0; i < p.count; ++i)
                if (v[i].z > 0x2fff) v[i].z = 0x2fff;
        } else if (sf_g3_hofs | sf_g3_vofs) {
            const unsigned n = p.kind == G3_SPRITE ? 1u : p.kind == G3_RECT ? 2u : p.count;
            for (unsigned i = 0; i < n; ++i) {
                v[i].x = (int16_t)(v[i].x - sf_g3_hofs);
                v[i].y = (int16_t)(v[i].y - sf_g3_vofs);
            }
        }
        if (p.kind == G3_SPRITE) {
            /* Texels (s, t)..(s + w, t + w) over the size x size square. */
            const G3Vert a = v[0], t = v[1];
            const int16_t x0 = a.x, y0 = a.y, x1 = (int16_t)(a.x + a.z), y1 = (int16_t)(a.y + a.z);
            const int s0 = t.x * 16, t0 = t.y * 16, s1 = (t.x + t.z) * 16, t1 = (t.y + t.z) * 16;
            GFX_TEX_COORD = TEXTURE_PACK(s0, t0);
            glVertex3v16(x0, y0, 0);
            GFX_TEX_COORD = TEXTURE_PACK(s1, t0);
            glVertex3v16(x1, y0, 0);
            GFX_TEX_COORD = TEXTURE_PACK(s1, t1);
            glVertex3v16(x1, y1, 0);
            GFX_TEX_COORD = TEXTURE_PACK(s0, t0);
            glVertex3v16(x0, y0, 0);
            GFX_TEX_COORD = TEXTURE_PACK(s1, t1);
            glVertex3v16(x1, y1, 0);
            GFX_TEX_COORD = TEXTURE_PACK(s0, t1);
            glVertex3v16(x0, y1, 0);
        } else if (p.kind == G3_TEXPOLY) {
            const G3Vert *t = &s->vert[p.first + p.count];
            for (unsigned i = 2; i < p.count; ++i) {
                const unsigned at[3] = {0, i - 1, i};
                for (unsigned j = 0; j < 3; ++j) {
                    const G3Vert q = v[at[j]], u = t[at[j]];
                    GFX_TEX_COORD = TEXTURE_PACK(u.x * 16, u.y * 16);
                    glVertex3v16(q.x, q.y, q.z);
                }
            }
        } else if (p.kind == G3_RECT) {
            const G3Vert a = v[0], b = v[1];
            glVertex3v16(a.x, a.y, 0);
            glVertex3v16(b.x, a.y, 0);
            glVertex3v16(b.x, b.y, 0);
            glVertex3v16(a.x, a.y, 0);
            glVertex3v16(b.x, b.y, 0);
            glVertex3v16(a.x, b.y, 0);
        } else if (p.kind == G3_LINE) {
            glVertex3v16(v[0].x, v[0].y, v[0].z);
            glVertex3v16(v[1].x, v[1].y, v[1].z);
            glVertex3v16(v[1].x, v[1].y, v[1].z);
        } else {
            for (unsigned i = 2; i < p.count; ++i) {
                glVertex3v16(v[0].x, v[0].y, v[0].z);
                glVertex3v16(v[i - 1].x, v[i - 1].y, v[i - 1].z);
                glVertex3v16(v[i].x, v[i].y, v[i].z);
            }
        }
        ++sent;
    }
    if (open) glEnd();
    const u32 ticks = SnesDs_Clock() - start;
    g_sf_gpu3d.submit_ticks += ticks;
    if (ticks > g_sf_gpu3d.peak_submit_ticks) g_sf_gpu3d.peak_submit_ticks = ticks;
    g_sf_gpu3d.prims += sent;
    ++g_sf_gpu3d.submitted;
}
#endif

static void sf_g3_show(bool native)
{
    if (native) {
        /* The oldest native scene not shown yet: one sent at a later
         * launch, else the pending one. */
        if (!sf_g3.waiting && sf_g3.pending) sf_g3_send();
        if (sf_g3.waiting) {
#if !defined(SF_HOST)
            SnesDs_VideoHwQueue3dSwap(GL_TRANS_MANUALSORT);
#endif
            SF_G3_PRESENT();  /* the flip: this frame shows the new scene */
            sf_g3.waiting = false;
        }
    }
#if !defined(SF_HOST)
    if (native != sf_g3.layer_on) {
        SnesDs_VideoHwSet3dLayer(native ? 0 : -1);
        SF_G3_PRESENT();  /* the layer turns on or off */
    }
#endif
    sf_g3.layer_on = native;
}

/* A picture flip: 1 shows a native scene, 2 a GSU picture, 3 a picture
 * no renderer launch drew (another Super FX program's). */
static void sf_g3_flip(int kind)
{
    if (kind == 3) {
        if (sf_g3.layer_on) {
            ++g_sf_gpu3d.foreign_flips;
            sf_g3_show(false);
        }
        return;
    }
    ++g_sf_gpu3d.flips;
    if (kind == 2) ++g_sf_gpu3d.hidden_flips;
    sf_g3_show(kind == 1);
}

/* Before (scanned false) and after (true) the scanout of each video tick.
 * The picture flip is the raster interrupt that swaps the picture pages
 * ($4A/$4C) and BG1's tile base, one tick after phase 6 ($18 on the
 * controls screen). The launch finished at phase 6 is the one it shows.
 * A swap during the scanout reaches the screen with the next tick's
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
        if (!sf_g3.ready.valid && sf_g3.fin.valid) {
            sf_g3.ready = sf_g3.fin;
            sf_g3.fin.valid = false;
        }
        const int kind = !sf_g3.ready.valid ? 3 : sf_g3.ready.native ? 1 : 2;
        sf_g3.ready.valid = false;
        if (scanned) sf_g3.due = (int8_t)kind;
        else sf_g3_flip(kind);
    }
    if ((g_ram[0] == 6 || g_ram[0] == 0x18) && sf_g3.fin.valid && !sf_g3.ready.valid) {
        /* The guest has the finished picture and flips it next, in a
         * raster interrupt of a later scanout. The next launch can finish
         * before that, while the phase still reads 6: keep the first. */
        sf_g3.ready = sf_g3.fin;
        sf_g3.fin.valid = false;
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
