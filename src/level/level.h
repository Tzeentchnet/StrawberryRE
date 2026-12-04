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

/* ---- .ins: models (node tree) and their instances (FORMAT_INS.md; loader 0x41c700, tools/insparse.py) ----
 * Only what the renderer needs so far is kept: the nodes' tree and bind joints, and the instances' placement. The
 * points, polygons and UV groups (the CPU path, replaced by the .hsm) and the animation tracks are read past. */
typedef struct {
    uint32_t id, flags;     /* id = name index in the .mb2; flags & 0xff = kind (FORMAT_INS.md §2) */
    float pivot[3];
    float tail[3];          /* the joint in model space in the bind pose (rotations are identity there) */
    int32_t first_child, next_sibling, parent;   /* 1-based node numbers, -1 = none; parent 0 = the root */
} InsNode;

typedef struct {
    float pos[3];
    float quat[4];          /* x, y, z, w as in the file; the engine negates x, y, z for its row-vector matrix */
    float scale[3];
    uint32_t id;            /* bits 0..27 (inst+4); the object table slot is id & 0xffffff */
} InsInstance;

typedef struct {
    uint32_t nnode;         /* nodes without the root: InsNode k-1 is node k */
    uint32_t nanim;
    InsNode *node;
    uint32_t ninst;
    InsInstance *inst;
} InsModel;

typedef struct {
    uint32_t nslots, nmodel, ncamera;
    InsModel *model;
} Ins;

int ins_load(const wchar_t *path, Ins *out, char *err, size_t errn);   /* 0 = loaded, every byte read */
void ins_free(Ins *s);

/* ---- .hsm: the GPU meshes, one object per .ins model (FORMAT_HSM.md; loader 0x41eae0/0x41eea0) ---- */
enum { HSM_POS, HSM_NRM, HSM_WEIGHT, HSM_SLOT, HSM_COLOR, HSM_UV, HSM_NSTREAM };  /* declaration 1's stream order */

typedef struct {
    uint32_t field4, material, first_vertex, nvertex, first_tri, ntri;
    uint32_t npal, pal[16];  /* bone palette: .ins node numbers (0 = root) */
} HsmPack;

typedef struct {
    int skip;                /* 'SKIP': no mesh (FORMAT_HSM.md §2) */
    uint32_t nvert, ntri, npack;
    const void *stream[HSM_NSTREAM];   /* into Hsm.data: f3 pos, f3 normal, f4 weights, u8x4 slots, D3DCOLOR, f2 uv */
    const uint16_t *tri;     /* ntri x 3, absolute vertex indices */
    HsmPack *pack;
} HsmObject;

typedef struct {
    uint32_t nobj;
    HsmObject *obj;
    unsigned char *data;     /* the file, which the streams point into */
} Hsm;

extern const uint32_t hsm_stride[HSM_NSTREAM];   /* 12, 12, 16, 4, 4, 8 */
int hsm_load(const wchar_t *path, Hsm *out, char *err, size_t errn);   /* 0 = loaded, every byte read */
void hsm_free(Hsm *h);

#endif
