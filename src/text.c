/* text.c - the 2D text of Strawberry.exe: the common bank, the font, the text box App+0x8c and the voice lines' cloud
 * box (docs/TEXT.md). See text.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

/* ---- the common bank ---- */

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static float rdf(const uint8_t *p)
{
    uint32_t u = rd32(p);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static int bank_load(const wchar_t *path, TextBank *b, char *err, size_t errlen, int need_font)
{
    memset(b, 0, sizeof *b);
    FILE *f = _wfopen(path, L"rb");
    if (!f) {
        snprintf(err, errlen, "cannot open");
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0x38 || !(b->data = malloc((size_t)n)) || fread(b->data, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(b->data);
        b->data = NULL;
        snprintf(err, errlen, "cannot read");
        return -1;
    }
    fclose(f);
    b->size = (size_t)n;
    const uint8_t *d = b->data;
    if (memcmp(d, "RKET", 4)) {
        snprintf(err, errlen, "not an RKET bank");
        text_bank_free(b);
        return -1;
    }
    uint32_t count[4];
    for (int t = 0; t < 4; t++) count[t] = rd32(d + 0x20 + 4 * t);
    b->img = calloc(count[1] ? count[1] : 1, sizeof *b->img);
    b->str = calloc(count[2] ? count[2] : 1, sizeof *b->str);
    b->snd = calloc(count[0] ? count[0] : 1, sizeof *b->snd);
    if (!b->img || !b->str || !b->snd) {
        snprintf(err, errlen, "out of memory");
        text_bank_free(b);
        return -1;
    }
    size_t p = 0x38;
    for (int t = 0; t < 4; t++)
        for (uint32_t i = 0; i < count[t]; i++) {
            if (p + 8 > (size_t)n || p + 8 + rd32(d + p) > (size_t)n) {
                snprintf(err, errlen, "item %d of type %d past the end", (int)i, t);
                text_bank_free(b);
                return -1;
            }
            uint32_t size = rd32(d + p);
            const uint8_t *q = d + p + 8;
            if (t == 0) {   /* u32 nbytes, rate, bits, channels, then the PCM: all 16-bit mono */
                TextSound *so = &b->snd[b->nsnd++];
                if (size >= 16 && rd32(q + 8) == 16 && rd32(q + 12) == 1 && 16 + (size_t)rd32(q) <= size)
                    so->pcm = (const int16_t *)(q + 16), so->frames = rd32(q) / 2, so->rate = rd32(q + 4);
            } else if (t == 1 && size >= 8) {   /* i16 w, i16 h, u16 bpp, u16 alpha, w x h D3DCOLOR */
                TextImage *im = &b->img[b->nimg];
                im->w = (int16_t)rd16(q), im->h = (int16_t)rd16(q + 2), im->alpha = rd16(q + 6);
                if (im->w > 0 && im->h > 0 && 8 + (size_t)im->w * im->h * 4 <= size) im->px = (const uint32_t *)(q + 8);
                b->nimg++;
            } else if (t == 2) {
                b->str[b->nstr++] = size >= 2 ? (const uint16_t *)q : NULL;
            } else if (t == 3 && !b->have_font && size >= 0x1c) {   /* only the first font is kept (0x30000) */
                b->nglyph = rd32(q), b->npages = rd32(q + 4), b->page = rd32(q + 8);
                b->H = rdf(q + 12), b->B = rdf(q + 20), b->M = rdf(q + 24);
                if (0x1c + 20 * (size_t)b->nglyph + (size_t)b->npages * b->page * b->page * 4 <= size) {
                    b->glyph = q + 0x1c;
                    b->pages = (const uint32_t *)(q + 0x1c + 20 * b->nglyph);
                    b->have_font = 1;
                }
            }
            p += 8 + size;
        }
    if (need_font && !b->have_font) {
        snprintf(err, errlen, "no font (\"Pas de font dans votre common.rck !!!\")");
        text_bank_free(b);
        return -1;
    }
    return 0;
}

int text_bank_load(const wchar_t *path, TextBank *b, char *err, size_t errlen)
{
    return bank_load(path, b, err, errlen, 1);
}

const TextBank *text_white_bank(void)
{
    static uint32_t px[32 * 32];
    static TextImage img = { 32, 32, px, 1 };
    static TextBank b;
    if (!b.nimg) {
        for (int i = 0; i < 32 * 32; i++) px[i] = 0xffffffffu;
        b.img = &img, b.nimg = 1, b.tex_base = TEXT_TEX_WHITE;
    }
    return &b;
}

int text_bank_load_level(const wchar_t *path, TextBank *b, char *err, size_t errlen)
{
    return bank_load(path, b, err, errlen, 0);
}

uint32_t *text_image_pixels(const TextImage *im)
{
    size_t n = (size_t)im->w * im->h;
    uint32_t *px = malloc(n * 4);
    for (size_t i = 0; px && i < n; i++) px[i] = im->alpha ? im->px[i] : im->px[i] | 0xff000000u;
    return px;
}

void text_bank_free(TextBank *b)
{
    free(b->data);
    free(b->img);
    free(b->snd);
    free((void *)b->str);
    memset(b, 0, sizeof *b);
}

const uint16_t *text_string(const TextBank *b, uint32_t ref)
{
    if ((ref >> 16) != 2 || (ref & 0xffff) >= b->nstr) return NULL;
    return b->str[ref & 0xffff];
}

static int wlen(const uint16_t *s)   /* 0x4287b0 */
{
    int n = 0;
    if (s)
        while (s[n]) n++;
    return n;
}

/* ---- 2D quads ---- */

static TextQuad *push_quad(TextList *l)
{
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 256;
        TextQuad *q = realloc(l->q, sizeof *q * (size_t)cap);
        if (!q) return NULL;
        l->q = q, l->cap = cap;
    }
    return &l->q[l->n++];
}

/* ---- the maps (ours, docs/HUD.md 11) ---- */

static float fit_scale(const TextList *l)
{
    float a = l->sw / 640, b = l->sh / 480;
    return a < b ? a : b;
}

/* the original's own arithmetic will do: nothing to keep in shape, nothing resized */
static int plain(const TextList *l, float k)
{
    return k == 1 && (l->layout == TEXT_STRETCH || l->sw * 3 == l->sh * 4);
}

static void anchor(TextList *l, float ax, float ay, float k, int box)
{
    l->mapped = !plain(l, k);
    if (!l->mapped) return;
    float s = fit_scale(l), bw = l->sw, bh = l->sh;
    l->mx = l->my = s * k;
    if (l->layout == TEXT_STRETCH) l->mx = l->sw / 640 * k, l->my = l->sh / 480 * k;
    else if (box) bw = 640 * s, bh = 480 * s;
    l->ox = (l->sw - bw) * 0.5f + (bw - 640 * l->mx) * (ax + 1) * 0.5f;
    l->oy = (l->sh - bh) * 0.5f + (bh - 480 * l->my) * (ay + 1) * 0.5f;
}

static float hud_scale(const TextList *l) { return l->hud > 0 ? l->hud : 1; }

void text_begin(TextList *l)
{
    l->n = 0;
    text_anchor(l, 0, 0);
}

void text_anchor(TextList *l, float ax, float ay) { anchor(l, ax, ay, 1, 0); }
void text_anchor_hud(TextList *l, float ax, float ay) { anchor(l, ax, ay, hud_scale(l), l->layout == TEXT_43); }
void text_anchor_fill(TextList *l) { l->mapped = 0; }

void text_anchor_to(TextList *l, float x, float y, float px, float py, float k)
{
    anchor(l, 0, 0, k, 0);
    if (l->mapped) l->ox = px - x * l->mx, l->oy = py - y * l->my;
}

void text_anchor_point(TextList *l, float x, float y)
{
    text_anchor_to(l, x, y, x * (l->sw / 640), y * (l->sh / 480), 1);
}

void text_pixel(const TextList *l, float x, float y, float out[2])
{
    out[0] = l->mapped ? x * l->mx + l->ox : x * (l->sw / 640);
    out[1] = l->mapped ? y * l->my + l->oy : y * (l->sh / 480);
}

float text_side(const TextList *l)
{
    return plain(l, 1) || !(l->sh > 0) ? 0 : (l->sw / fit_scale(l) - 640) * 0.5f;
}

/* one quad in pixels: x0 < x1, y0 < y1 on screen; the uvs at its corners; the colours top left, bottom left, bottom
 * right, top right. Clipped to the screen as 0x421ed0 and 0x422630 clip (the uv moved with the edge, the colours
 * kept); nothing when it lies outside */
static void emit(TextList *l, int tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                 const uint32_t c[4])
{
    if (x1 < 0 || y1 < 0 || x0 > l->sw || y0 > l->sh) return;
    if (x0 < 0) u0 = u0 - x0 * (u1 - u0) / (x1 - x0), x0 = 0;
    if (y0 < 0) v0 = v0 - y0 * (v1 - v0) / (y1 - y0), y0 = 0;
    if (x1 > l->sw) u1 = u0 + (l->sw - x0) * (u1 - u0) / (x1 - x0), x1 = l->sw;
    if (y1 > l->sh) v1 = v0 + (l->sh - y0) * (v1 - v0) / (y1 - y0), y1 = l->sh;
    TextQuad *q = push_quad(l);
    if (!q) return;
    q->tex = tex;
    q->add = 0;
    const TextVtx tl = { x0, y0, 0, 1, c[0], u0, v0 }, bl = { x0, y1, 0, 1, c[1], u0, v1 },
                  br = { x1, y1, 0, 1, c[2], u1, v1 }, tr = { x1, y0, 0, 1, c[3], u1, v0 };
    q->v[0] = tl, q->v[1] = bl, q->v[2] = br, q->v[3] = tl, q->v[4] = br, q->v[5] = tr;
}

/* a quad in 640 x 480 units, through the map */
static void emit_units(TextList *l, int tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1,
                       float v1, const uint32_t c[4])
{
    if (l->mapped) {
        emit(l, tex, x0 * l->mx + l->ox, y0 * l->my + l->oy, x1 * l->mx + l->ox, y1 * l->my + l->oy, u0, v0, u1, v1, c);
        return;
    }
    float sx = l->sw * (1.0f / 640), sy = l->sh * (1.0f / 480);   /* 0x4bbeb4, 0x4bbeb0 */
    emit(l, tex, x0 * sx, y0 * sy, x1 * sx, y1 * sy, u0, v0, u1, v1, c);
}

static int visible(uint32_t c) { return (c & 0xff000000u) >= 0x2000000u; }

/* 0x421ed0: a quad in 640 x 480 units from a texture's source rectangle (texels, counted as 0x421ed0 counts them:
 * v = 1 - y / height, so an image stored bottom row first is addressed upright) */
static void quad_virtual(TextList *l, int tex, int tw, int th, float x, float y, float w, float h, float u, float v,
                         float du, float dv, const uint32_t c[4])
{
    if (!visible(c[0]) && !visible(c[1]) && !visible(c[2]) && !visible(c[3])) return;
    emit_units(l, tex, x, y, x + w, y + h, u / tw, 1 - v / th, (u + du) / tw, 1 - (v + dv) / th, c);
}

void text_quad_virtual(TextList *l, const TextBank *b, int img, float x, float y, float w, float h, float u, float v,
                       float du, float dv, const uint32_t c[4], int flag)
{
    if (img < 0 || (uint32_t)img >= b->nimg || !b->img[img].w || !b->img[img].h) return;
    int n = l->n;
    quad_virtual(l, b->tex_base + img, b->img[img].w, b->img[img].h, x, y, w, h, u, v, du, dv, c);
    if (l->n > n) l->q[n].add = (flag >> 8) == 2;
}

void text_quad_int(TextList *l, const TextBank *b, int img, int x, int y, int w, int h, int u, int v, int du, int dv,
                   const uint32_t c[4], int flag)
{
    if (!visible(c[0]) && !visible(c[1]) && !visible(c[2]) && !visible(c[3])) return;
    if (img < 0 || (uint32_t)img >= b->nimg || !b->img[img].w || !b->img[img].h) return;
    float W = (float)b->img[img].w, H = (float)b->img[img].h;
    int n = l->n, mapped = l->mapped;
    if (b == text_white_bank() && !x && !y && w == 640 && h == 480) l->mapped = 0;   /* a colour over the whole screen */
    emit_units(l, b->tex_base + img, (float)x, (float)y, (float)(x + w), (float)(y + h), ((float)u + 0.5f) / W,
         1 - ((float)v + 0.5f) / H, ((float)(u + du) + 0.5f) / W, 1 - ((float)(v + dv) + 0.5f) / H, c);
    l->mapped = mapped;
    if (l->n > n) l->q[n].add = (flag >> 8) == 2;
}

void text_quad_cover(TextList *l, const TextBank *b, int img, float fy, int u, int v, int du, int dv,
                     const uint32_t c[4], int flag)
{
    const float o[4] = { l->mx, l->my, l->ox, l->oy };
    int mapped = l->mapped;
    text_anchor(l, 0, 0);
    if (l->mapped) {
        float a = l->sw / 640, h = l->sh / 480;
        l->mx = l->my = a > h ? a : h;
        l->ox = (l->sw - 640 * l->mx) * 0.5f, l->oy = (l->sh - 480 * l->my) * fy;
    }
    text_quad_int(l, b, img, 0, 0, 640, 480, u, v, du, dv, c, flag);
    l->mx = o[0], l->my = o[1], l->ox = o[2], l->oy = o[3], l->mapped = mapped;
}

void text_quad_free(TextList *l, const TextBank *b, int img, const float xy[4][2], const float st[4][2],
                    const uint32_t c[4], int flag)
{
    if (!visible(c[0]) && !visible(c[1]) && !visible(c[2]) && !visible(c[3])) return;
    if (img < 0 || (uint32_t)img >= b->nimg || !b->img[img].w || !b->img[img].h) return;
    float W = (float)b->img[img].w, H = (float)b->img[img].h;
    float sx = l->mapped ? l->mx : l->sw * (1.0f / 640), sy = l->mapped ? l->my : l->sh * (1.0f / 480);
    TextVtx p[4];
    for (int k = 0; k < 4; k++) {
        TextVtx t = { xy[k][0] * sx, xy[k][1] * sy, 0, 1, c[k], (st[k][0] + 0.5f) / W, 1 - (st[k][1] + 0.5f) / H };
        p[k] = t;
        if (l->mapped) p[k].x += l->ox, p[k].y += l->oy;
    }
    TextQuad *q = push_quad(l);
    if (!q) return;
    q->tex = b->tex_base + img;
    q->add = (flag >> 8) == 2;
    q->v[0] = p[0], q->v[1] = p[1], q->v[2] = p[3], q->v[3] = p[1], q->v[4] = p[2], q->v[5] = p[3];
}

void text_quad_raw(TextList *l, const TextBank *b, int img, const TextVtx v[6], int flag)
{
    if (img < 0 || (uint32_t)img >= b->nimg || !b->img[img].w || !b->img[img].h) return;
    TextQuad *q = push_quad(l);
    if (!q) return;
    q->tex = b->tex_base + img;
    q->add = (flag >> 8) == 2;
    memcpy(q->v, v, sizeof q->v);
}

/* ---- the font ---- */

void text_font_init(TextFont *f, const TextBank *b, float out_w, float out_h)
{
    memset(f, 0, sizeof *f);
    f->b = b;
    f->vw = 640, f->vh = 480;   /* SetMode(3) 0x446a20 */
    f->ow = out_w, f->oh = out_h;
    f->colour = 0xfeffffff;     /* 0x446960 */
    text_font_size(f, 30);      /* 0x446d00 after loading */
}

void text_font_size(TextFont *f, float size)   /* 0x428b40, then vtable[0] 0x446b70 */
{
    f->size = size;
    f->sx = f->ow / f->vw;
    f->sy = f->oh / f->vh;
    f->k = f->size / (f->b->H - f->b->B);
}

static const uint8_t *glyph_of(const TextFont *f, uint16_t code)   /* 0x428980 (with the classes of 0x428940) */
{
    if (!code || code > 3000) return NULL;   /* 0; the classes 4000 (3001..4000) and 4001 (above) have no glyph */
    if ((uint32_t)code - 1 >= f->b->nglyph) return NULL;
    return f->b->glyph + 20 * (code - 1);
}

static float cell_h(const TextFont *f) { return (fabsf(f->b->M) * 2 + f->extra + f->b->H) * f->k; }   /* 0x428a50 */
static float line_h(const TextFont *f) { return (f->extra + f->b->H) * f->k; }                        /* 0x428a30 */
float text_font_cell(const TextFont *f) { return cell_h(f); }

/* 0x428a70: *x += the advance, *y = the line's height; a new line (4000) moves *y down and *x to 0. The glyph, or
 * NULL */
static const uint8_t *advance(const TextFont *f, uint16_t code, float *x, float *y)
{
    if (code > 3000 && code <= 4000) {
        if (code == 4000) {
            *y += line_h(f);
            *x = 0;
        }
        return NULL;
    }
    const uint8_t *g = glyph_of(f, code);
    if (!g) return NULL;
    *x += rdf(g + 4) * f->k;   /* 0x428a20 */
    *y = line_h(f);
    return g;
}

void text_font_measure(const TextFont *f, const uint16_t *s, float *w, float *h)
{
    *w = *h = 0;
    for (; s && *s; s++) advance(f, *s, w, h);
}

void text_font_draw(TextFont *f, TextList *l, float *x, float *y, const uint16_t *s)
{
    float y0 = *y;
    for (; s && *s; s++) {
        float x0 = *x;
        const uint8_t *g = advance(f, *s, x, y);
        if (!g) continue;
        float h = cell_h(f), w = rdf(g) * f->k;   /* 0x428a50, 0x428a40 */
        float px = x0 * f->sx, py = y0 * f->sy;   /* 0x4289d0 with the offsets (0 in mode 3) */
        if (l->mapped) px = x0 * l->mx + l->ox, py = y0 * l->my + l->oy, w *= l->mx, h *= l->my;
        else w *= f->sx, h *= f->sy;
        if (!visible(f->colour)) continue;   /* 0x422630 */
        int gx = rd16(g + 8), gy = rd16(g + 10), gw = rd16(g + 12), gh = rd16(g + 14), page = rd16(g + 16);
        float ps = (float)f->b->page;
        /* 0x422630(x, y, w, h, gx, page - gy, gw, -gh): u = sx / W, v = 1 - sy / H */
        float sy0 = ps - gy, sy1 = sy0 - gh;
        const uint32_t c[4] = { f->colour, f->colour, f->colour, f->colour };
        emit(l, TEXT_TEX_FONT + page, px, py, px + w, py + h, gx / ps, 1 - sy0 / ps, (gx + gw) / ps, 1 - sy1 / ps, c);
    }
    *y = y0;
}

/* ---- the text box App+0x8c ---- */

#define BOX_FIT_START 26.0f   /* 0x41d00000 */
#define BOX_RIGHT 57.0f       /* 0x4beb08: kept free right of the lines */
#define BOX_MIN_SIZE 18.0f    /* 0x4beb04 */
#define BOX_MARGIN 16.0f      /* 0x4bd2a0 */
#define BOX_SMALL_X (-32.0f)  /* 0x4beb00 */
#define BOX_LINE 28.0f        /* 0x4bd5a0 */
#define BOX_SHADOW 1.8f       /* 0x4beb0c */
#define BOX_ICON 32.0f        /* 0x4bd4fc */
#define BOX_FADE 0.5f         /* 0x4bbd50 */
#define BOX_OURS_RIGHT 8.0f   /* ours: a line with the player's own key stays this far from the screen's edge */
#define BOX_OURS_SIZE 12.0f   /* and is not made smaller than this for it */

void textbox_init(TextBox *t)
{
    memset(t, 0, sizeof *t);
    textbox_reset(t);
}

void textbox_reset(TextBox *t)
{
    t->var = -1;
    t->state = 0;
    t->px = t->py = 0;
    t->shadow = 1;
    t->c88 = 0xffff0000u;
    t->c8c = 0xff00ff00u;
}

void textbox_hide(TextBox *t)
{
    t->state = 3;
    t->t = 0;
}

void textbox_pos(TextBox *t, float x, float y)
{
    t->px = x, t->py = y;
}

void textbox_alpha(TextBox *t, float a)
{
    uint32_t b = (uint32_t)(int32_t)lrintf(a) << 24;   /* fistp: rounded */
    t->c84 = (t->c84 & 0xffffff) + b;
    t->c80 = (t->c80 & 0xffffff) + b;
}

static int mark_index(const TextBox *t, const uint16_t pair[2])   /* 0x4724c0 */
{
    for (int i = 0; i < 13; i++)
        if (t->mark[i][0] == pair[0] && t->mark[i][1] == pair[1]) return i;
    return -1;
}

/* 0x472b10: the width with the markup: @-pairs 10..12 (@I @1 @2) take no room, 0..9 (the icons and @@) 32 */
static float measure_marked(const TextBox *t, const TextFont *f, const uint16_t *s)
{
    float w = 0, h = 0;
    while (s && *s) {
        int i = mark_index(t, s);
        if (i < 0) {
            advance(f, *s, &w, &h);
            s++;
            continue;
        }
        if (i <= 9) w += BOX_ICON;
        s += 2;
    }
    return w;
}

void textbox_set(TextBox *t, TextFont *f, int h_align, int v_align, uint32_t id1, uint32_t id2, uint32_t id3,
                 int dropcap, uint32_t c80, uint32_t c84, int32_t var)
{
    for (int i = 0; i < 13; i++) {   /* strings 2..14: their first two codes */
        const uint16_t *s = text_string(f->b, 0x20002 + (uint32_t)i);
        t->mark[i][0] = s ? s[0] : 0;
        t->mark[i][1] = s && s[0] ? s[1] : 0;
    }
    t->var = var;
    t->nlines = 0;
    const uint32_t ids[3] = { id1, id2, id3 };
    for (int i = 0; i < 3; i++)
        if (ids[i] != 0xffffffffu && wlen(text_string(f->b, ids[i])) > 0) t->line[t->nlines++].id = ids[i];
    t->dropcap = (uint8_t)(dropcap != 0);
    t->c80 = c80, t->c84 = c84;
    float avail = f->vw - t->px - BOX_RIGHT;
    t->size = BOX_FIT_START;
    for (int i = 0; i < t->nlines; i++)   /* the size goes down until every line fits; it is not reset per line */
        for (;;) {
            text_font_size(f, t->size);
            float w = measure_marked(t, f, text_string(f->b, t->line[i].id));
            if (avail > w) break;
            t->size -= 1;
            if (t->size < BOX_MIN_SIZE) break;
        }
    t->size -= 1;   /* the font stays at the last size measured */
    for (int i = 0; i < t->nlines; i++) {   /* a string that is not the file's (gametext_hints) can be longer */
        const uint16_t *s = text_string(f->b, t->line[i].id);
        const uint8_t *p = (const uint8_t *)s;
        if (h_align != 1 || t->size > BOX_MIN_SIZE || (p >= f->b->data && p < f->b->data + f->b->size)) continue;
        TextFont g = *f;
        for (;; t->size -= 0.5f) {
            text_font_size(&g, t->size);
            if (t->px + BOX_SMALL_X + measure_marked(t, &g, s) <= f->vw - BOX_OURS_RIGHT || t->size <= BOX_OURS_SIZE)
                break;
        }
    }
    float tot = 0;
    for (int i = 0; i < t->nlines; i++) tot += cell_h(f) + f->k * f->extra;   /* 0x428a50 + 0x428b30 */
    float y = 0;
    if (v_align == 0) y = f->vh * 0.5f - tot * 0.5f;
    else if (v_align == 3) y = BOX_MARGIN;
    else if (v_align == 4) y = f->vh - tot - BOX_MARGIN;
    y += t->py;
    float top = y, left = avail, right = 0;
    for (int i = 0; i < t->nlines; i++) {
        float w, h;
        text_font_measure(f, text_string(f->b, t->line[i].id), &w, &h);   /* without the markup */
        float x = 0;
        if (h_align == 0) x = avail * 0.5f - w * 0.5f;
        else if (h_align == 1) x = t->size > BOX_MIN_SIZE ? 0 : BOX_SMALL_X;
        else if (h_align == 2) x = avail - w - BOX_MARGIN;
        x += t->px;
        if (left > x) left = x;
        if (right < x + w) right = x + w;
        t->line[i].x = x;
        t->line[i].y = y;
        y += BOX_LINE;
        if (t->line[i].id == 0x20001) top = y;
    }
    t->rect[2] = (int32_t)lrintf(right + BOX_MARGIN);
    t->rect[3] = (int32_t)lrintf(y + BOX_MARGIN);
    t->rect[0] = (int32_t)lrintf(left - BOX_MARGIN);
    t->rect[1] = (int32_t)lrintf(top - BOX_MARGIN);
    t->t = 0;
    t->state = 1;
}

static uint32_t fade(float a)   /* (char)_ftol(a * 254) << 24 | 0xffffff */
{
    return (uint32_t)(uint8_t)(int32_t)(a * 254.0f) << 24 | 0xffffffu;
}

void textbox_tick(TextBox *t, TextFont *f, float dt, int32_t (*get_var)(void *user, uint32_t var), void *user)
{
    (void)f;
    if (!t->state) return;
    t->t += dt;
    if (t->state == 1) {
        if (t->t >= BOX_FADE) {
            t->state = 2;
            t->colour = 0xfeffffffu;
        } else
            t->colour = fade(t->t + t->t);
    } else if (t->state == 2) {
        t->colour = 0xfeffffffu;
        if (t->var >= 0 && get_var && get_var(user, (uint32_t)t->var)) textbox_hide(t);
    } else if (t->state == 3) {
        if (t->t >= BOX_FADE) {
            t->state = 0;
            t->colour = 0;
            t->px = t->py = 0;
            t->shadow = 1;
        } else
            t->colour = fade(1 - (t->t + t->t));
    }
}

static void draw_one(TextBox *t, TextFont *f, TextList *l, float *x, float *y, float *sx, float *sy, uint16_t code,
                     uint32_t col)
{
    const uint16_t s[2] = { code, 0 };
    if (t->shadow) {
        f->colour = (f->colour & 0xff330033u) | 0x330033u;
        text_font_draw(f, l, sx, sy, s);
    }
    f->colour = (f->colour & 0xff000000u) | col;
    text_font_draw(f, l, x, y, s);
}

/* 0x4723e0(k, x, y, 32): button icon k from common image 26 (PS2 buttons, 31 x 31 cells) by 0x421a20, the font
 * colour (+0x70) with its colour bytes forced to 0x80 */
static void button_icon(TextFont *f, TextList *l, int k, int x, int y)
{
    static const int16_t cell[9][2] = { { 0, 0 }, { 64, 32 }, { 64, 0 }, { 0, 32 }, { 0, 64 }, { 0, 96 }, { 64, 64 },
                                        { 64, 96 }, { 32, 64 } };
    uint32_t c = (f->colour & 0xff808080u) | 0x808080u;
    const uint32_t cs[4] = { c, c, c, c };
    text_quad_int(l, f->b, 26, x, y, 32, 32, cell[k][0], cell[k][1], 31, 31, cs, 0x107);
}

void textbox_draw(TextBox *t, TextFont *f, TextList *l)
{
    if (!t->state) return;   /* 0x4724f0 returns at state 0; the frame that ends the fade draws at alpha 0 */
    f->colour = t->colour;
    text_font_size(f, t->size);
    t->c88 = ((t->c84 ^ t->c88) & 0xffffff) ^ t->c84;   /* the highlights take the text's alpha byte */
    t->c8c = ((t->c84 ^ t->c8c) & 0xffffff) ^ t->c84;
    t->tog[0] = t->tog[1] = t->tog[2] = 0;
    for (int li = 0; li < t->nlines; li++) {
        const uint16_t *s = text_string(f->b, t->line[li].id);
        if (li == 0 && t->dropcap) {   /* the first letter in +0x80, the rest in +0x84 */
            uint16_t one[2] = { s ? s[0] : 0, 0 }, rest[512];
            float x = t->line[0].x, y = t->line[0].y, sx = x + BOX_SHADOW, sy = y + BOX_SHADOW;
            f->colour = (f->colour & 0xff330033u) | 0x330033u;
            text_font_draw(f, l, &sx, &sy, one);
            f->colour = (f->colour & 0xff000000u) | t->c80;
            text_font_draw(f, l, &x, &y, one);
            int n = 0;
            for (int k = 1; s && s[k] && n < 511; k++) rest[n++] = s[k];
            rest[n] = 0;
            if (t->shadow) {
                float rx = x + BOX_SHADOW, ry = y + BOX_SHADOW;
                f->colour = (f->colour & 0xff330033u) | 0x330033u;
                text_font_draw(f, l, &rx, &ry, rest);
            }
            f->colour = (f->colour & 0xff000000u) | t->c84;
            text_font_draw(f, l, &x, &y, rest);
            continue;
        }
        int n = wlen(s);
        float x = t->line[li].x, y = t->line[li].y, sx = x + BOX_SHADOW, sy = y + BOX_SHADOW;
        uint32_t col = t->c84;
        for (int i = 0; i < n; i++) {
            uint16_t pair[2] = { s[i], (uint16_t)(i < n - 1 ? s[i + 1] : 0) };
            int m = mark_index(t, pair);
            if (m >= 0 && m <= 8) {   /* a button icon (0x4723e0) at the pen truncated (_ftol), then both pens move 32 */
                button_icon(f, l, m, (int)x, (int)y);
                x += BOX_ICON, sx += BOX_ICON;
                i++;
            } else if (m == 10) {   /* @I: on, nothing; off, the room of the '@' */
                t->tog[0] = !t->tog[0];
                if (!t->tog[0]) {
                    float a = 0, h = 0;
                    advance(f, pair[0], &a, &h);
                    x += a, sx += a;
                }
                i++;
            } else if (m == 11 || m == 12) {   /* @1 / @2: the highlight colour, on and off */
                uint8_t *tg = &t->tog[m - 10];
                *tg = !*tg;
                col = *tg ? (m == 11 ? t->c88 : t->c8c) : t->c84;
                i++;
            } else {   /* a letter; @@ is one '@' */
                if (m == 9) i++;
                draw_one(t, f, l, &x, &y, &sx, &sy, pair[0], col);
            }
        }
    }
}

/* ---- 0x49b430: the cloud box ---- */

void text_cloud_box(TextList *l, const TextBank *b, float y)
{
    if (b->nimg <= 83 || !b->img[83].px) return;
    int tw = b->img[83].w, th = b->img[83].h;
    const uint32_t left[4] = { 0x00808080u, 0x00808080u, 0xff808080u, 0xff808080u }, mid[4] = {
        0xff808080u, 0xff808080u, 0xff808080u, 0xff808080u };
    quad_virtual(l, 83, tw, th, 150, y, 170, 170, 0.5f, 0.5f, 127.5f, 127.5f, left);
    quad_virtual(l, 83, tw, th, 320, y, 170, 170, 0.5f, 0.5f, 127.5f, 127.5f, mid);
    quad_virtual(l, 83, tw, th, 490, y, 170, 170, 127.5f, 0.5f, -127.5f, 127.5f, mid);
    if (text_side(l) > 0) {   /* ours: a wide screen does not end at 640: one more, fading out */
        const uint32_t right[4] = { 0xff808080u, 0xff808080u, 0x00808080u, 0x00808080u };
        quad_virtual(l, 83, tw, th, 660, y, 170, 170, 0.5f, 0.5f, 127.5f, 127.5f, right);
    }
}
