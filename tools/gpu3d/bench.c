/* Host check of the native renderer (port/gpu3d.h) on recorded launches.
 *
 *   sh tools/gpu3d/bench.sh sf.sfc launches.rec... >scenes.csv
 *
 * A recording holds board RAM at each launch, the Super FX picture that the
 * original program drew from it and the instructions it took (SF_GPU3D_RECORD
 * in dev.h). Every launch is rendered again, drawn with the reference
 * rasterizer (raster.h) and compared. One line per launch goes to stdout:
 * the scene's size, the wrong pixels of 224 x 192 and the duration model's
 * features. A summary goes to stderr. Recordings are player ROM data: keep
 * them out of the repository. */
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

int main(int argc, char **argv)
{
    static SrGsuProgram program;
    static SrGsu gsu;
    static G3Scene s;
    static uint8_t ram[32768], half[224 * 192 / 2], want[224 * 192], have[224 * 192];
    uint32_t head[4];
    FILE *f = argc > 2 ? fopen(argv[1], "rb") : NULL;
    if (!f) {
        fputs("usage: bench ROM RECORDING...\n", stderr);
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
    puts("file,launch,tick,ok,fail,wrong,instructions,objects,culled,vertices,faces,hidden,lines,area,rows,stars,"
         "dots,rects,sprites,texfaces,flown,letters,sparks,extra,prims,words,instances");
    for (int i = 2; i < argc; ++i) {
        unsigned long launches = 0, native = 0, wrong_all = 0;
        unsigned prims = 0, words = 0, instances = 0;
        f = fopen(argv[i], "rb");
        if (!f) return 2;
        while (fread(head, sizeof head, 1, f) == 1 && fread(ram, sizeof ram, 1, f) == 1 &&
               fread(half, sizeof half, 1, f) == 1) {
            const bool ok = gpu3d_render(&gsu, ram, &s);
            unsigned wrong = 0;
            if (ok) {
                for (unsigned k = 0; k < sizeof half; ++k) {
                    want[2 * k] = half[k] & 15;
                    want[2 * k + 1] = half[k] >> 4;
                }
                g3r_draw(&s, have);
                for (unsigned k = 0; k < sizeof want; ++k) wrong += want[k] != have[k];
                ++native;
                wrong_all += wrong;
            }
            ++launches;
            if (s.prims > prims) prims = s.prims;
            if (s.words > words) words = s.words;
            if (s.instances > instances) instances = s.instances;
            printf("%d,%u,%u,%d,%#x,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n", i - 2, head[0], head[1],
                   ok, s.fail, wrong, head[2], s.objects, s.culled, s.vertices, s.faces, s.hidden, s.lines, s.area,
                   s.rows, s.stars_ran, s.dots, s.rects, s.sprites, s.texfaces, s.flown, s.letters, s.sparks, s.extra, s.prims, s.words, s.instances);
        }
        fclose(f);
        fprintf(stderr, "%s: %lu of %lu launches native, %.1f wrong pixels of %zu each; peak %u primitives, %u words, "
                        "%u matrices\n", argv[i], native, launches, native ? (double)wrong_all / native : 0.0,
                sizeof want, prims, words, instances);
    }
    return 0;
}
