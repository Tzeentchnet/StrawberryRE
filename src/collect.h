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
/* message 300 to a seed, slot 34 0x465470: taken when its retake delay (+0x18c, from 5 down for a dropped seed, else
 * 0) is at most 4.5. Then it is listed, the count goes up, seq steps (sound 0x20 + seq, 0x456200), last = now. Returns 1 when
 * taken; the caller detaches it (slot 33 0x466410 -> 0x413b10) and, when it has a volume, sends her leave of its
 * first one (0x449b30) */
int collect_take(Collect *c, int32_t slot, float retake, float now);

/* A seed she dropped (COLLECT.md §3.1): the fields of type 20 the throw and the flight use */
typedef struct {
    float pos[3];            /* +0xc */
    float v[3];              /* +0x180: the speed, per second */
    float left;              /* +0x18c: the retake delay and the flight's clock, 5 s from the throw */
    int32_t step;            /* +0x190: frames to the next steer along the Way, 0..4 from the throw (index % 5) */
    float bounce;            /* +0x194: the upward speed a floor gives back, from the throw's fall to the floor */
    int fly;                 /* +0x178: flying (0x465830 from its tick) */
} SeedFly;

/* The queries the flight asks; the caller answers them as the original's globals leave them */
typedef struct {
    void *user;
    /* 0x416410(a, b, -1): 1 when the hit type 0x4ec1f0 is 2 (the world) or 3 (an instance), and *ny = the hit plane's
     * y (0x4ec1e4) */
    int (*ray)(void *user, const float a[3], const float b[3], float *ny);
    /* 0x46ec10(pos, dir, 1, point, 0): 0 when there is no Way (the original then reads its stack as it was) */
    int (*way)(void *user, float pos[3], float dir[3], float point[3]);
} SeedHost;

/* 0x465630(at, dir, floor_y), one seed of 0x465540: put at at, +0x18c = 5; dir, turned back when rand() % 2 (0x41ffc0),
 * gets y = rand() / 32767 x 4 (0x41fff0), is normalized and scaled to 380; bounce = the speed it would have reaching
 * floor_y, upward (none when it never would: left as it was). fly = 1. The caller attaches it (0x413ab0), shows it at
 * once (slot 29 (0, 1): +0x78 = 0), sets +8 bit 0x20, +0xac = -1 and starts its sparkle (0x495270: 3 rand()) */
void seed_throw(SeedFly *s, const float at[3], const float dir[3], float floor_y);

/* 0x465830, a frame of the flight. Returns SEED_FADE on the frame the clock passes 1 (slot 28 (1), slot 29 (1, 0): it
 * fades out in 1 s) and SEED_END when it runs out (slot 33: +0x174 = 0, detached; fly = 0); the rest still runs. Falls
 * at 900; from pos to pos + v dt unless the ray meets something: then it stays, its speed along y turns over, and a
 * wall (|ny| < 0.3) turns it back in xz, a floor sets the speed along y to bounce. Every 5 frames the nearest Way
 * gives its xz and the direction of its speed in xz (the side it was going) */
#define SEED_FADE 1
#define SEED_END  2
int seed_fly(SeedFly *s, float dt, const SeedHost *h);

/* The mini-games' throw 0x465bd0(feet, axes), one seed of 0x465b70 (COLLECT.md §3.2): its speed is a x her +0x34
 * axis + b x her +0x40 axis (ax[0..2], ax[3..5]) with a = rand01 - 0.5 and b = -0.1 - rand01 x 0.4 (forward), on MG_05
 * 0.8 + rand01 x 0.2 (back), its y replaced by 1 + rand01, normalized and scaled to 500 .. 600 (MG_05 twice that);
 * rand01 = rand() / 32767 (0x41fff0), four of them. left = 5, fly = 1. Its position is not set: the caller attaches
 * it where it is (0x413ab0(0)), shows it at once (slot 29 (0, 1)), sets +8 bit 0x20, +0xac = -1 and starts its
 * sparkle at the feet (0x495270: 3 rand()) */
void seed_mg_throw(SeedFly *s, const float ax[6], int mg05);
/* 0x465dd0, a frame of its flight from its tick: the clock and SEED_FADE / SEED_END as seed_fly; the speed falls at
 * 1000; pos = at + v x (1 - left x 0.2) x 5, at the +0xc of the object [0x50d110] the base tick 0x434950 last ran
 * on, which is her (tools/mgseedcmp.py): the seeds spread out from her as she rides */
int seed_mg_fly(SeedFly *s, float dt, const float at[3]);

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
