/* gasjet.c - type 280, the gas jets (docs/GASJET.md). See gasjet.h.
 * The original runs under the x87's 24-bit precision (docs/VM.md §5): each operation below is a float one, in the
 * original's order.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gasjet.h"
#include "particle.h"
#include "crtrand.h"

/* 0x41fff0: rand() / 32767 (fild, fdiv 0x4ca688), rounded to a float under PC24 */
static float rand01(void) { return (float)(int32_t)crt_rand() / 32767.0f; }

/* fistp of a float stored first (the round to nearest of the x87's default) */
static int32_t fistp(float v) { return (int32_t)lrintf(v); }

/* ((z z + y y) + x x), the order of 0x4608f0, 0x460c4a and 0x461450 */
static float len_zyx(float x, float y, float z)
{
    float s = z * z;
    s = s + y * y;
    return sqrtf(s + x * x);
}

void gasjet_init(GasJet *j, int32_t slot, int have, const float p0[3], const float p1[3])
{
    memset(j, 0, sizeof *j);
    j->slot = slot;
    j->r0 = 30.0f;          /* 0x41f00000 */
    j->grow = 50.0f;        /* 0x42480000 */
    j->speed = 200.0f;      /* 0x43480000 */
    j->decel = 70.0f;       /* 0x428c0000 */
    j->period = 0.05f;      /* 0x3d4ccccd */
    j->lift_v = 100.0f;     /* 0x42c80000 */
    j->lift = 150.0f;       /* 0x43160000 */
    j->kind = 4;
    j->img = 14;            /* [0x50ba1c] + 0x1110: the common bank's texture record 14 */
    if (!have)
        fprintf(stderr, "pas de vecteur dans la source du Jet de gaz\n");
    else {
        float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
        float n = len_zyx(d[0], d[1], d[2]);
        if (n > 0) {
            float k = 1.0f / n;
            for (int i = 0; i < 3; i++) d[i] = d[i] * k;
        }
        memcpy(j->src, p0, sizeof j->src);
        memcpy(j->dir, d, sizeof j->dir);
    }
    j->rgba[0] = j->rgba[1] = j->rgba[2] = 0x5a, j->rgba[3] = 0x80;
    j->fade_end = 250.0f;   /* 0x437a0000 */
    j->fade_start = 150.0f; /* 0x43160000 */
    j->hurt = 1;
}

void gasjet_msg(GasJet *j, const int32_t *a, int n, int img)
{
    if (n < 2) return;
    int32_t v[5] = { 0, 0, 0, 0, 0 };
    for (int k = 0; k < 5 && k + 2 < n; k++) v[k] = a[k + 2];
    switch (a[1]) {
    case 0:   /* the rate (puffs a second), r0, the speed; a rate of 0 makes the period infinite (Level_05) */
        j->period = 1.0f / (float)v[0];
        j->r0 = (float)v[1];
        j->speed = (float)v[2];
        break;
    case 1:
        j->grow = (float)v[0], j->decel = (float)v[1], j->lift_v = (float)v[2], j->lift = (float)v[3];
        j->spin = (float)v[4];
        break;
    case 2:
        if (img >= 0) j->img = img;
        break;
    case 3:
        for (int k = 0; k < 4; k++) j->rgba[k] = (uint8_t)v[k];
        break;
    case 4:
        j->fade_start = (float)v[0], j->fade_end = (float)v[1];
        break;
    case 5:
        j->kind = v[0] ? 5 : 4;
        break;
    case 6:
        j->hurt = v[0] != 0;
        break;
    case 7:
        j->len_set = 1, j->len = (float)v[0];
        break;
    case 8:
        j->rad_set = 1, j->ra = (float)v[0], j->rb = (float)v[1];
        break;
    default:
        break;
    }
}

void gasjet_puff(GasJet *j, float *life, float age, float pos[3], GasPuff *p)
{
    if (j->paused) return;
    float e = j->step;
    float ae = e * j->decel;
    float h = sqrtf(p->vel[0] * p->vel[0] + p->vel[2] * p->vel[2]);
    if (ae < h) {
        if (h > 0) {
            float k = 1.0f / h;
            p->vel[0] = k * p->vel[0];
            p->vel[2] = k * p->vel[2];
        }
        float d = h - ae;
        p->vel[0] = d * p->vel[0];
        p->vel[2] = d * p->vel[2];
    } else
        p->vel[0] = p->vel[2] = 0;
    if (h < j->lift_v) {
        float q = h / j->lift_v;
        q = 1.0f - q;
        q = q * j->lift;
        q = q * e;
        p->vel[1] = q + p->vel[1];
    }
    for (int i = 0; i < 3; i++) pos[i] = e * p->vel[i] + pos[i];
    p->size = e * j->grow + p->size;
    p->spin = e * j->spin + p->spin;
    /* the quad (0x42e000, mode 4): the alpha byte, faded in over the first 0.2 s (0x4bbde4, x 5 0x4bd490) and out
     * from fade_start to fade_end of side; past fade_end the puff ends */
    uint8_t a = j->rgba[3];
    if (j->kind == 4) {
        if (age < 0.2f) {
            float f = (float)a * age;
            a = (uint8_t)fistp(f * 5.0f);
        }
        if (p->size > j->fade_start) {
            float q = (p->size - j->fade_start) / (j->fade_end - j->fade_start);
            q = 1.0f - q;
            a = (uint8_t)fistp(q * (float)a);
        }
        if (p->size > j->fade_end) {
            j->n--;
            a = 0;
            *life = 0;
        }
    }
    memcpy(p->rgba, j->rgba, 3);
    p->rgba[3] = a;
}

