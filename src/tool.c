/* tool.c - the tools the player holds (ROADMAP Phase 5, docs/TOOLS.md): the fade and the shown state of the three
 * controllers her slot 4 0x451a60 runs (0x48a2f0, 0x48aa70, 0x489880), her switch between the tools (0x47dc90) and
 * tool 1's use, the dream plant (0x483a50). The placement at her hand and the plant itself are done by the caller
 * (src/view.c, src/plant.c), as are the particles of kinds 0 and 1 and of kind 2's throw (src/particle.c); kind 2's
 * throw itself (+0xcb8+0x28, the seeds between the box and her bag) is tool_throw. Tool 4's controller +0xc78
 * (0x48b450), which has no object, is src/flutter.c. Tool 2's use, the StrawberryBox (0x483180), is tool_box; tool 3's (0x454fb0) is src/wand.c; tool 4's, the butterfly
 * (0x47fd30), is tool_ride. The box and the butterfly themselves are the caller's (src/view.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "tool.h"

#include <stdio.h>
#include <string.h>

void tools_init(Tools *t)
{
    for (int k = 0; k < TOOL_NCTL; k++) t->ctl[k].obj = -1, t->ctl[k].on = 0;
    t->extra = -1;
    memset(&t->thr, 0, sizeof t->thr);   /* 0x489820 clears +0x24, +0x28, +0x2c, +0x34 */
}

void tools_set(Tools *t, uint32_t kind, int32_t slot)
{
    switch (kind) {
    case 0:   /* 0x48a2c0: the rest 0 */
        t->ctl[0].obj = slot, t->ctl[0].on = 0;
        t->ctl[0].fx_t = 0, t->ctl[0].fx_i = 0;
        memset(t->ctl[0].fx_last, 0, sizeof t->ctl[0].fx_last);
        break;
    case 1: t->ctl[1].obj = slot, t->ctl[1].on = 0; break;   /* 0x48aa40 clears +0xc only */
    case 2: t->ctl[2].obj = slot; break;                     /* 0x489840 */
    case 3: t->extra = slot; break;                          /* 0x489860 */
    }
}

int tool_pick(int k)
{
    static const int pick[TOOL_NCTL] = { 1, 3, 2 };
    return k >= 0 && k < TOOL_NCTL ? pick[k] : -1;
}

int tool_anim_holds(int32_t anim)
{
    return anim != 0x405 && (anim <= 0x40a || anim > 0x40f);
}

int tool_step(Tools *t, int k, float *clear, int shown, int water, float dt)
{
    ToolCtl *c = &t->ctl[k];
    if (c->obj < 0 || (k == 2 && t->extra < 0)) return 0;
    int r = 0, fading = 0;
    if (!c->on) {
        if (*clear < 1.0f) {   /* 0x48a320: +0x78 < 1 */
            *clear = dt * 5.0f + *clear;   /* 0x4bbdd4 */
            if (*clear > 0.95f) {          /* 0x4bc3d4 */
                *clear = 1.0f;
                r |= TOOL_DETACH;
            } else
                fading = 1;
        }
        if (shown) {   /* 0x48a381 */
            c->on = 1;
            *clear = 0.95f;
            fading = 1;
            if (k < 2) r |= TOOL_SHOWN;
        }
    } else {   /* 0x48a398 */
        *clear = *clear - dt * 3.0f;   /* 0x4bb288 */
        if (*clear < 0.0f) *clear = 0.0f;
        if (!shown) c->on = 0;   /* 0x48a42a */
        else if (k < 2) {   /* 0x48a3dc, 0x48ab51 */
            static const float step[4] = { 0.025f, 0.035f, 0.03f, 0.35f };   /* 0x4d21d4, the count [0x4d21e4] */
            float left = c->fx_t - dt;
            c->fx_t = left;
            if (left <= 0) {
                if (k == 1) c->fx_t = left + 0.035f;       /* 0x4befcc */
                else if (water) c->fx_t = left + 0.05f;    /* 0x4bbd98 */
                else {
                    c->fx_t = left + step[c->fx_i];
                    if (++c->fx_i >= 4) c->fx_i = 0;
                }
                r |= TOOL_FX;
            }
        }
        fading = 1;
    }
    if (fading || k == 2) r |= TOOL_PLACE;   /* 0x489880 always goes on to 0x489eff */
    return r;
}

