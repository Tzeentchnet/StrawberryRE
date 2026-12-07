/* plant.h - type 60, the dream plant (ctor 0x46c570, vtable 0x4be43c, 0x1a0 bytes; docs/TOOLS.md §7): the plant tool
 * 1 grows next to the Way. Each story level makes three (message 1200 [inst, 60]) and gives each two leaves (message
 * 360 [plant, leaf1, leaf2]), soft presses she can stand on once it has grown. This file keeps the class's state and
 * its arithmetic; src/view.c places the objects.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PLANT_H
#define PLANT_H
#include <stdint.h>

#define PLANT_MAX 16          /* e_MaxDreamPlant: the list 0x559800, count [0x559840] */

typedef struct {
    int32_t slot;             /* its object */
    int32_t leaf[2];          /* +0x174, +0x178: message 360's objects, -1 = none */
    int32_t state;            /* +0x16c: 0 idle, 1 growing, 2 grown, 3 fading, 4 fading (outfit 2) */
    float t;                  /* +0x170: seconds into the state */
    float age;                /* +0x190: seconds since it was planted (0x46c740 takes the oldest) */
    float bob;                /* +0x194: outfit 4's bob, 0..1 */
    uint8_t used;             /* +0x18c: planted once; only its reset (slot 2) clears it */
    uint8_t rev;              /* +0x17c: her +0x29f at the planting: the leaves take markers 2 and 3, not 0 and 1 */
    float scale;              /* +0x58..+0x60 */
    float pos[3];             /* +0xc */
    float axis[3][3];         /* +0x34, +0x40, +0x4c */
    float probe[3];           /* +0x180: the probe's point, where state 2 tests the walls */
} Plant;

typedef struct {
    Plant p[PLANT_MAX];
    int n;
} Plants;

/* the ctor 0x46c570: listed; 0 = the list is full ("No more DreamPlant than %d. Increase e_MaxDreamPlant.") */
Plant *plant_add(Plants *ps, int32_t slot);
Plant *plant_of(Plants *ps, int32_t slot);
/* 0x46c740: the first never planted (+0x18c clear), else the oldest (+0x190, above 0); NULL = none */
Plant *plant_pick(Plants *ps);
/* 0x46c7c0's start: at, the probe's point and her +0x29f; the axes from b normalized: +0x34 = -b, +0x40 =
 * (-b.z, 0, b.x), +0x4c = (0, 1, 0); scale 0.01, state 1. The caller detaches it and the leaves (0x46c720), re-cells it
 * and fades it in (+0x78 = 0, rate 4) */
void plant_start(Plant *p, const float at[3], const float b[3], const float probe[3], int rev);
/* state 1's scale at t: cos(pi/2 (1 - u)) + 0.15 sin(31.416 u (1 - u)), u = t x 2/3, at least 0.01 */
float plant_grow(float t);
/* how long state 2 lasts for her outfit +0xba4: 3 for 0, 3.5 for 2, else 5 */
float plant_hold(int outfit);
/* the mesh masks +0x150 (0x46ca5c) of the plant and of its leaves for an outfit: 1 << (outfit + 2), the leaves 2 for
 * outfit 3 */
uint32_t plant_mask(int outfit);
uint32_t plant_leaf_mask(int outfit);
/* a leaf's soft-press frame (0x46cb50): d = p0 - p1 (a marker's two points) normalized; +0x34 = (-d.z, 0, d.x),
 * +0x40 = d, +0x4c = (0, 1, 0), in rows[r][c] = axis c . scale with p0 in column 3 */
void plant_leaf_rows(const float p0[3], const float p1[3], float scale, float rows[3][4]);
/* the plant's own rows: its axes times its scale, its position in column 3 */
void plant_rows(const Plant *p, float rows[3][4]);

#endif
