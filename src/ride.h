/* ride.h - the mini-games' ride (MG_01, MG_03, MG_05, MG_06): the player's mode while her +0xa78 holds a trajectory
 * (docs/MINIGAME.md). Message 335 [player, inst] starts it on the instance's trajectory (0x47dea0); from then her
 * update 0x451e10 runs 0x47e2f0 and 0x451ce0 and nothing else of her own frame: she follows the curve at the speed of
 * message 336, steered to its side and up and down by the arrows, faster with the jump button, hopping on message 337,
 * crashing into the walls. The forks (type 330, vtable 0x4bb44c) slow her down to a choice of two branches.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef RIDE_H
#define RIDE_H
#include <stdint.h>

#define RIDE_POLY 46   /* +0xa7c: three Catmull-Rom spans of 16 points, their ends shared (0x2e) */
#define FORK_MAX 8

typedef struct {
    uint8_t on;             /* +0xa78 set */
    const float (*path)[3]; /* +0xa78: the trajectory's points (inst+0x8c, FORMAT_INS.md §4) */
    int32_t npath;
    float poly[RIDE_POLY][3];   /* +0xa7c: the curve about her segment, made again each frame */
    float pt[3];            /* +0xa80: her point on the trajectory */
    float turn;             /* +0xa8c: the turn's clock, in steps of 0.002 s */
    float speed;            /* +0xa90: message 336's, 900 at the start */
    float boost;            /* +0xa94: 1 .. 1.25, the jump button's */
    float side;             /* +0xa98: her offset across the curve, within +-(+0xb24) */
    float height;           /* +0xadc: her offset up, +0xb20 .. +0xb1c (+0xb20 at the start) */
    float hmax, hmin;       /* +0xb1c, +0xb20 */
    float smax;             /* +0xb24: -200 (-400 on MG_05) */
    float probe[3];         /* +0xb28: the wall test's centre from her feet */
    float radius, up;       /* +0xb34, +0xb38: the wall test's body */
    float wait;             /* +0xb40: no crash again while above 0 (1 s after one) */
    float lt, rt;           /* +0xb44, +0xb48: the seconds left / right were held, up to +0xb50 */
    float sspeed;           /* +0xb4c: the side's speed */
    float ramp;             /* +0xb50: 0.2 */
    float ut, dn;           /* +0xb54, +0xb58: up / down, up to +0xb60 */
    float vspeed;           /* +0xb5c: the height's speed */
    float vramp;            /* +0xb60: 0.2 */
    float fov;              /* +0xb64: 80, times the boost (0x40bf80) */
    int32_t engine;         /* +0xb68: the engine's loop (0x45ef40), its voice + 1, 0 none */
    float snd_up, snd_down; /* +0xb6c, +0xb70: the game clock of the boost's last sounds (0x53, 0x54) */
    float side_t;           /* +0xb74: the side's sounds wait while above 0 */
    float hop;              /* +0xb78: the hop's height */
    int32_t hop_state;      /* +0xb7c: 0 none, 1 up, 2 on top, 3 down (0x47f7b0) */
    float hop_t;            /* +0xb80 */
    float length;           /* +0xb88: the trajectory's length but its last segment */
    /* the progress bar of 0x47f9b0, which her frame draws: the distance along the trajectory, set by the frame */
    float dist;
    uint8_t drawn;          /* the frame ran: draw the bar and, at time 0, the text of 0x4598f0 */
    /* 0x47f29b, each frame: her new facing [0x559aa0] and her point +0xa80 [0x559ac0], which type 8's particles
     * read (docs/PARTICLE.md §11) */
    float fx_dir[3], fx_pt[3];
} Ride;

/* type 330 (vtable 0x4bb44c, 6 instances: MG_01 3, MG_06 3), the list 0x55866c (count 0x558694) */
typedef struct {
    uint32_t slot;
    int32_t state;          /* +0x16c: 0 idle, 1 the choice, 2 the fade out, 3 the fade in, 4 done */
    float speed_from;       /* +0x194: her speed, which 0x45e1b0 writes each frame */
    float t;                /* +0x18c */
    uint8_t right;          /* +0x190: the choice, her side > 0 (0x47f930), 1 at the start */
    uint8_t blink;          /* +0x191 */
    float blink_t;          /* +0x198 */
    uint32_t img;           /* +0x188: message 397's picture (0x4282c0) */
    uint32_t branch[2];     /* +0x180, +0x184: message 396's objects (left, right) */
    float fade;             /* the black quad's alpha of this tick (0x45e260), < 0 none */
    uint8_t overlay;        /* state 1 drew its choice (0x45de60) */
    float overlay_y;        /* its height */
} Fork;

