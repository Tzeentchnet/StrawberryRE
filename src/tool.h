/* tool.h - the tools the player holds: the controllers at player+0xc98, +0xc7c and +0xcb8 that her slot 4 0x451a60
 * runs once a frame (ROADMAP Phase 5, docs/TOOLS.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TOOL_H
#define TOOL_H
#include <stdint.h>

#include "player.h"

/* One controller and the tool object it moves */
typedef struct {
    int32_t obj;             /* the tool's slot (message 495), -1 = none */
    int on;                  /* shown: +0xc98+0x1c, +0xc7c+0xc, +0xcb8+0x24 */
    float at[3][4];          /* the tool's axes +0x34, +0x40, +0x4c (columns 0..2) and +0xc (column 3) as its last
                              * placement left them: her hand node's world matrix, unscaled (TOOLX lines) */
    /* kinds 0 and 1, the particles of the tool in her hand (docs/TOOLS.md §2.1) */
    float fx_t;              /* +0: the time to the next ones */
    int32_t fx_i;            /* +4 in kind 0: its step in the table 0x4d21d4 (0.025, 0.035, 0.03, 0.35) */
    float fx_last[3];        /* +0x10: where the last one was made */
} ToolCtl;

/* ctl[0]: kind 0, +0xc98 (0x48a2f0), shown while tool 1 is picked; ctl[1]: kind 1, +0xc7c (0x48aa70), tool 3;
 * ctl[2]: kind 2, +0xcb8 (0x489880), tool 2, which also needs kind 3 (+0xcb8+4, `extra`) to run */
#define TOOL_NCTL 3
/* kind 2's throw, the seeds between the box and her bag (+0xcb8+0xc..+0x34; docs/TOOLS.md §2.2) */
typedef struct {
    float a[3];              /* +0xc: the box where the use found it (0x48a210), then its point on the floor */
    float b[3];              /* +0x18: the box each frame of its 5 s (0x48a230) */
    uint8_t on, back;        /* +0x28, +0x29 (0x48a0d0): the seeds fly back to her (the gauge short) */
    float t;                 /* +0x2c: the throw's time */
    float ta, tb;            /* +0x30, +0x34: the times to the next glint, to the next sparkles */
} ToolThrow;
typedef struct {
    ToolCtl ctl[TOOL_NCTL];
    int32_t extra;           /* kind 3's slot, -1 = none: the seeds (+0xcb8+4) */
    ToolThrow thr;
} Tools;

/* tool_throw's result */
#define THR_SEEDS 1          /* the seeds at her node 0x8000000 this frame (0.97 < t <= 4.37, not back) */
#define THR_HIDE 2           /* the seeds detached (t > 4.37) */
#define THR_GLINT 4          /* a glint at the seeds' first marker (0x489a70) */
#define THR_RING 8           /* the ring about a (t >= 3; 0x489b96) */
#define THR_SPARK 16         /* the two sparkles about b (0x489cd9) */

/* tool_step's result */
#define TOOL_DETACH 1        /* faded out past 0.95: +0x78 = 1 and detached (0x413b10) */
#define TOOL_PLACE 2         /* put at her hand this frame (the node matrix, 0x413b10 then 0x413a50) */
#define TOOL_SHOWN 4         /* shown this frame (kinds 0 and 1: the sparkle 0x48b5a0 at its marker) */
#define TOOL_FX 8            /* kinds 0 and 1: its timer ran out this frame (the particles, if it moved) */

void tools_init(Tools *t);
/* message 495 [player, kind, obj] (0x454904): kind 0..3's object */
void tools_set(Tools *t, uint32_t kind, int32_t slot);
/* the tool index (+0xba8) each controller shows: 1, 3, 2 */
int tool_pick(int k);
/* controller k's frame up to the placement: clear = the tool's +0x78, shown = the tool is picked and her animation
 * lets her hold it (0x454eb0). Shown, +0x78 drops at 3 per second to 0; hidden, it climbs at 5 per second, and past
 * 0.95 the tool is detached. Kinds 0 and 1 are put at her hand while shown or fading; kind 2 always (its object's
 * +0x78 does not hide it from the frame's list). Kinds 0 and 1 count their timer down while shown: kind 1 adds
 * 0.035 (0x4befcc) when it runs out, kind 0 the table's next step, or 0.05 (0x4bbd98) while she waters (water,
 * 0x483f50) */
