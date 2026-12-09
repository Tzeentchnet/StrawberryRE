/* ride.c - the mini-games' ride (docs/MINIGAME.md): 0x47dea0, 0x47e2f0 and its helpers 0x47f430, 0x47f7b0,
 * 0x47f750, 0x47f9b0's distance; type 330's forks (0x45dad0, 0x45db10, 0x45ddb0, 0x45e0c0, 0x45e150..0x45e1e0).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <string.h>

#include "ride.h"
#include "way.h"

static int mg_a(int lv) { return lv == 1 || lv == 12; }   /* MG_01, MG_06 */

/* 0x440910(i, out) on a curve of n points: point i + 1 (0 past the end) less point i; -1 past the curve */
static int seg_vec(const float (*pt)[3], int32_t n, int32_t i, float out[3])
{
    if (i >= n || i < 0) return -1;
    int32_t j = i + 1 < n ? i + 1 : 0;
    for (int k = 0; k < 3; k++) out[k] = (float)((double)pt[j][k] - pt[i][k]);
    return j;
}

/* 0x440970(i): its length */
static double seg_len(const float (*pt)[3], int32_t n, int32_t i)
{
    float v[3] = { 0, 0, 0 };
    seg_vec(pt, n, i, v);
    return sqrt((double)v[2] * v[2] + (double)v[1] * v[1] + (double)v[0] * v[0]);
}

/* 0x479b70 (as player_face): her facing S+0x10 is the direction flattened onto xz and normalised there, (1, 0, 0)
 * when that is shorter than 0.01 */
static void face_set(float face[3], const float d[3])
{
    float v[3] = { d[0], 0, d[2] };
    double len = sqrt((double)v[0] * v[0] + (double)v[2] * v[2]);
    if (len > 0) {
        double k = 1.0 / len;
        v[0] = (float)(k * v[0]), v[2] = (float)(k * v[2]);
    }
    if (sqrt((double)v[0] * v[0] + (double)v[2] * v[2]) < 0.01f) v[0] = 1, v[2] = 0;   /* 0x4bb28c */
    memcpy(face, v, sizeof v);
}

/* the x87 pattern: 1 / len, then each component times it, when len > 0 */
static void normalize3(float v[3])
{
    double l = sqrt((double)v[2] * v[2] + (double)v[1] * v[1] + (double)v[0] * v[0]);
    if (!(l > 0)) return;
    double inv = 1.0 / l;
    for (int k = 0; k < 3; k++) v[k] = (float)(inv * v[k]);
}

void ride_start(Ride *r, const float (*path)[3], int32_t n, int level, const MgHost *h, float pos[3], float face[3],
                float *time)
{
    memset(r, 0, sizeof *r);
    if (!path || n < 5) return;
    r->on = 1, r->path = path, r->npath = n;
    float d[3];
    seg_vec(path, n, 3, d);   /* 0x47deb4: 0x440910(3) */
    normalize3(d);
    for (int k = 0; k < 3; k++) r->pt[k] = (float)((double)d[k] * 200.0 + path[3][k]);   /* 0x4bbd90 */
    memcpy(pos, r->pt, sizeof r->pt);
    face_set(face, d);   /* 0x479b70 */
    r->speed = 900;              /* 0x44e10000 */
    r->smax = -200, r->ramp = 0.2f, r->vramp = 0.2f;   /* 0xc3480000, 0x3e4ccccd */
    int32_t req;
    if (level == 5) {   /* MG_03 */
        r->sspeed = r->vspeed = 500, r->hmax = 100, r->hmin = -125, r->radius = 80, r->up = 50;
        r->probe[1] = -20;
        req = 0x38, r->fov = 80;
    } else if (level == 10) {   /* MG_05: no height */
        r->sspeed = 1000, r->vspeed = 0, r->hmin = -400, r->radius = 50, r->up = 125, r->smax = -400;
        req = 0x44, r->fov = 80;
    } else {
        r->sspeed = r->vspeed = 500, r->hmin = -240, r->hmax = 50, r->radius = 50, r->up = 125;
        req = 0x3e, r->fov = 80;
    }
    if (h && h->post) h->post(h->ctx, req);
    /* the engine's loop: event 0x67 at pitch 0.4 (MG_03), 0x50 at 1 (MG_05), 0x56 at 0.8, from the queue's table
     * ([0x54515c] vtable +0: the sample and its volume x 0.01, 0x4bb28c); stopped only with the level's sounds */
    if (h && h->loop)
        r->engine = h->loop(h->ctx, level == 5 ? 0x67 : level == 10 ? 0x50 : 0x56,
                            level == 5 ? 0.4f : level == 10 ? 1.0f : 0.8f);   /* 0x3ecccccd, 0x3f4ccccd */
    r->height = r->hmin;
    double len = 0;
    for (int32_t i = 0; i < n - 1; i++) len = (float)(len + seg_len(path, n, i));
    r->length = (float)len;
    *time = (float)(len / r->speed);   /* +0xb84 */
    r->boost = 1;
}

