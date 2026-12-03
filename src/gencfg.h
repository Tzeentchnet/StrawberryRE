/* gencfg.h - write general.cfg for the original Strawberry.exe, so it never has to run Detect.exe (docs/SETUP.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_GENCFG_H
#define STRAWBERRYRE_GENCFG_H

#include <wchar.h>

enum { GENCFG_PAD_KEYBOARD, GENCFG_PAD_ANALOG, GENCFG_PAD_DIGITAL };

typedef struct gencfg_opts {
    int width, height; /* 0 = gencfg_default_mode() */
    int quality;       /* 0 Low, 1 Medium (Setup's default), 2 High */
    int pad;           /* GENCFG_PAD_*: Setup's default is keyboard only */
} gencfg_opts;

/* 1024x768 when the primary display lists it at 32 bits, else 640x480 (the full-screen original only accepts a mode
 * the adapter lists, 0x41a560) */
void gencfg_default_mode(int *w, int *h);
/* write DIR\general.cfg; an existing one is kept unless overwrite (the game rewrites it with the player's settings).
 * 0 = written, 1 = kept, -1 = error (disc_err) */
int gencfg_write(const wchar_t *dir, const gencfg_opts *o, int overwrite);
int gencfg_parse_pad(const wchar_t *s); /* "keyboard" / "analog" / "digital", or -1 */

#endif
