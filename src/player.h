/* player.h - the player class (type 1, ctor 0x4505a0, vtable 0x4bd2d0), the part that chooses her animation.
 *
 * Her frame update 0x451e10 ends in 0x47c6c0, which posts one request to her animation controller (+0x7dc, the
 * descriptor table 0x4d1358) and runs it. Ported is what a player nobody steers does: the scripts' walks (message
 * 331), standing, and the idle fidgets of 0x47d080; her walk along the Ways and the bumper flight
 * (docs/PLAYER_MOVE.md), the scripts' jumps and her falls (§8), her input: the walk, the half turn and the jump (§12).
 * The vehicles and the tools' actions are not (FORMAT_ANI.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PLAYER_H
#define PLAYER_H
#include <stdint.h>

#include "level/level.h"

/* +0x198: 400 live on every level compared (tools/animcmp.py); its writer is not traced */
#define PLAYER_SPEED_REF 400.0f

/* The jumper at +0x5f8 (docs/PLAYER_MOVE.md §8): a parabola in time that gives each frame's rise. Its parameters come
 * from her physics table (+0x184, filled from column 0 of 0x4d11d4 by 0x47be80): set 0 is the jump, set 1 the big jump
 * of message 338 type 0 */
typedef struct {
    float dy;           /* J+0xc: this frame's rise (the y of the vector J+8; x and z stay 0) */
    int32_t state;      /* J+0x14: 0 started, 1 rising, 2 on the ground, 3 falling, 4 a long fall, 5 landed */
    int32_t set;        /* J+0x18: the parameter set (0x44cb90) */
    float span;         /* J+0x1c: 0.75 (rise) or 1.25 (fall) of J+0x38 */
    float t;            /* J+0x20: the time on the parabola, from -span / time / 2 to 0 at the top */
    float y;            /* J+0x24: the height on the parabola */
    float vy;           /* J+0x28: the speed down */
    float fall, rise;   /* J+0x2c, J+0x30: summed in her update (0x45246e): the drop and the net rise */
    float c38;          /* J+0x38: +0x1f4 (330, set 0) or +0x1f8 (800, set 1) */
    float time;         /* J+0x3c: +0x1e8 (400) */
    float height;       /* J+0x40: +0x1ec (260, set 0) or +0x1f0 (900, set 1) */
    float vmax;         /* J+0x44: +0x200 (2000), the speed a fall below the start reaches */
    float coyote_t;     /* J+0x48 */
    uint8_t forced;     /* J+0x34: a scripted jump (message 338), which letting go of the button does not cut */
    uint8_t ready;      /* J+0x4c: the button may start a jump */
    uint8_t ledge;      /* J+0x4d: the fall began at a ledge (0x44cc20(1)), not at the top of a jump */
    uint8_t long_fall;  /* J+0x4e: the fall went past +0x208 (1000) */
    uint8_t coyote;     /* J+0x4f: walked off a ledge while ready: a jump may still start for 0.15 s */
    uint8_t below;      /* J+0x50: past the end of the parabola, falling at the blended speed */
    uint8_t fly;        /* the player's +0xbfc = 2 (tool 4's flight), which 0x44cb90, 0x44cc50 and 0x44cf00 read
                         * through J+0: no speed down past the parabola (she hovers), no landing, a flap from a fall */
} Jumper;

/* A speed ramp of the steering (0x482fa0 .. 0x483160; S+0x58 the input's, S+0x8c the slide's, S+0xc0 the push's):
 * a direction and a speed that eases to the target in t_up seconds, (t / t_up)² of it, and back down in t_down */
typedef struct {
    float dir[3];       /* R+0 */
    float speed;        /* R+0xc: now */
    float target;       /* R+0x10: what it eases to (0x483060 holds it in modes 0 and 2) */
    float full;         /* R+0x14: the full speed (her table +0x1c4 for the slide, by 0x47b8c0) */
    float t_up, t_down; /* R+0x1c, R+0x20 (+0x1c8, +0x1cc) */
    float up, down;     /* R+0x24, R+0x28: the seconds into each */
    int32_t mode;       /* R+0x2c: 0 held, 1 rising, 2 at the target, 3 falling */
    uint8_t twice;      /* R+0x30: dt counts twice (cleared by start and stop; nothing here sets it) */
} Ramp;

