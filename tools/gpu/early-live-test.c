/* Portable checks for the live observer. The DS FIFO is replaced by
 * a consumer with no access to the projected coordinates. */
#include <assert.h>
#include "early-geometry.h"
#define PREPROJECT_LIVE_H
static bool accept=true;
static unsigned offers;
static bool sf_camera_face(const EarlyFace *face, int cx, int cy, int focal) {
    ++offers;
    assert(cx==112 && cy==96 && focal==256);
    assert(face->n==3 && face->ink==7);
    for (unsigned i=0;i<3;i++) {
        assert(face->p[i].x==11+(int)i && face->p[i].y==20 && face->p[i].z==300);
    }
    return accept;
}
#include "early-live.h"
static unsigned peeks;
static uint8_t ram[32768], image[65536];
static bool cached=true;

bool sr_gsu_peek_rom_stream(const SrGsu *g,uint8_t *dest,unsigned size) {
    unsigned addr=g->r[14]+1u;
    ++peeks;
    assert(size && size<=EarlyIndices && addr+size<=0x8000u);
    if (!cached || addr<0x1001 || addr+size>0x1041u) return false;
    memcpy(dest,image+addr,size);
    return true;
}
static void word(unsigned a,unsigned v) {
    ram[a]=v; ram[a+1]=v>>8;
}
static void observe(SrGsu *g,unsigned pc) {
    g->pc=pc;
    SrGsu state;
    memcpy(&state,g,sizeof state);
    uint8_t saved[sizeof ram];
    memcpy(saved,ram,sizeof ram);
    sf_camera_observe(g);
    assert(!memcmp(&state,g,sizeof state) && !memcmp(saved,ram,sizeof ram));
}
static void stage(SrGsu *g) {
    word(0x132,3);
    word(0x34,112);
    word(0x36,96);
    word(0x26,1);
    for(unsigned i=0;i<3;i++) {
        unsigned a=0x5c2+6*i;
        word(a,10+i); word(a+2,20); word(a+4,300);
        word(0x7a2+6*i,50+i); word(0x7a4+6*i,60); word(0x7a6+6*i,0x1f00);
        word(0x982+4*i,50+i); word(0x984+4*i,60);
        image[0x1010+i]=i;
    }
    image[0x100a]=3;
    g->r[14]=0x1000;
    peeks=0;
    observe(g,0x018a4b);
    assert(peeks==6);
    word(0x5c2,999);
    image[0x1010]=99;
}
static void gather(SrGsu *g) {
    g->r[9]=0x7a2;
    for(unsigned i=0;i<3;i++) {
        g->r[14]=0x1010+i;
        g->romdr=i;
        g->r[6]=0x982+4*i;
        g->r[12]=3-i;
        observe(g,i ? 0x018d7e : 0x018de4);
    }
}
int main(void) {
    SrGsu g={.ram=ram,.ram_size=sizeof ram,.scmr=0x39,.scbr=11,.por=2,.colr=7};
    g.r[0]=1;
    stage(&g); gather(&g); observe(&g,0x01a681);
    assert(offers==1 && g_sf_camera.accepted==1 && g_sf_camera.staged==1);
    observe(&g,0x01a681); /* cannot confirm a consumed gather twice */
    stage(&g); gather(&g); word(0x982,77); observe(&g,0x01a681);
    stage(&g); word(0x7a6,0); gather(&g); observe(&g,0x01a681);
    stage(&g); gather(&g); cached=false; stage(&g); observe(&g,0x01a681);
    assert(offers==1 && g_sf_camera.rejected==3 && g_sf_camera.clipped==1);
    assert(g_sf_camera.unavailable==1);
    cached=true; accept=false;
    stage(&g); gather(&g); observe(&g,0x01a681);
    assert(offers==2 && g_sf_camera.dropped==1);
    g.r[14]=0x7fff;
    peeks=0; observe(&g,0x018a4b); assert(peeks<=6);
    word(0x132,81);
    peeks=0; observe(&g,0x018a4b); assert(!peeks);
    return 0;
}
