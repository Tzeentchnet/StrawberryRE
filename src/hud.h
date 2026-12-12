/* hud.h - the in-level HUD of Strawberry.exe (ROADMAP Phase 5, docs/HUD.md): the object [0x54519c] (ctor 0x457ae0)
 * whose 0x458da0 Game::Frame (0x402d10) calls before the voice lines and the text box. Ported: the outfit icon
 * 0x457f70, the collection panel 0x458000 (its frames, the three sprites that turn about (60, 145) and the count
 * "x N" in the common font) and, on the story levels, the tool's change 0x4590f0 (started by message 368 through
 * 0x459070), the tools' gauge 0x458540 and the tool wheel 0x458290 / 0x458e90, and at difficulty 0 the KeyFinder
 * 0x459250 (its state from src/view.c's keyfinder_tick). The quads go into the frame's 2D list
 * (src/text.c) in the original's order, with its clipping and blends.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef HUD_H
#define HUD_H
#include <stdint.h>
#include "text.h"

typedef struct {
    float spin;        /* [0x5451a4]: the panel's clock; its sprites turn once in 2 s (0x458000) */
    float spin2;       /* [0x5451b0]: the gauge's (0x458540) */
    float fill;        /* [0x5451a8]: the gauge as drawn, 0..1, following the player's +0xbac at 1 a second */
    float fill_t;      /* [0x5451ac]: the seconds it moved since its last sparkle (0x490ce0, not ported) */
    uint8_t turn;      /* [0x4ce300]: the way the wheel turns at a change, 1 at start */
    int32_t state;     /* +0x1c: the tool's change, 0 none, 1..4 (0x4590f0) */
    float state_t;     /* +0x20 */
    int32_t slot;      /* +0x24: the wheel's slot of her tool (tool 1, 3, 2, 4 -> slot 0, 1, 2, 3) */
    float wheel_t;     /* +0x28: the seconds since the wheel's last change; it turns for 0.2 s; 10 from the ctor */
    float slide;       /* +0x2c: the gauge and the wheel move left and down by it (0..1) */
    float alpha;       /* +0x30 */
    float scale;       /* +0x34 */
    /* the values the frame draws with: the clocks before their "+= dt" (0x458000, 0x458540, 0x458290) */
    float spin_d, spin2_d, wheel_d;
    uint8_t vm8;       /* the VM's +8: message 1172 sets it, 1173 clears it (0x44adf3, 0x44ae00) */
    uint8_t vm10;      /* the VM's +0x10: 1150 sets it, 1151 clears it (0x44aaea, 0x44aadd) */
    /* the mini-games' ring 0x4908b0 (docs/MINIGAME.md §2): +0 its alpha (the boost's, the ride sets it), +4 its
     * period 5 s (0x490890), +0xc its clock, +0x10 / +0x14 its centre (her feet on the screen) */
    float ring_a, ring_p, ring_t, ring_x, ring_y;
    float ring_d;      /* the clock the frame draws with */
    /* the KeyFinder 0x459250 (difficulty 0, §7): +0x38 its state (0 on, 2 off; 0x459230 starts it at 2; 1, a fade by
     * +0x40, is set by nothing), +0x3c the blink's clock, +0x44 / +0x48 the arrow's direction on the screen, +0x4c the
     * lit arrow (0..2). keyfinder_tick (src/view.c) runs it; the frame draws with: */
    int32_t kf_state, kf_blink;
    float kf_t, kf_fade, kf_x, kf_y;
    uint8_t kf_draw;   /* the call went past its state test (not 2 at its dispatch) */
    uint8_t kf_close;  /* the key nearer than 1000: no dot */
    float kf_a;        /* the alpha by the distance, 0..1 */
    int32_t kf_angle;  /* 512 a turn */
} Hud;

/* what the HUD reads of the game */
typedef struct {
    int level;              /* the level index App+0x3f0 (docs/VM.md §9.1): 14 Garden, 15..17 the menu */
    int outfit;             /* the player's +0xba4: -1 (her own) .. 4 */
    int32_t count;          /* [0x5593e0]: the collectibles (type 20) taken in the level; on Garden App+0xc0's +4 */
    int32_t tool;           /* her +0xba8 */
    const uint8_t *owned;   /* her +0xbdc..+0xbe0, NULL = none */
    uint8_t be1;            /* her +0xbe1 */
    float *gauge;           /* her +0xbac; the change's third step adds 1 (at most 1) */
    float mg_time;          /* her +0xb84: the mini-game's time (0x458b30) */
    float game_clock;       /* [0x50d174]+0x20: the timer's blink */
    /* the ride's own 2D (0x47f9b0, 0x4598f0), drawn by her frame before the HUD's: */
    uint8_t ride;           /* her frame ran the ride this tick */
    float ride_dist, ride_len;   /* the distance along the trajectory, +0xb88 */
} HudIn;

void hud_init(Hud *h);
/* the KeyFinder's draw 0x45958e..: three turned arrows (entry 70) and a dot (entry 71) */
void hud_keyfinder_draw(const Hud *h, TextList *l, const TextBank *b);
/* the 512-step cosine table 0x5cc814 (0x4895f0), also read by the menus' panel (src/menu.c) */
const float *hud_cos_table(void);
/* and its sine table 0x5cb804 */
const float *hud_sin_table(void);
/* 0x457c10(x, y, sprite, sx, sy, colour, flag, 0): an entry of the sprite table 0x4cdc98 centred on (x, y), its size
 * the source's times (sx, sy), through 0x421ed0; also page 0x20's characters (21..27) */
void hud_sprite(TextList *l, const TextBank *b, float x, float y, int sprite, float sx, float sy, uint32_t colour,
                int flag);
/* the sprite table's entry: its common image and x0, y0, x1, y1 in texels; 0 = not in the table */
int hud_sprite_rect(int sprite, int *img, int r[4]);
/* 0x457b50(x, y, sprite, sx, sy, colour, flag): the same entry with its top left corner at (x, y), its size rounded
 * (fistp), through 0x421a20; menu page 0x27's picture (20) */
void hud_sprite_at(TextList *l, const TextBank *b, int x, int y, int sprite, float sx, float sy, uint32_t colour, int flag);
/* the VM's messages 1150, 1151, 1172 and 1173; 1 when it was one of them */
int hud_msg(Hud *h, uint32_t id);
/* 0x459070, from message 368: she was given tool (1..4) */
void hud_tool_given(Hud *h, int32_t tool);
/* 0x402d10: the HUD runs while neither of the VM's flags is set (and capture mode is off) */
int hud_shown(const Hud *h);
/* 0x458da0's state for one frame of dt: the clocks, the change, the gauge's fill, the wheel's turn */
void hud_tick(Hud *h, const HudIn *in, float dt);
/* the ride's progress bar 0x47f9b0 and, at time 0, 0x4598f0's text; her frame draws them before the HUD */
void hud_ride_draw(TextList *l, TextFont *f, const TextBank *b, const HudIn *in);
/* type 330's choice 0x45de60 at height y (blink, right: +0x191, +0x190; pic the level image of message 397) and its
 * black quad 0x45e260 (alpha < 0: none) */
void hud_fork_draw(TextList *l, TextFont *f, const TextBank *b, const TextBank *lb, float y, int blink, int right,
                   uint32_t pic, int overlay, float alpha);
/* 0x458da0's quads, from the state hud_tick left */
void hud_draw(const Hud *h, TextList *l, TextFont *f, const TextBank *b, const HudIn *in);

#endif
