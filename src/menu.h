/* menu.h - the menus of Strawberry.exe (ROADMAP Phase 5, docs/MENU.md): the menu manager App+0xb4 (0x44d2e0, 44 page
 * objects), the base page (vtable 0x4bd240: the input 0x44ddc0, the item list 0x44df50, up/down/left/right/confirm/back
 * 0x44e7f0 .. 0x44ea60), the panel 0x44eba0 with its clocks 0x44eb20, the second base (vtable 0x4beb14: its update
 * 0x4733f0 and list 0x473610) with its frame 0x559e98 (0x481720 .. 0x482010), App::StateMachine's reaction to the
 * pages' actions (0x409184), and the pages ported so far: 0x00 ("press a key", list only), 0x01 ("press a key" and its
 * intro 0x4753f0), 0x02 (the main menu), 0x1a (pause), 0x1d (the options), 0x1e ("are you sure?"), 0x24 (the
 * language page 0x476ba0), the save pages 3..0x19, the level's end 0x4079f0 with App::NextLevel 0x407c70 and its
 * pages 0x21 (the seeds), 0x2b (the Garden?) and 0x20 (the character), App's four screen fades App+0x100 (LoadLevel's,
 * the scripts' 1080..1085), page 0x1f (the end of the game: the slideshow 0x478610 and the credits 0x471260). The pause in a game (App::Frame 0x403fd1) and the key sequences are src/view.c's. The quads go into the frame's 2D list (src/text.c) in the original's order, from the common
 * bank ([0x50ba1c]) and the level's bank ([0x50ba24], StrawData\LvlMenu\LvlMenu.rck).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MENU_H
#define MENU_H
#include <stdint.h>
#include <wchar.h>
#include "save.h"
#include "text.h"
#include "hud.h"

#define MENU_PAGES 46           /* the original's 44, then ours: 0x2c the graphics, 0x2d the controls (MENU.md 11) */
#define MENU_MAX_ITEMS 16

typedef struct {
    uint32_t str;     /* +0: the common string 0x0002nnnn */
    uint32_t flags;   /* +4: MENU.md §4 */
    int32_t action;   /* +8: what confirm returns */
    int32_t value;    /* +0xc: a slider's 0..100, a toggle's 0/1 */
} MenuItem;

/* one of App's four screen fades App+0x100, or a page's own (pause +0x38): 0x44d170 clears, 0x44d180 starts, 0x44d1c0
 * draws */
typedef struct { float t, dur; uint32_t rgb, alpha; uint8_t dir; } MenuFade;

/* the frame 0x559e98 the second base's pages share (0x473300 builds it: 0x481730, then at (320, 300)) */
typedef struct {
    int32_t x, y;          /* +0x00 */
    int32_t tx, ty;        /* +0x08: where a move goes (0x481ce0, never used here) */
    int32_t sx, sy;        /* +0x10: where it came from */
    int32_t wkind;         /* +0x18: the width, 0x481e20: 0 172, 1 300, 2 600 */
    int32_t style;         /* +0x1c: 1 the two ends only; 2 and 3 a middle too (never for 0x559e98) */
    uint32_t colour;       /* +0x20: the middle's colour */
    int32_t hstate;        /* +0x38: 0 closed, 1 opening, 2 open, 3 closing */
    int32_t anchor;        /* +0x3c: y is its 0 top, 1 bottom, 2 middle */
    int32_t htarget, h;    /* +0x40, +0x44: the height it opens to, its height now */
    float ht, hdur;        /* +0x48, +0x4c */
    int32_t mstate;        /* +0x50: 1 moving */
    float mt, mdur;        /* +0x54, +0x58 */
    int32_t fstate, farg;  /* +0x5c: 0 hidden, 1 fading in, 2 shown, 3 fading out; +0x60 */
    float ft, fdur;        /* +0x64, +0x68 */
} MenuFrame;

