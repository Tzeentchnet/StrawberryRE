/* level.h - the level files the renderer reads, loaded in C (ROADMAP Phase 5). The formats and the Python parsers
 * they are ported from: docs/FORMAT_STS.md (tools/stsparse.py), docs/FORMAT_MAT.md (tools/matparse.py), FORMAT_INS.md,
 * FORMAT_HSM.md, FORMAT_GEL.md (tools/gelparse.py) and FORMAT_COL_VIS_LIT.md (tools/colvislit.py).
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
 * Kept: the nodes' tree, bind joints and animation tracks, the animation table and the instances' placement. The
 * points, polygons and UV groups (the CPU path, replaced by the .hsm) are read past, but for the press, hull, volume
 * and marker nodes' and the kept UV groups (InsGroup). */
typedef struct {
    uint32_t off, count;    /* frames, from the start of the node's position or rotation keys */
} InsTrack;

typedef struct {
    uint32_t id, flags;     /* id = name index in the .mb2; flags & 0xff = kind (FORMAT_INS.md §2) */
    uint32_t head0;         /* N+4: bit 0x800 = the camera-cut time snap 0x43edb0 */
    uint32_t head1;         /* N+8: a marker's mask, which 0x4372c0 matches */
    uint32_t head2;         /* N+0xc: one bit, which 0x435510 matches on the mesh nodes (the player's hand 0x10000000) */
    uint32_t mask;          /* N+0x1c: head2 of the node and of all its ancestors, ORed (the blender's layers test a bit) */
    uint32_t head3;         /* N+0x10: one bit or 0 (type 11's pieces: 0x100000) */
    uint32_t group;         /* N+0x20: head3 of the node and of its ancestors, ORed, 1 for none; type 11 tests it
                             * against its +0x150 (src/crate.c) */
    float center[3];        /* N+0x60: the mean of its points less its pivot (0x41d40d) */
    uint32_t first_pt;      /* N+0x48: its first point, the sum of the npoints before it */
    uint32_t npoints;       /* N+0x44; the node's points follow those of the nodes before it */
    float pivot[3];
    float tail[3];          /* the joint in model space in the bind pose (rotations are identity there) */
    int32_t first_child, next_sibling, parent;   /* 1-based node numbers, -1 = none; parent 0 = the root */
    const float *pos;       /* {t, x, y, z} frames, NULL = none (N+0x70) */
    const float *rot;       /* {t, qx, qy, qz, qw} frames, NULL = none (N+0x74); the file's 20-byte form */
    InsTrack *pos_track, *rot_track;   /* per animation, NULL when the node has no such keys */
    float *pool;            /* owns pos and rot */
    uint32_t nface;         /* volume nodes (kind 8): the faces' planes, nx ny nz d in the node's frame (the loader's */
    float (*face)[4];       /* 0x41d553: points minus the pivot); inside = every plane's distance <= 0 (0x437fd0) */
    uint8_t is_press;       /* listed in the model's press nodes (S+0x58): the floor the player stands on */
    uint8_t is_hull;        /* listed in the model's hull nodes (S+0x38): the shadow meshes 0x428e90 reads */
    float radius;           /* N+0x5c: the largest |point - pivot| of the node's points */
    uint32_t npoly;         /* press and hull nodes: their polygons (N+0x34, N+0x40) */
    struct InsPoly *poly;
    uint32_t nadj;          /* N+0x8c, the .ins extra list of this node ("optimisation/shadow mesh", 0x41d031): a hull */
    uint32_t *adj;          /* node's, per polygon edge in order (edge e from vertex e to e + 1), the polygon beyond it */
} InsNode;

typedef struct InsPoly {
    uint32_t n;             /* vertices (+4) */
    float plane[4];         /* +8: 0x41d553 in the node's frame */
    uint32_t *idx;          /* +0x18: into the model's points (InsModel.pt) */
} InsPoly;

/* a UV group the engine keeps with the .hsm option (keep != 0; 0xa4-byte object S+0x6c, 0x41eab0): 20-byte header,
 * 32-byte triangles. Only type 220's quads read them (src/sway.c) */
typedef struct {
    uint32_t material;      /* +0: the level's material table index, 0xFFFFFFFF = none */
    uint32_t mask;          /* +4: field4, tested against the object's +0x150 */
    uint32_t ntri;          /* +0xc */
    uint16_t (*tri)[3];     /* +0x10: the corners, into the points of the mesh nodes in their list's order */
} InsGroup;

