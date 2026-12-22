/* particle.c - the particle pool's lists T, B and M, the hurt's stars and tool 3's spark and bursts (docs/PARTICLE.md).
 * See particle.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "particle.h"
#include "crtrand.h"
#include "hud.h"
#include "sprite.h"

/* 0x41fff0: rand() / 32767 (fild, fdiv: kept in the x87's precision) */
static double rand01(void) { return (double)crt_rand() / 32767.0; }

void part_clear(ParticlePool *pp) { pp->nt = pp->nb = pp->nm = 0; }   /* 0x48d610 */

/* the port's: a number of its own for each entry taken, so that the draw between two ticks finds it again after a removal
 * moved it (src/view.c, between_keep); 0 = none */
static uint32_t part_id(void)
{
    static uint32_t n;
    return ++n ? n : ++n;
}

/* 0x48dd80: clears +4, +0x4c, +0x50, +0x54, +0x18 */
static PartTimer *take_t(ParticlePool *pp)
{
    if (pp->nt >= PART_T_MAX) return NULL;
    PartTimer *t = &pp->tl[pp->nt++];
    t->age = 0;
    t->fn = PART_T_NONE;
    t->id = part_id();
    return t;
}

/* 0x48de20: clears +4, +0x98, +0x9c, +0xa0, +0x18, +0x64 */
PartTimer *part_take_jet(ParticlePool *pp)
{
    PartTimer *t = take_t(pp);
    if (t) t->fn = PART_T_JET;
    return t;
}

static PartMat *take_m(ParticlePool *pp)
{
    if (pp->nm >= PART_M_MAX) return NULL;
    PartMat *m = &pp->m[pp->nm++];
    m->age = 0;
    m->fn = PART_M_NONE;
    m->hidden = 0;
    m->id = part_id();
    return m;
}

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
    p->id = part_id();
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

/* 0x49e280 _ftol: towards 0 */
static int32_t ftol(double v) { return (int32_t)v; }

/* 0x40e8a0 */
static void normalize(float v[3])
{
    double l = sqrt(((double)v[0] * v[0] + (double)v[1] * v[1]) + (double)v[2] * v[2]);
    if (l > 0) {
        double k = 1.0 / l;
        for (int j = 0; j < 3; j++) v[j] = (float)(k * v[j]);
    }
}

/* the 3 x 3 of 0x40f660 for q (x, y, z, w): conjugated, then scaled by 2 / |q|^2 (src/camera.c's quat_mat). A
 * vector v turns as v'_j = sum_i v_i out[3i + j] */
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

/* 0x40fb40(out, a, b): out = b a (rows), through a copy, so out may be a or b */
static void mat_mul(float out[9], const float a[9], const float b[9])
{
    float r[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[3 * i + j] = (float)(((double)b[3 * i + 1] * a[3 + j] + (double)b[3 * i] * a[j]) +
                                   (double)b[3 * i + 2] * a[6 + j]);
    memcpy(out, r, sizeof r);
}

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

/* the fade of the sparkles and the smoke, fistp((1 - t) x 255): in an added list (5) the colour, halved or not, else
 * the alpha */
static void fade(Particle *p, int halve)
{
    uint8_t v = (uint8_t)fistp_f((1 - (double)p->t) * 255);
    if (p->kind == 5) p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)(halve ? v >> 1 : v);
    else p->rgba[3] = v;
}

/* 0x48ead0: the spark's sparkles and glows grow by 60 a second and fade */
static void trail(Particle *p, float dt)
{
    p->size = (float)((double)dt * 60.0f + p->size);
    fade(p, 1);
}

/* 0x48f150 ("Smoke Speed" 200, "Smoke Size Speed" 100) and 0x48f210 ("Smoke additive Speed" 250, "Smoke additive Size
 * Speed" 30, its colour not halved): out along its way, growing, fading. The speeds are debug tweaks (0x41b850 only
 * lists them), so their values are the data's */
static void smoke(Particle *p, float dt, float speed, float grow, int halve)
{
    double k = (double)dt * speed;
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(k * p->org[j] + p->pos[j]);
    p->size = (float)((double)dt * grow + p->size);
    fade(p, halve);
}

/* a petal's place, s = age x 1.25: (0, 200 s - 30, s r + 50) turned about y by th = s omega pi + phi (the
 * quaternion (0, sin(-th/2), 0, cos(-th/2)) through 0x40f660), from its centre */
static void petal_at(double s, double th, float pr, const float org[3], float pos[3])
{
    float Y = (float)(s * 200.0f - 30.0f);
    float Z = (float)((double)(float)(s * pr) + 50.0f);
    double h = -th * 0.5f;
    const float q[4] = { 0, (float)sin(h), 0, (float)cos(h) };
    double Q[9];
    quat_mat(q, Q);
    double x = Q[6] * Z + Q[3] * Y;
    float y = (float)(Q[7] * Z + Q[4] * Y), z = (float)(Q[8] * Z + Q[5] * Y);
    pos[0] = (float)(x + org[0]);
    pos[1] = (float)((double)y + org[1]);
    pos[2] = (float)((double)z + org[2]);
}

/* the alpha past s = 0.6: _ftol((1 - (s - 0.6 s + 0.6)) x 255), so it drops to 40 there and on to 0 at the end */
static uint8_t petal_alpha(double s)
{
    return (uint8_t)ftol((1.0 - ((s - s * 0.6000000238418579) + 0.6000000238418579)) * 255.0);
}

/* 0x48f590: a facing petal (list B). Before its start (age < 0) it waits, flag set; at its start the alpha is 255 */
static void petal(Particle *p)
{
    if (p->age < 0) {
        p->flag = 1;
        return;
    }
    if (p->flag) p->flag = 0, p->rgba[3] = 0xff;
    double s = (double)p->age * 1.25f;
    if (s > 0.6000000238418579) p->rgba[3] = petal_alpha(s);
    petal_at(s, s * p->omega * 3.1415927410125732 + p->phi, p->pr, p->org, p->pos);
}

/* 0x48f2d0: a tumbling petal (list M): the petal's place, then its matrix's rows 1 and 2 turned by s / 6 and the
 * whole turned about y by 0.5 cos(th) + (phi + omega pi) dt / 0.8 */
static void petal_m(PartMat *p, float dt)
{
    if (p->age < 0) {
        p->flag = 1;
        return;
    }
    if (p->flag) p->flag = 0, p->rgba[3] = 0xff;
    double se = (double)p->age * 1.25f;
    float s = (float)se;
    if (se > 0.6000000238418579) p->rgba[3] = petal_alpha(s);
    float th = (float)((double)s * p->omega * 3.1415927410125732 + p->phi);
    petal_at(s, th, p->r, p->org, p->pos);
    float dl = (float)(((double)p->omega * 3.1415927410125732 + p->phi) / (0.800000011920929 / dt));
    int32_t n = fistp_f((double)th * 0.31830987334251404 * 512.0f) & 0x1ff;
    double cn = hud_cos_table()[n];
    double be = (double)s * 0.1666666716337204;
    float cb = (float)cos(be), msb = (float)-sin(be);
    double sb = sin(be);
    float *M = p->m;
    float r[6] = {
        (float)((double)msb * M[6] + (double)cb * M[3]), (float)((double)msb * M[7] + (double)cb * M[4]),
        (float)((double)msb * M[8] + (double)cb * M[5]), (float)(sb * M[3] + (double)cb * M[6]),
        (float)(sb * M[4] + (double)cb * M[7]), (float)(sb * M[5] + (double)cb * M[8]) };
    memcpy(M + 3, r, sizeof r);
    double g = cn * 0.5f + dl;
    float cg = (float)cos(g), sg = (float)sin(g);
    const float Ry[9] = { cg, 0, -sg, 0, 1, 0, sg, 0, cg };
    mat_mul(M, Ry, M);
}

/* 0x48e760: the spark. d = the object's +0xc - its start. Its point runs along d by t, 45 about the way (V = up x d
 * across, W = d x V) at the turn +0x30 (50 a second), and up W by sin(3.14 t) x 150; every 0.015 s a sparkle
 * (image 66, 50) there, and every 0.05 s a glow (image 15, 70) on the way's arc, both added, 1 s, 0x48ead0 */
static void spark(ParticlePool *pp, PartTimer *s, float dt)
{
    float to[3];
    if (!pp->host.obj_pos || !pp->host.obj_pos(pp->host.ctx, s->target, to)) return;
    float d[3];
    for (int j = 0; j < 3; j++) d[j] = (float)((double)to[j] - s->start[j]);
    double a = (double)dt * 50.0f + s->ang;
    s->ang = (float)(a > 6.28000020980835 ? a - 6.28000020980835 : a);
    double t = s->t;
    float P[3], V[3] = { d[2], 0, -d[0] }, W[3];
    for (int j = 0; j < 3; j++) P[j] = (float)(d[j] * t + s->start[j]);
    normalize(V);
    W[0] = (float)((double)V[2] * d[1] - (double)V[1] * d[2]);
    W[1] = (float)((double)d[2] * V[0] - (double)V[2] * d[0]);
    W[2] = (float)((double)V[1] * d[0] - (double)d[1] * V[0]);
    normalize(W);
    double c = cos(s->ang) * 45.0f, sn = sin(s->ang) * 45.0f, h = sin(t * 3.140000104904175) * 150.0f;
    double pz = c * W[2] + P[2];
    P[0] = (float)(c * W[0] + P[0]), P[1] = (float)(c * W[1] + P[1]);
    P[0] = (float)(sn * V[0] + P[0]), P[1] = (float)(sn * V[1] + P[1]);
    pz += V[2] * sn;
    P[0] = (float)(h * W[0] + P[0]), P[1] = (float)(h * W[1] + P[1]);
    P[2] = (float)(h * W[2] + pz);
    double na = (double)s->next_a - dt;
    s->next_a = (float)na;
    if (!(na > 0)) {
        s->next_a = (float)(na + 0.014999999664723873);
        Particle *b = part_take(pp);
        if (b) {
            memcpy(b->pos, P, sizeof P);
            b->age = 0, b->life = 1;
            b->kind = 5, b->uv = 0;
            crt_rand();   /* 0x41ffc0(0x200): its turn, overwritten */
            b->ang = 0x100;
            b->fn = PART_TRAIL;
            b->size = 50, b->img = 66;
            b->rgba[0] = b->rgba[1] = b->rgba[2] = 0x80, b->rgba[3] = 0xff;
        }
    }
    float Q[3];
    Q[0] = (float)(t * d[0] + s->start[0]), Q[1] = (float)(t * d[1] + s->start[1]);
    double qz = t * d[2] + s->start[2];
    Q[0] = (float)(h * W[0] + Q[0]), Q[1] = (float)(h * W[1] + Q[1]), Q[2] = (float)(h * W[2] + qz);
    double nb = (double)s->next_b - dt;
    s->next_b = (float)nb;
    if (!(nb > 0)) {
        s->next_b = (float)(nb + 0.05000000074505806);
        Particle *b = part_take(pp);
        if (b) {
            memcpy(b->pos, Q, sizeof Q);
            b->age = 0, b->life = 1;
            b->kind = 5, b->uv = 0;
            crt_rand();
            b->ang = 0x100;
            b->fn = PART_TRAIL;
            b->size = 70, b->img = 15;
            b->rgba[0] = b->rgba[1] = b->rgba[2] = 0x80, b->rgba[3] = 0xff;
        }
    }
}

float part_spark(ParticlePool *pp, const float start[3], int32_t target, const float to[3])
{
    PartTimer *s = take_t(pp);
    if (!s) return 0;   /* 0x48e755: the 0 it was given */
    memcpy(s->start, start, sizeof s->start);
    s->target = target;
    s->next_a = s->next_b = 0;
    s->ang = 0;
    double dx = (double)start[0] - to[0], dy = (double)start[1] - to[1], dz = (double)start[2] - to[2];
    s->life = (float)(sqrt((dz * dz + dy * dy) + dx * dx) * 0.0012499999720603228);
    s->fn = PART_T_SPARK;
    return s->life;
}

/* ---- the loss's fade (0x490d40, 0x490df0, 0x490ea0), in floats: the x87 at 24 bits ---- */

/* 0x40f660 at 24 bits (src/camera.c's quat_mat) */
static void quat_matf(const float q[4], float out[9])
{
    float X = -q[0], Y = -q[1], Z = -q[2], W = q[3];
    float n = ((W * W + Z * Z) + Y * Y) + X * X;
    float k = n == 0 ? 1.0f : 2.0f / n;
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

/* 0x489640(out, v): a frame whose row 2 is v. Near the vertical (|v.x|, |v.z| < 0.001): A = (0, v.z, -v.y)
 * normalized, rows (A x v, A, v); else A = (v.z, 0, -v.x) normalized, rows (A, v x A, v) */
static void way_frame(const float v[3], float out[9])
{
    float A[3], B[3];
    int vert = v[0] < 0.001f && v[0] > -0.001f && v[2] < 0.001f && v[2] > -0.001f;
    if (vert) A[0] = 0, A[1] = v[2] - 0.0f, A[2] = 0.0f - v[1];
    else A[0] = v[2] - 0.0f, A[1] = 0, A[2] = 0.0f - v[0];
    float l = sqrtf((A[2] * A[2] + A[1] * A[1]) + A[0] * A[0]);
    if (l > 0) {
        float k = 1.0f / l;
        A[0] = A[0] * k, A[1] = k * A[1], A[2] = k * A[2];
    }
    if (vert) {
        B[0] = A[1] * v[2] - A[2] * v[1];
        B[1] = A[2] * v[0] - A[0] * v[2];
        B[2] = A[0] * v[1] - A[1] * v[0];
        memcpy(out, B, sizeof B), memcpy(out + 3, A, sizeof A);
    } else {
        B[0] = A[2] * v[1] - A[1] * v[2];
        B[1] = A[0] * v[2] - A[2] * v[0];
        B[2] = A[1] * v[0] - A[0] * v[1];
        memcpy(out, A, sizeof A), memcpy(out + 3, B, sizeof B);
    }
    memcpy(out + 6, v, 3 * sizeof *v);
}

void part_lossfade(ParticlePool *pp, int32_t owner, const float way[3], float life, float period, float blife,
                   float spread, float dist, int n)
{
    if (n <= 0) return;
    float step = spread / (float)(n - 1), half = spread * 0.5f;
    for (int i = 0; i < n; i++) {
        PartTimer *s = take_t(pp);
        if (!s) continue;
        s->life = life;
        s->fn = PART_T_LOSSFADE;
        s->target = owner;
        memcpy(s->way, way, sizeof s->way);
        s->turn = (float)i * step - half;
        s->dist = dist;
        s->period = period;
        s->blife = blife;
        s->clock = 0;
    }
}

/* 0x490df0 */
static void lossfade_t(ParticlePool *pp, PartTimer *s, float dt)
{
    s->clock = s->clock - dt;
    if (s->clock > 0) return;
    s->clock = s->period;
    Particle *p = part_take(pp);
    if (!p) return;
    p->life = s->blife;
    p->kind = 5, p->uv = 0;
    p->size = 100.0f, p->img = 51;                 /* the common bank's + 0x3e28 */
    p->ang = (int32_t)(crt_rand() % 0x200u);       /* 0x41ffd0(0, 0x200) */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = 0xff;
    p->fn = PART_LOSSFADE;
    p->owner = s->target;                          /* +0x58 */
    memcpy(p->dir, s->way, sizeof p->dir);         /* +0x5c */
    p->phi = s->turn, p->pr = s->dist;             /* +0x70, +0x74 */
}

/* 0x490ea0 */
static void lossfade(const ParticlePool *pp, Particle *p)
{
    float t = p->age / p->life;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)ftol((1.0f - t) * 255.0f);
    float d = t * p->pr, h = p->phi * 0.5f;
    const float q[4] = { 0, (float)sin(h), 0, (float)cos(h) };
    float M[9], F[9];
    quat_matf(q, M);
    float w[3] = { M[6] * d, M[7] * d, M[8] * d };
    way_frame(p->dir, F);
    float at[3] = { 0, 0, 0 };
    if (pp->host.obj_pos) pp->host.obj_pos(pp->host.ctx, p->owner, at);
    for (int j = 0; j < 3; j++) p->pos[j] = ((F[6 + j] * w[2] + F[3 + j] * w[1]) + F[j] * w[0]) + at[j];
}

/* a burst's way out: (r r - 1, r 0.7 [then r 1.5], r r - 1) normalized; n = 3 or 4 rand() */
static void burst_way(float v[3], int four)
{
    v[0] = (float)(rand01() * 2 - 1);
    v[1] = (float)(rand01() * 0.699999988079071);
    if (four) v[1] = (float)(rand01() * 1.5);
    double z = rand01() * 2 - 1;
    v[2] = (float)z;
    double l = sqrt(((double)v[0] * v[0] + (double)v[1] * v[1]) + z * z);
    if (l > 0) {
        double k = 1.0 / l;
        v[0] = (float)(k * v[0]), v[1] = (float)(k * v[1]), v[2] = (float)(z * k);
    }
}

void part_burst(ParticlePool *pp, const float at[3], int a, int b)
{
    if (!a && !b) {   /* 0x48eb55: 20 petals, the odd ones of list M */
        for (int i = 0; i < 20; i++) {
            float *org, *pr, *phi, *om, *age, *life;
            if (i & 1) {
                PartMat *m = take_m(pp);
                if (!m) continue;
                m->kind = 4, m->uv = 0, m->size = 100, m->ang = 0, m->img = 13;
                m->rgba[0] = m->rgba[1] = m->rgba[2] = 0x80, m->rgba[3] = 0;
                m->fn = PART_M_PETAL;
                float A = (float)(rand01() * 3.1415927410125732), B = (float)(rand01() * 3.1415927410125732);
                float C = (float)(rand01() * 3.1415927410125732);
                float cA = (float)cos(A), sA = (float)sin(A), cB = (float)cos(B), sB = (float)sin(B);
                float cC = (float)cos(C), sC = (float)sin(C);
                float M1[9] = { cA, 0, -sA, 0, 1, 0, sA, 0, cA };   /* about y */
                float M2[9] = { 1, 0, 0, 0, cB, -sB, 0, sB, cB };   /* about x */
                const float M3[9] = { cC, -sC, 0, sC, cC, 0, 0, 0, 1 };   /* about z */
                mat_mul(M2, M1, M2);
                mat_mul(m->m, M2, M3);
                org = m->org, pr = &m->r, phi = &m->phi, om = &m->omega, age = &m->age, life = &m->life;
            } else {
                Particle *e = part_take(pp);
                if (!e) continue;
                e->kind = 4, e->uv = 0, e->ang = 0, e->size = 100, e->img = 12;
                e->rgba[0] = e->rgba[1] = e->rgba[2] = 0x80, e->rgba[3] = 0;
                e->fn = PART_PETAL;
                org = e->org, pr = &e->pr, phi = &e->phi, om = &e->omega, age = &e->age, life = &e->life;
            }
            *age = (float)-((rand01() * 0.019999997690320015 + 0.020000001415610313) * i);   /* its start */
            *life = 0.8f;
            memcpy(org, at, 3 * sizeof *org);
            *phi = (float)(rand01() * 3.1415927410125732);
            *om = (float)(rand01() * 5.5 + 0.5f);
            *pr = (float)(rand01() * 250.0f);
        }
        return;
    }
    /* 0x48eddd: the outfit's picture (+0xba4 + 1 -> 0, 5, 1, 2, 4, 3: the table 0x4ce0e4 of image 82's corners) */
    static const int idx_of[6] = { 0, 5, 1, 2, 4, 3 };
    static const int32_t rect[6][4] = { { 128, 65, 191, 127 }, { 192, 65, 254, 126 }, { 128, 128, 191, 191 },
                                        { 192, 128, 255, 191 }, { 128, 193, 191, 254 }, { 192, 192, 254, 254 } };
    int o = pp->host.outfit ? pp->host.outfit(pp->host.ctx) + 1 : 0;
    int idx = o >= 0 && o <= 5 ? idx_of[o] : 0;
    int img = 14, n = 25;
    float uvr[4] = { 0, 0, 0, 0 };
    if (b) {
        img = 82, n = 20;
        double w = (pp->host.img_w ? pp->host.img_w(pp->host.ctx, 82) : 256) - 1.0f;
        const int32_t *r = rect[idx];
        uvr[0] = (float)(r[0] / w), uvr[3] = (float)(1.0f - r[1] / w);
        uvr[2] = (float)(r[2] / w), uvr[1] = (float)(1.0f - r[3] / w);
    }
    for (int k = 0; k < n; k++) {   /* smoke, blended */
        Particle *e = part_take(pp);
        if (!e) continue;
        e->age = 0, e->life = 0.8f;
        e->kind = 4, e->uv = 0;
        crt_rand();   /* 0x41ffc0(0x200): overwritten */
        e->ang = 0x100;
        e->fn = PART_SMOKE;
        e->img = img, e->size = 50;
        e->rgba[0] = e->rgba[1] = e->rgba[2] = 0x80, e->rgba[3] = 0xff;
        if (b) e->uv = 6, memcpy(e->uvr, uvr, sizeof uvr);
        burst_way(e->org, 1);
        for (int j = 0; j < 3; j++) e->pos[j] = (float)((double)e->org[j] * 30.0f + at[j]);
    }
    for (int k = 0; k < 20; k++) {   /* smoke, added */
        Particle *e = part_take(pp);
        if (!e) continue;
        e->age = 0, e->life = 1.1f;
        e->kind = 5, e->uv = 0;
        crt_rand();
        e->ang = 0x100;
        e->fn = PART_SMOKE_ADD;
        e->img = 11, e->size = 20;
        e->rgba[0] = e->rgba[1] = e->rgba[2] = 0x80, e->rgba[3] = 0xff;
        burst_way(e->org, 0);
        double r = rand01() * 55.0f + 5.0f;
        for (int j = 0; j < 3; j++) e->pos[j] = (float)(r * e->org[j] + at[j]);
    }
}

void part_convert(ParticlePool *pp, const float obj_pos[3], int32_t a, int simple)
{
    float at[3] = { obj_pos[0], obj_pos[1], obj_pos[2] };
    if (a == 2) at[1] = (float)((double)at[1] + 100.0f);
    part_burst(pp, at, a == 0, simple);
    if (!simple) return;
    PartTimer *t = take_t(pp);   /* 0x48f72b: 0.4 s, then 0x48f770 */
    if (!t) return;
    t->life = 0.4f;
    t->fn = PART_T_BURST;
    memcpy(t->pos, at, sizeof at);
}

int part_shake(ParticlePool *pp, int32_t cam, float life)
{
    PartTimer *t = take_t(pp);   /* 0x489576 / 0x489536 */
    if (!t) return 0;
    t->life = life;
    t->fn = PART_T_SHAKE;
    t->cam = cam;
    return 1;
}

static void wake(const ParticlePool *pp, Particle *p);
static void mote(const ParticlePool *pp, Particle *p, float dt, int glow);

void part_orbit(ParticlePool *pp, const float at[3], int32_t owner, int energy)
{
    for (int k = 0; k < 0x1fe; k += 0xaa) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0, p->life = 1.0f;
        p->fn = PART_ORBIT;
        p->img = energy ? 81 : 11, p->kind = 5, p->uv = 0;   /* the common bank's + 0x62b8 / + 0xd68 */
        p->flag = energy == 2;   /* a power-up's (0x49a960): its update 0x49a7f0 leaves the grey alone */
        p->ang = crt_rand() % 0x200;                         /* 0x41ffc0(0x200) */
        p->size = 100.0f;
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        memcpy(p->org, at, sizeof p->org);   /* +0x64 */
        p->pr = energy == 2 ? 60.0f : energy ? 55.0f : 35.0f;   /* +0x60 */
        p->phase = (float)k;                 /* +0x5c */
        p->owner = owner;                    /* +0x58 */
        p->held = energy != 1;   /* the seed's and the power-up's follow the object's +0xc */
    }
}