int tool_step(Tools *t, int k, float *clear, int shown, int water, float dt);
/* 0x48a210(a) and 0x48a0d0(back): a throw starts (t and the glints' time 0; the sparkles' time goes on) */
void tool_throw_start(Tools *t, const float a[3], int back);
/* kind 2's throw in 0x489880, between its fade and its placement: t += dt; over past 5.5 s, or 1 s back. Glints
 * every 0.08 s in [1.57, 2], [2.44, 2.75] and [3, 3.4]; sparkles every 0.2 s in [0, 0.5] and [3, 4.5], with the
 * ring from 3 s. THR_* flags; 0 when no throw runs */
int tool_throw(Tools *t, float dt);
/* 0x454eb0: her animation (+0xd4) is not 1029 and not 1035..1039 */
int tool_anim_holds(int32_t anim);

/* ---- her side: 0x47dc90 from her update 0x451e10 (after the hold's countdown, before her state's frame) ---- */
typedef struct {
    int level;               /* App+0xe4 (VM.md §9.1) */
    int hud_busy;            /* 0x4590e0: the HUD's tool change +0x1c runs */
    uint8_t use, next, prev; /* Input::Pressed (0x484210) of actions 4, 9 and 10 on her table +0x3e4 */
    uint8_t vm8;             /* [0x5349b4]+8 (messages 1172/1173): the flight's gauge does not drain */
} ToolIn;

/* what tool 1's use asks of the world */
typedef struct {
    void *ctx;
    /* 0x483940(from, 0, at, dir): the Way's point nearest from (0x46ec10) at the floor's height (0x4816b0); none
     * when there is no Way, the floor is an object's (type 3), it is more than 200 from from.y + 50 + 20, or the
     * walls (0x414e10, radius 150, 300 up) touch the point 20 above it. 1 = room: at on the floor, dir the Way's
     * tangent, probe 20 above the floor. It writes in place, room or not: probe starts as from (her feet moved
     * along her walk direction), at and dir keep what the Way query and the floor left in them */
    int (*probe)(void *ctx, float probe[3], float at[3], float dir[3]);
    int (*have_plant)(void *ctx);   /* 0x46c740 finds a plant */
    /* 0x46c740 then 0x46c7c0(at, b, probe, rev), the sparkle 0x493ce0(at) and sound event 9 on the plant; nothing
     * without a plant */
    void (*plant)(void *ctx, const float at[3], const float b[3], const float probe[3], int rev);
    double (*use_len)(void *ctx);   /* 0x435bf0(29, 0): clip 29's length at its speed */
    void (*post)(void *ctx, int32_t req);   /* her controller +0x7dc, slot 4 */
    void (*sound)(void *ctx, int32_t id);   /* 0x456200(id, 0) on [0x54515c] */
    /* tool 2, the box (+0xc10; docs/TOOLS.md §8) */
    int (*box_have)(void *ctx);             /* +0xc10 set (message 333) */
    int (*box_out)(void *ctx);              /* the box attached (+0x1c != -1) */
    /* room for the box: a lock (type 150) within its radius of her (0x46d5e0, which also lights it), or nothing
     * the ray 0x416410 meets from 25 above her feet to 100 along her walk direction (back with +0x29f), 25 up */
    int (*box_room)(void *ctx);
    void (*box_take)(void *ctx);            /* the box's slot 2 (0x45f930): detached, its fall over */
    void (*box_fade)(void *ctx, float dt);  /* 3..5 s: +0x78 += dt, detached at 1 */
    /* under 2 s: put 100 ahead of her (or at a lock, tool 2 picked) on the floor, grown with u = 1 - t / 2; floor =
     * that point before the 50 up (the throw's a, 0x4836f9) */
    void (*box_grow)(void *ctx, float t, int tool2, float floor[3]);
    void (*box_end)(void *ctx);             /* at 0: attached with her axes at scale 1, and it falls (0x45fd50) */
    double (*box_len)(void *ctx);           /* 0x435bf0(32, 0): clip 32's length */
    void (*box_at)(void *ctx, float out[3]);   /* the box's +0xc */
    Tools *tools;                           /* her controllers: kind 2's throw (+0xcb8); NULL = none */
    float *ctl0_t;                          /* kind 0's timer +0xc98 (0x483f32 sets it to 0); NULL = none */
} ToolHost;

