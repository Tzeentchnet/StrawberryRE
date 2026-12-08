/* camera.h - the game camera (ROADMAP Phase 5, docs/CAMERA.md): camera 0's holders at 0x4da4f0 (the free one) and
 * 0x4dbac0 (the scripts'), each with its CCactusCameraMotionManager, the motions the levels use (kind 2, at an
 * instance; kind 10, "2DCAMERA", following the player along the Ways), the interpolators (CCactusInterpolator,
 * 0x4134e0 .. 0x413620) of the eye, the look-at and the fov, and the messages 500..564 (0x40d260).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CAMERA_H
#define CAMERA_H
#include <stdint.h>
#include <stdio.h>

/* CCactusInterpolator (0x34 bytes): from -> *to over a time or at a speed, linear or eased */
typedef struct {
    float t;            /* +0: seconds since the start */
    float len;          /* +4: the length, or the speed when by_speed */
    int by_speed;       /* +8 */
    int fn;             /* +0xc: 0 linear, 1 (e^u - 1) / (e - 1), 2 log10(9u + 1) (0x413580) */
    float from[3];      /* +0x10 */
    const float *to;    /* +0x1c: read live at each step */
    float d[3];         /* +0x20 */
    float dist;         /* +0x2c */
    int state;          /* +0x30: 0 idle, 1 running, 2 arrived (the next step answers 0) */
} CamInterp;

/* the reference an instance argument gives (its slot 16: 0x40dd20 = +0xc; the player's 0x454bd0 = +0x2d0) */
typedef struct {
    int32_t slot;       /* -1 = none */
    float v[3];         /* the vector as the host last gave it; the follow camera writes into it */
    float *p;           /* the host's own vector (the player's +0x2d0), or v */
} CamRef;

/* kind 10, the 2DCAMERA (M+0x1330, vtable 0x4bbd6c, update 0x40ed60, init 0x40e930, parameters 0x40eb10) */
typedef struct {
    uint8_t bwd;        /* +4: the backwards state it follows */
    float side0[3];     /* +8: the init's side */
    float d[3];         /* +0x14: its direction, turned toward the player's each frame */
    float acc;          /* +0x20: the 1/500 s steps owed */
    uint8_t lock;       /* +0x24: message 563 */
    int32_t mask;       /* +0x28: 1 the height, 2 x and z */
    float locked[3];    /* +0x2c: the eye last frame */
    float coef;         /* +0x38: COEFF_INTERPOLATION (560 param 3) */
    float ht[3];        /* +0x3c: (0, HEIGHT_TARGET, 0), param 1 */
    CamInterp iht;      /* +0x48 */
    float hc[3];        /* +0x7c: (0, HEIGHT_CAMERA, 0), param 2 */
    float hcur[3];      /* +0x88: this frame's, times M+0x194 */
    CamInterp ihc;      /* +0x94 */
    float dist[3];      /* +0xc8: (DIST_CAMERA_TARGET, 0, 0), param 0 */
    float dcur[3];      /* +0xd4: this frame's */
    CamInterp idist;    /* +0xe0 */
    float front[3];     /* +0x114: (DIST_FRONT, 0, 0), param 4 */
    CamInterp ifront;   /* +0x120 */
    float back[3];      /* +0x154: (DIST_REAR, 0, 0), param 5 */
    CamInterp iback;    /* +0x160 */
    float blend[3];     /* +0x194: the lead it moves to (front or back) */
    CamInterp iblend;   /* +0x1a0 */
} CamFollow;

/* CCactusCameraMotionManager (holder +0x3c) */
typedef struct {
    int32_t kind;       /* +0x198: 0 none, 2 at an instance (0x410d40), 10 the follow; 3, 5, 6, 7, 9 not ported */
    CamRef pos;         /* kind 2: M+0x10, the instance's +0xc */
    CamRef target;      /* kind 10: M+0x17c, what it follows (the player's +0x2d0); it writes the look-at's lead
                         * into it */
    float w[3];         /* M+0x180: minus the player's facing (0x44c7a4) */
    uint8_t bwd;        /* M+0x18c: her +0x29f */
    float r190;         /* M+0x190: the side distance's factor, 1 from the follow's init */
    float r194;         /* M+0x194: the camera height's factor; the stick moves it, it drifts back to 1 */
    CamFollow fol;      /* M+0x1330 */
    float out[3];       /* M+0x1504: the motion's eye */
} CamMotion;

