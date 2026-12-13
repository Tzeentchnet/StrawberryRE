/* cloud.c - types 230, 231 and 232, the clouds (docs/CLOUD.md). See cloud.h.
 * The original computes on the x87 at 24 bits, so in floats here, in its order.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "cloud.h"
#include "crtrand.h"
#include <math.h>
#include <string.h>

/* 0x41fff0: rand() / 32767 (fild, fdiv 0x4ca688) */
static float rnd01(void) { return (float)crt_rand() / 32767.0f; }

/* 0x40e8a0: ((x x + y y) + z z), scaled by 1 / l when l > 0 */
static void normalize(float v[3])
{
    float s = v[0] * v[0] + v[1] * v[1];
    float l = sqrtf(s + v[2] * v[2]);
    if (l > 0) {
        float k = 1.0f / l;
        v[0] = k * v[0], v[1] = k * v[1], v[2] = k * v[2];
    }
}

void cloud_setup(Cloud *c, int32_t slot, uint32_t type)
{
    memset(c, 0, sizeof *c);
    c->slot = slot;
    float a = 100.0f, b = 0.0f, size = 100.0f;   /* 0x4bb258, 0x4bb23c, 0x42c80000: no type reaches them */
    switch (type) {
    case 230: a = 300.0f, b = 80.0f, size = 250.0f, c->frame = 0; break;    /* 0x4bbe10, 0x4bd4b0, 0x437a0000 */
    case 231: a = 150.0f, b = -30.0f, size = 150.0f, c->frame = 1; break;   /* 0x4bbd8c, 0x4bef8c, 0x43160000 */
    case 232: a = 300.0f, b = 60.0f, size = 250.0f, c->frame = 2; break;    /* 0x4bbe10, 0x4bd480, 0x437a0000 */
    }
    for (int i = 0; i < CLOUD_PUFFS; i++) {
        c->p[i].width = a;
        c->p[i].height = size;
        c->p[i].lift = b;
    }
    c->width = a;
    c->size = size;
    c->count = 5;   /* the init's first store (0x48809c) */
}

/* 0x488890(obj, pt): the point, then rand() % 2 (0x41ffc0(2)) for the flip and four phases */
static void puff_init(CloudPuff *p, const float pt[3])
{
    memcpy(p->pt, pt, sizeof p->pt);
    p->flip = crt_rand() % 2 == 0;
    for (int k = 0; k < 4; k++) p->phase[k] = rnd01();
}

int cloud_init(Cloud *c, const InsModel *md, const Mat34 *m)
{
    if (!md->npress || !md->pt) return 0;
    const InsNode *nd = &md->node[md->press[0] - 1];
    /* the last face with 4 points whose normal's y through the node's matrix is above 0.5; the original reads its
     * stack's leftovers when there is none (no model of the scripts' clouds lacks one) */
    float P[4][3] = { { 0 } };
    for (uint32_t i = 0; i < nd->npoly; i++) {
        const InsPoly *q = &nd->poly[i];
        float d = (q->plane[1] * m->m[1][1] + q->plane[2] * m->m[1][2]) + q->plane[0] * m->m[1][0];
        if (q->n != 4 || !(d > 0.5f)) continue;   /* 0x4bbd50 */
        for (int k = 0; k < 4; k++)
            if (q->idx[k] < md->npt) memcpy(P[k], md->pt[q->idx[k]], sizeof P[k]);
    }
    float t = c->width - 150.0f;   /* 0x4bbd8c */
    if (t > 0) {   /* 0x4881b5: each corner in by h along both edges */
        float e1[3], e3[3];
        for (int k = 0; k < 3; k++) e1[k] = P[1][k] - P[0][k], e3[k] = P[3][k] - P[0][k];
        normalize(e1);
        normalize(e3);
        float h = t * 0.5f;
        float a[3], b[3];
        for (int k = 0; k < 3; k++) a[k] = e1[k] * h, b[k] = e3[k] * h;
        for (int k = 0; k < 3; k++) {
            P[0][k] = (P[0][k] + a[k]) + b[k];
            P[1][k] = (P[1][k] - a[k]) + b[k];
            P[2][k] = (P[2][k] - a[k]) - b[k];
            P[3][k] = (P[3][k] + a[k]) - b[k];
        }
    }
    float d1[3], d3[3], M[4][3];
    for (int k = 0; k < 3; k++) d1[k] = P[1][k] - P[0][k], d3[k] = P[3][k] - P[0][k];
    for (int k = 0; k < 3; k++) {   /* 0x4883cd: the edges' middles */
        float h1 = d1[k] * 0.5f, h3 = d3[k] * 0.5f;
        M[0][k] = h1 + P[0][k];
        M[1][k] = h3 + P[1][k];
        M[2][k] = P[2][k] - h1;
        M[3][k] = P[3][k] - h3;
    }
    for (int i = 0; i < CLOUD_PUFFS; i++) {
        if (i < 4) {
            puff_init(&c->p[i], M[i]);
            continue;
        }
        float q[3];
        float r1 = rnd01();
        for (int k = 0; k < 3; k++) q[k] = r1 * d1[k] + P[0][k];
        float r2 = rnd01();
        for (int k = 0; k < 3; k++) q[k] = r2 * d3[k] + q[k];
        puff_init(&c->p[i], q);
    }
    return 1;
}

