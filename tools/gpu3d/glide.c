/* Check the pictures between two scenes (port/glide.h) in a made-up world:
 *
 *   sh tools/gpu3d/glide.sh
 *
 * A camera flies and turns among objects that stand still. Nothing on the
 * screen may jump when a new scene arrives, an object that stands still must
 * sit where the camera motion puts it whether it was there before or not, and
 * a move must end exactly in the new scene. A spark must start where it was,
 * and a face of a burst shape must fly as far as the picture's own rule says. */
#define SF_GLIDE 1
#include "glide.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

struct Cart;
uint8_t cart_read_rom_at(struct Cart *cart, uint32_t offset) { (void)cart; (void)offset; return 0; }

enum { OBJECTS = 24 };
typedef struct { double at[3], view[9]; } Camera;

static void look(Camera *c, double yaw, double pitch, double roll)
{
    const double a = cos(yaw), b = sin(yaw), d = cos(pitch), e = sin(pitch), f = cos(roll), g = sin(roll);
    const double m[9] = {a * f + b * e * g, a * g * -1 + b * e * f, b * d, d * g, d * f, -e,
                         -b * f + a * e * g, b * g + a * e * f, a * d};
    for (unsigned i = 0; i < 9; ++i) c->view[i] = m[i];
}

static void see(const Camera *c, const double world[3], int32_t t[3])
{
    for (unsigned k = 0; k < 3; ++k) {
        double v = 0;
        for (unsigned j = 0; j < 3; ++j) v += (world[j] - c->at[j]) * c->view[3 * j + k];
        t[k] = (int32_t)lrint(2 * v);
    }
}

static void build(G3Scene *s, const Camera *c, double world[][3], unsigned hidden, int16_t burst)
{
    s->instances = 0;
    for (unsigned i = 0; i < 3; ++i) s->camera[i] = (uint16_t)(int)lrint(c->at[i]);
    for (unsigned i = 0; i < 9; ++i) s->view[i] = (int16_t)lrint(c->view[i] * 32767);
    for (unsigned i = 0; i < OBJECTS; ++i) {
        if (i == hidden) continue;
        G3Object *o = &s->object[s->instances++];
        see(c, world[i], o->t);
        memcpy(o->C, s->view, sizeof o->C);
        o->scale = 1;
        o->wide = false;
        o->key = (uint16_t)(0x400 + 2 * i);
        o->shape = 0x9000;
        o->burst = burst;
    }
    /* The stars, as far along as their camera. */
    for (unsigned i = 0; i < 3; ++i) s->star_camera[i] = (uint16_t)(6 * (int)lrint(c->at[i]));
    G3Object *stars = &s->object[s->instances++];
    *stars = (G3Object){.scale = 1, .wide = true, .shape = G3_STARS};
    memcpy(stars->C, s->view, sizeof stars->C);
    /* A flat shadow: its height has no length. */
    G3Object *shadow = &s->object[s->instances++];
    *shadow = s->object[0];
    shadow->key |= 1u;
    memset(shadow->C + 3, 0, 3 * sizeof shadow->C[0]);
    /* Last, the marker lines: on the picture, not in the world. */
    G3Object *o = &s->object[s->instances++];
    *o = (G3Object){.C = {32767, 0, 0, 0, 32767, 0, 0, 0, 32767}, .wide = true};
}

/* A point of an object in camera space, half units. */
static void place(const G3Object *o, const int32_t p[3], int32_t at[3])
{
    for (unsigned k = 0; k < 3; ++k)
        at[k] = (int32_t)(((int64_t)p[0] * o->C[k] + (int64_t)p[1] * o->C[3 + k] + (int64_t)p[2] * o->C[6 + k]) >> 14) + o->t[k];
}

static int far_off(const int32_t a[3], const int32_t b[3])
{
    int worst = 0;
    for (unsigned k = 0; k < 3; ++k) if (abs(a[k] - b[k]) > worst) worst = abs(a[k] - b[k]);
    return worst;
}

/* Faces that fly off a turned shape: the whole distance is g3_flown's, and
 * on the way it grows evenly with the object's distance. */
