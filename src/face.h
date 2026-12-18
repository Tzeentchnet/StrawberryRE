/* face.h - an instance's texture list (inst+0x120/0x124) and the face controller of the player and the friends
 * (ROADMAP Phase 5, docs/FACE.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FACE_H
#define FACE_H
#include <stdint.h>

/* One entry of inst+0x124 (16 bytes): a material of the instance's model with more than one frame (the loader
 * 0x41db3a), and how this instance shows it. 0x4a9bc0 picks the frame when the instance is drawn */
typedef struct {
    uint32_t mat;            /* +0x00: the material (its first frame object in the original) */
    int32_t mode;            /* +0x04: 0 frame 0; 1..6 as the clock modes of FORMAT_MAT.md §5; 7 frame `frame` */
    float start;             /* +0x08: modes 1..6, the clock time the animation started */
    uint32_t frame;          /* +0x08: mode 7, the frame (the same field, as a u32) */
    float dur;               /* +0x0c: modes 1..6, the duration in s */
} TexEnt;

typedef struct {
    TexEnt *e;
    uint32_t n;              /* inst+0x120 */
} TexList;

/* The instance messages 21..25 of 0x43a7d0 (cases 16..19): 21 [inst, dir, t] plays every entry once, 23 [inst, dir,
 * t] loops it (dir 1 forward, 0 backward, 2 ping-pong; t in 1/100 s), 24 [inst] stops (mode 0), 25 [inst, k] shows
 * frame k. now = the clock's time (+0x20). Returns 1 when the message is one of these */
int tex_msg(TexList *l, uint32_t id, const uint32_t *arg, uint32_t nargs, float now);
/* 0x4a9bc0: the frame entry e shows at clock time now, counted from the material's first: modes 1..6 run over the n
 * frames of layer 0 (frame+0xc), mode 7 counts on through the layers; total = all the material's frames */
uint32_t tex_frame(const TexEnt *e, uint32_t n, uint32_t total, float now);

/* The face controller (0x47beb0 .. 0x47c640, 0x5c bytes; the player's at +0xc58, type 200's at +0x16c). The eyes
 * and the mouth are materials tagged 3001, 3002 and 3000 (FORMAT_MAT.md §3) whose frames it picks through mode 7 */
typedef struct {
    TexList *tex;            /* +0x00: the owner instance's list */
    int32_t state;           /* +0x0c: 0 blinking, 2 an expression for a time, 3 talking */
    uint8_t closed;          /* +0x10: the eyes are shut */
    int32_t blinks;          /* +0x14: blinks left in this run */
    float timer;             /* +0x18 */
    float unused1c;          /* +0x1c: zeroed, never read */
    int32_t talk;            /* +0x20: the step of the talking mouth, 0..8 */
    float talk_timer;        /* +0x24 */
    int32_t eye_a, eye_b;    /* +0x28 (tag 3001), +0x2c (3002): entry indices */
    int32_t mouth;           /* +0x30 (tag 3000) */
    struct { float timer; int32_t anim; } hold[5];   /* +0x34: an event's frame, held while the clip plays */
    void (*on_set)(void *user, int32_t k);           /* the port's log of each 0x47c090(k) (tools/facecmp.py) */
    void (*on_rand)(void *user, int kind);           /* and of each rand() of a blink: 8 the run, 0 the wait */
    /* and of each step 0x47bf60 past its texture check (0x47bf75), before the holds and the timer take dt: the
     * port's FT line (--face-log; tools/facecmp.py --frames) */
    void (*on_step)(void *user, const void *face, float dt, float own_dt);
    void *user;
} Face;

/* 0x47beb0: tag[i] = the tag of entry i's material. Then 0x47bef0 */
void face_init(Face *f, TexList *tex, const uint32_t *tag);
void face_reset(Face *f);                         /* 0x47bef0 */
void face_expr(Face *f, int32_t expr, float t);   /* 0x47bf20: 9 = talk, else expression expr (0x47c090) for t s */
/* 0x47bf60, once a frame: dt = the game's [0x55a110] (the holds, the timer), own_dt = the frame's own, the clock's
 * +0x28 (the talking mouth's timer, 0x47bff0), anim = the owner's animation (+0xd4) */
void face_tick(Face *f, float dt, float own_dt, int32_t anim);
/* 0x47c3d0, messages 450 [obj, expr, t in 1/100 s], 451 [obj], 452 [obj]; 1 = handled */
int face_msg(Face *f, uint32_t id, const uint32_t *arg, uint32_t nargs);
/* 0x47c5b0, a CSTM event of type 7 {u32 k, f32 seconds, u32 frame}: k 3 talks, 4 resets, 0..2 holds the mouth or
 * an eye on frame for seconds, or until anim changes */
void face_event(Face *f, const unsigned char *rec, int32_t anim);

#endif
