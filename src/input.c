/* input.c - the input's action tables and the keyboard's bindings (ROADMAP Phase 5/7, docs/INPUT.md). The x87 code
 * compares with fcomp against 0.0 (0x4bb23c) and `test ah, 0x41`: "> 0" below means strictly greater.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "input.h"

#define REL 0x80000000u

void input_reset(InputTable *t)
{
    for (int i = 0; i < INPUT_NACT; i++) t->a[i].held = t->a[i].wait = 0, t->a[i].state = t->a[i].last = 0;
    t->lock = 0;
}

void input_begin(InputTable *t, float dt)
{
    t->dt = dt;
    for (int i = 0; i < INPUT_NACT; i++) t->a[i].state &= REL;
}

void input_set(InputTable *t, int act, float v)
{
    if (act < 0 || act >= INPUT_NACT) return;
    /* 0x484130: only past the dead zone either way (0 itself passes: neither branch returns) */
    if ((v > 0 && !(v > t->dead)) || (v < 0 && !(-t->dead > v))) return;
    InputAct *a = &t->a[act];
    /* held before and down last frame: held (2); else it went down (1); bit 31 kept */
    if (a->held > 0 && a->last >= 1) a->state = (a->state & (REL | 2)) | 2;
    else a->state = (a->state & (REL | 1)) | 1;
    a->held = (float)((double)t->dt + a->held);
    a->value = v;
}

void input_end(InputTable *t)
{
    for (int i = 0; i < INPUT_NACT; i++) {
        InputAct *a = &t->a[i];
        a->wait = (float)((double)a->wait - t->dt);
        a->state &= ~REL;
        if (!a->state && a->held > 0) {   /* nothing set it this frame after it was held: let go */
            a->held = 0;
            a->state |= REL;
        }
        a->last = a->state & ~REL;
    }
    t->lock = (float)((double)t->lock - t->dt);
}

static int ready(const InputTable *t, int act)
{
    return act >= 0 && act < INPUT_NACT && !(t->lock > 0) && !(t->a[act].wait > 0);
}

int input_pressed(const InputTable *t, int act) { return ready(t, act) && (t->a[act].state & ~REL) == 1; }
int input_active(const InputTable *t, int act) { return ready(t, act) && (t->a[act].state & ~REL) != 0; }
int input_released(const InputTable *t, int act) { return ready(t, act) && (t->a[act].state & REL) != 0; }
float input_value(const InputTable *t, int act) { return ready(t, act) ? t->a[act].value : 0.0f; }

/* Detect.exe's / Setup.dll's default tables (SETUP.md 1.1), in its slot order: up, down, left, right, use, -, jump,
 * -, -, next, previous, pause, centre, -, pan left, right, up, down; 0x400 = no key */
static const uint32_t k_slot_default[2][18] = {
    { 0xc8, 0xd0, 0xcb, 0xcd, 0x38, 0x400, 0x39, 0x2c, 0x2d, 0x0f, 0x2a, 0x19, 0x52, 0x400, 0x4b, 0x4d, 0x48, 0x50 },
    { 0xc8, 0xd0, 0xcb, 0xcd, 0x200, 0x400, 0x202, 0x203, 0x208, 0x205, 0x204, 0x209, 0x20b, 0x400, 0x400, 0x400,
      0x400, 0x400 } };

/* Settings::Load: action 0 <- slot 2 (left), 1 <- 3 (right), 2 <- 0 (up), 3 <- 1 (down), 4..17 <- 4..17; each key
 * through 0x450190, which turns a code the keyboard does not know (0x90 after its remap 0x484860) into 0x90 */
static void load_slots(InputBindings *b, const uint32_t slot[2][18])
{
    static const int from[18] = { 2, 3, 0, 1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17 };
    for (int s = 0; s < 2; s++)
        for (int a = 0; a < 18; a++) {
            uint32_t k = slot[s][from[a]];
            if (k < 0x200 && (k == 0 || k > 0x100 || k == 0x91)) k = 0x90;
            b->key[a][s] = k;
        }
}

void input_bindings_default(InputBindings *b)
{
    load_slots(b, k_slot_default);
    b->mode = 0;
}

int input_bindings_cfg(InputBindings *b, const uint8_t *cfg, uint32_t size)
{
    input_bindings_default(b);
    if (!cfg || size < 0x14c) return -1;   /* the struct's +0x144 is the file's +0x148 (after the 4-byte version) */
    uint32_t slot[2][18];
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < 18; i++) memcpy(&slot[s][i], cfg + 0xb0 + s * 0x48 + i * 4, 4);
    load_slots(b, (const uint32_t (*)[18])slot);
    uint32_t kbd, digital;
    memcpy(&digital, cfg + 0x144, 4);
    memcpy(&kbd, cfg + 0x148, 4);
    b->mode = kbd == 1 ? 0 : digital == 0 ? 2 : 1;   /* 0x44fe2f */
    return 0;
}

void input_keyboard(InputTable *t, const InputBindings *b, const uint8_t down[256])
{
    /* 0x404850's order: 1, 0, 3, 2, then 4..16; left (0) and up (2) are -1 */
    static const int order[17] = { 1, 0, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < 17; i++) {
            int a = order[i];
            uint32_t k = b->key[a][s];
            if (k < 0x100 && k != 0x90 && down[k]) input_set(t, a, a == ACT_LEFT || a == ACT_UP ? -1.0f : 1.0f);
        }
}
