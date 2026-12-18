/* Compare each accepted flat polygon with the generated GSU at precisely
 * the same instruction boundary. The host ROM reader is pure. Neither the
 * oracle nor the synthetic cases can modify live cartridge RAM. */
#pragma once

#include "polygon.h"

typedef struct { unsigned accepted, partial, declined, retired; } Counts;
static Counts real, synthetic;

static unsigned compare_polygon(SrGsu *g, unsigned budget, Counts *stats)
{
    static uint8_t ram[32768];
    SrGsu ref;
    if (g->pc != 0x01a681 || g->ram_size != sizeof ram) abort();
    memcpy(&ref, g, sizeof ref);
    memcpy(ram, g->ram, sizeof ram);
    unsigned used = sf_polygon(NULL, g, budget);
    if (!used) {
        if (memcmp(g->ram, ram, sizeof ram)) {
            fprintf(stderr, "A declined polygon wrote to RAM at tick %d\n", (int)tick);
            exit(1);
        }
        ++stats->declined;
        return 0;
    }

    ref.ram = ram;
    ref.region_hook = NULL;
    unsigned actual = ref.program->run(&ref, used);
    ref.ram = g->ram;
    ref.region_hook = g->region_hook;
    /* Compare the whole device, including the speculative register file,
     * ROM latch, delayed fetch, dirty slots and pending status flags. */
    if (used > budget || actual != used || memcmp(&ref, g, sizeof ref) ||
        memcmp(ram, g->ram, sizeof ram)) {
        fprintf(stderr, "%s mismatch at tick %d, budget %u, retired %u/%u, PC %06x/%06x\n",
                stats == &real ? "Guest" : "Synthetic", (int)tick, budget,
                used, actual, (unsigned)g->pc, (unsigned)ref.pc);
        exit(1);
    }
    ++stats->accepted;
    stats->partial += g->pc == 0x01a75e;
    stats->retired += used;
    return used;
}

static uint32_t random_word(void)
{
    static uint32_t seed = 0x482513;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

/* Horizontal and coincident edges, reversed spans, extreme slopes, and
 * a budget boundary just after the first row exercise different exits. */
static void vary_vertices(const SrGsu *source)
{
    static uint8_t ram[32768];
    for (unsigned i = 0; i < 200; ++i) {
        SrGsu sample = *source;
        sample.ram = ram;
        memcpy(ram, source->ram, sizeof ram);
        unsigned n = 3 + random_word() % 6, kind = i % 10;
        if (kind < 4) n = 4;
        for (unsigned k = 0; k < n; ++k) {
            unsigned x = random_word() % 224, y = random_word() % 192;
            if (kind < 4) {
                const unsigned far[] = {111, 64, 112, 170};
                x = k < 2 ? 112 : far[kind];
                y = (k == 1 || k == 2) ? 117 : 111;
            }
            if (kind == 4) y = random_word() % 3 + 100;
            if (kind == 5) y = 100;
            if (kind == 6) y = (k % 2) * 191;
            if (kind == 7) x = random_word() % 2 ? 223 : 0;
            uint8_t *v = ram + 0x982 + 4*k;
            v[0] = x;
            v[1] = random_word();
            v[2] = y;
            v[3] = random_word();
        }
        for (int k = 0; k < 15; ++k) sample.r[k] = random_word();
        sample.r[0] = n - 2;
        sample.sfr |= random_word() & 0x1e;
        sample.colr = random_word();
        for (int k = 0; k < 2; ++k) {
            SrGsuPixel *p = &sample.pixels[k];
            unsigned column = random_word() % 28;
            p->block = column + 32 * (random_word() % 192);
            p->pending = random_word();
            for (int j = 0; j < 8; ++j) p->colors[j] = random_word() & 15;
        }
        unsigned budget = 1 + random_word() % (i % 3 == 1 ? 5000 : 16500);
        if (kind < 4 && random_word() % 2) budget = 850;
        compare_polygon(&sample, budget, &synthetic);
    }
}

static unsigned check_polygon(void *context, SrGsu *g, unsigned budget)
{
    (void)context;
    if (real.accepted + real.declined < 100) vary_vertices(g);
    return compare_polygon(g, budget, &real);
}

static void polygon_report(void)
{
    fprintf(stderr, "Guest polygons %u accepted, %u partial, %u declined, %u instructions\n",
            real.accepted, real.partial, real.declined, real.retired);
    fprintf(stderr, "Synthetic polygons %u accepted, %u partial, %u declined\n",
            synthetic.accepted, synthetic.partial, synthetic.declined);
    if (!real.accepted || !real.partial || !real.declined ||
        !synthetic.partial || !synthetic.declined ||
        synthetic.accepted + synthetic.declined != 20000) exit(1);
}
