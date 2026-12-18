/* Host only, never a speed test or a renderer. Launch-level layer of the
 * reader census in readers.h, built by tools/gpu/readback.sh.
 *
 * A launch runs from the CPU write that sets GO until STOP or a CPU write
 * that clears GO. Its PC is PBR:R15 at that write. Every byte of board RAM
 * carries the id of its last writer (a launch, the CPU, DMA or power-on).
 * Inside the picture area every bit does, since PLOT writes single bits.
 * Each read is classified by writer and reader. Outside the picture area
 * each written value is also followed until it is overwritten (a "life"),
 * so the report can say who read it before then.
 *
 * Also recorded: CPU reads of $3000-$303F and which launch left each byte
 * changed, CPU register writes before each launch, ROM offsets latched by
 * each launch, and optional scrambles of Super FX state after each STOP
 * of one launch PC (SF_SCRAMBLE, SF_SCRAMBLE_PC). A scrambled register
 * that still holds its scrambled value at a report is shown unscrambled,
 * so only its effects on the guest can change the host log. Flags are not
 * restored, so readback.py ignores the Z, C, S and V bits of sfr=.
 *
 * Addresses and PCs only label this measurement. They never feed
 * generated code or placement. */
#ifndef SF_READBACK_H
#define SF_READBACK_H

/* Star Fox keeps one 224x192 4bpp picture at SCBR=11: offsets $2C00 to
 * the end of the 32 KiB RAM. Pixel writes elsewhere are counted. */
enum {
    RB_PICTURE_FIRST = 0x2c00, RB_PICTURE_END = 0x8000, RB_RAM = 0x20000,
    RB_MAX_PCS = 48, RB_ROM = 0x200000,
    /* Writer ids. Launch i (from 0) has id RB_W_LAUNCH + i. */
    RB_W_INITIAL = 0, RB_W_CPU = 1, RB_W_DMA = 2, RB_W_LAUNCH = 3,
    /* Writer classes use the same first three values, then
     * RB_W_LAUNCH + launch PC index. Reader classes: */
    RB_R_SAME = 0, RB_R_CPU = 1, RB_R_DMA = 2, RB_R_SPAN = 3, RB_R_LAUNCH = 4,
    /* Readers of one life. Bits RB_L_PCS + index name reading launch PCs. */
    RB_L_SAME = 0, RB_L_SAME_PC, RB_L_OTHER_PC, RB_L_CPU, RB_L_DMA, RB_L_SPAN, RB_L_COUNT,
    RB_L_PCS = 8,
    RB_END_NONE = 0, RB_END_STOP, RB_END_CPU, RB_END_RELAUNCH, RB_END_REPLAY, RB_ENDS,
    RB_NO_PC = 127
};

typedef struct { uint32_t pc; uint8_t index, end; int32_t first, last; } RbLaunch;
typedef struct {
    uint32_t pc;
    uint64_t launches[2], ends[RB_ENDS][2], ins[2], pixels[2], latches[2];
    uint64_t changed[0x40];   /* STOPs that left a register byte changed */
    uint64_t inputs[0x40];    /* launches after a CPU write of that byte */
    uint64_t sfr_changed[16], pending;
    uint8_t *rom[2];          /* latched ROM offsets: whole replay, window */
} RbPc;

/* Event counts by a 64-bit key: whole replay and flight window. */
typedef struct { uint64_t key, n[2], bits; int32_t first, last; uint8_t used; } RbCount;
typedef struct { RbCount *e; size_t cap, used; } RbCounts;
/* Writes and lives per (offset, writer class). */
typedef struct {
    uint64_t key, writes[2], lives[2], unread[2], cat[RB_L_COUNT][2], pcs;
    int32_t first, last;
    uint8_t used;
} RbLife;
typedef struct { RbLife *e; size_t cap, used; } RbLives;
typedef struct { unsigned kind; uint32_t id; unsigned pc; uint32_t detail; } RbReader;

static RbLaunch *rb_launch;
static size_t rb_nlaunch, rb_launch_cap;
static RbPc rb_pc[RB_MAX_PCS];
static unsigned rb_npc;
static bool rb_running;
static uint32_t rb_cur;
static uint32_t rb_writer[RB_RAM], rb_bits[RB_RAM * 8];
static uint64_t rb_mask[RB_RAM];
static int32_t rb_written[RB_RAM];
static uint8_t rb_reg_start[0x40], rb_reg_cpu[0x40];
static uint16_t rb_sfr_start;
static uint32_t rb_reg_tag[0x40], rb_sfr_tag[16];
static unsigned rb_width = 1;
static RbCounts rb_reads, rb_regs;
static RbLives rb_lives;
static const char *rb_dir;
#define RB_ANOMALIES(X) \
    X(gsu_access_idle) X(steps_idle) X(rom_idle) X(pixels_idle) X(pixels_outside) \
    X(cpu_cache_reads) X(scrambles) X(scramble_live_at_report)
