/* sway.h - type 220 away from the Garden: the swaying quads (vtable 0x4bb93c, 0x220 bytes; docs/SWAY.md). On every
 * level but the Garden SetTypeInstance's case 0x4058eb makes this class instead of the base object (App+0xe4 != 14).
 * Its model's mesh is never drawn: slot 3 takes the four corners of its kept UV group's triangles once, then each
 * frame moves the top two along the camera's right by a sine and adds the quad to the renderer's list 4 (blended).
 * The scripts make 579: Level_01 315 (model 14, grass), Level_08 264 (model 8).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SWAY_H
#define SWAY_H
#include <stdint.h>
#include "level/level.h"

/* one corner, 0x24 bytes from +0x174 (+0x16c + 8) */
typedef struct {
    float rest[3];             /* +0x00: where the first pose put it (0x488dc0) */
    float pos[3];              /* +0x0c: drawn, rest + the camera's right x amp x wob (0x488c60) */
    float wob;                 /* +0x18: sin(phase x 6.28) */
    float phase;               /* +0x1c: rand() / 32767 x 6.28 at the init for corners 0 and 1, 0 for 2 and 3 */
    uint32_t color;            /* +0x20: 0xff808080 at the init, then the point's colour | 0xff000000 */
} SwayCorner;

/* the record at +0x16c (0xa8 bytes, init 0x4889d0) and the class's own fields */
typedef struct {
    int32_t slot;              /* +0x16c: the object */
    uint32_t material;         /* +0x170: the texture, the last kept group's material ([0x50c584]+8); 0xFFFFFFFF =
                                * the white [0x50c570], the init's */
    SwayCorner c[4];           /* 0, 1 the top two (1 the lower of them), 2 below 1, 3 below 0 */
    float width;               /* +0x204 (+0x98): |c0 - c1|, 150 until the first pose */
    float speed;               /* +0x208 (+0x9c): 0.4, the phases' step a second */
    float amp;                 /* +0x20c (+0xa0): 0.13, the sway in widths */
    uint8_t sync;              /* +0x210 (+0xa4): message 460's flag, corner 1 on corner 0's phase */
    uint8_t flip;              /* +0x211 (+0xa5): rand() % 2 == 0, the picture mirrored in u */
    uint8_t built;             /* +0x214: slot 3 took the corners */
    /* the port's: the batch the render loop made this frame (slot 3 with bit 4) */
    int drawn;
    float sort[3];             /* the batch's +0x18: the object's +0xc */
} Sway;

/* slot 1 0x488f20 -> 0x4889d0: the record's defaults, rand() / 32767 x 6.28 for corners 0 and 1, then rand() % 2:
 * 3 rand() an object (no base init) */
void sway_init(Sway *s, int32_t slot);
/* message 460 [obj, a, b, flag] (the handler 0x4894c0): 0x488a60(flag == 1), with which corner 1 takes corner 0's
 * phase, else a new one (one rand()); then speed = a x 0.01, amp = b x 0.001. The scripts send none */
void sway_msg460(Sway *s, int32_t a, int32_t b, int32_t flag);
/* slot 3's first call with bit 4 (0x488e80): for each kept group of the model whose mask meets the object's +0x150 and
 * that has a material, the texture, then 0x488f40: of its triangles' corners in order, the first 4 not within 5 of an
 * earlier one, through their node's pose (0x4891d0); the highest two by y first, then of the others the nearer to
 * corner 0 in x, z last. pose[k] is mesh node k's posed matrix (1-based). A group of fewer than 2 triangles is
 * passed over. Returns the corners found by the last group read (4 = a quad) */
int sway_build(Sway *s, const InsModel *md, const Mat34 *pose, uint32_t mask);
/* 0x488c60's phases: corners 0 and 1 step by dt x speed (dt = the pool's [0x55a110]), less 1 past 1 (once), each
 * corner's wob = sin(phase x 6.28) */
void sway_step(Sway *s, float dt);
/* 0x488c60's move along the camera's right r (0x55a0dc) by width x amp x wob, and 0x488ab0's 6 vertices: (c0, c1,
 * c2), (c0, c2, c3), each with its corner's colour; u 0.01 / 0.99 (mirrored with the flip), v 0.99 at the top */
void sway_quad(Sway *s, const float r[3], StsVertex v[6]);

#endif
