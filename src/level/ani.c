/* ani.c - the Mocap*.ani motion-capture clips (docs/FORMAT_ANI.md; loader 0x421130 / 0x4213d0, ported from
 * tools/aniparse.py): the file, the binding of tracks to model nodes by name (0x43f800), the samplers 0x4214c0 /
 * 0x4217d0 and the pose walk 0x43e730 that 0x43de80 runs for animation ids >= 1000. The walk's matrices are in model
 * space; the instance's world matrix goes on top of them, and tools/skincmp.py --mocap matches the palettes the
 * original uploads within 0.01 (FORMAT_ANI.md §4).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ani_free(Ani *a)
{
    free(a->name);
    free(a->clip);
    free(a->ev);
    free(a->nev_bytes);
    free(a->data);
    memset(a, 0, sizeof *a);
}

static uint32_t rd32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

/* Every chunk is tag, u32 size, size bytes; BNAM, ANIH, ANIM, KEYS, CSTM in this order (0x447140 reads them in
 * sequence without looking at the tags). CSTM: u32 pool, then per clip 'CMKL', u32 size, the block (0x4213d0); what
 * each event type does is up to the receiving class (FORMAT_ANI.md §2.4) */
int ani_load(const wchar_t *path, Ani *a, char *err, size_t errn)
{
    static const char tags[5][5] = { "BNAM", "ANIH", "ANIM", "KEYS", "CSTM" };
    const unsigned char *ch[5];
    uint32_t len[5];
    size_t size, o = 0;
    memset(a, 0, sizeof *a);
    unsigned char *d = level_read_file(path, &size, err, errn);
    if (!d) return -1;
    a->data = d;
    for (int k = 0; k < 5; k++) {
        if (o + 8 > size || memcmp(d + o, tags[k], 4) || (len[k] = rd32(d + o + 4)) > size - o - 8) goto bad;
        ch[k] = d + o + 8;
        o += 8 + (size_t)len[k];
    }
    if (len[0] < 4 || len[1] < 8) goto bad;
    a->ntrack = rd32(ch[0]);
    memcpy(&a->fps, ch[1], 4);
    a->nclip = rd32(ch[1] + 4);
    if (a->ntrack > len[0] / 4 || a->nclip > (len[1] - 8) / 12 || !(a->fps > 0) ||
        (uint64_t)a->nclip * a->ntrack * 4 > len[2])
        goto bad;
    a->name = calloc(a->ntrack ? a->ntrack : 1, sizeof *a->name);
    a->clip = calloc(a->nclip ? a->nclip : 1, sizeof *a->clip);
    if (!a->name || !a->clip) goto bad;
    for (uint32_t i = 0, p = 4; i < a->ntrack; i++) {   /* u32 n, n bytes with the NUL */
        uint32_t n;
        if (p + 4 > len[0] || !(n = rd32(ch[0] + p)) || n > len[0] - p - 4 || ch[0][p + 4 + n - 1]) goto bad;
        a->name[i] = (const char *)ch[0] + p + 4;
        p += 4 + n;
    }
    for (uint32_t c = 0; c < a->nclip; c++) {
        const unsigned char *q = ch[1] + 8 + 12 * (size_t)c;
        a->clip[c].nframes = rd32(q);
        memcpy(&a->clip[c].last, q + 4, 4);
        memcpy(&a->clip[c].duration, q + 8, 4);
    }
    a->ev = calloc(a->nclip ? a->nclip : 1, sizeof *a->ev);
    a->nev_bytes = calloc(a->nclip ? a->nclip : 1, sizeof *a->nev_bytes);
    if (!a->ev || !a->nev_bytes || len[4] < 4) goto bad;
    for (uint32_t c = 0, p = 4; c < a->nclip; c++) {   /* each block holds its n events */
        uint32_t n;
        if (p + 8 > len[4] || memcmp(ch[4] + p, "CMKL", 4) || (n = rd32(ch[4] + p + 4)) > len[4] - p - 8 || n < 4 ||
            rd32(ch[4] + p + 8) > (n - 4) / 8)
            goto bad;
        a->ev[c] = ch[4] + p + 8;
        a->nev_bytes[c] = n;
        p += 8 + n;
    }
    a->entry = ch[2];
    a->keys = ch[3];
    a->nkeys = len[3];
    for (uint32_t c = 0; c < a->nclip; c++)   /* every track's keys inside KEYS, so the samplers need no checks */
        for (uint32_t t = 0; t < a->ntrack; t++) {
            uint32_t e = rd32(a->entry + 4 * ((size_t)c * a->ntrack + t)), n = a->clip[c].nframes;
            uint64_t need = (uint64_t)n * ((e & 2 ? 8 : 0) + (e & 1 ? 12 : 0));
            if ((e & 3) && (n < 2 || (e >> 8) + need > a->nkeys)) goto bad;
        }
    return 0;
bad:
    ani_free(a);
    snprintf(err, errn, "not a .ani file, or a damaged one");
    return -1;
}

