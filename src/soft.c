/* soft.c - the soft presses of message 122 [inst, 3] (behaviour vtable 0x4bc354; docs/SOFT_PRESS.md).
 *
 * Slots: 0 dtor 0x43bc50, 1 tick 0x4b3210, 2 reset 0x4b25b0, 3 lift 0x4b55b0, 5 press 0x4b5600, 6 message 123
 * 0x4b5120, 9 0x44f750 (returns 1: tick only within 800 of the player), 11 init 0x4b2160.
 * The original's x87 runs at 24-bit precision (Direct3D's; docs/SOFT_PRESS.md): keeping in double what stays on the
 * FPU stack and rounding to float what the original stores is an approximation of that.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "soft.h"

#define STEP      0.02f            /* 0x4bbdb8: the tick's fixed step */
#define GRAVITY   1.32f            /* 0x4bf820: taken off each point's y velocity a step */
#define SUBSPEED  0.0055555557f    /* 0x4bf834: one substep per 180 units of the fastest point's step */
#define PUSHMIN   42.0f            /* 0x4bf0d0: the centroid farther than this from home is pushed back */
#define PUSH      0.42f            /* 0x4bf818 */
#define ANCHOR    15.0f            /* 0x4bbdf0: point 0 farther than this from its anchor is pulled back */
#define ANCHORK   0.001f           /* 0x4bee08 */
#define PASSES    8

/* the parameter sets of message 123 [inst, 3, k] (0x4b520b..0x4b54c3); k 3 runs on into 4, so both end alike */
static const float preset[6][7] = {
    { 2.5f, 100, 190, 450, 4, 0, 200 },
    { 10, 100, 180, 300, 25, 0, 500 },
    { 10, 2, -35, 150, 50, 6.6f, 12 },
    { 2, 80, -65, 50, 150, 5, 500 },
    { 2, 80, -65, 50, 150, 5, 500 },
    { 10, 100, 0, 300, 30, 0, 500 },   /* any other k */
};

static int edge_new(const SoftNode *n, uint32_t a, uint32_t b)   /* 0x4b56c0: neither (a, b) nor (b, a) yet */
{
    for (uint32_t i = 0; i < n->nedge; i++)
        if ((n->edge[i].b == b && n->edge[i].a == a) || (n->edge[i].b == a && n->edge[i].a == b)) return 0;
    return 1;
}

static void edge_add(SoftNode *n, uint32_t a, uint32_t b)   /* 0x4b5710 with |p[a] - p[b]| */
{
    if (a >= n->n || b >= n->n || !edge_new(n, a, b)) return;
    const float *p = n->cur[a], *q = n->cur[b];
    double dx = (double)p[0] - q[0], dy = (double)p[1] - q[1], dz = (double)p[2] - q[2];
    SoftEdge *e = &n->edge[n->nedge++];
    e->a = a, e->b = b;
    e->rest = (float)sqrt((dz * dz + dy * dy) + dx * dx);
}

Soft *soft_new(const InsModel *m, const float rest[3][4], const Mat34 *pose, int traj)
{
    if (!m->npress || !m->pt) return NULL;
    Soft *s = calloc(1, sizeof *s);
    if (!s || !(s->node = calloc(m->npress, sizeof *s->node))) {
        free(s);
        return NULL;
    }
    for (uint32_t i = 0; i < m->npress; i++) {
        const InsNode *nd = &m->node[m->press[i] - 1];
        SoftNode *n = &s->node[s->nnode];
        uint32_t cap = 0;
        for (uint32_t k = 0; k < nd->npoly; k++) cap += 2 * nd->poly[k].n;
        if (nd->npoints > SOFT_MAXPT || !nd->npoints || !(n->edge = calloc(cap ? cap : 1, sizeof *n->edge))) continue;
        n->node = m->press[i];
        n->n = nd->npoints;
        s->nnode++;
    }
    if (!s->nnode) {
        soft_free(s);
        return NULL;
    }
    memcpy(s->rest, rest, sizeof s->rest);
    for (int r = 0; r < 3; r++) s->home[r] = s->base[r] = rest[r][3];
    s->follow = s->target = -1;
    s->traj = traj;
    s->par[0] = 10, s->par[1] = 100, s->par[2] = 0, s->par[3] = 300, s->par[4] = 30, s->par[5] = 0, s->par[6] = 200;
    s->sound = 2;
    soft_reset(s, m, pose);
    return s;
}

