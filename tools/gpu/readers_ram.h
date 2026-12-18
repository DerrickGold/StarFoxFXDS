/* Host only. Forced into the census copies of the generated Super FX
 * program, snesrecomp/gsu_ops.h and gsu.c by tools/gpu/readers.sh. Each
 * helper reports one board RAM access to tools/gpu/readers.h and then
 * performs exactly the original access. */
#ifndef SF_READERS_RAM_H
#define SF_READERS_RAM_H
#include <stdbool.h>
#include <stdint.h>

struct SrGsu;
void readers_ram(const uint8_t *p, unsigned bytes, int store);
void readers_word(const struct SrGsu *g, uint16_t addr, bool byte, int store);
void readers_pair(const uint8_t *bank, unsigned src, unsigned mask, unsigned dst, int copy);
void readers_fill(const uint8_t *bank, uint16_t x, unsigned stores, uint32_t mask);
/* readback.sh only: ROM reads of the polygon hook copy. */
uint8_t readers_rom_read(struct SrGsu *g, uint32_t offset);

static inline uint8_t readers_ld8(const uint8_t *bank, unsigned i) {
    readers_ram(bank + i, 1, 0);
    return bank[i];
}
static inline void readers_st8(uint8_t *bank, unsigned i, uint8_t v) {
    readers_ram(bank + i, 1, 1);
    bank[i] = v;
}
#endif
