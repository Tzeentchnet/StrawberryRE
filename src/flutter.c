/* flutter.c - tool 4's controller: the five butterflies about her (docs/TOOLS.md §10.6). See flutter.h.
 * The original runs at the x87's 24 bits (PC24): every fadd, fsub, fmul, fdiv and fsqrt rounds to a float, so this is
 * float arithmetic in the original's order; fsin and fcos stay extended until stored.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "flutter.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "crtrand.h"
#include "hud.h"

#define PI_F 3.14159274f        /* 0x4bbddc */
#define TWO_PI_F 6.28318548f    /* 0x4bbde0 */
#define HALF_PI_F 1.57079637f   /* 0x4bc400 */

/* 0x41fff0: fild, fdiv 32767 (rounded to a float) */
static float rnd(void) { return (float)(int32_t)crt_rand() / 32767.0f; }

/* 0x48b130(i): y first (rand() x 150 + 50), then x and z (rand() x 400 - 200) */
static void new_off(FlutterBug *b)
{
    float y = rnd() * 150.0f + 50.0f;     /* 0x4bbd8c, 0x4bbdac */
    float x = rnd() * 400.0f - 200.0f;    /* 0x4bd478, 0x4bbd90 */
    float z = rnd() * 400.0f - 200.0f;
    b->off[0] = x, b->off[1] = y, b->off[2] = z;
}

void flutter_reset(Flutter *f, const float her[3])
{
    for (int i = 0; i < FLUTTER_N; i++) {
        FlutterBug *b = &f->b[i];
        new_off(b);
        for (int k = 0; k < 3; k++) b->pos[k] = b->off[k] + her[k];
        float x = rnd(), z;
        x = (x + x) - 1.0f;   /* fadd st(0), st(0); fsub 0x4bb250 */
        b->dir[0] = x;
        b->dir[1] = 0;
        z = rnd();
        z = (z + z) - 1.0f;
        b->dir[2] = z;
        float l = sqrtf((x * x + z * z) + 0.0f * 0.0f);
        if (l > 0) {
            float r = 1.0f / l;
            b->dir[0] = r * b->dir[0], b->dir[1] = r * b->dir[1], b->dir[2] = r * b->dir[2];
        }
        b->timer = 0;
    }
}

void flutter_ctor(Flutter *f, const float her[3])
{
    float fade = f->fade;
    memset(f, 0, sizeof *f);
    f->fade = fade;
    for (int i = 0; i < FLUTTER_N; i++) {
        f->b[i].size = rnd() * 30.0f + 40.0f;   /* 0x4bd470, 0x4bd2c4 */
        f->b[i].img = 58 + i % 3;               /* [0x50ba1c] + (i % 3 + 0x3a) x 0x138 */
    }
    flutter_reset(f, her);
    f->state = 0;
    f->last = -1.0f;
}

/* the end of 0x447450 / 0x4474e0 (as src/npc.c): r = 2pi - (fpatan + pi + pi/2), 0 when r - 1 == r, else wrapped
 * into [0, 2pi] */
static float heading_wrap(double at)
{
    float r = (float)(at + PI_F);
    r = TWO_PI_F - (r + HALF_PI_F);
    if (r - 1.0f == r) return 0;
    while (r > TWO_PI_F) r -= TWO_PI_F;
    while (r < 0) r += TWO_PI_F;
    return r;
}

/* 0x4473c0(a, b) */
static float turn_sign(float a, float b)
{
    float d = b - a;
    if (fabsf(d) < PI_F) return d > 0 ? 1.0f : -1.0f;
    return d < 0 ? 1.0f : -1.0f;
}

/* 0x447400(a, b) */
static float turn_dist(float a, float b)
{
    float hi = a > b ? a : b, lo = a > b ? b : a;
    float d = hi - lo;
    if (d > PI_F) return (TWO_PI_F - hi) + lo;
    return d;
}

/* 0x447560(a, b, k): a turned toward b by k of the gap, wrapped into [0, 2 pi] */
static float turn_toward(float a, float b, float k)
{
    float gap = turn_dist(a, b);   /* stored over the argument */
    float r = (turn_sign(a, b) * gap) * k + a;
    if (r - 1.0f == r) return 0;
    if (r > TWO_PI_F)
        do r -= TWO_PI_F; while (r > TWO_PI_F);
    if (r < 0)
        do r += TWO_PI_F; while (r < 0);
    return r;
}