void tool_throw_start(Tools *t, const float a[3], int back)
{
    ToolThrow *h = &t->thr;
    memcpy(h->a, a, sizeof h->a);   /* 0x48a210 */
    h->on = 1, h->back = (uint8_t)(back != 0);   /* 0x48a0d0: +0x2c, +0x30 = 0; +0x34 goes on */
    h->t = 0, h->ta = 0;
}

int tool_throw(Tools *t, float dt)
{
    ToolThrow *h = &t->thr;
    if (!h->on) return 0;   /* 0x489952 */
    int r = 0;
    float x = dt + h->t;
    h->t = x;
    if (x > 5.5f) h->on = 0;                    /* 0x4befb8 */
    if (!(x < 1.0f) && h->back) h->on = 0;      /* 0x48997b */
    if (x > 0.97f && x <= 4.37f && !h->back) r |= THR_SEEDS;   /* 0x4befb4, 0x4befb0 */
    if (x > 4.37f) r |= THR_HIDE;              /* 0x4899c2 */
    /* 0x4899da: 0x4befac, 0x4bbdc0, 0x4befa8, 0x4befa4, 0x4bb288, 0x4befa0 */
    if ((!(x < 1.57f) && x <= 2.0f) || (!(x < 2.44f) && x <= 2.75f) || (!(x < 3.0f) && x <= 3.4f)) {
        float left = h->ta - dt;
        h->ta = left;
        if (left <= 0) {
            h->ta = left + 0.08f;   /* 0x4bb24c */
            r |= THR_GLINT;
        }
    }
    /* 0x489b1e: 0x4bb288, 0x4bd3c4, 0x4bbd50 */
    if ((!(x < 3.0f) && x <= 4.5f) || x <= 0.5f) {
        float left = h->tb - dt;
        h->tb = left;
        if (left <= 0) {
            h->tb = left + 0.2f;   /* 0x4bbde4 */
            if (!(x < 3.0f)) r |= THR_RING;
            r |= THR_SPARK;
        }
    }
    return r;
}

int tool_switch(Player *p, const ToolIn *in)
{
    if (in->level == 3 || in->level == 8) {   /* 0x47de6d */
        p->tool = 3;
        return 0;
    }
    /* 0x47dcb4: a ride +0xbfc (tool 4), the catch mode +0xd18 (0x47dcdf) and tool 3's state +0xcf0 (0x47dcf4) block
     * it; +0x800 is not modelled (0) */
    int n = 0;
    for (int k = 1; k <= 4; k++) n += p->owned[k] != 0;   /* 0x47de80 */
    if (p->ride || p->catch_on || !(p->use_t <= 0) || !(p->box_t <= 0) || (p->tool == 3 && p->wand_state) || in->level == 14 ||
        in->hud_busy || n < 2) return 1;
    static const int order[4] = { 1, 3, 2, 4 };
    int i = 0;
    for (int k = 0; k < 4; k++)
        if (order[k] == p->tool) {
            i = k;
            break;
        }
    if (in->prev) {   /* 0x484210(10) */
        p->idle = 0;
        do i = i - 1 < 0 ? 3 : i - 1;
        while (!p->owned[order[i]]);
        p->be1 = 0;
        p->tool = order[i];
    } else if (in->next) {   /* 0x484210(9) */
        p->idle = 0;
        do i = i + 1 > 3 ? 0 : i + 1;
        while (!p->owned[order[i]]);
        p->be1 = 1;
        p->tool = order[i];
    }
    return 1;
}

