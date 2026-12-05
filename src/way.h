/* way.h - the Ways (class WAY_2D, type 5: ctor 0x46e9f0, vtable 0x4be90c) and the query 0x46ec10 that walks the
 * player along them (docs/PLAYER_MOVE.md §2).
 *
 * A WAY_2D is an .ins instance with a trajectory (inst+0x8c, FORMAT_INS.md §4) that message 1200 [inst, 5] turns into
 * the class. Its ctor lists it in a table of 32 (0x559ad0, count 0x559b50; "Trop d'instance WAY_2D" past that) with
 * the priority +0x16c = 0; message 315 [way, prio] sets the priority (0x46f000). The dtor 0x46eb70 empties the table.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef WAY_H
#define WAY_H
#include <stdint.h>

#define WAY_MAX 32

typedef struct {
    const float (*pt)[3];   /* the trajectory's points, NULL = none (skipped) */
    int32_t n;              /* low 16 bits of T+0, sign-extended */
    int32_t prio;           /* +0x16c */
    uint32_t slot;          /* the object slot, for message 315 */
} Way;

typedef struct Ways {
    Way way[WAY_MAX];
    uint32_t n;
} Ways;

/* the ctor's registration; -1 when the table is full */
int way_add(Ways *w, const float (*pt)[3], uint32_t n, uint32_t slot);
void way_set_prio(Ways *w, uint32_t slot, int32_t prio);   /* message 315 */

/* 0x46ec10(pos, dir, fwd, point, tangent): the Way nearest pos, sampled around its nearest point; 0 = none. pos[1]
 * becomes the Way's height there (the original writes it into the caller's vector). dir points from pos to the
 * sample two steps ahead (fwd) or behind, tangent is the step there; both flattened (y = 0) and normalized in xz.
 * point and tangent may be NULL */
int way_query(const Ways *w, float pos[3], float dir[3], int fwd, float point[3], float tangent[3]);

/* 0x4aa0d0 + 0x4aa1d0: n points of the same span, t from a to b (the NPC path's ten samples, src/npc.c) */
void way_catmull(const float P[4][3], float (*out)[3], int n, float a, float b);

/* 0x4aa2a0: the point at t (0..1) of the Catmull-Rom span between P[1] and P[2]; the bumper flight's curve */
void way_curve_point(const float P[4][3], float t, float out[3]);

/* the polyline helpers, exposed for tests: 0x4402d0 (3D, flag = keep the end points the walk passes) and 0x440550
 * (in xz); the point index or -1 / 0 as the original returns them */
int32_t poly_nearest(const float (*pt)[3], int32_t n, const float q[3], float out[3], int32_t start, int32_t end,
                     int flag);
int32_t poly_nearest_xz(const float (*pt)[3], int32_t n, const float q[3], float out[3], int32_t start, int32_t end);

#endif
