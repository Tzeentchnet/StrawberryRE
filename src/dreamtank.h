/* dreamtank.h - type 120, MG_04's game (ROADMAP Phase 5, docs/DREAMTANK.md): she rides a tank along the floor while
 * the lanes (conveyor belts) bring good and bad dreams past it; the tank takes those that come near, a good one
 * counting one and a bad one taking the difficulty's penalty off, and the game is won at the target. One instance
 * (vtable 0x4be2f0, 0xd60 bytes), its ctor 0x46aa70 sets [0x5595e0].
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DREAMTANK_H
#define DREAMTANK_H

#include <stdint.h>
#include "particle.h"

#define TANK_POOL 30    /* +0x180 and +0x1fc: 30 slots each (0x46ab68's rep stosd) */
#define TANK_ITEMS 60   /* +0x278 .. +0xcc8, 0x2c bytes each */

/* what the class asks of the game; an object is a slot, -1 none */
typedef struct {
    void *ctx;
    void (*eye)(void *ctx, float e[3]);                     /* [0x55a118] */
    void (*her)(void *ctx, float p[3]);                     /* player 0's +0xc (0x44cab0(0)) */
    float (*her_hold)(void *ctx);                           /* her +0x278 */
    void (*her_hold_set)(void *ctx, float t);               /* 0x454b30(t) on player 0 */
    int (*down)(void *ctx, int code);                       /* 0x4841d0(code) on her +0x3e4: 1 right, 0 left */
    /* 0x4372c0(1, out, 0): the first marker node with bit 1, its first point; 0 = none */
    int (*marker)(void *ctx, int32_t obj, float p[3]);
    /* 0x46b3f0's: obj gets from's +0xc and axes (+0x34, +0x40, +0x4c) and is re-celled (0x413ab0(0)) */
    void (*place)(void *ctx, int32_t obj, int32_t from);
    void (*detach)(void *ctx, int32_t obj);                 /* 0x413b10 */
    void (*attach_at)(void *ctx, int32_t obj, const float p[3]);   /* 0x413a50(p); NULL: at its +0xc */
    void (*set_pos)(void *ctx, int32_t obj, const float p[3]);     /* +0xc */
    void (*pos)(void *ctx, int32_t obj, float p[3]);               /* its +0xc */
    /* 0x435d70(obj, speed, a, b, c, d), then on a catch and in the tank's moves 0x442390(0.3) when it has a blender
     * (+0x90): blend 1 */
    void (*play)(void *ctx, int32_t obj, float speed, int32_t a, int32_t b, int32_t c, int32_t d, int blend);
    float (*pass_len)(void *ctx, int32_t obj, int32_t clip);   /* 0x435e30 */
    /* the lanes' messages from the start, straight to their handler: 4 [obj, 0, 1, n], 23 [obj, 1, n], 5, 24 */
    void (*lane)(void *ctx, int32_t obj, uint32_t id, int32_t a, int32_t b, int32_t c);
    /* message 386's object (0x46b266): App+0x4c's mocap, +8 |= 0x20, +0x128 |= 0x61, one shadow (+0x13c = 1, +0x140
     * = 0, +0x144 = 1), its blender (0x4348d0), detached, clip 1000 at 2.5 queued three times */
    void (*tank_make)(void *ctx, int32_t obj);
    void (*sound)(void *ctx, int32_t id);                   /* 0x456200(id, 0) on [0x54515c]: 2D */
    void (*set_var)(void *ctx, int32_t var, int32_t v);     /* 0x4493e0 */
    /* the start's camera: 0x40cd40(0, look, 0), 0x40ca00(0, eye), 0x40bf80(0, 85) on the class's own vectors */
    void (*camera)(void *ctx, float *eye, float *look, float fov);
    /* 0x499cd0, 0x499ef0 / 0x49a1a0 and 0x491e60 (the frame's sprites); dt is the game's */
    void (*trail)(void *ctx, float *clock, const float at[3]);
    void (*burst)(void *ctx, const float at[3], int bad);
    void (*flash)(void *ctx, SprMark *m, const float pos[3]);
    void (*log)(void *ctx, const char *s);                  /* the game's own lines (--anim-log), or NULL */
} TankHost;