/* 0x48ad70(pos, dir, img, a, size, color): two wings from the body's edge pos .. pos - half x dir, each turned
 * about it by the flap: w = (dir.z, 0, -dir.x) normalized, u = w x dir normalized; the flap's step is
 * fistp(sin[fistp(a x 512) & 511] x 110) & 511, wing 1 along cos w + sin u, wing 2 along -cos w + sin u */
static void wings(const float pos[3], const float dir[3], int img, float a, float size, uint32_t col, FlutterQuad *q)
{
    float w[3] = { dir[2] - 0.0f, 0, 0.0f - dir[0] };
    float l = sqrtf((w[0] * w[0] + w[1] * w[1]) + w[2] * w[2]);
    if (l > 0) {
        float r = 1.0f / l;
        w[0] = r * w[0], w[1] = r * w[1], w[2] = r * w[2];
    }
    float u[3] = { w[2] * dir[1] - w[1] * dir[2], w[0] * dir[2] - w[2] * dir[0], w[1] * dir[0] - w[0] * dir[1] };
    l = sqrtf((u[0] * u[0] + u[1] * u[1]) + u[2] * u[2]);
    if (l > 0) {
        float r = 1.0f / l;
        u[0] = r * u[0], u[1] = r * u[1], u[2] = r * u[2];
    }
    const float *ct = hud_cos_table(), *st = hud_sin_table();   /* 0x5cc814, 0x5cb804 */
    float fa = a * 512.0f;   /* 0x4bd4ac, stored */
    float s1 = st[lrintf(fa) & 0x1ff] * 110.0f;   /* 0x4beb84, stored */
    int32_t k = lrintf(s1) & 0x1ff;
    float c = ct[k], s = st[k];
    float half = size * 0.5f;   /* 0x4bbd50 */
    memcpy(q->sort, pos, sizeof q->sort);
    q->img = img;
    for (int wing = 0; wing < 2; wing++) {
        float cc = wing ? -c : c;
        float wq[3];
        for (int j = 0; j < 3; j++) wq[j] = s * u[j] + w[j] * cc;
        FlutterVert *v = &q->v[wing * 6];
        v[0].x = pos[0], v[0].y = pos[1], v[0].z = pos[2];
        v[1].x = -half * dir[0] + pos[0];
        v[1].y = -half * dir[1] + pos[1];
        v[1].z = -half * dir[2] + pos[2];
        float e[3] = { wq[0] * half, wq[1] * half, wq[2] * half };
        v[2].x = e[0] + v[1].x, v[2].y = e[1] + v[1].y, v[2].z = e[2] + v[1].z;
        v[5].x = e[0] + pos[0], v[5].y = e[1] + pos[1], v[5].z = e[2] + pos[2];
        v[0].u = 0.99f, v[0].v = 0.99f;
        v[1].u = 0.99f, v[1].v = 0.01f;
        v[2].u = 0.01f, v[2].v = 0.01f;
        v[5].u = 0.01f, v[5].v = 0.99f;
        v[0].c = v[1].c = v[2].c = v[5].c = col;
        v[3] = v[0];
        v[4] = v[2];
    }
}

