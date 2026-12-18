/* Private host replay. Observe normalized physical ROM reads, including the
 * word and copy paths, while arm9/rom_shadow.c supplies the actual bytes. */
#include "rom_shadow.h"
#include "snesrecomp/platform_hooks.h"

uint8_t pager_read8(uint32_t offset);
uint16_t pager_read16(uint32_t offset);
void pager_copy(uint32_t offset, void *dest, size_t size);
bool pager_peek(uint32_t offset, void *dest, size_t size);

enum { kSmallPage = 2048, kMaxPages = sizeof rom / kSmallPage, kSizes = 4 };
static struct Lru {
    unsigned count;
    uint16_t order[kMaxPages];
    uint32_t ranks[kMaxPages + 1];
} lru[kSizes];
static int after, through;
static unsigned begin_loads, end_loads, peeks, hits, single_reads, word_reads, copies;
static unsigned scored_peeks, scored_hits;

/* A reference at zero-based rank r misses exactly when capacity <= r.
 * Keep the stacks warm from boot. Only the scored interval adds votes. */
static void pager_touch(uint32_t offset, size_t size) {
    if (offset > sizeof rom || size > sizeof rom - offset) abort();
    if (!size) return;
    static unsigned last = UINT32_MAX;
    const bool scored = tick > after && tick <= through;
    for (unsigned page = offset / kSmallPage; page <= (offset + size - 1) / kSmallPage; ++page) {
        if (page == last) continue;
        last = page;
        for (unsigned k = 0; k < kSizes; ++k) {
            struct Lru *s = &lru[k];
            unsigned p = page >> k;
            if (s->count && s->order[0] == p) continue;
            unsigned rank = 0;
            while (rank < s->count && s->order[rank] != p) ++rank;
            if (scored) ++s->ranks[rank == s->count ? kMaxPages : rank];
            if (rank == s->count) ++s->count;
            memmove(s->order + 1, s->order, rank * sizeof s->order[0]);
            s->order[0] = p;
        }
    }
}

uint8_t sr_platform_rom_read8(uint32_t offset) {
    if (tick > after && tick <= through) ++single_reads;
    pager_touch(offset, 1);
    return pager_read8(offset);
}

uint16_t sr_platform_rom_read16(uint32_t offset) {
    if (tick > after && tick <= through) ++word_reads;
    pager_touch(offset, 2);
    return pager_read16(offset);
}

void sr_platform_rom_copy(uint32_t offset, void *dest, size_t size) {
    if (tick > after && tick <= through) ++copies;
    pager_touch(offset, size);
    pager_copy(offset, dest, size);
}

bool sr_platform_rom_peek(uint32_t offset, void *dest, size_t size) {
    /* A loop can stop before consuming the whole candidate span. A
     * peek may inspect only resident bytes, without a load or LRU touch. */
    unsigned k = 0;
    while (k < kSizes && (kSmallPage << k) != SNESDS_ROM_PAGE_BYTES) ++k;
    if (k == kSizes || offset > sizeof rom || size > sizeof rom - offset) abort();
    const unsigned capacity = g_snesds_rom_shadow_stats.capacity_bytes / SNESDS_ROM_PAGE_BYTES;
    bool resident = true;
    const struct Lru *s = &lru[k];
    for (size_t pos = offset; pos < offset + size; ) {
        const unsigned p = pos / SNESDS_ROM_PAGE_BYTES;
        unsigned rank = 0;
        while (rank < s->count && s->order[rank] != p) ++rank;
        if (rank == s->count || rank >= capacity) resident = false;
        pos = (p + 1u) * SNESDS_ROM_PAGE_BYTES;
    }
    const SnesDsRomShadowStats before = g_snesds_rom_shadow_stats;
    bool ok = pager_peek(offset, dest, size);
    if (ok != resident || before.loads != g_snesds_rom_shadow_stats.loads ||
        before.evictions != g_snesds_rom_shadow_stats.evictions ||
        (ok && size && (before.patch_bytes || memcmp(dest, rom + offset, size)))) {
        fprintf(stderr, "Peek mismatch at tick %d offset %u size %zu, expected %u got %u\n",
                tick, offset, size, (unsigned)resident, (unsigned)ok);
        abort();
    }
    ++peeks;
    hits += ok;
    if (tick > after && tick <= through) {
        ++scored_peeks;
        scored_hits += ok;
    }
    return ok;
}

static Snes *pager_init(const char *path) {
    after = option("SF_AFTER", 0);
    through = option("SF_THROUGH", 0);
    SrRomInfo info;
    if (after < 1 || through <= after || !SnesDs_RomPagedInit(fopen(path, "rb"), &info) ||
        info.payload_size != sizeof rom || !info.superfx) return NULL;
    Snes *snes = SnesInitPaged(info.mapping, (int)info.payload_size, (int)info.ram_size);
    if (snes) cart_set_chip(snes->cart, SR_CART_CHIP_SUPERFX);
    return snes;
}

static void pager_boundary(void) {
    if (tick == after) begin_loads = g_snesds_rom_shadow_stats.loads;
    if (tick == through) end_loads = g_snesds_rom_shadow_stats.loads;
}

static unsigned pager_misses(unsigned k, unsigned slots) {
    unsigned n = 0;
    for (unsigned r = slots; r <= kMaxPages; ++r) n += lru[k].ranks[r];
    return n;
}

static bool pager_report(void) {
    unsigned k = 0;
    while (k < kSizes && (kSmallPage << k) != SNESDS_ROM_PAGE_BYTES) ++k;
    const unsigned actual = end_loads - begin_loads;
    const unsigned slots = g_snesds_rom_shadow_stats.capacity_bytes / SNESDS_ROM_PAGE_BYTES;
    if (k == kSizes || !slots || tick <= through || pager_misses(k, slots) != actual) {
        fprintf(stderr, "LRU simulation did not reproduce the paged run (%u loads)\n", actual);
        return false;
    }
    const bool measured_only = option("SF_PAGER_ACTUAL", 0) != 0;
    if (peeks && !measured_only) {
        fprintf(stderr, "%u speculative peeks could change the access sequence across layouts\n", peeks);
        return false;
    }
    const char *path = getenv("SF_PAGER_RESULTS");
    FILE *out = path ? fopen(path, "wx") : NULL;
    if (!out) return false;
    fprintf(out, "Ticks (%d,%d] actual pager %u x %u KiB, %u loads, %u total since boot\n",
            after, through, slots, SNESDS_ROM_PAGE_BYTES / 1024u, actual, g_snesds_rom_shadow_stats.loads);
    fprintf(out, "Physical requests in window: byte=%u word=%u copy=%u\n",
            single_reads, word_reads, copies);
    if (measured_only) {
        fprintf(out, "Resident peeks in window %u/%u, since boot %u/%u. No cross-layout estimates.\n",
                scored_hits, scored_peeks, hits, peeks);
        return fclose(out) == 0;
    }
    fprintf(out, "budget_KiB,loads_2KiB,loads_4KiB,loads_8KiB,loads_16KiB\n");
    for (unsigned kib = 152; kib <= 256; kib += 8) {
        fprintf(out, "%u", kib);
        for (unsigned i = 0; i < kSizes; ++i)
            fprintf(out, ",%u", pager_misses(i, kib / (2u << i)));
        fputc('\n', out);
    }
    return fclose(out) == 0;
}