void ride_hop(Ride *r, const MgHost *h)
{
    r->hop_state = 1, r->hop_t = 0;
    if (h->blend) h->blend(h->ctx, 0.2f);
    if (h->reset) h->reset(h->ctx);
    if (h->post) h->post(h->ctx, 0x48);
    if (h->sound) h->sound(h->ctx, 0x51);
}

/* 0x47f910: 1 - (1 - x)^2 */
static double ease(float x) { double u = 1.0 - x; return 1.0 - u * u; }

/* 0x47f7b0: the hop, in the time 1000 / speed up to 300 high, along 600 of the way on top, and down */
static void hop_tick(Ride *r, const MgHost *h, float dt)
{
    float T = (float)(1000.0 / r->speed);   /* 0x4bbe20 */
    switch (r->hop_state) {
    case 0: r->hop = 0; return;
    case 1:
        r->hop_t = (float)((double)dt + r->hop_t);
        if (!(r->hop_t < T)) {
            r->hop_state = 2, r->hop_t = 0, r->hop = 300;
            return;
        }
        break;
    case 2:
        r->hop = 300;
        r->hop_t = (float)((double)dt * r->speed + r->hop_t);
        if (r->hop_t < 600) return;   /* 0x4bedc0 */
        r->hop_state = 3, r->hop_t = T;
        if (h->post) h->post(h->ctx, 0x4a);
        return;
    case 3:
        r->hop_t = (float)((double)r->hop_t - dt);
        if (!(r->hop_t > 0)) {
            r->hop_state = 0, r->hop_t = 0;
            if (h->post) h->post(h->ctx, 0x4b);
            if (h->sound) h->sound(h->ctx, 0x52);
        }
        break;
    default: return;
    }
    r->hop = (float)(ease((float)(r->hop_t / T)) * 300.0);   /* 0x4bbe10 */
}

/* 0x47f430(a, b, t, out): a turned toward b by min(t x 1.5, 1) of the angle between them, about b x a; nearly the
 * same: the blend normalized */
