/* camera.c - the game camera (ROADMAP Phase 5, docs/CAMERA.md): camera 0's free holder (0x4da4f0, vtable 0x4bbd64)
 * and the scripts' holder (0x4dbac0, vtable 0x4bbd5c), their motion manager, kinds 2 and 10, the interpolators, and
 * messages 500..564 (0x40d260). Not ported: the cinematic holder (0x4dd108, message 550), kinds 1 (the free
 * camera's input), 3 and 4 (522, 527: along a path), 5 (523, 530), 6 (526, the circle), 7 (524, an animation) and 9
 * (525), messages 505's zoom from a script (none sends it), 520, 540..542; the free holder's yaw and pitch (input),
 * the shake 0x40e720; the stick's part of 0x44bc40.
 * The x87 code keeps its sums in 80 bits and stores floats: the port keeps doubles where the stack does.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "camera.h"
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
    if (fn == 1) return (float)((exp((double)u) - 1.0) / (exp(1.0) - 1.0));
    if (fn == 2) return (float)log10((double)u * 9.0 + 1.0);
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
        double x = (double)ip->to[0] - ip->from[0], y = (double)ip->to[1] - ip->from[1],
               z = (double)ip->to[2] - ip->from[2];
        double len = sqrt(z * z + y * y + x * x);
        ip->dist = (float)len;
        if (!(len > 0)) {
            memcpy(out, ip->to, 3 * sizeof(float));
            ip->state = 2;
            return 2;
        }
        u = (float)(ip->t / (len / ip->len));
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
static void quat_mat(const float q[4], double out[9])
{
    double X = -q[0], Y = -q[1], Z = -q[2], W = q[3];
    double n = W * W + Z * Z + Y * Y + X * X;
    double k = n == 0 ? 1.0 : 2.0 / n;
    double kX = (float)(k * X), kY = (float)(k * Y), kZ = k * Z;
    double WkX = (float)(W * kX), WkY = (float)(W * kY), WkZ = (float)(W * kZ);
    double XkX = (float)(kX * X), XkY = (float)(kY * X), XkZ = (float)(kZ * X);
    double YkY = (float)(kY * Y), YkZ = (float)(kZ * Y), ZkZ = kZ * Z;
    out[0] = (float)(1 - (ZkZ + YkY));
    out[3] = (float)(XkY - WkZ);
    out[6] = (float)(XkZ + WkY);
    out[1] = (float)(XkY + WkZ);
    out[4] = (float)(1 - (ZkZ + XkX));
    out[7] = (float)(YkZ - WkX);
    out[2] = (float)(XkZ - WkY);
    out[5] = (float)(YkZ + WkX);
    out[8] = (float)(1 - (XkX + YkY));
}

static void mat_apply(const double m[9], const float v[3], float out[3])
{
    double x = m[0] * v[0] + m[3] * v[1] + m[6] * v[2];
    double y = m[1] * v[0] + m[4] * v[1] + m[7] * v[2];
    double z = m[2] * v[0] + m[5] * v[1] + m[8] * v[2];
    out[0] = (float)x, out[1] = (float)y, out[2] = (float)z;
}

static void normalize(float v[3])   /* 0x40e8a0 */
{
    double l = sqrt((double)v[2] * v[2] + (double)v[1] * v[1] + (double)v[0] * v[0]);
    if (l > 0) {
        double k = 1.0 / l;
        v[0] = (float)(k * v[0]), v[1] = (float)(k * v[1]), v[2] = (float)(k * v[2]);
    }
}

/* 0x40f300 (a, b, t, out): a turned toward b, by min(theta x t x 0.075, theta) about b x a; nearly parallel, the
 * normalized blend (1 - t) a + t b; opposite, about (0, 1, 0). The axis is not normalized, so the turn is
 * 2 atan(tan(h/2) sin theta), not h */