int gasjet_in_cone(const GasJet *j, const float feet[3], float half)
{
    if (!j->hurt) return 0;
    float L;
    if (!j->len_set) {
        float s = j->speed * j->speed;
        L = s / (j->decel + j->decel) + 125.0f;   /* 0x4bd7d4 */
    } else
        L = j->len;
    float ra = j->rad_set ? j->ra : j->r0, rb = j->rad_set ? j->rb : 250.0f;
    float h[3] = { feet[0], half + feet[1], feet[2] };   /* slot 40 x 0.5 (0x4bbd50) */
    float d[3] = { h[0] - j->src[0], h[1] - j->src[1], h[2] - j->src[2] };
    float n = len_zyx(d[0], d[1], d[2]);
    if (n > 0) {
        float k = 1.0f / n;
        for (int i = 0; i < 3; i++) d[i] = d[i] * k;
    }
    float dot = d[2] * j->dir[2];
    dot = dot + d[1] * j->dir[1];
    dot = dot + d[0] * j->dir[0];
    if (dot < 0) return 0;
    float t = dot * n, q[3];
    for (int i = 0; i < 3; i++) q[i] = t * j->dir[i] + j->src[i];
    float a0 = q[0] - j->src[0], a1 = q[1] - j->src[1], a2 = q[2] - j->src[2];
    float s2 = a2 * a2;
    s2 = s2 + a1 * a1;
    s2 = s2 + a0 * a0;
    if (!(s2 <= L * L)) return 0;
    float tt = sqrtf(s2);
    float b0 = q[0] - h[0], b1 = q[1] - h[1], b2 = q[2] - h[2];
    float e2 = b2 * b2;
    e2 = e2 + b1 * b1;
    e2 = e2 + b0 * b0;
    e2 = e2 - 50.0f;   /* 0x4bbdac */
    float r = (rb - ra) * tt;
    r = r / L + ra;
    return e2 < r * r;
}

/* one puff of the tick's loop (0x460b95..0x460d0e): 5 rand() */
static void emit_one(GasJet *j, ParticlePool *pp, const float p0[3], const float p1[3])
{
    float v[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    {   /* 0x40e8a0: ((x x + y y) + z z) */
        float s = v[0] * v[0] + v[1] * v[1];
        float l = sqrtf(s + v[2] * v[2]);
        if (l > 0) {
            float k = 1.0f / l;
            v[0] = k * v[0], v[1] = k * v[1], v[2] = k * v[2];
        }
    }
    PartTimer *t = part_take_jet(pp);
    if (t) {
        GasPuff *p = &t->jet;
        memcpy(t->pos, p0, sizeof t->pos);
        memcpy(p->vel, v, sizeof p->vel);
        p->vel[0] = (rand01() * 0.6f + p->vel[0]) - 0.3f;   /* 0x4bd2c0, 0x4bc314 */
        p->vel[1] = (rand01() * 0.3f + p->vel[1]) - 0.1f;   /* 0x4bd7c8, 0x4bb240 */
        p->vel[2] = (rand01() * 0.6f + p->vel[2]) - 0.3f;
        float n = len_zyx(p->vel[0], p->vel[1], p->vel[2]);
        if (n > 0) {
            float k = 1.0f / n;
            p->vel[0] = k * p->vel[0], p->vel[1] = k * p->vel[1], p->vel[2] = p->vel[2] * k;
        }
        float s = (rand01() * 0.4f + 0.8f) * j->speed;   /* 0x4bd2bc, 0x4bd7c4 */
        for (int i = 0; i < 3; i++) p->vel[i] = s * p->vel[i];
        p->size = j->r0;
        p->spin = rand01() * 6.28f;   /* 0x4bd788 */
        t->life = 999999.0f;          /* 0x497423f0 */
        t->jet_idx = j->slot;
        j->step = -j->clock;
        gasjet_puff(j, &t->life, t->age, t->pos, p);
        j->n++;
    }
}

int gasjet_tick(GasJet *j, ParticlePool *pp, float dt, int have, const float p0[3], const float p1[3], int her,
                const float feet[3], float half)
{
    j->clock = j->clock - dt;
    while (j->clock <= 0) {
        if (!have) {
            fprintf(stderr, "pas de vecteur dans la source du Jet de gaz\n");
            return 0;
        }
        emit_one(j, pp, p0, p1);
        j->clock = j->period + j->clock;
    }
    int hit = her && gasjet_in_cone(j, feet, half);
    j->step = dt;
    return hit;
}

void gasjet_batch(GasJet *j, int seen) { j->drawn = !j->paused && j->n > 0 && seen; }