void soft_free(Soft *s)
{
    if (!s) return;
    for (uint32_t i = 0; i < s->nnode; i++) free(s->node[i].edge);
    free(s->node);
    free(s);
}

/* node 0's centroid as 0x4b2aa4 and 0x4b32b6 sum it: on the FPU stack, x kept in double, y and z stored */
static void centroid(const SoftNode *n, double *cx, float *cy, float *cz)
{
    double sx = 0, sy = 0, sz = 0;
    for (uint32_t j = 0; j < n->n; j++) sx += n->cur[j][0], sy += n->cur[j][1], sz += n->cur[j][2];
    double r = 1.0 / (double)n->n;
    float rf = (float)r;
    *cx = r * sx;
    *cy = (float)((double)rf * (float)sy);
    *cz = (float)((double)rf * (float)sz);
}

void soft_place(Soft *s, const float rest[3][4])
{
    memcpy(s->rest, rest, sizeof s->rest);
    for (int r = 0; r < 3; r++) s->home[r] = s->base[r] = rest[r][3];
}

void soft_reset(Soft *s, const InsModel *m, const Mat34 *pose)
{
    s->active = 1;
    memcpy(s->rows, s->rest, sizeof s->rows);
    for (uint32_t i = 0; i < s->nnode; i++) {
        SoftNode *n = &s->node[i];
        const InsNode *nd = &m->node[n->node - 1];
        const float (*M)[4] = pose[n->node].m;
        for (uint32_t j = 0; j < n->n; j++) {   /* the node's points through its posed matrix (0x4b26d3) */
            const float *v = m->pt[nd->first_pt + j];
            for (int r = 0; r < 3; r++)
                n->cur[j][r] = (float)((((double)M[r][2] * v[2]) + (double)M[r][0] * v[0]) + (double)M[r][1] * v[1] +
                                       M[r][3]);
            memcpy(n->prev[j], n->cur[j], sizeof n->cur[j]);
            n->force[j] = 0;
        }
        /* the springs: each polygon's ring, its diagonals from vertex 0, and 1-3 (0x4b27c9..0x4b2a21) */
        n->nedge = 0;
        for (uint32_t k = 0; k < nd->npoly; k++) {
            const InsPoly *y = &nd->poly[k];
            uint32_t nv = y->n, f = nd->first_pt;
            if (!nv) continue;
            uint32_t prev = y->idx[nv - 1] - f;
            for (uint32_t e = 0; e < nv; e++) {
                uint32_t c = y->idx[e] - f;
                edge_add(n, prev, c);
                prev = c;
            }
            for (uint32_t e = 2; e + 1 < nv; e++) edge_add(n, y->idx[0] - f, y->idx[e] - f);
            if (nv >= 4) edge_add(n, y->idx[1] - f, y->idx[3] - f);   /* a triangle reads its padding here */
        }
    }
    const SoftNode *n0 = &s->node[0];
    memcpy(s->anchor, n0->cur[0], sizeof s->anchor);
    /* node 0's first three points about the centroid, in the instance's frame (its rows dotted with each axis, as the
     * original's transpose), and the centroid there; W is that affine map's inverse (0x4b2aa4..0x4b3170) */
    double cx;
    float cy, cz;
    centroid(n0, &cx, &cy, &cz);
    double A[4][3];
    for (int i = 0; i < 3; i++) {
        float q[3] = { (float)((double)n0->cur[i][0] - cx), (float)((double)n0->cur[i][1] - cy),
                       (float)((double)n0->cur[i][2] - cz) };
        for (int c = 0; c < 3; c++)
            A[i][c] = (float)(((double)q[2] * s->rows[2][c] + (double)q[1] * s->rows[1][c]) +
                              (double)q[0] * s->rows[0][c]);
    }
    for (int c = 0; c < 3; c++) {
        float t = (float)((-(double)s->rows[0][c] * s->rows[0][3] - (double)s->rows[1][c] * s->rows[1][3]) -
                          (double)s->rows[2][c] * s->rows[2][3]);
        A[3][c] = (float)((((double)s->rows[2][c] * cz + (double)s->rows[1][c] * cy) + s->rows[0][c] * cx) + t);
    }
    double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) +
                 A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    double k = det != 0 ? 1.0 / det : 0;
    double I[3][3] = {
        { (A[1][1] * A[2][2] - A[1][2] * A[2][1]) * k, (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * k,
          (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * k },
        { (A[1][2] * A[2][0] - A[1][0] * A[2][2]) * k, (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * k,
          (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * k },
        { (A[1][0] * A[2][1] - A[1][1] * A[2][0]) * k, (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * k,
          (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * k },
    };
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) s->W[3 * r + c] = (float)I[r][c];
    for (int c = 0; c < 3; c++)
        s->W[9 + c] = (float)-(A[3][0] * I[0][c] + A[3][1] * I[1][c] + A[3][2] * I[2][c]);
    s->acc = 0;
    s->collide = 0;
}

/* one edge pass (0x4b4c79 backwards, 0x4b4e7c forwards): a and b move apart or together along the edge, each by its
 * share (rest - length) of the other's weight. The weights are |D| + k + 0.1 with D the collision's push, 0 here */
static void edge_fix(SoftNode *n, const SoftEdge *e, double k)
{
    double wa = k + 0.1f, wb = k + 0.1f;
    float *a = n->cur[e->a], *b = n->cur[e->b];
    double dx = (double)b[0] - a[0];
    float dy = (float)((double)b[1] - a[1]), dz = (float)((double)b[2] - a[2]);
    float L = (float)sqrt((dx * dx + (double)dz * dz) + (double)dy * dy);
    float inv = (float)(1.0 / L);
    float nx = (float)(dx * inv), ny = (float)((double)dy * inv), nz = (float)((double)dz * inv);
    float sum = (float)(wb + wa);
    double d = (double)e->rest - L;
    double ta = -(d * wb / sum);
    a[0] = (float)((double)nx * ta + a[0]);
    a[1] = (float)((double)ny * ta + a[1]);
    a[2] = (float)((double)nz * ta + a[2]);
    double tb = d * wa / sum;
    b[0] = (float)(tb * nx + b[0]);
    b[1] = (float)((double)ny * tb + b[1]);
    b[2] = (float)((double)nz * tb + b[2]);
}

/* 0x4b3570: one 0.02 s step of every node */
static void soft_step(Soft *s, const float target[3])
{
    for (uint32_t i = 0; i < s->nnode; i++) {
        SoftNode *n = &s->node[i];
        float vel[SOFT_MAXPT][3], st[SOFT_MAXPT][3];
        double s1x = 0, s1y = 0, s1z = 0;
        float s2x = 0, s2y = 0, s2z = 0, vmax = 0;
        for (uint32_t j = 0; j < n->n; j++) {   /* the velocities, with gravity; prev = cur (0x4b3604) */
            for (int r = 0; r < 3; r++) vel[j][r] = (float)((double)n->cur[j][r] - n->prev[j][r]);
            vel[j][1] = (float)((double)vel[j][1] - GRAVITY);
            float v = (float)sqrt(((double)vel[j][0] * vel[j][0] + (double)vel[j][1] * vel[j][1]) +
                                  (double)vel[j][2] * vel[j][2]);
            if (v > vmax) vmax = v;
            memcpy(n->prev[j], n->cur[j], sizeof n->cur[j]);
            s1x += n->cur[j][0], s1y += n->cur[j][1], s1z += n->cur[j][2];
            s2x = (float)(((double)s2x + n->cur[j][0]) + vel[j][0]);   /* x stays on the stack between the adds */
            s2y = (float)((double)(float)((double)s2y + n->cur[j][1]) + vel[j][1]);
            s2z = (float)((double)(float)((double)s2z + n->cur[j][2]) + vel[j][2]);
        }
        /* the centroid now (c1) and after the step (c2); k = 3 max(10 - |c2 - c1|, 0) */
        double r = 1.0 / (double)n->n;
        float rf = (float)r;
        float c2x = (float)(r * s2x), c2y = (float)(r * s2y), c2z = (float)(r * s2z);
        double c1x = r * s1x;
        float c1y = (float)((double)rf * (float)s1y), c1z = (float)((double)rf * (float)s1z);
        double ex = (double)c2x - c1x, ey = (double)c2y - c1y, ez = (double)c2z - c1z;
        double kk = 10.0f - sqrt((ez * ez + ey * ey) + ex * ex);
        float k = (float)((kk < 0 ? 0 : kk) * 3.0f);
        int nsub = (int)floor((double)vmax * SUBSPEED) + 1;
        double rs = 1.0 / nsub;
        for (uint32_t j = 0; j < n->n; j++)
            for (int c = 0; c < 3; c++) st[j][c] = (float)(rs * vel[j][c]);
        for (int sub = 0; sub < nsub; sub++) {
            for (uint32_t j = 0; j < n->n; j++)
                for (int c = 0; c < 3; c++) n->cur[j][c] = (float)((double)st[j][c] + n->cur[j][c]);
            /* the world collision (B+0xb4, 0x4b39c6..0x4b4750) is not ported: without it D = 0 */
            float push[3] = { 0, 0, 0 };
            if (sub == 0) {   /* back towards home (or the target object) when the centroid strayed past 42 */
                const float *h = target ? target : s->home;
                double dx = (double)h[0] - c2x;
                float dz = (float)((double)h[2] - c2z);
                float L = (float)sqrt((double)dz * dz + dx * dx);
                double inv = 1.0 / L;
                dx *= inv;
                dz = (float)((double)dz * (float)inv);
                if (L > PUSHMIN) push[0] = (float)(dx * PUSH), push[2] = (float)((double)dz * PUSH);
            }
            float kb = (float)((double)s->par[0] * 0.01f), cap = s->par[1];
            for (uint32_t j = 0; j < n->n; j++) {
                float *p = n->cur[j];
                for (int c = 0; c < 3; c++) p[c] = (float)((double)push[c] + p[c]);
                p[1] = (float)((double)p[1] - n->force[j]);
                double g = (double)s->base[1] - s->par[2];
                if (!(g > p[1])) continue;
                /* below the base: pushed up by its depth x par0 / 100, at most par1; the vertical speed is kept
                 * within par6 / 10. The bounce sounds of B+0xb8 (callback B+0xc8, 0x4b49c6/0x4b4a51) are left out */
                double v = (g - p[1]) * kb;
                if (v > cap) v = cap;
                p[1] = (float)(v + p[1]);
                double lim = (double)s->par[6] * 0.1f;
                if ((double)p[1] - n->prev[j][1] > lim) p[1] = (float)(lim + n->prev[j][1]);
                if ((double)s->par[6] * -0.1f > (double)p[1] - n->prev[j][1])
                    p[1] = (float)((double)n->prev[j][1] - (double)s->par[6] * 0.1f);
            }
            /* node 0's point 0 back towards its anchor (whose y follows it), unless the instance has a trajectory */
            float *p0 = s->node[0].cur[0];
            s->anchor[1] = p0[1];
            float d[3] = { (float)((double)s->anchor[0] - p0[0]), (float)((double)s->anchor[1] - p0[1]),
                           (float)((double)s->anchor[2] - p0[2]) };
            float dist = (float)sqrt(((double)d[2] * d[2] + (double)d[1] * d[1]) + (double)d[0] * d[0]);
            if (!s->traj && dist > ANCHOR) {
                double f = ((double)dist - ANCHOR) * ANCHORK;
                for (int c = 0; c < 3; c++) p0[c] = (float)((double)d[c] * f + p0[c]);
            }
            for (int pass = 0; pass < PASSES; pass++) {
                for (uint32_t e = n->nedge; e-- > 0;) edge_fix(n, &n->edge[e], k);
                for (uint32_t e = 0; e < n->nedge; e++) edge_fix(n, &n->edge[e], k);
            }
        }
        for (uint32_t j = 0; j < n->n; j++) {   /* x and z keep 98 % of their velocity (0x4b50a5) */
            n->prev[j][0] = (float)(((double)n->cur[j][0] - n->prev[j][0]) * STEP + n->prev[j][0]);
            n->prev[j][2] = (float)(((double)n->cur[j][2] - n->prev[j][2]) * STEP + n->prev[j][2]);
        }
    }
}

void soft_tick(Soft *s, float dt, const float follow[3], const float target[3])
{
    if (!s->active) return;
    if (follow) memcpy(s->base, follow, sizeof s->base);
    s->acc = (float)((double)dt + s->acc);
    while (!(s->acc < STEP)) {
        soft_step(s, target);
        s->acc = (float)((double)s->acc - STEP);
    }
    /* the instance's matrix: W applied to node 0's first three points about its centroid (0x4b32b6) */
    const SoftNode *n0 = &s->node[0];
    double cx;
    float cy, cz;
    centroid(n0, &cx, &cy, &cz);
    float q[3][3];
    for (int i = 0; i < 3; i++) {
        q[i][0] = (float)((double)n0->cur[i][0] - cx);
        q[i][1] = (float)((double)n0->cur[i][1] - cy);
        q[i][2] = (float)((double)n0->cur[i][2] - cz);
    }
    const float *W = s->W;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)   /* the original's row r, column c: here rows[c][r] */
            s->rows[c][r] = (float)(((double)q[2][c] * W[3 * r + 2] + (double)q[1][c] * W[3 * r + 1]) +
                                    (double)q[0][c] * W[3 * r]);
    s->rows[0][3] = (float)((((double)q[2][0] * W[11] + (double)q[1][0] * W[10]) + (double)q[0][0] * W[9]) + cx);
    s->rows[1][3] = (float)((((double)q[2][1] * W[11] + (double)q[1][1] * W[10]) + (double)q[0][1] * W[9]) + cy);
    s->rows[2][3] = (float)((((double)q[2][2] * W[11] + (double)q[1][2] * W[10]) + (double)q[0][2] * W[9]) + cz);
}

void soft_press(Soft *s, const float p[3])
{
    double R = s->par[3];
    for (uint32_t i = 0; i < s->nnode; i++) {
        SoftNode *n = &s->node[i];
        for (uint32_t j = 0; j < n->n; j++) {
            double dx = (double)n->cur[j][0] - p[0], dz = (double)n->cur[j][2] - p[2];
            double d = sqrt(dz * dz + dx * dx);
            if (d > R) d = R;
            n->force[j] = (float)(((R - d) / R * s->par[4] + s->par[5]) * 0.1f);
        }
    }
}

void soft_clear(Soft *s)
{
    for (uint32_t i = 0; i < s->nnode; i++) memset(s->node[i].force, 0, sizeof s->node[i].force);
}

void soft_preset(Soft *s, int32_t k)
{
    const float *v = preset[k >= 0 && k <= 4 ? k : 5];
    memcpy(s->par, v, sizeof s->par);
    if (k == 0) s->sound = 2;
    else if (k >= 1 && k <= 2) s->sound = 1;
}

void soft_param(Soft *s, uint32_t i, int32_t v)
{
    if (i < 7) s->par[i] = (float)v;
    else if (i == 7) s->collide = v;
}
