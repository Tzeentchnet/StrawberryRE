/* parallax.h - the scrolling backdrop of the tag-0x400 levels (src/parallax.c, docs/RENDER_STATES.md §9).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_PARALLAX_H
#define STRAWBERRYRE_PARALLAX_H

#include <stdint.h>

#include "level/level.h"

#define PX_MAXLAYER 4
#define PX_MAXPACKET 256

/* one camera slot of a layer's state block (0x64 bytes at 0x50c5e0 + 0x1c0 x layer + 0x64 x slot) */
typedef struct {
    float right[3], up[3], fwd[3];   /* +0x00: the camera's axes (columns 0..2 of its view matrix) */
    float pos[3];                    /* +0x24: the eye */
    float fov;                       /* +0x30: degrees across from the camera, radians once 0x4334f0 has run */
    float fwdh[3];                   /* +0x34: forward with y = 0, normalised */
    float yaw;                       /* +0x40: the last frame's yaw (0x4474e0) */
    float pright[3];                 /* +0x44: the last frame's right axis */
    float ppos[3];                   /* +0x50: the last frame's eye */
    float scroll2;                   /* +0x5c: from movement along the right axis (0x433a90), in [0, 1] */
    float scroll1;                   /* +0x60: from turning (0x433980), in [0, 1] */
} PxSlot;

typedef struct {
    PxSlot slot;    /* the viewer has one camera: slot 0 */
    float c, b;     /* +0x1b0 height offset (c[i] of the record), +0x1b4 movement scale (b[i]) */
    int list;       /* +0x1bc: 2 when a[i] = 1, else 1 (the packet list 0x434280 picks) */
} PxLayer;

typedef struct {    /* one 0x433b70 packet: a 24-byte FVF 0x142 triangle list with one texture */
    uint32_t layer, frame;   /* frame 0..3 of the layer: 0|1 the sky halves, 2|3 the hills */
    uint32_t nvert;          /* 6, or 12 with the layer-0 extension quad */
    StsVertex v[12];
} PxPacket;

typedef struct {    /* the camera as 0x4337c0 reads it: right is up x forward (not mirrored: RENDER_STATES.md §7) */
    float right[3], up[3], fwd[3], eye[3];
    float fov;        /* degrees across, as the original's camera (+4) holds it: 70 at 4:3 */
    float vw, vh;     /* the viewport in pixels (0x419de0) */
} PxCamera;

typedef struct {
    uint32_t nlayers;
    PxLayer layer[PX_MAXLAYER];
    uint32_t fw[PX_MAXLAYER][4], fh[PX_MAXLAYER][4];   /* the frames' sizes, for the half-texel insets */
    uint32_t npk;
    PxPacket pk[PX_MAXPACKET];
} Parallax;

/* 0x433430: 1 when the backdrop material m (0x50c574) is a layered one (mode 0x100, tag 0x400, 4 frames a layer)
 * and p is set up for it; 0 otherwise. frame = the .mat frames (m->first indexes them) */
int px_init(Parallax *p, const Material *m, const MatFrame *frame);
/* 0x433750: start again from cam (scrolls 0, last yaw 0), as at a level start */
void px_reset(Parallax *p, const PxCamera *cam);
/* 0x433390: one frame. Moves the scrolls with the camera and rebuilds p->pk, in the order the original makes them */
void px_build(Parallax *p, const PxCamera *cam);
/* sets layer l's scrolls (the original's +0x60 turn and +0x5c move) with cam as the last frame's camera, so the next
 * px_build from cam does not move them: to draw what the original showed at a known state */
void px_set_scroll(Parallax *p, uint32_t l, float turn, float move, const PxCamera *cam);

#endif
