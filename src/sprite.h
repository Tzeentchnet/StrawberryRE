/* sprite.h - the sprite module 0x491a20..0x492250 (docs/TOWN.md §4): three quads kept in the exe's statics and drawn
 * where a class asks for them, an icon (a list-B billboard at 0x5cdc78), its shadow on the ground (a flat quad at
 * 0x5cdb50, built by 0x485880 like a list-M one) and a flash (a billboard at 0x5cdbe0), with a clock of its own
 * [0x5cdd20] that the pool's frame steps (0x492130). Its users: type 70, the Town's bonuses (src/town.c), types 130
 * (0x45fd90, 0x460000, 0x4922b0, 0x492420) and 360 (0x466600, 0x466640) in src/view.c, type 120 (0x46ab60, 0x46b3f0,
 * 0x46aca0) in src/dreamtank.c. The mark's state SprMark is in particle.h (the burst's timers hold one).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SPRITE_H
#define SPRITE_H
#include <stdint.h>
#include "particle.h"

/* the quads of a frame, in the order they were asked for: billboards (list 4 or 5, sorted by their own centre) and
 * flat quads (list 4) */
#define SPR_MAX 2048
typedef struct {
    Particle q[SPR_MAX];
    int nq;
    PartMat m[SPR_MAX];
    int nm;
} SprFrame;

/* the camera and the ripples [0x5585e8] the flash reads, and its sound */
typedef struct {
    float eye[3];          /* [0x55a118] */
    float up[3];           /* [0x55a0e8]: camera 0's up axis */
    int level;             /* App+0xe4: 3 (MG_02) makes the splash's sound one in 8, else one in 4 */
    void *ctx;
    int (*ripple)(void *ctx, const float pos[3], float life);   /* 0x45b8f0: a free one of the 32 (1), else 0 */
    void (*sound)(void *ctx, const float pos[3]);               /* event 0x60's sample at pos (0x45ef80) */
} SprHost;

void spr_reset(void);                     /* the statics as the exe starts (all zero) */
void spr_clock(float dt);                 /* 0x492130: [0x5cdd20] += dt 0.3, wrapped at 1; [0x5cdd24] = fistp(x 512) */
int32_t spr_clock_step(void);             /* [0x5cdd24] */
void spr_begin(void);                     /* 0x491a20: the three quads' defaults */
void spr_turn_clear(void);                /* 0x491bf0: the icon's turn 0 */
void spr_size(float size, int pulse);     /* 0x491b80 */
void spr_colour(const uint8_t rgba[4]);   /* 0x491ad0: the icon's colour, the shadow's alpha a / 4 */
void spr_icon(int k);                     /* 0x491c00: the icon's picture k (0..8), its uvs from a rectangle */
void spr_shadow_alpha(uint8_t a);         /* [0x5cdb6f]: the shadow's alpha, as type 360's tick sets it (0) */
void spr_flash_size(float size);          /* [0x5cdc04]: the flash's side, as type 360's tick sets it (400) */
/* 0x491b00: the icon at pos, its shadow on the ground (ground + 1) below it */
void spr_draw(SprFrame *f, const float pos[3], float ground);
void spr_mark_init(SprMark *m);           /* 0x491de0 */
void spr_mark_period(SprMark *m, float p); /* 0x491e40(p): the period p and the clock rand01 x p (1 rand()) */
/* 0x4922b0(obj, idx, size, lift): as the glows (0x4921a0) by the mark's glow clock, but each glow follows the
 * object: its update 0x492360 puts it at obj's +0xc (idx < 0; else its marker 1 << idx, which no caller asks)
 * lifted by lift, grey fistp(90 x (2t, then 2(1 - t))) */
void spr_mark_glow_obj(SprMark *m, ParticlePool *pp, int32_t obj, int32_t idx, float size, float lift, float dt);
/* 0x4921a0(pos, size): the glows' clock down by dt; out (<= 0): + 0.2 and a glow of list B (image 16, list 5, life
 * 0.7, one rand() % 512: its turn; its update 0x492250 makes it grey 50 x (2t, then 2(1 - t))) */
void spr_mark_glow(SprMark *m, ParticlePool *pp, const float pos[3], float size, float dt);
/* 0x491e60(pos): the icon turned by a and pulsing by b, drawn; then the clock down by dt and the flash (below 0.65) */
void spr_mark_flash(SprMark *m, SprFrame *f, const SprHost *h, const float pos[3], float ground, float dt);

#endif
