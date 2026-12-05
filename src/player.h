/* player.h - the player class (type 1, ctor 0x4505a0, vtable 0x4bd2d0), the part that chooses her animation.
 *
 * Her frame update 0x451e10 ends in 0x47c6c0, which posts one request to her animation controller (+0x7dc, the
 * descriptor table 0x4d1358) and runs it. Ported is what a player nobody steers does: the scripts' walks (message
 * 331), standing, and the idle fidgets of 0x47d080; her walk along the Ways and the bumper flight
 * (docs/PLAYER_MOVE.md). The jumps and falls, the input, the vehicles and the tools' actions are not (FORMAT_ANI.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PLAYER_H
#define PLAYER_H
#include <stdint.h>

#include "level/level.h"

/* +0x198: 400 live on every level compared (tools/animcmp.py); its writer is not traced */
#define PLAYER_SPEED_REF 400.0f

typedef struct {
    /* kept */
    int32_t tool;       /* +0xba8: 1..4 (message 368 [player, k] = k + 1); the ctor's 1, or 0 early in a save */
    int32_t fidget;     /* +0x7f8: 0..4, the idle request 41 + fidget; 0 from the ctor (0x45086a) */
    float idle;         /* +0x270: seconds standing (0x47d080), 0 at the start (0x45148d) */
    float land;         /* +0x278, the hold: 0.5 at the start (0x4514a7), message 310 (cs / 100), counted down
                         * while > 0 (0x452019); no fidget while > 0 */
    float speed_ref;    /* +0x198: the speed of a full run, against which a walk's speed is measured */
    /* her movement (docs/PLAYER_MOVE.md) */
    float pos[3];       /* +0x240: her feet, the physics position (+0xc, drawn, is a copy of it) */
    float step[3];      /* +0x250: this frame's displacement */
    float walk_dir[3];  /* +0x674 (steering S+0x28): the Way's tangent at her, negated when +0x29f */
    float ground[4];    /* the plane of the floor she stands on (the floor query's 0x4ec1e0), 0 = none yet */
    float face[3];      /* S+0x10 (+0x65c, and S+0x1c): her facing, flat; a walk turns it along the Way */
    uint8_t way_mode;   /* +0x29c: she follows the Ways; 1 from the ctor (0x45094f), message 316 */
    uint8_t reverse;    /* +0x29f: she faces backwards along the Way */
    uint8_t on_way;     /* S+0x130 (+0x77c): the Way query found one this frame */
    int32_t state;      /* +0x25c: 0 on the ground, 3 the bumper flight (0x453c50 keeps the last in +0x260) */
    uint8_t on_ground;  /* +0x26c: 0 in the bumper flight, else 1 (the sweep that clears it is not ported) */
    /* the facing turn of 0x47ba50 (S+0x140 the time left, S+0x144 its length), run by 0x47acf0: a slerp from the
     * facing at the call to the direction asked, kept here as the yaw angles */
    float turn_left, turn_len;
    double turn_from, turn_delta;
    /* the bumper flight, message 410 (0x47d8e0, state 3 0x47d500) */
    uint8_t flying;     /* +0xc14 */
    uint8_t first_leg;  /* +0xc54: start -> middle; then middle -> target */
    float fly_start[3]; /* +0xc18: her drawn position (+0xc) at the message */
    float fly_mid[3];   /* +0xc24: the middle object's position */
    float fly_end[3];   /* +0xc30: the target object's position, y on the floor under it */
    float fly_dir[3];   /* +0xc3c: the target's marker direction, flat and normalized: the way she walks on */
    float fly_t;        /* +0xc48: seconds into the leg */
    float fly_len;      /* +0xc4c: the whole flight's seconds (args[3] / 100), half of it per leg */
    /* this frame's, cleared at the end of each update (0x452ded) */
    float speed;        /* +0x2a0: message 331 (or 330) [player, speed] */
    uint8_t walk;       /* +0x2a4: message 331, the scripts make her walk or run at speed */
    uint8_t hurry;      /* +0x29e: message 339 */
    uint8_t f29d;       /* +0x29d: message 325 */
    /* the pick of the last fidget, for --anim-log */
    uint32_t pick_seed; /* the CRT rand() seed before the pick's draws */
    int32_t picked;     /* the time (1/100 s) of the last pick, -1 = none yet */
} Player;

void player_init(Player *p, int early_save);   /* ctor 0x4505a0: tool 1, or 0 when progress <= 2 (0x4509c9) */
void player_start(Player *p);                  /* start 0x4513c0 (slot 2), the timers */
/* her handler 0x454230 for the ids that change the choice: 331, 330, 325, 339, 368; 1 = handled */
int player_msg(Player *p, uint32_t id, const uint32_t *args, uint32_t nargs);   /* also 316 */
/* her steering and state 0 (0x47b9a0 -> 0x47a260, then 0x453370): the Way at her feet gives walk_dir, and a walk
 * (message 331, or the speed of 330) moves her dt * speed along it: step (+0x250). Her input, the steering velocity
 * (0x454f00) and the jump machinery are not modelled */
struct Ways;
void player_steer(Player *p, const struct Ways *w, float dt);
/* 0x451690: pos onto the Way, the point nearest the point nearest pos (two queries ahead); dir (may be NULL) gets
 * the second's direction (+0x414). 0 = no Way, pos unchanged but for the y the first query may have set. Her start
 * 0x4513c0 and the level's reset 0x450c40 put her there */
int player_way_snap(const struct Ways *w, float pos[3], float dir[3]);
/* 0x479b70: the facing from dir flattened and normalized, (1, 0, 0) when that is shorter than 0.01; (0, 0, 1)
 * for a NULL dir */
void player_face(Player *p, const float dir[3]);
/* 0x47ba50 (S, dir, len): turn her facing to dir (flat, normalized by the caller) over len seconds; 0x479b70
 * (player_face) cancels it */
void player_turn(Player *p, const float dir[3], float len);
/* message 410 [player, target, middle, cs] (0x454816 -> 0x47d8e0): state 3, the flight from her drawn position over
 * mid to end (y already on the floor under the target, 0x4169e0) in len seconds; dir = the target's marker
 * direction. She stops following the Ways (+0x29c = 0) and turns to the target in 0.2 s */
void player_bumper(Player *p, const float end[3], const float mid[3], const float dir[3], float len);
/* 0x47d500, state 3's frame: the two Catmull-Rom legs (0x4aa2a0), the turn onto the Way 0.15 s before the landing
 * (+0x29f by the Way's tangent against dir), and the landing: at end, state 0, +0x29c = 1, the controller reset
 * (slot 6, 0x4359d0) and request 27. Request 47 while she flies */
void player_fly(Player *p, const struct Ways *w, AnimCtl *c, float dt);
/* one update of dt seconds (0x451e10 from 0x452019 to 0x452e00): the landing countdown, the request of 0x47c6c0,
 * then the frame's flags cleared. The caller runs the controller after it. vm_time (1/100 s) is only logged */
void player_update(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t vm_time);

#endif
