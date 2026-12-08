/* swarm.c - type 320, the swarm of birds or bats she has to catch (ROADMAP Phase 5, docs/TOOLS.md §6). See swarm.h.
 * The x87 sequences are kept as double arithmetic with float stores where the original stores (fstp dword).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "swarm.h"

#include <math.h>
#include <string.h>

#include "crtrand.h"

#define PI_F    3.1415927410125732    /* 0x4bbddc */
#define HPI_F   1.5707963705062866    /* 0x4bc400 */
#define TWOPI_F 6.2831854820251465    /* 0x4bbde0 */

static double rnd(void) { return (double)(int32_t)crt_rand() / 32767.0; }   /* 0x41fff0: fild, fdiv 0x4ca688 */
static int32_t rnd_mod(int32_t n) { return (int32_t)crt_rand() % n; }        /* 0x41ffc0(n) */

/* the wrap the angle helpers end with (0x447489..0x4474d0): 0 for a value too large to step, else into [0, 2 pi] */
static double wrap(double a)
{
    if (a - 1.0 == a) return 0;
    if (a > TWOPI_F)
        do a -= TWOPI_F; while (a > TWOPI_F);
    if (a < 0)
        do a += TWOPI_F; while (a < 0);
    return a;
}

/* 0x4474e0(v): the yaw of a heading, 2 pi - (atan2(x, z) + pi + pi / 2), so that (cos a, sin a) is (x, z) */
static double yaw_of(double x, double z) { return wrap(TWOPI_F - ((atan2(x, z) + PI_F) + HPI_F)); }

/* 0x447400(a, b): the angle between, at most pi; the plain difference is stored as a float, the wrapped one not */
static double angle_gap(double a, double b)
{
    double hi = a > b ? a : b, lo = a > b ? b : a;
    float d = (float)(hi - lo);
    if (!(d > PI_F)) return d;
    return TWOPI_F - hi + lo;
}

/* 0x4473c0(a, b): the way from a to b, the shorter one */
static double angle_way(double a, double b)
{
    double d = b - a;
    if (fabs(d) < PI_F) return d > 0 ? 1.0 : -1.0;
    return d < 0 ? 1.0 : -1.0;
}

/* 0x447560(a, b, k): a turned toward b by k of the gap */
static double turn_to(double a, double b, float k)
{
    float gap = (float)angle_gap(a, b);   /* fstp into b's argument */
    return wrap(angle_way(a, b) * gap * k + a);
}

/* 0x4630b0: the calls. When the clock runs out: a new burst of rand() % 3 calls 2..4 s away, or the next call of
 * the burst in 0.5 s; each sounds 0x35 + rand() % 4 for a bird, 0x39 + rand() % 3 for a bat, at the object */
static void chatter(SwarmObj *e, const SwarmHost *h, float dt)
{
    e->chat_t = (float)((double)e->chat_t - dt);
    if (e->chat_t > 0) return;
    if (e->chat_n <= 0) {
        e->chat_t = (float)((rnd() + 1.0) * 2.0);
        e->chat_n = rnd_mod(3);
    } else {
        e->chat_t = 0.5f;
        e->chat_n--;
    }
    if (e->bird) h->sound(h->ctx, 0x35 + rnd_mod(4), e->obj);
    else h->sound(h->ctx, 0x39 + rnd_mod(3), e->obj);
}

void swarm_reset(Swarm *s) { memset(s, 0, sizeof *s); }

void swarm_make(Swarm *s)
{
    memset(s, 0, sizeof *s);   /* the ctor: the 10 call clocks 0x463070 (count and time 0, kind 1) */
    for (int i = 0; i < SWARM_MAX; i++) s->e[i].bird = 1;
    s->alive = 1;
}

void swarm_add(Swarm *s, int32_t obj, int bird)
{
    if (s->n >= SWARM_MAX) return;   /* the original writes past its 10 entries; no level lists more than 5 */
    SwarmObj *e = &s->e[s->n++];
    e->obj = obj;
    e->bird = (uint8_t)(bird != 0);   /* +0x1a0 */
}

void swarm_start(Swarm *s, const SwarmHost *h, int32_t n, float clock)
{
    const float *f = h->feet(h->ctx);
    float feet[3] = { f[0], f[1], f[2] };
    for (int i = 0; i < s->n; i++) {
        SwarmObj *e = &s->e[i];
        e->retarget = 0;
        float x = (float)((rnd() * 2000.0f + feet[0]) - 1000.0f);   /* 0x45d47e */
        float y = (float)((rnd() * 300.0f + feet[1]) + 700.0f);
        float z = (float)((rnd() * 2000.0f + feet[2]) - 1000.0f);
        const float p[3] = { x, y, z };
        h->set(h->ctx, e->obj, p);
        e->dir[0] = (float)(rnd() * 2.0 - 1.0);   /* 0x45d4db */
        e->dir[1] = 0;
        e->dir[2] = (float)(rnd() * 2.0 - 1.0);
        double len = sqrt(((double)e->dir[2] * e->dir[2] + (double)e->dir[1] * e->dir[1]) +
                          (double)e->dir[0] * e->dir[0]);
        if (len > 0) {
            double k = 1.0 / len;
            for (int c = 0; c < 3; c++) e->dir[c] = (float)(k * e->dir[c]);
        }
        h->fly(h->ctx, e->obj);      /* 0x435d70(obj, 2, 1000, 1000, 1000, 1000) */
        h->attach(h->ctx, e->obj);   /* 0x413a50(0) */
        e->chat_n = 0, e->chat_t = 0;   /* 0x463090(obj, kind) -> 0x463140 */
        e->wings = (float)(rnd() * 0.999f + 0.001f);   /* 0x45d586 */
    }
    s->state = 1;
    s->hurt_t = 1.0f;
    s->left = n;
    s->state_t = 2.0f;
    s->blink_t = 0.2f;
    s->blink = 0;
    s->started = s->caught = clock;
}

