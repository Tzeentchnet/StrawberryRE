/* dialog.c - type 110, the dialogue cards (vtable 0x4bd5c4; docs/DIALOG.md). One holder per level ([0x558638], set by
 * its ctor 0x45c4a0): message 372 hands it the friends' objects as cards; 373 shows one in front of the camera, where
 * it plays MocapCha's intro (clip 19), talks over clip 20 with the clips 375 queued, and leaves with clip 23.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "dialog.h"
#include "ekovm.h"
#include <math.h>
#include <string.h>

enum { CLIP_INTRO = 1019, CLIP_TALK = 1020, CLIP_OUTRO = 1023 };
#define BLEND_T 0.3f         /* 0x3e99999a */
#define TALK_LEAD 0.25f      /* 0x4bbf5c: the face starts talking this long before the intro's end */

static void say(const Dialog *d, const DialogHost *h, const char *tag, int32_t a, float f)
{
    (void)d;
    if (h->log) h->log(h->user, tag, d->cur, a, f);
}

void dialog_reset(Dialog *d, int32_t self)
{
    memset(d, 0, sizeof *d);
    for (int k = 0; k < DIALOG_CARDS; k++) d->card[k] = -1;
    d->cur = -1;
    d->self = self;   /* +0x298 = 35.0 (0x420c0000) is set too and read nowhere in the class */
}

static int card_of(const Dialog *d, const DialogHost *h, DialogCard *c)
{
    memset(c, 0, sizeof *c);
    return d->cur >= 0 && h->card(h->user, d->cur, c) && c->st && c->md;
}

/* 0x45cdb0 / 0x45cd60: the speaker's face talks (0x47bf20(9, 0)) or is reset (0x47bef0) when its class word (slot 8,
 * +0x164) has kind 1 or 2 and sub-kind 0x40: the friends' type 200 */
void dialog_face(const Dialog *d, const DialogHost *h, int talk, const char *tag)
{
    DialogCard c;
    say(d, h, tag, 0, 0);
    if (!card_of(d, h, &c) || !c.face) return;
    if (talk) face_expr(c.face, 9, 0);
    else face_reset(c.face);
}

static void face_talk(const Dialog *d, const DialogHost *h, int talk)
{
    dialog_face(d, h, talk, talk ? "DTALK" : "DRESET");
}

/* 0x45c6c0: card i, held hold s after its intro */
static void start(Dialog *d, const DialogHost *h, int32_t i, float hold, float now)
{
    if (d->state != 0 && d->cur >= 0) h->detach(h->user, d->cur);
    d->state = 1;
    d->cur = i >= 0 && i < DIALOG_CARDS ? d->card[i] : -1;
    say(d, h, "DSTART", i, hold);
    DialogCard c;
    if (card_of(d, h, &c)) {
        anim_play(c.st, c.md, now, 1.0f, CLIP_INTRO, CLIP_TALK, CLIP_TALK, CLIP_TALK);
        d->intro = anim_pass_len(c.st, c.md, CLIP_INTRO);
    } else
        d->intro = -1;   /* the original would read through a null card */
    d->hold = hold;
    d->nqueue = 0;
}

void dialog_start(Dialog *d, const DialogHost *h, int32_t i, float hold, float now)
{
    start(d, h, i, hold, now);
}

/* 0x45c750: the outro, held for its length */
static void outro(Dialog *d, const DialogHost *h, float now)
{
    DialogCard c;
    say(d, h, "DOUTRO", 0, 0);
    if (card_of(d, h, &c)) {
        anim_play(c.st, c.md, now, 1.0f, CLIP_OUTRO, -1, -1, -1);
        if (c.st->blend) {
            ani_blend_start(c.st->blend, BLEND_T, now);
            say(d, h, "DBLEND", 0, BLEND_T);
        }
        d->hold = anim_pass_len(c.st, c.md, CLIP_OUTRO);
    } else
        d->hold = -1;
    d->state = 3;
    face_talk(d, h, 0);
}

/* 0x45cc30 (374, and types 321 / 111 through 0x456e70 and 0x456fa0) */
static void stop(Dialog *d, const DialogHost *h)
{
    if (d->state != 0 && d->cur >= 0) h->detach(h->user, d->cur);
    d->state = 0;
}

void dialog_outro(Dialog *d, const DialogHost *h, float now) { outro(d, h, now); }
void dialog_stop(Dialog *d, const DialogHost *h) { stop(d, h); }

