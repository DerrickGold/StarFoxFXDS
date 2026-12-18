/* Host-only. Mark the existing polygon entry and its LOOP/PLOT
 * separately. Decline both offers, so all reference pixels come from
 * the generated instructions. Keep faces and rows across grant breaks. */
enum { max_frames = 400, max_faces = 131072, max_rows = 524288 };
typedef struct { unsigned x,y; } CapturePoint;
typedef struct { unsigned n,ink; CapturePoint p[8]; } CaptureFace;
typedef struct { unsigned x,y,n,ink; } CaptureRow;
typedef struct { unsigned tick, f0, nf, r0, nr; } CapturePacket;
static CaptureFace captured[max_faces];
static CaptureRow runs[max_rows];
static CapturePacket packets[max_frames];
static unsigned nf,nr,np,start_f,start_r,triangles,fan_first,fan_last,remaining;
static unsigned plots, inked, checker, flat_faces, collapsed, peak, peak_faces;
static void fan_fail(const char *reason) {
    fprintf(stderr, "Fan capture failed at tick %d, %u faces, %u rows, %s\n", (int)tick,nf,nr,reason);
    exit(1);
}
static bool fan_active(void) { return (unsigned)tick>fan_first && (unsigned)tick<=fan_last; }

static unsigned draw_span(void *context, SrGsu *g, unsigned budget) {
    (void)context; (void)budget;
    if (!fan_active()) return 0;
    if (g->scmr!=0x39 || g->por!=2 || g->scbr!=11 || g->rambr || g->ram_size!=32768)
        fan_fail("unexpected drawing mode");
    if (g->pc == 0x01a681) {
        unsigned n=g->r[0]+2u;
        if (remaining || n<3 || n>8 || nf==max_faces) fan_fail("vertex count or unfinished row");
        CaptureFace *f=&captured[nf++];
        f->n=n; f->ink=g->colr;
        for(unsigned j=0;j<n;j++) {
            const uint8_t *v=g->ram+0x982+4*j;
            if (v[0]>=224 || v[2]>=192) fan_fail("vertex outside the layer");
            f->p[j]=(CapturePoint){v[0],v[2]};
        }
        if (f->ink&15u) {
            triangles+=n-2;
            if ((f->ink>>4)!=(f->ink&15)) ++checker;
            else ++flat_faces;
            for (unsigned j=2; j<n; ++j) {
                int ax=f->p[0].x, ay=f->p[0].y;
                int bx=f->p[j-1].x, by=f->p[j-1].y;
                int cx=f->p[j].x, cy=f->p[j].y;
                collapsed+=(bx-ax)*(cy-ay)==(cx-ax)*(by-ay);
            }
        }
    } else if (g->pc == 0x01a75c) {
        unsigned x=g->r[1], y=g->r[2], n=g->r[12];
        if (nf==start_f || x>=224 || y>=192 || !n || n>224-x || captured[nf-1].ink!=g->colr)
            fan_fail("plot outside recorded polygon");
        if (!remaining) {
            if (nr==max_rows) fan_fail("row capacity");
            runs[nr++]=(CaptureRow){x,y,n,g->colr};
            remaining=n;
        }
        CaptureRow row=runs[nr-1];
        if (row.x+row.n-n!=x || row.y!=y || row.ink!=g->colr || remaining!=n)
            fan_fail("nonconsecutive PLOT");
        --remaining;
        ++plots;
        inked+=(g->colr&15u)!=0;
    } else fan_fail("unexpected offer");
    return 0;
}

static void fan_boundary(void) {
#ifdef SF_FAN_DEPENDENCIES
    dependency_boundary();
#endif
    if (!fan_active() || g_ram[0]!=6) return;
    if (np==max_frames || remaining || nf==start_f || nr==start_r || triangles>2048)
        fan_fail("picture shape, capacity or incomplete row");
    packets[np++]=(CapturePacket){(unsigned)tick,start_f,nf-start_f,start_r,nr-start_r};
    if (nf-start_f>peak_faces) peak_faces=nf-start_f;
    if (triangles>peak) peak=triangles;
    triangles=0; start_f=nf; start_r=nr;
}

static void span_report(void) {
    if (!np || packets[np-1].tick!=fan_last || start_f!=nf || start_r!=nr)
        fan_fail("incomplete window");
    const char *path=getenv("SF_SCENE_HEADER");
    FILE *out=path ? fopen(path,"w") : NULL;
    if (!out) fan_fail("output path");
    fprintf(out,"enum { frames=%u, faces=%u, rows=%u };\nstatic const Packet packets[frames]={\n",np,nf,nr);
    for (unsigned i=0;i<np;i++) {
        CapturePacket p=packets[i];
        fprintf(out,"{%u,%u,%u,%u,%u},\n",p.tick,p.f0,p.nf,p.r0,p.nr);
    }
    fputs("};\nstatic const Face scene[faces]={\n",out);
    for (unsigned i=0;i<nf;i++) {
        CaptureFace f=captured[i];
        fprintf(out,"{%u,%u,{",f.n,f.ink);
        for (unsigned j=0;j<f.n;j++) fprintf(out,"{%u,%u},",f.p[j].x,f.p[j].y);
        fputs("}},\n",out);
    }
    fputs("};\nstatic const Row spans[rows]={\n",out);
    for (unsigned i=0;i<nr;i++) {
        CaptureRow r=runs[i];
        fprintf(out,"{%u,%u,%u,%u},\n",r.x,r.y,r.n,r.ink);
    }
    fputs("};\n",out);
    if (ferror(out) || fclose(out)) fan_fail("writing fixture");
    fprintf(stderr,"%u pictures, %u faces (%u checker, %u flat, %u transparent), %u rows, %u PLOT (%u inked)\n",np,nf,checker,flat_faces,nf-checker-flat_faces,nr,plots,inked);
    fprintf(stderr,"Peak %u faces and %u triangles, %u degenerate fan triangles across all pictures\n",peak_faces,peak,collapsed);
}