#define RB_ENUM(name) RB_A_##name,
#define RB_NAME(name) #name,
enum { RB_ANOMALIES(RB_ENUM) RB_A_COUNT };
static const char *const rb_anomaly_names[RB_A_COUNT] = { RB_ANOMALIES(RB_NAME) };
static uint64_t rb_anomaly[RB_A_COUNT][2];

static bool rb_window(int t) {
    return (unsigned)t > readers_after && (unsigned)t <= readers_through;
}

static void rb_note_anomaly(int which) {
    ++rb_anomaly[which][0];
    if (rb_window(tick)) ++rb_anomaly[which][1];
}

static uint64_t rb_hash(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdull;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ull;
    return k ^ (k >> 33);
}

/* One open-addressing lookup per table type, growing at half load. */
#define RB_FIND(Name, Map, Entry)                                              \
    static Entry *Name(Map *m, uint64_t key) {                                 \
        if (2u * (m->used + 1u) > m->cap) {                                    \
            Map old = *m;                                                      \
            m->cap = old.cap ? old.cap * 2u : 4096u;                           \
            m->used = 0;                                                       \
            if (!(m->e = calloc(m->cap, sizeof *m->e))) abort();               \
            for (size_t i = 0; i < old.cap; ++i) {                             \
                if (!old.e[i].used) continue;                                  \
                size_t j = rb_hash(old.e[i].key) & (m->cap - 1u);              \
                while (m->e[j].used) j = (j + 1u) & (m->cap - 1u);             \
                m->e[j] = old.e[i];                                            \
                ++m->used;                                                     \
            }                                                                  \
            free(old.e);                                                       \
        }                                                                      \
        size_t i = rb_hash(key) & (m->cap - 1u);                               \
        while (m->e[i].used && m->e[i].key != key) i = (i + 1u) & (m->cap - 1u); \
        if (!m->e[i].used) {                                                   \
            m->e[i].used = 1;                                                  \
            m->e[i].key = key;                                                 \
            ++m->used;                                                         \
        }                                                                      \
        return &m->e[i];                                                       \
    }
RB_FIND(rb_count_entry, RbCounts, RbCount)
RB_FIND(rb_life_entry, RbLives, RbLife)

static void rb_count(RbCounts *m, uint64_t key, uint64_t bits) {
    RbCount *e = rb_count_entry(m, key);
    ++e->n[0];
    if (rb_window(tick)) ++e->n[1];
    if (!e->first) e->first = tick;
    e->last = tick;
    e->bits |= bits;
}

static unsigned rb_class(uint32_t id) {
    return id < RB_W_LAUNCH ? id : RB_W_LAUNCH + rb_launch[id - RB_W_LAUNCH].index;
}

static unsigned rb_pc_index(uint32_t pc) {
    for (unsigned i = 0; i < rb_npc; ++i)
        if (rb_pc[i].pc == pc) return i;
    if (rb_npc == RB_MAX_PCS) {
        fprintf(stderr, "readback: more than %d launch PCs\n", RB_MAX_PCS);
        abort();
    }
    rb_pc[rb_npc].pc = pc;
    return rb_npc++;
}

static bool rb_picture(unsigned o) {
    return o >= RB_PICTURE_FIRST && o < RB_PICTURE_END;
}

/* Close the life of the value at a byte outside the picture area. */
static void rb_close(unsigned o) {
    const uint32_t id = rb_writer[o];
    if (id == RB_W_INITIAL) return;
    RbLife *l = rb_life_entry(&rb_lives, o | (uint64_t)rb_class(id) << 17);
    const int s = rb_window(rb_written[o]);
    const uint64_t mask = rb_mask[o];
    ++l->lives[0];
    if (s) ++l->lives[1];
    if (!(mask & ((1u << RB_L_COUNT) - 1u))) {
        ++l->unread[0];
        if (s) ++l->unread[1];
    }
    for (unsigned c = 0; c < RB_L_COUNT; ++c) {
        if (!(mask >> c & 1u)) continue;
        ++l->cat[c][0];
        if (s) ++l->cat[c][1];
    }
    l->pcs |= mask >> RB_L_PCS;
}

