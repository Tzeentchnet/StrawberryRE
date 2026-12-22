/* hud.c - the in-level HUD of Strawberry.exe (ROADMAP Phase 5, docs/HUD.md). See hud.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "hud.h"
#include "crtrand.h"
#include <math.h>
#include <string.h>

/* the HUD's sprites, the table 0x4cdc98 (20 bytes an entry: the common image's reference 0x0001xxxx, then x0, y0, x1,
 * y1 in texels); the entries this file draws */
typedef struct { int img, x0, y0, x1, y1; } HudSprite;
static const HudSprite k_sprite[] = {
    [16] = { 34, 0, 0, 63, 63 },       /* 0x4cddd8: MG_02's icons left (0x45f650) */
    [17] = { 35, 0, 0, 63, 63 },       /* 0x4cddec: its traps left */
    [18] = { 36, 0, 0, 127, 127 },     /* 0x4cde00: MG_04's dreams left (0x46ba40) */
    [20] = { 56, 0, 255, 255, 131 },   /* 0x4cde28: menu page 0x27's picture, upside down */
    [21] = { 78, 0, 0, 127, 127 },     /* the outfit icons 0x457f70 picks: +0xba4 + 1 = 0..5 -> 21..26, else 27 */
    [22] = { 85, 0, 0, 127, 127 },
    [23] = { 78, 0, 128, 127, 255 },
    [24] = { 78, 128, 128, 255, 255 },
    [25] = { 85, 0, 128, 127, 255 },
    [26] = { 78, 128, 0, 255, 127 },
    [27] = { 123, 0, 0, 127, 127 },
    [28] = { 80, 0, 0, 111, 55 },      /* the tools of the wheel (0x458290's 28..31) */
    [29] = { 80, 0, 56, 111, 129 },
    [30] = { 80, 112, 0, 187, 71 },
    [31] = { 80, 188, 0, 255, 71 },
    [32] = { 49, 0, 0, 127, 127 },     /* the gauge's glow (0x4cdf18), added */
    [33] = { 79, 15, 96, 117, 151 },   /* the gauge (0x4cdf2c): its frame, then its fill */
    [34] = { 84, 0, 0, 63, 63 },       /* 0x4cdf40: the gauge's sparkle (0x490be0), added */
    [35] = { 9, 0, 0, 127, 127 },      /* the panel's frame (0x4cdf54), added */
    [36] = { 47, 63, 63, 0, 0 },       /* its basket (0x4cdf68), mirrored both ways */
    [37] = { 48, 0, 0, 63, 63 },       /* 0x4cdf7c: an energy pickup's flight (0x494410) */
    [38] = { 11, 0, 0, 63, 63 },       /* the panel's sprite that turns (0x4cdf90), added */
    [39] = { 81, 0, 0, 63, 63 },       /* the gauge's (0x4cdfa4), added */
    [40] = { 0, 0, 0, 1, 1 },          /* 0x4cdfb8: tool 3's flash (0x48c960), image 0 */
    [41] = { 86, 192, 192, 255, 255 }, /* 0x4cdfcc: the blots' wipe, its foam (0x4901b0) */
    [42] = { 86, 193, 129, 255, 189 }, /* its bubbles (0x4900e0), then 43 for their last fifth */
    [43] = { 86, 129, 129, 192, 189 },
    [44] = { 103, 0, 0, 255, 255 },    /* 0x4ce008: the mini-games' ring (0x4908b0), added */
    [45] = { 102, 0, 0, 63, 63 },      /* 0x4ce01c: the wipe's end, its glints (0x490240) */
    [48] = { 82, 0, 0, 63, 63 },       /* 0x4cdfd8..: tool 3's backdrop by outfit (0x48c340: 48 + 0..5) */
    [49] = { 82, 64, 0, 127, 63 },
    [50] = { 82, 128, 0, 191, 63 },
    [51] = { 82, 192, 0, 255, 63 },
    [52] = { 82, 0, 64, 63, 127 },
    [53] = { 82, 64, 64, 127, 127 },
    [54] = { 82, 0, 129, 127, 254 },   /* 0x4ce0d0: its ring (0x48c3c0) */
    [55] = { 82, 128, 65, 191, 127 },  /* its spirals' sparkles by outfit (0x48d120: 55 + 0..5) */
    [56] = { 82, 192, 65, 254, 126 },
    [57] = { 82, 128, 128, 191, 191 },
    [58] = { 82, 192, 128, 255, 191 },
    [59] = { 82, 128, 193, 191, 254 },
    [60] = { 82, 192, 192, 254, 254 },
    [61] = { 104, 1, 1, 1, 30 },       /* 0x4ce15c: its spirals by outfit (0x48ca00: 61 + 0..5), a column of texels */
    [62] = { 104, 1, 32, 1, 63 },
    [63] = { 104, 65, 0, 65, 31 },
    [64] = { 104, 65, 32, 65, 63 },
    [65] = { 104, 1, 64, 1, 91 },
    [66] = { 104, 1, 93, 1, 126 },
    [67] = { 104, 65, 65, 126, 126 },  /* the spirals' other sparkles (0x48ca00) */
    [68] = { 0, 0, 1, 255, 255 },      /* 0x4ce1e8: the fork's picture, its image message 397's (0x45de60) */
    [69] = { 117, 1, 427, 62, 511 },   /* its arrows, left and right (mirrored) */
    [70] = { 117, 62, 427, 1, 511 },   /* 0x4ce210: also the KeyFinder's arrow (0x459250) */
    [71] = { 126, 0, 0, 128, 128 },    /* 0x4ce224: the KeyFinder's dot */
    [72] = { 127, 1, 1, 63, 63 },      /* 0x4ce238..: the progress bar's marker (0x47f9b0: 72, MG_03 73, MG_05 74) */
    [73] = { 127, 64, 1, 127, 63 },
    [74] = { 127, 1, 64, 63, 127 },
    [75] = { 127, 96, 96, 127, 128 },  /* its bottom, its top (76) and its middle (77) */
    [76] = { 127, 96, 64, 127, 95 },
    [77] = { 127, 64, 64, 95, 127 },
    [78] = { 129, 0, 0, 127, 127 },    /* 0x4ce350..: the sequence's keys (0x48d250: 81, 79, 78, 80 for keys 0..3) */
    [79] = { 129, 128, 128, 255, 255 },
    [81] = { 129, 0, 128, 127, 255 },
    [80] = { 129, 128, 0, 255, 128 },  /* 0x4ce2d8: type 320's icon above her (0x45da70); key 3 of tool 3 */
};

/* the tables 0x4895f0 fills at start: 512 steps of 0x4bef94 = 2 pi / 512 */
static float g_cos[512], g_sin[512];   /* 0x5cc814, 0x5cb804 */
static int g_trig;

static void trig_init(void)
{
    if (g_trig) return;
    const float k = 0.012271846644580364f;   /* 0x4bef94 */
    for (int i = 0; i < 512; i++) {
        double a = (float)((double)i * (double)k);   /* fild, fmul dword: the product rounded under PC24 (all 1024
                                                       * entries equal to the original's, out/b124/tabtr.py) */
        g_cos[i] = (float)cos(a);
        g_sin[i] = (float)sin(a);
    }
    g_trig = 1;
}

const float *hud_cos_table(void)
{
    trig_init();
    return g_cos;
}

const float *hud_sin_table(void)
{
    trig_init();
    return g_sin;
}

void hud_init(Hud *h)
{
    memset(h, 0, sizeof *h);
    trig_init();
    h->turn = 1;          /* 0x4ce300's initial byte */
    h->wheel_t = 10;      /* the ctor 0x457ae0 */
    h->wheel_d = 10;
    h->alpha = h->scale = 1;
    h->ring_p = 5;        /* 0x490890 */
    h->kf_state = 2;      /* 0x459230 */
}