/* 0x4aa350 (ani, clip, t0, t1): none for a clip the file does not have; else every event of the clip from the first
 * on, while its time is below t1, the ones at t0 or later. The record is what the event's offset points at, up to the
 * block's end (the listeners read 4..24 bytes of it) */
int ani_events(const Ani *a, int32_t clip, float t0, float t1, AniEventFn fn, void *user)
{
    if (!a || clip < 0 || (uint32_t)clip >= a->nclip) return 0;
    const unsigned char *b = a->ev[clip];
    uint32_t n = rd32(b), size = a->nev_bytes[clip];
    int sent = 0;
    for (uint32_t i = 0; i < n; i++) {
        AniEvent e;
        memcpy(&e.time, b + 4 + 8 * (size_t)i, 4);
        if (!(e.time < t1)) break;
        if (e.time < t0) continue;
        uint32_t off = (uint32_t)b[8 + 8 * i] | (uint32_t)b[9 + 8 * i] << 8;
        e.clip = clip;
        e.type = (uint32_t)b[10 + 8 * i] | (uint32_t)b[11 + 8 * i] << 8;
        e.rec = b + 4 + off;
        e.nrec = 4 + off <= size ? size - 4 - off : 0;
        if (!e.nrec) e.rec = NULL;
        fn(user, &e);
        sent++;
    }
    return sent;
}

void ani_bind(const Ani *a, const InsModel *m, const Mb2 *names, int32_t *bind)
{
    for (uint32_t k = 0; k < m->nnode; k++) {
        uint32_t id = m->node[k].id;
        const char *nm = names && id < names->n ? names->name[id] : NULL;
        bind[k] = -1;
        for (uint32_t t = 0; nm && t < a->ntrack; t++)
            if (!strcmp(a->name[t], nm)) {
                bind[k] = (int32_t)t;
                break;
            }
    }
}

/* ---- the samplers ---- */
static int32_t s21(uint32_t v)
{
    v &= 0x1fffff;
    return v & 0x100000 ? (int32_t)v - 0x200000 : (int32_t)v;
}

static void key_quat(const unsigned char *p, float q[4])   /* 0x4218f0: three signed 21-bit components, 2^-19 */
{
    uint32_t a = rd32(p), b = rd32(p + 4);
    q[0] = (float)s21(a >> 11) * (1.0f / 524288.0f);
    q[1] = (float)s21(((a & 0x7ff) << 10) | (b >> 22)) * (1.0f / 524288.0f);
    q[2] = (float)s21(b) * (1.0f / 524288.0f);
    float w = 1 - ((q[2] * q[2] + q[1] * q[1]) + q[0] * q[0]);   /* the x87's order */
    q[3] = sqrtf(w > 0 ? w : 0);   /* the original takes no fabs; no key needs one (FORMAT_ANI.md §2.3) */
}