static void rb_write(unsigned o, uint32_t id) {
    RbLife *l = rb_life_entry(&rb_lives, o | (uint64_t)rb_class(id) << 17);
    ++l->writes[0];
    if (rb_window(tick)) ++l->writes[1];
    if (!l->first) l->first = tick;
    l->last = tick;
    if (!rb_picture(o)) rb_close(o);
    rb_writer[o] = id;
    rb_mask[o] = 0;
    rb_written[o] = tick;
    for (unsigned b = 0; b < 8; ++b) rb_bits[o * 8u + b] = id;
}

/* Record one read of a value written by id. Return its life bits. */
static uint64_t rb_note(unsigned o, uint32_t id, const RbReader *r) {
    unsigned rc;
    uint64_t bits;
    if (r->kind == RB_R_LAUNCH) {
        if (id == r->id) {
            rc = RB_R_SAME;
            bits = 1u << RB_L_SAME;
        } else {
            const bool same_pc = id >= RB_W_LAUNCH && rb_launch[id - RB_W_LAUNCH].index == r->pc;
            rc = RB_R_LAUNCH + r->pc;
            bits = (1ull << (RB_L_PCS + r->pc)) | (1u << (same_pc ? RB_L_SAME_PC : RB_L_OTHER_PC));
        }
    } else {
        rc = r->kind;
        bits = 1u << (r->kind == RB_R_CPU ? RB_L_CPU : r->kind == RB_R_DMA ? RB_L_DMA : RB_L_SPAN);
    }
    rb_count(&rb_reads, o | (uint64_t)rb_class(id) << 17 | (uint64_t)rc << 24 |
             (uint64_t)(r->detail & 0xffffffu) << 31, 0);
    return bits;
}

/* A picture byte can hold bits of several writers. Count each once. */
static void rb_read(unsigned o, const RbReader *r) {
    if (!rb_picture(o)) {
        rb_mask[o] |= rb_note(o, rb_writer[o], r);
        return;
    }
    uint32_t seen[8];
    unsigned n = 0;
    for (unsigned b = 0; b < 8; ++b) {
        const uint32_t id = rb_bits[o * 8u + b];
        unsigned k = 0;
        while (k < n && seen[k] != id) ++k;
        if (k < n) continue;
        seen[n++] = id;
        (void)rb_note(o, id, r);
    }
}

static void rb_read_bit(unsigned o, unsigned bit, const RbReader *r) {
    if (rb_picture(o)) (void)rb_note(o, rb_bits[o * 8u + bit], r);
    else rb_mask[o] |= rb_note(o, rb_writer[o], r);
}

/* Super FX accesses belong to the running launch. Callers check that
 * some launch exists; an access while none runs is also counted. */
static RbReader rb_gsu_reader(void) {
    if (!rb_running) rb_note_anomaly(RB_A_gsu_access_idle);
    return (RbReader){ RB_R_LAUNCH, rb_cur, rb_launch[rb_cur - RB_W_LAUNCH].index, 0 };
}

static void rb_gsu_access(unsigned o, bool store) {
    if (!rb_nlaunch) {
        rb_note_anomaly(RB_A_gsu_access_idle);
        return;
    }
    if (store) {
        if (!rb_running) rb_note_anomaly(RB_A_gsu_access_idle);
        rb_write(o, rb_cur);
    } else {
        const RbReader r = rb_gsu_reader();
        rb_read(o, &r);
    }
}

static void rb_gsu_read_bit(unsigned o, unsigned bit) {
    if (!rb_nlaunch) {
        rb_note_anomaly(RB_A_gsu_access_idle);
        return;
    }
    const RbReader r = rb_gsu_reader();
    rb_read_bit(o, bit, &r);
}

static void rb_pixel(unsigned o, unsigned bit) {
    if (!rb_nlaunch) {
        rb_note_anomaly(RB_A_pixels_idle);
        return;
    }
    if (!rb_running) rb_note_anomaly(RB_A_pixels_idle);
    RbPc *p = &rb_pc[rb_launch[rb_cur - RB_W_LAUNCH].index];
    ++p->pixels[0];
    if (rb_window(tick)) ++p->pixels[1];
    if (!rb_picture(o)) {
        rb_note_anomaly(RB_A_pixels_outside);
        rb_write(o, rb_cur);
        return;
    }
    rb_bits[o * 8u + bit] = rb_cur;
}

static RbReader rb_cpu_reader(void) {
    uint32_t pc = 0;
    sr_block_history(&pc, 1);
    return (RbReader){ RB_R_CPU, RB_W_CPU, RB_NO_PC, pc };
}

