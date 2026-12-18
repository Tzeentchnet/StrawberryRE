/* face.c - an instance's texture list (inst+0x120/0x124: the instance messages 21..25 and the frame pick 0x4a9bc0)
 * and the face controller 0x47beb0 .. 0x47c640 of the player and the friends (type 200): the eyes blink in runs of
 * 1..3, an expression holds for a time, the mouth talks in a fixed pattern, and the mocap clips' type-7 events hold a
 * frame (ROADMAP Phase 5, docs/FACE.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "face.h"
#include "crtrand.h"
#include <math.h>
#include <string.h>

/* ---- the texture list ---- */
int tex_msg(TexList *l, uint32_t id, const uint32_t *arg, uint32_t nargs, float now)
{
    if (id < 21 || id > 25 || id == 22) return 0;
    for (uint32_t i = 0; i < l->n; i++) {
        TexEnt *e = &l->e[i];
        uint8_t dir = nargs > 1 ? (uint8_t)arg[1] : 0;   /* a byte of the argument (cl) */
        switch (id) {
        case 21:   /* case 16: once; dir 1 forward, 0 backward, 2 ping-pong, else the mode stays */
        case 23:   /* case 17: looped */
            if (dir <= 2) e->mode = (id == 21 ? 1 : 4) + (dir == 1 ? 0 : dir == 0 ? 1 : 2);
            e->start = now;
            e->dur = (float)(int32_t)(nargs > 2 ? arg[2] : 0) * 0.01f;   /* 0x4bb248 */
            break;
        case 24: e->mode = 0; break;   /* case 18 */
        case 25:   /* case 19 */
            e->mode = 7;
            e->frame = nargs > 1 ? arg[1] : 0;
            break;
        }
    }
    return 1;
}

/* 0x4a9bc0 (the clock modes as 0x431a80 picks them, from the entry's start and duration). Frames the original would
 * index past the material's (mode 5 at the loop's start, a mode-7 frame too large) are clamped */
uint32_t tex_frame(const TexEnt *e, uint32_t n, uint32_t total, float now)
{
    long k = 0;
    if (e->mode == 7) k = (long)e->frame;
    else if (e->mode >= 1 && e->mode <= 6 && n > 1) {
        float t = now - e->start, d = e->dur, x = t / d, fr = x - floorf(x);
        switch (e->mode) {
        case 1: k = !(t < d) ? (long)n - 1 : (long)(x * (float)n); break;
        case 2: k = !(t < d) ? 0 : (long)((1.0f - x) * (float)n); break;
        case 3:
        case 6: {
            float u = e->mode == 3 ? x : fr;
            if (e->mode == 3 && !(t < d)) break;
            k = (long)(u * (float)(2 * n - 1));
            if (k >= (long)n) k = 2 * (long)n - 1 - k;
            break;
        }
        case 4: k = (long)(fr * (float)n); break;
        case 5: k = (long)((1.0f - fr) * (float)n); break;
        }
    }
    if (e->mode == 7) n = total;
    if (k < 0) k = 0;
    if (n && k >= (long)n) k = (long)n - 1;
    return (uint32_t)k;
}

/* ---- the face ---- */
static void show(Face *f, int32_t i, uint32_t frame)   /* an entry to mode 7, frame; the original does not check i */
{
    if (i < 0 || (uint32_t)i >= f->tex->n) return;
    f->tex->e[i].mode = 7;
    f->tex->e[i].frame = frame;
}

/* 0x47c090: 0 eyes open, 1 shut, 2 only eye A (3001) shut, 3 only eye B (3002); 4..8 mouth frames 0..4 */
static void face_set(Face *f, int32_t k)
{
    if (!f->tex || f->tex->n < 1 || k < 0 || k > 8) return;
    if (f->on_set) f->on_set(f->user, k);
    if (k <= 3) {
        show(f, f->eye_a, k == 1 || k == 2);
        show(f, f->eye_b, k == 1 || k == 3);
    } else
        show(f, f->mouth, (uint32_t)(k - 4));
}

static void face_rest(Face *f)   /* 0x47c2e0 */
{
    f->state = 0;
    face_set(f, 0);
    face_set(f, 4);
    f->timer = 2.0f;
    f->unused1c = 0;
}

void face_reset(Face *f)
{
    if (!f->tex || f->tex->n < 1 || !f->state) return;
    face_rest(f);
    f->timer = 0;
    f->closed = 0;
    f->talk = 0;
    f->talk_timer = 0;
}

