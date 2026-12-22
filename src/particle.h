/* particle.h - the particle pool [0x5cd0cc] (ROADMAP Phase 5, docs/PARTICLE.md): its list B of billboards (0x94
 * bytes each, 1000 at +0x157c0, the count +0x70cb4), taken by 0x48ddc0 and walked once a frame by 0x48d700 from
 * 0x487a70 with the game's dt. Each live one gets t = age / life, its update (+0x88), a camera-facing quad (0x485450,
 * 0x486c40) into the renderer's list of its kind (+0x38), and age += dt; past its life its end (+0x90) and it is taken
 * out, the last one moved into its place (0x48de70). The walk takes list T first (timers: an update or an end,
 * nothing drawn), then B, V (not ported) and M (quads turned by their own matrix, 0x485d50). Its users here: the hurt's
 * stars 0x48b690, and tool 3's spark 0x48e6c0 and conversion bursts 0x48f6d0 / 0x48eb30 (docs/PARTICLE.md §5).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PARTICLE_H
#define PARTICLE_H
#include <stdint.h>
#include "gasjet.h"

/* list B's updates +0x88: 0x48ba50, 0x48b940, 0x48ead0, 0x48f150, 0x48f210, 0x48f590, 0x49b8b0, 0x46e600, 0x46e810,
 * 0x495350 / 0x495b20 (a pickup's sparkle), 0x495430 / 0x495a70 (its fade), 0x495620 (the take's burst), 0x494e20 (a
 * bonus collector's sparkle), 0x495030 (its take's), 0x492250 (the sprite module's glow, src/sprite.c), 0x491400 /
 * 0x4912a0 (a pinwheel's spark near / far, type 240), 0x48b640 (a sparkle of tool 4's butterflies), 0x492360 (the
 * sprite module's glow that follows an object, type 130), 0x492c80 (a shard of type 11's hit, src/crate.c), 0x49d760
 * (one of message 1510's 14), 0x49d060 / 0x49d1b0 / 0x49d400 (message 1511's head, spokes and followers), 0x491610 (a
 * sparkle of the gift's butterfly, type 111), 0x4918e0 (one of an opened gift box's, type 27), 0x49b1c0 (one of
 * type 26's trail), 0x494b30 (one of the locks' sequence's glows, 0x4947f0), 0x48a840 (a drop of tool 1's),
 * 0x48ad30 (a sparkle of tool 3's trail), 0x49c0b0 (one of tool 4's take-off's and landing's, 0x49ba20), 0x490580
 * (a splash's drop, 0x490350), 0x4907a0 / 0x490810 (its flash), 0x499e40 (a sparkle of a good dream's trail, type
 * 120), 0x49a0c0 (one of its catches' bursts), 0x493b50 / 0x493c30 (type 102's swirl and its ring at the
 * foot), 0x492d30 / 0x492c80 / 0x492870 (type 326's shards in a line, in a ring, and its puffs), 0x497760 (a
 * dandelion's seed, type 300's 0x4975d0), 0x4999a0 (one of type 160's 0x499860) */
enum { PART_NONE, PART_STAR_GLOW, PART_STAR, PART_TRAIL, PART_SMOKE, PART_SMOKE_ADD, PART_PETAL, PART_WAKE, PART_MOTE,
       PART_MOTE_ADD, PART_ORBIT, PART_ORBIT_FADE, PART_PICKBURST, PART_LOSSFADE,
       PART_KEY, PART_KEY_TAKE, PART_SPR_GLOW, PART_SPIN_NEAR, PART_SPIN_FAR, PART_FLUTTER, PART_SPR_FOLLOW,
       PART_CRATE, PART_FX1510, PART_FX1511_HEAD, PART_FX1511_SPOKE, PART_FX1511_TAIL, PART_GIFT_TRAIL, PART_GIFT,
       PART_POWER_TRAIL, PART_LOCK, PART_DRIP, PART_WAND_TRAIL, PART_SEED_GLINT, PART_SEED_RING, PART_SEED_SPARK,
       PART_RIDE_SPARK, PART_SPLASH, PART_SPLASH_FLASH, PART_WADE_FLASH, PART_TANK_TRAIL, PART_TANK_BURST,
       PART_TW_SWIRL, PART_TW_RING, PART_T326_SHARD, PART_T326_PUFF, PART_DANDELION,
       PART_T160 };

typedef struct {
    uint32_t id;            /* the port's: which one this is, whatever its place in the list (part_id) */
    float life, age, t;     /* +0, +4, +8 (t = age / life, set before the update) */
    float pos[3];           /* +0xc, the quad's centre */
    uint8_t rgba[4];        /* +0x1c..+0x1f */
    int32_t ang;            /* +0x20, the quad's turn in steps of the 512-step tables */
    float size;             /* +0x24, the quad's side */
    int img;                /* +0x30, a texture record of the common bank ([0x50ba1c] + 0x138 n) */
    int uv;                 /* +0x34, the corners' uvs: 0..3, or 6 from uvr */
    int kind;               /* +0x38, the renderer's list: 4 blended, 5 added (docs/PARTICLE.md §3) */
    float uvr[4];           /* +0x40..+0x4c, with uv 6: v0 (uvr[0], uvr[1]), v1 (0, 3), v2 (2, 3), v3 (2, 1) */
    uint8_t hidden;         /* +0x50, no quad */
    int32_t mask;           /* +0x54, the cameras it is shown in */
    float org[3];           /* +0x58, a star's start, a petal's centre; the smoke's way (normalized); a drop's way */
    float dir[3];           /* +0x64, a star's way out (normalized, in the camera's plane); +0x5c in the loss's fade:
                             * its way (0x489640 builds a frame from it) */
    float pr, phi, omega;   /* +0x64, +0x68, +0x6c in a petal: its radius, its turn at the start, its speed; in the
                             * loss's fade pr = +0x74 (how far it flies), phi = +0x70 (its turn about y) */
    uint8_t flag;           /* +0x70, a star turns forwards (else backwards); a petal waits for its start */
    int8_t follow;          /* +0x58 in a wake's: which of the pool's wake points (0x5ceb18, 0x5ceb24) it follows */
    float phase;            /* +0x58 in type 8's: its turn about her facing (x 0.5); +0x5c in a pickup's sparkle: its
                             * turn about the pickup, in steps of the 512-step tables */
    int32_t owner;          /* +0x58 in a pickup's sparkle: the pickup (its +0xc and +0x174 are read each frame); in
                             * the loss's fade the object whose +0xc it starts from (read each frame) */
    uint8_t held;           /* a seed's sparkle turns about the seed's +0xc of the frame, an energy pickup's about org */
    float delay;            /* +0x84 in the take's burst: the wait before its start */
    int32_t launch;         /* +0x5c there: 1 (a seed) or 2 on its first particle, which starts the dashboard's */
    int32_t idx;            /* +0x7c in a pinwheel's spark: its marker (0x4372c0(1, out, idx)); owner = +0x58, dir =
                             * +0x5c (its way, normalized), org = +0x68 (the marker's first point), pr = +0x78; +0x5c
                             * in the sprite module's following glow (owner +0x58) */
    float lift;             /* +0x60 there: its height above the object */
    int fn;                 /* +0x88 */
    /* the streak 0x487330 a star's update adds to list 5 (from org to pos), kept for the frame */
    uint8_t streak;
    uint8_t col[3];         /* +0x58..+0x5a in a sparkle of the gift's butterfly: its colour at the start */
    float spin;             /* +0x74 in a puff of type 326's (0x492870): its turn as a float, ang = fistp of it */
    /* in a dandelion's seed (type 300, 0x4975d0): org = +0x58, its step a frame; phase = +0x68 (rand01), the wobble's;
     * flag = +0x6c, slowed */
    /* in one of type 160's (0x499860): org = +0x58 the object's +0xc, dir = +0x64 its way, idx = +0x70 its place on
     * the ring (a step of the 512-step tables), flag = +0x78 lit (its first update at age 0 or later), owner = +0x7c
     * (the object, whose +0x174 it reads: the host's obj_seen), dying = +0x80 (that read gave 0 once) */
    uint8_t dying;
} Particle;

