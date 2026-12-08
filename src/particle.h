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

/* list B's updates +0x88: 0x48ba50, 0x48b940, 0x48ead0, 0x48f150, 0x48f210, 0x48f590 */
enum { PART_NONE, PART_STAR_GLOW, PART_STAR, PART_TRAIL, PART_SMOKE, PART_SMOKE_ADD, PART_PETAL };

typedef struct {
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
    float org[3];           /* +0x58, a star's start, a petal's centre; the smoke's way (normalized) */
    float dir[3];           /* +0x64, a star's way out (normalized, in the camera's plane) */
    float pr, phi, omega;   /* +0x64, +0x68, +0x6c in a petal: its radius, its turn at the start, its speed */
    uint8_t flag;           /* +0x70, a star turns forwards (else backwards); a petal waits for its start */
    int fn;                 /* +0x88 */
    /* the streak 0x487330 a star's update adds to list 5 (from org to pos), kept for the frame */
    uint8_t streak;
} Particle;

/* list T (0x58 bytes, 1000 at +0, the count +0x70cb0; 0x48dd80): timers */
enum { PART_T_NONE, PART_T_SPARK, PART_T_BURST };   /* the update +0x4c 0x48e760; the end +0x54 0x48f770 */
typedef struct {
    float life, age, t;     /* +0, +4, +8 */
    float pos[3];           /* +0xc: the second burst's point */
    float start[3];         /* +0x1c: the spark's start (the wand's tip) */
    int32_t target;         /* +0x28: the object it flies to (its +0xc, read each frame) */
    float next_a;           /* +0x2c: the time to the next sparkle */
    float ang;              /* +0x30: its turn about the way, 0..6.28 */
    float next_b;           /* +0x38: the time to the next glow */
    int fn;                 /* PART_T_* */
} PartTimer;

/* list M (0xa4 bytes, 500 at +0x5cc60, the count +0x70cbc; 0x48de20): quads turned by their own matrix */
enum { PART_M_NONE, PART_M_PETAL };   /* the update +0x98: 0x48f2d0 */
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
    float r, phi, omega;    /* +0x74, +0x78, +0x7c */
    uint8_t flag;           /* +0x80: waits for its start */
    int fn;                 /* +0x98 */
} PartMat;

/* what the pool reads of the world */
typedef struct {
    void *ctx;
    int (*obj_pos)(void *ctx, int32_t slot, float out[3]);   /* an object's +0xc; 0 = none */
    int (*outfit)(void *ctx);                                /* player 0's +0xba4 (-1 her own) */
    int (*img_w)(void *ctx, int img);                        /* a common texture record's +0: its width */
} PartHost;

#define PART_MAX 1000
#define PART_T_MAX 1000
#define PART_M_MAX 500
typedef struct {
    PartTimer tl[PART_T_MAX];
    int nt;                 /* +0x70cb0 */
    Particle b[PART_MAX];
    int nb;                 /* +0x70cb4 */
    PartMat m[PART_M_MAX];
    int nm;                 /* +0x70cbc */
    PartHost host;
} ParticlePool;

/* a camera's axes as 0x55a0dc / 0x55a034 / 0x55a0ac / 0x55a07c hold them: the unmirrored right, up, forward */
typedef struct { float r[3], u[3], f[3]; } PartAxes;

void part_clear(ParticlePool *pp);
/* 0x48ddc0: the next free one, cleared as the original clears it; NULL with 1000 live */
Particle *part_take(ParticlePool *pp);
/* 0x48b690(at, mask): the hurt's stars at her middle, in each camera of mask that is on (cam_on[i], 0x419f10):
 * a glow and 8 stars thrown out across the screen; 4 rand() a star */
void part_stars(ParticlePool *pp, const float at[3], int32_t mask, const int cam_on[4], const PartAxes cam[4]);
/* 0x48d700's walk of lists T, B and M with the frame's dt ([0x55a110]) */
void part_frame(ParticlePool *pp, float dt);
/* 0x48e6c0(start, &target+0xc, ..): tool 3's spark from the wand's tip to an object, a timer of list T whose update
 * 0x48e760 spirals about the way and drops sparkles; its life (the distance x 0.00125) is returned, 0 with no room */
float part_spark(ParticlePool *pp, const float start[3], int32_t target, const float to[3]);
/* 0x48eb30(at, a, b): a burst. With a and b clear 10 petals of list B and 10 of list M rising in a spiral (110 rand());
 * else smoke of list B (25 of image 14, or 20 of the outfit's picture with b) and 20 of it added (5 rand() each) */
void part_burst(ParticlePool *pp, const float at[3], int a, int b);
/* 0x48f6d0(entry): the conversion's burst at the object (+100 up for a = 2): 0x48eb30(at, a == 0, simple), and for a
 * simple one a timer of 0.4 s that ends in 0x48eb30(at, 0, 1) */
void part_convert(ParticlePool *pp, const float obj_pos[3], int32_t a, int simple);

/* the quad of one (0x485450, 0x486c40) facing a camera: 6 vertices (two triangles), with the colour as D3DCOLOR */
typedef struct { float x, y, z; uint32_t c; float u, v; } PartVert;
void part_quad(const Particle *p, const PartAxes *cam, PartVert out[6]);
/* a star's streak (0x487330: from org to pos, 10 wide, facing the eye; black at org, 0x1a at pos; list 5) */
void part_streak(const Particle *p, const float eye[3], PartVert out[6]);
/* the quad of one of list M (0x485d50): its matrix's rows 0 and 1 as its axes */
void part_mquad(const PartMat *p, PartVert out[6]);

#endif
