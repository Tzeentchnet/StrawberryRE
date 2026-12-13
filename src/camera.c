/* camera.c - the game camera (ROADMAP Phase 5, docs/CAMERA.md): camera 0's free holder (0x4da4f0, vtable 0x4bbd64)
 * and the scripts' holder (0x4dbac0, vtable 0x4bbd5c), their motion manager, kinds 2, 6 and 10, the interpolators,
 * and messages 500..564 (0x40d260). Not ported: kinds 1 (the free camera's input), 3 and 4 (522, 527: along a path),
 * 5 (523, 530), 7 (524, an animation) and 9 (525), messages 505's zoom from a script (none sends it), 520, 540..542;
 * the free holder's yaw and pitch (input), the shake 0x40e720; the stick's part of 0x44bc40 but MG_02's.
 * The x87 runs at 24 bits (control word 0x007f, PLAYER_MOVE.md §8.5), so every operation rounds to a float: the port
 * computes in float, in the original's order. fsin, fcos and fpatan are not rounded until the next operation or
 * store, so their results stay double up to there.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "camera.h"
#include "way.h"
#include <math.h>
#include <string.h>

#define CAM_FREE 0
#define CAM_SCRIPT 1
#define CAM_CINE 2

/* ---- CCactusInterpolator ---- */

static void ip_init(CamInterp *ip)   /* 0x4134d0 */
{
    memset(ip, 0, sizeof *ip);
}

static void ip_start(CamInterp *ip, float len, int fn, const float from[3], const float *to)   /* 0x4134e0 */
{
    ip->len = len;
    ip->t = 0;
    ip->by_speed = 0;
    ip->fn = fn;
    memcpy(ip->from, from, sizeof ip->from);
    ip->to = to;
    ip->state = len < 9.999999747378752e-05f ? 2 : 1;
}

static void ip_start_speed(CamInterp *ip, float speed, int fn, const float from[3], const float *to)   /* 0x413540 */
{
    ip->len = speed;
    ip->t = 0;
    ip->by_speed = 1;
    ip->fn = fn;
    memcpy(ip->from, from, sizeof ip->from);
    ip->to = to;
    ip->state = 1;
}

static float ip_fn(int fn, float u)   /* 0x413580 */
{
    if (fn == 1) {   /* (e^u - 1) / (e - 1), each power as 2^(x log2 e): frndint, f2xm1 + 1, fscale */
        float x = (float)((double)u * 1.4426950408889634), i = rintf(x);
        float e = ldexpf((float)exp2((double)(x - i)), (int)i) - 1.0f;
        float y = (float)(1.4426950408889634 * 1.0), j = rintf(y);   /* [0x4bbe38] */
        float d = ldexpf((float)exp2((double)(y - j)), (int)j) - 1.0f;
        return e / d;
    }
    if (fn == 2) return (float)log10((double)(u * 9.0f + 1.0f));   /* 0x4bbe04; fyl2x of lg 2 */
    return u;
}

/* 0x413620: the value after dt more seconds into out; answers the state: 0 idle (out = *to when there is one),
 * 1 running, 2 arrived this step (out = *to; the next step answers 0) */
static int ip_step(CamInterp *ip, float dt, float out[3])
{
    if (ip->state == 0) {
        if (ip->to) memcpy(out, ip->to, 3 * sizeof(float));
        return 0;
    }
    if (ip->state == 2) {
        memcpy(out, ip->to, 3 * sizeof(float));
        ip->state = 0;
        return 0;
    }
    ip->t = ip->t + dt;
    for (int k = 0; k < 3; k++) ip->d[k] = ip->to[k] - ip->from[k];
    float u;
    if (ip->by_speed) {
        float x = ip->to[0] - ip->from[0], y = ip->to[1] - ip->from[1], z = ip->to[2] - ip->from[2];
        float len = sqrtf((z * z + y * y) + x * x);
        ip->dist = len;
        if (!(len > 0)) {
            memcpy(out, ip->to, 3 * sizeof(float));
            ip->state = 2;
            return 2;
        }
        u = ip->t / (len / ip->len);
    } else u = ip->t / ip->len;
    if (!(u < 1)) {
        memcpy(out, ip->to, 3 * sizeof(float));
        ip->state = 2;
        return 2;
    }
    float f = ip_fn(ip->fn, u);
    for (int k = 0; k < 3; k++) {
        ip->d[k] = f * ip->d[k];
        out[k] = ip->from[k] + ip->d[k];
    }
    return ip->state;
}

/* for the scripts' VarInterpolators (message 1100, 0x472ba0) */
void cam_interp_start(CamInterp *ip, float len, int fn, const float from[3], const float *to, int by_speed)
{
    if (by_speed) ip_start_speed(ip, len, fn, from, to);
    else ip_start(ip, len, fn, from, to);
}
int cam_interp_step(CamInterp *ip, float dt, float out[3]) { return ip_step(ip, dt, out); }

/* ---- the quaternion helpers ---- */

/* the 3 x 3 of 0x40f660 for q (x, y, z, w): conjugated, then scaled by 2 / |q|^2 (q need not be a unit); out[3i + j]
 * as stored. A vector v turns as v'_j = sum_i v_i out[3i + j] */
static void quat_mat(const float q[4], float out[9])
{
    float X = -q[0], Y = -q[1], Z = -q[2], W = q[3];
    float n = ((W * W + Z * Z) + Y * Y) + X * X;
    float k = n == 0 ? 1.0f : 2.0f / n;   /* 0x4bbdc0 */
    float kX = k * X, kY = k * Y, kZ = k * Z;
    float WkX = kX * W, WkY = kY * W, WkZ = kZ * W;
    float XkX = kX * X, XkY = kY * X, XkZ = kZ * X;
    float YkY = kY * Y, YkZ = kZ * Y, ZkZ = kZ * Z;
    out[0] = 1.0f - (ZkZ + YkY);
    out[3] = XkY - WkZ;
    out[6] = XkZ + WkY;
    out[1] = XkY + WkZ;
    out[4] = 1.0f - (ZkZ + XkX);
    out[7] = YkZ - WkX;
    out[2] = XkZ - WkY;
    out[5] = YkZ + WkX;
    out[8] = 1.0f - (YkY + XkX);
}

/* as its callers sum it (0x40ffab, 0x40eed9, 0x40e9a2): (m[6 + j] v.z + m[3 + j] v.y) + m[j] v.x */
static void mat_apply(const float m[9], const float v[3], float out[3])
{
    float x = (m[6] * v[2] + m[3] * v[1]) + m[0] * v[0];
    float y = (m[7] * v[2] + m[4] * v[1]) + m[1] * v[0];
    float z = (m[8] * v[2] + m[5] * v[1]) + m[2] * v[0];
    out[0] = x, out[1] = y, out[2] = z;
}

static void normalize(float v[3])   /* 0x40e8a0 */
{
    float l = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
    if (l > 0) {
        float k = 1.0f / l;
        v[0] = k * v[0], v[1] = k * v[1], v[2] = k * v[2];
    }
}