/* ROM offsets latched by the running launch, never their contents. */
static void rb_rom(uint32_t offset) {
    if (!rb_running) {
        rb_note_anomaly(RB_A_rom_idle);
        return;
    }
    RbPc *p = &rb_pc[rb_launch[rb_cur - RB_W_LAUNCH].index];
    const bool inside = rb_window(tick);
    for (unsigned s = 0; s < 2; ++s) {
        if (s && !inside) break;
        if (!p->rom[s] && !(p->rom[s] = calloc(RB_ROM / 8, 1))) abort();
        p->rom[s][(offset % RB_ROM) / 8] |= (uint8_t)(1u << (offset & 7u));
        ++p->latches[s];
    }
}

static uint32_t rb_rom_offset(const SrGsu *g, uint16_t addr) {
    const uint32_t bank = g->rombr;
    const uint32_t physical = bank < 0x40 ? bank * 32768u + (addr & 32767u) : bank * 65536u + addr;
    return physical & (g->program->rom_size - 1u);
}

/* Register bytes as the CPU reads them, without side effects. */
static uint8_t rb_reg_value(const SrGsu *g, unsigned a) {
    if (a < 0x3020) return (uint8_t)(g->r[(a - 0x3000) / 2] >> (8 * (a & 1)));
    switch (a) {
    case 0x3030: return (uint8_t)g->sfr;
    case 0x3031: return (uint8_t)(g->sfr >> 8);
    case 0x3034: return g->pbr;
    case 0x3036: return g->rombr;
    case 0x303b: return 4;
    case 0x303c: return g->rambr;
    case 0x303e: return (uint8_t)g->cbr;
    case 0x303f: return (uint8_t)(g->cbr >> 8);
    default: return 0;
    }
}

static void rb_launch_end(SrGsu *g, unsigned end);
static void rb_scramble_entry(SrGsu *g);

static void rb_launch_begin(SrGsu *g) {
    if (rb_running) rb_launch_end(g, RB_END_RELAUNCH);
    if (rb_nlaunch == rb_launch_cap) {
        rb_launch_cap = rb_launch_cap ? rb_launch_cap * 2 : 4096;
        if (!(rb_launch = realloc(rb_launch, rb_launch_cap * sizeof *rb_launch))) abort();
    }
    const unsigned index = rb_pc_index(g->pc);
    rb_launch[rb_nlaunch] = (RbLaunch){ g->pc, (uint8_t)index, RB_END_NONE, tick, 0 };
    rb_cur = RB_W_LAUNCH + (uint32_t)rb_nlaunch++;
    rb_running = true;
    RbPc *p = &rb_pc[index];
    ++p->launches[0];
    if (rb_window(tick)) ++p->launches[1];
    for (unsigned i = 0; i < 0x40; ++i) {
        p->inputs[i] += rb_reg_cpu[i];
        rb_reg_cpu[i] = 0;
        rb_reg_start[i] = rb_reg_value(g, 0x3000 + i);
    }
    rb_sfr_start = g->sfr;
    rb_scramble_entry(g);
}

/* Scrambled items: R0-R15, Z, C, S, V, PBR, ROMBR, RAMBR, CBR, COLR, POR,
 * ROMDR and the RAM address latch used by SBK. */
enum {
    RB_S_Z = 16, RB_S_C, RB_S_S, RB_S_V, RB_S_PBR, RB_S_ROMBR, RB_S_RAMBR, RB_S_CBR,
    RB_S_COLR, RB_S_POR, RB_S_ROMDR, RB_S_RAMADDR, RB_S_ITEMS
};
static uint32_t rb_scramble_mask, rb_scramble_pc, rb_orig[RB_S_ITEMS], rb_scr[RB_S_ITEMS],
    rb_lcg[RB_S_ITEMS];
/* SF_SCRAMBLE_AT=launch scrambles when the CPU launches that PC instead,
 * after its R15 and PBR writes, to test what a launch takes over. */
static bool rb_scramble_launch;
static bool rb_live[RB_S_ITEMS], rb_restored[RB_S_ITEMS];

static uint32_t rb_item_mask(unsigned i) {
    if (i < 16 || i == RB_S_RAMADDR) return 0xffffu;
    switch (i) {
    case RB_S_PBR: case RB_S_ROMBR: return 0x7fu;
    case RB_S_CBR: return 0xfff0u;
    case RB_S_COLR: case RB_S_ROMDR: return 0xffu;
    case RB_S_POR: return 0x1fu;
    default: return 1u;   /* flags and RAMBR */
    }
}

