/* player.c - the player class (type 1), the part that chooses her animation request (player.h, FORMAT_ANI.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "player.h"
#include "ekovm.h"
#include "crtrand.h"
#include "way.h"

/* the requests of her table 0x4d1358 that this file posts */
enum {
    REQ_STAND = 0, REQ_STAND_HURRY = 1, REQ_WALK = 4, REQ_HURRY_WALK = 6, REQ_WADE = 8, REQ_RUN = 10,
    REQ_FIDGET = 41, REQ_STAND_D18 = 48, REQ_CATCH = 49, REQ_CATCH_REV = 50, REQ_D18_START = 51, REQ_D18_WALK = 52,
    REQ_D18_TURN = 53, REQ_WADE_START = 7, REQ_WADE_TURN = 19
};

/* ---- the jumper +0x5f8 (0x44cb40 .. 0x44d170) ---- */

/* her physics table, column 0 of 0x4d11d4 (0x47be80(0) from her start 0x4513c0): the jumper's entries */
#define JUMP_TIME    400.0f    /* +0x1e8 (P+0x64) */
#define JUMP_HEIGHT0 260.0f    /* +0x1ec */
#define JUMP_HEIGHT1 900.0f    /* +0x1f0 */
#define JUMP_SPAN0   330.0f    /* +0x1f4 */
#define JUMP_SPAN1   800.0f    /* +0x1f8 */
#define JUMP_VMAX    2000.0f   /* +0x200 */
#define JUMP_LONG    1000.0f   /* +0x208 (0x47bdf0) */

#define SLIDE_FULL   800.0f    /* +0x1c4 (P+0x40), copied to S+0xa0 by 0x47b8c0 */
#define SLIDE_UP     0.25f     /* +0x1c8 -> S+0xa8 */
#define SLIDE_DOWN   0.25f     /* +0x1cc -> S+0xac */
#define SLIDE_LIMIT  0.71f     /* +0x204 (P+0x80, 0x47bdf0): a floor with n.y below it is too steep */

#define MOVE_FULL    400.0f    /* +0x198 (P+0x14): the input ramp's full speed, S+0x6c (0x47b8c0) */
#define MOVE_UP      0.25f     /* +0x1a8 (P+0x24) -> S+0x74 */
#define MOVE_DOWN    0.1f      /* +0x1ac (P+0x28) -> S+0x78 */

#define PUSH_FULL    1000.0f   /* +0x1d0 (P+0x4c) -> S+0xd4: the push's full speed */
#define PUSH_UP      0.1f      /* +0x1d4 (P+0x50) -> S+0xdc */
#define PUSH_DOWN    0.5f      /* +0x1d8 (P+0x54) -> S+0xe0 */

/* ---- the steering's speed ramps (0x482fa0 .. 0x483060) ---- */

static void ramp_reset(Ramp *r)   /* 0x482fa0: the direction, speed, target, times and mode to 0 */
{
    r->dir[0] = r->dir[1] = r->dir[2] = 0;
    r->speed = r->target = 0;
    r->mode = 0;
    r->up = r->down = 0;
    r->twice = 0;
}

static void ramp_start(Ramp *r)   /* 0x482fc0: rise to the target from the speed it has, on the same curve */
{
    r->twice = 0;
    if (r->speed < 0) r->speed = 0;
    r->speed = (float)((double)r->speed / r->full);
    if (r->speed < 0) r->speed = 0;
    r->mode = 1;
    r->up = (float)(sqrt((double)r->speed) * r->t_up);
}

static void ramp_stop(Ramp *r)    /* 0x483010: fall to 0 from the speed it has */
{
    r->twice = 0;
    if (r->speed < 0) r->speed = 0;
    r->speed = (float)(((double)r->full - r->speed) / r->full);
    if (r->speed < 0) r->speed = 0;
    r->mode = 3;
    r->down = (float)(sqrt((double)r->speed) * r->t_down);
}

static void ramp_update(Ramp *r, float dt, int from_full)   /* 0x483060 (dt, from_full) */
{
    if (r->target < 0) {
        r->twice = 0;
        r->speed = r->target;
        return;
    }
    if (r->mode == 1) {
        double t = (double)dt + r->up;
        r->up = (float)t;
        if (r->twice) r->up = (float)(t + dt);
        if (!((double)r->up < r->t_up)) {
            r->mode = 2;
            r->speed = r->target;
        } else {
            double f = (double)r->up / r->t_up;
            r->speed = (float)(f * f * r->target);
        }
    } else if (r->mode == 3) {
        double t = (double)dt + r->down;
        r->down = (float)t;
        if (r->twice) r->down = (float)(t + dt);
        double f;
        if (!((double)r->down < r->t_down)) {
            f = 1.0;
            r->mode = 0;
        } else f = (double)r->down / r->t_down;
        double k = f * f;
        double base = from_full ? r->full : r->target;
        r->speed = (float)(base - k * base);
    } else r->speed = r->target;
}

static void normalize3(float v[3])   /* the x87 pattern: 1 / len, then each component times it */
{
    double len = sqrt(((double)v[0] * v[0] + (double)v[1] * v[1]) + (double)v[2] * v[2]);
    if (!(len > 0)) return;
    double k = 1.0 / len;
    for (int i = 0; i < 3; i++) v[i] = (float)(k * v[i]);
}

/* 0x47b140: the slide. On the ground (S+0x128, from the last physics) with a floor steeper than the limit, a slide
 * that has not started starts: the ramp rises to its full speed along n × (n × up) flattened, the way down the
 * slope. On a gentler floor a running slide ends: on the ground the ramp falls back to 0 (and the input's ramp S+0x58
 * is reset along her facing, none here); in the air it is left as it is, and S+0x124 = 10 frames of no velocity
 * follow (0x47b5c0). Then the ramp's step, falling from its full speed, and its direction normalized */
static void slide_steer(Player *p, float dt)
{
    Ramp *r = &p->slide;
    normalize3(p->slope);
    const float *n = p->slope;
    if (n[1] < SLIDE_LIMIT && p->on_ground) {
        if (!p->sliding) {
            r->target = r->full;   /* 0x47b1dc */
            ramp_start(r);
            p->sliding = 1;
            float t1[3] = {   /* 0x4103d0: n × (0, 1, 0) */
                (float)((double)n[1] * 0 - (double)n[2] * 1), (float)((double)n[2] * 0 - (double)n[0] * 0),
                (float)((double)n[0] * 1 - (double)n[1] * 0)
            };
            float t2[3] = {   /* n × t1 */
                (float)((double)n[1] * t1[2] - (double)n[2] * t1[1]), 0,
                (float)((double)n[0] * t1[1] - (double)n[1] * t1[0])
            };
            r->dir[0] = t2[0], r->dir[1] = 0, r->dir[2] = t2[2];
        }
    } else if (p->sliding) {
        if (p->on_ground) {
            r->target = 0;
            ramp_stop(r);
            p->sliding = 0;
            ramp_reset(&p->move);   /* 0x47b26b: the input's ramp, along her facing */
            memcpy(p->move.dir, p->face, sizeof p->move.dir);
            normalize3(p->move.dir);
        } else {
            p->sliding = 0;
            p->slide_air = 10;
        }
    }
    ramp_update(r, dt, 1);
    normalize3(r->dir);
}

/* 0x47b5c0: the velocity V. The input's part (the ramp S+0x58, its direction times its speed) counts while the input
 * steers her (S+0x129; or S+0x180, S+0x140 > 0, S+0x188, of which the port has the facing turn S+0x140); while the
 * push S+0x110 runs (the hurt) it is 0 and the push S+0xc0 counts instead (along the Way on one). For S+0x124 frames after a slide ended in the air, while the slide's part is longer than 0.01, V
 * is the input's part times its cosine with the slide's (0 when that is negative or undefined), and the slide's ramp
 * is reset when they run out. Otherwise V = (push + slide) + input. S+0x40 = V normalized, S+0x108 = |V| dt;
 * 0x454f00 gives their product to state 0 */
