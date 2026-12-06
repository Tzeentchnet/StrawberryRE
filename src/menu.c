/* menu.c - the menus of Strawberry.exe (ROADMAP Phase 5, docs/MENU.md). See menu.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "menu.h"
#include "crtrand.h"
#include "hud.h"
#include <math.h>
#include <string.h>

/* images of the common bank ([0x50ba1c] + 0x138 n) and of the level's bank ([0x50ba24] + 0x138 n) */
#define IMG_SPARK 102      /* +0x7c50: the panel's sparkles */
#define IMG_PANEL 117      /* +0x8e98: the panel, the banner, the slider arrows, the frame's ends */
#define IMG_BACKDROP 118   /* +0x8fd0: App::StateMachine's backdrop */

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

int menu_ported(int id)
{
    return id == 0x00 || id == 0x01 || id == 0x02 || id == 0x1a || id == 0x1d || id == 0x1e || id == 0x24;
}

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
    /* page 0x1a (0x4bd06c): pause, Continue / Options / Quit */
    static const MenuItem p1a[] = { { 0x2001c, 1, 3, 0 }, { 0x2002d, 1, 4, 0 }, { 0x2001a, 1, 5, 0 } };
    page_items(&m->page[0x1a], p1a, 3);
    /* page 0x1d (0x4bed10): the options, two sliders and Continue */
    static const MenuItem p1d[] = { { 0x2002f, 0x10, 0, 0 }, { 0x20030, 0x10, 0, 0 }, { 0x2001c, 1, 3, 0 } };
    page_items(&m->page[0x1d], p1d, 3);
    m->page[0x1d].keep = 1;
    options_values(m);
    /* page 0x1e (0x4bd180): the table 0x4d0d10, which its enter turns about: the question, Yes, No, a blank */
    static const MenuItem p1e[] = { { 0x2001b, 2, 0, 0 }, { 0x2001d, 1, 14, 0 }, { 0x2001e, 1, 15, 0 }, { 0x20001, 2, 0, 0 } };
    page_items(&m->page[0x1e], p1e, 4);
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