/* 0x40f300 (a, b, t, out): a turned toward b, by min(theta x t x 0.075, theta) about b x a; nearly parallel, the
 * normalized blend (1 - t) a + t b; opposite, about (0, 1, 0). The axis is not normalized, so the turn is
 * 2 atan(tan(h/2) sin theta), not h */
static void turn_toward(const float a[3], const float b[3], float t, float out[3])
{
    float d = (a[0] * b[0] + b[2] * a[2]) + b[1] * a[1];
    if (d > 0.9999f) {   /* 0x4bbdcc */
        float u = 1.0f - t;
        float v0 = u * a[0] + t * b[0], v1 = t * b[1] + u * a[1], v2 = t * b[2] + u * a[2];
        out[0] = v0, out[1] = v1, out[2] = v2;
        float l = sqrtf((v0 * v0 + v1 * v1) + v2 * v2);
        if (!(l > 0)) return;
        float inv = 1.0f / l;
        out[0] = inv * v0, out[1] = inv * v1, out[2] = inv * v2;
        return;
    }
    float ax, ay, az;
    if (d < -0.9999f) ax = 0, ay = 1, az = 0;   /* 0x4bbdc8 */
    else {
        ax = b[1] * a[2] - b[2] * a[1];
        ay = b[2] * a[0] - b[0] * a[2];
        az = b[0] * a[1] - b[1] * a[0];
    }
    double ang = atan2((double)sqrtf(fabsf(1.0f - d * d)), (double)d);
    float full = (float)ang;
    float turn = (float)(ang * (double)t) * 0.075000003f;   /* 0x4bbdc4 */
    if (turn > full) turn = full;
    float half = turn * 0.5f;   /* 0x4bbd50 */
    double sn = sin((double)half);
    float s = (float)sn, c = (float)cos((double)half);
    /* the quaternion (-s axis, c) and its matrix (0x40f660's sums, inline); the rows sum as (m0 a.x + m2 a.z) + m1 a.y */
    float qx = -(float)((double)ax * sn), qy = -(s * ay), qz = -(s * az);
    float n2 = ((c * c + qz * qz) + qy * qy) + qx * qx;
    float k = n2 == 0 ? 1.0f : 2.0f / n2;   /* 0x4bbdc0 */
    float xs = k * qx, ys = k * qy, zs = k * qz;
    float wx = c * xs, wy = c * ys, wz = c * zs, xx = xs * qx, xy = ys * qx, xz = zs * qx, yy = ys * qy,
          yz = zs * qy, zz = zs * qz;
    float m00 = 1.0f - (zz + yy), m01 = xy - wz, m02 = xz + wy;
    float m10 = xy + wz, m11 = 1.0f - (zz + xx), m12 = yz - wx;
    float m20 = xz - wy, m21 = yz + wx, m22 = 1.0f - (yy + xx);
    float r0 = (m00 * a[0] + m02 * a[2]) + m01 * a[1];
    float r1 = (m10 * a[0] + m12 * a[2]) + m11 * a[1];
    float r2 = (m20 * a[0] + m22 * a[2]) + m21 * a[1];
    out[0] = r0, out[1] = r1, out[2] = r2;
}

/* ---- kind 6, the circle ---- */

#define PI_F 3.14159274f        /* 0x4bbddc */
#define TWO_PI_F 6.28318548f    /* 0x4bbde0 */

/* 0x4474e0: the yaw of a direction, so that (cos a, 0, sin a) points along it, in [0, 2 pi] */
static float yaw_of(const float v[3])
{
    float r = TWO_PI_F - ((float)(atan2((double)v[0], (double)v[2]) + (double)PI_F) + 1.57079637f);   /* 0x4bc400 */
    if (r - 1.0f == r) return 0;
    while (r > TWO_PI_F) r = r - TWO_PI_F;
    while (r < 0) r = r + TWO_PI_F;
    return r;
}

/* 0x4473c0(a, b): +1 or -1, the way of the shorter turn from a to b */
static float turn_sign(float a, float b)
{
    float d = b - a;
    if (fabsf(d) < PI_F) return d > 0 ? 1.0f : -1.0f;
    return d < 0 ? 1.0f : -1.0f;
}

/* 0x447400(a, b): the angle between a and b, at most pi */
static float turn_dist(float a, float b)
{
    float hi = a > b ? a : b, lo = a > b ? b : a;
    float d = hi - lo;
    if (d > PI_F) return (TWO_PI_F - hi) + lo;
    return d;
}

/* 0x40fc70 (&M+0x148, dir): radius 300, no tilt, the free turn pi/2 a second, the turn 4 pi, the ray on; the angle
 * dir's when there is one */
static void circle_init(CamCircle *c, const float *dir)
{
    c->input = 0, c->h = 0;
    c->rmax = c->r = 300;   /* [0x4c5fe8] */
    c->tilt = 0;
    c->spin = 1.57079637050628662f, c->speed = 12.5663709640502930f;
    c->seek = 0, c->snap = 0, c->coll = 1;
    if (dir) c->a = yaw_of(dir);
    c->ceil_on = 0;
}

/* 0x40fd00 (dt, ctx, M, out): the angle turns toward dir's yaw (or freely by the input), the radius toward rmax, and
 * the eye is the vector raised by h plus r times (cos a, 0, sin a) tilted up about its horizontal normal. With the
 * ray on (the setter's run alone: the feed turns it off each frame) the radius is cut where the world is met */
