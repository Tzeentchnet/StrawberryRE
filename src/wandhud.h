/* wandhud.h - tool 3's HUD (ROADMAP Phase 5, docs/TOOLS.md §9.4): the pictures of the four-key sequence that the use
 * 0x454fb0 draws in its states 2..8, 0x48c340 .. 0x48d5d0. The ring (0x48c3c0), the five spirals and their sparkles
 * (0x48cfc0 -> 0x48ca00, 0x48d120), the outfit's backdrop (0x48c340), the flash (0x48c960) and the keys (0x48d250).
 * Some are 2D sprites of the frame's 2D list (0x457c10); the others are quads placed in the camera's view 9000..10000
 * ahead (0x48c670, 0x48c5a0) and go into the renderer's list 4 (EFFECT_BLEND, drawn by the instance pass with the
 * other blended packs). Each tick builds them in 640 x 480 units and a depth; the frame turns them into the world
 * with its own camera (wandhud_world).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WANDHUD_H
#define WANDHUD_H
#include <stdint.h>
#include "text.h"

typedef struct { float x, y, d; uint32_t c; float u, v; } WhVert;   /* x, y in 640 x 480, d the depth */
typedef struct {
    int img;            /* the common image (the sprite table's 0x0001xxxx & 0xffff) */
    int sprite;         /* the table's entry 0x4cdc98 */
    int first, n;       /* WhVert range: a triangle list, n a multiple of 3 */
} WhQuad;
typedef struct { float x, y, sx, sy; int sprite; uint32_t c; int flag; } WhSprite;   /* 0x457c10's arguments */

#define WH_MAXQ 128
#define WH_MAXV 2048
#define WH_MAXS 8
typedef struct {
    /* the globals of 0x48c340 .. 0x48d5d0 */
    float pulse;        /* 0x5cd08c: the ring's clock, 0..1 */
    float slide;        /* 0x5cd0a4: the keys' row, sliding to the keys given at 4 a second */
    float blink;        /* 0x5cd0c0: the asked key's blink, 0.2 s */
    uint8_t blink_on;   /* 0x5cd094: the asked key hidden */
    int idx;            /* 0x5cd0c4: her outfit (+0xba4 + 1 = 0..5 -> 0, 5, 1, 2, 4, 3) */
    float tanh;         /* 0x5cd0a8: tan(fov / 2) */
    float aspect;       /* 0x5cd0bc: the screen's height / width */
    /* what the tick reads, set by the host before the use */
    const TextBank *bank;   /* the common bank: the images' widths for the quads' uvs */
    float her[2];       /* 0x48d060(0): her feet + (0, 100, 0) through the camera, in 640 x 480 */
    float clock;        /* [0x50d174]+0x20: the game's clock, seconds */
    float dt;           /* [0x55a110] */
    float screen_aspect;/* [0x4ec378]+8 / +4; ours: of the part of the screen the 640 x 480 lie on */
    float tan_k;        /* ours: that part's width, 1 the 4:3 the fov is across */
    float cover;        /* ours: how much wider the screen is than it: the backdrop and the flash grow with it */
    /* the tick's pictures, in the order the original makes them */
    WhQuad q[WH_MAXQ];
    int nq;
    WhVert v[WH_MAXV];
    int nv;
    WhSprite s[WH_MAXS];
    int ns;
} WandHud;

/* the tick's lists emptied (the original's lists are the frame's) */
void wandhud_clear(WandHud *h);
/* 0x48c4a0(fov): the camera's tan(fov / 2) (fov in degrees, across) and the outfit's index */
void wandhud_begin(WandHud *h, float fov, int outfit);
/* 0x48c3c0(k, flat, pulse): the ring between her (k = 0) and the screen's centre (k = 1); flat: a 2D sprite, else a
 * quad 9000 ahead; pulse: it beats once a second */
void wandhud_ring(WandHud *h, float k, int flat, int pulse);
/* 0x48cfc0(k): the five spirals about the same centre, turning with the clock */
void wandhud_spiral(WandHud *h, float k);
/* 0x48c340: the outfit's backdrop over the screen, 10000 ahead */
void wandhud_backdrop(WandHud *h);
/* 0x48c960(a): the flash, added over the screen */
void wandhud_flash(WandHud *h, float a);
/* 0x48d250(keys, n): the four keys under her, the asked one (n) in the middle and blinking */
void wandhud_keys(WandHud *h, const int32_t keys[4], int32_t n);
/* 0x48d5d0: the clocks back to 0 (state 4's end) */
void wandhud_reset(WandHud *h);
/* 0x48c5a0: a point of 640 x 480 at depth d into the world, through the camera's eye and axes (right, up, forward:
 * the view matrix's columns) */
void wandhud_world(const WandHud *h, const WhVert *v, const float eye[3], const float r[3], const float u[3],
                   const float f[3], float out[3]);

#endif
