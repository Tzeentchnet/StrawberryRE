/* parallax.c - the scrolling backdrop of the 10 levels whose sky material has tag 0x400 (docs/RENDER_STATES.md §9).
 * On those levels the sky box 0x40a5c0 is drawn but mostly covered: what the player sees is a band of camera-facing
 * quads 300 m ahead, rebuilt every frame by 0x433390 and drawn after the opaque world by the instance pass
 * (0x40b403 -> 0x425c00, EFFECT_BLEND). Its texture coordinates scroll with the camera's yaw (0x433980) and with its
 * sideways movement (0x433a90), so the two layers move at different speeds. Ported from:
 *   0x433390  per layer: list, c, b, frames (0x434260), then 0x4334f0 for each active camera slot
 *   0x4334f0  the band: its size from the field of view and the viewport, cut into slices at every half texture
 *   0x4337c0  the camera's axes, eye and field of view;  0x433750  the reset
 *   0x433980  yaw scroll (0x4474e0 yaw, 0x447400 angle between, 0x4473c0 direction)
 *   0x433a90  movement scroll;  0x433b70  a new packet;  0x433cb0  one slice: sky quad, hills quad, and on layer 0
 *             a quad from each band edge back past the camera
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "parallax.h"

#define PI_F 3.14159274f        /* 0x4bbddc */
#define TWO_PI_F 6.28318548f    /* 0x4bbde0 */

static float f32_of(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}

/* 0x4474e0: the yaw of a direction, in [0, 2 pi] */
static float yaw_of(const float v[3])
{
    float y = TWO_PI_F - (atan2f(v[0], v[2]) + PI_F + 1.57079637f);
    if (y - 1 == y) return 0;
    while (y > TWO_PI_F) y -= TWO_PI_F;
    while (y < 0) y += TWO_PI_F;
    return y;
}

/* 0x447400: the angle between two yaws, in [0, pi] */
static float yaw_between(float a, float b)
{
    float hi = a > b ? a : b, lo = a > b ? b : a, d = hi - lo;
    return d > PI_F ? TWO_PI_F - hi + lo : d;
}

/* 0x4473c0: +1 or -1, the way from a to b the short way round */
static float yaw_way(float a, float b)
{
    float d = b - a;
    if (fabsf(d) < PI_F) return d > 0 ? 1.0f : -1.0f;
    return d < 0 ? 1.0f : -1.0f;
}

int px_init(Parallax *p, const Material *m, const MatFrame *frame)
{
    memset(p, 0, sizeof *p);
    if (!m || !(m->mode & MAT_MODE_BACKDROP) || m->tag != 0x400 || !m->nlayers) return 0;
    uint32_t fi = m->first;
    p->nlayers = m->nlayers > PX_MAXLAYER ? PX_MAXLAYER : m->nlayers;
    for (uint32_t l = 0; l < p->nlayers; l++) {
        if (m->nframes[l] < 4) return p->nlayers = 0, 0;
        PxLayer *L = &p->layer[l];
        L->list = m->a[l] == 1 ? 2 : 1;   /* a = 0 or 2: 1; a = 1: 2 (other values keep 1, from 0x4334a0) */
        L->c = f32_of(m->c[l]);
        L->b = f32_of(m->b[l]);
        for (int k = 0; k < 4; k++) {
            p->fw[l][k] = frame[fi + k].w ? frame[fi + k].w : 1;
            p->fh[l][k] = frame[fi + k].h ? frame[fi + k].h : 1;
        }
        fi += m->nframes[l];
    }
    return 1;
}

/* 0x4337c0: the camera into the slot, and forward flattened (y = 0) and normalised */
static void take_camera(PxSlot *s, const PxCamera *cam)
{
    memcpy(s->right, cam->right, sizeof s->right);
    memcpy(s->up, cam->up, sizeof s->up);
    memcpy(s->fwd, cam->fwd, sizeof s->fwd);
    memcpy(s->pos, cam->eye, sizeof s->pos);
    s->fov = cam->fov;
    s->fwdh[0] = s->fwd[0];
    s->fwdh[1] = 0;
    s->fwdh[2] = s->fwd[2];
    float n = sqrtf(s->fwdh[0] * s->fwdh[0] + s->fwdh[2] * s->fwdh[2]);
    if (n > 0) {
        n = 1 / n;
        s->fwdh[0] *= n;
        s->fwdh[2] *= n;
    }
}

