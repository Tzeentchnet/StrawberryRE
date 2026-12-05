/* tool.c - the tools the player holds (ROADMAP Phase 5, docs/TOOLS.md): the fade and the shown state of the three
 * controllers her slot 4 0x451a60 runs (0x48a2f0, 0x48aa70, 0x489880). The placement at her hand is done by the
 * caller (src/view.c). Not ported: what they do while she uses one (the particles 0x48ddc0, the seed throw of
 * +0xcb8+0x28, the sound 0x48b5a0) and tool 4's controller +0xc78 (0x48b450), which has no object.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "tool.h"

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