int hud_msg(Hud *h, uint32_t id)
{
    switch (id) {
    case 1150: h->vm10 = 1; return 1;   /* the 1000-range switch 0x44aab0 */
    case 1151: h->vm10 = 0; return 1;
    case 1172: h->vm8 = 1; return 1;
    case 1173: h->vm8 = 0; return 1;
    }
    return 0;
}

int hud_shown(const Hud *h) { return !h->vm8 && !h->vm10; }

/* tool 1, 2, 3, 4 -> the wheel's slot 0, 2, 1, 3 (0x458290's and 0x459070's switches); 0 otherwise */
static int32_t tool_slot(int32_t tool) { return tool == 2 ? 2 : tool == 3 ? 1 : tool == 4 ? 3 : 0; }

void hud_tool_given(Hud *h, int32_t tool)
{
    h->state = 1;         /* 0x459070 */
    h->state_t = 0.5f;
    h->slot = tool_slot(tool);
    h->wheel_t = 10;
}

/* 0x47de80: the tools 1..4 she has */
static int tools_owned(const HudIn *in)
{
    int n = 0;
    for (int k = 1; k < 5 && in->owned; k++) n += in->owned[k] != 0;
    return n;
}

/* the levels whose HUD has the tool's change, the gauge and the wheel: not the menu (15..17), Garden (14) nor the
 * mini-games 1, 3, 5, 8, 10, 12 (0x458da0) */
static int story(int lv) { return lv >= 0 && lv < 14 && lv != 1 && lv != 3 && lv != 5 && lv != 8 && lv != 10 && lv != 12; }
static int menu(int lv) { return lv >= 15 && lv <= 17; }

/* 0x4590f0: the tool's change, every frame: the slide, alpha and scale it leaves, then its clock */
static void change_tick(Hud *h, const HudIn *in, float dt)
{
    h->slide = 0, h->alpha = 1, h->scale = 1;
    switch (h->state) {
    case 1:   /* the gauge and the wheel slide away over 0.5 s */
        h->alpha = 0;
        h->slide = 1 - 2 * h->state_t;
        if ((h->state_t -= dt) <= 0) h->state = 2, h->state_t = 2;
        break;
    case 2: {   /* 2 s away: the alpha comes back, the scale bounces */
        float u = 1 - h->state_t * 0.5f;
        h->slide = 1;
        h->alpha = u;
        h->scale = sinf(u * 12.56f) * 0.2f + u;   /* 0x4bd3d8, 0x4bbde4 */
        if ((h->state_t -= dt) <= 0) {
            h->state = 3, h->state_t = 4;
            if (in->gauge && (*in->gauge += 1) > 1) *in->gauge = 1;
        }
        break;
    }
    case 3:   /* 4 s */
        h->slide = 1;
        if ((h->state_t -= dt) <= 0) h->state = 4, h->state_t = 0.5f;
        break;
    case 4:   /* back over 0.5 s */
        h->slide = 2 * h->state_t;
        if ((h->state_t -= dt) <= 0) h->state = 0, h->state_t = 0;
        break;
    }
}

/* ---- the dashboard's particles [0x559e6c] ---- */

static int rnd_range(int a, int b) { return (int)(crt_rand() % (uint32_t)(b - a)) + a; }   /* 0x41ffd0 */
static float rand01(void) { return (float)(int32_t)crt_rand() / 32767.0f; }   /* 0x41fff0 (0x4ca688) */

/* 0x472d30(group): the first free slot, NULL when all 20 are taken */
static DashPart *dash_alloc(Hud *h, int group)
{
    for (int i = 0; i < 20; i++)
        if (!h->dash[i].used) {
            DashPart *p = &h->dash[i];
            memset(p, 0, sizeof *p);
            p->used = 1, p->group = group;
            h->ndash++;
            return p;
        }
    return NULL;
}

void hud_dash_seed(Hud *h, float x, float y, float dist, float tx, float ty, float d0)
{
    DashPart *p = dash_alloc(h, 0);
    if (!p) return;
    p->life = 0.3f, p->kind = DASH_SEED;   /* 0x3e99999a */
    p->x = x, p->y = y, p->dx = tx - x, p->dy = ty - y, p->w = 0.02f;   /* 0x3ca3d70a */
    p->k = (dist - d0) * 0.0005f;   /* 0x4bf094 */
}

void hud_dash_energy(Hud *h, float x, float y, float dist)
{
    DashPart *p = dash_alloc(h, 0);
    if (!p) return;
    p->life = 0.3f, p->kind = DASH_ENERGY;
    p->x = x, p->y = y, p->dx = 520.0f - x, p->dy = 60.0f - y, p->w = 0.02f;   /* 0x4bf034, 0x4bd480 */
    p->k = dist * 0.0005f;
}

/* a flight's share of its callback (0x494230, 0x494410) besides the draw: every 0.04 s a trail (0x4945a0 or 0x4946a0,
 * 0.5 s) where it is, its angle rand 0..511 and its turn rand 128..511; then +0x30 -= dt (not when the pool is full) */
void hud_dash_clear(Hud *h, int group)
{
    for (int i = 0; i < 20; i++)
        if (group == -1 || h->dash[i].group == group) h->dash[i].used = h->dash[i].drawn = 0, h->dash[i].kind = DASH_NONE;
}

void hud_dash_menu(Hud *h, float x, float y)
{
    for (int i = 0; i < 10; i++) {
        DashPart *p = dash_alloc(h, 0);
        if (!p) return;
        p->kind = DASH_MENU, p->life = 1000.0f;   /* 0x49b5e0, 0x447a0000 */
        p->t = (float)i * -0.3f;                   /* 0x4bf0e8: one starts every 0.3 s */
        p->ang = rnd_range(-20, 21);               /* +0x20 */
        p->y = y, p->x = x;                        /* +0x1c, +0x18 */
        p->k = (rand01() + 1.0f) * 0.5f;           /* +0x14, 0x4bb250, 0x4bbd50 */
        p->w = rand01() * 100.0f + 600.0f;         /* +0x24, 0x4bb258, 0x4bedc0 */
        p->flag = rnd_range(0, 2) != 0;            /* +0x28 */
    }
}

static void dash_flight(Hud *h, DashPart *p, float dt)
{
    float u = p->t * 3.3333333f;   /* 0x4bd3cc */
    if (p->w <= 0) {
        p->w = 0.04f;   /* 0x3d23d70a */
        DashPart *q = dash_alloc(h, 0);
        if (!q) return;
        q->life = 0.5f, q->kind = p->kind == DASH_SEED ? DASH_SEED_TRAIL : DASH_ENERGY_TRAIL;
        q->x = u * p->dx + p->x, q->y = u * p->dy + p->y;
        q->dx = p->dx, q->dy = p->dy, q->w = u, q->k = p->k;
        q->a = rnd_range(0, 0x200);
        q->b = rnd_range(0x80, 0x200);
    }
    p->w -= dt;
}

/* 0x472d80(group): +4 += dt, free past +8, else the callback's own share; the frame then draws the slots that ran */
static void dash_run(Hud *h, int group, float dt)
{
    for (int i = 0; i < 20; i++) {
        DashPart *p = &h->dash[i];
        if (!p->used || p->group != group) continue;
        p->t = dt + p->t;
        if (p->t > p->life) {
            p->used = p->drawn = 0;
            h->ndash--;
            continue;
        }
        if (p->kind == DASH_SEED || p->kind == DASH_ENERGY) dash_flight(h, p, dt);
        if (p->kind == DASH_MENU && p->t > 3.0f) p->t = 0;   /* 0x49b5e0 (0x4bb288): past 3 s it starts again */
        p->drawn = 1;
    }
}