static void circle_update(CamCircle *c, const CamHost *host, float dt, float out[3])
{
    if (!c->seek && !c->go)
        c->a = (c->spin * c->input) * dt + c->a;
    else {
        float ty = yaw_of(c->dir);
        float s = turn_sign(c->a, ty);
        float g = turn_dist(c->a, ty) * 0.318309873f;   /* 0x4bbde8: 1 / pi */
        if (g < 0.2f) g = 0.2f;   /* 0x4bbde4 */
        else if (g > 1) g = 1;
        float a = ((g * c->speed) * s) * dt + c->a;
        c->a = a;
        if (!(a < TWO_PI_F)) c->a = a - TWO_PI_F;
        if (c->a < 0) c->a = c->a + TWO_PI_F;
        if (turn_sign(c->a, ty) != s) c->a = ty;   /* past it */
        int done = 0;
        if (c->snap) c->a = ty, done = 1;
        else if (s > 0) {
            if (!(c->a < ty) && c->a - ty < PI_F) c->a = ty, done = 1;
        } else if (s < 0) {
            if (!(c->a > ty) && ty - c->a < PI_F) c->a = ty, done = 1;
        }
        if (done) c->seek = 0, c->go = 0;
    }
    if (!(c->a < TWO_PI_F)) c->a = c->a - TWO_PI_F;
    if (c->a < 0) c->a = c->a + TWO_PI_F;
    float v[3] = { (float)cos((double)c->a), 0, (float)sin((double)c->a) };
    const float dn[3] = { 0, -1, 0 };   /* 0x4103d0: v x (0, -1, 0) */
    float ax[3] = { v[1] * dn[2] - v[2] * dn[1], v[2] * dn[0] - v[0] * dn[2], v[0] * dn[1] - v[1] * dn[0] };
    float half = c->tilt * 0.5f;
    double sh = sin((double)half);   /* the axis takes the sine before it is rounded */
    float q[4] = { (float)((double)ax[0] * sh), (float)((double)ax[1] * sh), (float)((double)ax[2] * sh),
                   (float)cos((double)half) };
    float m[9];
    quat_mat(q, m);
    float rv[3];
    mat_apply(m, v, rv);
    if (c->r < c->rmax) {   /* 450 a second (0x4bbdd8) */
        c->r = dt * 450.0f + c->r;
        if (c->r > c->rmax) c->r = c->rmax;
    }
    if (c->r > c->rmax) {
        c->r = c->r - dt * 450.0f;
        if (c->r < c->rmax) c->r = c->rmax;
    }
    float off[3] = { c->r * rv[0], c->r * rv[1], c->r * rv[2] };
    float p[3] = { 0, 0, 0 };
    if (c->ref.p) memcpy(p, c->ref.p, sizeof p);
    p[1] = p[1] + c->h;
    for (int k = 0; k < 3; k++) out[k] = p[k] + off[k];
    if (!c->coll) return;
    /* the ray from the vector to the eye (0x416410): a world polygon or an object (0x40fcd0: the objects whose +8 has
     * 0x100 are passed by, not ported) cuts the radius at rmax times the hit's fraction */
    float frac, n[3];
    int hit = 0;
    if (host && host->ray) {
        int t = host->ray(host->ctx, p, out, &frac, n);
        if (t == 2 || t == 3) {
            hit = 1;
            float u[3] = { off[0], off[1], off[2] };
            float l = sqrtf((u[1] * u[1] + u[2] * u[2]) + u[0] * u[0]);   /* 0x41016b */
            if (l > 0) {
                float il = 1.0f / l;
                u[0] = il * u[0], u[1] = il * u[1], u[2] = u[2] * il;
            }
            for (int k = 0; k < 3; k++) off[k] = c->rmax * u[k], out[k] = p[k] + off[k];
            float f2, n2[3];
            t = host->ray(host->ctx, p, out, &f2, n2);
            if (t == 2 || t == 3) frac = f2;
            for (int k = 0; k < 3; k++) off[k] = frac * off[k];
            /* 0x410275: the radius is the cut offset's length; the offset is then its unit vector times it again */
            l = sqrtf((off[1] * off[1] + off[2] * off[2]) + off[0] * off[0]);
            c->r = l;
            if (l > 0) {
                float il = 1.0f / l;
                off[0] = off[0] * il, off[1] = il * off[1], off[2] = il * off[2];
            }
            for (int k = 0; k < 3; k++) off[k] = l * off[k];
            for (int k = 0; k < 3; k++) out[k] = p[k] + off[k];
        }
    }
    if (c->ceil_on && out[1] > c->ceil_y) out[1] = c->ceil_y;
    if (hit)   /* 5 along the plane's normal (0x4bbdd4) */
        for (int k = 0; k < 3; k++) out[k] = n[k] * 5.0f + out[k];
    /* then the sphere push 0x415360(out, 10): not ported (the setter's eye is the next frame's no more) */
}

/* ---- kind 3, the slide along a trajectory (0x410c70) ---- */

/* 0x4402d0(vec, out, 0, -1, 1) */
static void path_nearest(const CamPath *p, const float *v, float out[3])
{
    float q[3] = { 0, 0, 0 };
    if (v) memcpy(q, v, sizeof q);
    if (p->pt && p->n > 0) poly_nearest(p->pt, p->n, q, out, 0, -1, 1);
}

static void slide_update(CamSlide *s, float dt, float out[3])
{
    switch (s->state) {
    case 0:
        path_nearest(&s->path, s->ref.p, s->last);
        path_nearest(&s->path, s->ref.p, s->to);
        s->state = 1;
        /* fall through */
    case 1:   /* toward the nearest point now, at the speed, from where the eye was */
        path_nearest(&s->path, s->ref.p, s->to);
        ip_start_speed(&s->ip, s->speed, 0, s->last, s->to);
        if (ip_step(&s->ip, dt, out) == 1) s->state = 2;
        break;
    case 2:   /* on to that point; then aim again */
        if (ip_step(&s->ip, dt, out) == 2) s->state = 1;
        break;
    }
    memcpy(s->last, out, sizeof s->last);
}

/* ---- kind 5, the rail (0x4108a0) ---- */

/* 0x410a90(out, M): its point and segment + 1 (0 = none: the eye stays) */
static int32_t rail_point(const CamRail *r, float out[3])
{
    float q[3], v[3] = { 0, 0, 0 };
    if (r->ref.p) memcpy(v, r->ref.p, sizeof v);
    path_nearest(&r->path, r->ref.p, q);
    float dx = v[0] - q[0], dy = v[1] - q[1], dz = v[2] - q[2];
    float L = sqrtf((dz * dz + dy * dy) + dx * dx);
    float k = L > r->pull ? r->pull / L : 1.0f;
    float px = dx * k + q[0], pz = q[2] + dz * k;
    for (int32_t i = 0; i + 1 < r->path.n; i++) {
        const float *c = r->path.pt[i], *nx = r->path.pt[i + 1];
        float ex = nx[0] - c[0], ey = nx[1] - c[1], ez = nx[2] - c[2];
        float l = sqrtf((ez * ez + ey * ey) + ex * ex);
        if (l > 0) {
            float il = 1.0f / l;
            ex = ex * il, ey = ey * il, ez = ez * il;
        }
        float ux = q[0] - c[0], uy = q[1] - c[1], uz = q[2] - c[2];
        float m = sqrtf((uz * uz + uy * uy) + ux * ux);
        if (m > 0) {
            float im = 1.0f / m;
            ux = ux * im, uy = uy * im, uz = uz * im;
        }
        if ((uz * ez + uy * ey) + ux * ex > 0.999000013f) {   /* 0x4bbda8 */
            float b = -r->back;
            out[0] = ex * b + px;
            out[1] = q[1];
            out[2] = ez * b + pz;
            return i + 1;
        }
    }
    return 0;
}

static void rail_update(CamRail *r, float dt, float out[3])
{
    switch (r->state) {
    case 0:
        path_nearest(&r->path, r->ref.p, r->from);
        path_nearest(&r->path, r->ref.p, r->to);
        r->state = 1;
        r->seg = rail_point(r, r->to);
        /* fall through */
    case 1: {
        float p[3];
        int32_t s = rail_point(r, p);
        if (!s) return;
        if (r->seg != s) {   /* a new segment: glide there over c s */
            memcpy(r->to, p, sizeof r->to);
            ip_start(&r->ip, r->len, 0, r->from, r->to);
            if (ip_step(&r->ip, dt, out) == 1) {
                r->state = 2, r->seg = s;
                return;
            }
            memcpy(r->from, out, sizeof r->from);
        } else {
            memcpy(out, p, 3 * sizeof *out);
            memcpy(r->from, p, sizeof r->from);
        }
        r->seg = s;
        break;
    }
    case 2:
        rail_point(r, r->to);
        if (ip_step(&r->ip, dt, out) == 2) {
            r->state = 1;
            memcpy(r->from, out, sizeof r->from);
        }
        break;
    }
}

