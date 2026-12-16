/* wand.c - tool 3, the dream wand (ROADMAP Phase 5, docs/TOOLS.md §9): the table of dream convertible objects
 * 0x534d48 (0x455b20, its tick 0x455ed0, the conversion 0x455de0) and tool 3's use 0x454fb0 with its four-key
 * sequence, with the glows behind the objects (0x48e080) and, through the particle pool (src/particle.c), the spark and
 * the conversion's bursts. The HUD it draws is src/wandhud.c. What a converted NPC (slot 63, wh_npc_convert) or type
 * 326 (t326_tick) does next is src/view.c's.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "wand.h"

#include "hud.h"

#include <limits.h>
#include <math.h>
#include <string.h>

void wand_reset(WandList *l)
{
    l->n = 0;
}

int wand_add(WandList *l, const WandHost *h, int32_t obj, int32_t a, int32_t other, int simple,
             const float other_scale[3])
{
    if (l->n >= WAND_MAX) return -1;   /* 0x455c48: "Too many DreamConvertibleObject" */
    WandObj *e = &l->e[l->n];
    memset(e, 0, sizeof *e);
    e->obj = obj;
    e->other = other;
    if (other >= 0) h->detach(h->ctx, other);
    e->a = a;
    e->flight = -1.0f;   /* 0x455b7b */
    if (other >= 0) {   /* 0x455bb6: its scale kept, then 0.01 until it grows */
        memcpy(e->scale, other_scale, sizeof e->scale);
        const float s[3] = { 0.01f, 0.01f, 0.01f };
        h->scale(h->ctx, other, s);
    }
    wand_glow_init(e, h->rand(h->ctx), simple);   /* 0x456100's answer */
    e->posed_at = INT32_MIN / 2;
    return l->n++;
}

void wand_glow_init(WandObj *e, int32_t r, int simple)
{
    e->simple = (uint8_t)(simple != 0);
    e->phase = (float)((double)r / 32767.0 * 512.0f);   /* 0x41fff0 x 512 */
    e->clk1 = e->clk2 = 0;
    e->pulse = 0.1f;
    e->glow = e->forced = 0;
    e->forced_on = e->fading = 0;
    e->height = 30.0f;
    e->base = 150.0f;
    e->timer = 0;
}

int wand_find(const WandList *l, int32_t obj)
{
    for (int i = 0; i < l->n; i++)
        if (l->e[i].obj == obj) return i;
    return -1;
}

int wand_frozen(const Player *p)
{
    return p->tool == 3 && p->wand_state >= 3 && p->wand_state <= 7;
}

int32_t wand_target(const Player *p, const WandList *l)
{
    return p->wand_near >= 0 && p->wand_near < l->n ? l->e[p->wand_near].obj : -1;
}

void wand_convert(WandList *l, const WandHost *h, int i)
{
    if (i < 0 || i >= l->n) return;
    WandObj *e = &l->e[i];
    /* 0x48f6d0: the burst at the object (+100 up for a = 2), and for a simple one a second 0.4 s later */
    float at[3];
    if (h->part && h->pos(h->ctx, e->obj, at)) part_convert(h->part, at, e->a, e->simple);
    if (e->other >= 0) {   /* 0x455df5 */
        h->appear(h->ctx, e->other);
        e->grow = 2.0f;
    }
    switch (h->kind(h->ctx, e->obj)) {
    case WAND_NPC:   /* 0x455e5e: slot 63 */
        h->npc_convert(h->ctx, e->obj);
        h->sound(h->ctx, 0x58);
        break;
    case WAND_T326:   /* 0x455e8c: 0x4608c0 (+0x178 = 4, +0x17c = 0.5: its fade and its way back), +8 bit 0x40 */
        h->t326(h->ctx, e->obj);
        h->sound(h->ctx, 0x59);
        break;
    case WAND_PLAIN:   /* 0x455ea6: 0x48e690(simple), +8 bit 0x40 */
        e->fading = 1;
        e->fade_wait = e->simple ? 0.0f : 0.6f;
        h->gone(h->ctx, e->obj);
        h->sound(h->ctx, 0x59);
        break;
    default:
        break;
    }
}

