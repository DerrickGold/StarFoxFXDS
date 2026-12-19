/* Can the native renderer (port/gpu3d.h) draw everything in the ROM?
 *
 *   sh tools/gpu3d/models.sh sf.sfc
 *
 * The original 3D program is not in a GPU3D=1 cartridge, so a launch that
 * the renderer cannot translate would show an incomplete picture. Recorded
 * launches only cover the scenes somebody flew through. This finds every
 * shape header in bank 0 by its form and renders each one alone, in empty
 * board RAM: near, middle and far, six attitudes, with the object flags,
 * animation frames and colour tables below. It prints each failure and
 * exits 1 if there was one. Pictures are not compared (bench.c does that
 * on recordings). */
#include "gpu3d.h"
#include "raster.h"
#include <stdio.h>
#include <stdlib.h>

static uint8_t *rom;
static uint8_t rom_byte(void *context, uint32_t offset)
{
    (void)context;
    return rom[offset];
}

static uint8_t ram[32768];
static unsigned rom_word(unsigned address) { return rom[address & 0x7fff] | rom[(address & 0x7fff) + 1] << 8; }
static void put(unsigned at, int value)
{
    ram[at] = (uint8_t)value;
    ram[at + 1] = (uint8_t)(value >> 8);
}

enum { FIRST = 0xa900, LAST = 0xf600, NODE = 0x220 };

/* Points (0), bank (2), faces (3), position (5), scale (7), radius (16),
 * colours (18) and four simpler shapes for the distance (20-26). */
static bool is_header(unsigned h)
{
    const unsigned points = rom_word(h), faces = rom_word(h + 3), radius = rom_word(h + 16);
    if ((points && points < 0x8000) || (faces && faces < 0x8000) || !(points | faces)) return false;
    if (rom[(h + 2) & 0x7fff] >= 0x20 || rom_word(h + 5) || rom[(h + 7) & 0x7fff] >= 8) return false;
    if (!radius || radius >= 0x1000 || rom_word(h + 18) < 0x8000) return false;
    for (unsigned k = 20; k < 28; k += 2)
        if (rom_word(h + k) < FIRST || rom_word(h + k) >= LAST) return false;
    return true;
}

typedef struct { uint8_t flags, frames, step, colour_frame; uint16_t colours; } State;

int main(int argc, char **argv)
{
    static const State states[] = {
        {0, 16, 1, 0, 0}, {0, 8, 17, 0, 0}, {0, 8, 0, 1, 0},
        {0x01, 1, 0, 0, 0}, {0x02, 1, 0, 0, 0}, {0x03, 1, 0, 0, 0}, {0x04, 1, 0, 0, 0},
        {0x08, 4, 9, 0, 0}, {0x09, 1, 0, 0, 0}, {0x0a, 1, 0, 0, 0}, {0x0b, 1, 0, 0, 0},
        {0x20, 1, 0, 0, 0}, {0x28, 1, 0, 0, 0}, {0x80, 1, 0, 0, 0}, {0x82, 1, 0, 0, 0},
        {0xa0, 1, 0, 0, 0},
        {0, 2, 0, 1, 0x8213}, {0, 2, 0, 1, 0x8562}, {0, 2, 0, 1, 0x82ed}, {0, 2, 0, 1, 0x8566},
        {0, 2, 0, 1, 0x8481}, {0, 2, 0, 1, 0x854c}, {0, 2, 0, 1, 0x88d0}, {0, 2, 0, 1, 0x83c1},
        {0, 2, 0, 1, 0x8594}, {0, 2, 0, 1, 0x8552}, {0, 2, 0, 1, 0x8546}, {0, 2, 0, 1, 0x8873},
        {0, 2, 0, 1, 0x8899}, {0, 2, 0, 1, 0x800c}, {0, 2, 0, 1, 0x80fc}, {0, 2, 0, 1, 0x8421},
    };
    static const uint8_t distance[] = {2, 4, 9};
    static SrGsuProgram program;
    static SrGsu gsu;
    static G3Scene s;
    FILE *f = argc == 2 ? fopen(argv[1], "rb") : NULL;
    if (!f) {
        fputs("usage: models ROM\n", stderr);
        return 2;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f), header = size & 1023;
    program.rom_size = (uint32_t)(size - header);
    rom = malloc(program.rom_size);
    fseek(f, header, SEEK_SET);
    if (!rom || fread(rom, 1, program.rom_size, f) != program.rom_size) return 2;
    fclose(f);
    gsu.program = &program;
    gsu.read = rom_byte;
    gsu.ram = ram;
    gsu.ram_size = sizeof ram;
    if (!g3r_load(&gsu)) return 2;
    g3_textures = true;

    unsigned models = 0, failed = 0, drawn = 0;
    unsigned long scenes = 0, bad = 0;
    for (unsigned h = FIRST; h < LAST; ++h) {
        if (!is_header(h)) continue;
        ++models;
        const int radius = (int)rom_word(h + 16);
        unsigned faults = 0, prims = 0;
        uint32_t why = 0;
        for (unsigned k = 0; k < sizeof states / sizeof *states; ++k)
            for (unsigned frame = 0; frame < states[k].frames; ++frame)
                for (unsigned view = 0; view < 18; ++view) {
                    const State *state = &states[k];
                    int z = radius * distance[view / 6] + 60;
                    if (z > 12000) z = 12000;
                    memset(ram, 0, sizeof ram);
                    put(0x34, 0x70);  /* the picture's centre */
                    put(0x36, 0x60);
                    put(0x3a, 223);   /* and its last column and row */
                    put(0x3e, 191);
                    put(0xf4, -60);   /* the light */
                    put(0xf6, 61);
                    put(0xf8, -96);
                    put(0x21e, NODE);
                    ram[NODE + 4] = (uint8_t)(view % 6 * 43 + 11);
                    ram[NODE + 5] = (uint8_t)(view % 6 * 85);
                    ram[NODE + 6] = (uint8_t)(view % 6 * 29);
                    ram[NODE + 7] = state->flags;
                    put(NODE + 8, (int)h);
                    put(NODE + 16, radius / 5);
                    put(NODE + 18, -radius / 7);
                    put(NODE + 20, z);
                    put(NODE + 22, state->colours);
                    ram[NODE + 24] = (uint8_t)(frame * state->step);
                    ram[NODE + 25] = (uint8_t)(state->step == 1 ? frame : 0);
                    ram[NODE + 26] = (uint8_t)(state->colour_frame ? frame : 0);
                    if (state->flags & 12) {
                        put(0x1a0, 8);
                        put(NODE + 10, radius / 5 + 60);
                        put(NODE + 12, -radius / 7);
                        put(NODE + 14, z);
                    }
                    ++scenes;
                    if (!gpu3d_render(&gsu, ram, &s)) {
                        ++faults;
                        why |= s.fail;
                    }
                    prims += s.prims;
                }
        drawn += prims != 0;
        if (!prims) printf("$%04X: never draws anything\n", h);
        if (faults) {
            printf("$%04X: %u scenes incomplete, reasons %#x\n", h, faults, (unsigned)why);
            ++failed;
            bad += faults;
        }
    }
    printf("%u models (%u draw something), %lu scenes: %u models with %lu incomplete scenes\n",
           models, drawn, scenes, failed, bad);
    return !models || failed;
}
