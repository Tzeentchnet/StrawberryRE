/* particle.h - the particle pool [0x5cd0cc] (ROADMAP Phase 5, docs/PARTICLE.md): its list B of billboards (0x94
 * bytes each, 1000 at +0x157c0, the count +0x70cb4), taken by 0x48ddc0 and walked once a frame by 0x48d700 from
 * 0x487a70 with the game's dt. Each live one gets t = age / life, its update (+0x88), a camera-facing quad (0x485450,
 * 0x486c40) into the renderer's list of its kind (+0x38), and age += dt; past its life its end (+0x90) and it is taken
 * out, the last one moved into its place (0x48de70). The pool's other lists (T 0x48dd80, V, M 0x48de20) are not
 * ported. Its first user is the hurt's stars, 0x48b690.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PARTICLE_H
#define PARTICLE_H
#include <stdint.h>

enum { PART_NONE, PART_STAR_GLOW, PART_STAR };   /* the updates +0x88: 0x48ba50, 0x48b940 */

typedef struct {
    float life, age, t;     /* +0, +4, +8 (t = age / life, set before the update) */
    float pos[3];           /* +0xc, the quad's centre */
    uint8_t rgba[4];        /* +0x1c..+0x1f */
    int32_t ang;            /* +0x20, the quad's turn in steps of the 512-step tables */
    float size;             /* +0x24, the quad's side */
    int img;                /* +0x30, a texture record of the common bank ([0x50ba1c] + 0x138 n) */
    int uv;                 /* +0x34, the corners' uvs (0..3; 6 the record's +0x40..+0x4c, not used here) */
    int kind;               /* +0x38, the renderer's list: 4 blended, 5 added (docs/PARTICLE.md §3) */
    uint8_t hidden;         /* +0x50, no quad */
    int32_t mask;           /* +0x54, the cameras it is shown in */
    float org[3];           /* +0x58, a star's start */
    float dir[3];           /* +0x64, a star's way out (normalized, in the camera's plane) */
    uint8_t flag;           /* +0x70, a star turns forwards (else backwards) */
    int fn;                 /* +0x88 */
    /* the streak 0x487330 a star's update adds to list 5 (from org to pos), kept for the frame */
    uint8_t streak;
} Particle;

#define PART_MAX 1000
typedef struct {
    Particle b[PART_MAX];
    int nb;                 /* +0x70cb4 */
} ParticlePool;

/* a camera's axes as 0x55a0dc / 0x55a034 / 0x55a0ac / 0x55a07c hold them: the unmirrored right, up, forward */
typedef struct { float r[3], u[3], f[3]; } PartAxes;

void part_clear(ParticlePool *pp);
/* 0x48ddc0: the next free one, cleared as the original clears it; NULL with 1000 live */
Particle *part_take(ParticlePool *pp);
/* 0x48b690(at, mask): the hurt's stars at her middle, in each camera of mask that is on (cam_on[i], 0x419f10):
 * a glow and 8 stars thrown out across the screen; 4 rand() a star */
void part_stars(ParticlePool *pp, const float at[3], int32_t mask, const int cam_on[4], const PartAxes cam[4]);
/* 0x48d700's walk of list B with the frame's dt ([0x55a110]) */
void part_frame(ParticlePool *pp, float dt);

/* the quad of one (0x485450, 0x486c40) facing a camera: 6 vertices (two triangles), with the colour as D3DCOLOR */
typedef struct { float x, y, z; uint32_t c; float u, v; } PartVert;
void part_quad(const Particle *p, const PartAxes *cam, PartVert out[6]);
/* a star's streak (0x487330: from org to pos, 10 wide, facing the eye; black at org, 0x1a at pos; list 5) */
void part_streak(const Particle *p, const float eye[3], PartVert out[6]);

#endif
