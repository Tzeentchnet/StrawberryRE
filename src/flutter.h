/* flutter.h - tool 4's controller, player +0xc78 (0x100 bytes; docs/TOOLS.md §10.6): five little butterflies that fly
 * about her while tool 4 (the butterfly ride) is picked, each a pair of flapping wings, and their sparkles when it is
 * picked. Made by her ctor (0x4506d0 -> 0x48b1a0), put about her again by her start (0x4513c0 -> 0x48b540), run by
 * her slot 4 (0x451a60 -> 0x48b450) with the game's dt [0x55a110] of the frame before.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FLUTTER_H
#define FLUTTER_H
#include <stdint.h>
#include "particle.h"

#define FLUTTER_N 5

typedef struct {
    float off[3];       /* +0: where it heads, from her feet +0xc (0x48b130) */
    float pos[3];       /* +0xc */
    float dir[3];       /* +0x18: its heading, y 0 */
    float timer;        /* +0x24: the time to its next off */
    float size;         /* +0x28: its body's length (40 .. 70); a wing is half of it */
    int img;            /* +0x2c: a texture record of the common bank, 58 + i % 3 */
} FlutterBug;

typedef struct Flutter {
    FlutterBug b[FLUTTER_N];   /* +4 */
    int32_t state;             /* +0xf4: 0 idle, 1 shown */
    float last;                /* +0xf8: the game clock of the last sparkles */
    float fade;                /* +0xfc: 1 shown, to 0 when tool 4 is put away. The ctor leaves it as operator new gave
                                * it (-1.75e-26 in the traced run: at most 0, so the first pick puts them about her
                                * again); 0 here */
} Flutter;

/* one butterfly of the frame (0x48ad70): a batch of the renderer's list 4 (blended), 12 vertices (two wings of two
 * triangles each), sorted by its pos */
typedef struct { float x, y, z; uint32_t c; float u, v; } FlutterVert;
typedef struct {
    float sort[3];
    int img;
    FlutterVert v[12];
} FlutterQuad;

/* 0x48b1a0: each one's size (rand() / 32767 x 30 + 40) and picture, then 0x48b220 about her; state 0, last -1 */
void flutter_ctor(Flutter *f, const float her[3]);
/* 0x48b220 (and 0x48b540): each one a new off (0x48b130: 3 rand()), at her +0xc + off, a heading of two rand() in
 * xz (normalized), its timer 0. 5 rand() a butterfly */
void flutter_reset(Flutter *f, const float her[3]);
/* 0x48b450(tool, her +0xc, dt, the game clock [0x50d174]+0x20): out gets the frame's butterflies (0 or 5). The
 * sparkles (0x48b5a0) go to pp */
int flutter_frame(Flutter *f, ParticlePool *pp, int32_t tool, const float her[3], float dt, float clock,
                  FlutterQuad out[FLUTTER_N]);

/* Type 302, a butterfly area (class 0x466ce0, vtable 0x4bdd08; docs/TOOLS.md §10.7): its +0x180 (0x14 bytes, ctor
 * 0x496220) is n butterflies (0x30 bytes each, FlutterBug's layout) flying about random points of the owner's box:
 * the same wings 0x496250 (= 0x48ad70) and step as tool 4's, their targets from 0x496610 instead of about her */
typedef struct FlutterArea {
    int32_t n;          /* +8: message 490's count */
    FlutterBug *b;      /* +4: operator new(n x 0x30) */
    float fade;         /* +0x10: 1 from 0x496730; nothing else writes it */
    float rot[3][3];    /* the owner's +0x34..+0x54: rot[r][c] is row c's element r (inst+0x34 + 12 c + 4 r) */
    float scale[3];     /* the owner's +0x58..+0x60 */
    float pos[3];       /* the owner's +0xc */
} FlutterArea;

/* 0x496730(n, owner): each one's size and picture (1 rand()), then 0x4967d0; fade 1 */
void flutter_area_set(FlutterArea *a, int32_t n);
/* 0x4967d0 (and 0x496a50, slot 2): each one at a new point (0x496610: 3 rand()) + the owner's +0xc, a heading of two
 * rand() in xz, its timer 0 */
