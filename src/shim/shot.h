/* shot.h - screenshots of the original with their camera, from the d3d9 shim (shot.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_SHOT_H
#define STRAWBERRYRE_SHOT_H
#include <d3d9.h>
#include "renderlog.h"

int shot_init(const char *dir);                              /* 1 = on (env STRAWBERRYRE_SHOT or ini Shot=1) */
void shot_device(IDirect3DDevice9 *dev, rlog_patch_fn patch); /* after CreateDevice: hook DrawIndexedPrimitive, Present */
#endif