/* 0x48b2e0: the step and the draw of each one */
static int fly(Flutter *f, const float her[3], float dt, float clock, FlutterQuad out[FLUTTER_N])
{
    float fa = f->fade * 255.0f;   /* 0x4bbf60, stored */
    uint32_t col = ((uint32_t)lrintf(fa) << 24) + 0x808080u;
    for (int i = 0; i < FLUTTER_N; i++) {
        FlutterBug *b = &f->b[i];
        b->timer = b->timer - dt;
        if (!(b->timer > 0)) {
            new_off(b);
            b->timer = (rnd() * 1.5f + b->timer) + 1.0f;   /* 0x4bbdec, 0x4bb250 */
        }
        float t[3] = { b->off[0] + her[0], b->off[1] + her[1], her[2] + b->off[2] };
        float a1 = heading_wrap(atan2(b->dir[0], b->dir[2]));   /* 0x4474e0 */
        float a2 = heading_wrap(atan2(t[0] - b->pos[0], t[2] - b->pos[2]));   /* 0x447450(pos, t) */
        float r = turn_toward(a1, a2, dt * 3.0f);   /* 0x4bb288 */
        b->dir[0] = (float)cos((double)r);
        b->dir[2] = (float)sin((double)r);
        float s = dt * 550.0f;   /* 0x4befd0 */
        b->pos[0] = s * b->dir[0] + b->pos[0];
        b->pos[1] = s * b->dir[1] + b->pos[1];
        b->pos[2] = s * b->dir[2] + b->pos[2];
        b->pos[1] = ((t[1] - b->pos[1]) * dt) * 3.0f + b->pos[1];
        wings(b->pos, b->dir, b->img, clock * 5.0f, b->size, col, &out[i]);   /* 0x4bbdd4 */
    }
    return FLUTTER_N;
}

/* ---- type 302's butterfly areas ---- */

/* 0x496610(i): a point of the owner's box, its scale x 200 about the middle in x and z, x 400 below it in y, then
 * turned by the owner's axes, y and z each by the other's axis (+0x4c with the y value, +0x40 with the z value) */
static void area_point(const FlutterArea *a, FlutterBug *b)
{
    float hi = a->scale[0] * 200.0f, lo = a->scale[0] * -200.0f;   /* 0x4bbd90, 0x4bd508, both stored */
    float x = (hi - lo) * rnd() + lo;
    float d = a->scale[1] * -400.0f;                                /* 0x4bf0a8 */
    float y = rnd() * -d + d;
    hi = a->scale[2] * 200.0f, lo = a->scale[2] * -200.0f;
    float z = (hi - lo) * rnd() + lo;
    for (int r = 0; r < 3; r++) b->off[r] = (x * a->rot[r][0] + y * a->rot[r][2]) + z * a->rot[r][1];
}

void flutter_area_reset(FlutterArea *a)
{
    for (int i = 0; i < a->n; i++) {
        FlutterBug *b = &a->b[i];
        area_point(a, b);
        for (int k = 0; k < 3; k++) b->pos[k] = b->off[k] + a->pos[k];
        float x = rnd(), z;
        x = (x + x) - 1.0f;
        b->dir[0] = x;
        b->dir[1] = 0;
        z = rnd();
        z = (z + z) - 1.0f;
        b->dir[2] = z;
        float l = sqrtf((x * x + 0.0f * 0.0f) + z * z);
        if (l > 0) {
            float r = 1.0f / l;
            b->dir[0] = r * b->dir[0], b->dir[1] = r * b->dir[1], b->dir[2] = r * b->dir[2];
        }
        b->timer = 0;
    }
}

void flutter_area_set(FlutterArea *a, int32_t n)
{
    free(a->b);
    a->b = NULL;
    a->n = 0;
    if (n > 0 && !(a->b = calloc((size_t)n, sizeof *a->b))) return;
    a->n = n > 0 ? n : 0;
    for (int i = 0; i < a->n; i++) {
        a->b[i].size = rnd() * 30.0f + 40.0f;   /* 0x4bd470, 0x4bd2c4 */
        a->b[i].img = 58 + i % 3;
    }
    flutter_area_reset(a);
    a->fade = 1.0f;
}

int flutter_area_fly(FlutterArea *a, float dt, float clock, FlutterQuad *out, int max)
{
    float fa = a->fade * 255.0f;   /* 0x4bbf60, stored */
    uint32_t col = ((uint32_t)lrintf(fa) << 24) + 0x808080u;
    int n = 0;
    for (int i = 0; i < a->n; i++) {
        FlutterBug *b = &a->b[i];
        b->timer = b->timer - dt;
        if (!(b->timer > 0)) {
            area_point(a, b);
            b->timer = (rnd() * 1.5f + 1.0f) + b->timer;   /* 0x4bbdec, 0x4bb250 */
        }
        float t[3] = { b->off[0] + a->pos[0], b->off[1] + a->pos[1], b->off[2] + a->pos[2] };
        float a1 = heading_wrap(atan2(b->dir[0], b->dir[2]));   /* 0x4474e0 */
        float a2 = heading_wrap(atan2(t[0] - b->pos[0], t[2] - b->pos[2]));   /* 0x447450(pos, t) */
        float r = turn_toward(a1, a2, dt * 3.0f);   /* 0x4bb288 */
        b->dir[0] = (float)cos((double)r);
        b->dir[2] = (float)sin((double)r);
        float s = dt * 550.0f;   /* 0x4befd0 */
        b->pos[0] = s * b->dir[0] + b->pos[0];
        b->pos[1] = s * b->dir[1] + b->pos[1];
        b->pos[2] = s * b->dir[2] + b->pos[2];
        b->pos[1] = ((t[1] - b->pos[1]) * dt) * 3.0f + b->pos[1];
        if (n < max) wings(b->pos, b->dir, b->img, clock * 5.0f, b->size, col, &out[n++]);   /* 0x496250 */
    }
    return n;
}

