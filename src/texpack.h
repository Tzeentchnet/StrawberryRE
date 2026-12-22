/* texpack.h - texture packs (ours, not the original's; docs/TEXTURES.md): a PNG of any size in GAME\mods\textures replaces
 * a texture of the materials, a bank's picture or a font page, found by a hash of the original's pixels in its name.
 * --dump-textures writes all of them to GAME\mods\dump under those names. After WoodyRE's src/texpack.c.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_TEXPACK_H
#define STRAWBERRYRE_TEXPACK_H
#include <stdint.h>
#include <wchar.h>

#include "render/rhi.h"

/* reads which PNGs there are (not the PNGs); without one, texpack_texture costs nothing. gamedir NULL: none */
void texpack_open(const wchar_t *gamedir);

/* a game texture on the device: its replacement if the pack has one, else bgra itself, one level. bottom_up: the rows of
 * bgra start at the picture's bottom, as the banks' pictures do (a PNG's never do) */
RhiTexture *texpack_texture(RhiDevice *dev, const uint32_t *bgra, int w, int h, int bottom_up);

/* --dump-textures: every texture of GAME\StrawData once, and textures.txt, which says where each is used. 0 = done */
int texpack_dump(const wchar_t *gamedir);
#endif