typedef struct {
    int id;            /* vtable +0x18 */
    int ported;        /* 0: not ported, not drawn */
    int32_t cursor;    /* +4 */
    uint8_t input;     /* +8: the input is read */
    int32_t action;    /* +0xc: the action of this frame */
    float arrow_t;     /* +0x10: a slider's or toggle's arrow lit for 0.1 s */
    uint8_t arrow_dir; /* +0x14: 1 the left arrow, 0 the right one */
    int32_t i18;       /* +0x18: page 0x24's flag */
    float f18;         /* +0x18: page 2's clock */
    uint8_t b1c;       /* page 2's "confirmed once" (+0x1c), page 1's (+0x20); page 0x24's "chosen" (+0x1c) */
    /* page 1: +0x18 the intro's state, +0x1c its clock. The second base: +0x20 its state, +0x18 its clock. Page 0x23:
     * +0x18 the time left (5 s on entry); page 0x27: +0x18 the time shown */
    int32_t st;
    float t;
    /* the second base: +0x1c the action it waits to return, +0x24 close the frame, +0x25 fade it out too, +0x28 a
     * line's height */
    int32_t act2;
    uint8_t close, fadeout;
    float lh;
    /* page 0x1d: +0x3c the page it came from, +0x2c keep the volumes, +0x30/+0x34 the volumes on entry */
    int32_t from;
    uint8_t keep;
    int32_t vol_in[2];
    /* page 0x1a: +0x2c its state, +0x30 its clock, +0x34 its flash on, +0x4c, +0x38 its white fade */
    int32_t pst;
    float pt;
    uint8_t pflash, p4c;
    MenuFade pfade;
    /* pages 3 and 4, the slot grid (0x478900, 0x478a00): four slots of 0x70 bytes from +0x18, each a byte "free"
     * (+0x18 + 0x70 i: level 0 and difficulty 0) and its own frame (+0x1c + 0x70 i, 0x481720); +0x1d8 the state,
     * +0x1dc its clock, +0x1e0 the action it returns once the slots have gone */
    uint8_t slot_free[SAVE_SLOTS];
    MenuFrame slot[SAVE_SLOTS];
    int32_t gst;
    float gt;
    int32_t gact;
    /* page 0x21, the seeds of the level (enter 0x477ae0): +0x18 the count's clock, +0x1c the pulse's (1000 on entry),
     * +0x20 the level's seeds still to count, +0x24 the total shown, +0x28 the level's name, +0x2c the count's
     * steps, +0x30 the big seed's scale, +0x34 / +0x38 the last burst's time and the sound's step (the sound), +0x3c
     * fast (confirm held) */
    float tk, tp;
    int32_t left, total;
    uint32_t name;    /* also page 0x20's +0x70 */
    int32_t ticks;
    float blast;       /* +0x34: the last burst's time ([0x50d174]+0x20) */
    int32_t bstep;     /* +0x38: the burst sound's step, 0x20 + step */
    float scale, fast;
    /* page 0x20, the character (enter 0x475f90): six of 12 bytes from +0x18 (the name, the HUD sprite 21..26, open),
     * +0x60 the slide (1 to the left one, 2 to the right one), +0x64 the one shown, +0x6c the slide's offset */
    struct { uint32_t str; int32_t sprite; uint8_t open; } ch[6];
    int32_t slide, chr, off;
    float slide_left;  /* the port's: what the slide's last step lost in its rounding (docs/FRAME_RATE.md) */
    /* page 0x2b: +0x18 the answer, returned once the panel has slid out */
    int32_t ans;
    /* page 0x1f, the end of the game (enter 0x4785b0): +0x1c 1 holding a picture, 0 cross-fading to the next, +0x20
     * the flying picture's clock, +0x24 the slideshow's, +0x28 the seconds (a debug line's), +0x30 the next picture's
     * alpha, +0x34 the next picture, +0x38 the one shown (the level bank's 0x0b..0x20, as 0x0101000b..) */
    int32_t hold;
    float fly, show, secs;
    int32_t alpha, pic_next, pic;
    /* page 0x26, the level select (enter 0x474910): +0x18 the left/right arrow lit (1 the right one), +0x19 the
     * up/down arrow lit (1 the upper one), +0x1c / +0x20 their clocks, +0x24 the progress's difficulty, +0x28 its
     * level, +0x2c the difficulty chosen, +0x30 the highest it may be (0x474970) */
    uint8_t lr, ud;
    float t_ud, t_lr;
    int32_t sdiff, slevel, schosen, smax;
    /* page 0x29, a recipe (enter 0x476f20): +0x18 0 the warning, 1 the recipe; +0x1c its page, +0x20 the recipe,
     * +0x24 the arrows' clock, +0x28 the arrow lit (1 the right one), +0x2c the last page */
    int32_t rst, rpage, recipe, rlast;
    float rt;
    uint8_t rdir;
    /* page 0x25, the music (enter 0x4740b0): +0x18 the arrows' clock, +0x1c the pictures' (back to 0 past 10 s),
     * +0x20 a clock nothing reads, +0x24 the arrow lit (1 the upper one), +0x25 the music open, +0x26 one played */
    float mt, mpic, m20;
    uint8_t mdir, mopen, mplay;
    MenuItem item[MENU_MAX_ITEMS];
    int nitem;
} MenuPage;