/* a mark's state of the sprite module (src/sprite.c), 0x491de0 (0x18 bytes, 5 rand()): turn a, pulse phase b
 * (0..511), clock, period 14, the glows' clock, flip */
typedef struct {
    int32_t a, b;          /* +0, +4 */
    float clock, period;   /* +8, +0xc */
    float emit;            /* +0x10: the time to the next glow (0x4921a0) */
    uint8_t flip;          /* +0x14 */
} SprMark;

/* list T (0x58 bytes, 1000 at +0, the count +0x70cb0; 0x48dd80): timers */
/* the update +0x4c 0x48e760; the end +0x54 0x48f770; the update 0x4895d0 (the camera's shake); the update 0x490df0
 * (the loss's fade) */
/* the update 0x460f00: a gas jet's puff (src/gasjet.c); the update 0x494eb0: a bonus collector's take; the update
 * 0x491060: a pinwheel's sparks (type 240); the update 0x492560: a flash of type 130's landing (0x492420); the update
 * 0x492e20: type 11's hit (0x492de0), its countdown +0x1c in kclock; the update 0x4916e0: an opened gift box's
 * sparkles (0x4916b0), the box +0x1c in target, its clock +0x20 in kclock; the updates 0x49b240, 0x49aa50 and
 * 0x49b060: the power-ups' FX while her clock runs (types 24, 25 and 26, docs/COLLECT.md §8); the update 0x4947f0:
 * the FX of a bonus collectors' lock (0x494770), the object +0x2c in target, its clock +0x1c in kclock; the update
 * 0x49bc30: a spiral of tool 4's take-off or landing (0x49ba20); the blots' wipe (docs/PARTICLE.md §33): the update
 * 0x4901b0 with the end 0x490040 (a puff of foam), the update 0x4900e0 (a bubble: its way +0x1c..+0x24 in vel) and the
 * update 0x490240 (a glint of the wipe's end); pos is their point on the screen (640 x 480); the updates 0x492910 and
 * 0x4926c0: type 326's (part_t326_rise, its clock +0x1c in kclock and the object's +0x34 in vel; part_t326_puff, its
 * clock +0x20 in kclock); the update 0x493d20: the sparkle (part_sparkle, its clocks +0x1c in kclock, +0x20 in
 * pw_a) */
enum { PART_T_NONE, PART_T_SPARK, PART_T_BURST, PART_T_SHAKE, PART_T_LOSSFADE, PART_T_JET, PART_T_KEY, PART_T_SPIN,
       PART_T_SPRFLASH, PART_T_CRATE, PART_T_GIFT, PART_T_SHOE, PART_T_SHIELD, PART_T_BOUNCE, PART_T_LOCK,
       PART_T_HELIX, PART_T_WADE, PART_T_FOAM, PART_T_BUBBLE, PART_T_GLINT, PART_T_TWIST, PART_T_TWSTRIP,
       PART_T_T326_RISE, PART_T_T326_PUFF, PART_T_SPARKLE };
typedef struct {
    float life, age, t;     /* +0, +4, +8 */
    float pos[3];           /* +0xc: the second burst's point */
    float start[3];         /* +0x1c: the spark's start (the wand's tip) */
    int32_t target;         /* +0x28: the object it flies to (its +0xc, read each frame) */
    float next_a;           /* +0x2c: the time to the next sparkle */
    float ang;              /* +0x30: its turn about the way, 0..6.28 */
    float next_b;           /* +0x38: the time to the next glow */
    int32_t cam;            /* +0x1c in the shake's: the camera */
    /* the loss's fade (0x490d40): target = +0x1c, the object it follows */
    float way[3];           /* +0x20 */
    float period, clock;    /* +0x30, +0x34: a billboard each period, the first at once */
    float blife;            /* +0x38: their life */
    float turn, dist;       /* +0x3c, +0x40: their turn about y, how far they fly */
    GasPuff jet;            /* a gas jet's puff: +0x1c.. (gasjet.h) */
    int32_t jet_idx;        /* +0x30: its jet (the object's slot) */
    float kclock;           /* +0x1c in a bonus collector's take: the time to its next sparkle */
    /* a pinwheel's (0x490fc0): target = +0x1c the object, period +0x28, clock +0x2c, blife +0x30, turn +0x34 (its
     * spread's share, given to the sparks' +0x74, which nothing reads), dist +0x38, far_ +0x40 (far is a macro of
     * windef.h); +0x3c is the object's +0x174 (the host's obj_seen) */
    uint8_t far_;
    /* a flash of type 130's landing (0x492420): its way +0x1c..+0x24 and its mark +0x28 (0x491de0) */
    float vel[3];
    SprMark mk;
    /* the power-ups' (0x49b370, 0x49b000, 0x49b200; the player [0x4d554c]+0x9c at +0x30, +0x2c, +0x20 is the
     * host's her): the shoe's strip: pw_a = +0x1c its scroll (0..127), pw_n = +0x20 its y, pw_b = +0x24 its speed,
     * pw_c = +0x28 its grey; type 25's quads: pw_n = +0x1c their turn at the start, pw_a = +0x20 the turns (4),
     * pw_b = +0x24 the size (0.8), pw_c = +0x28 the fade; type 26's: last = +0x24 the trail's last point */
    float pw_a, pw_b, pw_c;
    int32_t pw_n;
    float last[3];
    /* what the update gave the draw: the shoe's colour and scroll (fistp), type 25's colour, side and turn; pos is
     * type 25's centre (her +0xc, 100 up); pw_on: drawn this frame */
    uint32_t pw_col;
    int32_t pw_u;
    float pw_s;
    uint8_t pw_on;
    /* a spiral of tool 4's (0x49ba20; pos = +0xc its foot): its axis +0x1c (0, 1, 0) up or (0, -1, 0) down, its
     * height +0x28, its head's climb +0x2c (150 a second), its radius at the foot +0x30 and at the top +0x34, its turn
     * +0x38 (0 or 3.14), +0x40 a sign nothing reads; hx_n: the points drawn this frame (0 under 2) */
    float hx_ax[3], hx_top, hx_h, hx_r0, hx_r1, hx_ph, hx_sign;
    int32_t hx_n;
    /* a step of her wade (0x48c180; docs/PARTICLE.md §32): the marker mask +0x20 (1 << 25 or 1 << 26), the node's
     * axes 0 and 1 at the step +0x24..+0x38 and its point +0x3c; what the update 0x48ba90 gave the draw this frame:
     * wd_on, the picture (87 + its distance x 0.15, 14 at most), each ribbon's four corners (Q - 5 R, Q + 5 R, the
     * step's point + 5 A and - 5 A) and its sort point Q */
    uint32_t wd_mask;
    float wd_ax[2][3], wd_at[3];
    uint8_t wd_on;
    int32_t wd_img;
    float wd_c[2][4][3], wd_q[2][3];
    /* type 102's whirlwind (0x493000, docs/WHIRLWIND.md): target = its NPC (+0x3c; +0x1c and +0x20 point to its
     * +0x3fc and +0x408). The emitter 0x493070: tw_h, tw_r, tw_c = +0x24, +0x28, +0x2c (the NPC's +0x428, +0x420,
     * +0x424: height, radius at the foot, at the top), the strips' clock tw_ca +0x30, the swirl's tw_cb +0x34, the
     * ring's countdown tw_cc +0x38. A strip 0x493540: its axis tw_ax +0x1c, height tw_h +0x28, head tw_head +0x2c,
     * radius at the foot tw_r0 +0x30 and at the top tw_r1 +0x34, turn tw_ph +0x38; what the update made for the draw:
     * tw_n points (0 under 2), tw_pt, the sort point tw_sort (the NPC's +0x3fc then) and the eye it was made for */
    float tw_h, tw_r, tw_c, tw_ca, tw_cb, tw_cc;
    float tw_ax[3], tw_head, tw_r0, tw_r1, tw_ph;
    int32_t tw_n;
    float tw_pt[15][3], tw_sort[3], tw_eye[3];
    uint8_t tw_eye_on;
    int fn;                 /* PART_T_* */
    uint32_t id;            /* the port's: as Particle's */
} PartTimer;

