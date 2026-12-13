/* gasjet.h - type 280, the gas jets ("Jet de gaz", class vtable 0x4bb67c, 0x228 bytes; docs/GASJET.md): a source
 * that throws puffs of the particle pool's list T along its first marker and hurts a player inside the cone they
 * fill. 89 in the scripts (Level_01, 02, 04, 05, 06, 08, MG_05).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GASJET_H
#define GASJET_H
#include <stdint.h>

typedef struct GasJet {
    int32_t slot;              /* the object */
    float period;              /* +0x170: a puff every period (0.05; message 470 [0, n]: 1 / n) */
    float speed;               /* +0x174: the puffs' speed at their start (200) */
    float r0;                  /* +0x178: their side at their start, the cone's radius at the source (30) */
    float clock;               /* +0x180: the time to the next puff */
    float src[3], dir[3];      /* +0x184, +0x190: the marker's first point and its way (normalized), from the init */
    int img;                   /* +0x19c: the puffs' picture, a texture record ([0x50ba1c] + 0x1110: image 14) */
    uint8_t hurt;              /* +0x1a4: the cone hurts (1; message 470 [6, n]) */
    uint8_t len_set, rad_set;  /* +0x1a6, +0x1a7: the cone's length / radii given (470 [7], [8]) */
    float len, ra, rb;         /* +0x1a8, +0x1ac, +0x1b0 */
    int32_t n;                 /* +0x1b8: its live puffs */
    uint8_t paused;            /* +0x1bc: slots 17 / 18 (0x460ee0 clears it, 0x460ef0 sets it) */
    float grow;                /* +0x1c0: the puffs' side grows by this a second (50) */
    float decel;               /* +0x1c4: their speed across y falls by this a second (70) */
    float lift_v, lift;        /* +0x1c8, +0x1cc: below lift_v across y they rise by (1 - h / lift_v) lift a second
                                * (100, 150) */
    float spin;                /* +0x1d0: their turn a second (0) */
    float step;                /* +0x1d4: the time a puff's update moves it by: the tick's dt, or a new one's age */
    float fade_end, fade_start; /* +0x1dc, +0x1e0: faded out from fade_start to fade_end of side, gone past it (250,
                                * 150) */
    uint8_t rgba[4];           /* +0x1e4..+0x1e7: grey 0x5a, alpha 0x80 */
    int kind;                  /* +0x1e8: the renderer's list, 4 (blended) or 5 (added; 470 [5, n]: no script) */
    uint8_t drawn;             /* +0x1ec: 0x461740 made its batch this frame (camera 0 sees it) */
} GasJet;

/* one puff, a timer of list T (0x48dd80) with the update 0x460f00 */
typedef struct {
    float vel[3];              /* +0x1c */
    float size;                /* +0x28 */
    float spin;                /* +0x2c: its turn, radians */
    uint8_t rgba[4];           /* the quad's colour as the update made it */
} GasPuff;

struct ParticlePool;

/* the init, slot 1 0x4608f0 (after the base init 0x456800): the defaults; have = the marker (0x4372c0(1, out, 0)):
 * src = p0, dir = p1 - p0 normalized; without it "pas de vecteur dans la source du Jet de gaz" */
void gasjet_init(GasJet *j, int32_t slot, int have, const float p0[3], const float p1[3]);
/* message 470 [obj, sub, a, b, c, d, e] (its handler 0x460d70); img: sub 2's texture (0x4282c0(a)), -1 to keep */
void gasjet_msg(GasJet *j, const int32_t *args, int nargs, int img);
/* the tick, slot 6 0x460b10 (for the frame's listed objects): the puffs due (have, p0, p1 as the init's, read at
 * each; none: the message and nothing more this tick), then the cone's test (0x461450) on her feet + (0, half, 0);
 * dt the game's ([0x50d174]+0x28). 1 = she is in the cone: the caller hurts her (slot 36, hit {0, kind 0}) */
int gasjet_tick(GasJet *j, struct ParticlePool *pp, float dt, int have, const float p0[3], const float p1[3],
                int her, const float feet[3], float half);
/* the batch 0x461740 of the pool's frame (0x487a70), before its walk: made when not paused, with live puffs and seen
 * (0x423610(+0xc, 2000) on camera [0x4efea8]) */
void gasjet_batch(GasJet *j, int seen);
/* the update 0x460f00, from the pool's walk (and from the tick for a new puff, whose quad is not drawn): moves it
 * by j->step; past fade_end it ends (its life 0, j->n down by one) */
void gasjet_puff(GasJet *j, float *life, float age, float pos[3], GasPuff *p);
/* the cone's test alone (0x461450), for the logs and the checks */
int gasjet_in_cone(const GasJet *j, const float feet[3], float half);

#endif