typedef struct {
    float pos[3];
    float quat[4];          /* x, y, z, w as in the file; the engine negates x, y, z for its row-vector matrix */
    float scale[3];
    uint32_t id;            /* bits 0..27 (inst+4); the object table slot is id & 0xffffff */
    uint32_t *vol;          /* inst+0x84: per volume node of the model, its VM volume 0x03000000 | id, then the model's
                             * ncol VM collisions 0x07000000 | id (a press node's flags >> 16 picks one); NULL = none */
    float (*traj)[3];       /* inst+0x8c, the trajectory (FORMAT_INS.md §4): its points, NULL = none; the WAY_2D
                             * class (type 5) makes a Way of it (src/way.c) */
    uint32_t ntraj;
    int traj_closed;        /* bit 16 of T+0 */
} InsInstance;

typedef struct {
    uint32_t nframes;
    uint32_t duration;      /* 1/4096 s (GetAnimDuration 0x435920) */
} InsAnim;

typedef struct {
    uint32_t nnode;         /* nodes without the root: InsNode k-1 is node k */
    uint32_t nanim;
    InsAnim *anim;
    uint32_t first_top;     /* S+0x68: the first top-level node, where the pose walk starts */
    uint32_t bbox;          /* S+0x20: the bounding-box node (kind 2), nnode + 1 = none */
    uint32_t nmesh, nhull;  /* S+0x2c, S+0x34: the cull 0x435590 passes a model with neither at once */
    uint32_t nlight;        /* S+0x24: the light nodes; an instance of a model with any gets +0xac = 2 (0x41df73) */
    uint32_t *hull;         /* S+0x38: the hull nodes (kind 4), 1-based node numbers: the shadow meshes */
    uint32_t *mesh;         /* S+0x30: the mesh nodes, 1-based node numbers (0x435510 searches them) */
    uint32_t nvol;          /* S+0x44: the volume nodes (kind 8), 1-based node numbers in volnode (S+0x48) */
    uint32_t *volnode;
    uint32_t npress;        /* S+0x54: the press nodes (kind 1), 1-based node numbers in press (S+0x58) */
    uint32_t *press;
    uint32_t ncol;          /* the instances' collision ids after their volume ids (S+0x5c; 0 = no press events) */
    uint32_t nmarker;       /* S+0x4c: the marker nodes (kind 0x20), 1-based node numbers in marker (S+0x50) */
    uint32_t *marker;
    float (*pt)[3];         /* S+0x1c, kept when there are press, marker or hull nodes: the points minus their node's
                             * pivot */
    uint32_t npt;
    float bbox_pt[8][3];    /* the bbox node's points, minus its pivot as the loader leaves them (S+0x1c) */
    InsNode *node;
    uint32_t nmatref;       /* the UV groups' materials, each once, in file order (bit 31 ones left out): the loader */
    uint32_t *matref;       /* 0x41db3a keeps those with more than one frame as each instance's inst+0x120/0x124 */
    uint32_t ngroup;        /* the kept UV groups (S+0x6c with the .hsm option); 7 in all the data */
    InsGroup *group;
    uint32_t nvpt;
    float (*vpt)[6];        /* kept with a group: every point (N+0x4c, 0x24 bytes) less its node's pivot, then its
                             * colour 0..255 (the normal is not kept) */
    uint32_t ninst;
    InsInstance *inst;
} InsModel;

typedef struct {           /* a CAMERA record (FORMAT_INS.md §5, vtable 0x4bbeb8): a point the scripts name */
    float pos[3];          /* cam+0xc, what its slot 16 (0x40dd20) answers */
    uint32_t id;           /* the slot is id & 0xffffff */
} InsCamera;

typedef struct {
    uint32_t nslots, nmodel, ncamera;
    InsModel *model;
    InsCamera *camera;
} Ins;

int ins_load(const wchar_t *path, Ins *out, char *err, size_t errn);   /* 0 = loaded, every byte read */
void ins_free(Ins *s);

/* ---- .mb2: node names (FORMAT_MB2.md); an .ins node's id indexes them ---- */
typedef struct {
    uint32_t n;
    const char **name;       /* into data, NUL-terminated */
    unsigned char *data;
} Mb2;

