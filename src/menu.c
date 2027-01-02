/* menu.c - the menus of Strawberry.exe (ROADMAP Phase 5, docs/MENU.md). See menu.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "menu.h"
#include "sound.h"
#include "crtrand.h"
#include "hud.h"
#include "gametext.h"
#include <math.h>
#include <string.h>

/* images of the common bank ([0x50ba1c] + 0x138 n) and of the level's bank ([0x50ba24] + 0x138 n) */
#define IMG_GLOW 9         /* +0xaf8: the glow behind a slot's seed */
#define IMG_SEED 47        /* +0x3948: a slot's seed */
#define IMG_SPARK 102      /* +0x7c50: the panel's sparkles */
#define IMG_MUSIC 85       /* +0x6798: page 0x25's picture */
#define IMG_LEVEL 112      /* +0x8880: a slot's five difficulty marks */
#define IMG_PANEL 117      /* +0x8e98: the panel, the banner, the slider arrows, the frame's ends */
#define IMG_BACKDROP 118   /* +0x8fd0: App::StateMachine's backdrop */
#define IMG_GARDEN 128     /* +0x9c00: page 0x2b's picture */

static const float k_size = 28;          /* [0x4cb99c]: the base's vtable +0x00 and 0x44ddc0's font size */
static const float k_period = 0.5f;      /* [0x4cb998]: the pulse's period */
static const float k_half = 0.25f;       /* [0x5349bc] = [0x4cb998] x 0.5 (0x44d2c0) */
static const float k_b2 = 0.25f;         /* 0x44f6e0: the second base's six times (vtable +0x54 .. +0x68) */
static const uint32_t k_text = 0xfe80487au, k_sel = 0xfe7f747eu, k_shadow = 0xfe4b1828u;   /* +0x20, +0x24, +0x28 */

/* the twenty sparkles of the panel: x 0x4cb9a0, y 0x4cb9f0, the counters' first values 0x4cba40 */
static const int32_t k_spark_x[20] = { 51, 280, 458, 606, 626, 448, 361, 84, 7, 24, 25, 129, 264, 150, 158, 306, 449, 449, 402, 262 };
static const int32_t k_spark_y[20] = { 124, 44, 38, 36, 181, 427, 178, 135, 176, 310, 353, 468, 295, 271, 58, 78, 90, 208, 292, 323 };
static const int32_t k_spark_0[20] = { -5, -16, -45, -116, -152, -200, -155, -144, -55, -145, -12, -54, -71, -256, -248, -166, -85, -153, -215, -296 };

static void quad4(uint32_t c[4], uint32_t v) { c[0] = c[1] = c[2] = c[3] = v; }

static int32_t ftol(float v) { return (int32_t)lrintf(v); }   /* fistp, rounding to nearest */
static int32_t chop(float v) { return (int32_t)v; }           /* the CRT's _ftol 0x49e280: towards 0 */

/* what a page's functions are drawn with */
typedef struct {
    Menu *m;
    TextList *l;
    TextFont *f;
    const TextBank *cb, *lb;
    uint32_t keys;
    float dt;          /* the frame's: the dashboard pool's [0x55a110] in a page's draw */
} Ctx;

/* the font's 0x428a50 (a line's height) and 0x428b30 (the gap: k x extra, 0) at its size now */
static float cell(const TextFont *f) { return (fabsf(f->b->M) * 2 + f->extra + f->b->H) * f->k; }
static float gap(const TextFont *f) { return f->k * f->extra; }

/* ---- the pages: their items (the tables the vtables' +0x10 return) and what differs from the base ---- */

static void page_items(MenuPage *p, const MenuItem *it, int n)
{
    if (n > MENU_MAX_ITEMS) n = MENU_MAX_ITEMS;
    memcpy(p->item, it, sizeof *it * (size_t)n);
    p->nitem = n;
}

static void page_items_at(MenuPage *p, int i, const MenuItem *it)
{
    if (i >= MENU_MAX_ITEMS) return;
    p->item[i] = *it;
    if (p->nitem < i + 1) p->nitem = i + 1;
}

int menu_ported(int id)
{
    return id >= 0x00 && id < MENU_PAGES;   /* all; 0x1b, 0x1c, 0x22, 0x23 and 0x27 are never opened on the PC */
}

/* pages 6 .. 0x19: the save and load messages (vtables 0x4bce5c .. 0x4bc8c8, update 0x472f50, draw 0x473050) */
static int page_msg(int id) { return id >= 0x06 && id <= 0x19; }
/* pages 3 and 4: the slot grid (update 0x478990 -> 0x4821c0, draw 0x4824b0) */
static int page_slots(int id) { return id == 0x03 || id == 0x04; }

/* 0x478b60, page 0x1d's ctor (and its enter when +0x2c is set): the sliders take the volumes, the music's 1 shown as 0 */
static void options_values(Menu *m)
{
    MenuPage *p = &m->page[0x1d];
    p->item[0].value = m->vol[0];
    p->item[1].value = m->vol[1] == 1 ? 0 : m->vol[1];
}

void menu_init(Menu *m, int lang, int level)
{
    memset(m, 0, sizeof *m);
    for (int i = 0; i < MENU_PAGES; i++) m->page[i].id = i;
    m->cur = m->prev = -1;
    m->pad_from = -1;
    m->lang = lang;
    m->level = level;
    memcpy(m->spark, k_spark_0, sizeof m->spark);
    /* page 0x00 (vtable 0x4bd1ec) and 0x01 (0x4bcf70): "Press a key", blinking (0x801) */
    static const MenuItem p00[] = { { 0x20022, 0x801, 3, 0 } };
    page_items(&m->page[0x00], p00, 1);
    page_items(&m->page[0x01], p00, 1);
    /* page 0x02 (0x4becbc): the main menu, New Adventure / Continue Adventure / Options / Quit */
    static const MenuItem p02[] = { { 0x20023, 1, 1, 0 }, { 0x20024, 1, 2, 0 }, { 0x2002d, 1, 4, 0 }, { 0x2001a, 1, 5, 0 } };
    page_items(&m->page[0x02], p02, 4);
    /* page 0x03 (0x4bec04) and 0x04 (0x4bec60): the slot grid; their items are not drawn (the heading is vtable
     * +0x58's string), page 4's four the slots' actions */
    static const MenuItem p03[] = { { 0x2002c, 2, 0, 0 } };
    page_items(&m->page[0x03], p03, 1);
    static const MenuItem p04[] = { { 0x2002b, 2, 0, 0 }, { 0x2002b, 1, 16, 0 }, { 0x2002b, 1, 17, 0 }, { 0x2002b, 1, 18, 0 },
                                    { 0x2002b, 1, 19, 0 } };
    page_items(&m->page[0x04], p04, 5);
    /* page 0x05 (0x4bcf04): a saved game's menu, Continue Adventure / Fantasy Garden / Bonus Area / Options */
    static const MenuItem p05[] = { { 0x20025, 1, 44, 0 }, { 0x20026, 1, 45, 0 }, { 0x20027, 1, 46, 0 }, { 0x2002d, 1, 4, 0 } };
    page_items(&m->page[0x05], p05, 4);
    /* pages 6 .. 0x19 (0x4d0770 .. 0x4d0c40): labels, then Yes / No or Continue; most are the PS2's memory card's, left
     * in the PC build and never opened there */
#define L(n) { 0x20000 | (n), 2, 0, 0 }
#define YES { 0x2001d, 1, 14, 0 }, { 0x2001e, 1, 15, 0 }
#define CONT { 0x2001c, 1, 3, 0 }
    static const MenuItem p06[] = { L(0x36), L(1), YES };            /* Do you want to save? */
    static const MenuItem p07[] = { L(0x9c), L(1), YES };            /* Cancel save? */
    static const MenuItem p08[] = { L(0x3c), L(0x3d), L(0x3e), L(1), CONT };   /* No saved game on hard disk, ... */
    static const MenuItem p09[] = { L(0x3f), L(1), CONT };           /* Game saved */
    static const MenuItem p0a[] = { L(0x37), L(1), CONT };           /* Save failed. */
    static const MenuItem p0b[] = { L(0x38), L(1), CONT };           /* Load failed. */
    static const MenuItem p0c[] = { L(1), { 0x20001, 1, 0, 0 } };    /* 0xc, 0xd, 0xf: blank while the file is read */
    static const MenuItem p0e[] = { L(0x309), L(0x30a), L(0x30b), L(0x30c), L(0x30d), { 0x20001, 1, 0, 0 } };
    static const MenuItem p10[] = { L(0x7f), L(0x80), L(0x81), L(1), CONT };
    static const MenuItem p11[] = { L(0x82), L(0x83), L(0x84), L(0x85), L(1), CONT };
    static const MenuItem p12[] = { L(0x74), L(0x75), L(0x76), L(1), CONT };
    static const MenuItem p13[] = { L(0x74), L(0x75), L(0x76), L(0x77), L(1), YES };
    static const MenuItem p14[] = { L(0x8c), L(0x8d), L(0x8e), L(1), CONT };
    static const MenuItem p15[] = { L(0x8f), L(0x90), L(0x91), L(1), CONT };
    static const MenuItem p16[] = { L(0x78), L(0x79), L(0x7a), L(0x7b), L(0x7c), L(0x7d), L(1), CONT };
    static const MenuItem p17[] = { L(0x78), L(0x79), L(0x7a), L(0x7b), L(0x7c), L(0x7d), L(0x7e), L(1), YES };
    static const MenuItem p18[] = { L(0x39), L(1), YES };            /* Are you sure you want to overwrite ...? */
    static const MenuItem p19[] = { L(0x95), L(0x96), L(0x97), L(0x98), L(0x99), L(0x9a), L(0x9b), L(1), { 0x20001, 1, 0, 0 } };
#undef L
#undef YES
#undef CONT
    page_items(&m->page[0x06], p06, 4);
    page_items(&m->page[0x07], p07, 4);
    page_items(&m->page[0x08], p08, 5);
    page_items(&m->page[0x09], p09, 3);
    page_items(&m->page[0x0a], p0a, 3);
    page_items(&m->page[0x0b], p0b, 3);
    page_items(&m->page[0x0c], p0c, 2);
    page_items(&m->page[0x0d], p0c, 2);
    page_items(&m->page[0x0e], p0e, 6);
    page_items(&m->page[0x0f], p0c, 2);
    page_items(&m->page[0x10], p10, 5);
    page_items(&m->page[0x11], p11, 6);
    page_items(&m->page[0x12], p12, 5);
    page_items(&m->page[0x13], p13, 7);
    page_items(&m->page[0x14], p14, 5);
    page_items(&m->page[0x15], p15, 5);
    page_items(&m->page[0x16], p16, 8);
    page_items(&m->page[0x17], p17, 10);
    page_items(&m->page[0x18], p18, 4);
    page_items(&m->page[0x19], p19, 9);
    /* page 0x1a (0x4bd06c): pause, Continue / Options / Quit */
    static const MenuItem p1a[] = { { 0x2001c, 1, 3, 0 }, { 0x2002d, 1, 4, 0 }, { 0x2001a, 1, 5, 0 } };
    page_items(&m->page[0x1a], p1a, 3);
    /* pages 0x1b (0x4bd018, 0x4d0f68) and 0x1c (0x4bcfc4, 0x4d0f98): the PS2's "controller not detected", two labels
     * and a third line that answers 0; the base page's update and draw */
    static const MenuItem p1b[] = { { 0x20041, 2, 0, 0 }, { 0x20042, 2, 0, 0 }, { 0x20043, 1, 0, 0 } };
    page_items(&m->page[0x1b], p1b, 3);
    page_items(&m->page[0x1c], p1b, 3);
    /* pages 0x22 (0x4bd0d8, 0x4d0fd0), 0x23 (0x4bd12c, 0x4d0f28) and 0x27 (0x4bc778, 0x4d06e0): one label, not drawn */
    static const MenuItem p22[] = { { 0x20001, 2, 0, 0 } };
    page_items(&m->page[0x22], p22, 1);
    page_items(&m->page[0x23], p22, 1);
    page_items(&m->page[0x27], p22, 1);
    /* page 0x1d (0x4bed10): the options, two sliders and Continue */
    static const MenuItem p1d[] = { { 0x2002f, 0x10, 0, 0 }, { 0x20030, 0x10, 0, 0 }, { 0x2001c, 1, 3, 0 } };
    page_items(&m->page[0x1d], p1d, 3);
    m->page[0x1d].keep = 1;
    options_values(m);
    /* page 0x1e (0x4bd180): the table 0x4d0d10, which its enter turns about: the question, Yes, No, a blank */
    static const MenuItem p1e[] = { { 0x2001b, 2, 0, 0 }, { 0x2001d, 1, 14, 0 }, { 0x2001e, 1, 15, 0 }, { 0x20001, 2, 0, 0 } };
    page_items(&m->page[0x1e], p1e, 4);
    /* pages 0x20 (0x4bc5f0) and 0x21 (0x4bc59c): one label, not drawn */
    static const MenuItem p20[] = { { 0x20001, 2, 0, 0 } };
    page_items(&m->page[0x20], p20, 1);
    page_items(&m->page[0x21], p20, 1);
    page_items(&m->page[0x1f], p20, 1);   /* 0x4bebac: 0x4d10b8, the same label; its update never draws the list */
    /* page 0x2b (0x4bc4f4): "Do you want to go to the Fantasy Garden?", Yes / No */
    static const MenuItem p2b[] = { { 0x20073, 2, 0, 0 }, { 0x20001, 2, 0, 0 }, { 0x2001d, 1, 14, 0 }, { 0x2001e, 1, 15, 0 } };
    page_items(&m->page[0x2b], p2b, 4);
    /* page 0x2a (0x4bc648, 0x4d0ff8): the bonus area, Recipes / Trailer / Music (0x401: locked until the enter says) /
     * Play a level */
    static const MenuItem p2a[] = { { 0x20028, 0x401, 6, 1 }, { 0x20029, 0x401, 7, 1 }, { 0x20066, 0x401, 8, 1 },
                                    { 0x2002a, 1, 9, 0 } };
    page_items(&m->page[0x2a], p2a, 4);
    /* page 0x28 (0x4bc70c, 0x4d0ed8): "Choose a recipe" and the four recipes */
    static const MenuItem p28[] = { { 0x201e4, 2, 0, 0 }, { 0x201e5, 0x401, 0xa, 1 }, { 0x201e6, 0x401, 0xb, 1 },
                                    { 0x201e7, 0x401, 0xc, 1 }, { 0x201e8, 0x401, 0xd, 1 } };
    page_items(&m->page[0x28], p28, 5);
    /* page 0x26 (0x4bc7cc, 0x4d0d70): the level select, the fourteen levels in the order played */
    static const int32_t a26[14] = { 0x1d, 0x26, 0x1e, 0x27, 0x1f, 0x28, 0x20, 0x21, 0x29, 0x22, 0x2a, 0x23, 0x2b, 0x24 };
    for (int i = 0; i < 14; i++) {
        MenuItem it = { 0x202f2u + (uint32_t)i, 1, a26[i], 0 };
        page_items_at(&m->page[0x26], i, &it);
    }
    /* page 0x25 (0x4bc548, 0x4d0d50): the music, Sweet Dreams / Sweet Dreams Finale */
    static const MenuItem p25[] = { { 0x202e8, 1, 0, 0 }, { 0x202e9, 1, 0, 0 } };
    page_items(&m->page[0x25], p25, 2);
    /* page 0x24 (0x4bc820): the language page; its one item is not drawn */
    static const MenuItem p24[] = { { 0x20001, 1, 15, 0 } };
    page_items(&m->page[0x24], p24, 1);
    for (int i = 0; i < MENU_PAGES; i++) m->page[i].ported = menu_ported(i);
    /* the frame 0x559e98: 0x473300 builds it (0x481730), then 0x481cc0(320, 300) */
    MenuFrame *F = &m->frame;
    F->anchor = -1;
    F->wkind = F->style = 1;
    F->colour = 0x80000000u;
    F->x = F->tx = 320;
    F->y = F->ty = 300;
}

/* ours: the options lead to the graphics and the controls, in the options' own look. Flag 0x1000: one of a few
 * values, turned over by left and right as a toggle's two are */
void menu_settings(Menu *m, MenuSettings *s)
{
    static const MenuItem p1d[] = { { 0x2002f, 0x10, 0, 0 }, { 0x20030, 0x10, 0, 0 }, { GT_GRAPHICS, 1, 0x40, 0 },
                                    { GT_CONTROLS, 1, 0x41, 0 }, { 0x2001c, 1, 3, 0 } };
    static const MenuItem p2c[] = { { GT_RESOLUTION, 0x1001, 0, 0 }, { GT_FULLSCREEN, 0x101, 0, 0 },
                                    { GT_VSYNC, 0x101, 0, 0 }, { GT_MSAA, 0x1001, 0, 0 },
                                    { GT_HUDLAYOUT, 0x1001, 0, 0 }, { GT_HUDSIZE, 0x1001, 0, 0 }, { 0x2001c, 1, 3, 0 } };
    MenuPage *p = &m->page[0x2d];
    m->set = s;
    page_items(&m->page[0x1d], p1d, 5);
    options_values(m);
    page_items(&m->page[0x2c], p2c, 7);
    p->item[0] = (MenuItem){ 0x20001, 2, 0, 0 };   /* the columns' heads */
    for (int i = 0; i < MENU_SET_ROWS; i++) p->item[1 + i] = (MenuItem){ GT_UP + (uint32_t)i, 1, 0, 0 };
    p->item[MENU_SET_ROWS + 1] = (MenuItem){ GT_DEFAULTS, 1, 0, 0 };
    p->item[MENU_SET_ROWS + 2] = (MenuItem){ 0x2001c, 1, 3, 0 };
    p->nitem = MENU_SET_ROWS + 3;
}

void menu_keep(Menu *m, const int32_t vol[2], const SaveProgress *game, const SaveFile *save, int garden_from,
               int difficulty, const wchar_t *save_path)
{
    if (vol) m->vol[0] = vol[0], m->vol[1] = vol[1], options_values(m);
    m->game = *game;
    m->save = *save;
    m->garden_from = garden_from;
    m->difficulty = difficulty;
    m->save_path = save_path;
}

/* vtable +0x00: the items' font size */
static float page_size(int id) { return id == 0x01 ? 40.0f : id == 0x26 ? 22.0f : id == 0x2d ? 20.0f : k_size; }   /* 0x44f7d0, 0x44fb40 */
/* vtable +0x30: the list's top, times the font's height */
static float page_top(int id)
{
    switch (id) {
    case 0x00: return 0.7f;                                         /* 0x44f7f0 */
    case 0x01: case 0x02: case 0x1d: case 0x24: return 0.6f;        /* 0x44fc20 */
    case 0x04: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0f:
    case 0x10: case 0x11: case 0x15: case 0x18:
    case 0x1b: case 0x1c: case 0x1e: case 0x2b: return 0.4f;                              /* 0x44fca0 */
    case 0x0e: case 0x12: case 0x13: case 0x14: return 0.3f;        /* 0x44f9e0 */
    case 0x16: case 0x17:
    case 0x1a: return 0.05f;                                        /* 0x44fa50 */
    case 0x19: return 0.2f;                                         /* 0x44fa80 */
    default: return 0.1f;                                           /* 0x44f690 */
    }
}
/* vtable +0x20 / +0x28: the text's and the shadow's colours; page 1's are its own (0x44f7b0, 0x44f7c0) */
static uint32_t page_text(int id) { return id == 0x01 ? 0xfeff66ccu : k_text; }
static uint32_t page_shadow(int id) { return id == 0x01 ? 0xfe7f0000u : k_shadow; }
/* vtable +0x34: the gap between the first base's items */
static float page_gap(int id, const TextFont *f) { return id == 0x1d ? -10.0f : gap(f); }   /* 0x478f00 */
/* vtable +0x2c: the flags; bit 1 lets the second base take back */
static uint32_t page_flags(const Menu *m, int id)
{
    switch (id) {
    case 0x03: case 0x04: case 0x05: case 0x18: case 0x22: case 0x25: case 0x26: case 0x28: case 0x2a:
    case 0x2c: case 0x2d:
    case 0x1d: return 3;                               /* 0x478ef0 */
    case 0x1e: return m->prev != -1 ? ~0u : 0;         /* 0x44f710 */
    case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x10: case 0x11: case 0x12: case 0x13:
    case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x1a: case 0x20: case 0x21: case 0x2b: return 1;   /* 0x44f750 */
    default: return 0;                                 /* 0x406460 */
    }
}
/* page 0x1e's count 0x4730c0: 4 when no page came before, else 3 */
static int page_count(const Menu *m, const MenuPage *p) { return p->id == 0x1e ? (m->prev == -1 ? 4 : 3) : p->nitem; }