/* the settings pages 0x2c and 0x2d (ours): what they show, and what the player changed; the view fills it and does the
 * work (src/view.c). changed: MENU_SET_* bits, cleared by the view */
enum { MENU_SET_GRAPHICS = 1, MENU_SET_DEFAULTS = 2, MENU_SET_VOLUMES = 4, MENU_SET_HUD = 8 };
#define MENU_HUD_SIZES 4       /* 75, 100, 125, 150 % */
#define MENU_HUD_PERCENT(i) (75 + 25 * (i))
#define MENU_SET_ROWS 10       /* src/controls.h's rows: the four directions first */
#define MENU_SET_DIRS 4
typedef struct {
    struct { int w, h; } res[64];
    int nres, cur_res;         /* the render size: cur_res of the nres it may be */
    int full, vsync;
    int msaa, nmsaa;           /* 1 << msaa samples; nmsaa the steps the device has */
    int layout, hud;           /* TEXT_WIDE .. TEXT_STRETCH; the HUD's size, MENU_HUD_PERCENT */
    int changed;
    wchar_t cell[MENU_SET_ROWS][2][24];   /* a row's key and its button, as text */
    int has_pad;
    int wait, wait_row;        /* 1 a key, 2 a button is waited for, for this row; the view takes it and clears it */
} MenuSettings;

/* what App::StateMachine asks of the App after an action (0x409184) */
enum {
    MENU_REQ_NONE,
    MENU_REQ_LEVEL,    /* App::RequestLevel (0x407910): fade, level, mode, page */
    MENU_REQ_RESUME,   /* 0x401d60(1): back to the game */
    MENU_REQ_QUIT,     /* 0x407dd0: the game ends */
    MENU_REQ_PAGE,     /* a page that is not ported: printed, the menu goes to .page instead */
    MENU_REQ_GAME,     /* page 0x20's confirm (0x408172): 0x401d60(1), App+4 = 0 and App+0x17c = 5, the frames before
                        * the character is put on (App::Frame 0x403228) */
    MENU_REQ_MENU,     /* the level's end opened a page: 0x401d60(0), App+0 = 0 (App::StateMachine runs it) */
    MENU_REQ_VIDEO,    /* page 0x2a's Trailer (0x40861d): App+0xf4 = .level (Videos\10.avi, 20 in French), 0x401d60(2),
                        * then page 0x2a's enter again (0x402150) at the video's end: menu_reenter */
};
typedef struct {
    int kind;
    float fade;
    int level, mode, page;
} MenuReq;