int mb2_load(const wchar_t *path, Mb2 *out, char *err, size_t errn);   /* 0 = loaded */
void mb2_free(Mb2 *m);

/* ---- the node animation of the instances (anim.c) ---- */
typedef struct {
    float m[3][4];           /* column vectors: p' = m . (p, 1) */
} Mat34;

/* ---- Mocap*.ani: motion-capture clips, animation ids 1000 + clip (FORMAT_ANI.md; loader 0x421130, aniparse.py) ---- */
typedef struct {
    uint32_t nframes;
    float last, duration;    /* the last frame comes `last` s after frame nframes - 2; duration in s */
} AniClip;

typedef struct {
    float fps;
    uint32_t ntrack, nclip;
    const char **name;       /* per track, into data */
    AniClip *clip;
    const unsigned char *entry;   /* 'ANIM': nclip x ntrack u32, bits 0..7 flags (1 position, 2 rotation), 8.. offset */
    const unsigned char *keys;    /* 'KEYS' */
    const unsigned char **ev;     /* 'CSTM': per clip its 'CMKL' block (ani+0x28): u32 n, n x {f32 time, u16 offset,
                                   * u16 type}, the records at block + 4 + offset (FORMAT_ANI.md §2.4) */
    uint32_t *nev_bytes;          /* per clip, the block's size */
    uint32_t nkeys;
    unsigned char *data;
} Ani;

int ani_load(const wchar_t *path, Ani *out, char *err, size_t errn);   /* 0 = loaded */
void ani_free(Ani *a);

typedef struct {             /* one CSTM event as 0x4aa350 hands it to the listener at inst+0x30 */
    int32_t clip;
    float time;
    uint32_t type;           /* 0 a sound, 1 a footstep, 6 one u32, 7 a face (FORMAT_ANI.md §2.4) */
    const unsigned char *rec;
    uint32_t nrec;           /* the record's bytes inside the block */
} AniEvent;
typedef void (*AniEventFn)(void *user, const AniEvent *e);
/* 0x4aa350: the events of clip with t0 <= time < t1, in order, to fn; returns how many (0 without the clip) */
int ani_events(const Ani *a, int32_t clip, float t0, float t1, AniEventFn fn, void *user);

/* The pose blender at inst+0x90 (0x1b0 bytes; made by 0x4348d0 -> ctor 0x441dc0; docs/DIALOG.md §3): for a time after
 * a clip change the mocap walk turns each tracked node from the pose it had when the blend started to the new clip's.
 * Per node two 32-byte slots (+0x14, +0x18: the track's quaternion, then its position), +0x1c the one each pose
 * writes, +0x20 the one it blends from; a start swaps them. The original counts +0x10 down by the frame's dt in the
 * clock 0x4438a0 (0x441e90), once per frame the instance is posed; the port counts from the start time instead */
/* one entry of an automatic-blend table (0x441e70 gives the blender one; 16 bytes): a change of the animation from
 * `from` to `to` (-1 = any) blends over t s; with keep 0 the new clip also starts at the phase the old one had
 * (0x435ce0). The player's four tables are in src/view.c */
typedef struct {
    int32_t from, to;
    float t;
    uint8_t keep;            /* +0x0c: 1 = the new clip starts where it starts; 0 = 0x435ce0 */
} AniAuto;

typedef struct {             /* 0x4423c0's 24 bytes: the nodes whose N+0x1c has the bit take anim a1 at t1 over a0 at t0 */
    float w;                 /* +0x00: a1's share (the wand's direct use: 1) */
    float t0, t1;            /* +0x04, +0x08 */
    int32_t a0, a1;          /* +0x0c, +0x10: animation ids (>= 1000, mocap) */
    int32_t bit;             /* +0x14: the bit of N+0x1c, -1 = none */
} AniLayer;