typedef struct {
    Fork f[FORK_MAX];
    int n;
    /* the camera's snaps, for the host to run and clear: 0x40ca00 (396, kind 2 where the eye is) and 0x40c800 (the
     * end of state 2, kind 6 behind her) */
    uint8_t cam_hold, cam_circle;
} Forks;

typedef struct {
    void *ctx;
    int level;                                              /* App+0x3f0: 1 MG_01, 5 MG_03, 10 MG_05, 12 MG_06 */
    float clock;                                            /* the game clock [0x50d174]+0x20 */
    int (*down)(void *ctx, int act);                        /* 0x4841d0 */
    int (*pressed)(void *ctx, int act);                     /* 0x484210 */
    float (*value)(void *ctx, int act);                     /* 0x4842a0 */
    void (*post)(void *ctx, int32_t req);                   /* her controller's slot 4 (+0x7dc vtable +0x10) */
    void (*reset)(void *ctx);                               /* its +0x18 */
    void (*sound)(void *ctx, int32_t id);                   /* 0x456200(id, 0) */
    int32_t (*sample)(void *ctx, int32_t k);                /* 0x4711e0(k): the 1130 table's sample k, -1 none */
    void (*blend)(void *ctx, float t);                      /* 0x442390(0, t) on her blender */
    void (*set_fov)(void *ctx, float fov);                  /* 0x40bf80(0, fov) */
    int (*project)(void *ctx, const float p[3], float out[2]);   /* 0x413790: 0..1 of the screen */
    int (*wall)(void *ctx, const float c[3], float r, float up);  /* 0x414e10(c, r, up, 0, -1, 0): the hit type */
    void (*crash)(void *ctx);                               /* 0x401e20(0.5, 0x80ffffff) and the seeds 0x465b70 */
    void (*shake)(void *ctx);                               /* 0x489570(0, 0.5, 30), MG_05 */
    int (*rnd)(void *ctx, int n);                           /* 0x41ffc0(n): rand() % n */
    void (*wake)(void *ctx, const float v[3]);              /* 0x49b930(her, v), MG_01 / MG_06: the wake */
    void (*play)(void *ctx, int32_t s, float vol, float pitch);   /* 0x45ef00(s, vol, pitch): 2D, group 0 */
    int (*hit)(void *ctx, uint32_t mask);                   /* 0x4353f0(out, mask, 2) on the object [0x4ec204] names:
                                                             * one of its mesh or marker nodes has N+0xc & mask */
    /* 0x45ef40(sample, volume, pitch, -1) of event ev's sample at its volume x 0.01: 2D, group 0, looping; its voice
     * + 1, 0 none */
    int32_t (*loop)(void *ctx, int32_t ev, float pitch);
    void (*pitch)(void *ctx, int32_t voice, float p);       /* [0x50bb88]'s slot 0x2c (0x42e090): the voice's pitch */
} MgHost;

/* the HUD's ring (0x4908b0's +0, +0x10, +0x14), which the frame sets */
typedef struct {
    float alpha;
    float x, y;
} RideRing;

/* message 335 (0x47dea0): onto the trajectory; she is placed at its point 3, 200 along it, facing along it */
void ride_start(Ride *r, const float (*path)[3], int32_t n, int level, const MgHost *h, float pos[3],
                float face[3], float *time);
/* message 337 (0x47f750): the hop */
void ride_hop(Ride *r, const MgHost *h);
/* 0x47e2f0, her frame while she rides: hold = her +0x278 (counted down here), pos and face hers (S+0x10), scale her
 * +0x58..+0x60; ring the HUD's; time her +0xb84 */
void ride_frame(Ride *r, Forks *fk, const MgHost *h, float dt, float *hold, float pos[3], float face[3],
                float scale[3], float *time, RideRing *ring);

/* type 330 */
void fork_add(Forks *fk, uint32_t slot);
/* messages 395 [fork], 396 [fork, a, b], 397 [fork, img]; hold her +0x278; 1 when handled */
int fork_msg(Forks *fk, uint32_t slot, uint32_t id, const uint32_t *args, uint32_t nargs, float *hold);
/* the forks' tick (0x45e2c0 -> 0x45db10, Game::Frame), dt the frame's; side her +0xa98; the branch's position by
 * its slot */
void fork_tick(Forks *fk, Ride *r, float dt, const float *(*branch_pos)(void *ctx, uint32_t slot), void *ctx);

#endif