/* 0x495350 / 0x495b20 (fade = 0) and 0x495430 / 0x495a70 (fade = 1) */
static void orbit(const ParticlePool *pp, Particle *p, float dt, int fade)
{
    const PartHost *h = &pp->host;
    float f = (float)((double)p->age * 3.3333332538604736);
    if (!fade) p->age = 0;
    p->phase = (float)((double)dt * 400.0f + p->phase);
    int32_t k = fistp_f(p->phase) & 0x1ff;
    if (p->held && h->obj_pos) h->obj_pos(h->ctx, p->owner, p->org);   /* the seed's +0xc now */
    float x = (float)((double)hud_sin_table()[k] * p->pr + p->org[0]);
    p->pos[2] = (float)((double)hud_cos_table()[k] * p->pr + p->org[2]);
    p->pos[0] = x, p->pos[1] = p->org[1];
    if (fade) {
        p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)ftol((1.0 - f) * 128.0f);
        return;
    }
    if (!p->flag) p->rgba[0] = p->rgba[1] = p->rgba[2] = h->frozen && h->frozen(h->ctx) ? 0 : 0x80;
    if (!(h->obj_seen && h->obj_seen(h->ctx, p->owner))) p->life = 0.30000001192092896f, p->fn = PART_ORBIT_FADE;
}

void part_pickburst(ParticlePool *pp, const float at[3], int img, int launch)
{
    for (int i = 0; i < 10; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0, p->life = 0.4000000059604645f;
        p->fn = PART_PICKBURST;
        p->img = img, p->kind = 5, p->uv = 0;
        p->ang = crt_rand() % 0x200;   /* 0x41ffc0(0x200) */
        p->size = 100.0f;
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0, p->rgba[3] = 0xff;
        memcpy(p->org, at, sizeof p->org);                     /* +0x70 */
        p->omega = (float)(rand01() * 0.5f + 1.0f);            /* +0x64 */
        p->phi = (float)((double)i * 1.2999999523162842);      /* +0x60 */
        double r = rand01() * 0.30000001192092896;
        p->delay = (float)r;                                   /* +0x84 */
        p->life = (float)(r + p->life);
        p->flag = 1;                                           /* +0x58 */
        p->launch = i == 0 ? launch : 0;                       /* +0x5c */
    }
}

/* 0x495620 */
static void pickburst(const ParticlePool *pp, Particle *p)
{
    if (p->delay > p->age) {
        p->flag = 1;
        return;
    }
    if (p->flag) p->flag = 0, p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80;
    float u = (float)(((double)p->age - p->delay) * 2.5f);
    double om = 1.0 - u;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)ftol(om * 128.0f);
    float A = (float)((double)u * 100.0f);          /* u x +0x80 */
    double B0 = om * 100.0f;                        /* (1 - u) x +0x68 */
    A = (float)((double)A + -30.0f);                /* + +0x7c */
    float B = (float)(B0 + 10.0f);                  /* + +0x6c */
    double a = ((double)u * p->omega * -4.0f + p->phi) * 0.5f;
    const float q[4] = { 0, (float)sin(a), 0, (float)cos(a) };
    double Q[9];
    quat_mat(q, Q);
    double x = Q[6] * B + Q[3] * A;
    float y = (float)(Q[7] * B + Q[4] * A), z = (float)(Q[8] * B + Q[5] * A);
    p->pos[0] = (float)(x + p->org[0]);
    p->pos[1] = (float)((double)y + p->org[1]);
    p->pos[2] = (float)((double)z + p->org[2]);
    if (u >= 0.20000000298023224f && p->launch) {   /* 0x495765 */
        if (pp->host.launch) pp->host.launch(pp->host.ctx, p->launch);
        p->launch = 0;
    }
}

void part_pick_glow(const float at[3], const float eye[3], float a, int kind, Particle out[2], float sort[3])
{
    double dx = (double)eye[0] - at[0];
    float dy = (float)((double)eye[1] - at[1]), dz = (float)((double)eye[2] - at[2]);
    double l = sqrt((double)dz * dz + (double)dy * dy + dx * dx);
    if (l > 0) {
        double k = 1.0 / l;
        dx = k * dx, dy = (float)(dy * k), dz = (float)(dz * k);
    }
    sort[0] = (float)(at[0] - dx * 200.0f);
    sort[1] = (float)(at[1] - (double)dy * 200.0f);
    sort[2] = (float)(at[2] - (double)dz * 200.0f);
    uint8_t v = (uint8_t)fistp_f((double)a * 255.0f);
    memset(out, 0, 2 * sizeof out[0]);
    for (int i = 0; i < 2; i++) {
        Particle *p = &out[i];
        p->life = 1e-9f, p->mask = -1;
        memcpy(p->pos, at, sizeof p->pos);
        p->ang = kind ? 0x100 : 0;
    }
    out[0].img = kind ? 49 : 9, out[0].kind = 5, out[0].size = 230.0f;   /* the common bank's + 0x3bb8 / + 0xaf8 */
    out[0].rgba[0] = out[0].rgba[1] = out[0].rgba[2] = v, out[0].rgba[3] = 0xff;
    out[1].img = kind == 0 ? 47 : kind == 1 ? 48 : 55, out[1].kind = 4;  /* + 0x3948 / + 0x3a80 / + 0x4308 */
    out[1].size = kind ? 90.0f : 55.0f;
    out[1].rgba[0] = out[1].rgba[1] = out[1].rgba[2] = 0x80, out[1].rgba[3] = v;
}

void part_power_glow(const float at[3], const float eye[3], float a, int pic, Particle out[2], float sort[3])
{
    part_pick_glow(at, eye, a, 1, out, sort);   /* the same glow (image 49, side 230), sorted 200 farther */
    out[0].ang = out[1].ang = 0;
    out[1].img = pic, out[1].uv = 3, out[1].size = 110.0f;   /* 0x42dc0000 */
}

/* 0x41fff0 as a float: the quotient rounded under PC24 */
static float rand01f(void) { return (float)(int32_t)crt_rand() / 32767.0f; }

/* a bonus collector's sparkle (0x494d0a.. and 0x494f0a..): size rand01 x 20 + 50, then x scale; image 67 or 16 (the
 * common bank's + 0x51a8 / + 0x1380: rand() % 3 > 0 picks 67); added; a turn of rand() % 512; grey 0x80 */
static Particle *key_spark(ParticlePool *pp, float scale, float life, int fn)
{
    Particle *p = part_take(pp);
    if (!p) return NULL;
    float size = rand01f() * 20.0f + 50.0f;   /* 0x4bbdf4, 0x4bbdac */
    p->img = crt_rand() % 3 > 0 ? 67 : 16;
    p->size = size * scale;
    p->uv = 0, p->kind = 5;
    p->ang = crt_rand() % 0x200;
    p->life = life;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    p->fn = fn;
    return p;
}

int part_key_fx(ParticlePool *pp, PartKeyFx *k, const float at[3], const float eye[3], float dt)
{
    const PartHost *h = &pp->host;
    if (h->frozen && h->frozen(h->ctx)) return 0;
    k->clock = k->clock - dt;
    float ph = dt * 512.0f + k->phase;   /* 0x4bd4ac */
    k->phase = ph;
    if (!(ph < 512.0f)) k->phase = ph - 512.0f;
    if (k->clock > 0) return 0;
    k->clock = 0.03f;   /* 0x3cf5c28f */
    float d[3] = { at[0] - eye[0], at[1] - eye[1], at[2] - eye[2] };
    float v[3] = { 0.0f - d[2], 0, d[0] - 0.0f };   /* across the line of sight, flat */
    float l = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);   /* 0x40e8a0 */
    if (l > 0) {
        float r = 1.0f / l;
        v[0] = r * v[0], v[1] = r * v[1], v[2] = r * v[2];
    }
    float u[3] = { v[2] * d[1] - v[1] * d[2], d[2] * v[0] - v[2] * d[0], v[1] * d[0] - d[1] * v[0] };
    l = sqrtf((u[0] * u[0] + u[1] * u[1]) + u[2] * u[2]);
    if (l > 0) {
        float r = 1.0f / l;
        u[0] = r * u[0], u[1] = r * u[1], u[2] = r * u[2];
    }
    const float *ct = hud_cos_table(), *st = hud_sin_table();   /* 0x5cc814, 0x5cb804 */
    for (int b = 0; b < 0x200; b += 0x100) {
        Particle *p = key_spark(pp, 0.4f, 0.45f, PART_KEY);   /* 0x4bd2bc, 0x3ee66666 */
        if (!p) continue;
        memcpy(p->pos, at, sizeof p->pos);
        int32_t i = (lrintf(k->phase) + b) & 0x1ff;
        float c = ct[i] * 60.0f, s = st[i] * 60.0f;   /* 0x4bd480 */
        for (int j = 0; j < 3; j++) p->pos[j] = c * v[j] + p->pos[j];
        for (int j = 0; j < 3; j++) p->pos[j] = s * u[j] + p->pos[j];
    }
    return 1;
}

void part_key_take(ParticlePool *pp, const float at[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    t->life = 0.5f;
    t->fn = PART_T_KEY;
    t->kclock = 0;
    memcpy(t->pos, at, sizeof t->pos);
}

/* 0x494eb0: clock -= dt; out (<= 0): += 0.07, and a sparkle 1.5 times the size, 0.5 s, 60 toward the camera */
static void key_take_t(ParticlePool *pp, PartTimer *t, float dt)
{
    float c = t->kclock - dt;
    t->kclock = c;
    if (c > 0) return;
    t->kclock = c + 0.07f;   /* 0x4bf09c */
    Particle *p = key_spark(pp, 1.5f, 0.5f, PART_KEY_TAKE);   /* 0x4bbdec */
    if (!p) return;
    memcpy(p->pos, t->pos, sizeof p->pos);
    float e[3] = { 0, 0, 0 };
    if (pp->host.eye) pp->host.eye(pp->host.ctx, e);
    float dx = e[0] - p->pos[0], dy = e[1] - p->pos[1], dz = e[2] - p->pos[2];
    float l = sqrtf((dz * dz + dy * dy) + dx * dx);
    if (l > 0) {
        float r = 1.0f / l;
        dx = dx * r, dy = dy * r, dz = dz * r;
    }
    p->pos[0] = p->pos[0] - dx * 60.0f;
    p->pos[1] = p->pos[1] - dy * 60.0f;
    p->pos[2] = p->pos[2] - dz * 60.0f;
}

/* 0x494e20 (fade 1 - t) and 0x495030 (in and out: t, then 1 - t past 0.5, doubled): grey x 128 (fistp), the size
 * grows by dt x 20 */
static void key_spark_upd(Particle *p, float dt, int take)
{
    float c;
    if (!take) c = (1.0f - p->t) * 128.0f;
    else {
        c = p->t < 0.5f ? p->t : 1.0f - p->t;
        c = (c + c) * 128.0f;
    }
    p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)lrintf(c);
    p->size = dt * 20.0f + p->size;
}

/* 0x492250, the sprite module's glow (src/sprite.c): grey fistp(50 x (2t, then 2 - 2t past 0.5)) */
static void spr_glow(Particle *p)
{
    float t = p->t, v;
    if (!(t > 0.5f)) v = t + t;
    else {
        v = (float)(t - 0.5f);
        v = (float)(1.0f - (float)(v + v));
    }
    uint8_t g = (uint8_t)lrintf((float)(v * 50.0f));   /* 0x4bbdac */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
}

/* ---- type 240's FX 0x490fc0 (docs/PINWHEEL.md) ---- */
#define SPIN_FAR2 6000000.0f   /* 0x4bf058 */

void part_spin(ParticlePool *pp, int32_t owner, float period, float life, float spread, float dist, int n)
{
    for (int i = 0; i < n; i++) {
        PartTimer *s = take_t(pp);
        if (!s) return;   /* the original writes through 0x48dd80's NULL */
        s->life = 1.0f;   /* 0x3f800000 */
        s->fn = PART_T_SPIN;
        s->turn = n > 1 ? (float)((float)(spread / (float)(n - 1)) * (float)i) - (float)(spread * 0.5f) : spread;
        s->dist = dist;
        s->period = period;
        s->clock = 0;
        s->blife = life;
        s->target = owner;
        s->far_ = 0;
    }
}

/* the way from a marker's first point to its second, normalized when it has a length: ((z z + y y) + x x) */
static void spin_way(const float q[6], float d[3])
{
    d[0] = q[3] - q[0], d[1] = q[4] - q[1], d[2] = q[5] - q[2];
    float l = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (l > 0) {
        float r = 1.0f / l;   /* 0x4bb250 */
        d[0] = d[0] * r, d[1] = d[1] * r, d[2] = d[2] * r;
    }
}

/* 0x491060 */
static void spin_t(ParticlePool *pp, PartTimer *s, float dt)
{
    const PartHost *h = &pp->host;
    if (!h->obj_seen || !h->obj_seen(h->ctx, s->target)) {   /* +0x3c: the object's +0x174 */
        s->life = 0;
        return;
    }
    s->age = 0;
    float at[3] = { 0, 0, 0 }, e[3] = { 0, 0, 0 };
    if (h->obj_pos) h->obj_pos(h->ctx, s->target, at);
    if (h->eye) h->eye(h->ctx, e);
    float dx = at[0] - e[0], dy = at[1] - e[1], dz = at[2] - e[2];
    float d2 = (dz * dz + dy * dy) + dx * dx;
    float *pd = h->obj_d2 ? h->obj_d2(h->ctx, s->target) : NULL;
    if (pd) *pd = d2;   /* +0x17c */
    s->clock = s->clock - dt;
    if (s->clock > 0) return;
    s->clock = s->period;
    if (d2 <= SPIN_FAR2) s->far_ = 0;
    if (s->far_) return;
    if (!(d2 < SPIN_FAR2)) s->far_ = 1;
    float q[6];
    for (int32_t i = 0; h->marker1 && h->marker1(h->ctx, s->target, i, q, q + 3); i++) {
        Particle *p = part_take(pp);
        if (!p) continue;   /* the original writes through 0x48ddc0's NULL */
        p->life = s->blife;
        p->kind = 5, p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffd0(0, 0x200) */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = 0xff;
        spin_way(q, p->dir);                        /* +0x5c */
        memcpy(p->org, q, sizeof p->org);           /* +0x68 */
        p->idx = i;                                 /* +0x7c */
        p->owner = s->target;                       /* +0x58 */
        if (s->far_) {
            p->img = 57, p->size = 160.0f;           /* the common bank's + 0x4578; 0x43200000 */
            p->fn = PART_SPIN_FAR;
        } else {
            p->pr = s->dist;                         /* +0x78 */
            p->img = 51;                             /* + 0x3e28 */
            p->fn = PART_SPIN_NEAR;
        }
    }
}

/* 0x491400: t = age / life; grey fistp((1 - t) x 255); side t x 70 + 50; at org + t dist x the way; it ends once the
 * object is far */
static void spin_near(const ParticlePool *pp, Particle *p)
{
    float t = p->age / p->life;
    float g = (1.0f - t) * 255.0f;   /* 0x4bbf60 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = (uint8_t)lrintf(g);
    p->size = t * 70.0f + 50.0f;     /* 0x4bd6f0, 0x4bbdac */
    float s = t * p->pr;
    for (int j = 0; j < 3; j++) p->pos[j] = s * p->dir[j] + p->org[j];
    const float *pd = pp->host.obj_d2 ? pp->host.obj_d2(pp->host.ctx, p->owner) : NULL;
    if (pd && !(*pd < SPIN_FAR2)) p->life = 0;
}

/* 0x4912a0: ends with the object's +0x174 clear; else its marker again, 40 out along its way, turned by the way's
 * slope (atan(y / x) / pi x -256, + 256 for x < 0, + 128; x within 0.001 of 0 taken as 0.001); held at age 0 while
 * the object is far, ended once it is near */
static void spin_far(const ParticlePool *pp, Particle *p)
{
    const PartHost *h = &pp->host;
    if (!h->obj_seen || !h->obj_seen(h->ctx, p->owner)) {
        p->life = 0;
        return;
    }
    float q[6] = { 0, 0, 0, 0, 0, 0 }, d[3];
    if (h->marker1) h->marker1(h->ctx, p->owner, p->idx, q, q + 3);
    spin_way(q, d);
    for (int j = 0; j < 3; j++) p->pos[j] = d[j] * 40.0f + q[j];   /* 0x4bd2c4 */
    float x = d[0];
    if (!(x > 0.001f) && !(x < -0.001f)) x = 0.001f;   /* 0x4bbe94, 0x4bef98, 0x3a83126f */
    float a = (float)(atan((double)(float)(d[1] / x)) * (double)0.31830987f);   /* fpatan, then 0x4bbde8 */
    a = a * -256.0f;   /* 0x4bbfa0 */
    if (x < 0) a = a + 256.0f;
    a = a + 128.0f;    /* 0x4bb234 */
    p->ang = (int32_t)lrintf(a);
    const float *pd = h->obj_d2 ? h->obj_d2(h->ctx, p->owner) : NULL;
    if (pd && *pd < SPIN_FAR2) p->life = 0;
    else p->age = 0;
}

void part_flutter_spark(ParticlePool *pp, const float at[3])
{
    for (int k = 0; k < 2; k++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = 0.35f;                              /* 0x3eb33333 */
        p->fn = PART_FLUTTER;
        p->img = 65;                                  /* the common bank's + 0x4f38 */
        p->kind = 5, p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
        p->size = 20.0f;                              /* 0x41a00000 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        memcpy(p->pos, at, sizeof p->pos);
    }
}

int part_drip(ParticlePool *pp, const float at[3], const float dir[3], int n, float spread, float life)
{
    int made = 0;
    for (int k = 0; k < n; k++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->life = life;
        p->age = 0;
        p->fn = PART_DRIP;
        p->img = 68;                                       /* the common bank's + 0x52e0 */
        p->kind = 4, p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);           /* 0x41ffc0(0x200) */
        p->size = rand01f() * 3.0f + 10.0f;                /* 0x4bb288, 0x4bb238 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        memcpy(p->pos, at, sizeof p->pos);
        float *v = p->org;
        memcpy(v, dir, sizeof p->org);
        if (spread != 0) {   /* 0x48a716: each axis + rand01 x 2s - s (3 rand()), then normalized */
            float lo = -spread;
            for (int j = 0; j < 3; j++) {
                float r = rand01f();
                v[j] = (r * (spread - lo) + v[j]) + lo;
            }
            float len = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
            if (len > 0) {
                float inv = 1.0f / len;
                for (int j = 0; j < 3; j++) v[j] = inv * v[j];
            }
        }
        for (int j = 0; j < 3; j++) v[j] = v[j] * 300.0f;   /* 0x4bbe10 */
        made++;
    }
    return made;
}

int part_wand_trail(ParticlePool *pp, const float at[3])
{
    Particle *p = part_take(pp);
    if (!p) return 0;
    p->age = 0;
    p->life = 1.0f;
    p->fn = PART_WAND_TRAIL;
    p->img = 67;                                  /* the common bank's + 0x51a8 */
    p->kind = 5, p->uv = 0;
    p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
    p->size = 40.0f;                              /* 0x42200000 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    memcpy(p->pos, at, sizeof p->pos);
    return 1;
}

int part_seed_glint(ParticlePool *pp, const float at[3])
{
    Particle *p = part_take(pp);
    if (!p) return 0;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    p->img = 44;                                  /* the common bank's + 0x35a0 */
    memcpy(p->pos, at, sizeof p->pos);
    p->life = 0.5f;
    p->size = 20.0f;                              /* 0x41a00000 */
    p->uv = 0, p->kind = 5;
    p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
    p->fn = PART_SEED_GLINT;
    return 1;
}

int part_seed_ring(ParticlePool *pp, const float at[3])
{
    int made = 0;
    for (int i = 0; i < 6; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = 0.8f;                               /* 0x3f4ccccd */
        p->kind = 4, p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
        p->fn = PART_SEED_RING;
        p->size = 65.0f;                              /* 0x42820000 */
        p->img = 18;                                  /* the common bank's + 0x15f0 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        float a = (float)i * 1.04666674f;             /* fild, 0x4bef9c */
        float c = (float)cos((double)a), s = (float)sin((double)a);   /* fcos / fsin: their sum with 0 rounds them */
        float y = 0.0f;
        float len = sqrtf((float)((float)(s * s) + (float)(y * y)) + (float)(c * c));
        p->org[0] = c, p->org[1] = y, p->org[2] = s;   /* +0x58: its way */
        if (len > 0.0f) {
            float inv = 1.0f / len;
            p->org[0] = c * inv, p->org[1] = y * inv, p->org[2] = s * inv;
        }
        memcpy(p->pos, at, sizeof p->pos);
        memcpy(p->dir, at, sizeof p->dir);            /* +0x64: its start */
        p->lift = 1.0f;                               /* +0x70 */
        made++;
    }
    return made;
}

int part_seed_spark(ParticlePool *pp, const float b[3], float t)
{
    int made = 0;
    for (int i = 0; i < 2; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        float r = rand01f();
        p->size = (float)((float)(r + 1.0f) * 20.0f) * 3.0f;   /* 0x4bbdf4, then 0x4bb288 */
        p->img = i & 1 ? 44 : 16;                     /* the common bank's + 0x35a0, + 0x1380 */
        p->uv = 0, p->kind = 5;
        p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
        p->life = 1.0f;
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        p->fn = PART_SEED_SPARK;
        memcpy(p->pos, b, sizeof p->pos);
        float d[3];
        for (int j = 0; j < 3; j++) d[j] = (float)(rand01f() * 100.0f) - 50.0f;   /* 0x4bb258, 0x4bbdac */
        float len = sqrtf((float)((float)(d[2] * d[2]) + (float)(d[1] * d[1])) + (float)(d[0] * d[0]));
        if (len > 0.0f) {
            float inv = 1.0f / len;
            for (int j = 0; j < 3; j++) d[j] = inv * d[j];
        }
        float k = rand01f() * 50.0f;                  /* 0x4bbdac */
        for (int j = 0; j < 3; j++) p->pos[j] = (float)(k * d[j]) + p->pos[j];
        if (!(t < 3.0f)) p->pos[1] = p->pos[1] + 30.0f;   /* 0x4bb288, 0x4bd470 */
        float eye[3] = { 0, 0, 0 };
        if (pp->host.eye) pp->host.eye(pp->host.ctx, eye);   /* [0x55a118] */
        float e[3] = { eye[0] - p->pos[0], eye[1] - p->pos[1], eye[2] - p->pos[2] };
        float el = sqrtf((float)((float)(e[2] * e[2]) + (float)(e[1] * e[1])) + (float)(e[0] * e[0]));
        if (el > 0.0f) {
            float inv = 1.0f / el;
            for (int j = 0; j < 3; j++) e[j] = inv * e[j];
        }
        if (t < 3.0f)
            for (int j = 0; j < 3; j++) p->pos[j] = (float)(e[j] * 60.0f) + p->pos[j];   /* 0x4bd480 */
        made++;
    }
    return made;
}

