/* menu.c - the menus of Strawberry.exe (ROADMAP Phase 5, docs/MENU.md). See menu.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "menu.h"
#include "crtrand.h"
#include "hud.h"
#include <math.h>
#include <string.h>

/* images of the common bank ([0x50ba1c] + 0x138 n) and of the level's bank ([0x50ba24] + 0x138 n) */
#define IMG_SPARK 102      /* +0x7c50: the panel's sparkles */
#define IMG_PANEL 117      /* +0x8e98: the panel, the banner, the slider arrows */
#define IMG_BACKDROP 118   /* +0x8fd0: App::StateMachine's backdrop */

static const float k_size = 28;          /* [0x4cb99c]: the base's vtable +0x00 and 0x44ddc0's font size */
static const float k_period = 0.5f;      /* [0x4cb998]: the pulse's period */
static const float k_half = 0.25f;       /* [0x5349bc] = [0x4cb998] x 0.5 (0x44d2c0) */
static const uint32_t k_text = 0xfe80487au, k_sel = 0xfe7f747eu, k_shadow = 0xfe4b1828u;   /* +0x20, +0x24, +0x28 */

/* the twenty sparkles of the panel: x 0x4cb9a0, y 0x4cb9f0, the counters' first values 0x4cba40 */
static const int32_t k_spark_x[20] = { 51, 280, 458, 606, 626, 448, 361, 84, 7, 24, 25, 129, 264, 150, 158, 306, 449, 449, 402, 262 };
static const int32_t k_spark_y[20] = { 124, 44, 38, 36, 181, 427, 178, 135, 176, 310, 353, 468, 295, 271, 58, 78, 90, 208, 292, 323 };
static const int32_t k_spark_0[20] = { -5, -16, -45, -116, -152, -200, -155, -144, -55, -145, -12, -54, -71, -256, -248, -166, -85, -153, -215, -296 };

static void quad4(uint32_t c[4], uint32_t v) { c[0] = c[1] = c[2] = c[3] = v; }

static int32_t ftol(float v) { return (int32_t)lrintf(v); }   /* fistp, rounding to nearest */

/* ---- the pages: their items (the tables the vtables' +0x10 return) and what differs from the base ---- */

static void page_items(MenuPage *p, const MenuItem *it, int n)
{
    if (n > MENU_MAX_ITEMS) n = MENU_MAX_ITEMS;
    memcpy(p->item, it, sizeof *it * (size_t)n);
    p->nitem = n;
}

void menu_init(Menu *m, int lang)
{
    memset(m, 0, sizeof *m);
    for (int i = 0; i < MENU_PAGES; i++) m->page[i].id = i;
    m->cur = m->prev = -1;
    m->lang = lang;
    memcpy(m->spark, k_spark_0, sizeof m->spark);
    /* page 0x00 (vtable 0x4bd1ec): "Press a key", blinking (0x801) */
    static const MenuItem p00[] = { { 0x20022, 0x801, 3, 0 } };
    page_items(&m->page[0x00], p00, 1);
    /* page 0x02 (0x4becbc): the main menu, New Adventure / Continue Adventure / Options / Quit */
    static const MenuItem p02[] = { { 0x20023, 1, 1, 0 }, { 0x20024, 1, 2, 0 }, { 0x2002d, 1, 4, 0 }, { 0x2001a, 1, 5, 0 } };
    page_items(&m->page[0x02], p02, 4);
    /* page 0x24 (0x4bc820): the language page; its one item is not drawn */
    static const MenuItem p24[] = { { 0x20001, 1, 15, 0 } };
    page_items(&m->page[0x24], p24, 1);
    m->page[0x00].ported = m->page[0x02].ported = m->page[0x24].ported = 1;
}

/* vtable +0x30: the list's top, times the font's height */
static float page_top(int id) { return id == 0x00 ? 0.7f : id == 0x02 || id == 0x24 ? 0.6f : 0.1f; }   /* 0x44f7f0, 0x44fc20, 0x44f690 */