static void dash_draw(const Hud *h, TextList *l, const TextBank *b, const TextBank *lb, int group);

void hud_dash_page(Hud *h, TextList *l, const TextBank *cb, const TextBank *lb, int group, float dt)
{
    dash_run(h, group, dt);
    dash_draw(h, l, cb, lb, group);
}

/* 0x458540's first half: the fill follows her gauge at 1 a second (at once when it falls with tool 4) */
static void gauge_tick(Hud *h, const HudIn *in, float dt)
{
    float g = in->gauge ? *in->gauge : 1;
    if (g < 0) g = 0;
    uint8_t fell = 0;   /* [ebp-4]: 1 when the fill went down */
    if (in->tool == 4 && g < h->fill)
        h->fill = g, h->fill_t += dt, fell = 1;
    else if (h->fill == g)
        ;
    else if (fabsf(h->fill - g) < dt)
        h->fill = g;
    else if (g > h->fill)
        h->fill += dt, h->fill_t += dt;
    else
        h->fill -= dt, h->fill_t += dt, fell = 1;
    if (h->fill < 0) h->fill = 0;
    else if (h->fill > 1) h->fill = 1;
    if (h->fill_t > 0.08f) {   /* 0x4bb24c: a sparkle at the fill's end, 0x490ce0(x, y, fell) */
        h->fill_t = 0;
        float X = 464 - h->slide * 202, Y = h->slide * 150 + 30;
        int32_t y = (int32_t)lrintf(Y + 30.0f), x = (int32_t)lrintf(h->fill * 105.0f + X + 10.0f);   /* 0x4bd4c0 */
        DashPart *p = dash_alloc(h, 0);
        if (p) {
            p->group = 1, p->life = 0.6f, p->kind = DASH_SPARK;   /* 0x3f19999a */
            p->ix = x, p->iy = y, p->ang = rnd_range(0, 0x200), p->flag = fell;
        }
    }
    dash_run(h, 1, dt);   /* 0x472d80(1), in the gauge's draw */
}

/* 0x458290's first half: a new slot turns the wheel, the way [0x4ce300] says */
static void wheel_tick(Hud *h, const HudIn *in, int n, float dt)
{
    int32_t s = tool_slot(in->tool), old = h->slot;
    if (old != s) {
        if (n > 2) h->turn = (old == 3 && s == 0) ? 0 : old >= s ? 1 : (old == 0 && s == 3) ? 1 : 0;
        else h->turn = in->be1;
        h->slot = s, h->wheel_t = 0;
    }
    h->wheel_d = h->wheel_t;
    if (n >= 1 && h->wheel_t < 0.2f) h->wheel_t += dt;   /* 0x4bbde4 */
}

static int mg_timed(int lv) { return lv == 1 || lv == 5 || lv == 10 || lv == 12; }   /* MG_01, 03, 05, 06 */

void hud_tick(Hud *h, const HudIn *in, float dt)
{
    if (!hud_shown(h)) return;
    if (mg_timed(in->level)) {   /* 0x4908b0's clock, after its draw */
        h->ring_d = h->ring_t;
        h->ring_t = (float)((double)h->ring_t + dt);
        if (h->ring_t > h->ring_p) h->ring_t = 0;
    }
    dash_run(h, 0, dt);   /* 0x472d80(0), after the mini-games' ring and before the outfit icon */
    if (menu(in->level)) return;
    if (in->level != 8 && in->level != 3) {   /* 0x458000's clock after its draw */
        h->spin_d = h->spin;
        if (h->spin > 2.0f) h->spin = 0;   /* 0x4bbdc0 */
        h->spin += dt;
    }
    if (!story(in->level)) return;
    change_tick(h, in, dt);
    int n = tools_owned(in);
    if (n >= 1) {
        gauge_tick(h, in, dt);
        h->spin2_d = h->spin2;
        if (h->spin2 > 2.0f) h->spin2 = 0;
        h->spin2 += dt;
    }
    wheel_tick(h, in, n, dt);
}

/* ---- the draws ---- */

static uint32_t rgb_scale(uint32_t c, float k)   /* 0x459a50: r, g and b times k, rounded (fistp) */
{
    uint32_t r = (uint32_t)lrintf((float)((c >> 16) & 0xff) * k), g = (uint32_t)lrintf((float)((c >> 8) & 0xff) * k),
             b = (uint32_t)lrintf((float)(c & 0xff) * k);
    return (c & 0xff000000u) + ((r << 8 | g) << 8) + b;
}

static uint32_t alpha_scale(uint32_t c, float k)   /* 0x459a10: the alpha times k */
{
    return (c & 0xffffffu) + ((uint32_t)lrintf((float)(c >> 24) * k) << 24);
}

static void quad4(uint32_t cc[4], uint32_t c) { cc[0] = cc[1] = cc[2] = cc[3] = c; }

/* 0x457b50(x, y, sprite, sx, sy, colour, flag): the sprite at (x, y) in 640 x 480 units, its size the source's
 * times (sx, sy) rounded (fistp) and made positive, through 0x421a20 */
static void sprite_int(TextList *l, const TextBank *b, int x, int y, const HudSprite *s, float sx, float sy, uint32_t c,
                       int flag)
{
    int w = (int)lrintf((float)(s->x1 - s->x0) * sx), hh = (int)lrintf((float)(s->y1 - s->y0) * sy);
    uint32_t cc[4];
    quad4(cc, c);
    text_quad_int(l, b, s->img, x, y, w < 0 ? -w : w, hh < 0 ? -hh : hh, s->x0, s->y0, s->x1 - s->x0, s->y1 - s->y0, cc,
                  flag);
}

/* 0x457c10(x, y, sprite, sx, sy, colour, flag, tex): the sprite centred on (x, y), through 0x421ed0 */
static void sprite_centred(TextList *l, const TextBank *b, float x, float y, const HudSprite *s, float sx, float sy,
                           uint32_t c, int flag)
{
    float du = (float)(s->x1 - s->x0), dv = (float)(s->y1 - s->y0);
    float w = fabsf(du * sx), hh = fabsf(dv * sy);
    uint32_t cc[4];
    quad4(cc, c);
    text_quad_virtual(l, b, s->img, x - w * 0.5f, y - hh * 0.5f, w, hh, (float)s->x0, (float)s->y0, du, dv, cc, flag);
}

/* an entry of k_sprite that is set (entry 40's image is 0) */
static const HudSprite *sprite_of(int sprite)
{
    if (sprite < 0 || sprite >= (int)(sizeof k_sprite / sizeof k_sprite[0])) return NULL;
    const HudSprite *s = &k_sprite[sprite];
    return s->img || s->x1 || s->y1 ? s : NULL;
}

int hud_sprite_rect(int sprite, int *img, int r[4])
{
    const HudSprite *s = sprite_of(sprite);
    if (!s) return 0;
    *img = s->img;
    r[0] = s->x0, r[1] = s->y0, r[2] = s->x1, r[3] = s->y1;
    return 1;
}

void hud_sprite(TextList *l, const TextBank *b, float x, float y, int sprite, float sx, float sy, uint32_t colour,
                int flag)
{
    if (!sprite_of(sprite)) return;
    sprite_centred(l, b, x, y, &k_sprite[sprite], sx, sy, colour, flag);
}

void hud_sprite_at(TextList *l, const TextBank *b, int x, int y, int sprite, float sx, float sy, uint32_t colour, int flag)
{
    if (!sprite_of(sprite)) return;
    sprite_int(l, b, x, y, &k_sprite[sprite], sx, sy, colour, flag);
}