/* 0x48a0f0 */
static void seed_glint(Particle *p, float dt)
{
    p->pos[1] = p->pos[1] - (float)(dt * 150.0f);   /* 0x4bbd8c */
    p->size = (float)(dt * 40.0f) + p->size;        /* 0x4bd2c4 */
    if (p->t > 0.5f) {                              /* 0x4bbd50 */
        float f = 1.0f - p->t;
        uint8_t g = (uint8_t)fistp_f((float)((float)(f + f) * 128.0f));   /* 0x4bb234 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    }
}

/* 0x48a250 */
static void seed_spark(Particle *p, float dt)
{
    float f = p->t < 0.5f ? p->t : 1.0f - p->t;   /* 0x4bbd50 */
    uint8_t g = (uint8_t)fistp_f((float)((float)(f + f) * 90.0f));   /* 0x4bd494 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    p->size = (float)(dt * 80.0f) + p->size;      /* 0x4bd4b0 */
}

/* 0x48ad30: grey fistp((1 - t) x 128) */
static void wand_trail(Particle *p)
{
    float g = (1.0f - p->t) * 128.0f;   /* 0x4bb250, 0x4bb234: stored, then fistp */
    uint8_t c = (uint8_t)lrintf(g);
    p->rgba[0] = p->rgba[1] = p->rgba[2] = c;
}

/* _CIacos under the game's control word (player.c's x87_acos): only fpatan is wide */
static double drip_acos(float x)
{
    float a = 1.0f + x, b = 1.0f - x;
    return atan2((double)sqrtf(a * b), (double)x);
}

/* 0x48a840 (fall 800, 0x4bb260) and 0x490580 (a splash's drop, fall 1000, 0x4bbe20): alpha fistp((1 - t) x 255);
 * its way's y less dt x fall, a step along it; then its turn on the screen: the way of pos -> pos + 50 x way through
 * camera 0's view matrix (columns x and y of the renderer's R+0x20c, the frame's camera 0x423200), normalized, its
 * angle 0x490770 (acos x in degrees, 360 less it for y < 0) less 360 past 360, uvs 0 between 90 and 270 (else 1),
 * the turn fistp(angle x 512 / 360) */
static void drip(const ParticlePool *pp, Particle *p, float dt, float fall)
{
    float g = (1.0f - p->t) * 255.0f;   /* 0x4bb250, 0x4bbf60: stored, then fistp */
    p->rgba[3] = (uint8_t)lrintf(g);
    float *v = p->org;
    v[1] = v[1] - dt * fall;
    for (int j = 0; j < 3; j++) p->pos[j] = dt * v[j] + p->pos[j];
    float m[2][4];
    if (!pp->host.view2 || !pp->host.view2(pp->host.ctx, m)) return;
    const float *a = p->pos;
    float b[3];
    for (int j = 0; j < 3; j++) b[j] = v[j] * 50.0f + a[j];   /* 0x4bbdac */
    float ax = ((a[2] * m[0][2] + a[1] * m[0][1]) + a[0] * m[0][0]) + m[0][3];
    float ay = ((a[2] * m[1][2] + a[1] * m[1][1]) + a[0] * m[1][0]) + m[1][3];
    float bx = ((b[2] * m[0][2] + b[1] * m[0][1]) + b[0] * m[0][0]) + m[0][3];
    float by = ((b[2] * m[1][2] + b[1] * m[1][1]) + b[0] * m[1][0]) + m[1][3];
    float d[2] = { bx - ax, by - ay };
    float len = sqrtf(d[1] * d[1] + d[0] * d[0]);
    if (len > 0) {
        float inv = 1.0f / len;
        d[0] = inv * d[0], d[1] = inv * d[1];
    }
    float ang = (float)(drip_acos(d[0]) * (double)57.2957992553711f);   /* 0x4befc8 */
    if (d[1] < 0) ang = 360.0f - ang;   /* 0x4befc4 */
    if (!(ang < 360.0f)) ang = ang - 360.0f;
    p->uv = ang > 90.0f && ang < 270.0f ? 0 : 1;   /* 0x4bd494, 0x4befc0 */
    float s = ang * 1.42222226f;   /* 0x4befbc: stored, then fistp */
    p->ang = (int32_t)lrintf(s);
}

void part_splash(ParticlePool *pp, const float at[3], float s, int flag)
{
    float s25 = s * 25.0f;   /* 0x4bead8 */
    for (int k = 0; k < 20; k++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = rand01f() * 0.25f + 0.75f;          /* 0x4bbf5c, 0x4bc4f0 */
        p->fn = PART_SPLASH;                          /* +0x88 0x490580 */
        p->kind = 4;
        p->img = 77;                                  /* the common bank's + 0x5dd8 */
        p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
        float r = rand01f();
        p->size = (s * 40.0f - s25) * r + s25;        /* 0x4bd2c4 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        memcpy(p->pos, at, sizeof p->pos);
        float *v = p->org;   /* +0x58: a way, x and z in -1..1, y in 0..1 */
        r = rand01f();
        v[0] = (r + r) - 1.0f;
        v[1] = rand01f();
        r = rand01f();
        v[2] = (r + r) - 1.0f;
        float len = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
        if (len > 0) {
            float inv = 1.0f / len;
            for (int j = 0; j < 3; j++) v[j] = inv * v[j];
        }
        for (int j = 0; j < 3; j++) p->pos[j] = s25 * v[j] + p->pos[j];
        float sp = s * 400.0f;   /* 0x4bd478 */
        for (int j = 0; j < 3; j++) v[j] = sp * v[j];
    }
    Particle *p = part_take(pp);
    if (!p) return;
    p->age = 0;
    p->life = 0.2f;                                         /* 0x3e4ccccd */
    p->fn = flag == 1 ? PART_WADE_FLASH : PART_SPLASH_FLASH;   /* 0x490810, 0x4907a0 */
    p->kind = 4;
    p->img = 77;   /* + 0x5a30 (74) first, then + 0x5dd8; the update sets its own */
    p->uv = 0;
    p->ang = (int32_t)(crt_rand() % 0x200u);
    p->size = s * 200.0f;                                   /* 0x4bbd90 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    memcpy(p->pos, at, sizeof p->pos);
}

/* 0x4907a0 / 0x490810: the picture of its third of the life (_ftol(t x -3), a table read backwards), side += dt x
 * 100 */
static void splash_flash(Particle *p, float dt, int wade)
{
    static const uint8_t img[2][3] = { { 74, 75, 76 }, { 108, 109, 76 } };   /* 0x1004a.., 0x1006c.. & 0xffff */
    float f = p->t * -3.0f;   /* 0x4bf048 */
    int k = -(int)f;
    p->img = img[wade][k < 0 ? 0 : k > 2 ? 2 : k];
    p->size = dt * 100.0f + p->size;   /* 0x4bb258 */
}

int part_tank_trail(ParticlePool *pp, float *clock, const float at[3], const float eye[3], float dt)
{
    *clock = *clock - dt;
    if (*clock > 0) return 0;
    *clock = *clock + 0.05f;   /* 0x4bbd98 */
    Particle *p = part_take(pp);
    if (!p) return 0;
    memcpy(p->pos, at, sizeof p->pos);
    p->size = rand01f() * 30.0f + 135.0f;          /* 0x4bd470, 0x4bf0c4 */
    p->ang = (int32_t)(crt_rand() % 0x200u);      /* 0x41ffc0(0x200) */
    p->uv = 0, p->kind = 5;
    p->rgba[3] = 0xff;
    p->img = 28;                                  /* the common bank's + 0x2220 */
    p->fn = PART_TANK_TRAIL;                      /* +0x88 0x499e40 */
    p->life = 0.5f;
    p->col[0] = p->col[1] = p->col[2] = 0x80;     /* +0x58..+0x5b: 0x80 x 3, 0xff */
    float dx = eye[0] - p->pos[0], dy = eye[1] - p->pos[1], dz = eye[2] - p->pos[2];
    float len = sqrtf((dz * dz + dy * dy) + dx * dx);
    if (len > 0) {
        float inv = 1.0f / len;
        dx = dx * inv, dy = dy * inv, dz = dz * inv;
    }
    p->pos[0] = dx * 100.0f + p->pos[0];          /* 0x4bb258 */
    p->pos[1] = dy * 100.0f + p->pos[1];
    p->pos[2] = dz * 100.0f + p->pos[2];
    return 1;
}

/* 0x499e40: each grey fistp((1 - t) x its colour x 0.6), side -= dt x 150 */
static void tank_trail(Particle *p, float dt)
{
    for (int k = 0; k < 3; k++) {
        float g = (float)((float)(1.0f - p->t) * (float)p->col[k]) * 0.6f;   /* 0x4bd2c0 */
        p->rgba[k] = (uint8_t)lrintf(g);
    }
    p->size = p->size - dt * 150.0f;   /* 0x4bbd8c */
}

void part_tank_burst(ParticlePool *pp, const float at[3], int bad)
{
    for (int k = 0; k < 20; k++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        memcpy(p->pos, at, sizeof p->pos);
        p->size = rand01f() * 42.0f + 189.0f;          /* 0x4bf0d0, 0x4bf0cc */
        p->ang = (int32_t)(crt_rand() % 0x200u);
        p->uv = 0, p->kind = 5;
        p->rgba[3] = 0xff;
        p->fn = PART_TANK_BURST;                      /* +0x88 0x49a0c0 */
        p->life = 0.5f;
        p->col[0] = p->col[1] = p->col[2] = 0x80;
        float *v = p->dir;   /* +0x5c: its way */
        float r = rand01f();
        v[0] = (r + r) - 1.0f;
        v[1] = rand01f() * 0.9f + 0.1f;               /* 0x4bf0c8, 0x4bb240 */
        r = rand01f();
        v[2] = (r + r) - 1.0f;
        float len = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
        if (len > 0) {
            float inv = 1.0f / len;
            for (int j = 0; j < 3; j++) v[j] = inv * v[j];
        }
        float sp = rand01f() * 200.0f + 300.0f;       /* 0x4bbd90, 0x4bbe10 */
        for (int j = 0; j < 3; j++) v[j] = sp * v[j];
        int odd = 1, pick = 1;
        if (!bad) {
            pick = (int)(crt_rand() % 5u);            /* 0x41ffc0(5) */
            odd = pick & 1;
        }
        if (odd) {   /* half the side, list 4, image 30 (good, life 1) or 33 (bad), grey 0x80, turn 256 */
            p->size = p->size * 0.5f;                 /* 0x4bbd50 */
            p->kind = 4;
            p->img = bad ? 33 : 30;                   /* + 0x2838 / + 0x2490 */
            p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80;
            p->ang = 0x100;
            if (!bad) p->life = 1.0f;
        } else p->img = pick == 0 ? 29 : 28;          /* + 0x2358 / + 0x2220 */
    }
}

/* 0x49a0c0: on list 5 each grey fistp((1 - t) x its colour), on list 4 the alpha fistp((1 - t) x 255); the way's y
 * less dt x 800, then a step along it */
static void tank_burst(Particle *p, float dt)
{
    if (p->kind == 5)
        for (int k = 0; k < 3; k++) p->rgba[k] = (uint8_t)lrintf((float)((float)(1.0f - p->t) * (float)p->col[k]));
    else p->rgba[3] = (uint8_t)lrintf((float)((float)(1.0f - p->t) * 255.0f));   /* 0x4bbf60 */
    p->dir[1] = p->dir[1] - dt * 800.0f;   /* 0x4bb260 */
    for (int j = 0; j < 3; j++) p->pos[j] = dt * p->dir[j] + p->pos[j];
}

void part_splats(ParticlePool *pp, int32_t n, float len, int sw, int sh)
{
    PartScreen *s = &pp->scr;
    s->on = 1, s->mode = 0;
    float W = (float)sw, H = (float)sh;   /* [0x4ec378]+4, +8 */
    s->n = n > PART_SPLAT_MAX ? PART_SPLAT_MAX : n;
    if (n <= 0) return;
    float a = H - 80.0f;           /* 0x4bd4b0 */
    float b = (H - 120.0f) - a;    /* 0x4be42c: so y in H - 120 .. H - 80 */
    for (int i = 0; i < s->n; i++) {
        PartSplat *e = &s->e[i];
        e->time = len;
        e->v = rand01f() * 15.0f + 7.5f;   /* 0x4bbdf0, 0x4bf020 */
        float d = W / (float)n;
        float c = d * -0.25f;              /* 0x4bf0a4 */
        float r = rand01f();
        e->x = ((r * (d * 0.25f - c)) + (float)i * d) + c;   /* 0x4bbf5c: i's share of the width, jittered */
        e->y = rand01f() * b + a;
        e->z = 0;
        e->w = e->h = rand01f() * 50.0f + 100.0f;   /* 0x4bbdac, 0x4bb258 */
        e->idx = (int8_t)(crt_rand() % 3u);         /* 0x41ffc0(3) */
    }
}

void part_splats_tick(ParticlePool *pp, float dt)
{
    PartScreen *s = &pp->scr;
    s->nv = 0;
    if (!s->on) return;
    /* the list entry (0x495e16..): image 86 (+ 0x68d0), list 7, flag 0x107, FVF 0x144; first a triangle at (0, 0, 0,
     * 1), colour 0, uv (0, 0) */
    static const PartSVert z0 = { 0, 0, 0, 1.0f, 0, 0, 0 };
    s->v[0] = s->v[1] = s->v[2] = z0;
    s->nv = 3;
    static const float uvt[3][4] = {   /* [ebp-0x4c..]: u0, v0, u1, v1 */
        { 0, 1.0f, 0.5f, 0.5f }, { 0.5f, 1.0f, 1.0f, 0.5f }, { 0, 0.5f, 0.5f, 0 } };
    int live = 0;
    for (int i = 0; i < s->n; i++) {
        PartSplat *e = &s->e[i];
        if (!(e->time > 0)) continue;
        uint8_t a = 0xcc;
        if (!s->mode) {   /* mode 1 (h += (v += dt x 3) x dt, alpha fistp(time x 68) under 3) is never set */
            if (e->v > 0) {
                e->v = e->v - dt * 1.60000002f;   /* 0x4bedbc */
                if (e->v < 0) e->v = 0;
            }
            e->h = dt * e->v + e->h;
            if (e->time < 0.300000012f) {        /* 0x4bc314 */
                float f = e->time * 680.0f;       /* 0x4bf03c: stored, then fistp */
                a = (uint8_t)lrintf(f);
            }
        }
        uint32_t c = ((uint32_t)a << 24) + 0x808080u;
        const float *t = uvt[e->idx < 0 || e->idx > 2 ? 0 : e->idx];
        PartSVert *v = &s->v[s->nv];
        float x0 = e->w * -0.5f + e->x;   /* 0x4bc4ec */
        v[0] = (PartSVert){ x0, 0.0f + e->y, 0.0f + e->z, 1.0f, c, t[0], t[1] };
        v[1] = (PartSVert){ e->w + x0, 0.0f + v[0].y, 0.0f + v[0].z, 1.0f, c, t[2], t[1] };
        v[2] = (PartSVert){ 0.0f + v[1].x, e->h + v[1].y, 0.0f + v[1].z, 1.0f, c, t[2], t[3] };
        v[3] = v[0];
        v[4] = v[2];
        v[5] = (PartSVert){ 0.0f + v[0].x, e->h + v[0].y, 0.0f + v[0].z, 1.0f, c, t[0], t[3] };
        s->nv += 6;
        e->time = e->time - dt;
        live = 1;
    }
    if (!live) s->on = 0;
}

/* ---- type 321's blots (0x48f790 .. 0x490310, docs/PARTICLE.md §33) ---- */

void part_blots(ParticlePool *pp, int32_t n, int sw, int sh)
{
    PartBlots *b = &pp->blot;
    b->on = 1, b->slide = 0;
    float W = (float)sw, H = (float)sh;   /* [0x4ec378]+4, +8 */
    b->n = n > PART_BLOT_MAX ? PART_BLOT_MAX : n;   /* the original's array holds 70; its one caller asks for 70 */
    if (n <= 0) return;
    float wr = W - -100.0f, hr = H - -100.0f;   /* 0x4bc060 */
    for (int i = 0; i < b->n; i++) {
        PartSplat *e = &b->e[i];
        e->time = 9999999.0f;                  /* 0x4b18967f */
        e->v = rand01f() * 15.0f + 7.5f;       /* 0x4bbdf0, 0x4bf020 */
        e->x = rand01f() * wr - 100.0f;        /* 0x4bb258 */
        e->y = rand01f() * hr - 100.0f;
        e->z = 0;
        e->w = e->h = rand01f() * 270.0f + 80.0f;   /* 0x4befc0, 0x4bd4b0 */
        e->idx = (int8_t)(crt_rand() % 3u);         /* 0x41ffc0(3) */
    }
}

void part_blots_wipe(ParticlePool *pp)   /* 0x48f8b0 */
{
    PartBlots *b = &pp->blot;
    b->wipe = 1;
    b->clock = b->emit = b->lvl = 0;
    b->ending = 0;
}

void part_blots_end(ParticlePool *pp)   /* 0x490310 */
{
    PartBlots *b = &pp->blot;
    b->slide = 1;
    for (int i = 0; i < b->n; i++)
        if (b->e[i].time > 0) b->e[i].time = 7.0f;   /* 0x40e00000 */
}

void part_blots_reset(ParticlePool *pp, int stop_snd)   /* 0x4902e0 */
{
    PartBlots *b = &pp->blot;
    b->on = b->wipe = 0;
    if (stop_snd && pp->host.sound) pp->host.sound(pp->host.ctx, 0x61, 1);   /* 0x456240(0x61, 0) */
    b->lvl = 0;
}

/* 0x48f860: within the reach of the wipe's head, ((dz dz + dy dy) + dx dx) < r2 */
static int blot_hit(const PartBlots *b, const PartSplat *e)
{
    if (!b->on) return 0;
    float dx = e->x - b->cur[0], dy = e->y - b->cur[1], dz = e->z - b->cur[2];
    return (dz * dz + dy * dy) + dx * dx < b->r2;
}

static void blot_snd(ParticlePool *pp, int32_t id, int stop)
{
    if (pp->host.sound) pp->host.sound(pp->host.ctx, id, stop);
}

void part_blots_tick(ParticlePool *pp, float dt)
{
    PartBlots *b = &pp->blot;
    b->nv = 0;
    if (b->on) {
        /* the list entry: image 86 (+ 0x68d0), list 7, flag 0x107, FVF 0x144, as the splashes' (0x495e00) */
        static const PartSVert z0 = { 0, 0, 0, 1.0f, 0, 0, 0 };
        b->v[0] = b->v[1] = b->v[2] = z0;
        b->nv = 3;
        static const float uvt[3][4] = {
            { 0, 1.0f, 0.5f, 0.5f }, { 0.5f, 1.0f, 1.0f, 0.5f }, { 0, 0.5f, 0.5f, 0 } };
        int live = 0;
        for (int i = 0; i < b->n; i++) {
            PartSplat *e = &b->e[i];
            if (!(e->time > 0)) continue;
            uint8_t a = 0xcc;
            if (!b->slide) {
                if (e->time > 0.300000012f && blot_hit(b, e)) e->time = 0.300000012f;   /* 0x4bc314; 0x3e99999a */
                if (e->v > 0) {
                    e->v = e->v - dt * 1.60000002f;   /* 0x4bedbc */
                    if (e->v < 0) e->v = 0;
                }
                e->h = dt * e->v + e->h;
                if (e->time < 0.300000012f) {
                    float f = e->time * 680.0f;   /* 0x4bf03c: stored, then fistp */
                    a = (uint8_t)lrintf(f);
                }
            } else {
                if (e->time < 3.0f) {   /* 0x4bb288 */
                    float f = e->time * 68.0f;   /* 0x4bf038 */
                    a = (uint8_t)lrintf(f);
                }
                e->v = dt * 3.0f + e->v;
                e->h = e->v * dt + e->h;
            }
            uint32_t c = ((uint32_t)a << 24) + 0x808080u;
            const float *t = uvt[e->idx < 0 || e->idx > 2 ? 0 : e->idx];
            PartSVert *v = &b->v[b->nv];
            float x0 = e->w * -0.5f + e->x;   /* 0x4bc4ec */
            v[0] = (PartSVert){ x0, 0.0f + e->y, 0.0f + e->z, 1.0f, c, t[0], t[1] };
            v[1] = (PartSVert){ e->w + x0, 0.0f + v[0].y, 0.0f + v[0].z, 1.0f, c, t[2], t[1] };
            v[2] = (PartSVert){ 0.0f + v[1].x, e->h + v[1].y, 0.0f + v[1].z, 1.0f, c, t[2], t[3] };
            v[3] = v[0];
            v[4] = v[2];
            v[5] = (PartSVert){ 0.0f + v[0].x, e->h + v[0].y, 0.0f + v[0].z, 1.0f, c, t[0], t[3] };
            b->nv += 6;
            e->time = e->time - dt;
            live = 1;
        }
        if (!live) b->on = 0;
    }
    if (!b->wipe) return;
    const PartHost *h = &pp->host;
    float prev = b->clock;
    if (b->ending) {   /* 2 s of glints, one each 0.4 s */
        if (!(b->clock < 2.0f)) {   /* 0x4bbdc0 */
            b->wipe = 0;
            return;
        }
        b->clock = b->clock + dt;
        if (!(prev > 0)) {
            blot_snd(pp, 0x61, 1);
            blot_snd(pp, 0x62, 0);
        }
        b->emit = b->emit - dt;
        if (b->emit > 0) return;
        b->emit = b->emit + 0.400000006f;   /* 0x4bd2bc */
        b->ping = !b->ping;
        if (b->ping) blot_snd(pp, 0x62, 0);
        PartTimer *t = take_t(pp);
        if (!t) return;
        t->life = 1.0f;
        t->pos[0] = rand01f() * 520.0f + 60.0f;   /* 0x4bf034, 0x4bd480 */
        t->pos[1] = rand01f() * 360.0f + 60.0f;   /* 0x4befc4 */
        t->fn = PART_T_GLINT;
        return;
    }
    int sw = 640, sh = 480;
    if (h->screen) h->screen(h->ctx, &sw, &sh);
    float lvl = h->bird_lvl ? h->bird_lvl(h->ctx) : 0;
    b->clock = b->clock + dt;
    if (!(b->clock * 0.200000003f <= lvl)) b->clock = lvl * 5.0f;   /* 0x4bdb38, 0x4bbdd4 */
    float k = b->clock * 0.200000003f;
    b->cur[2] = 0;
    b->r2 = 10000.0f;   /* 0x461c4000 */
    float W = (float)sw, H = (float)sh;
    b->cur[0] = (W + 100.0f) * k - 100.0f;
    float h2 = H * 0.5f;
    b->cur[1] = (float)(cos((double)(k * 50.0f)) * (double)(h2 + 50.0f)) + (h2 - 50.0f);   /* 0x4bbdac; fcos */
    float d = b->clock - prev;
    b->emit = b->emit - d;
    if (d > 0) {   /* the squeak, 0.75 s apart at least on the frame's clock */
        float c = h->clock ? h->clock(h->ctx) : 0;
        if (c - b->snd_at > 0.75f) {   /* 0x4bc4f0 */
            b->snd_at = c;
            blot_snd(pp, 0x63, 0);
        }
    }
    b->lvl = lvl;
    float a0 = prev * 0.200000003f, span = k - a0;
    if (!(b->emit > 0))
        do {   /* the foam along the head's path since the last frame, one each 0.025 of the clock x 0.2 */
            float f = 1.0f - -(b->emit / dt);
            PartTimer *t = take_t(pp);
            if (t) {
                float kk = f * span + a0;
                t->life = 0.600000024f;   /* 0x3f19999a */
                t->pos[0] = kk * 740.0f - 100.0f;   /* 0x4bf030: 640 + 100, here fixed */
                t->pos[1] = (float)(cos((double)(kk * 50.0f)) * 290.0) + 190.0f;   /* 0x4bf02c, 0x4bf028 */
                t->pos[0] = rand01f() * 20.0f + t->pos[0] - 10.0f;   /* 0x4bbdf4, 0x4bb238 */
                t->pos[2] = 0;
                t->fn = PART_T_FOAM;
                t->pos[1] = rand01f() * 20.0f + t->pos[1] - 10.0f;
            }
            b->emit = b->emit + 0.0250000004f;   /* 0x4bf024 */
        } while (!(b->emit > 0));
    if (!(b->clock < 5.0f) || !b->on) {   /* across, or no blot left: the end */
        b->clock = 0;
        b->ending = 1;
    }
}

static void push_spr(ParticlePool *pp, float x, float y, int sprite, float s, uint32_t c, int flag)
{
    if (pp->nspr >= PART_T_MAX) return;
    pp->spr[pp->nspr++] = (PartSpr){ x, y, s, s, sprite, c, flag };
}

/* 0x4901b0: a puff of foam, sprite 41 (image 86's corner), its alpha 255 until t 0.7 then down to 0, its size 3 to
 * 1.5; flag 0x107 */
static void foam_t(ParticlePool *pp, PartTimer *t)
{
    float f = 1.0f;
    if (t->t > 0.699999988f) f = (1.0f - t->t) * 3.33333325f;   /* 0x4bc318, 0x4bd3cc */
    float g = f * 255.0f;   /* 0x4bbf60: stored, then fistp */
    uint32_t a = (uint32_t)lrintf(g);
    float s = ((1.0f - t->t) + 1.0f) * 1.5f;   /* 0x4bbdec */
    push_spr(pp, t->pos[0], t->pos[1], 41, s, (a << 24) + 0x909090u, 0x107);
}

/* 0x490040, the foam's end (+0x54): four bubbles about it, each 4 rand() */
static void foam_end(ParticlePool *pp, const PartTimer *p)
{
    for (int k = 0; k < 4; k++) {
        PartTimer *q = take_t(pp);
        if (!q) continue;
        q->life = rand01f() * 0.400000006f + 0.300000012f;   /* 0x4bd2bc, 0x4bf040 */
        q->pos[0] = rand01f() * 60.0f + p->pos[0] - 30.0f;  /* 0x4bd480, 0x4bd470 */
        q->pos[1] = rand01f() * 60.0f + p->pos[1] - 30.0f;
        q->pos[2] = 0;
        q->fn = PART_T_BUBBLE;
        q->vel[1] = q->vel[2] = 0;
        q->vel[0] = rand01f() * 10.0f - 50.0f;   /* 0x4bb238, 0x4bbdac */
    }
}

/* 0x4900e0: a bubble rises (160 a second, a second) and drifts; sprite 42, past t 0.8 sprite 43 growing; 0x207 */
static void bubble_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->vel[1] = t->vel[1] - dt * 160.0f;   /* 0x4bead0 */
    for (int j = 0; j < 3; j++) t->pos[j] = dt * t->vel[j] + t->pos[j];
    float s = ((1.0f - t->t) * 0.5f + 1.0f) * 0.5f;
    int sp = 42;
    if (t->t > 0.800000012f) {   /* 0x4bd29c */
        sp = 43;
        s = (((t->t - 0.800000012f) * 10.000001f) + 1.0f) * s * 0.5f;   /* 0x4bf044 */
    }
    push_spr(pp, t->pos[0], t->pos[1], sp, s, 0xff404040u, 0x207);
}

/* 0x490240: a glint of the wipe's end, sprite 45 growing 1 to 5 times, its grey 128 sin(t pi) */
static void glint_t(ParticlePool *pp, PartTimer *t)
{
    float s = t->t * 4.0f + 1.0f;   /* 0x4bbe24 */
    float fi = t->t * 256.0f;       /* 0x4bbf9c: stored, then fistp */
    int32_t i = (int32_t)lrintf(fi) & 0x1ff;
    float fg = hud_sin_table()[i] * 128.0f;   /* 0x5cb804, 0x4bb234 */
    uint32_t g = (uint32_t)(int32_t)lrintf(fg);
    push_spr(pp, t->pos[0], t->pos[1], 45, s, g * 0x10101u - 0x1000000u, 0x207);
}

/* 0x48b640 */
static void flutter_spark(Particle *p, float dt)
{
    p->size = dt * 150.0f + p->size;   /* 0x4bbd8c */
    float g = (1.0f - p->t) * 255.0f;  /* 0x4bb250, 0x4bbf60: stored, then fistp */
    uint8_t c = (uint8_t)lrintf(g);
    p->rgba[0] = p->rgba[1] = p->rgba[2] = c;
}

void part_spr_burst(ParticlePool *pp, const float pos[3], PartTimer *made[20])
{
    for (int k = 0; k < 20; k++) {   /* 0x14 */
        PartTimer *t = take_t(pp);
        if (made) made[k] = t;
        if (!t) continue;
        t->age = 0;
        t->life = 1.5f;   /* 0x3fc00000 */
        t->fn = PART_T_SPRFLASH;
        memcpy(t->pos, pos, sizeof t->pos);
        spr_mark_init(&t->mk);   /* 0x491de0 on +0x28 */
        float x = rand01f(), y, z;   /* 0x41fff0, fadd st0 st0, fsub 1 (0x4bb250) */
        t->vel[0] = (float)((float)(x + x) - 1.0f);
        y = rand01f();
        t->vel[1] = (float)((float)(y + y) + 1.0f);
        z = rand01f();
        t->vel[2] = (float)((float)(z + z) - 1.0f);
        float *v = t->vel;
        float len = sqrtf((float)((float)(v[0] * v[0]) + (float)(v[1] * v[1])) + (float)(v[2] * v[2]));
        if (len > 0) {
            float inv = 1.0f / len;
            v[0] = inv * v[0], v[1] = inv * v[1], v[2] = v[2] * inv;
        }
        float s = (float)(rand01f() * 70.0f) + 30.0f;   /* 0x4bd6f0, 0x4bd470 */
        for (int j = 0; j < 3; j++) t->pos[j] = (float)(s * v[j]) + t->pos[j];
        for (int j = 0; j < 3; j++) v[j] = v[j] * 200.0f;   /* 0x4bbd90 */
    }
}

void part_crate_hit(ParticlePool *pp, const float pos[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    memcpy(t->pos, pos, sizeof t->pos);
    t->age = 0;
    t->life = 0.15f;   /* 0x3e19999a */
    t->fn = PART_T_CRATE;
    t->kclock = 0;     /* +0x1c (and +0x20, counted down but not read) */
}

/* 0x492e20 */
static void crate_hit_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->kclock = t->kclock - dt;
    if (t->kclock > 0.0f) return;
    t->kclock = t->kclock + 0.2f;   /* 0x4bbde4 */
    for (int i = 0; i < 8; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = 0.8f;   /* 0x3f4ccccd */
        p->kind = 4, p->uv = 0;
        p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
        p->fn = PART_CRATE;
        p->size = 130.0f;   /* 0x43020000 */
        p->img = 18;        /* the common bank's + 0x15f0 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        float a = (float)i * 0.785f;   /* fild, 0x4bf070 */
        float c = (float)cos((double)a), s = (float)sin((double)a);   /* fcos / fsin: their sum with 0 rounds them */
        float y = 0.0f;
        float len = sqrtf((float)((float)(s * s) + (float)(y * y)) + (float)(c * c));
        p->org[0] = c, p->org[1] = y, p->org[2] = s;   /* +0x58: its way */
        if (len > 0.0f) {
            float inv = 1.0f / len;
            p->org[0] = c * inv, p->org[1] = y * inv, p->org[2] = s * inv;
        }
        memcpy(p->pos, t->pos, sizeof p->pos);
        memcpy(p->dir, t->pos, sizeof p->dir);   /* +0x64: its start */
        for (int j = 0; j < 3; j++) p->dir[j] = (float)(p->org[j] * 50.0f) + p->dir[j];   /* 0x4bbdac */
        p->pos[1] = p->pos[1] + 50.0f;
        p->dir[1] = p->dir[1] + 50.0f;
        p->lift = t->t;   /* +0x70 */
    }
}

void part_t326_rise(ParticlePool *pp, const float pos[3], const float axis[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    memcpy(t->pos, pos, sizeof t->pos);
    memcpy(t->vel, axis, sizeof t->vel);
    t->age = 0;
    t->life = 3.0f;   /* 0x40400000 */
    t->fn = PART_T_T326_RISE;
    t->kclock = 0;    /* +0x1c (and +0x20, counted down but not read) */
}

/* the shards' way (cos a, 0, sin a) normalized: the x87 sums 0 + cos, 0 + 0 and sin + 0 (each rounded to a float),
 * then their squares (z^2 + y^2) + x^2 */
static void t326_way(Particle *p, float a)
{
    float c = (float)cos((double)a), s = (float)sin((double)a), y = 0.0f;
    p->org[0] = c, p->org[1] = y, p->org[2] = s;
    float len = sqrtf((float)((float)(s * s) + (float)(y * y)) + (float)(c * c));
    if (len > 0.0f) {
        float inv = 1.0f / len;
        p->org[0] = c * inv, p->org[1] = y * inv, p->org[2] = s * inv;
    }
}

/* a shard of 0x492910: life 0.8, list 4, uv 0, one rand() % 512 (the turn), side 100, image 18 (the common bank's
 * + 0x15f0), grey 0x80, alpha 0xff */
static Particle *t326_shard(ParticlePool *pp, int fn)
{
    Particle *p = part_take(pp);
    if (!p) return NULL;
    p->age = 0;
    p->life = 0.8f;   /* 0x3f4ccccd */
    p->kind = 4, p->uv = 0;
    p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
    p->fn = fn;
    p->size = 100.0f;   /* 0x42c80000 */
    p->img = 18;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    return p;
}

/* 0x492910 */
static void t326_rise_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->kclock = t->kclock - dt;
    if (t->kclock > 0.0f) return;
    if (!(t->age > 2.0f)) {   /* 0x4bbdc0: the line, along the object's +0x34 */
        t->kclock = t->kclock + 0.13f;   /* 0x4bf06c */
        for (int i = 0; i < 5; i++) {
            float fi = (float)i;
            float f = (float)((float)(fi * 0.25f) - 0.5f) * 200.0f;   /* 0x4bbf5c, 0x4bbd50, 0x4bbd90 */
            Particle *p = t326_shard(pp, PART_T326_SHARD);
            if (!p) continue;
            for (int j = 0; j < 3; j++) p->pos[j] = (float)(f * t->vel[j]) + t->pos[j];
            t326_way(p, fi * 1.256f);   /* 0x4bf000 */
            memcpy(p->dir, p->pos, sizeof p->dir);   /* +0x64: its start */
            p->pos[1] = p->pos[1] + 50.0f;   /* 0x4bbdac */
            p->dir[1] = p->dir[1] + 50.0f;
            p->lift = t->t;   /* +0x70 */
        }
        return;
    }
    t->kclock = t->kclock + 0.2f;   /* 0x4bbde4: the ring */
    for (int i = 0; i < 8; i++) {
        Particle *p = t326_shard(pp, PART_CRATE);   /* 0x492c80, type 11's */
        if (!p) continue;
        t326_way(p, (float)i * 0.785f);   /* fild, 0x4bf070 */
        memcpy(p->pos, t->pos, sizeof p->pos);
        memcpy(p->dir, t->pos, sizeof p->dir);
        p->pos[1] = p->pos[1] + 50.0f;
        p->dir[1] = p->dir[1] + 50.0f;
        p->lift = t->t;
    }
}

void part_t326_puff(ParticlePool *pp, const float pos[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    memcpy(t->pos, pos, sizeof t->pos);
    t->age = 0;
    t->life = 1.0f;   /* 0x3f800000 */
    t->fn = PART_T_T326_PUFF;
    t->kclock = 0;    /* +0x20 (+0x1c counted down but not read) */
}

/* 0x4926c0 */
static void t326_puff_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->kclock = t->kclock - dt;
    if (t->kclock > 0.0f) return;
    t->kclock = t->kclock + 0.1f;   /* 0x4bb240 */
    for (int i = 0; i < 3; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = 2.0f;   /* 0x40000000 */
        p->uv = 0;
        p->fn = PART_T326_PUFF;
        if (i & 1) p->kind = 4, p->size = 85.0f, p->img = 12;   /* + 0xea0 */
        else p->kind = 5, p->size = 35.0f, p->img = 16;          /* + 0x1380 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        float x = rand01f();   /* 0x41fff0, then fadd st0, st0 and less 1 */
        x = (float)(x + x) - 1.0f;
        float y = rand01f() - 0.5f;
        float z = rand01f();
        z = (float)(z + z) - 1.0f;
        p->org[0] = x, p->org[1] = y, p->org[2] = z;
        float len = sqrtf((float)((float)(x * x) + (float)(y * y)) + (float)(z * z));
        if (len > 0.0f) {
            float inv = 1.0f / len;
            p->org[0] = inv * x, p->org[1] = inv * y, p->org[2] = z * inv;
        }
        memcpy(p->pos, t->pos, sizeof p->pos);
        p->pos[1] = (float)((float)(rand01f() * 230.0f) + p->pos[1]) + 70.0f;   /* 0x4bf068, 0x4bd6f0 */
        float s = (float)(rand01f() * 20.0f) + 30.0f;   /* 0x4bbdf4, 0x4bd470 */
        for (int j = 0; j < 3; j++) p->pos[j] = (float)(s * p->org[j]) + p->pos[j];
        p->spin = rand01f() * 512.0f;   /* 0x4bd4ac */
    }
}

void part_sparkle(ParticlePool *pp, const float pos[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    memcpy(t->pos, pos, sizeof t->pos);
    t->age = 0;
    t->life = 1.0f;   /* 0x3f800000 */
    t->fn = PART_T_SPARKLE;
    t->kclock = 0, t->pw_a = 0;   /* +0x1c, +0x20 */
}

/* 0x493d20 */
static void sparkle_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->kclock = t->kclock - dt;
    t->pw_a = t->pw_a - dt;
    if (!(t->kclock > 0.0f)) {
        t->kclock = t->kclock + 0.2f;   /* 0x4bbde4 */
        for (int i = 0; i < 8; i++) {
            Particle *p = t326_shard(pp, PART_CRATE);   /* 0x494040 = 0x492c80 */
            if (!p) continue;
            t326_way(p, (float)i * 0.785f);   /* fild, 0x4bf070 */
            memcpy(p->pos, t->pos, sizeof p->pos);
            memcpy(p->dir, t->pos, sizeof p->dir);   /* +0x64: its start */
            p->lift = t->t;   /* +0x70 */
        }
    }
    if (t->pw_a > 0.0f) return;
    t->pw_a = t->pw_a + 0.05f;   /* 0x4bbd98 */
    for (int i = 0; i < 3; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->age = 0;
        p->life = 2.0f;   /* 0x40000000 */
        p->uv = 0;
        p->fn = PART_T326_PUFF;   /* 0x4940f0 = 0x492870 */
        if (i & 1) p->kind = 4, p->size = 85.0f, p->img = 12;   /* + 0xea0 */
        else p->kind = 5, p->size = 35.0f, p->img = 16;          /* + 0x1380 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        float x = rand01f();
        x = (float)(x + x) - 1.0f;
        float y = rand01f() - 0.5f;
        float z = rand01f();
        z = (float)(z + z) - 1.0f;
        p->org[0] = x, p->org[1] = y, p->org[2] = z;
        float len = sqrtf((float)((float)(x * x) + (float)(y * y)) + (float)(z * z));
        if (len > 0.0f) {
            float inv = 1.0f / len;
            p->org[0] = inv * x, p->org[1] = inv * y, p->org[2] = z * inv;
        }
        memcpy(p->pos, t->pos, sizeof p->pos);
        p->pos[1] = (float)((float)(rand01f() * 350.0f) + p->pos[1]) + 150.0f;   /* 0x4bc4d8, 0x4bbd8c */
        float s = (float)(rand01f() * 20.0f) + 30.0f;   /* 0x4bbdf4, 0x4bd470 */
        for (int j = 0; j < 3; j++) p->pos[j] = (float)(s * p->org[j]) + p->pos[j];
        p->spin = rand01f() * 512.0f;   /* 0x4bd4ac */
    }
}

/* 0x492870 */
static void t326_puff_upd(Particle *p, float dt)
{
    uint8_t c = (uint8_t)lrintf((float)((1.0f - p->t) * 255.0f));   /* 0x4bbf60, fistp */
    if (p->kind == 5) p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)(c >> 1);
    else p->rgba[3] = c;
    float d = dt * 150.0f;   /* 0x4bbd8c */
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(d * p->org[j]) + p->pos[j];
    p->spin = (float)(dt * 100.0f) + p->spin;   /* 0x4bb258 */
    p->ang = (int32_t)lrintf(p->spin);
}

void part_dandelion(ParticlePool *pp, const float pos[3], const float way[3])
{
    for (int i = 0; i < 20; i++) {   /* 0x14 */
        Particle *p = part_take(pp);
        if (!p) continue;
        memcpy(p->pos, pos, sizeof p->pos);
        p->age = 0;
        p->pos[1] = p->pos[1] + 10.0f;   /* 0x4bb238 */
        p->life = 10.0f;                 /* 0x41200000 */
        p->kind = 4, p->uv = 1;
        p->size = 30.0f;                 /* 0x41f00000 */
        p->img = 64;                     /* the common bank's + 0x4e00 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        p->fn = PART_DANDELION;
        int32_t r = (int32_t)(crt_rand() % 0x80u);   /* 0x41ffd0(0, 0x80) */
        float x = (float)(rand01f() * 0.5f) + way[0];   /* 0x4bbd50 */
        float y = (float)(rand01f() * 0.5f) + way[1];
        float z = (float)((float)(rand01f() * 0.5f) + way[2]) - 0.25f;   /* 0x4bbf5c */
        float len = sqrtf((float)((float)(z * z) + (float)(y * y)) + (float)(x * x));
        if (len > 0.0f) {
            float inv = 1.0f / len;
            x = inv * x, y = inv * y, z = z * inv;
        }
        float v = (float)(rand01f() * 7.0f) + 1.0f;   /* 0x4bbe14 */
        p->org[0] = v * x, p->org[1] = v * y, p->org[2] = v * z;
        p->ang = 0x80 - r;
        p->flag = 0;   /* +0x6c (and +0x6d) */
        p->phase = rand01f();   /* +0x68 */
    }
}

/* 0x497760 */
static void dandelion_upd(ParticlePool *pp, Particle *p, float dt)
{
    if (p->ang > -10) p->ang -= (int32_t)lrintf(dt * 80.0f);   /* 0x4bd4b0 */
    int32_t k = (int32_t)lrintf((float)(p->phase + p->age) * 1000.0f) & 0x1ff;   /* 0x4bbe20 */
    float s = (float)(hud_sin_table()[k] * 2.5f) + p->phase;   /* 0x5cb804, 0x4bd784 */
    p->ang += 1 - (int32_t)lrintf(s);
    if (!p->flag && p->age > 0.1f) {   /* 0x4bb240 */
        p->flag = 1;
        for (int j = 0; j < 3; j++) p->org[j] = p->org[j] * 0.25f;
    }
    if (!(p->age < 1.5f) && !(p->age > 2.5f)) {   /* 0x4bbdec, 0x4bd784 */
        float u = p->age - 1.5f;
        p->img = 64;
        p->rgba[3] = (uint8_t)lrintf((float)(1.0f - u) * 255.0f);   /* 0x4bbf60 */
        if (pp->nxq < PART_XQ_MAX) pp->xq[pp->nxq++] = *p;   /* 0x486d90(p, 0, 0) */
        p->img = 62;   /* + 0x4b90 */
        p->rgba[3] = (uint8_t)lrintf(u * 255.0f);
    }
    if (!(p->age < 9.0f))   /* 0x4bbe04 */
        p->rgba[3] = (uint8_t)lrintf((float)(1.0f - (float)(p->age - 9.0f)) * 255.0f);
    for (int j = 0; j < 3; j++) p->pos[j] = p->pos[j] + p->org[j];
}

void part_t160(ParticlePool *pp, const float pos[3], const float way[3], int32_t owner)
{
    for (int i = 0; i < 100; i++) {   /* 0x64 */
        Particle *p = part_take(pp);
        if (!p) continue;   /* the original writes through 0x48ddc0's NULL */
        p->age = -((float)(i / 10) * 0.1f);   /* 0x4bb240, fchs */
        p->life = 2.0f;                       /* 0x40000000 */
        p->size = 90.0f;                      /* 0x42b40000 */
        p->kind = 5, p->uv = 0;
        p->img = 42;                          /* the common bank's + 0x3330 */
        p->fn = PART_T160;
        p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffd0(0, 0x200) */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0, p->rgba[3] = 0xff;
        memcpy(p->pos, pos, sizeof p->pos);
        memcpy(p->org, pos, sizeof p->org);   /* +0x58 */
        memcpy(p->dir, way, sizeof p->dir);   /* +0x64 */
        p->flag = 1;                          /* +0x78 */
        p->owner = owner;                     /* +0x7c, its +0x174 */
        p->dying = 0;                         /* +0x80 */
        p->idx = (i % 10 + 5) * 14;           /* +0x70 */
    }
}

/* 0x4999a0 */
static void t160_upd(const ParticlePool *pp, Particle *p, float dt)
{
    if (p->age < 0.0f) return;   /* 0x4bb23c */
    if (p->flag) {
        p->flag = 0;
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    }
    const PartHost *h = &pp->host;
    if (!(h->obj_seen && h->obj_seen(h->ctx, p->owner))) p->dying = 1;
    if (p->age > 1.0f) {   /* 0x4bb250 */
        if (p->dying) {
            p->life = 0;
            return;
        }
        p->age = p->age - 1.0f;
        memcpy(p->pos, p->org, sizeof p->pos);
        p->size = 50.0f;   /* 0x42480000 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    }
    float age = p->age;
    int k = p->idx & 0x1ff;
    float A = hud_cos_table()[k], B = hud_sin_table()[k];   /* 0x5cc814, 0x5cb804 */
    float y = A, zb = B;
    float n = sqrtf(B * B + A * A);
    if (n > 0.0f) {
        float r = 1.0f / n;
        y = r * A, zb = B * r;
    }
    float ak = age * 2.4f;   /* 0x4bf0c0 */
    float z = (float)((float)(2.0f - ak) * ak) + zb;   /* 0x4bbdc0 */
    float F[9], G[9];
    way_frame(p->dir, F);   /* 0x489640 */
    float wx = (F[6] * z + F[3] * y) + F[0] * 0.0f;
    float wy = (F[7] * z + F[1] * 0.0f) + F[4] * y;
    float wz = (F[8] * z + F[2] * 0.0f) + F[5] * y;
    float e[3] = { 0, 0, 0 };
    if (h->eye) h->eye(h->ctx, e);   /* 0x40c070(0, out) */
    float d[3] = { e[0] - p->org[0], e[1] - p->org[1], e[2] - p->org[2] };
    float l = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (l > 0.0f) {
        float r = 1.0f / l;
        d[0] = d[0] * r, d[1] = d[1] * r, d[2] = d[2] * r;
    }
    way_frame(d, G);
    float rx = (wz * G[6] + wy * G[3]) + wx * G[0];
    float ry = (wz * G[7] + G[4] * wy) + G[1] * wx;
    float rz = (G[8] * wz + G[5] * wy) + G[2] * wx;
    float s = age * 300.0f;   /* 0x4bbe10, stored */
    p->pos[0] = rx * s + p->org[0];
    p->pos[1] = ry * s + p->org[1];
    p->pos[2] = rz * s + p->org[2];
    float inv = 1.0f / dt;
    p->size = (float)(175.0f / inv) + p->size;   /* 0x4befd8 over (1 / [0x55a110]) */
    if (p->age > 0.875f) {   /* 0x4bf0bc */
        float f = 1.0f - (float)((float)(p->age - 0.875f) * 8.0f);   /* 0x4bb230 */
        uint8_t g = (uint8_t)ftol((float)(f * 128.0f));   /* 0x4bb234 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
        p->rgba[3] = (uint8_t)ftol((float)(f * 255.0f));   /* 0x4bbf60 */
    }
}

void part_gift_fx(ParticlePool *pp, int32_t box)
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    t->age = 0;
    t->life = 3.0f;      /* 0x40400000 */
    t->target = box;     /* +0x1c */
    t->kclock = 1.0f;    /* +0x20 */
    t->fn = PART_T_GIFT;
}

/* 0x4916e0 */
static void gift_t(ParticlePool *pp, PartTimer *t, float dt)
{
    float c = t->kclock - dt;
    t->kclock = c;
    if (c > 0.0f) return;
    t->kclock = c + 0.05f;   /* 0x4bbd98 */
    float p0[3] = { 0, 0, 0 }, p1[3] = { 0, 0, 0 };
    if (pp->host.marker1) pp->host.marker1(pp->host.ctx, t->target, 0, p0, p1);   /* 0x4372c0(1, out, 0) */
    float v[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    float len = sqrtf((float)((float)(v[2] * v[2]) + (float)(v[1] * v[1])) + (float)(v[0] * v[0]));
    if (len > 0.0f) {
        float inv = 1.0f / len;
        v[0] = v[0] * inv, v[1] = v[1] * inv, v[2] = v[2] * inv;
    }
    Particle *p = part_take(pp);
    if (!p) return;
    memcpy(p->pos, p0, sizeof p->pos);
    p->size = 30.0f;   /* 0x41f00000 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    p->life = 0.7f;    /* 0x3f333333 */
    p->img = 67;       /* the common bank's + 0x51a8 */
    p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
    p->uv = 0;
    p->kind = 5;
    p->fn = PART_GIFT;
    float *s = p->org;   /* +0x58: its speed */
    for (int j = 0; j < 3; j++) s[j] = (float)(rand01f() + v[j]) - 0.5f;   /* 0x4bbd50 */
    len = sqrtf((float)((float)(s[2] * s[2]) + (float)(s[1] * s[1])) + (float)(s[0] * s[0]));
    if (len > 0.0f) {
        float inv = 1.0f / len;
        s[0] = inv * s[0], s[1] = inv * s[1], s[2] = s[2] * inv;
    }
    for (int j = 0; j < 3; j++) s[j] = s[j] * 150.0f;   /* 0x4bbd8c */
}

/* 0x4918e0 */
static void gift_upd(Particle *p, float dt)
{
    uint8_t g = (uint8_t)fistp_f((float)((float)(1.0f - p->t) * 128.0f));   /* 0x4bb234 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    p->size = (float)(dt * 50.0f) + p->size;   /* 0x4bbdac */
    p->ang += fistp_f((float)(dt * 256.0f));   /* 0x4bbf9c */
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(dt * p->org[j]) + p->pos[j];
}

void part_gift_trail(ParticlePool *pp, float *clock, const float pos[3], float dt)
{
    float c = *clock - dt;
    *clock = c;
    if (!(c < 0.0f)) return;
    float eye[3] = { 0, 0, 0 };
    if (pp->host.eye) pp->host.eye(pp->host.ctx, eye);   /* [0x55a118] */
    float dx = pos[0] - eye[0], dy = pos[1] - eye[1], dz = pos[2] - eye[2];
    float d2 = (float)((float)(dz * dz) + (float)(dy * dy)) + (float)(dx * dx);
    *clock = c + (d2 < 9000000.0f ? 0.03f : 0.3f);   /* 0x4bf060; 0x4bf05c, 0x4bc314 */
    Particle *p = part_take(pp);
    if (!p) return;
    p->age = 0;
    p->life = 1.0f;
    p->uv = 0;
    p->fn = PART_GIFT_TRAIL;
    p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
    p->img = 16;     /* the common bank's + 0x1380 */
    p->kind = 5;
    p->size = 20.0f;   /* 0x41a00000 */
    for (int j = 0; j < 3; j++) p->pos[j] = (float)((float)(rand01f() * 40.0f) + pos[j]) - 20.0f;   /* 0x4bd2c4, 0x4bbdf4 */
    for (int j = 0; j < 3; j++) p->col[j] = (uint8_t)(crt_rand() % 88u + 40u);   /* 0x41ffd0(0x28, 0x80) */
    p->rgba[3] = 0xff;
}

/* 0x491610 */
static void gift_trail(Particle *p, float dt)
{
    float u = 1.0f - p->t;
    for (int j = 0; j < 3; j++) p->rgba[j] = (uint8_t)fistp_f((float)(u * (float)p->col[j]));   /* fimul */
    p->size = (float)(dt * 10.0f) + p->size;   /* 0x4bb238 */
}

/* 0x49b370 / 0x49b000 / 0x49b200 (the power-ups' takes 0x46df80, 0x46e170, 0x46e380 with their +0x17c) */
void part_power_fx(ParticlePool *pp, int type, float len)
{
    if (type == 24) {
        for (int i = 0; i < 2; i++)
            for (int j = 0; j < 2; j++) {
                PartTimer *t = take_t(pp);
                if (!t) continue;
                t->fn = PART_T_SHOE;   /* +0x4c 0x49b240 */
                t->life = len;
                t->pw_n = 127 * i + 300 * j;   /* +0x20: edi + esi */
                t->pw_c = 0;                   /* +0x28 */
                t->pw_a = (float)i * 64.0f;    /* +0x1c: 0x4bd4bc */
                float x = (float)((float)(j * i) * 0.1f), y = (float)((float)j * 0.1f);   /* 0x4bb240 */
                t->pw_b = (float)((float)((float)(x + y) + (float)((float)i * 0.1f)) + 0.5f);   /* +0x24, 0x4bbd50 */
                t->pw_on = 0;
            }
    } else if (type == 25) {
        PartTimer *t = take_t(pp);
        if (!t) return;
        t->life = len;
        t->fn = PART_T_SHIELD;   /* +0x4c 0x49aa50 */
        t->pw_n = (int32_t)(crt_rand() % 0x80u);   /* +0x1c: 0x41ffd0(0, 0x80) */
        t->pw_b = 0.8f;   /* +0x24: 0x3f4ccccd */
        t->pw_a = 4.0f;   /* +0x20: 0x40800000 */
        t->pw_c = 0;      /* +0x28 */
        t->pw_on = 0;
    } else if (type == 26) {
        PartTimer *t = take_t(pp);
        if (!t) return;
        t->fn = PART_T_BOUNCE;   /* +0x4c 0x49b060 */
        t->life = len;
        t->last[0] = t->last[1] = t->last[2] = 0;   /* +0x24..+0x2c; +0x1c the node's mask 0x4000000 */
        t->pw_on = 0;
    }
}

/* 0x49b240: the shoe's strip */
static void shoe_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->pw_on = 0;
    if (!pp->host.power || !(pp->host.power(pp->host.ctx, 0) > 0.0f)) {   /* +0xd24 */
        t->life = 0;
        return;
    }
    if (t->age < 0.3f)   /* 0x4bc314 */
        t->pw_c = (float)(dt * 423.33331298828125f) + t->pw_c;   /* 0x4bf0dc */
    else if ((float)(t->life - 0.7f) < t->age) {   /* 0x4bc318 */
        t->pw_c = t->pw_c - (float)(dt * 181.42857360839844f);   /* 0x4bf0d8 */
        if (t->pw_c < 0.0f) t->pw_c = 0;
    }
    uint32_t a = (uint32_t)fistp_f(t->pw_c);
    t->pw_col = ((((a | 0xfffffe00u) << 8) | a) << 8) | a;
    t->pw_a = (float)((float)(dt * t->pw_b) * 508.0f) + t->pw_a;   /* 0x4bf0d4 */
    if (t->pw_a > 127.0f) t->pw_a = 0;   /* 0x4bc06c */
    t->pw_u = fistp_f(t->pw_a);
    t->pw_on = 1;
}

/* 0x49aa50: type 25's two quads about her middle */
static void shield_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->pw_on = 0;
    if (!pp->host.power || !(pp->host.power(pp->host.ctx, 2) > 0.0f)) {   /* +0xd2c */
        t->life = 0;
        return;
    }
    float her[3] = { 0, 0, 0 };
    if (pp->host.her_pos) pp->host.her_pos(pp->host.ctx, her);   /* 0x44cab0(0)+0xc */
    t->pos[0] = her[0], t->pos[1] = her[1] + 100.0f, t->pos[2] = her[2];   /* 0x4bb258 */
    if (t->age <= 0.4f)   /* 0x4bd2bc */
        t->pw_c = (float)(dt * 2.5f) + t->pw_c;   /* 0x4bf064 */
    else if (t->age < 0.6f)   /* 0x4bd2c0 */
        t->pw_c = t->pw_c - dt;
    t->pw_s = (float)((float)(t->pw_c * t->pw_b) * 8.0f);   /* 0x4bb230 */
    float r = (float)((float)(t->pw_a * t->t) * 512.0f);   /* 0x4bd4ac */
    t->pw_u = fistp_f(r) + t->pw_n;
    int32_t a;
    float x = t->life - 0.5f;
    if (x < t->age)
        a = fistp_f((float)((float)(1.0f - (float)((float)(t->age - x) * 2.0f)) * 64.0f));
    else {
        int32_t n = fistp_f((float)(t->age * 100.0f)) % 80;
        a = n <= 40 ? n + 64 : 128 - n;
    }
    uint32_t u = (uint32_t)a;
    t->pw_col = ((((u | 0xffffff00u) << 8) | u) << 8) | u;
    t->pw_on = 1;
}

