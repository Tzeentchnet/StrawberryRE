/* flutter.h - tool 4's controller, player +0xc78 (0x100 bytes; docs/TOOLS.md §10.6): five little butterflies that fly
 * about her while tool 4 (the butterfly ride) is picked, each a pair of flapping wings, and their sparkles when it is
 * picked. Made by her ctor (0x4506d0 -> 0x48b1a0), put about her again by her start (0x4513c0 -> 0x48b540), run by
 * her slot 4 (0x451a60 -> 0x48b450) with the game's dt [0x55a110] of the frame before.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef FLUTTER_H
#define FLUTTER_H
#include <stdint.h>
#include "particle.h"

#define FLUTTER_N 5

typedef struct {
    float off[3];       /* +0: where it heads, from her feet +0xc (0x48b130) */
    float pos[3];       /* +0xc */
    float dir[3];       /* +0x18: its heading, y 0 */
    float timer;        /* +0x24: the time to its next off */
    float size;         /* +0x28: its body's length (40 .. 70); a wing is half of it */
    int img;            /* +0x2c: a texture record of the common bank, 58 + i % 3 */
} FlutterBug;

typedef struct Flutter {
    FlutterBug b[FLUTTER_N];   /* +4 */
    int32_t state;             /* +0xf4: 0 idle, 1 shown */
    float last;                /* +0xf8: the game clock of the last sparkles */
    float fade;                /* +0xfc: 1 shown, to 0 when tool 4 is put away. The ctor leaves it as operator new gave
                                * it (-1.75e-26 in the traced run: at most 0, so the first pick puts them about her
                                * again); 0 here */
} Flutter;

/* one butterfly of the frame (0x48ad70): a batch of the renderer's list 4 (blended), 12 vertices (two wings of two
 * triangles each), sorted by its pos */
typedef struct { float x, y, z; uint32_t c; float u, v; } FlutterVert;
typedef struct {
    float sort[3];
    int img;
    FlutterVert v[12];
} FlutterQuad;

/* 0x48b1a0: each one's size (rand() / 32767 x 30 + 40) and picture, then 0x48b220 about her; state 0, last -1 */
void flutter_ctor(Flutter *f, const float her[3]);
/* 0x48b220 (and 0x48b540): each one a new off (0x48b130: 3 rand()), at her +0xc + off, a heading of two rand() in
 * xz (normalized), its timer 0. 5 rand() a butterfly */
void flutter_reset(Flutter *f, const float her[3]);
/* 0x48b450(tool, her +0xc, dt, the game clock [0x50d174]+0x20): out gets the frame's butterflies (0 or 5). The
 * sparkles (0x48b5a0) go to pp */
int flutter_frame(Flutter *f, ParticlePool *pp, int32_t tool, const float her[3], float dt, float clock,
                  FlutterQuad out[FLUTTER_N]);

#endif
