/* Host only, never a speed test or a renderer. Tag every bit of Super FX
 * board RAM with its last writer, then classify each guest read: RPIX,
 * Super FX loads, CPU bus reads and DMA. A read "observes" a writer when
 * any bit it returns was last written by that writer, so a renderer that
 * skipped those writes would have to recover the bit exactly.
 *
 * Writers: the polygon hook's rows, spans of the polygon LOOP/PLOT that
 * the hook did not take (labelled by SF_POLYGON_LOOP, a PC that only
 * classifies this measurement), other spans, scalar PLOT, Super FX stores
 * and CPU writes. "Polygon" means the hook or that loop.
 *
 * tools/gpu/readers.sh renames the runtime definitions; each wrapper here
 * forwards exactly once. Ownership follows the order of the calls, so a
 * queued pixel counts from its PLOT rather than from its later flush. */
#include "readers_ram.h"

extern Snes *g_snes;

uint8_t readers_orig_read(SrGsu *, uint8_t, uint16_t);
void readers_orig_write(SrGsu *, uint8_t, uint16_t, uint8_t);
const uint8_t *readers_orig_span(SrGsu *, uint8_t, uint16_t, uint32_t);
void readers_orig_plot(SrGsu *);
void readers_orig_plot_span(SrGsu *, unsigned);
void readers_orig_plot_rows(SrGsu *, unsigned, const uint8_t *, const uint8_t *, unsigned);
uint8_t readers_orig_rpix(SrGsu *);
uint8_t readers_orig_ppu_read(Ppu *, uint8_t);

enum { W_START, W_HOOK, W_LOOP, W_PLOT, W_SPAN, W_GSU, W_CPU };
#define READERS_COUNTS(X) \
    X(hook_pixels) X(loop_pixels) X(span_pixels) X(plot_pixels) \
    X(other_over_hook) X(hook_over_other) X(other_over_polygon) X(polygon_over_other) \
    X(gsu_store_bytes) X(gsu_store_over_polygon) X(cpu_write_bytes) X(cpu_write_over_polygon) \
    X(rpix) X(rpix_hook) X(rpix_polygon) \
    X(gsu_load_bytes) X(gsu_load_hook) X(gsu_load_polygon) \
    X(cpu_read_bytes) X(cpu_read_hook) X(cpu_read_polygon) \
    X(dma_bytes) X(dma_hook) X(dma_polygon) X(dma_to_vram) X(vram_reads)
#define READERS_ENUM(name) RC_##name,
#define READERS_NAME(name) #name,
enum { READERS_COUNTS(READERS_ENUM) RC_COUNT };
static const char *const readers_names[RC_COUNT] = { READERS_COUNTS(READERS_NAME) };

static uint8_t readers_owner[65536u * 2u * 8u];
static uint64_t readers_tick[RC_COUNT], readers_window[RC_COUNT], readers_all[RC_COUNT];
static unsigned readers_after, readers_through, readers_examples, readers_polygon_loop;
static int readers_first[RC_COUNT];
static FILE *readers_csv;
#if SF_READBACK
#include "readback.h"
#define READBACK(statement) statement
#else
#define READBACK(statement) ((void)0)
#endif

static bool readers_polygon(int who) {
    return who == W_HOOK || who == W_LOOP;
}

/* Only the picture area counts for loads, stores and DMA. Bits outside it
 * still carry owners so a misplaced pixel would still be found. */
static bool readers_picture(unsigned offset) {
    return gsu && offset >= ((unsigned)gsu->scbr * 1024u & (gsu->ram_size - 1u)) &&
           offset < gsu->ram_size;
}

static bool readers_visible(const SrGsu *g) {
    const bool wide = (g->scmr & 3u) == 3u;
    const unsigned mask = wide && !(g->por & 8u) ? 255u : 15u;
    return (g->por & 1u) || (g->colr & mask);
}

static bool readers_clipped(const SrGsu *g, unsigned y) {
#if SF_READERS_CLIP
    const unsigned mode = ((g->scmr & 0x20u) >> 4) | ((g->scmr & 4u) >> 2);
    return !(g->por & 16u) && mode != 3u && y >= 128u + 32u * mode;
#else
    (void)g; (void)y;
    return false;
#endif
}

static unsigned readers_depth(const SrGsu *g) {
    return 2u << (((g->scmr & 3u) + 1u) >> 1);
}

