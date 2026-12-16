/* wand.h - tool 3, the dream wand (ROADMAP Phase 5, docs/TOOLS.md §9): its use 0x454fb0, the four-key sequence, and
 * the table of dream convertible objects 0x534d48 (messages 1110/1111, types 100/101 and 326) it converts.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WAND_H
#define WAND_H
#include <stdint.h>

#include "particle.h"
#include "player.h"
#include "wandhud.h"

/* One dream convertible object (0xf4 bytes at 0x534d48 + 0xf4 i; 0x455b20 adds them, at most 256, "Too many
 * DreamConvertibleObject"). Its sub-object +0x10 (0x48dfc0, ticked by 0x48e080) is the glow drawn behind it while she
 * is near (camera-facing quads through 0x486d90) and the fade once converted */
typedef struct {
    int32_t obj;        /* +0: the object to convert */
    int32_t other;      /* +4: what replaces it (1111's third argument), -1 = none (1110) */
    int32_t a;          /* +8: 1111's second argument (2 lifts the burst 0x48f6d0 by 100; not ported) */
    uint8_t simple;     /* +0xc: 0x456100 on the replacement (none: 0): the four-key sequence, else the direct use */
    uint8_t done;       /* +0xd: the spark has been sent (0x455d60) */
    uint8_t fading;     /* +0x10 + 0xcc: converted, the object fades out (0x48e690) */
    float fade_wait;    /* +0x10 + 0xc8: 0 for a simple one, else 0.6 s, before the fade starts */
    /* the glow, +0x10 + ...: */
    float phase;        /* +0x9c: the rings' turn, 0..512 (80 or 160 steps a second), from rand() x 512 */
    float clk1, clk2;   /* +0xa0, +0xa4: the rings' pulses, 0..1 at 1 and 0.5 a second */
    float pulse;        /* +0xa8: their depth, toward 0.1 (0.4 near) at 2 a second */
    float glow;         /* +0xac: the light, toward 0 (0.6 near) at 3 a second */
    float forced;       /* +0xb0: the light asked by 0x48e660 (the box locks' only) */
    uint8_t forced_on;  /* +0xb4 */
    float height;       /* +0xb8: above the object, 30 (type 326: 150, 0x48e680) */
    float base;         /* +0xbc: the rings' side, 150 */
    float timer;        /* +0xc0: while >= 0, one more frame lit (0 at the start) */
    int32_t posed_at;   /* the object's +0x64: the last frame (here tick) it was posed (listed and drawn) */
    float flight;       /* +0xe0: the spark's time left (0x455d60); the conversion at 0. -1 from 0x455b20 */
    float grow;         /* +0xe4: the replacement grows for 2 s from the conversion */
    float scale[3];     /* +0xe8: the replacement's scale at registration (it is made 0.01 until it grows) */
} WandObj;

#define WAND_MAX 256
typedef struct {
    WandObj e[WAND_MAX];
    int n;              /* 0x544148, 0 at each level load (0x455b10 from 0x406aa8) */
} WandList;

/* the object's class word (vtable slot 8, +0x164; 0 for the plain .ins instance, 0x472f20) as 0x455de0 reads it */
enum {
    WAND_PLAIN = 0,     /* none: 0x48e690 fades it out, +8 bit 0x40 */
    WAND_NPC,           /* 2 | 0x60, types 100 and 101: their slot 63 (0x462c80) */
    WAND_T326,          /* 5 | 0x80, type 326: 0x4608c0 (h->t326) */
    WAND_OTHER          /* any other class word: nothing is done to it */
};

