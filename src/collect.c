/* collect.c - what the player picks up (ROADMAP Phase 5, docs/COLLECT.md): the seeds (type 20) and the energy
 * pickups (types 21 and 23). The caller (src/view.c) detaches, hides and shows the objects.
 * The seeds she drops: their throw 0x465630 and flight 0x465830 (seed_throw, seed_fly), and on the mini-games
 * 0x465bd0 and 0x465dd0 (seed_mg_throw, seed_mg_fly).
 * Not ported: the reset list (0x456790). The sparkles and the take's burst are src/particle.c's (docs/PARTICLE.md §13).
 * The x87 code keeps its sums at 53 bits between the stores; so do these, in double.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "collect.h"
#include "crtrand.h"
#include <math.h>
#include <string.h>

#define FALL 900.0                          /* 0x4bd7c0 */
#define INV_FALL (-0.0011111111380159855)   /* 0x4bdb24: -1 / 900 as a float */

/* 0x40e8a0 */
static void normalize(float v[3])
{
    double l = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
    if (!(l > 0)) return;
    double k = 1.0 / l;
    for (int i = 0; i < 3; i++) v[i] = (float)(k * v[i]);
}

void seed_throw(SeedFly *s, const float at[3], const float dir[3], float floor_y)
{
    memcpy(s->pos, at, sizeof s->pos);
    s->left = 5.0f;   /* 0x40a00000 */
    float *v = s->v;
    memcpy(v, dir, sizeof s->v);
    if ((int32_t)(crt_rand() % 2) > 0)   /* 0x41ffc0(2) */
        for (int i = 0; i < 3; i++) v[i] = -v[i];
    v[1] = (float)((double)crt_rand() / 32767.0 * 4.0);   /* 0x41fff0, 0x4bbe24 */
    normalize(v);
    for (int i = 0; i < 3; i++) v[i] = (float)((double)v[i] * 380.0);   /* 0x4bdb2c */
    /* the fall to floor_y: y + v t - 450 t^2 = floor_y; its later root (the earlier when that one is not below 0) */
    double disc = (double)v[1] * v[1] - ((double)s->pos[1] - floor_y) * -1800.0;   /* 0x4bdb28 */
    if (!(disc < 0)) {
        double r = sqrt(disc);
        double t = (r - v[1]) * INV_FALL;
        if (t < 0) t = (-(double)v[1] - (float)r) * INV_FALL;
        s->bounce = (float)-((double)v[1] - t * FALL);
    }
    s->fly = 1;
}

int seed_fly(SeedFly *s, float dt, const SeedHost *h)
{
    int ret = 0;
    float old = s->left;
    double nl = (double)old - dt;
    s->left = (float)nl;
    if (nl < 1.0 && !(old < 1.0f)) ret |= SEED_FADE;
    if (!(s->left > 0)) {
        ret |= SEED_END;
        s->fly = 0;
    }
    float *v = s->v;
    v[1] = (float)((double)v[1] - (double)dt * FALL);
    float a[3], b[3], ny = 0;
    memcpy(a, s->pos, sizeof a);
    for (int i = 0; i < 3; i++) b[i] = (float)((double)dt * v[i] + a[i]);
    if (h->ray && h->ray(h->user, a, b, &ny)) {
        /* (w.v) w with w = -v flattened and normalized: v's part in xz; y turned over */
        float w[3] = { -v[0], 0.0f, -v[2] };
        normalize(w);
        double d = (double)w[2] * v[2] + (double)w[1] * v[1] + (double)w[0] * v[0];
        float py = (float)(w[1] * d);
        v[1] = (float)((double)py + -v[1]);
        v[0] = (float)(w[0] * d);
        v[2] = (float)(w[2] * d);
        if (fabsf(ny) < 0.3f) {   /* 0x4bc314: a wall */
            v[0] = -v[0];
            v[2] = -v[2];
        } else
            v[1] = s->bounce;
        memcpy(b, a, sizeof b);
    }
    memcpy(s->pos, b, sizeof s->pos);
    if (--s->step > 0) return ret;
    s->step += 5;
    float p[3], d[3], pt[3];
    memcpy(p, b, sizeof p);
    if (!h->way || !h->way(h->user, p, d, pt)) return ret;
    if ((double)d[2] * v[2] + (double)d[1] * v[1] + (double)d[0] * v[0] < 0) d[0] = -d[0], d[2] = -d[2];
    double hz = sqrt((double)v[0] * v[0] + (double)v[2] * v[2]);
    v[0] = (float)(hz * d[0]);
    v[2] = (float)(d[2] * hz);
    s->pos[0] = pt[0];
    s->pos[2] = pt[2];
    return ret;
}