/* 0x49b060: type 26's trail */
static void bounce_t(ParticlePool *pp, PartTimer *t)
{
    if (!pp->host.power || !(pp->host.power(pp->host.ctx, 1) > 0.0f)) {   /* +0xd28 */
        t->life = 0;
        return;
    }
    float m[3][4] = { { 0 } };
    if (pp->host.her_node) pp->host.her_node(pp->host.ctx, 0x4000000u, m);
    float p[3];
    for (int k = 0; k < 3; k++) p[k] = m[k][3] - (float)(m[k][2] * 20.0f);   /* 0x4bbdf4 */
    float dx = t->last[0] - p[0], dy = t->last[1] - p[1], dz = t->last[2] - p[2];
    float d2 = (float)((float)(dz * dz) + (float)(dy * dy)) + (float)(dx * dx);
    if (!(d2 > 3600.0f)) return;   /* 0x4bd6e8 */
    Particle *b = part_take(pp);
    if (!b) return;
    b->age = 0;
    b->life = 1.0f;
    b->fn = PART_POWER_TRAIL;   /* +0x88 0x49b1c0 */
    b->img = 111;   /* the common bank's + 0x8748 */
    b->kind = 5;
    b->uv = 0;
    b->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
    b->rgba[0] = b->rgba[1] = b->rgba[2] = 0x80;
    b->size = 80.0f;   /* 0x42a00000 */
    b->rgba[3] = 0xff;
    memcpy(b->pos, p, sizeof p);
    memcpy(t->last, p, sizeof p);
}

