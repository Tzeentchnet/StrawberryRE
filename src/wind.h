/* wind.h - type 170, the blowers ("Blowing Instance", class vtable 0x4be1bc, 0xe8c bytes; docs/WIND.md): a cone of
 * wind along a marker that pushes player 0 while it blows, with 20 leaves of the FX "WindyLeaf" (0x498e40..0x499840,
 * src/particle.c) spiralling down it. 71 in the scripts (Level_01 3, Level_03 9, Level_04 17, Level_05 6, Level_06 20,
 * Level_07 6, Level_08 10).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WIND_H
#define WIND_H
#include <stdint.h>
#include "particle.h"

#define WIND_MAX 64   /* the list 0x5594b8, its count 0x5595c8: "Too many Blowing Instance (max is %d)" */

typedef struct Wind {
    int32_t slot;              /* the object */
    float r0, r1;              /* +0x178, +0x17c: the cone's radius at the source and at its end (300, 300) */
    float pos[3], dir[3];      /* +0x180, +0x18c: the marker's first point and its way (normalized), message 430 */
    float len;                 /* +0x198: the cone's length (500), also the sphere's radius +0x170 (0x466380) */
    float power, target, rate; /* +0x19c, +0x1a0, +0x1a4: the strength (0..100) moving toward target by rate a second */
    int32_t mode;              /* +0x1a8: the leaves' kind, 1 billboards (the ctor's), 0 quads turned by a matrix */
    uint8_t seen, was_seen;    /* +0x174, +0x175 of the sphere tick 0x466390 */
    float radius;              /* +0x170: the sphere's radius, 40 from the base ctor 0x466260, len from the tick on */
    WindLeaves fx;             /* +0x1ac: the leaves (src/particle.c) */
} Wind;

/* the ctor 0x46a080: the defaults, listed (the caller keeps the list) */
void wind_ctor(Wind *b, int32_t slot);
/* slots 1 (0x46a220) and 2 (0x46a250): after the base init / reset, the leaves' init (0x498e80) with 1.5 s and the
 * mode. SetTypeInstance runs both: 2 x 100 or 2 x 140 rand() a blower at its creation */
void wind_start(Wind *b);
/* the handler 0x46a370: 430 [obj, len, r0, r1] (have, p0, p1: the object's first marker with bit 1, 0x4372c0(1, out,
 * 0)), 431 [obj, on, ms, mode] (the strength to 100 or 0 in ms, the leaves started or stopped), 432 [obj, on, ms,
 * mode] (the strength 0, the leaves for ms / 100 s or stopped). 1 = the sound stops (0x46a7e0) */
int wind_msg(Wind *b, int32_t id, const int32_t *args, int nargs, int have, const float p0[3], const float p1[3]);
/* the tick, slot 6 0x46a280 (for the frame's listed objects): the strength toward its target by gdt ([0x50d174]+0x28),
 * then seen (0x466390 with radius len; the caller's sphere test). Returns 1 = the sound starts (it came into view),
 * -1 = it stops (out of view), 0 = neither; in view the leaves step by pdt ([0x55a110]) into out */
int wind_tick(Wind *b, float gdt, int seen, float pdt, WindOut *out);
/* the sound's event (0x46a7b0, 0x46a7e0): 0xc with billboards, 0xd with quads */
int wind_sound(const Wind *b);
/* 0x46a560(out, pos, entering): the blowers of the list whose strength is at least 50 and that are attached
 * (attached[k]): pos in a cone (its length less 300, at least 100, when entering), the nearest one's way into out.
 * 1 = in one */
int wind_test(const Wind *const *list, const uint8_t *attached, int n, const float pos[3], int entering, float out[3]);

#endif