/* The same character layout as gsu_pixel_row and gsu_pixel_start. */
static unsigned readers_start(const SrGsu *g, unsigned x, unsigned y, unsigned depth) {
    const unsigned column = x / 8u, row = y / 8u;
    const unsigned height = ((g->scmr & 0x20u) >> 4) | ((g->scmr & 4u) >> 2);
    unsigned tile;
    if ((g->por & 16u) || height == 3u) {
        const unsigned page = (row / 16u) * 2u + column / 16u;
        tile = page * 256u + (row % 16u) * 16u + column % 16u;
    } else {
        tile = column * (16u + 4u * height) + row;
    }
    return g->scbr * 1024u + tile * (8u * depth) + (y % 8u) * 2u;
}

static void readers_count(int counter, uint64_t n) {
    readers_tick[counter] += n;
    if (n && !readers_first[counter]) readers_first[counter] = (int)tick;
}

static void readers_pixels(const SrGsu *g, unsigned x, unsigned y, unsigned count, int who) {
    if (!count || !readers_visible(g) || readers_clipped(g, y)) return;
    static const int written[] = {0, RC_hook_pixels, RC_loop_pixels, RC_plot_pixels, RC_span_pixels};
    const unsigned depth = readers_depth(g), mask = g->ram_size - 1u;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned px = (x + i) & 255u, bit = px & 7u;
        const unsigned start = readers_start(g, px, y, depth);
        bool over_hook = false, over_polygon = false, over_other = false;
        for (unsigned p = 0; p < depth; ++p) {
            const unsigned offset = (start + (p / 2u) * 16u + (p & 1u)) & mask;
            uint8_t *slot = &readers_owner[offset * 8u + bit];
            over_hook |= *slot == W_HOOK;
            over_polygon |= readers_polygon(*slot);
            over_other |= *slot == W_PLOT || *slot == W_SPAN;
            *slot = (uint8_t)who;
            READBACK(rb_pixel(offset, bit));
        }
        readers_count(written[who], 1);
        if (who == W_HOOK) {
            if (over_other) readers_count(RC_hook_over_other, 1);
        } else if (over_hook) {
            readers_count(RC_other_over_hook, 1);
        }
        if (readers_polygon(who)) {
            if (over_other) readers_count(RC_polygon_over_other, 1);
        } else if (over_polygon) {
            readers_count(RC_other_over_polygon, 1);
        }
    }
}

static void readers_byte_owners(unsigned offset, bool *hook, bool *polygon) {
    const uint8_t *slot = &readers_owner[offset * 8u];
    for (unsigned b = 0; b < 8; ++b) {
        *hook |= slot[b] == W_HOOK;
        *polygon |= readers_polygon(slot[b]);
    }
}

/* all, all + 1 and all + 2 count bytes, hook bytes and polygon bytes. */
static void readers_bytes(unsigned offset, unsigned bytes, int all) {
    if (!gsu) return;
    for (unsigned i = 0; i < bytes; ++i) {
        const unsigned o = (offset + i) & (gsu->ram_size - 1u);
        if (!readers_picture(o)) continue;
        bool hook = false, polygon = false;
        readers_byte_owners(o, &hook, &polygon);
        readers_count(all, 1);
        if (hook) readers_count(all + 1, 1);
        if (polygon) readers_count(all + 2, 1);
    }
}

static void readers_store(unsigned offset, unsigned bytes, int who) {
    if (!gsu) return;
    for (unsigned i = 0; i < bytes; ++i) {
        const unsigned o = (offset + i) & (gsu->ram_size - 1u);
        if (readers_picture(o)) {
            bool hook = false, polygon = false;
            readers_byte_owners(o, &hook, &polygon);
            readers_count(who == W_GSU ? RC_gsu_store_bytes : RC_cpu_write_bytes, 1);
            if (polygon)
                readers_count(who == W_GSU ? RC_gsu_store_over_polygon : RC_cpu_write_over_polygon, 1);
        }
        memset(&readers_owner[o * 8u], who, 8);
    }
}

/* Super FX loads and stores from the census program and ops copy. */
void readers_ram(const uint8_t *p, unsigned bytes, int store) {
    if (!gsu || p < gsu->ram || p >= gsu->ram + gsu->ram_size) {
        fprintf(stderr, "readers: access outside Super FX RAM\n");
        abort();
    }
    const unsigned offset = (unsigned)(p - gsu->ram);
    if (store) readers_store(offset, bytes, W_GSU);
    else readers_bytes(offset, bytes, RC_gsu_load_bytes);
#if SF_READBACK
    for (unsigned i = 0; i < bytes; ++i) rb_gsu_access((offset + i) & (gsu->ram_size - 1u), store != 0);
#endif
}

