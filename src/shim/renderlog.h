/* renderlog.h - the render-state logger of the d3d9 shim (renderlog.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_RENDERLOG_H
#define STRAWBERRYRE_RENDERLOG_H
#include <d3d9.h>

typedef void (*rlog_patch_fn)(void **vtbl, int slot, void *fn, void **orig);

int rlog_init(const char *dir);                              /* 1 = logging on (env STRAWBERRYRE_RENDERLOG or ini) */
void rlog_device(IDirect3DDevice9 *dev, rlog_patch_fn patch); /* after CreateDevice: hook the draws and Present */
void rlog_shutdown(void);                                    /* process detach: write the table one last time */
#endif