static void check_burst(void)
{
    for (unsigned n = 0; n < 20000; ++n) {
        Camera c = {{0}, {0}};
        look(&c, rand() % 628 * 0.01, rand() % 628 * 0.01, rand() % 628 * 0.01);
        static G3Ctx x;
        G3Object o = {.scale = 1};
        for (unsigned i = 0; i < 9; ++i) x.C[i] = o.C[i] = (int16_t)lrint(c.view[i] * 32767);
        const double a = rand() % 628 * 0.01, b = rand() % 314 * 0.01;
        const int8_t normal[3] = {(int8_t)(126 * cos(a) * sin(b)), (int8_t)(126 * cos(b)), (int8_t)(126 * sin(a) * sin(b))};
        x.w48 = (uint16_t)(rand() % 128);
        o.burst = (int16_t)(x.w48 * 256);
        const G3Vert want = g3_flown(&x, normal);
        const uint32_t word = (uint8_t)normal[0] | (uint32_t)(uint8_t)normal[1] << 8 | (uint32_t)(uint8_t)normal[2] << 16;
        const int32_t to[3] = {2 * want.x, 2 * want.y, 2 * want.z};
        int32_t off[3], half[3], twice[3];
        sf_glide_flown(&o, word, off);
        assert(far_off(off, to) <= 2 * 3 * x.w48 / 4 + 4);  /* g3_flown cuts each product before it multiplies */
        o.burst /= 2;
        sf_glide_flown(&o, word, half);
        for (unsigned k = 0; k < 3; ++k) twice[k] = 2 * half[k];
        assert(far_off(off, twice) <= 2);
        o.burst = 0;
        sf_glide_flown(&o, word, half);
        assert(!half[0] && !half[1] && !half[2]);
    }
}

static uint8_t zero_byte(void *context, uint32_t offset)
{
    (void)context;
    (void)offset;
    return 0;
}

static void check_full_scene(void)
{
    static uint8_t ram[32768] = {[0x2b23] = 0x80};
    static G3Scene full = {.instances = G3_MAX_OBJECTS};
    const SrGsuProgram program = {.rom_size = 32768};
    const SrGsu gsu = {.program = &program, .read = zero_byte};
    G3Ctx ctx = {.g = &gsu, .s = &full, .ram = ram};
    full.object[0].scale = 7;
    g3_marker(&ctx);
    assert((full.fail & G3_FAIL_FULL) && full.object[0].scale == 7);
    full.fail = 0;
    full.object[0].shape = 9;
    g3_stars(&ctx);
    assert((full.fail & G3_FAIL_FULL) && full.object[0].shape == 9);
}