static void steer_velocity(Player *p, float dt, float v[3])
{
    Ramp *r = &p->slide;
    float in[3], s[3];
    for (int i = 0; i < 3; i++) in[i] = p->move.dir[i];
    if (!p->in_on && !(p->turn_left > 0)) in[0] = in[1] = in[2] = 0;   /* 0x47b679 */
    for (int i = 0; i < 3; i++) in[i] = (float)((double)p->move.speed * in[i]);
    for (int i = 0; i < 3; i++) s[i] = (float)((double)r->speed * r->dir[i]);
    float pu[3];   /* the push S+0xc0 times its speed S+0xcc */
    for (int i = 0; i < 3; i++) pu[i] = (float)((double)p->push.speed * p->push.dir[i]);
    float dir[3];
    double sl = sqrt(((double)s[2] * s[2] + (double)s[1] * s[1]) + (double)s[0] * s[0]);
    if (p->slide_air > 0 && sl > 0.01f) {
        double ls = sl;   /* 0x4476b0 (slide, input) */
        double li = sqrt(((double)in[0] * in[0] + (double)in[1] * in[1]) + (double)in[2] * in[2]);
        double c = (((double)s[2] * in[2] + (double)in[1] * s[1]) + (double)in[0] * s[0]) / (ls * li);
        if (!(c >= 0)) c = 0;
        for (int i = 0; i < 3; i++) dir[i] = (float)(in[i] * c);
        if (--p->slide_air <= 0) ramp_reset(r);
    } else {
        if (p->push_t > 0) {   /* 0x47b781: the push alone with the slide; on a Way along it, backwards unless +0x29f */
            if (p->on_way) {
                double l = sqrt((double)pu[2] * pu[2] + (double)pu[0] * pu[0]);
                if (!p->reverse) l = -l;
                for (int i = 0; i < 3; i++) pu[i] = (float)(l * p->walk_dir[i]);
            }
            in[0] = in[1] = in[2] = 0;   /* 0x479a80 */
        }
        for (int i = 0; i < 3; i++) dir[i] = (float)((double)(float)((double)pu[i] + s[i]) + in[i]);
    }
    double len = sqrt(((double)dir[0] * dir[0] + (double)dir[1] * dir[1]) + (double)dir[2] * dir[2]);
    float per = (float)((double)(float)len * dt);   /* S+0x104, then S+0x108 */
    normalize3(dir);
    for (int i = 0; i < 3; i++) v[i] = (float)((double)dir[i] * per);
}

void player_slope(Player *p, const float n[3])
{
    if (n && !(n[1] < 0) && p->on_ground) memcpy(p->slope, n, sizeof p->slope);
    else p->slope[0] = 0, p->slope[1] = 1, p->slope[2] = 0;
    if (p->slope[1] < SLIDE_LIMIT) p->steep = 1;   /* 0x4798ff, against +0x204 */
}

/* 0x44cb90: the parameter set; in tool 4's flight (+0xbfc = 2) vmax is 0 */
static void jump_params(Jumper *j, int32_t set)
{
    j->set = set;
    if (set == 0) j->time = JUMP_TIME, j->c38 = JUMP_SPAN0, j->height = JUMP_HEIGHT0;
    else if (set == 1) j->time = JUMP_TIME, j->c38 = JUMP_SPAN1, j->height = JUMP_HEIGHT1;
    j->vmax = j->fly ? 0 : JUMP_VMAX;
}

/* 0x44cbf0: the rise from the start of the parabola, at t = -span / time / 2 (span = 0.75 of J+0x38) */
static void jump_rise_start(Jumper *j)
{
    float span = j->c38 * 0.75f;   /* 0x4bc4f0; floats (the x87 at 24 bits) */
    j->ledge = 0;
    j->y = 0, j->vy = 0;
    j->below = 0;
    j->span = span;
    j->t = span / j->time * -0.5f;   /* 0x4bc4ec */
}

/* 0x44cc20: the fall from the top, t = 0, over a longer span (1.25 of J+0x38) */
static void jump_fall_start(Jumper *j, uint8_t ledge)
{
    j->span = j->c38 * 1.25f;   /* 0x4bc14c */
    j->ledge = ledge;
    j->y = j->height;
    j->t = 0;
    j->below = 0;
}

/* 0x44cf00: one step of dt. On the parabola y = height (1 - x²), x = t / (span / time / 2), the rise is the change
 * of y; at the top a rising jumper turns to falling (the new parabola's t starts at 0, so the rest of the step is
 * lost). Past its end (x >= 1) the speed down blends from J+0x28 to vmax over the next half of x */
static void jump_step(Jumper *j, float dt)
{
    /* in floats, in 0x44cf00's order (the x87 at 24 bits) */
    float tn = dt + j->t;
    j->t = tn;
    float x = tn / (j->span / j->time * 0.5f);
    float y = -(x * x) * j->height + j->height;
    if (!(tn < 0) && j->state == 1) {
        j->state = 3;
        jump_fall_start(j, 0);
        y = j->height;
    }
    if (!(x < 1.0f)) {
        float v = x - 1.0f;
        if (v > 0.5f) v = 0.5f;
        float sp = (j->vmax - j->vy) * (v + v) + j->vy;
        if (j->fly) sp = 0;   /* 0x44cfa6: she hovers */
        j->dy = -(sp * dt);
        j->below = 1;
    } else {
        j->dy = y - j->y;
        j->below = 0;
    }
    j->vy = -(j->dy / dt);
    j->y = y;
}

void player_jump_reset(Player *p)
{
    Jumper *j = &p->jump;
    j->dy = 0;          /* 0x479a80 */
    j->state = 2;
    j->ready = 1;
    j->vy = 0, j->fall = 0, j->rise = 0;
    j->long_fall = 0, j->ledge = 0, j->coyote = 0, j->below = 0;
    jump_params(j, 0);
    jump_rise_start(j);
    j->forced = 0;
}

/* 0x44d080, the flight's start (after the reset): set 0 (vmax 0), falling at the end of the parabola, t = the rise's
 * span / time / 2, so she hovers where she is until a flap */
void player_jump_fly(Player *p)
{
    Jumper *j = &p->jump;
    jump_params(j, 0);
    j->ready = 0;
    j->coyote = 0;
    j->vy = 0;
    j->state = 3;
    j->below = 1;
    j->t = (float)((double)j->span / j->time * 0.5f);
}

/* 0x44d030(force): unless she is already falling (states 3 and 4) and not forced, a fall from where she is, as from a
 * ledge (0x44cc20(1)), at speed 0 */
void player_jump_drop(Player *p, int force)
{
    Jumper *j = &p->jump;
    if ((j->state == 3 || j->state == 4) && !force) return;
    jump_params(j, 0);
    j->ready = 0;
    j->coyote = 0;
    jump_fall_start(j, 1);
    j->vy = 0;
    j->state = 3;
    j->fall = 0, j->long_fall = 0, j->rise = 0;
}

static void her_sound(Player *p, int32_t id)
{
    if (p->nsnd < sizeof p->snd / sizeof p->snd[0]) p->snd[p->nsnd++] = id;
}

/* 0x44d0d0: a jump starts now: one step of the frame's dt, then her voice 0x48 + rand() % 6 (0x41ffc0(6)) and, while
 * the bounce +0xd28 runs, 0x64 (0x44d130) */
static void jump_start(Player *p, int32_t set, float dt)
{
    Jumper *j = &p->jump;
    jump_params(j, set);
    j->state = 0;
    jump_rise_start(j);
    jump_step(j, dt);
    j->ready = 0;
    her_sound(p, 0x48 + (int32_t)(crt_rand() % 6u));
    if (p->bounce > 0) her_sound(p, 0x64);
}

int player_jump_msg(Player *p, AnimCtl *c, uint32_t kind, float dt)
{
    p->fall_hurt = 0;   /* 0x4542c6: a long fall that ends on a jump pad does not hurt her */
    c->nreq = 0, c->hold = 0, c->cur = -1;   /* slot 6, 0x4359d0 */
    if (kind > 1) return 0;
    if (kind == 0) p->land = 0;   /* 0x4541d0(0, forced) */
    p->jump.fall = 0, p->jump.long_fall = 0;   /* 0x44d150 */
    jump_start(p, kind == 0 ? 1 : 0, dt);
    p->jump.forced = 1;
    if (kind == 0) her_sound(p, 7);   /* 0x454325 */
    return 1;
}