int flutter_frame(Flutter *f, ParticlePool *pp, int32_t tool, const float her[3], float dt, float clock,
                  FlutterQuad out[FLUTTER_N])
{
    if (f->state == 0) {
        if (tool != 4) return 0;
        f->state = 1;
        if (!(f->fade > 0)) flutter_reset(f, her);
        int n = fly(f, her, dt, clock, out);
        float d = clock - f->last;   /* 0x48b550 */
        if (!(fabsf(d) < 0.3f)) {    /* 0x4bc314 */
            f->last = clock;
            for (int i = 0; i < FLUTTER_N; i++)
                if (pp) part_flutter_spark(pp, f->b[i].pos);
        }
        f->fade = 1.0f;
        return n;
    }
    if (f->state != 1) return 0;
    if (tool != 4) {
        f->fade = f->fade - dt * 4.0f;   /* 0x4bbe24 */
        if (!(f->fade > 0)) {
            f->state = 0;
            return 0;
        }
    } else if (f->fade < 1.0f) {
        f->fade = dt * 4.0f + f->fade;
        if (f->fade > 1.0f) f->fade = 1.0f;
    }
    return fly(f, her, dt, clock, out);
}

/* ---- the NPCs' butterfly mode (types 100 and 101, docs/NPC.md §5.5) ---- */

void flutter_npc_start(FlutterBug b[FLUTTER_NPC_N], const float pos[3])
{
    for (int i = 0; i < FLUTTER_NPC_N; i++) {
        FlutterBug *f = &b[i];
        float x = rnd(), z;
        x = (x + x) - 1.0f;   /* fadd st(0), st(0); fsub 0x4bb250 */
        f->dir[0] = x;
        f->dir[1] = 0;
        z = rnd();
        z = (z + z) - 1.0f;
        f->dir[2] = z;
        float l = sqrtf((x * x + 0.0f * 0.0f) + z * z);
        if (l > 0) {
            float r = 1.0f / l;
            f->dir[0] = r * f->dir[0], f->dir[1] = r * f->dir[1], f->dir[2] = r * f->dir[2];
        }
        f->timer = 0;
        f->size = rnd() * 30.0f + 40.0f;   /* 0x4bd470, 0x4bd2c4 */
        f->img = 73;                       /* [0x50ba1c] + 0x58f8 = record 73 (0x138 bytes each) */
        for (int k = 0; k < 3; k++) f->pos[k] = (rnd() * 100.0f + pos[k]) - 50.0f;   /* 0x4bb258, 0x4bbdac */
    }
}

