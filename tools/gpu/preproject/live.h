/* Optional ARM9 geometry diagnostic. Include once in the game adapter.
 * Software still owns every guest-visible result, including pixel RAM. */
#ifndef PREPROJECT_LIVE_H
#define PREPROJECT_LIVE_H
#include "camera.h"

#if defined(SNESDS_GPU_COMPOSITE) || defined(SNESDS_RASTER_COMPOSITE) || \
    SNESDS_VIDEO_SW || SNESDS_VIDEO_DUAL_SCREEN || SNESDS_M7_CAPTURE
#error Hidden camera submission needs the single-screen 2D hardware renderer
#endif

extern u32 SnesDs_Clock(void);
volatile struct {
    u32 flushes, accepted, submitted, faces, triangles, peak_faces;
    u32 rejected, overflow, busy, truncated, errors;
    u32 ticks, peak_ticks, completed;
} g_sf_camera_gpu __attribute__((used, externally_visible));

enum { sfCameraLimit=128 };
_Static_assert(sizeof(EarlyFace)==50 && EarlyCorners==8, "recheck command and queue bounds");
static struct {
    EarlyFace faces[sfCameraLimit];
    unsigned count, triangles;
    int cx, cy, focal;
    bool enabled, lost, pending;
} sf_camera;

static inline bool sf_camera_face(const EarlyFace *face, int cx, int cy, int focal) {
    if (sf_camera.lost) return false;
    if (sf_camera.count==sfCameraLimit) {
        sf_camera.lost=true;
        ++g_sf_camera_gpu.overflow;
        return false;
    }
    if (!face || face->n<3 || face->n>EarlyCorners || !(face->ink&15u) ||
        cx<0 || cx>224 || cy<0 || cy>192 || focal<1 || focal>4096 ||
        (sf_camera.count && (cx!=sf_camera.cx || cy!=sf_camera.cy || focal!=sf_camera.focal)))
        goto reject;
    for (unsigned i=0; i<face->n; i++)
        if (face->p[i].z<=0) goto reject;
    sf_camera.cx=cx;
    sf_camera.cy=cy;
    sf_camera.focal=focal;
    sf_camera.faces[sf_camera.count++]=*face;
    sf_camera.triangles+=face->n-2;
    ++g_sf_camera_gpu.accepted;
    if (sf_camera.count>g_sf_camera_gpu.peak_faces) g_sf_camera_gpu.peak_faces=sf_camera.count;
    return true;
reject:
    ++g_sf_camera_gpu.rejected;
    return false;
}

/* Called on ARM9 after a completed picture, never from the IRQ. The
 * drawing registers are direct writes. No texture manager, DMA channel,
 * display registers, VRAM banks, timer setup or waits are needed. */
static inline void sf_camera_flush(void) {
    static const u16 palette[16]={
#define SF_TAG(i) RGB15((i),31-(i),(i))
        0,SF_TAG(1),SF_TAG(2),SF_TAG(3),SF_TAG(4),SF_TAG(5),SF_TAG(6),SF_TAG(7),
        SF_TAG(8),SF_TAG(9),SF_TAG(10),SF_TAG(11),SF_TAG(12),SF_TAG(13),SF_TAG(14),SF_TAG(15)
#undef SF_TAG
    };
    unsigned n=sf_camera.count, triangles=sf_camera.triangles;
    bool lost=sf_camera.lost;
    sf_camera.count=sf_camera.triangles=0;
    sf_camera.lost=false;
    ++g_sf_camera_gpu.flushes;
    if ((!n && !sf_camera.pending) || lost) return;
    if (REG_DISPCNT & ENABLE_3D) {
        ++g_sf_camera_gpu.busy;
        return;
    }
    if (!sf_camera.enabled) {
        powerOn(POWER_MATRIX | POWER_3D_CORE);
        sf_camera.enabled=true;
    }
    u32 status=GFX_STATUS;
    if ((status & (GFX_STATUS_BUSY | GFX_STATUS_TEST_BUSY | GFX_STATUS_MATRIX_STACK_BUSY |
                   (511u<<16))) || GFX_POLYGON_RAM_USAGE || GFX_VERTEX_RAM_USAGE) {
        ++g_sf_camera_gpu.busy;
        return;
    }
    enum { errors=GL_COLOR_UNDERFLOW | GL_POLY_OVERFLOW };
    if ((status & GFX_STATUS_MATRIX_STACK_ERROR) || (GFX_CONTROL & errors)) {
        ++g_sf_camera_gpu.errors;
        GFX_CONTROL=errors;
    } else if (sf_camera.pending) {
        ++g_sf_camera_gpu.completed;
    }
    sf_camera.pending=false;
    if (!n) return;
    u32 start=SnesDs_Clock();
    GFX_CONTROL=0;
    GFX_CLEAR_COLOR=0;
    GFX_CLEAR_DEPTH=0x7fff;
    glViewport(0,0,255,191);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    GFX_TEX_FORMAT=0;
    Camera camera=perspective(16+sf_camera.cx,sf_camera.cy,sf_camera.focal);
    unsigned sent=submit_camera(&camera,sf_camera.faces,n,palette,true);
    /* Even an incomplete hidden list must leave the command queue
     * swap-ready. Count it separately and never retry or display it. */
    glFlush(GL_TRANS_MANUALSORT);
    u32 ticks=SnesDs_Clock()-start;
    g_sf_camera_gpu.ticks+=ticks;
    if (ticks>g_sf_camera_gpu.peak_ticks) g_sf_camera_gpu.peak_ticks=ticks;
    if (sent!=n) {
        ++g_sf_camera_gpu.truncated;
        return;
    }
    sf_camera.pending=true;
    ++g_sf_camera_gpu.submitted;
    g_sf_camera_gpu.faces+=n;
    g_sf_camera_gpu.triangles+=triangles;
}
#endif
