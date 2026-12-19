/* Compare the native map pictures (port/planet.h) and the outlines of the
 * scene wipe (port/wipe.h) with the original Super FX programs, translated, on the player's ROM:
 *
 *   sh tools/gpu3d/planet.sh sf.sfc [LAUNCHES]
 *
 * Every launch starts both from the same board RAM with a random scene:
 * kind of planet, size, position, turn, light and background. The
 * pictures, the rest of board RAM, COLOR, CMODE and the ROM bank must be
 * equal. The tables the ball fills before use ($05C2-$07FF, $0982-$0D3F)
 * are left out. It also prints how far the instruction estimate is off. */
#include "gpu3d.h"
#include "text.h"
#include "planet.h"
#include "wipe.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const SrGsuProgram g_sr_gsu_program;
static uint8_t *rom;
static uint8_t rom_byte(void *context, uint32_t offset) { (void)context; return rom[offset]; }
/* The board is not plugged into a cartridge here. */
struct Cart;
uint8_t cart_read_rom_at(struct Cart *cart, uint32_t offset) { (void)cart; return rom[offset]; }
void cart_set_chip(void) {}
static uint8_t original[32768] __attribute__((aligned(4))), native[32768] __attribute__((aligned(4)));
static uint32_t seed = 1;
static uint32_t any(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static int between(int a, int b) { return a + (int)(any() % (unsigned)(b - a + 1)); }
static void put(unsigned at, int v) { original[at] = (uint8_t)v; original[at + 1] = (uint8_t)(v >> 8); }

static bool scratch(unsigned at) { return (at >= 0x5c2 && at < 0x800) || (at >= 0x982 && at < 0xd40); }

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f) { fprintf(stderr, "usage: planet ROM [LAUNCHES]\n"); return 2; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, size & 1023, SEEK_SET);
    rom = malloc((size_t)size);
    if (!rom || fread(rom, 1, (size_t)(size & ~1023L), f) != (size_t)(size & ~1023L)) return 2;
    fclose(f);
    const unsigned total = argc > 2 ? (unsigned)atoi(argv[2]) : 20000;
    static const struct { const char *name; uint32_t pc; uint32_t (*run)(SrGsu *); } kinds[4] = {
        { "ball", SF_BALL_LAUNCH, sf_ball_run }, { "icon", SF_ICON_LAUNCH, sf_icon_run },
        { "scale", SF_SCALE_LAUNCH, sf_scale_run },
        { "wipe", SF_WIPE_LAUNCH, sf_wipe_run } };
    unsigned failed = 0;
    for (unsigned k = 0; k < 4; ++k) {
        double sum = 0, off = 0, worst = 0;
        unsigned bad = 0;
        for (unsigned i = 0; i < total; ++i) {
            for (unsigned at = 0; at < sizeof original; at += 4) { const uint32_t v = any(); memcpy(original + at, &v, 4); }
            const int radius = k == 0 ? between(1, 63) : between(1, 111);
            put(0x98, between(0, 63)); put(0x9a, between(0, 15));
            put(0x1f2, radius); put(0x30, i % 4 ? 0x7800 : between(0, 0x7fff));
            const bool zoom = i % 3 == 0;
            const int x = zoom ? 64 : between(radius, 127 - radius < radius ? radius : 127 - radius);
            put(0x1f8, k == 1 ? between(16, 112) : x); put(0x1fa, k == 1 ? between(16, 112) : zoom ? 64 : between(0, 127));
            put(0x3c, i % 5 ? 0 : between(0, 60)); put(0x3e, i % 5 ? 127 : between(60, 127));
            for (unsigned p = 0; p < 3; ++p) { put(0x26 + 2 * p, between(-300, 300)); put(0x1d6 + 2 * p, between(-20000, 20000)); }
            /* The picture memory ends at x 160: past it PLOT would hit the stack. */
            const int sizes[3] = { radius + 17, between(1, 64), between(1, 190) };
            const int size = sizes[i % 3], middle = original[0x1f8];
            put(0xb6, 32); put(0xbc, middle + (size + 1) / 2 < 158 ? size : 2 * (157 - middle) - 1);
            /* Any place in the bank is a list of random lines up to an $FF. */
            if (k == 3) put(0x28, between(0x8000, 0xffff));
            memcpy(native, original, sizeof native);
            SrGsu a, b;
            if (!sr_gsu_init(&a, &g_sr_gsu_program, original, sizeof original, rom_byte, NULL)) return 2;
            a.scbr = 0x0b; a.scmr = 0x1b; a.pbr = 1; a.cfgr = 0xa0; a.clsr = 1;
            b = a;
            b.ram = native;
            sr_gsu_write(&a, 0, 0x301e, (uint8_t)kinds[k].pc);
            sr_gsu_write(&a, 0, 0x301f, (uint8_t)(kinds[k].pc >> 8));
            while ((a.sfr & SR_GSU_GO) && !a.fault) sr_gsu_step(&a, 100000);
            if (a.fault) { printf("%s: the original stopped with fault %d at %06x\n", kinds[k].name, a.fault, (unsigned)a.fault_pc); return 1; }
            const uint32_t n = kinds[k].run(&b);
            unsigned at = 0;
            while (at < sizeof native && ((k < 3 && scratch(at)) || original[at] == native[at])) ++at;
            if (at < sizeof native || a.colr != b.colr || a.rambr != b.rambr || a.por != b.por || a.rombr != b.rombr) {
                if (++bad <= 3) printf("%s launch %u: first difference at $%04x (%02x, native %02x), color %02x/%02x mode %x/%x bank %x/%x; kind %u size %u/%u at %d,%d\n",
                    kinds[k].name, i, at, at < sizeof native ? original[at] : 0, at < sizeof native ? native[at] : 0, a.colr, b.colr, a.por, b.por, a.rombr, b.rombr,
                    original[0x98], original[0x1f2], original[0xbc], original[0x1f8], original[0x1fa]);
            }
            if (getenv("PLANET_FIT")) printf("fit %s %d %d %d %d %d %d %d\n", kinds[k].name, (int)a.instructions, original[0x1f2], original[0x1f8], original[0x1fa], original[0x3c], original[0x3e], original[0xbc]);
            const double error = fabs((double)n - (double)a.instructions);
            sum += (double)a.instructions; off += (double)n - (double)a.instructions;
            if (a.instructions > 5000 && error / (double)a.instructions > worst) worst = error / (double)a.instructions;
        }
        printf("%s: %u of %u launches equal; instruction estimate %+.2f%% overall, worst %.1f%%\n", kinds[k].name, total - bad, total, 100 * off / sum, 100 * worst);
        failed += bad;
    }
    return failed != 0;
}