static void turn_toward(const float a[3], const float b[3], float t, float out[3])
{
    float d = (float)((double)a[0] * b[0] + (double)b[2] * a[2] + (double)b[1] * a[1]);
    if (d > 0.9999f) {   /* 0x4bbdcc */
        double u = 1.0 - t;
        float v[3];
        for (int k = 0; k < 3; k++) v[k] = (float)(u * a[k] + (double)t * b[k]);
        double l = sqrt((double)v[2] * v[2] + (double)v[1] * v[1] + (double)v[0] * v[0]);
        if (!(l > 0)) {
            memcpy(out, v, sizeof v);
            return;
        }
        double inv = 1.0 / l;
        for (int k = 0; k < 3; k++) out[k] = (float)(inv * v[k]);
        return;
    }
    double ax, ay, az;
    if (d < -0.9999f) ax = 0, ay = 1, az = 0;   /* 0x4bbdc8 */
    else {
        ax = (double)b[1] * a[2] - (double)b[2] * a[1];
        ay = (float)((double)b[2] * a[0] - (double)b[0] * a[2]);
        az = (float)((double)b[0] * a[1] - (double)b[1] * a[0]);
    }
    double ang = atan2(sqrt(fabs(1.0 - (double)d * d)), d);
    float full = (float)ang;
    double turn = (double)full * t * 1.5;   /* 0x4bbdec */
    if (turn > full) turn = full;
    float half = (float)(turn * 0.5);
    float s = (float)sin(half), c = (float)cos(half);
    /* the quaternion (-s axis, c), its matrix with 2 / |q|^2 */
    float qx = (float)(-(ax * s)), qy = (float)(-((double)(float)ay * s)), qz = (float)(-((double)(float)az * s)),
          qw = c;
    double n2 = (double)qw * qw + (double)qz * qz + (double)qy * qy + (double)qx * qx;
    float k = n2 == 0 ? 1.0f : (float)(2.0 / n2);
    float xs = qx * k, ys = qy * k, zs = qz * k;
    float wx = qw * xs, wy = qw * ys, wz = qw * zs, xx = qx * xs, xy = qx * ys, xz = qx * zs, yy = qy * ys,
          yz = qy * zs, zz = qz * zs;
    float m[3][3] = {
        { 1 - (yy + zz), xy - wz, xz + wy },
        { xy + wz, 1 - (xx + zz), yz - wx },
        { xz - wy, yz + wx, 1 - (xx + yy) },
    };
    for (int i = 0; i < 3; i++)
        out[i] = (float)((double)m[i][0] * a[0] + (double)m[i][2] * a[2] + (double)m[i][1] * a[1]);
}

/* 0x45e1e0: a fork in state 1 holds her speed: from hers (+0x194) toward 400 over 1 s; one in state 2 at 400 */
static int forks_speed(const Forks *fk, float *out)
{
    for (int i = 0; i < fk->n; i++) {
        const Fork *f = &fk->f[i];
        if (f->state == 1) {
            float t = f->t > 1 ? 1 : f->t;
            *out = (float)((400.0 - f->speed_from) * t + f->speed_from);   /* 0x4bd478 */
            return 1;
        }
        if (f->state == 2) {
            *out = 400;
            return 1;
        }
    }
    return 0;
}

/* 0x45e150: in state 2 her side follows the fork's clock: t x 400 to the right one, t x -400 to the left */
static float forks_side(const Forks *fk)
{
    for (int i = 0; i < fk->n; i++) {
        const Fork *f = &fk->f[i];
        if (f->state == 2) return (float)((f->right ? 1.0 : -1.0) * f->t * 400.0);
    }
    return 0;
}