void tool_use(Player *p, const ToolHost *h, const ToolIn *in, float dt)
{
    int garden = in->level == 14;
    if (!p->owned[1] && !garden) return;   /* 0x483a78 */
    /* 0x483a95: +0x3d0 and +0x800 are not modelled (0); +0x780 is the half turn, +0xd18 the catch mode (0x483b25) */
    int ok = p->land <= 0 && p->use_t <= 0 && p->tool == 1 && p->on_ground && (p->gauge >= 0.25f || garden) &&
             !(p->half_turn > 0) && !p->catch_on;
    if (ok && p->tool == 1 && p->use_t <= 0 && p->gauge >= 0.25f) {   /* 0x483b7a: at her feet, 150 back, 150 on */
        static const float off[3] = { 0, -150.0f, 150.0f };
        float at[3], dir[3], pr[3];   /* 0x483940 writes these in place, room or not */
        memcpy(at, p->plant_at, sizeof at);
        memcpy(dir, p->plant_dir, sizeof dir);
        ok = 0;
        for (int k = 0; k < 3 && !ok; k++) {
            for (int r = 0; r < 3; r++) pr[r] = (float)((double)off[k] * p->walk_dir[r] + p->pos[r]);
            ok = h->probe(h->ctx, pr, at, dir);
        }
        /* 0x483c4f: the last try's answers, whatever it said */
        memcpy(p->plant_at, at, sizeof at);
        memcpy(p->plant_dir, dir, sizeof dir);
        memcpy(p->plant_probe, pr, sizeof pr);
    }
    if (in->use) {
        if (ok) {
            if (h->have_plant(h->ctx) || garden) {   /* 0x483cd5 */
                p->use_t = (float)h->use_len(h->ctx);
                p->gauge = (float)((double)p->gauge - 0.25f);
                h->post(h->ctx, 29);
                if (p->use_t > p->land) p->land = p->use_t;   /* 0x4541d0(+0xbb0, 0) */
                h->sound(h->ctx, 0x1b);
            }
        } else if (p->tool == 1 && p->use_t <= 0 && p->land <= 0)   /* 0x483d1f */
            h->sound(h->ctx, p->gauge < 0.25f ? 0x65 : 0x66);
    }
    if (p->use_t > 0 && p->tool == 1) {   /* 0x483d7d */
        double at = h->use_len(h->ctx) - 0.30000001192092896;   /* 0x4bc314 */
        int above = at < p->use_t;
        double now = (double)p->use_t - dt;
        p->use_t = (float)now;
        if (now <= at && above) {   /* 0.3 s into the use */
            const float *P = p->plant_at, *N = p->plant_dir;
            float a[3] = { (float)((double)P[0] + (float)(-(double)N[2] * 100.0f)), (float)((double)P[1] + 2.0f),
                           (float)((double)N[0] * 100.0f + P[2]) };
            float b[3] = { -N[0], -N[1], -N[2] };
            if (h->have_plant(h->ctx)) h->plant(h->ctx, a, b, p->plant_probe, p->reverse);
            if (h->ctl0_t) *h->ctl0_t = 0;   /* 0x483f32: kind 0's timer, so its drops start at once */
        }
        h->post(h->ctx, 29);
    }
}

void tool_box(Player *p, const ToolHost *h, const ToolIn *in, float dt)
{
    /* 0x483188: +0x800 is not modelled (0); the catch mode +0xd18 blocks the use (0x48321c) */
    int idle = p->land <= 0 && p->box_t <= 0;
    int ok = in->use && p->tool == 2 && p->gauge >= 0.25f && idle && p->on_ground && !(p->half_turn > 0) &&
             p->land <= 0 && !p->catch_on;
    if (p->tool == 2 && in->use && p->gauge < 0.25f && idle) {   /* 0x48327b */
        h->sound(h->ctx, 0x65);
        /* 0x4832f9: the seeds from the box back to her bag (+0xcb8: 0x48a210, 0x48a0d0(1)), then the box's slot 2 */
        if (h->box_have(h->ctx) && h->box_out(h->ctx)) {
            if (h->tools) {
                float a[3];
                h->box_at(h->ctx, a);
                tool_throw_start(h->tools, a, 1);
            }
            h->box_take(h->ctx);
        }
    }
    if (ok) {
        if (!h->box_room(h->ctx))
            h->sound(h->ctx, 0x66);   /* 0x483441 */
        else {   /* 0x483455 */
            p->gauge = (float)((double)p->gauge - 0.25f);
            p->box_t = 5.0f;
            p->use_t = 0;
            h->post(h->ctx, 32);
            float len = (float)h->box_len(h->ctx);
            if (len > p->land) p->land = len;   /* 0x4541d0(len, 0) */
            /* 0x4834a5: the seeds fly from the box where it is to her bag (0x48a210, 0x48a0d0(0)), and the box's
             * behaviour +0x98 restarts (+4 = 0) */
            if (h->tools && h->box_have(h->ctx)) {
                float a[3];
                h->box_at(h->ctx, a);
                tool_throw_start(h->tools, a, 0);
            }
        }
    }
    if (!(p->box_t > 0)) return;   /* 0x4834d7 */
    p->box_t = (float)((double)p->box_t - dt);   /* not while +0x800 */
    if (p->box_t > 0) {
        if (!(p->box_t < 2.0f))
            h->box_fade(h->ctx, dt);   /* 0x483812 */
        else {
            float a[3];
            h->box_grow(h->ctx, p->box_t, p->tool == 2, a);   /* 0x483538 */
            if (h->tools) memcpy(h->tools->thr.a, a, sizeof a);   /* 0x4836f9: 0x48a210 */
        }
    }
    if (h->tools && h->box_have(h->ctx)) h->box_at(h->ctx, h->tools->thr.b);   /* 0x48383f: 0x48a230 */
    if (p->box_t <= 0) {
        if (!h->box_have(h->ctx)) {
            fprintf(stderr, "Pas d'objet StrawberryBox pour le reve Strawberry dans ce level.\n");
            return;
        }
        h->box_end(h->ctx);
    }
}