/* 0x457d20(x, y, sprite, angle, sx, sy, colour, flag, tex): the sprite centred on (x, y), turned by angle (512 a
 * turn), through 0x422330 */
static void sprite_turned(TextList *l, const TextBank *b, float x, float y, const HudSprite *s, int angle, float sx,
                          float sy, uint32_t c, int flag)
{
    float hw = fabsf((float)(s->x1 - s->x0) * sx * 0.5f), hh = fabsf((float)(s->y1 - s->y0) * sy * 0.5f);
    int a = angle & 0x1ff, q = (angle - 128) & 0x1ff;
    float ca = g_cos[a] * hw, sa = g_sin[a] * hw, cq = g_cos[q] * hh, sq = g_sin[q] * hh;
    const float xy[4][2] = {
        { x - ca - cq, y + sa + sq },
        { x - ca + cq, y + sa - sq },
        { x + ca + cq, y - sa - sq },
        { x + ca - cq, y - sa + sq },
    };
    const float st[4][2] = { { (float)s->x0, (float)s->y0 }, { (float)s->x0, (float)s->y1 },
                             { (float)s->x1, (float)s->y1 }, { (float)s->x1, (float)s->y0 } };
    uint32_t cc[4];
    quad4(cc, c);
    text_quad_free(l, b, s->img, xy, st, cc, flag);
}

/* 0x4288f0 -> 0x4288a0: n (0 when negative) in decimal, the digits' codes from the font's string 0x20000 (vtable slot
 * 2, 0x446840 -> [0x4cb438], set by 0x403e70) */
static void digits(uint16_t *out, int32_t n, const uint16_t *d)
{
    char tmp[16];
    int k = 0, m = 0;
    if (n < 0) n = 0;
    do tmp[k++] = (char)(n % 10), n /= 10;
    while (n && k < 15);
    while (k) out[m++] = d[(int)tmp[--k]];
    out[m] = 0;
}

/* 0x4908b0, MG_01, 03, 05, 06: eight sprites 44 about her feet on the screen, added, turning once in the period, as
 * big as the boost is small and coloured by it */
static void ring(const Hud *h, TextList *l, const TextBank *b)
{
    float a = h->ring_a, rr = h->ring_d / h->ring_p;
    float k = (float)((1.0 - a) * 3.0 + 2.5);   /* 0x4bb288, 0x4bd784 */
    int32_t R, G, B;
    if (a > 0.5f) {
        R = (int32_t)lrintf((float)(((double)a - 0.5) * 510.0));            /* 0x4bf050 */
        B = (int32_t)lrintf((float)((2.0 - ((double)a + a)) * 55.0 + 200.0));   /* 0x4bd4a4, 0x4bbd90 */
    } else R = 0, B = (int32_t)lrintf((float)((double)a * 510.0));
    G = (int32_t)lrintf((float)((double)a * 102.0));   /* 0x4bd4f0 */
    uint32_t c = (((((uint32_t)R | 0xffffff00u) << 8) | (uint32_t)G) << 8) | (uint32_t)B;
    int32_t ang = (int32_t)lrintf((float)((double)rr * 512.0));
    float rad = (float)((double)k * 110.0);   /* 0x4beb84 */
    int ia = ang & 0x1ff, iq = (ang - 0x80) & 0x1ff;
    float A = g_cos[ia] * rad, B2 = g_sin[ia] * rad, C = g_cos[iq] * rad, D = g_sin[iq] * rad, X = h->ring_x,
          Y = h->ring_y;
    const float xy[8][2] = {
        { X - A - C, D + Y + B2 }, { X - A + C, B2 + Y - D }, { C + X + A, Y - B2 - D }, { A + X - C, Y - B2 + D },
        { X - B2 - D, C + Y + A }, { X - B2 + D, A + Y - C }, { D + X + B2, Y - A - C }, { B2 + X - D, Y - A + C },
    };
    const int32_t an[8] = { ang, ang + 0x80, ang + 0x100, ang + 0x180, 0x100 - ang, 0x80 - ang, -ang, 0x180 - ang };
    for (int i = 0; i < 8; i++) sprite_turned(l, b, xy[i][0], xy[i][1], &k_sprite[44], an[i], k, k, c, 0x207);
}

/* 0x458b30, MG_01, 03, 05, 06: her time +0xb84 as minutes:seconds at the top, in the common font; under 15 s it
 * pulses red twice a 0.6 s */
static void timer(TextList *l, TextFont *f, const TextBank *b, const HudIn *in)
{
    if (!f) return;
    int32_t v = (int32_t)in->mg_time, mins = v / 60, secs = v % 60;   /* _ftol */
    float S = 40, X = 320, Y = 40, k = 10;   /* 0x42200000, 0x43a00000, 0x41200000 */
    uint32_t c;
    if (v < 15) {
        int32_t p = (int32_t)lrintf((float)((double)in->game_clock * 100.0)) % 60;   /* 0x4bb258 */
        double g = p < 30 ? p * 0.01f + 1.0 : 1.3f - (p - 30) * 0.01f;   /* 0x4bb28c, 0x4bd4c8 */
        c = p > 15 && p < 45 ? 0xffff3333u : 0xffffffffu;
        S = (float)(g * 40.0), k = (float)(g * 10.0);   /* 0x4bd2c4, 0x4bb238 */
        X = (float)(320.0 - k);
    } else c = 0xaaff66ccu;
    text_font_size(f, S);
    Y = (float)((double)Y - S * 0.5);
    const uint16_t *dg = text_string(b, 0x20000), *colon = text_string(b, 0x20012);
    if (!dg || !colon) return;
    uint16_t s[32], t[16];
    float w = 0, hh = 0, sx, sy;
    digits(s, mins, dg);
    text_font_measure(f, s, &w, &hh);
    X = (float)((double)X - ((double)w + k));
    sx = X + 2, sy = Y + 2;   /* 0x4bbdc0 */
    f->colour = 0xc8330033u;
    text_font_draw(f, l, &sx, &sy, s);
    f->colour = c;
    text_font_draw(f, l, &X, &Y, s);
    X = (float)((double)k + X), sx = X + 2, sy = Y + 2;
    f->colour = 0xc8330033u;
    text_font_draw(f, l, &sx, &sy, colon);
    f->colour = c;
    text_font_draw(f, l, &X, &Y, colon);
    if (secs < 10) {   /* 0x4288f0(0), then the digit appended (0x428840) */
        digits(s, 0, dg);
        digits(t, secs, dg);
        int n = 0;
        while (s[n]) n++;
        for (int i = 0; t[i] && n < 31; i++) s[n++] = t[i];
        s[n] = 0;
    } else digits(s, secs, dg);
    X = (float)((double)k + X), sx = X + 2, sy = Y + 2;
    f->colour = 0xc8330033u;
    text_font_draw(f, l, &sx, &sy, s);
    f->colour = c;
    text_font_draw(f, l, &X, &Y, s);
}

/* 0x45f650, from MG_02's game's tick (src/town.c): sprite 16 at (530, 160) and the icons left at (555, 185), sprite
 * 17 at (530, 240) and the traps left (3 - those trodden on) at (555, 265), x 1.3, each count shadowed 5 % of its
 * size down and right; alpha = the game's fade x 254 */
