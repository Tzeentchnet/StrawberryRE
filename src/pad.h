/* pad.h - the game controllers (ROADMAP Phase 8, docs/INPUT.md 3.2 and 9): the original's pad object (0x484a70,
 * vtable 0x4bee94) as App's input frame reads it (0x4043a0), filled from XInput instead of DirectInput.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PAD_H
#define PAD_H
#include <stdint.h>
#include "input.h"

#define PAD_RANGE 4096         /* [0x4d2168]: each axis's DIPROP_RANGE, -4096..4096 */
#define PAD_POV_NONE 0xffffffffu

/* P+0xc, the DIJOYSTATE2 of the frame, with the axes in the order of the slots P+0x60 (the device's axes in the order
 * X, Y, Z, Rx, Ry, Rz, two sliders: slots 0 and 1 are the first stick, 2 and 3 the second); y is positive down */
typedef struct {
    int32_t axis[8];
    uint32_t pov;              /* P+0x2c: hundredths of a degree clockwise from up; low word 0xffff: centred */
    uint8_t button[32];        /* P+0x3c: 0x80 down */
    uint8_t second;            /* P+0x5c: the device has a third and a fourth axis */
} Pad;

float pad_axis(const Pad *p, int k);          /* 0x484d00: -1..1 past a dead zone of 0.3 */
/* 0x484e40: a binding's code less 0x200. 0..31 a button, 0x80..0x83 the hat left, right, up, down, 0x100..0x107 an
 * axis's positive half, 0x108..0x10f its negative half; anything else 0 */
float pad_button(const Pad *p, int code);
void input_pad(InputTable *t, const InputBindings *b, const Pad *p);   /* 0x4043a0 for sets 0 and 1 */

/* the state of an XInput controller (XINPUT_GAMEPAD's fields) */
typedef struct {
    uint16_t buttons;
    uint8_t lt, rt;
    int16_t lx, ly, rx, ry;    /* y positive up */
} PadX;

/* as a pad of the original's: its buttons numbered so that general.cfg's Configuration 2 gives A the jump and the
 * menus' confirm, X the dream in use, B the menus' back, LB / RB the previous / next dream, Start the pause. The
 * cross moves the first stick all the way (as a digital pad's does), unless a binding uses the hat */
void pad_from_xinput(Pad *p, const PadX *x, const InputBindings *b);

/* the first connected XInput controller's state, 0 when there is none; now: seconds, for the search of a new one
 * (every 2 s) */
int pad_poll(PadX *x, double now);
#endif