/* the slerps in float, in the original's order (the x87 at 24 bits rounds each operation to a float; fpatan and fsin
 * keep their extended result, taken here in double until the next operation). Past |dot| 0.999 a lerp with b's sign,
 * else b turned to the short arc (|a - b|^2 > |a + b|^2, both summed w, z, y, x) and the slerp of sin((1 - r) th) / s,
 * sin(r th) / s. The two differ only in the order of their dot products: the samplers' 0x4214c0 (and 0x43f1d0) sum
 * w, z, x, y both times; the blender's 0x442410 x, z, y, w first and z, y, x, w after the turn */
static float dot_wzxy(const float a[4], const float b[4])
{
    return ((b[3] * a[3] + b[2] * a[2]) + b[0] * a[0]) + b[1] * a[1];
}

static void slerp(const float a[4], const float b[4], float r, float out[4], int blender)
{
    float d = blender ? ((a[0] * b[0] + a[2] * b[2]) + a[1] * b[1]) + b[3] * a[3] : dot_wzxy(a, b);
    if (d > 0.999f || d < -0.999f) {   /* 0x4bbda8, 0x4bbf6c */
        float u = 1 - r;
        for (int k = 0; k < 4; k++) out[k] = d > 0 ? u * a[k] + r * b[k] : u * a[k] - r * b[k];
        return;
    }
    float dm[4], dp[4], c[4];
    for (int k = 0; k < 4; k++) dm[k] = a[k] - b[k], dp[k] = a[k] + b[k];
    float sm = ((dm[3] * dm[3] + dm[2] * dm[2]) + dm[1] * dm[1]) + dm[0] * dm[0];
    float sp = ((dp[3] * dp[3] + dp[2] * dp[2]) + dp[1] * dp[1]) + dp[0] * dp[0];
    for (int k = 0; k < 4; k++) c[k] = sm > sp ? -b[k] : b[k];
    d = blender ? ((c[2] * a[2] + c[1] * a[1]) + c[0] * a[0]) + c[3] * a[3] : dot_wzxy(a, c);
    float s = sqrtf(fabsf(1 - d * d));
    double th = atan2((double)s, (double)d);   /* fpatan */
    float k0 = 1 - r, k1 = r;   /* s = 0: the port's guard */
    if (s != 0) {
        k0 = (float)(sin((double)(float)((double)(1 - r) * th)) / (double)s);
        k1 = (float)(sin((double)(float)(th * (double)r)) / (double)s);
    }
    for (int k = 0; k < 4; k++) out[k] = a[k] * k0 + k1 * c[k];
}

/* 0x442410, the blender's */
void ani_slerp(const float a[4], const float b[4], float r, float out[4])
{
    slerp(a, b, r, out, 1);
}

/* frame f and the fraction r at t (both samplers, FORMAT_ANI.md §3.1); the clamps are the port's: the caller keeps t
 * inside the clip, as the original's clock does */
static uint32_t frame_at(const Ani *a, const AniClip *c, float t, float *r)
{
    float ff = floorf(t * a->fps);
    if (ff < 0) ff = 0;
    if (ff > (float)(c->nframes - 2)) ff = (float)(c->nframes - 2);
    uint32_t f = (uint32_t)ff;
    float d = t - (float)f / a->fps;
    if (f == c->nframes - 2) *r = c->last >= 0.0016f ? d / c->last : 0;   /* 0x4bbf70 */
    else *r = d * a->fps;
    return f;
}

/* 0x4214c0 / 0x4217d0 for one track: rot and pos filled, flags returned (2 = rotation, 1 = position). The position
 * takes r x 100 first: (100 - 100 r) k0 + 100 r k1 */
static uint32_t sample(const Ani *a, int clip, int32_t track, float t, float q[4], float p[3])
{
    const AniClip *c = &a->clip[clip];
    uint32_t e = rd32(a->entry + 4 * ((size_t)clip * a->ntrack + (uint32_t)track)), off = e >> 8;
    float r;
    uint32_t f = frame_at(a, c, t, &r);
    if (e & 2) {   /* the short-arc slerp of the .ins sampler 0x43f1d0 (FORMAT_ANI.md §3.2) */
        float q0[4], q1[4];
        key_quat(a->keys + off + 8 * (size_t)f, q0);
        key_quat(a->keys + off + 8 * (size_t)f + 8, q1);
        slerp(q0, q1, r, q, 0);
    }
    if (e & 1) {   /* x 100 (0x4bb258): metres to centimetres */
        const unsigned char *k0 = a->keys + off + (e & 2 ? 8 * (size_t)c->nframes : 0) + 12 * (size_t)f;
        float r1 = r * 100.0f, r0 = 100.0f - r1;
        for (int k = 0; k < 3; k++) {
            float u, v;
            memcpy(&u, k0 + 4 * k, 4);
            memcpy(&v, k0 + 12 + 4 * k, 4);
            p[k] = r1 * v + r0 * u;
        }
    }
    return e & 3;
}

