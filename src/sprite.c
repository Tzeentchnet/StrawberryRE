/* sprite.c - the sprite module 0x491a20..0x492250 (docs/TOWN.md §4). See sprite.h.
 * The original runs under the x87's 24-bit precision (docs/VM.md §5): each operation below is a float one, in the
 * original's order.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include <string.h>
#include "sprite.h"
#include "hud.h"
#include "crtrand.h"

/* 0x41fff0: rand() / 32767 (fild, fdiv 0x4ca688), rounded to a float under PC24 */
static float rand01(void) { return (float)(int32_t)crt_rand() / 32767.0f; }
static int32_t fistp(float v) { return (int32_t)lrintf(v); }

static struct {
    Particle icon;     /* 0x5cdc78 */
    Particle flash;    /* 0x5cdbe0 */
    PartMat shadow;    /* 0x5cdb50: +0xc its centre, +0x1c its colour, +0x24 its side, +0x28 its picture */
    float base;        /* [0x4d2320]: the last side 0x491b80 was given */
    int32_t phase;     /* [0x5cdd1c]: the pulse's phase */
    float clock;       /* [0x5cdd20] */
    int32_t step;      /* [0x5cdd24] */
} S;

void spr_reset(void) { memset(&S, 0, sizeof S); }

void spr_clock(float dt)
{
    S.clock = (float)(dt * 0.3f) + S.clock;   /* 0x4bc314 */
    if (!(S.clock < 1.0f)) S.clock = S.clock - 1.0f;
    S.step = fistp((float)(S.clock * 512.0f));   /* 0x4bd4ac */
}

int32_t spr_clock_step(void) { return S.step; }

void spr_begin(void)
{
    S.icon.kind = 4;   /* 0x5cdcb0 */
    S.icon.uv = 0;     /* 0x5cdcac */
    S.icon.mask = -1;
    S.shadow.kind = 4;
    S.shadow.uv = 0;
    S.shadow.rgba[0] = S.shadow.rgba[1] = S.shadow.rgba[2] = 0;
    S.shadow.rgba[3] = 0x46;
    /* its normal (0, 1, 0) (0x5cdb84..0x5cdb8c): 0x485880's axes for a normal with y >= 0.95 are (1, 0, 0),
     * (0, 0, -1) and the normal; its turn 0x5cdb70 is never set */
    static const float m[9] = { 1, 0, 0, 0, 0, -1, 0, 1, 0 };
    memcpy(S.shadow.m, m, sizeof m);
    S.shadow.ang = 0;
    S.shadow.img = 46;         /* [0x50ba1c] + 0x3810 */
    S.shadow.size = 30.0f;     /* 0x41f00000 */
    S.phase = 0;               /* 0x5cdd1c */
    S.flash.uv = 0;            /* 0x5cdc14 */
    S.flash.kind = 5;          /* 0x5cdc18 */
    S.flash.img = 27;          /* [0x50ba1c] + 0x20e8 */
    S.flash.size = 200.0f;     /* 0x43480000 */
    S.flash.mask = -1;
    S.flash.rgba[0] = S.flash.rgba[1] = S.flash.rgba[2] = 0x80;
    S.flash.rgba[3] = 0xaa;
}

void spr_turn_clear(void) { S.icon.ang = 0; }

void spr_size(float size, int pulse)
{
    S.icon.size = size;
    if (pulse) {
        int32_t k = (S.phase + S.step) & 0x1ff;
        S.icon.size = (float)((float)((float)(hud_sin_table()[k] * 0.2f) + 1.0f) * size);   /* 0x4bbde4, 0x4bb250 */
    }
    S.base = size;
    S.shadow.size = (float)(S.icon.size * 0.7f);   /* 0x4bc318 */
}

void spr_colour(const uint8_t rgba[4])
{
    memcpy(S.icon.rgba, rgba, 4);
    S.shadow.rgba[3] = (uint8_t)(rgba[3] >> 2);
}

void spr_icon(int k)
{
    /* the rectangle (u0, v0, u1, v1) at +0x40..+0x4c */
    static const struct { int img; float r[4]; } t[9] = {
        { 19, { 0, 1, 0.5f, 0.5f } }, { 19, { 0, 0.5f, 0.5f, 0 } }, { 19, { 0.5f, 1, 1, 0.5f } },
        { 19, { 0.5f, 0.5f, 1, 0 } }, { 20, { 0, 1, 0.5f, 0.5f } }, { 20, { 0.5f, 1, 1, 0.5f } },
        { 20, { 0, 0.5f, 0.5f, 0 } }, { 39, { 0, 1, 1, 0 } },       { 38, { 0, 1, 1, 0 } },
    };
    S.icon.uv = 6;
    if (k < 0 || k > 8) return;
    S.icon.img = t[k].img;
    memcpy(S.icon.uvr, t[k].r, sizeof S.icon.uvr);
}

void spr_shadow_alpha(uint8_t a) { S.shadow.rgba[3] = a; }
void spr_flash_size(float size) { S.flash.size = size; }

void spr_draw(SprFrame *f, const float pos[3], float ground)
{
    memcpy(S.icon.pos, pos, sizeof S.icon.pos);
    if (f && f->nq < SPR_MAX) f->q[f->nq++] = S.icon;   /* 0x486d90(icon, 0, 0) */
    S.shadow.pos[0] = pos[0];
    S.shadow.pos[1] = (float)(ground + 1.0f);
    S.shadow.pos[2] = pos[2];
    if (f && f->nm < SPR_MAX) f->m[f->nm++] = S.shadow;   /* 0x485880 into 0x55a120, then 0x4862f0 */
}