/* vtable +0x00: the items' font size */
static float page_size(int id) { return id == 0x01 ? 40.0f : id == 0x26 ? 22.0f : k_size; }   /* 0x44f7d0, 0x44fb40 */
/* vtable +0x30: the list's top, times the font's height */
static float page_top(int id)
{
    switch (id) {
    case 0x00: return 0.7f;                                         /* 0x44f7f0 */
    case 0x01: case 0x02: case 0x1d: case 0x24: return 0.6f;        /* 0x44fc20 */
    case 0x1e: return 0.4f;                                         /* 0x44fca0 */
    case 0x1a: return 0.05f;                                        /* 0x44fa50 */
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
    case 0x1d: return 3;                               /* 0x478ef0 */
    case 0x1e: return m->prev != -1 ? ~0u : 0;         /* 0x44f710 */
    case 0x1a: return 1;                               /* 0x44f750 */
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
 * half, then the grey from 254 down to 127; out the other way round). Style 1, the only one 0x559e98 has, draws no
 * middle */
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
    quad4(col, al << 24 | g << 16 | g << 8 | g);
    int w = frame_width(F->wkind), u0 = frame_width(1) / 2 - w / 2, h = F->h, left = frame_left(F);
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

static void base_up(Menu *m, MenuPage *p)   /* 0x44e7f0 (sound 0x41) */
{
    int start = p->cursor, n = page_count(m, p);
    do {
        if (--p->cursor < 0) p->cursor = n - 1;
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = 0;
}

static void base_down(Menu *m, MenuPage *p)   /* 0x44e860 (sound 0x41) */
{
    int start = p->cursor, n = page_count(m, p);
    do {
        if (++p->cursor >= n) p->cursor = 0;
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = p->cursor == start ? k_half : 0;
}

static void base_side(Menu *m, MenuPage *p, int right)   /* 0x44e8f0 right, 0x44e9b0 left (sound 0x42) */
{
    MenuItem *it = &p->item[p->cursor];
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
}

static int32_t base_confirm(MenuPage *p)   /* 0x44eab0: sound 0x3f, or 0x43 for a locked 0x400 item */
{
    const MenuItem *it = &p->item[p->cursor];
    if (!(it->flags & 1) || ((it->flags & 0x400) && it->value == 1)) return 0;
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
    m->sync &= ~1;
}

/* 0x44eba0(logo, pictures, panel, keep): the twenty sparkles always; the panel at the bottom, the top banner, the two
 * pictures of the level bank that bob, the logo of the language and the title (string 0x2005e). In state 0 only:
 * states 1..4 (the slide and the flash) never run */
static void panel(Ctx *c, int logo, int pics, int with_panel)
{
    Menu *m = c->m;
    TextList *l = c->l;
    const TextBank *cb = c->cb, *lb = c->lb;
    sync_clock(m);
    const float *cs = hud_cos_table();
    uint32_t col[4];
    float c0 = 0, c1 = 0;
    if (pics) {   /* 512 steps a turn, 716.8 a second: the pictures bob once in 0.714 s, half a turn apart */
        c0 = cs[ftol(m->clock_a * 716.8f) & 0x1ff];
        c1 = cs[ftol((m->clock_a + 0.5f) * 716.8f) & 0x1ff];
    }
    for (int i = 0; i < 20; i++) {
        int32_t n = ++m->spark[i];
        if (n > 40) {
            m->spark[i] = -300 + (int32_t)(crt_rand() % 295u);   /* 0x41ffd0(-300, -5) */
            continue;
        }
        if (n <= 0) continue;
        uint32_t v = (uint32_t)(n < 20 ? n * 8 : (40 - n) * 8);
        quad4(col, 0xfe000000u | v << 16 | v << 8 | v);
        text_quad_int(l, cb, IMG_SPARK, k_spark_x[i] - 30, k_spark_y[i] - 30, 60, 60, 0, 0, 64, 64, col, 0x207);
    }
    if (with_panel) {
        /* k' = 1 - k = 0 in state 0: the corners at x 640 / 212.3 (+ 329 k', + 427.7 k') */
        const float xy[4][2] = { { 640, 301.9f }, { 212.3f, 301.9f }, { 212.3f, 480 }, { 640, 480 } };
        const float st[4][2] = { { 375, 184 }, { 375, 511 }, { 511, 511 }, { 511, 184 } };
        quad4(col, 0xaa808080u);
        text_quad_free(l, cb, IMG_PANEL, xy, st, col, 0x107);
        quad4(col, 0xfe808080u);   /* the bottom left, x - 379.6 k' */
        text_quad_int(l, cb, IMG_PANEL, 0, 480 - 150, 380, 150, 220, 67, 292, 115, col, 0x107);
        quad4(col, 0x80808080u);   /* the top banner, mirrored, y - 124 k' */
        text_quad_int(l, cb, IMG_PANEL, 0, 0, 640, 124, 0, 182, -512, -116, col, 0x107);
    }
    quad4(col, 0xfe808080u);
    if (pics) text_quad_int(l, lb, 0, -20, ftol(c0 * 20) + 130, 256, 157, 298, 0, 213, 131, col, 0x107);
    if (logo) {   /* by the language App+0x18c: fra 6, dan 10, nor 9; eng the level image 0's corner */
        int img = m->lang == 0 ? 6 : m->lang == 2 ? 10 : m->lang == 3 ? 9 : 0;
        text_quad_int(l, lb, img, 320 - 313 / 2, 60, 313, 175, 0, 0, img ? 255 : 261, img ? 255 : 146, col, 0x107);
    }
    if (pics) text_quad_int(l, lb, 0, 390, ftol((1 - c1) * 20) + 15, 383, 239, 0, 147, 319, 199, col, 0x107);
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
    } else if (fl & 0x300) {   /* strings 0x1d/0x1e or 0x32/0x33 */
        n = wcat(buf, 0, str, cap);
        n = wcat1(buf, n, sp1, cap);
        if (s12 && s12[0]) n = wcat1(buf, n, s12[0], cap);
        for (int r = 0; r < 3; r++) n = wcat1(buf, n, sp1, cap);
        text_font_measure(f, buf, w3, h);
        uint32_t ref = fl & 0x100 ? (it->value == 0 ? 0x2001e : 0x2001d) : (it->value == 0 ? 0x20033 : 0x20032);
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
        float s = fit(f, text_string(c->cb, p->item[i].str), f->vw - 16, S0, 15);
        if (s < S) S = s;
    }
    float y = page_top(p->id) * f->vh;
    for (int i = 0; i < n; i++) {
        MenuItem *it = &p->item[i];
        uint32_t fl = it->flags;
        int sel = p->cursor == i;
        text_font_size(f, fl & 0x20 ? S * 0.8f : S);
        float si = f->size, w0, h0, w, h;
        const uint16_t *str = text_string(c->cb, it->str);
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
        const uint16_t *str = text_string(c->cb, it->str);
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

/* page 0x24's draw 0x476ba0: the level image 5 over the screen, then four flags and names of the level image 4, the
 * chosen one (+0x18) opaque, the others at alpha 0x80 */
static void lang_draw(Ctx *c, MenuPage *p)
{
    static const float v[4] = { 2.5f, 86.5f, 170.5f, 212.5f };   /* the switch 0x476d00 */
    uint32_t col[4];
    if (p->b1c) return;   /* +0x1c == 1 */
    quad4(col, 0xfe808080u);
    text_quad_int(c->l, c->lb, 5, 0, 0, 640, 480, 0, 0x1ff, 0x200, -383, col, 0x107);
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
    const float xy[4][2] = { { 640 + kp * 329, 301.9f }, { 212.3f + kp * 427.7f, 301.9f }, { 212.3f + kp * 427.7f, 480 },
                             { 640 + kp * 329, 480 } };
    const float st[4][2] = { { 375, 184 }, { 375, 511 }, { 511, 511 }, { 511, 184 } };
    const TextBank *cb = c->cb, *lb = c->lb;
    quad4(q, 0xaa808080u);
    text_quad_free(l, cb, IMG_PANEL, xy, st, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_free(l, lb, 2, xy, st, q, 0x207);
    int bx = -ftol(kp * 379.6f);
    quad4(q, 0xfe808080u);
    text_quad_int(l, cb, IMG_PANEL, bx, 480 - 150, 380, 150, 220, 67, 292, 115, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 2, bx, 480 - 150, 380, 150, 220, 67, 292, 115, q, 0x207);
    int by = -ftol(kp * 124);
    quad4(q, 0x80808080u);
    text_quad_int(l, cb, IMG_PANEL, 0, by, 640, 124, 0, 182, -512, -116, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 2, 0, by, 640, 124, 0, 182, -512, -116, q, 0x207);
    int dy = ftol(c0 * 20), dx = ftol((1 - mv) * 250);
    quad4(q, 0xfe808080u);
    text_quad_int(l, lb, 0, -20 - dx, dy + 130, 256, 157, 298, 0, 213, 131, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, -20 - dx, dy + 130, 256, 157, 298, 0, 213, 131, q, 0x207);
    int img = m->lang == 0 ? 6 : m->lang == 2 ? 10 : m->lang == 3 ? 9 : 0, lx = 320 - 313 / 2;
    quad4(q, col);
    text_quad_int(l, lb, img, lx, 60, 313, 175, 0, 0, img ? 255 : 261, img ? 255 : 146, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, lx, 60, 313, 175, 0, 0, 261, 146, q, 0x207);
    int dy2 = ftol((1 - c1) * 20);
    quad4(q, 0xfe808080u);
    text_quad_int(l, lb, 0, dx + 390, dy2 + 15, 383, 239, 0, 147, 319, 199, q, 0x107);
    quad4(q, flash);
    if (flash) text_quad_int(l, lb, 1, dx + 390, dy2 + 15, 383, 239, 0, 147, 319, 199, q, 0x207);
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
        if (1.8f - k_b2 < p->pt) p->st = 7, frame_fade_out(&m->frame, 0, 0.001f);
        fade_draw(&p->pfade, c->l, dt);
        return;
    }
    menu_draw_backdrop(c->l, c->cb);
    panel(c, 0, 0, 1);
    list2_draw(c, p);
    fade_draw(&p->pfade, c->l, dt);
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
    case 0x1a: pause_draw(c, p); break;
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
    default: list_draw(c, p); break;
    }
}

/* page 0x1d's left and right (0x478d20, 0x478dc0): the base's, then the volume of the slider */
static void options_side(Menu *m, MenuPage *p, int right)
{
    base_side(m, p, right);
    if (p->cursor == 0) m->vol[0] = p->item[0].value;
    else if (p->cursor == 1) m->vol[1] = p->item[1].value ? p->item[1].value : 1;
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
        else base_side(m, p, 1);
    }
    if (keys & MENU_KEY(0)) {   /* +0x48; page 0x24's is its +0x40 (0x476d70) */
        if (lang) { if (!p->b1c && --p->i18 < 0) p->i18 = 3; if (!p->b1c) m->pulse = 0; }
        else if (id == 0x1d) options_side(m, p, 0);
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
            p->keep = p->action != 0x1b;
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
        else if (act == 0x1c) go = (page_flags(m, p->id) & 2) != 0;
        if (go) p->st = 5, p->t = 0, p->act2 = act;
    }
    frame_update(F, dt);
    return ret ? p->act2 : 0;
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
    default: return base_update(c, p, dt);
    }
}

void menu_clear(Menu *m) { m->cur = -1; }

void menu_goto(Menu *m, int id)
{
    if (id < 0 || id >= MENU_PAGES) return;
    m->prev = m->cur;
    m->cur = id;
    MenuPage *p = &m->page[id];
    Ctx c = { m, NULL, NULL, NULL, NULL, 0 };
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
    default: base_enter(m, p); break;
    }
}