void ride_frame(Ride *r, Forks *fk, const MgHost *h, float dt, float *hold, float pos[3], float face[3],
                float scale[3], float *time, RideRing *ring)
{
    int lv = h->level, ma = mg_a(lv), m3 = lv == 5, m5 = lv == 10;
    float sc = m3 ? 0.2f : m5 ? 1.0f : 0.1f;   /* 0x3e4ccccd, 0x3dcccccd */
    scale[0] = scale[1] = scale[2] = sc;
    hop_tick(r, h, dt);
    float s = *hold > 0 ? 1.0f : r->boost;
    float forced_v = 0;
    int forced = forks_speed(fk, &forced_v);
    if (*hold > 0 && !forced) ring->alpha = 0;
    else {
        float fs = s < 1 ? 1 : s;
        if (h->set_fov) h->set_fov(h->ctx, (float)((double)fs * r->fov));
        float sp[2] = { 0, 0 };
        if (h->project && h->project(h->ctx, pos, sp)) {
            ring->x = (float)(sp[0] * 640.0);                 /* 0x4bbeac */
            ring->y = (float)(sp[1] * 480.0 - 50.0);          /* 0x4bbea8, 0x4bbdac */
        }
        ring->alpha = (float)(((double)s - 1.0) * 4.0);       /* 0x4bbe24 */
    }
    s = (float)((double)s * r->speed);
    r->wait = (float)((double)r->wait - dt);
    for (int i = 0; i < fk->n; i++) fk->f[i].speed_from = s;   /* 0x45e1b0 */
    if (forced) s = forced_v;
    /* 0x47e489: the engine's pitch, a + (s / speed - 1) x b (s / speed = 1 when the speed is not above 0): MG_03
     * 0.4, 0.6; MG_01 / MG_06 0.8, 1.6; else 1, 1.5 (0x4bd2bc, 0x4bd2c0, 0x4bd29c, 0x4bedbc, 0x4bbdec) */
    if (r->engine && h->pitch) {
        float q = r->speed > 0 ? (float)((double)s / r->speed) : 1.0f;
        double a = m3 ? 0.4f : ma ? 0.8f : 1.0f, b = m3 ? 0.6f : ma ? 1.6f : 1.5f;
        h->pitch(h->ctx, r->engine - 1, (float)(((double)q - 1.0) * b + a));
    }
    float step = (float)((double)s * dt);
    for (int k = 0; k < 3; k++) r->pt[k] = (float)((double)face[k] * step + r->pt[k]);
    float p1[3];
    int32_t seg = poly_nearest(r->path, r->npath, r->pt, p1, 0, -1, 1);
    for (int j = 0; j < 3; j++) {   /* the spans seg + j - 1 .. seg + j, 16 points each, into the curve +0xa7c */
        float P[4][3], out[16][3];
        for (int q = 0; q < 4; q++) {
            int32_t k = seg + j - 2 + q;
            if (k < 0) k = 0;
            if (k > r->npath - 1) k = r->npath - 1;
            memcpy(P[q], r->path[k], sizeof P[q]);
        }
        way_catmull((const float (*)[3])P, out, 16, 0, 1);
        memcpy(r->poly[j * 15], out, sizeof out);
    }
    float p2[3];
    int32_t idx = poly_nearest_xz((const float (*)[3])r->poly, RIDE_POLY, p1, p2, 0, -1);
    /* 0x47f9b0: the distance along the trajectory for the bar (the points before seg, and the part of seg) */
    {
        double sum = 0;
        for (int32_t i = 0; i < seg; i++) sum = (float)(sum + seg_len(r->path, r->npath, i));
        float next = (float)(sum + seg_len(r->path, r->npath, seg));
        const float *P = r->path[seg], *Q = r->path[seg + 1 < r->npath ? seg + 1 : seg];
        double a = sqrt(((double)P[2] - p1[2]) * ((double)P[2] - p1[2]) + ((double)P[1] - p1[1]) * ((double)P[1] - p1[1]) +
                        ((double)P[0] - p1[0]) * ((double)P[0] - p1[0]));
        float ex = (float)((double)P[0] - Q[0]), ey = (float)((double)P[1] - Q[1]), ez = (float)((double)P[2] - Q[2]);
        double b = sqrt((double)ez * ez + (double)ey * ey + (double)ex * ex);
        r->dist = (float)(b > 0 ? a / b * ((double)next - (float)sum) + (float)sum : (float)sum);
        r->drawn = 1;
    }
    memcpy(r->pt, p1, sizeof p1);
    float dir[3] = { 0, 0, 0 };
    int32_t k = idx;
    if (m5 && (k = idx + 30) > RIDE_POLY - 2) k = RIDE_POLY - 2;
    seg_vec((const float (*)[3])r->poly, RIDE_POLY, k, dir);
    normalize3(dir);
    r->turn = (float)((double)r->turn + dt);
    if (r->turn > 0) {   /* 0x47e755: the target is the output too, so only the first step turns */
        float old[3];
        memcpy(old, face, sizeof old);
        do {
            turn_toward(old, dir, 0.09f, dir);   /* 0x3db851ec */
            memcpy(old, dir, sizeof old);
            r->turn = (float)((double)r->turn - 0.002f);   /* 0x4bbdbc */
        } while (r->turn > 0);
    }
    face_set(face, dir);   /* 0x479b70 (the steering's other state is not kept here) */
    memcpy(pos, r->pt, sizeof r->pt);
    int vert = !m5;
    int up_held = 0, down_held = 0;
    *hold = (float)((double)*hold - dt);
    if (!(*hold > 0)) {
        *time = (float)((double)*time - dt);
        if (!(*time > 0)) *time = 0;
        int rheld = 0;
        if (!h->down(h->ctx, 0) && !(r->lt > 0)) {
            if (h->down(h->ctx, 1) || r->rt > 0) {
                r->rt = (float)((double)r->rt + dt);
                if (r->rt > r->ramp) r->rt = r->ramp;
                double v = h->value(h->ctx, 1);
                if (lv == 10) v = (float)(r->rt / r->ramp * v);
                r->side = (float)(v * r->sspeed * dt + r->side);
                if (-r->smax < r->side) r->side = -r->smax;
                if (h->down(h->ctx, 1)) rheld = 1;
            }
            goto decay_l;
        }
        r->lt = (float)((double)r->lt + dt);
        if (r->lt > r->ramp) r->lt = r->ramp;
        {
            double v = h->value(h->ctx, 0);
            if (lv == 10) v = (float)(r->lt / r->ramp * v);
            r->side = (float)(r->side - (-(v * r->sspeed * dt)));
            if (r->side < r->smax) r->side = r->smax;
        }
        if (h->down(h->ctx, 0)) goto decay_r;
    decay_l:
        r->lt = (float)((double)r->lt - (double)dt * 2);
        if (r->lt < 0) r->lt = 0;
        if (rheld) goto vertical;
    decay_r:
        r->rt = (float)((double)r->rt - (double)dt * 2);
        if (r->rt < 0) r->rt = 0;
    vertical:
        if (vert) {
            if (!h->down(h->ctx, 2) && !(r->ut > 0)) {
                if (h->down(h->ctx, 3) || r->dn > 0) {
                    r->dn = (float)((double)r->dn + dt);
                    if (r->dn > r->vramp) r->dn = r->vramp;
                    r->height = (float)(r->height - (double)h->value(h->ctx, 3) * r->vspeed * dt);
                    if (r->height < r->hmin) r->height = r->hmin;
                    if (h->down(h->ctx, 3)) down_held = 1;
                }
            } else {
                r->ut = (float)((double)r->ut + dt);
                if (r->ut > r->vramp) r->ut = r->vramp;
                r->height = (float)(r->height - (double)h->value(h->ctx, 2) * r->vspeed * dt);
                if (r->height > r->hmax) r->height = r->hmax;
                if (h->down(h->ctx, 2)) up_held = 1;
            }
        }
        if (h->down(h->ctx, 6) && !forced) {   /* the boost */
            r->boost = (float)((double)dt * 0.2 + r->boost);   /* 0x4bbde4 */
            if (r->boost > 1.25f) r->boost = 1.25f;
            if (r->boost < 1.25f && ma && (float)((double)h->clock - r->snd_up) > 1.5f) {
                r->snd_up = h->clock;
                if (h->sound) h->sound(h->ctx, 0x53);
            }
        } else {
            r->boost = (float)(r->boost - (double)dt * (h->down(h->ctx, 5) ? 0.5 : 0.15f));   /* 0x4bbd50, 0x4bb284 */
            if (r->boost < 1) r->boost = 1;
            if (r->boost > 1 && ma && (float)((double)h->clock - r->snd_down) > 1.5f) {
                r->snd_down = h->clock;
                if (h->sound) h->sound(h->ctx, 0x54);
            }
        }
        if (up_held) goto decay_dn;
    }
    r->ut = (float)((double)r->ut - (double)dt * 2);
    if (r->ut < 0) r->ut = 0;
decay_dn:
    if (!down_held) {
        r->dn = (float)((double)r->dn - (double)dt * 2);
        if (r->dn < 0) r->dn = 0;
    }
    /* her offset: across the curve by the side (and a fork's), up by the height and the hop */
    float off = (float)((double)r->side + forks_side(fk));
    float px = (float)(0.0 - dir[2]), pz = (float)((double)dir[0] - 0.0), py = 0;
    {
        double l = sqrt((double)px * px + (double)pz * pz);
        if (l > 0) {
            double inv = 1.0 / l;
            px = (float)(px * inv), pz = (float)(pz * inv);
        }
    }
    pos[0] = (float)((double)px * off + pos[0]);
    pos[1] = (float)((double)py * off + pos[1]);
    pos[2] = (float)((double)pz * off + pos[2]);
    pos[1] = (float)((double)(float)((double)r->height + r->hop) + pos[1]);
    /* 0x453670 (her matrix from her facing), 0x4537c0, 0x479700 (her volumes) and 0x452f70 run in the viewer's
     * own code; the crash: */
    float c[3];
    for (int q = 0; q < 3; q++) c[q] = (float)((double)pos[q] + r->probe[q]);
    int hit = h->wall ? h->wall(h->ctx, c, r->radius, r->up) : 0;
    if (hit && !(r->wait > 0) && s > 10 && !(r->hop > 0)) {   /* 0x4bb238 */
        if (h->crash) h->crash(h->ctx);
        r->boost = 1, r->wait = 1;
        if (m3) {
            if (h->post) h->post(h->ctx, 0x3d);
            if (h->sound) h->sound(h->ctx, 0x42 + h->rnd(h->ctx, 6));
        } else if (ma) {
            if (h->post) h->post(h->ctx, 0x43);
            if (h->sound) h->sound(h->ctx, 0x55);
        } else {
            if (h->shake) h->shake(h->ctx);
            if (h->reset) h->reset(h->ctx);
            if (h->post) h->post(h->ctx, 0x47);
            /* 0x47f01e: what was hit, by its nodes' flags (0x4353f0(out, mask, 2) on [0x4ec204]'s object): 2 sample
             * 2, 4 sample 3 or 4, 8 sample 2 at 0.6, each after sound 0x42 + rand() % 6; nothing, sample 10 */
            int k = 10;
            float vol = 1;
            if (h->hit && h->hit(h->ctx, 2)) k = 2;
            else if (h->hit && h->hit(h->ctx, 4)) k = 4;
            else if (h->hit && h->hit(h->ctx, 8)) k = 8;
            if (k != 10) {
                int32_t snd = 0x42 + h->rnd(h->ctx, 6);
                if (h->sound) h->sound(h->ctx, snd);
                if (k == 4) k = h->rnd(h->ctx, 2) + 3;
                else if (k == 8) k = 2, vol = 0.6f;   /* 0x3f19999a */
            }
            if (h->play && h->sample) h->play(h->ctx, h->sample(h->ctx, k), vol, 1);
        }
    } else if (h->pressed(h->ctx, 0) && !(r->hop > 0) && !(*hold > 0)) {
        if (!m5) h->post(h->ctx, 0x3a);
        else if (!(r->side_t > 0)) h->post(h->ctx, 0x46);
    } else if (h->pressed(h->ctx, 1) && !(r->hop > 0) && !(*hold > 0)) {
        if (!m5) h->post(h->ctx, 0x39);
        else if (!(r->side_t > 0)) h->post(h->ctx, 0x45);
    } else if (up_held && !(*hold > 0)) h->post(h->ctx, 0x3b);
    else if (down_held && !(*hold > 0)) h->post(h->ctx, 0x3c);
    else if (r->speed < 10 && m5) h->post(h->ctx, 0x4c);
    else h->post(h->ctx, 0x38);
    memcpy(r->fx_pt, r->pt, sizeof r->fx_pt);   /* 0x47f29b: [0x559ac0], [0x559aa0] */
    memcpy(r->fx_dir, dir, sizeof r->fx_dir);
    if (ma && h->wake) {   /* 0x47f2da: the wake's particles along her new facing x the speed */
        float v[3];
        for (int q = 0; q < 3; q++) v[q] = (float)((double)dir[q] * s);
        h->wake(h->ctx, v);
    }
    if (r->side_t > 0) r->side_t = (float)((double)r->side_t - dt);
    if ((h->pressed(h->ctx, 0) || h->pressed(h->ctx, 1)) && !(r->side_t > 0) && r->hop_state == 0 && !(*hold > 0)) {
        if (m5) {
            int32_t k = h->rnd(h->ctx, 4) + 11;   /* 0x4711e0(k), played whatever it gives */
            if (h->sample && h->play) h->play(h->ctx, h->sample(h->ctx, k), 1, 1);
            r->side_t = (float)((double)r->side_t + 0.1f);   /* 0x4bb240 */
            return;
        } else if (ma) {
            int32_t k = h->rnd(h->ctx, 4) + 15;   /* played only when 0x4711e0 finds it */
            int32_t s = h->sample ? h->sample(h->ctx, k) : -1;
            if (s >= 0 && h->play) h->play(h->ctx, s, 1, 1);
            r->side_t = (float)((double)r->side_t + 1.5);   /* 0x4bbdec */
        }
    }
}