void spr_mark_init(SprMark *m)
{
    m->a = (int32_t)(crt_rand() % 0x200);
    m->b = (int32_t)(crt_rand() % 0x200);
    m->clock = (float)(rand01() * 14.0f);   /* 0x4bee30 */
    m->flip = (int32_t)(crt_rand() % 2) > 0;
    m->period = 14.0f;                      /* 0x41600000 */
    m->emit = (float)(rand01() * 0.2f);     /* 0x4bbde4 */
}

void spr_mark_period(SprMark *m, float p)
{
    m->period = p;
    m->clock = (float)(rand01() * p);
}

void spr_mark_glow_obj(SprMark *m, ParticlePool *pp, int32_t obj, int32_t idx, float size, float lift, float dt)
{
    float c = (float)(m->emit - dt);
    m->emit = c;
    if (c > 0) return;
    m->emit = (float)(c + 0.2f);   /* 0x4bbde4 */
    Particle *p = pp ? part_take(pp) : NULL;
    if (!p) return;
    p->img = 16;   /* [0x50ba1c] + 0x1380 */
    p->size = size;
    p->uv = 0;
    p->ang = (int32_t)(crt_rand() % 0x200);
    p->kind = 5;
    p->age = 0;
    p->life = 0.7f;   /* 0x3f333333 */
    p->rgba[3] = 0xff;
    p->rgba[0] = p->rgba[1] = p->rgba[2] = 0;   /* the update (grey 0 at t = 0) comes before its first quad */
    p->fn = PART_SPR_FOLLOW;   /* 0x492360 */
    p->idx = idx;
    p->owner = obj;
    p->lift = lift;
}

void spr_mark_glow(SprMark *m, ParticlePool *pp, const float pos[3], float size, float dt)
{
    float c = (float)(m->emit - dt);
    m->emit = c;
    if (c > 0) return;
    m->emit = (float)(c + 0.2f);
    Particle *p = pp ? part_take(pp) : NULL;
    if (!p) return;
    memcpy(p->pos, pos, sizeof p->pos);
    p->size = size;
    p->img = 16;   /* [0x50ba1c] + 0x1380 */
    p->uv = 0;
    p->ang = (int32_t)(crt_rand() % 0x200);
    p->kind = 5;
    p->age = 0;
    p->life = 0.7f;   /* 0x3f333333 */
    p->rgba[3] = 0xff;
    p->fn = PART_SPR_GLOW;
}

void spr_mark_flash(SprMark *m, SprFrame *f, const SprHost *h, const float pos[3], float ground, float dt)
{
    float saved = S.icon.size;
    S.icon.ang = m->a;
    S.phase = m->b;
    spr_size(S.base, 1);
    spr_draw(f, pos, ground);
    S.icon.ang = 0;
    S.phase = 0;
    S.icon.size = saved;
    S.shadow.size = (float)(saved * 0.7f);
    float old = m->clock, t = (float)(m->clock - dt), v;
    m->clock = t;
    if (!(t > 0)) {
        m->clock = (float)(t + m->period);
        return;
    }
    if (!(t > 0.4f)) {   /* 0x4bd2bc */
        v = (float)(t * 2.5f);   /* 0x4bf064 */
        S.flash.uv = m->flip ? 2 : 0;
    } else {
        if (t > 0.65f) return;   /* 0x4bd7d0 */
        if (old > 0.65f && h) {   /* the crossing: one in 4 (one in 8 on MG_02) a ripple and its sound */
            int32_t n = h->level == 3 ? 8 : 4;
            if (crt_rand() % (uint32_t)n == 0 && h->ripple && h->ripple(h->ctx, pos, 4.0f) && h->sound)
                h->sound(h->ctx, pos);
        }
        v = (float)((float)(t - 0.4f) * 4.0f);   /* 0x4bbe24 */
        S.flash.uv = m->flip ? 0 : 2;
    }
    /* 200 from the icon's foot toward the eye */
    float hh = (float)(S.icon.size * -0.5f);   /* 0x4bc4ec */
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = (float)((float)(h ? h->up[i] : 0) * hh + pos[i]);
    const float *eye = h ? h->eye : pos;
    float dx = (float)(eye[0] - c[0]), dy = (float)(eye[1] - c[1]), dz = (float)(eye[2] - c[2]);
    float l = sqrtf((float)((float)(dz * dz) + (float)(dy * dy)) + (float)(dx * dx));
    if (l > 0) {
        float k = (float)(1.0f / l);
        dx = (float)(dx * k), dy = (float)(dy * k), dz = (float)(dz * k);
    }
    S.flash.pos[0] = (float)((float)(dx * 200.0f) + c[0]);   /* 0x4bbd90 */
    S.flash.pos[1] = (float)((float)(dy * 200.0f) + c[1]);
    S.flash.pos[2] = (float)((float)(dz * 200.0f) + c[2]);
    uint8_t g = (uint8_t)fistp((float)(v * 128.0f));   /* 0x4bb234 */
    S.flash.rgba[0] = S.flash.rgba[1] = S.flash.rgba[2] = g;
    if (f && f->nq < SPR_MAX) f->q[f->nq++] = S.flash;   /* 0x486d90(flash, 0, 0) */
}
