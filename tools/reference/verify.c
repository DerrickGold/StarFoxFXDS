/* Compare generated Super FX C with independently captured checkpoints.
 * Build instructions and the expected CPU actions are in README.md. */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __NDS__
#include <nds.h>
#include <filesystem.h>
#include "gsu_adapter.h"
#include "rom_shadow.h"
#include "snes/rom.h"
static Cart *cart;
#else
#include <zlib.h>
#endif
#include "snesrecomp/gsu.h"
#include "sites.h"

static SrGsu g;
static uint8_t ram[RAM_BYTES];
static uint8_t before[REG_BYTES + RAM_BYTES], after[REG_BYTES + RAM_BYTES];

static void load(const char *name, uint8_t *data, size_t size) {
    FILE *fp = fopen(name, "rb");
    if (!fp || fread(data, 1, size, fp) != size || fgetc(fp) != EOF || ferror(fp)) {
        fprintf(stderr, "cannot read %zu bytes from %s\n", size, name);
        exit(1);
    }
    fclose(fp);
}

#ifndef __NDS__
static uint8_t rom[ROM_BYTES];
static uint8_t read_rom(void *context, uint32_t offset) {
    (void)context;
    if (offset >= sizeof rom) {
        fprintf(stderr, "ROM offset out of range %08" PRIx32 "\n", offset);
        exit(1);
    }
    return rom[offset];
}
#endif

static void write_register(uint16_t address, uint8_t value) {
#ifdef __NDS__
    cart_write(cart, 0, address, value);
#else
    sr_gsu_write(&g, 0, address, value);
#endif
}

static void capture(const char *directory, const char *site, const char *phase, uint8_t *data) {
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/reference-%s-%s.bin", directory, site, phase);
    if (n < 0 || (size_t)n >= sizeof path) exit(1);
    load(path, data, REG_BYTES + RAM_BYTES);
}

static bool compare(const struct checkpoint *site, unsigned budget) {
    memcpy(ram, before + REG_BYTES, sizeof ram);
#ifdef __NDS__
    sr_gsu_reset(&g);
#else
    if (!sr_gsu_init(&g, &g_sr_gsu_program, ram, sizeof ram, read_rom, NULL)) {
        fprintf(stderr, "GSU init failed\n");
        exit(1);
    }
#endif
    /* Restore R0..R14. R15 is written last to start execution. ROMBR,
     * RAMBR and the cache base are internal state between launches. */
    for (unsigned i = 0; i < 30; ++i)
        write_register(0x3000 + i, before[i]);
    g.sfr = word(before + 0x30);
    g.rombr = before[0x36];
    g.rambr = before[0x3c];
    g.cbr = word(before + 0x3e);
    sr_gsu_latch_rom(&g);
    write_register(0x3037, before[0x37]);
    write_register(0x3038, before[0x38]);
    write_register(0x3039, before[0x39]);
    write_register(0x3034, site->entry >> 16);
    write_register(0x303a, before[0x3a] | SR_GSU_RON | SR_GSU_RAN);
    write_register(0x301e, (uint8_t)site->entry);
    write_register(0x301f, (uint8_t)(site->entry >> 8));
    uint64_t total = 0;
    while ((g.sfr & SR_GSU_GO) && g.fault == SR_GSU_OK && total < 10000000) {
        unsigned used = sr_gsu_step(&g, budget);
        if (used > budget) {
            printf("%s used %u instructions with budget %u\n", site->name, used, budget);
            return false;
        }
        if (!used) break;
        total += used;
    }
#ifdef __NDS__
    printf("%s %u", site->name, budget);
#else
    printf("%-7s %06x budget %5u  steps %" PRIu64 "  RAM %08lx",
           site->name, site->entry, budget, total, crc32(0, ram, sizeof ram));
#endif
    if (g.fault || (g.sfr & SR_GSU_GO) || !total) {
        printf("  FAIL fault %d at %06" PRIx32 " PC %06" PRIx32 " SFR %04x\n",
               g.fault, g.fault_pc, g.pc, g.sfr);
        return false;
    }
    /* Reset-time unpack runs with IRQs masked. Later the game's IRQ stub
     * reads both SFR bytes, acknowledging STOP before the CPU resumes. */
    bool irq = (g.sfr & SR_GSU_IRQ) != 0;
    if (site->entry != 0x01b301) (void)sr_gsu_read(&g, 0, 0x3031);
    write_register(0x303a, before[0x3a]);
    unsigned different = 0;
    for (unsigned i = 0; i < sizeof ram; ++i) {
        if (ram[i] == after[REG_BYTES + i]) continue;
        if (!different)
            printf("  first $70:%04x got %02x expected %02x", i, ram[i], after[REG_BYTES + i]);
        ++different;
    }
    if (different) printf("  %u RAM bytes differ", different);
    bool ok = !different;
    for (unsigned i = 0; i < 16; ++i) {
        unsigned expected = word(after + 2 * i);
        if (g.r[i] != expected) {
            printf("  R%u got %04x expected %04x", i, g.r[i], expected);
            ok = false;
        }
    }
    if (!irq) {
        printf("  no STOP IRQ");
        ok = false;
    }
    const struct { const char *name; unsigned actual, expected; } checks[] = {
        {"SFR", g.sfr, word(after + 0x30)},
        {"PBR", g.pbr, after[0x34]},
        {"ROMBR", g.rombr, after[0x36]},
        {"SCMR", g.scmr, after[0x3a]},
        {"RAMBR", g.rambr, after[0x3c]},
        {"CBR", g.cbr, word(after + 0x3e)},
    };
    for (unsigned i = 0; i < sizeof checks / sizeof *checks; ++i) {
        if (checks[i].actual != checks[i].expected) {
            printf("  %s got %04x expected %04x", checks[i].name, checks[i].actual, checks[i].expected);
            ok = false;
        }
    }
    puts(ok ? "  PASS" : "  FAIL");
    return ok;
}

