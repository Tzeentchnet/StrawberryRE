/* player.c - the player class (type 1), the part that chooses her animation request (player.h, FORMAT_ANI.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>

#include "player.h"
#include "crtrand.h"

/* the requests of her table 0x4d1358 that this file posts */
enum {
    REQ_STAND = 0, REQ_STAND_HURRY = 1, REQ_WALK = 4, REQ_HURRY_WALK = 6, REQ_WADE = 8, REQ_RUN = 10,
    REQ_FIDGET = 41, REQ_STAND_D18 = 48, REQ_D18_WALK = 52
};

void player_init(Player *p, int early_save)
{
    memset(p, 0, sizeof *p);
    p->tool = early_save ? 0 : 1;   /* 0x450939, then 0x450a04 when App+0x3f4 <= 0 and App+0x3f0 <= 2 */
    p->speed_ref = PLAYER_SPEED_REF;
    p->picked = -1;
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
    case 368:   /* 0x454999: her tool, 0..3 (else 0); also marks +0xbdc + tool and tells the HUD (0x459070) */
        if (nargs < 2) return 0;
        p->tool = args[1] <= 3 ? (int32_t)args[1] + 1 : 0;
        return 1;
    }
    return 0;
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

void player_update(Player *p, AnimCtl *c, const InsAnimState *s, const InsModel *m, float dt, int32_t vm_time)
{
    if (p->land > 0) p->land -= dt;   /* 0x452019, while the game is not paused */
    /* 0x47c6c0 -> 0x47d320: standing when 0x47c710 says so, she is on the ground (+0x26c), +0x25c = 0 and no tool
     * is in use (0x454150); otherwise the count starts over (0x47d310) */
    if (player_ground(p, c)) player_idle(p, c, s, m, dt, vm_time);
    else p->idle = 0;
    p->speed = 0;   /* 0x452ded */
    p->walk = p->hurry = p->f29d = 0;
}
