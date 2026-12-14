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

/* The gift's butterfly (type 111, docs/COLLECT.md §7): the one a gift box (type 27) calls to fly from it to the
 * camera, after which a friend says her line and the box gives its seeds. Its fields as the class keeps them */
typedef struct {
    int32_t slot;        /* [0x558698]: the last one made (its ctor 0x45e2f0), -1 = none */
    int32_t state;       /* +0x16c: 0 idle, 1 flying to the camera, 2 the friend's line */
    float wob, sway;     /* +0x170, +0x174 (0..1); in state 2 +0x174 is the line's time left */
    float prev[3];       /* +0x178: its target of the frame before */
    float time;          /* +0x184: how long it has flown */
    float trail;         /* +0x188: its trail's clock (0x4914a0 clears it) */
    int32_t box;         /* +0x18c: the box that called it */
    float pos[3];        /* +0xc */
    float ax[3][3];      /* +0x34, +0x40, +0x4c */
} GiftFly;
/* 0x45e8d0(d): +0x40 = -d normalized, +0x4c = (0, 1, 0), +0x34 = +0x40 x +0x4c normalized, then +0x4c = +0x34 x
 * +0x40 normalized: it faces away from d */
void gift_axes(float ax[3][3], const float d[3]);
/* 0x45e7a0's flight from g->pos (the caller puts it there and re-cells it) toward target (the eye, 150 up): it faces
 * away from it, state 1, +0x170 and +0x174 at 0 or 0.5 (rand() % 2 each), the target kept, box, the time 0 */
void gift_fly_start(GiftFly *g, const float target[3], int32_t box);
/* 0x45e450's step in state 1 after the trail (0x4914b0), with the game's dt: half the target's move since the last
 * frame, 400 a second toward it, a bob in y (sin(6.28 +0x170) dt 70, +0x170 at 0.7 a second) and a sway along +0x34
 * (sin(6.28 +0x174) dt 200, +0x174 at 0.5 a second); it faces away from the target less 0.4 sin(6.28 +0x174) in y;
 * the time += dt. Returns the distance to the target before the step (it arrives within 50, or after 2.5 s) */
float gift_fly_step(GiftFly *g, const float target[3], float dt);
/* 0x45cc60: the friend it brings, from her outfit +0xba4. Five indices are shuffled (rand() % 5 each, 5 rand()) and
 * taken from the last; the friends are (outfit -> friend) (-1, 0) (0, 1) (1, 5) (2, 2) (3, 3) (4, 4) less her own
 * outfit's. The order and its count are the exe's statics ([0x558624], [0x4ce384] = -1), never reset */
int32_t gift_friend(int32_t outfit);

#endif