int flutter_npc_fly(FlutterBug b[FLUTTER_NPC_N], const float center[3], float spread, float dt, float clock,
                    FlutterQuad out[FLUTTER_NPC_N])
{
    for (int i = 0; i < FLUTTER_NPC_N; i++) {
        FlutterBug *f = &b[i];
        f->timer = f->timer - dt;
        if (!(f->timer > 0)) {
            for (int k = 0; k < 3; k++) {
                float lo = -spread;   /* fchs, stored */
                f->off[k] = ((spread - lo) * rnd() + center[k]) + lo;
            }
            f->timer = (rnd() * 1.5f + f->timer) + 1.0f;   /* 0x4bbdec, 0x4bb250 */
        }
        float a1 = heading_wrap(atan2(f->dir[0], f->dir[2]));   /* 0x4474e0 */
        float a2 = heading_wrap(atan2(f->off[0] - f->pos[0], f->off[2] - f->pos[2]));   /* 0x447450(pos, off) */
        float r = turn_toward(a1, a2, dt + dt);   /* fadd st(0), st(0) */
        f->dir[0] = (float)cos((double)r);
        f->dir[2] = (float)sin((double)r);
        float s = dt * 300.0f;   /* 0x4bbe10 */
        f->pos[0] = s * f->dir[0] + f->pos[0];
        f->pos[1] = s * f->dir[1] + f->pos[1];
        f->pos[2] = s * f->dir[2] + f->pos[2];
        f->pos[1] = (f->off[1] - f->pos[1]) * dt + f->pos[1];
        wings(f->pos, f->dir, f->img, clock * 5.0f, f->size, 0xff808080u, &out[i]);   /* 0x4bbdd4 */
    }
    return FLUTTER_NPC_N;
}

/* ---- type 301's hive ---- */

/* 0x4970a0(i): a new target, by state. 2: at the owner, its wait (rand() x 0.03 + 0.02) x i; 3: at the owner, its
 * wait 1.8; 4: at the owner; others: 300 along the owner's way, then (rand() x 400 - 200, rand() x 100 + 400,
 * rand() x 400 - 200) about it, its wait rand() x 0.7 + 0.3. Then its rate */
static void hive_target(Hive *f, int i)
{
    HiveBee *b = &f->b[i];
    memcpy(b->target, f->pos, sizeof b->target);
    switch (b->state) {
    case 2:
        b->timer = (rnd() * 0.0300000012f + 0.02f) * (float)i;   /* 0x4bf0ac (0x3cf5c290), 0x4bbdb8; fimul */
        break;
    case 3:
        b->timer = 1.8f;   /* 0x3fe66666 */
        break;
    case 4:
        break;
    default:
        for (int k = 0; k < 3; k++) b->target[k] = f->way[k] * 300.0f + b->target[k];   /* 0x4bbe10 */
        b->target[0] = (rnd() * 400.0f + b->target[0]) - 200.0f;   /* 0x4bd478, 0x4bbd90 */
        b->target[1] = (rnd() * 100.0f + b->target[1]) + 400.0f;   /* 0x4bb258 */
        b->target[2] = (rnd() * 400.0f + b->target[2]) - 200.0f;
        b->timer = rnd() * 0.7f + 0.3f;   /* 0x4bc318, 0x4bc314 */
        break;
    }
    if (b->fast) {
        b->rate = rnd() * 0.5f + 1.5f;   /* 0x4bbd50, 0x4bbdec */
        b->fast = 0;
    } else
        b->rate = 3.0f;
}

/* 0x496fb0(i), mode 0's: state 0 about the owner (rand() x 200 - 100, rand() x 100, rand() x 200 - 100), others as
 * 0x4970a0's without the way; its wait rand() x 0.7 + 0.3, its rate 1 when fast, else 3 */
static void hive_target0(Hive *f, int i)
{
    HiveBee *b = &f->b[i];
    memcpy(b->target, f->pos, sizeof b->target);
    if (b->state == 0) {
        b->target[0] = (rnd() * 200.0f + b->target[0]) - 100.0f;
        b->target[1] = rnd() * 100.0f + b->target[1];
        b->target[2] = (rnd() * 200.0f + b->target[2]) - 100.0f;
    } else {
        b->target[0] = (rnd() * 400.0f + b->target[0]) - 200.0f;
        b->target[1] = (rnd() * 100.0f + b->target[1]) + 400.0f;
        b->target[2] = (rnd() * 400.0f + b->target[2]) - 200.0f;
    }
    b->timer = rnd() * 0.7f + 0.3f;
    if (b->fast) {
        b->rate = 1.0f;
        b->fast = 0;
    } else
        b->rate = 3.0f;
}