/* ---- the fades 0x44d180 / 0x44d1c0 ---- */

static void fade_start(MenuFade *f, float len, int dir, uint32_t colour)   /* 0x44d180 */
{
    f->t = f->dur = len;
    f->rgb = colour & 0xffffffu;
    f->alpha = colour >> 24;
    if (!f->alpha || f->alpha == 0xff) f->alpha = 0xfe;
    f->dir = (uint8_t)dir;
}

static void fade_draw(MenuFade *f, TextList *l, float dt)   /* 0x44d1c0 */
{
    float t = f->t;
    if (!(t > 0) && !f->dir) return;
    if (!(t > -0.2f)) return;   /* 0x4bc4e0 */
    float k = t / f->dur;
    if (!(k < 1)) k = 1;
    else if (k < 0) k = 0;
    uint32_t a = (uint32_t)chop((float)f->alpha * k);   /* fild, fmul, _ftol */
    if (f->dir) a = f->alpha - a;
    uint32_t c[4];
    quad4(c, a << 24 | f->rgb);
    text_quad_int(l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, c, 0x107);
    f->t -= dt;
}

/* ---- the frame 0x559e98 (0x481720 .. 0x482010) ---- */

static int frame_width(int kind) { return kind == 0 ? 172 : kind == 1 ? 300 : kind == 2 ? 600 : 0; }   /* 0x481e20 */
static int frame_left(const MenuFrame *F) { return F->x - frame_width(F->wkind) / 2; }                  /* 0x481dc0 */
static int frame_top(const MenuFrame *F)                                                                 /* 0x481de0 */
{
    return F->anchor == 1 ? F->y - F->h : F->anchor == 2 ? F->y - F->h / 2 : F->y;
}

static void frame_init(MenuFrame *F)   /* 0x481730 */
{
    memset(F, 0, sizeof *F);
    F->anchor = -1;
    F->wkind = F->style = 1;
    F->colour = 0x80000000u;
}

static void frame_place(MenuFrame *F, int x, int y)   /* 0x481cc0: no move */
{
    F->mstate = 0;
    F->x = F->tx = x;
    F->y = F->ty = y;
}

/* 0x481ce0(x, y, speed): a move from where it is, over its length / speed (the vectors (x, 0, y) of 0x4475f0) */
static void frame_move(MenuFrame *F, int x, int y, float speed)
{
    F->tx = x, F->ty = y;
    F->sx = F->x, F->sy = F->y;
    F->mstate = 1, F->mt = 0;
    double dx = (double)(float)F->sx - (double)(float)x, dy = (double)(float)F->sy - (double)(float)y;
    F->mdur = (float)(sqrt(dx * dx + dy * dy) / speed);
}

static void frame_open(MenuFrame *F, int anchor, float dur, int height)   /* 0x481e80; nothing while opening or open */
{
    if (F->hstate == 1 || F->hstate == 2) return;
    if (F->hstate == 0) F->ht = 0;
    else if (F->hstate == 3) F->ht = (1 - F->ht / F->hdur) * dur;
    F->anchor = anchor, F->hdur = dur, F->htarget = height, F->hstate = 1;
}

static void frame_close(MenuFrame *F, float dur)   /* 0x481ef0 */
{
    if (F->hstate == 1) F->ht = (1 - F->ht / F->hdur) * dur;
    else if (F->hstate == 2) F->ht = 0;
    else return;
    F->hstate = 3, F->hdur = dur;
}

static void frame_fade_in(MenuFrame *F, int arg, float dur)   /* 0x481f50 */
{
    if (F->fstate == 1 || F->fstate == 2) return;
    if (F->fstate == 0) F->ft = 0;
    else F->ft = (1 - F->ft / F->fdur) * dur;
    F->farg = arg, F->fstate = 1, F->fdur = dur;
}

static void frame_fade_out(MenuFrame *F, int arg, float dur)   /* 0x481fb0 */
{
    if (F->fstate == 1) F->ft = (1 - F->ft / F->fdur) * dur;
    else if (F->fstate == 2) F->ft = 0;
    else return;
    F->farg = arg, F->fstate = 3, F->fdur = dur;
}

static void frame_update(MenuFrame *F, float dt)   /* 0x481780 */
{
    F->ft += dt;
    if (F->ft > F->fdur) F->ft = F->fdur;
    if (F->fstate == 1 && F->ft == F->fdur) F->fstate = 2;
    else if (F->fstate == 3 && F->ft == F->fdur) F->fstate = 0;
    F->ht += dt;
    if (F->ht > F->hdur) F->ht = F->hdur;
    float k = F->ht / F->hdur;
    if (F->hstate == 1) {
        if (F->ht == F->hdur) F->hstate = 2, F->h = F->htarget;
        else F->h = chop((float)F->htarget * k);
    } else if (F->hstate == 3) {
        if (F->ht == F->hdur) F->hstate = 0, F->h = 0;
        else F->h = chop((1 - k) * (float)F->htarget);
    }
    F->mt += dt;
    if (F->mt > F->mdur) F->mt = F->mdur;
    if (F->mstate == 1) {
        if (F->mt == F->mdur) F->mstate = 0, F->x = F->tx, F->y = F->ty;
        else {
            float k2 = F->mt / F->mdur;
            F->x = F->sx + chop((float)(F->tx - F->sx) * k2);
            F->y = F->sy + chop((float)(F->ty - F->sy) * k2);
        }
    }
}

/* 0x4818e0: the two ends of common image 117, in a grey and alpha by the fade (fading in: the alpha up over the first
 * half, then the grey from 254 down to 127; out the other way round). Style 1, 0x559e98's, draws no middle; style 2
 * (the slots of pages 3 and 4) a middle first, in its colour times the alpha, its texels' height by the height opened */
static void frame_draw(Ctx *c, const MenuFrame *F)
{
    if (!F->fstate) return;
    float k = F->ft / F->fdur, a = 1, b = 0.5f;
    if (F->fstate == 1 || F->fstate == 3) {
        float a2 = F->fstate == 1 ? k + k : (1 - k) + (1 - k);
        if (a2 > 1) a = 1, b = ((1 - (a2 - 1)) + 1) * 0.5f;
        else a = a2, b = 1;
    }
    uint32_t g = (uint32_t)chop(b * 254), al = (uint32_t)chop(a * 254), col[4];
    int w = frame_width(F->wkind), u0 = frame_width(1) / 2 - w / 2, h = F->h, left = frame_left(F);
    if (F->style == 2) {   /* 0x481af8: the middle of common image 117 in +0x20, its channels times the alpha */
        uint32_t k = F->colour, mc = 0;
        for (int sh = 24; sh >= 0; sh -= 8) mc |= (uint32_t)chop((float)((k >> sh) & 0xff) * a) << sh;
        /* fild, fidiv, fmul, _ftol: a slot never opened is 0 / 0, and _ftol's 64-bit fistp gives NaN as
         * 0x8000000000000000, whose low half is 0 */
        double r = (double)h / (double)F->htarget * 232.0;
        int32_t dv = r == r && r > -9.2e18 && r < 9.2e18 ? (int32_t)(int64_t)r : 0;
        int32_t v = (int32_t)((uint32_t)232 - (uint32_t)dv) / 2 + 237;
        quad4(col, mc);
        text_quad_int(c->l, c->cb, IMG_PANEL, left + 14, frame_top(F) - 26, w - 27, h + 26, 63, v, 312, dv, col, 0x107);
    }
    quad4(col, al << 24 | g << 16 | g << 8 | g);
    int top = F->anchor == 1 ? -h : F->anchor == 2 ? -(h / 2) : 0;   /* 0x481e50(0): 46 high, 5 inside */
    text_quad_int(c->l, c->cb, IMG_PANEL, left, F->y + top - 41, w, 41, u0, 0, w, 41, col, 0x107);
    int bot = F->anchor == 0 ? h : F->anchor == 2 ? h / 2 : 0;       /* 0x481e50(1): 14 high, 5 more inside */
    text_quad_int(c->l, c->cb, IMG_PANEL, left, F->y + bot - 5, w, 19, u0, 0x2c, w, 19, col, 0x107);
}

/* ---- the base page, vtable 0x4bd240 ---- */

