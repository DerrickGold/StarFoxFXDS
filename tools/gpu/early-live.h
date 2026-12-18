/* Optional display-only observer. Only the four PC labels in this probe
 * describe a guest layout. Never consume budget, substitute an instruction,
 * retain a device pointer or perform a cartridge read on a cache miss. */
#ifndef SF_EARLY_LIVE_H
#define SF_EARLY_LIVE_H
#include "snesrecomp/gsu.h"
#include "early-geometry.h"
#include "preproject/live.h"

volatile struct {
    uint32_t objects, staged, unavailable, indices;
    uint32_t faces, clipped, rejected, accepted, dropped;
} g_sf_camera __attribute__((used, externally_visible));

static struct {
    EarlyObject slot;
    unsigned bank, first, cx, cy;
    uint32_t token;
    unsigned start, n, used;
    bool clipped;
    uint8_t index[EarlyCorners];
    uint16_t x[EarlyCorners], y[EarlyCorners];
} sf_camera_input;

/* The caller has verified the 32 KiB RAM aperture. All variable offsets
 * below are bounded by the input array or the maximum polygon size. */
static inline uint16_t sf_camera_word(const SrGsu *g, unsigned addr)
{
    return g->ram[addr] | ((uint16_t)g->ram[addr+1]<<8);
}

static bool sf_camera_stage(const SrGsu *g)
{
    EarlyObject *slot=&sf_camera_input.slot;
    unsigned n=sf_camera_word(g,0x132);
    unsigned cx=sf_camera_word(g,0x34), cy=sf_camera_word(g,0x36);
    if (!n || n>(0x7a2-0x5c2)/6 || n>EarlyPoints || cx>=224 ||
        cy>=192 || g->rombr>=0x60 || !g_sf_camera.objects)
        return false;

    /* A peek starts after the latched byte. Restrict the staging window
     * to a single half-bank and let the pager reject any absent page. */
    unsigned mask=g->rombr<64 ? 0x7fffu : 0xffffu;
    unsigned at=g->r[14]&mask, radius=EarlyIndices/2;
    SrGsu cursor=*g;
    unsigned length=0;
    /* Six attempts at most. First trim just the prefix so an absent
     * preceding page cannot hide a resident forward stream. Then halve
     * around the latch and finish with a short positive-only peek. */
    for (unsigned attempt=0;attempt<6;attempt++) {
        unsigned ahead=radius >> (attempt ? attempt-1 : 0);
        unsigned back=attempt==1 ? radius/2 : ahead;
        unsigned low=at>back ? at-back : 1;
        unsigned high=at+ahead;
        if (attempt==5) {
            low=at+1;
            high=low+radius/8;
        }
        if (high>mask+1) high=mask+1;
        if (high<=low) continue;
        cursor.r[14]=(g->r[14]&~mask)|(low-1);
        if (sr_gsu_peek_rom_stream(&cursor,slot->indices,high-low)) {
            length=high-low;
            break;
        }
    }
    if (!length) return false;

    /* Decode directly into owned storage to avoid a second, kilobyte-size
     * input buffer on the ARM9 stack. Use the portable wrap rule. */
    int16_t dx=(int16_t)sf_camera_word(g,0x26);
    int16_t dy=(int16_t)sf_camera_word(g,0x28);
    int16_t dz=(int16_t)sf_camera_word(g,0x2a);
    for (unsigned i=0;i<n;i++) {
        unsigned a=0x5c2+6*i;
        slot->p[i]=(EarlyPoint){
            early_sum16((int16_t)sf_camera_word(g,a),dx),
            early_sum16((int16_t)sf_camera_word(g,a+2),dy),
            early_sum16((int16_t)sf_camera_word(g,a+4),dz)
        };
    }
    sf_camera_input.bank=g->rombr;
    sf_camera_input.first=cursor.r[14]+1;
    sf_camera_input.cx=cx;
    sf_camera_input.cy=cy;
    slot->count=n;
    slot->length=length;
    slot->token=g_sf_camera.objects;
    return true;
}

static bool sf_camera_index(const SrGsu *g)
{
    const EarlyObject *slot=&sf_camera_input.slot;
    unsigned i=g->r[14]-sf_camera_input.first;
    if (!slot->token || g->rombr!=sf_camera_input.bank || i<6 ||
        i>=slot->length || g->r[9]!=0x7a2) return false;
    if (g->r[6]==0x982) {
        unsigned n=slot->indices[i-6];
        if (n<3 || n>EarlyCorners || n>slot->length-i) return false;
        sf_camera_input.token=slot->token;
        sf_camera_input.n=n;
        sf_camera_input.start=i;
        sf_camera_input.used=0;
        sf_camera_input.clipped=false;
    }
    unsigned j=sf_camera_input.used;
    if (sf_camera_input.token!=slot->token || j>=sf_camera_input.n ||
        g->r[6]!=0x982+4*j || i!=sf_camera_input.start+j ||
        g->r[12]!=sf_camera_input.n-j || slot->indices[i]!=g->romdr ||
        g->romdr>=slot->count) return false;
    unsigned a=0x7a2+6*g->romdr;
    sf_camera_input.index[j]=g->romdr;
    sf_camera_input.x[j]=sf_camera_word(g,a);
    sf_camera_input.y[j]=sf_camera_word(g,a+2);
    sf_camera_input.clipped |= sf_camera_word(g,a+4)!=0x1f00;
    sf_camera_input.used++;
    return true;
}

static void sf_camera_confirm(const SrGsu *g)
{
    uint32_t token=sf_camera_input.token;
    sf_camera_input.token=0;
    unsigned n=g->r[0]+2u;
    if (!token || n<3 || n>EarlyCorners || !g->ram || g->rambr ||
        g->ram_size!=32768 || g->scmr!=0x39 || g->scbr!=11 ||
        g->por!=2 || sf_camera_input.used!=sf_camera_input.n) {
        ++g_sf_camera.rejected;
        return;
    }
    if (sf_camera_input.clipped) {
        ++g_sf_camera.clipped;
        return;
    }
    bool unchanged=n==sf_camera_input.n;
    for (unsigned j=0;unchanged && j<n;j++) {
        unsigned x=sf_camera_word(g,0x982+4*j), y=sf_camera_word(g,0x984+4*j);
        unchanged=x<224 && y<192 && x==sf_camera_input.x[j] && y==sf_camera_input.y[j];
    }
    EarlyFace face;
    if (!early_confirm(&sf_camera_input.slot,token,unchanged,
                       sf_camera_input.start,sf_camera_input.index,n,g->colr,&face)) {
        ++g_sf_camera.rejected;
        return;
    }
    if (sf_camera_face(&face,sf_camera_input.cx,sf_camera_input.cy,256))
        ++g_sf_camera.accepted;
    else
        ++g_sf_camera.dropped;
}

static void sf_camera_observe(const SrGsu *g)
{
    switch (g->pc) {
    case 0x018a4b:
        ++g_sf_camera.objects;
        sf_camera_input.slot.token=0;
        sf_camera_input.token=0;
        if (g->ram && !g->rambr && g->ram_size==32768 && sf_camera_stage(g))
            ++g_sf_camera.staged;
        else
            ++g_sf_camera.unavailable;
        break;
    case 0x018d7e:
    case 0x018de4:
        ++g_sf_camera.indices;
        if (!g->ram || g->rambr || g->ram_size!=32768 || !sf_camera_index(g))
            sf_camera_input.token=0;
        break;
    case 0x01a681:
        ++g_sf_camera.faces;
        sf_camera_confirm(g);
        break;
    }
}
#endif