void readers_word(const struct SrGsu *g, uint16_t addr, bool byte, int store) {
    const unsigned i = (addr + g->rambr * 65536u) & (g->ram_size - 1u);
    readers_ram(g->ram + i, 1, store);
    if (!byte) readers_ram(g->ram + (i ^ 1u), 1, store);
}

void readers_pair(const uint8_t *bank, unsigned src, unsigned mask, unsigned dst, int copy) {
    const unsigned a = src & mask, b = (src + 2u) & mask;
    const unsigned c = dst & mask, d = (dst + 2u) & mask;
    readers_ram(bank + a, 1, 0);
    readers_ram(bank + (a ^ 1u), 1, 0);
    if (copy) {
        readers_ram(bank + c, 1, 1);
        readers_ram(bank + (c ^ 1u), 1, 1);
    }
    readers_ram(bank + b, 1, 0);
    readers_ram(bank + (b ^ 1u), 1, 0);
    if (copy) {
        readers_ram(bank + d, 1, 1);
        readers_ram(bank + (d ^ 1u), 1, 1);
    }
}

void readers_fill(const uint8_t *bank, uint16_t x, unsigned stores, uint32_t mask) {
    for (unsigned n = 0; n < stores; ++n) {
        const unsigned i = ((uint16_t)(x + 2u * n) & ~1u) & mask;
        readers_ram(bank + i, 1, 1);
        readers_ram(bank + (i ^ 1u), 1, 1);
    }
}

/* The CPU bus, DMA and HDMA. The host has no fast DMA path: its general
 * DMA reads one byte at a time through the bus while the controller is
 * busy, so those reads are attributed to DMA. */
static const uint8_t *readers_cpu_byte(SrGsu *g, uint8_t bank, uint16_t a) {
    if (!sr_gsu_maps(bank, a) || ((bank & 127u) < 0x70u && a < 0x6000u)) return NULL;
    return readers_orig_span(g, bank, a, 1);
}

static const DmaChannel *readers_dma_channel(void) {
    const Dma *dma = g_snes ? g_snes->dma : NULL;
    if (!dma || !dma->dmaBusy) return NULL;
    for (unsigned i = 0; i < kDmaChannelCount; ++i)
        if (dma->channel[i].dmaActive) return &dma->channel[i];
    return NULL;
}

static bool readers_register(uint8_t bank, uint16_t a) {
    return (bank & 127u) < 0x40u && a >= 0x3000u && a < 0x3300u;
}

uint8_t sr_gsu_read(SrGsu *g, uint8_t bank, uint16_t a) {
    const uint8_t *p = readers_cpu_byte(g, bank, a);
    const DmaChannel *channel = readers_dma_channel();
    if (p && channel) {
        const unsigned o = (unsigned)(p - g->ram);
        readers_bytes(o, 1, RC_dma_bytes);
        if (channel->bAdr == 0x18u && readers_picture(o)) readers_count(RC_dma_to_vram, 1);
        READBACK(rb_read(o, &(RbReader){ RB_R_DMA, RB_W_DMA, RB_NO_PC, 0x2100u | channel->bAdr }));
    } else if (p) {
        readers_bytes((unsigned)(p - g->ram), 1, RC_cpu_read_bytes);
#if SF_READBACK
        const RbReader cpu = rb_cpu_reader();
        rb_read((unsigned)(p - g->ram), &cpu);
#endif
    } else if (readers_register(bank, a)) {
        READBACK(rb_reg_read(g, a));
    }
    return readers_orig_read(g, bank, a);
}

void sr_gsu_write(SrGsu *g, uint8_t bank, uint16_t a, uint8_t data) {
    const uint8_t *p = readers_cpu_byte(g, bank, a);
    if (p) readers_store((unsigned)(p - g->ram), 1, W_CPU);
#if SF_READBACK
    if (p) rb_write((unsigned)(p - g->ram), readers_dma_channel() ? RB_W_DMA : RB_W_CPU);
    const bool running = (g->sfr & SR_GSU_GO) != 0;
    readers_orig_write(g, bank, a, data);
    if (!readers_register(bank, a)) return;
    rb_reg_write(a);
    /* $301F always launches. Setting GO in $3030 resumes at PBR:R15. */
    if (g->starting && (g->sfr & SR_GSU_GO) && (a == 0x301f || (a == 0x3030 && !running)))
        rb_launch_begin(g);
    else if (running && !(g->sfr & SR_GSU_GO) && rb_running)
        rb_launch_end(g, RB_END_CPU);
#else
    readers_orig_write(g, bank, a, data);
#endif
}