static void base_enter(Menu *m, MenuPage *p)   /* 0x44dd20 */
{
    int n = page_count(m, p);
    p->cursor = 0;
    p->input = 1;
    if (!n || !(p->item[0].flags & 2)) {
        p->arrow_t = 0, p->arrow_dir = 1;
        return;
    }
    int start = 0;
    do {
        if (++p->cursor >= n) p->cursor = 0;
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = p->cursor == start ? k_half : 0;
    p->arrow_t = 0, p->arrow_dir = 1;
}

static void base_up(Menu *m, MenuPage *p)   /* 0x44e7f0 (sound 0x41 for each item it passes) */
{
    int start = p->cursor, n = page_count(m, p);
    do {
        if (--p->cursor < 0) p->cursor = n - 1;
        snd_menu(0x41);
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = 0;
}

static void base_down(Menu *m, MenuPage *p)   /* 0x44e860 (sound 0x41 for each item it passes) */
{
    int start = p->cursor, n = page_count(m, p);
    do {
        if (++p->cursor >= n) p->cursor = 0;
        snd_menu(0x41);
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = p->cursor == start ? k_half : 0;
}

static void base_side(Menu *m, MenuPage *p, int right)   /* 0x44e8f0 right, 0x44e9b0 left (sound 0x42 when it moved
                                                          * or toggled) */
{
    MenuItem *it = &p->item[p->cursor];
    if (((it->flags & 0x10) && (right ? it->value < 100 : it->value > 0)) || (it->flags & 0x300)) snd_menu(0x42);
    if (it->flags & 0x10) {
        it->value += right ? 5 : -5;
        if (it->value > 100) it->value = 100;
        else if (it->value < 0) it->value = 0;
        else p->arrow_t = 0, p->arrow_dir = (uint8_t)!right;
        m->pulse = k_half;
    }
    if (it->flags & 0x300) {
        it->value = 1 - it->value;
        m->pulse = k_half;
        p->arrow_t = 0, p->arrow_dir = (uint8_t)!right;
    }
    if ((it->flags & 0x1000) && m->set) {   /* ours (menu_settings) */
        int n = it->str == GT_RESOLUTION ? m->set->nres : it->str == GT_MSAA ? m->set->nmsaa
                : it->str == GT_HUDLAYOUT ? TEXT_STRETCH + 1 : MENU_HUD_SIZES;
        if (n > 0) it->value = (it->value + (right ? 1 : n - 1)) % n;
        snd_menu(0x42);
        m->pulse = k_half;
        p->arrow_t = 0, p->arrow_dir = (uint8_t)!right;
    }
}

static int32_t base_confirm(MenuPage *p)   /* 0x44eab0: sound 0x3f, or 0x43 for a locked 0x400 item */
{
    const MenuItem *it = &p->item[p->cursor];
    if (!(it->flags & 1)) return 0;
    if ((it->flags & 0x400) && it->value == 1) {
        snd_menu(0x43);
        return 0;
    }
    snd_menu(0x3f);
    return it->action;
}

/* the second base's enter 0x473390: the base's, then a line's height at the page's size; it waits in state 1 */
static void base2_enter(Ctx *c, MenuPage *p)
{
    base_enter(c->m, p);
    if (c->f) {
        text_font_size(c->f, page_size(p->id));
        p->lh = cell(c->f) + gap(c->f);
    }
    p->st = 1, p->close = 1, p->fadeout = 0, p->act2 = 0;
}

/* ---- the panel 0x44eba0 and its clocks 0x44eb20 ---- */

static void clocks(Menu *m)   /* 0x44eb20(5): what every caller passes; the state is left alone */
{
    m->clock_a += m->dt;
    m->clock_b += m->dt;
}

/* --menu-sync: the original's clock and sparkles, as its shot frame drew them. Page 0x1d moves the clock after its
 * draw (0x478ba0), so the shim's value is one dt ahead of what it drew with */
static void sync_clock(Menu *m)
{
    if (!(m->sync & 1)) return;
    m->clock_a = m->sync_a - (m->cur == 0x1d ? m->sync_dt : 0);
    for (int i = 0; i < 20; i++) m->spark[i] = m->sync_spark[i] - 1;
    m->spark_wait = 0;
    m->sync &= ~1;
}

/* 0x44eba0(logo, pictures, panel, keep): the twenty sparkles always; the panel at the bottom, the top banner, the two
 * pictures of the level bank that bob, the logo of the language and the title (string 0x2005e). States 3 (page 0x21's
 * enter) and 4 (page 0x2b's answer) slide the panel in and out over the clock B's first second. State 1 (pages 0x28
 * and 0x2a's confirm) is a flash over B's first 0.5 s: the panel, the corner and the banner drawn again additively
 * with the level image 2 and the pictures with the level image 1 in a grey up to 127 and down, the pictures sent far
 * off past its middle; then state 2, which holds A at 0 and draws neither the pictures nor, without keep, the panel */
static void panel_k(Ctx *c, int logo, int pics, int with_panel, int keep)
{
    Menu *m = c->m;
    TextList *l = c->l;
    const TextBank *cb = c->cb, *lb = c->lb;
    sync_clock(m);
    const float *cs = hud_cos_table();
    uint32_t col[4], flash = 0;
    float c0 = 0, c1 = 0, k = 1;
    switch (m->state) {
    case 3:   /* 0x44ebcd: in, k = B; at 1 the state is 0 */
        if (m->clock_b < 1) k = m->clock_b;
        else m->state = 0;
        break;
    case 4:   /* 0x44ebf9: out, k = 1 - B; at 1 the panel is not drawn */
        if (m->clock_b < 1) k = 1 - m->clock_b;
        else with_panel = 0;
        break;
    case 2: m->clock_a = 0; break;   /* 0x44ecfd */
    default:   /* 512 steps a turn, 716.8 a second: the pictures bob once in 0.714 s, half a turn apart */
        if (pics) {
            c0 = cs[ftol(m->clock_a * 716.8f) & 0x1ff];
            c1 = cs[ftol((m->clock_a + 0.5f) * 716.8f) & 0x1ff];
        }
        if (m->state != 1) break;
        if (m->clock_b < 0.5f) {   /* 0x44ec90: the grey 2B x 255, then 255 less it past 127 */
            int32_t g = ftol((float)((double)m->clock_b * 2 * 255));
            if (g > 127) g = 255 - g, c0 = c1 = 10000;
            flash = 0xfe000000u | (uint32_t)g * 0x10101u;
        } else
            m->state = 2, m->clock_a = 0;
        break;
    }
    float kq = 1 - k;   /* k' */
    /* a step a frame in the original, which waited for the screen; ours 60 a second at most, not to flicker at a high
     * frame rate. A first draw always steps */
    const int step = !(m->spark_wait > 0.001f);
    m->spark_wait = step ? 1.0f / 60 - c->dt + (m->spark_wait < 0 ? m->spark_wait : 0) : m->spark_wait - c->dt;
    if (m->spark_wait < -1.0f / 60) m->spark_wait = 0;
    for (int i = 0; i < 20; i++) {
        int32_t n = m->spark[i] += step;
        if (n > 40) {
            m->spark[i] = -300 + (int32_t)(crt_rand() % 295u);   /* 0x41ffd0(-300, -5) */
            continue;
        }
        if (n <= 0) continue;
        uint32_t v = (uint32_t)(n < 20 ? n * 8 : (40 - n) * 8);
        quad4(col, 0xfe000000u | v << 16 | v << 8 | v);
        text_anchor_point(l, (float)k_spark_x[i], (float)k_spark_y[i]);
        text_quad_int(l, cb, IMG_SPARK, k_spark_x[i] - 30, k_spark_y[i] - 30, 60, 60, 0, 0, 64, 64, col, 0x207);
    }
    text_anchor(l, 0, 0);
    int wide = 2 * (int)lrintf(text_side(l));   /* ours: 0 on a 4:3 screen */
    uint32_t fc[4];
    quad4(fc, flash);
    if (with_panel) {
        /* the corners at x 640 + 329 k' and 212.3 + 427.7 k' (0x4bd2ac, 0x4bd2b0 and 0x4bd2a8's 379.6: each one ulp
         * off its decimal, as the exe has them; tools/constcmp.py) */
        float xa = 640 + 329 * kq, xb = 212.300018f + 427.699982f * kq;
        const float xy[4][2] = { { xa, 301.9f }, { xb, 301.9f }, { xb, 480 }, { xa, 480 } };
        const float st[4][2] = { { 375, 184 }, { 375, 511 }, { 511, 511 }, { 511, 184 } };
        quad4(col, 0xaa808080u);
        text_anchor(l, 1, 1);
        if (m->state != 2 || keep) text_quad_free(l, cb, IMG_PANEL, xy, st, col, 0x107);
        if (flash) text_quad_free(l, lb, 2, xy, st, fc, 0x207);
        quad4(col, 0xfe808080u);   /* the bottom left, x - 379.6 k' */
        int32_t cx = -ftol(379.599976f * kq), by = -ftol(124 * kq);
        if (wide) cx = -ftol((380.0f + (float)wide) * kq);
        text_anchor(l, -1, 1);   /* as wide as it takes to meet the one on the right */
        text_quad_int(l, cb, IMG_PANEL, cx, 480 - 150, 380 + wide, 150, 220, 67, 292, 115, col, 0x107);
        if (flash) text_quad_int(l, lb, 2, cx, 480 - 150, 380 + wide, 150, 220, 67, 292, 115, fc, 0x207);
        text_anchor(l, -1, -1);
        quad4(col, 0x80808080u);   /* the top banner, mirrored, y - 124 k' */
        text_quad_int(l, cb, IMG_PANEL, 0, by, 640 + wide, 124, 0, 182, -512, -116, col, 0x107);
        if (flash) text_quad_int(l, lb, 2, 0, by, 640 + wide, 124, 0, 182, -512, -116, fc, 0x207);
        text_anchor(l, 0, 0);
    }
    quad4(col, 0xfe808080u);
    if (pics) {
        int32_t y0 = ftol(c0 * 20) + 130;
        text_anchor(l, -1, 0);
        if (m->state != 2) text_quad_int(l, lb, 0, -20, y0, 256, 157, 298, 0, 213, 131, col, 0x107);
        if (flash) text_quad_int(l, lb, 1, -20, y0, 256, 157, 298, 0, 213, 131, fc, 0x207);
        text_anchor(l, 0, 0);
    }
    if (logo) {   /* by the language App+0x18c: fra 6, dan 10, nor 9; eng the level image 0's corner */
        int img = m->lang == 0 ? 6 : m->lang == 2 ? 10 : m->lang == 3 ? 9 : 0;
        text_quad_int(l, lb, img, 320 - 313 / 2, 60, 313, 175, 0, 0, img ? 255 : 261, img ? 255 : 146, col, 0x107);
    }
    if (pics) {
        int32_t y1 = ftol((1 - c1) * 20) + 15;
        text_anchor(l, 1, 0);
        if (m->state != 2) text_quad_int(l, lb, 0, 390, y1, 383, 239, 0, 147, 319, 199, col, 0x107);
        if (flash) text_quad_int(l, lb, 1, 390, y1, 383, 239, 0, 147, 319, 199, fc, 0x207);
        text_anchor(l, 0, 0);
    }
    if (logo && c->f) {
        TextFont *f = c->f;
        const uint16_t *s = text_string(f->b, 0x2005e);
        if (!s) return;
        float w, h;
        text_font_size(f, 30);
        text_font_measure(f, s, &w, &h);
        float x = f->vw * 0.5f - w * 0.5f, px = x + 2, py = 242;
        f->colour = 0xfe432449u;
        text_font_draw(f, l, &px, &py, s);
        px = x, py = 240;
        f->colour = 0xfe7f747eu;
        text_font_draw(f, l, &px, &py, s);
    }
}

static void panel(Ctx *c, int logo, int pics, int with_panel) { panel_k(c, logo, pics, with_panel, 0); }

/* ---- the item lists 0x44df50 (the base) and 0x473610 (the second base) ---- */

/* 0x44f5e0(s, max_w, size, min): the size at which s is narrower than max_w, at least min; minus 1 */
static float fit(TextFont *f, const uint16_t *s, float max_w, float size, float min)
{
    float w, h;
    text_font_size(f, size);
    text_font_measure(f, s, &w, &h);
    if (!(max_w > w)) size = size / (w / max_w);
    return (size > min ? size : min) - 1;
}

static int wcat(uint16_t *d, int n, const uint16_t *s, int cap)   /* 0x428840: append */
{
    while (s && *s && n < cap - 1) d[n++] = *s++;
    d[n] = 0;
    return n;
}

static int wcat1(uint16_t *d, int n, uint16_t ch, int cap)
{
    if (n < cap - 1) d[n++] = ch;
    d[n] = 0;
    return n;
}

/* a slider's "text   value%" or a toggle's "text <   On" in buf, centred; w3 the width up to the value. 0: neither */
static int item_value(Ctx *c, const MenuItem *it, const uint16_t *str, uint16_t *buf, int cap, float *w3, float *w,
                      float *h, float *x)
{
    TextFont *f = c->f;
    const uint16_t *sp = text_string(c->cb, 0x20018), *s12 = text_string(c->cb, 0x20012), *dg = text_string(c->cb, 0x20000);
    uint16_t sp1 = sp && sp[0] ? sp[1] : 0x20;
    uint32_t fl = it->flags;
    int n;
    if (fl & 0x10) {   /* 0x4288f0: the value in string 0x20000's digits, then string 0xf */
        uint16_t num[16];
        int k = 0, v = it->value < 0 ? 0 : it->value, nt = 0;
        char t[12];
        do t[nt++] = (char)(v % 10), v /= 10;
        while (v && nt < 11);
        while (nt) num[k++] = dg ? dg[(int)t[--nt]] : (uint16_t)('0' + t[--nt]);
        num[k] = 0;
        n = wcat(buf, 0, str, cap);
        for (int r = 0; r < 3; r++) n = wcat1(buf, n, sp1, cap);
        text_font_measure(f, buf, w3, h);
        n = wcat(buf, n, num, cap);
        n = wcat(buf, n, text_string(c->cb, 0x2000f), cap);
    } else if (fl & 0x1300) {   /* strings 0x1d/0x1e or 0x32/0x33 */
        n = wcat(buf, 0, str, cap);
        n = wcat1(buf, n, sp1, cap);
        if (s12 && s12[0]) n = wcat1(buf, n, s12[0], cap);
        for (int r = 0; r < 3; r++) n = wcat1(buf, n, sp1, cap);
        text_font_measure(f, buf, w3, h);
        uint32_t ref = fl & 0x100 ? (it->value == 0 ? 0x2001e : 0x2001d) : (it->value == 0 ? 0x20033 : 0x20032);
        const MenuSettings *set = c->m->set;
        if ((fl & 0x1000) && set) {   /* ours: a size, or the samples ("No" for one) */
            wchar_t t[32];
            uint16_t e[32];
            ref = 0x2001e;
            if (it->str == GT_RESOLUTION) {
                int i = it->value >= 0 && it->value < set->nres ? it->value : 0;
                swprintf(t, 32, L"%dx%d", set->res[i].w, set->res[i].h);
            } else if (it->str == GT_HUDSIZE)
                swprintf(t, 32, L"%d%%", MENU_HUD_PERCENT(it->value));
            else if (it->str == GT_HUDLAYOUT)
                swprintf(t, 32, L"4:3");
            else
                swprintf(t, 32, L"%dx", 1 << it->value);
            gametext_encode(c->cb, t, e, 32);
            const uint16_t *val = e;
            if (it->str == GT_MSAA && !it->value) val = text_string(c->cb, ref);
            if (it->str == GT_HUDLAYOUT && it->value != TEXT_43)
                val = gametext_string(c->cb, it->value == TEXT_WIDE ? GT_WIDE : GT_STRETCHED);
            wcat(buf, n, val, cap);
        } else
            wcat(buf, n, text_string(c->cb, ref), cap);
    } else
        return 0;
    text_font_measure(f, buf, w, h);
    *x = f->vw * 0.5f - *w * 0.5f;
    return 1;
}

/* a slider's or toggle's two arrows of common image 117, 0.75 z wide and z high (z the size now), at y + 0.18 h; the
 * one +0x14 names lit for 0.1 s after a press */
static void item_arrows(Ctx *c, MenuPage *p, int sel, float x, float y, float w3, float w, float h)
{
    TextFont *f = c->f;
    float sz = f->size, aw = sz * 0.75f;
    uint32_t col[4];
    for (int r = 0; r < 2; r++) {
        uint32_t v = 0xfe404040u;
        if (p->arrow_t < 0.1f && (r == 0 ? p->arrow_dir : !p->arrow_dir) && sel) {
            p->arrow_t += c->m->dt;
            v = 0xfe808080u;
        }
        quad4(col, v);
        if (r == 0)
            text_quad_virtual(c->l, c->cb, IMG_PANEL, x + w3 - aw * 0.8f, y + h * 0.18f, aw, sz, 0.5f, 430.5f, 60, 80, col, 0x207);
        else
            text_quad_virtual(c->l, c->cb, IMG_PANEL, x + w, y + h * 0.18f, aw, sz, 60.5f, 430.5f, -60, 80, col, 0x207);
    }
}

/* x by the item's alignment flags (4 right, 8 left, 0x80 the left half's middle, 0x40 the right edge, else centred) */
static float item_x(uint32_t fl, float W, float w)
{
    if (fl & 4) return (W - w) - W * 0.01f;
    if (fl & 8) return W * 0.01f;
    if (fl & 0x80) return W * 0.5f * 0.5f - w * 0.5f;
    if (fl & 0x40) return W;
    return W * 0.5f - w * 0.5f;
}

static void list_draw(Ctx *c, MenuPage *p)   /* 0x44df50 */
{
    Menu *m = c->m;
    TextFont *f = c->f;
    if (!f) return;
    int n = page_count(m, p);
    float S0 = page_size(p->id), S = S0;
    for (int i = 0; i < n; i++) {
        float s = fit(f, gametext_string(c->cb, p->item[i].str), f->vw - 16, S0, 15);
        if (s < S) S = s;
    }
    float y = page_top(p->id) * f->vh;
    for (int i = 0; i < n; i++) {
        MenuItem *it = &p->item[i];
        uint32_t fl = it->flags;
        int sel = p->cursor == i;
        text_font_size(f, fl & 0x20 ? S * 0.8f : S);
        float si = f->size, w0, h0, w, h;
        const uint16_t *str = gametext_string(c->cb, it->str);
        if (!str) str = (const uint16_t *)L"";
        text_font_measure(f, str, &w0, &h0);
        if (!(fl & 0x800) && sel) {   /* the selected item: 3 more, or 3 cos(4 pi pulse) more */
            float sz = (fl & 0x300) || (fl & 0x10) ? si + 3 : (float)(cos((double)m->pulse * (double)12.566371f) * 3.0 + si);
            text_font_size(f, sz);
        }
        text_font_measure(f, str, &w, &h);
        float off = (h0 - h) * 0.25f, x = item_x(fl, f->vw, w), w3 = 0;
        uint16_t buf[512];
        if (item_value(c, it, str, buf, 512, &w3, &w, &h, &x)) {
            str = buf;
            if (!(m->pulse < k_half && sel)) item_arrows(c, p, sel, x, y, w3, w, h);
        }
        f->colour = page_shadow(p->id);
        if (!((fl & 0x800) && sel && m->pulse < k_half)) {   /* "press a key" blinks */
            float px = x + 2, py = y + off + 2;
            text_font_draw(f, c->l, &px, &py, str);
            f->colour = !(fl & 0x800) && sel && (!(fl & 0x400) || it->value == 1) ? k_sel : page_text(p->id);
            px = x, py = y + off;
            text_font_draw(f, c->l, &px, &py, str);
        }
        if (!(fl & 0x800) && sel) text_font_size(f, si);
        y += page_gap(p->id, f) + cell(f);   /* +0x34 + 0x428a50 */
    }
}

/* 0x473610: the frame, then (in states 3..5 only) the items from the frame's top, a line's height +0x28 apart, at the
 * page's size without fitting; no shadow but a black one 1 off for the labels. The alpha it gives the font is
 * overwritten by the text colour +0x20 before any draw. Not ported: the padlocks of the 0x400 items */
static void list2_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    frame_draw(c, &m->frame);
    if (p->st < 3 || p->st > 5 || !f) return;
    int n = page_count(m, p);
    float S = page_size(p->id), y = (float)frame_top(&m->frame);
    for (int i = 0; i < n; i++) {
        MenuItem *it = &p->item[i];
        uint32_t fl = it->flags;
        int sel = p->cursor == i;
        text_font_size(f, fl & 0x20 ? S * 0.8f : S);
        float si = f->size, w0, h0, w, h;
        const uint16_t *str = gametext_string(c->cb, it->str);
        if (!str) str = (const uint16_t *)L"";
        text_font_measure(f, str, &w0, &h0);
        if (sel) {
            float sz = (fl & 0x300) || (fl & 0x10) ? si + 3 : (float)(cos((double)m->pulse * (double)12.566371f) * 3.0 + si);
            text_font_size(f, sz);
        }
        text_font_measure(f, str, &w, &h);
        float off = (h0 - h) * 0.25f, x = item_x(fl, f->vw, w), w3 = 0;
        uint16_t buf[512];
        if (item_value(c, it, str, buf, 512, &w3, &w, &h, &x)) {
            str = buf;
            if (!(m->pulse < k_half && sel)) item_arrows(c, p, sel, x, y, w3, w, h);
        }
        float d = p->lh * 0.5f - cell(f) * 0.5f;
        y += d;
        if (fl & 0x400) {   /* 0x473e25: the padlock both sides, z x z at the size now (open: texel u 56) */
            uint32_t col[4];
            float z = f->size, u = it->value ? 1.0f : 56.0f;
            quad4(col, 0xfe7f7f7fu);
            text_quad_virtual(c->l, c->cb, IMG_PANEL, (float)((double)x - (double)z * (double)0.8f), y + 6, z, z, u, 184,
                              53, 53, col, 0x107);
            text_quad_virtual(c->l, c->cb, IMG_PANEL, x + w, y + 6, z, z, u, 184, 53, 53, col, 0x107);
        }
        f->colour = k_text;
        if (fl & 2) {   /* a label: a black copy 1 off first */
            float px = x + 1, py = off + y + 1;
            f->colour = k_text & 0xff000000u;
            text_font_draw(f, c->l, &px, &py, str);
            f->colour = k_text;
        }
        if ((fl & 0x400) && it->value) f->colour = sel ? 0xffff5050u : 0xffff3030u;
        if (!(fl & 0x800) && sel && (!(fl & 0x400) || it->value == 0)) f->colour = k_sel;
        float px = x, py = off + y;
        text_font_draw(f, c->l, &px, &py, str);
        f->colour = k_text;
        if (sel) text_font_size(f, si);
        y = y - d + p->lh;
    }
}

/* ---- the pages' own functions ---- */

static void text_at(Ctx *c, float x, float y, const uint16_t *s)   /* 0x446bb0 with its own x, y */
{
    text_font_draw(c->f, c->l, &x, &y, s);
}

/* page 0x2d, ours: the action names, the keys and the controller's buttons in three columns inside the second base's
 * frame, with its clocks and colours. The column is +0x18 (i18); the directions have a key only (the stick or the cross
 * always moves her) */
#define CTL_NAME_X 112.0f
#define CTL_CELL_W 124.0f
#define CTL_Y 240              /* the frame's middle there: thirteen lines need the whole screen (300 elsewhere) */
static float ctl_x(int col) { return col ? 476.0f : 340.0f; }
static int ctl_row(const MenuPage *p) { return p->cursor >= 1 && p->cursor <= MENU_SET_ROWS ? p->cursor - 1 : -1; }
static int ctl_col(const MenuPage *p) { return ctl_row(p) >= MENU_SET_DIRS && p->i18; }

/* a text centred at x (or from x when left), made smaller to fit in max_w, lit when chosen */
static void ctl_text(Ctx *c, const uint16_t *s, float x, float y, float size, float max_w, int left, uint32_t colour)
{
    TextFont *f = c->f;
    float w, h, full = cell(f);
    if (!s) return;
    text_font_size(f, size);
    text_font_measure(f, s, &w, &h);
    if (w > max_w) {
        text_font_size(f, size * max_w / w);
        text_font_measure(f, s, &w, &h);
    }
    y += (full - cell(f)) * 0.5f;
    if (!left) x -= w * 0.5f;
    f->colour = k_shadow;
    text_at(c, x + 1, y + 1, s);
    f->colour = colour;
    text_at(c, x, y, s);
}

static void controls_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    const MenuSettings *set = m->set;
    frame_draw(c, &m->frame);
    if (p->st < 3 || p->st > 5 || !f || !set) return;
    float S = page_size(p->id), y = (float)frame_top(&m->frame);
    float lit = S + (float)(cos((double)m->pulse * (double)12.566371f) * 1.5);
    for (int i = 0; i < p->nitem; i++, y += p->lh) {
        int sel = p->cursor == i, row = i - 1;
        text_font_size(f, S);
        if (i == 0) {   /* the heads, or what is waited for: string 0x22 "Press a key" */
            if (set->wait) {
                ctl_text(c, gametext_string(c->cb, set->wait == 1 ? 0x20022 : GT_BUTTON), 320, y, S, 320, 0, k_sel);
            } else {
                ctl_text(c, gametext_string(c->cb, GT_KEYBOARD), ctl_x(0), y, S, CTL_CELL_W, 0, 0xfe808080u);
                ctl_text(c, gametext_string(c->cb, GT_PAD), ctl_x(1), y, S, CTL_CELL_W, 0, 0xfe808080u);
            }
            continue;
        }
        const uint16_t *s = gametext_string(c->cb, p->item[i].str);
        if (row >= MENU_SET_ROWS) {   /* Defaults, Continue */
            ctl_text(c, s, 320, y, sel ? lit : S, 300, 0, sel ? k_sel : k_text);
            continue;
        }
        ctl_text(c, s, CTL_NAME_X, y, S, ctl_x(0) - CTL_CELL_W * 0.5f - CTL_NAME_X, 1, sel ? k_sel : k_text);
        for (int k = 0; k < (row < MENU_SET_DIRS ? 1 : 2); k++) {
            int on = sel && ctl_col(p) == k;
            uint16_t e[24];
            gametext_encode(c->cb, on && set->wait ? L"..." : set->cell[row][k], e, 24);
            ctl_text(c, e, ctl_x(k), y, on && !set->wait ? lit : S, CTL_CELL_W, 0, on ? k_sel : k_text);
        }
    }
}

static void controls_side(Menu *m, MenuPage *p, int right)
{
    if (ctl_row(p) < MENU_SET_DIRS || p->i18 == right) return;
    p->i18 = right;
    m->pulse = 0;
    snd_menu(0x42);
}

static int32_t controls_confirm(Menu *m, MenuPage *p)
{
    int row = ctl_row(p), col = ctl_col(p);
    if (row < 0) {
        if (p->item[p->cursor].str == GT_DEFAULTS) m->set->changed |= MENU_SET_DEFAULTS;
        return base_confirm(p);
    }
    if (col && !m->set->has_pad) {   /* no controller to press a button of */
        snd_menu(0x43);
        return 0;
    }
    snd_menu(0x3f);
    m->set->wait = 1 + col, m->set->wait_row = row;
    return 0;
}

/* page 0x2c, ours: its items are the view's settings, which may change under it (F11) */
static void graphics_values(MenuPage *p, MenuSettings *s, int store)
{
    int *v[6] = { &s->cur_res, &s->full, &s->vsync, &s->msaa, &s->layout, &s->hud };
    for (int i = 0; i < 6; i++) {
        if (!store) p->item[i].value = *v[i];
        else if (p->item[i].value != *v[i]) *v[i] = p->item[i].value, s->changed |= i < 4 ? MENU_SET_GRAPHICS : MENU_SET_HUD;
    }
}

/* 0x4288f0: a number in string 0x20000's digits (below 0 as 0) */
static void num_str(Ctx *c, int32_t v, uint16_t *num, int cap)
{
    const uint16_t *dg = text_string(c->cb, 0x20000);
    char t[12];
    int k = 0, nt = 0;
    if (v < 0) v = 0;
    do t[nt++] = (char)(v % 10), v /= 10;
    while (v && nt < 11);
    while (nt && k < cap - 1) num[k++] = dg ? dg[(int)t[--nt]] : (uint16_t)('0' + t[--nt]);
    num[k] = 0;
}

/* the slot grid's vtable +0x54: page 3 shows the slots that hold a game (0x4789c0), page 4 all four (0x478a70) */
static int slot_shown(const MenuPage *p, int i) { return p->id == 0x04 || !p->slot_free[i]; }

/* 0x482620: each slot shown, in its frame, from state 2 (fading in over 0.25 s) to 4 (out); before and after, nothing
 * and the font's colour 0. A free slot says "Free"; else the level's name (strings 0x2f2..0x2ff by its index),
 * "Difficulty" and five marks (common image 112, lit up to the difficulty), the seed (images 9 and 47) and the seeds.
 * The cursor's slot is brighter */
static void slots_text(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    float k;
    switch (p->gst) {
    case 2: k = p->gt * 4; break;
    case 3: k = 1; break;
    case 4: k = 1 - p->gt * 4; break;
    default: f->colour = 0; return;
    }
    uint32_t col[4];
    for (int i = 0; i < SAVE_SLOTS; i++) {
        if (!slot_shown(p, i)) continue;
        const MenuFrame *F = &p->slot[i];
        const SaveProgress *g = &m->save.slot[i];
        uint32_t A, text, shadow;
        if (i == p->cursor) {
            A = (uint32_t)ftol((float)(k * 254.0f)) << 24;
            text = A | 0x7f747e, shadow = A | 0x241135;
        } else {
            A = (uint32_t)ftol((float)(k * 177.8f)) << 24;
            text = A | 0x7f676f, shadow = A | 0x4b1828;
        }
        int left = frame_left(F), top = frame_top(F), width = frame_width(F->wkind);
        float x = (float)left + 20, y = (float)top, w, h;
        if (save_slot_free(g)) {   /* 0x482733 */
            const uint16_t *s = text_string(c->cb, 0x20044);
            text_font_size(f, fit(f, s, (float)width - 16, 25, 10));
            text_font_measure(f, s, &w, &h);
            f->colour = shadow;
            text_at(c, x + 1, y + 1, s);
            f->colour = text;
            text_at(c, x, y, s);
            continue;
        }
        uint32_t name = g->level >= 0 && g->level <= 13 ? 0x202f2u + (uint32_t)g->level : 0x202f2u;
        const uint16_t *s = text_string(c->cb, name), *sd = text_string(c->cb, 0x20054);
        float S = fit(f, s, (float)width - 16, 20, 10);
        text_font_size(f, S);
        text_font_measure(f, s, &w, &h);
        f->colour = shadow;
        text_at(c, x + 1, y + 1, s);
        f->colour = text;
        text_at(c, x, y, s);
        text_font_size(f, S);
        text_font_measure(f, sd, &w, &h);
        y = (float)top + 40;
        f->colour = shadow;
        text_at(c, x + 1, y + 1, sd);
        f->colour = text;
        text_at(c, x, y, sd);
        for (int j = 0; j < 5; j++) {   /* 0x482a50 */
            quad4(col, g->difficulty >= j ? 0xfe808080u : 0xbe101010u);
            text_quad_virtual(c->l, c->cb, IMG_LEVEL, (float)(left + width) - 180 + (float)j * 32, (float)top + 40, 32, 32,
                              0, 0, 64, 64, col, 0x107);
        }
        quad4(col, 0xfebbbbbbu);
        text_quad_virtual(c->l, c->cb, IMG_GLOW, (float)left + 40 - 34, (float)top + 80 - 34, 100, 100, 0, 0, 128, 128, col,
                          0x207);
        quad4(col, 0xfe808080u);
        text_quad_virtual(c->l, c->cb, IMG_SEED, (float)left + 40, (float)top + 80, 32, 32, 0, 0, 64, 64, col, 0x107);
        uint32_t t2 = text, s2 = shadow;
        if (i == p->cursor) s2 = A | 0x8b1828, t2 = A | 0x7f676f;
        uint16_t num[16];
        num_str(c, g->seeds, num, 16);
        text_font_size(f, S + 20);
        text_font_measure(f, sd, &w, &h);   /* "Difficulty" again, unused */
        x = (float)left + 90, y = (float)top + 70;
        f->colour = s2;
        text_at(c, x + 1, y + 1, num);
        f->colour = t2;
        text_at(c, x, y, num);
        f->colour = (uint32_t)ftol((float)(k * 254.0f)) << 24;
    }
}

/* 0x4824b0: the four slots' frames, their text, then the heading (vtable +0x58: page 3 "Select a game", page 4
 * "Create a save game") at size 30 fitted to the width, centred 16 below the middle, in the alpha the slots left */
static void slots_draw(Ctx *c, MenuPage *p)
{
    TextFont *f = c->f;
    for (int i = 0; i < SAVE_SLOTS; i++) frame_draw(c, &p->slot[i]);
    if (!f) return;
    slots_text(c, p);
    const uint16_t *s = text_string(c->cb, p->id == 0x03 ? 0x2002c : 0x2002b);
    float w, h;
    text_font_size(f, fit(f, s, f->vw, 30, 10));
    text_font_measure(f, s, &w, &h);
    float x = f->vw * 0.5f - w * 0.5f, y = f->vh * 0.5f - cell(f) * 0.5f + 16;
    f->colour = (f->colour & 0xff000000u) | (page_shadow(p->id) & 0xffffffu);
    text_at(c, x + 2, y + 2, s);
    f->colour = (f->colour & 0xff000000u) | (k_sel & 0xffffffu);
    text_at(c, x, y, s);
}

/* 0x473050, the message pages' draw: a black quad of alpha [0x5349ec] x 51 ([0x5349ec] is only ever 0), then the list */
static void msg_draw(Ctx *c, MenuPage *p)
{
    uint32_t col[4];
    quad4(col, 0);
    text_quad_int(c->l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, col, 0x107);
    list_draw(c, p);
}

/* page 0x24's draw 0x476ba0: the level image 5 over the screen, then four flags and names of the level image 4, the
 * chosen one (+0x18) opaque, the others at alpha 0x80 */
static void lang_draw(Ctx *c, MenuPage *p)
{
    static const float v[4] = { 2.5f, 86.5f, 170.5f, 212.5f };   /* the switch 0x476d00 */
    uint32_t col[4];
    if (p->b1c) return;   /* +0x1c == 1 */
    quad4(col, 0xfe808080u);
    text_quad_cover(c->l, c->lb, 5, 0, 0, 0x1ff, 0x200, -383, col, 0x107);
    float y = 148;
    for (int i = 0; i < 4; i++) {
        quad4(col, p->i18 != i ? 0x80808080u : 0xfe808080u);
        text_quad_virtual(c->l, c->lb, 4, 220, y, 69.6f, 50.4f, 38.5f, v[i], 57, 41, col, 0x107);
        text_quad_virtual(c->l, c->lb, 4, 309.6f, y, 187.2f, 50.4f, 100.5f, v[i], 155, 41, col, 0x107);
        y += 60.4f;   /* 0x4beb94 */
    }
}

/* page 1's draw 0x4753f0: the panel's pictures, logo and title coming in. State 0 (2 s): the panel slides in over
 * 1 s, the logo and the title fade in over 0.5 s, the pictures slide in over 0.5 s; state 1 (0.5 s): a flash of the
 * level images 1 and 2 added over them; state 2: the pictures bob (clock A, reset at its start). Then three lines of
 * strings 0x382..0x384 at size 16 (0x475e70). States 3 and 4 are never set */
static void page1_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextList *l = c->l;
    float k = 1, mv = 1, c0 = 1, c1 = -0.31368199f;   /* 0xbea09aed: cos[358], A = 0's second picture */
    uint32_t col = 0xfe808080u, flash = 0, q[4];
    sync_clock(m);
    if (m->sync & 4) {   /* the state and clock the original drew with: its clock is read after this frame's dt */
        p->st = m->sync_st, p->t = m->sync_t - m->dt;
        m->sync &= ~4;
    }
    switch (p->st) {
    case 0:
        p->t += m->dt;
        if (p->t < 1) k = p->t, mv = 0, col = 0;
        else if (p->t < 1.5f) {
            int32_t a = ftol((p->t - 1) * 2 * 255);
            col = a < 0x7f ? (uint32_t)a << 25 | (uint32_t)a << 16 | (uint32_t)a << 8 | (uint32_t)a : 0xfe808080u;
            mv = 0;
        } else if (p->t < 2) mv = ((p->t - 1) - 0.5f) * 2;
        else p->st = 1, p->t = 0;
        break;
    case 1:
        p->t += m->dt;
        if (p->t < 0.5f) {
            int32_t a = ftol(p->t * 2 * 255);
            if (a > 0x7f) a = 0xff - a;
            flash = 0xfe000000u | (uint32_t)a << 16 | (uint32_t)a << 8 | (uint32_t)a;
        } else
            p->st = 2, p->t = 0, m->clock_a = 0;
        break;
    case 2: {
        const float *cs = hud_cos_table();
        c0 = cs[ftol(m->clock_a * 716.8f) & 0x1ff];
        c1 = cs[ftol((m->clock_a + 0.5f) * 716.8f) & 0x1ff];
        p->t += m->dt;
        break;
    }
    case 3: p->t += m->dt; break;
    case 4: p->t += m->dt; return;
    }
    panel(c, 0, 0, 0);
    float kp = 1 - k;
    const float xy[4][2] = { { 640 + kp * 329, 301.9f }, { 212.300018f + kp * 427.699982f, 301.9f }, { 212.300018f + kp * 427.699982f, 480 },
                             { 640 + kp * 329, 480 } };
    const float st[4][2] = { { 375, 184 }, { 375, 511 }, { 511, 511 }, { 511, 184 } };
    const TextBank *cb = c->cb, *lb = c->lb;
    int wide = 2 * (int)lrintf(text_side(l));   /* ours, as the panel's */
    quad4(q, 0xaa808080u);
    text_anchor(l, 1, 1);
    text_quad_free(l, cb, IMG_PANEL, xy, st, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_free(l, lb, 2, xy, st, q, 0x207);
    int bx = -ftol(kp * 379.599976f);
    if (wide) bx = -ftol(kp * (380.0f + (float)wide));
    quad4(q, 0xfe808080u);
    text_anchor(l, -1, 1);
    text_quad_int(l, cb, IMG_PANEL, bx, 480 - 150, 380 + wide, 150, 220, 67, 292, 115, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 2, bx, 480 - 150, 380 + wide, 150, 220, 67, 292, 115, q, 0x207);
    int by = -ftol(kp * 124);
    text_anchor(l, -1, -1);
    quad4(q, 0x80808080u);
    text_quad_int(l, cb, IMG_PANEL, 0, by, 640 + wide, 124, 0, 182, -512, -116, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 2, 0, by, 640 + wide, 124, 0, 182, -512, -116, q, 0x207);
    int dy = ftol(c0 * 20), dx = ftol((1 - mv) * 250);
    text_anchor(l, -1, 0);
    quad4(q, 0xfe808080u);
    text_quad_int(l, lb, 0, -20 - dx, dy + 130, 256, 157, 298, 0, 213, 131, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, -20 - dx, dy + 130, 256, 157, 298, 0, 213, 131, q, 0x207);
    text_anchor(l, 0, 0);
    int img = m->lang == 0 ? 6 : m->lang == 2 ? 10 : m->lang == 3 ? 9 : 0, lx = 320 - 313 / 2;
    quad4(q, col);
    text_quad_int(l, lb, img, lx, 60, 313, 175, 0, 0, img ? 255 : 261, img ? 255 : 146, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, lx, 60, 313, 175, 0, 0, 261, 146, q, 0x207);
    int dy2 = ftol((1 - c1) * 20);
    text_anchor(l, 1, 0);
    quad4(q, 0xfe808080u);
    text_quad_int(l, lb, 0, dx + 390, dy2 + 15, 383, 239, 0, 147, 319, 199, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, dx + 390, dy2 + 15, 383, 239, 0, 147, 319, 199, q, 0x207);
    text_anchor(l, 0, 0);
    TextFont *f = c->f;
    if (!f) return;
    uint32_t a = col & 0xff000000u;
    const uint16_t *s = text_string(f->b, 0x2005e);
    float w, h;
    if (s) {
        text_font_size(f, 30);
        text_font_measure(f, s, &w, &h);
        float x = f->vw * 0.5f - w * 0.5f, px = x + 2, py = 242;
        f->colour = a | 0x432449u;
        text_font_draw(f, l, &px, &py, s);
        px = x, py = 240;
        f->colour = a | 0x7f747eu;
        text_font_draw(f, l, &px, &py, s);
    }
    text_font_size(f, 16);   /* 0x475e70(col) */
    float y = 360;
    for (int i = 0; i < 3; i++) {
        s = text_string(f->b, 0x20382u + (uint32_t)i);
        if (!s) continue;
        text_font_measure(f, s, &w, &h);
        float x = f->vw * 0.5f - w * 0.5f, px = x + 2, py = y + 2;
        f->colour = a | 0x432449u;
        text_font_draw(f, l, &px, &py, s);
        px = x;
        f->colour = a | 0x7f747eu;
        text_font_draw(f, l, &px, &y, s);
        y = h + y + 2;
    }
}

/* page 0x1a's draw 0x477630: coming from the game (state 0) a white flash over 0.4 s, held to 0.6 s, then fading
 * as the page shows; Continue chosen (state 2) the flash again, then (state 3) the frame goes and update returns 3.
 * Otherwise: the backdrop, the panel's sparkles and panel, the second base's list, and its fade */
static void pause_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    float dt = m->dt;
    switch (p->pst) {
    case 0:
        p->pt += dt;
        if (p->pt < 0.6f) {
            if (!p->pflash) fade_start(&p->pfade, 0.4f, 1, 0xffffffu), p->pflash = 1;
            fade_draw(&p->pfade, c->l, dt);
            p->st = 0;
            return;
        }
        if (p->pflash) fade_start(&p->pfade, 0.4f, 0, 0xffffffu), p->pflash = 0;
        if (!(p->pt < 1)) p->pst = 1;
        break;
    case 1:
        if (p->st == 5 && p->cursor == 0) p->pst = 2, p->pt = 0;
        break;
    case 2:
        p->pt += dt;
        if (p->pt > 0.4f) {
            if (p->pt < 1) {
                if (!p->pflash) p->pflash = 1, fade_start(&p->pfade, 0.4f, 1, 0xffffffu);
            } else if (p->pflash)
                p->pflash = 0, p->pst = 3, fade_start(&p->pfade, 0.4f, 0, 0xffffffu);
            p->st = 0;
        }
        break;
    case 3:
        p->pt += dt;
        if (1.80000007f - k_b2 < p->pt) p->st = 7, frame_fade_out(&m->frame, 0, 0.001f);
        fade_draw(&p->pfade, c->l, dt);
        return;
    }
    menu_draw_backdrop(c->l, c->cb);
    panel(c, 0, 0, 1);
    list2_draw(c, p);
    fade_draw(&p->pfade, c->l, dt);
}

