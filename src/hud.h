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

/* the dashboard's particles [0x559e6c] (docs/HUD.md §8): 20 slots of 0x34 bytes, 0x472d30 takes the first free one
 * (+0 = 0, +4 = 0, +0x10 = its group), 0x472d80(group) runs a group's: +4 += the frame's dt, past +8 the slot is free,
 * else its callback +0xc draws it */
enum { DASH_NONE, DASH_SPARK, DASH_SEED, DASH_ENERGY, DASH_SEED_TRAIL, DASH_ENERGY_TRAIL, DASH_MENU };
typedef struct {
    uint8_t used;      /* +0 clear */
    uint8_t drawn;     /* its callback ran in its group's last pass */
    uint8_t flag;      /* +0x20 of a sparkle: the fill fell */
    int kind;          /* +0xc: 0x490be0, 0x494230, 0x494410, 0x4945a0, 0x4946a0 */
    int group;         /* +0x10 */
    float t, life;     /* +4, +8 */
    float x, y, dx, dy;   /* +0x14, +0x18 (a sparkle's are ints), +0x1c, +0x20 (a sparkle's +0x1c is its angle) */
    int32_t ix, iy, ang;  /* a sparkle's +0x14, +0x18, +0x1c */
    int32_t a, b;      /* +0x24, +0x28: a trail's angle and its turn */
    float k, w;        /* +0x2c, +0x30; a menu particle's +0x14 (its largest scale) and +0x24 (its speed) */
} DashPart;

typedef struct {
    float spin;        /* [0x5451a4]: the panel's clock; its sprites turn once in 2 s (0x458000) */
    float spin2;       /* [0x5451b0]: the gauge's (0x458540) */
    float fill;        /* [0x5451a8]: the gauge as drawn, 0..1, following the player's +0xbac at 1 a second */
    float fill_t;      /* [0x5451ac]: the seconds it moved since its last sparkle (0x490ce0) */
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
    DashPart dash[20];
    int32_t ndash;     /* +0x410 */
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
    const TextBank *lbank;  /* the level's bank [0x50ba24]: the menus' particles draw from it */
} HudIn;

void hud_init(Hud *h);
/* 0x4941c0(x, y, dist, tx, ty, d0): a seed's flight from (x, y) to (tx, ty) in 0.3 s, its size (dist - d0) x 0.0005;
 * 0x494190(x, y, dist) is (x, y, dist, 70, 150, 0). 0x4943a0(x, y, dist): an energy pickup's, to (520, 60). The
 * points in 640 x 480 */
void hud_dash_seed(Hud *h, float x, float y, float dist, float tx, float ty, float d0);
void hud_dash_energy(Hud *h, float x, float y, float dist);
/* 0x472e10(group): the group's slots freed (-1: all of them), the count +0x410 left as it is */
void hud_dash_clear(Hud *h, int group);
/* 0x49b710(x, y), the menus' particles (pages 0x25 and 0x1f): ten slots of group 0 that float right from (x, y),
 * 0.3 s apart, for 1000 s (docs/HUD.md §8.1) */
void hud_dash_menu(Hud *h, float x, float y);
/* 0x472d80(group) from a menu page's draw (0x474150, 0x477d30): the group run with dt and the slots that ran drawn */
void hud_dash_page(Hud *h, TextList *l, const TextBank *cb, const TextBank *lb, int group, float dt);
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
/* 0x45f650: MG_02's two counts, n[0] the icons left, n[1] the traps (src/town.c's TownGame.hud) */
void hud_town_draw(TextList *l, TextFont *f, const TextBank *b, uint32_t alpha, const int32_t n[2],
                   const float size[2], const uint32_t col[2]);
/* 0x46ba40: MG_04's count, the dreams left (src/dreamtank.c's DreamTank.hud) */
int hud_tank_layout(TextFont *f, const TextBank *b, int32_t left, float size, uint16_t s[16], float xy[4]);
void hud_tank_draw(TextList *l, TextFont *f, const TextBank *b, uint32_t alpha, int32_t left, float size, uint32_t col);
/* 0x459750(price, pulse): a stand's price (type 340, src/view.c t340_tick), "Seeds needed: N" at the top right */
void hud_price_draw(TextList *l, TextFont *f, const TextBank *b, int32_t price, float pulse);
/* type 330's choice 0x45de60 at height y (blink, right: +0x191, +0x190; pic the level image of message 397) and its
 * black quad 0x45e260 (alpha < 0: none) */
void hud_fork_draw(TextList *l, TextFont *f, const TextBank *b, const TextBank *lb, float y, int blink, int right,
                   uint32_t pic, int overlay, float alpha);
/* 0x458da0's quads, from the state hud_tick left */
void hud_draw(const Hud *h, TextList *l, TextFont *f, const TextBank *b, const HudIn *in);

#endif
