/* player.c - the player class (type 1), the part that chooses her animation request (player.h, FORMAT_ANI.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "player.h"
#include "crtrand.h"
#include "way.h"

/* the requests of her table 0x4d1358 that this file posts */
enum {
    REQ_STAND = 0, REQ_STAND_HURRY = 1, REQ_WALK = 4, REQ_HURRY_WALK = 6, REQ_WADE = 8, REQ_RUN = 10,
    REQ_FIDGET = 41, REQ_STAND_D18 = 48, REQ_D18_WALK = 52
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

/* 0x44cb90: the parameter set; +0xbfc = 2 (not modelled) would make vmax 0 */
static void jump_params(Jumper *j, int32_t set)
{
    j->set = set;
    if (set == 0) j->time = JUMP_TIME, j->c38 = JUMP_SPAN0, j->height = JUMP_HEIGHT0;
    else if (set == 1) j->time = JUMP_TIME, j->c38 = JUMP_SPAN1, j->height = JUMP_HEIGHT1;
    j->vmax = JUMP_VMAX;
}

/* 0x44cbf0: the rise from the start of the parabola, at t = -span / time / 2 (span = 0.75 of J+0x38) */
static void jump_rise_start(Jumper *j)
{
    double span = (double)j->c38 * 0.75f;   /* 0x4bc4f0 */
    j->ledge = 0;
    j->y = 0, j->vy = 0;
    j->below = 0;
    j->span = (float)span;
    j->t = (float)(span / j->time * -0.5f);   /* 0x4bc4ec */
}

/* 0x44cc20: the fall from the top, t = 0, over a longer span (1.25 of J+0x38) */
static void jump_fall_start(Jumper *j, uint8_t ledge)
{
    j->span = (float)((double)j->c38 * 1.25f);   /* 0x4bc14c */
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
    float tn = (float)((double)dt + j->t);
    j->t = tn;
    double xe = tn / ((double)j->span / j->time * 0.5f);
    float x = (float)xe;
    double y = -(xe * x) * j->height + j->height;
    if (!(tn < 0) && j->state == 1) {
        j->state = 3;
        jump_fall_start(j, 0);
        y = j->height;
    }
    if (!(x < 1.0f)) {
        double v = (double)x - 1.0f;
        if (v > 0.5f) v = 0.5f;
        double sp = ((double)j->vmax - j->vy) * (v + v) + j->vy;
        j->dy = (float)-(sp * dt);
        j->below = 1;
    } else {
        j->dy = (float)(y - j->y);
        j->below = 0;
    }
    j->vy = (float)-((double)j->dy / dt);
    j->y = (float)y;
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

/* 0x44d0d0: a jump starts now: one step of the frame's dt, the voice (0x48 + rand() % 6, not played) */
static void jump_start(Jumper *j, int32_t set, float dt)
{
    jump_params(j, set);
    j->state = 0;
    jump_rise_start(j);
    jump_step(j, dt);
    j->ready = 0;
}

int player_jump_msg(Player *p, AnimCtl *c, uint32_t kind, float dt)
{
    c->nreq = 0, c->hold = 0, c->cur = -1;   /* slot 6, 0x4359d0; +0x2fc = 0 */
    if (kind > 1) return 0;
    if (kind == 0) p->land = 0;   /* 0x4541d0(0, forced) */
    p->jump.fall = 0, p->jump.long_fall = 0;   /* 0x44d150 */
    jump_start(&p->jump, kind == 0 ? 1 : 0, dt);
    p->jump.forced = 1;
    /* kind 0 also queues sound 7 */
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
            jump_start(j, 0, dt);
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
            double x = -0.1f / ((double)j->span / j->time * 0.5f);
            j->t = -0.1f;
            j->y = (float)(-(x * x) * j->height + j->height);
        }
        jump_step(j, dt);
        if (p->on_ground && j->t > -0.1f) {
            j->forced = 0;
            j->state = 5;
        }
        return;
    case 3:
        j->forced = 0;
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
        if (p->on_ground) {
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
    double d = (double)y_before - p->pos[1];
    if (d > 0) p->jump.fall = (float)(d + p->jump.fall);
    p->jump.rise = (float)(((double)p->pos[1] - y_before) + p->jump.rise);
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
}

void player_start(Player *p)
{
    p->idle = 0;        /* 0x45148d -> 0x47d310 */
    p->land = 0.5f;     /* 0x4514a7 */
    p->speed = 0;       /* 0x4514bd */
    p->walk = 0;        /* 0x4514c3 */
}

int player_msg(Player *p, uint32_t id, const uint32_t *args, uint32_t nargs)
{
    switch (id) {
    case 310:   /* 0x4547f2: no fidget for args[1] / 100 s (0x454b30 -> 0x4541d0 forced); the scripts hold her with
                 * 10000 while they steer her and let her go with -1 */
        if (nargs < 2) return 0;
        p->land = (float)(int32_t)args[1] * 0.01f;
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
        p->hurry = 1;
        return 1;
    case 316:   /* 0x454638: [player, on] she follows the Ways when on == 1 */
        if (nargs < 2) return 0;
        p->way_mode = args[1] == 1;
        return 1;
    case 368:   /* 0x454999: her tool, 0..3 (else 0); also marks +0xbdc + tool and tells the HUD (0x459070) */
        if (nargs < 2) return 0;
        p->tool = args[1] <= 3 ? (int32_t)args[1] + 1 : 0;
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
    double len = sqrt((double)v[0] * v[0] + (double)v[2] * v[2]);
    if (len > 0) {
        double k = 1.0 / len;
        v[0] = (float)(k * v[0]), v[2] = (float)(k * v[2]);
    }
    if (sqrt((double)v[0] * v[0] + (double)v[2] * v[2]) < 0.01f) v[0] = 1, v[2] = 0;   /* 0x4bb28c */
    memcpy(p->face, v, sizeof v);
    p->turn_left = 0;   /* 0x479c94 */
}

/* The turn keeps the yaw quaternions of the facing at the call (S+0x158) and of dir (S+0x148, by the frame 0x4103d0
 * builds with up = (0, 1, 0)) and slerps them on the shorter arc, which for two yaws is the angle turned evenly */
void player_turn(Player *p, const float dir[3], float len)
{
    double a0 = atan2(p->face[0], p->face[2]), a1 = atan2(dir[0], dir[2]), d = a1 - a0;
    while (d > M_PI) d -= 2 * M_PI;
    while (d < -M_PI) d += 2 * M_PI;
    p->turn_from = a0, p->turn_delta = d;
    p->turn_left = p->turn_len = len;   /* S+0x140, S+0x144 */
}

/* 0x47acf0, from the steering 0x47b9a0 each frame: the time left goes down by dt (not below 0), and the facing is
 * the slerp at 1 - left / len */
static void player_turn_tick(Player *p, float dt)
{
    if (!(p->turn_left > 0)) return;
    p->turn_left = (float)((double)p->turn_left - dt);
    if (p->turn_left < 0) p->turn_left = 0;
    double s = p->turn_len > 0 ? (double)(float)((double)p->turn_left / p->turn_len) : 0;
    double a = p->turn_from + (1 - s) * p->turn_delta;
    p->face[0] = (float)sin(a), p->face[1] = 0, p->face[2] = (float)cos(a);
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
    p->on_ground = 0;
    /* 0x47d97e: turn to the target, flat, normalized when longer than 0, in 0.2 s */
    float to[3] = { (float)((double)end[0] - p->pos[0]), 0, (float)((double)end[2] - p->pos[2]) };
    double l = sqrt((double)to[2] * to[2] + (double)to[0] * to[0]);
    if (l > 0) {
        double k = 1.0 / l;
        to[0] = (float)(k * to[0]), to[2] = (float)(k * to[2]);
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
        p->on_ground = 1;
        /* S+0x1c = S+0x10: what she faces now is what she wants. In state 0 her facing follows S+0x1c (the port's
         * walk sets it directly), so a turn still running stops here; live, the facing holds from the landing on */
        p->turn_left = 0;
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

void player_steer(Player *p, const Ways *w, float dt)
{
    /* 0x47a48c: S+0x130 cleared, then the Way at her render position (+0xc, the feet at this point), ahead unless
     * +0x29f; the query also moves that position's y onto the Way, which the physics overwrites */
    p->on_way = 0;
    if (p->way_mode && w) {
        float pos[3] = { p->pos[0], p->pos[1], p->pos[2] }, dir[3], tan[3];
        if (way_query(w, pos, dir, !p->reverse, NULL, tan)) {
            for (int i = 0; i < 3; i++) p->walk_dir[i] = p->reverse ? -tan[i] : tan[i];   /* 0x47a4fb, 0x47a50f */
            if (p->walk)   /* 0x47a73a: a walk faces her the way she goes, the tangent turned by the speed's sign */
                for (int i = 0; i < 3; i++)
                    p->face[i] = (p->speed > 0 && p->reverse) || (p->speed < 0 && !p->reverse) ? -tan[i] : tan[i];
            p->on_way = 1;   /* 0x47a7d3 */
        }
    }
    player_turn_tick(p, dt);   /* 0x47acf0, after 0x47a260 */
    /* 0x453491: the jumper, unless +0x280 holds it (0 here); with no input nothing is pressed or allowed */
    jump_update(p, 0, 0, dt);
    /* 0x453585: the jumper's vector (0, rise, 0) plus the steering velocity (none without input), then along the Way */
    p->step[0] = 0, p->step[1] = p->jump.dy, p->step[2] = 0;
    if (p->on_way)
        for (int i = 0; i < 3; i++) p->step[i] = (float)((double)p->step[i] + (double)dt * p->speed * p->walk_dir[i]);
}

/* 0x47d080: standing. +0x270 counts the seconds; past 3 she fidgets, when nothing holds her: the global
 * [0x5349b4]+8 (messages 1172/1173), the hold +0x278 (message 310), +0x29e, +0xd18 (posts 48 instead), +0xd30. The frame that crosses
 * 3 s draws rand() % 3 (0: a voice, sound 0x6f queued through 0x456200) and then picks the fidget by her tool with
 * 0x41ffd0 (rand() % n). The fidget is posted every frame until 3 + twice its length, then the count starts over */
static void player_idle(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t t)
{
    int first = !(p->idle > 3.0f);
    p->idle += dt;
    if (!(p->idle > 3.0f) || p->land > 0 || p->hurry) {
        anim_ctl_post(c, p->hurry ? REQ_STAND_HURRY : REQ_STAND);   /* 0x47d294, through the identity 0x47d3c0 */
        return;
    }
    if (first) {
        p->pick_seed = crt_rand_seed();
        p->picked = t;
        crt_rand();   /* 0x41ffc0(3): 0 = the voice */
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

/* 0x47c710 for the free state (+0x5f8 state 2, +0x6e4 = 0): a scripted walk posts its pace and is not standing; with
 * no walk the sub-state +0x658 (0 here: on the ground, nothing in hand) makes her a standing candidate */
static int player_ground(Player *p, AnimCtl *c)
{
    if (!p->walk) return 1;
    float pace = fabsf(p->speed) / p->speed_ref;
    anim_ctl_post(c, p->hurry ? REQ_HURRY_WALK : pace < 0.4f ? REQ_WALK : REQ_RUN);   /* 0x47c7b8 .. 0x47c7f5 */
    return 0;
}

/* 0x47cf10, while the jumper is not on the ground (+0x6e4 = 0 here): rising 20; falling 21, or 22 from a ledge
 * (J+0x4d), and the frame she lands 23 (+0x658 = 0; the slide +0x28c and the carry +0x2a5 are not modelled); the long
 * fall's landing 25 (it also sets +0x2fc, whose hurt in the next update is not ported); nothing once landed.
 * Never standing */
static int player_air(Player *p, AnimCtl *c)
{
    switch (p->jump.state) {
    case 0: case 1:
        anim_ctl_post(c, 20);
        break;
    case 3:
        anim_ctl_post(c, p->on_ground ? 23 : p->jump.ledge ? 22 : 21);
        break;
    case 4:
        anim_ctl_post(c, p->on_ground ? 25 : 21);   /* 25 when +0xd28 and +0xd2c are 0 */
        break;
    }
    return 0;
}

void player_update(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t vm_time)
{
    if (p->land > 0) p->land -= dt;   /* 0x452019, while the game is not paused */
    /* 0x47c6c0 -> 0x47d320: 0x47c710 with the jumper on the ground, else 0x47cf10. Standing when the choice says so,
     * she is on the ground (+0x26c), +0x25c = 0 and no tool is in use (0x454150); otherwise the count starts over
     * (0x47d310). In the bumper flight (+0x25c = 3) 0x47d320 still runs: the jumper stays on the ground there */
    int stand = p->jump.state == 2 ? player_ground(p, c) : player_air(p, c);
    if (stand && p->on_ground && p->state == 0) player_idle(p, c, s, m, dt, vm_time);
    else p->idle = 0;
    p->speed = 0;   /* 0x452ded */
    p->walk = p->hurry = p->f29d = 0;
}
