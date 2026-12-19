#pragma once

/* UPLOAD=1: native sound uploads. $03:B109 sends one list of ROM
 * segments to the SPC700 a byte at a time. After reset ($1F65 = 0) the
 * receiver is the boot ROM, which holds the driver itself (10 KB); every
 * later list goes to the driver's own copy of the IPL loop at ARAM $0ED5,
 * which no DS fast path recognizes. The DS spends about 0.2 ms per byte there: 59 s over the
 * eight uploads before the Corneria flight.
 *
 * For a list sent to the driver, the native routine keeps both
 * handshakes: the $FF request and the wait for $BBAA. It then writes the
 * same bytes straight into ARAM and moves the SPC700, which waits for
 * $CC at $0EDF, to the end of its uploader as if the last token had
 * arrived: $0F1B (MOV X,#$31; MOV $F1,X; RET). ARAM, the SPC700 stack
 * and the CPU's memory, registers and flags end as with the original.
 * Differences: the last token, entry and its echo are never exchanged,
 * so $2140 reads $AA until the driver next writes that port, and the
 * SPC700 spends no time in the transfer. The original leaves it ahead of
 * the CPU's clock, and it then plays nothing for 27-87 ticks after each
 * upload; native uploads play on. The boot ROM's list goes the same way,
 * from its wait at $FFCF to the driver's entry at $0400.
 *
 * The heads of an empty list pass through the real checkpoint, and every
 * byte is charged as one lap of the linear loop at $03:B221.
 *
 * The $FF request silences every voice. The original reaches it after its
 * loading loops: 57 ticks after the "good luck" command ($13), whose sample
 * starts 16 ticks later and lasts 41. With those loops shortened
 * (port/loading.h) the request came after 45 ticks and cut the sample, so it
 * now waits until SF_UP_CLIP ticks after the last sound effect command. */
#include <string.h>
#include "snesrecomp/game/apu_sync.h"
#include "snes/apu.h"
#include "snes/dsp.h"
#include "snesrecomp/runner/audio.h"

#if !SF_CLOCKS
#error "UPLOAD=1 needs CLOCKS=1"
#endif

/* SF_UP_WAIT: CPU cycles, 3.5 per cycle of the SPC700. */
enum { SF_UP_CLIP = 60 };
enum { SF_UP_LIST = 0xaee9, SF_UP_DRIVER = 0x8020, SF_UP_CHUNK = 512, SF_UP_WAIT = 1792 };

typedef struct {
    uint16_t x, y, off, len;  /* X and Y at $B1ED, last list entry */
    uint8_t bank, token, v;
    uint32_t bytes, blocks, entries;
} SfUpPlan;

static uint8_t sf_up_buf[SF_UP_CHUNK];

static bool sf_up_rom(uint8_t bank, uint16_t address, void *dest, uint32_t n)
{
    return address >= 0x8000u && sr_bus_read_rom_span(bank, address, dest, n);
}

static bool sf_up_word(uint8_t bank, uint16_t address, uint16_t *value)
{
    uint8_t b[2];
    if (address == 0xffffu || !sf_up_rom(bank, address, b, 2)) return false;
    *value = (uint16_t)(b[0] | b[1] << 8);
    return true;
}

static void sf_up_aram(uint16_t dest, const uint8_t *bytes, uint32_t n)
{
#if defined(SF_HOST)
    for (uint32_t i = 0; i < n; ++i) g_snes->apu->ram[(uint16_t)(dest + i)] = bytes[i];
#else
    SnesDs_Apu7WriteAram(dest, bytes, n);
#endif
}

/* Follow $03:B1B7 onward from X = $1F63. With write, copy every block to
 * ARAM. Decline anything the original would leave to $1F:BDEE (a header
 * across a bank) or read outside the upper half of a bank. */