/* a string of the common bank, or an empty one */
static const uint16_t *cstr(Ctx *c, uint32_t id)
{
    static const uint16_t none[1] = { 0 };
    const uint16_t *s = text_string(c->cb, id);
    return s ? s : none;
}

/* text centred across the screen (W / 2 - w / 2): its shadow at (x + 2, y + 2), then the text at (x, y); y is top, or
 * top - the text's height when up */
static void title(Ctx *c, const uint16_t *s, float size, float top, int up, uint32_t shadow, uint32_t colour)
{
    TextFont *f = c->f;
    float w, h;
    text_font_size(f, size);
    text_font_measure(f, s, &w, &h);
    float x = f->vw * 0.5f - w * 0.5f, y = up ? top - h : top;
    f->colour = shadow;
    text_at(c, x + 2, y + 2, s);
    f->colour = colour;
    text_at(c, x, y, s);
}

/* string 0x15 (a quote), the level's name, string 0x15, at the size 0x44f5e0 fits in 500 (50 at most, 10 at least),
 * centred above y (pages 0x20 and 0x21) */
static void level_title(Ctx *c, uint32_t name, float bottom)
{
    uint16_t buf[160];
    int n = wcat(buf, 0, cstr(c, 0x20015), 160);
    n = wcat(buf, n, cstr(c, name), 160);
    wcat(buf, n, cstr(c, 0x20015), 160);
    float size = fit(c->f, buf, 500, 50, 10);
    title(c, buf, size, bottom, 1, 0xff4b1828u, 0xff7f676fu);
}

/* 0x477d30, page 0x21's draw: a count step every 0.01 s while seeds are left (with confirm held 11 at a time: the last
 * can go below 0, and the total past the progress's); every seventh (fourth when fast) the big seed's pulse starts
 * (+0x1c = 0) with a burst of the HUD's particles (0x4941c0(280, 190, 2000, 230, 350, 0)) and a pickup sound of a
 * rising step (0x20 + +0x38, from the time [0x50d174]+0x20). Then the HUD's particles (0x472d80(0)), the small glow and seed with "x" and the count at size 30, the big glow and
 * seed at the scale, the total at size 60 and the level's name */
static void tally_draw(Ctx *c, MenuPage *p)
{
    TextList *l = c->l;
    TextFont *f = c->f;
    uint32_t col[4];
    if (p->tk > 0.01f && p->left > 0) {
        if (p->ticks >= (p->fast != 0 ? 4 : 7)) p->ticks = 0;
        if (p->ticks == 1) {   /* the burst: its sound a step up when the last was less than 1 s ago, else 0 */
            if (c->m->hud) hud_dash_seed(c->m->hud, 280, 190, 2000, 230, 350, 0);   /* 0x4941c0 */
            float now = (float)snd_now();
            p->tp = 0;
            p->bstep = now > p->blast && now - p->blast < 1.0f && p->bstep + 1 < 7 ? p->bstep + 1 : 0;
            p->blast = now;
            snd_menu(snd_event_sample(0x20 + p->bstep));
        }
        p->tk = 0;
        if (p->fast != 0) p->left -= 10, p->total += 10;
        p->ticks++, p->left--, p->total++;
    }
    if (c->m->hud) hud_dash_page(c->m->hud, l, c->cb, c->lb, 0, c->dt);   /* 0x477e57 */
    quad4(col, 0xfe808080u);
    text_quad_virtual(l, c->cb, IMG_GLOW, 212, 142, 128, 128, 0, 0, 128, 128, col, 0x207);
    text_quad_virtual(l, c->cb, IMG_SEED, 260, 190, 32, 32, 0, 63, 64, -64, col, 0x107);
    float g = p->scale * 256, sd = p->scale * 64;
    text_quad_virtual(l, c->cb, IMG_GLOW, 232 - p->scale * 128, 342 - p->scale * 128, g, g, 0, 0, 128, 128, col, 0x207);
    text_quad_virtual(l, c->cb, IMG_SEED, 232 - p->scale * 32, 342 - p->scale * 32, sd, sd, 0, 63, 64, -64, col, 0x107);
    if (!f) return;
    uint16_t buf[64], num[16];
    const uint16_t *sp = cstr(c, 0x20018);
    int n = wcat(buf, 0, cstr(c, 0x20319), 64);   /* "x", a space (string 0x18's second code), the count */
    n = wcat1(buf, n, sp[0] ? sp[1] : 0x20, 64);
    num_str(c, p->left, num, 16);
    wcat(buf, n, num, 64);
    text_font_size(f, 30);
    f->colour = 0xff241135u;
    text_at(c, 302, 187, buf);
    f->colour = 0xff7f747eu;
    text_at(c, 300, 185, buf);
    num_str(c, p->total, num, 16);   /* the debug line "L %d/%d" (0x42de10) is not written */
    text_font_size(f, 60);
    f->colour = 0xff8b1828u;
    text_at(c, 282, 302, num);
    f->colour = 0xff7f676fu;
    text_at(c, 280, 300, num);
    level_title(c, p->name, 140);
}

/* 0x471260, the credits of page 0x1f: the table 0x4cf770 (the object 0x559e44, vtable 0x4beac8: the table 0x471710,
 * the count 0x471210 = 79) of 0x18 bytes {string or picture, scale, colour, w, h, flags}. All 79 are text lines
 * (flags 9: text, right-aligned) in 0xfeffffff, the strings 0x32f..0x365 and 0x367..0x37e. Flags 2 (a picture of the
 * level bank, w x h by the scale, through 0x421a20) and the other alignments (4 x 32, 0x10 centred, 0x20 / 0x40 about a
 * quarter / three quarters of the width) are in the code but in no entry, so they are not ported.
 * The scroll ([0x559e4c]) goes up by the frame's dt ([0x50d174]+0x28) x 25; the first line's top is 480 - scroll. For
 * each line: it is shown unless its top is above -(a line's height at size 39); past 512 the loop stops. A line that
 * starts with string 0xb's code takes its size from the next code (string 2's: 1.5, 3's: 1.1, 4's, 5's and 8's: 1.3,
 * 9's: 0.7, else 0.8; the two codes are not drawn), else 0.8; the size is that x 26. Its shadow 0xff000000 at
 * (x + 1, y + 1), the text at x = 640 - w - 32; the next line a line's height and the gap lower. When no line was
 * shown the scroll starts again and [0x559e50] tells the page they have all gone by */
static void credits(Ctx *c, float dt)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    if (!f) return;
    m->scroll += dt * 25;
    float y = 480 - m->scroll;
    f->colour = 0xfeffffffu;
    int any = 0;
    static const struct { uint32_t code; float k; } sizes[] = {
        { 0x20002, 1.5f }, { 0x20003, 1.1f }, { 0x20004, 1.3f }, { 0x20005, 1.3f }, { 0x20008, 1.3f }, { 0x20009, 0.7f } };
    const uint16_t *esc = cstr(c, 0x2000b);
    for (int i = 0; i < 79; i++) {
        uint32_t id = 0x2032fu + (uint32_t)i + (i >= 55);   /* string 0x366 is skipped */
        int shown = 1;
        text_font_size(f, 39);
        if (-cell(f) > y) shown = 0;
        else any = 1;
        if (y > 512) break;
        const uint16_t *s = cstr(c, id);
        float k = 0.8f;
        if (s[0] && esc[0] && s[0] == esc[1]) {
            for (int j = 0; j < 6; j++) {
                const uint16_t *e = cstr(c, sizes[j].code);
                if (e[0] && s[1] == e[1]) { k = sizes[j].k; break; }
            }
            s += s[1] ? 2 : 1;
        }
        text_font_size(f, k * 26);
        float w, h;
        text_font_measure(f, s, &w, &h);
        float x = 640.0f - w - 32.0f;
        if (shown) {
            f->colour = 0xff000000u;
            text_at(c, x + 1, y + 1, s);
            f->colour = 0xfeffffffu;
            text_at(c, x, y, s);
        }
        y = gap(f) + cell(f) + y;
    }
    if (!any) m->scroll = 0, m->scroll_done = 1;
    else m->scroll_done = 0;
}