void flutter_area_reset(FlutterArea *a);
/* 0x4968b0(dt, the game clock): the step and the wings of each one; returns n (at most max into out) */
int flutter_area_fly(FlutterArea *a, float dt, float clock, FlutterQuad *out, int max);

/* The NPCs' butterfly mode (types 100 and 101, +0x2fa; docs/NPC.md §5.5): the wand's conversion (0x455de0 -> slot 63
 * 0x462c80) turns the NPC into three butterflies at +0x368 (FlutterBug's layout, 0x30 bytes each) that fly about the
 * point of its butterfly mesh (message 302 sub-id 44: +0x304) within +0x310 of it */
#define FLUTTER_NPC_N 3
/* 0x462c80's loop: each one a heading of two rand() in xz (normalized), its timer 0, its size (1 rand()), picture 73,
 * and at pos + rand() x 100 - 50 on each axis (3 rand()): 6 rand() a butterfly */
void flutter_npc_start(FlutterBug b[FLUTTER_NPC_N], const float pos[3]);
/* 0x462e10 (the NPC's step 0x462470 in the mode) with the game's dt of the frame before and the game clock: each one
 * a new target center +- spread (3 rand()) and 1 .. 2.5 s more when its timer runs out, turned toward it by 2 dt,
 * 300 a second, its height closing on the target's by dt; then its wings (0x48ad70, grey, opaque). Returns 3 */
int flutter_npc_fly(FlutterBug b[FLUTTER_NPC_N], const float center[3], float spread, float dt, float clock,
                    FlutterQuad out[FLUTTER_NPC_N]);

/* Type 301, a beehive (class 0x467fb0, vtable 0x4bdec4, 0x430 bytes; docs/TOOLS.md §10.8): its +0x17c (0x294 bytes) is
 * ten billboards (images 70 / 69 by turns) that fly out of the object toward a point 300 along its marker's way and
 * back. Mode 1 (all the scripts'): hidden (state 5) until message 486 [obj, 1] sends them out one after another */
#define HIVE_N 10
typedef struct {
    float pos[3];       /* +0 */
    float dir[3];       /* +0xc: its heading, y 0 */
    float target[3];    /* +0x18 */
    float speed;        /* +0x24: rand() x 200 + 350 */
    float timer;        /* +0x2c: the time to its next target */
    float fade;         /* +0x30: its fade in (states 2) and out (4), alpha = fade x 5 x 255 */
    float rate;         /* +0x34: how fast it closes on the target's height (mode 1: below 2 it eases onto the
                         * whole target) */
    uint8_t fast;       /* +0x38: the next target gives a rate of rand() x 0.5 + 1.5 (mode 0: 1), else 3 */
    uint8_t alpha;      /* +0x39 */
    int32_t state;      /* +0x3c: 0 / 1 flying, 2 fading in, 3 going home, 4 fading out, 5 hidden */
} HiveBee;

typedef struct Hive {
    int32_t mode;       /* +0: 0 about the object, 1 out along its way */
    HiveBee b[HIVE_N];   /* +4 */
    float anim;         /* +0x284: 0.03 s a picture */
    uint8_t alt;        /* +0x290: picture 69 (else 70) */
    int img;            /* +0x28c: a texture record of the common bank */
    float pos[3];       /* the owner's +0xc */
    float way[3];       /* the owner's +0x418: its marker's second point less +0xc, normalized (slot 1) */
} Hive;

/* 0x496e90(owner, mode): each one at the owner, a heading of two rand() in xz, its speed (1 rand()); mode 0 a target
 * (0x496fb0), mode 1 hidden */
void hive_set(Hive *f, int32_t mode);
/* message 486 [obj, on] on mode 1: on, each one fading in after (rand() x 0.03 + 0.02) x i s (0x497540); off, each
 * one home (0x497570). On mode 0: each one state 1 (0x497520) or 0 (0x497500), with fast set */
