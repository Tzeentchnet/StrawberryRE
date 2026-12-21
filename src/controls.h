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
/* the settings page's side (src/menu.c): the actions in rows (the directions first, which the stick always has), a
 * row's key (pad 0) or button (pad 1) as text, a new code for it (as the window gives it), and why a key is refused */
#define CONTROLS_ROWS 10
#define CONTROLS_DIRS 4
void controls_text(const uint8_t *f, int pad, int row, wchar_t *t, int n);
/* the row's name for the game's hints, in capitals as they have it: "" for Setup's default key (the game's own word
 * says it) and for none */
void controls_hint(const uint8_t *f, int pad, int row, wchar_t *t, int n);
void controls_assign(uint8_t *f, int pad, int row, uint32_t code);
const wchar_t *controls_refused(uint32_t code);
/* the controls window on DIR\general.cfg (Setup's defaults when there is none), until it is closed; owner is disabled
 * meanwhile, or NULL. 0 = closed, -1 = it could not be opened (disc_err) */
int controls_run(HWND owner, const wchar_t *dir);

#endif
