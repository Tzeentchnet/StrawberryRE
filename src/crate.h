/* crate.h - type 11, the exploding object (vtable 0x4be99c, ctor 0x46f080, 0x1d4 bytes; docs/TOOLS.md §10.9): a box
 * that breaks into its pieces under her, the pieces fly out, spin, bounce on the ground below it and fade, and the
 * box comes back 3 s later. Only Level_02 (79), Level_04 (7) and Level_05 (22) make them, and their scripts keep
 * them at difficulty 4 alone (1180 [obj, 16]). The pieces are the model's mesh nodes whose N+0x20 has the bit of
 * +0x150 (0x100000); the arrays are one entry per mesh node (S+0x2c, in S+0x30's order). Matrices here are the
 * original's frame matrices, 12 floats: the three rows (the images of x, y and z), then the translation.
 * Float arithmetic in the original's order (the x87 at 24 bits); fsin and fcos stay extended until stored.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CRATE_H
#define CRATE_H
#include <stdint.h>

typedef struct {
    int32_t state;        /* +0x170: 0 whole, 1 flying (2 s), 2 fading, 3 waiting to come back */
    int32_t keep;         /* +0x174 (2, message 342), copied to +0x178 by slot 2 */
    int32_t kind;         /* +0x184: 0 the generic box (message 343 sets it; only 0 is known) */
    uint8_t respawn;      /* +0x188: 1, back after +0x18c s; 0 would detach it */
    float back;           /* +0x18c: 3 */
    float t17c, t190;     /* +0x17c: the flight's time left (2); +0x190: the wait before it comes back */
    uint32_t n;           /* the mesh nodes (S+0x2c) */
    float (*off)[3];      /* +0x194: each piece's offset, the sum of its velocity x dt */
    float (*vel)[3];      /* +0x198 */
    float (*rot)[4];      /* +0x19c: its turn, a quaternion x, y, z, w */
    float (*spin)[4];     /* +0x1a0: its axis and speed */
    float floor;          /* +0x1a4: the ground under the box (0x4816b0) + 75 (+0x1c0), where the pieces bounce */
    float par[8];         /* +0x1a8 spread in xz, +0x1ac up, +0x1b0 gravity, +0x1b4 spin, +0x1b8 bounce, +0x1bc the
                           * spin kept at a bounce (1), +0x1c0 75, +0x1c4 (6 .. 8: read only by 340's unused phase) */
    int32_t var;          /* +0x1c8: message 346's VM variable, 1 while it is broken (-1 none; no script sends 346) */
    uint32_t igen;        /* the pose generation it last moved in (its slot 3 moves the pieces once a frame) */
} Crate;

/* slot 1 0x46f240: the arrays and the six parameters (6 rand()) */
int crate_init(Crate *c, uint32_t n);
void crate_free(Crate *c);
/* slot 2 0x46f490's part on the arrays: off, vel 0; rot, spin (0, 0, 0, 1); state 0, +0x178 = +0x174 */
void crate_reset(Crate *c);
/* 340's 0x46f8f0 (arg 0) on the posed mesh nodes M (on[i]: its N+0x20 & +0x150), their N+0x60 (the mean of their
 * points less the pivot) and the ground's height under the box: the velocities and spins (5 rand() a piece, 4 when
 * it flies almost straight up or down); state 1, 2 s */
void crate_blow(Crate *c, const float (*M)[12], const float (*cen)[3], const uint8_t *on, float ground);
/* slot 3 0x4701e0's first loop in state 1 (not paused): each piece's turn, offset, fall and bounce, by dt */
void crate_step(Crate *c, float dt, const float (*M)[12], const float (*cen)[3], const uint8_t *on);
/* its second loop: each piece's matrix turned about its N+0x60 by its turn, and moved by its offset */
void crate_place(const Crate *c, float (*M)[12], const float (*cen)[3], const uint8_t *on);

#endif