/* list M (0xa4 bytes, 500 at +0x5cc60, the count +0x70cbc; 0x48de20): quads turned by their own matrix */
enum { PART_M_NONE, PART_M_PETAL, PART_M_FX1512 };   /* the update +0x98: 0x48f2d0, 0x49c7f0 */
typedef struct {
    float life, age, t;     /* +0, +4, +8 */
    float pos[3];           /* +0xc */
    uint8_t rgba[4];        /* +0x1c..+0x1f */
    int32_t ang;            /* +0x20: a turn in its own plane (512 steps) before the matrix */
    float size;             /* +0x24 */
    int img;                /* +0x30 */
    int uv;                 /* +0x34: 0..3 */
    int kind;               /* +0x3c: the renderer's list */
    float m[9];             /* +0x40: rows 0 and 1 are the quad's axes */
    uint8_t hidden;         /* +0x64 */
    float org[3];           /* +0x68 */
    float r, phi, omega;    /* +0x74, +0x78, +0x7c; message 1512's: its way */
    uint8_t flag;           /* +0x80: waits for its start */
    float speed;            /* +0x80 in message 1512's: its speed */
    uint8_t grey;           /* +0x84 there: the colour 0x80 with the alpha only (else grey and alpha) */
    int fn;                 /* +0x98 */
    uint32_t id;            /* the port's: as Particle's */
} PartMat;

/* the FX "WindyLeaf" of a blower (type 170, src/wind.c): 20 records of 0xa4 bytes at its +0x1ac + 4 (the ctor
 * 0x498e40), not the pool's; its mode +0xcd4: 1 billboards (0x486d90), 0 quads turned by their own matrix (0x485d50
 * into 0x55a120, then 0x486320(0)) */
typedef struct {
    float life, age;        /* +0, +4: a flight lasts life - 1 s (the init's t); age < 0 waits */
    float pos[3];           /* +0xc */
    uint8_t rgba[4];        /* +0x1c..+0x1f */
    int32_t ang;            /* +0x20: the billboard's turn (512 steps) */
    float size;             /* +0x24 */
    int img;                /* +0x30: a texture record of the common bank */
    int uv;                 /* +0x34 */
    int kind;               /* +0x3c: the renderer's list (4) */
    float m[9];             /* +0x40: the quad's matrix (mode 0) */
    float r0, r1, len;      /* +0x68, +0x6c, +0x70: the blower's +0x178, +0x17c, +0x198 at the flight's start */
    float phase, turns;     /* +0x84, +0x88: its turn about the cone's axis at the start, the half-turns of a flight */
    uint8_t fresh, stop;    /* +0x8c: shown from its next step; +0x8d: ends at the end of its flight (0x499840) */
} WindLeaf;
typedef struct {
    WindLeaf l[20];
    int32_t mode;           /* +0xcd4 */
} WindLeaves;
/* what a step of the leaves makes for the frame: billboards and turned quads */
typedef struct {
    Particle *q;
    int nq, maxq;
    PartMat *m;
    int nm, maxm;
} WindOut;
/* 0x498e80(owner, t, mode): the 20 flights of t s (life t + 1), leaf i waiting i x (0.05 t + a rand() of 0.02);
 * its turn, its half-turns len / 300 .. len / 200, and its picture (mode 0: three turns of its matrix, side 100,
 * image 13 or 124; mode 1: side 60 or 180, image 54 or 4 by rand() % len < 500, a turn of rand() % 512). 7 (mode 0)
 * or 5 rand() a leaf */
void part_wind_init(WindLeaves *e, float t, int mode, float len, float r0, float r1);
/* 0x499840: each leaf ends after its flight */
void part_wind_stop(WindLeaves *e);
/* 0x499180(speed) ("ProcessFxWindyLeaf Speed : %f", the tick passes -1) with the game's dt [0x55a110]: a leaf past
 * its flight starts another (2 rand(): the picture and the half-turns) or ends; one flying is at u = age / flight
 * along the cone (pos, dir), r0 .. r1 out from its axis, turned u x turns half-turns from its phase, faded out in
 * its last 0.3 s; mode 0 turns its matrix, mode 1 its billboard (dt x 400 steps) */
void part_wind_tick(WindLeaves *e, float speed, float dt, float len, float r0, float r1, const float pos[3],
                    const float dir[3], WindOut *out);

/* what the pool reads of the world */
typedef struct {
    void *ctx;
    int (*obj_pos)(void *ctx, int32_t slot, float out[3]);   /* an object's +0xc; 0 = none */
    int (*outfit)(void *ctx);                                /* player 0's +0xba4 (-1 her own) */
    int (*img_w)(void *ctx, int img);                        /* a common texture record's +0: its width */
    void (*shake)(void *ctx, int32_t cam, float dt);         /* 0x40dbf0(cam, dt): the step of that camera's shake */
    int (*obj_seen)(void *ctx, int32_t slot);                /* a pickup's +0x174 (the sphere tick 0x466390) */
    int (*frozen)(void *ctx);                                /* App+0x190 bit 0x40: tool 3's sequence */
    void (*launch)(void *ctx, int kind);                     /* 0x494190 (1) / 0x4943a0 (2) at her place on the screen */
    GasJet *(*jet)(void *ctx, int32_t slot);                 /* a puff's jet (its +0x30) */
    int (*eye)(void *ctx, float out[3]);                     /* [0x55a118]: the camera's eye; 0 = none */
    float *(*obj_d2)(void *ctx, int32_t slot);               /* a pinwheel's +0x17c: its distance to the eye, squared */
    /* 0x4372c0(1, out, idx): the idx-th marker node of the object's model whose N+8 holds bit 1, its two points
     * through the node's posed matrix. 0 = none */
    int (*marker1)(void *ctx, int32_t slot, int32_t idx, float p0[3], float p1[3]);
    /* 0x492560's draw, a flash of type 130's landing: the sprite module's picture 8, side 100 pulsing, grey 0x80 at
     * alpha a, then 0x491e60(pos) with the mark m, into the frame's sprites */
    void (*spr_flash)(void *ctx, SprMark *m, const float pos[3], uint8_t a, float dt);
    /* player 0's power-up clocks: 0 the shoe +0xd24, 1 type 26's +0xd28, 2 type 25's +0xd2c */
    float (*power)(void *ctx, int k);
    /* player 0's +0xc (0x44cab0(0)); 0 = none */
    int (*her_pos)(void *ctx, float out[3]);
    /* 0x452ee0(0) then 0x435360(mask, out, 2): the world matrix of her first mesh node whose N+0xc holds the mask,
     * rows as the port's matrices (column 3 the point); 0 = none (the original reads its buffer as it is) */
    int (*her_node)(void *ctx, uint32_t mask, float m[3][4]);
    /* camera 0's view matrix as the frame set it (0x423200: R+0x20c), its columns x and y: x = ((p.z m[0][2] +
     * p.y m[0][1]) + p.x m[0][0]) + m[0][3], y likewise with m[1]; 0 = none */
    int (*view2)(void *ctx, float m[2][4]);
    /* camera 0's forward axis (its +0x24: 0x40c280 / 0x40c130, or the render camera 0x4d6300's, through 0x40dd50);
     * 0 = none */
    int (*cam_f)(void *ctx, float out[3]);
    /* the blots' wipe (0x48f8e0): the splat bird's +0x1b4 ([0x545184]; 0 = none), the render size ([0x4ec378]+4, +8),
     * the clock [0x50d174]+0x20 of the frame, and the sound events 0x456200 (stop 0) / 0x456240 (stop 1), 2D */
    float (*bird_lvl)(void *ctx);
    void (*screen)(void *ctx, int *w, int *h);
    float (*clock)(void *ctx);
    void (*sound)(void *ctx, int32_t id, int stop);
    /* type 102's NPC (docs/WHIRLWIND.md): its +0x3fc (where its whirlwind stands), +0x408 (its axis), +0x41c (the
     * reset's countdown, which ends its strips and billboards) and +0x2e3 (hidden). 0 = none */
    int (*twist)(void *ctx, int32_t slot, float pos[3], float up[3], int32_t *kill, int *hidden);
} PartHost;

