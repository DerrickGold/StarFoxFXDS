/* GLIDE=1: pictures between the game's own. The game moves everything once
 * per picture, 13 to 18 times a second, so a faster picture rate through its
 * own loop would be a faster game. Instead the DS draws the same scene again
 * at every refresh, with each object part of the way from where the last
 * picture had it. The game's pace, its input and its objects do not change.
 *
 * An object is found again by its address in work RAM and its shape: 94 to 96
 * of 100 are in both scenes. What stands still in the world, the ground dots,
 * the stars and an object that just came into view, moves as the camera does
 * between the two. The stars go by the camera they were placed with, which is
 * another one in the intro. Billboards and scaled texts move and grow on the picture.
 * The faces of a burst shape fly as far as their object says. A spark comes
 * with its last step, so it needs no match. The marker lines and the status
 * bars take the new picture's place at once.
 *
 * The new picture is reached when the next is due, so things show about one
 * picture late.
 *
 * This header has no DS code, so that the host can check it. */
#ifndef STARFOXDS_GLIDE_H
#define STARFOXDS_GLIDE_H
#include "gpu3d.h"

enum { SF_GLIDE_OFF, SF_GLIDE_BLEND, SF_GLIDE_MODES };
enum { SF_GLIDE_WHOLE = 4096, SF_GLIDE_NEW = 255 };
enum { SF_GLIDE_THINGS, SF_GLIDE_STARS, SF_GLIDE_WORLDS };
/* A larger step between two pictures is another place, not a move: world
 * units for the camera, half units or 1/256 pixels for an object, 1/256 of
 * the distance byte for a burst. */
enum { SF_GLIDE_CAMERA = 400, SF_GLIDE_STEP = 2000, SF_GLIDE_PIXELS = 48 * 256, SF_GLIDE_BURST = 64 * 256 };

/* point * C / 32768 + t, in an object's half units. */
typedef struct { int32_t C[9], t[3]; } SfMotion;

/* A scene handed over at its flip, with what the hardware showed then. */
typedef struct SfShow {
    const G3Scene *scene;
    const struct SfShow *before;  /* the scene shown before it, or NULL */
    /* What stands still: from this camera to the one before. The same for the
     * stars, from their camera. */
    SfMotion back[SF_GLIDE_WORLDS];
    uint8_t link[G3_MAX_OBJECTS];  /* its record in that scene, or SF_GLIDE_NEW */
    uint16_t cgram[16];
    int hofs, vofs;
    uint32_t sheets;
} SfShow;

typedef struct {
    const SfShow *show;
    /* Where this picture's move to the scene starts, and where it is now. */
    G3Object from[G3_MAX_OBJECTS], now[G3_MAX_OBJECTS];
    SfMotion world_from[SF_GLIDE_WORLDS], world_now[SF_GLIDE_WORLDS];
    /* How far the sparks were behind the scene at the start and are now, in
     * their last steps: one, and what the move before had left. */
    int lag, behind;
    /* Refreshes since the flip, and between the last four flips. */
    unsigned age;
    uint8_t took[4], at;
    int part, step;
    bool done;  /* the end of the move is on its way to the screen */
} SfGlide;

static const SfMotion sf_glide_still = {{32768, 0, 0, 0, 32768, 0, 0, 0, 32768}, {0, 0, 0}};

static inline int32_t sf_glide_row(const int32_t v[3], const int32_t *column)
{
    return (int32_t)(((int64_t)v[0] * column[0] + (int64_t)v[1] * column[3] + (int64_t)v[2] * column[6]) >> 15);
}