/* ---- kind 10, the 2DCAMERA ---- */

/* 0x40e930 (&M+0x17c, axis): the follow's start */
static void follow_init(CamMotion *m, const float axis[3])
{
    CamFollow *d = &m->fol;
    d->lock = 0;
    d->bwd = m->bwd;
    d->acc = 0;
    m->r190 = 1;
    m->r194 = 1;
    d->coef = 0.5f;
    {
        float q[4] = { 0, (float)-sin(0.7853999733924866), 0, (float)cos(0.7853999733924866) };   /* [0x4bbdb0] */
        float r[9];
        quat_mat(q, r);
        mat_apply(r, axis, d->side0);
    }
    memcpy(d->d, axis, sizeof d->d);
    d->ht[0] = 0, d->ht[1] = 200, d->ht[2] = 0;
    ip_start(&d->iht, 1, 2, d->ht, d->ht);
    d->hc[0] = 0, d->hc[1] = 200, d->hc[2] = 0;
    ip_start(&d->ihc, 1, 2, d->hc, d->hc);
    d->dist[0] = 800, d->dist[1] = 0, d->dist[2] = 0;
    ip_start(&d->idist, 1, 2, d->dist, d->dist);
    d->front[0] = 200, d->front[1] = 0, d->front[2] = 0;
    ip_start(&d->ifront, 1, 2, d->front, d->front);
    d->back[0] = 0, d->back[1] = 0, d->back[2] = 0;
    ip_start(&d->iback, 1, 2, d->back, d->back);
    d->blend[0] = 200, d->blend[1] = 0, d->blend[2] = 0;
    ip_start(&d->iblend, 1, 2, d->blend, d->blend);
}

/* 0x450cb0 (her restart after the init script, from 0x44b6a0): her start (vt 8), then, with no saved camera (her
 * +0x420, which SavePos.bin's restore sets: not ported), 0x40e930 on the selected holder's motion with her +0x40.
 * So a 2DCAMERA an init script's 528 started from her .ins axis starts again from her facing on the Way (Garden:
 * (0, 0, -1), then (-0.568, 0, 0.823)), whatever the holder's kind */
void cam_restart(Camera *c, const float axis[3])
{
    follow_init(&c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT].m, axis);
}

CamFollow *cam_follow(Camera *c)
{
    return &c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT].m.fol;
}

/* 0x40eb10 (p, v, kind, n): message 560 [cam, p, v, kind, n]; v = -1 is the default. Each value glides from where
 * its interpolator is: kind 0 at n per second, 1..3 over n / 100 s (linear, exp, log) */
static void follow_param(CamFollow *d, int32_t p, int32_t v, int32_t kind, int32_t n)
{
    CamInterp *ip;
    float *vec, cur[3];
    switch (p) {
    case 0: ip = &d->idist; vec = d->dist;
        ip_step(ip, 0, cur);
        vec[0] = v == -1 ? 800.0f : (float)v, vec[1] = vec[2] = 0;
        break;
    case 1: ip = &d->iht; vec = d->ht;
        ip_step(ip, 0, cur);
        vec[0] = 0, vec[1] = v == -1 ? 200.0f : (float)v, vec[2] = 0;
        break;
    case 2: ip = &d->ihc; vec = d->hc;
        ip_step(ip, 0, cur);
        vec[0] = 0, vec[1] = v == -1 ? 200.0f : (float)v, vec[2] = 0;
        break;
    case 3:
        d->coef = v == -1 ? 0.5f : (float)v * 0.009999999776482582f;
        if (!(d->coef > 0.019999999552965164f)) d->coef = 0;
        return;
    case 4: ip = &d->ifront; vec = d->front;
        ip_step(ip, 0, cur);
        vec[0] = v == -1 ? 200.0f : (float)v, vec[1] = vec[2] = 0;
        break;
    case 5: ip = &d->iback; vec = d->back;
        ip_step(ip, 0, cur);
        vec[0] = v == -1 ? 0.0f : (float)v, vec[1] = vec[2] = 0;
        break;
    default: return;
    }
    switch (kind) {
    case 0: ip_start_speed(ip, (float)n, 0, cur, vec); break;
    case 1: ip_start(ip, (float)n * 0.009999999776482582f, 0, cur, vec); break;
    case 2: ip_start(ip, (float)n * 0.009999999776482582f, 1, cur, vec); break;
    case 3: ip_start(ip, (float)n * 0.009999999776482582f, 2, cur, vec); break;
    }
}

/* 0x40ed60 (dt, ctx, M, out) */
static void follow_update(CamMotion *m, float dt, float out[3])
{
    CamFollow *d = &m->fol;
    float w[3] = { m->w[0], m->w[1], m->w[2] };
    float *tg = m->target.p;
    if ((m->bwd != 0) != (d->bwd != 0))
        for (int k = 0; k < 3; k++) d->d[k] = d->d[k] * -1.0f;
    d->acc = d->acc + dt;
    if (d->acc > 0) {   /* each step turns d toward w and writes w: after the first, w is d */
        do {
            turn_toward(d->d, w, d->coef, w);
            memcpy(d->d, w, sizeof d->d);
            d->acc = d->acc - 0.0020000000949949026f;
        } while (d->acc > 0);
    }
    float sgn = m->bwd ? 1.0f : -1.0f;
    {   /* 0x40ee47: its own sum, z first */
        float l = sqrtf((w[2] * w[2] + w[1] * w[1]) + w[0] * w[0]);
        if (l > 0) {
            float il = 1.0f / l;
            w[0] = il * w[0], w[1] = w[1] * il, w[2] = w[2] * il;
        }
    }
    float side[3];
    {
        float q[4] = { 0, (float)sin(0.7853999733924866) * sgn, 0, (float)cos(0.7853999733924866) };
        float r[9];
        quat_mat(q, r);
        mat_apply(r, w, side);
    }
    ip_step(&d->idist, dt, d->dcur);
    float k = m->r190 * d->dcur[0];
    float vk[3] = { side[0] * k, side[1] * k, side[2] * k };
    float t[3] = { tg[0], tg[1], tg[2] };
    ip_step(&d->ihc, dt, d->hcur);
    for (int i = 0; i < 3; i++) d->hcur[i] = m->r194 * d->hcur[i];
    float px = t[0] + d->hcur[0], py = t[1] + d->hcur[1], pz = t[2] + d->hcur[2];
    out[0] = vk[0] + px;
    out[1] = py + vk[1];
    out[2] = pz + vk[2];
    float ht[3], blend[3], front[3], back[3];
    ip_step(&d->iht, dt, ht);
    for (int i = 0; i < 3; i++) tg[i] = ht[i] + tg[i];
    ip_step(&d->iblend, dt, blend);
    ip_step(&d->ifront, dt, front);
    ip_step(&d->iback, dt, back);
    if (m->bwd) {
        memcpy(d->blend, back, sizeof d->blend);
        if (!d->bwd) {
            ip_start(&d->iblend, 2.0f, 2, blend, d->blend);
            d->bwd = 1;
        }
    } else {
        memcpy(d->blend, front, sizeof d->blend);
        if (d->bwd) {
            ip_start(&d->iblend, 2.0f, 2, blend, d->blend);
            d->bwd = 0;
        }
    }
    float b = -blend[0];
    float lead[3] = { b * w[0], b * w[1], b * w[2] };
    if (m->bwd)
        for (int i = 0; i < 3; i++) lead[i] = lead[i] * -1.0f;
    for (int i = 0; i < 3; i++) {
        tg[i] = lead[i] + tg[i];
        out[i] = lead[i] + out[i];
    }
    if (d->lock && (d->mask & 1)) out[1] = d->locked[1];
    else d->locked[1] = out[1];
    if (d->lock && (d->mask & 2)) out[0] = d->locked[0], out[2] = d->locked[2];
    else d->locked[0] = out[0], d->locked[2] = out[2];
}

