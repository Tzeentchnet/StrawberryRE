/* town.c - MG_02's game, types 70 and 71 (docs/TOWN.md). See town.h.
 * The original runs under the x87's 24-bit precision (docs/VM.md §5): each operation below is a float one, in the
 * original's order.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "town.h"

static int32_t fistp(float v) { return (int32_t)lrintf(v); }

int town_bonus_init(TownBonus *b, uint32_t n, const uint8_t *good)
{
    memset(b, 0, sizeof *b);
    if (n) {
        b->flags = calloc(n, 1);
        b->mk = calloc(n, sizeof *b->mk);
        if (!b->flags || !b->mk) {
            free(b->flags), free(b->mk);
            b->flags = NULL, b->mk = NULL;
            return -1;
        }
    }
    b->n = n;
    for (uint32_t j = 0; j < n; j++) {
        b->flags[j] = good[j] ? TOWN_GOOD : 0;
        spr_mark_init(&b->mk[j]);   /* 0x491de0 on +4 */
    }
    b->idx = 0;
    spr_turn_clear();   /* 0x491bf0 */
    b->alpha = b->target = 0;
    b->hidden = 1;
    return 0;
}

void town_bonus_free(TownBonus *b)
{
    free(b->flags);
    free(b->mk);
    memset(b, 0, sizeof *b);
}

void town_bonus_reset(TownBonus *b)
{
    for (uint32_t j = 0; j < b->n; j++) b->flags[j] &= TOWN_GOOD;
    b->target = b->alpha = 1.0f;
}

int town_bonus_all(const TownBonus *b)
{
    for (uint32_t j = 0; j < b->n; j++)
        if ((b->flags[j] & TOWN_GOOD) && !(b->flags[j] & TOWN_TAKEN)) return 0;
    return 1;
}

int32_t town_bonus_bad(const TownBonus *b)
{
    int32_t k = 0;
    for (uint32_t j = 0; j < b->n; j++)
        if (!(b->flags[j] & TOWN_GOOD) && (b->flags[j] & TOWN_TAKEN)) k++;
    return k;
}

void town_bonus_test(TownBonus *b, const float (*pts)[3], const float her[3], uint8_t *hit)
{
    for (uint32_t j = 0; j < b->n; j++) {
        hit[j] = 0;
        if (b->flags[j] & TOWN_TAKEN) continue;
        float dx = (float)(pts[j][0] - her[0]), dz = (float)(pts[j][2] - her[2]);
        float r = b->flags[j] & TOWN_GOOD ? 3750.0f : 2500.0f;   /* 0x4be430, 0x4be434 */
        if (!((float)((float)(dz * dz) + (float)(dx * dx)) < r)) continue;
        b->flags[j] |= TOWN_TAKEN;
        hit[j] = b->flags[j] & TOWN_GOOD ? 1 : 2;
    }
}

int town_bonus_tick(TownBonus *b, const float (*pts)[3], float ground, float dt, ParticlePool *pp, SprFrame *f,
                    const SprHost *h)
{
    if (b->hidden) {
        b->alpha = 0;
        return 1;
    }
    if (b->target < b->alpha) {
        b->alpha = (float)(b->alpha - (float)(dt + dt));
        if (b->alpha < b->target) b->alpha = b->target;
    } else if (b->target > b->alpha) {
        b->alpha = (float)((float)(dt + dt) + b->alpha);
        if (b->alpha > b->target) b->alpha = b->target;
    }
    if (!(b->alpha > 0)) return 0;
    spr_begin();
    const uint8_t c[4] = { 0x80, 0x80, 0x80, (uint8_t)fistp((float)(b->alpha * 255.0f)) };   /* 0x4bbf60 */
    spr_size(200.0f, 1);
    spr_colour(c);
    for (uint32_t j = 0; j < b->n; j++) {
        if (b->flags[j] & TOWN_TAKEN) continue;
        const float p[3] = { pts[j][0], (float)(ground + 120.0f), pts[j][2] };   /* 0x4be42c */
        if (b->flags[j] & TOWN_GOOD) {
            spr_icon(b->idx);
            spr_draw(f, p, ground);
            spr_mark_glow(&b->mk[j], pp, p, 200.0f, dt);
        } else {
            spr_icon(8);
            spr_mark_flash(&b->mk[j], f, h, p, ground, dt);
        }
    }
    return 0;
}

void town_game_init(TownGame *g)
{
    memset(g, 0, sizeof *g);
    g->var = -1;
}

