/* npc.h - the NPCs of types 100 and 101 (the birds and bats; vtable 0x4bd7dc, ctor 0x462100, 0x404 bytes) walking or
 * flying along an NpcPath (type 50, vtable 0x4be568), as the scripts' message 302 sets them up (docs/NPC.md).
 *
 * The NPC's tick 0x463a90 runs its step 0x462470 (slot 30): the path follower 0x4805a0 (vtable 0x4bedd4, at
 * +0x2e8, active once +0x2d4 points to it) moves it along a closed Catmull-Rom curve through the path's trajectory,
 * ten samples a span, and turns it toward where it goes (the turn controller at +0x280, 0x480b80 / 0x480c00); the
 * matrix 0x463b80 is made from the heading; a flying one is put back at its height above the world's floor (slot 49,
 * 0x462ba0); the request 0x462940 picks its clip.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NPC_H
#define NPC_H
#include <stdint.h>

#include "flutter.h"

/* An NpcPath's record per trajectory point (+0x16c, 12 bytes; message 304 [path, point, kind, n, obj], 0x46d9a0):
 * kinds 1..4 make the NPC wait n / 100 s there (2 also names an object, +8), 7 and 8 call its slots 61 / 60 (the list
 * of message 302 sub-id 50: NpcCarry), 0 nothing. Kinds 5 and 6 go to a second table (+0x170) the follower does not
 * read */
typedef struct {
    int32_t kind;
    float value;
    int32_t obj;
} NpcPoint;

/* the turn controller at +0x280 (0x480a50 .. 0x480c00): two angles in [0, 2pi), each turning toward its target at
 * +-rate per second */
typedef struct {
    float a, a_to, rate, a_vel;   /* +0, +4, +8, +0xc */
    float b, b_to, b_vel;         /* +0x10 (the one the matrix uses), +0x14, +0x18 */
} NpcTurn;

typedef struct {
    float pos[3];            /* +0xc */
    float face0[3];          /* +0x2c4: the .ins matrix's second axis (+0x40), kept by the init 0x463690 */
    float home[3];           /* +0x2b8: the position the init leaves, the reset 0x463730 puts back */
    float speed_max;         /* +0x1c8: message 302 sub-id 42 (default 180) */
    float height;            /* +0x1d8: sub-id 41, above the floor when flying (default 70) */
    float turn_rate;         /* +0x1d0: 6.28 per second */
    uint8_t flying;          /* +0x2f8: sub-id 43 [1] */
    uint8_t hide_end;        /* +0x2f9: sub-id 47 [1]: hidden once the path has gone round */
    uint8_t volumes;         /* +0x2fc: sub-id 48 [1]: it enters the volumes (0x43ced0: npc_volumes in src/view.c) */
    uint8_t keep_face;       /* +0x2fd: sub-id 49 [1]: it keeps facing away from face0 */
    NpcTurn turn;
    /* the follower (+0x2e8) */
    int on_path;             /* +0x2d4 is set (sub-id 40) */
    int32_t path;            /* +0x10: the path's object slot */
    const float (*pt)[3];    /* its trajectory (inst+0x8c), npt points */
    int32_t npt;
    const NpcPoint *rec;     /* its records (+0x16c), npt of them; NULL = all 0 */
    int32_t i;               /* +0x14: the point it walks to */
    int32_t j;               /* +0x20: the sample (1..9) of the span from point i - 1 to i */
    float wait;              /* +0x1c */
    float speed;             /* +0x24 */
    uint8_t looped;          /* +0x19: set when i went back to 0 */
    int32_t req;             /* the request 0x462940 posted last */
    /* the sounds (the step 0x462470's end) */
    uint8_t loop_on;         /* +0x35c: event 0x34 (the loop) asked for; slot 18 0x4626b0 stops it */
    int32_t chat_left;       /* +0x34c: the chatter 0x4630b0's sounds left in this burst */
    float chat_timer;        /* +0x350: until the next one */
    uint8_t chat_bird;       /* +0x358 = +0x2fb: 1 for type 100 (the ctor 0x462100), 0 for type 101 (0x463050(0)) */
    /* message 302 sub-id 50's list (0x462888): the objects (type 270) its path's kinds 7 and 8 pick up and drop */
    int32_t list[5];         /* +0x330: their slots, -1 = none (the table's entry was empty); room for 5, unchecked */
    int32_t nlist;           /* +0x344: the count, zeroed by the init 0x462230 */
    int32_t list_i;          /* +0x348: the one kinds 7 and 8 act on (0x462230: 0) */
    uint8_t hidden;          /* +0x2e3: 0x4638f0 sets it, 0x463910 clears it */
    /* the butterfly mode (docs/NPC.md §5.5): the wand's conversion (slot 63 0x462c80) hides it and lets three
     * butterflies fly about its butterfly mesh's point; the reset 0x462360 ends it */
    uint8_t bfly;            /* +0x2fa */
    int32_t mesh;            /* +0x300: message 302 sub-id 44's object (its slot), -1 = none (the init's 0) */
    float mesh_pos[3];       /* +0x304: its +0xc when sub-id 44 came */
    float spread;            /* +0x310: sub-id 44's n (the init's 100) */
    FlutterBug bug[FLUTTER_NPC_N];   /* +0x368 */
    /* type 102, the whirlwind (vtable 0x4bb830, docs/WHIRLWIND.md) */
    uint8_t twister;         /* set by npc_init_twister */
    float radius;            /* +0x1b0: 200 (types 100 and 101: 25) */
    float slow;              /* +0x414: the speed after it caught her (slot 58 0x4635e0), down 500 a second to 0 */
    uint8_t hit;             /* +0x418: it caught her (0x463310); the reset clears it */
    int32_t kill;            /* +0x41c: 2 at the reset, down 1 a step: its whirlwind's strips and billboards end */
    float fx_r, fx_c, fx_h;  /* +0x420, +0x424, +0x428: message 436 [h, r, c] (200, 1000, 2000 by default) */
    uint8_t fx_on;           /* +0x42c: its whirlwind made (its first step) */
    uint8_t back;            /* +0x42d: message 302 sub-id 100 [1]: the reset shows it at home (else hides it) */
    float fx_pos[3];         /* +0x3fc: where its whirlwind stands (its +0xc after each step) */
    float fx_up[3];          /* +0x408: its axis (0, 1, 0) */
} Npc;