typedef struct {
    float dur;               /* +0x0c: the blend's length (s), -1 = none */
    float left;              /* +0x10: what is left of it; while above 0 the pose is 1 - left / dur of the new clip's */
    float start;             /* when the blend started (the clock's time; the logs) */
    float count_now;         /* the clock's time of the last count (0x441e90 runs once a frame) */
    int cur;                 /* +0x1c: 0 or 1, the slot set the next pose writes; the other is blended from */
    uint32_t nnode;
    float (*slot[2])[8];     /* +0x14, +0x18: per node {qx, qy, qz, qw, px, py, pz, -} */
    int32_t last;            /* +0x04: the animation at the last count, -1 = none (0x441e50) */
    float frac;              /* +0x08: the clock's phase at the last count (0x443d23) */
    const AniAuto *autos;    /* +0x24, +0x28: the automatic blends (0x441e70), NULL = none */
    uint32_t nauto;
    /* 0x435ce0's write of +0xcc in the count comes after the clock's phase, so the original sees it the next frame;
     * the port poses an instance more than once a frame and applies it at the next frame's first clock, unless
     * something wrote +0xcc in between (as the original's later write would win) */
    int sync;
    float sync_now, sync_old, sync_start;
    AniLayer layer[16];      /* +0x2c: added by 0x4423c0 (at most 16), all taken away by 0x442400 */
    uint32_t nlayer;         /* +0x1ac */
} AniBlend;

AniBlend *ani_blend_new(uint32_t nnode);   /* 0x441dc0 + 0x441e50 */
void ani_blend_free(AniBlend *b);
/* 0x442390: blend over t s from the pose of the last frame, unless a blend started this very frame (+0xc = +0x10) */
void ani_blend_start(AniBlend *b, float t, float now);
/* 0x441e70: the automatic blends, n entries of t (kept, not copied) */
void ani_blend_autos(AniBlend *b, const AniAuto *t, uint32_t n);
/* 0x4423c0: one more layer (none past 16); 0x442400: none. Her player clears them before the tools' uses each frame
 * (0x47de46) and tool 3's direct use adds one (src/wand.c) */
void ani_blend_layer(AniBlend *b, const AniLayer *l);
void ani_blend_layers_clear(AniBlend *b);

typedef struct {             /* the base instance's clock fields (0x4345b0: +0xc0 .. +0xe0) */
    int32_t slot[4];         /* +0xd4: the animation, then the queue (-1 = empty) */
    float speed, base_speed; /* +0xc4, +0xc8; 0 = held at pos */
    float start;             /* +0xcc: when the current pass started (s) */
    float pos;               /* +0xd0: where in the animation (s) */
    int ended;               /* +0xc0: a pass ended in the last clock */
    const Ani *ani;          /* +0x94: the mocap file (0x435900), NULL = none; ids 1000 + clip need one */
    const int32_t *bind;     /* node+0x28 per node (0x43f800): the track of node k + 1 in bind[k], -1 = none */
    int loops;               /* +0xe4: the clock found slot 0 = slot 1 (a loop), -1 before the first clock */
    int32_t ev_frame;        /* +0xec: the frame the event window last ran (0x435200), -1 = never */
    int32_t ev_anim;         /* +0xf0: the animation it ran for */
    float ev_pos;            /* +0xf4: up to where (s); 1e9 = nothing of the next clip until it wraps */
    AniBlend *blend;         /* +0x90: the pose blender, NULL = none (0x4348d0: the player, type 110's cards) */
    float now;               /* the clock's time of the last anim_clock (the blend's weight at the pose) */
    struct {                 /* the port's: what the last anim_clock left and gave (the original runs it once a frame) */
        int ok;
        float now, speed, base_speed, start, pos;
        int32_t slot[4], anim;
        float frame;
    } memo;
} InsAnimState;

/* ---- the animation request controller (vtable 0x4bc2f4, ctor 0x435980; FORMAT_ANI.md §8) ----
 * A class posts request ids; once a tick the controller plays the highest-priority one from a table of 28-byte
 * descriptors: the player's at 0x4d1358 (subclass 0x4beda0), types 100..102's at 0x4d1c60 (0x4bedec) */
typedef struct {
    int32_t anim[4];         /* +0x00: the animation and its queue (+0xd4..+0xe0) */
    int32_t prio;            /* +0x10 */
    float speed;             /* +0x14: 0x434930 */
    uint8_t sync;            /* +0x18: restart the clock (slot 0, 0x435b80) */
} AnimDesc;

typedef struct {
    const AnimDesc *table;
    uint32_t ntable;
    int32_t req[16];         /* +0x04 */
    uint32_t nreq;           /* +0x44 */
    float hold, hold_speed;  /* +0x48, +0x4c: a pause, then this speed */
    int32_t cur;             /* +0x50, -1 = none */
    int frozen;              /* +0x58 of both subclasses: requests refused (0x480a30) */
} AnimCtl;

