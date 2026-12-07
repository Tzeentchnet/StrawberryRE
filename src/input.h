/* input.h - the input's action tables and the keyboard's bindings (ROADMAP Phase 5/7, docs/INPUT.md): the object of
 * 0x483fc0 (0x218 bytes, four of them at App+0x24..+0x30, listed at [0x559f98]), the frame 0x484090 / 0x4840c0 and
 * the readers 0x484210 (Input::Pressed), 0x4841d0, 0x484260 and 0x4842a0; the keyboard's part of App's input frame
 * 0x403e90 (0x404850 with Settings::Load's bindings 0x44fdf0).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef INPUT_H
#define INPUT_H
#include <stdint.h>

#define INPUT_NACT 26          /* 0x1a entries of 0x14 bytes */

/* the actions (Settings::Load's order: Detect.exe's slots 2, 3, 0, 1, then 4..17) */
enum {
    ACT_LEFT, ACT_RIGHT, ACT_UP, ACT_DOWN,   /* 0..3: the arrows, the stick's x (-/+) and y (-/+) */
    ACT_USE = 4,                             /* "use dream" (tool 1's 0x483a50: Input::Pressed(4)) */
    ACT_JUMP = 6,                            /* jump, and the menus' confirm */
    ACT_BACK = 7,                            /* the menus' back */
    ACT_NEXT = 9, ACT_PREV = 10,             /* next / previous dream */
    ACT_PAUSE = 11,                          /* App::Frame 0x403fd1 */
    ACT_CENTRE = 12,                         /* centre the camera */
    ACT_PAN = 14,                            /* 14..17: pan the camera left, right, up, down */
    ACT_RSTICK = 0x16                        /* 0x16..0x19: a pad's second pair of axes (-x, +x, -y, +y) */
};

/* one entry (+0x14 i): its value +0, its held time +4, a wait +8 (nothing sets it: 0, then -dt each frame), the
 * state +0xc (bits 0..30: 0 up, 1 went down this frame, 2 held; bit 31: let go this frame) and the last frame's
 * state +0x10 */
typedef struct {
    float value, held, wait;
    uint32_t state, last;
} InputAct;

typedef struct {
    InputAct a[INPUT_NACT];
    float dt;                  /* +0x208: the frame's dt (0x484090) */
    float lock;                /* +0x20c: nothing sets it either: 0 at the reset, then -dt each frame */
    float dead;                /* +0x210: 0 (0x483fc0) */
} InputTable;

/* Settings+0x108: the key of (action, set), DIK codes (set 0, "Configuration 1") or 0x200 + a pad button (set 1);
 * 0x90 or >= 0x100 match no key of the keyboard */
typedef struct {
    uint32_t key[18][2];
    int32_t mode;              /* Settings+0x104: 0 keyboard only (general.cfg +0x144 = 1), 1 digital, 2 analog pad */
} InputBindings;

void input_reset(InputTable *t);                         /* 0x484060 (App::EnterLevel 0x4069f5, and the ctor) */
void input_begin(InputTable *t, float dt);               /* 0x484090: each state to its bit 31 */
void input_set(InputTable *t, int act, float v);         /* 0x484130: a device's value this frame */
void input_end(InputTable *t);                           /* 0x4840c0: the let-go bits, the last states, the waits */
int input_pressed(const InputTable *t, int act);         /* 0x484210: state 1 */
int input_active(const InputTable *t, int act);          /* 0x4841d0: state 1 or 2 */
int input_released(const InputTable *t, int act);        /* 0x484260: bit 31 */
float input_value(const InputTable *t, int act);         /* 0x4842a0: the value, 0 when waiting */

/* Settings::Defaults' keys (general.cfg as Setup.dll writes it); input_bindings_cfg reads general.cfg's two key
 * tables (+0xb0 and +0xf8 in the file, 18 slots each) and its controller mode, and keeps the defaults when it cannot */
void input_bindings_default(InputBindings *b);
int input_bindings_cfg(InputBindings *b, const uint8_t *cfg, uint32_t size);

/* 0x404850 for sets 0 and 1: each of actions 0..16 whose key is down (down[]: DirectInput's 256 keys) gets 1, or -1
 * for left and up; action 17 (pan down) is never fed */
void input_keyboard(InputTable *t, const InputBindings *b, const uint8_t down[256]);

#endif
