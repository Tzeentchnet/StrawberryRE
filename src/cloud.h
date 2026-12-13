/* cloud.h - types 230, 231 and 232, the clouds (one class: vtable 0x4bb7a0, 0x63c bytes; docs/CLOUD.md): 15
 * camera-facing puffs spread over the top face of the model's press box, each wobbling at its corners. The box is
 * a floor she lands on, but her sweep passes through it (the player's no-collide list). 176 in the scripts:
 * Level_01 83, Level_03 1, Level_07 3, Level_08 89.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CLOUD_H
#define CLOUD_H
#include <stdint.h>
#include "level/level.h"

#define CLOUD_PUFFS 15

/* one puff, 0x50 bytes from +0x16c (0x488890) */
typedef struct {
    float wob[4];              /* +0x00, +0x0c, +0x18, +0x24: sin(phase x 6.28), the corners' wobble */
    float phase[4];            /* +0x04, +0x10, +0x1c, +0x28: rand() / 32767 at the start, then 0.4 a second */
    float pt[3];               /* +0x30: in the frame of the model's first press node */
    float width, height, lift; /* +0x3c, +0x40, +0x44: from the type (0x488900) */
    uint8_t flip;              /* +0x4c: rand() % 2 == 0, the picture mirrored in u */
} CloudPuff;

typedef struct {
    int32_t slot;              /* the object */
    uint32_t frame;            /* +0x61c: the picture, the frame of its texture list's first entry (mode 7) */
    float width, size;         /* +0x620, +0x624 */
    int32_t count;             /* +0x628: slot 3's calls until it joins player 0's no-collide list (5), -1 after */
    CloudPuff p[CLOUD_PUFFS];
    /* the port's: the batch the render loop made this frame (slot 3 with bit 4), drawn among the blended quads */
    int built;
    float c[CLOUD_PUFFS][3];   /* each puff's centre, its point carried by the pose + (0, lift, 0) */
    float sort[3];             /* the batch's +0x18: the last puff's centre */
} Cloud;

/* 0x488900(type), from SetTypeInstance's case 0x405a74 after the base ctor: each puff's width, height and lift and
 * the cloud's picture. 230: 300, 250, 80, frame 0; 231: 150, 150, -30, frame 1; 232: 300, 250, 60, frame 2 */
void cloud_setup(Cloud *c, int32_t slot, uint32_t type);
/* The init, slot 1 0x488090, after the base init, its attach and its pose (slot 3 with 1): the last 4-point face of
 * the press node whose normal, turned by the node's posed matrix m, has y > 0.5; shrunk by (width - 150) / 2 along
 * both edges when width > 150. Puffs 0..3 go to the edges' middles, 4..14 to P0 + r1 d1 + r2 d3 (rand() / 32767
 * each). Each puff (0x488890) draws rand() % 2 and four rand() / 32767: 97 rand() a cloud. 0 = no press node */
int cloud_init(Cloud *c, const InsModel *md, const Mat34 *m);
/* slot 3 0x487f00's count: 1 when this call adds it to player 0's no-collide list (0x4799d0) */
int cloud_count(Cloud *c);
/* 0x488580 for each puff (slot 3 with bit 4): the phases on by dt x 0.4 (less 1 past 1), the wobble sin(phase 6.28) */
void cloud_wobble(Cloud *c, float dt);
/* 0x4885d0: one puff's 6 vertices (two triangles) about its centre cpt, facing the camera's right r and up u
 * (0x55a0dc, 0x55a0e8) */
void cloud_quad(const CloudPuff *p, const float cpt[3], const float r[3], const float u[3], StsVertex v[6]);

#endif