void anim_ctl_init(AnimCtl *c, const AnimDesc *table, uint32_t ntable);   /* 0x435980 + 0x4359d0 */
void anim_ctl_post(AnimCtl *c, int32_t req);                               /* slot 4, 0x480a30 -> 0x435bc0 */
/* slot 5, 0x4359e0: dt seconds of the class's tick; now = the clock's time */
void anim_ctl_tick(AnimCtl *c, InsAnimState *s, const InsModel *m, float dt, float now);
/* 0x435bf0: the length of animation k of request r at the request's speed, in seconds; 0 when it cannot play */
double anim_ctl_len(const AnimCtl *c, const InsAnimState *s, const InsModel *m, int32_t r, int k);

/* 0x43e1c0 from base (the instance's world matrix) at frame of anim: out[k] = node k's matrix, out[0] = base;
 * out has room for nnode + 1 */
void ins_pose(const InsModel *m, const Mb2 *names, int anim, float frame, const Mat34 *base, Mat34 *out);
/* the skinning rows of node k for the .hsm palette: pose[k] . translate(-tail) */
void ins_skin(const InsModel *m, const Mat34 *pose, uint32_t node, float rows[3][4]);
void anim_state_init(InsAnimState *s);
/* instance messages 1..5, 7, 8 (arg[0] = the instance); returns 1 = not now, offer it again next frame */
int anim_msg(InsAnimState *s, const InsModel *m, uint32_t id, const uint32_t *arg, uint32_t nargs, float now);
void anim_clock(InsAnimState *s, const InsModel *m, float now, float dt, int *anim, float *frame);
/* the animation and frame of the clock's last call, without running it (an object already posed in its frame) */
void anim_held(const InsAnimState *s, const InsModel *m, int *anim, float *frame);
/* the port's: a state (its blender with it) kept and put back, for a pose that must leave no trace: the window draws an
 * instance as often as it draws, the game steps it once a tick (docs/FRAME_RATE.md) */
typedef struct {
    InsAnimState st;
    AniBlend b;
    float *slot;             /* the blender's two slots, one after the other */
    uint32_t cap;
} AnimKeep;
int anim_keep(AnimKeep *k, const InsAnimState *s);   /* -1 out of memory: nothing kept */
void anim_put(const AnimKeep *k, InsAnimState *s);
/* 0x435200 (base slot 5), for an instance posed in frame (the clock's frame count +0x00): the CSTM events of the mocap
 * clip playing between the last frame's position and this one's, to fn; nothing unless it also ran in frame - 1 */
void anim_events(InsAnimState *s, int32_t frame, AniEventFn fn, void *user);
/* GetAnimDuration 0x435920: the length of anim in seconds (the .ani clip's for 1000 + clip), 0 when there is none */
float anim_len(const InsAnimState *s, const InsModel *m, int anim);
/* 0x435e70: anim is a valid id for this instance (-1 .. nanim - 1, or 1000 + a clip of its .ani) */
int anim_valid(const InsAnimState *s, const InsModel *m, int anim);
/* 0x435d70: play a from now at speed, then the queue q1..q3; an id the instance cannot play becomes 0 */
void anim_play(InsAnimState *s, const InsModel *m, float now, float speed, int32_t a, int32_t q1, int32_t q2,
               int32_t q3);
/* 0x435e30: one pass of a at the current speed (+0xc4) in seconds, -1 when the instance cannot play it */
float anim_pass_len(const InsAnimState *s, const InsModel *m, int32_t a);

/* 0x43f800: bind[k] = the track named as node k + 1 (its .mb2 name), -1 = none; bind has room for m->nnode */
void ani_bind(const Ani *a, const InsModel *m, const Mb2 *names, int32_t *bind);
/* 0x43de80 + 0x43e730: the nodes posed by clip at t seconds, in model space from the identity, then base . that.
 * out[0] = base; out has room for nnode + 1 */
void ani_pose(const Ani *a, const int32_t *bind, const InsModel *m, const Mb2 *names, int clip, float t,
              const Mat34 *base, Mat34 *out);
/* the same through the instance's blender (0x441f70 for every tracked node); b may be NULL. w = 1 - +0x10 / +0xc, the
 * new clip's share; w >= 1 or no blend: the clip alone (the slots still take the pose) */
