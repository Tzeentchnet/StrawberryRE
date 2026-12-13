/* crate.c - type 11, the exploding object (docs/TOOLS.md §10.9; crate.h).
 * Float arithmetic in the original's order (the x87 at 24 bits); fsin and fcos stay extended until stored.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "crate.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "crtrand.h"

static float fh(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static float rnd(void) { return (float)(int32_t)crt_rand() / 32767.0f; }   /* 0x41fff0 (0x4ca688) */

int crate_init(Crate *c, uint32_t n)
{
    memset(c, 0, sizeof *c);
    c->keep = 2;
    c->respawn = 1;
    c->back = 3.0f;   /* 0x40400000 */
    c->n = n;
    size_t k = n ? n : 1;
    c->off = calloc(k, sizeof *c->off);
    c->vel = calloc(k, sizeof *c->vel);
    c->rot = calloc(k, sizeof *c->rot);
    c->spin = calloc(k, sizeof *c->spin);
    if (!c->off || !c->vel || !c->rot || !c->spin) {
        crate_free(c);
        return 0;
    }
    for (uint32_t i = 0; i < n; i++) c->rot[i][3] = c->spin[i][3] = 1.0f;
    c->par[0] = rnd() * 400.0f + 150.0f;     /* 0x4bd478, 0x4bbd8c */
    c->par[1] = rnd() * 700.0f + 300.0f;     /* 0x4bd6e4, 0x4bbe10 */
    c->par[2] = rnd() * 200.0f + 1400.0f;    /* 0x4bbd90, 0x4bea28 */
    c->par[3] = rnd() + 1.5f;                /* 0x4bbdec */
    c->par[4] = rnd() * fh(0x3e4ccccc) + 0.6f;   /* 0x4bdb34 (not 0.2f), 0x4bd2c0 */
    c->par[5] = 1.0f;
    c->par[6] = 75.0f;                       /* 0x42960000 */
    float r = rnd();
    c->par[7] = (r + r) + 6.0f;              /* fadd st0, st0; 0x4bb278 */
    c->var = -1;
    return 1;
}

void crate_free(Crate *c)
{
    free(c->off), free(c->vel), free(c->rot), free(c->spin);
    c->off = c->vel = NULL;
    c->rot = c->spin = NULL;
}

void crate_reset(Crate *c)
{
    for (uint32_t i = 0; i < c->n; i++) {
        c->off[i][0] = c->off[i][1] = c->off[i][2] = 0;
        c->vel[i][0] = c->vel[i][1] = c->vel[i][2] = 0;
        c->rot[i][0] = c->rot[i][1] = c->rot[i][2] = 0, c->rot[i][3] = 1.0f;
        c->spin[i][0] = c->spin[i][1] = c->spin[i][2] = 0, c->spin[i][3] = 1.0f;
    }
    c->state = 0;
}

/* |v| as 0x46fc55 has it, then v / |v| when longer than 0 */
static void unit(float v[3])
{
    float l = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
    if (l > 0) {
        float r = 1.0f / l;
        v[0] = r * v[0], v[1] = r * v[1], v[2] = r * v[2];
    }
}

/* v + a rand() of [-r, r] (0x46fe4c): ((rand x (r - (-r))) + (-r)) + v */
static float jitter(float v, float r)
{
    float lo = -r, hi = r, x = rnd();
    return ((x * (hi - lo)) + lo) + v;
}

void crate_blow(Crate *c, const float (*M)[12], const float (*cen)[3], const uint8_t *on, float ground)
{
    float lo[3] = { 0, 0, 0 }, hi[3] = { 0, 0, 0 };
    int first = 1;
    float (*p)[3] = calloc(c->n ? c->n : 1, sizeof *p);
    if (!p) return;
    for (uint32_t i = 0; i < c->n; i++) {   /* the pieces' points N+0x60 in the world, and their box */
        if (!on[i]) continue;
        const float *m = M[i], *q = cen[i];
        p[i][0] = ((m[3] * q[1] + m[6] * q[2]) + m[0] * q[0]) + m[9];
        p[i][1] = ((m[4] * q[1] + m[1] * q[0]) + m[7] * q[2]) + m[10];
        p[i][2] = ((m[5] * q[1] + m[2] * q[0]) + m[8] * q[2]) + m[11];
        if (first) {
            memcpy(lo, p[i], sizeof lo), memcpy(hi, p[i], sizeof hi);
            first = 0;
            continue;
        }
        for (int k = 0; k < 3; k++) {
            if (lo[k] > p[i][k]) lo[k] = p[i][k];
            if (hi[k] < p[i][k]) hi[k] = p[i][k];
        }
    }
    /* the centre: the box's middle in x and z, its bottom in y */
    const float cx = (hi[0] + lo[0]) * 0.5f, cy = lo[1], cz = (hi[2] + lo[2]) * 0.5f;
    c->floor = ground + c->par[6];
    for (uint32_t i = 0; i < c->n; i++) {
        if (!on[i]) continue;
        float *v = c->vel[i], *s = c->spin[i];
        v[0] = p[i][0] - cx, v[1] = p[i][1] - cy, v[2] = p[i][2] - cz;
        /* 340 passes no push (0x46fba4 adds -10 x its xz, normalized), and the phase 0x46fc1d computes is not read */
        unit(v);
        if (fabsf(v[1]) < 0.95) {   /* 0x4bea30, a double: else its spin keeps its axis 0 and speed 1 */
            const float a[3] = { 0, crt_rand() % 2 == 1 ? -1.0f : 1.0f, 0 };   /* 0x41ffc0(2) */
            s[0] = a[1] * v[2] - a[2] * v[1];
            s[1] = a[2] * v[0] - a[0] * v[2];
            s[2] = a[0] * v[1] - a[1] * v[0];
            unit(s);
            s[3] = c->par[3];
            s[3] = jitter(s[3], c->par[3] * 0.2f);   /* 0x4bbde4 */
        }
        for (int k = 0; k < 4; k++) s[k] = s[k] + fh(0x3f13b646);   /* 0.577, 0x4bea2c */
        v[0] = c->par[0] * v[0];
        v[0] = jitter(v[0], c->par[0] * 0.1f);   /* 0x4bb240 */
        v[1] = c->par[1] * v[1];
        v[1] = jitter(v[1], c->par[1] * 0.1f);
        v[2] = c->par[0] * v[2];
        v[2] = jitter(v[2], c->par[0] * 0.1f);
    }
    free(p);
    c->state = 1;
    c->t17c = 2.0f;
}