/* 0x44cc50 (pressed, allowed): the jumper's frame, from state 0 (0x45354c) unless +0x280 holds it. Without input
 * pressed is 0, so only the scripts' jumps and the falls run */
static void jump_update(Player *p, int pressed, int allowed, float dt)
{
    Jumper *j = &p->jump;
    if (j->state == 2) {
        j->dy = 0;
        j->fall = 0, j->long_fall = 0, j->rise = 0;
    }
    if (!allowed) pressed = 0;
    if (!(p->above > 100.0f) && !pressed && allowed && j->state != 1 && j->state != 0)   /* +0x210 */
        j->ready = 1;
    if (j->coyote) {
        j->coyote_t = (float)((double)dt + j->coyote_t);
        if (j->coyote_t > 0.15f) j->coyote = 0;
    }
    switch (j->state) {
    case 2:
        if (pressed && p->on_ground && j->ready) {
            jump_start(p, 0, dt);
            return;
        }
        if (p->on_ground) return;
        /* she left the ground: a fall from a ledge */
        jump_params(j, 0);
        if (j->ready) j->coyote = 1, j->coyote_t = 0;
        else j->coyote = 0;
        j->state = 3;
        jump_fall_start(j, 1);
        jump_step(j, dt);
        j->ready = 0;
        return;
    case 0:
        j->state = 1;
        /* fall through */
    case 1:
        if (!pressed && !j->forced && j->t < -0.1f) {   /* letting go cuts the rise at t = -0.1 */
            float x = -0.1f / (j->span / j->time * 0.5f);   /* 0x44cd7f */
            j->t = -0.1f;
            j->y = -(x * x) * j->height + j->height;
        }
        jump_step(j, dt);
        if (p->on_ground && j->t > -0.1f && !j->fly) {   /* 0x44cddd: not in the flight */
            j->forced = 0;
            j->state = 5;
        }
        return;
    case 3:
        j->forced = 0;
        if (j->fly) {   /* 0x44ce04: in the flight no fall counts, and the button flaps past t = 0.5 */
            j->fall = 0;
            j->long_fall = 0;
            if (pressed && j->t > 0.5f) jump_start(p, 0, dt);   /* then on as below, a second step */
        }
        if (j->fall > JUMP_LONG) {
            j->long_fall = 1;
            j->state = 4;
        }
        if (j->coyote && pressed) {   /* 0x44ce4c: the late jump; the controller is reset (vt+0x18) */
            j->coyote = 0;
            j->state = 0;
            jump_rise_start(j);
            jump_step(j, dt);
            j->ready = 0;
        }
        /* fall through */
    case 4:
        jump_step(j, dt);
        if (p->on_ground && !j->fly) {   /* 0x44cea4 */
            j->state = 5;
            j->dy = 0;
            j->fall = 0, j->long_fall = 0, j->rise = 0;
        }
        return;
    case 5:
        j->below = 0;
        j->state = 2;
        jump_params(j, 0);
        return;
    }
}

void player_moved(Player *p, float y_before)
{
    float d = y_before - p->pos[1];   /* floats (the x87 at 24 bits) */
    if (d > 0) p->jump.fall = d + p->jump.fall;
    p->jump.rise = (p->pos[1] - y_before) + p->jump.rise;
}

void player_init(Player *p, int early_save)
{
    memset(p, 0, sizeof *p);
    p->tool = early_save ? 0 : 1;   /* 0x450939, then 0x450a04 when App+0x3f4 <= 0 and App+0x3f0 <= 2 */
    p->speed_ref = PLAYER_SPEED_REF;
    p->picked = -1;
    p->way_mode = 1;   /* 0x45094f */
    p->on_ground = 1;
    player_jump_reset(p);   /* 0x44cb20 from 0x4506d0 */
    p->slide.full = SLIDE_FULL, p->slide.t_up = SLIDE_UP, p->slide.t_down = SLIDE_DOWN;   /* 0x47b8c0 */
    p->move.full = MOVE_FULL, p->move.t_up = MOVE_UP, p->move.t_down = MOVE_DOWN;
    p->push.full = PUSH_FULL, p->push.t_up = PUSH_UP, p->push.t_down = PUSH_DOWN;
    p->slope[1] = 1;
    p->face[2] = p->face_to[2] = 1;
    p->gait = -1;
    p->wand_near = p->wand_conv = p->wand_spark = -1;   /* null pointers in the original */
    p->lost_mark = -1;  /* 0x450893 */
}

void player_set_state(Player *p, int32_t s)
{
    p->state_last = p->state;
    p->state = s;
}

void player_owned_init(Player *p, int level_index, int difficulty)
{
    memset(p->owned, 0, sizeof p->owned);
    p->be1 = 1;
    if (difficulty > 0) {   /* all of them */
        memset(p->owned, 1, sizeof p->owned);
        return;
    }
    if (level_index > 2) p->owned[1] = 1;   /* +0xbdd from MG_02 on */
    if (level_index > 4) p->owned[3] = 1;   /* +0xbdf from MG_03 */
    if (level_index > 6) p->owned[4] = 1;   /* +0xbe0 from Level_05 */
    if (level_index > 7) p->owned[2] = 1;   /* +0xbde from MG_04 */
}

void player_start(Player *p)
{
    p->gauge = 1;       /* 0x4515c0 */
    p->box_t = 0;       /* 0x4515dd */
    p->wand_near = -1;  /* 0x4515cc: 0x455c60 clears the table's header +0xbe4 */
    p->wand_spark = -1; /* the ctor's zeroed +0xd14 */
    p->idle = 0;        /* 0x45148d -> 0x47d310 */
    p->land = 0.5f;     /* 0x4514a7 */
    p->speed = 0;       /* 0x4514bd */
    p->walk = 0;        /* 0x4514c3 */
    p->ride = 0;        /* 0x4515d7; sound 1 stopped */
    p->jump.fly = 0;
    p->jump_hold = 0;   /* 0x4514b7 */
    p->hurt_lock = 0;   /* 0x4514a1 */
    p->catch_on = 0, p->catch_t = p->chirp_t = p->catch_lock = 0;   /* 0x4515fd; sounds 1 and 0x5c stopped */
    p->boost = p->bounce = p->shield = 0;   /* 0x451634: the power-ups' clocks */
    p->wade = 0;        /* 0x451646 */
    p->push_t = 0;      /* 0x479c77 (0x479b70, the steering's reset) */
    memset(&p->push, 0, sizeof p->push);
    p->push.full = PUSH_FULL, p->push.t_up = PUSH_UP, p->push.t_down = PUSH_DOWN;
    p->loss_kind = 0;   /* 0x451433 */
    p->loss_guard = 1.0f;   /* 0x45149b */
    player_set_state(p, 0);   /* 0x45165e */
}

int player_msg(Player *p, uint32_t id, const uint32_t *args, uint32_t nargs)
{
    switch (id) {
    case 310:   /* 0x4547f2: no fidget for args[1] / 100 s (0x454b30 -> 0x4541d0 forced); the scripts hold her with
                 * 10000 while they steer her and let her go with -1 */
        if (nargs < 2) return 0;
        p->land = eko_arg_k(args[1], 0.01f);
        return 1;
    case 331:   /* 0x454621: walk at speed this frame; the scripts send it every tick of a DURING */
        if (nargs < 2) return 0;
        p->speed = (float)(int32_t)args[1];
        p->walk = 1;
        return 1;
    case 330:   /* 0x4545e7: the speed alone, when she is on the ground and not carrying (+0xc10) */
        if (nargs < 2) return 0;
        p->speed = (float)(int32_t)args[1];
        return 1;
    case 325:   /* 0x454296 */
        p->f29d = 1;
        return 1;
    case 339:   /* 0x4542a4, unless +0xbfc */
        if (!p->ride) p->hurry = 1;
        return 1;
    case 316:   /* 0x454638: [player, on] she follows the Ways when on == 1 */
        if (nargs < 2) return 0;
        p->way_mode = args[1] == 1;
        return 1;
    case 368:   /* 0x454999: her tool, 0..3 (else 0); also marks +0xbdc + tool and tells the HUD (0x459070) */
        if (nargs < 2) return 0;
        p->tool = args[1] <= 3 ? (int32_t)args[1] + 1 : 0;
        p->owned[p->tool] = 1;   /* 0x4549ca */
        return 1;
    }
    return 0;
}