void part_lock_fx(ParticlePool *pp, int32_t obj, float len)
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    t->life = len;     /* +0 */
    t->fn = PART_T_LOCK;   /* +0x4c 0x4947f0 */
    t->kclock = 0;     /* +0x1c */
    t->target = obj;   /* +0x2c */
}

/* 0x4947f0 */
static void lock_t(ParticlePool *pp, PartTimer *t, float dt)
{
    float c = t->kclock - dt;
    t->kclock = c;
    if (c > 0.0f) return;
    t->kclock = c + 0.035f;   /* 0x4befcc */
    Particle *p = part_take(pp);
    if (!p) return;
    p->size = (float)(rand01f() * 7.0f) + 18.0f;   /* 0x4bbe14, 0x4beb04 */
    p->img = (int32_t)(crt_rand() % 3u) > 0 ? 67 : 16;   /* 0x41ffc0(3): the common bank's + 0x51a8, else + 0x1380 */
    p->size = p->size * 0.5f;   /* 0x4bbd50 */
    p->uv = 0;
    p->kind = 5;
    p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
    p->life = 1.0f;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    p->fn = PART_LOCK;   /* +0x88 0x494b30 */
    float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 }, q[3];
    if (pp->host.marker1) {
        pp->host.marker1(pp->host.ctx, t->target, 0, a, q);   /* 0x4372c0(1, out, 0) */
        pp->host.marker1(pp->host.ctx, t->target, 1, b, q);   /* 0x4372c0(1, out, 1) */
    }
    float d[3];
    for (int j = 0; j < 3; j++) d[j] = (float)(a[j] - b[j]) * 0.75f;   /* 0x4bc4f0 */
    float u = rand01f();
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(d[j] * u) + b[j];
    for (int j = 0; j < 3; j++) p->pos[j] = (float)((float)(rand01f() * 60.0f) + p->pos[j]) - 30.0f;   /* 0x4bd480, 0x4bd470 */
    /* +0x58: the timer's +0x1c..+0x2c; +0x5c..+0x64: d x ((pos - b) x d) normalized, which the update does not read */
    float eye[3] = { 0, 0, 0 };
    if (pp->host.eye) pp->host.eye(pp->host.ctx, eye);   /* [0x55a118] */
    float e[3] = { eye[0] - p->pos[0], eye[1] - p->pos[1], eye[2] - p->pos[2] };
    float len = sqrtf((float)((float)(e[2] * e[2]) + (float)(e[1] * e[1])) + (float)(e[0] * e[0]));
    if (len > 0.0f) {
        float inv = 1.0f / len;
        for (int j = 0; j < 3; j++) e[j] = e[j] * inv;
    }
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(e[j] * 100.0f) + p->pos[j];   /* 0x4bb258 */
}

/* 0x494b30 */
static void lock_upd(Particle *p, float dt)
{
    float f = p->t < 0.5f ? p->t : 1.0f - p->t;   /* 0x4bbd50 */
    uint8_t g = (uint8_t)fistp_f((float)((float)(f + f) * 128.0f));   /* 0x4bb234 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    p->size = (float)(dt * 40.0f) + p->size;   /* 0x4bd2c4 */
}

/* 0x49b1c0 */
static void power_trail(Particle *p)
{
    uint8_t g = (uint8_t)fistp_f((float)((float)(1.0f - p->t) * 128.0f));   /* 0x4bb250, 0x4bb234 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
}

int part_shield_quads(const PartTimer *t, const PartAxes *cam, PartVert out[12])
{
    if (t->fn != PART_T_SHIELD || !t->pw_on) return 0;
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    const float *R = cam->r, *U = cam->u, *F = cam->f, *C = t->pos;
    float fv[3];
    for (int k = 0; k < 3; k++) fv[k] = F[k] * 20.0f;   /* 0x4bbdf4 */
    for (int q = 0; q < 2; q++) {
        int32_t a1 = q * 256 + (q ? -t->pw_u : t->pw_u), a = a1 & 511, b = (a1 - 128) & 511;
        float ax = (float)((float)(ct[a] * t->pw_s) * 40.0f), ay = (float)((float)(st[a] * t->pw_s) * 40.0f);   /* 0x4bd2c4 */
        float bx = (float)((float)(ct[b] * t->pw_s) * 40.0f), by = (float)((float)(st[b] * t->pw_s) * 40.0f);
        const float cc[4] = { -ax - bx, bx - ax, bx + ax, ax - bx };
        const float dd[4] = { by + ay, ay - by, -ay - by, by - ay };
        float v[4][3];
        for (int c = 0; c < 4; c++)
            for (int k = 0; k < 3; k++)
                v[c][k] = (float)((float)((float)(R[k] * cc[c]) + (float)(U[k] * dd[c])) + fv[k]) + C[k];
        static const int idx[6] = { 0, 2, 3, 1, 2, 0 };
        static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        for (int j = 0; j < 6; j++) {
            PartVert *o = &out[q * 6 + j];
            int c = idx[j];
            o->x = v[c][0], o->y = v[c][1], o->z = v[c][2];
            o->c = t->pw_col;
            o->u = uv[c][0], o->v = uv[c][1];
        }
    }
    return 1;
}

/* 0x49ba20(at, r, h, up): tool 4's take-off (up) and landing */
void part_ride_fx(ParticlePool *pp, const float at[3], float r, float h, int up)
{
    float sign = 1.0f;
    for (int i = 0; i < 2; i++) {   /* the spirals (list T) */
        PartTimer *t = take_t(pp);
        if (!t) continue;
        float f = (float)i * 0.5f;                            /* 0x4bbd50 */
        t->hx_ax[0] = 0, t->hx_ax[1] = 1.0f, t->hx_ax[2] = 0;  /* +0x1c..+0x24 */
        t->hx_ph = f * 6.28000021f;                           /* +0x38, 0x4bd788 */
        memcpy(t->pos, at, sizeof t->pos);
        if (!up) {
            t->hx_ax[1] = -1.0f;
            t->pos[1] = (float)(h - 50.0f) + t->pos[1];       /* 0x4bbdac */
        }
        t->hx_top = h, t->hx_h = 0;                           /* +0x28, +0x2c */
        t->hx_r0 = (float)(1.0f - (float)(f * 0.400000006f)) * r;   /* +0x30, 0x4bd2bc */
        t->hx_r1 = t->hx_r0 * 1.20000005f;                   /* +0x34, 0x4bb274 */
        (void)crt_rand();                                     /* 0x41fff0, its value dropped (fstp st0) */
        t->life = (float)(h * 0.00666666683f) + 1.20000005f; /* 0x4bf0ec */
        t->fn = PART_T_HELIX;                                 /* +0x4c 0x49bc30 */
        t->hx_sign = sign;                                    /* +0x40 */
        t->hx_n = 0;
        sign = -sign;
    }
    for (int i = 0; i < 10; i++) {   /* the sparkles (list B) */
        Particle *p = part_take(pp);
        if (!p) continue;
        p->pr = (float)i * 0.628000021f;                      /* +0x64: its turn, 0x4bf074 */
        float y = (float)(rand01f() * 180.0f) + 20.0f;        /* 0x4bbda0, 0x4bbdf4 */
        p->org[0] = 0.0f + at[0], p->org[1] = y + at[1], p->org[2] = 0.0f + at[2];   /* +0x58 */
        p->phi = crt_rand() % 2u ? 1.0f : -1.0f;              /* +0x68: its way round, 0x41ffc0(2) */
        float a = r * 1.20000005f;
        p->omega = (float)((float)((float)(r * 0.699999988f) - a) * rand01f()) + a;   /* +0x6c, 0x4bc318 */
        p->life = (float)(rand01f() * 0.5f) + 1.5f;           /* 0x4bbdec */
        p->fn = PART_RIDE_SPARK;                              /* +0x88 0x49c0b0 */
        p->img = 72;                                          /* the common bank's + 0x57c0 */
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
        p->size = (float)(rand01f() * 15.0f) + 50.0f;         /* 0x4bbdf0, 0x4bbdac */
        p->kind = 5, p->uv = 0;
    }
}

/* 0x49c0b0: round her at 3 x 0x4bd7cc steps a second; grey up in the first 0.2 of its life, then 0x80, from 0.8 on
 * (1 - (t - 0.2) x 1.25) x 128 (32 down to 0) */
static void ride_spark(Particle *p, float dt)
{
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    p->pr = (float)((float)(dt * p->phi) * 3.0f) + p->pr;   /* 0x4bb288 */
    int32_t k = fistp_f((float)(p->pr * 81.52865600585938f)) & 0x1ff;   /* 0x4bd7cc */
    float s = st[k], c = ct[k];
    p->pos[0] = (float)(c * p->omega) + p->org[0];
    p->pos[1] = 0.0f + p->org[1];
    p->pos[2] = 0.0f + p->org[2];
    float sr = s * p->omega;
    p->pos[0] = 0.0f + p->pos[0];
    p->pos[1] = 0.0f + p->pos[1];
    p->pos[2] = sr + p->pos[2];
    int32_t v;
    if (p->t < 0.200000003f) v = fistp_f((float)(p->t * 640.0f));   /* 0x4bbde4, 0x4bf0f8 */
    else if (p->t > 0.800000012f)   /* 0x4bd29c */
        v = fistp_f((float)((float)(1.0f - (float)((float)(p->t - 0.200000003f) * 1.25f)) * 128.0f));   /* 0x4bf0f4 */
    else v = 0x80;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)v;
}

/* 0x49bc30: the head climbs 150 a second (the game's dt, not while paused [0x55a11c]); 12 points from 180 up, else
 * fistp(h / 15), none under 2 */
static void helix_t(PartTimer *t, float dt)
{
    t->hx_h = (float)(dt * 150.0f) + t->hx_h;   /* 0x4bbd8c */
    int32_t n = 12;
    if (t->hx_h < 180.0f) {   /* 0x4bbda0 */
        n = fistp_f((float)(t->hx_h * 0.0666666701f));   /* 0x4bf0f0 */
        if (n < 2) n = 0;
    }
    t->hx_n = n;
}

/* 0x49bfe0(out, foot, axis, h, Q, P): r = (r1 - r0) h / top + r0, turn k = fistp((h x 0.00667 x 10.44 + ph) x
 * 0x4bd7cc) & 511, out = foot + ((cos k Q + sin k P) r + h axis); with a = the axis, Q = (az, -ax, ay) and P = (ay ay
 * + ax az, az az - ay ax, -ax ax - az ay) (0x49bc3c..) */
int part_helix_points(const PartTimer *t, float pt[12][3], uint8_t alpha[12])
{
    if (t->fn != PART_T_HELIX || t->hx_n < 2) return 0;
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    const float *A = t->hx_ax, *C = t->pos;
    float nx = -A[0];
    const float Q[3] = { A[2], nx, A[1] };
    const float P[3] = { (float)(A[1] * A[1]) - (float)(nx * A[2]), (float)(A[2] * A[2]) - (float)(A[1] * A[0]),
                         (float)(nx * A[0]) - (float)(A[2] * A[1]) };
    int n = t->hx_n;
    for (int j = 0; j < n; j++) {
        float h = t->hx_h - (float)j * 15.0f;   /* 0x4bbdf0 */
        float r = (float)((float)((float)(t->hx_r1 - t->hx_r0) * h) / t->hx_top) + t->hx_r0;
        float a = (float)((float)((float)(h * 0.00666666683f) * 10.4400005f) + t->hx_ph) * 81.52865600585938f;   /* 0x4bf090 */
        int32_t k = fistp_f(a) & 0x1ff;
        float c = ct[k], s = st[k];
        for (int i = 0; i < 3; i++)
            pt[j][i] = (float)((float)((float)((float)(c * Q[i]) + (float)(s * P[i])) * r) + (float)(h * A[i])) + C[i];
        float f = h / t->hx_top;   /* 0x49bd4b.. */
        if (f < 0.699999988f) alpha[j] = 0xff;   /* 0x4bc318 */
        else if (f < 1.0f)
            alpha[j] = (uint8_t)fistp_f((float)((float)(1.0f - (float)((float)(f - 0.699999988f) * 3.33333325f)) * 255.0f));   /* 0x4bd3cc */
        else alpha[j] = 0;
    }
    return n;
}