/* a clock that wraps: fld dt, fadd, fcom, fst, then less the wrap past it; the x87 at 24 bits rounds each fadd, fsub
 * and fmul to a float, as float arithmetic here does */
static float wrap(float v, float at)
{
    return v > at ? v - at : v;
}

/* 0x48e080, the entry's sub-object: the glow behind the object while she is near, and the fade once converted. Not
 * while she has no target there, it is dark (+0xac, +0xb0 <= 0) and it is not fading; not in states 3..7 */
static void sub_tick(WandList *l, const WandHost *h, WandObj *e, const Player *p, float dt)
{
    int near = p->wand_near >= 0 && p->wand_near < l->n && l->e[p->wand_near].obj == e->obj;   /* +0xbe8 */
    wand_glow_tick(e, h, near, wand_frozen(p), dt);
}

void wand_glow_tick(WandObj *e, const WandHost *h, int near, int frozen, float dt)
{
    if (!near && !(e->glow > 0) && !(e->forced > 0) && !e->fading) return;
    if (frozen) return;   /* 0x48e0f4 */
    e->clk1 = wrap(dt + e->clk1, 1.0f);
    e->clk2 = wrap(dt * 0.5f + e->clk2, 1.0f);
    float c[3] = { 0, 0, 0 };
    if (!h->pos(h->ctx, e->obj, c)) return;
    c[1] = e->height + c[1];
    float eye[3];
    if (h->eye && h->eye(h->ctx, eye)) {   /* 50 back from the object, away from the eye (each x87 step a float) */
        float dx = eye[0] - c[0], dy = eye[1] - c[1], dz = eye[2] - c[2];
        float l2 = sqrtf((dz * dz + dy * dy) + dx * dx);
        if (l2 > 0) {
            float k = 1.0f / l2;
            dx *= k, dy *= k, dz *= k;
        }
        c[0] = c[0] - dx * 50.0f;
        c[1] = c[1] - dy * 50.0f;
        c[2] = c[2] - dz * 50.0f;
    }
    float tp = 0.1f, sp = 80.0f, ti = 0;   /* 0x48e1e7: dim; near (or the timer's frame) bright */
    if (near) tp = 0.4f, sp = 160.0f, ti = 0.6f;
    else if (!(e->timer < 0)) {
        e->timer = (float)((double)e->timer - dt);
        tp = 0.4f, sp = 160.0f, ti = 0.6f;
    }
    if (e->fading) {   /* 0x48e25c: the fade */
        if (e->fade_wait > 0) e->fade_wait = (float)((double)e->fade_wait - dt);
        if (!(e->fade_wait > 0)) {
            float *cl = h->clear(h->ctx, e->obj);
            if (cl) {
                *cl = dt * 4.0f + *cl;   /* 0x48e29e */
                if (!(*cl < 1.0f)) {
                    h->detach(h->ctx, e->obj);
                    e->fading = 0;
                }
            }
        }
    }
    e->phase = wrap(dt * sp + e->phase, 512.0f);
    int32_t turn = (int32_t)lrintf(e->phase);
    if (tp > e->pulse) {   /* toward tp at 2 a second */
        e->pulse = dt + dt + e->pulse;
        if (e->pulse > tp) e->pulse = tp;
    } else if (tp < e->pulse) {
        e->pulse = e->pulse - (dt + dt);
        if (e->pulse < tp) e->pulse = tp;
    }
    if (e->forced_on) ti = e->forced;
    if (e->glow < ti) {   /* toward ti at 3 a second */
        e->glow = dt * 3.0f + e->glow;
        if (e->glow > ti) e->glow = ti;
    }
    if (e->glow > ti) {
        e->glow = e->glow - dt * 3.0f;
        if (e->glow < ti) e->glow = ti;
    }
    if (!h->glow) return;
    const float *sn = hud_sin_table();
    Particle q;
    memset(&q, 0, sizeof q);
    memcpy(q.pos, c, sizeof c);
    /* two rings added (images 44, 45), turning both ways, their sides pulsing */
    uint8_t li = (uint8_t)lrintf((float)((double)e->glow * 128.0f));
    q.kind = 5, q.uv = 0;
    q.rgba[0] = q.rgba[1] = q.rgba[2] = li, q.rgba[3] = 0xff;
    q.img = 44, q.ang = turn;
    q.size = (float)(((double)sn[lrintf((float)((double)e->clk1 * 512.0f)) & 0x1ff] * e->pulse + 1.0f) * e->base);
    h->glow(h->ctx, &q);
    q.ang = -turn, q.img = 45;
    q.size = (float)(((double)sn[lrintf((float)((double)e->clk2 * 512.0f)) & 0x1ff] * e->pulse + 1.0f) * e->base);
    h->glow(h->ctx, &q);
    /* a disc blended (image 46), 195 */
    q.rgba[0] = q.rgba[1] = q.rgba[2] = 0x80, q.rgba[3] = (uint8_t)lrintf((float)((double)e->glow * 255.0f));
    q.kind = 4, q.img = 46, q.size = 195, q.ang = 0;
    h->glow(h->ctx, &q);
    if (!e->simple) return;
    /* a simple one's sign 140 above (image 112, 100, uvs 2), rocking with the game clock */
    double v = (double)e->glow * 1.6666666269302368;
    if (!(v > 0)) return;
    q.rgba[3] = (uint8_t)lrintf((float)(v * 255.0f));
    q.pos[1] = (float)((double)q.pos[1] + 140.0f);
    q.img = 112, q.size = 100, q.uv = 2;
    q.ang = (int32_t)lrintf((float)((double)sn[lrintf((float)((double)h->clock * 512.0f)) & 0x1ff] * 48.917198181152344));
    h->glow(h->ctx, &q);
}