const uint8_t *sr_gsu_ram_span(SrGsu *g, uint8_t bank, uint16_t addr, uint32_t bytes) {
    const uint8_t *p = readers_orig_span(g, bank, addr, bytes);
    if (p) readers_bytes((unsigned)(p - g->ram), bytes, RC_dma_bytes);
#if SF_READBACK
    /* HDMA scanout or a fast DMA. Name a busy DMA channel if any. */
    const DmaChannel *channel = readers_dma_channel();
    const RbReader r = { channel ? RB_R_DMA : RB_R_SPAN, RB_W_DMA, RB_NO_PC,
                         channel ? 0x2100u | channel->bAdr : 0 };
    for (uint32_t i = 0; p && i < bytes; ++i) rb_read((unsigned)(p - g->ram) + i, &r);
#endif
    return p;
}

/* Pixel writers and RPIX. */
void sr_gsu_plot(SrGsu *g) {
    readers_pixels(g, (uint8_t)g->r[1], (uint8_t)g->r[2], 1, W_PLOT);
    readers_orig_plot(g);
}

void sr_gsu_plot_span(SrGsu *g, unsigned count) {
    const int who = readers_polygon_loop && g->pc == readers_polygon_loop ? W_LOOP : W_SPAN;
    readers_pixels(g, (uint8_t)g->r[1], (uint8_t)g->r[2], count, who);
    readers_orig_plot_span(g, count);
}

void sr_gsu_plot_rows(SrGsu *g, unsigned first_y, const uint8_t *x,
                      const uint8_t *length, unsigned rows) {
    for (unsigned i = 0; i < rows; ++i)
        readers_pixels(g, x[i], first_y + i, length[i], W_HOOK);
    readers_orig_plot_rows(g, first_y, x, length, rows);
}

uint8_t sr_gsu_rpix(SrGsu *g) {
    const unsigned x = (uint8_t)g->r[1], y = (uint8_t)g->r[2];
    const unsigned depth = readers_depth(g), start = readers_start(g, x, y, depth);
    bool hook = false, polygon = false;
    for (unsigned p = 0; p < depth; ++p) {
        const unsigned offset = (start + (p / 2u) * 16u + (p & 1u)) & (g->ram_size - 1u);
        const uint8_t who = readers_owner[offset * 8u + (x & 7u)];
        hook |= who == W_HOOK;
        polygon |= readers_polygon(who);
        READBACK(rb_gsu_read_bit(offset, x & 7u));
    }
    const uint8_t value = readers_orig_rpix(g);
    readers_count(RC_rpix, 1);
    if (hook) readers_count(RC_rpix_hook, 1);
    if (polygon) readers_count(RC_rpix_polygon, 1);
    if (hook && readers_examples++ < 3)
        printf("readers example tick %d RPIX (%u,%u) = %02x observes a hook pixel\n",
               (int)tick, x, y, value);
    return value;
}

/* Every guest read of VRAM, by the CPU or by DMA from $2139/$213A. */
uint8_t ppu_read(Ppu *ppu, uint8_t address) {
    if (address == 0x39 || address == 0x3a) readers_count(RC_vram_reads, 1);
    return readers_orig_ppu_read(ppu, address);
}

#if SF_READBACK
/* readback.sh renames these runtime definitions as well. A STOP returns
 * from the step that ran it, before the CPU can observe the device. */
unsigned readers_orig_step(SrGsu *, unsigned);
uint8_t readers_orig_linear_rom(const SrGsu *);
void readers_orig_latch_rom(SrGsu *);
uint16_t readers_orig_rom_pair(SrGsu *, unsigned, unsigned);
bool readers_orig_rom_stream(const SrGsu *, uint8_t *, unsigned);
bool readers_orig_peek_stream(const SrGsu *, uint8_t *, unsigned);
uint16 readers_orig_bus0_read16_dp(CpuState *, uint16);