void crate_step(Crate *c, float dt, const float (*M)[12], const float (*cen)[3], const uint8_t *on)
{
    for (uint32_t i = 0; i < c->n; i++) {
        if (!on[i]) continue;
        float *s = c->spin[i], *q = c->rot[i], *o = c->off[i], *v = c->vel[i];
        float a = -(s[3] * dt) * 0.5f;   /* 0x4bbd50 */
        double sn = sin((double)a);
        const float d0 = (float)(sn * s[0]), d1 = (float)(sn * s[1]), d2 = (float)(sn * s[2]);
        const float d3 = (float)cos((double)a);
        const float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
        q[3] = ((d3 * qw - d1 * qy) - d2 * qz) - d0 * qx;
        q[1] = ((d0 * qz + d3 * qy) + d1 * qw) - d2 * qx;
        q[2] = ((d2 * qw + d3 * qz) - d0 * qy) + d1 * qx;
        q[0] = ((d2 * qy + d0 * qw) + d3 * qx) - d1 * qz;
        for (int k = 0; k < 3; k++) o[k] = v[k] * dt + o[k];
        v[1] = v[1] - dt * c->par[2];
        const float *m = M[i], *e = cen[i];
        float y = (((e[2] * m[7] + e[1] * m[4]) + m[1] * e[0]) + m[10]) + o[1];
        if (y < c->floor && v[1] < 0) {   /* the bounce */
            v[1] = -(c->par[4] * v[1]);
            s[3] = c->par[5] * s[3];
        }
    }
}

void crate_place(const Crate *c, float (*M)[12], const float (*cen)[3], const uint8_t *on)
{
    for (uint32_t i = 0; i < c->n; i++) {
        if (!on[i]) continue;
        const float *q = c->rot[i], *o = c->off[i], *e = cen[i];
        float *m = M[i];
        /* its turn's inverse, 2 / its length squared (1 for 0) */
        const float x = -q[0], y = -q[1], z = -q[2], w = q[3];
        float n = ((w * w + z * z) + y * y) + x * x, s = n == 0 ? 1.0f : 2.0f / n;   /* 0x4bbdc0 */
        const float xs = s * x, ys = s * y, zs = s * z;
        const float wx = xs * w, wy = ys * w, wz = zs * w;
        const float xx = xs * x, xy = ys * x, xz = zs * x, yy = ys * y, yz = zs * y, zz = zs * z;
        const float A0 = 1.0f - (zz + yy), A1 = xy + wz, A2 = xz - wy;
        const float B0 = xy - wz, B1 = 1.0f - (zz + xx), B2 = yz + wx;
        const float C0 = xz + wy, C1 = yz - wx, C2 = 1.0f - (yy + xx);
        const float px = ((e[2] * m[6] + e[1] * m[3]) + e[0] * m[0]) + m[9];
        const float py = ((e[0] * m[1] + e[2] * m[7]) + e[1] * m[4]) + m[10];
        const float pz = ((e[2] * m[8] + e[1] * m[5]) + e[0] * m[2]) + m[11];
        const float dx = m[9] - px, dy = m[10] - py, dz = m[11] - pz;
        float r[12];
        r[1] = (C1 * m[2] + A1 * m[0]) + B1 * m[1];
        r[2] = (C2 * m[2] + A2 * m[0]) + B2 * m[1];
        r[0] = (C0 * m[2] + A0 * m[0]) + B0 * m[1];
        r[4] = (B1 * m[4] + C1 * m[5]) + A1 * m[3];
        r[5] = (B2 * m[4] + C2 * m[5]) + A2 * m[3];
        r[3] = (B0 * m[4] + C0 * m[5]) + A0 * m[3];
        r[7] = (B1 * m[7] + C1 * m[8]) + A1 * m[6];
        r[8] = (B2 * m[7] + C2 * m[8]) + A2 * m[6];
        r[6] = (B0 * m[7] + C0 * m[8]) + A0 * m[6];
        r[10] = (((B1 * dy + A1 * dx) + C1 * dz) + o[1]) + py;
        r[11] = (((C2 * dz + B2 * dy) + A2 * dx) + o[2]) + pz;
        r[9] = (((dz * C0 + dy * B0) + dx * A0) + o[0]) + px;
        memcpy(m, r, sizeof r);
    }
}