/* ---- the base page, vtable 0x4bd240 ---- */

static void base_enter(Menu *m, MenuPage *p)   /* 0x44dd20 */
{
    p->cursor = 0;
    p->input = 1;
    if (!p->nitem || !(p->item[0].flags & 2)) {
        p->arrow_t = 0, p->arrow_dir = 1;
        return;
    }
    int start = 0;
    do {
        if (++p->cursor >= p->nitem) p->cursor = 0;
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = p->cursor == start ? k_half : 0;
    p->arrow_t = 0, p->arrow_dir = 1;
}

static void base_up(Menu *m, MenuPage *p)   /* 0x44e7f0 (sound 0x41) */
{
    int start = p->cursor;
    do {
        if (--p->cursor < 0) p->cursor = p->nitem - 1;
    } while ((p->item[p->cursor].flags & 2) && p->cursor != start);
    m->pulse = 0;
}

static void base_down(Menu *m, MenuPage *p)   /* 0x44e860 (sound 0x41) */
{
    int start = p->cursor;
    do {
        if (++p->cursor >= p->nitem) p->cursor = 0;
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

/* ---- the panel 0x44eba0 and its clocks 0x44eb20 ---- */

static void clocks(Menu *m)   /* 0x44eb20(5): what every caller passes; the state is left alone */
{
    m->clock_a += m->dt;
    m->clock_b += m->dt;
}

/* 0x44eba0(logo, pictures, panel, keep): the twenty sparkles always; the panel at the bottom, the top banner, the two
 * pictures of the level bank that bob, the logo of the language and the title (string 0x2005e). In state 0 only:
 * states 1..4 (the slide and the flash) never run */
static void panel(Menu *m, TextList *l, TextFont *f, const TextBank *cb, const TextBank *lb, int logo, int pics,
                  int with_panel)
{
    const float *cs = hud_cos_table();
    uint32_t c[4];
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
        quad4(c, 0xfe000000u | v << 16 | v << 8 | v);
        text_quad_int(l, cb, IMG_SPARK, k_spark_x[i] - 30, k_spark_y[i] - 30, 60, 60, 0, 0, 64, 64, c, 0x207);
    }
    if (with_panel) {
        /* k' = 1 - k = 0 in state 0: the corners at x 640 / 212.3 (+ 329 k', + 427.7 k') */
        const float xy[4][2] = { { 640, 301.9f }, { 212.3f, 301.9f }, { 212.3f, 480 }, { 640, 480 } };
        const float st[4][2] = { { 375, 184 }, { 375, 511 }, { 511, 511 }, { 511, 184 } };
        quad4(c, 0xaa808080u);
        text_quad_free(l, cb, IMG_PANEL, xy, st, c, 0x107);
        quad4(c, 0xfe808080u);   /* the bottom left, x - 379.6 k' */
        text_quad_int(l, cb, IMG_PANEL, 0, 480 - 150, 380, 150, 220, 67, 292, 115, c, 0x107);
        quad4(c, 0x80808080u);   /* the top banner, mirrored, y - 124 k' */
        text_quad_int(l, cb, IMG_PANEL, 0, 0, 640, 124, 0, 182, -512, -116, c, 0x107);
    }
    quad4(c, 0xfe808080u);
    if (pics) text_quad_int(l, lb, 0, -20, ftol(c0 * 20) + 130, 256, 157, 298, 0, 213, 131, c, 0x107);
    if (logo) {   /* by the language App+0x18c: fra 6, dan 10, nor 9; eng the level image 0's corner */
        int img = m->lang == 0 ? 6 : m->lang == 2 ? 10 : m->lang == 3 ? 9 : 0;
        text_quad_int(l, lb, img, 320 - 313 / 2, 60, 313, 175, 0, 0, img ? 255 : 261, img ? 255 : 146, c, 0x107);
    }
    if (pics) text_quad_int(l, lb, 0, 390, ftol((1 - c1) * 20) + 15, 383, 239, 0, 147, 319, 199, c, 0x107);
    if (logo && f) {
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

/* ---- the item list 0x44df50 ---- */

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

static void list_draw(Menu *m, MenuPage *p, TextList *l, TextFont *f, const TextBank *cb)
{
    if (!f) return;
    float S = k_size;
    for (int i = 0; i < p->nitem; i++) {
        float s = fit(f, text_string(cb, p->item[i].str), f->vw - 16, k_size, 15);
        if (s < S) S = s;
    }
    float y = page_top(p->id) * f->vh;
    const uint16_t *sp = text_string(cb, 0x20018), *s12 = text_string(cb, 0x20012), *dg = text_string(cb, 0x20000);
    uint16_t sp1 = sp && sp[0] ? sp[1] : 0x20;
    for (int i = 0; i < p->nitem; i++) {
        MenuItem *it = &p->item[i];
        uint32_t fl = it->flags;
        int sel = p->cursor == i;
        text_font_size(f, fl & 0x20 ? S * 0.8f : S);
        float si = f->size, w0, h0, w, h;
        const uint16_t *str = text_string(cb, it->str);
        if (!str) str = (const uint16_t *)L"";
        text_font_measure(f, str, &w0, &h0);
        if (!(fl & 0x800) && sel) {   /* the selected item: 3 more, or 3 cos(4 pi pulse) more */
            float sz = (fl & 0x300) || (fl & 0x10) ? si + 3 : (float)(cos((double)m->pulse * (double)12.566371f) * 3.0 + si);
            text_font_size(f, sz);
        }
        text_font_measure(f, str, &w, &h);
        float off = (h0 - h) * 0.25f, W = f->vw, x;
        if (fl & 4) x = (W - w) - W * 0.01f;
        else if (fl & 8) x = W * 0.01f;
        else if (fl & 0x80) x = W * 0.5f * 0.5f - w * 0.5f;
        else if (fl & 0x40) x = W;
        else x = W * 0.5f - w * 0.5f;
        uint16_t buf[512];
        float w3 = 0;
        int arrows = 0;
        if (fl & 0x10) {   /* a slider: "text   < value >" */
            uint16_t num[16];
            int k = 0, v = it->value < 0 ? 0 : it->value;
            char t[12];
            int nt = 0;
            do t[nt++] = (char)(v % 10), v /= 10;
            while (v && nt < 11);
            while (nt) num[k++] = dg ? dg[(int)t[--nt]] : (uint16_t)('0' + t[--nt]);
            num[k] = 0;
            int n = wcat(buf, 0, str, 512);
            for (int r = 0; r < 3; r++) n = wcat1(buf, n, sp1, 512);
            text_font_measure(f, buf, &w3, &h);
            n = wcat(buf, n, num, 512);
            n = wcat(buf, n, text_string(cb, 0x2000f), 512);
            text_font_measure(f, buf, &w, &h);
            str = buf;
            x = W * 0.5f - w * 0.5f;
            arrows = 1;
        }
        if (fl & 0x300) {   /* a toggle: "text <   On" (strings 0x1d/0x1e or 0x32/0x33) */
            int n = wcat(buf, 0, str, 512);
            n = wcat1(buf, n, sp1, 512);
            if (s12 && s12[0]) n = wcat1(buf, n, s12[0], 512);
            for (int r = 0; r < 3; r++) n = wcat1(buf, n, sp1, 512);
            text_font_measure(f, buf, &w3, &h);
            uint32_t ref = fl & 0x100 ? (it->value == 0 ? 0x2001e : 0x2001d) : (it->value == 0 ? 0x20033 : 0x20032);
            n = wcat(buf, n, text_string(cb, ref), 512);
            text_font_measure(f, buf, &w, &h);
            str = buf;
            x = W * 0.5f - w * 0.5f;
            arrows = 1;
        }
        if (arrows && !(m->pulse < k_half && sel)) {   /* the two arrows, the pressed one lit for 0.1 s */
            float sz = f->size, aw = sz * 0.75f;
            uint32_t c[4];
            for (int r = 0; r < 2; r++) {
                uint32_t col = 0xfe404040u;
                if (p->arrow_t < 0.1f && (r == 0 ? p->arrow_dir : !p->arrow_dir) && sel) {
                    p->arrow_t += m->dt;
                    col = 0xfe808080u;
                }
                quad4(c, col);
                if (r == 0)
                    text_quad_virtual(l, cb, IMG_PANEL, x + w3 - aw * 0.8f, y + h * 0.18f, aw, sz, 0.5f, 430, 60, 80, c, 0x207);
                else
                    text_quad_virtual(l, cb, IMG_PANEL, x + w, y + h * 0.18f, aw, sz, 60.5f, 430, -60, 80, c, 0x207);
            }
        }
        f->colour = k_shadow;
        if (!((fl & 0x800) && sel && m->pulse < k_half)) {   /* "press a key" blinks */
            float px = x + 2, py = y + off + 2;
            text_font_draw(f, l, &px, &py, str);
            f->colour = !(fl & 0x800) && sel && (!(fl & 0x400) || it->value == 1) ? k_sel : k_text;
            px = x, py = y + off;
            text_font_draw(f, l, &px, &py, str);
        }
        if (!(fl & 0x800) && sel) text_font_size(f, si);
        y += f->k * f->extra + (fabsf(f->b->M) * 2 + f->extra + f->b->H) * f->k;   /* +0x34 (0x428b30) + 0x428a50 */
    }
}

/* ---- the pages' own functions ---- */

/* page 0x24's draw 0x476ba0: the level image 5 over the screen, then four flags and names of the level image 4, the
 * chosen one (+0x18) opaque, the others at alpha 0x80 */
static void lang_draw(MenuPage *p, TextList *l, const TextBank *lb)
{
    static const float v[4] = { 2.5f, 86.5f, 170.5f, 212.5f };   /* the switch 0x476d00 */
    uint32_t c[4];
    if (p->b1c) return;   /* +0x1c == 1 */
    quad4(c, 0xfe808080u);
    text_quad_int(l, lb, 5, 0, 0, 640, 480, 0, 0x1ff, 0x200, -383, c, 0x107);
    float y = 148;
    for (int i = 0; i < 4; i++) {
        quad4(c, p->i18 != i ? 0x80808080u : 0xfe808080u);
        text_quad_virtual(l, lb, 4, 220, y, 69.6f, 50.4f, 38.5f, v[i], 57, 41, c, 0x107);
        text_quad_virtual(l, lb, 4, 309.6f, y, 187.2f, 50.4f, 100.5f, v[i], 155, 41, c, 0x107);
        y += 60.4f;   /* 0x4beb94 */
    }
}

static void page_draw(Menu *m, MenuPage *p, TextList *l, TextFont *f, const TextBank *cb, const TextBank *lb)
{
    switch (p->id) {
    case 0x24: lang_draw(p, l, lb); break;
    case 0x02:   /* 0x478b00 */
        panel(m, l, f, cb, lb, 1, 1, 1);
        list_draw(m, p, l, f, cb);
        break;
    default: list_draw(m, p, l, f, cb); break;
    }
}

void menu_goto(Menu *m, int id)
{
    if (id < 0 || id >= MENU_PAGES) return;
    m->prev = m->cur;
    m->cur = id;
    MenuPage *p = &m->page[id];
    switch (id) {
    case 0x02:   /* 0x478ac0 */
        p->f18 = 0, p->b1c = 0;
        base_enter(m, p);
        break;
    case 0x24:   /* 0x476b80 */
        base_enter(m, p);
        p->i18 = 1, p->b1c = 0;
        break;
    default: base_enter(m, p); break;
    }
}

void menu_level_fade(Menu *m, uint32_t colour)
{
    memset(m->fade, 0, sizeof m->fade);   /* 0x44d170 x 4 */
    m->fade[0].t = m->fade[0].dur = 1;    /* 0x401e20 -> 0x44d180(1, 0, colour) on the first free one (0x44d290) */
    m->fade[0].rgb = colour & 0xffffffu;
    m->fade[0].alpha = colour >> 24;
    if (!m->fade[0].alpha || m->fade[0].alpha == 0xff) m->fade[0].alpha = 0xfe;
    m->fade[0].dir = 0;
}

void menu_draw_fades(Menu *m, TextList *l, float dt)   /* 0x44d1c0 */
{
    for (int i = 0; i < 4; i++) {
        float t = m->fade[i].t;
        if (!(t > 0) && !m->fade[i].dir) continue;
        if (!(t > -0.2f)) continue;   /* 0x4bc4e0 */
        float k = t / m->fade[i].dur;
        if (!(k < 1)) k = 1;
        else if (k < 0) k = 0;
        uint32_t a = (uint32_t)(int32_t)((float)m->fade[i].alpha * k);   /* fild, fmul, _ftol (truncates) */
        if (m->fade[i].dir) a = m->fade[i].alpha - a;
        uint32_t c[4];
        quad4(c, a << 24 | m->fade[i].rgb);
        text_quad_int(l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, c, 0x107);
        m->fade[i].t -= dt;
    }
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

/* the base update 0x44ddc0, with the pages' own wrappers (0x478ad0) and inputs */
int32_t menu_frame(Menu *m, TextList *l, TextFont *f, const TextBank *cb, const TextBank *lb, float dt, uint32_t keys)
{
    if (m->cur < 0) return 0;
    MenuPage *p = &m->page[m->cur];
    if (!p->ported) return 0;
    if (p->id == 0x02) {   /* 0x478ad0 */
        p->f18 += dt;
        clocks(m);
    }
    p->action = 0;
    m->dt = dt;
    m->pulse += dt;
    if (m->pulse > k_period) m->pulse = 0;
    if (m->sync) {   /* --menu-sync: the original's values as its shot drew them */
        m->clock_a = m->sync_a;
        m->pulse = m->sync_pulse;
        for (int i = 0; i < 20; i++) m->spark[i] = m->sync_spark[i] - 1;
        m->sync = 0;
    }
    if (f) {
        text_font_size(f, k_size);
        f->colour = 0xffffffffu;
    }
    page_draw(m, p, l, f, cb, lb);
    if (!p->input) return p->action;
    int lang = p->id == 0x24;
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
        else base_side(m, p, 1);
    }
    if (keys & MENU_KEY(0)) {   /* +0x48; page 0x24's is its +0x40 (0x476d70) */
        if (lang) { if (!p->b1c && --p->i18 < 0) p->i18 = 3; if (!p->b1c) m->pulse = 0; }
        else base_side(m, p, 0);
    }
    if ((keys & MENU_KEY(6)) && !p->action) {   /* +0x38 */
        if (lang) {   /* 0x476d80: the language's action */
            static const int32_t a[4] = { 0x16, 0x14, 0x15, 0x17 };
            p->action = !p->b1c && p->i18 >= 0 && p->i18 < 4 ? a[p->i18] : 0;
        } else if (p->id == 0x02) {   /* 0x478b20: once */
            p->action = p->b1c ? 0 : (p->b1c = 1, base_confirm(p));
        } else
            p->action = base_confirm(p);
    }
    if ((keys & MENU_KEY(7)) && !lang) p->action = 0x1c;   /* +0x4c 0x44ea60; page 0x24's does nothing */
    return p->action;
}