/* a holder (0x41e8 / 3 bytes): CCactusCamera */
typedef struct {
    float fov;          /* +4: degrees across (at 4:3) */
    float fov0;         /* +8: message 501 */
    float r[3], u[3], f[3];   /* +0xc, +0x18, +0x24: right (up x forward), up, forward */
    float eye[3];       /* +0x30 */
    CamMotion m;        /* +0x3c */
    CamInterp ieye;     /* +0x154c: message 503 */
    CamInterp ifov;     /* +0x1580: message 506 */
    int32_t eye_mode;   /* +0x15c0: 1 while 503's glide runs */
    /* the scripts' holder (0x4dbac0) only */
    CamRef look;        /* +0x15c4: message 502 */
    float tgt[3];       /* +0x15c8 */
    float off[3];       /* +0x15d4: (0, h, 0) */
    float at[3];        /* +0x15e0: the look-at */
    CamInterp ilook;    /* +0x15ec: message 504 */
    int32_t look_mode;  /* +0x1620 */
    uint8_t zoom;       /* +0x1624: message 505 */
    float zoom_w;       /* +0x1628 */
    float up[3];        /* +0x163c */
} CamHolder;

typedef struct {
    int32_t sel;        /* 0x4de6d0: 0 the free holder, 1 the scripts', 2 the cinematic one */
    CamHolder h[3];     /* 0x4da4f0, 0x4dbac0, 0x4dd108 */
    int32_t cine;       /* 0x4de6cc (holder C's +0x15c4): message 550's object slot, -1 = none */
    int32_t unported;   /* the last message or kind not ported, for the log */
} Camera;

/* What the camera asks of the game */
typedef struct {
    void *ctx;
    /* an instance argument's slot 16 vector into ref (its own, or ref->v filled), 0 = no such object */
    int (*ref)(void *ctx, CamRef *ref);
    /* the object's +0x40 axis (528's init direction) */
    int (*axis)(void *ctx, int32_t slot, float out[3]);
    /* the object posed this frame: the world matrix (columns x, y, z, position) of its first mesh node with the
     * node flag 0x800 (N+4), 0 = none (holder C, 0x40f7c0) */
    int (*node)(void *ctx, int32_t slot, float m[3][4]);
} CamHost;

void cam_init(Camera *c);
/* CCactusInterpolator for others: 0x4134e0 (a length) or 0x413540 (by_speed: a speed), and 0x413620 */
void cam_interp_start(CamInterp *ip, float len, int fn, const float from[3], const float *to, int by_speed);
int cam_interp_step(CamInterp *ip, float dt, float out[3]);
/* messages 500..564 for camera 0 (0x40d260): 1 = handled */
int cam_msg(Camera *c, const CamHost *h, uint32_t id, const uint32_t *args, int nargs);
/* 0x44bc40 for a player, before the cameras run: her facing (S+0x10), +0x29f, her steering's +0x134 */
void cam_feed(Camera *c, float dt, const float face[3], uint8_t reverse, float turn134);
/* 0x40c320 for camera 0 with the frame's dt: the selected holder's frame */
void cam_tick(Camera *c, const CamHost *h, float dt);
/* 0x40c190(0): the fov of the holder 0x4de6d0 selects (+4); 0x40bf80(0, f): its +8, which the holder's frame moves
 * +4 to */
float cam_fov(Camera *c);
void cam_set_fov(Camera *c, float f);
/* the selected holder */
const CamHolder *cam_cur(const Camera *c);
/* 1 once a script has given the selected holder a motion, or selected the cinematic one */
int cam_live(const Camera *c);
/* tools/camcmp.py's CAM and FOL lines */
void cam_log(const Camera *c, FILE *f, int32_t t);

#endif