int player_way_snap(const Ways *w, float pos[3], float dir[3])
{
    float d[3], pt[3], d2[3], pt2[3];
    if (!w || !way_query(w, pos, d, 1, pt, NULL) || !way_query(w, pt, d2, 1, pt2, NULL)) return 0;
    memcpy(pos, pt2, sizeof pt2);
    if (dir) memcpy(dir, d2, sizeof d2);
    return 1;
}

void player_face(Player *p, const float dir[3])
{
    float v[3] = { 0, 0, 1 };
    if (dir) v[0] = dir[0], v[2] = dir[2];
    float len = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);   /* 0x479bba: in float, y 0 */
    if (len > 0) {
        float k = 1.0f / len;
        v[0] = k * v[0], v[2] = k * v[2];
    }
    if (sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]) < 0.01f) v[0] = 1, v[2] = 0;   /* 0x4bb28c */
    memcpy(p->face, v, sizeof v);
    memcpy(p->face_to, v, sizeof v);   /* 0x479c4f */
    p->turn_left = 0;   /* 0x479c94 */
    ramp_reset(&p->slide);   /* 0x479b7b; and the ramps S+0xc0 and S+0x58 */
    ramp_reset(&p->move);
    p->sub = 0;         /* 0x479c6e */
    p->moving = p->no_input = 0;   /* 0x479e20 */
    p->half_turn = p->turn_wait = 0;   /* 0x479cb8, 0x479cbe */
    p->on_way = 0;      /* 0x479cb2 */
    p->slope[0] = 0, p->slope[1] = 1, p->slope[2] = 0;   /* 0x479c67 */
    p->sliding = 0;     /* 0x479c71 */
    p->slide_air = 0;   /* 0x479cac */
}

/* _CIacos (0x49f0f0) under the game's control word 0x007f: 0x4a57a5 keeps the precision bits, so (1 + x) (1 - x)
 * and its square root round to floats and only fpatan is wide: atan2(sqrt((1 + x)(1 - x)), x) at the x87's width */
double x87_acos(float x)
{
    float a = 1.0f + x, b = 1.0f - x;
    return atan2((double)sqrtf(a * b), (double)x);
}

/* 0x47ba50's frame of a direction v, row after row (up x v, up, v) with up = (0, 1, 0) (the cross product 0x4103d0)
 * and v's y taken as 0 in the third row, to a quaternion (x, y, z, w) by the inline code the smoothing also has
 * (docs/TOOLS.md §4): the trace (M8 + M4) + M0 first, x then being -M5 s; else the largest diagonal entry.
 * All at the game's 24-bit x87, in floats */
static void turn_quat(const float v[3], float q[4])
{
    const float up[3] = { 0.0f, 1.0f, 0.0f };
    const float M[9] = { up[1] * v[2] - up[2] * v[1], up[2] * v[0] - up[0] * v[2], up[0] * v[1] - up[1] * v[0],
                         up[0], up[1], up[2], v[0], 0.0f, v[2] };
    float tr = (M[8] + M[4]) + M[0];
    if (tr > 0) {
        float s = sqrtf(tr + 1.0f);
        q[3] = s * 0.5f;
        s = 0.5f / s;
        q[0] = -M[5] * s;   /* (M7 - M5) s with M7 = 0 */
        q[1] = (M[2] - M[6]) * s;
        q[2] = (M[3] - M[1]) * s;
        return;
    }
    static const int nxt[3] = { 1, 2, 0 };   /* 0x4cd908 */
    int i = M[4] > M[0] ? 1 : 0;
    if (M[8] > M[4 * i]) i = 2;
    int j = nxt[i], k = nxt[j];
    float s = sqrtf((M[4 * i] - (M[4 * k] + M[4 * j])) + 1.0f);
    q[i] = s * 0.5f;
    if (s != 0) s = 0.5f / s;
    q[3] = (M[3 * k + j] - M[3 * j + k]) * s;
    q[j] = (M[3 * i + j] + M[3 * j + i]) * s;
    q[k] = (M[3 * i + k] + M[3 * k + i]) * s;
}

/* 0x47ba50(dir, len): the time left S+0x140 and the length S+0x144 = len, dir's y set to 0, the quaternions of dir
 * (S+0x148) and of the facing at the call (S+0x158) */
void player_turn(Player *p, const float dir[3], float len)
{
    const float d[3] = { dir[0], 0.0f, dir[2] };
    turn_quat(d, p->turn_to);
    turn_quat(p->face, p->turn_from);
    p->turn_left = p->turn_len = len;   /* S+0x140, S+0x144 */
}

/* 0x47acf0, from the steering 0x47b9a0 each frame: the time left goes down by dt (not below 0); f = left / len; the
 * slerp from the facing's quaternion (or its negation, the dot product d = ((w w + z z) + y y) + x x below 0) to
 * dir's: with 1 - d > 0, theta = acos d (_CIacos) kept as a float, its sine unrounded until stored, and the weights
 * sin((1 - f) theta) / sin theta and sin(f theta) / sin theta, else 1 - f and f. The facing is the third row of the
 * conjugate's matrix (n = ((w w + z z) + y y) + x x, s = 2 / n), (xz + wy, 0, 1 - (xx + yy)) */
static void player_turn_tick(Player *p, float dt)
{
    if (!(p->turn_left > 0)) return;
    p->turn_left = p->turn_left - dt;
    if (p->turn_left < 0) p->turn_left = 0;
    float f = p->turn_left / p->turn_len;
    const float *t = p->turn_to, *q0 = p->turn_from;
    float d = ((t[3] * q0[3] + q0[2] * t[2]) + q0[1] * t[1]) + t[0] * q0[0], q[4];
    for (int i = 0; i < 4; i++) q[i] = d < 0 ? -q0[i] : q0[i];
    if (d < 0) d = -d;
    float a, b;
    if (1.0f - d > 0) {
        double th = x87_acos(d);
        float thf = (float)th, sn = (float)sin(th);
        a = (float)(sin((double)((1.0f - f) * thf)) / sn);
        b = (float)(sin((double)(thf * f)) / sn);
    } else
        a = 1.0f - f, b = f;
    float r[4];
    for (int i = 0; i < 4; i++) r[i] = a * t[i] + b * q[i];
    float X = -r[0], Y = -r[1], Z = -r[2], w = r[3];
    float n = ((w * w + Z * Z) + Y * Y) + X * X;
    float s = n == 0 ? 1.0f : 2.0f / n;
    float sX = s * X, sY = s * Y, sZ = s * Z;
    p->face[0] = sZ * X + w * sY;
    p->face[1] = 0;
    p->face[2] = 1.0f - (X * sX + sY * Y);
    ramp_reset(&p->move);   /* 0x47af58 */
}

void player_bumper(Player *p, const float end[3], const float mid[3], const float dir[3], float len)
{
    p->state = 3;       /* 0x453c50(3) */
    p->flying = 1;      /* +0xc14 */
    memcpy(p->fly_start, p->pos, sizeof p->fly_start);   /* +0xc = +0x240 here */
    memcpy(p->fly_end, end, sizeof p->fly_end);
    memcpy(p->fly_mid, mid, sizeof p->fly_mid);
    memcpy(p->fly_dir, dir, sizeof p->fly_dir);
    p->first_leg = 1;
    p->fly_t = 0;
    p->fly_len = len;
    /* 0x47d97e: turn to the target, flat, times 1 / its length when longer than 0, in 0.2 s (0x3e4ccccd), in floats */
    float to[3] = { end[0] - p->pos[0], 0, end[2] - p->pos[2] };
    float l = sqrtf(to[2] * to[2] + to[0] * to[0]);
    if (l > 0) {
        float k = 1.0f / l;
        to[0] = k * to[0], to[2] = to[2] * k;
    }
    player_turn(p, to, 0.2f);
    p->way_mode = 0;    /* 0x47d9f6 */
}

