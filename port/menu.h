/* MENU=1: the bottom screen's menu (snesrecomp-nds, include/touch_menu.h) in
 * the letters of the game's messages, which text.h describes. The game uses
 * every button, so the pen does all of this. */
#pragma once
#include "touch_menu.h"

/* Paint the same starfield each time the bottom screen menu opens. */
static void sf_menu_starfield(const SnesDsMenuCanvas *canvas)
{
    uint32_t seed = 0x2a65;
    for (unsigned i = 0; i < 70; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const int x = (int)(seed >> 24), y = (int)(seed >> 16 & 255u) * 3 / 4;
        SnesDs_MenuPixel(canvas, x, y, (seed >> 12 & 3u) ? kSnesDsMenuAccent : kSnesDsMenuHighlight);
    }
}

/* One letter from the cartridge: 12 rows of 16 pixels, leftmost in the top
 * bit, and its width with the gap after it. */
static unsigned sf_menu_glyph(uint8_t c, uint16_t rows[12])
{
    const G3Ctx x = {.g = &gsu, .ram = gsu.ram};
    if (c == ' ') return 5;
    const unsigned glyph = g3_rb(&x, 1, (uint16_t)(SF_TEXT_GLYPH + c));
    for (unsigned i = 0; i < 12; ++i) rows[i] = g3_rw(&x, 1, (uint16_t)(SF_TEXT_FONT + 24u * glyph + 2u * i));
    return g3_rb(&x, 1, (uint16_t)(SF_TEXT_WIDTH + glyph));
}

#if SF_GLIDE
static int sf_menu_smooth(void) { return sf_g3_mode == SF_GLIDE_BLEND; }
static void sf_menu_set_smooth(int on) { sf_g3_mode = on ? SF_GLIDE_BLEND : SF_GLIDE_OFF; }
#endif
static int sf_menu_limit(void) { return sf_g3_limit; }
static void sf_menu_set_limit(int limit) { sf_g3_limit = (uint8_t)limit; }

static const SnesDsMenuItem sf_menu_item[] = {
#if SF_GLIDE
    {"SMOOTH MOTION", kSnesDsMenuSwitch, 0, 1, NULL, sf_menu_smooth, sf_menu_set_smooth},
#endif
    {"FX FRAME LIMIT", kSnesDsMenuValue, SF_LIMIT_LEAST, SF_LIMIT_MOST, "FPS", sf_menu_limit, sf_menu_set_limit},
    {"VOLUME", kSnesDsMenuValue, 0, kSnesDsVolumeMost, NULL, SnesDs_Volume, SnesDs_SetVolume},
    {"DEBUG", kSnesDsMenuScreens, 0, 0, "SCREEN OFF", NULL, NULL},
};
static const SnesDsMenu sf_menu = {
    .title = "STAR FOX DS",
    .item = sf_menu_item,
    .count = sizeof sf_menu_item / sizeof sf_menu_item[0],
    .glyph = sf_menu_glyph,
    .background = sf_menu_starfield,
    .accent_rgb15 = RGB15(13, 15, 21),
};