static inline int16_t sf_glide_cut(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

/* a, then b. */
static SfMotion sf_glide_chain(const SfMotion *a, const SfMotion *b)
{
    SfMotion out;
    for (unsigned k = 0; k < 3; ++k) {
        for (unsigned i = 0; i < 3; ++i) out.C[3 * i + k] = sf_glide_row(&a->C[3 * i], &b->C[k]);
        out.t[k] = sf_glide_row(a->t, &b->C[k]) + b->t[k];
    }
    return out;
}

static void sf_glide_move(G3Object *o, const SfMotion *m)
{
    const G3Object a = *o;
    for (unsigned i = 0; i < 3; ++i) {
        const int32_t row[3] = {a.C[3 * i], a.C[3 * i + 1], a.C[3 * i + 2]};
        for (unsigned k = 0; k < 3; ++k) o->C[3 * i + k] = sf_glide_cut(sf_glide_row(row, &m->C[k]));
    }
    for (unsigned k = 0; k < 3; ++k) o->t[k] = sf_glide_row(a.t, &m->C[k]) + m->t[k];
}

/* A camera's step in half units. False: to another place. */
static bool sf_glide_step(const uint16_t now[3], const uint16_t old[3], int32_t moved[3])
{
    for (unsigned k = 0; k < 3; ++k) {
        moved[k] = 2 * (int16_t)(now[k] - old[k]);
        if (moved[k] > 2 * SF_GLIDE_CAMERA || moved[k] < -2 * SF_GLIDE_CAMERA) return false;
    }
    return true;
}

/* At the flip, before the hand-over: find the last scene's objects. */
static void sf_glide_link(SfShow *s, const SfShow *before)
{
    const G3Scene *now = s->scene;
    SfMotion *const back = s->back;
    s->before = NULL;
    back[SF_GLIDE_THINGS] = back[SF_GLIDE_STARS] = sf_glide_still;
    if (!before) return;
    const G3Scene *old = before->scene;
    int32_t moved[3];
    if (!sf_glide_step(now->camera, old->camera, moved)) return;
    /* Rows of view: the world's axes in camera space. Back to the world is
     * its transpose. */
    SfMotion old_view;
    for (unsigned i = 0; i < 9; ++i) old_view.C[i] = old->view[i];
    for (unsigned j = 0; j < 3; ++j) {
        const int32_t axis[3] = {now->view[j], now->view[3 + j], now->view[6 + j]};
        for (unsigned k = 0; k < 3; ++k) back->C[3 * j + k] = sf_glide_row(axis, &old_view.C[k]);
        if (back->C[4 * j] < 23170) {  /* a turn over 45 degrees */
            *back = sf_glide_still;
            return;
        }
    }
    for (unsigned k = 0; k < 3; ++k) back->t[k] = sf_glide_row(moved, &old_view.C[k]);
    if (sf_glide_step(now->star_camera, old->star_camera, moved)) {
        back[SF_GLIDE_STARS] = *back;
        for (unsigned k = 0; k < 3; ++k) back[SF_GLIDE_STARS].t[k] = sf_glide_row(moved, &old_view.C[k]);
    }
    for (unsigned i = 0; i < now->instances; ++i) {
        const G3Object *o = &now->object[i];
        s->link[i] = SF_GLIDE_NEW;
        if (!o->key) continue;
        for (unsigned j = 0; j < old->instances; ++j)
            if (old->object[j].key == o->key && old->object[j].shape == o->shape &&
                !old->object[j].scale == !o->scale) {
                s->link[i] = (uint8_t)j;
                break;
            }
    }
    s->before = before;
}

static bool sf_glide_near(const G3Object *a, const G3Object *b)
{
    const int32_t limit = a->scale ? SF_GLIDE_STEP : SF_GLIDE_PIXELS;
    for (unsigned k = 0; k < 3; ++k)
        if (a->t[k] - b->t[k] > limit || b->t[k] - a->t[k] > limit) return false;
    return true;
}

/* A quarter of the product of two rows. */
static inline int32_t sf_glide_dot(const int16_t *a, const int16_t *b)
{
    return (a[0] * b[0] >> 2) + (a[1] * b[1] >> 2) + (a[2] * b[2] >> 2);
}

/* Less than a turn of 60 degrees about any axis. The axis across a flat
 * shadow has no length and counts as still. */
static bool sf_glide_turned_little(const G3Object *a, const G3Object *b)
{
    for (unsigned i = 0; i < 9; i += 3) {
        const int32_t length = (sf_glide_dot(&a->C[i], &a->C[i]) >> 1) + (sf_glide_dot(&b->C[i], &b->C[i]) >> 1);
        if (sf_glide_dot(&a->C[i], &b->C[i]) < (length >> 1) - 4) return false;
    }
    return true;
}

/* The scene is published: start its move. steps[n] is the part of the way per
 * refresh when the last four pictures took n refreshes. */
static void sf_glide_start(SfGlide *g, const SfShow *s, int mode, const uint16_t steps[37])
{
    const G3Scene *scene = s->scene;
    const bool follows = mode != SF_GLIDE_OFF && g->show && s->before == g->show;
    const unsigned took = !g->show || g->age > 12 ? 4 : g->age < 2 ? 2 : g->age > 9 ? 9 : g->age;
    if (!g->show) for (unsigned i = 0; i < 4; ++i) g->took[i] = (uint8_t)took;
    g->took[g->at++ & 3u] = (uint8_t)took;
    g->step = steps[g->took[0] + g->took[1] + g->took[2] + g->took[3]];
    g->age = 0;
    g->part = 0;
    g->done = false;
    for (unsigned i = 0; i < SF_GLIDE_WORLDS; ++i)
        g->world_from[i] = follows ? sf_glide_chain(&s->back[i], &g->world_now[i]) : sf_glide_still;
    g->lag = follows ? SF_GLIDE_WHOLE + g->behind : 0;
    for (unsigned i = 0; i < scene->instances; ++i) {
        const G3Object *o = &scene->object[i];
        G3Object *from = &g->from[i];
        *from = *o;
        if (!follows) continue;
        const unsigned j = s->link[i];
        if (j == SF_GLIDE_NEW) {
            const bool stars = !o->key && o->shape == G3_STARS;
            if (o->scale) sf_glide_move(from, &g->world_from[stars ? SF_GLIDE_STARS : SF_GLIDE_THINGS]);
            continue;
        }
        const G3Object *was = &g->show->scene->object[j], *seen = &g->now[j];
        if (!sf_glide_near(o, was)) continue;
        for (unsigned k = 0; k < 3; ++k) from->t[k] = seen->t[k];
        if (!o->scale) continue;
        const int flew = o->burst - was->burst;
        if (flew <= SF_GLIDE_BURST && flew >= -SF_GLIDE_BURST) from->burst = seen->burst;
        if (!sf_glide_turned_little(o, was)) continue;
        for (unsigned k = 0; k < 9; ++k) from->C[k] = seen->C[k];
    }
    g->show = s;
    if (!follows) g->part = SF_GLIDE_WHOLE;
}

static inline int32_t sf_glide_between(int32_t a, int32_t b, int part) { return a + ((b - a) * part >> 12); }

/* One refresh on: the next places, for at most 1/60 s. */
static void sf_glide_next(SfGlide *g)
{
    g->part += g->step;
    if (g->part > SF_GLIDE_WHOLE) g->part = SF_GLIDE_WHOLE;
    const int part = g->part;
    g->done = part == SF_GLIDE_WHOLE;
    g->behind = g->lag * (SF_GLIDE_WHOLE - part) >> 12;
    const G3Scene *scene = g->show->scene;
    for (unsigned i = 0; i < scene->instances; ++i) {
        const G3Object *a = &g->from[i], *b = &scene->object[i];
        G3Object *o = &g->now[i];
        for (unsigned k = 0; k < 9; ++k) o->C[k] = (int16_t)sf_glide_between(a->C[k], b->C[k], part);
        for (unsigned k = 0; k < 3; ++k) o->t[k] = sf_glide_between(a->t[k], b->t[k], part);
        o->burst = (int16_t)sf_glide_between(a->burst, b->burst, part);
        o->scale = b->scale;
        o->wide = b->wide;
    }
    for (unsigned i = 0; i < SF_GLIDE_WORLDS; ++i) {
        const SfMotion *from = &g->world_from[i];
        SfMotion *now = &g->world_now[i];
        for (unsigned k = 0; k < 9; ++k) now->C[k] = sf_glide_between(from->C[k], sf_glide_still.C[k], part);
        for (unsigned k = 0; k < 3; ++k) now->t[k] = sf_glide_between(from->t[k], 0, part);
    }
}

/* How far a face of a burst shape has flown, in half units: g3_flown for a
 * normal, the object's matrix and its distance now. */
static inline void sf_glide_flown(const G3Object *o, uint32_t normal, int32_t off[3])
{
    const int32_t a = -(int8_t)normal, b = (int8_t)(normal >> 8), d = -(int8_t)(normal >> 16);
    for (unsigned k = 0; k < 3; ++k) {
        int32_t v = a * o->C[k] + b * o->C[3 + k] + d * o->C[6 + k];
        if (k == 1 && v > 0) v = -v;
        off[k] = (v >> 8) * o->burst >> 16;
    }
}

/* Where a spark of three words is, as a point of its object. */
static inline void sf_glide_spark(const uint32_t *w, int behind, int32_t at[3])
{
    at[0] = (int16_t)w[0] - ((int8_t)w[2] * behind >> 12);
    at[1] = ((int32_t)w[0] >> 16) - ((int8_t)(w[2] >> 8) * behind >> 12);
    at[2] = (int16_t)w[1] - ((int8_t)(w[2] >> 16) * behind >> 12);
}

#endif