void hud_town_draw(TextList *l, TextFont *f, const TextBank *b, uint32_t alpha, const int32_t n[2],
                   const float size[2], const uint32_t col[2])
{
    text_anchor_hud(l, 1, 0);
    static const float y[2] = { 185.0f, 265.0f };   /* 0x4bd7b8, 0x4bd7b0 */
    const uint16_t *dg = text_string(b, 0x20000);
    for (int k = 0; k < 2; k++) {
        sprite_int(l, b, 530, k ? 240 : 160, &k_sprite[16 + k], 1.3f, 1.3f, alpha + 0x808080u, 0x107);
        if (!f || !dg) continue;
        uint16_t s[16];
        digits(s, n[k], dg);
        text_font_size(f, size[k]);
        float o = (float)(size[k] * 0.05f);   /* 0x4bbd98 */
        float sx = (float)(o + 555.0f), sy = (float)(o + y[k]), x = 555.0f, yy = y[k];   /* 0x4bd7bc */
        f->colour = alpha + 0x330033u;
        text_font_draw(f, l, &sx, &sy, s);
        f->colour = alpha + col[k];
        text_font_draw(f, l, &x, &yy, s);
    }
    text_anchor(l, 0, 0);
}

/* 0x46ba40, from MG_04's game's tick (src/dreamtank.c): the count's text and its places, the shadow's (xy[0], xy[1])
 * 5 % of S down and right of the count's (xy[2], xy[3]), centred on (552 + 1, 384 + 1) */
int hud_tank_layout(TextFont *f, const TextBank *b, int32_t left, float size, uint16_t s[16], float xy[4])
{
    const uint16_t *dg = text_string(b, 0x20000);
    if (!f || !dg) return 0;
    digits(s, left, dg);
    text_font_size(f, size);
    float w = 0, hh = 0;
    text_font_measure(f, s, &w, &hh);
    float x = 552.0f - (w * 0.5f - 1.0f), y = 384.0f - (size * 0.5f - 1.0f);   /* 0x4be388, 0x4bbd50, 0x4be384 */
    float o = size * 0.05f;   /* 0x4bbd98 */
    xy[0] = o + x, xy[1] = o + y, xy[2] = x, xy[3] = y;
    return 1;
}

/* sprite 18 at (512, 320) x 0.9, then the count, shadowed */
void hud_tank_draw(TextList *l, TextFont *f, const TextBank *b, uint32_t alpha, int32_t left, float size, uint32_t col)
{
    text_anchor_hud(l, 1, 1);
    sprite_int(l, b, 512, 320, &k_sprite[18], 0.9f, 0.9f, alpha + 0x808080u, 0x107);   /* 0x3f666666 */
    uint16_t s[16];
    float xy[4];
    if (hud_tank_layout(f, b, left, size, s, xy)) {
        f->colour = alpha + 0x330033u;
        text_font_draw(f, l, &xy[0], &xy[1], s);
        f->colour = alpha + col;
        text_font_draw(f, l, &xy[2], &xy[3], s);
    }
    text_anchor(l, 0, 0);
}

/* 0x459750(price, pulse), a stand's price (type 340): "Seeds needed:" (string 0x20300) and the second code of string
 * 0x20018 (a space) at size 30, its right end at x 500 (0x4bd4f4): shadowed at +2 (y 32, 0xc8330033), then at y 30 in
 * 0xaaff66cc; after it the price's digits at size 30 + 30 pulse, shadowed the same, then in 0xaaff66cc less
 * fistp(102 pulse) green and fistp(204 pulse) blue (0x4bd4f0, 0x4bd4ec): the price grows and reddens as it pulses */
void hud_price_draw(TextList *l, TextFont *f, const TextBank *b, int32_t price, float pulse)
{
    const uint16_t *lb = text_string(b, 0x20300), *sp = text_string(b, 0x20018), *dg = text_string(b, 0x20000);
    if (!f || !lb || !sp || !sp[0] || !dg) return;
    text_anchor_hud(l, 1, -1);
    uint16_t s[0x104];
    int n = 0;
    while (lb[n] && n < 0x100) s[n] = lb[n], n++;   /* 0x4287d0 */
    s[n++] = sp[1], s[n] = 0;                      /* 0x428810 */
    text_font_size(f, 30.0f);   /* 0x41f00000 */
    float w = 0, h = 0;
    text_font_measure(f, s, &w, &h);
    float x0 = 500.0f - w;      /* 0x4bd4f4 */
    float x = x0 + 2.0f, y = 32.0f;   /* 0x4bbdc0 */
    f->colour = 0xc8330033u;
    text_font_draw(f, l, &x, &y, s);
    x = x0, y = 30.0f;
    f->colour = 0xaaff66ccu;
    text_font_draw(f, l, &x, &y, s);
    digits(s, price, dg);       /* 0x4288f0 */
    text_font_size(f, (float)(pulse * 30.0f) + 30.0f);   /* 0x4bd470 */
    float xe = x;
    x = xe + 2.0f, y = 32.0f;
    f->colour = 0xc8330033u;
    text_font_draw(f, l, &x, &y, s);
    int32_t g = (int32_t)lrintf((float)(pulse * 102.0f)), bl = (int32_t)lrintf((float)(pulse * 204.0f));
    x = xe, y = 30.0f;
    f->colour = 0xaaff66ccu - ((uint32_t)g << 8) - (uint32_t)bl;
    text_font_draw(f, l, &x, &y, s);
    text_anchor(l, 0, 0);
}

static void ride_bar(TextList *l, TextFont *f, const TextBank *b, const HudIn *in);

void hud_ride_draw(TextList *l, TextFont *f, const TextBank *b, const HudIn *in)
{
    if (!in->ride) return;
    text_anchor_hud(l, 1, -1);
    ride_bar(l, f, b, in);
    text_anchor(l, 0, 0);
}

static void ride_bar(TextList *l, TextFont *f, const TextBank *b, const HudIn *in)
{
    /* 0x47f9b0: the bar at x 606 from y 46 down, its marker by the distance */
    float y = (float)(k_sprite[76].y1 - k_sprite[76].y0) + 46.0f;   /* 0x4bedcc */
    sprite_centred(l, b, 606, 46, &k_sprite[76], 1, 1, 0xfe808080u, 0x107);   /* 0x44178000, 0x42380000 */
    float h77 = (float)(k_sprite[77].y1 - k_sprite[77].y0);
    for (int i = 0; i < 4; i++) {
        sprite_centred(l, b, 606, y, &k_sprite[77], 1, 1, 0xfe808080u, 0x107);
        y = (float)((double)h77 + y);
    }
    y = (float)((double)y - h77 * 0.5);
    sprite_centred(l, b, 606, y, &k_sprite[75], 1, 1, 0xfe808080u, 0x107);
    double fr = in->ride_len != 0 ? (double)in->ride_dist / in->ride_len : 0;
    float xo = 0;
    uint32_t sh = 0xfe000000u;
    if (in->level == 1 || in->level == 12) fr *= 1.6393442f, xo = -10;   /* 0x4bedc8 */
    if (in->level == 5) fr *= 1.0362694f, sh = 0;                      /* 0x4bedc4 */
    if (fr < 0) fr = 0;
    else if (fr > 1) fr = 1;
    float my = (float)((46.0 - y) * fr + y);
    int e = in->level == 5 ? 73 : in->level == 10 ? 74 : 72;
    float mx = (float)(606.0 + xo);
    sprite_centred(l, b, (float)(mx - 1.0), (float)(my - 1.0), &k_sprite[e], 1, 1, sh + 0x303030u, 0x107);
    sprite_centred(l, b, mx, my, &k_sprite[e], 1, 1, 0xfe808080u, 0x107);
    if ((int32_t)in->mg_time > 0 || !f) return;
    /* 0x4598f0: string 0x2001c at size 22 by the clock picture (common image 26, 31 x 31 at (576, 16)) */
    const uint16_t *s = text_string(b, 0x2001c);
    if (!s) return;
    text_font_size(f, 22);
    float w = 0, hh = 0;
    text_font_measure(f, s, &w, &hh);
    float ty = (float)(32.0 - text_font_cell(f) * 0.5);   /* 0x4bd4fc */
    float tx = (float)((608.0 - w) - 32.0 - 5.0);          /* 0x4bd4f8, 0x4bbdd4 */
    float sx = tx + 2, sy = ty + 2;
    f->colour = 0xfe000000u;
    text_font_draw(f, l, &sx, &sy, s);
    f->colour = 0xfe808080u;
    text_font_draw(f, l, &tx, &ty, s);
    uint32_t cc[4];
    quad4(cc, 0xfe808080u);
    text_quad_int(l, b, 26, 576, 16, 31, 31, 0, 0, 31, 31, cc, 0x107);
}

