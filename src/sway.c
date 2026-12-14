/* sway.c - type 220 away from the Garden, the swaying quads (docs/SWAY.md). See sway.h.
 * The original computes on the x87 at 24 bits, so in floats here, in its order.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "sway.h"
#include "crtrand.h"
#include <math.h>
#include <string.h>

/* 0x41fff0: rand() / 32767 (fild, fdiv 0x4ca688) */
static float rnd01(void) { return (float)crt_rand() / 32767.0f; }

void sway_init(Sway *s, int32_t slot)
{
    memset(s, 0, sizeof *s);
    s->slot = slot;
    s->material = 0xFFFFFFFFu;   /* [0x50c570] */
    for (int i = 0; i < 4; i++) {
        s->c[i].phase = i < 2 ? rnd01() * 6.28f : 0.0f;   /* 0x4bd788 */
        s->c[i].color = 0xff808080u;
    }
    s->flip = crt_rand() % 2 == 0;   /* 0x41ffc0(2) */
    s->width = 150.0f;               /* 0x43160000 */
    s->speed = 0.4f;                 /* 0x3ecccccd */
    s->sync = 0;
    s->amp = 0.13f;                  /* 0x3e051eb8 */
}

void sway_msg460(Sway *s, int32_t a, int32_t b, int32_t flag)
{
    float sp = (float)a * 0.01f, am = (float)b * 0.001f;   /* 0x4bb28c, 0x4bbe94 */
    s->sync = flag == 1;
    if (s->sync) s->c[1].phase = s->c[0].phase;
    else s->c[1].phase = rnd01() * 6.28f;
    s->speed = sp;
    s->amp = am;
}

/* 0x4891d0(index, out): the point of the mesh nodes' points (S+0x30's list in order, each N+0x44 of them) through its
 * node's posed matrix, sums in the original's order; its colour rounded to bytes (fistp). The level's colour mode
 * [0x50d3b8] is never set but to 0, so the colour is the point's */
static int sway_point(const InsModel *md, const Mat34 *pose, uint32_t index, float out[3], uint32_t *color)
{
    uint32_t at = 0;
    for (uint32_t i = 0; i < md->nmesh; i++) {
        uint32_t nn = md->mesh[i];
        if (nn < 1 || nn > md->nnode) continue;
        const InsNode *nd = &md->node[nn - 1];
        if (index < at || index >= at + nd->npoints) {
            at += nd->npoints;
            continue;
        }
        uint32_t q = nd->first_pt + (index - at);
        if (!md->vpt || q >= md->nvpt) return 0;
        const float *v = md->vpt[q];
        const float (*m)[4] = pose[nn].m;
        out[0] = ((v[2] * m[0][2] + v[1] * m[0][1]) + v[0] * m[0][0]) + m[0][3];
        out[1] = ((v[2] * m[1][2] + v[1] * m[1][1]) + v[0] * m[1][0]) + m[1][3];
        out[2] = ((v[0] * m[2][0] + v[2] * m[2][2]) + v[1] * m[2][1]) + m[2][3];
        uint32_t c = 0;
        for (int k = 0; k < 3; k++) c = (c << 8) + (uint32_t)(int32_t)lrintf(v[3 + k]);
        *color = c;   /* the alpha (1 - +0x7c)(1 - +0x78) is ORed away by 0x488e40 */
        return 1;
    }
    return 0;
}

