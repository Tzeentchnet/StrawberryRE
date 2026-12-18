/* dialog.h - type 110, the dialogue cards: a friend (a type-200 object) shown in front of the camera while she
 * speaks (vtable 0x4bd5c4, 0x45c4a0 .. 0x45ce00; ROADMAP Phase 5, docs/DIALOG.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DIALOG_H
#define DIALOG_H
#include <stdint.h>
#include "level/level.h"
#include "face.h"

#define DIALOG_CARDS 6       /* +0x16c: the reset clears six */
#define DIALOG_QUEUE 32      /* +0x184 .. +0x284: entries past 32 would run into the count */

/* The camera object as 0x45c920 reads it: 0x4d6300 when the viewport is the render camera's (0x40c280), else the
 * viewport's (0x40c070 / 0x40c190 / 0x40c130). Rows +0xc..+0x2c and position +0x30; in the viewer's terms (camera_axes)
 * c[0] = -right (up x forward), c[1] = up, c[2] = forward */
typedef struct {
    float fov;               /* +0x04: degrees across at 4:3, 70 in the game */
    float eye[3];            /* +0x30 */
    float c[3][3];           /* +0x0c */
} DialogCam;

struct Dialog;
struct DialogPlace;

/* What a card is to the holder: its clock, model and face (type 200's +0x16c, NULL = none) */
typedef struct {
    InsAnimState *st;
    const InsModel *md;
    Face *face;
} DialogCard;

typedef struct {
    void *user;
    int (*card)(void *user, int32_t slot, DialogCard *c);   /* 0 = no such object */
    void (*detach)(void *user, int32_t slot);                /* 0x413b10 */
    /* 0x45c920: the card's world matrix (column vectors, the scale in the axes) and the position it is re-celled at
     * (0x413ab0 runs while +0xc is still the camera's); then it poses the card (+0x64 = 0, slot 3), which fills
     * its blender's slots */
    void (*place)(void *user, int32_t slot, const float rows[3][4], const float cell[3], float now);
    void (*log)(void *user, const char *tag, int32_t card, int32_t a, float f);   /* tools/dialcmp.py; may be NULL */
    /* each placement once the card is posed (0x45cb6d): the camera it read, the card's +0xc, axes and scales, the
     * holder's dt (tools/dialcmp.py --frames); may be NULL */
    void (*trace)(void *user, const struct Dialog *d, const DialogCam *cam, const struct DialogPlace *pl, float dt);
} DialogHost;

/* 0x45c920's writes to the card: +0xc the position, +0x34 / +0x40 / +0x4c the axes -c0, c2, c1, +0x58.. the scales
 * (s, 1, s); the world matrix is each axis times its scale */
typedef struct DialogPlace {
    float pos[3];
    float ax[3][3];
    float sc[3];
} DialogPlace;

typedef struct Dialog {
    int32_t card[DIALOG_CARDS];  /* +0x16c: object slots, -1 = none (the original's 0) */
    struct {
        int32_t anim;            /* +0x184 + 8k */
        float t;                 /* +0x188 + 8k: seconds into the talk, then <= 0 once played */
    } queue[DIALOG_QUEUE];
    int32_t nqueue;              /* +0x284 */
    int32_t cur;                 /* +0x288: the card shown, -1 = none */
    int32_t state;               /* +0x28c: 0 none, 1 the intro (1019), 2 the talk (1020 and the queue), 3 the outro */
    float intro;                 /* +0x290: what is left of the intro */
    float hold;                  /* +0x294: the talk's time left, then the outro's */
    int32_t self;                /* the holder's own slot (logs) */
} Dialog;

void dialog_reset(Dialog *d, int32_t self);   /* the ctor 0x45c4a0 and the reset (slot 1) 0x45c590 */
/* the handler 0x45c7c0, messages 372 .. 376 (arg[0] the holder); 372's binding of the card (MocapCha, the blender,
 * +8 and +0x128 bit 0x20, the detach) is the host's. 1 = handled */
int dialog_msg(Dialog *d, const DialogHost *h, uint32_t id, const uint32_t *arg, uint32_t nargs, float now);
/* 0x45c6c0(i, hold), called directly by the gift's butterfly (type 111's 0x45e450, docs/COLLECT.md §7): card i,
 * held hold s after its intro (no floor at 0, unlike 373's) */
void dialog_start(Dialog *d, const DialogHost *h, int32_t i, float hold, float now);
/* 0x45c750, the outro, and 0x45cc30, the stop (374), as type 321 calls them directly (src/splatbird.c) */
void dialog_outro(Dialog *d, const DialogHost *h, float now);
void dialog_stop(Dialog *d, const DialogHost *h);
/* 0x45c5c0, from Game::Frame 0x40316d after the objects' ticks: dt = the frame's (0x55a110) */
void dialog_tick(Dialog *d, const DialogHost *h, const DialogCam *cam, float dt, float now);
/* 0x45cdb0 (talk) / 0x45cd60 (reset) on the current card's face; tag names the caller in the log (DTALK / DRESET for
 * the holder's own, VTALK / VRESET for the voice controller's, src/voice.c) */
void dialog_face(const Dialog *d, const DialogHost *h, int talk, const char *tag);
/* 0x45c920's matrix: the card 540 in front of the eye, 100 s to the side and 190 s down, its axes (-c0, c2, c1) scaled
 * (s, 1, s), s = tan(fov / 2) / tan(17.5 degrees) */
void dialog_place(const DialogCam *cam, float rows[3][4]);
/* the same as the card's fields (the axes unscaled), in 0x45c920's order of operations */
void dialog_place_parts(const DialogCam *cam, DialogPlace *pl);
/* s = tan(fov / 2) / tan(17.5 degrees) as 0x45c920 and 0x45bea0 compute it in the x87 at 24 bits */
float dialog_scale(float fov);

#endif