/* 0x478610, page 0x1f's update (its draw: the list is never drawn). The slideshow: a picture of the level bank
 * (LvlMenu's 0x0b..0x20) held 5 s, then the next fading in over it in 0.7 s (alpha fistp(t / 0.7 x 254)), from 0x20
 * back to 0x0b; both 640 x 480, texels (0, 0) + (512, 383). Image 0's (0, 147) + (378, 199) at 302 x 159 flies from
 * x 1200 to the left at 150 a second, bobbing by 30 (1 - cos) at y 120, round again after 20 s. Then the credits;
 * confirm returns 3 (and clears the particles, 0x472e10(-1)). Once the credits have gone by the picture holds again
 * from 0 */
static int32_t end_update(Ctx *c, MenuPage *p, float dt)
{
    Menu *m = c->m;
    uint32_t col[4];
    p->fly += dt;
    p->show += dt;
    if (p->hold == 0) {
        if (p->show >= 0.7f) {
            p->hold = 1;
            p->pic = p->pic_next;
            p->alpha = 0;
            p->show = 0;
            if (++p->pic_next > 0x20) p->pic_next = 0x0b;
        } else
            p->alpha = ftol((float)((double)p->show * (double)1.4285715f * 254.0));
    } else if (p->show > 5) {
        p->hold = 0;
        p->show = 0;
    }
    quad4(col, 0xfe808080u);
    text_quad_cover(c->l, c->lb, p->pic, 0.5f, 0, 0, 512, 383, col, 0x107);
    if (p->alpha > 0) {
        quad4(col, (uint32_t)p->alpha << 24 | 0x808080u);
        text_quad_cover(c->l, c->lb, p->pic_next, 0.5f, 0, 0, 512, 383, col, 0x107);
    }
    int idx = ftol((p->fly + 0.5f) * 256) & 0x1ff;
    float cs = hud_cos_table()[idx], s = p->fly * 0.1f;
    if (p->fly > 20) p->fly = 0;
    int dy = ftol((1 - cs) * 30), dx = ftol(s * 1500);
    quad4(col, 0xfe808080u);
    text_quad_int(c->l, c->lb, 0, 1200 - dx, 120 + dy, 302, 159, 0, 147, 378, 199, col, 0x107);
    credits(c, dt);
    if (c->keys & MENU_KEY(6)) {
        if (m->hud) hud_dash_clear(m->hud, -1);   /* 0x47887c */
        return 3;
    }
    p->secs += dt;   /* the debug line "Sec %f, Sprite #%d" (0x42de10) is not written */
    if (m->scroll_done) p->secs = 0, p->hold = 1, p->show = 0;
    return 0;
}

/* page 0x20's characters at (x, 250) through the HUD's 0x457c10: entry i of the six, 27 when it is not open */
static void chr_sprite(Ctx *c, const MenuPage *p, int i, float x, float s, uint32_t colour)
{
    i = ((i % 6) + 6) % 6;
    hud_sprite(c->l, c->cb, x, 250, p->ch[i].open ? p->ch[i].sprite : 27, s, s, colour, 0x107);
}

/* 0x476200, page 0x20's draw: the panel (0, 0, 1, 0); "Character selection" at size 50 (y 110); the characters, still
 * (the one shown at 320 and 1.4 times, the others at 220 and 420 half seen) or sliding by the offset k = |+0x6c| / 100
 * (alpha a = 128 k: one fades in, one out, two move); the arrow pressed, 66 x 88 at 4 px up and left, then both
 * arrows (common image 117, 60 x 80); the name at size 30 (y 330), red when not open, with the padlock (or the tick) both sides of
 * it; the level's name */
static void chr_draw(Ctx *c, MenuPage *p)
{
    TextList *l = c->l;
    TextFont *f = c->f;
    uint32_t col[4];
    panel(c, 0, 0, 1);
    if (!f) return;
    title(c, cstr(c, 0x2005f), 50, 110, 0, 0xff241135u, 0xff7f747eu);
    int cur = p->chr, a0 = p->off < 0 ? -p->off : p->off;
    float k = (float)((double)a0 * (double)0.01f);
    uint32_t a = (uint32_t)ftol((float)((double)k * 128)) << 24;
    float x = (float)p->off;
    switch (p->slide) {
    case 0:
        chr_sprite(c, p, cur - 1, 220, 1, 0x80808080u);
        chr_sprite(c, p, cur + 1, 420, 1, 0x80808080u);
        chr_sprite(c, p, cur, 320, 1.4f, 0xfe808080u);
        break;
    case 2:   /* to the right one: the one after it fades in at 420, the left one out, they move left */
        chr_sprite(c, p, cur + 2, 420, k, a + 0x808080u);
        chr_sprite(c, p, cur - 1, 220, 1 - k, 0x80808080u - a);
        chr_sprite(c, p, cur + 1, x + 420, k * 0.4f + 1, a + 0x80808080u);
        chr_sprite(c, p, cur, x + 320, 1.4f - k * 0.4f, 0xfe808080u - a);
        quad4(col, 0xfe404040u);
        text_quad_int(l, c->cb, IMG_PANEL, 466, 216, 66, 88, 60, 430, -60, 80, col, 0x207);
        break;
    case 1:   /* to the left one */
        chr_sprite(c, p, cur - 2, 220, k, a + 0x808080u);
        chr_sprite(c, p, cur - 1, x + 320 - 100, k * 0.4f + 1, a + 0x80808080u);
        chr_sprite(c, p, cur + 1, 420, 1 - k, 0x80808080u - a);
        chr_sprite(c, p, cur, x + 320, 1.4f - k * 0.4f, 0xfe808080u - a);
        quad4(col, 0xfe404040u);
        text_quad_int(l, c->cb, IMG_PANEL, 106, 216, 66, 88, 0, 430, 60, 80, col, 0x207);
        break;
    }
    quad4(col, 0xfe404040u);
    text_quad_int(l, c->cb, IMG_PANEL, 110, 220, 60, 80, 0, 430, 60, 80, col, 0x207);
    text_quad_int(l, c->cb, IMG_PANEL, 470, 220, 60, 80, 60, 430, -60, 80, col, 0x207);
    /* the name: the pen moves over it, so the second mark is at its end */
    const uint16_t *s = cstr(c, p->ch[cur].str);
    float w, h;
    text_font_size(f, 30);
    text_font_measure(f, s, &w, &h);
    float tx = f->vw * 0.5f - w * 0.5f, ty = 330;
    f->colour = 0xff4b1828u;
    text_at(c, tx + 2, ty + 2, s);
    int open = p->ch[cur].open;
    f->colour = open ? 0xff7f676fu : 0xffff3030u;
    float px = tx, py = ty;
    text_font_draw(f, l, &px, &py, s);
    float u = open ? 56 : 1;
    quad4(col, 0xfe7f7f7fu);
    text_quad_virtual(l, c->cb, IMG_PANEL, px - w - 26, ty + 6, 30, 30, u, 184, 53, 53, col, 0x107);
    text_quad_virtual(l, c->cb, IMG_PANEL, px, ty + 6, 30, 30, u, 184, 53, 53, col, 0x107);
    level_title(c, p->name, 110);
}

/* the up and down arrows of pages 0x26 and 0x25: common image 117's arrow turned a quarter, additive, 80 x 60 at x
 * 280; the lower one (top y0) lit 0.1 s after a press down, the upper one (top y1) after a press up */
static void ud_arrows(Ctx *c, float y0, float y1, float t, int up)
{
    uint32_t col[4];
    const float lo[4][2] = { { 280, y0 }, { 360, y0 }, { 360, y0 + 60 }, { 280, y0 + 60 } };
    const float lst[4][2] = { { 60, 430 }, { 60, 510 }, { 0, 510 }, { 0, 430 } };
    quad4(col, t < 0.1f && !up ? 0xfe808080u : 0xfe404040u);
    text_quad_free(c->l, c->cb, IMG_PANEL, lo, lst, col, 0x207);
    const float hi[4][2] = { { 280, y1 }, { 360, y1 }, { 360, y1 + 60 }, { 280, y1 + 60 } };
    const float hst[4][2] = { { 0, 430 }, { 0, 510 }, { 60, 510 }, { 60, 430 } };
    quad4(col, t < 0.1f && up ? 0xfe808080u : 0xfe404040u);
    text_quad_free(c->l, c->cb, IMG_PANEL, hi, hst, col, 0x207);
}

/* a name at size 30 centred at y (its shadow at +2, +2 in 0xff4b1828), red when locked, with a padlock (open: the
 * tick, texel u 56) both sides of it: pages 0x26 and 0x25 */
static void locked_name(Ctx *c, const uint16_t *s, float y, int locked)
{
    TextFont *f = c->f;
    uint32_t col[4];
    float w, h;
    text_font_size(f, 30);
    text_font_measure(f, s, &w, &h);
    float x = f->vw * 0.5f - w * 0.5f;
    f->colour = 0xff4b1828u;
    text_at(c, x + 2, y + 2, s);
    f->colour = locked ? 0xffff3030u : 0xff7f676fu;
    float px = x, py = y, u = locked ? 1.0f : 56.0f;
    text_font_draw(f, c->l, &px, &py, s);
    quad4(col, 0xfe7f7f7fu);
    text_quad_virtual(c->l, c->cb, IMG_PANEL, (float)((double)px - w - 26), y + 6, 30, 30, u, 184, 53, 53, col, 0x107);
    text_quad_virtual(c->l, c->cb, IMG_PANEL, px, y + 6, 30, 30, u, 184, 53, 53, col, 0x107);
}

/* 0x4749d0, page 0x26's draw (no item list): the panel (0, 0, 1, 0); the level's picture (LvlMenu.rck 33..40 the
 * story levels, 41..46 the mini-games) at (60, 120); the arrows up and down; the level's name, red with a padlock
 * while it is past the progress's level at difficulty 0; the arrows left and right of the difficulty and its five
 * marks (a padlock on each past the highest allowed); "Difficulty" at size 40 and string 0x45 at size 50 */
static void select_draw(Ctx *c, MenuPage *p)
{
    static const int pic[14] = { 33, 41, 34, 42, 35, 43, 36, 37, 44, 38, 45, 39, 46, 40 };   /* 0x475260 */
    TextList *l = c->l;
    uint32_t col[4];
    panel(c, 0, 0, 1);
    int cur = p->cursor >= 0 && p->cursor < p->nitem ? p->cursor : 0;
    uint32_t idx = p->item[cur].str - 0x202f2u;
    quad4(col, 0xfe808080u);
    if (idx <= 13) text_quad_int(l, c->lb, pic[idx], 60, 120, 160, 160, 0, 0, 127, 127, col, 0x107);
    ud_arrows(c, 190, 110, p->t_ud, p->ud);
    if (!c->f) return;
    locked_name(c, cstr(c, p->item[cur].str), 155, p->slevel < p->cursor && p->sdiff == 0);
    quad4(col, p->t_lr < 0.1f && !p->lr ? 0xfe808080u : 0xfe404040u);
    text_quad_virtual(l, c->cb, IMG_PANEL, 130, 320, 59.5f, 79.5f, 0.5f, 430.5f, 59.5f, 79.5f, col, 0x207);
    quad4(col, p->t_lr < 0.1f && p->lr ? 0xfe808080u : 0xfe404040u);
    text_quad_virtual(l, c->cb, IMG_PANEL, 450, 320, 59.5f, 79.5f, 60.5f, 430.5f, -59.5f, 79.5f, col, 0x207);
    for (int j = 0; j < 5; j++) {
        float x = (float)j * 50 + 195;
        quad4(col, p->schosen >= j ? 0xfe808080u : 0xbe101010u);
        text_quad_virtual(l, c->cb, IMG_LEVEL, x, 333, 50, 50, 0, 0, 64, 64, col, 0x107);
        if (j > p->smax) {
            quad4(col, 0xfe7f7f7fu);
            text_quad_virtual(l, c->cb, IMG_PANEL, x, 333, 30, 30, 1, 184, 53, 53, col, 0x107);
        }
    }
    title(c, cstr(c, 0x20054), 40, 260, 0, 0xff241135u, 0xff7f747eu);
    title(c, cstr(c, 0x20045), 50, 60, 0, 0xff241135u, 0xff7f747eu);
}

/* 0x476f60, page 0x29's draw: the sparkles; the clock B (with the last base update's dt) fades the level image 3 in
 * to alpha 0xaa over 0.3 s at (300, 170); the warning (strings 0x2ec.. at size 30, centred from y 100), or the
 * recipe's page (fifteen lines of strings 0x1e9 + 45 recipe + 15 page at size 20 from (80, 50)) with its arrows: the
 * one pressed bigger and lit for 0.1 s, the left one dark on the first page, the right one on the last. A line's
 * shadow is 1 off; a line goes 0.8 of a cell down */
static void recipe_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    TextList *l = c->l;
    uint32_t col[4];
    panel(c, 0, 0, 0);
    if (!f) return;
    m->clock_b += m->dt;
    quad4(col, m->clock_b < 0.3f ? (uint32_t)ftol((float)((double)m->clock_b * (double)3.3333333f * 170)) << 24 | 0x808080u
                                 : 0xaa808080u);
    text_quad_int(l, c->lb, 3, 300, 170, 255, 255, 0, 0, 255, 255, col, 0x107);
    float y = 50;
    if (p->rst == 0) {
        y = 100;
        for (int i = 0; i < 6; i++) {
            const uint16_t *s = cstr(c, 0x202ecu + (uint32_t)i);
            float w, h;
            text_font_size(f, 30);
            text_font_measure(f, s, &w, &h);
            float x = f->vw * 0.5f - w * 0.5f;
            f->colour = 0xfe4b1828u;
            text_at(c, x + 1, y + 1, s);
            f->colour = 0xfe7f676fu;
            text_at(c, x, y, s);
            y = (float)((double)cell(f) * (double)0.8f + y);
        }
        return;
    }
    uint32_t base = 0x201e9u + (uint32_t)(45 * p->recipe + 15 * p->rpage);
    for (int i = 0; i < 15; i++) {
        const uint16_t *s = cstr(c, base + (uint32_t)i);
        text_font_size(f, 20);
        f->colour = 0xfe4b1828u;
        text_at(c, 81, y + 1, s);
        f->colour = 0xfe7f676fu;
        text_at(c, 80, y, s);
        y = (float)((double)cell(f) * (double)0.8f + y);
    }
    float sl = 1.3f, sr = 1.3f;
    uint32_t cl = 0xfe404040u, cr = 0xfe404040u;
    if (p->rt < 0.1f) {
        p->rt += m->dt;
        if (p->rdir) cr = 0xfe808080u, sr = 1.4f;
        else cl = 0xfe808080u, sl = 1.4f;
    } else if (p->rpage == 0)
        cl = 0xfe101010u;
    else if (p->rpage == p->rlast)
        cr = 0xfe101010u;
    quad4(col, cl);
    text_quad_int(l, c->cb, IMG_PANEL, 50 - ftol(sl * 30), 240 - ftol(sl * 40), ftol(sl * 60), ftol(sl * 80), 0, 430, 60, 80,
                  col, 0x207);
    quad4(col, cr);
    text_quad_int(l, c->cb, IMG_PANEL, 590 - ftol(sr * 30), 240 - ftol(sr * 40), ftol(sr * 60), ftol(sr * 80), 60, 430, -60,
                  80, col, 0x207);
}

/* 0x474150, page 0x25's draw: the panel (0, 0, 1, 0); the level image 0's two pictures crossing the screen from the
 * right (from x 1000 at 200 a second and from 1200 at 150, again every 10 s) and bobbing as the panel's; common image
 * 85 at (40, 251); the arrows up and down; the music's name, red with a padlock while it is not open; "Music" at size
 * 50. The HUD's particles (0x472d80(0)) between the pictures and image 85 */
static void music_draw(Ctx *c, MenuPage *p)
{
    Menu *m = c->m;
    TextList *l = c->l;
    uint32_t col[4];
    panel(c, 0, 0, 1);
    const float *cs = hud_cos_table();
    float c0 = cs[ftol(m->clock_a * 716.8f) & 0x1ff], c1 = cs[ftol((m->clock_a + 0.5f) * 716.8f) & 0x1ff];
    float t = p->mpic * 0.1f;
    if (p->mpic > 10) p->mpic = 0;
    quad4(col, 0xfe606060u);
    text_quad_int(l, c->lb, 0, 1000 - ftol(t * 2000), ftol(c0 * 20) + 160, 170, 105, 298, 0, 213, 131, col, 0x107);
    quad4(col, 0xfe808080u);
    text_quad_int(l, c->lb, 0, 1200 - ftol(t * 1500), ftol((1 - c1) * 20) + 30, 302, 159, 0, 147, 378, 199, col, 0x107);
    if (m->hud) hud_dash_page(m->hud, l, c->cb, c->lb, 0, c->dt);   /* 0x474354 */
    text_quad_int(l, c->cb, IMG_MUSIC, 40, 251, 164, 229, 130, 80, 126, 176, col, 0x107);
    ud_arrows(c, 290, 210, p->mt, p->mdir);
    if (!c->f) return;
    int cur = p->cursor >= 0 && p->cursor < p->nitem ? p->cursor : 0;
    locked_name(c, cstr(c, p->item[cur].str), 255, !p->mopen);
    title(c, cstr(c, 0x20066), 50, 140, 0, 0xff241135u, 0xff7f747eu);
}

/* 0x477880, page 0x22's draw (a TV's picture to adjust, from the options' action 0x1b, which no item of theirs gives
 * on the PC): the panel (0, 0, 1, 0); the screen darkened (the white texture in 0x80000000); a red frame 8 wide 16 in
 * from the edges; string 0x35 at the size from 30 down by 1 that fits in 560, white, in the middle of the screen */
static void adjust_draw(Ctx *c, MenuPage *p)
{
    TextList *l = c->l;
    const TextBank *w = text_white_bank();
    uint32_t col[4];
    panel(c, 0, 0, 1);
    quad4(col, 0x80000000u);
    text_quad_int(l, w, 0, 0, 0, 640, 480, 0, 0, 0, 0, col, 0x107);
    quad4(col, 0xff800000u);
    text_quad_int(l, w, 0, 16, 16, 608, 8, 0, 0, 0, 0, col, 0x107);
    text_quad_int(l, w, 0, 16, 16, 8, 448, 0, 0, 0, 0, col, 0x107);
    text_quad_int(l, w, 0, 16, 456, 608, 8, 0, 0, 0, 0, col, 0x107);
    text_quad_int(l, w, 0, 616, 16, 8, 448, 0, 0, 0, 0, col, 0x107);
    p->action = 0;
    TextFont *f = c->f;
    if (!f) return;
    const uint16_t *s = cstr(c, 0x20035);
    float size = 30, tw, th;
    do {   /* the size is set, measured, then made one smaller: drawn at the last one measured */
        text_font_size(f, size);
        text_font_measure(f, s, &tw, &th);
        size -= 1;
    } while (tw > 560);
    float x = f->vw * 0.5f - tw * 0.5f, y = f->vh * 0.5f - th * 0.5f;
    f->colour = 0xfeffffffu;
    text_at(c, x, y, s);
}

/* 0x477510, page 0x23's draw: a black screen (the white texture in 0xfe000000); the time left goes down by the
 * update's dt [0x4cb994], and at 0 the page answers 3 (App::StateMachine 0x408cf5: a new game's progress, then
 * LvlMenu's page 1). Nothing opens it on the PC */
static void black_draw(Ctx *c, MenuPage *p)
{
    uint32_t col[4];
    quad4(col, 0xfe000000u);
    text_quad_int(c->l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, col, 0x107);
    p->t -= c->m->dt;
    p->action = p->t > 0 ? 0 : 3;
}

/* 0x472e40, page 0x27's draw: input off; the time shown goes up by the frame's dt ([0x50d174]+0x28), past 3 s the page
 * answers 3 (App::StateMachine 0x409124: page 0x26); the HUD's sprite 20 (common image 56, upside down) at 1.4 times
 * its size, its corner at (320 - fistp(255 x 0.7), 240 + fistp(-124 x 0.7)) = (142, 153). Nothing opens it on the PC */