/* 0x488f40(group, texture) */
static int sway_group(Sway *s, const InsModel *md, const Mat34 *pose, const InsGroup *g)
{
    if (g->ntri < 2) return -1;
    float P[4][3];
    uint32_t col[4];
    int n = 0;
    for (uint32_t t = 0; t < g->ntri && n < 4; t++)
        for (int k = 0; k < 3 && n < 4; k++) {
            float p[3];
            uint32_t c;
            if (!sway_point(md, pose, g->tri[t][k], p, &c)) continue;
            int dup = 0;
            for (int j = 0; j < n; j++) {
                float dx = p[0] - P[j][0], dy = p[1] - P[j][1], dz = p[2] - P[j][2];
                if ((dz * dz + dy * dy) + dx * dx < 25.0f) dup = 1;   /* 0x4bead8 */
            }
            if (dup) continue;
            memcpy(P[n], p, sizeof P[n]);
            col[n++] = c;
        }
    if (n < 4) return n;   /* the original goes on with its stack's leftovers; no kept group of the data lacks 4 */
    /* 0x489061: the highest by y (strictly above the highest so far: a tie keeps the earlier), whose place the one
     * it passes takes as the next; else the next when strictly above it */
    int hi = -1, nx = -1;
    float top = -9999999.0f, sec = -9999999.0f;   /* 0x4bef90 */
    for (int i = 0; i < 4; i++) {
        float y = P[i][1];
        if (hi < 0 || top < y) {
            nx = hi, sec = top;
            top = y, hi = i;
        } else if (nx < 0 || y > sec)
            sec = y, nx = i;
    }
    int ord[4] = { 0, 1, 2, 3 };
    ord[hi] = ord[0], ord[0] = hi;
    if (nx == 0) nx = hi;
    { int t = ord[nx]; ord[nx] = ord[1]; ord[1] = t; }
    /* of the other two, the one farther from corner 0 in x, z goes to 2 (below 1), the nearer to 3 (below 0) */
    {
        const float *a = P[ord[0]], *b3 = P[ord[3]], *b2 = P[ord[2]];
        float x3 = a[0] - b3[0], z3 = a[2] - b3[2], x2 = a[0] - b2[0], z2 = a[2] - b2[2];
        float l2 = z2 * z2 + x2 * x2, l3 = z3 * z3 + x3 * x3;
        if (l3 > l2) { int t = ord[2]; ord[2] = ord[3]; ord[3] = t; }
    }
    /* 0x488dc0: the corners and the width |c0 - c1| */
    for (int i = 0; i < 4; i++) memcpy(s->c[i].rest, P[ord[i]], sizeof s->c[i].rest);
    float dx = s->c[0].rest[0] - s->c[1].rest[0], dy = s->c[0].rest[1] - s->c[1].rest[1],
          dz = s->c[0].rest[2] - s->c[1].rest[2];
    s->width = sqrtf((dz * dz + dy * dy) + dx * dx);
    /* 0x488e40: the colours, opaque */
    for (int i = 0; i < 4; i++) s->c[i].color = col[ord[i]] | 0xff000000u;
    return 4;
}

int sway_build(Sway *s, const InsModel *md, const Mat34 *pose, uint32_t mask)
{
    int n = 0;
    for (uint32_t i = 0; i < md->ngroup; i++) {
        const InsGroup *g = &md->group[i];
        if (!(g->mask & mask) || g->material == 0xFFFFFFFFu) continue;
        s->material = g->material;
        int r = sway_group(s, md, pose, g);
        if (r >= 0) n = r;
    }
    s->built = 1;
    return n;
}

void sway_step(Sway *s, float dt)
{
    for (int i = 0; i < 4; i++) {
        SwayCorner *c = &s->c[i];
        if (i < 2) {
            float ph = dt * s->speed + c->phase;   /* 0x55a110 x +0x9c */
            c->phase = ph;
            if (ph > 1.0f) c->phase = ph - 1.0f;   /* 0x4bb250 */
        }
        c->wob = (float)sin((double)(c->phase * 6.28f));   /* 0x4bd788, fsin */
    }
}

void sway_quad(Sway *s, const float r[3], StsVertex v[6])
{
    float a = s->width * s->amp;
    for (int i = 0; i < 4; i++) {
        SwayCorner *c = &s->c[i];
        float d = a * c->wob;
        for (int k = 0; k < 3; k++) c->pos[k] = r[k] * d + c->rest[k];
    }
    const float lo = 0.01f, hi = 0.99f;   /* 0x3c23d70a, 0x3f7d70a4 */
    const int corner[6] = { 0, 1, 2, 0, 2, 3 };
    const float uu[4] = { s->flip ? hi : lo, s->flip ? lo : hi, s->flip ? lo : hi, s->flip ? hi : lo };
    const float vv[4] = { hi, hi, lo, lo };
    for (int j = 0; j < 6; j++) {
        const SwayCorner *c = &s->c[corner[j]];
        v[j].x = c->pos[0], v[j].y = c->pos[1], v[j].z = c->pos[2];
        v[j].color = c->color;
        v[j].u = uu[corner[j]], v[j].v = vv[corner[j]];
    }
}
