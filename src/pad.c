/* pad.c - the game controllers (ROADMAP Phase 8, docs/INPUT.md 3.2 and 9). The first half is the original's pad code,
 * checked against its own by tools/padref.c; the second is ours: XInput, loaded at run time.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "pad.h"

float pad_axis(const Pad *p, int k)
{
    if (k < 0 || k >= 8) return 0;
    /* 0x484cb0: the dead zone (int)(4096 x 0.3) taken off either side, then the rest over what is left */
    const int32_t dead = (int32_t)((float)PAD_RANGE * 0.30000001192092896f);
    int32_t v = p->axis[k];
    if (v > 0) {
        v -= dead;
        if (v < 0) v = 0;
    } else {
        v += dead;
        if (v > 0) v = 0;
    }
    return (float)v / (float)(PAD_RANGE - dead);
}

/* 0x484ed0: a hat's direction, held on the two diagonals next to it too */
static int pov_dir(uint32_t pov, int d)
{
    static const uint32_t at[4][3] = {
        { 22500, 27000, 31500 }, { 4500, 9000, 13500 }, { 0, 4500, 31500 }, { 18000, 22500, 13500 } };
    if ((pov & 0xffff) == 0xffff || d < 0 || d > 3) return 0;
    return pov == at[d][0] || pov == at[d][1] || pov == at[d][2];
}

float pad_button(const Pad *p, int code)
{
    if (code >= 0 && code < 0x20) return p->button[code] & 0x80 ? 1.0f : 0.0f;
    if (code >= 0x80 && code < 0x84) return pov_dir(p->pov, code - 0x80) ? 1.0f : 0.0f;
    if (code >= 0x100 && code < 0x110) {   /* 0x484fd0 */
        int k = code - 0x100;
        float v = pad_axis(p, k & 7);
        return (k < 8 ? v > 0 : v < 0) ? v : 0.0f;
    }
    return 0;
}

void input_pad(InputTable *t, const InputBindings *b, const Pad *p)
{
    static const int order[17] = { 0, 1, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    /* each axis's action when positive and when negative: x 1 / 0, y 3 / 2, then the second stick's */
    static const int pos[4] = { ACT_RIGHT, ACT_DOWN, ACT_RSTICK + 1, ACT_RSTICK + 3 };
    static const int neg[4] = { ACT_LEFT, ACT_UP, ACT_RSTICK, ACT_RSTICK + 2 };
    for (int s = 0; s < 2; s++) {
        for (int k = 0; k < 4; k++) {
            float v = k >= 2 && !p->second ? 0.0f : pad_axis(p, k);   /* 0x484e00, 0x484e20 */
            if (v > 0) input_set(t, pos[k], v);
            else if (v < 0) input_set(t, neg[k], v);
        }
        for (int i = 0; i < 17; i++) {
            int a = order[i];
            uint32_t c = b->key[a][s];
            /* 0x4501e0: the code less 0x200, -1 for a key of the keyboard */
            if (c >= 0x200 && c < 0x400 && pad_button(p, (int)(c - 0x200)) != 0)
                input_set(t, a, a == ACT_LEFT || a == ACT_UP ? -1.0f : 1.0f);
        }
    }
}

/* ---- XInput ---- */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>

static int32_t stick(int32_t v)
{
    v = v * PAD_RANGE / 32767;
    return v < -PAD_RANGE ? -PAD_RANGE : v;
}

void pad_from_xinput(Pad *p, const PadX *x, const InputBindings *b)
{
    static const uint16_t bit[12] = {
        XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_LEFT_SHOULDER,
        XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB,
        XINPUT_GAMEPAD_RIGHT_THUMB };
    memset(p, 0, sizeof *p);
    for (int i = 0; i < 12; i++) p->button[i] = x->buttons & bit[i] ? 0x80 : 0;
    p->button[6] = x->lt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? 0x80 : 0;
    p->button[7] = x->rt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? 0x80 : 0;
    p->axis[0] = stick(x->lx), p->axis[1] = stick(-x->ly);
    p->axis[2] = stick(x->rx), p->axis[3] = stick(-x->ry);
    p->second = 1;

    int cx = !!(x->buttons & XINPUT_GAMEPAD_DPAD_RIGHT) - !!(x->buttons & XINPUT_GAMEPAD_DPAD_LEFT);
    int cy = !!(x->buttons & XINPUT_GAMEPAD_DPAD_DOWN) - !!(x->buttons & XINPUT_GAMEPAD_DPAD_UP);
    static const uint32_t pov[3][3] = { { 31500, 0, 4500 }, { 27000, PAD_POV_NONE, 9000 }, { 22500, 18000, 13500 } };
    p->pov = pov[cy + 1][cx + 1];
    for (int a = 0; a < 18; a++)
        for (int s = 0; s < 2; s++)
            if (b->key[a][s] >= 0x280 && b->key[a][s] < 0x284) return;   /* the hat has its own bindings */
    if (cx) p->axis[0] = cx * PAD_RANGE;
    if (cy) p->axis[1] = cy * PAD_RANGE;
}

typedef DWORD(WINAPI *XInputGetStateFn)(DWORD, XINPUT_STATE *);

int pad_poll(PadX *x, double now)
{
    static XInputGetStateFn get;
    static int loaded, user = -1;
    static double next;
    memset(x, 0, sizeof *x);
    if (!loaded) {
        static const wchar_t *const dll[3] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
        loaded = 1;
        for (int i = 0; i < 3 && !get; i++) {
            HMODULE m = LoadLibraryExW(dll[i], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (m) get = (XInputGetStateFn)(void *)GetProcAddress(m, "XInputGetState");
        }
    }
    if (!get) return 0;
    XINPUT_STATE st;
    memset(&st, 0, sizeof st);
    if (user >= 0 && get((DWORD)user, &st) != ERROR_SUCCESS) user = -1, next = now;
    if (user < 0) {   /* asking for an absent controller is slow: not every frame */
        if (now < next) return 0;
        next = now + 2;
        for (int i = 0; i < 4 && user < 0; i++)
            if (get((DWORD)i, &st) == ERROR_SUCCESS) user = i;
        if (user < 0) return 0;
    }
    x->buttons = st.Gamepad.wButtons;
    x->lt = st.Gamepad.bLeftTrigger, x->rt = st.Gamepad.bRightTrigger;
    x->lx = st.Gamepad.sThumbLX, x->ly = st.Gamepad.sThumbLY;
    x->rx = st.Gamepad.sThumbRX, x->ry = st.Gamepad.sThumbRY;
    return 1;
}
