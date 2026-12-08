/* particle.c - the particle pool's list B and the hurt's stars (docs/PARTICLE.md). See particle.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "particle.h"
#include "crtrand.h"
#include "hud.h"

/* 0x41fff0: rand() / 32767 (fild, fdiv: kept in the x87's precision) */
static double rand01(void) { return (double)crt_rand() / 32767.0; }

void part_clear(ParticlePool *pp) { pp->nb = 0; }

Particle *part_take(ParticlePool *pp)
{
    if (pp->nb >= PART_MAX) return NULL;
    Particle *p = &pp->b[pp->nb++];   /* the slot keeps what its last one left in the fields not cleared here */
    p->age = 0;
    p->fn = PART_NONE;   /* +0x88; +0x8c (an update per camera) and +0x90 (the end) are not used here */
    p->ang = 0;          /* +0x20 (and +0x18, +0x3c: the quad square) */
    p->uv = 0;           /* +0x34 */
    p->hidden = 0;       /* +0x50 */
    p->mask = -1;        /* +0x54 */
    p->streak = 0;
    return p;
}

void part_stars(ParticlePool *pp, const float at[3], int32_t mask, const int cam_on[4], const PartAxes cam[4])
{
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    for (int i = 0; i < 4; i++) {
        if (!cam_on[i] || !(mask & (1 << i))) continue;
        const PartAxes *ax = &cam[i];
        Particle *g = part_take(pp);
        if (!g) continue;   /* 0x48b718: no glow, no stars in this camera */
        g->life = 0.3f, g->age = 0;
        memcpy(g->pos, at, sizeof g->pos);
        g->fn = PART_STAR_GLOW;
        g->img = 0, g->kind = 4, g->uv = 0;
        g->rgba[0] = g->rgba[1] = g->rgba[2] = g->rgba[3] = 0x80;
        g->mask = 1 << i;
        for (int k = 0; k < 0x200; k += 0x40) {
            Particle *s = part_take(pp);
            if (!s) continue;
            s->age = 0, s->life = 0.4f;
            s->fn = PART_STAR;
            s->flag = rand01() * 2 > 1;
            s->size = (float)(rand01() * 20 - 5 + 25);
            memcpy(s->org, at, sizeof s->org);
            float fk = (float)k;
            int a = (int)(rand01() * 50 + fk - 25) & 0x1ff;   /* _ftol: towards 0 */
            float c = ct[a];
            int b = (int)(rand01() * 50 + fk - 25) & 0x1ff;
            double sn = st[b];
            double d0 = sn * ax->u[0] + c * ax->r[0], d1 = sn * ax->u[1] + c * ax->r[1];
            double d2 = sn * ax->u[2] + c * ax->r[2];
            s->dir[0] = (float)d0, s->dir[1] = (float)d1, s->dir[2] = (float)d2;
            double l = sqrt((double)s->dir[2] * s->dir[2] + (double)s->dir[1] * s->dir[1] +
                            (double)s->dir[0] * s->dir[0]);
            if (l > 0)
                for (int j = 0; j < 3; j++) s->dir[j] = (float)(s->dir[j] * (1.0 / l));
            s->rgba[0] = s->rgba[1] = s->rgba[2] = 0xff;
            s->img = 0, s->kind = 4, s->uv = 0;
            s->mask = 1 << i;
        }
    }
}

/* fistp of a float stored first (fstp dword, then fistp): round to nearest, even on ties */
static int32_t fistp_f(double v) { return (int32_t)lrintf((float)v); }

/* 0x48ba50: the glow grows to 175 and fades from 128 */
static void star_glow(Particle *p)
{
    p->size = (float)((double)p->t * 175);
    p->rgba[3] = (uint8_t)fistp_f((1 - (double)p->t) * 128);
}

/* 0x48b940: out along its way by sin(t x 128 steps) x 150 (the furthest at t = 1/2, back at t = 1), the streak from
 * its start, fading from 255, turning half a circle */
static void star(Particle *p)
{
    int32_t k = fistp_f((double)p->t * 128) & 0x1ff;
    double d = (double)hud_sin_table()[k] * 150;
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(d * p->dir[j] + p->org[j]);
    p->streak = 1;
    p->rgba[3] = (uint8_t)fistp_f(255 - (double)p->t * 255);
    double v = (double)p->t * 256;
    p->ang = p->flag ? fistp_f(v) : fistp_f(511 - v);
}

