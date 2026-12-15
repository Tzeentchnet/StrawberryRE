/* splatbird.c - type 321, the splat bird (docs/SPLATBIRD.md). See splatbird.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "splatbird.h"
#include "crtrand.h"
#include "way.h"

void sbird_init(SplatBird *s, int32_t slot)
{
    memset(s, 0, sizeof *s);
    s->slot = slot;
    s->bird = s->load = s->hidden = -1;   /* slot 1 0x456e40: +0x178 = +0x17c = +0x180 = 0, state 0, +0x1c0 = 0 */
    s->ch_obj = -1;
    s->ch_bird = 1;                       /* 0x463070: count and clock 0, kind 1 */
}

void sbird_stop(SplatBird *s, const SplatHost *h)
{
    if (s->state == 4 && s->t < 6.0f) {   /* 0x4bb278 */
        h->card_stop(h->ctx);
        h->voice_reset(h->ctx);
    }
    s->state = 0;
    if (s->bird >= 0) {
        h->detach(h->ctx, s->bird);
        h->sound(h->ctx, 0x34, s->bird, 1);
    }
    if (s->load >= 0) h->detach(h->ctx, s->load);
}

void sbird_start(SplatBird *s, const SplatHost *h, int32_t bird, int32_t load)
{
    sbird_stop(s, h);   /* slot 2 */
    if (s->bird >= 0) h->sound(h->ctx, 0x34, s->bird, 1);
    if (bird >= 0) s->bird = bird;
    if (load >= 0) s->load = load;
    s->state = 1;
    float eye[3], f[3], u[3];
    h->cam(h->ctx, eye, f, u);
    float x = f[0], y = 0, z = f[2];
    float len = sqrtf(z * z + x * x);
    if (len > 0) {
        float k = 1.0f / len;
        x = k * x, z = z * k;
    }
    s->p0[0] = x * 1200.0f + eye[0];   /* 0x4bd47c */
    s->p0[1] = y * 1200.0f + eye[1];
    s->p0[2] = z * 1200.0f + eye[2];
    s->p0[1] = s->p0[1] + 400.0f;      /* 0x4bd478 */
    s->t = 1.5f;
    h->fly(h->ctx, s->bird, s->load);
    h->set_fade(h->ctx, s->bird, 1.0f);
    h->set_fade(h->ctx, s->load, h->fade(h->ctx, s->bird));
    s->v16c[0] = s->v16c[1] = s->v16c[2] = 0;   /* 0x490880 */
    h->sound(h->ctx, 0x34, s->bird, 0);
    s->ch_obj = s->bird, s->ch_bird = 1;   /* 0x463090(bird, 1) -> 0x463140 */
    s->ch_n = 0, s->ch_t = 0;
    s->lvl = s->vel = 0;
    s->k1bc = -1.0f;
}

void sbird_points(SplatBird *s, const float eye[3], const float f[3], const float u[3])
{
    for (int j = 0; j < 3; j++) s->end[j] = f[j] * 100.0f + eye[j];      /* 0x4bb258 */
    for (int j = 0; j < 3; j++) s->end[j] = u[j] * 50.0f + s->end[j];   /* 0x4bbdac */
    for (int j = 0; j < 3; j++) s->mid[j] = s->p0[j] + s->end[j];
    for (int j = 0; j < 3; j++) s->mid[j] = s->mid[j] * 0.5f;           /* 0x4bbd50 */
    s->mid[1] = s->end[1] - 100.0f;
}

void sbird_pose(const float P[4][3], float t, const float eye[3], float pos[3], float ax[3][3])
{
    way_curve_point(P, t, pos);
    float d[3] = { eye[0] - pos[0], 0, eye[2] - pos[2] };   /* (y is stored, then 0) */
    float l = sqrtf((d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]);   /* 0x40e8a0 */
    if (l > 0) {
        float k = 1.0f / l;
        d[0] = k * d[0], d[1] = k * d[1], d[2] = k * d[2];
    }
    const float a[3] = { -d[0], d[1], -d[2] }, up[3] = { 0, 1.0f, 0 };   /* 0x4475f0(0, 1, 0) */
    ax[0][0] = a[1] * up[2] - a[2] * up[1];   /* 0x4103d0: a x up */
    ax[0][1] = a[2] * up[0] - a[0] * up[2];
    ax[0][2] = a[0] * up[1] - a[1] * up[0];
    memcpy(ax[1], a, sizeof ax[1]);
    memcpy(ax[2], up, sizeof ax[2]);
}

/* 0x4577a0: the bird on the curve, the load at its marker with its axes */
static void place(SplatBird *s, const SplatHost *h, const float P[4][3], float t)
{
    float eye[3], f[3], u[3], pos[3], ax[3][3];
    h->cam(h->ctx, eye, f, u);
    sbird_pose(P, t, eye, pos, ax);
    h->place(h->ctx, s->bird, pos, ax);
    float m[3];
    if (!h->marker(h->ctx, s->bird, m)) memcpy(m, pos, sizeof m);   /* the original reads its buffer as it is */
    h->place(h->ctx, s->load, m, ax);
    memcpy(s->load_at, m, sizeof m);
}