void hive_set(Hive *f, int32_t mode)
{
    f->mode = mode;
    f->anim = 0.1f;   /* 0x3dcccccd */
    f->img = 70;      /* [0x50ba1c] + 0x5550 */
    f->alt = 0;
    for (int i = 0; i < HIVE_N; i++) {
        HiveBee *b = &f->b[i];
        memcpy(b->pos, f->pos, sizeof b->pos);
        float x = rnd(), z;
        b->dir[0] = (x + x) - 1.0f;   /* fadd st(0), st(0); fsub 0x4bb250 */
        b->dir[1] = 0;
        z = rnd();
        b->dir[2] = (z + z) - 1.0f;
        float l = sqrtf((b->dir[2] * b->dir[2] + 0.0f * 0.0f) + b->dir[0] * b->dir[0]);
        if (l > 0) {
            float r = 1.0f / l;
            b->dir[0] = r * b->dir[0], b->dir[1] = r * b->dir[1], b->dir[2] = r * b->dir[2];
        }
        b->speed = rnd() * 200.0f + 350.0f;   /* 0x4bbd90, 0x4bc4d8 */
        b->fast = 0;
        if (f->mode == 0) {
            b->state = 0;
            hive_target0(f, i);
            b->alpha = 0xff;
        } else {
            b->state = 5;
            b->fade = 0;
            b->alpha = 0;
            b->timer = 0;
        }
    }
}

void hive_call(Hive *f, int on)
{
    for (int i = 0; i < HIVE_N; i++) {
        HiveBee *b = &f->b[i];
        if (f->mode == 1) {
            if (on) {   /* 0x497540 */
                b->state = 2;
                hive_target(f, i);
            } else if (b->fade < 0.2f) {   /* 0x497570, 0x4bbde4 */
                b->timer = 0;
                b->state = 4;
            } else {
                b->state = 3;
                b->fast = 1;
            }
        } else {   /* 0x497520 / 0x497500 */
            b->state = on ? 1 : 0;
            b->fast = 1;
        }
    }
}

int hive_active(const Hive *f)
{
    int32_t s = f->b[0].state;
    return s != 4 && s != 5 && s != 3;
}

/* fistp((fade x 5) x 255), stored as a float first; its low byte */
static uint8_t hive_alpha(float fade)
{
    float a = (fade * 5.0f) * 255.0f;   /* 0x4bd490, 0x4bbf60 */
    return (uint8_t)lrintf(a);
}

int hive_tick(Hive *f, float dt, Particle *out, int max)
{
    f->anim = f->anim - dt;
    if (!(f->anim > 0)) {
        f->anim = 0.03f;   /* 0x3cf5c28f */
        if (f->alt) f->alt = 0, f->img = 70;   /* + 0x5550 */
        else f->alt = 1, f->img = 69;          /* + 0x5418 */
    }
    int n = 0;
    for (int i = 0; i < HIVE_N; i++) {
        HiveBee *b = &f->b[i];
        if (b->state == 5) continue;
        if (!(b->timer > 0)) {
            if (f->mode == 0)
                hive_target0(f, i);
            else
                switch (b->state) {
                case 2:
                    if (b->fade < 0.2f) {   /* 0x4bbde4 */
                        b->alpha = hive_alpha(b->fade);
                        b->fade = dt + b->fade;
                    } else {
                        b->state = 1;
                        b->alpha = 0xff;
                        b->fast = 1;
                        hive_target(f, i);
                        b->timer = 1.0f;
                    }
                    break;
                case 3:
                    b->alpha = 0xff;
                    hive_target(f, i);
                    b->fade = 0.2f;
                    b->state = 4;
                    break;
                case 4:
                    if (!(b->fade < 0)) {
                        b->alpha = hive_alpha(b->fade);
                        b->fade = b->fade - dt;
                    } else
                        b->state = 5;
                    break;
                default:
                    hive_target(f, i);
                    break;
                }
        }
        if (f->mode == 1 && b->rate < 2.0f) {   /* 0x4bbdc0: eased onto the target */
            b->pos[0] = ((b->target[0] - b->pos[0]) * dt) * b->rate + b->pos[0];
            b->pos[2] = ((b->target[2] - b->pos[2]) * dt) * b->rate + b->pos[2];
            b->pos[1] = ((b->target[1] - b->pos[1]) * dt) * b->rate + b->pos[1];
        } else if (b->state != 2 && b->state != 4) {
            float a1 = heading_wrap(atan2(b->dir[0], b->dir[2]));   /* 0x4474e0 */
            float a2 = heading_wrap(atan2(b->target[0] - b->pos[0], b->target[2] - b->pos[2]));   /* 0x447450 */
            float r = turn_toward(a1, a2, dt * 3.0f);   /* 0x4bb288 */
            b->dir[0] = (float)cos((double)r);
            b->dir[2] = (float)sin((double)r);
            float s = dt * b->speed;
            b->pos[0] = s * b->dir[0] + b->pos[0];
            b->pos[1] = s * b->dir[1] + b->pos[1];
            b->pos[2] = s * b->dir[2] + b->pos[2];
            b->pos[1] = ((b->target[1] - b->pos[1]) * b->rate) * dt + b->pos[1];
        }
        if (n < max) {   /* 0x486d90(s, 0, 0) */
            Particle *q = &out[n++];
            memset(q, 0, sizeof *q);
            memcpy(q->pos, b->pos, sizeof q->pos);
            q->rgba[0] = q->rgba[1] = q->rgba[2] = 0x80;
            q->rgba[3] = b->alpha;
            q->ang = 0;
            q->size = 30.0f;   /* 0x41f00000 */
            q->uv = b->dir[0] > 0 ? 3 : 1;
            q->kind = 4;
            q->img = f->img;
            q->mask = -1;
        }
        b->timer = b->timer - dt;
    }
    return n;
}

