/* lossfade.h - type 210, the fade of her loss (vtable 0x4bd510, 0x45bbe0 .. 0x45c45c; ROADMAP Phase 5,
 * docs/PLAYER_MOVE.md §14.1): three objects swung in front of the camera while her loss's 2 s fade runs. The holder,
 * its messages and its frame are src/view.c's (lf_start, lf_tick); the placement is here.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LOSSFADE_H
#define LOSSFADE_H
#include "dialog.h"

/* 0x45bea0's matrix for object k (0..2) with u = +0x180 / +0x184 going from 1 to 0: the camera object's axes as type
 * 110's cards take them (+0x34 = -c0, +0x40 = c2, +0x4c = c1), turned by u pi about c1 (+0x34, +0x40); object 1 also
 * by pi about +0x34 (upside down). From the eye it moves s a along c0, s b along c1 and d along c2, s = tan(fov / 2)
 * / tan(17.5 degrees): objects 0 and 2 a = 28 and -28, b = 85 - (1 - u) 320, d = 115; object 1 a = 0, b = (1 - u)
 * 310 - 85, d = 100. Its scale is 0.09 s on all three axes. In floats: the x87 at 24 bits */
typedef struct {
    float ax[3][3];   /* +0x34, +0x40, +0x4c */
    float scale;      /* +0x58 = +0x5c = +0x60 */
    float pos[3];     /* +0xc */
} LossFadeObj;
void lossfade_place(const DialogCam *cam, float t, float len, int k, LossFadeObj *o);

#endif