/* the screen's splashes of 0x495cf0 / 0x495e00 (docs/PARTICLE.md §31): an element of 0x5ce128 (0x20 bytes) */
typedef struct {
    float x, y, z;   /* +0: its top middle, in the render size's pixels */
    float w, h;      /* +0xc, +0x10: its size (h grows) */
    float v;         /* +0x14: h's growth a second */
    float time;      /* +0x18: what is left of it */
    int8_t idx;      /* +0x1c: its quarter of image 86 (0..2) */
} PartSplat;
#define PART_SPLAT_MAX 71   /* 0x5ce128 .. 0x5cea0c */
/* a vertex of FVF 0x144 (XYZRHW, DIFFUSE, TEX1; 28 bytes), as src/text.h's TextVtx */
typedef struct { float x, y, z, rhw; uint32_t c; float u, v; } PartSVert;
typedef struct {
    uint8_t on;      /* [0x5cea0c] */
    uint8_t mode;    /* [0x5cea14]: 0x495cf0 sets 0, nothing else writes it */
    int32_t n;       /* [0x5cea10] */
    PartSplat e[PART_SPLAT_MAX];
    int nv;          /* this frame's vertices into the renderer's list 7: 3 (a degenerate first triangle), then 6 an
                      * element drawn; 0 = no entry */
    PartSVert v[3 + 6 * PART_SPLAT_MAX];
} PartScreen;

/* type 321's blots on the screen (0x48f790 / 0x48f8e0, docs/PARTICLE.md §33): the splashes' elements and draw, with a
 * wipe across them */
#define PART_BLOT_MAX 70   /* 0x5cd1e8 .. 0x5cdaa8 */
typedef struct {
    uint8_t on;       /* [0x5cdab4]: some are left */
    uint8_t slide;    /* [0x5cdac9]: 0x490310, they slide down for their last 7 s */
    int32_t n;        /* [0x5cdab8] */
    PartSplat e[PART_BLOT_MAX];
    float cur[3];     /* 0x5cdaa8: the wipe's head (the render size's pixels); z 0 */
    float r2;         /* 0x5cd1d4: the reach, squared (10000) */
    uint8_t wipe;     /* [0x5cdac8]: 0x48f8b0 starts it */
    uint8_t ending;   /* [0x5cdaca]: its last 2 s, the glints */
    uint8_t ping;     /* [0x5cdacb]: every other glint sounds */
    float clock;      /* [0x5cdabc]: 5 s across (clock x 0.2 never past the bird's +0x1b4), then the end's 2 */
    float emit;       /* [0x5cdac0]: the foam's (0.025 of the clock each), the glints' (0.4 s) */
    float lvl;        /* [0x5cdac4]: the bird's +0x1b4 as the wipe last read it */
    float snd_at;     /* [0x4d231c]: the clock of the last squeak 0x63 (-1 at start) */
    int nv;           /* this frame's vertices for the renderer's list 7, as PartScreen's */
    PartSVert v[3 + 6 * PART_BLOT_MAX];
} PartBlots;
/* 0x457c10(x, y, sprite, sx, sy, colour, flag, 0) as an update of list T asked it */
typedef struct { float x, y, sx, sy; int sprite; uint32_t c; int flag; } PartSpr;

#define PART_MAX 1000
#define PART_XQ_MAX 512
#define PART_T_MAX 1000
#define PART_M_MAX 500
typedef struct ParticlePool {
    PartTimer tl[PART_T_MAX];
    int nt;                 /* +0x70cb0 */
    Particle b[PART_MAX];
    int nb;                 /* +0x70cb4 */
    PartMat m[PART_M_MAX];
    int nm;                 /* +0x70cbc */
    PartHost host;
    float wake_pt[2][3];    /* 0x5ceb18, 0x5ceb24: the boat's two wake points of the last ride frame */
    float ride_dir[3];      /* [0x559aa0]: her facing of the last ride frame (0x47f29b) */
    float ride_pt[3];       /* [0x559ac0]: her point on the trajectory then */
    PartScreen scr;         /* 0x495cf0's splashes on the screen */
    PartBlots blot;         /* 0x48f790's blots on the screen and their wipe (0x48f8e0) */
    int nspr;               /* this frame's 2D sprites from the walk (0x457c10 from the updates of list T), in order */
    PartSpr spr[PART_T_MAX];
    int nxq;                /* this frame's second quads from list B's updates (0x486d90 in a dandelion's seed's
                             * 0x497760), in order; drawn with the walk's */
    Particle xq[PART_XQ_MAX];
    float fdt;              /* [0x50d174]+0x28, the frame's own dt (type 102's emitter and strips): at the walk the same
                             * as [0x55a110], so part_frame's */

} ParticlePool;

/* a camera's axes as 0x55a0dc / 0x55a034 / 0x55a0ac / 0x55a07c hold them: the unmirrored right, up, forward */
typedef struct { float r[3], u[3], f[3]; } PartAxes;

void part_clear(ParticlePool *pp);
/* 0x48ddc0: the next free one, cleared as the original clears it; NULL with 1000 live */
Particle *part_take(ParticlePool *pp);
/* 0x48dd80 for a gas jet's puff (gasjet_tick); NULL with 1000 live */
PartTimer *part_take_jet(ParticlePool *pp);
/* 0x48b690(at, mask): the hurt's stars at her middle, in each camera of mask that is on (cam_on[i], 0x419f10):
 * a glow and 8 stars thrown out across the screen; 4 rand() a star */