/* ---- the pose walk 0x43e730 ---- */
typedef struct {
    const Ani *a;
    const int32_t *bind;
    const InsModel *m;
    const Mb2 *names;
    int clip;
    float t;
    Mat34 *out;
    AniBlend *blend;         /* inst+0x90, NULL = none */
    float w;                 /* the new pose's share, 1 - +0x10 / +0xc; 1 = not blending */
} AWalk;

/* 0x43f1d0 / 0x43ec80 for an animation id: 0 when it is not one of the file's clips */
static uint32_t sample_anim(const AWalk *w, int32_t anim, int32_t track, float t, float q[4], float p[3])
{
    int clip = anim - 1000;
    if (anim < 1000 || (uint32_t)clip >= w->a->nclip || w->a->clip[clip].nframes < 2) return 0;
    return sample(w->a, clip, track, t, q, p);
}

/* 0x441f70's layers, for node k (track tr) when one of them has a bit of its N+0x1c: per such layer the rotation is
 * slerp(a1 at t1, a0 at t0, 1 - w) (0x442410 into 0x5d2b30) and the position (1 - w) a0 + w a1, a failed sample
 * giving the identity or 0; the last such layer wins. The rotation counts as found and the position not (its flag
 * stays 0: the walk takes the node's offset from its parent), though the position goes to the slot set. 0 = none */
static int layer_node(const AWalk *w, const InsNode *n, int32_t tr, float q[4], float p[3])
{
    const AniBlend *b = w->blend;
    int hit = 0;
    for (uint32_t i = 0; i < b->nlayer; i++) {
        const AniLayer *l = &b->layer[i];
        if (l->bit == -1 || !(n->mask & (1u << (l->bit & 31)))) continue;
        float q0[4], p0[3], q1[4], p1[3];
        uint32_t h0 = sample_anim(w, l->a0, tr, l->t0, q0, p0), h1 = sample_anim(w, l->a1, tr, l->t1, q1, p1);
        if (!(h0 & 2)) q0[0] = q0[1] = q0[2] = 0, q0[3] = 1;
        if (!(h1 & 2)) q1[0] = q1[1] = q1[2] = 0, q1[3] = 1;
        if (!(h0 & 1)) p0[0] = p0[1] = p0[2] = 0;
        if (!(h1 & 1)) p1[0] = p1[1] = p1[2] = 0;
        ani_slerp(q1, q0, 1 - l->w, q);
        for (int c = 0; c < 3; c++) p[c] = (1 - l->w) * p0[c] + l->w * p1[c];
        hit = 1;
    }
    return hit;
}

/* 0x441f70 for node k with a track: no rotation found gives the identity and a zero position (0x4cb428, 0x50d38c;
 * the data has no track with a position and no rotation); has & 4: a layer's result, whose position is kept. While
 * blending, the rotation is the slerp from the slot the blend started from and the position the lerp; then the result
 * goes to the slot set +0x1c */
