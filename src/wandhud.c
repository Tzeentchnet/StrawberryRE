/* wandhud.c - tool 3's HUD, 0x48c340 .. 0x48d5d0 (ROADMAP Phase 5, docs/TOOLS.md §9.4). See wandhud.h.
 * The x87 keeps its intermediates in extended precision; they are doubles here, stored to float where the original
 * stores them.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "wandhud.h"
#include <math.h>
#include <string.h>

#include "hud.h"

#define K_OVER 1.0099999904632568        /* 0x4befec: the view's edges a little past the screen's */
#define K_X 0.00315624987706542          /* 0x4beff0: 2.02 / 640 */
#define K_Y 0.004208333324640989         /* 0x4befe8: 2.02 / 480 */
#define K_DEG 0.01745329238474369        /* 0x4bc148 */
#define K_STEP 81.52865600585938         /* 0x4beff8: 512 / 2 pi, the trig tables' steps a radian */

/* fistp under the default rounding: to nearest, ties to even */
static int32_t fistp(double x) { return (int32_t)nearbyint(x); }

void wandhud_clear(WandHud *h) { h->nq = h->nv = h->ns = 0; }

void wandhud_reset(WandHud *h)
{
    h->pulse = h->slide = h->blink = 0;
    h->blink_on = 0;
}

void wandhud_begin(WandHud *h, float fov, int outfit)
{
    float a = (float)((double)fov * K_DEG * 0.5);   /* fst: the cosine reads the stored half angle */
    double ah = (double)fov * K_DEG * 0.5;
    h->tanh = (float)(sin(ah) / cos((double)a));
    if (h->tan_k > 0 && h->tan_k != 1) h->tanh *= h->tan_k;
    h->aspect = h->screen_aspect;
    static const int k_idx[6] = { 0, 5, 1, 2, 4, 3 };   /* the switch 0x48c580 */
    if (outfit + 1 >= 0 && outfit + 1 <= 5) h->idx = k_idx[outfit + 1];
}

/* 0x48d060(k): her place on the screen (k = 0) towards its centre (k = 1) */
static void centre(const WandHud *h, double k, float out[3])
{
    double hx = h->her[0];
    float hy = h->her[1];
    out[0] = (float)((320.0 - hx) * k + hx);
    out[1] = (float)((double)(float)(240.0 - hy) * k + hy);
    out[2] = 0;
}

static void sprite2d(WandHud *h, float x, float y, int sprite, float sx, float sy, uint32_t c, int flag)
{
    if (h->ns >= WH_MAXS) return;
    WhSprite *s = &h->s[h->ns++];
    s->x = x, s->y = y, s->sprite = sprite, s->sx = sx, s->sy = sy, s->c = c, s->flag = flag;
}

static float uv_of(const WandHud *h, int img, int t)   /* t / (W - 1): the image's width for both axes */
{
    int w = h->bank && img >= 0 && (uint32_t)img < h->bank->nimg ? h->bank->img[img].w : 0;
    return (float)((double)t / ((double)w - 1.0));
}

static void vset(WhVert *v, float x, float y, float d, uint32_t c, float u, float t)
{
    v->x = x, v->y = y, v->d = d, v->c = c, v->u = u, v->v = t;
}

/* 0x48c670(pos, d, sprite, sx, sy, colour, list 4): a quad of the sprite centred on pos, (w + 1) sx by (h + 1) sy,
 * corners clockwise from the top left; the triangles (v0, v1, v2) and (v0, v2, v5) with v3 = v0, v4 = v2 */
