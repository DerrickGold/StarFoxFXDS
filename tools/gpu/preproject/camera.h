/* Perspective-only submission experiment. The early path accepts signed
 * camera coordinates, a camera and ink. No screen coordinates are available
 * to it. Geometry order, face selection and lighting remain upstream. */
#ifndef PREPROJECT_CAMERA_H
#define PREPROJECT_CAMERA_H
#include <nds.h>

#include "../early-geometry.h"
typedef EarlyPoint CameraPoint;
typedef EarlyFace CameraFace;

typedef struct {
    m4x4 clip;
} Camera;

/* For 256x192, screen distances from the center scale by 128 and 96.
 * A homogeneous multiplier of 384 keeps both axes integral (LCM).
 * Eye space uses positive Y down and positive Z in front. Use a constant
 * clip depth to preserve paint order independently of perspective W. */
static inline Camera perspective(int x, int y, int focal_length) {
    return (Camera){
        .clip = {{
            3 * focal_length * 4096, 0, 0, 0,
            0, -4 * focal_length * 4096, 0, 0,
            3 * (x - 128) * 4096, 4 * (96 - y) * 4096, 0, 384 * 4096,
            0, 0, 0, 0,
        }},
    };
}

static inline void send_point(CameraPoint p) {
    glVertex3v16(p.x, p.y, p.z);
}

/* With blending off, a repeated write of the same ink leaves the same
 * color. Give each flat color one ID so six-bit ID reuse cannot suppress a
 * different color. This assumption would fail for textured faces. */
static inline void select_ink(unsigned ink, unsigned *last, const u16 *palette) {
    if (ink==*last) return;
    if (*last) glEnd();
    glPolyFmt(POLY_CULL_NONE | POLY_ALPHA(30) | POLY_ID(ink));
    glColor(palette[ink]);
    glBegin(GL_TRIANGLES);
    *last=ink;
}

static inline unsigned submit_camera(const Camera *camera, const CameraFace *faces,
                                     unsigned count, const u16 *palette, bool nonblocking) {
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&camera->clip);
    unsigned i, last=0;
    for (i=0; i<count; i++) {
        const CameraFace *f=&faces[i];
        unsigned ink=f->ink & 15u;
        if (!ink) continue;
        /* The live diagnostic is the sole FIFO producer. Leave room
         * for END + POLY_FMT + COLOR + BEGIN, up to 36 vertex words,
         * the last END, and SWAP_BUFFERS, even if the engine stops. */
        if (nonblocking && ((GFX_STATUS >> 16) & 511u)>208u) break;
        select_ink(ink,&last,palette);
        for (unsigned j=2; j<f->n; j++) {
            send_point(f->p[0]);
            send_point(f->p[j-1]);
            send_point(f->p[j]);
        }
    }
    if (last) glEnd();
    return i;
}

static inline void draw_camera(const Camera *camera, const CameraFace *faces, unsigned count,
                               const u16 *palette) {
    (void)submit_camera(camera,faces,count,palette,false);
}
#endif