/* ---- type 303, the fireflies (docs/TOOLS.md §10.10) ---- */

/* 0x496b60(i): about the owner's +0xc, (rand() x 400 - 200, rand() x 100, rand() x 400 - 200); its wait rand() x 0.7
 * + 0.3; its rate 1 when fast (cleared), else 3 */
static void firefly_target(Firefly *f, int i)
{
    FireflyBug *b = &f->b[i];
    memcpy(b->target, f->pos, sizeof b->target);
    b->target[0] = (rnd() * 400.0f + b->target[0]) - 200.0f;   /* 0x4bd478, 0x4bbd90 */
    b->target[1] = rnd() * 100.0f + b->target[1];               /* 0x4bb258 */
    b->target[2] = (rnd() * 400.0f + b->target[2]) - 200.0f;
    b->timer = rnd() * 0.7f + 0.3f;   /* 0x4bc318, 0x4bc314 */
    if (b->fast) {
        b->rate = 1.0f;
        b->fast = 0;
    } else
        b->rate = 3.0f;
}

void firefly_set(Firefly *f)
{
    f->anim = 0.1f;   /* 0x3dcccccd */
    f->alt = 0;
    f->img = 115;     /* [0x50ba1c] + 0x8c28 */
    for (int i = 0; i < FIREFLY_N; i++) {
        FireflyBug *b = &f->b[i];
        memcpy(b->pos, f->pos, sizeof b->pos);
        float x = rnd(), z;
        b->dir[0] = (x + x) - 1.0f;   /* fadd st(0), st(0); fsub 0x4bb250 */
        b->dir[1] = 0;
        z = rnd();
        b->dir[2] = (z + z) - 1.0f;
        float l = sqrtf((b->dir[0] * b->dir[0] + b->dir[1] * b->dir[1]) + b->dir[2] * b->dir[2]);
        if (l > 0) {
            float r = 1.0f / l;
            b->dir[0] = r * b->dir[0], b->dir[1] = r * b->dir[1], b->dir[2] = r * b->dir[2];
        }
        b->speed = rnd() * 200.0f + 50.0f;   /* 0x4bbd90, 0x4bbdac */
        b->b28 = 0;
        b->fast = 0;
        firefly_target(f, i);
        b->alpha = 0xff;
        b->phase = rnd();
    }
}