static uint32_t rb_item_get(const SrGsu *g, unsigned i) {
    static const uint16_t flag[] = { SR_GSU_Z, SR_GSU_C, SR_GSU_S, SR_GSU_V };
    if (i < 16) return g->r[i];
    if (i <= RB_S_V) return (g->sfr & flag[i - RB_S_Z]) != 0;
    switch (i) {
    case RB_S_PBR: return g->pbr;
    case RB_S_ROMBR: return g->rombr;
    case RB_S_RAMBR: return g->rambr;
    case RB_S_CBR: return g->cbr;
    case RB_S_COLR: return g->colr;
    case RB_S_POR: return g->por;
    case RB_S_ROMDR: return g->romdr;
    default: return g->ramaddr;
    }
}

static void rb_item_set(SrGsu *g, unsigned i, uint32_t v) {
    static const uint16_t flag[] = { SR_GSU_Z, SR_GSU_C, SR_GSU_S, SR_GSU_V };
    if (i < 16) {
        g->r[i] = (uint16_t)v;
        return;
    }
    if (i <= RB_S_V) {
        g->sfr = (uint16_t)(v ? g->sfr | flag[i - RB_S_Z] : g->sfr & ~flag[i - RB_S_Z]);
        return;
    }
    switch (i) {
    case RB_S_PBR: g->pbr = (uint8_t)v; break;
    case RB_S_ROMBR: g->rombr = (uint8_t)v; break;
    case RB_S_RAMBR: g->rambr = (uint8_t)v; break;
    case RB_S_CBR: g->cbr = (uint16_t)v; break;
    case RB_S_COLR: g->colr = (uint8_t)v; break;
    case RB_S_POR: g->por = (uint8_t)v; break;
    case RB_S_ROMDR: g->romdr = (uint8_t)v; break;
    default: g->ramaddr = (uint16_t)v; break;
    }
}

/* Deterministic per item. Always flip the lowest and highest valid bits. */
static uint32_t rb_pattern(unsigned i) {
    const uint32_t m = rb_item_mask(i);
    rb_lcg[i] = rb_lcg[i] * 1103515245u + 12345u + i;
    uint32_t high = m;
    while (high & (high - 1u)) high &= high - 1u;
    return (((rb_lcg[i] >> 8) & m) | high | (m & (0u - m))) & m;
}

/* While an item still holds its last scrambled value, its unscrambled
 * value is the one an unscrambled run would hold there. A one-bit item
 * (a flag or RAMBR) cannot tell that from a later write of the same value,
 * so it always flips the value the STOP left and is never restored. */
static void rb_scramble(SrGsu *g) {
    for (unsigned i = 0; i < RB_S_ITEMS; ++i) {
        if (!(rb_scramble_mask >> i & 1u)) continue;
        const uint32_t now = rb_item_get(g, i);
        const bool live = rb_live[i] && now == rb_scr[i] && rb_item_mask(i) != 1u;
        const uint32_t base = live ? rb_orig[i] : now;
        rb_orig[i] = base;
        rb_scr[i] = base ^ rb_pattern(i);
        rb_item_set(g, i, rb_scr[i]);
        rb_live[i] = true;
    }
    rb_note_anomaly(RB_A_scrambles);
}

static void rb_launch_end(SrGsu *g, unsigned end) {
    RbLaunch *l = &rb_launch[rb_cur - RB_W_LAUNCH];
    RbPc *p = &rb_pc[l->index];
    l->end = (uint8_t)end;
    l->last = tick;
    ++p->ends[end][0];
    if (rb_window(tick)) ++p->ends[end][1];
    rb_running = false;
    for (unsigned i = 0; i < 0x40; ++i) {
        if (rb_reg_value(g, 0x3000 + i) == rb_reg_start[i]) continue;
        rb_reg_tag[i] = rb_cur;
        if (end == RB_END_STOP) ++p->changed[i];
    }
    for (unsigned b = 0; b < 16; ++b) {
        if (!((g->sfr ^ rb_sfr_start) >> b & 1u)) continue;
        rb_sfr_tag[b] = rb_cur;
        if (end == RB_END_STOP) ++p->sfr_changed[b];
    }
    if (end != RB_END_STOP) return;
    if (g->pixels[0].pending || g->pixels[1].pending) ++p->pending;
    if (rb_scramble_mask && !rb_scramble_launch && l->pc == rb_scramble_pc) rb_scramble(g);
}

static void rb_scramble_entry(SrGsu *g) {
    if (rb_scramble_mask && rb_scramble_launch && g->pc == rb_scramble_pc) rb_scramble(g);
}