void face_init(Face *f, TexList *tex, const uint32_t *tag)
{
    void (*on_set)(void *, int32_t) = f->on_set;
    void (*on_rand)(void *, int) = f->on_rand;
    void (*on_step)(void *, const void *, float, float) = f->on_step;
    void *user = f->user;
    memset(f, 0, sizeof *f);
    f->on_set = on_set, f->on_rand = on_rand, f->on_step = on_step, f->user = user;
    f->tex = tex;
    f->eye_a = 2, f->eye_b = 1, f->mouth = 0, f->blinks = 1;
    for (uint32_t i = 0; i < tex->n; i++) {   /* 0x47c410: the last entry with each tag */
        if (tag[i] == 3000) f->mouth = (int32_t)i;
        if (tag[i] == 3001) f->eye_a = (int32_t)i;
        if (tag[i] == 3002) f->eye_b = (int32_t)i;
    }
    for (int k = 0; k < 5; k++) f->hold[k].timer = -1.0f, f->hold[k].anim = -1;   /* 0x47c4c0 */
    f->state = -1;   /* +0x0c is not initialised, and the original's runs show 0x47bef0 resetting every new face */
    face_reset(f);
}

void face_expr(Face *f, int32_t expr, float t)
{
    if (expr == 9) {
        face_rest(f);
        f->state = 3;
        f->talk = 0;
        f->talk_timer = 0;
        return;
    }
    f->timer = t;
    f->state = 2;
    face_set(f, expr);
}

/* 0x47c310: shut the eyes for 0.2 s when the timer runs out; a new run of blinks draws its length (rand() % 8: 0 -> 3,
 * 1..2 -> 2, else 1); open again for (rand()/32767 + 1) x 2 s, or 0.1 s while the run goes on */
static void blink(Face *f)
{
    if (!f->closed) {
        if (f->timer > 0) return;
        face_set(f, 1);
        f->timer = 0.2f;
        f->closed = 1;
        if (f->blinks > 0) return;
        f->blinks = 1;
        if (f->on_rand) f->on_rand(f->user, 8);
        uint32_t r = crt_rand() % 8;   /* 0x41ffc0(8) */
        if (r == 0) f->blinks = 3;
        else if (r < 3) f->blinks = 2;
        return;
    }
    if (f->timer > 0) return;
    face_set(f, 0);
    if (f->on_rand) f->on_rand(f->user, 0);
    f->timer = ((float)crt_rand() / 32767.0f + 1.0f) * 2.0f;   /* 0x41fff0, 0x4bb250 */
    f->closed = 0;
    if (--f->blinks > 0) f->timer = 0.1f;
}

void face_tick(Face *f, float dt, float own_dt, int32_t anim)
{
    static const int8_t talk[9] = { 8, 7, 8, 4, 7, 8, 7, 8, 4 };   /* mouth frames 4, 3, 4, 0, 3, 4, 3, 4, 0 */
    if (!f->tex || f->tex->n < 1) return;
    if (f->on_step) f->on_step(f->user, f, dt, own_dt);
    const int32_t idx[3] = { f->mouth, f->eye_b, f->eye_a };
    int held = 0;
    for (int k = 0; k < 5; k++) {   /* 0x47c4e0, then 0x47c580: while any hold runs, nothing else */
        if (!(f->hold[k].timer > 0)) continue;
        f->hold[k].timer -= dt;
        if (!(f->hold[k].timer > 0) || f->hold[k].anim != anim) {
            f->hold[k].timer = 0;
            if (k < 3) show(f, idx[k], 0);
        }
    }
    for (int k = 0; k < 5; k++) held |= f->hold[k].timer > 0;
    if (held) return;
    f->timer -= dt;
    switch (f->state) {
    case 0: blink(f);   /* fall through: the timer is never left at 0 or below in state 0 */
    case 1:
    case 2:
        if (!(f->timer > 0)) face_rest(f);
        break;
    case 3:
        blink(f);
        f->unused1c = 0;
        f->talk_timer -= own_dt;   /* [0x50d174]+0x28, not [0x55a110] */
        if (!(f->talk_timer > 0)) {
            if (++f->talk >= 9) f->talk = 0;
            face_set(f, talk[f->talk]);
            f->talk_timer += 0.1f;   /* 0x4bb240 */
        }
        break;
    }
}

int face_msg(Face *f, uint32_t id, const uint32_t *arg, uint32_t nargs)
{
    switch (id) {
    case 450: face_expr(f, nargs > 1 ? (int32_t)arg[1] : 0, (float)(int32_t)(nargs > 2 ? arg[2] : 0) * 0.01f); return 1;
    case 451: face_reset(f); return 1;
    case 452: face_expr(f, 9, 0); return 1;
    }
    return 0;
}

void face_event(Face *f, const unsigned char *rec, int32_t anim)
{
    uint32_t k, frame;
    float t;
    memcpy(&k, rec, 4);
    memcpy(&t, rec + 4, 4);
    memcpy(&frame, rec + 8, 4);
    if (k == 3) {
        face_expr(f, 9, 1.0f);
        return;
    }
    if (k == 4) {
        face_reset(f);
        return;
    }
    if (k > 4) return;   /* the original writes past +0x5c */
    f->hold[k].timer = t;
    f->hold[k].anim = anim;
    if (k < 3 && f->tex) show(f, k == 0 ? f->mouth : k == 1 ? f->eye_b : f->eye_a, frame);
}