/* The floor under p as 0x4169e0 finds it: the hit type (0x4ec1f0: 2 the world, 3 an instance, else none; -1 when
 * the host has no floor data, which leaves y) and the distance down (0x4ec1f4) */
typedef int (*NpcFloor)(void *user, const float p[3], float *dist);

/* slot 58: the speed the follower takes (0x463160: +0x1c8; type 102's 0x4635e0: +0x414 once it caught her) */
float npc_speed(const Npc *n);
/* type 102's init 0x4631a0: 0x463690 as for types 100 and 101 (lifted, one rand()), but home stays the .ins point;
 * radius 200, the whirlwind's 2000 / 200 / 1000. Then its reset (npc_reset_twister) */
void npc_init_twister(Npc *n, const float pos[3], const float rot[3][3], NpcFloor floor, void *user);
/* type 102's reset 0x4632b0: 0x463730 (back home, facing face0, lifted), +0x2fa = 0, hit = 0, kill = 2; then
 * hidden (0x4638f0), or with back put home again unlifted and shown (0x413b10, 0x463910): 1 = shown */
int npc_reset_twister(Npc *n, NpcFloor floor, void *user);

/* The path's kinds 7 and 8, called from the follower as it passes the point: kind 7 is slot 61 0x463030, which gives
 * the list's current object to 0x461d10 (drop 0: picked up), kind 8 slot 60 0x462ff0, 0x461d80 (drop 1: let go),
 * after which the list moves on to the next one (back to 0 past the count). Nothing for an empty entry */
typedef void (*NpcCarry)(void *user, int32_t obj, int drop);

/* the init 0x462230 -> 0x463690 (rot: the .ins matrix, rows as in the original: rot[k] is the k-th axis), then the
 * reset 0x462360 -> 0x463730 */
void npc_init(Npc *n, const float pos[3], const float rot[3][3], NpcFloor floor, void *user);
/* the reset 0x462360 -> 0x463730 alone: home, face0's heading snapped, lifted at the current height. App::EnterLevel
 * runs it again for every NPC after the player's init (0x44a7e0) */
void npc_reset(Npc *n, NpcFloor floor, void *user);
/* slot 49 0x462ba0: y = the world's floor under pos + height (probing down from pos.y + 12.5) */
void npc_lift(Npc *n, NpcFloor floor, void *user);
/* 0x480570 -> 0x481320 (message 302 sub-ids 40, 45, 46): at the first point, facing the second */
void npc_set_path(Npc *n, int32_t slot, const float (*pt)[3], int32_t npt, const NpcPoint *rec);
/* message 302 [npc, sub, n] for sub-ids 41..43 and 47..49; 1 = handled */
int npc_msg(Npc *n, uint32_t sub, int32_t v);
/* message 302 sub-id 50 [obj] (0x462888): obj (its slot, -1 for none) joins the list; a sixth is dropped (the
 * original would write past +0x340: the scripts give 3 at most) */
void npc_list_add(Npc *n, int32_t obj);
/* the step 0x462470 of a shown NPC, dt the frame's (+0x2ac): the follower (carry: its kinds 7 and 8), the turn, the
 * flight. Returns 1 when the path has gone round with hide_end set (0x4638f0: hide it) */
int npc_step(Npc *n, float dt, NpcFloor floor, NpcCarry carry, void *user);
/* The end of the step 0x462470, for an NPC not in the butterfly mode (+0x2fa) whose class word +0x164
 * is not sub-kind 0x80 (types 100 and 101 keep the 0 of the characters' ctor 0x44a4f0). Returns 1 when the loop
 * (event 0x34, 3D at the NPC) starts: once, unless it flies at height 0. Then the chatter 0x4630b0 (+0x34c), dt the
 * game's [0x55a110] (the frame before's: the walk runs before 0x487a70 stores it): the event it queues (3D at the
 * NPC), or -1 */
int npc_loop_start(Npc *n);
int32_t npc_chatter(Npc *n, float dt);
/* 0x463b80: the matrix's axes (+0x34, +0x40, +0x4c) from the heading: (sin b, 0, -cos b), (-cos b, 0, -sin b), up */
void npc_axes(const Npc *n, float rot[3][3]);
/* slot 51 0x462940: 0 standing or walking, flying 1 (2 while waiting) when its height is 0, else 0 */
int32_t npc_request(const Npc *n);

/* the angle helpers: 0x447450 (the heading from a to b in xz), 0x4474e0 (of a vector), 0x4473c0 (the sign of the
 * shorter turn from a to b), 0x447400 (the angle between, at most pi) */
float npc_heading(const float a[3], const float b[3]);
float npc_heading_of(const float v[3]);

#endif
