/* tool.h - the tools the player holds: the controllers at player+0xc98, +0xc7c and +0xcb8 that her slot 4 0x451a60
 * runs once a frame (ROADMAP Phase 5, docs/TOOLS.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TOOL_H
#define TOOL_H
#include <stdint.h>

/* One controller and the tool object it moves */
typedef struct {
    int32_t obj;             /* the tool's slot (message 495), -1 = none */
    int on;                  /* shown: +0xc98+0x1c, +0xc7c+0xc, +0xcb8+0x24 */
} ToolCtl;

/* ctl[0]: kind 0, +0xc98 (0x48a2f0), shown while tool 1 is picked; ctl[1]: kind 1, +0xc7c (0x48aa70), tool 3;
 * ctl[2]: kind 2, +0xcb8 (0x489880), tool 2, which also needs kind 3 (+0xcb8+4, `extra`) to run */
#define TOOL_NCTL 3
typedef struct {
    ToolCtl ctl[TOOL_NCTL];
    int32_t extra;           /* kind 3's slot, -1 = none */
} Tools;

/* tool_step's result */
#define TOOL_DETACH 1        /* faded out past 0.95: +0x78 = 1 and detached (0x413b10) */
#define TOOL_PLACE 2         /* put at her hand this frame (the node matrix, 0x413b10 then 0x413a50) */

void tools_init(Tools *t);
/* message 495 [player, kind, obj] (0x454904): kind 0..3's object */
void tools_set(Tools *t, uint32_t kind, int32_t slot);
/* the tool index (+0xba8) each controller shows: 1, 3, 2 */
int tool_pick(int k);
/* controller k's frame up to the placement: clear = the tool's +0x78, shown = the tool is picked and her animation
 * lets her hold it (0x454eb0). Shown, +0x78 drops at 3 per second to 0; hidden, it climbs at 5 per second, and past
 * 0.95 the tool is detached. Kinds 0 and 1 are put at her hand while shown or fading; kind 2 always (its object's
 * +0x78 does not hide it from the frame's list) */
int tool_step(Tools *t, int k, float *clear, int shown, float dt);
/* 0x454eb0: her animation (+0xd4) is not 1029 and not 1035..1039 */
int tool_anim_holds(int32_t anim);

#endif