static void quad3d(WandHud *h, const float pos[3], float d, int sprite, float sx, float sy, uint32_t c)
{
    int img, r[4];
    if (!hud_sprite_rect(sprite, &img, r) || h->nq >= WH_MAXQ || h->nv + 6 > WH_MAXV) return;
    float w = (float)(((double)(r[2] - r[0]) + 1.0) * sx);
    float hh = (float)(((double)(r[3] - r[1]) + 1.0) * sy);
    float x0 = (float)((double)w * -0.5 + pos[0]), y0 = (float)((double)hh * -0.5 + pos[1]);
    float x1 = (float)((double)x0 + w), y1 = (float)((double)y0 + hh);
    float u0 = uv_of(h, img, r[0]), u1 = uv_of(h, img, r[2]);
    float t0 = (float)(1.0 - (double)uv_of(h, img, r[1])), t1 = (float)(1.0 - (double)uv_of(h, img, r[3]));
    WhQuad *q = &h->q[h->nq++];
    q->img = img, q->sprite = sprite, q->first = h->nv, q->n = 6;
    WhVert *v = &h->v[h->nv];
    vset(&v[0], x0, y0, d, c, u0, t0);
    vset(&v[1], x1, y0, d, c, u1, t0);
    vset(&v[2], x1, y1, d, c, u1, t1);
    v[3] = v[0];
    v[4] = v[2];
    vset(&v[5], x0, y1, d, c, u0, t1);
    h->nv += 6;
}

void wandhud_backdrop(WandHud *h)
{
    int img, r[4];
    int sprite = h->idx + 48;
    if (!hud_sprite_rect(sprite, &img, r)) return;
    float s = (float)(640.0 / (double)(r[2] - r[0] + 1));
    if (h->cover > 1) s *= h->cover;
    const float pos[3] = { 320, 240, 0 };
    quad3d(h, pos, 10000, sprite, s, s, 0xff808080u);
}

void wandhud_ring(WandHud *h, float k, int flat, int pulse)
{
    float c[3];
    centre(h, k, c);
    double size = (double)k * 1800.0 + 200.0, p = 0;
    if (pulse) {
        h->pulse = (float)((double)h->dt + h->pulse);
        if (!(h->pulse < 1)) h->pulse = 0;
        p = sin((double)h->pulse * -6.28000020980835) * 0.4000000059604645;
    }
    float s = (float)(size * 0.0078125 + p);
    if (flat)
        sprite2d(h, c[0], c[1], 54, s, s, 0xff808080u, 0x107);
    else
        quad3d(h, c, 9000, 54, s, s, 0xff808080u);
}

void wandhud_flash(WandHud *h, float a)
{
    int img, r[4];
    if (!hud_sprite_rect(40, &img, r)) return;
    float sx = (float)(640.0 / (double)(r[2] - r[0] + 1) * 2.0), sy = (float)(480.0 / (double)(r[3] - r[1] + 1) * 2.0);
    if (h->cover > 1) sx *= h->cover, sy *= h->cover;
    uint32_t b = (uint32_t)fistp((double)a * 128.0);
    uint32_t col = (((b << 8) + b) << 8) + b - 0x1000000u;   /* lea [edx + eax - 0x1000000]: alpha 0xff for 0..255 */
    sprite2d(h, 320, 240, 40, sx, sy, col, 0x207);
}

/* 0x48d120's points: 40 from the centre out to 780 (r = 780 j / 39), the angle running back by 3.88 over them
 * ([0x5cd0c8], never written, is 0); u = j / 39 as stored */
static void spiral_point(const float c[3], double angle, float u, float r, float out[3])
{
    float a = (float)((angle - ((3.880000114440918 - 0.0) * u + 0.0)) * K_STEP);
    int i = fistp(a) & 0x1ff;
    const float *ct = hud_cos_table(), *st = hud_sin_table();
    float e = (float)((double)st[i] * r);
    out[0] = (float)((double)ct[i] * r + c[0]);
    out[1] = (float)((0.0 - (double)e * 1.0) + c[1]);
    out[2] = (float)(0.0 + c[2]);
}

/* 0x48ca00(angle, c, r0 40, r1 320): one spiral, a strip of 39 quads widening from r0 to r1, 9500 ahead, then a
 * sparkle at every third point */