void player_fly(Player *p, const Ways *w, AnimCtl *c, float dt)
{
    if (!p->flying) return;
    anim_ctl_post(c, 47);
    float told = p->fly_t, tn = (float)((double)dt + p->fly_t);
    p->fly_t = tn;
    float u = (float)((double)tn / p->fly_len * 2.0);
    if (!(u < 1.0f)) {
        if (p->first_leg) {   /* 0x47d78f: at the middle; the second leg starts from 0, the rest of dt is lost */
            memcpy(p->pos, p->fly_mid, sizeof p->pos);
            p->first_leg = 0;
            p->fly_t = 0;
            player_turn_tick(p, dt);   /* 0x47b9a0 */
            return;
        }
        /* 0x47d7dc: the landing */
        p->flying = 0;
        memcpy(p->pos, p->fly_end, sizeof p->pos);
        p->state = 0;
        p->way_mode = 1;
        /* S+0x1c = S+0x10: what she faces now is what she wants. In state 0 her facing follows S+0x1c (the port's
         * walk sets it directly), so a turn still running stops here; live, the facing holds from the landing on */
        p->turn_left = 0;
        memcpy(p->face_to, p->face, sizeof p->face_to);
        c->nreq = 0, c->hold = 0, c->cur = -1;   /* slot 6, 0x4359d0 */
        anim_ctl_post(c, 27);
        return;
    }
    float P[4][3];
    memcpy(P[0], p->fly_start, sizeof P[0]);
    if (p->first_leg) {
        memcpy(P[1], p->fly_start, sizeof P[1]);
        memcpy(P[2], p->fly_mid, sizeof P[2]);
        memcpy(P[3], p->fly_end, sizeof P[3]);
    } else {
        memcpy(P[1], p->fly_mid, sizeof P[1]);
        memcpy(P[2], p->fly_end, sizeof P[2]);
        memcpy(P[3], p->fly_end, sizeof P[3]);
        /* 0x47d5db: the frame that comes within 0.15 s of the middle of the flight's time, counted in this leg, i.e.
         * 0.15 s before the landing. The Way there, ahead unless +0x29f flipped; its tangent against the target's
         * direction decides +0x29f, and she turns to it in 1 - u "seconds" */
        double half = (double)p->fly_len * 0.5;
        if (half - tn <= 0.15f && !(half - told <= 0.15f)) {
            p->reverse = !p->reverse;
            float pos[3] = { p->pos[0], p->pos[1], p->pos[2] }, dir[3], pt[3], tan[3] = { 0, 0, 0 };
            if (w) way_query(w, pos, dir, !p->reverse, pt, tan);   /* with no Way the original reads stale locals */
            double dot = ((double)tan[2] * p->fly_dir[2] + (double)tan[1] * p->fly_dir[1]) + (double)tan[0] * p->fly_dir[0];
            if (dot < 0) {
                for (int i = 0; i < 3; i++) tan[i] = (float)(tan[i] * -1.0);
                p->reverse = !p->reverse;
            }
            player_turn(p, tan, (float)(1.0 - u));
        }
    }
    way_curve_point((const float (*)[3])P, u, p->pos);
    player_turn_tick(p, dt);   /* 0x47b9a0(S, 0, 0, 0, 0) */
}

/* 0x40f660, then v . M: v turned by the quaternion (x, y, z, w), which need not be a unit one. The matrix is built
 * from the conjugate, with k = 2 / |q|²; out = v as a row times it */
static void quat_rotate(float qx, float qy, float qz, float qw, const float v[3], float out[3])
{
    float X = -qx, Y = -qy, Z = -qz;
    double n = (((double)qw * qw + (double)Z * Z) + (double)Y * Y) + (double)X * X;
    double k = n == 0 ? 1.0 : 2.0 / n;
    float kx = (float)(k * X), ky = (float)(k * Y);
    double kz = k * Z;
    float wx = (float)((double)kx * qw), wy = (float)((double)ky * qw), wz = (float)(kz * qw);
    float xx = (float)((double)kx * X), xy = (float)((double)ky * X), xz = (float)(kz * X);
    float yy = (float)((double)ky * Y), yz = (float)(kz * Y), zz = (float)(kz * Z);
    float M[3][3] = {
        { (float)(1.0 - ((double)zz + yy)), (float)((double)xy + wz), (float)((double)xz - wy) },
        { (float)((double)xy - wz), (float)(1.0 - ((double)zz + xx)), (float)((double)yz + wx) },
        { (float)((double)xz + wy), (float)((double)yz - wx), (float)(1.0 - ((double)xx + yy)) } };
    float r[3];
    for (int c = 0; c < 3; c++)
        r[c] = (float)(((double)M[0][c] * v[0] + (double)M[2][c] * v[2]) + (double)M[1][c] * v[1]);
    memcpy(out, r, sizeof r);
}

/* 0x47a020 (old, new, k, out), off a Way: the facing turns from old toward new. Nearly the same (cos > 0.9999): the
 * lerp by k, normalized. Else about new x old ((0, 1, 0) when they are opposite) by the angle times dt k 15, at most
 * the angle: the quaternion takes the unnormalized axis times sin of half that */
static void turn_rate(const float old[3], const float nw[3], float k, float dt, float out[3])
{
    float d = (float)(((double)old[0] * nw[0] + (double)nw[2] * old[2]) + (double)nw[1] * old[1]);
    if (d > 0.9998999834060669f) {
        double a = 1.0 - k;
        float r[3];
        for (int i = 0; i < 3; i++) r[i] = (float)(a * old[i] + (double)k * nw[i]);
        normalize3(r);
        memcpy(out, r, sizeof r);
        return;
    }
    float ax[3] = { 0, 1, 0 };
    if (!(d < -0.9998999834060669f)) {   /* 0x4103d0: new x old */
        ax[0] = (float)((double)nw[1] * old[2] - (double)nw[2] * old[1]);
        ax[1] = (float)((double)nw[2] * old[0] - (double)nw[0] * old[2]);
        ax[2] = (float)((double)nw[0] * old[1] - (double)nw[1] * old[0]);
    }
    double a = atan2(sqrt(fabs(1.0 - (double)d * d)), d);
    float af = (float)a;
    double step = a * dt * k * 15.0;   /* 0x4bbdf0 */
    if (!(step <= af)) step = af;
    double h = step * 0.5, sh = sin(h);
    float q[3] = { (float)(sh * ax[0]), (float)(sh * ax[1]), (float)(sh * ax[2]) };
    quat_rotate(q[0], q[1], q[2], (float)cos(h), old, out);
}

/* 0x47a260 (flag 0, dir NULL, from state 0 by 0x47b9a0): the input into her facing, the ramp's target and the
 * flags S+0x12a / S+0x12b. Returns early during the half turn */
