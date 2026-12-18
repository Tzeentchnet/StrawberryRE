/* dreamtank.c - type 120, MG_04's game (docs/DREAMTANK.md). See dreamtank.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "dreamtank.h"
#include "ekovm.h"
#include "crtrand.h"
#include "sprite.h"

static float rand01f(void) { return (float)(int32_t)crt_rand() / 32767.0f; }   /* 0x41fff0 */

static void say(const TankHost *h, const char *s)
{
    if (h->log) h->log(h->ctx, s);
}

void dtank_init(DreamTank *g, int32_t slot)
{
    memset(g, 0, sizeof *g);
    g->slot = slot;
    g->tank = g->first = -1;
    for (int k = 0; k < 4; k++) g->lane[k] = g->show[k] = -1;
    for (int k = 0; k < 5; k++) g->tanks[k] = -1;
    if (slot < 0) return;
    /* slot 1 0x46ab60 */
    g->period = 0;
    g->p_good = 30.0f;   /* 0x41f00000 */
    g->target = 10;
    g->speed = 1.0f;
    g->ntank = -1;
    g->eye[0] = -774.0f, g->eye[1] = 1315.0f, g->eye[2] = 80.0f;     /* 0xc4418000, 0x44a46000, 0x42a00000 */
    g->look[0] = -158.0f, g->look[1] = 887.0f, g->look[2] = 81.0f;   /* 0xc31e0000, 0x445dc000, 0x42a20000 */
    g->free = 1;
    spr_turn_clear();                                                /* 0x491bf0 */
    spr_begin();                                                     /* 0x491a20 */
    static const uint8_t c[4] = { 0x80, 0x80, 0x80, 0xff };
    spr_colour(c);                                                   /* 0x491ad0 */
    spr_size(200.0f, 1);                                             /* 0x491b80(200, 1) */
}

int dtank_free(const DreamTank *g) { return g->slot < 0 || g->free; }

void dtank_outfit(DreamTank *g, const TankHost *h, int32_t outfit)
{
    if (g->slot < 0 || g->tank < 0) return;   /* [0x5595e0], +0xce4 */
    int32_t old = g->tank;
    h->detach(h->ctx, old);   /* 0x413b10 */
    int32_t t = outfit == -1 ? g->first : outfit >= 0 && outfit < 5 ? g->tanks[outfit] : -1;
    if (t < 0) return;   /* the original would read a null tank */
    g->tank = t;
    float p[3];
    h->pos(h->ctx, old, p);
    h->set_pos(h->ctx, t, p);
    h->attach_at(h->ctx, t, p);   /* 0x413a50(+0xc) */
    if (t != old) h->play(h->ctx, t, 2.5f, 1000, 1000, 1000, 1000, 0);   /* 0x435d70 only */
}

/* 0x46b590: the dream back into its pool, detached */
static void recycle(DreamTank *g, const TankHost *h, const TankItem *it)
{
    h->detach(h->ctx, it->obj);
    if (it->good) {
        if (g->ngood < TANK_POOL) g->good[g->ngood] = it->obj;
        g->ngood++;
    } else {
        if (g->nbad < TANK_POOL) g->bad[g->nbad] = it->obj;
        g->nbad++;
    }
}

/* the item i taken out: the last one moved into its place */
static void drop(DreamTank *g, int i)
{
    g->it[i] = g->it[g->n - 1];
    g->n--;
}

/* 0x46b620, message 384: the game starts */
static void start(DreamTank *g, const TankHost *h)
{
    for (int i = 0; i < g->n; i++) recycle(g, h, &g->it[i]);   /* 0x46b760 */
    g->n = 0;
    g->clock = 0;
    g->score = 0;
    g->state = 1;
    h->camera(h->ctx, g->eye, g->look, 85.0f);   /* 0x42aa0000 */
    for (int i = 0; i < g->nlane; i++) {
        if (i < g->lanes_on) {
            /* message 4 [lane, 0, 1, fistp(300 / speed)] (clip 0 looped), then 23 [lane, 1, fistp(50 / speed)]
             * (its texture looped) */
            int32_t n4 = (int32_t)lrintf((float)(300.0f / g->speed));   /* 0x4bbe10 */
            int32_t n23 = (int32_t)lrintf((float)(50.0f / g->speed));   /* 0x4bbdac */
            h->lane(h->ctx, g->lane[i], 4, 0, 1, n4);
            h->lane(h->ctx, g->lane[i], 23, 1, n23, n4);
        } else {
            h->lane(h->ctx, g->lane[i], 5, 0, 0, 0);
            h->lane(h->ctx, g->lane[i], 24, 0, 0, 0);
        }
    }
    g->fade = 0;
}