/* $3000-$303F reads by the CPU. Width 2 means the second byte of a word
 * read is part of the same instruction. */
static void rb_reg_read(const SrGsu *g, uint16_t a) {
    if (a >= 0x3040) {
        rb_note_anomaly(RB_A_cpu_cache_reads);
        return;
    }
    const unsigned i = a - 0x3000u;
    const bool go = (g->sfr & SR_GSU_GO) != 0;
    uint32_t id = rb_reg_tag[i];
    uint64_t bits = 0;
    if (a == 0x3030 || a == 0x3031) {
        /* Name the latest launch that left any bit of this byte changed. */
        id = RB_W_INITIAL;
        for (unsigned b = 0; b < 8; ++b) {
            const unsigned bit = (a & 1u) * 8u + b;
            uint32_t t = rb_sfr_tag[bit];
            if (go && rb_running && ((g->sfr ^ rb_sfr_start) >> bit & 1u)) t = rb_cur;
            if (t >= RB_W_LAUNCH) {
                bits |= 1u << b;
                if (id < t) id = t;
            } else if (id < RB_W_LAUNCH && id < t) {
                id = t;
            }
        }
    } else if (go && rb_running && rb_reg_value(g, a) != rb_reg_start[i]) {
        id = rb_cur;
    }
    const unsigned last = rb_nlaunch ? rb_launch[rb_cur - RB_W_LAUNCH].index : RB_NO_PC;
    uint32_t pc = 0;
    sr_block_history(&pc, 1);
    rb_count(&rb_regs, i | (uint64_t)(rb_width & 3u) << 6 | (uint64_t)rb_class(id) << 8 |
             (uint64_t)go << 15 | (uint64_t)last << 16 | (uint64_t)(pc & 0xffffffu) << 23, bits);
}

/* CPU and DMA writes of registers clear their tags. */
static void rb_reg_write(uint16_t a) {
    if (a >= 0x3040) return;
    rb_reg_tag[a - 0x3000u] = RB_W_CPU;
    rb_reg_cpu[a - 0x3000u] = 1;
    if (a == 0x3030 || a == 0x3031)
        for (unsigned b = 0; b < 8; ++b) rb_sfr_tag[(a & 1u) * 8u + b] = RB_W_CPU;
}

/* SF_READBACK_DUMP: comma-separated ticks at whose report the board RAM
 * and the class of each byte's last writer are written, so two runs can
 * name the bytes that differ. These files stay under build/readback. */
static const char *rb_dump;

static FILE *rb_open(const char *name);
static bool rb_close_file(FILE *f);

static bool rb_dump_tick(long t) {
    for (const char *s = rb_dump; s && *s;) {
        char *end;
        const long v = strtol(s, &end, 10);
        if (end == s) return false;
        if (v == t) return true;
        s = *end == ',' ? end + 1 : end;
    }
    return false;
}

static void rb_dump_ram(void) {
    char name[64];
    snprintf(name, sizeof name, "ram-%ld.bin", (long)tick);
    FILE *f = rb_open(name);
    if (f) fwrite(gsu->ram, 1, gsu->ram_size, f);
    if (!rb_close_file(f)) abort();
    snprintf(name, sizeof name, "writer-%ld.bin", (long)tick);
    f = rb_open(name);
    for (unsigned o = 0; f && o < gsu->ram_size && o < RB_RAM; ++o) fputc((int)rb_class(rb_writer[o]), f);
    if (!rb_close_file(f)) abort();
}

static bool rb_init(void) {
    rb_dir = getenv("SF_READBACK_DIR");
    rb_dump = getenv("SF_READBACK_DUMP");
    const char *mask = getenv("SF_SCRAMBLE");
    rb_scramble_mask = mask ? (uint32_t)strtoul(mask, NULL, 0) : 0;
    const char *pc = getenv("SF_SCRAMBLE_PC");
    rb_scramble_pc = pc ? (uint32_t)strtoul(pc, NULL, 0) : 0;
    const char *at = getenv("SF_SCRAMBLE_AT");
    rb_scramble_launch = at && !strcmp(at, "launch");
    if (rb_scramble_mask >> RB_S_ITEMS || (rb_scramble_mask && !rb_scramble_pc)) return false;
    if (at && *at && !rb_scramble_launch && strcmp(at, "stop")) return false;
    /* The launch PC itself is PBR:R15. */
    if (rb_scramble_launch && rb_scramble_mask & (1u << 15 | 1u << RB_S_PBR)) return false;
    for (unsigned i = 0; i < RB_S_ITEMS; ++i) rb_lcg[i] = 0x9e3779b9u * (i + 1u);
    return rb_dir != NULL;
}