static void picture_draw(Ctx *c, MenuPage *p)
{
    p->input = 0;
    p->t += c->m->dt;
    p->action = p->t > 3 ? 3 : 0;
    int x = 320 - ftol(255.0f * 0.7f), y = 240 + ftol(-124.0f * 0.7f);
    hud_sprite_at(c->l, c->cb, x, y, 20, 1.4f, 1.4f, 0xff808080u, 0x107);
}

static void page_draw(Ctx *c, MenuPage *p)   /* vtable +0x0c */
{
    Menu *m = c->m;
    switch (p->id) {
    case 0x24: lang_draw(c, p); break;
    case 0x02:   /* 0x478b00 */
        panel(c, 1, 1, 1);
        list_draw(c, p);
        break;
    case 0x01: page1_draw(c, p); break;
    case 0x03: case 0x04:   /* 0x4789a0: the sparkles alone, then the grid */
        panel(c, 0, 0, 0);
        slots_draw(c, p);
        break;
    case 0x05:   /* 0x476ed0 */
        panel(c, 0, 1, 1);
        list2_draw(c, p);
        break;
    case 0x1a: pause_draw(c, p); break;
    case 0x2c:
        panel(c, 0, 0, 1);
        list2_draw(c, p);
        break;
    case 0x2d:
        panel(c, 0, 0, 1);
        controls_draw(c, p);
        break;
    case 0x20: chr_draw(c, p); break;
    case 0x26: select_draw(c, p); break;
    case 0x29: recipe_draw(c, p); break;
    case 0x25: music_draw(c, p); break;
    case 0x2a:   /* 0x4782c0: the panel kept through the flash */
        panel_k(c, 0, 1, 1, 1);
        list2_draw(c, p);
        break;
    case 0x28:   /* 0x476ed0 */
        panel(c, 0, 1, 1);
        list2_draw(c, p);
        break;
    case 0x21: tally_draw(c, p); break;
    case 0x22: adjust_draw(c, p); break;
    case 0x23: black_draw(c, p); break;
    case 0x27: picture_draw(c, p); break;
    case 0x1d:   /* 0x478e80: in a game the panel and the frame; on the front end's LvlMenu the main menu's look when
                  * it came from page 2, else the pictures and the frame */
        if (m->level != 16) {
            panel(c, 0, 0, 1);
            list2_draw(c, p);
        } else if (p->from == 2) {
            panel(c, 1, 1, 1);
            list_draw(c, p);
        } else {
            panel(c, 0, 1, 1);
            list2_draw(c, p);
        }
        break;
    case 0x1e:   /* 0x473270 */
        if (m->prev != -1) {
            clocks(m);
            panel(c, 0, 0, 1);
            list2_draw(c, p);
        } else {
            panel(c, 0, 0, 1);
            list_draw(c, p);
        }
        break;
    default:
        if (page_msg(p->id)) msg_draw(c, p);
        else list_draw(c, p);
        break;
    }
}

/* page 0x1d's left and right (0x478d20, 0x478dc0): the base's, then the volume of the slider */
static void options_side(Menu *m, MenuPage *p, int right)
{
    base_side(m, p, right);
    if (p->cursor == 0) m->vol[0] = p->item[0].value;
    else if (p->cursor == 1) m->vol[1] = p->item[1].value ? p->item[1].value : 1;
}

/* the slot grid's up and down (0x482de0, +0x40 jumps to it): to the other row's slot in the same column, else the
 * other one; left and right (0x482ef0): to the other slot of the row, when shown (sound 0x41) */
static void slots_vert(MenuPage *p)
{
    static const int to[4][2] = { { 2, 3 }, { 3, 2 }, { 0, 1 }, { 1, 0 } };
    int c = p->cursor;
    if (c < 0 || c > 3) return;
    if (slot_shown(p, to[c][0])) p->cursor = to[c][0];
    else if (slot_shown(p, to[c][1])) p->cursor = to[c][1];
}

static void slots_horiz(MenuPage *p)
{
    int c = p->cursor;
    if (c < 0 || c > 3) return;
    if (slot_shown(p, c ^ 1)) p->cursor = c ^ 1;
}

/* the base update 0x44ddc0: the pulse, the draw (vtable +0x0c), then the input of the page's vtable */
static int32_t base_update(Ctx *c, MenuPage *p, float dt)
{
    Menu *m = c->m;
    TextFont *f = c->f;
    uint32_t keys = c->keys;
    p->action = 0;
    m->dt = dt;
    m->pulse += dt;
    if (m->pulse > k_period) m->pulse = 0;
    if (m->sync & 2) m->pulse = m->sync_pulse, m->sync &= ~2;
    if (f) {
        text_font_size(f, k_size);
        f->colour = 0xffffffffu;
    }
    page_draw(c, p);
    if (!p->input) return p->action;
    int id = p->id, lang = id == 0x24;
    if ((id == 0x2c || id == 0x2d) && (!m->set || m->set->wait)) return p->action;
    if (page_slots(id)) {   /* the slot grid's vtable: confirm 0x482d80 answers 0x10 + the slot (sound 0x3f) */
        for (int k = 0; k < 4; k++)   /* +0x40, +0x3c, then right and left: sound 0x41 whether it moved or not */
            if (keys & MENU_KEY(k == 0 ? 2 : k == 1 ? 3 : k == 2 ? 1 : 0)) {
                if (k < 2) slots_vert(p);
                else slots_horiz(p);
                snd_menu(0x41);
            }
        if ((keys & MENU_KEY(6)) && !p->action) {
            snd_menu(0x3f);
            p->action = p->cursor >= 0 && p->cursor <= 3 ? 0x10 + p->cursor : 0;
        }
        if (keys & MENU_KEY(7)) p->action = 0x1c, snd_menu(0x40);   /* 0x44ea60: flags 3 */
        return p->action;
    }
    if (id == 0x22) {   /* the arrows nothing (0x406480); confirm 0x477aa0: 3 (sound 0x3f); back 0x477ac0: 0x1c (0x40) */
        if ((keys & MENU_KEY(6)) && !p->action) p->action = 3, snd_menu(0x3f);
        if (keys & MENU_KEY(7)) p->action = 0x1c, snd_menu(0x40);
        return p->action;
    }
    if (id == 0x20) {   /* 0x476af0 / 0x476b20: the slide, unless it goes the other way (sound 0x41); up and down
                         * nothing (0x47c2d0) */
        if (keys & MENU_KEY(1)) {
            if (p->slide != 1) p->slide = 2;
            snd_menu(0x41);
        }
        if (keys & MENU_KEY(0)) {
            if (p->slide != 2) p->slide = 1;
            snd_menu(0x41);
        }
        if ((keys & MENU_KEY(6)) && !p->action) {   /* 0x476b50: 3 when the one shown is open, else sound 0x43 */
            p->action = p->ch[p->chr].open ? 3 : 0;
            if (!p->action) snd_menu(0x43);
        }
        if (keys & MENU_KEY(7)) p->action = 0x1c;
        return p->action;
    }
    if (id == 0x26 || id == 0x25) {   /* the level select (0x4752a0 ..) and the music (0x4748e0 ..): up the next one */
        int sel = id == 0x26;
        if (keys & MENU_KEY(2)) {   /* +0x40: 0x4752b0 / 0x4748f0 */
            if (sel) p->t_ud = 0, p->ud = 1, base_down(m, p);
            else p->mt = 0, p->mdir = 1, base_up(m, p);
        }
        if (keys & MENU_KEY(3)) {   /* +0x3c: 0x4752a0 / 0x4748e0 */
            if (sel) p->t_ud = 0, p->ud = 0, base_up(m, p);
            else p->mt = 0, p->mdir = 0, base_down(m, p);
        }
        if (sel && (keys & MENU_KEY(1)) && p->schosen < p->smax)   /* 0x4752c0 (sound 0x41) */
            p->schosen++, p->t_lr = 0, p->lr = 1, snd_menu(0x41);
        if (sel && (keys & MENU_KEY(0)) && p->schosen > 0)   /* 0x4752f0 */
            p->schosen--, p->t_lr = 0, p->lr = 0, snd_menu(0x41);
        if ((keys & MENU_KEY(6)) && !p->action) {
            if (sel) {   /* 0x475320: a level past the progress's at difficulty 0 refused (sound 0x43); else the
                          * difficulty chosen ([0x534cf0]+0x3f4) */
                if (m->game.level < p->cursor && m->game.difficulty == 0) p->action = 0, snd_menu(0x43);
                else m->difficulty = p->schosen, p->action = base_confirm(p);
            } else if (p->mopen) {   /* 0x474810: the music (0x12 / 0x13, 0x42d300) played and, the first time, the
                                      * particles cleared and ten started at (135, 275) (0x49b710); 0 returned */
                if (!p->mplay && m->hud) hud_dash_clear(m->hud, -1), hud_dash_menu(m->hud, 135, 275);
                p->mplay = 1;
                p->action = 0;
                uint32_t str = p->cursor >= 0 && p->cursor < MENU_MAX_ITEMS ? p->item[p->cursor].str : 0;
                if (str == 0x202e8) snd_music_play(0x12, 1);
                else if (str == 0x202e9) snd_music_play(0x13, 1);
            } else if (!sel)
                snd_menu(0x43);
        }
        if (keys & MENU_KEY(7)) {   /* 0x4748b0: the menu's music again (0x42d300(0, 1)) after one; 0x44ea60 */
            if (!sel && p->mplay) snd_music_play(0, 1);
            p->action = 0x1c;
            snd_menu(0x40);
        }
        return p->action;
    }
    if (id == 0x2b && p->ans) keys &= ~(MENU_KEY(2) | MENU_KEY(3));   /* 0x478540 / 0x478550: not once answered */
    if (keys & MENU_KEY(2)) {   /* +0x40 */
        if (lang) { if (!p->b1c && --p->i18 < 0) p->i18 = 3; if (!p->b1c) m->pulse = 0; }   /* 0x476d40 */
        else base_up(m, p);
    }
    if (keys & MENU_KEY(3)) {   /* +0x3c */
        if (lang) { if (!p->b1c && ++p->i18 >= 4) p->i18 = 0; if (!p->b1c) m->pulse = 0; }   /* 0x476d10 */
        else base_down(m, p);
    }
    if (keys & MENU_KEY(1)) {   /* +0x44; page 0x24's is its +0x3c (0x482ee0) */
        if (lang) { if (!p->b1c && ++p->i18 >= 4) p->i18 = 0; if (!p->b1c) m->pulse = 0; }
        else if (id == 0x1d) options_side(m, p, 1);
        else if (id == 0x2d) controls_side(m, p, 1);
        else base_side(m, p, 1);
    }
    if (keys & MENU_KEY(0)) {   /* +0x48; page 0x24's is its +0x40 (0x476d70) */
        if (lang) { if (!p->b1c && --p->i18 < 0) p->i18 = 3; if (!p->b1c) m->pulse = 0; }
        else if (id == 0x1d) options_side(m, p, 0);
        else if (id == 0x2d) controls_side(m, p, 0);
        else base_side(m, p, 0);
    }
    /* confirm: 6; page 1 also 0xb (and any key on a pad) */
    if ((keys & (MENU_KEY(6) | (id == 0x01 ? MENU_KEY(0xb) : 0))) && !p->action) {   /* +0x38 */
        if (lang) {   /* 0x476d80: the language's action */
            static const int32_t a[4] = { 0x16, 0x14, 0x15, 0x17 };
            p->action = !p->b1c && p->i18 >= 0 && p->i18 < 4 ? a[p->i18] : 0;
        } else if (id == 0x01 || id == 0x02) {   /* 0x475f70, 0x478b20: once */
            p->action = p->b1c ? 0 : (p->b1c = 1, base_confirm(p));
        } else if (id == 0x1d) {   /* 0x478e60 */
            p->action = base_confirm(p);
            p->keep = p->action != 0x1b && p->action != 0x40 && p->action != 0x41;   /* back undoes them after too */
        } else if (id == 0x2c && (p->item[p->cursor].flags & 0x1100)) {
            base_side(m, p, 1);
        } else if (id == 0x2d) {
            p->action = controls_confirm(m, p);
        } else if (id == 0x2a || id == 0x28) {   /* 0x4782e0 (Music, Play a level) / 0x476ef0 (a recipe): the panel's
                                                   * flash, state 1 from B = 0 */
            p->action = base_confirm(p);
            if (id == 0x2a ? p->action == 8 || p->action == 9 : p->action && p->action != 0x1c)
                m->clock_b = 0, m->state = 1;
        } else if (id == 0x2b) {   /* 0x4784f0: the answer kept, the panel slides out (state 4), 0 returned */
            if (!p->ans) {
                m->clock_b = m->state ? 1 - m->clock_b : 0;
                m->state = 4;
                p->ans = base_confirm(p);
            }
        } else
            p->action = base_confirm(p);
    }
    if (keys & MENU_KEY(7)) {   /* +0x4c 0x44ea60: 0x1c; page 0x24's does nothing, page 0x1e's only after a page */
        if (id == 0x1d) {   /* 0x478ca0: the volumes back as they were */
            p->action = 0x1c;
            m->vol[0] = p->vol_in[0];
            m->vol[1] = p->vol_in[1] ? p->vol_in[1] : 1;
            p->keep = 1;
        } else if (!lang && !(id == 0x1e && m->prev == -1))
            p->action = 0x1c;
        if (p->action == 0x1c && (page_flags(m, id) & 2)) snd_menu(0x40);   /* 0x44ea60 */
    }
    return p->action;
}

/* the second base's update 0x4733f0: the frame fades in (state 1), opens to the items' height (2), the items fade in
 * (3), the input runs (4); an action waits 0.25 s (5), the frame closes (6) and, for actions 1, 2 (and 3 on the pause
 * page), fades out (7) before it is returned */
static int32_t base2_update(Ctx *c, MenuPage *p, float dt)
{
    Menu *m = c->m;
    MenuFrame *F = &m->frame;
    int ret = 0;
    p->input = 0;
    switch (p->st) {
    case 0: p->st = 1; break;
    case 1:
        frame_fade_in(F, 0, k_b2);
        if (F->fstate == 2) p->st = 2;
        break;
    case 2:
        frame_open(F, 2, k_b2, page_count(m, p) * chop(p->lh));
        if (F->hstate == 2) p->st = 3, p->t = 0;
        break;
    case 3:
        p->t += dt;
        if (k_b2 < p->t) p->st = 4;
        break;
    case 4: p->input = 1; break;
    case 5:
        p->t += dt;
        if (k_b2 < p->t) {
            if (p->close) p->st = 6;
            else ret = 1;
        }
        break;
    case 6:
        frame_close(F, k_b2);
        if (F->hstate == 0) {
            if (p->fadeout) p->st = 7;
            else ret = 1;
        }
        break;
    case 7:
        frame_fade_out(F, 0, k_b2);
        if (F->fstate == 0) ret = 1;
        break;
    }
    int32_t act = base_update(c, p, dt);
    if (act) {   /* the byte table 0x4735f0 */
        int go = 1;
        if (act == 1 || act == 2) p->fadeout = 1;
        else if (act == 3) { if (p->id == 0x1a) p->fadeout = 1; }
        else if (act == 0x41) p->fadeout = 1;   /* page 0x2d's frame is elsewhere */
        else if (act == 0x1c) go = (page_flags(m, p->id) & 2) != 0;
        if (go) p->st = 5, p->t = 0, p->act2 = act;
    }
    frame_update(F, dt);
    return ret ? p->act2 : 0;
}

/* 0x4821c0, the slot grid's update: the slots slide in (0.56 s; they started in the enter), open (state 1, 0.25 s), their
 * text fades in (2, 0.25 s), the input runs (3); an action fades the text out (4), closes the slots (5) and slides
 * them out (6) before it is returned. Each slot's frame is lit while it is the cursor's */
static int32_t slots_update(Ctx *c, MenuPage *p, float dt)
{
    int done = 0;
    p->input = 0;
    switch (p->gst) {
    case 0:
        p->gt += dt;
        if (p->gt >= 0.56f) {   /* [0x4bee34] */
            p->gst = 1, p->gt = 0;
            for (int i = 0; i < SAVE_SLOTS; i++)
                if (slot_shown(p, i)) frame_open(&p->slot[i], 2, 0.25f, 128);
        }
        break;
    case 1:
    case 2:
        p->gt += dt;
        if (p->gt >= 0.25f) p->gst++, p->gt = 0;
        break;
    case 3: p->input = 1; break;
    case 4:
        p->gt += dt;
        if (p->gt >= 0.25f) {
            p->gst = 5, p->gt = 0;
            for (int i = 0; i < SAVE_SLOTS; i++) frame_close(&p->slot[i], 0.25f);
        }
        break;
    case 5:
        p->gt += dt;
        if (p->gt >= 0.25f) {   /* out the way they came, at 600 a second */
            p->gst = 6, p->gt = 0;
            for (int i = 0; i < SAVE_SLOTS; i++) {
                int wd = frame_width(p->slot[i].wkind) / 2;
                frame_move(&p->slot[i], i & 1 ? wd + 640 + c->m->side : -wd - c->m->side, i < 2 ? 152 : 392, 600);
            }
        }
        break;
    case 6:
        p->gt += dt;
        if (p->gt > 0.56f) done = 1;
        break;
    }
    for (int i = 0; i < SAVE_SLOTS; i++) {
        p->slot[i].style = 2;
        p->slot[i].colour = p->cursor == i ? 0xfe808080u : 0x40808080u;
        frame_update(&p->slot[i], dt);
    }
    int32_t act = base_update(c, p, dt);
    if (act) p->gact = act, p->gst = 4, p->gt = 0;
    clocks(c->m);
    return done ? p->gact : 0;
}