static void spiral(WandHud *h, double angle, const float c[3], float r0, float r1)
{
    int sprite = h->idx + 61, img, r[4];
    if (!hud_sprite_rect(sprite, &img, r) || h->nq >= WH_MAXQ || h->nv + 39 * 6 > WH_MAXV) return;
    float p[40][3];
    for (int j = 0; j < 40; j++) {   /* this one steps j * 0.025 (1 / 40) for the radius, the rest as above */
        double u = (double)j * 0.02500000037252903;
        float rad = (float)(780.0 * u);
        float a = (float)((angle - (u * (3.880000114440918 - 0.0) + 0.0)) * K_STEP);
        int i = fistp(a) & 0x1ff;
        const float *ct = hud_cos_table(), *st = hud_sin_table();
        float e = (float)((double)st[i] * rad);
        p[j][0] = (float)((double)ct[i] * rad + c[0]);
        p[j][1] = (float)((0.0 - (double)e * 1.0) + c[1]);
        p[j][2] = (float)(0.0 + c[2]);
    }
    float u0 = uv_of(h, img, r[0]), u1 = uv_of(h, img, r[2]);
    float t0 = (float)(1.0 - (double)uv_of(h, img, r[1])), t1 = (float)(1.0 - (double)uv_of(h, img, r[3]));
    const uint32_t col = 0x80808080u;
    WhQuad *q = &h->q[h->nq++];
    q->img = img, q->sprite = sprite, q->first = h->nv, q->n = 0;
    WhVert *v = &h->v[h->nv];
    float n0[2];   /* the first segment's normal (dy, -dx), unit */
    {
        float dx = p[1][0] - p[0][0], dy = p[1][1] - p[0][1];
        float nx = (float)(dy - 0.0), ny = (float)(0.0 - dx);
        double len = sqrt((double)0 * 0 + (double)ny * ny + (double)nx * nx);
        if (len > 0) nx = (float)(nx * (1.0 / len)), ny = (float)(ny * (1.0 / len));
        n0[0] = nx, n0[1] = ny;
    }
    for (int j = 0; j < 39; j++, v += 6) {
        float dx = p[j + 1][0] - p[j][0], dy = p[j + 1][1] - p[j][1];
        float nx = (float)(dy - 0.0), ny = (float)(0.0 - dx);
        double len = sqrt((double)0 * 0 + (double)ny * ny + (double)nx * nx);
        if (len > 0) nx = (float)(nx * (1.0 / len)), ny = (float)(ny * (1.0 / len));
        float w = (float)((double)j * ((double)r1 - r0) * 0.025641025975346565 + r0);
        float half = (float)((double)w * 0.5), mhalf = (float)((double)w * -0.5);
        vset(&v[1], (float)((double)nx * half + p[j + 1][0]), (float)((double)ny * half + p[j + 1][1]), 9500, col, u1,
             t0);
        vset(&v[2], (float)((double)nx * mhalf + p[j + 1][0]), (float)((double)ny * mhalf + p[j + 1][1]), 9500, col,
             u1, t1);
        if (j == 0) {
            vset(&v[0], (float)((double)n0[0] * half + p[0][0]), (float)((double)n0[1] * half + p[0][1]), 9500, col,
                 u0, t0);
            vset(&v[5], (float)((double)n0[0] * mhalf + p[0][0]), (float)((double)n0[1] * mhalf + p[0][1]), 9500, col,
                 u0, t1);
        } else {   /* the previous quad's far edge */
            vset(&v[0], v[1 - 6].x, v[1 - 6].y, 9500, col, u0, t0);
            vset(&v[5], v[2 - 6].x, v[2 - 6].y, 9500, col, u0, t1);
        }
        v[3] = v[0];
        v[4] = v[2];
        q->n += 6;
    }
    h->nv += q->n;
    for (int j = 0, k = 0; j < 40; j++) {   /* 0x48cf60 */
        float s = (float)((double)j * 0.025641025975346565 * 4.5 + 0.699999988079071);
        if (!k) quad3d(h, p[j], 9500, 67, s, s, 0x40808080u);
        if (--k < 0) k = 2;
    }
}

/* 0x48d120(angle, c): the outfit's sparkles along the same curve, 9800 ahead: every fifth point from 60 out */
static void sparkles(WandHud *h, double angle, const float c[3])
{
    for (int j = 0, k = 0; j < 40; j++) {
        float u = (float)((double)j * 0.025641025975346565);
        float r = (float)(780.0 * u);
        if (r < 60) continue;
        float pt[3];
        spiral_point(c, angle, u, r, pt);
        float s = (float)((double)u * 4.0 + 0.699999988079071);
        if (!k) quad3d(h, pt, 9800, h->idx + 55, s, s, 0x80808080u);
        if (--k < 0) k = 4;
    }
}