/* 0x49bd49..0x49bfc8: the strip into the renderer's list 5 (R+0x450: image 71, camera bit 1, 6 (n - 1) vertices) */
int part_helix_verts(const PartTimer *t, PartVert out[66])
{
    float pt[12][3];
    uint8_t al[12];
    int n = part_helix_points(t, pt, al);
    if (!n) return 0;
    PartVert v[12][2];
    float last = (float)(n - 1);
    for (int j = 0; j < n; j++) {
        uint32_t c = al[j] * 0x01010101u;
        float u = (float)j / last;
        v[j][0] = (PartVert){ pt[j][0], pt[j][1] + 20.0f, pt[j][2], c, u, 0.0f };   /* 0x4bbdf4 */
        v[j][1] = (PartVert){ pt[j][0], pt[j][1] - 20.0f, pt[j][2], c, u, 1.0f };
    }
    for (int k = 0; k < n - 1; k++) {
        PartVert *o = &out[6 * k];
        o[0] = v[k][0], o[1] = v[k][1], o[2] = v[k + 1][0];
        o[3] = v[k][1], o[4] = v[k + 1][1], o[5] = v[k + 1][0];
    }
    return 6 * (n - 1);
}

/* ---- type 102's whirlwind (docs/WHIRLWIND.md, docs/PARTICLE.md §35) ---- */

static int twist_get(ParticlePool *pp, int32_t slot, float pos[3], float up[3], int32_t *kill, int *hidden)
{
    *kill = 0, *hidden = 1;
    return pp->host.twist && pp->host.twist(pp->host.ctx, slot, pos, up, kill, hidden);
}

/* the frame about the axis u that 0x493070 and 0x493540 build (as 0x49bc30's): Q = (uz, -ux, uy) and P = (uy uy -
 * (-ux) uz, uz uz - uy ux, (-ux) ux - uz uy) */
static void twist_frame(const float u[3], float Q[3], float P[3])
{
    float nx = -u[0];
    Q[0] = u[2], Q[1] = nx, Q[2] = u[1];
    P[0] = (float)(u[1] * u[1]) - (float)(nx * u[2]);
    P[1] = (float)(u[2] * u[2]) - (float)(u[1] * u[0]);
    P[2] = (float)(nx * u[0]) - (float)(u[2] * u[1]);
}

/* 0x493000(pos, up, h, r, c, npc) */
void part_twister(ParticlePool *pp, int32_t slot, float h, float r, float c)
{
    PartTimer *t = take_t(pp);
    if (!t) return;
    t->life = 1000000.0f;                         /* 0x49742400 */
    t->fn = PART_T_TWIST;                         /* +0x4c 0x493070 */
    t->target = slot;                             /* +0x3c, and +0x1c / +0x20 its +0x3fc / +0x408 */
    t->tw_h = h, t->tw_r = r, t->tw_c = c;        /* +0x24, +0x28, +0x2c */
    t->tw_ca = t->tw_cb = t->tw_cc = 0;           /* +0x30, +0x34, +0x38 */
    t->pos[0] = t->pos[1] = t->pos[2] = 0;        /* +0xc */
}

/* 0x493070, the emitter: nothing while paused ([0x55a11c], not ported) or while the NPC is hidden (0x4635b0 gives 0);
 * the strips' clock runs on the frame's own dt (fistp(clock x 5) strips, clock -= n x 0.2), the swirl's too
 * (fistp(clock x 7), clock -= n / 7), the ring's countdown on the game's dt (out: + 0.2 and 10 billboards) */
static void twist_t(ParticlePool *pp, PartTimer *t, float dt)
{
    float pos[3], up[3], Q[3], P[3];
    int32_t kill;
    int hid;
    if (!twist_get(pp, t->target, pos, up, &kill, &hid) || hid) return;
    twist_frame(up, Q, P);
    t->tw_ca = pp->fdt + t->tw_ca;
    int32_t n = fistp_f((float)(t->tw_ca * 5.0f));                 /* 0x4bbdd4 */
    t->tw_ca = t->tw_ca - (float)((float)n * 0.200000003f);       /* 0x4bdb38 */
    for (; n > 0; n--) {   /* the strips (list T), 4 rand() each */
        PartTimer *s = take_t(pp);
        if (!s) continue;
        s->tw_ph = rand01f() * 6.28000021f;                       /* +0x38, 0x4bd788 */
        memcpy(s->tw_ax, up, sizeof s->tw_ax);                    /* +0x1c */
        s->tw_h = t->tw_h;                                        /* +0x28 */
        s->tw_head = 0;                                           /* +0x2c */
        float k = t->tw_r - (float)(t->tw_r * 0.200000003f);      /* 0x4bbde4 */
        k = rand01f() * k;
        float lo = t->tw_r - k, hi = (float)(t->tw_r * 0.200000003f) + k;
        float r = rand01f();
        s->tw_r0 = (float)(r * (float)(lo - hi)) + hi;            /* +0x30 */
        s->tw_r1 = (float)(s->tw_r0 * t->tw_c) / t->tw_r;         /* +0x34 */
        float th = rand01f() * 6.28000021f;
        float c = (float)cos((double)th);
        double sn = sin((double)th);   /* fsin: kept in the x87's precision */
        for (int i = 0; i < 3; i++)   /* +0xc: k along (sin P + cos Q) */
            s->pos[i] = (float)((float)((float)(sn * P[i]) + (float)(c * Q[i])) * k) + 0.0f;
        s->life = (float)(t->tw_h * 0.000909090915f) + 0.363636374f;   /* 0x4bf080, 0x4bf07c */
        s->fn = PART_T_TWSTRIP;                                   /* +0x4c 0x493540 */
        s->target = t->target;                                    /* +0x44, and +0x3c its +0x3fc */
        s->tw_n = 0;
        s->tw_eye_on = 0;
    }
    float v = 1.0f * 600.0f;                                      /* 0x4635b0 x 0x4bedc0 */
    t->tw_cb = pp->fdt + t->tw_cb;
    float rate = v * 0.0116666667f;                               /* 0x4bf078 */
    int32_t m = fistp_f((float)(rate * t->tw_cb));
    t->tw_cb = t->tw_cb - (float)((float)m / rate);
    for (; m > 0; m--) {   /* the swirl (list B), 2 rand() each */
        Particle *b = part_take(pp);
        if (!b) continue;
        b->pr = t->tw_r * 3.0f;                                   /* +0x74, 0x4bb288 */
        b->phi = t->tw_c * 3.0f;                                  /* +0x78 */
        b->lift = (float)(rand01f() * 400.0f) + 600.0f;           /* +0x80: its turn a second, 0x4bd478 */
        b->img = 52;                                              /* the common bank's + 0x3f60 */
        memcpy(b->pos, pos, sizeof b->pos);                       /* +0xc */
        b->dir[0] = b->dir[1] = b->dir[2] = 0;                    /* +0x64: its climb so far */
        b->life = t->tw_h / v;
        b->rgba[0] = 0x65, b->rgba[1] = 0x71, b->rgba[2] = 0x80, b->rgba[3] = 0x14;
        b->ang = (int32_t)(crt_rand() % 500u);                    /* 0x41ffc0(0x1f4) */
        b->size = t->tw_r;                                        /* +0x24 */
        memcpy(b->org, up, sizeof b->org);                        /* +0x58 */
        b->fn = PART_TW_SWIRL;                                    /* +0x88 0x493b50 */
        b->kind = 4, b->uv = 0;
        b->omega = v;                                             /* +0x7c: its climb a second */
        b->owner = t->target;                                     /* +0x70 (its +0x3fc), +0x84 */
    }
    t->tw_cc = t->tw_cc - dt;
    if (t->tw_cc > 0) return;
    t->tw_cc = t->tw_cc + 0.200000003f;                           /* 0x4bbde4 */
    for (int i = 0; i < 10; i++) {   /* the ring (list B), 2 rand() each */
        Particle *b = part_take(pp);
        if (!b) continue;
        b->life = 0.800000012f;                                   /* 0x3f4ccccd */
        b->kind = 4, b->uv = 0;
        b->ang = (int32_t)(crt_rand() % 0x200u);                  /* 0x41ffc0(0x200) */
        b->fn = PART_TW_RING;                                     /* +0x88 0x493c30 */
        b->img = 18;                                              /* + 0x15f0 */
        b->size = 220.0f;                                         /* 0x435c0000 */
        uint8_t g = (uint8_t)(crt_rand() % 28u + 100u);           /* 0x41ffd0(100, 0x80) */
        b->rgba[0] = b->rgba[1] = b->rgba[2] = g, b->rgba[3] = 0xff;
        float a = (float)i * 0.628000021f;                        /* 0x4bf074 */
        float x = (float)cos((double)a) + 0.0f, y = 0.0f + 0.0f;
        float z = (float)(sin((double)a) + 0.0);   /* fsin + 0: rounded by the fadd */
        float len = sqrtf((float)((float)(z * z) + (float)(y * y)) + (float)(x * x));
        if (len > 0) {
            float inv = 1.0f / len;
            x = inv * x, y = inv * y, z = z * inv;
        }
        b->org[0] = x, b->org[1] = y, b->org[2] = z;              /* +0x58: its way out */
        memcpy(b->pos, pos, sizeof b->pos);                       /* +0xc */
        b->owner = t->target;                                     /* +0x64 (its +0x3fc), +0x70 */
        b->pr = 1.0f;                                             /* +0x68 */
    }
}

/* 0x493540, a strip: ended when the NPC's +0x41c is above 0; its head climbs 1100 a second on the frame's own dt
 * (not while paused); 15 points, or fistp(head x 0.0375) under 400 (none under 2), 26.67 apart down from the head:
 * 0x493a80 puts point j at the NPC's +0x3fc + (cos k Q + sin k P) r + h axis, r = (r1 - r0) h / height + r0,
 * k = fistp((h x 0.000909 x 10.44 + turn) x 0x4bd7cc) & 511 */
static void twist_strip(ParticlePool *pp, PartTimer *s)
{
    float pos[3], up[3], Q[3], P[3];
    int32_t kill;
    int hid;
    s->tw_n = 0;
    twist_get(pp, s->target, pos, up, &kill, &hid);
    if (kill > 0) {
        s->life = 0;
        return;
    }
    twist_frame(s->tw_ax, Q, P);
    s->tw_head = (float)(pp->fdt * 1100.0f) + s->tw_head;   /* 0x4bf08c */
    int32_t n = 15;
    if (s->tw_head < 400.0f) {   /* 0x4bd478 */
        n = fistp_f((float)(s->tw_head * 0.0375000015f));   /* 0x4bf088 */
        if (n < 2) return;
    }
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    for (int j = 0; j < n; j++) {
        float h = s->tw_head - (float)((float)j * 26.666666f);   /* 0x4bf084 */
        float r = (float)((float)((float)(s->tw_r1 - s->tw_r0) * h) / s->tw_h) + s->tw_r0;
        float a = (float)((float)((float)(h * 0.000909090915f) * 10.4400005f) + s->tw_ph) * 81.52865600585938f;
        int32_t k = fistp_f(a) & 0x1ff;
        float c = ct[k], sn = st[k];
        for (int i = 0; i < 3; i++)
            s->tw_pt[j][i] = (float)((float)((float)((float)(c * Q[i]) + (float)(sn * P[i])) * r) +
                                     (float)(h * s->tw_ax[i])) + pos[i];
    }
    s->tw_n = n;
    memcpy(s->tw_sort, pos, sizeof s->tw_sort);   /* the entry's +0x18: where the NPC stands */
    s->tw_eye_on = pp->host.eye && pp->host.eye(pp->host.ctx, s->tw_eye);   /* [0x55a118] for camera 0 */
}

/* 0x4936c8..0x4938a8 for one camera: each point j a pair, (point + 2 w N, u, 0) and (point, u, 1), with N = (point
 * - eye) x the way along the strip, normalized, w = (r1 x 30 / r0 - 30) x h / height + 30 (that is 30 r / r0,
 * r the point's radius), grey 100 and alpha 255
 * under 0.7 of the height, (1 - (f - 0.7) x 3.33) x 255 to 1, then 0; u = j / (n - 1). Then 0x4939ed..: the pairs'
 * triangles as tool 4's spirals */
int part_twist_verts(const PartTimer *t, const float eye[3], PartVert out[84])
{
    int n = t->tw_n;
    if (t->fn != PART_T_TWSTRIP || n < 2) return 0;
    PartVert v[15][2];
    float last = (float)(n - 1);
    for (int j = 0; j < n; j++) {
        const float *p = t->tw_pt[j];
        float D[3], V[3];
        for (int i = 0; i < 3; i++) {
            D[i] = j < n - 1 ? t->tw_pt[j + 1][i] - p[i] : p[i] - t->tw_pt[j - 1][i];
            V[i] = p[i] - eye[i];
        }
        float Nx = (float)(V[2] * D[1]) - (float)(V[1] * D[2]);
        float Ny = (float)(D[2] * V[0]) - (float)(V[2] * D[0]);
        float Nz = (float)(V[1] * D[0]) - (float)(D[1] * V[0]);
        float len = sqrtf((float)((float)(Nz * Nz) + (float)(Ny * Ny)) + (float)(Nx * Nx));
        if (len > 0) {
            float inv = 1.0f / len;
            Nx = Nx * inv, Ny = Ny * inv, Nz = Nz * inv;
        }
        float jf = (float)j;
        float h = t->tw_head - (float)(jf * 26.666666f);
        float w = (float)((float)((float)((float)(t->tw_r1 * 30.0f) / t->tw_r0) - 30.0f) * (float)(h / t->tw_h)) + 30.0f;
        Nx = Nx * w, Ny = Ny * w, Nz = Nz * w;
        float f = h / t->tw_h;
        uint32_t al;
        if (f < 0.699999988f) al = 0xff;   /* 0x4bc318 */
        else if (f < 1.0f)
            al = (uint32_t)fistp_f((float)((float)(1.0f - (float)((float)(f - 0.699999988f) * 3.33333325f)) * 255.0f)) & 0xff;
        else al = 0;
        uint32_t c = (al << 24) | 0x646464u;
        float u = jf / last;
        v[j][0] = (PartVert){ (float)(Nx + Nx) + p[0], (float)(Ny + Ny) + p[1], (float)(Nz + Nz) + p[2], c, u, 0.0f };
        v[j][1] = (PartVert){ p[0], p[1], p[2], c, u, 1.0f };
    }
    for (int k = 0; k < n - 1; k++) {
        PartVert *o = &out[6 * k];
        o[0] = v[k][0], o[1] = v[k][1], o[2] = v[k + 1][0];
        o[3] = v[k][1], o[4] = v[k + 1][1], o[5] = v[k + 1][0];
    }
    return 6 * (n - 1);
}

/* 0x493b50, the swirl's billboard: ended with the NPC's +0x41c; it climbs dt x speed along the axis from the NPC's
 * +0x3fc, turns fistp(dt x spin) steps, grows from 3 r to 3 c, and from t 0.8 fades from 20 */
static void twist_swirl(ParticlePool *pp, Particle *p, float dt)
{
    float pos[3], up[3];
    int32_t kill;
    int hid;
    twist_get(pp, p->owner, pos, up, &kill, &hid);
    if (kill > 0) {
        p->life = 0;
        return;
    }
    float s = dt * p->omega;
    for (int i = 0; i < 3; i++) p->dir[i] = (float)(s * p->org[i]) + p->dir[i];
    for (int i = 0; i < 3; i++) p->pos[i] = p->dir[i] + pos[i];
    p->ang += fistp_f((float)(dt * p->lift));
    p->size = (float)((float)(p->phi - p->pr) * p->t) + p->pr;
    if (p->t > 0.800000012f)   /* 0x4bd29c */
        p->rgba[3] = (uint8_t)fistp_f((float)((float)(1.0f - (float)((float)(p->t - 0.800000012f) * 5.00000048f)) * 20.0f));
}

/* 0x493c30, a billboard of the ring: ended with the NPC's +0x41c; out t x 500 along its way from the NPC's +0x3fc,
 * sin(t x 3.14) x 100 up, side += dt x 200, alpha fistp((1 - t) x 110) */
static void twist_ring(ParticlePool *pp, Particle *p, float dt)
{
    float pos[3], up[3];
    int32_t kill;
    int hid;
    twist_get(pp, p->owner, pos, up, &kill, &hid);
    if (kill > 0) {
        p->life = 0;
        return;
    }
    float d = p->t * 500.0f;   /* 0x4bd4f4 */
    for (int i = 0; i < 3; i++) p->pos[i] = (float)(d * p->org[i]) + pos[i];
    float hy = (float)((float)(sin((double)(float)(p->t * 3.1400001f)) * (double)p->pr) * 100.0f);   /* 0x4be38c */
    p->pos[0] = 0.0f + p->pos[0];
    p->pos[1] = hy + p->pos[1];
    p->pos[2] = 0.0f + p->pos[2];
    p->size = (float)(dt * 200.0f) + p->size;   /* 0x4bbd90 */
    p->rgba[3] = (uint8_t)fistp_f((float)((float)(1.0f - p->t) * 110.0f));   /* 0x4beb84 */
}

/* 0x48c180(her, mask): 0x48dd80, +0 = 10000 (0x461c4000), +4 = 0, +0x4c 0x48ba90, +0x1c her, +0x20 the mask; then
 * 0x452ee0(0), 0x435360(mask, B, 2): with the node, +0x24..+0x38 = B's rows 0 and 1, +0x3c = its point, and the
 * splash 0x490350(the point, 0.5 (0x3f000000), 0) */
int part_wade_step(ParticlePool *pp, uint32_t mask, float at[3])
{
    PartTimer *t = take_t(pp);
    if (!t) return 0;
    t->life = 10000.0f;
    t->fn = PART_T_WADE;
    t->wd_mask = mask;
    t->wd_on = 0;
    float m[3][4];
    if (!pp->host.her_node || !pp->host.her_node(pp->host.ctx, mask, m)) {
        /* the original's +0x24.. keep the slot's last user's words; the port's start far away, so the first update
         * ends it */
        for (int k = 0; k < 3; k++) t->wd_ax[0][k] = t->wd_ax[1][k] = 0, t->wd_at[k] = 1e30f;
        return 0;
    }
    for (int k = 0; k < 3; k++) {
        t->wd_ax[0][k] = m[k][0], t->wd_ax[1][k] = m[k][1];
        t->wd_at[k] = at[k] = m[k][3];
    }
    part_splash(pp, at, 0.5f, 0);
    return 1;
}

/* 0x485cf0(M, v, out): v through the rows M[0..2], plus M[3] */
static void wade_xf(const float M[4][3], const float v[3], float out[3])
{
    out[0] = (float)((float)((float)(M[2][0] * v[2]) + (float)(M[1][0] * v[1])) + (float)(M[0][0] * v[0])) + M[3][0];
    out[1] = (float)((float)((float)(M[2][1] * v[2]) + (float)(M[0][1] * v[0])) + (float)(M[1][1] * v[1])) + M[3][1];
    out[2] = (float)((float)((float)(M[2][2] * v[2]) + (float)(M[0][2] * v[0])) + (float)(M[1][2] * v[1])) + M[3][2];
}

/* v /= |v| when |v| > 0 (0x4bb23c, 1 / it: 0x4bb250); len is the sum of squares in the original's order */
static void wade_unit(float v[3], float len2)
{
    float l = sqrtf(len2);
    if (l > 0.0f) {
        float inv = 1.0f / l;
        v[0] = inv * v[0], v[1] = inv * v[1], v[2] = inv * v[2];
    }
}

/* 0x48ba90: her node again (none: nothing this frame); its distance d from the step's point, the sum ((z z + y y) +
 * x x); past 100 (0x4bb258) +0 = 0. Else the picture 87 + fistp(d x 0.15) (0x4befdc; 14 at 15, the table 0x4d21e8);
 * for the points (a, b, c) = (0, 0, -12), (0, -13, -12) (0x4d2224): Q now through the node, P at the step through its
 * axes 0 and 1 and (0, 1, 0); N = the node's axis 2, turned up; C = camera 0's forward, R = N x C and F = C x R; W =
 * C, A = (0, 1, 0) x W and G = W x A, each normalized; the ribbon Q - 5 R (0x4bbdd4), Q + 5 R, P + 5 A, P - 5 A (A
 * and R through 0x485cf0 with (5, 0, 0) and (-5, 0, 0)) into the renderer's list 4 (0x48c250(image, 4, 0x18, 0):
 * 6 vertices, sorted at Q with a radius of 300) */
