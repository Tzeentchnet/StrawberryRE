/* level.h - the level files the renderer reads, loaded in C (ROADMAP Phase 5). The formats and the Python parsers
 * they are ported from: docs/FORMAT_STS.md (tools/stsparse.py), docs/FORMAT_MAT.md (tools/matparse.py).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_LEVEL_H
#define STRAWBERRYRE_LEVEL_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/* ---- files ---- */
/* the whole file; NULL and err filled when it cannot be read. free() the result */
unsigned char *level_read_file(const wchar_t *path, size_t *size, char *err, size_t errn);

/* ---- .sts: the static world, one batch per .gel group (FORMAT_STS.md) ---- */
typedef struct {            /* FVF 0x142 as 0x4200c0 builds it: RHI_LAYOUT_XYZ_C_T, 24 bytes */
    float x, y, z;
    uint32_t color;         /* D3DCOLOR: ((c + 0xff) << 24) | (c >> 8) of the file word */
    float u, v;
} StsVertex;

typedef struct {
    uint32_t material;      /* index into the .mat */
    uint32_t nvert;
    int32_t base_vertex;    /* the vertices of the batch's earlier subs */
    uint32_t first_index;   /* the indices of the earlier subs */
    uint32_t nindex;        /* 3 x the triangle count */
} StsSub;

typedef struct {
    uint32_t nsub, nvert, nindex;
    StsSub *subs;
    StsVertex *verts;
    uint16_t *index;        /* triangle list, local to each sub (0x4205d6 alternates the strip winding) */
} StsBatch;

typedef struct {
    uint32_t nbatch;
    StsBatch *batch;
    float lo[3], hi[3];     /* bounds of every vertex */
} Sts;

int sts_load(const wchar_t *path, Sts *out, char *err, size_t errn);   /* 0 = loaded */
void sts_free(Sts *s);

/* ---- .mat: materials and their texture frames (FORMAT_MAT.md) ---- */
enum {
    MAT_MODE_OPAQUE = 0, MAT_MODE_ADD = 1, MAT_MODE_BLEND = 2, MAT_MODE_ALPHATEST = 3,
    MAT_MODE_BACKDROP = 0x100, MAT_MODE_SPECIAL = 0x200
};
enum { MAT_FLAG_TWOSIDED = 0x08, MAT_FLAG_MIPS = 0x10, MAT_FLAG_ANIMATED = 0x100 };

typedef struct {
    uint32_t w, h;
    uint32_t *bgra;         /* w x h D3DCOLOR, top-down, as 0x4323b0 fills level 0; NULL for an unknown format */
} MatFrame;

typedef struct {
    uint32_t mode, flags, tag;
    uint32_t a[4], b[4], c[4];
    uint32_t nlayers, nframes[4];
    uint32_t first;         /* index of frame 0 of layer 0 in Mat.frame; layer l frame k = first + sum(nframes[<l]) + k */
} Material;

typedef struct {
    uint32_t nmat, nframe;
    Material *mat;
    MatFrame *frame;
} Mat;

int mat_load(const wchar_t *path, Mat *out, char *err, size_t errn);   /* 0 = loaded */
void mat_free(Mat *m);

#endif
