/* npc.c - the NPCs of types 100 and 101 along their NpcPaths (npc.h, docs/NPC.md). The original's x87 runs at
 * 24-bit precision (control word 0x007f, Direct3D's; docs/PLAYER_MOVE.md §8.5), so every operation rounds to a float:
 * the arithmetic here is in float, in the original's order. fsin, fcos and fpatan are not rounded by the precision
 * control: their results stay double until the operation or store that follows.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "crtrand.h"
#include "npc.h"
#include "way.h"

#define PI_F 3.14159274f        /* 0x4bbddc */
#define TWO_PI_F 6.28318548f    /* 0x4bbde0 */
#define HALF_PI_F 1.57079637f   /* 0x4bc400 */

/* the end of 0x447450 / 0x4474e0: r = 2pi - (fpatan + pi + pi/2), 0 when r - 1 == r, else wrapped into [0, 2pi]. The
 * first sum rounds fpatan's full result */
static float heading_wrap(double at)
{
    float r = (float)(at + PI_F);
    r = TWO_PI_F - (r + HALF_PI_F);
    if (r - 1.0f == r) return 0;   /* 0x4bb250 */
    while (r > TWO_PI_F) r -= TWO_PI_F;
    while (r < 0) r += TWO_PI_F;
    return r;
}

float npc_heading(const float a[3], const float b[3])
{
    float dx = b[0] - a[0], dz = b[2] - a[2];
    return heading_wrap(atan2(dx, dz));
}