static void wade_t(ParticlePool *pp, PartTimer *t)
{
    t->wd_on = 0;
    float m[3][4];
    if (!pp->host.her_node || !pp->host.her_node(pp->host.ctx, t->wd_mask, m)) return;
    float B[4][3];   /* the original's buffer: rows 0..2 the axes, row 3 the point */
    for (int j = 0; j < 4; j++)
        for (int k = 0; k < 3; k++) B[j][k] = m[k][j];
    float dx = t->wd_at[0] - B[3][0], dy = t->wd_at[1] - B[3][1], dz = t->wd_at[2] - B[3][2];
    float d = sqrtf((float)((float)((float)(dz * dz) + (float)(dy * dy)) + (float)(dx * dx)));
    if (!(d <= 100.0f)) {   /* jne when C0 | C3: below, equal or unordered */
        t->life = 0;
        return;
    }
    int32_t n = fistp_f((float)(d * 0.150000006f));
    if (n >= 15) n = 14;
    t->wd_img = 87 + n;   /* 0x10057.. & 0xffff: the common bank (0x50ba1c, 0x138 a record) */
    float S[4][3] = { { t->wd_ax[0][0], t->wd_ax[0][1], t->wd_ax[0][2] },
                      { t->wd_ax[1][0], t->wd_ax[1][1], t->wd_ax[1][2] },
                      { 0.0f, 1.0f, 0.0f },
                      { t->wd_at[0], t->wd_at[1], t->wd_at[2] } };
    static const float off[2][3] = { { 0.0f, 0.0f, -12.0f }, { 0.0f, -13.0f, -12.0f } };
    float Q[2][3], P[2][3];
    for (int e = 0; e < 2; e++) {
        float a = off[e][0], b = off[e][1], c = off[e][2];
        for (int k = 0; k < 3; k++)
            Q[e][k] = (float)((float)((float)(B[2][k] * c) + (float)(B[0][k] * a)) + (float)(B[1][k] * b)) + B[3][k];
        P[e][0] = (float)((float)((float)(S[1][0] * b) + (float)(S[0][0] * a)) + S[3][0]) + 0.0f;
        P[e][1] = (float)((float)((float)(S[1][1] * b) + (float)(S[0][1] * a)) + S[3][1]) + c;
        P[e][2] = (float)((float)((float)(S[1][2] * b) + (float)(S[0][2] * a)) + S[3][2]) + 0.0f;
    }
    /* N: axis 2, against (0, 1, 0) */
    const float U[3] = { 0.0f, 1.0f, 0.0f };
    float N[3] = { B[2][0], B[2][1], B[2][2] };
    float dot = (float)((float)(U[2] * B[2][2]) + (float)(U[1] * B[2][1])) + (float)(U[0] * B[2][0]);
    if (dot < 0.0f) N[0] = -B[2][0], N[1] = -B[2][1], N[2] = -B[2][2];
    float f[3] = { 0.0f, 0.0f, 1.0f };
    if (pp->host.cam_f) pp->host.cam_f(pp->host.ctx, f);
    float C[3] = { f[0], f[1], f[2] };
    float L2 = (float)((float)(f[2] * f[2]) + (float)(f[1] * f[1])) + (float)(f[0] * f[0]);
    wade_unit(C, L2);
    float R[3] = { (float)(C[2] * N[1]) - (float)(C[1] * N[2]), (float)(C[0] * N[2]) - (float)(C[2] * N[0]),
                   (float)(C[1] * N[0]) - (float)(C[0] * N[1]) };
    wade_unit(R, (float)((float)(R[0] * R[0]) + (float)(R[2] * R[2])) + (float)(R[1] * R[1]));
    float F[3] = { (float)(R[2] * C[1]) - (float)(C[2] * R[1]), (float)(C[2] * R[0]) - (float)(R[2] * C[0]),
                   (float)(R[1] * C[0]) - (float)(C[1] * R[0]) };
    wade_unit(F, (float)((float)(F[2] * F[2]) + (float)(F[1] * F[1])) + (float)(F[0] * F[0]));
    float W[3] = { f[0], f[1], f[2] };
    wade_unit(W, L2);
    float A[3] = { (float)(W[2] * U[1]) - (float)(U[2] * W[1]), (float)(U[2] * W[0]) - (float)(W[2] * U[0]),
                   (float)(W[1] * U[0]) - (float)(U[1] * W[0]) };
    wade_unit(A, (float)((float)(A[2] * A[2]) + (float)(A[1] * A[1])) + (float)(A[0] * A[0]));
    float G[3] = { (float)(W[1] * A[2]) - (float)(W[2] * A[1]), (float)(W[2] * A[0]) - (float)(W[0] * A[2]),
                   (float)(W[0] * A[1]) - (float)(W[1] * A[0]) };
    wade_unit(G, (float)((float)(G[2] * G[2]) + (float)(G[1] * G[1])) + (float)(G[0] * G[0]));
    static const float vm[3] = { -5.0f, 0.0f, 0.0f }, vp[3] = { 5.0f, 0.0f, 0.0f };   /* 0xc0a00000, 0x40a00000 */
    for (int e = 0; e < 2; e++) {
        float Mc[4][3], Ms[4][3];
        for (int k = 0; k < 3; k++) {
            Mc[0][k] = R[k], Mc[1][k] = F[k], Mc[2][k] = C[k], Mc[3][k] = Q[e][k];
            Ms[0][k] = A[k], Ms[1][k] = G[k], Ms[2][k] = W[k], Ms[3][k] = P[e][k];
        }
        for (int k = 0; k < 3; k++) t->wd_c[e][0][k] = Q[e][k] - (float)(R[k] * 5.0f);   /* [ebp-0x100] */
        wade_xf(Ms, vm, t->wd_c[e][3]);   /* [ebp-0xdc] */
        wade_xf(Mc, vp, t->wd_c[e][1]);   /* [ebp-0xf4] */
        wade_xf(Ms, vp, t->wd_c[e][2]);   /* [ebp-0xe8] */
        memcpy(t->wd_q[e], Q[e], sizeof Q[e]);
    }
    t->wd_on = 1;
}

/* 0x48c112..: v0 = c0 (0, 0), v1 = c1 (1, 0), v2 = v3 = c2 (1, 1), v4 = c3 (0, 1), v5 = c0 (0, 0) */
int part_wade_quad(const PartTimer *t, int k, PartVert out[6], int *img)
{
    if (t->fn != PART_T_WADE || !t->wd_on || k < 0 || k > 1) return 0;
    static const int ci[6] = { 0, 1, 2, 2, 3, 0 };
    static const float uv[6][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 1, 1 }, { 0, 1 }, { 0, 0 } };
    for (int j = 0; j < 6; j++) {
        const float *c = t->wd_c[k][ci[j]];
        out[j] = (PartVert){ c[0], c[1], c[2], 0xff310f48u, uv[j][0], uv[j][1] };
    }
    *img = t->wd_img;
    return 1;
}

/* 0x492c80 */
/* 0x49d760, one of message 1510's: with a the age (life 1), (c, s) the tables' turn idx (+0x58) normalized and k
 * its speed (+0x5c): v = (a k c, 0, a k (s - a^2)), turned by the frame of its way (+0x6c, 0x489640), then by the
 * frame of the way from its start (+0x60) to the eye (0x40c070(0), normalized), plus the start. Grey and alpha
 * _ftol(cos[fistp(a x 128) & 511] x 255) (x +0x78..+0x80, 1): a quarter turn, 255 down to 0 over its life */
static void fx1510(const ParticlePool *pp, Particle *p)
{
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    float a = p->age;
    int32_t k = p->idx & 0x1ff;
    float c = ct[k], s = st[k];
    float L = sqrtf(s * s + c * c);
    if (L > 0) {
        float r = 1.0f / L;
        c = c * r, s = s * r;
    }
    float z0 = -a * a + s;
    float ak = a * p->phase;
    float x0 = ak * c, y0 = ak * 0.0f;
    z0 = ak * z0;
    float F[9], w0, w1, w2;
    way_frame(p->dir, F);   /* 0x489640 */
    w0 = (F[6] * z0 + F[3] * y0) + F[0] * x0;
    w1 = (F[7] * z0 + F[4] * y0) + F[1] * x0;
    w2 = (F[8] * z0 + F[5] * y0) + F[2] * x0;
    float e[3] = { 0, 0, 0 };
    if (pp->host.eye) pp->host.eye(pp->host.ctx, e);
    float d[3] = { e[0] - p->org[0], e[1] - p->org[1], e[2] - p->org[2] };
    float dl = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (dl > 0) {
        float r = 1.0f / dl;
        d[0] = r * d[0], d[1] = d[1] * r, d[2] = d[2] * r;
    }
    way_frame(d, F);
    float X = (w2 * F[6] + w1 * F[3]) + w0 * F[0];
    float Y = (w2 * F[7] + F[4] * w1) + F[1] * w0;
    float Z = (F[8] * w2 + F[5] * w1) + F[2] * w0;
    p->pos[0] = X + p->org[0], p->pos[1] = Y + p->org[1], p->pos[2] = Z + p->org[2];
    float g = ct[fistp_f(a * 128.0f) & 0x1ff] * 255.0f;   /* 0x4bb234, 0x4bbf60 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = (uint8_t)(int32_t)g;
}

void part_fx1510(ParticlePool *pp, const float at[3], const float way[3])
{
    for (int i = 0; i < 14; i++) {
        Particle *p = part_take(pp);
        if (!p) continue;
        p->life = 1.0f;
        p->fn = PART_FX1510;
        p->img = 51, p->kind = 5, p->uv = 0;   /* the common bank's + 0x3e28 */
        p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffc0(0x200) */
        p->size = 250.0f;
        memcpy(p->pos, at, sizeof p->pos);
        p->idx = i / 2 * 73;                         /* +0x58 */
        p->phase = 300.0f / (float)(i % 2 + 1);      /* +0x5c: 0x4bbe10 */
        memcpy(p->org, at, sizeof p->org);           /* +0x60 */
        memcpy(p->dir, way, sizeof p->dir);          /* +0x6c */
    }
}

/* message 1511's: the eye less the start (+0x5c), normalized when its length is above 0 */
static void to_eye(const ParticlePool *pp, const Particle *p, float d[3])
{
    float e[3] = { 0, 0, 0 };
    if (pp->host.eye) pp->host.eye(pp->host.ctx, e);   /* 0x40c070(0) */
    d[0] = e[0] - p->org[0], d[1] = e[1] - p->org[1], d[2] = e[2] - p->org[2];
    float l = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (l > 0) {
        float r = 1.0f / l;
        d[0] = r * d[0], d[1] = d[1] * r, d[2] = d[2] * r;
    }
}

/* 0x49d060, message 1511's head (life 0.5): u = 2a, m = ((1 - u) u + 1) x -1/3; at the start + the unit way to the
 * eye + m x the way (row 2 of 0x489640's frame); the side grows by 750 a half second; grey _ftol((1 - u) x 128),
 * alpha _ftol((1 - u) x 255) */
static void fx1511_head(const ParticlePool *pp, Particle *p, float dt)
{
    float u = p->age + p->age;
    float d[3], F[9];
    to_eye(pp, p, d);
    way_frame(p->dir, F);
    float om = 1.0f - u;
    float m = (om * u + 1.0f) * -0.33333334f;   /* 0x4bf118 */
    d[0] = F[6] * m + d[0];
    d[1] = F[7] * m + d[1];
    float z = m * F[8] + d[2];
    p->pos[0] = d[0] + p->org[0], p->pos[1] = d[1] + p->org[1], p->pos[2] = z + p->org[2];
    p->size = 750.0f / (0.5f / dt) + p->size;   /* 0x4bf114, 0x4bbd50 over the frame's dt 0x55a110 */
    uint8_t g = (uint8_t)ftol(om * 128.0f);
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    p->rgba[3] = (uint8_t)ftol(om * 255.0f);
}

/* 0x49d1b0 (a spoke) and 0x49d400 (a follower), from age 0: u = 2a; the way (c, s) of the turn +0x58 in the frame
 * toward the eye (0x489640 of the unit way to the eye: c row 0 + s row 1), normalized; plus m x the way, m = ((1 - u)
 * u + 1) x -1/3 (a follower: -((1 - u) u + 1) / +0x7c); all x u x 200 (a follower: u x +0x74) from the start. The side
 * grows by 70 (50) a half second; past 0.5 (+0x78 + 0.5) the grey and alpha fall from 128 and 255 at 1 / 0.6 a
 * second */
static void fx1511_spoke(const ParticlePool *pp, Particle *p, float dt, int tail)
{
    if (p->age < 0) return;
    float u = p->age + p->age;
    float d[3], F[9], v[3];
    to_eye(pp, p, d);
    way_frame(d, F);
    int32_t k = p->idx & 0x1ff;
    float c = hud_cos_table()[k], s = hud_sin_table()[k];
    v[0] = F[3] * s + F[0] * c;
    v[1] = F[4] * s + F[1] * c;
    v[2] = F[5] * s + F[2] * c;
    float l = sqrtf((v[2] * v[2] + v[1] * v[1]) + v[0] * v[0]);
    if (l > 0) {
        float r = 1.0f / l;
        v[0] = v[0] * r, v[1] = v[1] * r, v[2] = v[2] * r;
    }
    way_frame(p->dir, F);
    float m = tail ? -(((1.0f - u) * u + 1.0f) / p->omega) : ((1.0f - u) * u + 1.0f) * -0.33333334f;
    v[0] = F[6] * m + v[0];
    v[1] = F[7] * m + v[1];
    float z = m * F[8] + v[2];
    float sc = tail ? u * p->pr : u * 200.0f;   /* 0x4bbd90 */
    p->pos[0] = v[0] * sc + p->org[0];
    p->pos[1] = v[1] * sc + p->org[1];
    p->pos[2] = z * sc + p->org[2];
    p->size = (tail ? 50.0f : 70.0f) / (0.5f / dt) + p->size;   /* 0x4bbdac, 0x4bd6f0 */
    float f0 = tail ? p->phi + 0.5f : 0.5f;
    if (f0 < p->age) {
        float f = 1.0f - (p->age - f0) * 1.6666666f;   /* 0x4bd3c8 */
        uint8_t g = (uint8_t)ftol(f * 128.0f);
        p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
        p->rgba[3] = (uint8_t)ftol(f * 255.0f);
    }
}

static void fx1511_base(Particle *p, const float at[3], const float way[3], int img, float size)
{
    p->size = size;
    p->kind = 5, p->uv = 0, p->img = img;
    p->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffd0(0, 0x200) */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0xff;
    memcpy(p->pos, at, sizeof p->pos);
    memcpy(p->org, at, sizeof p->org);   /* +0x5c */
    memcpy(p->dir, way, sizeof p->dir);  /* +0x68 */
}

void part_fx1511(ParticlePool *pp, const float at[3], const float way[3])
{
    Particle *p = part_take(pp);   /* the original writes the takes unchecked */
    if (p) {
        p->life = 0.5f, p->age = 0;
        p->fn = PART_FX1511_HEAD;
        fx1511_base(p, at, way, 43, 200.0f);   /* the common bank's + 0x3468 */
    }
    for (int32_t idx = 0; idx < 0x1ff; idx += 73) {
        p = part_take(pp);
        if (p) {
            p->life = 1.1f, p->age = -0.1f;   /* 0x3f8ccccd, 0xbdcccccd */
            p->fn = PART_FX1511_SPOKE;
            fx1511_base(p, at, way, 43, 50.0f);
            p->idx = idx;   /* +0x58 */
        }
        for (int j = 1; j <= 4; j++) {   /* the test j < 4 comes before j steps: 4 of them */
            Particle *q = part_take(pp);
            if (!q) continue;
            float fj = (float)j;
            q->life = fj * 0.1f + 1.1f;   /* 0x4bb240, 0x4bbe2c */
            q->age = -0.1f;
            q->fn = PART_FX1511_TAIL;
            fx1511_base(q, at, way, 42, 50.0f);   /* + 0x3330 */
            q->idx = idx;
            q->pr = 200.0f - fj * 55.0f;   /* +0x74: 0x4bbd90, 0x4bd4a4 */
            float t = 200.0f - q->pr;
            q->phi = t * 0.0018181818f;            /* +0x78: 0x4bf110 */
            q->omega = t * 0.018181818f * 3.0f;    /* +0x7c: 0x4bf10c, 0x4bb288 */
        }
    }
}

/* three turns, about y, x and z, by rand() x pi each: M = Rz Rx Ry (0x40fb40 twice; WindyLeaf's and 1512's) */
static void mat_rand_turn(float out[9]);

int32_t part_fx1512(ParticlePool *pp, const float at[3], const float way[3], float a, float b, int n, int img)
{
    for (int i = 0; i < n; i++) {
        PartMat *m = take_m(pp);   /* 0x48de20, unchecked in the original */
        if (!m) continue;
        m->fn = PART_M_FX1512;
        mat_rand_turn(m->m);
        m->kind = 4, m->uv = 0;
        m->size = 50.0f;
        m->ang = 0;
        m->rgba[0] = m->rgba[1] = m->rgba[2] = m->rgba[3] = 0;
        m->img = img & 0xffff;
        m->age = rand01f() * (float)i * -0.07f;   /* fimul i, 0x4bf100 */
        m->life = rand01f() * 0.1f + b;           /* 0x4bb240 */
        memcpy(m->org, at, sizeof m->org);        /* +0x68 */
        m->r = way[0], m->phi = way[1], m->omega = way[2];   /* +0x74 */
        m->speed = rand01f() * 30.0f + a;         /* 0x4bd470 */
        m->grey = 1;                              /* the flag: 1 here */
        for (int j = 0; j < 3; j++) m->org[j] = rand01f() * 40.0f + m->org[j];   /* 0x4bd2c4 */
    }
    return 14 + (int32_t)(crt_rand() % 4u);   /* 0x41ffc0(4), 0x456200(id, 0) */
}

/* 0x49c7f0, from age 0: s = age / life; f = 1, past 0.8 1 - (s - 0.8) x 5: alpha fistp(f x 255) on grey 0x80. With
 * q = age / (life / 3): between 1/3 and 2/3 of its life q - 1 and k = fistp((1 - q) 512 + 256) at its speed, else
 * q / 2 (less 0.5 above 1) and k = fistp((1 - q) 128 - 64 + 256) at 10 x its speed: at org + the way's frame (0x489640)
 * of (0, (cos k + 1), sin k) x the speed; rows 1 and 2 of its matrix turned by q / 6 */
static void fx1512_m(PartMat *p)
{
    if (p->age < 0) return;
    float s = p->age / p->life;
    float f = s > 0.8f ? 1.0f - (s - 0.8f) * 5.0f : 1.0f;   /* 0x4bd29c, 0x4bbdd4 */
    if (p->grey) {
        p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80;
        p->rgba[3] = (uint8_t)fistp_f(f * 255.0f);
    } else {
        uint8_t g = (uint8_t)fistp_f(f * 128.0f);
        p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
        p->rgba[3] = (uint8_t)fistp_f(f * 255.0f);
    }
    float q, spd;
    int32_t k;
    if (!(s < 0.33333f) && !(s > 0.66666f)) {   /* 0x4bf108, 0x4bf104 */
        q = p->age / (p->life * 0.33333334f) - 1.0f;   /* 0x4bf098 */
        k = fistp_f((1.0f - q) * 512.0f + 256.0f);
        spd = p->speed;
    } else {
        q = p->age / (p->life * 0.33333334f) * 0.5f;
        if (q > 1.0f) q = q - 0.5f;
        k = fistp_f(((1.0f - q) * 128.0f - 64.0f) + 256.0f);
        spd = p->speed * 10.0f;
    }
    k &= 0x1ff;
    float c = hud_cos_table()[k], sn = hud_sin_table()[k];
    float v0 = 0, v2 = sn * spd, v1 = c * spd + spd;
    float F[9];
    const float way[3] = { p->r, p->phi, p->omega };
    way_frame(way, F);
    float w0 = (F[6] * v2 + F[3] * v1) + F[0] * v0;
    float w1 = (F[7] * v2 + F[4] * v1) + F[1] * v0;
    float w2 = (F[8] * v2 + F[5] * v1) + F[2] * v0;
    p->pos[0] = w0 + p->org[0], p->pos[1] = w1 + p->org[1], p->pos[2] = w2 + p->org[2];
    float th = q * 0.16666667f;   /* 0x4bedd0 */
    float cq = (float)cos((double)th);
    double sq = sin((double)th);   /* fsin: kept in the x87's precision */
    float nsq = (float)-sq;
    float *M = p->m;
    float r[6] = {
        (nsq * M[6] + cq * M[3]) + 0.0f, (nsq * M[7] + cq * M[4]) + 0.0f, (cq * M[5] + nsq * M[8]) + 0.0f,
        ((float)(sq * M[3]) + cq * M[6]) + 0.0f, ((float)(sq * M[4]) + cq * M[7]) + 0.0f,
        ((float)(sq * M[5]) + cq * M[8]) + 0.0f };
    memcpy(M + 3, r, sizeof r);
}

/* 0x492c80 (up 60), 0x48a160 (up 30, lift 1: the seeds' ring) and 0x492d30 (up 60, full 128: grey or alpha from 128) */
static void crate_shard(Particle *p, float dt, float up, float full)
{
    float d = p->t * 200.0f;   /* 0x4bbd90 */
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(d * p->org[j]) + p->dir[j];
    float k = (float)((float)(sin((double)(float)(p->t * 3.14f)) * (double)p->lift) * up);   /* 0x4be38c, 0x4bd480 / 0x4bd470 */
    p->pos[1] = k + p->pos[1];
    p->size = (float)(dt * 100.0f) + p->size;   /* 0x4bb258 */
    uint8_t c = (uint8_t)lrintf((float)((1.0f - p->t) * full));   /* 0x4bbf60 (0x4bb234), fistp */
    if (p->kind == 5) p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)(c >> 1);
    else p->rgba[3] = c;
}

/* 0x492560 */
static void spr_flash_t(ParticlePool *pp, PartTimer *t, float dt)
{
    t->vel[1] = t->vel[1] - (float)(dt * 200.0f);   /* 0x4bbd90 */
    for (int j = 0; j < 3; j++) t->pos[j] = (float)(dt * t->vel[j]) + t->pos[j];
    float f = 1.0f;
    if (t->t > 0.5f) f = 1.0f - (float)((float)(t->t - 0.5f) * 2.0f);   /* 0x4bbd50 */
    uint8_t a = (uint8_t)lrintf((float)(f * 255.0f));   /* 0x4bbf60 */
    if (pp->host.spr_flash) pp->host.spr_flash(pp->host.ctx, &t->mk, t->pos, a, dt);
}

/* 0x492360 */
static void spr_follow(ParticlePool *pp, Particle *p)
{
    float f = p->t > 0.5f ? 1.0f - (float)((float)(p->t - 0.5f) * 2.0f) : p->t + p->t;   /* 0x4bbd50 */
    uint8_t g = (uint8_t)lrintf((float)(f * 90.0f));   /* 0x4bd494 */
    p->rgba[0] = p->rgba[1] = p->rgba[2] = g;
    const PartHost *h = &pp->host;
    if (p->idx < 0 && h->obj_pos) h->obj_pos(h->ctx, p->owner, p->pos);   /* +0x5c >= 0 (a marker): no caller */
    p->pos[1] = p->lift + p->pos[1];
}