void hive_call(Hive *f, int on);
/* 0x4975b0: the first one not going home, fading out or hidden */
int hive_active(const Hive *f);
/* 0x4971d0 with the game's dt of the frame before: their states, steps and billboards (0x486d90: list 4, side 30,
 * uv 3 heading +x else 1); returns the billboards made (at most max) */
int hive_tick(Hive *f, float dt, Particle *out, int max);

/* Type 303, the fireflies (class 0x467d30, vtable 0x4bde30, 0x290 bytes, on the sphere base 0x466260; docs/TOOLS.md
 * §10.10): its +0x17c (0x100 bytes) is four billboards (images 115 / 114 by turns) that fly about random points over
 * the object, each over a pulsing glow (image 116, list 5). Level_08's 25, each set again by message 483 [obj, 1] */
#define FIREFLY_N 4
typedef struct {
    float pos[3];       /* +0 */
    float dir[3];       /* +0xc: its heading, y 0 */
    float target[3];    /* +0x18 */
    float speed;        /* +0x24: rand() x 200 + 50 */
    uint8_t b28;        /* +0x28: 0 from the set; nothing reads it */
    float timer;        /* +0x2c: the time to its next target */
    float phase;        /* +0x30: rand(), its glow's pulse against the game clock */
    float rate;         /* +0x34: how fast it closes on the target's height: 3 (1 after fast) */
    uint8_t fast;       /* +0x38: 0 from the set; nothing sets it */
    uint8_t alpha;      /* +0x39: 255 */
} FireflyBug;

typedef struct Firefly {
    FireflyBug b[FIREFLY_N];  /* +0 (0x3c bytes each) */
    float anim;         /* +0xf0: 0.03 s a picture (0.1 from the set) */
    int img;            /* +0xf8: a texture record of the common bank, 115 or 114 */
    uint8_t alt;        /* +0xfc: picture 114 (else 115) */
    float pos[3];       /* the owner's +0xc (+0xf4: the owner) */
} Firefly;

/* 0x496a60(owner): each one at the owner, a heading of two rand() in xz, its speed (1 rand()), a target (0x496b60:
 * 4 rand()), alpha 255 and its phase (1 rand()): 8 rand() a billboard */
void firefly_set(Firefly *f);
/* 0x496c00 with the game's dt of the frame before and the game clock: their targets, steps and two billboards each
 * (0x486d90: the glow, list 5, side 80 + g, grey g, g of 0..50 from the pulse; then the picture, list 4, side 45,
 * uv 3 heading +x else 1); returns the billboards made (at most max) */
int firefly_tick(Firefly *f, float dt, float clock, Particle *out, int max);

/* Type 300, the dandelions (class 0x4684c0, vtable 0x4bdf58, on the sphere base 0x466260; docs/TOOLS.md §10.11): its
 * +0x17c is a billboard 50 over the object, the head (image 61, list 4, side 100). Message 475 blows 20 seeds of the
 * pool's out of it along its way (part_dandelion) and turns it bald (image 63) over 1 s, which fades out from 10 to
 * 11 s; 476 sets it again. The Garden's 3 (objects 643..645, volume 72) and Level_01's 12 (2332 never blown) */
typedef struct Dandelion {
    Particle q;         /* +0x17c: the billboard as 0x486d90 takes it (life 1, pos, rgba, side, image, uv 1, list 4) */
    float way[3];       /* +0x94: the owner's +0x228, its first bit-1 marker's second point less +0xc, normalized */
    float timer;        /* +0xa0: from 0 at the burst */
    uint8_t on;         /* +0xa4: from the burst until 11 s */
} Dandelion;

/* 0x497930(pos, way) */
void dandelion_set(Dandelion *f, const float pos[3], const float way[3]);
/* 0x497b00, message 475: the seeds 0x4975d0 at its +0xc and way (120 rand()), then on, timer 0 */
void dandelion_blow(Dandelion *f, ParticlePool *pp);
/* 0x4979c0 with the game's dt of the frame before: on, images 61 and 63 crossed over its first second (two
 * billboards), image 63 faded out from 10 to 11 s, off from 11; then the billboard. Returns the billboards made */
int dandelion_tick(Dandelion *f, float dt, Particle *out, int max);

#endif