void hud_fork_draw(TextList *l, TextFont *f, const TextBank *b, const TextBank *lb, float y, int blink, int right,
                   uint32_t pic, int overlay, float alpha)
{
    if (overlay) {   /* 0x45de60 */
        if (lb) {
            HudSprite p = k_sprite[68];
            p.img = (int)(pic & 0xffff);
            sprite_centred(l, lb, 320, y, &p, 1, 1, 0xff808080u, 0x107);
        }
        sprite_centred(l, b, 220, y, &k_sprite[69], 1.2f, 1.2f, 0xff808080u, 0x207);
        if (blink && !right) sprite_centred(l, b, 220, y, &k_sprite[69], 1.2f, 1.2f, 0xff808080u, 0x207);
        sprite_centred(l, b, 420, y, &k_sprite[70], 1.2f, 1.2f, 0xff808080u, 0x207);
        if (blink && right) sprite_centred(l, b, 420, y, &k_sprite[70], 1.2f, 1.2f, 0xff808080u, 0x207);
        if (f) {   /* strings 0x200fb..0x200fd at size 30, centred, 30 apart from y + 70 */
            text_font_size(f, 30);
            for (int k = 0; k < 3; k++) {
                const uint16_t *s = text_string(b, 0x200fbu + (uint32_t)k);
                if (!s) continue;
                float w = 0, hh = 0;
                text_font_measure(f, s, &w, &hh);
                float x = (float)(320.0 - w * 0.5), ty = (float)((double)k * 30.0 + y + 70.0);
                float sx = x + 2, sy = ty + 2;
                f->colour = 0xc8330033u;
                text_font_draw(f, l, &sx, &sy, s);
                f->colour = 0xaaff66ccu;
                text_font_draw(f, l, &x, &ty, s);
            }
        }
    }
    if (alpha >= 0) {   /* 0x45e260: the screen black at alpha x 255 */
        uint32_t cc[4];
        quad4(cc, (uint32_t)lrintf((float)((double)alpha * 255.0)) << 24);
        text_quad_int(l, text_white_bank(), 0, 0, 0, 640, 480, 0, 0, 0, 0, cc, 0x107);
    }
}

/* 0x458000: the collection panel */
static void panel(const Hud *h, TextList *l, TextFont *f, const TextBank *b, const HudIn *in)
{
    sprite_int(l, b, -2, 83, &k_sprite[35], 1, 1, 0xffaaaaaau, 0x207);
    sprite_int(l, b, 40, 125, &k_sprite[36], 0.7f, 0.7f, 0xff808080u, 0x107);
    float ang = h->spin_d * 0.5f * -512.0f;   /* 0x4bbd50, 0x4bd48c; stored as a float */
    int r = (int)lrintf(ang);
    for (int i = 0, e = 0; i < 0x1fe; i += 0xaa, e += 30) {   /* three, 170 / 512 of a turn apart */
        int k = (i + r) & 0x1ff;
        sprite_turned(l, b, g_cos[k] * 23.0f + 60.0f, g_sin[k] * 23.0f + 145.0f, &k_sprite[38], e + r, 0.7f, 0.7f,
                      0xfe909090u, 0x207);   /* 0x4bd488, 0x4bd480, 0x4bd484 */
    }
    /* "x" (string 0x20319), the second code of string 0x20018 (a space), the count's digits; 0x4287d0, 0x428810,
     * 0x4288f0, 0x428840 */
    const uint16_t *x = text_string(b, 0x20319), *sp = text_string(b, 0x20018), *dg = text_string(b, 0x20000);
    if (!x || !sp || !sp[0] || !dg || !f) return;
    uint16_t s[64];
    int n = 0;
    while (x[n] && n < 40) s[n] = x[n], n++;
    s[n++] = sp[1];
    digits(s + n, in->count, dg);
    text_font_size(f, 25);   /* 0x41c80000 */
    float px = 82, py = 137;
    f->colour = 0xc8330033u;   /* the shadow */
    text_font_draw(f, l, &px, &py, s);
    px = 80, py = 135;
    f->colour = 0xaaff66ccu;
    text_font_draw(f, l, &px, &py, s);
}

/* 0x458540's draw: the glow, the gauge's frame and fill, the three sprites on an ellipse about its middle */
/* the callbacks' draws, for the slots of group that ran in its last pass, in slot order:
 * - 0x490be0, the gauge's sparkle: u = t / 0.6; risen: scale 2 - u, grey (u - u^2) x 512, at (x + 50(1 - u),
 *   y - 40(1 - u)^2); fallen: scale 1 + 0.6u, grey (v - v^2) x 512 with v = 1 - u, at (x + 50u, y - 40u^2); sprite 34
 *   turned by its angle, alpha 0xff, added;
 * - 0x494230, a seed's flight: u = t / 0.3 along (dx, dy); sprite 36 at scale s = (k < 0 ? 1 - u : u) x k, 0x107, then
 *   sprite 35 at 2s, added (0x457c10);
 * - 0x494410, an energy pickup's: sprite 37 at ((dx - 32)u + x, (dy - 32)u + y) and scale u, 0x107, then sprite 32 at
 *   ((dx - 128)u + x, ...) and 2u, added (0x457b50, their corners rounded);
 * - 0x4945a0 / 0x4946a0, their trails: v = 2t, m = 1 - v; at (x + dx v (1 - w) / 3, y + dy v (1 - w) / 3), grey 255m,
 *   turned by a + round(b v) (sprite 38) or a - round(b v) (39), scale k + (2 - k) w m (k > 0) or k - (k + 2)(1 - w) m
 *   (38), 1.5 m w + 0.5 (39), added (0x457d20) */
/* 0x49b5e0, a menu particle: nothing before its start (t < 0); u = t / 3 x its speed; it goes right by u and up an
 * arc, -(1000 - u) u / 1200, with a wobble of 20 x cos[fistp(512 t + 102.4) & 511]; its scale 0.002 u + 0.3 up to
 * its +0x14; image 0 of the level's bank, one of two rectangles by +0x28, turned by +0x20, through 0x457d20 */
static void dash_menu_draw(const DashPart *p, TextList *l, const TextBank *lb)
{
    if (p->t < 0 || !lb) return;
    float a = p->t * 0.33333334f;                       /* 0x4bf098 */
    int32_t i = (int32_t)lrintf(p->t * 512.0f + 102.4f) & 0x1ff;   /* 0x4bd4ac, 0x4bf0e4 */
    float u = a * p->w;
    float y = -((1000.0f - u) * u) * 0.00083333335f;    /* 0x4bbe20, 0x4bf0e0 */
    y = y + g_cos[i] * 20.0f;                           /* 0x5cc814, 0x4bbdf4 */
    float s = u * 0.002f + 0.3f;                        /* 0x4bbdbc, 0x4bc314 */
    if (s > p->k) s = p->k;
    static const HudSprite r[2] = { { 0, 0x180, 0x84, 0x1ff, 0x103 }, { 0, 0, 0x180, 0x7f, 0x1ff } };
    sprite_turned(l, lb, u + p->x, y + p->y, &r[p->flag != 0], p->ang, s, s, 0xfe808080u, 0x207);
}