/* 0x41fff0: rand() / 32767 (0x4ca688) */
static double rnd01(void) { return (double)crt_rand() / 32767.0; }

void seed_mg_throw(SeedFly *s, const float ax[6], int mg05)
{
    float k = (float)(rnd01() * 100.0 + 500.0);   /* 0x4bb258, 0x4bd4f4 */
    float a;
    double b;
    if (mg05) {
        k = (float)((double)k + k);
        a = (float)(rnd01() - 0.5);   /* 0x4bbd50 */
        b = rnd01() * 0.19999998807907104 + 0.800000011920929;   /* 0x4bdb34, 0x4bd29c: back */
    } else {
        a = (float)(rnd01() - 0.5);
        b = -0.10000000149011612 - rnd01() * 0.4000000059604645;   /* 0x4bc4e8, 0x4bdb30: forward */
    }
    float *v = s->v;
    for (int i = 0; i < 3; i++) v[i] = (float)((double)a * ax[i] + 0.0);
    for (int i = 0; i < 3; i++) v[i] = (float)(b * ax[3 + i] + v[i]);
    v[1] = (float)(rnd01() + 1.0);   /* 0x4bb250 */
    double l = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
    if (l > 0) {
        double inv = 1.0 / l;
        for (int i = 0; i < 3; i++) v[i] = (float)(inv * v[i]);
    }
    s->left = 5.0f;   /* 0x40a00000 */
    for (int i = 0; i < 3; i++) v[i] = (float)((double)k * v[i]);
    s->fly = 1;
}

int seed_mg_fly(SeedFly *s, float dt, const float at[3])
{
    int ret = 0;
    float a[3] = { at[0], at[1], at[2] };   /* read first: it may be the seed's own */
    float old = s->left;
    double nl = (double)old - dt;   /* compared before its store */
    s->left = (float)nl;
    if (nl < 1.0 && !(old < 1.0f)) ret |= SEED_FADE;
    if (!(s->left > 0)) {
        ret |= SEED_END;
        s->fly = 0;
    }
    s->v[1] = (float)((double)s->v[1] - (double)dt * 1000.0);   /* 0x4bbe20 */
    double f = (1.0 - (double)s->left * 0.20000000298023224) * 5.0;   /* 0x4bdb38, 0x4bbdd4 */
    for (int i = 0; i < 3; i++) s->pos[i] = (float)(f * s->v[i] + a[i]);
    return ret;
}

void collect_made(Collect *c)
{
    c->made++;
    c->count = 0;
    c->seq = 0;
    c->last = -10.0f;   /* 0xc1200000 */
}

int collect_take(Collect *c, int32_t slot, float retake, float now)
{
    if (!(retake <= 4.5f)) return 0;   /* 0x4bd3c4 */
    if (c->count < COLLECT_MAX) c->list[c->count] = slot;
    c->count++;
    if (++c->seq >= 7) c->seq = 0;
    c->last = now;
    return 1;
}

int energy_take(float *clock, float *gauge)
{
    if (*clock > 0) return 0;
    *gauge += 1.0f;
    if (*gauge > 1.0f) *gauge = 1.0f;
    *clock = 4.0f;
    return 1;
}

int energy_tick(float *clock, float dt, float dist2)
{
    if (!(*clock > 0)) return 0;
    *clock -= dt;
    if (*clock > 0) return 0;
    if (dist2 < 16900.0f) {   /* 0x4bdbd4: 130 squared */
        *clock = dt;
        return 0;
    }
    *clock = 0;
    return 1;
}
