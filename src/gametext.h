/* gametext.h - text of ours in the game's own font: the settings pages' labels in its four languages (docs/MENU.md 11).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef GAMETEXT_H
#define GAMETEXT_H
#include <wchar.h>
#include "text.h"

/* our strings, beside the banks' 0x0002nnnn. The action names (UP .. PAUSE) are in src/controls.c's row order */
enum {
    GT_FIRST = 0x7f000000,
    GT_GRAPHICS = GT_FIRST,
    GT_CONTROLS,
    GT_RESOLUTION,
    GT_FULLSCREEN,
    GT_VSYNC,
    GT_MSAA,
    GT_KEYBOARD,
    GT_PAD,
    GT_DEFAULTS,
    GT_BUTTON,
    GT_UP,
    GT_DOWN,
    GT_LEFT,
    GT_RIGHT,
    GT_JUMP,
    GT_USE,
    GT_NEXT,
    GT_PREV,
    GT_BACK,
    GT_PAUSE,
    GT_HUDLAYOUT,
    GT_HUDSIZE,
    GT_WIDE,
    GT_STRETCHED,
    GT_END
};

/* s in the glyph codes of the bank's font; a letter the font has not is tried in the other case, then '?' */
void gametext_encode(const TextBank *b, const wchar_t *s, uint16_t *out, int cap);
/* text_string, and our strings in the bank's language (good until sixteen more are asked for) */
const uint16_t *gametext_string(const TextBank *b, uint32_t ref);

/* the voice lines' hints name four keys, as "(SPACE)", in thirteen strings of each bank: they are given the player's
 * own (docs/TEXT.md 4.1) */
enum { HINT_JUMP, HINT_USE, HINT_NEXT, HINT_PREV, HINT_N };
typedef struct {
    int n;                                /* the strings found, -1 none looked for yet */
    struct {
        uint32_t str;                     /* the string's index in the bank */
        int key, at, len;                 /* HINT_*, and where its word is, without the brackets */
        const uint16_t *was;              /* the bank's own string */
        uint16_t text[128];
    } h[24];
    wchar_t name[HINT_N][24];             /* the names in use, "" the bank's word */
} GameHints;
void gametext_hints_init(GameHints *g);
/* name[k] in the place of key k's word, "" the bank's own. Nothing is done when the names are those in use */
void gametext_hints(GameHints *g, TextBank *b, const wchar_t name[HINT_N][24]);

#endif