void ani_pose_blend(const Ani *a, const int32_t *bind, const InsModel *m, const Mb2 *names, int clip, float t,
                    AniBlend *b, float w, const Mat34 *base, Mat34 *out);
/* 0x442410: the slerp of the samplers (short arc, a lerp past |dot| 0.999), r = b's share */
void ani_slerp(const float a[4], const float b[4], float r, float out[4]);
/* the pose of the instance's animation at frame, whichever walk it needs: ids >= 1000 the mocap one (frame in s) */
void anim_pose(const InsAnimState *s, const InsModel *m, const Mb2 *names, int anim, float frame, const Mat34 *base,
               Mat34 *out);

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

/* ---- .gel: the collision/visibility mesh, kd-tree and sectors (FORMAT_GEL.md; loader 0x413d50, gel.c) ---- */
typedef struct {
    int32_t type;            /* low 16 bits axis, high 16 bits the sector of the subtree here or -1 */
    float d;                 /* p[axis] + d <= 0 goes to child[0] */
    int32_t child[2];        /* >= 0 node, < 0 cell ~child */
} GelNode;

typedef struct {
    uint32_t n;
    float plane[4];          /* nx, ny, nz, d */
    uint32_t *idx;
} GelPoly;

typedef struct {             /* cells and sectors */
    uint32_t np;
    uint32_t *poly;
    float bbox[6];           /* xmin, xmax, ymin, ymax, zmin, zmax */
    int32_t link[6];         /* faces -x +x -y +y -z +z: INT_MIN none, < 0 cell ~link, >= 0 root in node[] */
    uint32_t nn;
    GelNode *node;
    uint32_t nref;           /* cells only, from the .col (cell+0x40): the objects in the cell, */
    uint32_t *ref;           /* (phase mask << 16) | object slot (cell+0x44) */
} GelCell;

typedef struct {
    uint32_t npoly, ngroup, nvert, ncell, nnode, nsect;
    GelPoly *poly;
    uint32_t *group_end;     /* exclusive end polygon of each group */
    float *vert;             /* nvert x 3 */
    GelCell *cell, *sect;
    GelNode *kd;
} Gel;

int gel_load(const wchar_t *path, Gel *out, char *err, size_t errn);   /* 0 = loaded, every byte read */
void gel_free(Gel *g);
int col_load(const wchar_t *path, Gel *g, char *err, size_t errn);   /* 0x41c560; 0 = loaded, every byte read */
int32_t gel_cell_at(const Gel *g, const float p[3]);                    /* 0x414330 */
int32_t gel_sector_at(const Gel *g, const float p[3]);                  /* 0x414370 */
int32_t gel_floor_group(const Gel *g, const float p[3], int32_t *poly); /* 0x416d90(p, -1); -1 = no floor */

/* the floor query 0x4169e0 (docs/PLAYER_MOVE.md §4): its globals 0x4ec1e0..0x4ec214 */
#define GEL_FLOOR_CELLS 64
typedef struct {
    int type;                /* 0x4ec1f0: 1 none, 2 the world, 3 an instance */
    float dist;              /* 0x4ec1f4: how far below p, along y */
    float height;            /* 0x4ec1f8: p.y - dist */
    int32_t poly;            /* 0x4ec1fc: the world polygon, or the instance's press node index; -1 none */
    float plane[4];          /* 0x4ec1e0: the floor's plane in world space */
    int32_t cell;            /* 0x4c6140: the cell of a world hit */
    uint32_t inst;           /* 0x4ec204: an instance hit's ref & 0xffff (its object slot) */
    uint32_t ncell;          /* 0x4ec20c / 0x4ec210: the cells walked, whose .col refs are tested after */
    int32_t cells[GEL_FLOOR_CELLS];
} GelFloor;
/* 0x416ad0: stamp has npoly entries, gen is this query's (0x4ec268, one more each query) */
void gel_floor_world(const Gel *g, const float p[3], int32_t cell, uint32_t *stamp, uint32_t gen, GelFloor *out);

