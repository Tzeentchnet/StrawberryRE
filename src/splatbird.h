/* splatbird.h - type 321, the splat bird (ROADMAP Phase 5, docs/SPLATBIRD.md): a bird flies at the camera with
 * a load of juice, splats it over the screen (the blots, src/particle.c), and the player presses up quickly to wipe
 * them off. Level_02 (two volumes) and Level_08 (one) start it with message 425.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SPLATBIRD_H
#define SPLATBIRD_H

#include <stdint.h>

/* what the class asks of the game; obj is an object's slot, -1 none */
typedef struct {
    void *ctx;
    /* the eye [0x55a118], the camera's forward [0x55a0f4] and up [0x55a0e8] (the unmirrored axes) */
    void (*cam)(void *ctx, float eye[3], float f[3], float u[3]);
    float (*fade)(void *ctx, int32_t obj);                    /* +0x78 */
    void (*set_fade)(void *ctx, int32_t obj, float v);
    /* +0xc = pos, +0x34.. = ax[0..2], re-celled there (0x413ab0(0)) */
    void (*place)(void *ctx, int32_t obj, const float pos[3], const float ax[3][3]);
    /* 0x4372c0(1, out, 0) on obj: its first marker node with bit 1, the node's first point; 0 = none */
    int (*marker)(void *ctx, int32_t obj, float p[3]);
    void (*detach)(void *ctx, int32_t obj);                   /* 0x413b10 */
    /* the start's: +8 |= 0x20 on both; the bird gets App+0x44's mocap (0x435900) and plays clip 1000 at speed 2,
     * queued 1000 x 3 (0x435d70); the load's +0xac = 0 */
    void (*fly)(void *ctx, int32_t bird, int32_t load);
    void (*sound)(void *ctx, int32_t id, int32_t obj, int stop);   /* 0x456200 / 0x456240 on [0x54515c]; obj -1: 2D */
    void (*splash)(void *ctx, const float at[3]);             /* 0x490350(at, 1, 0) */
    void (*blots)(void *ctx, int32_t n);                      /* 0x48f790(n) */
    void (*wipe)(void *ctx);                                  /* 0x48f8b0 */
    void (*blots_end)(void *ctx);                             /* 0x490310 */
    int (*blots_on)(void *ctx);                               /* [0x5cdab4] */
    void (*card)(void *ctx, int32_t i, float hold);           /* the dialogue holder's 0x45c6c0 */
    void (*card_out)(void *ctx);                              /* 0x45c750 */
    void (*card_stop)(void *ctx);                             /* 0x45cc30 */
    void (*voice)(void *ctx, uint32_t l1, uint32_t l2, uint32_t l3);   /* 0x471c80(l1, l2, l3, -1) */
    void (*voice_end)(void *ctx);                             /* 0x471e60 */
    void (*voice_reset)(void *ctx);                           /* 0x471880 */
    int (*pressed)(void *ctx);                                /* 0x484210(2), up, on player 0's table */
    float (*clock)(void *ctx);                                /* [0x50d174]+0x20 */
} SplatHost;

/* the object (0x1e4 bytes, ctor 0x456d20 sets [0x545184]); the offsets are the original's */
typedef struct {
    int32_t slot;           /* the object itself; -1 = none */
    int32_t bird, load;     /* +0x178, +0x17c: message 425's two objects */
    int32_t hidden;         /* +0x180: message 426's object (+8 bit 0x20, detached; nothing else reads it) */
    float v16c[3];          /* +0x16c: zeroed by the start (0x490880), read by nothing here */
    float p0[3];            /* +0x184: the start, 1200 ahead of the eye in xz and 400 up */
    float mid[3];           /* +0x190: halfway to end, 100 below it */
    float end[3];           /* +0x19c: 100 ahead of the eye and 50 up, again each frame */
    float t;                /* +0x1a8: the state's clock */
    int32_t presses;        /* +0x1ac */
    float press_at;         /* +0x1b0: the clock of the last press (-1) */
    float lvl;              /* +0x1b4: how far wiped, 1 = clean (the blots' wipe follows it) */
    float vel;              /* +0x1b8: + 0.05 a press, - 0.3 a second; lvl += vel x 0.3 a frame */
    float k1bc;             /* +0x1bc: -1 at the start, read by nothing */
    float blink;            /* +0x1c0: the prompt's clock (0x457a40) */
    uint8_t hide;           /* +0x1c4: the prompt is off */
    int32_t ch_n;           /* +0x1c8: the bird's calls (0x463070): left in the burst */
    float ch_t;             /* +0x1cc: to the next */
    int32_t ch_obj;         /* +0x1d0 */
    uint8_t ch_bird;        /* +0x1d4: 1, the bird's calls 0x35..0x38 */
    int32_t state;          /* +0x1d8: 0 idle, 1 the flight in, 2 the dive, 3 the splat's 0.15 s, 4 the wipe, 5 wiped,
                             * 6 given up */
    float load_at[3];       /* the load's +0xc as the last placement set it */
} SplatBird;

void sbird_init(SplatBird *s, int32_t slot);   /* the ctor and slot 1 (0x456e40) */
/* slot 2 0x456e70: the stop (also from the respawn, 0x44b88d) */
void sbird_stop(SplatBird *s, const SplatHost *h);
/* message 425 [owner, bird, load] (0x456ef0 -> 0x457490); 0 keeps the last */
void sbird_start(SplatBird *s, const SplatHost *h, int32_t bird, int32_t load);
/* 0x456fa0 from Game::Frame 0x403133 (after type 111's 0x45e450 and the holder's 0x45cc10, before the walk), with
 * the game's dt [0x55a110] */
void sbird_tick(SplatBird *s, const SplatHost *h, float dt);
/* 0x457a40 from 0x402d10 (after 0x44cac0): in state 4 the prompt blinks, 0.2 s on and off; 1 = drawn this frame
 * (sprite 80 at (320, 240), 2.5 x 0.7, 0xfe808080, 0x107: 0x45da70) */
int sbird_prompt(SplatBird *s, float dt);

/* 0x457690: end and mid from the eye */
void sbird_points(SplatBird *s, const float eye[3], const float f[3], const float u[3]);
/* 0x4577a0's bird: at the curve's point t of P (0x4aa2a0), axis 1 away from the eye in xz, axis 2 up */
void sbird_pose(const float P[4][3], float t, const float eye[3], float pos[3], float ax[3][3]);

#endif