/* an item of the lanes (0x2c bytes at +0x278) */
typedef struct {
    int32_t obj;      /* +0: the dream */
    int32_t fx_obj;   /* +4: 0x499cc0's, the dream again */
    float fx_t;       /* +8: its trail's clock (0x499cd0) */
    SprMark mark;     /* +0xc: 0x491de0's */
    float life;       /* +0x24: one pass of its clip 1 (0x435e30) */
    uint8_t good;     /* +0x28 */
} TankItem;

/* the HUD 0x46ba40 as the tick leaves it for the frame's 2D */
typedef struct {
    uint8_t on;
    uint32_t alpha;   /* fistp(fade x 254) << 24 */
    int32_t left;     /* +0xd0c - +0xd1c, in string 0x20000's digits */
    float size;       /* 50, or 50 + 20 sin(3.14 (1 - pulse)) while it pulses */
    uint32_t col;     /* the count's colour less its alpha: 0xfe80487a, pulsing 0xff437532 (good) or 0xff802d2d */
} TankHud;

typedef struct {
    int32_t slot;               /* the object itself; -1 = none ([0x5595e0] = 0) */
    int32_t lane[4];            /* +0x16c: message 380's objects */
    int32_t nlane;              /* +0x17c */
    int32_t good[TANK_POOL];    /* +0x180: message 381's (the good dreams' meshes) */
    int32_t ngood;              /* +0x1f8 */
    int32_t bad[TANK_POOL];     /* +0x1fc: message 382's */
    int32_t nbad;               /* +0x274 */
    TankItem it[TANK_ITEMS];    /* +0x278 */
    int32_t n;                  /* +0xcc8 */
    int32_t show[4];            /* +0xccc: message 385's (only the debug print 0x46bbf0 reads them) */
    int32_t nshow;              /* +0xcdc */
    int32_t tank;               /* +0xce4: message 386's last, then her outfit's (0x46be10) */
    int32_t tanks[5];           /* +0xce8: messages 386 after the first, the friends' tanks (outfits 0..4) */
    int32_t first;              /* +0xcfc: message 386's first, her own (outfit -1) */
    int32_t ntank;              /* +0xd00, -1 at the start */
    int32_t lanes_on;           /* +0xd04: message 383's lanes that run */
    float p_good;               /* +0xd08: the chance of a good dream */
    int32_t target;             /* +0xd0c */
    float speed;                /* +0xd10: the dreams' clip speed */
    float period;               /* +0xd14: the time between two dreams */
    int32_t penalty;            /* +0xd18 */
    int32_t score;              /* +0xd1c */
    float clock;                /* +0xd20: to the next dream */
    float fade;                 /* +0xd24: the HUD's, in and (state 2) out */
    float pulse;                /* +0xd28: the count's pulse after a catch */
    uint8_t last_good;          /* +0xd2c */
    float eye[3];               /* +0xd30: the start's camera */
    float look[3];              /* +0xd3c */
    int32_t state;              /* +0xd48: 0 idle, 1 the game, 2 won (the HUD fading out) */
    int32_t move;               /* +0xd4c: the tank's clip: 1 still, 2 right, 3 left */
    uint8_t free;               /* +0xd50: 1 = she is herself (0x46be00); 0 = in the tank */
    int32_t var;                /* +0xd54: message 384's variable, 1 when won */
    TankHud hud;
} DreamTank;

/* the ctor 0x46aa70 and the init, slot 1 0x46ab60 (the sprite module's defaults: picture turn 0, grey 0x80, alpha
 * 0xff, side 200 pulsing) */
void dtank_init(DreamTank *g, int32_t slot);
/* the handler 0x46b060, messages 380..387; 0 = not one of them */
int dtank_msg(DreamTank *g, const TankHost *h, uint32_t id, const uint32_t *arg, uint32_t nargs);
/* slot 6 0x46aca0 from the walk 0x402990 (the frame's list), with the game's dt */
void dtank_tick(DreamTank *g, const TankHost *h, float dt);
/* 0x46be10(outfit) from the end of her update (0x451ce0, each frame while [0x5595e0] is set): the tank goes (detached),
 * her outfit's (-1: the first, else tanks[outfit]) comes to its place (attached there), and plays clip 1000 at 2.5 when
 * it is another one */
void dtank_outfit(DreamTank *g, const TankHost *h, int32_t outfit);
/* 0x46be00: 0 while she is in the tank (her request 0x47c6c0 and her bodies 0x452ee0 are skipped) */
int dtank_free(const DreamTank *g);

#endif