void fork_add(Forks *fk, uint32_t slot)
{
    if (fk->n >= FORK_MAX) return;
    Fork *f = &fk->f[fk->n++];
    memset(f, 0, sizeof *f);
    f->slot = slot, f->right = 1, f->fade = -1;   /* 0x45dad0 */
}

static Fork *fork_of(Forks *fk, uint32_t slot)
{
    for (int i = 0; i < fk->n; i++)
        if (fk->f[i].slot == slot) return &fk->f[i];
    return NULL;
}

int fork_msg(Forks *fk, uint32_t slot, uint32_t id, const uint32_t *args, uint32_t nargs, float *hold)
{
    Fork *f = fork_of(fk, slot);
    if (!f) return 0;
    switch (id) {
    case 395:   /* 0x45de40 */
        f->state = 1, f->t = 0, f->blink_t = 0, f->blink = 0;
        return 1;
    case 396:   /* the branches, then 0x45e0c0: state 2, the camera held where the eye is (0x40ca00 at the fork's +0x170
                 * = the eye 0x55a118, rising by +0x17c = 0) and her hold 3 s, forced (0x454b30 -> 0x4541d0(3, 1)):
                 * her time stands */
        if (nargs < 3) return 0;
        f->branch[0] = args[1] & 0xffffff, f->branch[1] = args[2] & 0xffffff;
        if (f->state == 1) {
            f->state = 2, f->t = 0;
            fk->cam_hold = 1;
            if (hold) *hold = 3;
        }
        return 1;
    case 397:   /* 0x4282c0: the picture */
        if (nargs < 2) return 0;
        f->img = args[1];
        return 1;
    }
    return 0;
}