unsigned sr_gsu_step(SrGsu *g, unsigned budget) {
    const unsigned n = readers_orig_step(g, budget);
    if (!rb_running) {
        if (n) rb_note_anomaly(RB_A_steps_idle);
        return n;
    }
    RbPc *p = &rb_pc[rb_launch[rb_cur - RB_W_LAUNCH].index];
    p->ins[0] += n;
    if (rb_window(tick)) p->ins[1] += n;
    if (!(g->sfr & SR_GSU_GO)) rb_launch_end(g, RB_END_STOP);
    return n;
}

uint8_t sr_gsu_linear_rom(const SrGsu *g) {
    rb_rom(rb_rom_offset(g, g->r[14]));
    return readers_orig_linear_rom(g);
}

void sr_gsu_latch_rom(SrGsu *g) {
    if (g->rombr < 0x60) rb_rom(rb_rom_offset(g, g->r[14]));
    readers_orig_latch_rom(g);
}

uint16_t sr_gsu_linear_rom_pair(SrGsu *g, unsigned dst, unsigned updates) {
    rb_rom(rb_rom_offset(g, g->r[14]));
    rb_rom(rb_rom_offset(g, (uint16_t)(g->r[14] + 1u)));
    return readers_orig_rom_pair(g, dst, updates);
}

bool sr_gsu_linear_rom_stream(const SrGsu *g, uint8_t *dest, unsigned count) {
    const bool ok = readers_orig_rom_stream(g, dest, count);
    for (unsigned i = 1; ok && i <= count; ++i) rb_rom(rb_rom_offset(g, (uint16_t)(g->r[14] + i)));
    return ok;
}

/* A peek may run ahead of a side exit, so it can overstate the latches. */
bool sr_gsu_peek_rom_stream(const SrGsu *g, uint8_t *dest, unsigned count) {
    const bool ok = readers_orig_peek_stream(g, dest, count);
    for (unsigned i = 1; ok && i <= count; ++i) rb_rom(rb_rom_offset(g, (uint16_t)(g->r[14] + i)));
    return ok;
}

/* The polygon hook reads its slope table by physical offset. */
uint8_t readers_rom_read(struct SrGsu *g, uint32_t offset) {
    rb_rom(offset & (g->program->rom_size - 1u));
    return g->read(g->context, offset);
}

/* 16-bit CPU reads of hardware registers, and of a direct page there. */
uint16 readers_read_reg_word(uint16 reg) {
    rb_width = 2;
    const uint16 value = ReadRegWord(reg);
    rb_width = 1;
    return value;
}

uint16 sr_bus0_read16_dp(CpuState *cpu, uint16 address) {
    rb_width = 2;
    const uint16 value = readers_orig_bus0_read16_dp(cpu, address);
    rb_width = 1;
    return value;
}
#endif

static void readers_report_begin(void) {
    READBACK(rb_report_begin());
}

static void readers_report_end(void) {
    READBACK(rb_report_end());
}

static bool readers_init(void) {
    readers_after = (unsigned)option("SF_AFTER", 0);
    readers_through = (unsigned)option("SF_THROUGH", 0);
    readers_polygon_loop = (unsigned)option("SF_POLYGON_LOOP", 0);
    const char *path = getenv("SF_READERS_CSV");
    if (!readers_after || readers_after >= readers_through || !path ||
        !(readers_csv = fopen(path, "w"))) return false;
#if SF_READBACK
    if (!rb_init()) return false;
#endif
    fputs("tick", readers_csv);
    for (int i = 0; i < RC_COUNT; ++i) fprintf(readers_csv, ",%s", readers_names[i]);
    fputc('\n', readers_csv);
    return true;
}

static void readers_boundary(void) {
    const bool inside = (unsigned)tick > readers_after && (unsigned)tick <= readers_through;
    fprintf(readers_csv, "%d", (int)tick);
    for (int i = 0; i < RC_COUNT; ++i) {
        fprintf(readers_csv, ",%" PRIu64, readers_tick[i]);
        readers_all[i] += readers_tick[i];
        if (inside) readers_window[i] += readers_tick[i];
        readers_tick[i] = 0;
    }
    fputc('\n', readers_csv);
}

static bool readers_finish(void) {
    for (int i = 0; i < RC_COUNT; ++i) {
        printf("readers %-24s window %10" PRIu64 " all %10" PRIu64, readers_names[i],
               readers_window[i], readers_all[i]);
        if (readers_first[i]) printf(" first tick %d", readers_first[i]);
        putchar('\n');
    }
#if SF_READBACK
    if (!rb_finish()) return false;
#endif
    return !ferror(readers_csv) && !fclose(readers_csv);
}