/* One line per tick for the scramble comparison, then the host report
 * with any untouched scrambled item shown at its unscrambled value. */
static void rb_report_begin(void) {
    const Ppu *p = g_snes->ppu;
    printf("readback state tick=%d wram=%08x oam=%08x/%08x cpu=%06x/%04x/%04x/%04x/%04x/%04x/%02x/%u%u%u\n",
           (int)tick, crc32_compute(g_ram, sizeof g_ram),
           crc32_compute((const uint8_t *)p->oam, sizeof p->oam),
           crc32_compute(p->highOam, sizeof p->highOam), (unsigned)g_cpu.PB << 16,
           g_cpu.A, g_cpu.X, g_cpu.Y, g_cpu.S, g_cpu.D, g_cpu.DB,
           g_cpu.m_flag, g_cpu.x_flag, g_cpu.emulation);
    if (rb_dump_tick((long)tick)) rb_dump_ram();
    for (unsigned i = 0; i < RB_S_ITEMS; ++i) {
        if (!rb_live[i]) continue;
        if (rb_item_mask(i) == 1u || rb_item_get(gsu, i) != rb_scr[i]) {
            rb_live[i] = false;
            continue;
        }
        rb_item_set(gsu, i, rb_orig[i]);
        rb_restored[i] = true;
        rb_note_anomaly(RB_A_scramble_live_at_report);
    }
}

static void rb_report_end(void) {
    for (unsigned i = 0; i < RB_S_ITEMS; ++i) {
        if (!rb_restored[i]) continue;
        rb_item_set(gsu, i, rb_scr[i]);
        rb_restored[i] = false;
    }
}

static FILE *rb_open(const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", rb_dir, name);
    FILE *f = fopen(path, "w");
    if (!f) fprintf(stderr, "readback: cannot write %s\n", path);
    return f;
}

static bool rb_close_file(FILE *f) {
    return f && !ferror(f) && !fclose(f);
}