/* the second base's enter needs the font for a line's height: menu_frame gives it before the first update */
static void enter_font(Ctx *c, MenuPage *p)
{
    if (p->lh == 0 && c->f && (p->id == 0x1a || p->id == 0x1e || (p->id == 0x1d && p->from != 2))) {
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
    int second = p->id == 0x1a || p->id == 0x1e || (p->id == 0x1d && ri(b, 0x3c) != 2);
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
    }
    MenuFrame *f = &m->frame;
    f->x = ri(F, 0), f->y = ri(F, 4), f->tx = ri(F, 8), f->ty = ri(F, 0xc), f->sx = ri(F, 0x10), f->sy = ri(F, 0x14);
    f->wkind = ri(F, 0x18), f->style = ri(F, 0x1c), f->colour = (uint32_t)ri(F, 0x20);
    f->hstate = ri(F, 0x38), f->anchor = ri(F, 0x3c), f->htarget = ri(F, 0x40), f->h = ri(F, 0x44);
    f->ht = rf(F, 0x48), f->hdur = rf(F, 0x4c), f->mstate = ri(F, 0x50), f->mt = rf(F, 0x54), f->mdur = rf(F, 0x58);
    f->fstate = ri(F, 0x5c), f->farg = ri(F, 0x60), f->ft = rf(F, 0x64), f->fdur = rf(F, 0x68);
    m->pulse = r->pulse, m->clock_a = r->clock_a, m->clock_b = r->clock_b, m->state = r->state, m->dt = r->dt;
    memcpy(m->spark, r->spark, sizeof m->spark);
    m->vol[0] = r->vol[0], m->vol[1] = r->vol[1];
    if (p->id == 0x1d) options_values(m);   /* the sliders' values (the item table 0x4d1180) follow the volumes */
    for (int i = 0; i < 4 && r->have_fades; i++) {
        const uint8_t *q = r->fades + 0x14 * i;
        m->fade[i].t = rf(q, 0), m->fade[i].dur = rf(q, 4);
        m->fade[i].rgb = (uint32_t)ri(q, 8), m->fade[i].alpha = (uint32_t)ri(q, 0xc), m->fade[i].dir = q[0x10];
    }
    m->sync = 0;
}