typedef struct {
    void *ctx;
    /* the objects */
    int (*pos)(void *ctx, int32_t slot, float out[3]);    /* +0xc; 0 = no such object */
    int (*attached)(void *ctx, int32_t slot);             /* +0x1c != -1 */
    float *(*clear)(void *ctx, int32_t slot);             /* +0x78 */
    int (*posed)(void *ctx, int32_t slot);                /* posed this frame (+0x64 = the frame count) */
    int (*kind)(void *ctx, int32_t slot);                 /* WAND_PLAIN .. WAND_OTHER */
    void (*scale)(void *ctx, int32_t slot, const float s[3]);   /* +0x58..+0x60, +0xac = 0, +0xc4 = 1 */
    void (*detach)(void *ctx, int32_t slot);              /* 0x413b10 */
    /* the replacement appears: fade target 1 at once (slot 29), rate 4 (slot 28), target 0 (slot 29); attached
     * (0x413ab0(0)), +8 bit 0x20 */
    void (*appear)(void *ctx, int32_t slot);
    void (*grown)(void *ctx, int32_t slot);               /* the grow's end: posed (slot 3), +8 bit 0x20 off */
    void (*gone)(void *ctx, int32_t slot);                /* +8 bit 0x40: no floor, no walls */
    void (*npc_convert)(void *ctx, int32_t slot);         /* an NPC's slot 63, 0x462c80: the butterfly mode */
    void (*t326)(void *ctx, int32_t slot);                /* a type 326's 0x4608c0: +0x178 = 4, +0x17c = 0.5, +8 bit 0x40 */
    /* her side */
    int (*tip)(void *ctx, float out[3]);                  /* the wand's marker 1 (her +0xc80, 0x4372c0(1)) */
    double (*clip_len)(void *ctx, int32_t clip);          /* 0x435bf0(clip, 0) */
    void (*post)(void *ctx, int32_t req);                 /* her controller +0x7dc, slot 4 */
    void (*blend)(void *ctx, float t);                    /* her blender's 0x442390(t) */
    /* her blender's 0x4423c0: a layer of anim 1016 at t over her animation +0xd4 at 0, weight 1, on bit 29 of N+0x1c
     * (her right arm: R_Shoulder's N+0xc) */
    void (*layer)(void *ctx, float t);
    void (*sound)(void *ctx, int32_t id);                 /* 0x456200(id, 0) */
    void (*sound_stop)(void *ctx, int32_t id);            /* 0x456240(id, 0) */
    float (*fov)(void *ctx);                              /* 0x40c190(0): the selected holder's +4 */
    void (*set_fov)(void *ctx, float fov);                /* 0x40bf80(0, fov): its +8 (message 501's) */
    int32_t (*rand)(void *ctx);                           /* 0x49ec88 */
    WandHud *hud;                                         /* the HUD of states 2..8 (0x48c340 ..), NULL = none */
    ParticlePool *part;                                   /* the pool [0x5cd0cc]: the spark and the bursts; NULL = none */
    int (*eye)(void *ctx, float out[3]);                  /* camera 0's eye [0x55a118] */
    /* a glow's quad (0x486d90 into the renderer's list q->kind, camera 0): pos, rgba, ang, size, img, uv, kind */
    void (*glow)(void *ctx, const Particle *q);
    float clock;                                          /* the game clock [0x50d174]+0x20 */
    int32_t frame;                                        /* the frame count [[0x50d174]] (here the VM's ticks) */
} WandHost;

void wand_reset(WandList *l);
/* 0x455b20(obj, a, other): obj joins the table; other (if any) is detached and kept at scale 0.01; its glow takes one
 * rand() (h->rand). Returns the entry, -1 when the table is full */
int wand_add(WandList *l, const WandHost *h, int32_t obj, int32_t a, int32_t other, int simple,
             const float other_scale[3]);
/* 0x48dfc0(obj, a, simple): a glow's state, r the rand() of its phase; e->obj is the caller's to set (the height of
 * 30 is 0x48e680's to change) */
void wand_glow_init(WandObj *e, int32_t r, int simple);
/* 0x48e080: a glow's tick (h->pos, h->eye, h->clear, h->glow, h->clock), near = she targets its object (+0xbe8),
 * frozen = 0x455ab0. Also the StrawberryBox locks' (type 150's +0x16c, ticked by 0x46d6c0) */
void wand_glow_tick(WandObj *e, const WandHost *h, int near, int frozen, float dt);
/* 0x4560c0: obj's entry, -1 = none */
int wand_find(const WandList *l, int32_t obj);
/* 0x455de0: the conversion */
void wand_convert(WandList *l, const WandHost *h, int i);
/* 0x455ab0: tool 3 picked and the sequence on screen (states 3..7): App+0x190 bit 0x40, which keeps the frame's other
 * objects out of the poses and the draw (0x4029c4) and stops the glows */
int wand_frozen(const Player *p);
/* her target, +0xbe8: the entry 0x455c90 found last, -1 = none */
int32_t wand_target(const Player *p, const WandList *l);

typedef struct {
    uint8_t use;        /* Input::Pressed(4) */
    uint8_t down[4];    /* Input::Down of actions 3, 1, 0, 2 with |value| > 0.9: the sequence's keys 0..3 */
    int outfit;         /* her +0xba4: -1 her own, or the friend's (the set the keys are drawn from) */
} WandIn;

/* 0x454fb0 from 0x47dc90, after tool 1's use: the table's tick 0x455c80, then with tool 3 picked its state +0xcf0.
 * dt is the frame's (her +0x3ec); gdt the game's [0x55a110], which the table's tick reads: in her update, before
 * Game::Frame's 0x487a70 sets it, the frame before's (docs/VM.md §5) */
void tool_wand(Player *p, WandList *l, const WandHost *h, const WandIn *in, float dt, float gdt);

#endif