int cloud_count(Cloud *c)
{
    if (c->count > 0) {
        c->count--;
        return 0;
    }
    if (c->count < 0) return 0;
    c->count = -1;
    return 1;
}

void cloud_wobble(Cloud *c, float dt)
{
    for (int i = 0; i < CLOUD_PUFFS; i++) {
        CloudPuff *p = &c->p[i];
        for (int k = 0; k < 4; k++) {
            float ph = dt * 0.4f + p->phase[k];   /* 0x55a110, 0x4bd2bc */
            p->phase[k] = ph;
            if (ph > 1.0f) p->phase[k] = ph - 1.0f;   /* 0x4bb250 */
            p->wob[k] = (float)sin((double)(p->phase[k] * 6.28f));   /* 0x4bd788, fsin */
        }
    }
}

void cloud_quad(const CloudPuff *p, const float cpt[3], const float r[3], const float u[3], StsVertex v[6])
{
    float q[6][3];   /* 0, 1, 2 and 5 (0x78); 3 and 4 are copies of 0 and 2 */
    float h = p->height * 0.5f;   /* 0x4bbd50 */
    for (int k = 0; k < 3; k++) q[0][k] = u[k] * h + cpt[k];
    float hw = p->width * -0.5f;   /* 0x4bc4ec */
    for (int k = 0; k < 3; k++) q[0][k] = r[k] * hw + q[0][k];
    for (int k = 0; k < 3; k++) q[1][k] = r[k] * p->width + q[0][k];
    float nh = -p->height;
    for (int k = 0; k < 3; k++) q[2][k] = u[k] * nh + q[1][k];
    float nw = -p->width;
    for (int k = 0; k < 3; k++) q[5][k] = r[k] * nw + q[2][k];
    float s = p->width * 0.08f;   /* 0x4bb24c */
    const int corner[4] = { 0, 1, 2, 5 };
    for (int j = 0; j < 4; j++) {
        float w = s * p->wob[j];
        for (int k = 0; k < 3; k++) q[corner[j]][k] = u[k] * w + q[corner[j]][k];
    }
    memcpy(q[3], q[0], sizeof q[3]);
    memcpy(q[4], q[2], sizeof q[4]);
    const float lo = 0.01f, hi = 0.99f;   /* 0x3c23d70a, 0x3f7d70a4 */
    const float uu[6] = { p->flip ? hi : lo, p->flip ? lo : hi, p->flip ? lo : hi, 0, 0, p->flip ? hi : lo };
    const float vv[6] = { hi, hi, lo, 0, 0, lo };
    for (int j = 0; j < 6; j++) {
        int s2 = j == 3 ? 0 : j == 4 ? 2 : j;
        v[j].x = q[j][0], v[j].y = q[j][1], v[j].z = q[j][2];
        v[j].color = 0xff808080u;
        v[j].u = uu[s2], v[j].v = vv[s2];
    }
}
