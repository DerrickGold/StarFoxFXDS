/* Portable two-phase display experiment. The caller owns one slot per
 * in-flight object. Only immutable copies and a caller-issued generation
 * token survive the boundary. No reader, scheduler, or drawing callbacks. */
#ifndef EARLY_GEOMETRY_H
#define EARLY_GEOMETRY_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { EarlyPoints=256, EarlyIndices=1024, EarlyCorners=8 };
typedef struct { int16_t x,y,z; } EarlyPoint;
typedef struct {
    uint8_t n, ink;
    EarlyPoint p[EarlyCorners];
} EarlyFace;
typedef struct {
    uint32_t token;
    unsigned count, length;
    EarlyPoint p[EarlyPoints];
    uint8_t indices[EarlyIndices];
} EarlyObject;

static inline int16_t early_sum16(int16_t a, int16_t b) {
    uint16_t sum=(uint16_t)((int32_t)a+b);
    return sum<=INT16_MAX ? (int16_t)sum : (int16_t)((int32_t)sum-65536);
}

/* Input records are transformed, untranslated signed coordinates. Addition
 * wraps in 16 bits. Both input buffers must be disjoint from the slot.
 * A failed capture invalidates the previous generation. */
static inline bool early_stage(EarlyObject *slot, uint32_t token,
        const EarlyPoint *input, unsigned count, EarlyPoint offset,
        const uint8_t *indices, unsigned length) {
    if (!slot) return false;
    slot->token=0;
    if (!token || !input || !count || count>EarlyPoints ||
        !indices || !length || length>EarlyIndices) return false;
    for (unsigned i=0;i<count;i++)
        slot->p[i]=(EarlyPoint){early_sum16(input[i].x,offset.x),
                               early_sum16(input[i].y,offset.y),
                               early_sum16(input[i].z,offset.z)};
    memcpy(slot->indices,indices,length);
    slot->count=count;
    slot->length=length;
    slot->token=token;
    return true;
}

/* Only the caller knows when the guest has accepted a primitive, selected
 * its material and proved its vertex order unchanged. Compare the observed
 * indices but source the face from the early snapshot. Failed confirmations
 * leave the destination untouched. The caller retains its software path. */
static inline bool early_confirm(const EarlyObject *slot, uint32_t token,
        bool unchanged, unsigned first, const uint8_t *observed, unsigned n,
        uint8_t ink, EarlyFace *out) {
    if (!unchanged || !slot || !token || token!=slot->token || !observed ||
        !out || n<3 || n>EarlyCorners || first>slot->length ||
        n>slot->length-first) return false;
    EarlyFace face={.n=(uint8_t)n,.ink=ink};
    for (unsigned j=0;j<n;j++) {
        unsigned i=slot->indices[first+j];
        if (i>=slot->count || i!=observed[j] || slot->p[i].z<=0)
            return false;
        face.p[j]=slot->p[i];
    }
    *out=face;
    return true;
}
#endif