static bool sf_up_walk(unsigned x, SfUpPlan *p, bool write)
{
    unsigned y = 0;
    p->token = 0xcc;
    p->bytes = p->blocks = p->entries = 0;
    for (;;) {
        uint8_t entry[5];
        if (x > 0xffffu - SF_UP_LIST - 4u || !sf_up_rom(0x03, (uint16_t)(SF_UP_LIST + x), entry, 5))
            return false;
        p->off = (uint16_t)(entry[0] | entry[1] << 8);
        p->bank = entry[2];
        p->len = (uint16_t)(entry[3] | entry[4] << 8);
        x = (x + 5u) & 0xffffu;
        if (!p->off) break;
        if (++p->entries > 64u) return false;
        const bool crossing = (unsigned)p->off + p->len > 0xffffu;
        uint8_t bank = p->bank;
        y = p->off;
        for (;;) {
            uint16_t n, dest;
            if (!sf_up_word(bank, (uint16_t)y, &n)) return false;
            if (!n) break;
            if (y + 4u > 0xffffu) return false;  /* $1F:BDEE, or a linear wrap */
            if (!sf_up_word(bank, (uint16_t)(y + 2u), &dest)) return false;
            y += 4u;
            /* The uploader's MOV [ptr]+Y,A would reach the I/O registers. */
            const uint32_t end = (uint32_t)dest + n;  /* exclusive, may pass $FFFF */
            if (dest < 0x100u ? end > 0xf0u : end > 0x100f0u) return false;
            uint32_t left = n;
            uint16_t to = dest;
            while (left) {
                uint32_t span = 0x10000u - y;
                if (span > left) span = left;
                if (span > SF_UP_CHUNK) span = SF_UP_CHUNK;
                if (!crossing && span == 0x10000u - y && span < left) return false;
                if (write) {
                    if (!sf_up_rom(bank, (uint16_t)y, sf_up_buf, span)) return false;
                    sf_up_aram(to, sf_up_buf, span);
                } else if (y < 0x8000u) {
                    return false;
                }
                to = (uint16_t)(to + span);
                left -= span;
                y += span;
                if (y == 0x10000u) {
                    if (!crossing) return false;
                    ++bank;  /* INC $FC, STZ $FB, STZ $FA, LDY #$8000 */
                    y = 0x8000u;
                }
            }
            /* CMP $2140 sets C; ADC #$03 repeats while the token is zero. */
            const unsigned a = (n - 1u) & 0xffu, r = (a + 4u) & 0xffu;
            p->v = !(a & 0x80u) && (r & 0x80u);
            p->token = (uint8_t)r;
            if (!r) { p->token = 4; p->v = 0; }
            p->bytes += n;
            ++p->blocks;
        }
    }
    p->x = (uint16_t)x;
    p->y = (uint16_t)y;
    return true;
}

/* $1F51 holds a sound effect command from the frame that sends it until the
 * driver has echoed it. Called once per tick. */
static uint32_t sf_up_command;
static inline void sf_up_tick(void)
{
    if (g_ram[0x1f51]) sf_up_command = g_sf.ticks;
}

/* Display frames pass as they do at any other wait of the game. */
static void sf_up_finish_clip(uint32_t pc)
{
    /* sf_up_tick runs during the yield. An unacknowledged command must
     * not move this upload's deadline forward on every display frame. */
    const uint32_t command = sf_up_command;
    while (command && g_sf.ticks - command < SF_UP_CLIP) {
        resume_pc = pc;
        cpu_yield_execution(suspend, NULL);
    }
    sf_up_command = 0;
}

static void sf_up_head(CpuState *cpu, uint32_t pc, unsigned m, unsigned x)
{
    cpu->m_flag = (uint8_t)m;
    cpu->x_flag = (uint8_t)x;
    cpu_mirrors_to_p(cpu);
    cpu_trace_block_clocked(cpu, pc);
}

/* One lap of $03:B221-$03:B234, as the generated heads charge it. */
static uint32_t sf_up_lap(uint8_t db)
{
    static const uint32_t heads[] = { 0x03b221, 0x03b226, 0x03b22b, 0x03b22c, 0x03b221 };
    uint32_t total = 0;
    for (unsigned i = 0; i + 1 < sizeof heads / sizeof *heads; ++i) {
        const PendingBlock b = { heads[i], 2, 0, db, CPU_BLOCK };
        uint32_t clocks;
        if (!estimate_pending(&b, heads[i + 1], &clocks)) return 0;
        total += clocks;
    }
    return total;
}

#if defined(SF_HOST)
static void sf_up_log(unsigned x, const SfUpPlan *p)
{
    static FILE *out;
    static bool opened;
    if (!opened) {
        opened = true;
        const char *path = getenv("SF_UPLOAD_LOG");
        out = path ? fopen(path, "w") : NULL;
    }
    if (!out) return;
    fprintf(out, "tick %lu list %04x entries %lu blocks %lu bytes %lu token %02x\n",
            (unsigned long)g_sf.ticks + 1, x, (unsigned long)p->entries,
            (unsigned long)p->blocks, (unsigned long)p->bytes, p->token);
    fflush(out);
}
#endif