int main(void)
{
    check_full_scene();
    check_burst();
    static G3Scene scene[4];
    static SfShow show[4];
    static SfGlide g;
    static double world[OBJECTS][3];
    uint16_t steps[37];
    uint32_t seed = 7;
#define ANY(n) ((int)((seed = seed * 1664525u + 1013904223u) >> 8) % (n))
    for (unsigned n = 1; n < 37; ++n) steps[n] = (uint16_t)(SF_GLIDE_WHOLE * 4 / (n + 2));
    int worst_jump = 0, worst_still = 0, worst_star = 0, moves = 0;
    for (int mode = SF_GLIDE_OFF; mode < SF_GLIDE_MODES; ++mode) {
        Camera c = {{0, -40, 0}, {0}};
        g.show = NULL;
        for (unsigned i = 0; i < OBJECTS; ++i)
            for (unsigned k = 0; k < 3; ++k) world[i][k] = k == 2 ? 600 + ANY(5000) : ANY(1600) - 800;
        const SfShow *last = NULL;
        unsigned gone = OBJECTS, was_gone = OBJECTS;
        /* A spark of object 0: its place and its steps, then as drawn. */
        int at[3] = {0}, spark_seen[3] = {0};
        int8_t step[3] = {-90, 70, 5};
        for (unsigned n = 0; n < 400; ++n) {
            const bool cut = n % 100 == 99;
            if (cut) c.at[0] += 3000, c.at[2] = 0;
            c.at[2] += 10;
            c.at[0] += 8 * sin(n * 0.1);
            look(&c, 0.15 * sin(n * 0.05), 0.1 * sin(n * 0.07), 0.2 * sin(n * 0.09));
            gone = n % 5 == 2 ? (unsigned)ANY(OBJECTS) : OBJECTS;
            const unsigned slot = n & 3;
            build(&scene[slot], &c, world, gone, (int16_t)(n % 20 * 6 * 256));
            show[slot].scene = &scene[slot];
            sf_glide_link(&show[slot], last);
            assert(!show[slot].before == (cut || !last));
            static SfGlide before;
            before = g;
            for (unsigned i = 0, age = 3 + (unsigned)ANY(3); i < age; ++i) ++g.age;
            sf_glide_start(&g, &show[slot], mode, steps);
            if (cut || !last || mode == SF_GLIDE_OFF) {
                assert(g.part == SF_GLIDE_WHOLE);
            } else {
                for (unsigned i = 0; i < scene[slot].instances; ++i) {
                    const unsigned j = show[slot].link[i];
                    if (!scene[slot].object[i].scale) {
                        assert(!memcmp(&g.from[i], &scene[slot].object[i], sizeof g.from[i]));
                        continue;
                    }
                    if (scene[slot].object[i].shape == G3_STARS) {
                        /* A star is where it was drawn, seen from the camera it
                         * was placed with. */
                        const uint16_t *now_at = scene[slot].star_camera, *old_at = last->scene->star_camera;
                        const G3Object *was = NULL;
                        for (unsigned k = 0; k < last->scene->instances; ++k)
                            if (last->scene->object[k].shape == G3_STARS) was = &before.now[k];
                        int32_t star[3], a[3], b[3], moved[3];
                        for (unsigned k = 0; k < 3; ++k) star[k] = ANY(1600) - (k == 2 ? -400 : 800);
                        for (unsigned k = 0; k < 3; ++k) moved[k] = star[k] + (int16_t)(now_at[k] - old_at[k]);
                        place(&g.from[i], star, a);
                        place(was, moved, b);
                        const int off = far_off(a, b);
                        if (off > worst_star) worst_star = off;
                        assert(off <= 16);
                        continue;
                    }
                    if (j != SF_GLIDE_NEW) {
                        if (scene[slot].object[i].key & 1u)  /* the shadow turns from where it is, too */
                            assert(!memcmp(g.from[i].C, before.now[j].C, sizeof g.from[i].C));
                        assert(scene[slot].object[i].key == last->scene->object[j].key);
                        assert(!far_off(g.from[i].t, before.now[j].t));  /* from where it is on the screen */
                    } else {
                        /* It comes into view as if it had been there. */
                        G3Object o = scene[slot].object[i];
                        if (o.key & 1u) continue;  /* object 0's shadow, new with it */
                        sf_glide_move(&o, &show[slot].back[SF_GLIDE_THINGS]);
                        int32_t t[3];
                        Camera old = c;
                        old.at[2] -= 10;
                        old.at[0] -= 8 * sin(n * 0.1);
                        look(&old, 0.15 * sin((n - 1) * 0.05), 0.1 * sin((n - 1) * 0.07), 0.2 * sin((n - 1) * 0.09));
                        const unsigned id = (o.key - 0x400u) / 2u;
                        see(&old, world[id], t);
                        const int off = far_off(o.t, t);
                        if (off > worst_still) worst_still = off;
                        assert(id == was_gone && off <= 8);
                    }
                }
            }
            /* The spark moves by its step in each scene and falls after it. */
            for (unsigned k = 0; k < 3; ++k) at[k] = (int16_t)(at[k] + step[k]);
            const uint32_t spark[3] = {(uint16_t)at[0] | (uint32_t)(uint16_t)at[1] << 16, (uint16_t)at[2] | 5u << 16,
                                       (uint8_t)step[0] | (uint32_t)(uint8_t)step[1] << 8 | (uint32_t)(uint8_t)step[2] << 16};
            int32_t drawn[3];
            sf_glide_spark(spark, g.lag, drawn);
            if (g.part) assert(drawn[0] == at[0] && drawn[1] == at[1] && drawn[2] == at[2]);
            else if (n % 40) assert(far_off(drawn, spark_seen) <= 4);  /* where it was drawn last, but for the fall */
            if (n % 40 == 39) {  /* its place in the table goes to a new one */
                for (unsigned k = 0; k < 3; ++k) at[k] = 0;
                step[1] = 70;
            } else {
                step[1] = (int8_t)(step[1] - 2);
            }
            /* Refreshes: every step goes forward, the last is the scene. */
            const unsigned refreshes = 3 + (unsigned)ANY(4);
            int32_t seen[3] = {g.from[0].t[0], g.from[0].t[1], g.from[0].t[2]};
            for (unsigned r = 0; r < refreshes && !g.done; ++r) {
                sf_glide_next(&g);
                sf_glide_spark(spark, g.behind, drawn);
                for (unsigned k = 0; k < 3; ++k) spark_seen[k] = drawn[k];
                const int jump = far_off(seen, g.now[0].t);
                if (jump > worst_jump && !cut && last) worst_jump = jump;
                memcpy(seen, g.now[0].t, sizeof seen);
                ++moves;
            }
            if (g.done) assert(!g.behind && g.now[0].burst == scene[slot].object[0].burst);
            if (g.done)
                for (unsigned i = 0; i < scene[slot].instances; ++i) {
                    assert(!far_off(g.now[i].t, scene[slot].object[i].t));
                    assert(!memcmp(g.now[i].C, scene[slot].object[i].C, sizeof g.now[i].C));
                }
            last = &show[slot];
            was_gone = gone;
        }
    }
    printf("PASS  %d moves; an object that comes into view is at most %d half units off, a star %d, largest step %d\n",
           moves, worst_still, worst_star, worst_jump);
    return 0;
}
