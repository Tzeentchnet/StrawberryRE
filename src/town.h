/* town.h - MG_02's game (docs/TOWN.md): type 70, a "bonus Town" (vtable 0x4be394, 0x18c bytes, 91 on MG_02), whose
 * markers are icons to take and traps that hurt her, and type 71, the game (vtable 0x4bbb84, 0x20c bytes, MG_02's
 * object 55), which shows a round's bonuses (message 370), counts what she took and trod on, sends her back after
 * more than 3 traps and sets the round's variable when every icon is taken.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TOWN_H
#define TOWN_H
#include <stdint.h>
#include "sprite.h"

/* type 70: +0x16c its markers (0x1c bytes each: the flags, then 0x491de0's state), +0x170 their count */
#define TOWN_TAKEN 1   /* trodden on or taken */
#define TOWN_GOOD 2    /* an icon to take (the marker node's N+8 bit 0 clear, 0x46c520); else a trap */
typedef struct {
    uint32_t n;
    uint8_t *flags;
    SprMark *mk;
    int32_t idx;            /* +0x174: its place in the game's list (message 371), the icons' picture */
    float alpha, target;    /* +0x178, +0x17c: its fade, 2 a second toward the target */
    uint8_t hidden;         /* +0x180: detached by its tick until 0x46c550(0) */
} TownBonus;

/* type 71: +0x16c, ten entries of 0xc bytes {bonus, variable, done} */
#define TOWN_MAX 10
typedef struct {
    struct { int32_t slot, var; uint8_t done; } e[TOWN_MAX];
    int32_t n;              /* +0x1e4 */
    int32_t state;          /* +0x1e8: 0 idle, 1 a round, 2 its fail (the fade out), 3 its end */
    int32_t var;            /* +0x1ec: the round's variable (message 370), -1 none */
    float fade;             /* +0x1f0 */
    float pulse_good, pulse_bad;   /* +0x1f4, +0x1f8: a count changed, its digits swell for a second */
    int32_t bad, done;      /* +0x1fc, +0x200 */
    /* the HUD 0x45f650 of the last tick, for the 2D pass */
    struct {
        uint8_t on;
        uint32_t alpha;     /* fistp(a x 254) << 24 */
        int32_t left, lives;   /* the bonuses not done, 3 - the traps */
        float size[2];
        uint32_t col[2];
    } hud;
} TownGame;

/* what the game asks of the world */
typedef struct {
    void *ctx;
    TownBonus *(*bonus)(void *ctx, int32_t slot);
    void (*show)(void *ctx, int32_t slot, int hide);    /* 0x46c550: +0x180 = hide; detached (hide) or attached */
    void (*test)(void *ctx, int32_t slot);               /* slot 33 0x46c210 on player 0's +0xc */
    void (*save)(void *ctx);                             /* 0x450fa0(0, 0, 0): +0x408 = her feet, +0x414 her facing */
    void (*restart)(void *ctx);                          /* 0x450cb0(0): she starts again from +0x408 */
    void (*set_var)(void *ctx, int32_t var);             /* 0x4493e0(var, 1) */
    void (*fade)(void *ctx, int out);                    /* 0x401e70(1, 0) out, 0x401e20(1, 0) in */
} TownHost;

/* the bonus's init (slot 1, 0x46c370): good[j] per marker; one 0x491de0 (5 rand()) a marker in their order */
int town_bonus_init(TownBonus *b, uint32_t n, const uint8_t *good);
void town_bonus_free(TownBonus *b);
void town_bonus_reset(TownBonus *b);           /* slot 2 0x46c4c0: the marks back, the fade at 1 */
int town_bonus_all(const TownBonus *b);        /* slot 34 0x46c460: every icon taken */
int32_t town_bonus_bad(const TownBonus *b);    /* slot 35 0x46c490: the traps trodden on */
/* slot 33 0x46c210(her): each marker not taken within its radius of her in x, z (a trap 50, an icon about 61:
 * 2500 / 3750 squared) is taken; returns through hit[j] 1 for an icon (the caller plays sound 0x13), 2 for a trap
 * (the caller hurts her with kind 1), 0 none */
void town_bonus_test(TownBonus *b, const float (*pts)[3], const float her[3], uint8_t *hit);
/* the tick (slot 6 0x46c040), dt the pool's ([0x55a110]): hidden, the fade to 0 and 1 is returned (the caller
 * detaches it); else the fade, and while it is above 0 the marks drawn at pts (their y at ground + 120): an icon
 * (spr_icon(idx)) with its glows, a trap (spr_icon(8)) with its flash */
int town_bonus_tick(TownBonus *b, const float (*pts)[3], float ground, float dt, ParticlePool *pp, SprFrame *f,
                    const SprHost *h);

void town_game_init(TownGame *g);             /* slot 1 0x45f1b0 */
/* its handler 0x45f1d0: 370 [obj, var] a round, 371 [obj, bonus, var] a bonus listed; 1 = handled */
int town_game_msg(TownGame *g, const TownHost *h, uint32_t id, const int32_t *args, int nargs);
/* the tick, slot 6 0x45f320: gdt the game's ([0x50d174]+0x28, the fail's fade), pdt the pool's ([0x55a110]) */
void town_game_tick(TownGame *g, const TownHost *h, float gdt, float pdt);

#endif