/* ---- the motion manager ---- */

/* 0x40df10: the kind's update (dt 0 at each setter's call) */
static void motion_run(CamMotion *m, const CamHost *host, float dt)
{
    switch (m->kind) {
    case 2:   /* 0x410d40: at the instance */
        if (m->pos.p) memcpy(m->out, m->pos.p, sizeof m->out);
        break;
    case 3: slide_update(&m->slide, dt, m->out); break;
    case 5: rail_update(&m->rail, dt, m->out); break;
    case 6: circle_update(&m->circ, host, dt, m->out); break;
    case 10: follow_update(m, dt, m->out); break;
    default: break;
    }
}

static void holder_init(CamHolder *h)   /* 0x40dc20, then 0x40e2d0 (the scripts') or 0x40f8f0 (the free one) */
{
    memset(h, 0, sizeof *h);
    h->r[0] = 1, h->u[1] = 1, h->f[2] = 1;
    ip_init(&h->ieye);
    ip_init(&h->ifov);
    ip_init(&h->ilook);
    h->fov = h->fov0 = 80;
    h->m.pos.slot = h->m.target.slot = h->m.circ.ref.slot = h->m.slide.ref.slot = h->m.rail.ref.slot = -1;
    h->look.slot = -1;
    h->up[1] = 1;
}

void cam_init(Camera *c)
{
    memset(c, 0, sizeof *c);
    holder_init(&c->h[CAM_FREE]);
    holder_init(&c->h[CAM_SCRIPT]);
    holder_init(&c->h[CAM_CINE]);
    c->cine = -1;
}

/* 0x40de20 (ctx, dt): the fov's glide (else the fov is 501's), the motion, the eye (503's glide toward the motion's) */
static void holder_motion(CamHolder *h, const CamHost *host, float dt)
{
    float v[3];
    h->fov = ip_step(&h->ifov, dt, v) ? v[0] : h->fov0;
    if (h->eye_mode == 0) {
        motion_run(&h->m, host, dt);
        memcpy(h->eye, h->m.out, sizeof h->eye);
    } else if (h->eye_mode == 1) {
        motion_run(&h->m, host, dt);
        float e[3];
        if (ip_step(&h->ieye, dt, e) == 2) h->eye_mode = 0;
        memcpy(h->eye, e, sizeof h->eye);
    }
}

/* 0x40e760: the shake, what the scripts' holder adds to the point its axes look at. With a step left by its timer
 * (+0x1634 > 0) the clock +0x1630 takes it; while the clock is not past the length T (+0x162c), with k = 1 / (T + 1)
 * and d the distance from the eye to the look-at: y = sin(50 t) x d x (1 / (t + 1) - k) x A / (1 - k), so a swing
 * of A x d at the start that dies out at T, at 50 rad/s. Without a step, or past T, nothing */
static void shake_step(CamHolder *h, float out[3])
{
    out[0] = out[1] = out[2] = 0;
    h->shake_on = 0;
    if (!(h->shake_dt > 0)) return;
    h->shake_t = h->shake_dt + h->shake_t;
    h->shake_dt = 0;
    if (h->shake_t > h->shake_len) return;
    h->shake_on = 1;
    float dx = h->at[0] - h->eye[0], dy = h->at[1] - h->eye[1], dz = h->at[2] - h->eye[2];
    float k = 1.0f / (h->shake_len + 1.0f);
    float d = sqrtf((dz * dz + dy * dy) + dx * dx);
    float a = ((d * (1.0f / (h->shake_t + 1.0f) - k)) * h->shake_amp) / (1.0f - k);
    out[1] = (float)(sin((double)(h->shake_t * 50.0f)) * (double)a);   /* 0x4bbdac; the sine is not rounded first */
}

void cam_shake(Camera *c, float len, float amp)   /* 0x40e720 */
{
    CamHolder *h = &c->h[CAM_SCRIPT];
    h->shake_len = len;
    h->shake_amp = amp;
    h->shake_t = 0;
}

void cam_shake_step(Camera *c, float dt)   /* 0x40e750 */
{
    c->h[CAM_SCRIPT].shake_dt = dt;
}

/* the scripts' holder's frame, 0x40e3e0 */
static void holder_script(CamHolder *h, const CamHost *host, float dt)
{
    holder_motion(h, host, dt);
    if (h->look_mode == 0) {
        if (h->look.p) memcpy(h->at, h->look.p, sizeof h->at);
        for (int k = 0; k < 3; k++) h->at[k] = h->at[k] + h->off[k];
    } else if (h->look_mode == 1) {
        for (int k = 0; k < 3; k++) h->tgt[k] = h->look.p ? h->look.p[k] : 0;
        for (int k = 0; k < 3; k++) h->tgt[k] = h->tgt[k] + h->off[k];
        if (ip_step(&h->ilook, dt, h->at) == 2) h->look_mode = 0;
    }
    float sh[3];
    shake_step(h, sh);
    h->shake_y = sh[1];
    /* the axes look at the look-at + the shake; +0x15e0 itself keeps the look-at */
    float at[3] = { sh[0] + h->at[0], sh[1] + h->at[1], sh[2] + h->at[2] };
    float f[3] = { at[0] - h->eye[0], at[1] - h->eye[1], at[2] - h->eye[2] };
    float l = sqrtf((f[2] * f[2] + f[1] * f[1]) + f[0] * f[0]);
    if (l > 0) {
        float k = 1.0f / l;
        f[0] = f[0] * k, f[1] = f[1] * k, f[2] = f[2] * k;
    }
    const float *U = h->up;
    float dot = fabsf((f[2] * U[2] + f[1] * U[1]) + f[0] * U[0]);
    memcpy(h->f, f, sizeof h->f);
    if (dot < 0.999000013f) {   /* 0x4bbda8 */
        h->r[0] = f[2] * U[1] - f[1] * U[2];
        h->r[1] = f[0] * U[2] - f[2] * U[0];
        h->r[2] = f[1] * U[0] - f[0] * U[1];
        normalize(h->r);   /* inline at 0x40e632, the same sum */
        h->u[0] = f[1] * h->r[2] - f[2] * h->r[1];
        h->u[1] = f[2] * h->r[0] - f[0] * h->r[2];
        h->u[2] = f[0] * h->r[1] - f[1] * h->r[0];
    } else {   /* 0x40e8f0, 0x40e8a0: up from the last right */
        h->u[0] = h->r[2] * f[1] - h->r[1] * f[2];
        h->u[1] = h->r[0] * f[2] - h->r[2] * f[0];
        h->u[2] = h->r[1] * f[0] - h->r[0] * f[1];
        normalize(h->u);
    }
    if (h->zoom) {   /* message 505: the fov that keeps zoom_w across at the look-at's distance (0x40e860) */
        float dx = h->eye[0] - h->at[0], dy = h->eye[1] - h->at[1], dz = h->eye[2] - h->at[2];
        float dist = sqrtf((dz * dz + dy * dy) + dx * dx);
        h->fov = (float)(atan((double)((h->zoom_w * 0.5f) / dist)) * (double)114.591553f);   /* 0x4bbda4 */
    }
}

