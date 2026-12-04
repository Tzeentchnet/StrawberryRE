/* player.h - the player class (type 1, ctor 0x4505a0, vtable 0x4bd2d0), the part that chooses her animation.
 *
 * Her frame update 0x451e10 ends in 0x47c6c0, which posts one request to her animation controller (+0x7dc, the
 * descriptor table 0x4d1358) and runs it. Ported is what a player nobody steers does: the scripts' walks (message
 * 331), standing, and the idle fidgets of 0x47d080. Her movement, the input, the vehicles and the tools' actions are
 * not (FORMAT_ANI.md §9).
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
int player_msg(Player *p, uint32_t id, const uint32_t *args, uint32_t nargs);
/* one update of dt seconds (0x451e10 from 0x452019 to 0x452e00): the landing countdown, the request of 0x47c6c0,
 * then the frame's flags cleared. The caller runs the controller after it. vm_time (1/100 s) is only logged */
void player_update(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t vm_time);

#endif