/* 0x45de60's position: from -200 down to 150 in the first 0.5 s of state 1, back up in state 2's */
static void fork_overlay(Fork *f)
{
    f->overlay = 0;
    float y = 150;
    if (f->state == 1) {
        if (f->t < 0.5f) y = (float)((double)f->t * 700.0 - 200.0);   /* 0x4bd6e4 */
    } else if (f->state == 2) {
        if (!(f->t < 0.5f)) return;
        y = (float)((1.0 - ((double)f->t + f->t)) * 350.0 - 200.0);   /* 0x4bc4d8 */
    }
    f->overlay = 1, f->overlay_y = y;
}

void fork_tick(Forks *fk, Ride *r, float dt, const float *(*branch_pos)(void *ctx, uint32_t slot), void *ctx)
{
    for (int i = 0; i < fk->n; i++) {
        Fork *f = &fk->f[i];
        f->fade = -1, f->overlay = 0;
        switch (f->state) {
        case 1:
            f->t = (float)((double)dt + f->t);
            f->right = r && r->side > 0;   /* 0x47f930 */
            f->blink_t = (float)((double)dt + f->blink_t);
            if (!(f->blink_t < 0.2f)) {
                f->blink = !f->blink;
                f->blink_t = (float)((double)f->blink_t - 0.2f);
            }
            fork_overlay(f);
            break;
        case 2:
            fork_overlay(f);
            f->t = (float)((double)dt + f->t);
            if (f->t > 2) {   /* her point at the branch (0x47f950), her offsets and boost reset (0x47f980) */
                const float *p = branch_pos ? branch_pos(ctx, f->branch[f->right ? 1 : 0]) : NULL;
                if (r && p) memcpy(r->pt, p, sizeof r->pt);
                if (r) r->side = 0, r->height = r->hmin, r->boost = 1;
                f->state = 3, f->t = 0;
                f->fade = 1;
                fk->cam_circle = 1;   /* 0x40c800(cam, her slot 16 vector, minus her facing, 1) */
            } else if (f->t > 1)
                f->fade = (float)(1.0 - (2.0 - f->t));
            break;
        case 3:
            f->t = (float)((double)dt + f->t);
            if (!(f->t < 1)) f->state = 4;
            else f->fade = (float)(1.0 - f->t);
            break;
        }
    }
}