/* the free holder's frame, 0x40f910: its motion, then its yaw and pitch (input; 0 here) make its axes */
static void holder_free(CamHolder *h, const CamHost *host, float dt)
{
    holder_motion(h, host, dt);
    h->r[0] = 1, h->r[1] = h->r[2] = 0;
    h->u[1] = 1, h->u[0] = h->u[2] = 0;
    h->f[2] = 1, h->f[0] = h->f[1] = 0;
}

/* holder C's frame, 0x40f7c0: the fov, then the camera node of message 550's object as it is posed this frame (its
 * slot 3 with 1 when its pose is older): x the right, z the up, minus y the forward, its position the eye */
static void holder_cine(CamHolder *h, const CamHost *host, int32_t slot, float dt)
{
    float v[3], m[3][4];
    h->fov = ip_step(&h->ifov, dt, v) ? v[0] : h->fov0;
    if (slot < 0 || !host->node || !host->node(host->ctx, slot, m)) return;
    for (int k = 0; k < 3; k++) {
        h->r[k] = m[k][0];
        h->u[k] = m[k][2];
        h->f[k] = m[k][1] * -1.0f;   /* [0x4bbd94] */
        h->eye[k] = m[k][3];
    }
}

/* ---- messages ---- */

/* 0x40c190(0, &f) and 0x40bf80(0, f): the fov of the holder 0x4de6d0 selects (+4, and +8 the setter; a value past
 * 180 or below 0 gives 70, 0x40dca0). Tool 3's zooms (src/wand.c) */
static CamHolder *holder_fov(Camera *c)
{
    return &c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT];
}

float cam_fov(Camera *c)
{
    return holder_fov(c)->fov;
}

void cam_set_fov(Camera *c, float f)
{
    holder_fov(c)->fov0 = f > 180 || f < 0 ? 70.0f : f;
}

static CamHolder *holder_sel(Camera *c)   /* 0x40c410 .. 0x40cc10: the free holder at 0, else the scripts' */
{
    return &c->h[c->sel == 0 ? CAM_FREE : CAM_SCRIPT];
}

static void ref_set(const CamHost *host, CamRef *r, uint32_t arg)
{
    r->slot = (int32_t)(arg & 0xffffff);
    r->p = NULL;
    if (!host->ref(host->ctx, r)) r->slot = -1, r->p = NULL;
}

/* 0x40cfa0 (cam, v, kind): the eye glides from where it is to the motion's eye */
static void eye_glide(CamHolder *h, float v, int32_t kind)
{
    h->eye_mode = 1;
    switch (kind) {
    case 0: ip_start_speed(&h->ieye, v, 0, h->eye, h->m.out); break;
    case 1: ip_start(&h->ieye, v, 0, h->eye, h->m.out); break;
    case 2: ip_start(&h->ieye, v, 1, h->eye, h->m.out); break;
    case 3: ip_start(&h->ieye, v, 2, h->eye, h->m.out); break;
    }
}

static void glide(CamInterp *ip, float v, int32_t kind, const float from[3], const float *to)
{
    switch (kind) {
    case 0: ip_start_speed(ip, v, 0, from, to); break;
    case 1: ip_start(ip, v, 0, from, to); break;
    case 2: ip_start(ip, v, 1, from, to); break;
    case 3: ip_start(ip, v, 2, from, to); break;
    }
}

/* 0x40c800 (cam, ref, dir, 1): kind 6, the init from dir, then the motion once with dt 0 */
static void circle_set(CamHolder *h, const CamHost *host, const CamRef *r, const float dir[3])
{
    h->m.kind = 6;
    CamCircle *c = &h->m.circ;
    c->ref = *r;
    if (!c->ref.p) c->ref.p = c->ref.v;
    circle_init(c, dir);
    motion_run(&h->m, host, 0);
}

void cam_circle(Camera *c, const CamHost *host, uint32_t inst, const float dir[3])
{
    CamRef r;
    ref_set(host, &r, inst);
    if (r.slot < 0 || !r.p) return;
    if (r.p == r.v) r.p = NULL;
    circle_set(holder_sel(c), host, &r, dir);
}

void cam_hold(Camera *c)
{
    CamHolder *h = holder_sel(c);
    h->m.kind = 2;   /* 0x40ca00 with the fork's +0x170, then +0x170 = the eye 0x55a118 (it rises by +0x17c = 0) */
    h->m.pos.slot = -1;
    memcpy(h->m.pos.v, cam_cur(c)->eye, sizeof h->m.pos.v);
    h->m.pos.p = h->m.pos.v;
}

/* the bonus collectors' lock (type 310, 0x467140 and its tick 0x4674a0), on vectors of the caller's that it keeps
 * up to date each frame:
 * - 0x40cfa0(0, 0, 1) and 0x40d1a0(0, 0, 1): the eye and the scripts' look-at glide in 0 s;
 * - 0x40cd40(0, look, h): holder 1 selected (0x40bf60), the scripts' holder looks at look + (0, h, 0);
 * - 0x40ca00(0, eye): kind 2 at eye (the motion once with dt 0);
 * - 0x40c900(0, p, 0, 0): kind 10 follows p, without the init 0x40e930 */
void cam_snap_glides(Camera *c)
{
    CamHolder *hs = &c->h[CAM_SCRIPT];
    eye_glide(holder_sel(c), 0, 1);
    hs->look_mode = 1;
    glide(&hs->ilook, 0, 1, hs->at, hs->tgt);
}

void cam_look_ptr(Camera *c, float *look, float h)
{
    c->sel = 1;
    CamHolder *hs = &c->h[CAM_SCRIPT];
    hs->look.slot = -1;
    hs->look.p = look;
    hs->off[0] = 0, hs->off[1] = h, hs->off[2] = 0;
}

