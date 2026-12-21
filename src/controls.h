/* controls.h - the keys and the controller's buttons in general.cfg: --config's --key / --button and the controls
 * window (src/controls.c, docs/INPUT.md 10).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_CONTROLS_H
#define STRAWBERRYRE_CONTROLS_H

#include <stdint.h>
#include <wchar.h>
#include <windows.h>

/* "ACTION=KEY" (pad = 0, Configuration 1) or "ACTION=BUTTON" (pad = 1, Configuration 2) into general.cfg's bytes f
 * (GENCFG_FILE_SIZE). 0 = done, -1 = bad: err says why */
int controls_parse(uint8_t *f, int pad, const wchar_t *arg, wchar_t *err, size_t errn);
/* the controls window on DIR\general.cfg (Setup's defaults when there is none), until it is closed; owner is disabled
 * meanwhile, or NULL. 0 = closed, -1 = it could not be opened (disc_err) */
int controls_run(HWND owner, const wchar_t *dir);

#endif