static int32_t page_update(Ctx *c, MenuPage *p, float dt)   /* vtable +0x08 */
{
    Menu *m = c->m;
    int32_t act;
    switch (p->id) {
    case 0x02:   /* 0x478ad0 */
        p->f18 += dt;
        clocks(m);
        return base_update(c, p, dt);
    case 0x01:   /* 0x4753a0: the intro draws alone; then the clocks, the base update and the list */
        if (p->st <= 1) {
            m->dt = dt;
            page1_draw(c, p);
            return 0;
        }
        clocks(m);
        act = base_update(c, p, dt);
        list_draw(c, p);
        return act;
    case 0x22:   /* 0x477850: the base update (the draw), then the clocks */
        act = base_update(c, p, dt);
        clocks(m);
        return act;
    case 0x1a:   /* 0x4775d0 */
        if (p->pst == 1 && (c->keys & MENU_KEY(0xb))) {   /* the pause key again: Continue */
            base_confirm(p);
            p->p4c = 1, p->pst = 2, p->pt = 0;
        }
        p->p4c = p->st == 7;
        if (p->p4c) return 3;
        return base2_update(c, p, dt);
    case 0x1d:   /* 0x478ba0: the clocks after */
        act = p->from == 2 ? base_update(c, p, dt) : base2_update(c, p, dt);
        clocks(m);
        return act;
    case 0x1e: return base2_update(c, p, dt);
    case 0x2c:   /* ours */
        clocks(m);
        if (m->set) graphics_values(p, m->set, 0);
        act = base2_update(c, p, dt);
        if (m->set) graphics_values(p, m->set, 1);
        return act;
    case 0x2d:
        clocks(m);
        return base2_update(c, p, dt);
    case 0x1f: return end_update(c, p, dt);
    case 0x03: case 0x04: return slots_update(c, p, dt);   /* 0x478990 */
    case 0x05: case 0x28: case 0x2a:   /* 0x476dd0 */
        clocks(m);
        return base2_update(c, p, dt);
    case 0x26:   /* 0x474970: the highest difficulty, one below the progress's from its level on (but after the game
                  * is done at difficulty 4), then the base update */
        p->smax = p->cursor >= p->slevel && !m->game.done && p->sdiff > 0 ? p->sdiff - 1 : p->sdiff;
        if (p->schosen > p->smax) p->schosen = p->smax;
        p->t_ud += dt, p->t_lr += dt;
        return base_update(c, p, dt);
    case 0x25:   /* 0x4740e0: the music shown is open by the progress's byte 10 + the cursor */
        if (m->sync & 8) {   /* --menu-sync: its clocks as the original drew with them */
            memcpy(&p->mt, &m->sync_st, 4);
            p->mpic = m->sync_t - dt, p->mt -= dt;   /* read after this update's dt, as page 1's */
            m->sync &= ~8;
        }
        p->mopen = (uint8_t)(p->cursor >= 0 && p->cursor < 2 && m->game.owned[10 + p->cursor]);
        p->mt += dt, p->mpic += dt, p->m20 += dt;
        clocks(m);
        {
            int32_t r = base_update(c, p, dt);
            if (r == 0x1c && m->hud) hud_dash_clear(m->hud, -1);   /* 0x47413f */
            return r;
        }
    case 0x29:   /* 0x4773c0: its own input, no base update (so [0x4cb994] keeps the last page's dt). The warning
                  * takes confirm after 4 s; then right and left turn the pages, back leaves */
        if (m->sync & 8) {   /* --menu-sync: its state +0x18 and page +0x1c (an int's bits) */
            p->rst = m->sync_st;
            memcpy(&p->rpage, &m->sync_t, 4);
            m->sync &= ~8;
        }
        p->action = 0;
        if (p->rst == 0) {
            p->rt += dt;
            if (p->rt > 4 && (c->keys & MENU_KEY(6))) p->rst = 1, p->rt = 0.1f;
        } else if (p->input) {
            if (c->keys & MENU_KEY(1)) {
                if (++p->rpage > p->rlast) p->rpage = p->rlast;
                else p->rt = 0;
                p->rdir = 1;
            }
            if (c->keys & MENU_KEY(0)) {
                if (--p->rpage < 0) p->rpage = 0;
                else p->rt = 0;
                p->rdir = 0;
            }
            if (c->keys & MENU_KEY(7)) p->action = 0x1c;   /* +0x4c 0x44ea60 (and the input object's back) */
        }
        page_draw(c, p);
        return p->action;
    case 0x20: {   /* 0x476160: the base update (its draw, the input), then the slide at 500 a second (fistp; what the
                    * rounding loses is carried on: above 1,000 frames a second each step alone is 0) */
        act = base_update(c, p, dt);
        if (!p->slide) p->slide_left = 0;
        const float way = dt * 500 + p->slide_left;
        int32_t step = ftol(way);
        p->slide_left = way - (float)step;
        if (p->slide == 1) {   /* to the left one: at 100 the one before it is shown */
            p->off += step;
            if (p->off >= 100) {
                p->off = 0, p->slide = 0;
                if (--p->chr == -1) p->chr = 5;
            }
        } else if (p->slide == 2) {
            p->off -= step;
            if (p->off <= -100) {
                p->off = 0, p->slide = 0;
                if (++p->chr == 6) p->chr = 0;
            }
        }
        return act;
    }
    case 0x21:   /* 0x477c40: its clocks, the panel's (with the last dt a base update stored), the panel, the draw */
        p->tk += dt, p->tp += dt;
        clocks(m);
        panel(c, 0, 0, 1);
        page_draw(c, p);
        if (p->tp > 0.2f && p->tp < 0.3f) p->scale = (p->tp - 0.2f) * 10 * 0.5f + 1;   /* up to 1.5 */
        else if (p->scale > 1) p->scale -= dt * 10;
        else p->scale = 1;
        p->fast = 0;
        if (p->left > 0 && (m->held & MENU_KEY(6))) {   /* confirm held (0x4841d0) while it counts: 11 a step */
            p->fast = 1;
            return 0;
        }
        if (!(c->keys & MENU_KEY(6))) return 0;   /* 0x484210 */
        if (m->hud) hud_dash_clear(m->hud, -1);   /* 0x477d22 */
        snd_menu(0x3f);   /* 0x477aa0 */
        return 3;
    case 0x2b:   /* 0x478440: the picture and the base update until answered, then the panel out; the answer once the
                  * clock B passes 1.5 s (the state back to 0) */
        clocks(m);
        act = 0;
        if (!p->ans) {
            uint32_t col[4];
            quad4(col, 0xfe808080u);
            text_quad_int(c->l, c->cb, IMG_GARDEN, 100, 100, 220, 220, 0, 0, 127, 127, col, 0x107);
            act = base_update(c, p, dt);
        }
        if (p->ans && m->clock_b > 1.5f) {
            m->state = 0;
            return p->ans;
        }
        panel(c, 0, 0, 1);
        return act;
    default:
        if (page_msg(p->id)) {   /* 0x472f50: the clocks, the panel, then the base update (its draw 0x473050) */
            clocks(m);
            panel(c, 0, 0, 1);
        }
        return base_update(c, p, dt);
    }
}

/* the level's name, strings 0x2f2.. by App+0xe4 (0..13; Level_01's otherwise): the switches 0x476110 / 0x477c08 */
static uint32_t level_name(int level) { return level >= 1 && level <= 13 ? 0x202f2u + (uint32_t)level : 0x202f2u; }

void menu_clear(Menu *m) { m->cur = -1; }

/* page 0x29's vtable +0x54 (0x44fbe0), which App::StateMachine calls after its GoToPage: the recipe, three pages for
 * the first */
static void recipe_set(MenuPage *p, int i)
{
    p->recipe = i;
    if (i == 0) p->rlast = 2;
}

static void page_enter(Menu *m, int id);

void menu_recipe(Menu *m, int i) { recipe_set(&m->page[0x29], i); }

void menu_goto(Menu *m, int id)
{
    if (id < 0 || id >= MENU_PAGES) return;
    m->prev = m->cur;
    m->cur = id;
    if (m->prev == 0x2d) frame_place(&m->frame, 320, 300);
    page_enter(m, id);
}

uint32_t menu_escape(Menu *m)
{
    if (m->cur == 0x1a) return MENU_KEY(0xb);   /* as the pause key again: page 0x1a takes no back */
    if (m->cur == 0x02) {
        MenuPage *p = &m->page[0x02];
        if (!p->input || p->b1c) return 0;   /* not open yet, or an item chosen already */
        for (int i = 0; i < p->nitem; i++)
            if (p->item[i].action == 5) {
                p->cursor = i;
                return MENU_KEY(6);
            }
        return 0;
    }
    return MENU_KEY(7);
}

void menu_reenter(Menu *m)
{
    if (m->cur >= 0 && m->cur < MENU_PAGES) page_enter(m, m->cur);
}

/* a page's enter, vtable +0x50 */
static void page_enter(Menu *m, int id)
{
    MenuPage *p = &m->page[id];
    Ctx c = { m, NULL, NULL, NULL, NULL, 0, 0 };
    switch (id) {
    case 0x01:   /* 0x475370 */
        p->t = 0, p->b1c = 0;
        p->st = m->prev == -1 ? 0 : 1;
        base_enter(m, p);
        break;
    case 0x02:   /* 0x478ac0 */
        p->f18 = 0, p->b1c = 0;
        base_enter(m, p);
        break;
    case 0x1a:   /* 0x477580 */
        p->pt = 0, p->pflash = 0, p->p4c = 0;
        memset(&p->pfade, 0, sizeof p->pfade);
        p->pst = m->prev == -1 ? 0 : 1;
        base2_enter(&c, p);
        break;
    case 0x1d:   /* 0x478c00 */
        if (m->prev == 2 || m->prev == 5 || m->prev == 0x1a) p->from = m->prev;
        if (p->from == 2) base_enter(m, p);
        else base2_enter(&c, p);
        if (p->keep) {
            p->vol_in[0] = m->vol[0], p->vol_in[1] = m->vol[1];
            options_values(m);
        }
        if (m->set && (m->prev == 0x2c || m->prev == 0x2d)) p->cursor = m->prev - 0x2c + 2;
        break;
    case 0x2c: case 0x2d:   /* ours; the frame goes as well when the options are the first base's */
        base2_enter(&c, p);
        p->i18 = 0;
        p->fadeout = id == 0x2d || m->page[0x1d].from == 2;
        if (id == 0x2d) frame_place(&m->frame, 320, CTL_Y);
        break;
    case 0x1e: {   /* 0x4730e0: after a page "Are you sure?", Yes, No; first "Quit", a blank, Yes, No */
        MenuItem t;
        if (m->prev != -1) {
            p->item[0].str = 0x2001b;
            if (p->item[1].str == 0x20001) t = p->item[1], p->item[1] = p->item[2], p->item[2] = p->item[3], p->item[3] = t;
            base2_enter(&c, p);
            p->cursor = 2;
        } else {
            p->item[0].str = 0x2001a;
            if (p->item[1].str != 0x20001) t = p->item[3], p->item[3] = p->item[2], p->item[2] = p->item[1], p->item[1] = t;
            base2_enter(&c, p);
            p->cursor = 3;
        }
        break;
    }
    case 0x24:   /* 0x476b80 */
        base_enter(m, p);
        p->i18 = 1, p->b1c = 0;
        break;
    case 0x03: case 0x04:   /* 0x478960: 0x482040, then the cursor on the first slot that holds a game */
        base_enter(m, p);
        p->cursor = -1;
        for (int i = 0; i < SAVE_SLOTS; i++) {
            MenuFrame *F = &p->slot[i];
            frame_init(F);
            F->wkind = 1;
            F->style = 2, F->colour = 0x40808080u;
            frame_fade_in(F, 0, 0.1f);
            p->slot_free[i] = (uint8_t)save_slot_free(&m->save.slot[i]);
        }
        for (int i = 0; i < SAVE_SLOTS; i++) {   /* from outside the screen to (160|480, 152|392) at 600 a second */
            int wd = frame_width(p->slot[i].wkind) / 2, y = i < 2 ? 152 : 392;
            frame_place(&p->slot[i], i & 1 ? wd + 640 + m->side : -wd - m->side, y);
        }
        for (int i = 0; i < SAVE_SLOTS; i++) frame_move(&p->slot[i], i & 1 ? 480 : 160, i < 2 ? 152 : 392, 600);
        p->cursor = 0, p->gst = 0, p->gt = 0;
        for (int i = 0; i < SAVE_SLOTS; i++)
            if (!p->slot_free[i]) { p->cursor = i; break; }
        break;
    case 0x05: base2_enter(&c, p); break;   /* 0x473390 */
    case 0x2a:   /* 0x478310: Recipes open with one of the progress's bytes 6..9, Trailer with 5, Music with 10 or 11 */
        p->item[0].value = !(m->game.owned[6] || m->game.owned[7] || m->game.owned[8] || m->game.owned[9]);
        p->item[1].value = !m->game.owned[5];
        p->item[2].value = !(m->game.owned[10] || m->game.owned[11]);
        base2_enter(&c, p);
        break;
    case 0x28:   /* 0x476df0: recipe i open with the progress's byte 6 + i */
        for (int i = 0; i < p->nitem - 1; i++) p->item[i + 1].value = i < 4 ? !m->game.owned[6 + i] : 1;
        base2_enter(&c, p);
        break;
    case 0x29:   /* 0x476f20: the panel's state 0 and B 0; the warning first; two pages (recipe_set gives the first
                  * three) */
        m->state = 0, m->clock_b = 0;
        base_enter(m, p);
        p->rpage = 0, p->recipe = 0, p->rst = 0, p->rlast = 1, p->rt = 0.1f;
        break;
    case 0x26:   /* 0x474910: the panel's state 0 and B 0; the progress's difficulty and level */
        m->state = 0, m->clock_b = 0;
        base_enter(m, p);
        p->lr = p->ud = 0;
        p->t_ud = p->t_lr = 100;
        p->sdiff = m->game.difficulty, p->slevel = m->game.level, p->schosen = p->sdiff;
        break;
    case 0x25:   /* 0x4740b0 */
        m->state = 0, m->clock_b = 0;
        base_enter(m, p);
        p->mt = p->mpic = p->m20 = 0;
        p->mdir = 0, p->mopen = 1, p->mplay = 0;
        break;
    case 0x20: {   /* 0x475f90: the level's name, the six characters (the friends open by the progress's bytes) */
        static const struct { uint32_t str; int32_t sprite; int owned; } k[6] = {
            { 0x20060, 0x15, -1 }, { 0x20064, 0x16, 0 }, { 0x20065, 0x17, 1 },
            { 0x20063, 0x18, 4 }, { 0x20062, 0x19, 2 }, { 0x20061, 0x1a, 3 } };
        base_enter(m, p);
        p->name = level_name(m->level);
        for (int i = 0; i < 6; i++) {
            p->ch[i].str = k[i].str, p->ch[i].sprite = k[i].sprite;
            p->ch[i].open = k[i].owned < 0 ? 1 : m->game.owned[k[i].owned] != 0;
        }
        p->slide = p->chr = p->off = 0;
        break;
    }
    case 0x21:   /* 0x477ae0: the panel slides in (state 3); the level's seeds go into the progress at once */
        m->clock_b = 0, m->state = 3;
        base_enter(m, p);
        p->tp = 1000, p->tk = 0;
        p->left = m->taken;
        p->total = m->game.seeds;
        m->game.seeds += p->left;
        p->ticks = 0, p->scale = 1, p->fast = 0;
        p->name = level_name(m->level);
        if (m->hud) hud_dash_clear(m->hud, -1);   /* 0x477b58 */
        break;
    case 0x1f:   /* 0x4785b0: the first picture held, the credits from the bottom (0x471230(0)), the particles cleared
                  * (0x472e10(-1)) and ten started at (135, 315) (0x49b710). Nothing runs them on this page: it skips
                  * the menus' HUD call (0x40802e), and Game::Frame's is off with App+0 = 0 (docs/HUD.md §8.1) */
        p->hold = 1;
        m->scroll = 0, m->scroll_done = 0;
        p->fly = p->show = 0, p->alpha = 0;
        p->pic = 0x0b, p->pic_next = 0x0c;
        base_enter(m, p);
        p->secs = 0;
        if (m->hud) hud_dash_clear(m->hud, -1), hud_dash_menu(m->hud, 135, 315);
        break;
    case 0x2b: {   /* 0x4783c0: with all twelve of the progress's bytes the answer is No at once */
        int i = 0;
        p->ans = 0;
        while (i < 12 && m->game.owned[i]) i++;
        if (i == 12) {
            p->ans = 15;
            m->clock_b = m->state ? 1 - m->clock_b : 0;
            m->state = 4;
        }
        base_enter(m, p);
        break;
    }
    case 0x06: case 0x07: case 0x18:   /* 0x473030: the cursor on No */
        base_enter(m, p);
        p->cursor = 3;
        break;
    case 0x23: base_enter(m, p); p->t = 5; break;   /* 0x4774f0 */
    case 0x27: base_enter(m, p); p->t = 0; break;   /* 0x472f00 */
    case 0x13: base_enter(m, p); p->cursor = 6; break;   /* 0x472fa0 */
    case 0x17: base_enter(m, p); p->cursor = 9; break;   /* 0x473010 */
    case 0x19: base_enter(m, p); p->cursor = 8; break;   /* 0x472fe0 */
    default: base_enter(m, p); break;
    }
}

/* the second base's enter needs the font for a line's height: menu_frame gives it before the first update */
static void enter_font(Ctx *c, MenuPage *p)
{
    if (p->lh == 0 && c->f && (p->id == 0x05 || p->id == 0x1a || p->id == 0x1e || p->id == 0x28 || p->id == 0x2a ||
                               p->id == 0x2c || p->id == 0x2d || (p->id == 0x1d && p->from != 2))) {
        text_font_size(c->f, page_size(p->id));
        p->lh = cell(c->f) + gap(c->f);
    }
}

static float rf(const uint8_t *b, int o) { float v; memcpy(&v, b + o, 4); return v; }
static int32_t ri(const uint8_t *b, int o) { int32_t v; memcpy(&v, b + o, 4); return v; }

void menu_set_raw(Menu *m, const MenuRaw *r)
{
    if (m->cur < 0) return;
    MenuPage *p = &m->page[m->cur];
    const uint8_t *b = r->page, *F = r->frame;
    p->cursor = ri(b, 4), p->input = b[8], p->action = ri(b, 0xc);
    p->arrow_t = rf(b, 0x10), p->arrow_dir = b[0x14];
    int second = p->id == 0x1a || p->id == 0x1e || p->id == 0x28 || p->id == 0x2a || (p->id == 0x1d && ri(b, 0x3c) != 2);
    if (second) {   /* 0x473300's fields */
        p->t = rf(b, 0x18), p->act2 = ri(b, 0x1c), p->st = ri(b, 0x20);
        p->close = b[0x24], p->fadeout = b[0x25], p->lh = rf(b, 0x28);
    }
    if (p->id == 0x1a) {   /* 0x477580's */
        p->pst = ri(b, 0x2c), p->pt = rf(b, 0x30), p->pflash = b[0x34];
        p->pfade.t = rf(b, 0x38), p->pfade.dur = rf(b, 0x3c);
        p->pfade.rgb = (uint32_t)ri(b, 0x40), p->pfade.alpha = (uint32_t)ri(b, 0x44), p->pfade.dir = b[0x48];
        p->p4c = b[0x4c];
    } else if (p->id == 0x1d) {   /* 0x478b60's */
        p->keep = b[0x2c], p->vol_in[0] = ri(b, 0x30), p->vol_in[1] = ri(b, 0x34), p->from = ri(b, 0x3c);
    } else if (p->id == 0x20) {   /* 0x475f90's */
        for (int i = 0; i < 6; i++) {
            const uint8_t *e = b + 0x18 + 12 * i;
            p->ch[i].str = (uint32_t)ri(e, 0), p->ch[i].sprite = ri(e, 4), p->ch[i].open = e[8];
        }
        p->slide = ri(b, 0x60), p->chr = ri(b, 0x64), p->off = ri(b, 0x6c), p->name = (uint32_t)ri(b, 0x70);
    } else if (p->id == 0x21) {   /* 0x477ae0's */
        p->tk = rf(b, 0x18), p->tp = rf(b, 0x1c), p->left = ri(b, 0x20), p->total = ri(b, 0x24);
        p->name = (uint32_t)ri(b, 0x28), p->ticks = ri(b, 0x2c), p->scale = rf(b, 0x30), p->fast = rf(b, 0x3c);
    } else if (p->id == 0x2b)
        p->ans = ri(b, 0x18);
    else if (p->id == 0x23 || p->id == 0x27)   /* 0x4774f0's, 0x472f00's */
        p->t = rf(b, 0x18);
    else if (p->id == 0x26) {   /* 0x474910's */
        p->lr = b[0x18], p->ud = b[0x19], p->t_ud = rf(b, 0x1c), p->t_lr = rf(b, 0x20);
        p->sdiff = ri(b, 0x24), p->slevel = ri(b, 0x28), p->schosen = ri(b, 0x2c), p->smax = ri(b, 0x30);
    } else if (p->id == 0x29) {   /* 0x476f20's */
        p->rst = ri(b, 0x18), p->rpage = ri(b, 0x1c), p->recipe = ri(b, 0x20), p->rt = rf(b, 0x24);
        p->rdir = b[0x28], p->rlast = ri(b, 0x2c);
    } else if (p->id == 0x25) {   /* 0x4740b0's */
        p->mt = rf(b, 0x18), p->mpic = rf(b, 0x1c), p->m20 = rf(b, 0x20);
        p->mdir = b[0x24], p->mopen = b[0x25], p->mplay = b[0x26];
    }
    else if (p->id == 0x1f) {   /* 0x4785b0's */
        p->hold = ri(b, 0x1c), p->fly = rf(b, 0x20), p->show = rf(b, 0x24), p->secs = rf(b, 0x28);
        p->alpha = ri(b, 0x30), p->pic_next = ri(b, 0x34) & 0xffff, p->pic = ri(b, 0x38) & 0xffff;
    }
    if (r->have_scroll) m->scroll = r->scroll, m->scroll_done = r->scroll_done;
    MenuFrame *f = &m->frame;
    f->x = ri(F, 0), f->y = ri(F, 4), f->tx = ri(F, 8), f->ty = ri(F, 0xc), f->sx = ri(F, 0x10), f->sy = ri(F, 0x14);
    f->wkind = ri(F, 0x18), f->style = ri(F, 0x1c), f->colour = (uint32_t)ri(F, 0x20);
    f->hstate = ri(F, 0x38), f->anchor = ri(F, 0x3c), f->htarget = ri(F, 0x40), f->h = ri(F, 0x44);
    f->ht = rf(F, 0x48), f->hdur = rf(F, 0x4c), f->mstate = ri(F, 0x50), f->mt = rf(F, 0x54), f->mdur = rf(F, 0x58);
    f->fstate = ri(F, 0x5c), f->farg = ri(F, 0x60), f->ft = rf(F, 0x64), f->fdur = rf(F, 0x68);
    m->pulse = r->pulse, m->clock_a = r->clock_a, m->clock_b = r->clock_b, m->state = r->state, m->dt = r->dt;
    memcpy(m->spark, r->spark, sizeof m->spark);
    m->spark_wait = 0;
    m->vol[0] = r->vol[0], m->vol[1] = r->vol[1];
    if (p->id == 0x1d) options_values(m);   /* the sliders' values (the item table 0x4d1180) follow the volumes */
    for (int i = 0; i < 4 && r->have_fades; i++) {
        const uint8_t *q = r->fades + 0x14 * i;
        m->fade[i].t = rf(q, 0), m->fade[i].dur = rf(q, 4);
        m->fade[i].rgb = (uint32_t)ri(q, 8), m->fade[i].alpha = (uint32_t)ri(q, 0xc), m->fade[i].dir = q[0x10];
    }
    m->sync = 0;
}