int firefly_tick(Firefly *f, float dt, float clock, Particle *out, int max)
{
    f->anim = f->anim - dt;
    if (!(f->anim > 0)) {
        f->anim = 0.03f;   /* 0x3cf5c28f */
        if (f->alt) f->alt = 0, f->img = 115;   /* + 0x8c28 */
        else f->alt = 1, f->img = 114;          /* + 0x8af0 */
    }
    int n = 0;
    for (int i = 0; i < FIREFLY_N; i++) {
        FireflyBug *b = &f->b[i];
        if (!(b->timer > 0)) firefly_target(f, i);
        float a1 = heading_wrap(atan2(b->dir[0], b->dir[2]));   /* 0x4474e0 */
        float a2 = heading_wrap(atan2(b->target[0] - b->pos[0], b->target[2] - b->pos[2]));   /* 0x447450 */
        float r = turn_toward(a1, a2, dt * 3.0f);   /* 0x4bb288 */
        b->dir[0] = (float)cos((double)r);
        b->dir[2] = (float)sin((double)r);
        float s = dt * b->speed;
        b->pos[0] = s * b->dir[0] + b->pos[0];
        b->pos[1] = s * b->dir[1] + b->pos[1];
        b->pos[2] = s * b->dir[2] + b->pos[2];
        b->pos[1] = ((b->target[1] - b->pos[1]) * b->rate) * dt + b->pos[1];
        /* the glow's pulse: fistp((phase + clock) x 200) % 100 as a triangle 0..100, halved */
        float v = (b->phase + clock) * 200.0f;   /* 0x4bbd90, stored */
        int32_t m = (int32_t)lrintf(v) % 100;
        int32_t g = (m < 50 ? m + m : (100 - m) * 2) / 2;
        for (int k = 0; k < 2 && n < max; k++) {   /* 0x486d90(s, 0, 0) twice */
            Particle *q = &out[n++];
            memset(q, 0, sizeof *q);
            memcpy(q->pos, b->pos, sizeof q->pos);
            q->ang = 0;
            q->mask = -1;
            q->rgba[3] = 0xff;
            if (k == 0) {
                q->rgba[0] = q->rgba[1] = q->rgba[2] = (uint8_t)g;
                q->size = (float)g + 80.0f;   /* fild, 0x4bd4b0 */
                q->uv = 0;
                q->kind = 5;
                q->img = 116;   /* + 0x8d60 */
            } else {
                q->rgba[0] = q->rgba[1] = q->rgba[2] = 0x80;
                q->size = 45.0f;   /* 0x42340000 */
                q->uv = b->dir[0] > 0 ? 3 : 1;
                q->kind = 4;
                q->img = f->img;
            }
        }
        b->timer = b->timer - dt;
    }
    return n;
}

void dandelion_set(Dandelion *f, const float pos[3], const float way[3])
{
    f->on = 0;
    memcpy(f->q.pos, pos, sizeof f->q.pos);
    memcpy(f->way, way, sizeof f->way);
    f->q.age = 0;
    f->q.pos[1] = f->q.pos[1] + 50.0f;   /* 0x4bbdac */
    f->q.life = 1.0f;
    f->q.kind = 4, f->q.uv = 1;
    f->q.size = 100.0f;   /* 0x42c80000 */
    f->q.ang = 0;
    f->q.img = 61;        /* the common bank's + 0x4a58 */
    f->q.rgba[0] = f->q.rgba[1] = f->q.rgba[2] = 0x80, f->q.rgba[3] = 0xff;
    f->q.mask = -1;
}

void dandelion_blow(Dandelion *f, ParticlePool *pp)
{
    part_dandelion(pp, f->q.pos, f->way);
    f->on = 1;
    f->timer = 0;
}

int dandelion_tick(Dandelion *f, float dt, Particle *out, int max)
{
    int n = 0;
    if (f->on) {
        float t = f->timer;
        if (!(t > 1.0f)) {   /* 0x4bb250 */
            f->q.img = 61;
            f->q.rgba[3] = (uint8_t)lrintf((float)(1.0f - t) * 255.0f);   /* 0x4bbf60, fistp */
            if (n < max) out[n++] = f->q;   /* 0x486d90(this, 0, 0) */
            f->q.img = 63;   /* + 0x4cc8 */
            f->q.rgba[3] = (uint8_t)lrintf(t * 255.0f);
        } else if (!(t < 10.0f) && !(t > 11.0f))   /* 0x4bb238, 0x4bf0b0 */
            f->q.rgba[3] = (uint8_t)lrintf((float)(1.0f - (float)(t - 10.0f)) * 255.0f);
        else if (!(t < 11.0f))
            f->on = 0;
        f->timer = dt + f->timer;
    }
    if (n < max) out[n++] = f->q;
    return n;
}