void part_stars(ParticlePool *pp, const float at[3], int32_t mask, const int cam_on[4], const PartAxes cam[4]);
/* 0x48d700's walk of lists T, B and M with the frame's dt ([0x55a110]) */
void part_frame(ParticlePool *pp, float dt);
/* 0x48b5a0(at), when tool 4 is picked (src/flutter.c): two sparkles of list B at at (life 0.35, image 65, list 5,
 * side 20, grey 0x80, alpha 0xff, one rand() % 512 each: the turn). Their update 0x48b640: side += dt x 150, grey
 * fistp((1 - t) x 255) */
void part_flutter_spark(ParticlePool *pp, const float at[3]);
/* 0x48a654.. in tool 1's controller 0x48a2f0: n drops of list B at at (life, image 68, list 4, a turn of rand() %
 * 512, side rand01 x 3 + 10, grey 0x80, alpha 0xff), flying at 300 x dir, dir first spread by +- spread on each axis
 * and normalized when spread is not 0 (3 rand01). Their update 0x48a840: alpha fistp((1 - t) x 255), the way's y
 * less dt x 800, a step along it, then turned along its way on the screen (PartHost.view2). The number made */
int part_drip(ParticlePool *pp, const float at[3], const float dir[3], int n, float spread, float life);
/* 0x48ac9d.. in tool 3's controller 0x48aa70: a sparkle of list B at at (life 1, image 67, list 5, a turn of rand()
 * % 512, side 40, grey 0x80, alpha 0xff). Its update 0x48ad30: grey fistp((1 - t) x 128). 1 = made */
int part_wand_trail(ParticlePool *pp, const float at[3]);
/* the seeds' throw of kind 2's controller 0x489880 (tool 2, the StrawberryBox; docs/TOOLS.md §2.2):
 * - part_seed_glint (0x489a70..): a glint of list B at at, the seeds' first marker (life 0.5, image 44, list 5, side
 *   20, a turn of rand() % 512, grey 0x80, alpha 0xff). Its update 0x48a0f0: y -= dt x 150, side += dt x 40, past
 *   t 0.5 grey fistp((1 - t) x 2 x 128). 1 = made
 * - part_seed_ring (0x489b96..): 6 billboards (life 0.8, image 18, list 4, side 65, a turn of rand() % 512) from at
 *   along (cos 1.0466667 i, 0, sin 1.0466667 i). Their update 0x48a160: at + t 200 along the way, sin(3.14 t) x 30
 *   up, side += dt x 100, alpha fistp((1 - t) x 255)
 * - part_seed_spark (0x489cd9..): 2 sparkles (life 1, list 5, image 16 then 44, side (rand01 + 1) x 20 x 3, a turn of
 *   rand() % 512) at b, moved rand01 x 50 along a way of three rand01 x 100 - 50 (normalized); 30 up when t is 3 or
 *   more, else 60 toward the eye [0x55a118]: 6 rand() each. Their update 0x48a250: grey fistp(2 min(t, 1 - t) x 90),
 *   side += dt x 80 */
int part_seed_glint(ParticlePool *pp, const float at[3]);
int part_seed_ring(ParticlePool *pp, const float at[3]);
int part_seed_spark(ParticlePool *pp, const float b[3], float t);
/* 0x492420(pos), type 130's landing: 20 timers of list T (life 1.5), each a mark (0x491de0, 5 rand()), a way of
 * three rand01 (2r - 1, 2r + 1, 2r - 1) normalized, moved rand01 x 70 + 30 along it and flying at 200 x it (9 rand()
 * each). Their update 0x492560: its way's y less dt x 200, a step along it, alpha 255 to t = 0.5 then 255 x 2(1 - t),
 * and the flash (PartHost.spr_flash) */
void part_spr_burst(ParticlePool *pp, const float pos[3], PartTimer *made[20]);
/* 0x492de0(pos), type 11's hit (message 345, src/crate.c): a timer of list T (life 0.15) whose update 0x492e20 counts
 * +0x1c down by dt and, when out (at once), adds 0.2 and throws 8 billboards (life 0.8, image 18, list 4, side 130,
 * grey 0x80, alpha 0xff, one rand() % 512 each: the turn) along (cos 0.785 i, 0, sin 0.785 i) from 50 up the timer's
 * point. Their update 0x492c80: at start + t 200 along the way (+ sin(3.14 t) x the timer's t x 60 up), side +=
 * dt x 100, alpha fistp((1 - t) x 255) */
void part_crate_hit(ParticlePool *pp, const float pos[3]);
/* 0x492670(pos, obj), type 326 coming back (its state 0's end, src/view.c t326_tick): a timer of list T (life 3)
 * whose update 0x492910 counts +0x1c down by dt; when out, while its age is <= 2, it adds 0.13 and lays 5 shards in
 * a line along the object's +0x34 (axis, fixed: the class never turns), at (0.25 i - 0.5) x 200 from pos, each
 * along (cos 1.256 i, 0, sin 1.256 i) from its own point 50 up (alpha x 128, update 0x492d30); after, it adds 0.2
 * and throws 8 along (cos 0.785 i, 0, sin 0.785 i) from pos 50 up (update 0x492c80, type 11's shard). Each: life
 * 0.8, image 18, list 4, side 100, grey 0x80, alpha 0xff, one rand() % 512 (the turn), lift = the timer's t */
void part_t326_rise(ParticlePool *pp, const float pos[3], const float axis[3]);
/* 0x492630(pos), type 326 out again (its state 1's end): a timer of list T (life 1) whose update 0x4926c0 counts
 * +0x20 down by dt and, when out, adds 0.1 and makes 3 billboards (life 2; i odd: list 4, side 85, image 12; even:
 * list 5, side 35, image 16; grey 0x80, alpha 0xff): a way of three rand01 (2r - 1, r - 0.5, 2r - 1) normalized,
 * pos (rand01 x 230 + y) + 70 up, then rand01 x 20 + 30 along the way, the turn rand01 x 512 (7 rand()). Their
 * update 0x492870: grey or alpha fistp((1 - t) x 255), dt x 150 along the way, the turn += dt x 100 */
void part_t326_puff(ParticlePool *pp, const float pos[3]);
/* 0x493ce0(pos), the sparkle: a planted dream plant (tool 2, src/view.c tool_plant) and a gift bought at a stand of the
 * Garden (type 340's 0x464350). A timer of list T (life 1) whose update 0x493d20 counts both its clocks (+0x1c, +0x20)
 * down by dt; when the first is out it adds 0.2 and throws 8 shards along (cos 0.785 i, 0, sin 0.785 i) from pos (life
 * 0.8, list 4, side 100, image 18, one rand() % 512, lift = the timer's t; update 0x494040 = type 11's 0x492c80);
 * when the second is, it adds 0.05 and makes 3 puffs as type 326's (0x4940f0 = 0x492870), pos (rand01 x 350 + y) +
 * 150 up. Both clocks start at 0: the first tick throws both */
void part_sparkle(ParticlePool *pp, const float pos[3]);
/* 0x4975d0(pos, way), a dandelion's seeds (type 300, message 475, src/flutter.c dandelion_blow): 20 of list B at pos
 * + 10 up (life 10, image 64, list 4, uv 1, side 30, grey 0x80, alpha 0xff, a turn of 0x80 - rand() % 128), each
 * flying along way spread by (r x 0.5, r x 0.5, r x 0.5 - 0.25), normalized, x (r x 7 + 1) a frame, and a phase r:
 * 6 rand() each. Their update 0x497760: the turn down by fistp(dt x 80) while above -10 and wobbled by the sine table at (phase +
 * age) x 1000; slowed to a quarter after 0.1 s; image 64 into 62 from 1.5 to 2.5 s (a second quad of 64 at 1 - u);
 * faded from 9 s; a step of its way */