void menu_enter_level16(Menu *m, int page)
{
    m->level = 16;
    memset(m->fade, 0, sizeof m->fade);   /* LoadLevel: the four cleared, none started for level 16 */
    menu_clear(m);                        /* 0x406760 -> 0x44dc50 */
    menu_goto(m, page);                   /* App::Frame 0x402449 (0x407fc0 for page 1) */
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
    return id > 0 && id <= 0x2b && id != 0x1a && id != 0x1f && id != 0x23 && id != 0x24;
}

void menu_draw_backdrop(TextList *l, const TextBank *b)   /* 0x4080d8 */
{
    uint32_t c[4];
    quad4(c, 0xfe808080u);
    text_quad_int(l, b, IMG_BACKDROP, 0, 0, 640, 480, 0, 0x1ff, 0x200, -383, c, 0x107);
}

int32_t menu_frame(Menu *m, TextList *l, TextFont *f, const TextBank *cb, const TextBank *lb, float dt, uint32_t keys)
{
    if (m->cur < 0) return 0;
    MenuPage *p = &m->page[m->cur];
    if (!p->ported) return 0;
    Ctx c = { m, l, f, cb, lb, keys };
    enter_font(&c, p);
    int32_t act = page_update(&c, p, dt);
    m->sync = 0;
    return act;
}

static MenuReq req_level(float fade, int level, int mode, int page)
{
    MenuReq r = { MENU_REQ_LEVEL, fade, level, mode, page };
    return r;
}

MenuReq menu_action(Menu *m, int32_t act)
{
    MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
    if (!act) return r;
    switch (m->cur) {
    case 0x01:   /* 0x408422 */
        if (act == 3) menu_goto(m, 2);
        break;
    case 0x02:   /* 0x4082ca, the byte table 0x40924c */
        switch (act) {
        case 1: return req_level(0.5f, 0, 1, 1);   /* 0x4082e3: a new game (0x45ead0 resets the progress) */
        case 2: r.kind = MENU_REQ_SAVE; return r;  /* 0x408318: by the save object's state, pages 8, 0xc, 0x10..0x12 */
        case 4: m->back = 2; menu_goto(m, 0x1d); break;   /* 0x4083d6 */
        case 5: menu_goto(m, 0x1e); break;                /* 0x408dd3 */
        case 0x2e: menu_goto(m, 0x26); break;             /* 0x409129 */
        }
        break;
    case 0x1a:   /* 0x408dc4 */
        if (act == 3) r.kind = MENU_REQ_RESUME;
        else if (act == 4) m->back = 0x1a, menu_goto(m, 0x1d);
        else if (act == 5) menu_goto(m, 0x1e);
        break;
    case 0x1d:   /* 0x408c9a */
        if (act == 3 || act == 0x1c) menu_goto(m, m->back);
        else if (act == 0x1b) menu_goto(m, 0x22);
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
