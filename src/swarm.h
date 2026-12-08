/* swarm.h - type 320, the swarm of birds or bats she has to catch (ROADMAP Phase 5, docs/TOOLS.md §6): the class
 * object (ctor 0x45ce10, vtable 0x4bd654, one at most: [0x558654]), its handler 0x45d0f0 (messages 415..419) and its
 * tick 0x45d190, which Game::Frame runs after the objects' walk (0x403154). While it waits for her catches (state 2)
 * it puts her in her catch mode (+0xd18, 0x454d10) and hurts her every 2 s she catches none (her slot 36, 0x453c70).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SWARM_H
#define SWARM_H
#include <stdint.h>

#define SWARM_MAX 10

/* one listed object, 0x38 bytes from +0x16c */
typedef struct {
    int32_t obj;        /* +0x00: the object (415's or 416's) */
    float off[3];       /* +0x04: where it flies to, from her feet */
    float dir[3];       /* +0x10: its heading, flat and normalized */
    float retarget;     /* +0x1c: the seconds before a new offset; 7 in state 3 (no new offset) */
    int32_t chat_n;     /* +0x20: 0x463070's calls left in the burst */
    float chat_t;       /* +0x24: the seconds to its next call */
    float wings;        /* +0x30: the seconds before its wing sound 0x34 starts (0.001 .. 1 s from 417) */
    uint8_t bird;       /* +0x34 (and +0x2c): 1 from 415 (a bird, calls 0x35..0x38), 0 from 416 (a bat, 0x39..0x3b) */
} SwarmObj;

typedef struct {
    uint8_t alive;      /* [0x558654]: a type 320 exists (message 1200 made one) */
    SwarmObj e[SWARM_MAX];
    int32_t n;          /* +0x39c */
    int32_t left;       /* +0x3a0: the catches still asked for (417's n) */
    int32_t state;      /* +0x3a4: 0 idle, 1 coming (2 s), 2 waiting for her catches, 3 leaving (3 s) */
    float hurt_t;       /* +0x3a8: state 2's clock to the next hurt */
    float state_t;      /* +0x3ac: states 1 and 3's time left */
    float caught;       /* +0x3b0: the clock ([0x50d174]+0x20) at 417 and at her last catch */
    float started;      /* +0x3b4: the clock at 417 */
    float blink_t;      /* +0x3b8: 0.2 s per blink of the icon */
    uint8_t blink;      /* +0x3bc: the icon hidden this blink */
    /* what state 2 drew this frame (0x45da10): the icon 0x50 at her feet + 200 up, unless it blinks */
    uint8_t icon;
    float icon_at[3];
} Swarm;

typedef struct {
    void *ctx;
    int (*get)(void *ctx, int32_t obj, float p[3]);         /* its +0xc; 0 = no such object */
    void (*set)(void *ctx, int32_t obj, const float p[3]);  /* +0xc written */
    /* +0x34, +0x40, +0x4c (the matrix 0x45d889 writes; its scale kept) */
    void (*axes)(void *ctx, int32_t obj, const float x[3], const float y[3], const float z[3]);
    void (*attach)(void *ctx, int32_t obj);         /* 0x413a50(0): at its +0xc */
    void (*detach)(void *ctx, int32_t obj);         /* 0x413b10 */
    void (*fly)(void *ctx, int32_t obj);            /* 0x435d70(obj, 2, 1000, 1000, 1000, 1000): clip 1000 looped */
    void (*sound)(void *ctx, int32_t id, int32_t obj);        /* 0x456200(id, obj) */
    void (*sound_stop)(void *ctx, int32_t id, int32_t obj);   /* 0x456240(id, obj) */
    const float *(*feet)(void *ctx);                /* her slot 38 (0x453820): +0x240 */
    void (*catch_mode)(void *ctx, int on);          /* her 0x454d10(on) */
    void (*hurt)(void *ctx);                        /* her slot 36 (0x453c70) with {0, 0, 0, .., 1.0, kind 0, -1} */
} SwarmHost;

void swarm_reset(Swarm *s);                       /* the level's load: no type 320 */
void swarm_make(Swarm *s);                        /* message 1200 [obj, 320]: the ctor 0x45ce10 */
/* 0x45cfc0: obj listed (415: bird = 1, 416: 0); the caller has done its +8, +0xac, mocap, +0x128 and detach */
void swarm_add(Swarm *s, int32_t obj, int bird);
/* 0x45d430, message 417 [owner, n] */
void swarm_start(Swarm *s, const SwarmHost *h, int32_t n, float clock);
/* 0x45d960, message 418 [owner] and her last catch: from state 2, state 3 and the objects fly off */
void swarm_dismiss(Swarm *s);
/* the swarm's slot 2 (0x45cf70), from state 3's end and LoadLevel's 0x44b87e: every object detached, its wing
 * sound 0x34 stopped, state 0 */
void swarm_stop(Swarm *s, const SwarmHost *h);
/* 0x45d910, from her catch (0x454d40): one fewer to catch; at 0 her catch mode ends and the swarm leaves */
void swarm_caught(Swarm *s, const SwarmHost *h, float clock);
/* 0x45d190 with the game frame's dt ([0x55a110]) and clock */
void swarm_tick(Swarm *s, const SwarmHost *h, float dt, float clock);

#endif