typedef struct {
    MenuPage page[MENU_PAGES];
    int cur;           /* +0xb0: the current page's id, -1 none */
    int prev;          /* +0xb8: the previous page's id, -1 none */
    int lang;          /* App+0x18c: 0 fra, 1 eng, 2 dan, 3 nor (the panel's logo) */
    int level;         /* App+0xe4 / [0x534cf0]+0x3f0: 15 the boot's LvlMenu, 16 the front end's, < 15 a game level */
    int back;          /* App+0xe0: the page the options go back to */
    int32_t vol[2];    /* [0x4d5468], [0x4d546c]: the sound effects' and the music's volume */
    /* the globals of the menu code */
    float dt;          /* [0x4cb994]: the dt of the last update (0x44ddc0 sets it; 0x44eb20 adds it the next frame) */
    float pulse;       /* [0x5349d8]: the selected item's pulse, 0 .. 0.5 s */
    float clock_a;     /* [0x5349dc]: the panel's clock (its pictures bob by cos) */
    float clock_b;     /* [0x5349e0] */
    int32_t state;     /* [0x5349e4]: the panel's state; 0, as only 0x44eb20(5) runs (MENU.md §6) */
    int32_t spark[20]; /* [0x4cba40]: the panel's twenty sparkles' counters */
    float spark_wait;  /* the port's: the time before their next step, 1/60 s apart at least (docs/FRAME_RATE.md) */
    MenuFrame frame;   /* 0x559e98 */
    MenuFade fade[4];  /* App+0x100 */
    /* the progress and the save object (save.h): App+0xc0 and App+0xc4 ([0x559e54]); game.sav's path */
    SaveProgress game;
    SaveFile save;
    const wchar_t *save_path;
    int difficulty;    /* [0x534cf0]+0x3f4: the progress's +8 when a slot is loaded (0x4084db), 0 for a new game */
    int wait;          /* App+0xd4: the frames pages 0xc, 0xd and 0xf wait before the file is read or written (0) */
    int save_slot;     /* App+0xd8: the slot page 4 asked to write over (page 0x18) */
    int garden_from;   /* App+0xe8: the level the Garden was entered from (the save pages after the Garden) */
    int32_t taken;     /* [0x5593e0]: the seeds taken in the level, page 0x21's count (the view sets it) */
    uint32_t held;     /* the codes down this frame (0x4841d0), as MENU_KEY bits: page 0x21's fast count */
    uint32_t keys;     /* the codes pressed this frame (menu_frame's): App::StateMachine's own Input::Pressed(0xb) on
                        * pages 0x1b and 0x1c */
    int pad_from;      /* App+0xdc: the page page 0x1b goes back to, -1 the game (App::Frame 0x404079; the PC's pad
                        * never goes, so it stays -1) */
    uint8_t from_select;   /* App+0xec: the level was asked from the level select (RequestLevel 0x4079c8); its end
                            * goes back there */
    float scroll;      /* [0x559e4c]: the credits' scroll (0x471260), 25 units a second */
    uint8_t scroll_done;   /* [0x559e50]: the credits have all gone past the top */
    /* --menu-sync: the original's values as drawn at its shot, applied at the next frame (bit 0 the clock and the
     * sparkles, applied by the panel; bit 1 the pulse, by the update; bit 2 page 1's state, by its draw) */
    int sync;
    float sync_a, sync_pulse, sync_dt;
    int32_t sync_st;   /* bit 2: page 1's intro state (+0x18) and clock (+0x1c), as drawn; bit 3: page 0x25's +0x18
                        * (a float's bits) and +0x1c */
    int sync_page;
    float sync_t;
    int32_t sync_spark[20];
    Hud *hud;          /* the dashboard's particles [0x559e6c], shared with the HUD (src/hud.c): pages 0x1f, 0x21 and
                        * 0x25 clear, start and run them; the view sets it, NULL leaves them out */
    int side;          /* ours: the units a wide screen shows on each side of the 640 (text_side) */
    MenuSettings *set;  /* the settings pages' (menu_settings), NULL: the original's options alone */
} Menu;

/* the input of a frame: Input::Pressed (0x484210) codes as bits: 0 left, 1 right, 2 up, 3 down, 6 confirm, 7 back */
#define MENU_KEY(code) (1u << (code))

void menu_init(Menu *m, int lang, int level);
/* what outlives a level, given back to a new level's menu: the volumes (NULL: the defaults), the progress App+0xc0,
 * the save object App+0xc4, App+0xe8, the difficulty [0x534cf0]+0x3f4 and game.sav's path */
void menu_keep(Menu *m, const int32_t vol[2], const SaveProgress *game, const SaveFile *save, int garden_from,
               int difficulty, const wchar_t *save_path);
/* after menu_init: page 0x1d also leads to the settings pages 0x2c and 0x2d */
void menu_settings(Menu *m, MenuSettings *s);
void menu_goto(Menu *m, int id);   /* 0x44dca0 Menu::GoToPage: the page's enter (vtable +0x50) */
/* Esc on the current page (ours), as the MENU_KEY bits to press: Continue on the pause page 0x1a, Quit (page 0x1e's
 * question) on the main menu 0x02, else back, which the pages that have no back ignore */
uint32_t menu_escape(Menu *m);
void menu_clear(Menu *m);          /* 0x44dc50 (LoadLevel 0x406760): no current page */
void menu_reenter(Menu *m);        /* the current page's enter again (vtable +0x50), the page unchanged: the trailer's
                                    * end (0x402150) */
/* App::StateMachine before the menu: does this page draw the 640 x 480 backdrop (common image 118)? */
int menu_backdrop(const Menu *m);
/* LoadLevel 0x4068d6: the fades cleared, then 0x401e20(1, colour): the first free one fades in from colour over 1 s */
void menu_level_fade(Menu *m, uint32_t colour);
/* 0x40806e: the four fades' 0x44d1c0 with dt 0, as App::StateMachine draws them while a menu runs */
void menu_draw_fades(Menu *m, TextList *l, float dt);
void menu_draw_backdrop(TextList *l, const TextBank *b);
/* 0x401e20 / 0x401e70: the first of the four fades not running (0x44d290: time > 0) fades in from colour (dir 0) or
 * out to it (dir 1) over len seconds; nothing when all four run. The scripts' 1080 / 1081 (black) and 1083 / 1084
 * (white), n / 100 s (0x44ae33 .. 0x44ae94) */