void px_reset(Parallax *p, const PxCamera *cam)
{
    for (uint32_t l = 0; l < p->nlayers; l++) {
        PxSlot *s = &p->layer[l].slot;
        take_camera(s, cam);
        memcpy(s->ppos, s->pos, sizeof s->ppos);
        memcpy(s->pright, s->right, sizeof s->pright);
        s->scroll2 = s->scroll1 = 0;
        s->yaw = 0;
    }
    p->npk = 0;
}

/* 0x433980 */
static void scroll_turn(PxSlot *s)
{
    float yaw = yaw_of(s->fwd);
    float d = yaw_way(yaw, s->yaw) * yaw_between(yaw, s->yaw) * -1.0f * 0.159154937f;
    s->scroll1 += TWO_PI_F / s->fov * 1.25f * d;
    if (s->scroll1 < 0) s->scroll1 += 1;
    if (s->scroll1 > 1) s->scroll1 -= 1;
    s->yaw = yaw;
}

/* 0x433a90 */
static void scroll_move(PxSlot *s, float b)
{
    float d = (s->pos[0] - s->ppos[0]) * s->pright[0] + (s->pos[2] - s->ppos[2]) * s->pright[2];
    s->scroll2 -= d * b * 4.99999987e-05f;
    if (s->scroll2 > 1) s->scroll2 -= 1;
    if (s->scroll2 < 0) s->scroll2 += 1;
    memcpy(s->ppos, s->pos, sizeof s->ppos);
    memcpy(s->pright, s->right, sizeof s->pright);
}

static void set_v(StsVertex *v, const float pos[3], float u, float t)
{
    v->x = pos[0];
    v->y = pos[1];
    v->z = pos[2];
    v->color = 0xFF808080u;
    v->u = u;
    v->v = t;
}

static void add(StsVertex *v, const float d[3], float k)
{
    v->x += d[0] * k;
    v->y += d[1] * k;
    v->z += d[2] * k;
}

static PxPacket *new_packet(Parallax *p, uint32_t layer, uint32_t frame)
{
    if (p->npk >= PX_MAXPACKET) return NULL;
    PxPacket *k = &p->pk[p->npk++];
    k->layer = layer;
    k->frame = frame;
    k->nvert = 0;
    return k;
}

/* 0x433cb0: one slice from u = start to end. P is the slice's top left corner and moves to its top right.
 * Locals of the original: W = +0x190 = 4 t A, A2 = +0x194 = 2 A, t = +0x198, Z = +0x19c = 30000 */