/* 0x455ed0, from 0x455c80 at the top of 0x454fb0: every entry, every frame */
static void wand_tick(WandList *l, const WandHost *h, const Player *p, float dt)
{
    for (int i = 0; i < l->n; i++) {
        WandObj *e = &l->e[i];
        if (e->grow > 0) {   /* 0x455f2b: the replacement grows */
            float g = (float)((double)e->grow - dt);
            e->grow = g;
            if (!(g > 0)) {
                e->grow = 0;
                h->scale(h->ctx, e->other, e->scale);
                h->grown(h->ctx, e->other);
            } else {
                double a = 1.0 - (double)g * 0.5f;
                double s = sin(a * 12.5600004196167) * 0.20000000298023224 + a;
                float sc[3];
                for (int k = 0; k < 3; k++) sc[k] = (float)(s * e->scale[k]);
                h->scale(h->ctx, e->other, sc);
            }
        }
        /* 0x455ff1: an object attached, with a, or not faded out, and posed within the last 200 frames (0x455ede:
         * the frame count less 200, or less 5 in the game's first 200 frames, which are past before any level) */
        if (h->posed(h->ctx, e->obj)) e->posed_at = h->frame;
        float *c = h->clear(h->ctx, e->obj);
        if (!h->attached(h->ctx, e->obj) && e->a == 0 && !(c && *c < 1.0f)) continue;
        if (e->posed_at < h->frame - 200) continue;
        sub_tick(l, h, e, p, dt);
        if (e->flight > 0) {   /* 0x456025: the spark arrives */
            float f = (float)((double)e->flight - dt);
            e->flight = f;
            if (!(f > 0)) wand_convert(l, h, i);
        }
    }
}

