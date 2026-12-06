/* menu.h - the menus of Strawberry.exe (ROADMAP Phase 5, docs/MENU.md): the menu manager App+0xb4 (0x44d2e0, 44 page
 * objects), the base page (vtable 0x4bd240: the input 0x44ddc0, the item list 0x44df50, up/down/left/right/confirm/back
 * 0x44e7f0 .. 0x44ea60), the panel 0x44eba0 with its clocks 0x44eb20, and the pages ported so far: 0x00 ("press a
 * key", list only), 0x02 (the main menu: panel 1,1,1 and the list) and 0x24 (the language page 0x476ba0). The quads
 * go into the frame's 2D list (src/text.c) in the original's order, from the common bank ([0x50ba1c]) and the level's
 * bank ([0x50ba24], StrawData\LvlMenu\LvlMenu.rck).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MENU_H
#define MENU_H
#include <stdint.h>
#include "text.h"

#define MENU_PAGES 44
#define MENU_MAX_ITEMS 16

typedef struct {
    uint32_t str;     /* +0: the common string 0x0002nnnn */
    uint32_t flags;   /* +4: MENU.md §4 */
    int32_t action;   /* +8: what confirm returns */
    int32_t value;    /* +0xc: a slider's 0..100, a toggle's 0/1 */
} MenuItem;

typedef struct {
    int id;            /* vtable +0x18 */
    int ported;        /* 0: not ported, not drawn */
    int32_t cursor;    /* +4 */
    uint8_t input;     /* +8: the input is read */
    int32_t action;    /* +0xc: the action of this frame */
    float arrow_t;     /* +0x10: a slider's or toggle's arrow lit for 0.1 s */
    uint8_t arrow_dir; /* +0x14: 1 the left arrow, 0 the right one */
    int32_t i18;       /* +0x18: page 0x24's flag; page 2's clock (a float there) */
    float f18;
    uint8_t b1c;       /* +0x1c: page 2's "confirmed once"; page 0x24's "chosen" (an int there) */
    MenuItem item[MENU_MAX_ITEMS];
    int nitem;
} MenuPage;

typedef struct {
    MenuPage page[MENU_PAGES];
    int cur;           /* +0xb0: the current page's id, -1 none */
    int prev;          /* +0xb8: the previous page's id, -1 none */
    int lang;          /* App+0x18c: 0 fra, 1 eng, 2 dan, 3 nor (the panel's logo) */
    /* the globals of the menu code */
    float dt;          /* [0x4cb994]: the dt of the last update (0x44ddc0 sets it; 0x44eb20 adds it the next frame) */
    float pulse;       /* [0x5349d8]: the selected item's pulse, 0 .. 0.5 s */
    float clock_a;     /* [0x5349dc]: the panel's clock (its pictures bob by cos) */
    float clock_b;     /* [0x5349e0] */
    int32_t state;     /* [0x5349e4]: the panel's state; 0, as only 0x44eb20(5) runs (MENU.md §6) */
    int32_t spark[20]; /* [0x4cba40]: the panel's twenty sparkles' counters */
    /* App's four screen fades App+0x100 (0x14 bytes each: 0x44d170 clears, 0x44d180 starts, 0x44d1c0 draws) */
    struct { float t, dur; uint32_t rgb, alpha; uint8_t dir; } fade[4];
    /* --menu-sync: the original's values as drawn at its shot, applied at the next frame */
    int sync;
    float sync_a, sync_pulse;
    int32_t sync_spark[20];
} Menu;

/* the input of a frame: Input::Pressed (0x484210) codes as bits: 0 left, 1 right, 2 up, 3 down, 6 confirm, 7 back */
#define MENU_KEY(code) (1u << (code))

void menu_init(Menu *m, int lang);
void menu_goto(Menu *m, int id);   /* 0x44dca0 Menu::GoToPage: the page's enter (vtable +0x50) */
/* App::StateMachine (0x408000) before the menu: does this page draw the 640 x 480 backdrop (common image 118)? */
int menu_backdrop(const Menu *m);
/* LoadLevel 0x4068d6: the fades cleared, then 0x401e20(1, colour): the first free one fades in from colour over 1 s */
void menu_level_fade(Menu *m, uint32_t colour);
/* 0x40806e: the four fades' 0x44d1c0 with dt 0, as App::StateMachine draws them while a menu runs */
void menu_draw_fades(Menu *m, TextList *l, float dt);
void menu_draw_backdrop(TextList *l, const TextBank *b);
/* 0x44dc80: the current page's update (its clocks, the input, its draw) for one frame of dt; returns its action */
int32_t menu_frame(Menu *m, TextList *l, TextFont *f, const TextBank *common, const TextBank *level, float dt,
                   uint32_t keys);

#endif