/* 0x4630b0, the bird's calls: as the swarm's (src/swarm.c) */
static void chatter(SplatBird *s, const SplatHost *h, float dt)
{
    s->ch_t = s->ch_t - dt;
    if (s->ch_t > 0) return;
    if (s->ch_n <= 0) {
        float r = (float)(int32_t)crt_rand() / 32767.0f;   /* 0x41fff0 */
        s->ch_t = (r + 1.0f) + (r + 1.0f);
        s->ch_n = (int32_t)(crt_rand() % 3u);
    } else {
        s->ch_t = 0.5f;
        s->ch_n--;
    }
    if (s->ch_bird) h->sound(h->ctx, 0x35 + (int32_t)(crt_rand() % 4u), s->ch_obj, 0);
    else h->sound(h->ctx, 0x39 + (int32_t)(crt_rand() % 3u), s->ch_obj, 0);
}

static void curve(const float *a, const float *b, const float *c, const float *d, float P[4][3])
{
    memcpy(P[0], a, 12), memcpy(P[1], b, 12), memcpy(P[2], c, 12), memcpy(P[3], d, 12);
}

/* the line ends and the card goes (0x471e60, 0x45c750) */
static void line_end(const SplatHost *h)
{
    h->voice_end(h->ctx);
    h->card_out(h->ctx);
}

void sbird_tick(SplatBird *s, const SplatHost *h, float dt)
{
    float eye[3], f[3], u[3], P[4][3];
    switch (s->state) {
    case 1: {   /* 1.5 s from p0 to mid, fading in at 3 a second */
        float a = h->fade(h->ctx, s->bird);
        if (a > 0) {
            a = a - dt * 3.0f;   /* 0x4bb288 */
            if (a < 0) a = 0;
            h->set_fade(h->ctx, s->bird, a);
            h->set_fade(h->ctx, s->load, a);
        }
        h->cam(h->ctx, eye, f, u);
        sbird_points(s, eye, f, u);
        curve(s->p0, s->p0, s->mid, s->end, P);
        place(s, h, (const float (*)[3])P, 1.0f - s->t * 0.666666687f);   /* 0x4bd474 */
        s->t = s->t - dt;
        if (!(s->t > 0)) s->state = 2, s->t = 1.5f;
        chatter(s, h, dt);
        break;
    }
    case 2: {   /* 1.5 s from mid to end, then the splat */
        h->cam(h->ctx, eye, f, u);
        sbird_points(s, eye, f, u);
        float q[3];
        for (int j = 0; j < 3; j++) q[j] = (s->end[j] - s->mid[j]) + s->end[j];
        curve(s->p0, s->mid, s->end, q, P);
        place(s, h, (const float (*)[3])P, 1.0f - s->t * 0.666666687f);
        s->t = s->t - dt;
        if (!(s->t > 0)) {
            s->state = 3;
            h->sound(h->ctx, 0x34, s->bird, 1);
            h->sound(h->ctx, 0xa, -1, 0);
            h->detach(h->ctx, s->bird);
            h->detach(h->ctx, s->load);
            h->splash(h->ctx, s->load_at);   /* 0x490350(the load's +0xc, 1, 0) */
            s->t = 0.150000006f;   /* 0x3e19999a */
        }
        chatter(s, h, dt);
        break;
    }
    case 3:   /* the blots, the card and the line, the wipe */
        s->t = s->t - dt;
        if (!(s->t > 0)) {
            s->state = 4;
            h->blots(h->ctx, 70);   /* 0x46 */
            s->t = 0;
            h->card(h->ctx, 5, 100000000.0f);   /* 0x4cbebc20 */
            h->voice(h->ctx, 0x20184, 0x20185, 0x20186);
            s->blink = 0;
            s->presses = 0;
            s->press_at = -1.0f;
            h->wipe(h->ctx);
        }
        break;
    case 4: {   /* up, quickly: 30 s */
        float was = s->t;
        s->t = dt + s->t;
        if (!(s->t < 6.0f) && was < 6.0f) line_end(h);
        if (h->pressed(h->ctx)) {
            s->presses++;
            s->vel = s->vel + 0.0500000007f;   /* 0x4bbd98 */
            s->press_at = h->clock(h->ctx);
        }
        s->vel = s->vel - dt * 0.300000012f;   /* 0x4bc314 */
        if (s->vel < 0) s->vel = 0;
        s->lvl = s->vel * 0.300000012f + s->lvl;
        if (!(s->lvl < 1.0f) || !h->blots_on(h->ctx)) {
            if (s->t < 6.0f) line_end(h);
            s->state = 5;
            s->t = 1.5f;
        }
        if (!(s->t < 30.0f)) {   /* 0x4bd470 */
            h->card(h->ctx, 5, 100000000.0f);
            h->voice(h->ctx, 0x20187, 0x20188, 0x20189);
            s->state = 6;
            s->t = 3.0f;
        }
        break;
    }
    case 5:   /* wiped */
        s->t = s->t - dt;
        if (!(s->t > 0)) {
            s->state = 0;
            h->card_stop(h->ctx);
        }
        break;
    case 6:   /* given up: the blots slide off */
        s->t = s->t - dt;
        if (!(s->t > 0)) {
            h->blots_end(h->ctx);
            s->state = 0;
            line_end(h);
        }
        break;
    }
}

int sbird_prompt(SplatBird *s, float dt)
{
    if (s->state != 4) return 0;
    s->blink = s->blink - dt;
    if (!(s->blink > 0)) {
        s->blink = s->blink + 0.200000003f;   /* 0x4bbde4 */
        s->hide = !s->hide;
    }
    return !s->hide;
}