/* 0x455c90(her feet): the nearest entry within 600 whose object is attached and not faded out and that has not had
 * its spark; none while the table's header +0xbe4 is set (it never is) */
static int wand_near(const WandList *l, const WandHost *h, const float pos[3])
{
    double best = 99999997952.0;
    int k = -1;
    for (int i = 0; i < l->n; i++) {
        const WandObj *e = &l->e[i];
        if (!h->attached(h->ctx, e->obj)) continue;
        float *c = h->clear(h->ctx, e->obj);
        if (!c || !(*c < 1.0f) || e->done) continue;
        float q[3];
        if (!h->pos(h->ctx, e->obj, q)) continue;
        double dx = (double)pos[0] - q[0], dy = (double)pos[1] - q[1], dz = (double)pos[2] - q[2];
        float d = (float)(dz * dz + dy * dy + dx * dx);
        if (d < best && d < 360000.0f) best = d, k = i;
    }
    return k;
}

/* 0x455d60: the spark from the wand's tip to the entry's object; the conversion when it arrives, its length the
 * distance x 0.00125 (0x48e6c0) */
static void wand_spark(WandList *l, const WandHost *h, Player *p, int i)
{
    if (i >= 0) p->wand_near = i;   /* 0x455d6e: +0xbe8 */
    if (p->wand_near < 0 || p->wand_near >= l->n) return;
    WandObj *e = &l->e[p->wand_near];
    float a[3], b[3];
    if (!h->tip(h->ctx, a) || !h->pos(h->ctx, e->obj, b)) return;
    if (h->part)   /* 0x48e6c0: a timer of list T, its life the flight */
        e->flight = part_spark(h->part, a, e->obj, b);
    else {
        double dx = (double)b[0] - a[0], dy = (double)b[1] - a[1], dz = (double)b[2] - a[2];
        e->flight = (float)(sqrt((dz * dz + dy * dy) + dx * dx) * 0.0012499999720603228);
    }
    e->done = 1;
}

/* 0x455a70 */
static double ease(float u)
{
    if (u <= 0.5f) return (double)u * u * 2.0;
    double v = 1.0 - u;
    return 1.0 - v * v * 2.0;
}

/* the zooms of states 1, 4, 6 and 8: 0x40bf80(0, (ease * 0.3 + 0.7) x the fov at the use) once t < 0.5 */
static float zoom(Player *p, const WandHost *h, double t, int out)
{
    if (!(t < 0.5)) return -1;
    double u = t + t;   /* states 1 and 6 store it as a float first, 4 and 8 take 1 - u on the FPU */
    if (u < 0) u = 0;
    float e = out ? (float)(1.0 - u) : (float)u;
    float f = (float)((ease(e) * 0.30000001192092896 + 0.699999988079071) * p->wand_fov);
    h->set_fov(h->ctx, f);
    return f;   /* states 4 and 6 hand it to the HUD too (0x48c4a0) */
}