int dialog_msg(Dialog *d, const DialogHost *h, uint32_t id, const uint32_t *arg, uint32_t nargs, float now)
{
    switch (id) {
    case 372:   /* [holder, i, obj] (0x45c7df) */
        if (nargs >= 3 && arg[1] < DIALOG_CARDS) d->card[arg[1]] = (int32_t)(arg[2] & 0xffffff);
        return 1;
    case 373: {   /* [holder, i, t in 1/100 s] (0x45c853): held t x 0.01 - 1 s, at least 0 */
        if (nargs < 3) return 1;
        float t = eko_arg_k(arg[2], 0.01f) - 1.0f;
        start(d, h, (int32_t)arg[1], t < 0 ? 0 : t, now);
        return 1;
    }
    case 374:
        stop(d, h);
        return 1;
    case 375:   /* [holder, anim, t in 1/100 s] (0x45c8a2): played t s into the talk */
        if (nargs >= 3 && d->nqueue < DIALOG_QUEUE) {
            d->queue[d->nqueue].anim = (int32_t)arg[1];
            d->queue[d->nqueue].t = eko_arg_k(arg[2], 0.01f);
            d->nqueue++;
        }
        return 1;
    case 376:   /* [holder] (0x45c8dc): a talk ends now */
        if (d->state == 2) d->hold = 0;
        return 1;
    }
    return 0;
}

float dialog_scale(float fov)
{
    /* fsin and fcos are not rounded by the precision control: each tangent is their extended quotient, rounded to a
     * float once by fdivp (0x45ca70, 0x45ca8a), then the float quotient (0x45ca8c) */
    const double c175 = 0.30543258413672447;     /* 0x4bd5b8: 17.5 degrees */
    float tan17 = (float)(sin(c175) / cos(c175));
    float x = fov * 0.00872664526f;              /* 0x4bd59c: pi / 360 */
    float tx = (float)(sin(x) / cos(x));
    return tx / tan17;
}

void dialog_place_parts(const DialogCam *cam, DialogPlace *pl)
{
    float s = dialog_scale(cam->fov);
    const float *c0 = cam->c[0], *c1 = cam->c[1], *c2 = cam->c[2];
    for (int r = 0; r < 3; r++) {
        pl->ax[0][r] = c0[r] * -1.0f;   /* +0x34 = c0 x [0x4bbd94] */
        pl->ax[1][r] = c2[r];           /* +0x40 */
        pl->ax[2][r] = c1[r];           /* +0x4c */
        float p = cam->eye[r];
        p += 100.0f * s * c0[r];   /* 0x4ce388 */
        p += -190.0f * s * c1[r];  /* 0x4ce38c */
        p += 540.0f * c2[r];       /* 0x4ce390 */
        pl->pos[r] = p;
    }
    pl->sc[0] = s, pl->sc[1] = 1.0f, pl->sc[2] = s;   /* +0x58, +0x5c, +0x60 */
}

void dialog_place(const DialogCam *cam, float rows[3][4])
{
    DialogPlace pl;
    dialog_place_parts(cam, &pl);
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) rows[r][k] = pl.ax[k][r] * pl.sc[k];
        rows[r][3] = pl.pos[r];
    }
}

static void place(const Dialog *d, const DialogHost *h, const DialogCam *cam, float dt, float now)
{
    float rows[3][4];
    if (d->cur < 0) return;
    dialog_place(cam, rows);
    h->place(h->user, d->cur, rows, cam->eye, now);   /* then +0x64 = 0, the pose (slot 3), +0x78 = 10 */
    if (h->trace) {
        DialogPlace pl;
        dialog_place_parts(cam, &pl);
        h->trace(h->user, d, cam, &pl, dt);
    }
}

/* 0x45cb80: each queued clip whose time runs out starts, the talk loop queued behind it */
static void play_queue(Dialog *d, const DialogHost *h, float dt, float now)
{
    for (int32_t k = 0; k < d->nqueue; k++) {
        if (!(d->queue[k].t > 0)) continue;
        d->queue[k].t -= dt;
        if (d->queue[k].t > 0) continue;
        DialogCard c;
        say(d, h, "DQUEUE", d->queue[k].anim, 0);
        if (!card_of(d, h, &c)) continue;
        anim_play(c.st, c.md, now, 1.0f, d->queue[k].anim, CLIP_TALK, CLIP_TALK, CLIP_TALK);
        if (c.st->blend) {
            ani_blend_start(c.st->blend, BLEND_T, now);
            say(d, h, "DBLEND", 0, BLEND_T);
        }
    }
}

void dialog_tick(Dialog *d, const DialogHost *h, const DialogCam *cam, float dt, float now)
{
    switch (d->state) {
    case 1: {
        int before = d->intro > TALK_LEAD;
        d->intro -= dt;
        if (!(d->intro > TALK_LEAD) && before) face_talk(d, h, 1);
        if (!(d->intro > 0)) d->state = 2;
        place(d, h, cam, dt, now);
        break;
    }
    case 2:
        play_queue(d, h, dt, now);
        d->hold -= dt;
        if (!(d->hold > 0)) outro(d, h, now);
        place(d, h, cam, dt, now);
        break;
    case 3:
        d->hold -= dt;
        if (!(d->hold > 0)) {
            if (d->cur >= 0) h->detach(h->user, d->cur);
            say(d, h, "DEND", 0, 0);
            d->state = 0;
            break;
        }
        place(d, h, cam, dt, now);
        break;
    }
}