void menu_fade_in(Menu *m, float len, uint32_t colour);
void menu_fade_out(Menu *m, float len, uint32_t colour);
/* the four fades' clocks as 0x44d1c0 moves them, without the draw (--view's --time, before the first frame) */
void menu_fades_advance(Menu *m, float dt);
/* 0x401ee0(colour): a 640 x 480 quad of the white texture in colour | 0xfe000000, flag 0x107; the scripts' 1082
 * (black, 0x401ec0) and 1085 (white, 0x401ed0), and App::Frame's screen while a level change is pending */
void menu_draw_screen(TextList *l, uint32_t colour);
/* 0x44dc80: the current page's update (its clocks, the input, its draw) for one frame of dt; returns its action */
int32_t menu_frame(Menu *m, TextList *l, TextFont *f, const TextBank *common, const TextBank *level, float dt,
                   uint32_t keys);
/* App::StateMachine's switch 0x409184 on the current page and its action: a new page (done here), or a request for
 * the App */
MenuReq menu_action(Menu *m, int32_t action);
int menu_ported(int id);
/* page 0x29's vtable +0x54 (0x44fbe0): the recipe i it shows (App::StateMachine after page 0x28's action 0xa + i) */
void menu_recipe(Menu *m, int i);
/* App+0x190 bit 8 for the current page (the byte table 0x409158): the world stands while it runs */
int menu_stops_world(const Menu *m);
/* the menu code's globals, which outlive a level: the last dt [0x4cb994], the pulse, the panel's clocks, state and
 * sparkles */
void menu_keep_globals(Menu *m, const Menu *from);
/* the end of a level, 0x4079f0 (message 1076, the cheat 0x404120): nothing while a request is pending (App+0x158);
 * MG_01, MG_03, MG_05 and MG_06 again when the player's +0xb84 (mg_time, message 349) is at most 0; else the progress
 * takes the next level (Level_08: the difficulty up, at most 4, and Level_01 again) and the difficulty, and page 0x21
 * opens (page 6 after MG_02 and MG_04): MENU_REQ_MENU. On LvlMenu (16) App::NextLevel */
MenuReq menu_level_end(Menu *m, int pending, float mg_time);
/* App::NextLevel 0x407c70 by App+0xe4: the next level with mode 0 and page 0x20; MG_01 and MG_06 (after Level_01 and
 * Level_07) with (1, 1); after Level_08 LvlMenu's page 0x1f; on LvlMenu (16) Level_01; nothing on Garden */
MenuReq menu_next_level(const Menu *m);
/* page 0x20's +0x64 as the character App::Frame puts on (0x40325d: 0x451ba0 with -1, 0, 1, 3, 2, 4) */
int menu_character(const Menu *m);

/* The original's menu state before a frame's update, as tools/menucmp.py reads it at 0x44dc80 (MENU.md §8): the
 * current page's object (MENU_RAW_PAGE bytes: +4 the cursor .. the second base's +0x18..+0x28, page 0x1a's
 * +0x2c..+0x4c, page 0x1d's +0x2c..+0x3c, page 0x20's +0x18..+0x74, page 0x21's +0x18..+0x3c, page 0x2b's +0x18, page 0x1f's +0x1c..+0x38),
 * the frame 0x559e98 (MENU_RAW_FRAME bytes) and the globals: the pulse
 * [0x5349d8], the panel's clocks and state [0x5349dc..0x5349e4], the last update's dt [0x4cb994], the sparkles
 * [0x4cba40], the volumes [0x4d5468] and App's four fades App+0x100. Applied to the current page; the next menu_frame then runs as the original's */
#define MENU_RAW_PAGE 0x78
#define MENU_RAW_FRAME 0x6c
typedef struct {
    uint8_t page[MENU_RAW_PAGE];
    uint8_t frame[MENU_RAW_FRAME];
    uint8_t fades[0x50];   /* App+0x100: the four screen fades */
    int have_fades;
    float pulse, clock_a, clock_b, dt;
    int32_t state, spark[20], vol[2];
    int have_scroll;   /* the credits' [0x559e4c] and [0x559e50] (page 0x1f) */
    float scroll;
    uint8_t scroll_done;
} MenuRaw;
void menu_set_raw(Menu *m, const MenuRaw *r);

#endif