void wandhud_spiral(WandHud *h, float k)
{
    float c[3];
    centre(h, k, c);
    float a0 = (float)((double)h->clock * 2.51200008392334);
    for (int i = 0; i < 5; i++) {
        spiral(h, (float)((double)(float)i * 1.25600004196167 + a0), c, 40, 320);
        sparkles(h, (float)(((double)(float)i + 0.5) * 1.25600004196167 + a0), c);
    }
}

void wandhud_keys(WandHud *h, const int32_t keys[4], int32_t n)
{
    float c[3];
    centre(h, 0, c);
    c[1] = (float)((double)c[1] + 40.0);
    double step = (double)h->dt * 4.0;   /* the row slides to n */
    if ((double)n > h->slide) {
        h->slide = (float)(h->slide + step);
        if (h->slide > (float)n) h->slide = (float)n;
    } else {
        h->slide = (float)(h->slide - step);
        if (h->slide < (float)n) h->slide = (float)n;
    }
    static const int k_key[4] = { 0x51, 0x4f, 0x4e, 0x50 };
    float scale = 1;   /* [ebp-4]: kept from the last key drawn */
    for (int i = 0; i < 4; i++) {
        float d = (float)((double)i - h->slide);
        if (!(fabsf(d) < 1.5f)) continue;
        double a, dx, dy;
        if (d >= 1 && d < 1.5f) {
            float t = (float)(((double)d - 1.0) * 2.0);
            scale = (float)(1.0 - (double)t * 0.5);
            a = 0.5 - (double)t * 0.19999998807907104;
            dx = (double)t * 10.0 - 40.0, dy = (double)t * -10.0;
        } else if (d >= 0 && d < 1) {
            double m = (double)d * -0.5;
            scale = (float)(m + 1.5);
            a = m + 1.0;
            dx = (double)d * -40.0, dy = 20.0 - (double)d * 20.0;
        } else if (d >= -1 && d < 0) {
            float t = (float)((double)d + 1.0);
            double m = (double)t * 0.5;
            scale = (float)(m + 1.0);
            a = m + 0.5;
            dx = 40.0 - (double)t * 40.0, dy = (double)t * 20.0;
        } else if (d >= -1.5f && d < -1) {
            float t = (float)(((double)d + 1.5) * 2.0);
            scale = (float)(((double)t + 1.0) * 0.5);
            a = (double)t * 0.19999998807907104 + 0.30000001192092896;
            double m = (double)t * 10.0;
            dx = m + 30.0, dy = m - 10.0;
        } else
            continue;
        float x = (float)((double)c[0] + (float)dx), y = (float)(dy + c[1]);
        int sprite = k_key[keys[i] & 3];
        if (d == 0) {   /* the asked key blinks (0x45da70: hidden while the flag is on, else at 0.7) */
            h->blink = (float)((double)h->blink - h->dt);
            if (!(h->blink > 0)) {
                h->blink = (float)((double)h->blink + 0.20000000298023224);
                h->blink_on = !h->blink_on;
            }
            if (!h->blink_on) {
                float s = (float)((double)scale * 0.699999988079071);
                sprite2d(h, x, y, sprite, s, s, 0xfe808080u, 0x107);
            }
        } else {
            uint32_t al = (uint32_t)fistp((float)(a * 255.0));
            sprite2d(h, x, y, sprite, scale, scale, (al << 24) + 0x808080u, 0x107);
        }
    }
}

void wandhud_world(const WandHud *h, const WhVert *v, const float eye[3], const float r[3], const float u[3],
                   const float f[3], float out[3])
{
    double d = v->d, td = (double)h->tanh * d;
    for (int i = 0; i < 3; i++) out[i] = (float)((double)f[i] * d + eye[i]);
    double a = (K_OVER - (double)v->x * K_X) * td;
    for (int i = 0; i < 3; i++) out[i] = (float)((double)r[i] * a + out[i]);
    double b = (K_OVER - (double)v->y * K_Y) * h->aspect * td;
    for (int i = 0; i < 3; i++) out[i] = (float)((double)u[i] * b + out[i]);
}