static void blend_node(const AWalk *w, uint32_t k, uint32_t has, float q[4], float p[3])
{
    AniBlend *b = w->blend;
    if (!(has & 2)) q[0] = q[1] = q[2] = 0, q[3] = 1, p[0] = p[1] = p[2] = 0;
    if (!(has & 5)) p[0] = p[1] = p[2] = 0;   /* the original leaves what the failed sampler wrote; never read */
    if (b->left > 0) {   /* f = +0x10 / +0xc: the rotation slerp(old, q, 1 - f), the position f old + (1 - f) p */
        const float *o = b->slot[!b->cur][k];
        float f = b->left / b->dur, r = 1 - f;
        ani_slerp(o, q, r, q);
        for (int c = 0; c < 3; c++) p[c] = f * o[4 + c] + r * p[c];
    }
    float *d = b->slot[b->cur][k];
    memcpy(d, q, 4 * sizeof *q);
    memcpy(d + 4, p, 3 * sizeof *p);
}

static char aname0(const AWalk *w, const InsNode *n)
{
    return w->names && n->id < w->names->n && w->names->name[n->id] ? w->names->name[n->id][0] : 0;
}

/* Per node, in model space: '~' passes its parent's matrix to its children, kind 0x80 is skipped with its subtree.
 * Otherwise the rotation is the track's (built from (-x, -y, -z, w) with y and z exchanged: the file is Y-up, 0x43e9a7)
 * and not composed with the parent's; without one the parent's rotation. The translation is the track's position
 * (x, y, z) -> (-x, -z, y); without one, the node's tail minus that of its nearest ancestor not named '~', turned and
 * moved by the parent; with neither the parent's. A node with no track and no such ancestor keeps its parent's
 * matrix. */
static void awalk(AWalk *w, int32_t i, const Mat34 *parent, int depth)
{
    const InsModel *m = w->m;
    for (uint32_t guard = 0; i >= 1 && (uint32_t)i <= m->nnode && guard <= m->nnode; guard++) {
        const InsNode *n = &m->node[i - 1];
        Mat34 *o = &w->out[i];
        *o = *parent;
        if (aname0(w, n) == '~') {
            if (depth < 256) awalk(w, n->first_child, parent, depth + 1);
        } else if (!(n->flags & 0x80)) {
            float q[4], p[3], off[3];
            uint32_t has = 0;
            if (w->bind[i - 1] >= 0) {
                int own = w->blend && (uint32_t)(i - 1) < w->blend->nnode;
                if (own && w->blend->nlayer && layer_node(w, n, w->bind[i - 1], q, p)) {
                    blend_node(w, (uint32_t)(i - 1), 2 | 4, q, p);
                    has = 2;
                } else {
                    has = sample(w->a, w->clip, w->bind[i - 1], w->t, q, p);
                    if (own) blend_node(w, (uint32_t)(i - 1), has, q, p);
                }
            }
            int hoff = 0;
            if (!(has & 1)) {
                int32_t j = n->parent;
                while (j >= 1 && (uint32_t)j <= m->nnode && aname0(w, &m->node[j - 1]) == '~') j = m->node[j - 1].parent;
                if (j >= 1 && (uint32_t)j <= m->nnode) {
                    for (int c = 0; c < 3; c++) off[c] = n->tail[c] - m->node[j - 1].tail[c];
                    hoff = 1;
                }
            }
            if (has & 2) {   /* 0x43e9a7, in its order: s x, s y, s z first, then each product with one of them */
                float x = -q[0], y = -q[1], z = -q[2], qw = q[3], nn = ((qw * qw + z * z) + y * y) + x * x;
                float s = nn != 0 ? 2.0f / nn : 1.0f;   /* 0x4bbdc0 */
                float sx = s * x, sy = s * y, sz = s * z;
                float xx = sx * x, yy = sy * y, zz = sz * z, xy = sy * x, xz = sz * x, yz = sz * y;
                float wx = qw * sx, wy = qw * sy, wz = qw * sz;
                /* the row-vector rows of aniparse.quat_matrix, stored as columns */
                float R[3][3] = { { 1 - (yy + zz), xz - wy, -(xy + wz) },
                                  { xz + wy, 1 - (xx + yy), -(yz - wx) },
                                  { -(xy - wz), -(yz + wx), 1 - (xx + zz) } };
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++) o->m[r][c] = R[c][r];
            }
            if (has & 1) {
                o->m[0][3] = -p[0], o->m[1][3] = -p[2], o->m[2][3] = p[1];
            } else if (hoff) {   /* 0x43e93d: z, y, x */
                for (int r = 0; r < 3; r++)
                    o->m[r][3] = ((off[2] * parent->m[r][2] + off[1] * parent->m[r][1]) + off[0] * parent->m[r][0]) +
                                 parent->m[r][3];
            } else if (has & 2) {   /* 0x43e990: a rotation and no offset puts the node at 0 */
                o->m[0][3] = o->m[1][3] = o->m[2][3] = 0;
            }
            if (depth < 256) awalk(w, n->first_child, o, depth + 1);
        }
        i = n->next_sibling;
    }
}