static void turn_toward(const float a[3], const float b[3], float t, float out[3])
{
    float dot = (float)((double)a[0] * b[0] + (double)b[2] * a[2] + (double)b[1] * a[1]);
    if (dot > 0.9998999834060669f) {
        double s = 1.0 - t;
        out[0] = (float)(s * a[0] + (double)t * b[0]);
        out[1] = (float)((double)t * b[1] + s * a[1]);
        out[2] = (float)((double)t * b[2] + s * a[2]);
        normalize(out);
        return;
    }
    double ax, ay, az;
    if (dot < -0.9998999834060669f) ax = 0, ay = 1, az = 0;
    else {
        ax = (double)b[1] * a[2] - (double)b[2] * a[1];
        ay = (float)((double)b[2] * a[0] - (double)b[0] * a[2]);
        az = (float)((double)b[0] * a[1] - (double)b[1] * a[0]);
    }
    double theta = atan2(sqrt(fabs(1.0 - (double)dot * dot)), (double)dot);
    theta = (float)theta;
    double h = theta * t * 0.07500000298023224;
    if (!(h <= theta)) h = theta;
    float half = (float)(h * 0.5);
    float s = (float)sin((double)half);
    float q[4] = { (float)(s * ax), (float)(s * ay), (float)(s * az), (float)cos((double)half) };
    double m[9];
    quat_mat(q, m);
    mat_apply(m, a, out);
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
        float q[4] = { 0, (float)-sin(0.7853999733924866), 0, (float)cos(0.7853999733924866) };
        double r[9];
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
    normalize(w);
    float side[3];
    {
        float q[4] = { 0, (float)(sin(0.7853999733924866) * sgn), 0, (float)cos(0.7853999733924866) };
        double r[9];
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
static void motion_run(CamMotion *m, float dt)
{
    switch (m->kind) {
    case 2:   /* 0x410d40: at the instance */
        if (m->pos.p) memcpy(m->out, m->pos.p, sizeof m->out);
        break;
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
    h->m.pos.slot = h->m.target.slot = h->look.slot = -1;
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
static void holder_motion(CamHolder *h, float dt)
{
    float v[3];
    h->fov = ip_step(&h->ifov, dt, v) ? v[0] : h->fov0;
    if (h->eye_mode == 0) {
        motion_run(&h->m, dt);
        memcpy(h->eye, h->m.out, sizeof h->eye);
    } else if (h->eye_mode == 1) {
        motion_run(&h->m, dt);
        float e[3];
        if (ip_step(&h->ieye, dt, e) == 2) h->eye_mode = 0;
        memcpy(h->eye, e, sizeof h->eye);
    }
}

/* the scripts' holder's frame, 0x40e3e0 */
static void holder_script(CamHolder *h, float dt)
{
    holder_motion(h, dt);
    if (h->look_mode == 0) {
        if (h->look.p) memcpy(h->at, h->look.p, sizeof h->at);
        for (int k = 0; k < 3; k++) h->at[k] = h->at[k] + h->off[k];
    } else if (h->look_mode == 1) {
        for (int k = 0; k < 3; k++) h->tgt[k] = h->look.p ? h->look.p[k] : 0;
        for (int k = 0; k < 3; k++) h->tgt[k] = h->tgt[k] + h->off[k];
        if (ip_step(&h->ilook, dt, h->at) == 2) h->look_mode = 0;
    }
    float at[3] = { h->at[0], h->at[1], h->at[2] };   /* + the shake 0x40e760: none */
    float f[3] = { at[0] - h->eye[0], at[1] - h->eye[1], at[2] - h->eye[2] };
    double l = sqrt((double)f[2] * f[2] + (double)f[1] * f[1] + (double)f[0] * f[0]);
    if (l > 0) {
        double k = 1.0 / l;
        f[0] = (float)(k * f[0]), f[1] = (float)(k * f[1]), f[2] = (float)(k * f[2]);
    }
    const float *U = h->up;
    double dot = fabs((double)f[2] * U[2] + (double)f[1] * U[1] + (double)f[0] * U[0]);
    memcpy(h->f, f, sizeof h->f);
    if (dot < 0.9990000128746033) {
        h->r[0] = (float)((double)f[2] * U[1] - (double)f[1] * U[2]);
        h->r[1] = (float)((double)f[0] * U[2] - (double)f[2] * U[0]);
        h->r[2] = (float)((double)f[1] * U[0] - (double)f[0] * U[1]);
        normalize(h->r);
        h->u[0] = (float)((double)f[1] * h->r[2] - (double)f[2] * h->r[1]);
        h->u[1] = (float)((double)f[2] * h->r[0] - (double)f[0] * h->r[2]);
        h->u[2] = (float)((double)f[0] * h->r[1] - (double)f[1] * h->r[0]);
    } else {   /* 0x40e8f0, 0x40e8a0: up from the last right */
        h->u[0] = (float)((double)h->r[2] * f[1] - (double)h->r[1] * f[2]);
        h->u[1] = (float)((double)h->r[0] * f[2] - (double)h->r[2] * f[0]);
        h->u[2] = (float)((double)h->r[1] * f[0] - (double)h->r[0] * f[1]);
        normalize(h->u);
    }
    if (h->zoom) {   /* message 505: the fov that keeps zoom_w across at the look-at's distance */
        double dx = (double)h->eye[0] - at[0], dy = (double)h->eye[1] - at[1], dz = (double)h->eye[2] - at[2];
        double dist = sqrt(dz * dz + dy * dy + dx * dx);
        h->fov = (float)(atan((h->zoom_w * 0.5) / dist) * 114.59155273437500);
    }
}

/* the free holder's frame, 0x40f910: its motion, then its yaw and pitch (input; 0 here) make its axes */
static void holder_free(CamHolder *h, float dt)
{
    holder_motion(h, dt);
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
        motion_run(&h->m, 0);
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
        motion_run(&h->m, 0);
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
    case 522: case 523: case 524: case 526: case 527: case 530:   /* kinds 3, 5, 7, 6, 4, 5 */
        h->m.kind = id == 522 ? 3 : id == 527 ? 4 : id == 523 || id == 530 ? 5 : id == 526 ? 6 : 7;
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

void cam_feed(Camera *c, float dt, const float face[3], uint8_t reverse, float turn134)
{
    CamMotion *m = &holder_sel(c)->m;
    if (m->kind == 6 || m->kind == 9) return;
    float a = m->fol.dcur[0] * 0.0012499999720603228f;   /* 0x40f620 x 0.00125: the stick's speed (not ported) */
    if (m->r194 > 1) {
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
    if (h == &c->h[CAM_SCRIPT]) holder_script(h, dt);
    else holder_free(h, dt);
}

const CamHolder *cam_cur(const Camera *c)   /* 0x40bfe0 */
{
    return &c->h[c->sel == 2 ? CAM_CINE : c->sel == 0 ? CAM_FREE : CAM_SCRIPT];
}

int cam_live(const Camera *c)
{
    return c->sel == 2 ? c->cine >= 0 : cam_cur(c)->m.kind != 0;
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
    }
}
