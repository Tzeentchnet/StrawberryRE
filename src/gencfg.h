/* gencfg.h - write general.cfg for the original Strawberry.exe, so it never has to run Detect.exe (docs/SETUP.md).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_GENCFG_H
#define STRAWBERRYRE_GENCFG_H

#include <stdint.h>
#include <wchar.h>

#define GENCFG_FILE_SIZE (4 + 0x150) /* the magic, then the block */

enum { GENCFG_PAD_KEYBOARD, GENCFG_PAD_ANALOG, GENCFG_PAD_DIGITAL };

typedef struct gencfg_opts {
    int width, height; /* 0 = as it is: gencfg_default_mode() in a new file */
    int quality;       /* 0 Low, 1 Medium (Setup's default), 2 High, -1 as it is */
    int pad;           /* GENCFG_PAD_*: Setup's default is keyboard only; -1 as it is */
} gencfg_opts;

/* 1024x768 when the primary display lists it at 32 bits, else 640x480 (the full-screen original only accepts a mode
 * the adapter lists, 0x41a560) */
void gencfg_default_mode(int *w, int *h);
/* write DIR\general.cfg; an existing one is kept unless overwrite (the game rewrites it with the player's settings).
 * 0 = written, 1 = kept, -1 = error (disc_err) */
int gencfg_write(const wchar_t *dir, const gencfg_opts *o, int overwrite);
/* the file's bytes f (GENCFG_FILE_SIZE): Setup's defaults, its two key tables alone, the options over what is there */
void gencfg_defaults(uint8_t *f);
void gencfg_default_keys(uint8_t *f);
void gencfg_apply(uint8_t *f, const gencfg_opts *o);
/* DIR\general.cfg: 0 = read, 1 = none, or not one of this game's (f is then not set), -1 = error (disc_err) */
int gencfg_read(const wchar_t *dir, uint8_t *f);
int gencfg_save(const wchar_t *dir, const uint8_t *f); /* 0, -1 = error (disc_err) */
int gencfg_parse_pad(const wchar_t *s); /* "keyboard" / "analog" / "digital", or -1 */

#endif