void ani_pose(const Ani *a, const int32_t *bind, const InsModel *m, const Mb2 *names, int clip, float t,
              const Mat34 *base, Mat34 *out)
{
    ani_pose_blend(a, bind, m, names, clip, t, NULL, 1, base, out);
}

void ani_pose_blend(const Ani *a, const int32_t *bind, const InsModel *m, const Mb2 *names, int clip, float t,
                    AniBlend *b, float wt, const Mat34 *base, Mat34 *out)
{
    Mat34 id;
    memset(&id, 0, sizeof id);
    id.m[0][0] = id.m[1][1] = id.m[2][2] = 1;
    for (uint32_t i = 0; i <= m->nnode; i++) out[i] = id;
    if (a && bind && clip >= 0 && (uint32_t)clip < a->nclip && a->clip[clip].nframes >= 2) {
        AWalk w = { a, bind, m, names, clip, t, out, b, wt < 0 ? 0 : wt };
        awalk(&w, (int32_t)m->first_top, &id, 0);
    }
    for (uint32_t i = 1; i <= m->nnode; i++) {   /* base . model */
        Mat34 r;
        for (int y = 0; y < 3; y++)
            for (int x = 0; x < 4; x++) {   /* engine row x of the model times the base: 0x443d8d sums its products
                                             * k = 2, 1, 0, except row 1's columns 1 and 2 and row 3's column 0
                                             * (k = 0, 2, 1) */
                const float *bm = base->m[y];
                float p0 = out[i].m[0][x] * bm[0], p1 = out[i].m[1][x] * bm[1], p2 = out[i].m[2][x] * bm[2];
                r.m[y][x] = (x == 1 && y > 0) || (x == 3 && y == 0) ? (p0 + p2) + p1 : (p2 + p1) + p0;
                if (x == 3) r.m[y][3] += bm[3];
            }
        out[i] = r;
    }
    out[0] = *base;
}

/* ---- the pose blender inst+0x90 (0x441dc0 .. 0x442410) ---- */
AniBlend *ani_blend_new(uint32_t nnode)
{
    AniBlend *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->nnode = nnode;
    b->dur = -1;   /* 0x441e50 */
    b->count_now = -1;
    b->last = -1;
    for (int k = 0; k < 2; k++) {   /* operator new leaves them as they come; the port starts them at the identity */
        if (!(b->slot[k] = calloc(nnode ? nnode : 1, sizeof *b->slot[k]))) {
            ani_blend_free(b);
            return NULL;
        }
        for (uint32_t i = 0; i < nnode; i++) b->slot[k][i][3] = 1;
    }
    return b;
}

void ani_blend_free(AniBlend *b)
{
    if (!b) return;
    free(b->slot[0]);
    free(b->slot[1]);
    free(b);
}

void ani_blend_autos(AniBlend *b, const AniAuto *t, uint32_t n)
{
    if (!b) return;
    b->autos = t;
    b->nauto = n;
}

void ani_blend_layer(AniBlend *b, const AniLayer *l)
{
    if (b && b->nlayer < 16) b->layer[b->nlayer++] = *l;
}

void ani_blend_layers_clear(AniBlend *b)
{
    if (b) b->nlayer = 0;
}

void ani_blend_start(AniBlend *b, float t, float now)
{
    if (!b || b->dur == b->left) return;   /* +0xc == +0x10: started and not yet counted down */
    b->dur = b->left = t;
    b->start = now;
    b->cur = !b->cur;
}