/* tool 4, the butterfly (+0xc00, message 334; docs/TOOLS.md §10) */
typedef struct {
    void *ctx;
    int (*have)(void *ctx);                 /* +0xc00 set */
    double (*len)(void *ctx, int32_t req);  /* 0x435bf0(req, 0): request req's clip length at its speed */
    void (*post)(void *ctx, int32_t req);   /* her controller +0x7dc, slot 4 */
    void (*sound)(void *ctx, int32_t id);   /* 0x456200(id, 0) */
    void (*sound_stop)(void *ctx, int32_t id);   /* 0x456240(id, 0) */
    /* 0x48017e: the butterfly plays its clip 1000 looped at speed 1 (0x435d70), her instance blends in 0.2 s
     * (0x442390), and the butterfly fades in: slot 29 (0.95, snap), slot 28 (0.5 per s), slot 29 (0.75) */
    void (*mount)(void *ctx);
    void (*leave)(void *ctx);   /* 0x48009d: slot 28 (0.5 per s), slot 29 (1): it fades out */
    void (*gone)(void *ctx);    /* 0x47ff01: detached (0x413b10) */
    void (*tex)(void *ctx);     /* 0x47fe84: its first texture entry (inst+0x124) in mode 7 at frame +0xc0c (0) */
    /* 0x49ba20(her +0xc, 100, 250, up): the take-off's (1) and the landing's (0) particles (docs/PARTICLE.md §30) */
    void (*fx)(void *ctx, int up);
} RideHost;

/* 0x47dc90 to its call of 0x483a50: on MG_02 and MG_04 (3, 8) the tool is 3 and nothing else runs. Otherwise, with
 * at least two tools, no use running (+0xbb0 <= 0) and the HUD's change over, action 10 picks the tool before hers in
 * the order 1, 3, 2, 4 that she has (+0xbe1 = 0) and action 9 the one after (+0xbe1 = 1); both restart her idle
 * count (0x47d310). Not on the Garden (14). Returns 0 on MG_02 and MG_04 (no 0x483a50) */
int tool_switch(Player *p, const ToolIn *in);
/* 0x483a50, tool 1 (the dream plant). It needs tool 1 (+0xbdd) or the Garden. With tool 1 picked, the hold +0x278
 * and the use +0xbb0 at 0, on the ground, not in a half turn and the gauge at 0.25 or more (or on the Garden), the
 * probe looks for room at her feet, then 150 behind and 150 ahead along her Way. Action 4 then starts the use: +0xbb0
 * = clip 29's length, the gauge -= 0.25, the hold at least that long (0x4541d0), request 29, sound 0x1b. Without
 * room: sound 0x66, or 0x65 when the gauge is short. While the use runs, request 29 each frame; 0.3 s in, the plant
 * goes 100 to the side of the Way's point (x - 100 dir.z, y + 2, z + 100 dir.x), turned by -dir */
void tool_use(Player *p, const ToolHost *h, const ToolIn *in, float dt);
/* 0x483180, tool 2 (the StrawberryBox). Action 4 with tool 2 picked, the gauge at 0.25 or more, the hold +0x278 and
 * the box's time +0xbd8 at 0, on the ground, not in a half turn: with room (box_room), the gauge -= 0.25, +0xbd8 =
 * 5, +0xbb0 = 0, request 32 and the hold at least clip 32's length; without, sound 0x66. With the gauge short, sound
 * 0x65 and the box comes back (box_take). While +0xbd8 runs (counted down by dt): from 5 to 2 s the box out before
 * fades (box_fade), under 2 it grows ahead of her (box_grow), at 0 it is left there and falls (box_end) */
void tool_box(Player *p, const ToolHost *h, const ToolIn *in, float dt);

/* 0x47fd30, tool 4 (the butterfly), from 0x47dc90 after tool 3's use. With tool 4 picked: on the ground she may take
 * off again (+0xc09). Action 4 with the gauge x 6 above 1 (else sound 0x65), no ride, +0xc09, no half turn and no hold:
 * the take-off, +0xbfc = 1, request 33, the hold +0x278, the jumper's +0x280 and +0xc04 its clip's length, sound 2 and
 * its particles (fx). At its end (state 2) the butterfly comes (mount), she hovers (0x44cb40, 0x44d080) and flies on as
 * long as +0xc04 = the gauge x 6, the gauge draining at 1/6 per s (not while [0x5349b4]+8 or the hold): request 46,
 * sound 1. Action 4 cuts it to a quarter of clip 34; below that the countdown runs (+0xc08), and at 0 the landing
 * (state 3): its particles (fx), request 34 for its length, the butterfly fades out (leave), sound 1 stopped, sound 3.
 * At the landing's end the butterfly is detached and she drops from where she is (0x44cb40, 0x44d030(0)) */
void tool_ride(Player *p, const RideHost *h, const ToolIn *in, float dt);

#endif