static unsigned sf_up_index(const CpuState *cpu)
{
    return cpu->x_flag ? cpu->X & 0xffu : cpu->X;
}

/* $1F63 holds X + 1 with the entry width; $B1B9 reloads all 16 bits. */
static unsigned sf_up_first(const CpuState *cpu)
{
    const unsigned x = sf_up_index(cpu);
    const unsigned next = cpu->x_flag ? (x + 1u) & 0xffu : (x + 1u) & 0xffffu;
    return cpu->x_flag ? next | (unsigned)g_ram[0x1f64] << 8 : next;
}

bool SfSpcUploadReady(CpuState *cpu, RecompCompiledEntry source)
{
#if defined(SF_HOST)
    /* The same build replays the original transfer for comparisons. */
    static int off = -1;
    if (off < 0) off = getenv("SF_UPLOAD_OFF") != NULL;
    if (off) return false;
#endif
    const unsigned s = cpu->S, db = cpu->DB;
    if (source.entry_pc24 != 0x03b109u || cpu != &g_cpu || inside_irq || g_fail || gsu.fault ||
        cpu->emulation || cpu->_flag_D || cpu->D || (db & 0x40u) ||
        s < 0x100u || s > 0x1ff0u || (s >= 0x1f3fu && s <= 0x1f65u) ||
        (gsu.sfr & SR_GSU_GO) || !sr_unobserved_wram(0) ||
        /* At power-on one is pending, held back until the CLI at the end. */
        ((gsu.sfr & SR_GSU_IRQ) && !cpu->_flag_I) ||
        (pending.charge != EMPTY_BLOCK && pending.charge != CPU_BLOCK))
        return false;
    SfUpPlan plan;
    uint8_t id;
    return sf_up_rom(0x03, (uint16_t)(SF_UP_LIST + sf_up_index(cpu)), &id, 1) &&
           sf_up_walk(sf_up_first(cpu), &plan, false);
}

