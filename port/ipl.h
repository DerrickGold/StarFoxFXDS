#pragma once

#include "snesrecomp/game/cpu.h"

/* Both checkpoints precede CMP $2140 in the same token/byte loop with
 * an inline [$FA],Y refill. The first has an extra XBA block after the
 * rollover branch. The scheduler excludes interrupts and active GSU work,
 * and no other checkpoint in either loop has work before Y wraps. */
static void sf_ipl_checkpoint(CpuState *cpu, uint32_t pc)
{
#if defined(SNESRECOMP_PLATFORM_HOOKS) && SNESRECOMP_APU_IPL_BYTES && SNESRECOMP_REMOTE_APU_POLLS
    static const uint32_t crossing[] = { 0x03b163, 0x03b164, 0x03b14e, 0x03b15d };
    static const uint32_t linear[] = { 0x03b22b, 0x03b22c, 0x03b221 };
    if (pc == 0x03b15e) cpu_checkpoint_ipl_stream(cpu, pc, 0xfa, 4, crossing);
    if (pc == 0x03b226) cpu_checkpoint_ipl_stream(cpu, pc, 0xfa, 3, linear);
#else
    (void)cpu;
    (void)pc;
#endif
}