void cam_at_ptr(Camera *c, const CamHost *host, float *eye)
{
    CamHolder *h = holder_sel(c);
    h->m.kind = 2;
    h->m.pos.slot = -1;
    h->m.pos.p = eye;
    motion_run(&h->m, host, 0);
}

void cam_follow_ptr(Camera *c, const CamHost *host, float *p)
{
    CamHolder *h = holder_sel(c);
    h->m.kind = 10;
    h->m.target.slot = -1;
    h->m.target.p = p;
    motion_run(&h->m, host, 0);
}

int cam_msg(Camera *c, const CamHost *host, uint32_t id, const uint32_t *a, int n)
{
    if (id < 500 || id > 564) return 0;
    if (n < 1 || a[0] != 0) return 1;   /* cameras 1..3: one player */
    CamHolder *hs = &c->h[CAM_SCRIPT], *h = holder_sel(c);
    int32_t i1 = n > 1 ? (int32_t)a[1] : 0, i2 = n > 2 ? (int32_t)a[2] : 0;
    float v = (float)i2;
    switch (id) {
    case 500:   /* [cam, 0/1]: the holder */
        if (i1 == 0 || i1 == 1) c->sel = i1;
        break;
    case 501: {   /* [cam, fov]: 0x40bf80 -> 0x40dca0, the selected holder (the only setter that reaches holder C) */
        cam_set_fov(c, (float)i1);
        break;
    }
    case 502:   /* [cam, inst, h]: the scripts' holder looks at the instance's vector + (0, h, 0) */
        if (n < 3) break;
        ref_set(host, &hs->look, a[1]);
        hs->off[0] = 0, hs->off[1] = v, hs->off[2] = 0;
        break;
    case 503:   /* [cam, kind, n]: the eye glides to the motion's */
        if (n < 3) break;
        eye_glide(h, i1 ? v * 0.009999999776482582f : v, i1);
        break;
    case 504:   /* [cam, kind, n]: the look-at glides (0x40d1a0), the scripts' holder */
        if (n < 3) break;
        hs->look_mode = 1;
        glide(&hs->ilook, i1 ? v * 0.009999999776482582f : v, i1, hs->at, hs->tgt);
        break;
    case 505:   /* [cam, on, w]: the zoom */
        hs->zoom = i1 != 0;
        if (i1) hs->zoom_w = v;
        break;
    case 506:   /* [cam, kind, n]: the fov glides to 501's (0x40d0b0) */
        if (n < 3) break;
        {
            float from[3] = { h->fov, 0, 0 };
            glide(&h->ifov, i1 ? v * 0.009999999776482582f : v, i1, from, &h->fov0);
        }
        break;
    case 521:   /* [cam, inst]: kind 2 at the instance (0x40ca00) */
        if (n < 2) break;
        h->m.kind = 2;
        ref_set(host, &h->m.pos, a[1]);
        motion_run(&h->m, host, 0);
        break;
    case 528: {   /* [cam, inst]: kind 10 follows the instance (0x40c900 with its +0x40 axis) */
        if (n < 2) break;
        float axis[3] = { 0, 0, 1 };
        CamRef r;
        ref_set(host, &r, a[1]);
        if (r.slot < 0) break;
        host->axis(host->ctx, r.slot, axis);
        h->m.kind = 10;
        h->m.target = r;
        if (h->m.target.p == r.v || !h->m.target.p) h->m.target.p = h->m.target.v;
        follow_init(&h->m, axis);
        motion_run(&h->m, host, 0);
        break;
    }
    case 560:   /* [cam, p, v, kind, n] */
        if (n < 5) break;
        follow_param(&h->m.fol, i1, i2, (int32_t)a[3], (int32_t)a[4]);
        break;
    case 563:   /* [cam, mask]: 0x40f640, the eye kept in height (1) or in x and z (2) */
        h->m.fol.lock = 1;
        h->m.fol.mask = i1;
        break;
    case 564:   /* [cam]: the eye glides back over 1 s (log), unlocked */
        eye_glide(h, 1.0f, 3);
        h->m.fol.lock = 0;
        break;
    case 526: {   /* [cam, inst]: kind 6 about the instance, its angle that of the eye from the vector (0x40d5b6) */
        if (n < 2) break;
        CamRef r;
        ref_set(host, &r, a[1]);
        if (r.slot < 0 || !r.p) break;   /* "SET_CAMERA_MOTION_CIRCLE : IdInstance non valide" */
        const float *eye = cam_cur(c)->eye;   /* 0x40c070 */
        float d[3] = { eye[0] - r.p[0], eye[1] - r.p[1], eye[2] - r.p[2] };
        normalize(d);
        if (r.p == r.v) r.p = NULL;
        circle_set(h, host, &r, d);
        break;
    }
    case 522: case 523: case 530: {   /* [cam, inst, path, n] kind 3 (0x40c510); [cam, inst, path, a, b] kind 5 with
                                       * c 0.5, [.., c] with c (0x40c6e0) */
        if (n < (id == 522 ? 4 : id == 523 ? 5 : 6)) break;
        CamRef r;
        CamPath path;
        ref_set(host, &r, a[1]);
        if (r.slot < 0 || !host->path || !host->path(host->ctx, a[2] & 0xffffff, &path) || !path.pt) break;
        CamRef *dst = id == 522 ? &h->m.slide.ref : &h->m.rail.ref;
        *dst = r;
        if (r.p == r.v || !r.p) dst->p = dst->v;
        if (id == 522) {
            h->m.kind = 3;
            h->m.slide.path = path;
            h->m.slide.speed = (float)(int32_t)a[3];
            h->m.slide.state = 0;
        } else {
            h->m.kind = 5;
            CamRail *rl = &h->m.rail;
            rl->path = path;
            rl->pull = (float)(int32_t)a[3];
            rl->back = (float)(int32_t)a[4];
            rl->state = 0;
            rl->len = id == 523 ? 0.5f : (float)(int32_t)a[5];
        }
        motion_run(&h->m, host, 0);
        break;
    }
    case 524: case 527:   /* kinds 7, 4 */
        h->m.kind = id == 527 ? 4 : 7;
        c->unported = (int32_t)id;
        break;
    case 550:   /* [cam, inst]: the cinematic holder (0x40cad0): the object's camera node */
        if (n < 2) break;
        c->sel = 2;
        c->cine = (int32_t)(a[1] & 0xffffff);
        break;
    default:
        c->unported = (int32_t)id;
        break;
    }
    return 1;
}

/* 0x44c202: the feed of kind 6. It turns the circle toward her +0x40 axis (behind her) at pi a second, with the ray
 * off; the radius by the level: MG_03 250, MG_05 810 at 200 up, MG_02 800 by the second stick, else 300 */
