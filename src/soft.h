/* soft.h - the soft presses: the behaviour message 122 [inst, 3] gives an object (vtable 0x4bc354, 0xd0 bytes, at
 * inst+0x98), which makes its press nodes a mass-spring body that sinks and springs back under the player
 * (docs/SOFT_PRESS.md).
 *
 * Each press node keeps its points in world space (B+0x20: 32 bytes a node) and springs along the polygons' edges and
 * diagonals with their rest lengths. Every 0.02 s (0x4b3210 -> 0x4b3570) the points move by their velocity with
 * gravity, the player's weight presses them down, a spring at the object's base pushes the ones below it back up,
 * and 8 passes over the edges each way restore the lengths. Then the instance's matrix and position (inst+0x34..+0x54,
 * +0xc) are made from node 0's first three points about its centroid, so the model, its floor and its volumes follow.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SOFT_H
#define SOFT_H
#include <stdint.h>
#include "level/level.h"

#define SOFT_MAXPT 32   /* the integrator's arrays on the stack (0x4b3570): 32 points a node */

typedef struct {
    uint32_t a, b;      /* the edge's points, from the node's first (+4, +8) */
    float rest;         /* +0xc: its length at the reset */
} SoftEdge;

typedef struct {
    uint32_t node;      /* the press node, 1-based (S+0x58) */
    uint32_t n;         /* +0: N+0x44 points */
    float prev[SOFT_MAXPT][3];   /* +0xc: last step's positions */
    float cur[SOFT_MAXPT][3];    /* +0x10: world positions */
    float force[SOFT_MAXPT];     /* +0x14: the player's weight, y only (x and z stay 0) */
    uint32_t nedge;     /* +0x18 */
    SoftEdge *edge;     /* +0x1c */
} SoftNode;

typedef struct Soft {
    int active;         /* B+4: set by the reset; the tick does nothing without it */
    float base[3];      /* B+0xc: the object's position at the init, or the followed object's (B+0x18) */
    int32_t follow;     /* B+0x18: message 123 [inst, 1, obj], -1 = none */
    float acc;          /* B+0x24: time not yet stepped */
    float W[12];        /* B+0x28: the inverse of node 0's first three points about the centroid, in the instance's
                         * frame at the reset (rows, then the translation) */
    float rest[3][4];   /* B+0x58..+0x84: the instance's matrix and position at the init (rows as instance_rows) */
    float home[3];      /* B+0x7c: the position at the init, which the body is pushed back towards */
    int32_t target;     /* B+0x94: message 123 [inst, 2, obj], pushed towards in place of home; -1 = none */
    float par[7];       /* B+0x98..+0xb0: base spring x 0.01, its cap, the base's depth, the weight's reach, its
                         * size at the centre, everywhere, the vertical speed limit x 0.1 */
    int32_t collide;    /* B+0xb4: message 123 [inst, 4, 7, n]; the world collision it turns on is not ported */
    int32_t sound;      /* B+0xb8: 1 or 2, which bounce sound the callback B+0xc8 plays (not ported) */
    float anchor[3];    /* B+0xbc: node 0's point 0 at the reset; y follows it */
    int traj;           /* inst+0x8c: the instance has a trajectory; then point 0 is not held to the anchor */
    float rows[3][4];   /* inst+0x34..+0x54 and +0xc as the last tick left them (column vectors, instance_rows) */
    uint32_t nnode;
    SoftNode *node;
} Soft;

/* 0x4b2160 then 0x4b25b0: NULL without press nodes. rest = the instance's matrix now; pose = its nodes posed with
 * that matrix (index = node number) */
Soft *soft_new(const InsModel *m, const float rest[3][4], const Mat34 *pose, int traj);
void soft_free(Soft *s);
/* 0x4b31a0 without its call of the reset: a new rest matrix and position (B+0x58..+0x84), the base B+0xc and home
 * B+0x7c its position; the dream plant's leaves (src/plant.c) */
void soft_place(Soft *s, const float rest[3][4]);
/* 0x4b25b0 (slot 2, also message 123 [inst, 0]): back to the rest matrix; pose = the nodes posed with it */
void soft_reset(Soft *s, const InsModel *m, const Mat34 *pose);
/* 0x4b3210 (slot 1): dt of the frame; steps of 0.02 s, then rows. follow = the followed object's position or NULL,
 * target = the target object's position or NULL */
void soft_tick(Soft *s, float dt, const float follow[3], const float target[3]);
/* slot 5 0x4b5600(0, p, (0, 1, 0)): the player stands at p */
void soft_press(Soft *s, const float p[3]);
/* slot 3 0x4b55b0: the weight is lifted */
void soft_clear(Soft *s);
/* message 123 [inst, 3, k] (0x4b51d6): one of the parameter sets; [inst, 4, i, v] (0x4b54c6): one parameter */
void soft_preset(Soft *s, int32_t k);
void soft_param(Soft *s, uint32_t i, int32_t v);

#endif