void swarm_dismiss(Swarm *s)
{
    if (s->state != 2) return;
    s->state = 3;
    for (int i = 0; i < s->n; i++) {
        SwarmObj *e = &s->e[i];
        e->retarget = 7.0f;
        e->off[0] = (float)(rnd() * 2000.0f - 1000.0f);
        e->off[1] = (float)(rnd() * 300.0f + 700.0f);
        e->off[2] = (float)(rnd() * 2000.0f - 1000.0f);
    }
    s->state_t = 3.0f;
}

void swarm_stop(Swarm *s, const SwarmHost *h)
{
    s->state = 0;
    for (int i = 0; i < s->n; i++) {
        h->detach(h->ctx, s->e[i].obj);
        h->sound_stop(h->ctx, 0x34, s->e[i].obj);
    }
}

void swarm_caught(Swarm *s, const SwarmHost *h, float clock)
{
    s->left--;
    s->caught = clock;
    if (s->left > 0) return;
    h->catch_mode(h->ctx, 0);
    swarm_dismiss(s);
}

/* 0x45d610: every object toward her feet plus its offset */
static void steer(Swarm *s, const SwarmHost *h, float dt)
{
    const float *f = h->feet(h->ctx);
    float feet[3] = { f[0], f[1], f[2] };
    for (int i = 0; i < s->n; i++) {
        SwarmObj *e = &s->e[i];
        chatter(e, h, dt);
        if (e->wings > 0) {   /* 0x45d680 */
            e->wings = (float)((double)e->wings - dt);
            if (!(e->wings > 0)) h->sound(h->ctx, 0x34, e->obj);
        }
        e->retarget = (float)((double)e->retarget - dt);
        if (!(e->retarget > 0)) {   /* 0x45d6d1: a new place near her */
            float x = (float)(rnd() * 400.0f - 200.0f);
            float y = (float)(rnd() * 195.0f + 5.0f);
            e->off[0] = x, e->off[1] = y;
            e->off[2] = (float)(rnd() * 400.0f - 200.0f);
            e->retarget = (float)((rnd() * 0.7f + e->retarget) + 0.3f);
        }
        float t[3];
        for (int c = 0; c < 3; c++) t[c] = (float)((double)feet[c] + e->off[c]);
        float p[3];
        if (!h->get(h->ctx, e->obj, p)) continue;
        double cur = yaw_of(e->dir[0], e->dir[2]);
        double to = yaw_of((double)t[0] - p[0], (double)t[2] - p[2]);   /* 0x447450(pos, target) */
        double a = turn_to((float)cur, (float)to, (float)((double)dt * 4.0f));
        e->dir[0] = (float)cos(a);
        e->dir[2] = (float)sin(a);
        double step = (double)dt * 800.0f;
        for (int c = 0; c < 3; c++) p[c] = (float)(step * e->dir[c] + p[c]);
        double dx = (double)p[0] - t[0], dy = (double)p[1] - t[1], dz = (double)p[2] - t[2];
        if ((dz * dz + dy * dy) + dx * dx < 3600.0f) e->retarget = 0;   /* within 60 */
        p[1] = (float)(((double)t[1] - p[1]) * dt + p[1]);
        h->set(h->ctx, e->obj, p);
        /* 0x45d82c: -heading, up, and their cross product (0x4103d0) */
        float zf[3] = { -e->dir[0], e->dir[1], -e->dir[2] }, up[3] = { 0, 1, 0 };
        float xr[3] = { (float)((double)zf[1] * up[2] - (double)zf[2] * up[1]),
                        (float)((double)zf[2] * up[0] - (double)zf[0] * up[2]),
                        (float)((double)zf[0] * up[1] - (double)zf[1] * up[0]) };
        h->axes(h->ctx, e->obj, xr, zf, up);
    }
}

void swarm_tick(Swarm *s, const SwarmHost *h, float dt, float clock)
{
    s->icon = 0;
    if (!s->alive) return;
    switch (s->state) {
    case 1:   /* 0x45d3d8 */
        steer(s, h, dt);
        s->state_t = (float)((double)s->state_t - dt);
        if (s->state_t < 0) {
            s->state = 2;
            h->catch_mode(h->ctx, 1);
        }
        break;
    case 2: {   /* 0x45d248 */
        steer(s, h, dt);
        float t = (float)((double)s->hurt_t - dt);
        s->hurt_t = t;
        if (!(t > 0)) {
            if ((double)clock - s->caught < 1.0) s->hurt_t = 1.0f;   /* a catch within the last second */
            else {
                s->hurt_t = (float)((double)t + 2.0f);
                h->hurt(h->ctx);
            }
        }
        s->blink_t = (float)((double)s->blink_t - dt);
        if (!(s->blink_t > 0)) {
            s->blink = !s->blink;
            s->blink_t = (float)((double)s->blink_t + 0.2f);
        }
        const float *f = h->feet(h->ctx);   /* 0x45d374: 0x45da10(feet + 200 up, 0x50, blink, 1) */
        s->icon_at[0] = f[0], s->icon_at[1] = (float)((double)f[1] + 200.0f), s->icon_at[2] = f[2];
        s->icon = !s->blink;
        break;
    }
    case 3:   /* 0x45d1cf */
        for (int i = 0; i < s->n; i++) s->e[i].retarget = 7.0f;
        steer(s, h, dt);
        s->state_t = (float)((double)s->state_t - dt);
        if (!(s->state_t > 0)) swarm_stop(s, h);
        break;
    }
}