/* the ray 0x416410 (docs/RAY.md): its globals 0x4ec1e0..0x4ec214 as it leaves them */
#define GEL_RAY_CELLS 256
typedef struct {
    int type;                /* 0x4ec1f0: 0 nothing before b, 1 a = b (no exit face), 2 the world, 3 an instance */
    float frac;              /* 0x4ec1f4: where along a -> b, 0..1 (an instance that holds a: 0) */
    float plane[4];          /* 0x4ec1e0: the polygon's plane in world space */
    int32_t poly;            /* 0x4ec1fc: the world polygon, or the instance node's polygon index */
    int32_t cell;            /* 0x4c6140: the cell of a world hit, -1 out of the world */
    uint32_t inst;           /* 0x4ec204: an instance hit's ref & 0xffff (its object slot) */
    int32_t node;            /* 0x4ec208: an instance hit's press node, in the model's press list */
    uint32_t ncell;          /* 0x4ec20c / 0x4ec210: the cells walked, whose .col refs are tested after */
    int32_t cells[GEL_RAY_CELLS];
} GelRay;
/* 0x4164f0: the world half of the ray from a to b, from cell (-1 = a's). stamp has npoly entries, gen is this
 * query's. Leaves type 0 (or 1) or 2 with the nearest polygon a sees from its front whose plane b is behind */
void gel_ray_world(const Gel *g, const float a[3], const float b[3], int32_t cell, uint32_t *stamp, uint32_t gen,
                   GelRay *out);

/* the walls of the player's sweep (docs/PLAYER_MOVE.md §9). 0x417700: the cells the band [c.y - down, c.y + up] of
 * radius r touches, from cell (-1 = c's), flooding through the links; stamp has ncell entries, gen is this query's;
 * out has room for ncell. 0x4179c0 / 0x43d010 (obj): the body against one polygon (v in world space or the query's
 * frame, pl its plane in world space), in floats. gel_frame_point: a .gel vertex through that frame (0x414f2f) */
uint32_t gel_walk_cyl(const Gel *g, const float c[3], float r, float up, float down, int32_t cell, uint32_t *stamp,
                      uint32_t gen, int32_t *out);
int gel_cyl_poly(const float (*v)[3], uint32_t n, const float pl[4], const float c[3], float r, float up, float down,
                 int obj, float mx[3], float mn[3]);
void gel_frame_point(const float F[12], const float p[3], float out[3]);

/* ---- .vis: per sector, what can be seen from each floor group (FORMAT_COL_VIS_LIT.md §2; loader 0x414420) ---- */
typedef struct {
    uint32_t id;             /* the floor group (.gel group) the viewer stands on */
    uint32_t npair;
    uint32_t *pair;          /* npair x (sector, group) */
} VisEntry;

typedef struct {
    uint32_t nentry;
    VisEntry *entry;
} VisSector;

typedef struct {
    uint32_t nsect;
    VisSector *sect;
    uint32_t ngroup;
    uint8_t *table;          /* group+0x18: table[g * ngroup + f] != 0 = group g may be drawn from floor group f */
} Vis;

/* 0 = loaded. The table starts as LoadLevel leaves it (0x406d13): each group seen from itself only, until the level's
 * scripts open pairs (vis_show and co., the instance messages 91/92/95) */
int vis_load(const wchar_t *path, const Gel *g, Vis *out, char *err, size_t errn);
void vis_free(Vis *v);
void vis_hide(Vis *v, int32_t a, int32_t b);       /* 0x414710 (message 91): a and b no longer see each other */
void vis_show(Vis *v, int32_t a, int32_t b);       /* 0x414750 (message 92): a and b see each other */
void vis_show_one(Vis *v, int32_t a, int32_t b);   /* 0x414790 (message 95): group b seen from floor group a */
/* 0x4143c0: NULL when the sector has no entry for the floor group under p (the original then draws no world) */
const VisEntry *vis_entry(const Gel *g, const Vis *v, const float p[3], int32_t *sector, int32_t *floor);
/* 0x4147b0 + 0x40b1ff: the .sts batches (= .gel groups) to draw from floor group floor, in the original's order;
 * out has room for ngroup */
uint32_t vis_groups(const Gel *g, const Vis *v, const VisEntry *e, int32_t floor, uint32_t *out);
/* the second half of 0x4147b0: the sectors whose objects (sector+0x44) are offered to the frame, in the order it walks
 * them: the sectors of the entry's pairs whose group is kept from floor group floor. out has room for nsect */
uint32_t vis_sectors(const Gel *g, const Vis *v, const VisEntry *e, int32_t floor, uint32_t *out);

#endif
