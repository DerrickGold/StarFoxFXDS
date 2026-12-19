/* Compare the Continue screen's model (gpu3d_render_one in port/gpu3d.h)
 * with the original program at $01:840A, on the player's ROM:
 *
 *   sh tools/gpu3d/one.sh sf.sfc [VIEWS]
 *
 * Every model of the screen's list ($03:ED30) is drawn at random angles and
 * distances by both, and the pictures are compared pixel by pixel. The
 * reference rasterizer (raster.h) is not the GSU's, so edges may differ:
 * the pixel count is a report, a left-out model is a failure. */
#include "gpu3d.h"
#include "raster.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const SrGsuProgram g_sr_gsu_program;
static uint8_t *rom;
static uint8_t rom_byte(void *context, uint32_t offset) { (void)context; return rom[offset]; }
struct Cart;
uint8_t cart_read_rom_at(struct Cart *cart, uint32_t offset) { (void)cart; return rom[offset]; }
void cart_set_chip(void) {}
static uint8_t ram[32768] __attribute__((aligned(4)));
static uint32_t seed = 1;
static uint32_t any(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void put(unsigned at, int v) { ram[at] = (uint8_t)v; ram[at + 1] = (uint8_t)(v >> 8); }

int main(int argc, char **argv)
{
    static G3Scene s;
    static uint8_t have[G3R_W * G3R_H];
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) { fprintf(stderr, "usage: one ROM [VIEWS]\n"); return 2; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, size & 1023, SEEK_SET);
    rom = malloc((size_t)size);
    if (!rom || fread(rom, 1, (size_t)(size & ~1023L), f) != (size_t)(size & ~1023L)) return 2;
    fclose(f);
    const unsigned views = argc > 2 ? (unsigned)atoi(argv[2]) : 200;
    unsigned models = 0, failed = 0;
    double wrong_all = 0, drawn_all = 0, sum = 0, off = 0;
    for (const uint8_t *p = rom + 0x1ed30; ; p += 2) {  /* $03:ED30 */
        const unsigned header = p[0] | p[1] << 8;
        if (!header) break;
        ++models;
        unsigned lost = 0;
        double wrong = 0, drawn = 0;
        for (unsigned v = 0; v < views; ++v) {
            memset(ram, 0, sizeof ram);
            put(0x1a, (int)header);
            put(0x20, (int)(any() & 255)); put(0x22, (int)(any() & 255)); put(0x24, (int)(any() & 255));
            put(0x2a, 150 + 20 * (int)(any() % 43));
            put(0x34, 0x4c); put(0x36, 0x5c); put(0x3a, 223); put(0x3e, 191);
            put(0x44, (int)v); put(0x46, (int)v);
            put(0x4e, 0x8b8a); put(0x50, 0x8faa);
            put(0xd2, 0x7ffe); put(0xda, 0x7ffe); put(0xe2, 0x7ffe);
            SrGsu g;
            if (!sr_gsu_init(&g, &g_sr_gsu_program, ram, sizeof ram, rom_byte, NULL)) return 2;
            g.scbr = 0x0b; g.scmr = 0x39; g.pbr = 1;
            if (!g3_textures) { if (!g3r_load(&g)) return 2; g3_textures = true; }
            if (!gpu3d_render_one(&g, ram, &s)) ++lost;
            g3r_draw(&s, have);
            sr_gsu_write(&g, 0, 0x301e, 0x0a);
            sr_gsu_write(&g, 0, 0x301f, 0x84);
            while ((g.sfr & SR_GSU_GO) && !g.fault) sr_gsu_step(&g, 100000);
            if (g.fault) { printf("$%04X: the original stopped with fault %d at %06x, r10 %04x r11 %04x r14 %04x angles %02x %02x %02x z %d frame %u\n", header, g.fault, (unsigned)g.fault_pc, g.r[10], g.r[11], g.r[14], ram[0x20], ram[0x22], ram[0x24], ram[0x2a] | ram[0x2b] << 8, v); break; }
            const double n = 1800 + 187.0 * s.vertices + 383.0 * s.faces + 627.0 * s.lines + s.area * 277.0 / 128 + 51.0 * s.rows;
            sum += (double)g.instructions; off += n - (double)g.instructions;
            for (unsigned y = 0; y < G3R_H; ++y)
                for (unsigned x = 0; x < G3R_W; ++x) {
                    const uint8_t *t = ram + 0x2c00 + (x / 8 * 24 + y / 8) * 32 + (y & 7) * 2;
                    const unsigned b = 7 - (x & 7);
                    const unsigned want = (t[0] >> b & 1) | (t[1] >> b & 1) << 1 | (t[16] >> b & 1) << 2 | (t[17] >> b & 1) << 3;
                    wrong += want != have[y * G3R_W + x];
                    drawn += want != 0;
                }
        }
        if (getenv("ONE_LIST")) printf("$%04X: %.0f of %.0f drawn pixels differ per view\n", header, wrong / views, drawn / views);
        if (lost) { printf("$%04X: %u of %u views incomplete (%#x)\n", header, lost, views, (unsigned)s.fail); ++failed; }
        if (!drawn) printf("$%04X: the original drew nothing\n", header);
        wrong_all += wrong; drawn_all += drawn;
    }
    printf("%u models, %u views each: %u incomplete; %.1f%% of the drawn pixels differ; instruction estimate %+.1f%%\n",
           models, views, failed, 100 * wrong_all / drawn_all, 100 * off / sum);
    return failed != 0 || !models;
}