int dtank_msg(DreamTank *g, const TankHost *h, uint32_t id, const uint32_t *arg, uint32_t nargs)
{
    if (id < 380 || id > 387 || g->slot < 0) return 0;
    int32_t a = nargs > 1 ? (int32_t)arg[1] : 0;
    int32_t obj = (int32_t)((uint32_t)a & 0xffffff);
    switch (id) {
    case 380:   /* [game, lane] */
        if (g->nlane < 4) g->lane[g->nlane] = obj;
        g->nlane++;
        break;
    case 381:   /* [game, mesh]: a good dream, +8 |= 0x60, detached */
    case 382:   /* a bad one */
        if (id == 381 ? g->ngood < TANK_POOL : g->nbad < TANK_POOL) {
            if (id == 381) g->good[g->ngood++] = obj;
            else g->bad[g->nbad++] = obj;
        }
        h->detach(h->ctx, obj);
        break;
    case 383:   /* [game, p_good, target, lanes, speed, period, penalty], x 0.01 for the floats (0x4bb28c) */
        if (nargs < 7) break;
        g->p_good = eko_arg_k(arg[1], 0.01f);
        g->target = (int32_t)arg[2];
        g->lanes_on = (int32_t)arg[3];
        g->speed = eko_arg_k(arg[4], 0.01f);
        g->period = eko_arg_k(arg[5], 0.01f);
        g->penalty = (int32_t)arg[6];
        break;
    case 384:   /* [game, var] */
        g->var = obj;
        start(g, h);
        break;
    case 385:   /* [game, obj]: kept for the debug print 0x46bbf0; the first one's floor (0x4169e0) + 10 goes to +0xce0,
                 * which only that print reads */
        if (g->nshow < 4) g->show[g->nshow] = obj;
        g->nshow++;
        break;
    case 386:   /* [game, tank] */
        g->tank = obj;
        h->tank_make(h->ctx, obj);
        if (g->ntank < 0) g->first = obj;
        else if (g->ntank < 5) g->tanks[g->ntank] = obj;
        g->ntank++;
        break;
    case 387:   /* [game, on]: 1 she is herself, else she goes into the tank (attached where it is) */
        g->free = a == 1;
        if (!g->free) h->attach_at(h->ctx, g->tank, NULL);
        break;
    }
    return 1;
}

/* 0x46b3f0(lane, good): a dream of the pool taken at random onto the lane */
static void spawn(DreamTank *g, const TankHost *h, int32_t lane, int good)
{
    int32_t *pool = good ? g->good : g->bad, *np = good ? &g->ngood : &g->nbad;
    if (*np <= 0) {
        say(h, good ? "No Mesh to start bonus GOOD" : "No Mesh to start bonus BAD");
        return;
    }
    int32_t k = (int32_t)(crt_rand() % (uint32_t)*np);   /* 0x41ffc0(n) */
    int32_t obj = pool[k];
    pool[k] = pool[*np - 1];
    pool[*np - 1] = 0;
    (*np)--;
    h->place(h->ctx, obj, g->lane[lane]);
    h->play(h->ctx, obj, g->speed, 1, -1, -1, -1, 0);
    if (g->n >= TANK_ITEMS) return;
    TankItem *it = &g->it[g->n];
    it->obj = obj;
    it->good = (uint8_t)good;
    it->life = h->pass_len(h->ctx, obj, 1);
    it->fx_obj = obj, it->fx_t = 0;   /* 0x499cc0 */
    spr_mark_init(&it->mark);         /* 0x491de0 */
    g->n++;
}

/* 0x46b7b0: the tank takes what comes near her: a good one within 154 of (her.x, her.y + 30, her.z - 50), a bad one
 * within 110 of (her.x, her.y + 30, her.z) */
static void catches(DreamTank *g, const TankHost *h)
{
    float her[3];
    h->her(h->ctx, her);
    float hx = her[0], hy = her[1] + 30.0f, hz = her[2], hz50 = hz - 50.0f;   /* 0x4bd470, 0x4bbdac */
    for (int i = 0; i < g->n; i++) {
        TankItem *it = &g->it[i];
        float m[3] = { 0, 0, 0 };
        h->marker(h->ctx, it->obj, m);
        float dx = hx - m[0], dy = hy - m[1];
        float dz = (it->good ? hz50 : hz) - m[2];
        float d2 = (dz * dz + dy * dy) + dx * dx;
        if (!(d2 < (it->good ? 23716.0f : 12100.0f))) continue;   /* 0x4be37c, 0x4be380 */
        if (it->good) {
            g->score++;
            h->burst(h->ctx, m, 0);   /* 0x499ef0 on +4: its marker again */
            h->sound(h->ctx, 0x4f);
            g->last_good = 1;
        } else {
            g->score -= g->penalty;
            h->burst(h->ctx, m, 1);   /* 0x49a1a0 */
            h->sound(h->ctx, 0x4e);
            g->last_good = 0;
        }
        if (g->score < 0) g->score = 0;
        recycle(g, h, it);
        drop(g, i);
        i--;
        h->play(h->ctx, g->tank, 1.0f, 1005, 1000, 1000, 1000, 1);
        h->her_hold_set(h->ctx, h->pass_len(h->ctx, g->tank, 1005));
        g->move = 1;
        g->pulse = 1.0f;
    }
}