static void steer_input(Player *p, const Ways *w, const PlayerIn *in, float dt)
{
    float x = 0, y = 0;
    if (p->in_on && in) y = in->y, x = in->x;   /* 0x47a29c: 2 or 3, then 0 or 1 */
    double turn_len = in ? in->turn_len : 0;
    if (p->turn_wait > 0) p->turn_wait = (float)((double)p->turn_wait - dt);
    if (p->half_turn > 0) {
        float t = (float)((double)p->half_turn - dt);
        p->half_turn = t;
        double h;
        if (t > 0) {   /* 0x47a576: the turn so far, (1 - t / len) pi about y */
            h = (1.0 - t / turn_len) * 3.1415998935699463 * 0.5;
            quat_rotate(0, (float)sin(h), 0, (float)cos(h), p->base_dir, p->face_to);
            memcpy(p->face, p->face_to, sizeof p->face);
            return;
        }
        /* 0x47a353: the end, half a turn from where it began; she faces the other way along the Way */
        h = 1.5707999467849731;
        quat_rotate(0, (float)sin(h), 0, (float)cos(h), p->base_dir, p->face_to);
        memcpy(p->face, p->face_to, sizeof p->face);
        p->reverse = !p->reverse;
        memcpy(p->base_dir, p->face_to, sizeof p->base_dir);
        if (in && in->ctl && in->cur_anim != 0x3f7) in->ctl->nreq = 0, in->ctl->hold = 0, in->ctl->cur = -1;
        p->turn_wait = (float)(turn_len * 1.25f);
    }
    /* 0x47a48c: the Way at her drawn position (+0xc, the feet here), ahead unless +0x29f; the query also moves that
     * position's y onto the Way, which the physics overwrites */
    p->on_way = 0;
    float dir[3] = { 0, 0, 0 }, tan[3];
    if (p->way_mode && w) {
        float pos[3] = { p->pos[0], p->pos[1], p->pos[2] };
        if (way_query(w, pos, dir, !p->reverse, NULL, tan)) {
            if (p->f29d) memcpy(dir, tan, sizeof dir);   /* 0x47a4d7 */
            for (int i = 0; i < 3; i++) p->walk_dir[i] = p->reverse ? -tan[i] : tan[i];   /* 0x47a4fb, 0x47a50f */
            if (p->auto_run) {   /* 0x47a53f: always on, the way she faces in the dead zone */
                if (x > 0.2f) x = 1;
                else if (x < -0.2f) x = -1;
                else x = p->reverse ? -1.0f : 1.0f;
            }
            memcpy(p->base_dir, tan, sizeof p->base_dir);   /* 0x47a661 */
            int stop = 0;
            if (x > 0.1f) {   /* forward along the Way: turns her round when she faces back */
                if (p->turn_wait > 0 && p->reverse) stop = 1;
                else if (p->reverse && !(p->half_turn > 0)) p->half_turn = (float)turn_len;   /* 0x47a6b8 */
            } else if (x < -0.1f) {
                if (p->turn_wait > 0 && !p->reverse) stop = 1;
                else if (!p->reverse && !(p->half_turn > 0)) p->half_turn = (float)turn_len;
            } else stop = 1;
            if (stop) {   /* 0x47a85b */
                x = 0;
                p->face[0] = p->face[1] = p->face[2] = 0;
            }
            /* 0x47a6df, 0x47a716: with the stick outside the half turn, and while a push runs (S+0x110, 0x47a703) */
            if ((x != 0 && !(p->half_turn > 0)) || p->push_t > 0) memcpy(p->face_to, tan, sizeof p->face_to);
            if (p->walk)   /* 0x47a73a: a walk faces her the way she goes, the tangent turned by the speed's sign */
                for (int i = 0; i < 3; i++)
                    p->face_to[i] = (p->speed > 0 && p->reverse) || (p->speed < 0 && !p->reverse) ? -tan[i] : tan[i];
            p->on_way = 1;   /* 0x47a7d3 */
            y = 0;
        }
    }
    p->moving = 0, p->no_input = 0;   /* 0x47a7e2 */
    if (y == 0 && x == 0) {   /* 0x47a895 */
        if (p->auto_run) p->move.target = p->move.full, p->moving = 1;
        else p->move.target = 0, p->no_input = 1;
        return;
    }
    float ang = (float)(3.141160011291504 - atan2(x, y));   /* 0x47a8ca: fpatan(x, y) */
    if (in && in->cam_at && in->cam_eye) {   /* 0x47a91e: S+0x13c (the look kept) is never set here */
        p->cam_dir[0] = (float)((double)in->cam_at[0] - in->cam_eye[0]);
        p->cam_dir[1] = 0;
        p->cam_dir[2] = (float)((double)in->cam_at[2] - in->cam_eye[2]);
        normalize3(p->cam_dir);
    }
    float old[3] = { p->face[0], p->face[1], p->face[2] };
    if (p->cam_dir[0] != 0 || p->cam_dir[2] != 0) {   /* 0x47aa14: the camera's look turned by the stick's angle */
        double h = ang * 0.5;
        quat_rotate(0, (float)sin(h), 0, (float)cos(h), p->cam_dir, p->face);
    }
    if (p->on_way)   /* 0x47ab61: toward the Way's point ahead, or the facing during the half turn */
        memcpy(p->face, p->half_turn > 0 ? p->face_to : dir, sizeof p->face);
    double m = sqrt((double)y * y + (double)x * x);
    p->mag = (float)m;
    if (m > 1.0f) p->mag = 1;
    double la = sqrt(((double)p->face[2] * p->face[2] + (double)p->face[1] * p->face[1]) + (double)p->face[0] * p->face[0]);
    double lb = sqrt(((double)old[0] * old[0] + (double)old[1] * old[1]) + (double)old[2] * old[2]);
    double c = (((double)p->face[2] * old[2] + (double)old[1] * p->face[1]) + (double)old[0] * p->face[0]) / (lb * la);
    float half = (float)((c + 1.0) * 0.5);   /* 0x47ac2e */
    if (p->auto_run) p->move.target = p->move.full;
    else p->move.target = (float)((double)p->move.full * p->mag * half);
    if (!p->on_way) turn_rate(old, p->face, p->mag, dt, p->face);
    p->face[1] = 0;
    normalize3(p->face);
    p->moving = 1;   /* 0x47acc4 */
}

/* 0x47b460: the input ramp's states S+0xc. 0 standing: a move starts the ramp (1); 1: held, 2, else it stops (3);
 * 2 moving: let go stops it (3); 3 stopping: a move starts it again (2), else 0. 4..6 need S+0x12c, which nothing
 * the port runs sets */
static void move_states(Player *p)
{
    switch (p->sub) {
    case 0:
        if (p->moving) ramp_start(&p->move), p->sub = 1;
        break;
    case 1:
        if (p->moving) p->sub = 2;
        else p->sub = 3, ramp_stop(&p->move);
        break;
    case 2:
        if (!p->moving) p->sub = 3, ramp_stop(&p->move);
        break;
    case 3:
        if (p->moving) ramp_start(&p->move), p->sub = 2;
        else p->sub = 0;
        break;
    }
}

/* 0x47b350: while S+0x110 runs, the push points back from her facing (on a Way along it, forward with +0x29f), its
 * ramp turns down once at full speed (mode 2) and steps; at 0 its direction is cleared */
static void push_steer(Player *p, float dt)
{
    Ramp *r = &p->push;
    if (!(p->push_t > 0)) {
        r->dir[0] = r->dir[1] = r->dir[2] = 0;
        return;
    }
    p->push_t = (float)((double)p->push_t - dt);
    int neg = 1;
    if (p->on_way) {
        memcpy(r->dir, p->walk_dir, sizeof r->dir);
        neg = !p->reverse;
    } else memcpy(r->dir, p->face, sizeof r->dir);   /* 0x44caf0: S+0x10 */
    if (neg)
        for (int i = 0; i < 3; i++) r->dir[i] = (float)(r->dir[i] * -1.0f);
    if (r->mode == 2) {   /* 0x47b405: S+0xec */
        r->target = 0;
        ramp_stop(r);
    }
    ramp_update(r, dt, 1);
}

void player_push(Player *p, const float dir[3], float len)
{
    if (p->push_t > 0) return;
    Ramp *r = &p->push;
    r->target = r->full;   /* S+0xd0 = S+0xd4 */
    ramp_start(r);
    if (dir) memcpy(r->dir, dir, sizeof r->dir);
    else r->dir[0] = r->dir[1] = r->dir[2] = 0;
    normalize3(r->dir);
    double l = sqrt(((double)r->dir[2] * r->dir[2] + (double)r->dir[1] * r->dir[1]) + (double)r->dir[0] * r->dir[0]);
    if (l < 0.01f) r->dir[0] = 0, r->dir[1] = -1.0f, r->dir[2] = 0;
    p->push_t = len;
}

void player_hurt_lock(Player *p, float t, int force)
{
    if (t > p->hurt_lock || force) p->hurt_lock = t;
}

void player_timers(Player *p, float dt)
{
    if (p->loss_guard > 0) p->loss_guard = (float)((double)p->loss_guard - dt);   /* 0x451820 */
    if (p->catch_lock > 0) p->catch_lock = (float)((double)p->catch_lock - dt);   /* 0x45204e ([0x545160] clear) */
    if (p->hurt_lock > 0) p->hurt_lock = (float)((double)p->hurt_lock - dt);      /* 0x451845 */
}

void player_wade_tick(Player *p, float dt)
{
    if (p->wade > 0) p->wade = (float)((double)p->wade - dt);   /* 0x4521e9 */
}

void player_catch_mode(Player *p, int on)
{
    p->catch_on = (uint8_t)(on != 0);
    p->catch_t = 0;
    if (on) p->chirp_t = 0;
    else p->catch_lock = 0.5f;
}