/* ours: a flight goes between a point of the picture and the HUD (a seed's panel on the left, the energy's gauge on the
 * right; k < 0: a seed that leaves the panel), which are not in the same map: the way between the two on the screen */
static void flight_map(const DashPart *p, TextList *l)
{
    int trail = p->kind == DASH_SEED_TRAIL || p->kind == DASH_ENERGY_TRAIL;
    int seed = p->kind == DASH_SEED || p->kind == DASH_SEED_TRAIL, out = seed && p->k < 0;
    float w = trail ? p->w : 0, v = p->t + p->t;
    float f = trail ? w + v * (1.0f - w) * 0.33333334f : p->t * 3.3333333f;
    float x0 = p->x - w * p->dx, y0 = p->y - w * p->dy, a[2], b[2];
    text_anchor_hud(l, seed ? -1 : 1, -1);
    text_pixel(l, x0, y0, a);
    text_pixel(l, x0 + p->dx, y0 + p->dy, b);
    float *pic = out ? b : a;
    pic[0] = (out ? x0 + p->dx : x0) * (l->sw / 640), pic[1] = (out ? y0 + p->dy : y0) * (l->sh / 480);
    text_anchor_to(l, x0 + f * p->dx, y0 + f * p->dy, a[0] + f * (b[0] - a[0]), a[1] + f * (b[1] - a[1]),
                   l->hud > 0 ? l->hud : 1);
}

static void dash_draw(const Hud *h, TextList *l, const TextBank *b, const TextBank *lb, int group)
{
    for (int i = 0; i < 20; i++) {
        const DashPart *p = &h->dash[i];
        if (!p->used || !p->drawn || p->group != group) continue;
        if (p->kind != DASH_MENU && p->kind != DASH_SPARK) flight_map(p, l);
        switch (p->kind) {
        case DASH_MENU: dash_menu_draw(p, l, lb); break;
        case DASH_SPARK: {
            float u = p->t * 1.6666666f, v = 1.0f - u, s, x, y;   /* 0x4bd3c8 */
            int32_t c;
            if (p->flag) {
                s = u * 0.6f + 1.0f;   /* 0x4bd2c0 */
                float q = v - v * v;
                c = (int32_t)lrintf(q * 512.0f);
                x = u * 50.0f + (float)p->ix;   /* 0x4bbdac */
                float uu = u * u;
                y = (float)p->iy - uu * 40.0f;   /* 0x4bd2c4 */
            } else {
                s = 2.0f - u;   /* 0x4bbdc0 */
                float q = u - u * u;
                c = (int32_t)lrintf(q * 512.0f);
                x = v * 50.0f + (float)p->ix;
                float vv = v * v;
                y = (float)p->iy - vv * 40.0f;
            }
            sprite_turned(l, b, x, y, &k_sprite[34], p->ang, s, s, (uint32_t)c * 0x10101u - 0x1000000u, 0x207);
            break;
        }
        case DASH_SEED: {
            float u = p->t * 3.3333333f, s = (p->k < 0 ? 1.0f - u : u) * p->k;
            float x = u * p->dx + p->x, y = u * p->dy + p->y;
            sprite_centred(l, b, x, y, &k_sprite[36], s, s, 0xff808080u, 0x107);
            sprite_centred(l, b, x, y, &k_sprite[35], s + s, s + s, 0xff808080u, 0x207);
            break;
        }
        case DASH_ENERGY: {
            float u = p->t * 3.3333333f;
            int y = (int)lrintf((p->dy - 32.0f) * u + p->y), x = (int)lrintf((p->dx - 32.0f) * u + p->x);   /* 0x4bd4fc */
            sprite_int(l, b, x, y, &k_sprite[37], u, u, 0xff808080u, 0x107);
            float u2 = u + u;
            y = (int)lrintf((p->dy - 128.0f) * u + p->y), x = (int)lrintf((p->dx - 128.0f) * u + p->x);   /* 0x4bb234 */
            sprite_int(l, b, x, y, &k_sprite[32], u2, u2, 0xff808080u, 0x207);
            break;
        }
        case DASH_SEED_TRAIL: case DASH_ENERGY_TRAIL: {
            float v = p->t + p->t, m = 1.0f - v, s;
            if (p->kind == DASH_ENERGY_TRAIL)
                s = m * p->w * 1.5f + 0.5f;   /* 0x4bbdec, 0x4bbd50 */
            else if (p->k > 0)
                s = (2.0f - p->k) * p->w * m + p->k;
            else
                s = p->k - (p->k + 2.0f) * (1.0f - p->w) * m;
            int32_t c = (int32_t)lrintf(m * 255.0f);   /* 0x4bbf60 */
            int32_t d = (int32_t)lrintf((float)p->b * v);
            float wm = 1.0f - p->w;
            float y = v * p->dy * 0.33333334f * wm + p->y, x = v * p->dx * 0.33333334f * wm + p->x;   /* 0x4bf098 */
            int seed = p->kind == DASH_SEED_TRAIL;
            sprite_turned(l, b, x, y, &k_sprite[seed ? 38 : 39], seed ? p->a + d : p->a - d, s, s,
                          (uint32_t)c * 0x10101u - 0x1000000u, 0x207);
            break;
        }
        }
    }
    if (group == 0) text_anchor(l, 0, 0);
}

static void gauge(const Hud *h, TextList *l, const TextBank *b, int n)
{
    float k = n == 1 ? h->alpha : 1;
    float X = 464 - h->slide * 202, Y = h->slide * 150 + 30;   /* 0x4bd4c4, 0x4bd49c, 0x4bbd8c, 0x4bd470 */
    uint32_t cc[4];
    const HudSprite *s = &k_sprite[32];
    quad4(cc, rgb_scale(0xffffffffu, k));
    text_quad_virtual(l, b, s->img, X - 118, Y - 64, 346.5f, 185.6f, (float)s->x0 + 0.5f, (float)s->y0 + 0.5f,
                      (float)(s->x1 - s->x0) + 0.5f, (float)(s->y1 - s->y0) + 0.5f, cc, 0x207);   /* 0x4bd4b8, 0x4bd4bc */
    uint32_t b1 = (uint32_t)lrintf(h->fill * 126) & 0xff, b2 = (uint32_t)lrintf(h->fill * 80) & 0xff;   /* 0x4bd4b4/b0 */
    uint32_t c = (b1 << 24 | b2 << 16 | b2 << 8 | b2) + 0x80303030u;   /* lea ecx, [edx + eax - 0x7fcfcfd0] */
    s = &k_sprite[33];
    float du = (float)(s->x1 - s->x0), dv = (float)(s->y1 - s->y0) + 0.5f;
    quad4(cc, alpha_scale(c, k));
    text_quad_virtual(l, b, s->img, X, Y, 105, 58, (float)s->x0 + 0.5f, (float)s->y0 + 0.5f, du + 0.5f, dv, cc, 0x107);
    quad4(cc, alpha_scale(0xff909090u, k));
    text_quad_virtual(l, b, s->img, X, Y, h->fill * 105, 58, (float)s->x0 + 0.5f, (float)s->y0 + 0.5f,
                      du * h->fill + 0.5f, dv, cc, 0x107);
    dash_draw(h, l, b, NULL, 1);   /* 0x472d80(1): the gauge's sparkles */
    float a = h->spin2_d * 0.5f, ang = a * -512.0f, step = a * 512.0f;   /* 0x4bd48c, 0x4bd4ac */
    float xc = X + 55, yc = Y + 35;   /* 0x4bd4a4, 0x4bd4a8 */
    uint32_t sc = rgb_scale(0xfeeeeeeeu, k);
    for (int i = 0; i < 0x1fe; i += 0xaa) {
        int r = (int)lrintf(ang), q = (i + r) & 0x1ff;
        sprite_turned(l, b, g_cos[q] * 78.0f + xc, g_sin[q] * 50.0f + yc, &k_sprite[39], (int)lrintf((float)i - step),
                      0.7f, 0.7f, sc, 0x207);   /* 0x4bd4a0, 0x4bbdac */
    }
}

