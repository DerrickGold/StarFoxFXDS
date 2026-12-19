/* The host runner with a look at every guest block before the adapter sees
 * it (tools/objects/check.sh compiles port/game.c with its callback under
 * another name). */
#include "../host/main.c"

void sf_ob_block(CpuState *cpu, uint32 token);
void sf_ob_check_block(CpuState *cpu, uint32_t pc);

void cpu_trace_block_clocked(CpuState *cpu, uint32 token)
{
    sf_ob_check_block(cpu, token & 0xffffffu);
    sf_ob_block(cpu, token);
}