void player_catch(Player *p, const CatchHost *h, int pressed, float dt)
{
    if (!p->catch_on) return;
    if (pressed) {   /* 0x484210(2) on her table */
        h->caught(h->ctx);
        h->sound(h->ctx, 0x5e);
        if (!(p->catch_t > 0) && !p->ride) {
            int32_t r = p->reverse ? REQ_CATCH_REV : REQ_CATCH;
            h->post(h->ctx, r);
            p->catch_t = (float)h->len(h->ctx, r);
        }
    }
    if (p->catch_t > 0) p->catch_t = (float)((double)p->catch_t - dt);
    p->chirp_t = (float)((double)p->chirp_t - dt);
    if (!(p->chirp_t > 0)) {   /* 0x454e13 */
        p->chirp_t = (float)(((double)(int32_t)crt_rand() / 32767.0 + p->chirp_t) + 4.5f);
        h->sound(h->ctx, 0x3c);
    }
}

void player_params(Player *p)
{
    /* 0x47b8d9: x 1.5 (0x4bbdec) with the shoe first, else halved */
    p->move.full = p->boost > 0 ? (float)((double)MOVE_FULL * 1.5f)
                   : p->catch_on || p->wade > 0 || p->hurry ? (float)((double)MOVE_FULL * 0.5f) : MOVE_FULL;
    p->push.full = PUSH_FULL, p->push.t_up = PUSH_UP, p->push.t_down = PUSH_DOWN;
}

void player_steer(Player *p, const Ways *w, const PlayerIn *in, float dt)
{
    /* 0x453370: the input steers her unless the push S+0x110 runs, the hold +0x278 or a scripted walk, or a catch's
     * clip in the catch mode (+0xd1c); the jump also waits in the catch mode, for the wade +0xd30 and +0x27c */
    p->in_on = in && !(p->push_t > 0) && !(p->land > 0) && !p->walk;
    if (p->catch_on && p->catch_t > 0) p->in_on = 0;
    int jump_on = p->in_on && !p->catch_on && !(p->wade > 0) && !(p->catch_lock > 0);   /* 0x4533e2 */
    p->auto_run = p->ride == 2 || p->boost > 0;   /* 0x45342b: S+0x12f, for 0x47b9a0 */
    player_params(p);   /* 0x47b9a0's 0x47b8c0 */
    if (!p->in_on) {   /* 0x479e20; S+0x180 is 0 here */
        p->moving = p->no_input = 0;
        p->sub = 0;
    }
    steer_input(p, w, in, dt);   /* 0x47a260 */
    player_turn_tick(p, dt);     /* 0x47acf0 */
    if (p->on_way) {             /* 0x47b070 */
        if (p->half_turn > 0) ramp_reset(&p->move);
        else {
            memcpy(p->move.dir, p->face, sizeof p->move.dir);
            memcpy(p->face, p->face_to, sizeof p->face);
        }
    } else if (!(p->turn_left > 0))
        memcpy(p->move.dir, p->face, sizeof p->move.dir);
    slide_steer(p, dt);          /* 0x47b140 */
    push_steer(p, dt);           /* 0x47b350 */
    move_states(p);              /* 0x47b460 */
    ramp_update(&p->move, dt, 1);   /* 0x47b590; +0x3c4 (0x483160(0.25)) is not ported */
    float v[3];
    steer_velocity(p, dt, v);    /* 0x47b5c0, then 0x454f00 */
    /* 0x453491: the jumper, unless +0x280 holds it (0 here): the button counts while the input steers her */
    /* 0x45350b: in the flight (+0xbfc = 2) it counts unless the hold +0x278 runs or the catch mode is on. While
     * +0x280 holds it (tool 4's take-off and landing) the jumper waits and adds nothing */
    float jdy = 0;
    if (p->jump_hold > 0)
        p->jump_hold = (float)((double)p->jump_hold - dt);   /* 0x453573 */
    else {
        if (p->bounce > 0 && p->on_ground) {   /* 0x4534dd: type 26's bounce, 0x44d150(1): a big jump, forced */
            p->jump.fall = 0, p->jump.long_fall = 0;
            jump_start(p, 1, dt);
            p->jump.forced = 1;
        }
        int allowed = jump_on || (p->ride == 2 && !p->catch_on && !(p->land > 0));
        jump_update(p, allowed && in && in->jump, allowed, dt);
        jdy = p->jump.dy;
    }
    /* 0x453585: the jumper's vector (0, rise, 0) plus the steering velocity, then along the Way */
    p->step[0] = (float)(0.0 + v[0]), p->step[1] = (float)((double)jdy + v[1]), p->step[2] = (float)(0.0 + v[2]);
    if (p->on_way) {   /* 0x4535bb: in floats, +0x3ec x +0x2a0 rounded first (the x87 at 24 bits) */
        float ds = dt * p->speed;
        for (int i = 0; i < 3; i++) p->step[i] = ds * p->walk_dir[i] + p->step[i];
    }
}

/* 0x47d080: standing. +0x270 counts the seconds; past 3 she fidgets, when nothing holds her: the global
 * [0x5349b4]+8 (messages 1172/1173), the hold +0x278 (message 310), +0x29e, +0xd18 (posts 48 instead), the wade +0xd30
 * (posts 0, 0x47d107). The frame that crosses
 * 3 s draws rand() % 3 (0: a voice, sound 0x6f queued through 0x456200) and then picks the fidget by her tool with
 * 0x41ffd0 (rand() % n). The fidget is posted every frame until 3 + twice its length, then the count starts over */
static void player_idle(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t t)
{
    int first = !(p->idle > 3.0f);
    p->idle += dt;
    if (!(p->idle > 3.0f) || p->land > 0 || p->hurry || p->catch_on || p->wade > 0) {   /* 0x47d294, through the identity 0x47d3c0 */
        anim_ctl_post(c, p->catch_on ? REQ_STAND_D18 : p->hurry ? REQ_STAND_HURRY : REQ_STAND);
        return;
    }
    if (first) {
        p->pick_seed = crt_rand_seed();
        p->picked = t;
        if (crt_rand() % 3 == 0) her_sound(p, 0x6f);   /* 0x47d13d: her voice, 2D */
        switch (p->tool) {
        case 1: p->fidget = crt_rand() % 2 ? 2 : 1; break;
        case 2: { uint32_t r = crt_rand() % 4; p->fidget = r == 1 ? 1 : r == 2 ? 2 : 3; break; }
        case 3: { uint32_t r = crt_rand() % 4; p->fidget = r == 1 ? 1 : r == 2 ? 2 : 4; break; }
        case 4: p->fidget = (int32_t)(crt_rand() % 3); break;
        }
    }
    double len = 10000;   /* 0x4bc05c, when +0x7f8 is out of 0..4 */
    if (p->fidget >= 0 && p->fidget <= 4) {
        anim_ctl_post(c, REQ_FIDGET + p->fidget);
        len = anim_ctl_len(c, s, m, REQ_FIDGET + p->fidget, 0);
    }
    if (!(len + len + 3.0 > p->idle)) p->idle = 0;   /* 0x47d274 */
}

/* 0x435c50 (r, v): when her animation is request r's, its speed becomes its length / v, keeping the phase */
static void anim_rescale(const AnimCtl *c, InsAnimState *s, const InsModel *m, int32_t r, float v, float now)
{
    if (r < 0 || (uint32_t)r >= c->ntable) return;
    int32_t a = c->table[r].anim[0];
    if (!anim_valid(s, m, a) || s->slot[0] != a) return;
    double L = anim_len(s, m, a);
    double ph = ((double)now - s->start) / (L / s->speed);
    s->speed = (float)(L / v);
    s->start = (float)((double)now - L / s->speed * ph);
}

static void ctl_reset(AnimCtl *c) { c->nreq = 0, c->hold = 0, c->cur = -1; }   /* slot 6, 0x4359d0 */