void part_frame(ParticlePool *pp, float dt)
{
    pp->nspr = 0;
    pp->nxq = 0;
    pp->fdt = dt;
    part_blots_tick(pp, dt);    /* 0x48f8e0 */
    part_splats_tick(pp, dt);   /* 0x495e00, before the walk */
    for (int i = 0; i < pp->nt; i++) {   /* list T */
        PartTimer *t = &pp->tl[i];
        if (t->age < t->life) {
            t->t = t->age / t->life;
            if (t->fn == PART_T_SPARK) spark(pp, t, dt);   /* +0x4c */
            else if (t->fn == PART_T_LOSSFADE) lossfade_t(pp, t, dt);
            else if (t->fn == PART_T_KEY) key_take_t(pp, t, dt);
            else if (t->fn == PART_T_SPIN) spin_t(pp, t, dt);
            else if (t->fn == PART_T_SPRFLASH) spr_flash_t(pp, t, dt);
            else if (t->fn == PART_T_CRATE) crate_hit_t(pp, t, dt);
            else if (t->fn == PART_T_T326_RISE) t326_rise_t(pp, t, dt);
            else if (t->fn == PART_T_T326_PUFF) t326_puff_t(pp, t, dt);
            else if (t->fn == PART_T_SPARKLE) sparkle_t(pp, t, dt);
            else if (t->fn == PART_T_GIFT) gift_t(pp, t, dt);
            else if (t->fn == PART_T_SHOE) shoe_t(pp, t, dt);
            else if (t->fn == PART_T_SHIELD) shield_t(pp, t, dt);
            else if (t->fn == PART_T_BOUNCE) bounce_t(pp, t);
            else if (t->fn == PART_T_LOCK) lock_t(pp, t, dt);
            else if (t->fn == PART_T_HELIX) helix_t(t, dt);
            else if (t->fn == PART_T_WADE) wade_t(pp, t);
            else if (t->fn == PART_T_FOAM) foam_t(pp, t);
            else if (t->fn == PART_T_BUBBLE) bubble_t(pp, t, dt);
            else if (t->fn == PART_T_GLINT) glint_t(pp, t);
            else if (t->fn == PART_T_TWIST) twist_t(pp, t, dt);
            else if (t->fn == PART_T_TWSTRIP) twist_strip(pp, t);
            else if (t->fn == PART_T_JET && pp->host.jet) {   /* 0x460f00 */
                GasJet *j = pp->host.jet(pp->host.ctx, t->jet_idx);
                if (j) gasjet_puff(j, &t->life, t->age, t->pos, &t->jet);
            }
            else if (t->fn == PART_T_SHAKE && pp->host.shake) pp->host.shake(pp->host.ctx, t->cam, dt);   /* 0x4895d0 */
            t->age = (float)((double)dt + t->age);
        } else {
            float at[3];
            int end = t->fn == PART_T_BURST;   /* +0x54 */
            if (t->fn == PART_T_FOAM) foam_end(pp, t);   /* 0x490040, before the removal 0x48de70 (the last of its
                                                          * bubbles takes the slot, and is stepped next) */
            memcpy(at, t->pos, sizeof at);
            if (i != pp->nt - 1) *t = pp->tl[pp->nt - 1];
            pp->nt--;
            i--;
            if (end) part_burst(pp, at, 0, 1);   /* 0x48f770; it adds to lists B only */
        }
    }
    for (int i = 0; i < pp->nb; i++) {   /* list B */
        Particle *p = &pp->b[i];
        if (p->age < p->life) {
            p->t = p->age / p->life;
            switch (p->fn) {
            case PART_STAR_GLOW: star_glow(p); break;
            case PART_STAR: star(p); break;
            case PART_TRAIL: trail(p, dt); break;
            case PART_SMOKE: smoke(p, dt, 200.0f, 100.0f, 1); break;
            case PART_SMOKE_ADD: smoke(p, dt, 250.0f, 30.0f, 0); break;
            case PART_PETAL: petal(p); break;
            case PART_WAKE: wake(pp, p); break;
            case PART_MOTE: mote(pp, p, dt, 0); break;
            case PART_MOTE_ADD: mote(pp, p, dt, 1); break;
            case PART_ORBIT: orbit(pp, p, dt, 0); break;
            case PART_ORBIT_FADE: orbit(pp, p, dt, 1); break;
            case PART_PICKBURST: pickburst(pp, p); break;
            case PART_LOSSFADE: lossfade(pp, p); break;
            case PART_KEY: key_spark_upd(p, dt, 0); break;
            case PART_KEY_TAKE: key_spark_upd(p, dt, 1); break;
            case PART_SPR_GLOW: spr_glow(p); break;
            case PART_SPIN_NEAR: spin_near(pp, p); break;
            case PART_SPIN_FAR: spin_far(pp, p); break;
            case PART_FLUTTER: flutter_spark(p, dt); break;
            case PART_DRIP: drip(pp, p, dt, 800.0f); break;
            case PART_SPLASH: drip(pp, p, dt, 1000.0f); break;
            case PART_SPLASH_FLASH: splash_flash(p, dt, 0); break;
            case PART_WADE_FLASH: splash_flash(p, dt, 1); break;
            case PART_WAND_TRAIL: wand_trail(p); break;
            case PART_TANK_TRAIL: tank_trail(p, dt); break;
            case PART_TANK_BURST: tank_burst(p, dt); break;
            case PART_TW_SWIRL: twist_swirl(pp, p, dt); break;
            case PART_TW_RING: twist_ring(pp, p, dt); break;
            case PART_SPR_FOLLOW: spr_follow(pp, p); break;
            case PART_CRATE: crate_shard(p, dt, 60.0f, 255.0f); break;
            case PART_SEED_RING: crate_shard(p, dt, 30.0f, 255.0f); break;
            case PART_T326_SHARD: crate_shard(p, dt, 60.0f, 128.0f); break;  /* 0x492d30 */
            case PART_T326_PUFF: t326_puff_upd(p, dt); break;
            case PART_DANDELION: dandelion_upd(pp, p, dt); break;
            case PART_T160: t160_upd(pp, p, dt); break;
            case PART_SEED_GLINT: seed_glint(p, dt); break;
            case PART_SEED_SPARK: seed_spark(p, dt); break;
            case PART_RIDE_SPARK: ride_spark(p, dt); break;
            case PART_FX1510: fx1510(pp, p); break;
            case PART_FX1511_HEAD: fx1511_head(pp, p, dt); break;
            case PART_FX1511_SPOKE: fx1511_spoke(pp, p, dt, 0); break;
            case PART_FX1511_TAIL: fx1511_spoke(pp, p, dt, 1); break;
            case PART_GIFT: gift_upd(p, dt); break;
            case PART_GIFT_TRAIL: gift_trail(p, dt); break;
            case PART_POWER_TRAIL: power_trail(p); break;
            case PART_LOCK: lock_upd(p, dt); break;
            default: break;
            }
            p->age = (float)((double)dt + p->age);
        } else {   /* 0x48de70(1, i): the last one into its place, looked at next */
            if (i != pp->nb - 1) *p = pp->b[pp->nb - 1];
            pp->nb--;
            i--;
        }
    }
    for (int i = 0; i < pp->nm; i++) {   /* list M */
        PartMat *m = &pp->m[i];
        if (m->age < m->life) {
            m->t = m->age / m->life;
            if (m->fn == PART_M_PETAL) petal_m(m, dt);
            else if (m->fn == PART_M_FX1512) fx1512_m(m);
            m->age = (float)((double)dt + m->age);
        } else {
            if (i != pp->nm - 1) *m = pp->m[pp->nm - 1];
            pp->nm--;
            i--;
        }
    }
}

/* 0x46e600 (the motes) and 0x46e810 (the glows): her point + her facing x d, d = (1 - age x 0.2) x 4000 (4000 ahead to
 * -2000), then out by w = (1 - u) x 525 + 700 along row 1 of 0x40f660's matrix of (sin a f, cos a), a = phase x 0.5,
 * u = 1 - d / 4000; the turn += _ftol(dt x 250 or 125), the phase += dt x 0.31416. The mote's alpha is
 * min(u x 383, 255) x 0.75, the glow's grey min(u x 92, 92) */
static void mote(const ParticlePool *pp, Particle *p, float dt, int glow)
{
    const float *f = pp->ride_dir, *c = pp->ride_pt;
    float d = (float)((1.0 - (double)p->age * 0.2f) * 4000.0f);   /* stored over the argument */
    for (int j = 0; j < 3; j++) p->pos[j] = (float)((double)f[j] * d + c[j]);
    double a = (double)p->phase * 0.5f, s = sin(a);
    const float q[4] = { (float)(s * f[0]), (float)(s * f[1]), (float)(s * f[2]), (float)cos(a) };
    double Q[9];
    quat_mat(q, Q);
    p->ang += (int32_t)((double)dt * (glow ? 125.0f : 250.0f));   /* _ftol */
    float u = (float)(1.0 - (double)d * 0.00025f);
    float w = (float)((1.0 - u) * 525.0f + 700.0f);
    p->phase = (float)((double)dt * 0.31416f + p->phase);
    p->pos[0] = (float)((double)w * (float)Q[3] + p->pos[0]);
    p->pos[1] = (float)((double)(float)Q[4] * w + p->pos[1]);
    p->pos[2] = (float)((double)(float)Q[5] * w + p->pos[2]);
    if (!glow) {
        double v = (double)u * 383.0f;
        if (v > 255.0f) v = 255.0f;
        p->rgba[3] = (uint8_t)(int32_t)(v * 0.75f);
    } else {
        double v = (double)u * 92.0f;
        if (v > 92.0f) v = 92.0f;
        p->rgba[0] = p->rgba[1] = p->rgba[2] = (uint8_t)(int32_t)v;
    }
}

void part_mote_tick(ParticlePool *pp, PartMote *m, int32_t n, float dt)
{
    m->clock = (float)((double)m->clock - dt);
    if (m->clock > 0) return;
    m->phase = (float)((double)m->phase + 0.1416f);
    int glow = crt_rand() % 2 == 0;
    Particle *p = part_take(pp);
    if (p) {
        p->age = 0, p->life = 7.5f;
        p->kind = glow ? 5 : 4, p->uv = 0;
        if (!glow) {
            p->fn = PART_MOTE;
            p->img = (int)(crt_rand() % 3) + 4;   /* 0x41ffd0(0, 3) */
        } else {
            p->fn = PART_MOTE_ADD;
            p->img = 7;   /* the common bank's + 0x888 */
        }
        p->ang = crt_rand() % 0x200;
        double r = rand01();
        if (!glow) {
            p->size = (float)(r * 256.0f + 192.0f);
            p->rgba[0] = p->rgba[1] = p->rgba[2] = 0x80, p->rgba[3] = 0;
        } else {
            p->size = (float)((r * 128.0f + 192.0f) * 2);
            p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = 0;
        }
        p->phase = (float)((double)m->idx * 6.2832f / n + m->phase);   /* fild, fmul, fidiv */
    }
    m->clock = 0.25f;
}

/* 0x49b8b0: t = age / life as the x87 has it */
static void wake(const ParticlePool *pp, Particle *p)
{
    double t = (double)p->age / p->life, a = t * -200.0f;
    memcpy(p->pos, pp->wake_pt[p->follow], sizeof p->pos);
    for (int j = 0; j < 3; j++) p->pos[j] = (float)(a * p->org[j] + p->pos[j]);
    p->pos[1] = (float)(t * 100.0f + p->pos[1]);
    p->size = (float)((t + 0.25f) * 64.0f);
    p->rgba[3] = (uint8_t)(int32_t)((1.0 - t) * 255.0f);   /* _ftol */
}

static float g_wake_clock;          /* 0x5ceb30 */
static uint8_t g_wake_side = 1;     /* 0x4d23d0 */

void part_wake_state(float *clock, int *side) { *clock = g_wake_clock, *side = g_wake_side; }

void part_wake(ParticlePool *pp, int have, const float p0[3], const float p1[3], const float v[3], float dt)
{
    g_wake_clock = (float)((double)g_wake_clock - dt);
    if (!have) return;   /* "No vector in the boat for the FX" */
    memcpy(pp->wake_pt[0], p0, sizeof pp->wake_pt[0]);
    memcpy(pp->wake_pt[1], p1, sizeof pp->wake_pt[1]);
    if (g_wake_clock > 0) return;
    g_wake_clock = 0.5f;
    Particle *p = part_take(pp);   /* 0x49b7c0(point, v) */
    if (p) {
        p->age = 0, p->life = 1;
        p->fn = PART_WAKE;
        p->img = 8, p->kind = 4, p->uv = 0;   /* the common bank's + 0x9c0 */
        p->ang = crt_rand() % 0x200;          /* 0x41ffc0(0x200) */
        p->size = 0;
        p->follow = g_wake_side ? 0 : 1;
        memcpy(p->pos, pp->wake_pt[p->follow], sizeof p->pos);
        p->rgba[0] = p->rgba[1] = p->rgba[2] = p->rgba[3] = 0xff;
        memcpy(p->org, v, sizeof p->org);   /* +0x5c: normalized when longer than 0 */
        double l = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
        if (l > 0) {
            double k = 1.0 / l;
            for (int j = 0; j < 3; j++) p->org[j] = (float)(k * p->org[j]);
        }
    }
    g_wake_side = !g_wake_side;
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
    const float r6[4][2] = { { p->uvr[0], p->uvr[1] }, { p->uvr[0], p->uvr[3] }, { p->uvr[2], p->uvr[3] },
                             { p->uvr[2], p->uvr[1] } };   /* 0x485569 */
    if (p->uv == 6) uv = r6;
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

void part_mquad(const PartMat *p, PartVert out[6])
{
    static const float uvs[4][4][2] = {   /* 0x4862dc's cases 0..3, the same as list B's */
        { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } },
        { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 1, 1 } },
        { { 1, 0 }, { 1, 1 }, { 0, 1 }, { 0, 0 } },
        { { 1, 1 }, { 1, 0 }, { 0, 0 }, { 0, 1 } },
    };
    float N[9];
    memcpy(N, p->m, sizeof N);
    if (p->ang) {   /* 0x485e94: the turn about the quad's normal first */
        int a = p->ang & 0x1ff;
        float c = hud_cos_table()[a], s = hud_sin_table()[a];
        const float R[9] = { c, s, 0, -s, c, 0, 0, 0, 1 };
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                N[3 * i + j] = (float)(((double)R[3 * i + 2] * p->m[6 + j] + (double)R[3 * i + 1] * p->m[3 + j]) +
                                       (double)R[3 * i] * p->m[j]);
    }
    double h = (double)p->size * 0.5f, k = (double)p->size * -0.5f;
    const double ka[4] = { k, k, h, h }, kb[4] = { h, k, k, h };   /* along row 0, row 1 */
    float v[4][3];
    for (int n = 0; n < 4; n++)
        for (int j = 0; j < 3; j++)
            v[n][j] = (float)((double)p->pos[j] + (float)(kb[n] * N[3 + j] + ka[n] * N[j]));
    const float (*uv)[2] = uvs[p->uv >= 0 && p->uv < 4 ? p->uv : 0];
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
    uint32_t col = argb(p->rgba);
    for (int q = 0; q < 6; q++) {
        int n = tri[q];
        out[q].x = v[n][0], out[q].y = v[n][1], out[q].z = v[n][2];
        out[q].c = col;
        out[q].u = uv[n][0], out[q].v = uv[n][1];
    }
}

/* ---- a blower's leaves, the FX "WindyLeaf" (0x498e80, 0x499180, 0x499840), in floats: the x87 at 24 bits ---- */

/* 0x40fb40(out, a, b) at 24 bits: out = b a (rows), each sum in the original's order */
static void mat_mulf(float out[9], const float a[9], const float b[9])
{
    float r[9];
    r[0] = (a[3] * b[1] + a[0] * b[0]) + b[2] * a[6];
    r[1] = (a[7] * b[2] + a[1] * b[0]) + a[4] * b[1];
    r[2] = (a[5] * b[1] + a[8] * b[2]) + b[0] * a[2];
    r[3] = (b[5] * a[6] + a[3] * b[4]) + b[3] * a[0];
    r[4] = (a[7] * b[5] + a[4] * b[4]) + a[1] * b[3];
    r[5] = (b[3] * a[2] + a[8] * b[5]) + a[5] * b[4];
    r[6] = (b[8] * a[6] + a[3] * b[7]) + b[6] * a[0];
    r[7] = (a[7] * b[8] + a[4] * b[7]) + b[6] * a[1];
    r[8] = (b[6] * a[2] + a[8] * b[8]) + a[5] * b[7];
    memcpy(out, r, sizeof r);
}

static void mat_rand_turn(float out[9])
{
    float ta = rand01f() * 3.1415927f, tb = rand01f() * 3.1415927f, tc = rand01f() * 3.1415927f;   /* 0x4bbddc */
    float ca = (float)cos(ta), sa = (float)sin(ta), cb = (float)cos(tb), sb = (float)sin(tb);
    float cc = (float)cos(tc), sc = (float)sin(tc);
    const float A[9] = { ca, 0, -sa, 0, 1, 0, sa, 0, ca };
    float B[9] = { 1, 0, 0, 0, cb, -sb, 0, sb, cb };
    const float C[9] = { cc, -sc, 0, sc, cc, 0, 0, 0, 1 };
    mat_mulf(B, A, B);
    mat_mulf(out, B, C);
}

/* 0x41ffd0(0, n) on a float fistp'd (rounded to nearest) */
static int32_t rand_len(float len)
{
    int32_t n = (int32_t)lrintf(len);
    return n ? (int32_t)(crt_rand() % (uint32_t)n) : (int32_t)crt_rand();
}

/* the picture of a flight (0x498f59.., 0x499207..): r = rand() % len */
static void wind_pic(WindLeaf *l, int mode, float len)
{
    int32_t r = rand_len(len);
    if (!mode) {
        l->size = 100.0f;                   /* 0x42c80000 */
        l->img = r < 500 ? 13 : 124;        /* the common bank's + 0xfd8 / + 0x9720 */
    } else if (r < 500) {
        l->size = 60.0f, l->img = 54;       /* + 0x41d0 */
    } else
        l->size = 180.0f, l->img = 4;       /* + 0x4e0 */
}

/* the half-turns of a flight: len / 300 .. len / 200 (0x4bf0b8, 0x4bd9e0) */
static float wind_turns(float len)
{
    float hi = len * 0.005f, lo = len * 0.0033333334f;
    return rand01f() * (hi - lo) + lo;
}

void part_wind_init(WindLeaves *e, float t, int mode, float len, float r0, float r1)
{
    float s = t * 0.05f;                  /* 0x4bf054 */
    float a = s - 0.02f;                  /* 0x4bbdb8 */
    float c = s - a;
    float life = t + 1.0f;
    e->mode = mode;
    for (int i = 0; i < 20; i++) {
        WindLeaf *l = &e->l[i];
        float w = rand01f() * c + a;
        l->age = -(w * (float)i);         /* fimul i */
        l->life = life;
        l->phase = rand01f() * 6.2831855f;   /* 0x4bbde0 */
        l->turns = wind_turns(len);
        l->stop = 0;
        l->fresh = 1;
        l->r0 = r0, l->r1 = r1, l->len = len;
        if (!mode) {
            mat_rand_turn(l->m);
            l->kind = 4, l->uv = 0;
            wind_pic(l, 0, len);
        } else {
            l->kind = 4, l->uv = 0;
            wind_pic(l, 1, len);
            l->ang = (int32_t)(crt_rand() % 0x200u);   /* 0x41ffd0(0, 0x200) */
        }
        l->rgba[0] = l->rgba[1] = l->rgba[2] = l->rgba[3] = 0;
    }
}

void part_wind_stop(WindLeaves *e)
{
    for (int i = 0; i < 20; i++) e->l[i].stop = 1;
}

void part_wind_tick(WindLeaves *e, float speed, float dt, float len, float r0, float r1, const float pos[3],
                    const float dir[3], WindOut *out)
{
    for (int i = 0; i < 20; i++) {
        WindLeaf *l = &e->l[i];
        float lim = l->life - 1.0f;
        if (l->age > lim) {   /* its flight is over */
            if (l->stop) {
                l->life = 0;
                l->age = dt + l->age;
                continue;
            }
            if (!(speed < 0)) l->life = speed + 1.0f;
            wind_pic(l, e->mode, len);
            l->age = l->age - lim;
            l->fresh = 1;
            l->rgba[0] = l->rgba[1] = l->rgba[2] = l->rgba[3] = 0;
            l->r0 = r0, l->r1 = r1, l->len = len;
            l->turns = wind_turns(len);
        }
        if (!(l->age < 0)) {
            if (l->fresh) {
                l->fresh = 0;
                l->rgba[0] = l->rgba[1] = l->rgba[2] = 0x80, l->rgba[3] = 0xff;
            }
            float u = l->age / lim;
            float d = lim - 0.3f;   /* 0x4bc314 */
            if (d < l->age) {   /* the last 0.3 s: _ftol, truncated */
                float g = 1.0f - (l->age - d) * 3.3333333f;   /* 0x4bd3cc */
                if (l->kind == 4) l->rgba[3] = (uint8_t)(int32_t)(g * 255.0f);
                else l->rgba[0] = l->rgba[1] = l->rgba[2] = (uint8_t)(int32_t)(g * 128.0f);
            }
            float rad = (l->r1 - l->r0) * u + l->r0;
            float along = u * l->len;
            float ph = u * l->turns * 3.1415927f + l->phase;
            float h = -ph * 0.5f;
            const float q[4] = { 0, 0, (float)sin(h), (float)cos(h) };
            float M[9], F[9], v[3];
            quat_matf(q, M);
            v[0] = M[6] * along + M[3] * rad;
            v[1] = M[7] * along + M[4] * rad;
            v[2] = M[8] * along + M[5] * rad;
            way_frame(dir, F);   /* 0x489640 */
            float x = (F[6] * v[2] + F[3] * v[1]) + v[0] * F[0];
            float y = (F[1] * v[0] + F[7] * v[2]) + F[4] * v[1];
            float z = (F[2] * v[0] + F[8] * v[2]) + F[5] * v[1];
            l->pos[0] = x + pos[0], l->pos[1] = y + pos[1], l->pos[2] = z + pos[2];
            if (!e->mode) {
                /* its matrix turned each step: rows 1 and 2 by u / 6 about row 0, then each row's (x, z) by
                 * cos(ph / pi x 512 steps) / 2 + the flight's turn a step (sin kept at the x87's width) */
                float step = (l->turns * 3.1415927f + l->phase) / ((l->life - 1.0f) / dt);
                float fi = ph * 0.31830987f * 512.0f;   /* 0x4bbde8, 0x4bd4ac */
                float ct = hud_cos_table()[(int32_t)lrintf(fi) & 0x1ff];
                float *m = l->m;
                float a2 = u * 0.16666667f;   /* 0x4bedd0 */
                double s2 = sin(a2);
                float c2 = (float)cos(a2), n2 = -(float)s2;
                float n3 = (n2 * m[6] + c2 * m[3]) + 0.0f, n4 = (n2 * m[7] + c2 * m[4]) + 0.0f;
                float n5 = (n2 * m[8] + c2 * m[5]) + 0.0f;
                float n6 = ((float)(s2 * m[3]) + c2 * m[6]) + 0.0f, n7 = ((float)(s2 * m[4]) + c2 * m[7]) + 0.0f;
                float n8 = ((float)(s2 * m[5]) + c2 * m[8]) + 0.0f;
                m[3] = n3, m[4] = n4, m[5] = n5, m[6] = n6, m[7] = n7, m[8] = n8;
                float a3 = ct * 0.5f + step;
                double s3 = sin(a3);
                float c3 = (float)cos(a3), n3s = -(float)s3;
                float r0x = ((float)(s3 * m[2]) + c3 * m[0]) + 0.0f, r0z = (n3s * m[0] + c3 * m[2]) + 0.0f;
                float r1x = ((float)(s3 * m[5]) + c3 * m[3]) + 0.0f, r1z = (n3s * m[3] + c3 * m[5]) + 0.0f;
                float r2x = ((float)(s3 * m[8]) + c3 * m[6]) + 0.0f, r2z = (n3s * m[6] + c3 * m[8]) + 0.0f;
                m[0] = r0x, m[2] = r0z, m[3] = r1x, m[5] = r1z, m[6] = r2x, m[8] = r2z;
                if (out && out->nm < out->maxm) {   /* 0x485d50(leaf) into 0x55a120, 0x486320(0) */
                    PartMat *pm = &out->m[out->nm++];
                    memset(pm, 0, sizeof *pm);
                    memcpy(pm->pos, l->pos, sizeof pm->pos);
                    memcpy(pm->rgba, l->rgba, sizeof pm->rgba);
                    pm->ang = l->ang, pm->size = l->size, pm->img = l->img, pm->uv = l->uv, pm->kind = l->kind;
                    memcpy(pm->m, l->m, sizeof pm->m);
                }
            } else {
                float da = dt * 400.0f;   /* 0x4bd478 */
                l->ang += (int32_t)lrintf(da);
                if (out && out->nq < out->maxq) {   /* 0x486d90(leaf's copy, 0, 0) */
                    Particle *p = &out->q[out->nq++];
                    memset(p, 0, sizeof *p);
                    memcpy(p->pos, l->pos, sizeof p->pos);
                    memcpy(p->rgba, l->rgba, sizeof p->rgba);
                    p->ang = l->ang, p->size = l->size, p->img = l->img, p->uv = l->uv, p->kind = l->kind;
                    p->mask = -1;
                }
            }
        }
        l->age = dt + l->age;
    }
}