void tool_wand(Player *p, WandList *l, const WandHost *h, const WandIn *in, float dt, float gdt)
{
    wand_tick(l, h, p, gdt);
    if (p->tool != 3) {   /* 0x454fdc */
        p->wand_near = -1;
        return;
    }
    WandHud *hud = h->hud;
    if (hud) {   /* 0x48c4a0(-1): the HUD's camera (the selected holder's fov) and the outfit's pictures */
        wandhud_clear(hud);
        wandhud_begin(hud, h->fov(h->ctx), in->outfit);
    }
    double t = (double)p->wand_t - dt;   /* each state's countdown, kept on the FPU before its store */
    switch (p->wand_state) {
    case 0: {   /* 0x455011; +0x800 is taken as 0; the catch mode +0xd18 blocks the use (0x4550ac) */
        int near = wand_near(l, h, p->pos);
        p->wand_near = near;
        if (in->use && p->gauge < 0.25f && !(p->land > 0)) h->sound(h->ctx, 0x65);
        if (in->use && p->gauge >= 0.25f && !p->catch_on && !(p->land > 0)) {
            if (near < 0)
                h->sound(h->ctx, 0x66);
            else if (!l->e[near].simple) {   /* 0x4550e0: an NPC or a type 326: a spark, no sequence */
                if (!(p->wand_t > 0)) {
                    p->gauge = (float)((double)p->gauge - 0.25f);
                    p->wand_spark = near;
                    p->wand_t = (float)h->clip_len(h->ctx, 31);
                    h->sound(h->ctx, 0x57);
                }
            } else if (p->on_ground) {   /* 0x45512d: slot 41 (0x453640) */
                p->wand_conv = near;
                p->gauge = (float)((double)p->gauge - 0.25f);
                if (1e8f > p->land) p->land = 1e8f;   /* 0x4541d0(1e8, 0) */
                h->post(h->ctx, 35);
                p->wand_t = 0.8f;
                p->wand_state = 1;
                p->wand_fov = h->fov(h->ctx);
                h->sound(h->ctx, 0x5b);
                return;
            }
        }
        if (!(p->wand_t > 0)) return;   /* 0x4551b9: the direct use's clip */
        float old = p->wand_t;
        p->wand_t = (float)((double)p->wand_t - dt);
        if (old > 1.1f && !(p->wand_t > 1.1f)) {   /* 0x45520a */
            wand_spark(l, h, p, p->wand_spark);
            p->wand_spark = -1;
        }
        if (!(p->wand_t > 0))
            h->blend(h->ctx, 0.2f);   /* 0x4552a2 */
        else   /* 0x455235: the clip's length less what is left, on the FPU, stored as a float */
            h->layer(h->ctx, (float)(h->clip_len(h->ctx, 31) - (double)p->wand_t));
        return;
    }
    case 1:   /* 0x4552c3: zoom in */
        p->wand_t = (float)t;
        zoom(p, h, t, 0);
        if (!(p->wand_t > 0)) p->wand_t = 1, p->wand_state = 2;
        h->post(h->ctx, 36);
        return;
    case 2:   /* 0x455366: the HUD comes in */
        p->wand_t = (float)t;
        if (hud) wandhud_ring(hud, (float)(1.0 - (p->wand_t < 0 ? 0.0 : (double)p->wand_t)), 1, 0);
        if (!(p->wand_t > 0)) p->wand_state = 3, p->wand_t = 0.3f;
        h->post(h->ctx, 36);
        return;
    case 3:   /* 0x4553df: its flash */
        if (hud) wandhud_ring(hud, 1, 0, 0);
        p->wand_t = (float)t;
        if (p->wand_t > 0) {
            if (hud) wandhud_flash(hud, (float)(t * 3.3333332538604736));
            h->post(h->ctx, 36);
            return;
        }
        p->wand_t = 1;
        p->wand_state = 4;
        h->post(h->ctx, 37);
        h->sound(h->ctx, 0x5c);
        return;
    case 4: {   /* 0x455472: zoom out, then the keys */
        p->wand_t = (float)t;
        float s = t < 0 ? 0.0f : (float)t;   /* [esp+0x10] */
        float zf = zoom(p, h, t, 1);
        if (hud && zf >= 0) wandhud_begin(hud, zf, in->outfit);   /* 0x48c4a0(the zoom's fov) */
        if (!(p->wand_t > 0)) {
            p->wand_t = 12.0f;
            p->wand_state = 5;
            if (hud) wandhud_reset(hud);
            /* 0x48d5d0: the HUD's keys reset; the four keys from the outfit's set (+0xba4 + 1: 0x455a54) */
            static const int32_t A[4] = { 0, 1, 2, 3 }, B[4] = { 0, 1, 0, 1 }, C[4] = { 0, 1, 2, 0 };
            static const int32_t *const set[6] = { B, A, B, C, A, C };
            int o = in->outfit + 1;
            int32_t arr[4];
            memcpy(arr, o >= 0 && o <= 5 ? set[o] : A, sizeof arr);
            int n = 4, last = 3;
            for (int k = 0; k < 3; k++, n--, last--) {   /* 0x4555b3 */
                int r = (int)(h->rand(h->ctx) % n);
                p->wand_seq[k] = arr[r];
                arr[r] = arr[last];
            }
            p->wand_seq[3] = arr[0];
            p->wand_n = 0;
            p->wand_ok = 0;
        }
        if (hud) {
            wandhud_ring(hud, s, 0, 0);
            wandhud_spiral(hud, s);
            wandhud_backdrop(hud);
        }
        h->post(h->ctx, 38);
        return;
    }
    case 5: {   /* 0x45562c: the keys, 12 s (not while +0x800) */
        p->wand_t = (float)t;
        int k = -1;
        for (int i = 0; i < 4; i++)
            if (in->down[i]) k = i;
        if (k >= 0 && p->wand_seq[p->wand_n] == k) {
            p->wand_n++;
            h->sound(h->ctx, 0x5e);
        }
        if (p->wand_n < 4 && p->wand_t > 0) {
            if (hud) wandhud_keys(hud, p->wand_seq, p->wand_n);
            h->post(h->ctx, 38);
        } else {
            p->wand_ok = p->wand_t > 0;
            p->wand_t = 1;
            p->wand_state = 6;
            h->post(h->ctx, 39);
        }
        if (hud) {
            wandhud_spiral(hud, 0);
            wandhud_ring(hud, 0, 0, 1);
            wandhud_backdrop(hud);
        }
        return;
    }
    case 6: {   /* 0x455784: zoom in */
        p->wand_t = (float)t;
        float s = t < 0 ? 0.0f : (float)t;   /* [esp+0x10] */
        float zf = zoom(p, h, t, 0);
        if (hud && zf >= 0) wandhud_begin(hud, zf, in->outfit);   /* 0x48c4a0(the zoom's fov) */
        if (!(p->wand_t > 0)) {
            p->wand_t = 0.3f;
            p->wand_state = 7;
            h->post(h->ctx, 40);
            h->sound_stop(h->ctx, 0x5c);
            h->sound(h->ctx, 0x5d);
        } else
            h->post(h->ctx, 36);
        if (hud) {   /* the HUD goes back to the centre */
            float k = (float)(1.0 - s);
            wandhud_ring(hud, k, 0, 0);
            wandhud_spiral(hud, k);
            wandhud_backdrop(hud);
        }
        return;
    }
    case 7:   /* 0x4558a9: the flash */
        p->wand_t = (float)t;
        if (!(p->wand_t > 0)) p->wand_t = 0.6f, p->wand_state = 8;
        if (hud) {
            float a = (float)((double)p->wand_t * 3.3333332538604736);
            if (a < 0) a = 0;
            wandhud_ring(hud, 1, 0, 0);
            wandhud_flash(hud, (float)(1.0 - a));   /* -1 on its last frame (t = 0.6) */
        }
        return;
    case 8:   /* 0x45592f: zoom out, then the conversion */
        p->wand_t = (float)t;
        zoom(p, h, t, 1);
        if (!(p->wand_t > 0)) {
            p->wand_t = 0;
            p->wand_state = 0;
            p->land = 0;   /* 0x4541d0(0, 1) */
            if (p->wand_ok) {   /* her slot 38 (0x453820) is a getter: nothing */
                wand_convert(l, h, p->wand_conv);
                if (h->rand(h->ctx) % 3 == 0) h->sound(h->ctx, 0x70);
            }
        }
        if (hud && p->wand_state == 8) wandhud_ring(hud, (float)((double)p->wand_t * 1.6666666269302368), 1, 0);
        return;
    default:
        return;
    }
}