/* 0x458e90(f, icons, x, y, alpha, scale): up to four tools from left to right; f = how far the wheel has turned */
static void wheel_icons(TextList *l, const TextBank *b, float f, const int32_t icon[4], float X, float Y, float ka,
                        float ks)
{
    static const float s0[4] = { 0, 0.7f, 1, 0.7f }, s1[4] = { 0.7f, 1, 0.7f, 0 };
    static const float bx[4] = { 30, 20, 95, 170 }, dx[4] = { -10, 75, 75, 0 };
    static const float by[4] = { -15, 0, 15, 0 }, dy[4] = { 15, 15, -15, -15 };
    static const int32_t sign[4] = { 1, 1, -1, -1 };
    static const uint32_t base[4] = { 0x00808080u, 0x80808080u, 0xff808080u, 0x80808080u };
    uint32_t a = (uint32_t)lrintf(f * 127) << 24;   /* 0x4bc06c */
    for (int i = 0; i < 4; i++) {
        if (icon[i] < 28 || icon[i] > 31) continue;   /* -1: none */
        float s = (s1[i] - s0[i]) * f + s0[i];
        uint32_t c = (uint32_t)sign[i] * a + base[i];
        float x = f * dx[i] + bx[i] + X, y = f * dy[i] + by[i] + Y;
        if (i == 2) {   /* her tool: the change's alpha and scale */
            c = (c & 0xffffffu) + ((uint32_t)lrintf((float)(int32_t)(c >> 24) * ka) << 24);
            s *= ks;
        }
        sprite_centred(l, b, x, y, &k_sprite[icon[i]], s, s, c, 0x107);
    }
}

/* 0x458290's draw: which tools the wheel shows, by how many she has and which she holds */
static void wheel(const Hud *h, TextList *l, const TextBank *b, const HudIn *in, int n)
{
    static const int32_t T[4] = { 30, 28, 31, 29 };   /* 0x4ce304 */
    int32_t e0 = 30, e1 = 28, e2 = 31, e3 = 29, s = h->slot;
    switch (n) {
    case 1: e0 = -1, e1 = -1, e2 = 30, e3 = -1; break;
    case 2:
        if (in->tool == 1) e0 = 30, e1 = 28, e2 = 30, e3 = 28;
        else e0 = 28, e1 = 30, e2 = 28, e3 = 30;
        break;
    case 3:
        if (in->tool == 1) e0 = 28, e1 = 29, e2 = 30, e3 = 28;
        else if (in->tool == 3) e0 = 29, e1 = 30, e2 = 28, e3 = 29;
        else if (in->tool == 4) e0 = 30, e1 = 28, e2 = 29, e3 = 30;
        break;
    case 4: e0 = T[(s + 2) & 3], e1 = T[(s + 3) & 3], e2 = T[s & 3], e3 = T[(s + 1) & 3]; break;
    }
    float X = 422 - h->slide * 202, Y = h->slide * 150 + 90;   /* 0x4bd498, 0x4bd494 */
    float f = 0;
    int32_t icon[4] = { -1, e1, e2, e3 };
    if (h->wheel_d < 0.2f) {
        f = h->wheel_d * 5;   /* 0x4bd490 */
        if (!h->turn) {
            f = 1 - f;
            icon[0] = e0, icon[1] = e1, icon[2] = e2, icon[3] = e3;
        } else
            icon[0] = e1, icon[1] = e2, icon[2] = e3, icon[3] = n == 3 ? e1 : e0;
    }
    wheel_icons(l, b, f, icon, X, Y, h->alpha, h->scale);
}

/* 0x45958e..0x45973c: the colours from the alpha a: dim = 0xfe000000 | round(64a) x 0x010101, lit the same of
 * round(170a); the lit one is the third arrow at blink 0, the second at 1, the first at 2. The arrows at 220, 180 and
 * 140 from (320, 240) along (x, -y), then the dot (alpha round(254a), grey 0x808080, 0.7) at 100 unless d < 1000 */
static uint32_t grey3(float k)
{
    uint32_t c = (uint32_t)lrintf(k);
    return ((((c | 0xfffffe00u) << 8) | c) << 8) | c;
}

void hud_keyfinder_draw(const Hud *h, TextList *l, const TextBank *b)
{
    if (!h->kf_draw) return;
    float a = h->kf_a, x = h->kf_x, y = h->kf_y;
    uint32_t dim = grey3(a * 64.0f), lit = grey3(a * 170.0f);
    uint32_t c[3] = { dim, dim, dim };
    c[h->kf_blink == 0 ? 2 : h->kf_blink == 1 ? 1 : 0] = lit;
    static const float r[3] = { 220.0f, 180.0f, 140.0f };
    for (int i = 0; i < 3; i++)
        sprite_turned(l, b, x * r[i] + 320.0f, y * -r[i] + 240.0f, &k_sprite[70], h->kf_angle, 1, 1, c[i], 0x207);
    if (h->kf_close) return;
    uint32_t al = (uint32_t)lrintf(a * 254.0f);
    sprite_centred(l, b, x * 100.0f + 320.0f, y * -100.0f + 240.0f, &k_sprite[71], 0.7f, 0.7f, (al << 24) + 0x808080u,
                   0x107);
}

void hud_draw(const Hud *h, TextList *l, TextFont *f, const TextBank *b, const HudIn *in)
{
    if (!hud_shown(h)) return;
    int lv = in->level;
    if (mg_timed(lv)) {   /* 0x4908b0 */
        text_anchor_point(l, h->ring_x, h->ring_y);
        ring(h, l, b);
    }
    dash_draw(h, l, b, in->lbank, 0);   /* 0x472d80(0), the dashboard's particles: the pickups' flights and trails */
    text_anchor_hud(l, -1, -1);
    if (lv != 8) {   /* 0x457f70: the outfit's icon */
        int k = in->outfit + 1;
        sprite_int(l, b, 15, 5, &k_sprite[k >= 0 && k <= 5 ? 21 + k : 27], 1, 1, 0xff808080u, 0x107);
    }
    /* 0x459250 at difficulty 0, the KeyFinder: its state in keyfinder_tick (src/view.c), the frame's draw here */
    text_anchor(l, 0, 0);
    hud_keyfinder_draw(h, l, b);
    if (menu(lv)) return;
    text_anchor_hud(l, -1, -1);
    if (lv != 8 && lv != 3) panel(h, l, f, b, in);
    int n = story(lv) ? tools_owned(in) : 0;
    if (mg_timed(lv)) {   /* never a story level */
        text_anchor_hud(l, 0, -1);
        timer(l, f, b, in);   /* 0x458b30 */
    } else if (n >= 1) {   /* the gauge and the wheel come from the right to the middle as they slide */
        text_anchor_hud(l, 1 - h->slide, h->slide - 1);
        gauge(h, l, b, n);
        wheel(h, l, b, in, n);
    }
    text_anchor(l, 0, 0);
}