#ifdef __NDS__
/* The runner reads this aligned block externally. Keep diagnostics outside
 * the game ABI and explicitly publish the ARM9's cached stores. */
volatile uint32_t gsu_result[4] __attribute__((aligned(32)));

static void publish(unsigned stage, unsigned passed, unsigned runs) {
    gsu_result[0] = stage;
    gsu_result[1] = passed;
    gsu_result[2] = runs;
    gsu_result[3] = g_snesds_rom_shadow_stats.loads;
    DC_FlushRange((const void *)gsu_result, sizeof gsu_result);
}

int main(void) {
    consoleDemoInit();
    publish(1, 0, 0);
    if (!nitroFSInit(NULL)) return 1;
    publish(2, 0, 0);
    SrRomInfo info;
    if (!SnesDs_RomPagedInit(fopen("nitro:/rom.sfc", "rb"), &info) ||
        !info.superfx || info.payload_size != ROM_BYTES) return 1;
    publish(3, 0, 0);
    cart = cart_init(NULL);
    if (!cart || !cart_load_paged(cart, info.mapping, ROM_BYTES, 0)) return 1;
    cart_set_chip(cart, SR_CART_CHIP_SUPERFX);
    const SnesDsGsu board = { &g, &g_sr_gsu_program, ram, sizeof ram };
    if (!SnesDs_GsuAttach(cart, &board)) return 1;
    unsigned passed = 0, runs = 0;
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i) {
        publish(10 + i, passed, runs);
        capture("nitro:", sites[i].name, "before", before);
        capture("nitro:", sites[i].name, "after", after);
        passed += compare(&sites[i], 65536);
        passed += compare(&sites[i], 1);
        runs += 2;
    }
    publish(100, passed, runs);
    for (;;) swiWaitForVBlank();
}
#else
int main(int argc, char **argv) {
    if (argc < 3 || argc > 4) {
        fprintf(stderr, "usage: verify sf.sfc capture-directory [site]\n");
        return 1;
    }
    load(argv[1], rom, sizeof rom);
    if (crc32(0, rom, sizeof rom) != 0x8fc4e6d0u) {
        fprintf(stderr, "need Star Fox US revision 2\n");
        return 1;
    }
    unsigned runs = 0, passed = 0;
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i) {
        const char *name = sites[i].name;
        if (argc == 4 && strcmp(argv[3], name)) continue;
        capture(argv[2], name, "before", before);
        capture(argv[2], name, "after", after);
        passed += compare(&sites[i], 65536);
        passed += compare(&sites[i], 1);
        runs += 2;
    }
    printf("%u of %u comparisons passed\n", passed, runs);
    return (!runs || passed != runs) ? 1 : 0;
}
#endif
