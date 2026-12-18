/* Private host probe only. Rename the board's implementation, never the
 * generated GSU program. Byte accesses within the board are thus distinct
 * from direct span requests by the external DMA/HDMA readers. */
#define SnesDs_Run probe_run
#include "main.c"
#undef SnesDs_Run

typedef struct {
    unsigned ram_r, ram_w, status, regs, put;
    unsigned spans, bytes, denied, blocked, rom_checks, rom_owned, grants, instructions;
} Bus;
enum { OTHER, CONTACT, SUSPENDED, PHASES };
static const char *names[]={"other","contact","suspended_contact"};
static Bus visit[PHASES][2];
static int begin_tick, end_tick;
static unsigned jobs, active, suspensions;
static unsigned regs[PHASES][2][0x10000];
void probe_yield(void (*fn)(void *),void *ctx) {
    unsigned mode=active;
    if (mode==CONTACT) {
        if (tick>begin_tick && tick<=end_tick) ++suspensions;
        active=SUSPENDED;
    }
    cpu_yield_execution(fn,ctx);
    active=mode;
}
static Bus *sample(void) {
    return tick>begin_tick && tick<=end_tick && gsu ?
        &visit[active][!!(gsu->sfr & SR_GSU_GO)] : NULL;
}

RecompReturn JOB(CpuState *, uint32);
RecompReturn probe_contact(CpuState *cpu, uint32 owner) {
    if (active) abort();
    if (sample()) ++jobs;
    active=CONTACT;
    RecompReturn result=JOB(cpu,owner);
    active=OTHER;
    return result;
}

unsigned board_step(SrGsu *,unsigned);
unsigned sr_gsu_step(SrGsu *g,unsigned budget) {
    Bus *s=sample();
    unsigned n=board_step(g,budget);
    if (s && n) { ++s->grants; s->instructions+=n; }
    return n;
}
uint8_t board_read(SrGsu *,uint8_t,uint16_t);
uint8_t sr_gsu_read(SrGsu *g,uint8_t b,uint16_t a) {
    Bus *s=sample();
    if (s) {
        if ((b&127)<0x40 && a<0x6000) ++regs[active][0][a];
        if ((b&127)>=0x70 || a>=0x6000) ++s->ram_r;
        else if (a==0x3030 || a==0x3031) ++s->status;
        else ++s->regs;
    }
    return board_read(g,b,a);
}
void board_write(SrGsu *,uint8_t,uint16_t,uint8_t);
void sr_gsu_write(SrGsu *g,uint8_t b,uint16_t a,uint8_t v) {
    Bus *s=sample();
    if (s) {
        if ((b&127)<0x40 && a<0x6000) ++regs[active][1][a];
        if ((b&127)>=0x70 || a>=0x6000) ++s->ram_w;
        else ++s->put;
    }
    board_write(g,b,a,v);
}
bool board_owned(const SrGsu *);
bool sr_gsu_rom_owned(const SrGsu *g) {
    bool owned=board_owned(g);
    Bus *s=sample();
    if (s) { ++s->rom_checks; s->rom_owned+=owned; }
    return owned;
}
uint8_t board_blocked(uint16_t);
uint8_t sr_gsu_blocked_rom(uint16_t addr) {
    Bus *s=sample();
    if (s) ++s->blocked;
    return board_blocked(addr);
}
const uint8_t *board_span(SrGsu *,uint8_t,uint16_t,uint32_t);
const uint8_t *sr_gsu_ram_span(SrGsu *g,uint8_t b,uint16_t a,uint32_t n) {
    Bus *s=sample();
    const uint8_t *data=board_span(g,b,a,n);
    if (s) { ++s->spans; if (data) s->bytes+=n; else ++s->denied; }
    return data;
}
/* Count external CPU helper calls by destination. Direct generated WRAM
 * operations and the implementation's own constituent bytes bypass these
 * counters. Check the independently wrapped board interfaces as well. */
static unsigned mem[PHASES][2][2][2];
static void access_count(uint8_t bank,uint16_t a,unsigned write,unsigned n) {
    if (!sample()) return;
    for (unsigned i=0;i<n;++i,++a) {
        bool wram=bank==0x7e || bank==0x7f || ((bank&0x7f)<0x40 && a<0x2000);
        mem[active][!!(gsu->sfr & SR_GSU_GO)][write][!wram]++;
        if (!wram && (a<0x3000 || a>=0x3300)) ++regs[active][write][a];
    }
}
uint8 bus_read8(CpuState *,uint8,uint16);
uint16 bus_read16(CpuState *,uint8,uint16);
void bus_write8(CpuState *,uint8,uint16,uint8);
void bus_write16(CpuState *,uint8,uint16,uint16);
uint8 (cpu_read8)(CpuState *c,uint8 b,uint16 a) {
    access_count(b,a,0,1); return bus_read8(c,b,a);
}
uint16 (cpu_read16)(CpuState *c,uint8 b,uint16 a) {
    access_count(b,a,0,2); return bus_read16(c,b,a);
}
void (cpu_write8)(CpuState *c,uint8 b,uint16 a,uint8 v) {
    access_count(b,a,1,1); bus_write8(c,b,a,v);
}
void (cpu_write16)(CpuState *c,uint8 b,uint16 a,uint16 v) {
    access_count(b,a,1,2); bus_write16(c,b,a,v);
}

int SnesDs_Run(const SnesDsGame *game) {
    begin_tick=option("SF_AFTER",0);
    end_tick=option("SF_THROUGH",0);
    int rc=probe_run(game);
    if (rc) return rc;
    if (!jobs || active || !visit[CONTACT][1].grants || !visit[0][0].status) return 10;
    FILE *out=fopen(getenv("SF_BUS_CSV"),"w");
    if (!out) return 11;
    fprintf(out,"phase,go,job_entries,job_suspensions,grants,retired,wram_read_bytes,wram_write_bytes,other_read_bytes,other_write_bytes,ram_r,ram_w,status_r,reg_r,reg_w,span_calls,span_bytes,span_declines,rom_checks,owned,blocked\n");
    for (unsigned job=0;job<PHASES;job++) for (unsigned go=0;go<2;go++) {
        Bus s=visit[job][go];
        unsigned (*m)[2]=mem[job][go];
        fprintf(out,"%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            names[job],go,jobs,suspensions,s.grants,s.instructions,m[0][0],m[1][0],m[0][1],m[1][1],
            s.ram_r,s.ram_w,s.status,s.regs,s.put,s.spans,s.bytes,s.denied,s.rom_checks,s.rom_owned,s.blocked);
    }
    if (fclose(out)) return 12;
    out=fopen(getenv("SF_IO_CSV"),"w");
    if (!out) return 13;
    fprintf(out,"phase,offset,reads,writes\n");
    for (unsigned j=1;j<PHASES;j++) for (unsigned addr=0;addr<65536;addr++)
        if (regs[j][0][addr] || regs[j][1][addr])
            fprintf(out,"%s,%04x,%u,%u\n",names[j],addr,regs[j][0][addr],regs[j][1][addr]);
    return fclose(out)!=0;
}