int town_game_msg(TownGame *g, const TownHost *h, uint32_t id, const int32_t *args, int nargs)
{
    if (id == 371) {
        if (nargs < 2 || g->n >= TOWN_MAX) return 1;
        int32_t slot = args[1] & 0xffffff;
        TownBonus *b = h->bonus(h->ctx, slot);
        g->e[g->n].slot = slot;
        g->e[g->n].var = nargs >= 3 && args[2] != -1 ? (args[2] & 0xffffff) : -1;
        if (b) b->idx = g->n;
        g->n++;
        return 1;
    }
    if (id != 370) return 0;
    g->state = 1;
    g->var = nargs >= 2 && args[1] != -1 ? (args[1] & 0xffffff) : -1;
    h->save(h->ctx);
    for (int32_t i = 0; i < g->n; i++) g->e[i].done = 0;   /* 0x45f620 */
    for (int32_t i = 0; i < g->n; i++) {
        TownBonus *b = h->bonus(h->ctx, g->e[i].slot);
        if (b) b->target = 1.0f;
        h->show(h->ctx, g->e[i].slot, 0);
    }
    g->fade = 0;
    g->bad = g->done = 0;
    g->pulse_good = g->pulse_bad = 0;
    return 1;
}

/* 0x45f650(a): the two counts at the right, each by its icon (sprites 16 and 17); a count that changed swells for a
 * second (sin((1 - t) pi) x 20 more) */
static void town_hud(TownGame *g, float a, float dt)
{
    g->hud.on = 1;
    g->hud.alpha = (uint32_t)fistp((float)(a * 254.0f)) << 24;   /* 0x4bbfd8 */
    g->hud.left = g->n - g->done;
    g->hud.lives = 3 - g->bad;
    float *p[2] = { &g->pulse_good, &g->pulse_bad };
    static const float base[2] = { 40.0f, 45.0f };   /* 0x4bd2c4, 0x4bd7b4 */
    static const uint32_t col[2] = { 0x437532u, 0x802d2du };
    for (int k = 0; k < 2; k++) {
        g->hud.size[k] = base[k];
        g->hud.col[k] = 0x80487au;
        if (*p[k] > 0) {
            *p[k] = (float)(*p[k] - dt);
            float x = (float)((float)(1.0f - *p[k]) * 3.14159274f);   /* 0x4bbddc */
            g->hud.size[k] = (float)((float)((float)sin(x) * 20.0f) + base[k]);   /* 0x4bbdf4 */
            g->hud.col[k] = col[k];
        }
    }
}

void town_game_tick(TownGame *g, const TownHost *h, float gdt, float pdt)
{
    if (g->state == 0) return;
    if (g->state == 2) {
        g->fade = (float)(g->fade - gdt);
        if (!(g->fade > 0)) {
            h->fade(h->ctx, 0);
            g->state = 1;
            h->restart(h->ctx);
            for (int32_t i = 0; i < g->n; i++)
                if (!g->e[i].done) {
                    TownBonus *b = h->bonus(h->ctx, g->e[i].slot);
                    if (b) town_bonus_reset(b);
                }
        }
        g->pulse_good = g->pulse_bad = 0;
        town_hud(g, 1.0f, pdt);
        return;
    }
    if (g->state == 1) {
        int all = 1;
        int32_t ndone = 0, bad = 0;
        if (g->fade < 1.0f) {
            g->fade = (float)(pdt + g->fade);
            if (g->fade > 1.0f) g->fade = 1.0f;
        }
        for (int32_t i = 0; i < g->n; i++) {
            TownBonus *b = h->bonus(h->ctx, g->e[i].slot);
            if (!g->e[i].done) h->test(h->ctx, g->e[i].slot);
            int ok = b ? town_bonus_all(b) : 1;
            all &= ok;
            if (!g->e[i].done && ok) {
                if (b) b->target = 0;
                g->e[i].done = 1;
                h->save(h->ctx);
                if (g->e[i].var >= 0) h->set_var(h->ctx, g->e[i].var);
            }
            if (b) bad += town_bonus_bad(b);
            if (ok) ndone++;
        }
        if (g->done < ndone) g->pulse_good = 1.0f;
        g->done = ndone;
        if (g->bad < bad) g->pulse_bad = 1.0f;
        g->bad = bad;
        if (bad > 3) {
            g->fade = 1.0f;
            h->fade(h->ctx, 1);
            g->state = 2;
        }
        if (all) {
            g->fade = 1.0f;
            g->state = 3;
        }
        town_hud(g, g->fade, pdt);
        return;
    }
    if (g->state == 3) {
        g->fade = (float)(g->fade - pdt);
        if (!(g->fade > 0)) {
            for (int32_t i = 0; i < g->n; i++) h->show(h->ctx, g->e[i].slot, 1);
            g->n = 0;
            g->state = 0;
            if (g->var >= 0) h->set_var(h->ctx, g->var);
            return;
        }
        town_hud(g, g->fade, pdt);
    }
}