/* the flight's +0xbfc, which the jumper reads through J+0 (0x44cb90, 0x44cc50, 0x44cf00) */
static void ride_set(Player *p, int32_t s)
{
    p->ride = s;
    p->jump.fly = s == 2;
}

void tool_ride(Player *p, const RideHost *h, const ToolIn *in, float dt)
{
    if (p->tool == 4) {   /* 0x47fd36: +0x800 is not modelled (0) */
        if (p->on_ground) p->ride_ok = 1;   /* slot 41 (0xa4): +0x26c */
        int enough = (double)p->gauge * 6.0f > 1.0f;   /* 0x47fd64 */
        if (in->use && !enough && !p->ride) h->sound(h->ctx, 0x65);
        /* 0x47fdb1: not in the catch mode +0xd18 (0x47fddc); +0x780 is the half turn */
        if (in->use && !p->ride && enough && !p->catch_on && p->ride_ok && !(p->half_turn > 0) && !(p->land > 0)) {
            p->ride_ok = 0;
            h->post(h->ctx, 33);
            float l = (float)h->len(h->ctx, 33);
            p->land = p->jump_hold = p->ride_t = l;
            ride_set(p, 1);
            /* 0x47fe6d: the particles 0x49ba20(her +0xc, 100, 250, 1), not ported */
            h->sound(h->ctx, 2);
        }
        if (h->have(h->ctx)) h->tex(h->ctx);   /* 0x47fe84, when it has texture entries */
    }
    switch (p->ride) {
    case 1:   /* 0x4800e0 */
        h->post(h->ctx, 33);
        p->ride_t = (float)((double)p->ride_t - dt);
        if (p->ride_t > 0) return;
        if (!h->have(h->ctx)) {
            fprintf(stderr, "No Butterfly set for the dream...\n");
            ride_set(p, 0);
            return;
        }
        p->ride_t = (float)((double)p->gauge * 6.0f);
        ride_set(p, 2);
        p->ride_last = 0;
        player_jump_reset(p);   /* 0x44cb40 */
        player_jump_fly(p);     /* 0x44d080 */
        h->mount(h->ctx);
        h->post(h->ctx, 46);
        h->sound(h->ctx, 1);
        return;
    case 2: {   /* 0x47ff34 */
        h->post(h->ctx, 46);
        float lim = (float)(h->len(h->ctx, 34) * 0.25f);
        int above = p->ride_t > lim;
        p->ride_t = p->ride_last ? (float)((double)p->ride_t - dt) : (float)((double)p->gauge * 6.0f);
        if (in->use && above && !p->ride_last) p->ride_t = lim;   /* the use ends the flight */
        if (!in->vm8 && !(p->land > 0))   /* 0x47ffce */
            p->gauge = (float)((double)p->gauge - (double)dt * 0.1666666716337204);
        if (above && !(p->ride_t > lim) && !p->ride_last) p->ride_last = 1;   /* 0x480010 */
        if (p->ride_t > 0) return;
        ride_set(p, 3);   /* 0x48004d */
        /* the particles 0x49ba20(her +0xc, 100, 250, 0), not ported */
        h->post(h->ctx, 34);
        float l = (float)h->len(h->ctx, 34);
        p->land = p->ride_t = p->jump_hold = l;
        h->leave(h->ctx);
        h->sound_stop(h->ctx, 1);
        h->sound(h->ctx, 3);
        return;
    }
    case 3:   /* 0x47fed1 */
        h->post(h->ctx, 34);
        p->ride_t = (float)((double)p->ride_t - dt);
        if (p->ride_t > 0) return;
        h->gone(h->ctx);
        p->jump_hold = 0;
        player_jump_reset(p);    /* 0x44cb40 */
        player_jump_drop(p, 0);  /* 0x44d030(0) */
        ride_set(p, 0);
        return;
    }
}
