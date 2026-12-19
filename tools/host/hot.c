/* The host runner, counting how often each guest block runs: in total and in
 * the busiest 600 ticks (tools/host/hot.sh compiles port/game.c with its
 * block callback under another name). */
#include "main.c"

void sf_ob_block(CpuState *cpu, uint32 token);

enum { SPAN = 600, SLOTS = 1 << 21 };
static uint32_t hot_total[SLOTS], hot_now[SLOTS], hot_peak[SLOTS];

/* 32 KB per ROM bank; code in work RAM ($7E) takes the unused banks $3E-$3F. */
static unsigned slot_of(uint32 pc)
{
    const unsigned bank = pc >> 16 & 0xffu;
    return bank == 0x7eu ? 0x3eu << 15 | (pc & 0xffffu) : (bank & 0x3fu) << 15 | (pc & 0x7fffu);
}

static uint32_t pc_of(unsigned i)
{
    return i >= 0x3eu << 15 ? 0x7e0000u | (i & 0xffffu) : (i >> 15) << 16 | 0x8000u | (i & 0x7fffu);
}

static void end_span(void)
{
    for (unsigned i = 0; i < SLOTS; ++i) {
        if (hot_now[i] > hot_peak[i]) hot_peak[i] = hot_now[i];
        hot_total[i] += hot_now[i];
        hot_now[i] = 0;
    }
}

static void save(void)
{
    end_span();
    FILE *out = fopen(getenv("SF_HOT"), "w");
    if (!out) return;
    for (unsigned i = 0; i < SLOTS; ++i)
        if (hot_total[i]) fprintf(out, "%06x %.4f %u\n", (unsigned)pc_of(i), hot_peak[i] / (double)SPAN, hot_total[i]);
    fclose(out);
}

void cpu_trace_block_clocked(CpuState *cpu, uint32 token)
{
    static unsigned next;
    if (!next) {
        next = SPAN;
        atexit(save);
    }
    if (tick >= next) {
        end_span();
        next = tick + SPAN;
    }
    ++hot_now[slot_of(token & 0xffffffu)];
    sf_ob_block(cpu, token);
}