static bool rb_finish(void) {
    if (rb_running) rb_launch_end(gsu, RB_END_REPLAY);
    for (unsigned o = 0; o < gsu->ram_size && o < RB_RAM; ++o)
        if (!rb_picture(o)) rb_close(o);
    bool ok = true;
    FILE *f = rb_open("pcs.csv");
    if (!f) return false;
    fputs("index,pc,launches,launches_window,stops,stops_window,cpu_ends,cpu_ends_window,"
          "relaunches,replay_end,instructions,instructions_window,pixels,pixels_window,"
          "rom_latches,rom_latches_window,stops_with_pixels_pending\n", f);
    for (unsigned i = 0; i < rb_npc; ++i) {
        const RbPc *p = &rb_pc[i];
        fprintf(f, "%u,%06x,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                i, (unsigned)p->pc, p->launches[0], p->launches[1], p->ends[RB_END_STOP][0],
                p->ends[RB_END_STOP][1], p->ends[RB_END_CPU][0], p->ends[RB_END_CPU][1],
                p->ends[RB_END_RELAUNCH][0], p->ends[RB_END_REPLAY][0], p->ins[0], p->ins[1],
                p->pixels[0], p->pixels[1], p->latches[0], p->latches[1], p->pending);
    }
    ok &= rb_close_file(f);

    /* Per launch PC: STOPs that left each register byte or SFR bit
     * changed, and launches preceded by a CPU write of each byte. */
    if (!(f = rb_open("registers.csv"))) return false;
    fputs("index,kind,item,count\n", f);
    for (unsigned i = 0; i < rb_npc; ++i) {
        const RbPc *p = &rb_pc[i];
        for (unsigned a = 0; a < 0x40; ++a) {
            if (p->changed[a]) fprintf(f, "%u,changed,%04x,%" PRIu64 "\n", i, 0x3000 + a, p->changed[a]);
            if (p->inputs[a]) fprintf(f, "%u,cpu_written_before,%04x,%" PRIu64 "\n", i, 0x3000 + a, p->inputs[a]);
        }
        for (unsigned b = 0; b < 16; ++b)
            if (p->sfr_changed[b]) fprintf(f, "%u,sfr_bit_changed,%u,%" PRIu64 "\n", i, b, p->sfr_changed[b]);
    }
    ok &= rb_close_file(f);

    if (!(f = rb_open("launches.csv"))) return false;
    fputs("index,first_tick,last_tick,end\n", f);
    for (size_t i = 0; i < rb_nlaunch; ++i)
        fprintf(f, "%u,%d,%d,%u\n", rb_launch[i].index, rb_launch[i].first, rb_launch[i].last,
                rb_launch[i].end);
    ok &= rb_close_file(f);

    if (!(f = rb_open("lives.csv"))) return false;
    fputs("offset,writer,writes,writes_window,lives,lives_window,unread,unread_window,"
          "same,same_window,same_pc,same_pc_window,other_pc,other_pc_window,cpu,cpu_window,"
          "dma,dma_window,span,span_window,reader_pcs,first_tick,last_tick\n", f);
    for (size_t i = 0; i < rb_lives.cap; ++i) {
        const RbLife *l = &rb_lives.e[i];
        if (!l->used) continue;
        fprintf(f, "%04x,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64,
                (unsigned)(l->key & 0x1ffffu), (unsigned)(l->key >> 17), l->writes[0], l->writes[1],
                l->lives[0], l->lives[1], l->unread[0], l->unread[1]);
        for (unsigned c = 0; c < RB_L_COUNT; ++c)
            fprintf(f, ",%" PRIu64 ",%" PRIu64, l->cat[c][0], l->cat[c][1]);
        fprintf(f, ",%" PRIx64 ",%d,%d\n", l->pcs, l->first, l->last);
    }
    ok &= rb_close_file(f);

    if (!(f = rb_open("reads.csv"))) return false;
    fputs("offset,writer,reader,detail,reads,reads_window,first_tick,last_tick\n", f);
    for (size_t i = 0; i < rb_reads.cap; ++i) {
        const RbCount *e = &rb_reads.e[i];
        if (!e->used) continue;
        fprintf(f, "%04x,%u,%u,%06x,%" PRIu64 ",%" PRIu64 ",%d,%d\n",
                (unsigned)(e->key & 0x1ffffu), (unsigned)(e->key >> 17 & 127u),
                (unsigned)(e->key >> 24 & 127u), (unsigned)(e->key >> 31 & 0xffffffu),
                e->n[0], e->n[1], e->first, e->last);
    }
    ok &= rb_close_file(f);

    if (!(f = rb_open("register-reads.csv"))) return false;
    fputs("address,width,tag,go,last_launch,cpu_pc,reads,reads_window,first_tick,last_tick,launch_bits\n", f);
    for (size_t i = 0; i < rb_regs.cap; ++i) {
        const RbCount *e = &rb_regs.e[i];
        if (!e->used) continue;
        fprintf(f, "%04x,%u,%u,%u,%u,%06x,%" PRIu64 ",%" PRIu64 ",%d,%d,%02x\n",
                0x3000u + (unsigned)(e->key & 63u), (unsigned)(e->key >> 6 & 3u),
                (unsigned)(e->key >> 8 & 127u), (unsigned)(e->key >> 15 & 1u),
                (unsigned)(e->key >> 16 & 127u), (unsigned)(e->key >> 23 & 0xffffffu),
                e->n[0], e->n[1], e->first, e->last, (unsigned)e->bits);
    }
    ok &= rb_close_file(f);

    /* Latched ROM as physical offset runs, never contents. */
    if (!(f = rb_open("rom.csv"))) return false;
    fputs("index,scope,first,last,bytes\n", f);
    for (unsigned i = 0; i < rb_npc; ++i) {
        for (unsigned s = 0; s < 2; ++s) {
            const uint8_t *bits = rb_pc[i].rom[s];
            if (!bits) continue;
            long start = -1;
            for (long o = 0; o <= RB_ROM; ++o) {
                const bool set = o < RB_ROM && (bits[o / 8] >> (o & 7) & 1u);
                if (set && start < 0) start = o;
                if (!set && start >= 0) {
                    fprintf(f, "%u,%s,%06lx,%06lx,%ld\n", i, s ? "window" : "whole", start, o - 1,
                            o - start);
                    start = -1;
                }
            }
        }
    }
    ok &= rb_close_file(f);

    if (!(f = rb_open("anomalies.csv"))) return false;
    fputs("name,whole,window\n", f);
    for (int i = 0; i < RB_A_COUNT; ++i)
        fprintf(f, "%s,%" PRIu64 ",%" PRIu64 "\n", rb_anomaly_names[i], rb_anomaly[i][0],
                rb_anomaly[i][1]);
    ok &= rb_close_file(f);
    printf("readback launches %zu pcs %u reads keys %zu lives keys %zu register keys %zu\n",
           rb_nlaunch, rb_npc, rb_reads.used, rb_lives.used, rb_regs.used);
    return ok;
}
#endif