void part_frame(ParticlePool *pp, float dt)
{
    for (int i = 0; i < pp->nb; i++) {
        Particle *p = &pp->b[i];
        if (p->age < p->life) {
            p->t = p->age / p->life;
            switch (p->fn) {
            case PART_STAR_GLOW: star_glow(p); break;
            case PART_STAR: star(p); break;
            default: break;
            }
            p->age = (float)((double)dt + p->age);
        } else {   /* 0x48de70(1, i): the last one into its place, looked at next */
            if (i != pp->nb - 1) *p = pp->b[pp->nb - 1];
            pp->nb--;
            i--;
        }
    }
}

static uint32_t argb(const uint8_t c[4]) { return (uint32_t)c[3] << 24 | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]; }

void part_quad(const Particle *p, const PartAxes *cam, PartVert out[6])
{
    static const float uvs[4][4][2] = {   /* 0x485858's cases 0..3: v0..v3 */
        { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } },
        { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } },
        { { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } },
        { { 1, 1 }, { 1, 0 }, { 0, 0 }, { 0, 1 } },
    };
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    double h = (double)p->size * 0.5;
    int a = p->ang & 0x1ff, b = (p->ang - 0x80) & 0x1ff;
    float a0 = (float)(ct[a] * h), a1 = (float)(st[a] * h), b0 = (float)(ct[b] * h), b1 = (float)(st[b] * h);
    float P[3], Q[3], v[4][3];
    for (int j = 0; j < 3; j++) {   /* 0x486c40: A and B through the camera's rows (their z is 0) */
        P[j] = (float)((double)cam->u[j] * a1 + (double)cam->r[j] * a0);
        Q[j] = (float)((double)cam->u[j] * b1 + (double)cam->r[j] * b0);
    }
    for (int j = 0; j < 3; j++) {
        double c = p->pos[j];
        v[0][j] = (float)(c - P[j] - Q[j]);
        v[1][j] = (float)(c - P[j] + Q[j]);
        v[2][j] = (float)(Q[j] + c + P[j]);
        v[3][j] = (float)(P[j] + c - Q[j]);
    }
    const float (*uv)[2] = uvs[p->uv >= 0 && p->uv < 4 ? p->uv : 0];
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };   /* 0x486600 */
    uint32_t col = argb(p->rgba);
    for (int k = 0; k < 6; k++) {
        int n = tri[k];
        out[k].x = v[n][0], out[k].y = v[n][1], out[k].z = v[n][2];
        out[k].c = col;
        out[k].u = uv[n][0], out[k].v = uv[n][1];
    }
}

void part_streak(const Particle *p, const float eye[3], PartVert out[6])
{
    const float *a = p->org, *b = p->pos;
    float e[3], D[3], n[3];
    for (int j = 0; j < 3; j++) e[j] = a[j] - eye[j], D[j] = b[j] - a[j];
    n[0] = (float)((double)D[1] * e[2] - (double)D[2] * e[1]);   /* D x (a - eye) */
    n[1] = (float)((double)D[2] * e[0] - (double)e[2] * D[0]);
    n[2] = (float)((double)e[1] * D[0] - (double)D[1] * e[0]);
    double l = sqrt((double)n[2] * n[2] + (double)n[1] * n[1] + (double)n[0] * n[0]);
    if (l > 0)
        for (int j = 0; j < 3; j++) n[j] = (float)(n[j] * (1.0 / l));
    const double h = 5, w = -10;   /* the width 10: half each side of a, then across the whole of it at b */
    float v[4][3];
    for (int j = 0; j < 3; j++) {
        v[0][j] = (float)(n[j] * h + a[j]);
        v[1][j] = (float)(D[j] + v[0][j]);
        v[2][j] = (float)(n[j] * w + v[1][j]);
        v[3][j] = v[2][j] - D[j];
    }
    /* mode 5 copies no alpha: the list adds, so only the colour counts */
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
    static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    static const uint32_t col[4] = { 0xff000000u, 0xff1a1a1au, 0xff1a1a1au, 0xff000000u };
    for (int k = 0; k < 6; k++) {
        int m = tri[k];
        out[k].x = v[m][0], out[k].y = v[m][1], out[k].z = v[m][2];
        out[k].c = col[m];
        out[k].u = uv[m][0], out[k].v = uv[m][1];
    }
}
