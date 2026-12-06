/* collect.h - what the player picks up (ROADMAP Phase 5, docs/COLLECT.md): the seeds (type 20, vtable 0x4bda90),
 * which the HUD counts, and the energy pickups (types 21 and 23, vtable 0x4bdb40), which fill her tools' gauge.
 * The scripts take them: a volume of the object sends message 300 [obj] when she enters it.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef COLLECT_H
#define COLLECT_H
#include <stdint.h>

#define COLLECT_MAX 800      /* the list 0x558744 .. 0x5593c4 */

/* The globals of type 20 */
typedef struct {
    int32_t list[COLLECT_MAX];   /* 0x558744: the seeds taken, in order (their slots) */
    int32_t count;           /* [0x5593e0]: how many; the HUD's "x N" */
    int32_t made;            /* [0x5593dc]: type-20 objects made (the debug line "NbBonus Seed : %d/%d") */
    int32_t seq;             /* [0x5593c8]: 0..6, the pickup sound's step (sound 0x20 + seq) */
    float last;              /* [0x5593c4]: the clock at the last pickup; -10 from the ctor */
} Collect;

/* the type-20 ctor 0x465240: count 0, seq 0, last -10, one more made */
void collect_made(Collect *c);
/* message 300 to a seed, slot 34 0x465470: taken when its retake delay (+0x18c, 5 for a dropped seed, else 0) is at
 * most 4.5. Then it is listed, the count goes up, seq steps (sound 0x20 + seq, 0x456200), last = now. Returns 1 when
 * taken; the caller detaches it (slot 33 0x466410 -> 0x413b10) and, when it has a volume, sends her leave of its
 * first one (0x449b30) */
int collect_take(Collect *c, int32_t slot, float retake, float now);

/* Types 21 and 23, slot 34 0x466070: taken when the respawn clock (+0x17c) is not above 0. Her gauge (+0xbac) goes
 * up by 1 (the ctor sets +0x178 for both types, so the 0.25 of 0x4660ac is never used), at most 1; the clock is set
 * to 4 s and the object hidden (+0x78 = 1). Returns 1 when taken */
int energy_take(float *clock, float *gauge);
/* slot 6 0x465f60 while the clock runs: it goes down by dt; at 0 or below, the object comes back (slot 2: 0x465f40,
 * the base reset 0x456840, +0x78 = 0, clock 0) unless she is within 130 of it (her +0xc + 70 up; the clock is then
 * set to dt and it waits). dist2 = that distance squared. Returns 1 when it comes back. While the clock runs the
 * object's own tick (0x466390, the fade 0x456920) is skipped */
int energy_tick(float *clock, float dt, float dist2);

#endif