static void slice(Parallax *p, uint32_t l, int first_half, float P[3], float start, float end, int first,
                  float W, float A2, float t, float Z)
{
    const PxSlot *s = &p->layer[l].slot;
    uint32_t fr = first_half ? 0 : 1;
    PxPacket *k = new_packet(p, l, fr);
    if (!k) return;
    float w = (float)p->fw[l][fr], h = (float)p->fh[l][fr];
    float seg = (end - start) * W / A2;
    float u0 = 0.5f / w + start * 2, u1 = end * 2 - 0.5f / w, vt = (h - 0.5f) / h, vb = 0.5f / h;
    StsVertex *q = k->v;   /* v0 top left, v1 top right, v2 bottom right, v5 bottom left; v3 = v0, v4 = v2 */
    set_v(&q[0], P, u0, vt);
    set_v(&q[1], P, u1, vt);
    add(&q[1], s->right, -seg);
    const float down[3] = { 0, -t, 0 };
    set_v(&q[5], &q[0].x, u0, vb);
    add(&q[5], down, 1);
    set_v(&q[2], &q[1].x, u1, vb);
    add(&q[2], down, 1);
    q[3] = q[0];
    q[4] = q[2];
    k->nvert = 6;
    P[0] = q[1].x;
    P[1] = q[1].y;
    P[2] = q[1].z;
    const StsVertex *sky = q;
    if (first) {   /* the top edge pulled back 60000 along -forward: a ceiling over the camera */
        StsVertex *e = k->v + 6;
        e[2] = sky[1];
        e[5] = sky[0];
        e[0] = e[5];
        e[1] = e[2];
        add(&e[0], s->fwdh, Z * -2.0f);
        add(&e[1], s->fwdh, Z * -2.0f);
        e[3] = e[0];
        e[4] = e[2];
        k->nvert = 12;
    }

    /* the hills: the same slice one t lower, with frame 2 or 3 */
    PxPacket *g = new_packet(p, l, first_half ? 2 : 3);
    if (!g) return;
    sky = k->v;
    StsVertex *r = g->v;
    r[0] = sky[0];
    r[1] = sky[1];
    r[2] = sky[2];
    r[5] = sky[5];
    memcpy(&r[0].x, &sky[5].x, 12);
    memcpy(&r[1].x, &sky[2].x, 12);
    memcpy(&r[2].x, &r[1].x, 12);
    add(&r[2], down, 1);
    memcpy(&r[5].x, &r[0].x, 12);
    add(&r[5], down, 1);
    r[3] = r[0];
    r[4] = r[2];
    g->nvert = 6;
    if (first) {   /* the bottom edge pulled back the same way, one texel row of colour: a floor */
        StsVertex *e = g->v + 6;
        e[0] = r[5];
        e[1] = r[2];
        e[2] = e[1];
        e[5] = e[0];
        e[0].v += 0.001953125f;
        e[1].u = e[2].u = e[5].u = e[0].u;
        e[1].v = e[2].v = e[5].v = e[0].v;
        add(&e[5], s->fwdh, Z * -2.0f);
        add(&e[2], s->fwdh, Z * -2.0f);
        e[3] = e[0];
        e[4] = e[2];
        g->nvert = 12;
    }
}

/* 0x4334f0 for slot 0 */
static void build_layer(Parallax *p, uint32_t l, const PxCamera *cam, int first)
{
    PxLayer *L = &p->layer[l];
    PxSlot *s = &L->slot;
    take_camera(s, cam);
    s->fov *= 0.0174532924f;
    scroll_turn(s);
    scroll_move(s, L->b);
    float S = s->scroll1 + s->scroll2;
    float A = cam->vw / cam->vh;
    float Z = 30000;
    float t = tanf(s->fov * 0.5f) * 22500;
    float W = t * A * 2 * 2, A2 = A * 2, a = A2 * 0.5f, uend = a + S;
    float P[3];
    for (int k = 0; k < 3; k++) P[k] = s->fwdh[k] * 30000 + s->pos[k];
    P[1] += (L->c * 0.00390625f + 1) * t;
    for (int k = 0; k < 3; k++) P[k] += s->right[k] * (t * A * 2);
    float u = S - a;
    while (u < uend) {
        float nx = u + 0.5f;
        float n = (float)(long)nx;   /* _ftol: towards zero */
        float fr = nx - n;
        float e = fr >= 0.5f ? n + 0.5f : n;
        if (e > uend) e = uend;
        slice(p, l, fr >= 0.5f, P, u, e, first, W, A2, t, Z);
        u = e;
    }
}

void px_build(Parallax *p, const PxCamera *cam)
{
    p->npk = 0;
    for (uint32_t l = 0; l < p->nlayers; l++) build_layer(p, l, cam, l == 0);
}

void px_set_scroll(Parallax *p, uint32_t l, float turn, float move, const PxCamera *cam)
{
    if (l >= p->nlayers) return;
    PxSlot *sl = &p->layer[l].slot;
    take_camera(sl, cam);
    memcpy(sl->ppos, sl->pos, sizeof sl->ppos);
    memcpy(sl->pright, sl->right, sizeof sl->pright);
    sl->yaw = yaw_of(sl->fwd);
    sl->scroll1 = turn;
    sl->scroll2 = move;
}