void part_dandelion(ParticlePool *pp, const float pos[3], const float way[3]);
/* 0x499860(pos, way, &seen), type 160's start (slot 34 0x46a940): 100 of list B at pos (life 2, image 42, list 5, side
 * 90, black, alpha 0xff, a turn of rand() % 512: one rand() each), ten rings of ten, ring k waiting k x 0.1 s (age
 * -k x 0.1), each at its place idx = (i % 10 + 5) x 14 on the ring. Their update 0x4999a0: lit grey 0x80 at age 0;
 * the owner's +0x174 (owner: its slot) read each frame, and once 0 the next pass of age 1 ends it (life 0), else age
 * -= 1 (side 50, grey 0x80) and it goes round again; at its place on a ring about way, moved along way by (2 - 2.4
 * age) 2.4 age, turned toward camera 0's eye and spread by age x 300 from pos; the side grows by 175 / (1 / dt); from
 * 0.875 s faded out over 1/8 s */
void part_t160(ParticlePool *pp, const float pos[3], const float way[3], int32_t owner);
/* 0x4916b0(box), an opened gift box (type 27's take, docs/COLLECT.md §7): a timer of list T (life 3) whose update
 * 0x4916e0 counts its clock (1 at the start) down by dt and, when out (<= 0), adds 0.05 and throws one billboard
 * (life 0.7, image 67, list 5, side 30, grey 0x80, alpha 0xff, a turn of rand() % 512) from the box's first marker of
 * bit 1 (0x4372c0(1, out, 0)) at 150 along its way, each axis + rand01 - 0.5, normalized (3 rand01). Their update
 * 0x4918e0: grey fistp((1 - t) x 128), side += dt x 50, turn += fistp(dt x 256), a step of dt x the speed */
void part_gift_fx(ParticlePool *pp, int32_t box);
/* 0x4914b0(clock, pos), the gift's butterfly's trail (type 111, 0x45e450): the clock -= dt; once below 0 it gets 0.03
 * more (within 3000 of the eye [0x55a118]) or 0.3, and one billboard (life 1, image 16, list 5, side 20, a turn of
 * rand() % 512) starts at pos + 3 x (rand01 x 40 - 20), its colour 3 x 0x41ffd0(40, 128) (rand() % 88 + 40), alpha
 * 0xff: 7 rand() a sparkle. Their update 0x491610: each channel fistp((1 - t) x its colour), side += dt x 10 */
void part_gift_trail(ParticlePool *pp, float *clock, const float pos[3], float dt);
/* a power-up's take FX (docs/COLLECT.md §8), list T for len s while her clock runs (the update ends the timer once
 * it is not above 0):
 * - type 24, 0x49b370: four strips (i, j in 0..1): their scroll i x 64, y 127 i + 300 j, speed (ij + j + i) x 0.1 +
 *   0.5; each frame (0x49b240) the grey fades in over 0.3 s (x 423.33) and out over the last 0.7 (x 181.43, from 127),
 *   the scroll += dt x speed x 508 (0 past 127), and a 0x421a20 quad at (0, y), 1524 x 254, texels (scroll, 0) +
 *   (381, 127) of common image 113, grey with alpha 0xfe, added (0x207): part_shoe_quad;
 * - type 25, 0x49b000: a turn of 0x41ffd0(0, 0x80) (1 rand()), 4 turns over its life, size 0.8; each frame
 *   (0x49aa50) the fade += dt x 2.5 to 0.4 s, -= dt to 0.6 s, and two quads (part_shield_quads);
 * - type 26, 0x49b200: each frame (0x49b060) the point 20 behind her node 0x4000000 (its third row); once it is 60
 *   from the last one, a billboard there (life 1, image 111, list 5, side 80, a turn of rand() % 512, grey 0x80 alpha
 *   0xff; 0x49b1c0: grey fistp((1 - t) x 128)) */
void part_power_fx(ParticlePool *pp, int type, float len);
/* 0x494770(obj, pos, v, len), the FX of a bonus collectors' lock on its placed object (type 310's fill 0x467140 with
 * len 1, its state 3 with 0.7; docs/HUD.md §7, docs/PARTICLE.md §27): a timer of list T whose update 0x4947f0 counts
 * its clock (0 at the start) down by dt and, when out (<= 0), adds 0.035 and makes one billboard (life 1, list 5,
 * side (rand01 x 7 + 18) x 0.5, image 67 when rand() % 3 > 0 else 16, a turn of rand() % 512, grey 0x80 alpha 0xff)
 * at u = rand01 of the way from the object's second marker of bit 1 to 0.75 of the way to its first (their first
 * points, 0x4372c0(1, out, 1 / 0)), each axis + rand01 x 60 - 30, then 100 toward the eye [0x55a118]: 6 rand() a
 * billboard. Their update 0x494b30: grey fistp(2 min(t, 1 - t) x 128), side += dt x 40. pos and v only set the
 * timer's +0xc, which nothing reads */
void part_lock_fx(ParticlePool *pp, int32_t obj, float len);

/* 0x48e6c0(start, &target+0xc, ..): tool 3's spark from the wand's tip to an object, a timer of list T whose update
 * 0x48e760 spirals about the way and drops sparkles; its life (the distance x 0.00125) is returned, 0 with no room */
float part_spark(ParticlePool *pp, const float start[3], int32_t target, const float to[3]);
/* 0x48eb30(at, a, b): a burst. With a and b clear 10 petals of list B and 10 of list M rising in a spiral (110 rand());
 * else smoke of list B (25 of image 14, or 20 of the outfit's picture with b) and 20 of it added (5 rand() each) */
void part_burst(ParticlePool *pp, const float at[3], int a, int b);
/* 0x48f6d0(entry): the conversion's burst at the object (+100 up for a = 2): 0x48eb30(at, a == 0, simple), and for a
 * simple one a timer of 0.4 s that ends in 0x48eb30(at, 0, 1) */
void part_convert(ParticlePool *pp, const float obj_pos[3], int32_t a, int simple);
/* the timer of a camera's shake (0x489570, 0x489530): an entry of list T that lives life seconds; its update 0x4895d0
 * hands the pool's dt to that camera's scripts' holder each frame (the host's shake), so the shake stands still
 * while the pool does. 0 with no room (the original then starts no shake) */
int part_shake(ParticlePool *pp, int32_t cam, float life);
/* 0x490d40(&owner+0xc, way, life, period, blife, spread, dist, n), the loss's fade (type 210, 0x45c434: life = blife =
 * half the fade's, period 0.2, spread 0.2618 (15 degrees), dist 300, n 3): n timers of list T, turns -spread/2 ..
 * spread/2. Each one's update 0x490df0 counts its clock down by dt and, when out, sets it to the period and takes a
 * billboard (image 51, list 5, side 100, white; one rand() % 512: its turn). The billboard's update 0x490ea0: grey
 * _ftol((1 - t) 255), at the owner's +0xc of the frame + (0, 0, t dist) turned about y by its turn (0x40f660), then
 * into the frame 0x489640 builds from the way */
void part_lossfade(ParticlePool *pp, int32_t owner, const float way[3], float life, float period, float blife,
                   float spread, float dist, int n);