/* 0x46ba40(a): the HUD for this frame: sprite 18 and the count left, its pulse counted down here */
static void hud(DreamTank *g, float a, float dt)
{
    TankHud *u = &g->hud;
    u->on = 1;
    u->alpha = (uint32_t)lrintf((float)(a * 254.0f)) << 24;   /* 0x4bbfd8 */
    u->size = 50.0f;                                          /* 0x42480000 */
    u->col = 0xfe80487au;
    if (g->pulse > 0) g->pulse = g->pulse - dt;
    if (g->pulse > 0) {
        float x = (float)((float)(1.0f - g->pulse) * 3.14f);   /* 0x4be38c */
        u->size = (float)((float)(sin((double)x) * 20.0) + 50.0f);   /* 0x4bbdf4, 0x4bbdac: fsin stays extended */
        u->col = g->last_good ? 0xff437532u : 0xff802d2du;
    }
    u->left = g->target - g->score;
}

/* 0x46bc50, while she is in the tank: the tank at her +0xc (attached by the point 100 above), its clip by the keys
 * held while she is not held (+0x278 <= 0): 1001 then 1002 (right), 1003 then 1004 (left), else 1000, each at 2.5 */
static void follow(DreamTank *g, const TankHost *h)
{
    if (g->tank < 0) return;
    float p[3];
    h->her(h->ctx, p);
    h->set_pos(h->ctx, g->tank, p);
    p[1] = p[1] + 100.0f;   /* 0x4bb258 */
    h->detach(h->ctx, g->tank);
    h->attach_at(h->ctx, g->tank, p);
    if (h->her_hold(h->ctx) > 0) return;
    if (h->down(h->ctx, 1)) {
        if (g->move != 2) h->play(h->ctx, g->tank, 2.5f, 1001, 1002, 1002, 1002, 1);
        g->move = 2;
    } else if (h->down(h->ctx, 0)) {
        if (g->move != 3) h->play(h->ctx, g->tank, 2.5f, 1003, 1004, 1004, 1004, 1);
        g->move = 3;
    } else {
        if (g->move != 1) h->play(h->ctx, g->tank, 2.5f, 1000, 1000, 1000, 1000, 1);
        g->move = 1;
    }
}

void dtank_tick(DreamTank *g, const TankHost *h, float dt)
{
    if (g->slot < 0) return;
    g->hud.on = 0;
    switch (g->state) {
    case 0:
        if (g->tank >= 0) h->detach(h->ctx, g->tank);
        break;
    case 1: {
        spr_icon(8);   /* 0x491c00(8) */
        float eye[3];
        h->eye(h->ctx, eye);
        for (int i = 0; i < g->n; i++) {
            TankItem *it = &g->it[i];
            if (!it->good) {   /* the mark's flash 200 toward the eye from the bad dream's marker */
                float m[3] = { 0, 0, 0 };
                h->marker(h->ctx, it->obj, m);
                float dx = eye[0] - m[0], dy = eye[1] - m[1], dz = eye[2] - m[2];
                float len = sqrtf((dz * dz + dy * dy) + dx * dx);
                if (len > 0) {
                    float inv = 1.0f / len;   /* 0x4bb250 */
                    dx = dx * inv, dy = dy * inv, dz = dz * inv;
                }
                float pos[3] = { dx * 200.0f + m[0], dy * 200.0f + m[1], dz * 200.0f + m[2] };   /* 0x4bbd90 */
                h->flash(h->ctx, &it->mark, pos);
            } else {
                float m[3] = { 0, 0, 0 };
                h->marker(h->ctx, it->fx_obj, m);
                h->trail(h->ctx, &it->fx_t, m);
            }
            it->life = it->life - dt;   /* 0x46b5f0 */
            if (it->life <= 0) {
                recycle(g, h, it);
                drop(g, i);
                i--;
            }
        }
        g->clock = g->clock - dt;
        if (g->clock <= 0) {
            int good = rand01f() < g->p_good;
            int32_t lane = (int32_t)(crt_rand() % (uint32_t)g->lanes_on);   /* 0x41ffc0(+0xd04) */
            spawn(g, h, lane, good);
            g->clock = g->period + g->clock;
        }
        catches(g, h);
        if (g->fade < 1.0f) {
            g->fade = dt + g->fade;
            if (g->fade > 1.0f) g->fade = 1.0f;
        }
        hud(g, g->fade, dt);
        if (g->score < g->target) break;
        /* won: every dream left bursts and is detached (not taken out); the tank's clip 1006, her held for good */
        g->state = 2;
        g->fade = 1.0f;
        for (int i = 0; i < g->n; i++) {
            float m[3] = { 0, 0, 0 };
            h->marker(h->ctx, g->it[i].fx_obj, m);
            h->burst(h->ctx, m, !g->it[i].good);
            h->detach(h->ctx, g->it[i].obj);
        }
        h->play(h->ctx, g->tank, 1.0f, 1006, 1006, 1006, 1006, 1);
        h->her_hold_set(h->ctx, 1e9f);   /* 0x4e6e6b28 */
        break;
    }
    case 2:
        g->fade = g->fade - dt;
        if (g->fade <= 0) {
            g->state = 0;
            h->set_var(h->ctx, g->var, 1);
        } else hud(g, g->fade, dt);
        break;
    }
    /* 0x46bbf0: the debug print of message 385's objects, nothing else */
    if (!g->free) follow(g, h);
}