void menu_level_fade(Menu *m, uint32_t colour)
{
    memset(m->fade, 0, sizeof m->fade);   /* 0x44d170 x 4 */
    fade_start(&m->fade[0], 1, 0, colour);   /* 0x401e20 -> 0x44d180(1, 0, colour) on the first free one (0x44d290) */
}

static void fade_first(Menu *m, float len, int dir, uint32_t colour)   /* 0x401e20, 0x401e70 */
{
    for (int i = 0; i < 4; i++)
        if (!(m->fade[i].t > 0)) {   /* 0x44d290 */
            fade_start(&m->fade[i], len, dir, colour);
            return;
        }
}

void menu_fade_in(Menu *m, float len, uint32_t colour) { fade_first(m, len, 0, colour); }
void menu_fade_out(Menu *m, float len, uint32_t colour) { fade_first(m, len, 1, colour); }

void menu_fades_advance(Menu *m, float dt)
{
    for (int i = 0; i < 4; i++) {
        MenuFade *f = &m->fade[i];
        if ((f->t > 0 || f->dir) && f->t > -0.2f) f->t -= dt;   /* as 0x44d1c0, which moves it only when it draws */
    }
}

void menu_draw_screen(TextList *l, uint32_t colour)
{
    uint32_t c[4];
    quad4(c, colour | 0xfe000000u);
    text_quad_int(l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, c, 0x107);
}

void menu_draw_fades(Menu *m, TextList *l, float dt)
{
    for (int i = 0; i < 4; i++) fade_draw(&m->fade[i], l, dt);
}

int menu_backdrop(const Menu *m)
{
    /* the byte table 0x409158 / 0x40913c: pages 1..0x2b take it but for 0x00, 0x1a, 0x1f, 0x23 and 0x24 */
    int id = m->cur;
    return id > 0 && id < MENU_PAGES && id != 0x1a && id != 0x1f && id != 0x23 && id != 0x24;
}

void menu_draw_backdrop(TextList *l, const TextBank *b)   /* 0x4080d8 */
{
    uint32_t c[4];
    quad4(c, 0xfe808080u);
    text_quad_cover(l, b, IMG_BACKDROP, 0, 0, 0x1ff, 0x200, -383, c, 0x107);
}

int32_t menu_frame(Menu *m, TextList *l, TextFont *f, const TextBank *cb, const TextBank *lb, float dt, uint32_t keys)
{
    if (m->cur < 0) return 0;
    MenuPage *p = &m->page[m->cur];
    if (!p->ported) return 0;
    Ctx c = { m, l, f, cb, lb, keys, dt };
    m->keys = keys;
    m->side = (int)lrintf(text_side(l));
    enter_font(&c, p);
    if (m->dt == 0) m->dt = dt;   /* a page opened first that runs no base update (0x29) has no [0x4cb994] before it */
    int32_t act = page_update(&c, p, dt);
    m->sync = 0;
    return act;
}

static MenuReq req_level(float fade, int level, int mode, int page)
{
    MenuReq r = { MENU_REQ_LEVEL, fade, level, mode, page };
    return r;
}

/* 0x4089d4 / 0x408b29: the volumes (and the pad's value, with a pad) and the progress into slot i, then page 0xd */
static void save_store(Menu *m, int i)
{
    m->save.music[i] = m->vol[1];
    m->save.sfx[i] = m->vol[0];
    m->save.slot[i] = m->game;
    m->wait = 0;
    menu_goto(m, 0x0d);
}

MenuReq menu_next_level(const Menu *m)   /* 0x407c70 */
{
    MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
    switch (m->level) {
    case 0: return req_level(0.5f, 1, 1, 1);      /* Level_01: MG_01 at once */
    case 11: return req_level(0.5f, 12, 1, 1);    /* Level_07: MG_06 at once */
    case 13: return req_level(0.5f, 16, 0, 0x1f); /* Level_08: the end of the game */
    case 16: return req_level(0.5f, 0, 0, 0x20);  /* LvlMenu: Level_01 */
    case 14: case 15: return r;
    default:
        if (m->level >= 1 && m->level <= 12) return req_level(0.5f, m->level + 1, 0, 0x20);
        return r;
    }
}

/* after "Game saved" or "Cancel save?" Yes (0x4087fd, 0x408c54): from the Garden back where it was entered from (the
 * menu's page 5, or App::NextLevel), else page 0x2b "Do you want to go to the Fantasy Garden?" */
static MenuReq save_done(Menu *m)
{
    MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
    if (m->level == 14) {
        m->level = m->garden_from;
        if (m->level == 16) return req_level(0.5f, 16, 0, 5);
        return menu_next_level(m);
    }
    menu_goto(m, 0x2b);
    return r;
}

MenuReq menu_level_end(Menu *m, int pending, float mg_time)   /* 0x4079f0 */
{
    MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
    int lv = m->level, go = 1;
    if (pending) return r;
    if (m->from_select) return req_level(0.5f, 16, 0, 0x26);   /* App+0xec: back to the level select (and App+0x190
                                                                 * |= 0x20); the progress untouched */
    if ((lv == 1 || lv == 10 || lv == 5 || lv == 12) && chop(mg_time) <= 0)   /* the mini-game again (_ftol) */
        return req_level(0.5f, lv, 1, 1);
    if (lv >= 0 && lv <= 12) m->game.level = lv + 1;   /* 0x479cd0: the next one */
    else if (lv == 13) {   /* Level_08: the difficulty up; at 4 the progress's +0x1c; Level_01 again */
        if (++m->difficulty >= 4) m->difficulty = 4, m->game.done = 1;
        m->game.level = 0;
    } else if (lv == 16)
        go = 0;
    m->game.difficulty = m->difficulty;
    if (!go) return menu_next_level(m);
    menu_goto(m, lv == 3 || lv == 8 ? 0x06 : 0x21);   /* MG_02 and MG_04: "Do you want to save?" at once */
    r.kind = MENU_REQ_MENU;
    return r;
}

int menu_character(const Menu *m)
{
    static const int k[6] = { -1, 0, 1, 3, 2, 4 };
    int i = m->page[0x20].chr;
    return i >= 0 && i < 6 ? k[i] : -1;
}

int menu_stops_world(const Menu *m)
{
    /* App::StateMachine's byte table 0x409158: bit 8 cleared for pages 0x00, 0x01, 0x02, 0x05, 0x1f, 0x21, 0x23 and
     * 0x25..0x27 */
    switch (m->cur) {
    case 0x00: case 0x01: case 0x02: case 0x05: case 0x1f: case 0x21: case 0x23: case 0x25: case 0x26: case 0x27:
        return 0;
    default: return m->cur >= 0 && m->cur < MENU_PAGES;   /* 0x2c and 0x2d are ours */
    }
}

void menu_keep_globals(Menu *m, const Menu *from)
{
    m->dt = from->dt;
    m->pulse = from->pulse;
    m->clock_a = from->clock_a, m->clock_b = from->clock_b;
    m->state = from->state;
    memcpy(m->spark, from->spark, sizeof m->spark);
    m->from_select = from->from_select;
}

MenuReq menu_action(Menu *m, int32_t act)
{
    MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
    /* the pages the switch runs every frame, whatever the update returned: the file is read or written once App+0xd4
     * (0 on the PC) has counted down, so each shows for one frame */
    switch (m->cur) {
    case 0x0c:   /* 0x40843d: Continue's load, then the slots or "Load failed." */
        if (m->wait > 0) { m->wait--; return r; }
        menu_goto(m, save_read(&m->save, m->save_path) ? 0x03 : 0x0b);
        return r;
    case 0x0d:   /* 0x408bc1: the write, then "Game saved" or "Save failed." (and the stream's fade, 0x42d570(0.5)) */
        if (m->wait > 0) { m->wait--; return r; }
        menu_goto(m, save_write(&m->save, m->save_path) ? 0x09 : 0x0a);
        return r;
    case 0x0f:   /* 0x40893e: the slots read before page 4, or back to "Do you want to save?" */
        if (m->wait > 0) { m->wait--; return r; }
        /* ours: with a file that cannot be used the original asks again for ever. Here the four slots are free (save_read
         * has cleared them), and save_write keeps the file as game.sav.bak */
        menu_goto(m, save_read(&m->save, m->save_path) || save_damaged(m->save_path) ? 0x04 : 0x06);
        return r;
    case 0x00:   /* 0x4081cb: while the input recorder [App+0xb8] replays (its frame +0xc + 60 at most its count +8) a
                  * key (0x484260(0xb)); else at once: its state [App+0xbc]+0x3d8 = 0, then LvlMenu's page 1. The
                  * recomp has no recorder: at once */
        return req_level(0.5f, 16, 0, 1);
    case 0x1b:   /* 0x408e01: the pause key with the pad back (its vtable +0x20, 0x406600, always 1 on the PC): the
                  * page App+0xdc, or the game (0x401d60(1)) */
        if (m->keys & MENU_KEY(0xb)) {
            if (m->pad_from != -1) menu_goto(m, m->pad_from);
            else r.kind = MENU_REQ_RESUME;
        }
        return r;
    case 0x1c:   /* 0x408e43: the pause key, page 0x24 and 0x401d60(0) */
        if (m->keys & MENU_KEY(0xb)) menu_goto(m, 0x24);
        return r;
    }
    if (!act) return r;
    switch (m->cur) {
    case 0x01:   /* 0x408422 */
        if (act == 3) menu_goto(m, 2);
        break;
    case 0x02:   /* 0x4082ca, the byte table 0x40924c */
        switch (act) {
        case 1:   /* 0x4082e3: a new game, the progress cleared (0x45ead0) and its difficulty taken */
            save_progress_clear(&m->game);
            m->difficulty = m->game.difficulty;
            return req_level(0.5f, 0, 1, 1);
        case 2:   /* 0x408318: by the save object's slot +0xc, 0x45ebf0: "loading" when game.sav opens, else "no saved
                   * game" (its other answers, 3..6 and 8, are the PS2's memory card pages) */
            if (save_check(m->save_path) == 0) m->wait = 0, menu_goto(m, 0x0c);
            else menu_goto(m, 0x08);
            break;
        case 4: m->back = 2; menu_goto(m, 0x1d); break;   /* 0x4083d6 */
        case 5: menu_goto(m, 0x1e); break;                /* 0x408dd3 */
        case 0x2e: menu_goto(m, 0x26); break;             /* 0x409129 */
        }
        break;
    case 0x03:   /* 0x408486: slot 0x10.. loaded into the progress, its difficulty and volumes taken, page 5 */
        if (act >= 0x10 && act <= 0x13) {
            int i = act - 0x10;
            m->game = m->save.slot[i];
            m->difficulty = m->game.difficulty;
            m->vol[1] = m->save.music[i] ? m->save.music[i] : 1;
            m->vol[0] = m->save.sfx[i];
            menu_goto(m, 0x05);
        } else if (act == 0x1c)
            menu_goto(m, 0x02);
        break;
    case 0x04:   /* 0x408971: a slot that holds a game asks first (page 0x18), a free one is written */
        if (act >= 0x10 && act <= 0x13) {
            int i = act - 0x10;
            m->save_slot = i;
            if (!save_slot_free(&m->save.slot[i])) menu_goto(m, 0x18);
            else save_store(m, i);
        } else if (act == 0x1c)
            menu_goto(m, 0x06);
        break;
    case 0x05:   /* 0x408579 */
        switch (act) {
        case 44:   /* 0x408594: the saved level, with page 0x20 over it (MG_01 and MG_06 start at once) */
            m->difficulty = m->game.difficulty;
            if (m->game.level == 1 || m->game.level == 12) return req_level(0.5f, m->game.level, 1, 1);
            return req_level(0.5f, m->game.level, 0, 0x20);
        case 45: return req_level(0.5f, 14, 1, 1);   /* 0x40905d: the Fantasy Garden */
        case 46: menu_goto(m, 0x2a); break;                         /* 0x408743: the bonus area */
        case 4: m->back = 5; menu_goto(m, 0x1d); break;             /* 0x4085e6 */
        case 0x1c: menu_goto(m, 0x02); break;                       /* 0x408d39 */
        }
        break;
    case 0x06:   /* 0x408767: Yes reads the slots first when game.sav opens (page 0xf), else clears them (page 4) */
        if (act == 14) {
            if (save_check(m->save_path) == 0) m->wait = 0, menu_goto(m, 0x0f);
            else {
                for (int i = 0; i < SAVE_SLOTS; i++) save_progress_clear(&m->save.slot[i]);   /* 0x4717f0 */
                menu_goto(m, 0x04);
            }
        } else if (act == 15)
            menu_goto(m, 0x07);
        break;
    case 0x07:   /* 0x4087df: "Cancel save?" */
        if (act == 14) return save_done(m);
        if (act == 15) menu_goto(m, 0x06);
        break;
    case 0x08: case 0x0b:   /* 0x408422 */
        if (act == 3) menu_goto(m, 0x02);
        break;
    case 0x09:   /* 0x408c4b */
        if (act == 3) return save_done(m);
        break;
    case 0x0a:   /* 0x408c30 */
        if (act == 3) menu_goto(m, 0x06);
        break;
    case 0x18:   /* 0x408a9b: write over the slot page 4 chose */
        if (act == 14) save_store(m, m->save_slot);
        else if (act == 15 || act == 0x1c) menu_goto(m, 0x06);
        break;
    case 0x20:   /* 0x408172: the game starts; App::Frame puts the character on 5 frames later (App+0x17c) */
        if (act == 3) r.kind = MENU_REQ_GAME;
        break;
    case 0x1f:   /* the end of the game: page 1 again, 0x401d60(0) */
        if (act == 3) menu_goto(m, 0x01);
        break;
    case 0x21:   /* 0x40819b: "Do you want to save?", App+0 = 0 */
        if (act == 3) menu_goto(m, 0x06);
        break;
    case 0x2b:   /* 0x40910c: Yes the Garden, No the next level */
        if (act == 14) return req_level(0.5f, 14, 1, 1);
        if (act == 15) return menu_next_level(m);
        break;
    case 0x1a:   /* 0x408dc4 */
        if (act == 3) r.kind = MENU_REQ_RESUME;
        else if (act == 4) m->back = 0x1a, menu_goto(m, 0x1d);
        else if (act == 5) menu_goto(m, 0x1e);
        break;
    case 0x1d:   /* 0x408c9a */
        if (act == 3 && m->set) m->set->changed |= MENU_SET_VOLUMES;   /* into general.cfg, as 0x408511 */
        if (act == 3 || act == 0x1c) menu_goto(m, m->back);
        else if (act == 0x40) menu_goto(m, 0x2c);
        else if (act == 0x41) menu_goto(m, 0x2d);
        else if (act == 0x1b) menu_goto(m, 0x22);   /* no item of the options gives it on the PC */
        break;
    case 0x2c: case 0x2d:
        if (act == 3 || act == 0x1c) menu_goto(m, 0x1d);
        break;
    case 0x22:   /* 0x408cd5 */
        if (act == 3 || act == 0x1c) menu_goto(m, 0x1d);
        break;
    case 0x23:   /* 0x408cf5: a new game's progress (0x45ead0), then RequestLevel(0.5, 16, 0, 1) */
        if (act == 3) {
            save_progress_clear(&m->game);
            return req_level(0.5f, 16, 0, 1);
        }
        break;
    case 0x27:   /* 0x409124 */
        if (act == 3) menu_goto(m, 0x26);
        break;
    case 0x1e:   /* 0x408d1f */
        if (act == 14) {
            if (m->level == 16) r.kind = MENU_REQ_QUIT, r.fade = 0.5f;   /* 0x407dd0(0.5) */
            else if (m->level == 14) menu_goto(m, 6);                    /* Garden: "Do you want to save?" */
            else return req_level(0.5f, 16, 0, 1);
        } else if (act == 15 || act == 0x1c) {
            if (m->level == 16) menu_goto(m, 2);
            else if (m->prev != -1) menu_goto(m, 0x1a);   /* 0x407fa0 */
            else r.kind = MENU_REQ_RESUME;
        }
        break;
    case 0x2a:   /* 0x408602, the byte table 0x409348 */
        switch (act) {
        case 6: menu_goto(m, 0x28); break;   /* 0x408755: the recipes */
        case 7:   /* 0x40861d: the trailer, Videos\10.avi (20 in French) in App's state 2 (0x401f20); the music
                   * stopped (0x42d420(0)); at the video's end page 0x2a's enter again (0x402150, the page itself not
                   * changed: menu_reenter) and the title music */
            r.kind = MENU_REQ_VIDEO, r.level = m->lang == 0 ? 20 : 10;
            return r;
        case 8: menu_goto(m, 0x25); break;   /* 0x408675: the music */
        case 9: menu_goto(m, 0x26); break;   /* 0x409129: the level select */
        case 0x1c: menu_goto(m, 0x05); break;   /* 0x408567 */
        }
        break;
    case 0x28:   /* 0x408687: recipe 0xa.. on page 0x29 */
        if (act >= 0xa && act <= 0xd) {
            menu_goto(m, 0x29);
            recipe_set(&m->page[0x29], act - 0xa);
        } else if (act == 0x1c)
            menu_goto(m, 0x2a);   /* 0x408743 */
        break;
    case 0x29:   /* 0x408735 */
        if (act == 0x1c) menu_goto(m, 0x28);
        else if (act == 0x28) menu_goto(m, 0x2a);
        break;
    case 0x25:   /* 0x408f76: back to the page before */
        if (act == 0x1c && m->prev >= 0) menu_goto(m, m->prev);
        break;
    case 0x26:   /* 0x408f96, the byte tables 0x4094a4 / 0x409458: a level, with page 0x20 over it (mode 0) but the
                  * Garden, MG_01 and MG_06 (1, 1); 3 page 2, back page 0x2a, anything else page 1 */
        if (act >= 0x1d && act <= 0x2b) {
            static const int lv[15] = { 0, 2, 4, 6, 7, 9, 11, 13, 14, 1, 3, 5, 8, 10, 12 };
            int v = lv[act - 0x1d];
            return v == 14 || v == 1 || v == 12 ? req_level(0.5f, v, 1, 1) : req_level(0.5f, v, 0, 0x20);
        }
        if (act == 3) menu_goto(m, 0x02);            /* 0x408d39 */
        else if (act == 0x1c) menu_goto(m, 0x2a);    /* 0x408743 */
        else menu_goto(m, 0x01);                     /* 0x4090fa */
        break;
    case 0x24:   /* 0x408e5c: App+0x18c, App+0x184's extension, then level 16's page 1 */
        if (act >= 0x14 && act <= 0x17) {
            static const int lang[4] = { 1, 0, 2, 3 };   /* eng, fra, dan, nor */
            m->lang = lang[act - 0x14];
            return req_level(0.1f, 16, 0, 1);
        }
        break;
    }
    return r;
}
