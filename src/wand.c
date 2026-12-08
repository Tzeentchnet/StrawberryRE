/* wand.c - tool 3, the dream wand (ROADMAP Phase 5, docs/TOOLS.md §9): the table of dream convertible objects
 * 0x534d48 (0x455b20, its tick 0x455ed0, the conversion 0x455de0) and tool 3's use 0x454fb0 with its four-key
 * sequence. Not ported: what the HUD draws of it (0x48c340 .. 0x48d5d0, camera-facing sprites of the table 0x4cdc98),
 * the glows and sparks (the particle pool 0x5cd0cc), her blender's layer during a direct use (0x4423c0), and what an
 * NPC (slot 63) or a type 326 does once converted.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "wand.h"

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
    e->simple = (uint8_t)(simple != 0);   /* 0x456100 */
    /* 0x48dfc0(obj, a, simple): the glow's state; +0xcc (fading) 0 */
    return l->n++;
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
    /* 0x48f6d0: the burst of sparks at the object (+100 up for a = 2), and a second one for a simple object; not
     * ported */
    if (e->other >= 0) {   /* 0x455df5 */
        h->appear(h->ctx, e->other);
        e->grow = 2.0f;
    }
    switch (h->kind(h->ctx, e->obj)) {
    case WAND_NPC:   /* 0x455e5e: slot 63 */
        h->npc_convert(h->ctx, e->obj);
        h->sound(h->ctx, 0x58);
        break;
    case WAND_T326:   /* 0x455e8c: 0x4608c0 (+0x178 = 4, +0x17c = 0.5; its tick is not ported), +8 bit 0x40 */
        h->gone(h->ctx, e->obj);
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

/* 0x48e080, the entry's sub-object: of it only the fade of a converted object (the glow is not ported). The early
 * return at its top (not her target, no glow, not fading) leaves a converted one to the rest */
static void sub_tick(WandList *l, const WandHost *h, WandObj *e, const Player *p, float dt)
{
    (void)l;
    if (!e->fading || wand_frozen(p)) return;   /* 0x48e0f4 */
    if (e->fade_wait > 0) e->fade_wait = (float)((double)e->fade_wait - dt);   /* 0x48e266 */
    if (e->fade_wait > 0) return;
    float *c = h->clear(h->ctx, e->obj);
    if (!c) return;
    *c = (float)((double)dt * 4.0f + *c);   /* 0x48e29e */
    if (!(*c < 1.0f)) {
        h->detach(h->ctx, e->obj);
        e->fading = 0;
    }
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
        /* 0x455ff1: an object attached, with a, or not faded out, and posed within the last 5 frames */
        float *c = h->clear(h->ctx, e->obj);
        if (!h->attached(h->ctx, e->obj) && e->a == 0 && !(c && *c < 1.0f)) continue;
        if (!h->posed(h->ctx, e->obj)) continue;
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
    double dx = (double)b[0] - a[0], dy = (double)b[1] - a[1], dz = (double)b[2] - a[2];
    e->flight = (float)(sqrt((dz * dz + dy * dy) + dx * dx) * 0.0012499999720603228);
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

void tool_wand(Player *p, WandList *l, const WandHost *h, const WandIn *in, float dt)
{
    wand_tick(l, h, p, dt);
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
        if (!(p->wand_t > 0)) h->blend(h->ctx, 0.2f);   /* 0x4552a2; while > 0 a layer of anim 1016 (not ported) */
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