/* 0x49b930(her, v) from the ride (0x47f304, MG_01 and MG_06; v = her new facing x the speed): the clock [0x5ceb30]
 * counts dt down; with both points (her model's markers 0 and 1, 0x4372c0(0, out, 0 / 1); have = 0: "No vector in
 * the boat for the FX", nothing else) they are kept, and when the clock is out it is set to 0.5 and one billboard
 * (0x49b7c0) is thrown from the point the toggle [0x4d23d0] picks, the toggle flipped. Its update 0x49b8b0 follows
 * that point: + t x -200 along v (normalized) + t x 100 up, side (t + 0.25) x 64, alpha (1 - t) x 255. One rand()
 * (% 512: its turn) a billboard. The clock, the toggle and the points are the exe's statics, never reset (the
 * clock starts at 0, the toggle at 1) */
void part_wake(ParticlePool *pp, int have, const float p0[3], const float p1[3], const float v[3], float dt);
void part_wake_state(float *clock, int *side);   /* [0x5ceb30], [0x4d23d0] (the logs) */
/* type 8 (vtable 0x4be858, ctor 0x46e420): the mini-games' motes. Its tick (slot 6, 0x46e980) counts the clock
 * +0x170 down by the pool's dt; when out, the phase +0x16c += 0.1416, rand() % 2 picks a mote (0x46e540: images 4..6,
 * list 4) or a glow (0x46e770: image 7, list 5), the clock is set to 0.25. Slot 1 clears the phase, slot 2 the clock.
 * idx is its +0x174 (the ctors' count [0x559acc] then), n that count now. The motes run 7.5 s from 4000 ahead of her
 * point to 2000 behind, turning about her facing at 700..1225 (docs/PARTICLE.md §11) */
typedef struct { float phase, clock; int32_t idx; } PartMote;
void part_mote_tick(ParticlePool *pp, PartMote *m, int32_t n, float dt);

/* 0x495270(at, seed) / 0x495bf0(at, pickup), when the pickup comes into view (and for a seed she drops): three
 * sparkles of list B (image 11 / 81, list 5, side 100, grey 0x80, one rand() % 512 each: the turn), a third of a
 * circle apart. Their update 0x495350 / 0x495b20 holds the age at 0 and turns them at 400 steps a second, 35 / 55 out
 * in the xz plane, about the seed's +0xc of the frame / about at; black in tool 3's sequence. Once the pickup's
 * +0x174 is clear they fade out in 0.3 s (0x495430 / 0x495a70: grey _ftol((1 - age / 0.3) x 128)), still turning */
void part_orbit(ParticlePool *pp, const float at[3], int32_t owner, int energy);
/* energy 2: a power-up's (types 24..26), 0x49a960(at, obj, 0x10051): image 81, 60 out, about the object's +0xc of the
 * frame (update 0x49a7f0, which leaves the grey at 0x80 in tool 3's sequence), the fade 0x49a8a0 as the others' */
/* 0x4954f0(at, id), the take's burst (a seed 0x1000b, an energy pickup 0x10051 through 0x495cd0): ten sparkles of
 * list B (image id & 0xffff, list 5, side 100, black), three rand() each: the turn, the speed 1 + r x 0.5, the wait
 * r x 0.3 added to the life 0.4. Its update 0x495620 after the wait, u = (age - wait) x 2.5: grey _ftol((1 - u) x
 * 128), at (0, 100 u - 30, 100 (1 - u) + 10) turned about y by i x 1.3 - 4 u speed, from at: a ring of 110 that
 * closes in while it rises 100. The first one, at u >= 0.2, starts the dashboard's particle (the host's launch) */
void part_pickburst(ParticlePool *pp, const float at[3], int img, int launch);
/* 0x495090(at, a) (kind 0, a seed) / 0x495860(at, a, flag) (kind 1 with flag, 2 without): a pickup's two quads of the
 * frame through 0x486d90, a = 1 - its +0x78. out[0]: the glow (image 9 / 49, list 5, side 230, grey fistp(a x 255)),
 * sorted by sort = at pushed 200 away from the eye; out[1]: its picture (image 47 / 48 / 55, list 4, side 55 / 90,
 * grey 0x80, that alpha). The energy pickups' are turned by 256 steps. Not made in tool 3's sequence */
/* a bonus collector's FX (type 22, +0x17c: 0x494b90 clears it): the clock +0, the turn +8 (0..512) */
typedef struct { float clock, phase; } PartKeyFx;
/* 0x494bb0, from type 22's tick while it is in view and not taken: unless frozen (App+0x190 bit 0x40), clock -= dt
 * and the turn += dt x 512 (less 512 once past it); with the clock out (<= 0) it is 0.03 and two sparkles (images
 * 67 or 16, added) start 60 off the object about the camera's line of sight, half a turn apart. 1 = a pair started */
int part_key_fx(ParticlePool *pp, PartKeyFx *k, const float at[3], const float eye[3], float dt);
/* 0x494e70, at the take's crossing of 0.5625: a timer of 0.5 s at at that starts a sparkle every 0.07 s (0x494eb0) */
void part_key_take(ParticlePool *pp, const float at[3]);
void part_pick_glow(const float at[3], const float eye[3], float a, int kind, Particle out[2], float sort[3]);
/* 0x49a600(at, pic, 0x10031, a): a power-up's two quads (types 24..26, pictures 105..107): the glow as an energy
 * pickup's but not turned; the picture (list 4, side 110, uv 3, grey 0x80, alpha fistp(a x 255)), not turned */
void part_power_glow(const float at[3], const float eye[3], float a, int pic, Particle out[2], float sort[3]);
/* 0x490fc0(obj, &obj+0x174, period, life, spread, dist, n): n timers of list T (life 1, held at age 0 while the
 * object's +0x174 is set, ended at the first update where it is clear). Each update 0x491060 writes the object's
 * distance to the eye, squared, to its +0x17c and counts its clock down by dt; when out it is set to the period and,
 * within 2449.5 of the eye (6e6) or the first time beyond it, each marker of bit 1 (0x4372c0(1, out, i), i = 0, 1, ..)
 * throws a billboard of list B (added, white, one rand() % 512: its turn; life the timer's). Near (0x491400): image
 * 51, from the marker's first point out along its way, t x dist, side 50 .. 120, grey (1 - t) x 255; it ends once the
 * object is far. Far (0x4912a0, once, while the object is far): image 57, side 160, 40 out along the way at each
 * frame, turned by the way's slope in x, y; held while the object is far and seen. Type 240 passes 0.05, 0.3, 0, 100,
 * 1 */
void part_spin(ParticlePool *pp, int32_t owner, float period, float life, float spread, float dist, int n);
/* 0x49d650(at, way), message 1510 [obj]'s FX (0x487ba0 case 3: at = the object's first marker of bit 1, way = its
 * second point less the first, normalized): 14 billboards of image 51 (list 5, side 250, life 1, a turn of
 * rand() % 512 each) in 7 pairs; pair j leaves at the turn 73 j of the tables, the first of a pair at 300 a second,
 * the second at 150 (docs/PARTICLE.md §22) */
void part_fx1510(ParticlePool *pp, const float at[3], const float way[3]);
/* 0x49cdc0(at, way), message 1511 [obj]'s FX (0x487ba0 case 4, at and way as 1510's): 29 billboards of list B (list
 * 5, grey 0x80, a turn of rand() % 512 each): a head (image 43, side 200, life 0.5) that grows and fades one unit
 * toward the eye, and 7 spokes (image 43, side 50, life 1.1, from age -0.1) at the turns 73 j, each with 4 followers
 * (image 42, life 1.2 .. 1.5) further back on the same spoke: 36 (docs/PARTICLE.md §23) */
