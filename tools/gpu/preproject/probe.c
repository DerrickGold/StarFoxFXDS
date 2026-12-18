/* This image has no game code or ROM. Record geometry submission time,
 * validate the projection transform independently with position tests and
 * compare two captured LCD images on every picture. */
#include <nds.h>
#include <nds/arm9/postest.h>
#include "camera.h"

typedef struct { s16 x,y,z; u8 px,py; } Vertex;
typedef struct { u8 n,ink; Vertex p[8]; } Face;
typedef struct { u16 tick, f0, nf; } Packet;
#include "early-scene.h"

enum { width=224, margin=16, height=192, capacity=512 };
enum {
    BadPacket=1, BadColor=2, Late=4, Incomplete=8, Stale=16,
    BadMatrix=32, OrderMismatch=64, gfxErrors=GL_COLOR_UNDERFLOW | GL_POLY_OVERFLOW
};
typedef struct {
    u32 tick, submitted, triangles, points, matched, within_one, max_error;
    u32 xy_send, xy_idle, xy_poly, xyz_send, xyz_idle, xyz_poly;
    u32 covered, drawn, missing, extra, recolored, spilled, errors;
} Result;
volatile struct {
    u32 done, bus, frames, completed, errors;
    Result row[frame_count];
} g_projection;
_Static_assert(sizeof(Result)==20*4 && sizeof g_projection==20+80*frame_count,
               "Unexpected ARM9 report layout");

typedef struct { u8 x,y; } ScreenPoint;
typedef struct { u8 n,ink; ScreenPoint p[8]; } ScreenFace;
static _Alignas(32) CameraFace early[capacity];
static _Alignas(32) ScreenFace late[capacity];
static u16 palette[16];
static u8 reference[height][width];
static Camera camera;

static u32 now(void) {
    u32 hi,lo;
    do {
        hi=TIMER1_DATA;
        lo=TIMER0_DATA;
    } while (hi!=TIMER1_DATA);
    return hi*65536u+lo;
}

/* Stage two separate, compact payloads. Both fixture validation and the
 * independent coordinate check stay outside either timed interval. */
static bool prepare(const Packet *p, Result *r) {
    if (p->nf>capacity || p->f0>face_count || p->nf>face_count-p->f0)
        return false;
    for (unsigned i=0; i<p->nf; i++) {
        const Face *f=&faces[p->f0+i];
        if (f->n<3 || f->n>8) return false;
        CameraFace *c=&early[i];
        late[i].ink=f->ink;
        late[i].n=f->n;
        c->ink=f->ink;
        c->n=f->n;
        for (unsigned j=0; j<f->n; j++) {
            Vertex v=f->p[j];
            if (v.z<=0 || v.px>=width || v.py>=height) return false;
            c->p[j]=(CameraPoint){v.x,v.y,v.z};
            late[i].p[j]=(ScreenPoint){v.px,v.py};
        }
        if (f->ink&15u) {
            r->submitted++;
            r->points+=f->n;
            r->triangles+=f->n-2;
        }
    }
    /* Leave a quad for the list marker and room for additional clipped
     * vertices. Hardware counters still check the actual list. */
    return r->triangles <= (6144-4)/6;
}

/* POS_TEST returns homogeneous clip space. Reproduce the DS viewport's
 * final integer truncation here only for validation. Capture below tests
 * the rasterizer independently. */
static void check_points(const Packet *p, Result *r) {
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&camera.clip);
    while (GFX_BUSY) {}
    for (unsigned i=0; i<p->nf; i++) {
        const CameraFace *c=&early[i];
        if (!(c->ink&15u)) continue;
        for (unsigned j=0; j<c->n; j++) {
            CameraPoint v=c->p[j];
            PosTest(v.x,v.y,v.z);
            int x=PosTestXresult(), y=PosTestYresult(), w=PosTestWresult();
            if (x!=3*(focal*v.x+(center_x+margin-128)*v.z) ||
                y!=4*((96-center_y)*v.z-focal*v.y) || w!=384*v.z) {
                r->errors|=BadMatrix;
                return;
            }
            /* All three matrix outputs are integral multiples of 3 or 4.
             * The hardware shifts numerators and denominator by one at
             * large W before dividing. */
            unsigned shift=w>65535;
            int sx=(int)(((s64)((x+w)>>shift)*256)/(2*(w>>shift)))-margin;
            int sy=(int)(((s64)((w-y)>>shift)*192)/(2*(w>>shift)));
            Vertex ref=faces[p->f0+i].p[j];
            int dx=sx-ref.px, dy=sy-ref.py;
            unsigned ex=dx<0?-dx:dx, ey=dy<0?-dy:dy;
            unsigned error=ex>ey?ex:ey;
            r->matched+=error==0;
            r->within_one+=error<=1;
            if (error>r->max_error) r->max_error=error;
        }
    }
}

static inline void send_xy(ScreenPoint p, int depth) {
    int v=43*p.y-((171*p.y)>>9);
    glVertex3v16(-4096+(margin+p.x)*32,4096-v,depth);
}

/* Late control. X,Y are the original projected coordinates, with the
 * same flat palette and fan triangulation as the earlier probe. */
static void draw_xy(unsigned count, bool manual) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    unsigned last=0;
    if (!manual) {
        glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(31));
        glBegin(GL_TRIANGLES);
    }
    for (unsigned i=0; i<count; i++) {
        const ScreenFace *f=&late[i];
        unsigned ink=f->ink & 15u;
        if (!ink) continue;
        if (manual) select_ink(ink,&last,palette);
        else glColor(palette[ink]);
        int depth=manual ? 0 : 2048-2*(int)i;
        for (unsigned j=2; j<f->n; j++) {
            send_xy(f->p[0],depth);
            send_xy(f->p[j-1],depth);
            send_xy(f->p[j],depth);
        }
    }
    if (!manual || last) glEnd();
}

