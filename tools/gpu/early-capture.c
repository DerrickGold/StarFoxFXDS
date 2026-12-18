/* Host-only observation. Every offer declines without an observable bus
 * operation. A private camera-space packet is ready at each unchanged
 * visible face. The original program supplies all guest state and pixels. */
#define SF_CORNERIA 1
#define SF_FAN_CHECK 1
#define SF_SPAN_CHECK 1
#define SnesDs_Run host_run
#define sr_gsu_set_region_hook capture_install
#include "../host/main.c"
#undef SnesDs_Run
#undef sr_gsu_set_region_hook
#include "early-geometry.h"

extern void sr_gsu_set_region_hook(SrGsu *, SrGsuRegionHook, void *);
static FILE *logfile;
static unsigned face_plots[max_faces], face_rows[max_faces];
static int16_t scalar(const SrGsu *g, unsigned a) {
    if (a+1>=g->ram_size) fan_fail("vertex overflow");
    return (int16_t)(g->ram[a]|(g->ram[a+1]<<8));
}
static EarlyPoint position(const SrGsu *g, unsigned a) {
    return (EarlyPoint){scalar(g,a),scalar(g,a+2),scalar(g,a+4)};
}
static EarlyObject object;
static uint32_t generation;
static unsigned bank, first;
static struct {
    uint32_t token;
    unsigned start, n, used;
    uint8_t observed[EarlyCorners];
    int16_t px[EarlyCorners], py[EarlyCorners];
    bool clipped;
} gather;

/* Test whether all later index arrays can be captured before projection.
 * This experiment looks within one KiB around R14, bounded by the bank
 * seam. Each potential header must describe a bounded run of valid indices.
 * Visibility, lighting and order still come from the guest. */
enum { header_size=6 };
static void stage(const SrGsu *g) {
    int n=scalar(g,0x132);
    EarlyPoint points[80];
    if (n<1 || n>80 || gather.used!=gather.n) fan_fail("object layout");
    EarlyPoint offset=position(g,0x26);
    for (int i=0;i<n;i++) points[i]=position(g,0x5c2+6*i);

    SrGsu cursor=*g;
    unsigned mask=g->rombr<64 ? 0x7fffu : 0xffffu;
    unsigned at=g->r[14]&mask;
    unsigned radius=EarlyIndices/2;
    unsigned low=at>radius ? at-radius : 1;
    unsigned high=at+radius>mask ? mask+1 : at+radius;
    cursor.r[14]=(g->r[14]&~mask)|(low-1);
    bank=g->rombr;
    first=cursor.r[14]+1;
    uint8_t bytes[EarlyIndices];
    if (!sr_gsu_peek_rom_stream(&cursor,bytes,high-low))
        fan_fail("no side-effect-free ROM view");
    if (!early_stage(&object,++generation,points,n,offset,bytes,high-low))
        fan_fail("stage capacity");
    unsigned candidates=0;
    for (unsigned i=header_size;i<object.length;i++) {
        unsigned m=object.indices[i-header_size];
        if (m<1 || m>EarlyCorners || m>object.length-i) continue;
        unsigned j=0;
        while (j<m && object.indices[i+j]<object.count) j++;
        if (j==m) candidates++;
    }
    fprintf(logfile,"a %d %llu %u %u %u %u %u\n",tick,
            (unsigned long long)g->instructions,g->rombr,g->r[14],
            g->romdr,(uint16_t)scalar(g,0x18),candidates);
    fprintf(logfile,"o %d %d %d %d %d %d %d\n",tick,n,offset.x,offset.y,
            offset.z,scalar(g,0x34),scalar(g,0x36));
    for (int i=0;i<n;i++)
        fprintf(logfile,"v %d %d %d\n",points[i].x,points[i].y,points[i].z);
}

