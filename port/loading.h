/* Three loops of the loading code that do little but take time on the DS.
 * The checkpoint calls these at the loop's head. Each leaves the last lap
 * to the game, so its registers and flags end as they always do.
 *
 * $02:F15C clears video memory before every change of scene: 32,512 laps
 * of two word stores, about 0.73 s. $03:CD2F does it before the controls
 * and the map: 32,768 laps of two byte stores, about 0.3 s. The same
 * words go out as one copy.
 *
 * $1F:F52B counts X from 65,536 down to let the SPC700 start. The port
 * gives the sound chip a display frame each 8,192 laps, and those frames
 * are the wait: the laps between them took another 0.07 s each. */
#ifndef STARFOXDS_LOADING_H
#define STARFOXDS_LOADING_H
#include "snes/ppu.h"
#if defined(SF_HOST)
#include <stdlib.h>
#endif

enum { SF_CLEAR_LOOP = 0x02f15c, SF_CLEAR_BYTES_LOOP = 0x03cd2f, SF_DELAY_LOOP = 0x1ff52b, SF_DELAY_LAPS = 0x2000 };

static bool sf_loading_off(void)
{
#if defined(SF_HOST)
    /* The same build replays the original loops for comparisons. */
    static int off = -1;
    if (off < 0) off = getenv("SF_LOADING_OFF") != NULL;
    return off;
#else
    return false;
#endif
}

static __attribute__((noinline)) void sf_clear_loop(CpuState *cpu)
{
    static const uint8_t zero[512];
    Ppu *ppu = g_snes->ppu;
    if (!cpu->x_flag || (cpu->m_flag ? cpu->A & 255u : cpu->A) || !(cpu->X & 255u) || ppu->vramRemapMode ||
        !ppu->vramIncrementOnHigh || ppu->vramIncrement != 1u || sf_loading_off())
        return;
    const uint32_t inner = cpu->Y & 255u;
    const uint32_t laps = ((cpu->X & 255u) - 1u) * 256u + (inner ? inner : 256u);
    /* STA $2118 and STA $2119 store a zero word each and step the address
     * twice, or with M=1 a byte each and step it once. */
    for (uint32_t left = (cpu->m_flag ? 2u : 4u) * (laps - 1u); left;) {
        const uint32_t n = left < sizeof zero ? left : sizeof zero;
#if defined(SNESRECOMP_PLATFORM_HOOKS)
        ppu_dmaVramFast(ppu, zero, n, 1);
#else
        for (uint32_t i = 0; i < n; ++i) ppu_write(ppu, (uint8_t)(0x18u + (i & 1u)), zero[i]);
#endif
        left -= n;
    }
    cpu->X = (cpu->X & 0xff00u) | 1u;
    cpu->Y = (cpu->Y & 0xff00u) | 1u;
}

/* After the frame at X = k * 8,192: go to the lap before the next one. */
static void sf_delay_loop(CpuState *cpu)
{
    if (!cpu->x_flag && !sf_loading_off()) cpu->X = (uint16_t)(cpu->X - (SF_DELAY_LAPS - 1u));
}
#endif