void part_fx1511(ParticlePool *pp, const float at[3], const float way[3]);
/* 0x49c570(at, way, a, b, n, img, flag), message 1512 [obj, a, b, n, img, flag]'s FX (0x487ba0 case 5, at and way as
 * 1510's; b x 0.01): n quads of list M (flag 1; the list-B mode of flag 0, update 0x49cb10, is not ported: no script
 * sends it) turned by a random matrix, life b + rand x 0.1, from age -0.07 i rand, that swing about the way at speed
 * a + rand x 30 and fade past 0.8 of their life; then sound 14 + rand() % 4 (docs/PARTICLE.md §24). Returns the
 * sound's id */
int32_t part_fx1512(ParticlePool *pp, const float at[3], const float way[3], float a, float b, int n, int img);

/* the quad of one (0x485450, 0x486c40) facing a camera: 6 vertices (two triangles), with the colour as D3DCOLOR */
typedef struct { float x, y, z; uint32_t c; float u, v; } PartVert;
void part_quad(const Particle *p, const PartAxes *cam, PartVert out[6]);
/* a star's streak (0x487330: from org to pos, 10 wide, facing the eye; black at org, 0x1a at pos; list 5) */
void part_streak(const Particle *p, const float eye[3], PartVert out[6]);
/* the quad of one of list M (0x485d50): its matrix's rows 0 and 1 as its axes */
void part_mquad(const PartMat *p, PartVert out[6]);
/* type 25's two quads of 0x49aa50 (12 vertices, list 5, image 110, sorted at t->pos) in camera 0's axes; 0 = none */
int part_shield_quads(const PartTimer *t, const PartAxes *cam, PartVert out[12]);
/* 0x49ba20(at, r, h, up), tool 4's take-off (up, 0x47fe6d) and landing (0x48004d) with her +0xc, 100 and 250
 * (docs/PARTICLE.md §30): two spirals of list T (one rand() each, dropped), turned half a turn apart, their radius
 * r and 0.8 r at the foot, x 1.2 at the top, rising (or, 200 higher, falling) h in h / 150 s, life h / 150 + 1.2;
 * then 10 sparkles of list B (image 72, added, 5 rand() each) circling 20..200 above at 70..120 */
void part_ride_fx(ParticlePool *pp, const float at[3], float r, float h, int up);
/* 0x49bc30's points: n (2..12) points of the spiral 15 apart down from its head, and their alphas; 0 under 2 */
int part_helix_points(const PartTimer *t, float pt[12][3], uint8_t alpha[12]);
/* its strip (list 5, image 71, camera 0, sorted at pos): 6 (n - 1) vertices, each point 20 above (v 0) and below
 * (v 1), u = j / (n - 1), grey = alpha = the point's alpha. 0 = none */
int part_helix_verts(const PartTimer *t, PartVert out[66]);
/* 0x493000(pos, up, h, r, c, npc), type 102's first step (docs/WHIRLWIND.md): a timer of list T (life 1000000)
 * whose update 0x493070, while the NPC is shown, makes 5 strips a second (list T, 4 rand() each), 7 billboards of
 * its swirl a second (list B, 2 rand() each) and every 0.2 s a ring of 10 at its foot (list B, 2 rand() each) */
void part_twister(ParticlePool *pp, int32_t slot, float h, float r, float c);
/* 0x493540..: a strip's vertices for the camera at eye, as the update writes them into the renderer's list 4
 * (image 53): 6 (n - 1), 0 with none */
int part_twist_verts(const PartTimer *t, const float eye[3], PartVert out[84]);
/* 0x490350(at, s, flag) (docs/PARTICLE.md §31): 20 drops of list B at at (life 0.75..1, image 77, list 4, side 25 s ..
 * 40 s, 6 rand() each) set off 25 s along a random way and flying at 400 s along it, then a flash (life 0.2, side
 * 200 s, one rand()) whose pictures are 108, 109, 76 with flag 1 (the wade's take, 0x466b76), else 74, 75, 76. The
 * drops' update 0x490580 is the drip's (0x48a840) with a fall of 1000; the flash's 0x490810 / 0x4907a0 grows it by
 * dt x 100 */
void part_splash(ParticlePool *pp, const float at[3], float s, int flag);
/* 0x495cf0(n, len): n splashes on the screen (sw x sh, the render size), each len long, 5 rand() each */
void part_splats(ParticlePool *pp, int32_t n, float len, int sw, int sh);
/* 0x495e00, in the pool's frame before its walk: each splash's growth and fade, and its quad into scr.v */
void part_splats_tick(ParticlePool *pp, float dt);
/* the blots of type 321 (docs/PARTICLE.md §33). 0x48f790(n): n blots over the screen (sw x sh), 5 rand() each, a
 * life of 1e7 s; 0x48f8b0: the wipe starts; 0x490310: the bird gave up, those left slide down for 7 s; 0x4902e0
 * (the respawn, 0x487a50): the flags off, and the event 0x61 stopped when stop_snd */
void part_blots(ParticlePool *pp, int32_t n, int sw, int sh);
void part_blots_wipe(ParticlePool *pp);
void part_blots_end(ParticlePool *pp);
void part_blots_reset(ParticlePool *pp, int stop_snd);
/* 0x48f8e0, in the pool's frame before the splashes' 0x495e00: the blots' growth and fade (popped within 100 of the
 * wipe's head), their quads into blot.v, then the wipe: its head across the screen, the foam behind it (list T), the
 * squeak, the end's glints */
void part_blots_tick(ParticlePool *pp, float dt);

/* 0x48c180(her, mask), her animation event of type 6 (the wade's walk 1041 at 0.3 and 0.8 s, the record 0 or 1 for
 * mask 1 << 26 or 1 << 25; docs/PARTICLE.md §32): a timer of list T (life 10000) keeps the marker node's axes 0, 1
 * and point, then the splash 0x490350(the point, 0.5, 0). Its update 0x48ba90 ends it once the node is 100 away and
 * meanwhile draws two ribbons from the node's points (0, 0, -12) and (0, -13, -12) now to the same points at the
 * step (list 4, pictures 87..101 by the distance). Returns 0 without the node (the timer is kept, as the original's) */
int part_wade_step(ParticlePool *pp, uint32_t mask, float at[3]);
/* ribbon k (0, 1) of a step drawn this frame: 6 vertices (colour 0xff310f48), its picture in *img; 0 = none */
int part_wade_quad(const PartTimer *t, int k, PartVert out[6], int *img);

/* 0x499cd0 (a good dream's trail): the clock down by dt; out (<= 0): + 0.05 and a sparkle of list B at at, 100
 * toward the eye (life 0.5, image 28, list 5, side rand01 x 30 + 135, a turn of rand() % 512, grey 0x80): 2 rand().
 * Its update 0x499e40: grey fistp((1 - t) x 0x80 x 0.6), side -= dt x 150. 1 = made */
int part_tank_trail(ParticlePool *pp, float *clock, const float at[3], const float eye[3], float dt);
/* 0x499ef0 (bad 0) / 0x49a1a0 (bad 1), a catch: 20 billboards of list B at at (life 0.5, side rand01 x 42 + 189, a
 * turn of rand() % 512, list 5, grey 0x80), flying along (2r - 1, 0.9r + 0.1, 2r - 1) normalized, at rand01 x 200 +
 * 300; then the good one's rand() % 5 picks image 29 (0), 28 (2, 4) or, odd, the bad one's look: half the side, list
 * 4, image 30 (good, life 1) or 33 (bad), turn 256. Their update 0x49a0c0: on list 5 grey fistp((1 - t) x 0x80), on
 * list 4 alpha fistp((1 - t) x 255); the way's y less dt x 800, a step along it */
void part_tank_burst(ParticlePool *pp, const float at[3], int bad);


#endif