/* 0x47c710 for the free state (+0x5f8 state 2, +0x6e4 = 0). A scripted walk posts its pace and is not standing.
 * Otherwise the input's state S+0xc (+0x658) decides: 0 standing (+0x7f4 = -1); 1 and 3 nothing posted (-1); 2 the
 * walk by the pace p (+0x298, or the stick's +0x760 when +0x2a0 is set) in 0.1..1, against 0.6 (2 with +0x29e):
 * from -1 the start, 3 (5 hurried) or 9 above, to 4 or 10; walking (4), 10 once above and the start's clip (1001)
 * is over, else the walk 4 (6) at the speed of p + 0.5; running (10), back to the walk below 0.4 (once the clip is
 * not 1003), else 10 at the speed of p. During the half turn 15 (18) or 16 first. The catch mode +0xd18 (type 320's,
 * src/swarm.c) walks as a hurried walk with its own requests: the start 51, the walk 52 (its speed by p + 0.5), 53
 * in the half turn, 52 for a scripted walk. The wade +0xd30 > 0 (type 325's, after the catch mode, before +0x29e) as
 * well: the start 7, the walk 8 (its speed by p + 0.5, +0x7f0), 19 in the half turn, 8 for a scripted walk. The shoe
 * +0xd24 (type 24) sets the pace to 1 and has its own run: the start 13, the run 14 (not rescaled), 17 in its half turn */
static int player_ground(Player *p, AnimCtl *c, InsAnimState *s, const InsModel *m, float now)
{
    if (p->walk) {
        float pace = fabsf(p->speed) / p->speed_ref;
        anim_ctl_post(c, p->catch_on ? REQ_D18_WALK : p->wade > 0 ? REQ_WADE : p->hurry ? REQ_HURRY_WALK :
                      pace < 0.4f ? REQ_WALK : REQ_RUN);   /* 0x47c77d .. 0x47c7f5 */
        return 0;
    }
    switch (p->sub) {
    case 0: p->gait = -1; return 1;
    case 1: case 3: p->gait = -1; return 0;
    case 2: break;
    default: return p->sub > 6;
    }
    int wade = p->wade > 0;
    float thr = p->hurry || wade || p->catch_on ? 2.0f : 0.6f;
    int32_t walk = p->catch_on ? REQ_D18_WALK : wade ? REQ_WADE : p->hurry ? REQ_HURRY_WALK : REQ_WALK;
    float pace = p->speed == 0 ? p->pace : p->mag;
    if (pace < 0.1f) pace = 0.1f;
    else if (pace > 1.0f) pace = 1;
    int boost = p->boost > 0;
    if (boost) pace = 1;   /* 0x47c883 */
    int32_t cur = s->slot[0];
    if (p->half_turn > 0) {   /* 0x47c89e */
        if (p->gait == -1) anim_ctl_post(c, 15);
        if (p->gait == -1 || p->gait == 4) anim_ctl_post(c, p->catch_on ? REQ_D18_TURN : wade ? REQ_WADE_TURN : p->hurry ? 18 : 15);
        else if (p->gait == 10) anim_ctl_post(c, boost ? 17 : 16);   /* 0x47c8d4 */
    }
    if (p->gait == -1) {   /* 0x47cdec */
        if (!(pace < thr)) anim_ctl_post(c, boost ? 13 : 9), p->gait = 10;   /* 0x47cdfb */
        else anim_ctl_post(c, p->catch_on ? REQ_D18_START : wade ? REQ_WADE_START : p->hurry ? 5 : 3), p->gait = 4;
        return 0;
    }
    if (p->gait == 4) {   /* 0x47cabc */
        if (pace > thr && cur != 0x3e9) {
            ctl_reset(c);
            anim_ctl_post(c, boost ? 14 : REQ_RUN);   /* 0x47caf5 */
            p->gait = 10;
            return 0;
        }
        if (cur == 0x3f3) ctl_reset(c), anim_ctl_post(c, walk);
        float k = (float)((double)pace + 0.5f);
        if (k > 1.0f) k = 1;
        if ((cur == 0x400 && !p->hurry) || (cur == 0x40f && !p->catch_on) || (cur == 0x411 && !wade))
            ctl_reset(c), anim_ctl_post(c, REQ_WALK);
        else if (cur == 0x3ea && (p->catch_on || wade || p->hurry))
            ctl_reset(c), anim_ctl_post(c, walk);   /* 0x47cc58 .. 0x47ccfc */
        int32_t r = walk;
        anim_ctl_post(c, r);
        anim_rescale(c, s, m, r, (float)(anim_ctl_len(c, s, m, r, 0) / k), now);   /* +0x7e8, +0x7e4 */
        return 0;
    }
    if (p->gait == 10) {   /* 0x47c981 */
        if ((pace < 0.4f && cur != 0x3eb) || p->hurry || p->catch_on || wade) {
            ctl_reset(c);
            anim_ctl_post(c, walk);
            p->gait = 4;
            return 0;
        }
        if (boost) {   /* 0x47c9d8: the boosted run, not rescaled */
            anim_ctl_post(c, 14);
            return 0;
        }
        anim_ctl_post(c, REQ_RUN);
        anim_rescale(c, s, m, REQ_RUN, (float)(anim_ctl_len(c, s, m, REQ_RUN, 0) / pace), now);   /* +0x7e0 */
    }
    return 0;
}

/* 0x47cf10, while the jumper is not on the ground or the slide's ramp (+0x6e4) runs, which on the ground counts as
 * falling: rising 20; falling 21, or 22 from a ledge (J+0x4d), and the frame she lands 23 (11 while she steers,
 * +0x658 = 2, or 12 with the shoe +0xd24), unless she
 * slides or the floor was steep (+0x28c; the carry +0x2a5 is not modelled); the long fall's landing 25 (it also sets
 * +0x2fc, the hurt in the next update: view.c fall_hurt); nothing once landed. It clears +0x28c. Never standing */
static int player_air(Player *p, AnimCtl *c)
{
    int32_t st = p->jump.state;
    if (p->slide.speed != 0 && p->on_ground) st = 3;   /* 0x47cf42 */
    p->gait = -1;   /* +0x7f4 */
    uint8_t steep = p->steep;
    p->steep = 0;   /* 0x47cf75, 0x47d05c */
    switch (st) {
    case 0: case 1:
        anim_ctl_post(c, 20);
        break;
    case 3:
        /* 0x47cfac: the landing is 23 standing, 11 while she steers (+0x658 = 2), 12 with the shoe (+0xd24) */
        if (p->on_ground && p->slide.speed == 0 && !steep)
            anim_ctl_post(c, p->sub != 2 ? 23 : p->boost > 0 ? 12 : 11);
        else anim_ctl_post(c, p->jump.ledge ? 22 : 21);
        break;
    case 4:
        /* 0x47d006: 25 and +0x2fc on the ground when +0xd28 and +0xd2c are 0 */
        if (p->on_ground && !(p->bounce > 0) && !(p->shield > 0)) anim_ctl_post(c, 25), p->fall_hurt = 1;
        else anim_ctl_post(c, 21);
        break;
    }
    return 0;
}

void player_update(Player *p, AnimCtl *c, InsAnimState *s, const InsModel *m, float dt, int32_t vm_time, float now)
{
    /* the hold +0x278 counts down at 0x452019, before the tools and her state's frame: the caller does it */
    /* 0x47c6c0 -> 0x47d320: 0x47c710 with the jumper on the ground, else 0x47cf10. Standing when the choice says so,
     * she is on the ground (+0x26c), +0x25c = 0 and no tool is in use (0x454150); otherwise the count starts over
     * (0x47d310). In the bumper flight (+0x25c = 3) 0x47d320 still runs: the jumper stays on the ground there */
    int stand = 0;
    if (p->state == 2) {   /* 0x47c6ea: in a loss 0x47d3a0 in its place, which asks for 47 for kind 4 (the whirlwind's) */
        if (p->loss_kind == 4) anim_ctl_post(c, 47);
    } else
        stand = p->jump.state == 2 && p->slide.speed == 0 ? player_ground(p, c, s, m, now) : player_air(p, c);   /* 0x47d320 */
    if (stand && p->on_ground && p->state == 0) player_idle(p, c, s, m, dt, vm_time);
    else p->idle = 0;
    if (p->keys_down) p->idle = 0;   /* 0x47d382: 0x454150, any of her actions 0..3, 6, 4 down */
    p->speed = 0;   /* 0x452ded */
    p->walk = p->hurry = p->f29d = 0;
}