static void feed_circle(Camera *c, CamMotion *m, float dt, const float axis40[3], const float stick[4])
{
    CamCircle *k = &m->circ;
    k->speed = 3.14159274101257324f;
    k->go = 1;
    memcpy(k->dir, axis40, sizeof k->dir);
    k->snap = 0, k->coll = 0;
    switch (c->level) {
    case 5: k->rmax = 250; break;   /* MG_03 */
    case 10: k->h = 200, k->rmax = 810; break;   /* MG_05 */
    case 3: {   /* MG_02: the tilt by the stick's y (0x18 up, 0x19 down) in 0.2 .. 0.7, the turn by its x */
        if (stick[2] < -0.2f) k->tilt = -stick[2] * dt + k->tilt;
        else if (stick[3] > 0.2f) k->tilt = k->tilt - stick[3] * dt;
        if (k->tilt > 0.699999988079071f) k->tilt = 0.699999988079071f;
        if (k->tilt < 0.2f) k->tilt = 0.2f;
        if (stick[0] < -0.2f) {
            c->mg02_yaw = -stick[0] * dt + c->mg02_yaw;
            if (c->mg02_yaw > 1.5f) c->mg02_yaw = 1.5f;
        } else if (stick[1] > 0.2f) {
            c->mg02_yaw = c->mg02_yaw - stick[1] * dt;
            if (c->mg02_yaw < -1.5f) c->mg02_yaw = -1.5f;
        }
        float half = c->mg02_yaw * 0.5f;
        float q[4] = { 0, (float)sin((double)half), 0, (float)cos((double)half) };
        float r[9];
        quat_mat(q, r);
        k->dir[0] = r[0] * -1.0f, k->dir[1] = r[1] * -1.0f, k->dir[2] = r[2] * -1.0f;
        CamHolder *hb = &c->h[CAM_SCRIPT];   /* 0x40c030 -> 0x40e380: the look-at's offset */
        hb->off[0] = 0, hb->off[1] = (1.0f - k->tilt) * 350.0f, hb->off[2] = 0;   /* 0x4bc4d8 */
        k->seek = 1;
        k->h = k->tilt * 1000.0f;   /* 0x4bbe20 */
        k->rmax = 800;
        k->snap = 1;
        break;
    }
    default: k->rmax = 300; break;
    }
}

void cam_feed(Camera *c, float dt, const float face[3], uint8_t reverse, float turn134, const float axis40[3],
              const float stick[4], int stick_on)
{
    /* 0x40bfe0 then 0x40ddd0: the manager of the holder the selector gives, the cinematic one's while it is selected */
    CamMotion *m = &c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT].m;
    if (m->kind == 9) return;   /* kind 9's own part (0x44bd4a, the object M+0x230), not ported: nothing sets it */
    if (m->kind == 6) feed_circle(c, m, dt, axis40, stick);
    /* 0x44c5ba: M+0x194, the camera height's factor. a = the follow's distance (0x40f620) x 0.00125. With the
     * feed's +0x78, the second stick's y raises it by -y x dt x 2a up to 2a (action 0x18, below -0.2) or lowers it
     * by y x dt x 2a down to 1 (action 0x19, above 0.2); else it drifts to 1 at a per second */
    float a = m->fol.dcur[0] * 0.0012499999720603228f, a2 = a + a;
    if (stick_on && stick[2] < -0.2f) {
        m->r194 = (-stick[2] * dt) * a2 + m->r194;
        if (m->r194 > a2) m->r194 = a2;
    } else if (stick_on && stick[3] > 0.2f) {
        m->r194 = m->r194 - (stick[3] * dt) * a2;
        if (m->r194 < 1) m->r194 = 1;
    } else if (m->r194 > 1) {
        m->r194 = m->r194 - a * dt;
        if (m->r194 < 1) m->r194 = 1;
    } else if (m->r194 < 1) {
        m->r194 = a * dt + m->r194;
        if (m->r194 > 1) m->r194 = 1;
    }
    if (!(turn134 > 0)) {   /* 0x44c784: her steering's +0x134 (a turn about by the stick) is over */
        m->w[0] = face[0] * -1.0f, m->w[1] = face[1] * -1.0f, m->w[2] = face[2] * -1.0f;
        m->bwd = reverse;
    }
}

void cam_tick(Camera *c, const CamHost *host, float dt)
{
    CamHolder *h = holder_sel(c);
    if (c->sel == 2) {   /* 0x40c3dc: holder C runs whatever its motion */
        holder_cine(&c->h[CAM_CINE], host, c->cine, dt);
        return;
    }
    if (h->m.kind == 0) return;   /* 0x40c3dc */
    if (h == &c->h[CAM_SCRIPT]) holder_script(h, host, dt);
    else holder_free(h, host, dt);
}

const CamHolder *cam_cur(const Camera *c)   /* 0x40bfe0 */
{
    return &c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT];
}

int cam_live(const Camera *c)
{
    return c->sel == 2 ? c->cine >= 0 : cam_cur(c)->m.kind != 0;
}

/* --cam-log: the CAM line at full precision with the frame's dt, as camcmp's CAMX line of the original */
void cam_logx(const Camera *c, FILE *f, int32_t t, float dt)
{
    const CamHolder *h = cam_cur(c);
    fprintf(f, "CAMX %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", t, c->sel,
            h->m.kind, h->eye[0], h->eye[1], h->eye[2], h->f[0], h->f[1], h->f[2], h->u[0], h->u[1], h->u[2], h->fov,
            h->at[0], h->at[1], h->at[2], dt);
}

void cam_log(const Camera *c, FILE *f, int32_t t)
{
    const CamHolder *h = cam_cur(c);
    fprintf(f, "CAM %d %d %d %.3f %.3f %.3f %.5f %.5f %.5f %.5f %.5f %.5f %.4f %.3f %.3f %.3f\n", t, c->sel, h->m.kind,
            h->eye[0], h->eye[1], h->eye[2], h->f[0], h->f[1], h->f[2], h->u[0], h->u[1], h->u[2], h->fov, h->at[0],
            h->at[1], h->at[2]);
    if (h->m.kind == 10) {
        const CamFollow *d = &h->m.fol;
        fprintf(f, "FOL %d %.5f %.5f %d %.4f %.3f %.3f %.3f %.3f %.3f %.3f %.4f\n", t, d->d[0], d->d[2], d->bwd,
                d->coef, d->dcur[0], d->hcur[1], d->ht[1], d->front[0], d->back[0], d->blend[0], h->m.r194);
    } else if (h->m.kind == 6) {
        const CamCircle *k = &h->m.circ;
        const float z[3] = { 0, 0, 0 }, *p = k->ref.p ? k->ref.p : z;
        fprintf(f, "CIR %d %.5f %.3f %.5f %.5f %.5f %d %d %d %d %.3f %.3f %.4f %.4f %.4f %.3f %.3f %.3f\n", t, k->a, k->r,
                k->dir[0], k->dir[1], k->dir[2], k->seek, k->go, k->snap, k->coll, k->h, k->rmax, k->tilt, k->spin,
                k->speed, p[0], p[1], p[2]);
    }
    const CamHolder *b = &c->h[CAM_SCRIPT];   /* the shake while it runs: its length, clock, size, and its y */
    if (b->shake_on)
        fprintf(f, "SHK %d %.4f %.4f %.6f %.4f\n", t, b->shake_len, b->shake_t, b->shake_amp, b->shake_y);
}