static void select_index(const SrGsu *g) {
    unsigned i=g->r[14]-first;
    if (bank!=g->rombr || i<header_size || i>=object.length)
        fan_fail("index outside early ROM capture");
    if (g->r[6]==0x982) {
        if (gather.n!=gather.used) fan_fail("unfinished gather");
        gather.token=object.token;
        gather.n=object.indices[i-header_size];
        gather.start=i;
        gather.clipped=false;
        gather.used=0;
    }
    unsigned j=gather.used;
    unsigned index=object.indices[i];
    if (gather.n>EarlyCorners || j>=gather.n || i!=gather.start+j ||
        g->r[12]!=gather.n-j || index!=g->romdr || index>=object.count)
        fan_fail("early candidate mismatch");
    unsigned a=g->r[9]+6*index;
    gather.observed[j]=g->romdr;
    gather.px[j]=scalar(g,a);
    gather.py[j]=scalar(g,a+2);
    gather.clipped |= scalar(g,a+4)!=0x1f00;
    gather.used++;
    fprintf(logfile,"i %u %u %u %u %d %d %d\n",g->r[6],g->r[12],
            g->r[9],index,gather.px[j],gather.py[j],scalar(g,a+4));
}

static void confirm(const SrGsu *g) {
    unsigned n=g->r[0]+2u;
    if (n<3 || n>EarlyCorners || gather.n!=gather.used)
        fan_fail("invalid face");
    bool unchanged=!gather.clipped && n==gather.n;
    fprintf(logfile,"f %d %u %u",tick,n,g->colr);
    for (unsigned j=0;j<n;j++) {
        int x=scalar(g,0x982+4*j), y=scalar(g,0x984+4*j);
        fprintf(logfile," %d %d",x,y);
        unchanged=unchanged && x==gather.px[j] && y==gather.py[j];
    }
    fputc('\n',logfile);

    EarlyFace face;
    if (!early_confirm(&object,gather.token,unchanged,gather.start,
                       gather.observed,n,g->colr,&face)) {
        if (!gather.clipped) fan_fail("unexpected fallback");
        fputs("e 0\n",logfile);
    } else {
        fprintf(logfile,"e %u %u",face.n,face.ink);
        for (unsigned j=0;j<face.n;j++)
            fprintf(logfile," %d %d %d",face.p[j].x,face.p[j].y,face.p[j].z);
        fputc('\n',logfile);
    }
    gather.token=0;
}

static unsigned capture_offer(void *context, SrGsu *g, unsigned budget) {
    if (!fan_active()) return 0;
    if (g->rambr || g->ram_size!=32768) fan_fail("RAM layout");
    if (g->pc==0x018a4b) {
        stage(g);
        return 0;
    }
    if (g->pc==0x018b57 || g->pc==0x018de4 || g->pc==0x018d7e || g->pc==0x01a681) {
        char type=g->pc==0x018b57 ? 'b' : g->pc==0x01a681 ? 'd' : 'c';
        fprintf(logfile,"%c %d %llu %u %u %u %u\n",type,tick,
                (unsigned long long)g->instructions,g->rombr,g->r[14],
                g->romdr,(uint16_t)scalar(g,0x138));
        if (type=='b') return 0;
        if (type=='c') { select_index(g); return 0; }
        confirm(g);
    }
    unsigned rows=nr;
    unsigned used=draw_span(context,g,budget);
    if (g->pc==0x01a75c) {
        face_plots[nf-1]++;
        face_rows[nf-1]+=nr-rows;
    }
    return used;
}

void capture_install(SrGsu *g, SrGsuRegionHook hook, void *context) {
    if (hook!=draw_span) abort();
    sr_gsu_set_region_hook(g,capture_offer,context);
}
int SnesDs_Run(const SnesDsGame *game) {
    const char *path=getenv("SF_EARLY_CAPTURE");
    if (!path || !(logfile=fopen(path,"w"))) return 1;
    int rc=host_run(game);
    if (!rc) {
        for (unsigned i=0;i<nf;i++)
            fprintf(logfile,"s %u %u %u\n",i,face_plots[i],face_rows[i]);
        for (unsigned i=0;i<np;i++)
            fprintf(logfile,"p %u %u %u\n",packets[i].tick,packets[i].f0,packets[i].nf);
    }
    if (ferror(logfile) || fclose(logfile)) return 1;
    return rc;
}