typedef struct {
    /* kept */
    int32_t tool;      /* +0xba8: 1..4 (message 368 [player, k] = k + 1); the ctor's 1, or 0 early in a save */
    uint8_t owned[5];   /* +0xbdc + tool: the tools she has (player_owned_init, message 368); the HUD counts 1..4 */
    uint8_t be1;        /* +0xbe1: 1 from the ctor; the HUD's tool wheel turns this way with fewer than 3 tools */
    float gauge;        /* +0xbac: the tools' gauge, 1 at her start (0x4515c0); tool 1 takes 0.25 a use (0x483a50) */
    /* tool 1, the dream plant (0x483a50, docs/TOOLS.md §7) */
    float use_t;        /* +0xbb0: the use's time left, clip 29's length at the press; the plant comes 0.3 s in */
    float plant_at[3];  /* +0xbb4: where the probe 0x483940 found room: the Way's point, on the floor */
    float plant_dir[3]; /* +0xbc0: the Way's tangent there */
    float plant_probe[3]; /* +0xbcc: the probe's point, 20 above the floor */
    /* tool 2, the StrawberryBox (0x483180, docs/TOOLS.md §8) */
    float box_t;        /* +0xbd8: 5 s from the use: 3 s of seeds (the box out before fades), then 2 s it grows */
    /* tool 3, the dream wand (0x454fb0, src/wand.c, docs/TOOLS.md §9) */
    int32_t wand_near;  /* +0xbe8: the table entry 0x455c90 found this frame, -1 = none (0 when tool 3 is not picked) */
    int32_t wand_conv;  /* +0xbf8: the entry the sequence converts on success */
    int32_t wand_state; /* +0xcf0: 0 ready, 1 zoom in, 2 the HUD comes, 3 its flash, 4 zoom out, 5 the keys (12 s),
                         * 6 zoom in, 7 the flash, 8 zoom out */
    uint8_t wand_ok;    /* +0xcf4: the four keys were given in time */
    float wand_t;       /* +0xcf8: the state's time left; in state 0 clip 31's length after a direct use */
    int32_t wand_seq[4];/* +0xcfc: the keys asked for, 0..3 = actions 3, 1, 0, 2 */
    int32_t wand_n;     /* +0xd0c: how many were given */
    float wand_fov;     /* +0xd10: the camera's fov at the use */
    int32_t wand_spark; /* +0xd14: the entry the spark of a direct use goes to, at 1.1 s left; -1 = none */
    /* tool 4, the butterfly (0x47fd30, docs/TOOLS.md §10) */
    int32_t ride;       /* +0xbfc: 0 none, 1 the take-off (request 33), 2 the flight (46), 3 the landing (34) */
    float ride_t;       /* +0xc04: the state's time left; in the flight the gauge x 6 until the countdown */
    uint8_t ride_last;  /* +0xc08: the flight's countdown runs (the use cut it, or the gauge ran low) */
    uint8_t ride_ok;    /* +0xc09: set while she is on the ground with tool 4; a take-off clears it */
    float jump_hold;    /* +0x280: the jumper waits (the take-off's and the landing's clips), counted down by state 0 */
    /* the swarm's catch mode (type 320, src/swarm.c, docs/TOOLS.md §6.2): 0x454d10 from its state 2 */
    uint8_t catch_on;   /* +0xd18: the walk at half speed, no jump, no tool, the clips 48..53; action 2 catches */
    float catch_t;      /* +0xd1c: the catch's clip (49, or 50 with +0x29f) running: her input and jump wait */
    float chirp_t;      /* +0xd20: the seconds to her next call (sound 0x3c), 4.5 .. 5.5 s apart */
    float catch_lock;   /* +0x27c: 0.5 s with no jump after the catch mode ends */
    /* type 325's wade (src/view.c, docs/TOOLS.md §6.4): 0x454ea0 from its take 0x466b20 */
    float wade;         /* +0xd30: the seconds left: half speed, no jump, no fidget, the clips 7, 8, 19 */
    /* the power-ups (types 24..26, src/view.c, docs/COLLECT.md §8): the seconds left, set by 0x454e40 / 0x454e80 /
     * 0x454e60 from their takes, counted down by her update (0x45211e) */
    float boost;        /* +0xd24 (type 24, the shoe): x 1.5 speed, always forward, the clips 12, 13, 14, 17 */
    float bounce;       /* +0xd28 (type 26): a big jump whenever she is on the ground; no long fall's hurt */
    float shield;       /* +0xd2c (type 25): what would hurt her is converted (the wand's table); no long fall's hurt */
    /* the sound events her jumps queue on [0x54515c] (0x456200(id, 0)): each start 0x44d0d0 its voice 0x48 + rand() % 6
     * and 0x64 while +0xd28 runs; message 338 kind 0 then 7 (0x454325); standing, 0x6f with one fidget in three
     * (0x47d13d). The caller plays and clears them */
    int32_t snd[4];
    uint8_t nsnd;
    /* the hurt (her slot 36, 0x453c70, docs/PLAYER_MOVE.md §13) */
    float hurt_lock;    /* +0x2f8: no hurt (but kind 4) while > 0: the push's length + 0.1 from each hurt */
    /* her loss (0x453890, her vtable +0xc8; docs/PLAYER_MOVE.md §14) */
    int32_t state_last; /* +0x260: the state before the last 0x453c50 */
    int32_t loss_kind;  /* +0x2e8: the loss's kind (1: a pit's message 1020) until her start clears it; a second
                         * loss waits for that */
    float loss_t;       /* +0x300: the seconds from the loss to her start again (kind 1: 0.5; 3 for the others) */
    float loss_guard;   /* +0x2ec: 1 from her start, counted down to 0 or below (kinds 2 and 3 wait for it) */
    /* a loss of kind 4, a whirlwind's catch (type 102, docs/WHIRLWIND.md): the whirlwind +0xc74 (its slot), her
     * facing's angle +0xc5c and its speed +0xc60 (3 at the catch), her rise's speed +0xc64, her angle about it +0xc68
     * (from it, 0x447450) and its speed +0xc6c (1), her xz distance from it +0xc70; 0x47dac0 spins her each update */
    int32_t tw_obj;
    float tw_face, tw_spin, tw_rise, tw_orb, tw_orb_v, tw_r;
    int32_t lost_mark;  /* +0x2f4: 2 from the respawn (0x453bb0), counted down by her updates; at 0 the message mask's
                         * bit 1 (set with it) is cleared and it is -1 */
    Ramp push;          /* S+0xc0 (+0x70c): the push back, 1000 in 0.1 s then down in 0.5 s (P+0x4c..+0x54) */
    float push_t;       /* S+0x110 (+0x75c): the push's time left (clip 28's length); the input waits */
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
    float face[3];      /* S+0x10 (+0x65c): her facing, flat, what the others read (0x44caf0): the camera, her
                         * drawing; the steering's move direction until 0x47b070 */
    float face_to[3];   /* S+0x1c (+0x668): the facing she turns to; on a Way 0x47b070 copies it to S+0x10 each frame */
    float base_dir[3];  /* S+0x34: the Way's tangent at her, the way she faces; the half turn turns it round */
    uint8_t way_mode;   /* +0x29c: she follows the Ways; 1 from the ctor (0x45094f), message 316 */
    uint8_t reverse;    /* +0x29f: she faces backwards along the Way */
    uint8_t on_way;     /* S+0x130 (+0x77c): the Way query found one this frame */
    int32_t state;      /* +0x25c: 0 on the ground, 3 the bumper flight (0x453c50 keeps the last in +0x260) */
    uint8_t on_ground;  /* +0x26c: the ground test 0x4b7210 found her feet on a floor; 0 in the bumper flight */
    float floor_y;      /* +0x264: the floor's height under her (her feet when on the ground) */
    float above;        /* +0x268: her feet above that floor */
    /* her axes +0x34, +0x40, +0x4c (unscaled, row after row) as her update's smoothing 0x4524db leaves them, and its
     * frame +0x2a8 (docs/TOOLS.md §4): view.c player_smooth */
    float ax[9];
    float frame[9];     /* +0x2a8 */
    uint8_t frame_set;  /* +0x2cc: the frame was set once */
    uint8_t ax_own;     /* the smoothing turned ax away from the axes her facing builds (0x453650), until her next
                         * physics builds them again */
    Jumper jump;        /* +0x5f8 */
    /* the slide (docs/PLAYER_MOVE.md §10): on a floor steeper than +0x204 the steering's ramp S+0x8c pushes her
     * down it at up to 800 */
    Ramp slide;         /* S+0x8c (+0x6d8): its speed S+0x98 is +0x6e4, which the clip choice asks */
    float slope[3];     /* S+0xf4 (+0x740): the floor's normal after her physics (0x4798a0), (0, 1, 0) in the air */
    uint8_t sliding;    /* S+0x100: the slide started on the slope and has not been ended */
    uint8_t steep;      /* +0x28c: this frame's floor was steeper than +0x204; cleared by the air choice */
    uint8_t fall_hurt;  /* +0x2fc: the landing of a long fall (state 4, request 25) hurts her in the next update
                         * (0x4523ba; view.c fall_hurt); cleared at 0x452443 */
    int32_t slide_air;  /* S+0x124: frames without the steering's velocity after a slide ended in the air */
    /* her input (docs/PLAYER_MOVE.md §12): the steering's ramp S+0x58 rises to the target S+0x68 = full speed (her
     * table +0x198, 400) x the stick x (1 + the cosine of the turn) / 2, in 0.25 s, and falls in 0.1 s */
    Ramp move;          /* S+0x58 (+0x6a4); its speed S+0x64 */
    int32_t sub;        /* S+0xc (+0x658): 0 standing, 1 starting, 2 moving, 3 stopping (0x47b460); 4..6 need +0x12c */
    uint8_t in_on;      /* S+0x129: the input steers her this frame (0x453370's gate) */
    uint8_t moving;     /* S+0x12a: the input asked for a move this frame */
    uint8_t no_input;   /* S+0x12b: no input this frame */
    uint8_t auto_run;   /* S+0x12f: 0x453370's +0xbfc == 2 or +0xd24 > 0 (tool 4's flight, the boost): always forward */
    float half_turn;    /* S+0x134 (+0x780): the half turn on the Way (left with the Way ahead), seconds left */
    float turn_wait;    /* S+0x138: after a half turn, 1.25 x its length during which she cannot turn back */
    float mag;          /* S+0x114 (+0x760): the stick's length, at most 1 */
    float cam_dir[3];   /* S+0x118: off a Way, the camera's look (holder B's look-at minus the eye), flat */
    float pace;         /* +0x298: the distance her physics moved her this frame / dt / +0x198 (0x4796df) */
    int32_t gait;       /* +0x7f4: the clip choice's pace, -1 none, 4 walking, 10 running */
    uint8_t keys_down;  /* 0x454150: any of actions 0..3, 6, 4 is down on her table (set by the caller each frame) */
    /* the facing turn of 0x47ba50 (S+0x140 the time left, S+0x144 its length), run by 0x47acf0: a slerp from the
     * facing at the call (S+0x158) to the direction asked (S+0x148), both quaternions (x, y, z, w) */
    float turn_left, turn_len;
    float turn_to[4], turn_from[4];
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

/* What her frame reads of the input and the world (0x453370 -> 0x47b9a0 -> 0x47a260) */
typedef struct {
    float x, y;         /* the stick: 0x4842a0 of action 0 if it is down (0x4841d0), else 1; y of 2, else 3 */
    uint8_t jump;       /* 0x4841d0(6) on her table +0x3e4, and the level index App+0x3f0 is not 3 or 8 */
    float turn_len;     /* 0x435bf0(16): the half turn's clip at its request's speed */
    const float *cam_at, *cam_eye;   /* holder B's look-at (0x40c030 +0x15e0), the selected camera's eye (0x40c070) */
    AnimCtl *ctl;       /* reset (slot 6) at the end of a half turn unless her animation is 1015 */
    int32_t cur_anim;   /* her instance's +0xd4 */
} PlayerIn;

void player_init(Player *p, int early_save);
/* the ctor 0x4506d0 (0x450987): the tools she has at the level's start, by the difficulty App+0x3f4 and the level index
 * App+0x3f0 */
void player_owned_init(Player *p, int level_index, int difficulty);   /* ctor 0x4505a0: tool 1, or 0 when progress <= 2 (0x4509c9) */
void player_start(Player *p);                  /* start 0x4513c0 (slot 2), the timers */
/* her handler 0x454230 for the ids that change the choice: 331, 330, 325, 339, 368; 1 = handled */
int player_msg(Player *p, uint32_t id, const uint32_t *args, uint32_t nargs);   /* also 316 */
/* her state 0 (0x453370): the steering 0x47b9a0 (the Way at her feet gives walk_dir, the input the ramp S+0x58),
 * the jumper (0x44cc50) its rise, and a walk (message 331, or the speed of 330) moves her dt * speed along the Way:
 * step (+0x250) = (0, rise, 0) + the steering velocity (0x454f00: the input, the slide, docs/PLAYER_MOVE.md §10, §12)
 * + the walk. in may be NULL (no input) */
struct Ways;
void player_steer(Player *p, const struct Ways *w, const PlayerIn *in, float dt);
/* 0x47b8c0, the steering's parameters, which her update also reads before the tools (0x4520ef) and 0x47b9a0 at its
 * start: the input ramp's full speed S+0x6c = +0x198 (400), halved by +0xd18, the wade +0xd30 > 0 or +0x29e (message
 * 339; x 1.5 by the shoe +0xd24 first); the push's ramp from the physics table */
void player_params(Player *p);
/* 0x44cb40: the jumper on the ground (state 2, set 0, ready); the ctor (0x4506d0) and the drop 0x479910 */
void player_jump_reset(Player *p);
/* 0x44d080: tool 4's flight starts, hovering where she is; 0x44d030(force): a fall from where she is (the landing's end) */
void player_jump_fly(Player *p);
void player_jump_drop(Player *p, int force);
/* message 338 [player, kind] (0x4542c0): kind 0 the big jump (set 1, the hold +0x278 released), kind 1 the jump
 * (set 0); both start at once (0x44d150, one step of dt) and cannot be cut. The controller is reset (slot 6) first.
 * 0 = an unknown kind ("START_JUMPER : Type de saut inconnu !!!") */
int player_jump_msg(Player *p, AnimCtl *c, uint32_t kind, float dt);
/* 0x4798a0, after the ground test in her physics: the floor's normal n (the floor query's plane 0x4ec1e0) becomes
 * S+0xf4 when she is on the ground and n.y >= 0, else (0, 1, 0); steeper than +0x204 (0.71) sets +0x28c */
void player_slope(Player *p, const float n[3]);
/* after her physics (0x45244f): the jumper's fall J+0x2c sums the drop in y, J+0x30 the net rise */
void player_moved(Player *p, float y_before);
/* 0x451690: pos onto the Way, the point nearest the point nearest pos (two queries ahead); dir (may be NULL) gets
 * the second's direction (+0x414). 0 = no Way, pos unchanged but for the y the first query may have set. Her start
 * 0x4513c0 and the level's reset 0x450c40 put her there */
int player_way_snap(const struct Ways *w, float pos[3], float dir[3]);
/* 0x479b70: the facing from dir flattened and normalized, (1, 0, 0) when that is shorter than 0.01; (0, 0, 1)
 * for a NULL dir */
void player_face(Player *p, const float dir[3]);
/* _CIacos at the game's 24-bit x87: (1 + x)(1 - x) and its root in floats, fpatan wide */
double x87_acos(float x);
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
/* one update of dt seconds (0x451e10 from 0x452019 to 0x452e00; the caller counts the hold +0x278 down first and runs
 * the tools, src/tool.c): the request of 0x47c6c0
 * (0x47c710 on the ground, 0x47cf10 in a jump or fall), then the frame's flags cleared. The caller runs the
 * controller after it. vm_time (1/100 s) is only logged */
void player_update(Player *p, AnimCtl *c, InsAnimState *s, const InsModel *m, float dt, int32_t vm_time, float now);

/* 0x454d10(on), from type 320 (src/swarm.c): the catch mode on (+0xd18, its clocks +0xd1c and +0xd20 at 0), or off
 * (+0x27c = 0.5: no jump for 0.5 s) */
void player_catch_mode(Player *p, int on);
/* 0x451820 and 0x45204e in her update, before the tools: +0x27c and +0x2f8 count down by dt */
void player_timers(Player *p, float dt);
/* 0x4521e9 in her update, after her catch (0x454d40) and before her state's frame: the wade +0xd30 down by dt while
 * above 0 */
void player_wade_tick(Player *p, float dt);
/* what 0x454d40 asks of the game */
typedef struct {
    void *ctx;
    void (*caught)(void *ctx);                 /* 0x45d910 on [0x558654], the swarm */
    void (*sound)(void *ctx, int32_t id);      /* 0x456200(id, 0) */
    double (*len)(void *ctx, int32_t req);     /* 0x435bf0(req, 0) */
    void (*post)(void *ctx, int32_t req);      /* her controller's slot 4 */
} CatchHost;
/* 0x454d40, in her update after the tools (0x45210b), in the catch mode: action 2 pressed catches one (the swarm
 * counts it, sound 0x5e) and, unless a catch's clip still runs or she rides, plays request 49 (50 with +0x29f) for
 * its length (+0xd1c); then +0xd1c counts down, and every 4.5 .. 5.5 s she calls (sound 0x3c) */
void player_catch(Player *p, const CatchHost *h, int pressed, float dt);
/* 0x479d10 (S, dir, len), the push: unless one runs, the ramp S+0xc0 rises to its full speed (1000) along dir
 * normalized ((0, -1, 0) when shorter than 0.01) and S+0x110 = len */
void player_push(Player *p, const float dir[3], float len);
/* 0x454200(t, force): the hurt's lock +0x2f8 = t when larger (or forced) */
void player_hurt_lock(Player *p, float t, int force);
/* 0x453c50(s): her state +0x25c = s, the last kept in +0x260 */
void player_set_state(Player *p, int32_t s);

#endif