float npc_heading_of(const float v[3])
{
    return heading_wrap(atan2(v[0], v[2]));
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

/* 0x480b80(angle, snap) */
static void turn_to(NpcTurn *t, float angle, int snap)
{
    if (snap) {
        t->a_vel = 0;
        t->a_to = t->a = t->b = angle;
        t->b_vel = 0;
        return;
    }
    t->a_to = angle;
    t->b_to = angle;
    t->a_vel = t->b_vel = turn_sign(t->a, angle) * t->rate;
}

/* the wraps of 0x480c00: at most five turns each way, with the original's ends (2pi after a fifth turn up, 0 after a
 * fifth turn down) */
static void wrap_angle(float *a)
{
    int k = 5;
    if (*a < 0) {
        for (;;) {
            int was = k--;
            if (!was) break;
            *a = *a + TWO_PI_F;
            if (!(*a < 0)) break;
        }
        if (k == 0) *a = (float)TWO_PI_F;
    }
    if (*a > TWO_PI_F) {
        k = 5;
        for (;;) {
            int was = k--;
            if (!was) break;
            *a = *a - TWO_PI_F;
            if (!(*a > TWO_PI_F)) break;
        }
        if (k == 0) *a = 0;
    }
}

static void turn_one(float *a, float a_to, float *vel, float dt)
{
    if (*vel == 0) return;
    float step = dt * *vel;
    float rem = turn_dist(*a, a_to);
    if (!(fabsf(step) < rem)) {
        *a = a_to;
        *vel = 0;
        return;
    }
    *a = step + *a;
    wrap_angle(a);
}

/* 0x480c00(dt): both angles toward their targets (the third value, +0x20 toward +0x24, is not used here) */
static void turn_tick(NpcTurn *t, float dt)
{
    turn_one(&t->a, t->a_to, &t->a_vel, dt);
    turn_one(&t->b, t->b_to, &t->b_vel, dt);
}

void npc_lift(Npc *n, NpcFloor floor, void *user)
{
    float k = 25.0f * 0.5f;   /* +0x1a8 x 0x4bbd50 */
    float p[3] = { n->pos[0], k + n->pos[1], n->pos[2] };
    for (int tries = 0; tries < 4096; tries++) {
        float dist = 0;
        int type = floor(user, p, &dist);
        if (type < 0) return;   /* the host has no floor data */
        float v = p[1] - dist;
        if (type == 2) {
            n->pos[1] = v + n->height;
            return;
        }
        p[1] = v - 1.0f;   /* 0x4bb250 */   /* below the instance's floor (or a step down without one): only the world's counts */
    }
}

void npc_init(Npc *n, const float pos[3], const float rot[3][3], NpcFloor floor, void *user)
{
    memset(n, 0, sizeof *n);
    memcpy(n->pos, pos, sizeof n->pos);
    n->speed_max = 180;     /* 0x480e50: +0x1c8 */
    n->height = 70;         /* +0x1d8 */
    n->turn_rate = 6.28f;   /* +0x1d0 (0x40c8f5c3) */
    n->path = -1;
    n->req = 0;
    /* 0x463690: slot 49 puts it at its height above the floor, then the position and second axis are kept */
    npc_lift(n, floor, user);
    memcpy(n->home, n->pos, sizeof n->home);
    memcpy(n->face0, rot[1], sizeof n->face0);
    crt_rand();   /* 0x420010: +0x2b4 = 1 + 0.15 x (0.5 - rand() / 32767) x 2 */
    crt_rand();   /* 0x462325 (0x41fff0): +0x364 = (rand() / 32767 + 1) x 2, which nothing reads */
    /* 0x462346: the chatter 0x463090(self, +0x2fb) -> 0x463140: none left, timer 0 (so it speaks at its first step) */
    n->chat_left = 0;
    n->chat_timer = 0;
    for (int k = 0; k < 5; k++) n->list[k] = -1;   /* 0x4622e1: +0x344 = +0x348 = 0 */
    n->mesh = -1;           /* 0x4622a1: +0x300 = 0 */
    n->spread = 100.0f;     /* 0x462297: +0x310 (0x42c80000) */
    npc_reset(n, floor, user);   /* SetTypeInstance runs slot 2 after slot 1 */
}

float npc_speed(const Npc *n)
{
    return n->twister && n->hit ? n->slow : n->speed_max;
}

void npc_init_twister(Npc *n, const float pos[3], const float rot[3][3], NpcFloor floor, void *user)
{
    memset(n, 0, sizeof *n);
    memcpy(n->pos, pos, sizeof n->pos);
    n->speed_max = 180;     /* 0x480e50 */
    n->height = 70;
    n->turn_rate = 6.28f;
    n->path = -1;
    npc_lift(n, floor, user);                     /* 0x463690: slot 49 */
    memcpy(n->face0, rot[1], sizeof n->face0);
    crt_rand();                                   /* 0x420010: +0x2b4 */
    memcpy(n->home, pos, sizeof n->home);         /* 0x4631f4: the point before 0x463690 */
    n->twister = 1;
    n->radius = 200.0f;                           /* +0x1b0 (0x43480000) */
    n->fx_h = 2000.0f, n->fx_r = 200.0f, n->fx_c = 1000.0f;   /* +0x428, +0x420, +0x424 */
    for (int k = 0; k < 5; k++) n->list[k] = -1;
    n->mesh = -1;
    npc_reset_twister(n, floor, user);            /* SetTypeInstance's slot 2 */
}

int npc_reset_twister(Npc *n, NpcFloor floor, void *user)
{
    npc_reset(n, floor, user);   /* 0x463730 */
    n->hit = 0;                  /* +0x418 */
    n->kill = 2;                 /* +0x41c */
    if (!n->back) {              /* 0x4638f0 */
        n->hidden = 1;
        return 0;
    }
    memcpy(n->pos, n->home, sizeof n->pos);   /* 0x4632e8 */
    n->hidden = 0;               /* 0x463910 */
    return 1;
}

void npc_reset(Npc *n, NpcFloor floor, void *user)
{
    /* the reset 0x462360 -> 0x463730: back home, facing face0 (0x480a50: snapped, turning at +0x1d0), and lifted
     * again (slot 49, with the height the messages have set by then); then shown (0x463910). The follower and its
     * path are left as they are */
    memcpy(n->pos, n->home, sizeof n->pos);
    n->bfly = 0;   /* 0x46238d (type 102's 0x4632b0 too): the butterfly mode ends */
    n->turn.rate = n->turn_rate;
    turn_to(&n->turn, npc_heading_of(n->face0), 1);
    npc_lift(n, floor, user);
}

int npc_loop_start(Npc *n)
{
    /* 0x46260b: already on, or flying at height 0 (fcomp 0x4bb23c), asks nothing; else +0x35c = 1 and, when the
     * class word's sub-kind is not 0x80, 0x456200(0x34, self) */
    if (n->loop_on || (n->flying && n->height == 0.0f)) return 0;
    n->loop_on = 1;
    return 1;
}

int32_t npc_chatter(Npc *n, float dt)
{
    /* 0x4630b0: the timer runs down; at or below 0 a burst of 1 to 3 sounds 0.5 s apart starts, then 2 to 4 s */
    n->chat_timer = n->chat_timer - dt;
    if (n->chat_timer > 0.0f) return -1;
    if (n->chat_left <= 0) {
        float r = (float)(int32_t)crt_rand() / 32767.0f;    /* 0x41fff0, 0x4ca688 */
        n->chat_timer = (r + 1.0f) + (r + 1.0f);            /* fadd 1.0, fadd st0 */
        n->chat_left = (int32_t)(crt_rand() % 3);           /* 0x41ffc0(3) */
    } else {
        n->chat_timer = 0.5f;
        n->chat_left--;
    }
    if (n->chat_bird) return 0x35 + (int32_t)(crt_rand() % 4);   /* 53..56 */
    return 0x39 + (int32_t)(crt_rand() % 3);                     /* 57..59 */
}

int npc_msg(Npc *n, uint32_t sub, int32_t v)
{
    switch (sub) {
    case 41: n->height = (float)v; return 1;          /* 0x46275a */
    case 42: n->speed_max = (float)v; return 1;       /* 0x46276a */
    case 43: n->flying = v == 1; return 1;            /* 0x46277a */
    case 47: n->hide_end = v == 1; return 1;          /* 0x462846 */
    case 48: n->volumes = v == 1; return 1;           /* 0x46285c */
    case 49: n->keep_face = v == 1; return 1;         /* 0x462872 */
    }
    return 0;
}

void npc_list_add(Npc *n, int32_t obj)
{
    if (n->nlist < 5) n->list[n->nlist] = obj;   /* 0x4628a4 */
    n->nlist++;
}

void npc_set_path(Npc *n, int32_t slot, const float (*pt)[3], int32_t npt, const NpcPoint *rec)
{
    /* 0x481320: "A path for an Npc must have at least 2 vertex" */
    if (!pt || npt < 2) return;
    n->path = slot;
    n->pt = pt;
    n->npt = npt;
    n->rec = rec;
    memcpy(n->pos, pt[0], sizeof n->pos);
    n->i = 1;
    turn_to(&n->turn, npc_heading(pt[0], pt[1]), 1);
    n->wait = 0;
    n->looped = 0;
    /* 0x480570 */
    n->j = 1;
    n->speed = npc_speed(n);   /* 0x480590: slot 58 */
    n->on_path = 1;
}

/* 0x480450(s): the ten samples of the span from point s to s + 1 (0x4aa1d0, t 0 .. 1), the trajectory taken as closed */
static void span(const Npc *n, int32_t s, float out[10][3])
{
    int32_t m = n->npt;
    float P[4][3];
    memcpy(P[0], n->pt[s > 0 ? s - 1 : m - 1], sizeof P[0]);
    memcpy(P[1], n->pt[s], sizeof P[1]);
    if (s >= m - 1) {
        memcpy(P[2], n->pt[0], sizeof P[2]);
        memcpy(P[3], n->pt[1], sizeof P[3]);
    } else {
        memcpy(P[2], n->pt[s + 1], sizeof P[2]);
        memcpy(P[3], n->pt[s == m - 2 ? 0 : s + 2], sizeof P[3]);
    }
    way_catmull((const float (*)[3])P, out, 10, 0, 1);
}

/* 0x4805a0, the follower's step */
static void follow(Npc *n, float dt, NpcCarry carry, void *user)
{
    if (n->wait > 0) {
        n->wait = n->wait - dt;
        return;
    }
    float s = npc_speed(n);   /* 0x4805e7: slot 58 */
    float pos[3];
    memcpy(pos, n->pos, sizeof pos);
    const NpcPoint *r = n->rec ? &n->rec[n->i] : NULL;
    if (r && r->kind > 0 && r->kind <= 4) {   /* a stop ahead: slow down within 30 */
        float d3[3];
        for (int k = 0; k < 3; k++) d3[k] = n->pt[n->i][k] - pos[k];
        float q = d3[2] * d3[2];
        if (!n->flying) q = q + d3[1] * d3[1];
        float d = sqrtf(q + d3[0] * d3[0]);
        if (d < 30.0f) {   /* 0x4bd470 */
            s = d * s * 0.0333333351f;   /* 0x4bede8 */
            if (s < 20.0f) s = 20.0f;    /* 0x4bbdf4 */
        }
    }
    float most = dt * 700.0f + n->speed;   /* 0x4bd6e4 */
    if (s > most) s = most;
    n->speed = s;
    float dist = s * dt;
    float D[3] = { (float)cos(n->turn.a), 0, (float)sin(n->turn.a) };   /* 0x480aa0 */
    if (dist > 0) {
        int32_t have = -1;
        float sp[10][3];
        for (;;) {
            if (have != n->i) {
                have = n->i;
                span(n, n->i - 1 >= 0 ? n->i - 1 : n->npt - 1, sp);
            }
            const float *tg = sp[n->j];
            for (int k = 0; k < 3; k++) D[k] = tg[k] - pos[k];
            if (n->flying) D[1] = 0;
            float d = sqrtf((D[2] * D[2] + D[0] * D[0]) + D[1] * D[1]);
            if (d > 0) {
                float inv = 1.0f / d;
                for (int k = 0; k < 3; k++) D[k] = inv * D[k];
            }
            if (!(d <= dist)) {   /* short of the sample */
                for (int k = 0; k < 3; k++) pos[k] = D[k] * dist + pos[k];
                break;
            }
            memcpy(pos, tg, sizeof pos);
            if (++n->j >= 10) {
                const NpcPoint *e = n->rec ? &n->rec[n->i] : NULL;
                if (e && e->kind >= 1 && e->kind <= 4) n->wait = e->value;   /* 0x480882 */
                /* kind 7 (0x480897): slot 61 0x463030; kind 8 (0x48088a): slot 60 0x462ff0 */
                if (e && (e->kind == 7 || e->kind == 8)) {
                    int32_t ob = n->list_i >= 0 && n->list_i < 5 ? n->list[n->list_i] : -1;
                    if (ob >= 0) {
                        if (carry) carry(user, ob, e->kind == 8);
                        if (e->kind == 8 && ++n->list_i >= n->nlist) n->list_i = 0;   /* 0x463015 */
                    }
                }
                n->j = 1;
                if (++n->i > n->npt - 1) {
                    n->i = 0;
                    n->looped = 1;
                } else
                    n->looped = 0;
            }
            dist = dist - d;
            if (!(dist > 0)) break;
        }
    }
    memcpy(n->pos, pos, sizeof n->pos);
    float look[3];
    for (int k = 0; k < 3; k++) look[k] = D[k] * 100.0f + pos[k];   /* 0x4bb258 */
    turn_to(&n->turn, npc_heading(n->pos, look), 0);   /* 0x4810a0 -> 0x480bd0 */
    turn_tick(&n->turn, dt);
}

int npc_step(Npc *n, float dt, NpcFloor floor, NpcCarry carry, void *user)
{
    if (n->on_path) follow(n, dt, carry, user);    /* 0x463ae0: +0x2d4's slot 1 */
    n->req = npc_request(n);          /* slot 51 */
    if (n->keep_face) {               /* 0x4624eb: facing away from face0, snapped */
        float to[3];
        for (int k = 0; k < 3; k++) to[k] = n->pos[k] - n->face0[k] * 100.0f;   /* 0x4bb258 */
        turn_to(&n->turn, npc_heading(n->pos, to), 1);
    }
    if (n->hide_end && n->on_path && n->looped) return 1;   /* 0x462547 */
    if (n->flying) npc_lift(n, floor, user);                /* 0x46256a: slot 49 */
    return 0;
}

void npc_axes(const Npc *n, float rot[3][3])
{
    float c = (float)cos(n->turn.b), s = (float)sin(n->turn.b);   /* 0x480af0 */
    float f[3] = { -c, 0, -s };
    /* 0x4103d0: f x up, its products as they come (the zeros' signs: y is -0 when f.z < 0 and f.x >= 0) */
    rot[0][0] = f[1] * 0.0f - f[2] * 1.0f;
    rot[0][1] = f[2] * 0.0f - f[0] * 0.0f;
    rot[0][2] = f[0] * 1.0f - f[1] * 0.0f;
    memcpy(rot[1], f, sizeof rot[1]);
    rot[2][0] = 0, rot[2][1] = 1, rot[2][2] = 0;
}

int32_t npc_request(const Npc *n)
{
    if (!n->flying) return 0;
    if (n->height != 0) return 0;
    return n->wait > 0 ? 2 : 1;   /* 0x4809b0 on the follower: 1 unless waiting */
}
