/* png.h - a minimal PNG writer (8-bit RGB, stored deflate: big files, but no compressor to carry). Shared by
 * StrawberryRE.exe (--view --shot) and the 32-bit d3d9 shim (screenshots of the original).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_PNG_H
#define STRAWBERRYRE_PNG_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* bgra: w x h pixels of 0xAARRGGBB (D3D's A8R8G8B8 / X8R8G8B8, B first in memory), rows pitch bytes apart; alpha is
 * dropped. Returns 0, or -1 (out of memory or a write error). f stays open. */
int png_write(FILE *f, const void *bgra, int w, int h, size_t pitch);
int png_write_alpha(FILE *f, const void *bgra, int w, int h, size_t pitch);   /* the same with the alpha: RGBA */

/* src/pngread.c (StrawberryRE.exe only): a PNG file in memory, of any kind, to w x h pixels of 0xAARRGGBB, top row first
 * (free them); 16-bit samples keep their high byte, gamma and colour profiles are ignored. NULL: *why says what is wrong
 * (a side above max is) */
uint32_t *png_read(const void *data, size_t n, int max, int *w, int *h, const char **why);
#endif
