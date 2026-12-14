/* collect.c - what the player picks up (ROADMAP Phase 5, docs/COLLECT.md): the seeds (type 20) and the energy
 * pickups (types 21 and 23). The caller (src/view.c) detaches, hides and shows the objects.
 * The seeds she drops: their throw 0x465630 and flight 0x465830 (seed_throw, seed_fly), and on the mini-games
 * 0x465bd0 and 0x465dd0 (seed_mg_throw, seed_mg_fly). The gift's butterfly (type 111): its flight 0x45e7a0 / 0x45e450,
 * its axes 0x45e8d0 and the friend it brings 0x45cc60 (gift_fly_start, gift_fly_step, gift_axes, gift_friend).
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

/* ---- the gift's butterfly (type 111): in the x87's float order (each operation rounded to 24 bits; fsin extended
 * until its product is) ---- */
/* a vector's length with its squares summed in the order of the code: 0 (z^2 + x^2) + y^2 (0x45e450), 1 (y^2 + z^2) +
 * x^2 (0x45e8d0's +0x40), 2 (x^2 + y^2) + z^2 (its +0x34 and +0x4c) */
static float nrm3(const float v[3], int order)
{
    float x = v[0] * v[0], y = v[1] * v[1], z = v[2] * v[2];
    return sqrtf(order == 0 ? (float)(z + x) + y : order == 1 ? (float)(y + z) + x : (float)(x + y) + z);
}

void gift_axes(float ax[3][3], const float d[3])
{
    float *r = ax[0], *f = ax[1], *u = ax[2];
    memcpy(f, d, 3 * sizeof *f);
    float len = nrm3(f, 1);
    if (len > 0.0f) {
        float inv = 1.0f / len;
        f[0] = inv * f[0], f[1] = inv * f[1], f[2] = inv * f[2];
    }
    for (int k = 0; k < 3; k++) f[k] = f[k] * -1.0f;   /* 0x4bbd94 */
    u[0] = 0, u[1] = 1.0f, u[2] = 0;
    r[0] = (float)(f[1] * u[2]) - (float)(f[2] * u[1]);
    r[1] = (float)(f[2] * u[0]) - (float)(u[2] * f[0]);
    r[2] = (float)(u[1] * f[0]) - (float)(f[1] * u[0]);
    len = nrm3(r, 2);
    if (len > 0.0f) {
        float inv = 1.0f / len;
        r[0] = inv * r[0], r[1] = inv * r[1], r[2] = inv * r[2];
    }
    u[0] = (float)(f[2] * r[1]) - (float)(f[1] * r[2]);
    u[1] = (float)(r[2] * f[0]) - (float)(f[2] * r[0]);
    u[2] = (float)(f[1] * r[0]) - (float)(r[1] * f[0]);
    len = nrm3(u, 2);
    if (len > 0.0f) {
        float inv = 1.0f / len;
        u[0] = inv * u[0], u[1] = inv * u[1], u[2] = inv * u[2];
    }
}

void gift_fly_start(GiftFly *g, const float target[3], int32_t box)
{
    float d[3];
    for (int k = 0; k < 3; k++) d[k] = target[k] - g->pos[k];
    gift_axes(g->ax, d);
    g->state = 1;
    g->wob = crt_rand() % 2u ? 0.5f : 0.0f;    /* 0x41ffc0(2) */
    g->sway = crt_rand() % 2u ? 0.5f : 0.0f;
    memcpy(g->prev, target, sizeof g->prev);
    g->box = box;
    g->time = 0;
}

float gift_fly_step(GiftFly *g, const float t[3], float dt)
{
    float *p = g->pos;
    float d[3] = { t[0] - p[0], t[1] - p[1], t[2] - p[2] };
    float dist = nrm3(d, 0);
    if (dist > 0.0f) {
        float inv = 1.0f / dist;
        d[0] = inv * d[0], d[1] = d[1] * inv, d[2] = d[2] * inv;
    }
    float mv[3] = { t[0] - g->prev[0], t[1] - g->prev[1], t[2] - g->prev[2] };
    for (int k = 0; k < 3; k++) p[k] = (float)(mv[k] * 0.5f) + p[k];   /* 0x4bbd50 */
    memcpy(g->prev, t, sizeof g->prev);
    float k4 = dt * 400.0f;   /* 0x4bd478 */
    p[0] = (float)(k4 * d[0]) + p[0];
    p[1] = (float)(k4 * d[1]) + p[1];
    p[2] = (float)(d[2] * k4) + p[2];
    float a = (float)(dt * 0.7f) + g->wob;   /* 0x4bc318 */
    if (a > 1.0f) a = a - 1.0f;
    g->wob = a;
    p[1] = (float)((float)(sin((double)(float)(a * 6.28f)) * dt) * 70.0f) + p[1];   /* 0x4bd788, 0x4bd6f0 */
    a = (float)(dt * 0.5f) + g->sway;
    if (a > 1.0f) a = a - 1.0f;
    g->sway = a;
    float s = (float)((float)(sin((double)(float)(a * 6.28f)) * dt) * 200.0f);   /* 0x4bbd90 */
    for (int k = 0; k < 3; k++) p[k] = (float)(s * g->ax[0][k]) + p[k];
    float q = (float)(sin((double)(float)(a * 6.28f)) * 0.4f);   /* 0x4bd2bc */
    d[1] = d[1] - q;
    gift_axes(g->ax, d);
    g->time = dt + g->time;
    return dist;
}

static int32_t g_left = -1;   /* [0x4ce384] */
static int32_t g_ord[5];      /* [0x558624] */
int32_t gift_friend(int32_t outfit)
{
    if (--g_left < 0) {
        for (int i = 0; i < 5; i++) g_ord[i] = i;
        for (int i = 0; i < 5; i++) {
            int j = (int)(crt_rand() % 5u);   /* 0x41ffc0(5) */
            int32_t v = g_ord[i];
            g_ord[i] = g_ord[j];
            g_ord[j] = v;
        }
        g_left = 4;
    }
    static const int32_t of[6] = { -1, 0, 1, 2, 3, 4 }, fr[6] = { 0, 1, 5, 2, 3, 4 };
    int32_t list[6];
    int n = 0;
    for (int k = 0; k < 6; k++)
        if (outfit != of[k]) list[n++] = fr[k];
    return list[g_ord[g_left]];
}