static void stamp(u16 marker) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(31));
    glColor(marker);
    glBegin(GL_QUADS);
    glVertex3v16(-4096,4096,-3072);
    glVertex2v16(-3840,4096);
    glVertex2v16(-3840,3840);
    glVertex2v16(-4096,3840);
    glEnd();
}

enum Method { ByDepth, ByInk, Project };

static void compare(Result *r, enum Method mode) {
    for (unsigned y=0; y<height; ++y) {
        const volatile u16 *line=VRAM_A+y*256;
        for (unsigned x=0; x<256; x++) {
            unsigned px=line[x] & 0x7fff;
            if (x<margin || x>=margin+width) {
                if (px && !(x<8 && y<6)) {
                    if (mode==Project) ++r->spilled;
                    else r->errors|=OrderMismatch;
                }
                continue;
            }
            unsigned col=px & 31;
            if (col>=16 || palette[col]!=px) r->errors|=BadColor;
            if (mode==ByDepth) {
                reference[y][x-margin]=col;
                r->covered+=col!=0;
            } else if (mode==ByInk) {
                if (reference[y][x-margin]!=col) r->errors|=OrderMismatch;
            } else {
                unsigned ref=reference[y][x-margin];
                r->drawn+=col!=0;
                r->missing+=ref && !col;
                r->extra+=!ref && col;
                r->recolored+=ref && col && col!=ref;
            }
        }
    }
}

static void sample(const Packet *p, Result *r, enum Method mode, unsigned id) {
    u16 marker=RGB15(16+(id>>10),id&31,(id>>5)&31);
    volatile u16 *mark=VRAM_A+3*256+4;
    *mark=0;
    GFX_CONTROL|=gfxErrors;
    /* Start both submissions with cold vertex arrays. */
    if (p->nf) {
        void *data=mode==Project ? (void *)early : (void *)late;
        size_t bytes=p->nf*(mode==Project ? sizeof *early : sizeof *late);
        DC_FlushRange(data,bytes);
        DC_InvalidateRange(data,bytes);
    }
    swiWaitForVBlank();
    while (REG_VCOUNT>=192) {}
    u32 start=now();
    if (mode==Project) draw_camera(&camera,early,p->nf,palette);
    else draw_xy(p->nf, mode==ByInk);
    u32 sent=now();
    while (GFX_BUSY) {}
    u32 idle=now();
    u32 n=GFX_POLYGON_RAM_USAGE;
    if (mode==Project) { r->xyz_send=sent-start; r->xyz_idle=idle-start; r->xyz_poly=n; }
    else if (mode==ByDepth) { r->xy_send=sent-start; r->xy_idle=idle-start; r->xy_poly=n; }
    stamp(marker);
    while (GFX_BUSY) {}
    if (REG_VCOUNT>=192 || now()-start>=BUS_CLOCK/60u) r->errors|=Late;
    glFlush(GL_TRANS_MANUALSORT);
    swiWaitForVBlank();
    REG_DISPCAPCNT=DCAP_ENABLE | DCAP_SIZE(DCAP_SIZE_256x192) |
        DCAP_MODE(DCAP_MODE_A) | DCAP_SRC_A(DCAP_SRC_A_3DONLY) | DCAP_BANK(DCAP_BANK_VRAM_A);
    swiWaitForVBlank();
    r->errors|=GFX_CONTROL & gfxErrors;
    if (REG_DISPCAPCNT & DCAP_ENABLE) {
        REG_DISPCAPCNT=0;
        r->errors|=Incomplete;
        return;
    }
    if ((*mark&0x7fff)!=marker) {
        r->errors|=Stale;
        return;
    }
    compare(r,mode);
}

int main(void) {
    videoSetMode(MODE_0_3D);
    vramSetBankA(VRAM_A_LCD);
    if (!glInit()) return 1;
    glViewport(0,0,255,191);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0,0,0,0);
    glClearDepth(0x7fff);
    glDisable(GL_ANTIALIAS | GL_TEXTURE_2D | GL_BLEND);
    GFX_TEX_FORMAT=0;
    TIMER0_DATA=TIMER1_DATA=0;
    TIMER1_CR=TIMER_ENABLE|TIMER_CASCADE;
    TIMER0_CR=TIMER_ENABLE|TIMER_DIV_1;
    g_projection.bus=BUS_CLOCK;
    g_projection.frames=frame_count;
    for (unsigned i=1; i<16; i++) palette[i]=RGB15(i,31-i,i);
    camera=perspective(margin+center_x,center_y,focal);
    unsigned cursor=0;
    for (unsigned i=0; i<frame_count; i++) {
        const Packet *p=&packets[i];
        Result r={.tick=p->tick};
        if (cursor!=p->f0 || !prepare(p,&r)) r.errors|=BadPacket;
        if (!r.errors) check_points(p,&r);
        if (!r.errors) sample(p,&r,ByDepth,3*i+1);
        if (!r.errors) sample(p,&r,ByInk,3*i+2);
        if (!r.errors) sample(p,&r,Project,3*i+3);
        g_projection.row[i]=r;
        g_projection.errors|=r.errors;
        if (r.errors) break;
        g_projection.completed++;
        cursor+=p->nf;
    }
    if (cursor!=face_count) g_projection.errors|=BadPacket;
    DC_FlushAll();
    g_projection.done=1;
    DC_FlushAll();
    while (1) swiWaitForVBlank();
}
