/* tool.c - the tools the player holds (ROADMAP Phase 5, docs/TOOLS.md): the fade and the shown state of the three
 * controllers her slot 4 0x451a60 runs (0x48a2f0, 0x48aa70, 0x489880), her switch between the tools (0x47dc90) and
 * tool 1's use, the dream plant (0x483a50). The placement at her hand and the plant itself are done by the caller
 * (src/view.c, src/plant.c). Not ported: what the controllers do while she uses one (the particles 0x48ddc0, the seed
 * throw of +0xcb8+0x28, the sound 0x48b5a0), tool 4's controller +0xc78 (0x48b450), which has no object, and the
 * uses of tools 3 and 4 (0x454fb0, 0x47fd30). Tool 2's use, the StrawberryBox (0x483180), is tool_box; the box
 * itself is the caller's (src/view.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "tool.h"

#include <stdio.h>

void tools_init(Tools *t)
{
    for (int k = 0; k < TOOL_NCTL; k++) t->ctl[k].obj = -1, t->ctl[k].on = 0;
    t->extra = -1;
}

void tools_set(Tools *t, uint32_t kind, int32_t slot)
{
    switch (kind) {
    case 0: t->ctl[0].obj = slot, t->ctl[0].on = 0; break;   /* 0x48a2c0 also clears +0x1c */
    case 1: t->ctl[1].obj = slot, t->ctl[1].on = 0; break;   /* 0x48aa40 also clears +0xc */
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

int tool_step(Tools *t, int k, float *clear, int shown, float dt)
{
    ToolCtl *c = &t->ctl[k];
    if (c->obj < 0 || (k == 2 && t->extra < 0)) return 0;
    int r = 0, fading = 0;
    if (!c->on) {
        if (*clear < 1.0f) {   /* 0x48a320: +0x78 < 1 */
            *clear = (float)((double)dt * 5.0f + *clear);
            if (*clear > 0.95f) {
                *clear = 1.0f;
                r |= TOOL_DETACH;
            } else
                fading = 1;
        }
        if (shown) {   /* 0x48a381 */
            c->on = 1;
            *clear = 0.95f;
            fading = 1;
        }
    } else {   /* 0x48a398 */
        *clear = (float)((double)*clear - (double)dt * 3.0f);
        if (*clear < 0.0f) *clear = 0.0f;
        if (!shown) c->on = 0;   /* 0x48a42a: the use timer runs only while shown (not ported) */
        fading = 1;
    }
    if (fading || k == 2) r |= TOOL_PLACE;   /* 0x489880 always goes on to 0x489eff */
    return r;
}

int tool_switch(Player *p, const ToolIn *in)
{
    if (in->level == 3 || in->level == 8) {   /* 0x47de6d */
        p->tool = 3;
        return 0;
    }
    /* 0x47dcb4: +0xbfc (a vehicle), +0xd18 and +0x800 are not modelled (0); tool 3's state +0xcf0 blocks it
     * (0x47dcf4) */
    int n = 0;
    for (int k = 1; k <= 4; k++) n += p->owned[k] != 0;   /* 0x47de80 */
    if (!(p->use_t <= 0) || !(p->box_t <= 0) || (p->tool == 3 && p->wand_state) || in->level == 14 ||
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
    /* 0x483a95: +0x3d0, +0xd18 and +0x800 are not modelled (0); +0x780 is the half turn */
    int ok = p->land <= 0 && p->use_t <= 0 && p->tool == 1 && p->on_ground && (p->gauge >= 0.25f || garden) &&
             !(p->half_turn > 0);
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
            /* 0x483f32: the kind 0 controller's timer +0xc98 = 0 (its particles, not ported) */
        }
        h->post(h->ctx, 29);
    }
}

void tool_box(Player *p, const ToolHost *h, const ToolIn *in, float dt)
{
    /* 0x483188: +0xd18 and +0x800 are not modelled (0) */
    int idle = p->land <= 0 && p->box_t <= 0;
    int ok = in->use && p->tool == 2 && p->gauge >= 0.25f && idle && p->on_ground && !(p->half_turn > 0) &&
             p->land <= 0;
    if (p->tool == 2 && in->use && p->gauge < 0.25f && idle) {   /* 0x48327b */
        h->sound(h->ctx, 0x65);
        /* 0x4832f9: the seeds from the box to her bag (+0xcb8: 0x48a210, 0x48a0d0(1); not ported), then the box's
         * slot 2 */
        if (h->box_have(h->ctx) && h->box_out(h->ctx)) h->box_take(h->ctx);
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
            /* 0x4834a5: the seeds fly from the box to her bag (0x48a210, 0x48a0d0(0); not ported), and the box's
             * behaviour +0x98 restarts (+4 = 0) */
        }
    }
    if (!(p->box_t > 0)) return;   /* 0x4834d7 */
    p->box_t = (float)((double)p->box_t - dt);   /* not while +0x800 */
    if (p->box_t > 0) {
        if (!(p->box_t < 2.0f))
            h->box_fade(h->ctx, dt);   /* 0x483812 */
        else
            h->box_grow(h->ctx, p->box_t, p->tool == 2);   /* 0x483538 */
    }
    /* 0x48383f: the seeds' target, the box (+0xcb8 0x48a230; not ported) */
    if (p->box_t <= 0) {
        if (!h->box_have(h->ctx)) {
            fprintf(stderr, "Pas d'objet StrawberryBox pour le reve Strawberry dans ce level.\n");
            return;
        }
        h->box_end(h->ctx);
    }
}