RecompReturn SfSpcUpload(CpuState *cpu, RecompCompiledEntry source)
{
    (void)source;
    const uint8_t db = cpu->DB;
    const unsigned s = cpu->S;
    sf_up_finish_clip(0x03b109);
    /* SEP #$20, SEI, LDA $03AEE9,X, STA $1F47, INX, STX $1F63, LDA $1F65 */
    sf_up_head(cpu, 0x03b109, cpu->m_flag, cpu->x_flag);
    const unsigned xw = cpu->x_flag ? 0u : 1u;
    cpu->_flag_I = 1;
    uint8_t id;
    if (!sf_up_rom(0x03, (uint16_t)(SF_UP_LIST + sf_up_index(cpu)), &id, 1)) fail(13);
    g_ram[0x1f47] = id;
    const unsigned list = sf_up_index(cpu);
    const unsigned next = xw ? (list + 1u) & 0xffffu : (list + 1u) & 0xffu;
    g_ram[0x1f63] = (uint8_t)next;
    if (xw) g_ram[0x1f64] = (uint8_t)(next >> 8);
    /* The first list after a reset goes to the boot ROM, which is ready. */
    const bool boot_rom = !g_ram[0x1f65];
    if (!boot_rom) {
        sf_up_head(cpu, 0x03b11c, 1, !xw);
        cpu_write8(cpu, db, 0x2140, 0xff);
    }
    sf_up_head(cpu, 0x03b121, 1, !xw);
    g_ram[0x1f65] = 1;
    /* REP #$30, LDY #0, LDA #$BBAA, then CMP $2140 until it matches */
    cpu->X = (uint16_t)next;
    cpu->Y = 0;
    for (;;) {
        sf_up_head(cpu, 0x03b12e, 0, 0);
        if (cpu_read16(cpu, db, 0x2140) == 0xbbaau) break;
        /* A read gives the SPC700 two or three cycles, and the driver looks
         * at its ports once per timer tick: the original loop asks up to
         * 17,000 times, at about 100 us each with the SPC700 on the ARM7.
         * Give it half a millisecond between questions. It runs as long as
         * before, and the wait costs little more than that time. */
        g_apu_pace_cycles_estimate += SF_UP_WAIT;
    }
    SfUpPlan plan;
#if defined(SF_HOST)
    RtlApuLock();
#endif
    const bool walked = sf_up_walk((unsigned)(g_ram[0x1f63] | g_ram[0x1f64] << 8), &plan, true);
    /* MOVW $14,YA at $0F0E, or MOVW $00,YA in the boot ROM */
    if (walked) sf_up_aram(boot_rom ? 0x00 : 0x14, (const uint8_t[]){ 0x00, 0x04 }, 2);
#if defined(SF_HOST)
    dsp_invalidateSampleIdentities();
    RtlApuUnlock();
    sf_up_log(list, &plan);
#endif
    if (!walked) fail(13);
    /* Compare the SPC wait loop at $0EDF against the verified cartridge. */
    SrSpcPcControlRequest swap = {
        .struct_size = SR_SPC_PC_CONTROL_REQUEST_V2_SIZE,
        .expected_pc_low = 0x0edf, .expected_pc_high = 0x0ee5, .replacement_pc = 0x0f1b,
        .expected_aram_address = 0x0edf, .expected_aram_count = 7,
    };
    if (boot_rom) {
        /* The boot ROM waits at $FFCF: CMP $F4,#$CC; BNE. It would end with
         * JMP [$0000+X] to the entry, whose first bytes have just arrived. */
        swap.expected_pc_low = 0xffcf;
        swap.expected_pc_high = 0xffd3;
        swap.replacement_pc = swap.expected_aram_address = 0x0400;
    }
    if (!sf_up_rom(0x18, boot_rom ? SF_UP_DRIVER : 0x8aff, swap.expected_aram, swap.expected_aram_count)) fail(13);
    SrSpcPcControlResult swapped = { .struct_size = SR_SPC_PC_CONTROL_RESULT_V2_SIZE };
    if (api->compare_exchange_spc_pc(RtlGameRunner(), &swap, &swapped) != SR_RESULT_OK ||
        !(swapped.flags & SR_SPC_PC_CONTROL_WRITTEN))
        fail(14);

    /* Memory as at $B1ED, then PLA, STZ $2141-$2143, STZ $1F46 */
    g_ram[0x1f3f] = (uint8_t)plan.off;
    g_ram[0x1f40] = (uint8_t)(plan.off >> 8);
    g_ram[0x1f41] = (uint8_t)plan.len;
    g_ram[0x1f42] = (uint8_t)(plan.len >> 8);
    g_ram[0x1f63] = (uint8_t)plan.x;
    g_ram[0x1f64] = (uint8_t)(plan.x >> 8);
    g_ram[0xfa] = g_ram[0xfb] = 0;
    g_ram[0xfc] = plan.bank;
    g_ram[s] = plan.token;
    if (plan.blocks) cpu->_flag_V = plan.v;
    /* SEP #$20, LDA #$CC, PHA, JMP $B1B7; REP #$20; LDX $1F63 ... BEQ $B1ED */
    sf_up_head(cpu, 0x03b133, 0, 0);
    sf_up_head(cpu, 0x03b1b7, 1, 0);
    cpu->X = plan.x;
    cpu->Y = plan.y;
    sf_up_head(cpu, 0x03b1b9, 0, 0);
    static uint32_t lap;
    if (!lap) lap = sf_up_lap(db);
    timing.cpu += plan.bytes * lap;
    deadline.limit = 0;
    sf_up_head(cpu, 0x03b1ed, 0, 0);
    sf_up_head(cpu, 0x03b202, 1, 1);
    sf_up_head(cpu, 0x03b207, 1, 1);
    cpu->m_flag = cpu->x_flag = 1;
    cpu->X = plan.x & 0xffu;
    cpu->Y = plan.y & 0xffu;
    cpu_write8(cpu, db, 0x2141, 0);
    cpu_write8(cpu, db, 0x2142, 0);
    cpu_write8(cpu, db, 0x2143, 0);
    g_ram[0x1f46] = 0;
    const uint8_t timeup = cpu_read8(cpu, 0x00, 0x4211);
    cpu->A = timeup;
    cpu->_flag_N = timeup >> 7;
    cpu->_flag_Z = timeup == 0;
    cpu->_flag_C = 1;
    cpu->_flag_I = 0;
    cpu_mirrors_to_p(cpu);
    return RECOMP_RETURN_NORMAL;
}
