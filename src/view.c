/* view.c - StrawberryRE.exe --view LEVEL: the first thing drawn through the render interface (ROADMAP Phase 5). It
 * loads a level's .mat and .sts and draws the static world as the original's world pass does (0x4208b0 opaque, then
 * 0x420c20 blended, FORMAT_STS.md §3), with a free camera. --shot writes the main target as a PNG and exits, for
 * comparing with the original in the same folder and between backends.
 * The sky backdrop (0x40a5c0) is drawn first, as in the original's frame (RENDER_STATES.md §2). Then the .hsm models
 * at their .ins instances, through the skinned path (0x426650), posed by their .ins node animation (src/level/anim.c).
 * On the tag-0x400 levels the scrolling backdrop band of 0x433390 (src/parallax.c) is drawn after the opaque world.
 * The world batches are culled as the original culls them: the .vis entry of the sector and floor group under the
 * camera (0x4143c0) names the .gel groups, which are the .sts batches, to draw (0x4147b0; src/level/gel.c), as far as
 * the group table lets them be seen from that floor group. The level's own code opens that table in its first ticks,
 * so the viewer runs it in the C VM (script_start). A camera over no floor has no entry: the original then draws no
 * world, the viewer draws all of it. FORMAT_COL_VIS_LIT.md §2.1.
 * The code keeps running while the viewer is open, 100 ticks a second: the instances play the animations its PlayAnim
 * messages (1..5, 7, 8) start. --time S runs it S seconds before the first frame. Of the engine it gets the player's
 * volume events, for a player who stands where she starts (player_volumes, FORMAT_INS.md §10), and the answers to
 * the SENDNOWs 9, 482, 1175 and 1181. The mocap (.ani) clips are played where a class or the code picks them
 * (FORMAT_ANI.md §8): birds and bats (types 100, 101) walk their NpcPaths (src/npc.c) on the request 0x462940 picks, the player
 * chooses hers as src/player.c does (the scripts' walks, standing, her idle fidgets; FORMAT_ANI.md §9), and type 190
 * plays the clips the scripts name (445..447). Not drawn yet: the friends' dialogue cards (types 110/200). The player
 * and the friends blink, pull faces and talk through their texture lists (src/face.c, docs/FACE.md), and the clips'
 * CSTM events reach their listeners.
 * --anim-log FILE runs the code and the classes for --time S without a window and logs the player's requests, picks
 * and volume changes (tools/animcmp.py), and the faces and events (tools/facecmp.py).
 * --vm-gaps FILE skips the VM's ticks that a run of the original skipped (its "# GAP A B" lines, tools/vmtrace.py), so
 * the compare tools line up after its long frames (vm_gap, docs/VM.md §5); a line "10 10" says that run ticked twice
 * at 10 (vm_frame_x_dt).
 * --vm-frames FILE runs the frames of a run of the original instead of one 0.01 s frame per VM time (its "T dt" lines,
 * tools/vmtrace.py frame_args): each frame with its own dt after a tick at the frame before's label (vm_frames_load,
 * docs/VM.md §5). Where its lines carry the original's rand() seed at each tick, the tick at 0 takes it and the later
 * ones check it (vf_seed: VFSEED and VFRAND lines); --vm-frames-reseed, a test, takes it at every tick. Its "P"
 * lines are the frames before the tick at 0 (the load's, page 0x20's, the closing one: page_frames).
 * The characters are drawn as the original draws them (FORMAT_VSH.md §4.4): objects whose +0x128 has 0x20 go through
 * SkinnedCartoon and the toon ramp, lit by the key light that follows the camera when they ask for lights (0x41).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "view.h"
#include "crtrand.h"
#include "dialog.h"
#include "lossfade.h"
#include "gasjet.h"
#include "cloud.h"
#include "sway.h"
#include "sprite.h"
#include "town.h"
#include "wind.h"
#include "flutter.h"
#include "crate.h"
#include "ekovm.h"
#include "face.h"
#include "png.h"
#include "controls.h"
#include "gametext.h"
#include "gencfg.h"
#include "disc/disc.h"
#include "parallax.h"
#include "npc.h"
#include "tool.h"
#include "plant.h"
#include "wand.h"
#include "particle.h"
#include "swarm.h"
#include "splatbird.h"
#include "dreamtank.h"
#include "input.h"
#include "pad.h"
#include "texpack.h"
#include "text.h"
#include "hud.h"
#include "menu.h"
#include "collect.h"
#include "voice.h"
#include "sound.h"
#include "audio.h"
#include "video.h"
#include "player.h"
#include "soft.h"
#include "way.h"
#include "ride.h"
#include "camera.h"
#include "level/level.h"
#include "render/rhi.h"

static FILE *g_facelog;      /* --anim-log: the FACE lines go here too */
static int32_t g_facetime;   /* the VM time they are logged at */
static int g_facelogx;       /* --face-log: and each face's step as an FT line (tools/facecmp.py --frames) */
static int g_diallogx;       /* --dial-log: each dialogue card's placement as a DX line (tools/dialcmp.py --frames) */
static uintptr_t g_obj0;     /* the address of World.obj, to name the object */

void say(const wchar_t *fmt, ...);
void say_err(const wchar_t *fmt, ...);

typedef struct { float m[4][4]; } Mat4;   /* row vectors, as D3DX */

static Mat4 mul(const Mat4 *a, const Mat4 *b)
{
    Mat4 r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j] +
                        a->m[i][3] * b->m[3][j];
    return r;
}

/* The camera of the original is mirrored: live, its view x projection (c0..c3 of 0x426650, tools/vsconst.py on
 * Garden) has a negative determinant, with right = forward x up. That is why the world draws with CULL_CW where D3D9
 * defaults to CCW. The same basis is used here, so the picture and the winding match the original. */
static void camera_axes(float yaw, float pitch, float r[3], float u[3], float f[3])
{
    f[0] = cosf(pitch) * sinf(yaw), f[1] = sinf(pitch), f[2] = cosf(pitch) * cosf(yaw);
    r[0] = -cosf(yaw), r[1] = 0, r[2] = sinf(yaw);                  /* forward x up, normalised */
    u[0] = r[1] * f[2] - r[2] * f[1], u[1] = r[2] * f[0] - r[0] * f[2], u[2] = r[0] * f[1] - r[1] * f[0];   /* r x f */
}

/* the camera object as 0x45c920 reads it (src/dialog.h): rows (-right, up, forward), the fov across at the game's 4:3
 * from the vertical one in degrees (55.41 gives the game's 70) */
static void camera_axes(float yaw, float pitch, float r[3], float u[3], float f[3]);
static void cam_object(DialogCam *c, const float eye[3], float yaw, float pitch, float fovy)
{
    float cr[3], cu[3], cf[3];
    camera_axes(yaw, pitch, cr, cu, cf);
    for (int k = 0; k < 3; k++) c->c[0][k] = -cr[k], c->c[1][k] = cu[k], c->c[2][k] = cf[k];
    memcpy(c->eye, eye, sizeof c->eye);
    c->fov = 2 * atanf(tanf(fovy * 3.14159265f / 360) * 4.0f / 3.0f) * 180 / 3.14159265f;
}

static Mat4 view_matrix(const float eye[3], float yaw, float pitch)
{
    float r[3], u[3], f[3];
    camera_axes(yaw, pitch, r, u, f);
    Mat4 v = { { { r[0], u[0], f[0], 0 }, { r[1], u[1], f[1], 0 }, { r[2], u[2], f[2], 0 }, { 0, 0, 0, 1 } } };
    v.m[3][0] = -(r[0] * eye[0] + r[1] * eye[1] + r[2] * eye[2]);
    v.m[3][1] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    v.m[3][2] = -(f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2]);
    return v;
}

/* D3DXMatrixPerspectiveFovLH */
static Mat4 proj_matrix(float fovy, float aspect, float zn, float zf)
{
    float ys = 1 / tanf(fovy / 2), xs = ys / aspect;
    Mat4 p = { { { xs, 0, 0, 0 }, { 0, ys, 0, 0 }, { 0, 0, zf / (zf - zn), 1 }, { 0, 0, -zn * zf / (zf - zn), 0 } } };
    return p;
}

static int write_png(const wchar_t *path, const uint32_t *bgra, int w, int h)
{
    FILE *f = _wfopen(path, L"wb");
    if (!f) return -1;
    int rc = png_write(f, bgra, w, h, (size_t)w * 4);
    if (fclose(f)) rc = -1;
    return rc;
}

/* ---- the level on the GPU ---- */
typedef struct {
    RhiBuffer *vb, *ib;
} GpuBatch;

typedef struct {
    RhiBuffer *vb[HSM_NSTREAM], *ib;
} GpuMesh;

/* An entry of the pose cache 0x50cce8 (0x434d70, 0x434e50, docs/FORMAT_INS.md §9.1): what it was taken for (its data
 * +4..+0x14: the object's +0xc, +0xd4, +0xd0) and the frame it was last taken or hit in (+0xc, -1 at first) */
typedef struct {
    float pos[3];
    int32_t anim;
    float frame;
    uint32_t stamp, use;
} PoseCacheEntry;

/* its six buckets (0x435f8e..0x435ffa, 0x4445f0: count, then bytes): an object takes the first whose size less 0x40
 * exceeds (3 nodes + mesh nodes) x 16 + 4 */
#define PC_NB 6
#define PC_N (256 + 32 + 16 + 8 + 8 + 4)
static const uint16_t pc_count[PC_NB] = { 256, 32, 16, 8, 8, 4 };
static const uint16_t pc_size[PC_NB] = { 0x100, 0x400, 0x1000, 0x1400, 0x1800, 0x2000 };

/* An object of the level's table ([0x4eb1b8]+0x40, one per .ins slot) as far as the frame's object list and the
 * cull need it. The original keeps each attached object in its sector's list (sector+0x44, link +0x28, new ones at
 * the head: 0x413a50); 0x4147b0 walks those lists. */
typedef struct {
    int32_t model, inst;     /* the .ins instance in this slot, -1 = none */
    int32_t sector;          /* +0x1c: 0x414370 at the instance's position; -1 = detached (hidden or outside) */
    int32_t floor;           /* +0x18: 0x416d90(pos, -1); -1 when detached */
    int32_t floor2;          /* +0x80: message 93, a second floor group whose bits also show the object */
    int32_t next;            /* +0x28 */
    uint32_t type;           /* the last message 1200's type, 0xFFFFFFFF = none (an .ins instance, vtable 0x4bc270) */
    uint32_t stamp;          /* +0x20: the frame that listed it */
    uint32_t pgen;           /* +0x64: the frame its clock 0x4438a0 posed it in (World.pose_gen), 0 = never */
    int32_t pc_e;            /* +0xa0: its entry in the pose cache (World.pc) + 1, 0 = none */
    int pc_no;               /* +0xa8 cleared: too big for every bucket of the pose cache (the ctor's -1 = 0 here) */
    int sph;                 /* +0xac: 1 = the cull keeps its sphere and does not pose it while it stands still; 2 =
                              * never (the loader's, 0x41df73: a model with light nodes); 0 = the next cull poses it */
    uint32_t fstamp;        /* +0x20 as the floor query uses it: the query (World.floor_gen) that tested it */
    uint32_t vstamp;         /* +0x20 as the player's volumes use it (0x43cf50): her query (World.vol_gen) that asked it,
                              * which also posed it (slot 20); an NPC's test reads that pose (obj_volumes) */
    int cut;                 /* +0x118: message 94, the distance cut of 0x435590 */
    float center[3], radius; /* +0xb0, +0xbc: the bounding sphere 0x435590 computed last */
    float fade;              /* +0x7c: 0, or how far into the last 400 units before the cut */
    float clear;             /* +0x78: how far faded out (0 = opaque), moved toward clear_to by the tick 0x456920 */
    float clear_to, clear_rate; /* +0x158, +0x15c: message 320's target (n / 100) and 321's rate (n / 100 per s) */
    uint8_t hold0, hold1;    /* +0x160, +0x161: the camera's hold (slot 31 0x4568f0) of the last frame and of this one */
    uint32_t cword;          /* the class word's (+0x164, slot 8) bits that message 1201 sets and 1202 clears: 0x800,
                              * 0x1000 (the camera's hold, 0x44c9ef), 0x2000 */
    uint8_t gone;            /* +8 bit 0x40: faded past 0.9 (clear_tick_all); the floor and wall queries skip it */
    uint8_t moves;           /* +8 bit 0x20, as far as ported: the dream plant (0x46c9b5) and its leaves (360); dyn_list */
    int drawn;               /* +8 bit 0x80 this frame */
    uint8_t dark;            /* listed, but neither its floor group nor floor2's is seen in this frame: the culls drop it
                              * (0x4357d3, 0x466494). Only a camera zone (message 90, kind 0) lists such an object */
    uint8_t late;            /* +0x9c = 0x4d62ec (messages 372, 426, 455): 0x443014 links its render blocks into that
                              * list, which 0x40adf0 draws last, after clearing the depth (draw_models) */
    AnimCtl *ctl;           /* the class's animation controller (types 1, 100, 101), NULL = none */
    int32_t own_ani;         /* type 190: the .ani message 445 loaded (+0x16c), an index of World.ani; -1 = none */
    uint32_t look;           /* +0x128: 0x20 = drawn with SkinnedCartoon (mode 5), 0x41 = asks for lights (0x434950) */
    uint32_t color;          /* +0x134: the ambient c5, 0x00RRGGBB / 128 (0xFF404040 from 0x434860 with shaders) */
    Soft *soft;              /* +0x98: message 122 [inst, 3], the soft press (src/soft.c); NULL = none */
    uint8_t touched;         /* the player has stood on it (--anim-log writes its SOFT line every tick from then) */
    TexList tex;             /* inst+0x120/0x124: its model's materials with more than one frame (src/face.c) */
    Face *face;              /* the face controller: the player's +0xc58, type 200's +0x16c; NULL = none */
    int placed;              /* a class wrote its matrix (type 110's card, 0x45c920; the NPCs, 0x463b80): rows replace
                              * the .ins placement */
    uint32_t sgen;           /* the frame (World.pose_gen) a placer drew it in at +0x78 = 0 before setting +0x78 = 10
                              * (type 110's cards 0x45c920, type 210's cones 0x45bea0: slot 3 with -1); 0 = never */
    Npc *npc;                /* types 100 and 101: their walk along an NpcPath (src/npc.c); NULL = none */
    NpcPoint *npts;          /* type 50, an NpcPath: its records per trajectory point (+0x16c, message 304) */
    TownBonus *tbonus;       /* type 70, a bonus of MG_02's game (src/town.c); NULL = none */
    TownGame *tgame;         /* type 71, MG_02's game */
    SprMark *mark;           /* the sprite module's marks (0x491de0): type 360's +0x178 (one), type 130's +0x194 (7) */
    struct Bag *bag;         /* type 130 (the bag of icons; NULL = none) */
    FlutterArea *farea;      /* type 302, a butterfly area: its +0x180 (src/flutter.c); NULL = none */
    uint8_t fa_on;           /* type 302: +0x178, 1 from its ctor and slot 2, message 491 [obj, on] */
    Hive *hive;            /* type 301, a beehive: its +0x17c (src/flutter.c); NULL = none */
    uint8_t hv_on;           /* type 301: +0x178, 1 from its ctor and slot 2; 0, 1 or 2 from messages 485..488 */
    uint8_t hv_listed;       /* it ticked in the last list: slot 18 0x4681a0 stops its sound as it leaves */
    int32_t hv_mode;         /* +0x424: 1 from its ctor, message 485 [obj, on] */
    Firefly *firefly;        /* type 303, the fireflies: its +0x17c (src/flutter.c); NULL = none */
    uint8_t ff_on;           /* type 303: +0x178, 1 from its ctor and slot 2; message 483 [obj, on] */
    Dandelion *dandelion;    /* type 300, a dandelion: its +0x17c (src/flutter.c); NULL = none */
    uint8_t dd_on;           /* type 300: +0x178, 1 from its ctor, slot 2 and message 476; 477 sets 0 */
    Crate *crate;            /* type 11, an exploding box: +0x170.. (src/crate.c); NULL = none */
    struct {                 /* type 27, a gift box (docs/COLLECT.md §7) */
        int32_t state;       /* +0x178: 0 shut, 1 opening, 2 the butterfly flies, 3 its seeds given, 4 empty */
        float clock;         /* +0x17c */
        int32_t next;        /* +0x180: the next seed to give */
        int32_t seed[10];    /* +0x184: its seeds (message 473) */
        int32_t n;           /* +0x1ac */
    } gift;
    struct {                 /* type 270, what an NPC carries and drops (docs/NPC.md §5.4) */
        int32_t npc;         /* +0x16c: the NPC that picked it up (slot), -1 = none */
        int32_t state;       /* +0x170: 0 put away, 1 carried, 2 falling, 3 fading out */
        uint8_t fall;        /* +0x174: set by the drop, so the fall ends on the floor (never 0 after one) */
        float clock;         /* +0x178 */
        float vy;            /* +0x17c: the fall's speed */
    } cr;
    uint8_t in_gift;         /* type 20: +0x17c, set by 473 (a gift box's seed): its take neither bursts nor leaves its
                              * volume */
    int hv_snd;              /* +0x410: its sound's voice (sound event 0xb), -1 = none */
    float hv_vol;            /* +0x414: that sound's volume, 0..1 */
    uint32_t tj_flags;       /* the trajectory +0x8c's T+0 (bits 17..21, TJ_*): its path follower (messages 10..12, 17) */
    float tj_start, tj_dur;  /* T+4 the game clock at the start, T+8 the time to run the path once */
    float tj_pause;          /* T+0xc: the time run when message 12 paused it */
    int tj_own;              /* a soft press's +0xc is the follower's (rows' translation) until its tick after the
                              * path stopped (traj_step, obj_base) */
    int em_snd;              /* type 370, a sound emitter: +0x16c, its looping sound's voice, -1 = none */
    float em_pos[3];         /* +0x170: where it sounds (its node with N+8 bit 2) */
    float em_clock;          /* +0x17c: the time to its next one-shot */
    float rows[3][4];        /* +0x34..+0x54 times +0x58..+0x60 as column vectors, +0xc in column 3 */
    float pick_clock;        /* types 21 and 23: +0x17c, the respawn clock (src/collect.c); type 325 the same; type 22
                              * +0x178, its take's clock (0.75 s) */
    PartKeyFx kfx;           /* type 22: +0x17c, its sparkles (0x494b90, 0x494bb0) */
    float pow_len;           /* types 24..26, the power-ups: +0x17c, what the take gives her (10 s, message 305) */
    uint8_t taken;           /* type 325: +0x178, taken (0x466b20) until its reset brings it back */
    uint8_t seen;            /* types 20, 21, 23 and 325: +0x174, within 5000 of the camera and in its view (0x466390,
                              * sphere_seen); a pickup's sparkles start when it becomes set (pick_fx_tick) */
    uint8_t pw_on, pw_was;   /* type 240, the pinwheels (docs/PINWHEEL.md): +0x178 on (messages 465 / 466), +0x175
                              * seen the tick before (0x466390); seen is its +0x174 */
    uint8_t pw_listed;       /* it ticked in the last list: slot 18 0x468870 stops its sound as it leaves (type 160's
                              * 0x46aa50 the same); type 160 also keeps pw_on (+0x178, started) and pw_was (+0x175) */
    uint8_t t160_snd;        /* type 160: +0x179, its sound event 0x1e on */
    float pw_d2;             /* +0x17c: its distance to the eye, squared, from its sparks' timer (0x491060) */
    float wade_len;          /* type 325: +0x180, the wade it gives (10 s; message 493 [obj, n]: n s) */
    SeedFly seed;            /* type 20: a dropped seed's throw and flight; seed.left (+0x18c) is its retake delay */
    uint32_t mask;           /* +0x150: the draw skips the .hsm packs whose field4 has none of these bits (0x44283f);
                              * 0xffffffff from the base ctor 0x434600, type 60 picks its outfit's variant */
    PartMote mote;           /* type 8: +0x16c, +0x170, +0x174 (src/particle.c) */
    struct {                 /* type 326, the wand's dream convertible that comes back (t326_tick, docs/TOOLS.md §9.5) */
        int32_t state;       /* +0x178: 0 waiting, 1 coming back, 2 out, 3 still, 4 fading out, 5 fading in */
        float timer;         /* +0x17c */
        float back;          /* +0x180: 5 s, its wait from the conversion (less the 2 of state 1) */
    } t326;
    struct {                 /* type 340, a gift stand of the Garden (t340_tick, docs/COLLECT.md §9) */
        int32_t item;        /* +0x16c: the progress's bonus byte it sells (message 351) */
        int32_t holder;      /* +0x174: the dialogue holder (type 110, message 353), -1 = none */
        int32_t gift;        /* +0x178: what it shows once bought (message 354), -1 = none */
        uint32_t text;       /* +0x188: its line, three text ids from here (0x464840) */
        uint8_t owned;       /* +0x18c: the progress's byte (0x45eb90), or bought */
        uint8_t in;          /* +0x18d: she is in its volume this frame (message 352, cleared by each tick) */
        float pulse;         /* +0x190: the price's pulse, 1 when she asked without the seeds */
        float cool;          /* +0x194: the time before "I'm sorry!" again */
        int32_t state;       /* +0x198 */
        float timer;         /* +0x19c */
    } t340;
    int32_t shadow_n;        /* +0x13c: the most lights it casts a shadow from (0x429620); 0 = none (ctor 0x4345ee) */
    float shadow_a, shadow_b; /* +0x140, +0x144: the shadow's darkness a + (b - a) x the light's weight */
    uint32_t shadow_gen;     /* +0x148: the frame (World.shv_frame) its shadow was last built in */
} Obj;

/* A shadow volume strip of 0x428e90 (a node of the shadow manager's list [0x50ba3c]+8): its darkness (+8), the first
 * of its vertices in World.shv_v and their count (+0x34, +0x3c); a triangle strip */
typedef struct {
    float key;
    uint32_t first, n;
} ShadowStrip;

/* A mocap file, loaded once by name (LoadMocap 0x406ff0 loads the level's set; 0x468ac0 those the scripts name) */
#define MAX_ANI 12
typedef struct {
    char name[32];
    Ani ani;
    int ok;
} AniFile;

/* ---- App's state 2 (App+0 = 2, 0x401d60(2)): App::BootStep 0x401f20, the videos (docs/VIDEO.md) ----
 * App::Frame runs it alone: no game, no menu, no sound frame, nothing drawn but the video (its DirectShow window
 * covers the game's). */
typedef struct Boot {
    int on;           /* App+0 == 2 */
    int sub;          /* App+0xf0: 0 the next video is opened, 1 it plays */
    int idx;          /* App+0xf4: its number; the logos 0, 1, 2, ... until one is missing, the trailer 10 or 20 */
    int wait;         /* App+0xfc: frames left before a key may skip (60 from the open) */
    int skip_logos;   /* the shim's SkipIntro (StrawberryRE.ini, STRAWBERRYRE_SKIPINTRO, --skip-intro / --intro):
                       * 0.avi .. 3.avi answer VFW_E_NOT_FOUND, as src/shim/d3d9_shim.c makes them */
    float vol;        /* [0x4cb018] x 0.01 (0x4020aa): general.cfg's music volume, read at the boot */
    Video *v;         /* App+0xf8 */
    RhiTexture *tex;
    int tw, th, serial;
} Boot;

/* a key of --press: action code from at seconds, one frame or hold seconds (src/view.c's parse_press) */
typedef struct { double at; int code; double hold; int fired; } Press;
/* a control of --pad-press: a button's XINPUT_GAMEPAD bit, or an axis or trigger k (0..5: lx, ly, rx, ry, lt, rt) at v */
typedef struct PadPress { double at, hold; uint16_t bit; int k; float v; int fired; } PadPress;
/* the value a key gives its action: -1 for left and up, as the keyboard's 0x404850 does; and for the second stick's
 * 0x16 and 0x18, which a pad's axis sets with its negative value (0x4043a0) */
static float press_value(int code)
{
    return code == ACT_LEFT || code == ACT_UP || code == ACT_RSTICK || code == ACT_RSTICK + 2 ? -1.0f : 1.0f;
}

/* message 90 [zone, x, kind] (0x43b19b): while the eye is in one of zone's volumes, x is shown or hidden: 0 = x listed,
 * 1 = its floor group drawn, 2 = that and every object standing on it listed, 3 = x hidden, 4 = its floor group hidden.
 * target: x's slot (0, 3) or its floor group when the message came (1, 2, 4) */
typedef struct { int32_t zone, target; uint32_t kind; } ZoneRec;

typedef struct { int ok; float eye[3], f[3], fov; } CamAt;   /* a camera holder's place, for the draw between two ticks */

/* what a ground test 0x4b7210 stood its body on, as 0x4b6ef0 keeps it for the platform motion 0x4b6ac0: hers (+0x314) and
 * her box's (type 350's +0x17c) */
typedef struct {
    int32_t slot;        /* +4: the object, -1 = the world or none (type 0, 0x4b6aa0) */
    uint32_t nd;         /* +8: its press node's index (0x4ec208), here the node itself */
    float local[3];      /* +0xc: the contact point in the node's frame (the inverse of its posed matrix) */
    float pt[3];         /* +0x18: the contact point (her feet on the hit; the floor under the box) */
    float nloc[3];       /* +0x24: the hit's normal in the node's frame, as inv (pt + n) - inv pt */
    float n[3];          /* +0x30: the hit's normal, (0, 1, 0) after 0x4b6aa0: her ground test's ray off the world */
    float floc[3];       /* +0x3c: her facing, negated and laid on the contact's plane, in the node's frame
                          * (0x4b6b30, plat_fwd): the second row of the frame 0x4b6d40 builds */
    int64_t col;         /* +0x54: the VM collision it presses (contact_col), -1 = none */
} Contact;

typedef struct {
    Sts sts;
    Mat mat;
    Ins ins;
    Obj *obj;                /* per object slot (Ins.nslots) */
    int32_t *head;           /* per sector: its first object, -1 = none; one list when there is no .gel */
    uint32_t *sect;          /* scratch: the sectors 0x4147b0 walks this frame */
    uint8_t *gmark;          /* scratch: per .gel group of this frame, 1 = in the group list (its stamp +0), 2 = seen
                              * from the viewport (its bit in +4), 4 = put in the list by a camera zone */
    ZoneRec zrec[64];        /* message 90's records in the order they came ([0x4efd80]+0xd8 heads each zone's) */
    int nzrec;
    int zlog[2];             /* the last ZONE line's records and first zone */
    int zon[64], nzon;       /* 0x4efc68: the records that count in this frame, in its order (zones_at) */
    int32_t *listed;         /* this frame's object list (gel+0x44), in the original's order */
    uint32_t *tick_order;    /* scratch: the slots in class_tick's order */
    uint32_t nlisted, nhead, stamp;
    int32_t always[32];      /* [App+0x94]+0x1334: message 1190's objects, drawn every frame whatever the list and the
                              * cull (0x459b60 from Game::Frame 0x4032d7: slot 3 (1), then (4)) */
    int nalways;             /* +0x13b4: 0 per level (0x459ae0 from the ctor 0x44b5a1) */
    int32_t dyn[1023];       /* 0x4eb1d4: the frame's moving objects the floor and wall queries also test (dyn_list) */
    uint32_t ndyn;
    float cut[3];            /* [0x4efd80]+0xc8..+0xd0: far, far per radius/100, fade length (Garden live) */
    Hsm hsm;
    Gel gel;
    Vis vis;
    Mb2 names;           /* the .mb2: the pose walk tests the first letter of node names */
    AniFile ani[MAX_ANI];
    uint32_t nani;
    int32_t **bind;      /* per model x MAX_ANI: ani_bind of that model to that file, NULL until needed */
    const wchar_t *gamedir, *level;
    InsAnimState **astate;   /* per model, per instance */
    Mat34 *pose;         /* scratch: the largest model's nodes + 1 */
    ShadowStrip *shv;    /* this frame's shadow volumes (src/view.c shadow_build), cleared each frame (0x428e80) */
    uint32_t nshv, capshv;
    StsVertex *shv_v;    /* their vertices: xyz, colour 0 (FVF 0x142) */
    uint32_t nshv_v, capshv_v;
    uint32_t shv_frame;  /* the frames shadow_build ran, from 1 */
    int have_vis;        /* .gel and .vis loaded and --no-vis not given */
    uint32_t *list;      /* the batches to draw this frame, in the original's order */
    uint32_t nlist;
    GpuMesh *mesh;       /* per .hsm object; empty for SKIP */
    GpuBatch *batch;
    RhiTexture **tex;    /* per .mat frame; NULL when no world sub or the sky uses it */
    int sky;             /* the backdrop material (0x50c574), -1 = none */
    int warned_add;
    RhiTexture *ramp;    /* [0x50c580]: the toon ramp of 0x432ce0, stage 1 of mode 5 (FORMAT_VSH.md §7) */
    uint32_t nlight;     /* the .lit's light count; only light 0 is ever placed (FORMAT_COL_VIS_LIT.md §3.2) */
    float light[3], light_range;   /* light 0: +0xc position, +0x34 range */
    int light_fixed;     /* level index 3 (MG_02): 0x402df0 leaves light 0 where the load put it */
    Player player;       /* the type-1 object's state (src/player.c); one player at most (0x404ea0) */
    int32_t player_slot; /* her object slot, -1 = none */
    Tools tools;         /* her tools' controllers +0xc98, +0xc7c, +0xcb8 (src/tool.c), set by message 495 */
    Flutter flutter;     /* tool 4's controller +0xc78 (src/flutter.c): the butterflies about her */
    FlutterQuad flutq[FLUTTER_N];   /* their wings of the frame (0x48ad70, list 4) */
    int nflutq;
    Plants plants;       /* type 60, the dream plants tool 1 grows (src/plant.c; the list 0x559800) */
    /* tool 2 (docs/TOOLS.md §8): her StrawberryBox (message 333, +0xc10) and its fall (type 350's tick), the locks
     * (type 150, the list 0x559858) */
    int32_t sbox;            /* +0xc10: the box's slot, -1 = none */
    int32_t bfly;            /* +0xc00: tool 4's butterfly (message 334, docs/TOOLS.md §10), -1 = none */
    GiftFly gbf;             /* the gift's butterfly, type 111 (src/collect.c, docs/COLLECT.md §7) */
    SplatBird sbird;         /* type 321, [0x545184] (src/splatbird.c, docs/SPLATBIRD.md): slot -1 = none */
    float sb_now;            /* the clock its tick runs with (its bird's clip, the presses' +0x1b0) */
    int sb_prompt;           /* its prompt is drawn this frame (0x457a40) */
    struct {                 /* a stand's price (0x459750 from type 340's tick, in the walk): drawn by this frame's */
        uint8_t on;
        int32_t price;
        float pulse;
    } price;
    DreamTank dtank;         /* type 120, MG_04's game, [0x5595e0] (src/dreamtank.c, docs/DREAMTANK.md): slot -1 = none */
    float tk_now;            /* the clock its tick runs with */
    FILE *tk_seeds;          /* --tank-seeds FILE, a test: the original's "TK t .. seed=S" lines (out/b158/ttr.py);
                              * each tick of type 120 at VM time t starts from the next one's seed (the page's frames
                              * are the machine's, so the stream, and what it drew before, is not the port's) */
    int32_t tk_target;       /* --tank-target N, a test: message 383's target replaced by N (0: kept) */
    float box_vy, box_slide; /* the box's +0x170 (its fall's speed), +0x174 (message 330: along the Way) */
    uint8_t box_fall, box_ground; /* +0x178 (0x45fd50 at the use's end), +0x179 (0x4b7210 found the ground) */
    Contact box_con;         /* +0x17c: what it stands on */
    int32_t lock[16];        /* type 150 in the order messages 1200 made them ("Trop de StrawberryBox Lock !!!") */
    float lock_r[16];        /* +0x240: 1000 from the ctor, message 365 */
    WandObj lock_glow[16];   /* +0x16c: its glow (0x48dfc0, height 100; src/wand.c), ticked by its slot 6 0x46d6c0 */
    uint8_t lock_lit[16];    /* +0x23c: 0x46d5e0 picked it this frame (0x46d6a0: its glow forced to 1) */
    int nlock;
    /* type 310, the bonus collectors' lock (docs/HUD.md §7): its ctor 0x466f50 lists it (0x5593fc, at most 16, "Trop
     * d'instance lock"), its init 0x4670a0 empties it; message 405 (0x4677f0) adds an entry (at most 5, +0x16c, 0x18
     * each), 406 (0x4670c0) makes it the active one (+0x1e8) and the others not. The KeyFinder reads them */
    struct {
        int32_t slot;
        uint8_t active;      /* +0x1e8 */
        int32_t n;           /* +0x1e4 */
        struct {
            int32_t placed, collector, a, b;   /* +0x16c (placed at the lock's marker: not ported), +0x17c, +0x170,
                                                * +0x174: slots, -1 = none */
            float f;         /* +0x178 */
            uint8_t done;    /* +0x180: its collector filled (0x467140, from type 22's tick) */
        } e[5];
        int32_t state;       /* +0x204: 0 idle, 1..5 the fill's sequence (0x4674a0) */
        float eye[3], tgt[3]; /* +0x1ec, +0x1f8: the camera's eye and look-at of the sequence (0x467300) */
        int32_t idx;         /* +0x208: the entry being filled, -1 = none */
        float t;             /* +0x20c: the state's clock */
    } klock[16];
    int nklock;
    /* type 22, the bonus collectors (the KeyFinder's keys, docs/COLLECT.md §6): the current list 0x5586e8 (message
     * 480 appends, at most 20, "Too many Collector bonus in current list"; 481 empties it), its count 0x55873c and
     * the collected count 0x558738 (481 clears it, each take's end adds one) */
    int32_t key[20];
    int nkey, key_got;
    /* tool 3 (docs/TOOLS.md §9): the dream convertible objects 0x534d48, and whether the sequence hides the rest */
    WandList wand;
    WandHud whud;           /* tool 3's HUD of the last tick (src/wandhud.c), drawn by the frame */
    float aspect_hw;        /* the render size's height / width ([0x4ec378]+8 / +4), for 0x48c4a0 */
    float whud_eye[3];      /* --anim-log's WH lines: the frame's camera the HUD was turned into the world with */
    Swarm swarm;            /* type 320 (src/swarm.c), one at most */
    ParticlePool *part;     /* the particle pool [0x5cd0cc]'s list B (src/particle.c): g_part, off the stack */
    float sw_now;           /* the clock its tick and her catch run with ([0x50d174]+0x20) */
    Mat4 frame_vp;          /* the frame's view x projection, for the swarm's icon (0x45da10) */
    int have_vp;
    int wand_hide;           /* App+0x190 bit 0x40 (0x4028b0 after her update): 0x455ab0 */
    float wand_now;          /* the time her blend starts take during the use */
    uint32_t player_id;  /* her instance id (inst+4), the actor of her volume events */
    /* her loss and her start again (docs/PLAYER_MOVE.md §14): the player controller [0x5349b4]'s countdown for
     * player 0 (0x44baf0), SaveAuto's record in her object, the reset list */
    int32_t lose_state;      /* +0x7c: 0 the start's clock, 1 waiting for her state 2, 2 the loss's clock */
    float lose_clock;        /* +0x14 */
    uint8_t save_on;         /* her +0x420: message 1030 saved where she starts again */
    uint8_t save_set;        /* +0x408 / +0x414 written by 0x450fa0 (MG_02's game), without +0x420 */
    float town_y;            /* [0x5597fc]: the floor under the last type-70 bonus made (src/town.c) */
    int32_t ntown;           /* [0x5597f8]: the type-70 bonuses made */
    struct { float pos[3], t; } ripple[32];   /* [0x5585e8]: the traps' ripples (town_ripple) */
    float save_pos[3];       /* +0x408: the instance's place, snapped to the Way */
    float save_dir[3];       /* +0x414: its marker's direction (else her facing), flat, normalized, the Way's */
    CamFollow save_cam;      /* +0x424: the 2DCAMERA's fields from +4 */
    int32_t reset[1024];     /* 0x54415c: the objects whose slot 2 her next start runs ([0x545164] of them) */
    int nreset;
    struct {                 /* type 210, the fade of her loss ([0x558618], vtable 0x4bd510; PLAYER_MOVE.md §14) */
        int32_t self;        /* its slot, -1 = none */
        int32_t obj[3];      /* +0x16c: the objects of its 455s, -1 = none */
        int32_t n;           /* +0x188 */
        uint8_t on;          /* +0x17c */
        uint8_t sparked;     /* +0x18c: its particles started */
        float t, len;        /* +0x180 (counted down), +0x184 */
    } lf;
    Ways ways;           /* the WAY_2D objects (type 5) in the order messages 1200 made them (src/way.c) */
    uint32_t *floor_stamp;   /* per .gel polygon, the floor query that tested it last (poly+4) */
    uint32_t floor_gen;      /* 0x4ec268 */
    float qplane[4];         /* 0x4ec1e0: the plane of the last hit any ray or floor query wrote (ray_test, floor_query);
                              * a miss and a ray that starts inside an object's press node leave it as it was */
    uint32_t vol_gen;        /* 0x4eb190 as the player's volume query 0x43cf50 bumps it (Obj.vstamp) */
    uint32_t pose_gen;       /* [[0x50d174]]: the frame count App::UpdateTime 0x402470 bumps, which the clocks' +0x64
                              * is tested against (obj_clock) */
    PoseCacheEntry *pc;      /* the pose cache 0x50cce8: PC_N entries, bucket after bucket (pc_test, pc_keep) */
    uint32_t pc_use;         /* its LRU order: an entry's use is the count when it was last taken or hit */
    int her_ran;             /* her update (or the ride's frame) ran in this frame's class_tick: her_recell */
    int feed_log;            /* --feed-log: FRAY lines (feed_ray) in --anim-log */
    uint32_t *cell_stamp;    /* per .gel cell, the wall query whose flood reached it last (cell+4, 0x4ec21c) */
    int32_t *wall_cell;      /* the cells the wall query's flood listed (0x4ec210 / 0x4ec20c) */
    int32_t wall_inst;       /* 0x4ec204 after a wall hit of type 3: the object's slot */
    int ride_wall;           /* 0x4ec1f0 after the ride's wall test: its hit type (--anim-log MGHIT) */
    int32_t smp[20];         /* 0x559df4: the samples message 1130 [sample, k] sets, -1 none (0x4711b0 at the load) */
    struct { uint32_t stamp; int32_t slot, prim; } cring[16];   /* [0x4efd80]+4: the walls' contacts (0x4a9b80) */
    uint32_t chead, cstamp;  /* the ring's next entry ([0x4efd80]+4's first word); its stamp 0x4c613c */
    uint32_t cidx, cstart, nseen;   /* the walk 0x4a9a90 / 0x4a9ae0: 0x5d2ab0, 0x5d2ab4, 0x5d2a6c */
    int32_t cseen[16];       /* 0x5d2a70: the objects the walk gave */
    FILE *wallrep;           /* --wall-replay: the original's WALL lines (tools/movecmp.py), asked again here */
    int32_t wand_log_spark;  /* the WAND lines: 1 + the last direct use's entry (+0xd14), 0 = none */
    double setpos_t;         /* --set-pos: the VM time (s) at which her feet are moved to setpos, once; -1 = none */
    double send_t;           /* --send T:ID,ARG..: a test, the message queued after the first VM tick at T s or later
                              * (as if a script had sent it then); -1 = none */
    EkoMsg send_msg;
    float setpos[3];
    double setpos_more_t[3]; /* --set-pos's later points (T:X,Y,Z;T:X,Y,Z...), each taken up when one fires */
    float setpos_more[3][3];
    int nsetpos_more;
    struct { uint32_t id; int32_t type; int now; } dropped[64];   /* msg_check: the drops already told */
    int ndropped;
    int32_t list_log[8];     /* --list-log: the VM times (1/100 s) whose list --anim-log writes (OLIST) */
    int nlist_log;
    uint32_t soft_log[8];    /* --soft-log: object slots whose SOFT line --anim-log writes from the start (movecmp --soft) */
    int nsoft_log;
    int ride_log;            /* --ride-log: the ride's MGX line (its MG line at full precision; mgcmp) */
    int cam_logx;            /* --cam-log: the camera's CAMX line (its CAM line at full precision; camcmp) */
    int npc_logx;            /* --npc-log: each NPC step's NPCX line (its state at full precision; npccmp) */
    int tool_logx;           /* --tool-log: each tool's TOOLX line a frame (toolcmp) */
    struct { int32_t t; float clock, x, y; } *whrep;   /* --wand-hud-replay: the original's clocks (wandhudcmp) */
    int nwhrep;
    FILE *seedrep;           /* --seed-replay: the original's SEED lines (tools/seedcmp.py), their speeds used here */
    int wade_logged;         /* --anim-log: the last tick's WD line was written (her wade +0xd30 was above 0) */
    int give_seeds;          /* --give-seeds N: at the --set-pos time the first N attached seeds are put on the list */
    FILE *rayrep;            /* --ray-replay: the original's RAY lines (tools/raycmp.py), asked again here */
    int player_started;      /* her start (0x450c40) is done: the Ways exist then */
    int early_save;      /* her tool starts at 0 (0x4509c9: level index <= 2 at difficulty 0, or --early-save) */
    FILE *animlog;       /* --anim-log: her requests (REQ time req) and fidget picks (PICK time seed tool) */
    float npc_speed;     /* --npc-speed: > 0 overrides the NPCs' +0x1c8 at each step (tools/npccmp.py --speed) */
    int32_t logged_req;
    int32_t contact;     /* her contact's object (+0x318) after the last physics, -1 = the world or none */
    int32_t soft_last;   /* +0x3d4: the last object with a behaviour she pressed, -1 = none */
    Contact plat;        /* her contact +0x314 */
    Dialog *dial;        /* [0x558638]: the type-110 holder of the dialogue cards (src/dialog.c), NULL = none */
    DialogCam cam;       /* the camera object as the frame leaves it for 0x45c920 */
    Voice voice;         /* App+0x132c: the voice lines and their subtitle box (src/voice.c) */
    EkoVM *vm;           /* the level's VM while it runs (the voice controller's variables) */
    int have_text;       /* the common bank loaded: the text box and its font (src/text.c) */
    TextBank bank;       /* StrawData\common.<lang>: strings, images, the font */
    GameHints hints;     /* the bank's strings that name a key (ours: docs/TEXT.md 4.1) */
    const uint8_t *cfg;  /* general.cfg's bytes, for the keys' names */
    TextFont font;       /* 0x30000 */
    TextBox box;         /* App+0x8c: the subtitles' text box */
    TextList q2d;        /* the 2D quads of the frame, in draw order */
    Hud hud;             /* [App+0x98]: the HUD 0x458da0 (src/hud.c) */
    Collect coll;        /* type 20's globals: the seeds taken (src/collect.c) */
    int level_index;     /* App+0x3f0 (VM.md 9.1) */
    int difficulty;      /* App+0x3f4 */
    float hud_clock[2];  /* --hud-clock S,G: the panel's and the gauge's clocks at the shot frame (tools/textcmp.py),
                          * < 0 = their own */
    RhiTexture **ttex;   /* the bank's images, then its font pages; made at their first draw */
    TextBank lbank;      /* the level's bank (bank 1, [0x50ba24]): StrawData\<level>\<level>.rck, its images */
    RhiTexture **ltex;   /* its images' textures */
    RhiTexture *wtex;    /* the white 32 x 32 (TEXT_TEX_WHITE) */
    int have_menu;       /* LvlMenu: the menus run (src/menu.c) */
    Menu menu;           /* App+0xb4 */
    float frame_dt;      /* this frame's dt, for the menu's update in the 2D */
    uint32_t menu_keys;  /* the Input::Pressed codes of this frame (menu.h MENU_KEY) */
    int in_game;         /* a story level with text: the pause key opens page 0x1a (App::Frame 0x403fd1) */
    int paused;          /* App+0 is 0 there: App::StateMachine runs the page, App+0x190 bit 8 stops the world */
    uint8_t vm11;        /* the VM's +0x11: message 1195 sets it (its music), 1196 and 1197 clear it (0x44aab0) */
    uint32_t screen[8];  /* the scripts' 1082 / 1085 of this frame: 0x401ee0's full-screen quads, drawn first */
    int nscreen;
    int live;            /* the window's ticks: each makes its own list and reads its own input, as --time's do, whatever
                          * the frame rate (docs/FRAME_RATE.md) */
    int lists;           /* a tick has made the objects' list (tick_list): the draw takes it, and leaves no trace */
    int hold;            /* the draw runs (draw_hold .. draw_release): the clocks, the lists and the caches stand */
    struct DrawKeep *dkeep;   /* what the draw's cull writes in the objects, put back after it */
    uint32_t ndkeep, capdkeep;
    int between;         /* the draw mixes the last two ticks (--no-smooth, graphics.ini's Smooth=0 clear it) */
    int bt_tick;         /* the tick between_keep kept, -1 = none */
    float bt_a;          /* this draw's share of the tick after it: 1 = that tick alone */
    CamAt bt_cam[2];     /* camera 0's holder as the last two ticks before the current one left it */
    struct BtPose *bt_pose;   /* per object slot: its nodes at bt_tick */
    int preroll;         /* --time's ticks before the first frame: App's fades move by the ticks, nothing is drawn */
    int first_frame;     /* ticks 1..9, the level's first frame of 0.1 s, before the VM's tick at 0 (script_run) */
    int frame_x;         /* the frame between the ticks at 0 and 10 (script_run) */
    int frame_p;         /* --vm-frames: frame_x is the one that closes page 0x20 (the page's bit at its UpdateTime) */
    int page20;          /* the level starts under page 0x20 (the character's "confirm"): every level but the Garden,
                          * MG_01 and MG_06 from the menus (0x408f96, 0x408594) and from App::NextLevel. Its first
                          * frame of 0.1 s is that page's, where the game's dt [0x55a110] is 0 (docs/VM.md §5) */
    float pre_eye[3];    /* the eye the preroll lists the objects from without the game camera (--cam, --vis-pos) */
    int pre_eye_fixed;   /* --vis-pos: pre_eye even with the game camera, as the frame's cull uses it */
    /* App::RequestLevel (0x407910): +0x150 / +0x158 pending, +0x154 the time left, +0x15c the level, +0x160 the mode,
     * +0x164 the page. App::Frame counts it down by the frame's dt (0x4022ff), draws its black screen from 0.08 s
     * (0x401ec0) and changes level at 0 (0x40234d) */
    struct { int pending; float t; int level, mode, page; } req;
    int outfit;          /* the player's +0xba4: -1 (her own), or the friend page 0x20 chose (0x451ba0) */
    int char_wait;       /* App+0x17c: the frames until the character is put on (page 0x20's confirm: 5) */
    int32_t friends[6];  /* +0xb8c: the friends of message 332 by the bit of their group tag (1 << 1..6 -> 0..5), -1 =
                          * none; 0x451ba0 puts on friends[outfit] */
    int nfriend;         /* +0xba0 */
    int32_t her_model, her_inst; /* her own instance: the worn friend's model and instance replace Obj.model / inst */
    int32_t drain_t;     /* --vm-frames: the time Game::VMFrame set before its drain (the next tick's), the label of
                          * what the drain logs as the original does */
    float mg_time;       /* the player's +0xb84 (message 349): a mini-game's time; at most 0 its end plays it again */
    struct {             /* the VarInterpolators [0x5349b4]+0x12c (64 of 0x48 bytes): message 1100 */
        uint8_t on;
        float to[3];
        uint32_t var;
        CamInterp ip;
    } vip[64];
    float vip_dt;        /* the last frame's dt, for their step after its VM tick (game_frame) */
    float hud_dt;        /* and 0x402d10's (frame_hud), which runs after that tick too: hud_due */
    int hud_due;
    Ride ride;           /* the mini-games' ride, her +0xa78.. (message 335, src/ride.c, docs/MINIGAME.md) */
    Forks forks;         /* type 330 */
    float ride_scale[3]; /* her +0x58..+0x60, which the ride sets */
    Boot *boot;          /* App's state 2: the trailer's request starts it */
    Camera camera;       /* camera 0's holders (src/camera.c, docs/CAMERA.md) */
    uint8_t cam_stick;   /* [0x5349b4]+0x78: the second stick may raise the follow camera (1 from the level's start,
                          * 0x44b7b2; message 1105 [0 / 1]) */
    uint8_t cam_stick_log;   /* the value --anim-log last wrote */
    int32_t nmote;       /* [0x559acc]: type 8's ctors so far (src/particle.c) */
    float cam_now;       /* the camera's tick, seconds of VM time (holder C poses its object then) */
    float cam_target[3]; /* the player's +0x2d0: her slot 4 sets it, the follow camera adds its lead (0x454bd0) */
    int game_cam;        /* the window draws from the game camera once it has a motion (no --cam; G toggles) */
    int cheat[2];        /* the key sequences' progress (0x4c57a0) */
    InputTable in;       /* App+0x24: the first action table ([0x559f98]); the player's +0x3e4 (0x451800) */
    InputTable uin;      /* the window's own copy of it, stepped once a drawn frame: the menus, the pause key and the key
                          * sequences read it; the ticks step in (tick_input) */
    uint8_t live_dik[256];    /* the keys the window's next tick sees: those down, and those that went down since the last */
    uint8_t live_down[256];   /* those down */
    int live_used;       /* a tick has read live_dik in this frame */
    PadX live_pad;       /* the controller, 0 without one */
    int live_pad_on;
    double run_t;        /* the run's seconds, --press's clock in the window */
    int press_vm;        /* --press-vm: the VM's instead */
    InputBindings keys;  /* Settings+0x104, +0x108 (Settings::Load 0x44fdf0) */
    Press *press;        /* --press, which the preroll (--time) runs tick by tick on the VM's time */
    int npress;
    struct PadPress *pad_press;   /* --pad-press, in --time's ticks too */
    int npad_press;
    int32_t (*gap)[2];   /* --vm-gaps: the original's run ticked its VM at gap[k][0], then next at gap[k][1] (its
                          * long frames: the music's start, the tracer); the times between run nothing (vm_gap) */
    int ngap;
    int twice10;         /* --vm-gaps' "10 10": the original's run ticked twice at 10, so its frame between
                          * the ticks at 0 and 10 was the machine's and the next one carries the jump from 10 */
    int32_t nskip;       /* the VM times the gaps skipped so far: t - nskip counts the frames (obj_events) */
    struct { int32_t t, tick; float dt, clock; long long seed; } *vf;   /* --vm-frames: the original's frames from
                          * the second on (vm_frames_load): each runs under its label t after a tick at tick (the frame
                          * before's label), with the dt dt and the clock [0x50d174]+0x20 (-1 when the file has none);
                          * seed the CRT's holdrand as its own tick at t starts (VM::Tick 0x447880; -1 = none) */
    int nvf, vfi;        /* their count, the next to run */
    int vf_cur;          /* the one whose tick ran last (vm_next_tick) */
    float vf_x;          /* the second frame's dt (the frame between the ticks at 0 and 10) */
    float vf_x_clock;    /* and its clock */
    long long vf_x_seed; /* and the CRT's holdrand at the tick at 0 that ends it, or the load's frame (-1 = none) */
    int vf_x_panel;      /* and the rand() draws of page 0x20's panel 0x44eba0 in the original's page frames (0 = none) */
    int vf_reseed;       /* --vm-frames-reseed, a test: every tick takes the original's seed (vf_seed) */
    struct { float dt; int panel; } *vp;   /* --vm-frames: the original's frames before its tick at 0 (the file's P
                          * lines: the clock's dt, the panel's draws in it): the load's, under page 0x20 the page's and
                          * the one that closes it; none in a file from before step 188 */
    int nvp;
    float page_jet_dt;   /* tick 9's frame under page 0x20 with P lines: the last page frame's dt, its jets' (< 0: none,
                          * the original's page closed in the frame after the load's) */
    int page_panel;      /* and its panel's draws, after that frame */
    int pool_nojet;      /* game_frame's pool step leaves the jets' puffs (vm_frame_x) */
    int vf_nrand;        /* the ticks whose seed differed from the original's (VFRAND) */
    float clock;         /* --vm-frames with clocks: the original's clock in the frame that runs or ran last (the
                          * animations' now: frame_now, vm_now); < 0 = none, the VM's time stands in for it */
    float vf_off;        /* a later frame after a tick at the same time: the dt of the ones before it (frame_now) */
    float fdt;           /* the frame's dt (App::UpdateTime 0x402470, the game's [0x55a110]): a tick's 0.01 s, or the
                          * long frame of a --vm-gaps gap */
    GasJet jet[64];      /* type 280, the gas jets, in the order of their list [0x5586dc] (src/gasjet.c) */
    int njet;
    Cloud *cloud;        /* types 230..232, the clouds, in the order of their messages 1200 (src/cloud.c) */
    int ncloud, ccap;
    Sway *sway;          /* type 220 but on the Garden, the swaying quads, in the order of their messages 1200
                          * (src/sway.c) */
    int nsway, swcap;
    int32_t nocol[128];  /* player 0's no-collide list (+0x860, +0x864: 0x4799d0), the slots her sweep skips */
    int nnocol;
    Wind *wind;          /* type 170, the blowers, in the order of their list 0x5594b8 (src/wind.c); WIND_MAX */
    int nwind;
    uint8_t in_wind;     /* player 0's +0x3d8: she was in a blower's cone at her last physics (0x478ffa) */
} World;

/* the level table 0x4c585c (VM.md 9.1): index -> StrawData folder; 15..17 are LvlMenu */
static const wchar_t *const k_level_name[18] = {
    L"Level_01", L"MG_01", L"Level_02", L"MG_02", L"Level_03", L"MG_03", L"Level_04", L"Level_05", L"MG_04",
    L"Level_06", L"MG_05", L"Level_07", L"MG_06", L"Level_08", L"Garden", L"LvlMenu", L"LvlMenu", L"LvlMenu" };

/* App::RequestLevel (0x407910): the request kept, the first free fade fading out to black over its time (0x401e70);
 * the stream's fade (0x42d420 .. 0x42da00) is the sound's. App+0xec = a playable level asked from the level select
 * (0x4079a8: not 15 or 16, App+0 = 0 and the current page 0x26), else 0 */
static void request_level(World *w, float fade, int level, int mode, int page)
{
    w->req.pending = 1;
    w->req.t = fade;
    w->req.level = level, w->req.mode = mode, w->req.page = page;
    w->menu.from_select = (uint8_t)(level != 15 && level != 16 && w->menu.cur == 0x26);
    if (w->have_text) menu_fade_out(&w->menu, fade, 0);
    snd_music_stop(fade * 0.9f);   /* 0x407910: the music out a little before the black, the voice line at once */
    snd_voice_stop(0);
    snd_music_duck(1.0f, 0.5f);
}

/* App+0xe4 for the music director (0x407e70): the level's index, LvlMenu's 15 (the language page) or 16 */
static int snd_level(const World *w)
{
    return w->level_index != 15 ? w->level_index : w->have_text ? w->menu.level : 16;
}

static void between_free(World *w);
static void world_free(RhiDevice *dev, World *w)
{
    between_free(w);
    free(w->cloud);
    w->cloud = NULL, w->ncloud = w->ccap = 0;
    free(w->sway);
    w->sway = NULL, w->nsway = w->swcap = 0;
    free(w->wind);
    w->wind = NULL, w->nwind = 0;
    free(w->gap);
    w->gap = NULL, w->ngap = 0;
    free(w->vf);
    w->vf = NULL, w->nvf = w->vfi = 0;
    if (w->ttex) {
        for (uint32_t i = 0; i < w->bank.nimg + w->bank.npages; i++)
            if (w->ttex[i] && dev) rhi_texture_destroy(dev, w->ttex[i]);
        free(w->ttex);
        w->ttex = NULL;
    }
    if (w->ltex) {
        for (uint32_t i = 0; i < w->lbank.nimg; i++)
            if (w->ltex[i] && dev) rhi_texture_destroy(dev, w->ltex[i]);
        free(w->ltex);
        w->ltex = NULL;
    }
    if (w->lbank.data) text_bank_free(&w->lbank);
    if (w->wtex && dev) rhi_texture_destroy(dev, w->wtex);
    w->wtex = NULL;
    free(w->q2d.q);
    memset(&w->q2d, 0, sizeof w->q2d);
    if (w->have_text) text_bank_free(&w->bank);
    w->have_text = 0;
    if (w->animlog && w->nvf && w->vf_x_seed >= 0) fprintf(w->animlog, "VFRANDS %d\n", w->vf_nrand);
    if (w->animlog) fclose(w->animlog), w->animlog = NULL;
    g_facelog = NULL;
    if (w->batch)
        for (uint32_t i = 0; i < w->sts.nbatch; i++) {
            rhi_buffer_destroy(dev, w->batch[i].vb);
            rhi_buffer_destroy(dev, w->batch[i].ib);
        }
    if (w->mesh)
        for (uint32_t i = 0; i < w->hsm.nobj; i++) {
            for (int s = 0; s < HSM_NSTREAM; s++) rhi_buffer_destroy(dev, w->mesh[i].vb[s]);
            rhi_buffer_destroy(dev, w->mesh[i].ib);
        }
    if (w->tex)
        for (uint32_t i = 0; i < w->mat.nframe; i++) rhi_texture_destroy(dev, w->tex[i]);
    if (w->ramp) rhi_texture_destroy(dev, w->ramp);
    free(w->mesh);
    free(w->batch);
    free(w->tex);
    free(w->list);
    if (w->obj)
        for (uint32_t i = 0; i < (w->ins.nslots ? w->ins.nslots : 1); i++) {
            free(w->obj[i].ctl);
            soft_free(w->obj[i].soft);
            free(w->obj[i].tex.e);
            free(w->obj[i].face);
            free(w->obj[i].npc);
            free(w->obj[i].npts);
            if (w->obj[i].tbonus) town_bonus_free(w->obj[i].tbonus);
            free(w->obj[i].tbonus);
            free(w->obj[i].tgame);
            if (w->obj[i].farea) free(w->obj[i].farea->b);
            free(w->obj[i].farea);
            free(w->obj[i].hive);
            free(w->obj[i].firefly);
            free(w->obj[i].dandelion);
            if (w->obj[i].crate) crate_free(w->obj[i].crate);
            free(w->obj[i].crate);
        }
    free(w->obj);
    free(w->head);
    free(w->sect);
    free(w->gmark);
    free(w->listed);
    free(w->tick_order);
    free(w->floor_stamp);
    free(w->cell_stamp);
    free(w->wall_cell);
    gel_free(&w->gel);
    vis_free(&w->vis);
    if (w->astate)
        for (uint32_t i = 0; i < w->ins.nmodel; i++) {
            for (uint32_t k = 0; w->astate[i] && k < w->ins.model[i].ninst; k++) ani_blend_free(w->astate[i][k].blend);
            free(w->astate[i]);
        }
    free(w->dial);
    w->dial = NULL;
    if (w->bind)
        for (uint32_t i = 0; i < w->ins.nmodel * MAX_ANI; i++) free(w->bind[i]);
    free(w->bind);
    for (uint32_t i = 0; i < w->nani; i++) ani_free(&w->ani[i].ani);
    free(w->astate);
    free(w->pose);
    free(w->pc);
    free(w->shv);
    free(w->shv_v);
    mb2_free(&w->names);
    sts_free(&w->sts);
    mat_free(&w->mat);
    ins_free(&w->ins);
    hsm_free(&w->hsm);
}

static int upload_material(RhiDevice *dev, World *w, uint32_t mi)
{
    const Material *m = &w->mat.mat[mi];
    uint32_t total = 0;
    for (uint32_t l = 0; l < m->nlayers; l++) total += m->nframes[l];
    for (uint32_t k = 0; k < total; k++) {
        uint32_t fi = m->first + k;
        if (fi >= w->mat.nframe || w->tex[fi] || !w->mat.frame[fi].bgra) continue;
        const MatFrame *f = &w->mat.frame[fi];
        if (!(w->tex[fi] = texpack_texture(dev, f->bgra, (int)f->w, (int)f->h, 0))) return -1;
    }
    return 0;
}

/* 0x431e00 keeps in 0x50c574 the last material with mode bit 0x100 and more than one frame in its first layer
 * (FORMAT_MAT.md §3). Level_04's backdrop has one frame, so that level has no sky. */
static int find_sky(const Mat *mat)
{
    int sky = -1;
    for (uint32_t i = 0; i < mat->nmat; i++)
        if ((mat->mat[i].mode & MAT_MODE_BACKDROP) && mat->mat[i].nlayers && mat->mat[i].nframes[0] > 1) sky = (int)i;
    return sky;
}

static int world_upload(RhiDevice *dev, World *w)
{
    w->batch = calloc(w->sts.nbatch ? w->sts.nbatch : 1, sizeof *w->batch);
    w->tex = calloc(w->mat.nframe ? w->mat.nframe : 1, sizeof *w->tex);
    if (!w->batch || !w->tex) return -1;
    for (uint32_t i = 0; i < w->sts.nbatch; i++) {
        StsBatch *b = &w->sts.batch[i];
        if (!b->nvert || !b->nindex) continue;
        w->batch[i].vb = rhi_buffer_create(dev, RHI_BUF_VERTEX, b->nvert * sizeof *b->verts, b->verts, 0);
        w->batch[i].ib = rhi_buffer_create(dev, RHI_BUF_INDEX16, b->nindex * sizeof *b->index, b->index, 0);
        if (!w->batch[i].vb || !w->batch[i].ib) return -1;
        for (uint32_t s = 0; s < b->nsub; s++)
            if (b->subs[s].material < w->mat.nmat && upload_material(dev, w, b->subs[s].material)) return -1;
    }
    w->sky = find_sky(&w->mat);
    if (w->sky >= 0 && upload_material(dev, w, (uint32_t)w->sky)) return -1;
    /* the models' materials with more than one frame (the instances' texture lists): the clouds' model has no
     * polygon of its own, yet its list's material is their picture (cloud_texture) */
    for (uint32_t i = 0; i < w->ins.nmodel; i++)
        for (uint32_t k = 0; k < w->ins.model[i].nmatref; k++)
            if (w->ins.model[i].matref[k] < w->mat.nmat && upload_material(dev, w, w->ins.model[i].matref[k])) return -1;
    {   /* 0x432ce0: 256 x 256, every row texels 0..127 = 0xFFCCCCCC, 128..255 white; one row samples the same */
        static uint32_t row[256];
        for (int i = 0; i < 256; i++) row[i] = i < 128 ? 0xFFCCCCCCu : 0xFFFFFFFFu;
        const void *lv = row;
        if (!(w->ramp = rhi_texture_create(dev, 256, 1, 1, &lv))) return -1;
    }
    w->mesh = calloc(w->hsm.nobj ? w->hsm.nobj : 1, sizeof *w->mesh);
    if (!w->mesh) return -1;
    for (uint32_t i = 0; i < w->hsm.nobj; i++) {
        const HsmObject *o = &w->hsm.obj[i];
        if (o->skip || !o->nvert || !o->ntri) continue;
        for (int s = 0; s < HSM_NSTREAM; s++)
            if (!(w->mesh[i].vb[s] = rhi_buffer_create(dev, RHI_BUF_VERTEX, (size_t)o->nvert * hsm_stride[s],
                                                       o->stream[s], 0)))
                return -1;
        if (!(w->mesh[i].ib = rhi_buffer_create(dev, RHI_BUF_INDEX16, (size_t)o->ntri * 6, o->tri, 0))) return -1;
        for (uint32_t k = 0; k < o->npack; k++)
            if (o->pack[k].material < w->mat.nmat && upload_material(dev, w, o->pack[k].material)) return -1;
    }
    return 0;
}

/* 0x40a5c0: the backdrop, a box around the eye drawn with no depth test or write, before the world. Each layer of the
 * material draws one triangle fan per frame, up to 5: frames 0..3 are the sides (+z, +x, -z, -x) and frame 4 the top.
 * The sides reach from y = -4000 to +8000 and x, z = +-4000 around the eye. Vertex colour 0xFF7F7F7F (white after
 * MODULATE2X); UVs inset by half a texel of the material's first frame. A layer with a[i] = 1 or 2 is alpha-blended
 * (SKY_BLEND), any other value is opaque (SKY).
 * The exe also has a path that turns the box about y by time x b[i] (radius 40000, y +-40000), taken only when the
 * record's +0x2c (flags) is exactly 4. No material has that (flags are 0x80/0x280/0x680), so it is left out.
 * Checked against the original's own sky pass (RENDER_STATES.md §9). On the 10 levels whose backdrop has tag 0x400
 * what the player sees is mostly the parallax layer 0x433390 builds every frame and the instance pass draws
 * (0x425f81) over this box: draw_parallax, src/parallax.c. */
static void draw_sky(RhiDevice *dev, World *w, const float eye[3])
{
    if (w->sky < 0) return;
    const Material *m = &w->mat.mat[w->sky];
    static const float P[8][3] = {   /* 0x40a87e */
        { 4000, 8000, 4000 },   { -4000, 8000, 4000 },   { -4000, 8000, -4000 },   { 4000, 8000, -4000 },
        { 4000, -4000, 4000 },  { -4000, -4000, 4000 },  { -4000, -4000, -4000 },  { 4000, -4000, -4000 },
    };
    static const int face[5][4] = { { 5, 1, 0, 4 }, { 4, 0, 3, 7 }, { 7, 3, 2, 6 }, { 6, 2, 1, 5 }, { 3, 0, 1, 2 } };
    const MatFrame *f0 = &w->mat.frame[m->first];
    float du = 0.5f / (float)f0->w, dv = 0.5f / (float)f0->h;
    const float uv[4][2] = { { du, dv }, { du, 1 - dv }, { 1 - du, 1 - dv }, { 1 - du, dv } };
    uint32_t fi = m->first;
    for (uint32_t l = 0; l < m->nlayers && l < 4; l++) {
        rhi_set_pipeline(dev, m->a[l] == 1 || m->a[l] == 2 ? RHI_PIPE_SKY_BLEND : RHI_PIPE_SKY);
        for (uint32_t k = 0; k < m->nframes[l] && k < 5; k++) {
            StsVertex v[4];
            for (int i = 0; i < 4; i++) {
                const float *p = P[face[k][i]];
                v[i].x = p[0] + eye[0];
                v[i].y = p[1] + eye[1];
                v[i].z = p[2] + eye[2];
                v[i].color = 0xFF7F7F7Fu;
                v[i].u = uv[i][0];
                v[i].v = uv[i][1];
            }
            rhi_set_texture(dev, 0, w->tex[fi + k]);
            rhi_draw_immediate(dev, RHI_TRIANGLE_FAN, v, 4, sizeof *v);
        }
        fi += m->nframes[l];
    }
}

/* the packets of 0x433390, as the instance pass draws them (0x425d51: EFFECT_BLEND, DrawPrimitiveUP lists).
 * The pass sorts its packets by depth (0x4261b0); all of these sit 300 m ahead, so they are drawn in the order they
 * are made: layer 0 then layer 1, each slice's sky then its hills */
static void draw_parallax(RhiDevice *dev, World *w, const Parallax *px)
{
    if (w->sky < 0 || !px->nlayers) return;
    const Material *m = &w->mat.mat[w->sky];
    rhi_set_pipeline(dev, RHI_PIPE_EFFECT_BLEND);
    for (uint32_t i = 0; i < px->npk; i++) {
        const PxPacket *k = &px->pk[i];
        uint32_t fi = m->first + k->frame;
        for (uint32_t l = 0; l < k->layer; l++) fi += m->nframes[l];
        rhi_set_texture(dev, 0, w->tex[fi]);
        rhi_draw_immediate(dev, RHI_TRIANGLES, k->v, k->nvert, sizeof k->v[0]);
    }
}

/* tool 3's HUD quads (src/wandhud.c): the renderer's list 4, which the instance pass draws as EFFECT_BLEND among the
 * blended packs, sorted by depth. They lie 9000..10000 ahead, behind nearly all else, so they are drawn here, before
 * the objects, farthest first (the backdrop at 10000, then the sparkles at 9800, the spirals at 9500, the ring at
 * 9000), each depth in the order they were made. Turned into the world with this frame's camera (0x48c5a0) */
static RhiTexture *text_texture(RhiDevice *dev, World *w, int tex);
static void draw_wand_hud(RhiDevice *dev, World *w, const float eye[3], float yaw, float pitch)
{
    const WandHud *h = &w->whud;
    if (!h->nq || !w->have_text || w->paused) return;
    float r[3], u[3], f[3];
    camera_axes(yaw, pitch, r, u, f);   /* the view matrix's columns: right (the mirrored one), up, forward */
    for (int k = 0; k < 3; k++) r[k] = -r[k];   /* 0x55a0dc is the unmirrored right (up x forward): x = 0 on the left */
    memcpy(w->whud_eye, eye, sizeof w->whud_eye);
    rhi_set_pipeline(dev, RHI_PIPE_EFFECT_BLEND);
    static const float depth[4] = { 10000, 9800, 9500, 9000 };
    StsVertex v[39 * 6];
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < h->nq; i++) {
            const WhQuad *q = &h->q[i];
            if (!q->n || h->v[q->first].d != depth[k] || q->n > (int)(sizeof v / sizeof v[0])) continue;
            RhiTexture *t = text_texture(dev, w, q->img);
            if (!t) continue;
            for (int j = 0; j < q->n; j++) {
                const WhVert *a = &h->v[q->first + j];
                float p[3];
                wandhud_world(h, a, eye, r, u, f, p);
                v[j].x = p[0], v[j].y = p[1], v[j].z = p[2];
                v[j].color = a->c;
                v[j].u = a->u, v[j].v = a->v;
            }
            rhi_set_texture(dev, 0, t);
            rhi_draw_immediate(dev, RHI_TRIANGLES, v, (uint32_t)q->n, sizeof v[0]);
        }
}

/* tool 3's glows of the tick (src/wand.c, 0x48e080 -> 0x486d90): camera 0's quads in the renderer's lists 4 and 5,
 * made during her update; kept here for the frame, emptied before it */
#define GLOW_MAX (WAND_MAX * 4)
static Particle g_glowq[GLOW_MAX];
static int g_nglow;

/* the pickups' quads of the tick (0x495090, 0x495860 -> 0x486d90): two a pickup in view, the first sorted by its own
 * point (200 behind the pickup); made by pick_fx_tick, emptied before it */
#define PICKQ_MAX 1024
static Particle g_pickq[PICKQ_MAX];
static float g_picksort[PICKQ_MAX][3];
static int g_npick;

/* the sprite module's quads of the frame (src/sprite.c), made by the bonuses' ticks, drawn with the particles */
static SprFrame g_spr;
/* type 302's butterflies of the frame (0x496250, list 4), made by the walk (area_tick_obj) */
#define AREAQ_MAX 512
static FlutterQuad g_areaq[AREAQ_MAX];
static int g_nareaq;
/* types 301's, 303's and 300's billboards of the frame (0x4971d0, 0x496c00, 0x4979c0 -> 0x486d90; lists 4 and 5),
 * made by the walk (hive_tick_obj, firefly_tick_obj, dandelion_tick_obj), and the pool's second quads (a dandelion's
 * seeds, 0x497760), made by its walk. Level_08's 25 objects of type 303 make 8 each */
#define HIVEQ_MAX 512
static Particle g_hiveq[HIVEQ_MAX];
static int g_nhive;

/* ---- the models: .hsm meshes at the .ins instances, the skinned path of 0x426650 (FORMAT_VSH.md §4) ---- */
typedef struct {            /* c0..c64, register by register (game.hlsl, cbuffer Skin) */
    float vp[4][4];         /* c0..c3: view x projection rows */
    float cam[4];           /* c4 */
    float ambient[4];       /* c5: 0.5 in every scene probed */
    float modulate[4];      /* c6: per instance colour, .w = alpha */
    float add[4];           /* c7 */
    float light_pos[4][4];  /* c8..c11: 1e10 = no light */
    float inv_radius[4];    /* c12 */
    float light_color[4][4];/* c13..c16 */
    float bone[48][4];      /* c17..c64: 16 bones x 3 rows */
} SkinBlock;

/* The objects' blocks of the renderer's lists 3 (faded), 4 (blended) and 5 (added), and of list 1, queued by
 * draw_models(2) in the order the objects are drawn; draw_lists draws lists 3..5 with the frame's quads */
typedef struct { int32_t slot; int list; } ObjBlock;
static struct {
    ObjBlock *q;
    uint32_t n, cap;
    SkinBlock cb;
    double t;
    float now;
    FILE *dump;
} g_blocks;
static int draw_obj(RhiDevice *dev, World *w, const Obj *o, SkinBlock *cb, int pass, int32_t *bound, double t,
                    float now, FILE *dump);

/* The instance pass on the renderer's lists 3..6 (0x425bd0 -> 0x425c00), the objects' blocks and the frame's quads
 * together. 0x4261b0 puts the four lists into the same 256 buckets by view depth (at least 1, times 254 / (the
 * farthest + 1), rounded); the pass walks them from the farthest, and in each draws list 3 (alpha only, then blended),
 * list 4 blended (EFFECT_BLEND, 0x425f81) and list 5 added (EFFECT_ADD, ONE / ONE, 0x426178), each in the order the
 * entries were made (both the list and the bucket link at the head). So a pickup's glow, sorted 200 behind it, is
 * drawn before its picture; with all of list 4 before all of list 5 the glow washed the picture out.
 * The quads: the pool's lists B and M (src/particle.c), the glows, and the rest below. The quads face this frame's camera (0x486c40 with 0x55a0dc), list M's turn with their own
 * matrix (0x485d50); a star's streak faces its eye (0x487330). The pool's quads are not drawn in tool 3's sequence
 * (0x486600 and 0x4862f0 test App+0x190 bit 0x40) */
static GasJet *ph_jet(void *c, int32_t slot);
#define SWAYQ_MAX 1024   /* type 220's batches a frame: Level_01 has 315 objects */
/* a cloud's texture (0x487f53): its texture list's first entry through 0x4a9bc0 (mode 7: the cloud's frame), else the
 * white 32 x 32 [0x50c570] */
static RhiTexture *cloud_texture(RhiDevice *dev, World *w, const Cloud *c)
{
    const Obj *o = &w->obj[c->slot];
    if (o->tex.n && o->tex.e[0].mat < w->mat.nmat && w->tex) {
        const Material *m = &w->mat.mat[o->tex.e[0].mat];
        uint32_t total = 0;
        for (uint32_t l = 0; l < m->nlayers && l < 4; l++) total += m->nframes[l];
        uint32_t fi = m->first + tex_frame(&o->tex.e[0], m->nframes[0], total, 0.0f);
        return fi < w->mat.nframe ? w->tex[fi] : NULL;
    }
    return text_texture(dev, w, TEXT_TEX_WHITE);
}

/* ---- the draw between two ticks (docs/FRAME_RATE.md) ----
 * The game steps every 0.01 s whatever the screen's rate; the original made one step of the machine's dt a frame. So at
 * 60 Hz a frame holds one step or two, at 144 Hz one or none, and what moves went unevenly. The window draws the time
 * one tick back instead: the last tick's picture and the one before it, mixed by how far the clock is into the next
 * one. What is mixed: camera 0's place, the objects' nodes, the particles' and the other quads' corners. The rest (the
 * 2D, the colours, the lists) is the last tick's. Nothing the ticks read is touched */
#define BT_CUT 30.0f       /* a camera's cut: a move above 30 units and 3 times the tick before's (smooth ones reach 124 a
                            * tick, MG_05's, and grow slowly; the scripts' cuts of 60 s of each level all pass it) */
#define BT_TURN 0.1f       /* the same for its turn, in radians */
#define BT_JUMP 200.0f     /* an object or a quad that moved more in a tick was put there */
#define BT_NEAR 60.0f      /* a quad the walk makes anew is the last tick's nearest one of its picture within this */

typedef struct BtPose {
    Mat34 *m;              /* nnode + 1, as World.pose */
    int32_t model, inst;
    int tick;
} BtPose;

typedef struct DrawKeep {
    int32_t slot;
    int drawn, sph;
    float radius, fade, center[3];
} DrawKeep;

enum { BT_GLOW, BT_PICK, BT_HIVE, BT_SPRQ, BT_SPRM, BT_AREA, BT_FLUT, BT_NKIND };
static struct {            /* the quads of the tick kept */
    PartTimer tl[PART_T_MAX];
    Particle b[PART_MAX];
    PartMat m[PART_M_MAX];
    int nt, nb, nm;
    int16_t at[3][4096];   /* by the id's low bits: where it was in tl, b, m */
    Particle glow[GLOW_MAX], pick[PICKQ_MAX], hive[HIVEQ_MAX];
    SprFrame spr;
    FlutterQuad area[AREAQ_MAX], flut[FLUTTER_N];
    int n[BT_NKIND];
    int16_t from[BT_NKIND][SPR_MAX];   /* the current ones' own among them, -1 = none; found at the first draw */
    int matched;
    Cloud *cloud;
    Sway *sway;
    int ncloud, nsway, capcloud, capsway;
} g_bt;

static void obj_pose(World *w, const Obj *o, float now, int *anim, float *frame);

/* the object's nodes posed at now into w->pose, its clock and its blender left as they were */
static void pose_apart(World *w, const Obj *o, float now, int *anim, float *frame)
{
    static AnimKeep keep;
    InsAnimState *st = &w->astate[o->model][o->inst];
    const int kept = !anim_keep(&keep, st);
    obj_pose(w, o, now, anim, frame);
    if (kept) anim_put(&keep, st);
}

static void between_free(World *w)
{
    for (uint32_t i = 0; w->bt_pose && i < w->ins.nslots; i++) free(w->bt_pose[i].m);
    free(w->bt_pose);
    w->bt_pose = NULL;
    free(w->dkeep);
    w->dkeep = NULL, w->capdkeep = w->ndkeep = 0;
}

static void between_pose(World *w, int32_t slot, int tick)
{
    const Obj *o = &w->obj[slot];
    if (o->model < 0 || o->sector < 0 || (uint32_t)o->model >= w->hsm.nobj) return;
    BtPose *k = &w->bt_pose[slot];
    if (k->tick == tick && k->m) return;
    const size_t n = w->ins.model[o->model].nnode + 1;
    if (!k->m || k->model != o->model) {
        Mat34 *p = realloc(k->m, n * sizeof *p);
        if (!p) return;
        k->m = p;
    }
    int a;
    float f;
    pose_apart(w, o, (float)tick * 0.01f, &a, &f);
    memcpy(k->m, w->pose, n * sizeof *k->m);
    k->model = o->model, k->inst = o->inst, k->tick = tick;
}

/* the state after tick, before the next one runs */
static void between_keep(World *w, int tick)
{
    if (!w->obj || !w->pose || !w->astate || !w->lists) return;
    if (!w->bt_pose) {
        if (!(w->bt_pose = calloc(w->ins.nslots ? w->ins.nslots : 1, sizeof *w->bt_pose))) return;
        for (uint32_t i = 0; i < w->ins.nslots; i++) w->bt_pose[i].tick = -1;
    }
    w->bt_tick = tick;
    for (uint32_t i = 0; i < w->nlisted; i++)
        if (w->obj[w->listed[i]].drawn) between_pose(w, w->listed[i], tick);
    if (w->player_slot >= 0 && (uint32_t)w->player_slot < w->ins.nslots) between_pose(w, w->player_slot, tick);
    for (int k = 0; k < w->nalways; k++) between_pose(w, w->always[k], tick);

    const ParticlePool *pp = w->part;
    g_bt.nt = g_bt.nb = g_bt.nm = 0;
    if (pp) {
        g_bt.nt = pp->nt, g_bt.nb = pp->nb, g_bt.nm = pp->nm;
        memcpy(g_bt.tl, pp->tl, (size_t)pp->nt * sizeof pp->tl[0]);
        memcpy(g_bt.b, pp->b, (size_t)pp->nb * sizeof pp->b[0]);
        memcpy(g_bt.m, pp->m, (size_t)pp->nm * sizeof pp->m[0]);
        for (int i = 0; i < pp->nt; i++) g_bt.at[0][pp->tl[i].id & 4095] = (int16_t)i;
        for (int i = 0; i < pp->nb; i++) g_bt.at[1][pp->b[i].id & 4095] = (int16_t)i;
        for (int i = 0; i < pp->nm; i++) g_bt.at[2][pp->m[i].id & 4095] = (int16_t)i;
    }
    g_bt.matched = 0;
    g_bt.n[BT_GLOW] = g_nglow, memcpy(g_bt.glow, g_glowq, (size_t)g_nglow * sizeof g_glowq[0]);
    g_bt.n[BT_PICK] = g_npick, memcpy(g_bt.pick, g_pickq, (size_t)g_npick * sizeof g_pickq[0]);
    g_bt.n[BT_HIVE] = g_nhive, memcpy(g_bt.hive, g_hiveq, (size_t)g_nhive * sizeof g_hiveq[0]);
    g_bt.n[BT_SPRQ] = g_spr.nq, memcpy(g_bt.spr.q, g_spr.q, (size_t)g_spr.nq * sizeof g_spr.q[0]);
    g_bt.n[BT_SPRM] = g_spr.nm, memcpy(g_bt.spr.m, g_spr.m, (size_t)g_spr.nm * sizeof g_spr.m[0]);
    g_bt.n[BT_AREA] = g_nareaq, memcpy(g_bt.area, g_areaq, (size_t)g_nareaq * sizeof g_areaq[0]);
    g_bt.n[BT_FLUT] = w->nflutq, memcpy(g_bt.flut, w->flutq, (size_t)w->nflutq * sizeof w->flutq[0]);
    g_bt.ncloud = g_bt.nsway = 0;
    if (w->ncloud > g_bt.capcloud) {
        Cloud *p = realloc(g_bt.cloud, (size_t)w->ncloud * sizeof *p);
        if (p) g_bt.cloud = p, g_bt.capcloud = w->ncloud;
    }
    if (w->nsway > g_bt.capsway) {
        Sway *p = realloc(g_bt.sway, (size_t)w->nsway * sizeof *p);
        if (p) g_bt.sway = p, g_bt.capsway = w->nsway;
    }
    if (w->ncloud && w->ncloud <= g_bt.capcloud)
        memcpy(g_bt.cloud, w->cloud, (size_t)w->ncloud * sizeof *w->cloud), g_bt.ncloud = w->ncloud;
    if (w->nsway && w->nsway <= g_bt.capsway)
        memcpy(g_bt.sway, w->sway, (size_t)w->nsway * sizeof *w->sway), g_bt.nsway = w->nsway;
}

/* a tick of the window starts: the camera of the one before it (tick), and all of it when it is the frame's last (the draw
 * mixes that one with the tick about to run) */
static void between_tick(World *w, int tick, int last)
{
    if (!w->between) return;
    w->bt_cam[0] = w->bt_cam[1];
    w->bt_cam[1].ok = w->game_cam && cam_live(&w->camera);
    if (w->bt_cam[1].ok) {
        const CamHolder *ch = cam_cur(&w->camera);
        memcpy(w->bt_cam[1].eye, ch->eye, sizeof ch->eye);
        memcpy(w->bt_cam[1].f, ch->f, sizeof w->bt_cam[1].f);
        w->bt_cam[1].fov = ch->fov;
    }
    if (last) between_keep(w, tick);
}

static float cam_step(const CamAt *a, const float eye[3])
{
    const float d[3] = { eye[0] - a->eye[0], eye[1] - a->eye[1], eye[2] - a->eye[2] };
    return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

static float cam_turn(const CamAt *a, const float f[3])
{
    const float c = a->f[0] * f[0] + a->f[1] * f[1] + a->f[2] * f[2];
    return acosf(c > 1 ? 1 : c < -1 ? -1 : c);
}

/* the draw at the share a (0..1) of the tick that ran last, whose number is tick: c, camera 0's holder then, is mixed.
 * Over a cut, and without the tick before it, the draw is that tick's alone */
static void between_draw(World *w, int tick, float a, CamAt *c)
{
    w->bt_a = 1;
    if (!w->between || !w->lists || w->bt_tick < 0 || w->bt_tick != tick - 1) return;
    if (c->ok) {
        const CamAt *p = &w->bt_cam[1], *q = &w->bt_cam[0];
        if (!p->ok) return;
        const float d0 = q->ok ? cam_step(q, p->eye) : 0, t0 = q->ok ? cam_turn(q, p->f) : 0;
        if (cam_step(p, c->eye) > BT_CUT + 3 * d0 || cam_turn(p, c->f) > BT_TURN + 3 * t0) return;
        float len = 0;
        for (int k = 0; k < 3; k++) {
            c->eye[k] = p->eye[k] + (c->eye[k] - p->eye[k]) * a;
            c->f[k] = p->f[k] + (c->f[k] - p->f[k]) * a;
            len += c->f[k] * c->f[k];
        }
        len = sqrtf(len);
        for (int k = 0; k < 3 && len > 0; k++) c->f[k] /= len;
        c->fov = p->fov + (c->fov - p->fov) * a;
    }
    w->bt_a = a;
}

/* draw_pose: the object's nodes for the draw into w->pose, between the last two ticks when it has both */
static void draw_pose(World *w, const Obj *o, float now, int *anim, float *frame)
{
    if (!w->hold) {
        obj_pose(w, o, now, anim, frame);
        return;
    }
    pose_apart(w, o, now, anim, frame);
    if (!(w->bt_a < 1) || !w->bt_pose) return;
    const BtPose *k = &w->bt_pose[o - w->obj];
    if (!k->m || k->tick != w->bt_tick || k->model != o->model || k->inst != o->inst) return;
    float d2 = 0;
    for (int r = 0; r < 3; r++) d2 += (w->pose[0].m[r][3] - k->m[0].m[r][3]) * (w->pose[0].m[r][3] - k->m[0].m[r][3]);
    if (d2 > BT_JUMP * BT_JUMP) return;
    const uint32_t n = w->ins.model[o->model].nnode + 1;
    const float a = w->bt_a;
    for (uint32_t i = 0; i < n; i++) {
        const float (*p)[4] = k->m[i].m;
        float (*q)[4] = w->pose[i].m;
        int turned = 0;   /* more than 60 degrees in a tick: another clip's pose, which a mix would squash */
        for (int c = 0; c < 3; c++) {
            float s = 0, l = 0;
            for (int r = 0; r < 3; r++) s += p[r][c] * q[r][c], l += q[r][c] * q[r][c];
            turned |= s < 0.5f * l;
        }
        if (turned) continue;
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) q[r][c] = p[r][c] + (q[r][c] - p[r][c]) * a;
    }
}

/* what the draw's cull is about to write in n objects is kept; -1 = out of memory */
static int draw_keep(World *w, uint32_t n)
{
    w->ndkeep = 0;
    if (n > w->capdkeep) {
        DrawKeep *p = realloc(w->dkeep, 2 * (size_t)n * sizeof *p);
        if (!p) return -1;
        w->dkeep = p, w->capdkeep = 2 * n;
    }
    return 0;
}

static void draw_release(World *w)
{
    for (uint32_t i = 0; w->hold && i < w->ndkeep; i++) {
        const DrawKeep *k = &w->dkeep[i];
        Obj *o = &w->obj[k->slot];
        o->drawn = k->drawn, o->sph = k->sph, o->radius = k->radius, o->fade = k->fade;
        memcpy(o->center, k->center, sizeof o->center);
    }
    w->ndkeep = 0;
    w->hold = 0;
}

/* the walk's quads are made anew by each tick, in the order of its list, which changes: each one's own of the tick
 * before is the nearest of the same picture */
static void bt_match(int kind, const void *cur, int n, const void *old, size_t size, size_t pos, size_t img)
{
    const int m = g_bt.n[kind], scan = (long long)n * m <= 1000000;
    for (int i = 0; i < n && i < SPR_MAX; i++) {
        const char *c = (const char *)cur + (size_t)i * size;
        const float *p = (const float *)(const void *)(c + pos);
        float best = BT_NEAR * BT_NEAR;
        int at = -1;
        for (int j = 0; j < m; j++) {
            const int k = j ? (j <= i ? j - 1 : j) : i;   /* its own place first */
            if (k >= m) continue;
            const char *o = (const char *)old + (size_t)k * size;
            if (memcmp(c + img, o + img, sizeof(int))) {
                if (!scan) break;
                continue;
            }
            const float *q = (const float *)(const void *)(o + pos);
            const float d = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
            if (d < best) best = d, at = k;
            if (!scan || best < 0.01f) break;
        }
        g_bt.from[kind][i] = (int16_t)at;
    }
}

static void bt_match_all(const World *w)
{
    if (g_bt.matched) return;
    g_bt.matched = 1;
#define BT_Q(k, cur, n, old, T, p) bt_match(k, cur, n, old, sizeof(T), offsetof(T, p), offsetof(T, img))
    BT_Q(BT_GLOW, g_glowq, g_nglow, g_bt.glow, Particle, pos);
    BT_Q(BT_PICK, g_pickq, g_npick, g_bt.pick, Particle, pos);
    BT_Q(BT_HIVE, g_hiveq, g_nhive, g_bt.hive, Particle, pos);
    BT_Q(BT_SPRQ, g_spr.q, g_spr.nq, g_bt.spr.q, Particle, pos);
    BT_Q(BT_SPRM, g_spr.m, g_spr.nm, g_bt.spr.m, PartMat, pos);
    BT_Q(BT_AREA, g_areaq, g_nareaq, g_bt.area, FlutterQuad, sort);
    BT_Q(BT_FLUT, w->flutq, w->nflutq, g_bt.flut, FlutterQuad, sort);
#undef BT_Q
}

static const PartTimer *bt_timer(const PartTimer *t)
{
    const PartTimer *o = &g_bt.tl[g_bt.at[0][t->id & 4095]];
    return o - g_bt.tl < g_bt.nt && o->id == t->id && o->fn == t->fn ? o : NULL;
}

static const Particle *bt_particle(const Particle *p)
{
    const Particle *o = &g_bt.b[g_bt.at[1][p->id & 4095]];
    return o - g_bt.b < g_bt.nb && o->id == p->id && !o->hidden ? o : NULL;
}

static const PartMat *bt_mat(const PartMat *p)
{
    const PartMat *o = &g_bt.m[g_bt.at[2][p->id & 4095]];
    return o - g_bt.m < g_bt.nm && o->id == p->id && !o->hidden ? o : NULL;
}

/* n corners v (x, y, z first, stride bytes apart) moved back toward the last tick's o */
static void bt_mix(void *v, const void *o, size_t stride, int n, float a)
{
    char *c = v;
    const char *p = o;
    for (int i = 0; i < n; i++, c += stride, p += stride) {
        float *x = (float *)(void *)c;
        const float *y = (const float *)(const void *)p;
        if (!i && fabsf(x[0] - y[0]) + fabsf(x[1] - y[1]) + fabsf(x[2] - y[2]) > BT_JUMP) return;
        for (int k = 0; k < 3; k++) x[k] = y[k] + (x[k] - y[k]) * a;
    }
}

/* a gas jet's puff as a billboard */
static void jet_quad(const PartTimer *t, const GasJet *j, Particle *q)
{
    memset(q, 0, sizeof *q);
    memcpy(q->pos, t->pos, sizeof q->pos);
    memcpy(q->rgba, t->jet.rgba, sizeof q->rgba);
    q->ang = (int32_t)lrintf((float)(t->jet.spin * 81.52865600585938f));   /* 0x4bd7cc: 512 / 6.28 */
    q->size = t->jet.size;
    q->img = j->img;
    q->kind = j->kind;
    q->mask = -1;
}

static void draw_lists(RhiDevice *dev, World *w, const float eye[3], float yaw, float pitch)
{
    const float bt_a = w->bt_a;
    const int bt = w->hold && bt_a < 1;   /* between two ticks: each quad's corners are mixed with the last tick's */
    if (bt) bt_match_all(w);
    static ParticlePool none;   /* empty; not const, so its 1 MB of zeros is not in the exe */
    const int quads = w->part && w->have_text && !w->paused;   /* else the objects alone */
    const ParticlePool *pp = quads ? w->part : &none;
    /* the gas jets' batches (0x461740, filled by their puffs' update 0x460f00 through 0x4875e0, which does not test
     * tool 3's sequence): one entry of the jet's list (4 or 5) a jet, sorted by its source +0x184, its quads in the
     * walk's order */
    static Particle jetq[PART_T_MAX];
    static const float *jetsort[PART_T_MAX];
    static int jett[PART_T_MAX];
    int nj = 0;
    for (int i = 0; i < pp->nt; i++) {
        const PartTimer *t = &pp->tl[i];
        if (t->fn != PART_T_JET || !(t->life > 0)) continue;   /* one that ended in this walk drew alpha 0 */
        GasJet *j = ph_jet(w, t->jet_idx);
        if (!j || !j->drawn) continue;
        jet_quad(t, j, &jetq[nj]);
        jett[nj] = i;
        jetsort[nj++] = j->src;
    }
    int pool = quads && !w->wand_hide;
    int nb = pool ? pp->nb : 0, nm = pool ? pp->nm : 0, ng = nb + nm + (quads ? g_nglow : 0),
        np = ng + (quads ? g_npick : 0), nk = np + (quads ? g_nhive : 0),
        nt = nk + nj;
    /* the sprite module's quads (src/sprite.c, MG_02's bonuses): its billboards (0x486d90), then its flat quads
     * (0x485880 -> 0x4862f0) */
    int sq = pool ? g_spr.nq : 0, sm = pool ? g_spr.nm : 0, ns = nt + sq + sm;
    /* the clouds' batches (0x487f00, list 4): one entry a cloud, sorted by its +0x18, its puffs in order; not the
     * pool's, so drawn in tool 3's sequence too */
    static int cl[256];
    int nc = 0;
    for (int k = 0; quads && k < w->ncloud && nc < 256; k++)
        if (w->cloud[k].built) cl[nc++] = k;
    /* type 220's batches (0x488e80, list 4, but on the Garden): one entry an object, sorted by its +0xc */
    static int swq[SWAYQ_MAX];
    int nw = 0;
    for (int k = 0; quads && k < w->nsway && nw < SWAYQ_MAX; k++)
        if (w->sway[k].drawn) swq[nw++] = k;
    int nq = nc + nw;
    int nf0 = quads ? w->nflutq : 0;   /* tool 4's butterflies (0x48ad70, list 4): after the clouds */
    int nf = nf0 + (quads ? g_nareaq : 0);   /* then type 302's (0x496250, list 4) */
    /* type 25's FX (0x49aa50): one entry of list 5 a timer, its two quads, sorted at her middle; made straight into
     * the renderer's list (R+0x450), so drawn in tool 3's sequence too */
    static int shq[PART_T_MAX];
    int nh = 0;
    for (int i = 0; i < pp->nt; i++)
        if (pp->tl[i].fn == PART_T_SHIELD && pp->tl[i].pw_on) shq[nh++] = i;
    /* tool 4's spirals (0x49bc30, docs/PARTICLE.md §30): one entry of list 5 a timer, its strip, sorted at its foot;
     * made straight into the renderer's list as the shield's */
    for (int i = 0; i < pp->nt; i++)
        if (pp->tl[i].fn == PART_T_HELIX && pp->tl[i].hx_n >= 2) shq[nh++] = i;
    /* type 102's whirlwind strips (0x493540, docs/WHIRLWIND.md): one entry of list 4 a timer, sorted at the NPC's
     * point; made straight into the renderer's list */
    for (int i = 0; i < pp->nt; i++)
        if (pp->tl[i].fn == PART_T_TWSTRIP && pp->tl[i].tw_n >= 2) shq[nh++] = i;
    /* her wade's steps (0x48ba90, docs/PARTICLE.md §32): two entries of list 4 a timer, each ribbon sorted at its
     * point Q; made straight into the renderer's list */
    static int wdq[2 * PART_T_MAX];
    int nwd = 0;
    for (int i = 0; i < pp->nt; i++)
        if (pp->tl[i].fn == PART_T_WADE && pp->tl[i].wd_on) wdq[nwd++] = 2 * i, wdq[nwd++] = 2 * i + 1;
    int nx = ns + nq + nf + nh;
    int total = nx + nwd, all = total + (int)g_blocks.n;
    if (!all) return;
    PartAxes cam;
    camera_axes(yaw, pitch, cam.r, cam.u, cam.f);
    for (int k = 0; k < 3; k++) cam.r[k] = -cam.r[k];   /* 0x55a0dc: the unmirrored right */
    static float *depth;
    static int *next, cap;   /* the next entry of the bucket, -1 at its end */
    if (all > cap) {
        float *d = realloc(depth, (size_t)all * 2 * sizeof *d);
        if (d) depth = d;
        int *q = realloc(next, (size_t)all * 2 * sizeof *q);
        if (q) next = q;
        if (!d || !q) return;
        cap = all * 2;
    }
    float farthest = 1;
    for (int i = 0; i < all; i++) {   /* 0..nb-1 list B, then list M, the glows, the pickups' quads, the jets', the
                                       * sprite module's, the clouds' .., from total on the objects' blocks */
        const float *pos;
        depth[i] = -1;   /* not drawn */
        if (i >= total) {
            if (g_blocks.q[i - total].list == 1) continue;
            pos = w->obj[g_blocks.q[i - total].slot].center;
        } else if (i >= nx)
            pos = pp->tl[wdq[i - nx] >> 1].wd_q[wdq[i - nx] & 1];
        else if (i >= ns + nq + nf)
            pos = pp->tl[shq[i - ns - nq - nf]].fn == PART_T_TWSTRIP ? pp->tl[shq[i - ns - nq - nf]].tw_sort
                                                                       : pp->tl[shq[i - ns - nq - nf]].pos;
        else if (i >= ns + nq + nf0)
            pos = g_areaq[i - ns - nq - nf0].sort;
        else if (i >= ns + nq)
            pos = w->flutq[i - ns - nq].sort;
        else if (i >= ns + nc)
            pos = w->sway[swq[i - ns - nc]].sort;
        else if (i >= ns)
            pos = w->cloud[cl[i - ns]].sort;
        else if (i >= nt + sq)
            pos = g_spr.m[i - nt - sq].pos;
        else if (i >= nt)
            pos = g_spr.q[i - nt].pos;
        else if (i >= nk)
            pos = jetsort[i - nk];
        else if (i >= np)
            pos = g_hiveq[i - np].pos;
        else if (i < nb) {
            const Particle *p = &pp->b[i];
            if (p->hidden || !(p->mask & 1)) continue;
            pos = p->pos;
        } else if (i < nb + nm) {
            const PartMat *m = &pp->m[i - nb];
            if (m->hidden) continue;
            pos = m->pos;
        } else if (i < ng)
            pos = g_glowq[i - nb - nm].pos;
        else
            pos = g_picksort[i - ng];
        depth[i] = (pos[0] - eye[0]) * cam.f[0] + (pos[1] - eye[1]) * cam.f[1] + (pos[2] - eye[2]) * cam.f[2];
        if (!(depth[i] > 1)) depth[i] = 1;
        if (depth[i] > farthest) farthest = depth[i];
    }
    /* the frame makes the walk's quads first (slot 6), then the objects' blocks, the clouds and type 220's (the render
     * loop 0x402df0), then the pool's (0x4032ef): its jets, lists B and M, and its timers' strips */
    const int part[8][2] = { { nb + nm, nk }, { nt, ns }, { ns + nq, ns + nq + nf }, { total, all }, { ns, ns + nq },
                             { nk, nt }, { 0, nb + nm }, { ns + nq + nf, total } };
    int head[256], tail[256];
    for (int k = 0; k < 256; k++) head[k] = tail[k] = -1;
    const float scale = 254.0f / (farthest + 1.0f);   /* 0x4bbfd8 */
    for (int q = 0; q < 8; q++)
        for (int i = part[q][0]; i < part[q][1]; i++) {
            if (depth[i] < 0) continue;
            int k = (int)lrintf(scale * depth[i]);
            next[i] = -1;
            if (tail[k] < 0) head[k] = i;
            else next[tail[k]] = i;
            tail[k] = i;
        }
    int32_t bound = -1;
    for (int bk = 255; bk >= 0; bk--) {
        if (head[bk] < 0) continue;
        for (int half = 2; half < 4; half++)   /* list 3: all of the bucket's depth first */
            for (int i = head[bk]; i >= 0; i = next[i])
                if (i >= total && g_blocks.q[i - total].list == 3)
                    draw_obj(dev, w, &w->obj[g_blocks.q[i - total].slot], &g_blocks.cb, half, &bound, g_blocks.t,
                             g_blocks.now, g_blocks.dump);
        for (int pass = 0, piped = 0; pass < 2; pass++, piped = 0)
        for (int i = head[bk]; i >= 0; i = next[i]) {
            if (i >= total) {
                if (g_blocks.q[i - total].list == 4 + pass)
                    draw_obj(dev, w, &w->obj[g_blocks.q[i - total].slot], &g_blocks.cb, 5 + pass, &bound, g_blocks.t,
                             g_blocks.now, g_blocks.dump), piped = 0;
                continue;
            }
            if (!piped) {
                rhi_set_pipeline(dev, pass ? RHI_PIPE_EFFECT_ADD : RHI_PIPE_EFFECT_BLEND);
                rhi_set_texture(dev, 1, NULL);
                piped = 1;
            }
            bound = -1;   /* the quads bind their own vertices */
            PartVert pv[6];
            StsVertex v[6];
            RhiTexture *t;
            if (i >= nx) {   /* a ribbon of her wade's step: list 4, common image 87..101 */
                int img;
                if (pass || !part_wade_quad(&pp->tl[wdq[i - nx] >> 1], wdq[i - nx] & 1, pv, &img) ||
                    !(t = text_texture(dev, w, img)))
                    continue;
                const PartTimer *ot = bt ? bt_timer(&pp->tl[wdq[i - nx] >> 1]) : NULL;
                PartVert ov[6];
                int oi;
                if (ot && ot->wd_on && part_wade_quad(ot, wdq[i - nx] & 1, ov, &oi)) bt_mix(pv, ov, sizeof pv[0], 6, bt_a);
                for (int j = 0; j < 6; j++) {
                    v[j].x = pv[j].x, v[j].y = pv[j].y, v[j].z = pv[j].z;
                    v[j].color = pv[j].c;
                    v[j].u = pv[j].u, v[j].v = pv[j].v;
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, v, 6, sizeof v[0]);
                continue;
            }
            if (i >= ns + nq + nf && pp->tl[shq[i - ns - nq - nf]].fn == PART_T_HELIX) {   /* list 5, image 71 */
                PartVert hv[66];
                StsVertex sv[66];
                int nv;
                if (!pass || !(t = text_texture(dev, w, 71)) || !(nv = part_helix_verts(&pp->tl[shq[i - ns - nq - nf]], hv)))
                    continue;
                const PartTimer *ot = bt ? bt_timer(&pp->tl[shq[i - ns - nq - nf]]) : NULL;
                PartVert ov[66];
                if (ot && ot->hx_n >= 2 && part_helix_verts(ot, ov) == nv) bt_mix(hv, ov, sizeof hv[0], nv, bt_a);
                for (int j = 0; j < nv; j++) {
                    sv[j].x = hv[j].x, sv[j].y = hv[j].y, sv[j].z = hv[j].z;
                    sv[j].color = hv[j].c;
                    sv[j].u = hv[j].u, sv[j].v = hv[j].v;
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, sv, nv, sizeof sv[0]);
                continue;
            }
            if (i >= ns + nq + nf && pp->tl[shq[i - ns - nq - nf]].fn == PART_T_TWSTRIP) {   /* list 4, image 53 */
                PartVert hv[84];
                StsVertex sv[84];
                int nv;
                if (pass || !(t = text_texture(dev, w, 53)) ||
                    !(nv = part_twist_verts(&pp->tl[shq[i - ns - nq - nf]], eye, hv)))
                    continue;
                const PartTimer *ot = bt ? bt_timer(&pp->tl[shq[i - ns - nq - nf]]) : NULL;
                PartVert ov[84];
                if (ot && ot->tw_n >= 2 && part_twist_verts(ot, eye, ov) == nv) bt_mix(hv, ov, sizeof hv[0], nv, bt_a);
                for (int j = 0; j < nv; j++) {
                    sv[j].x = hv[j].x, sv[j].y = hv[j].y, sv[j].z = hv[j].z;
                    sv[j].color = hv[j].c;
                    sv[j].u = hv[j].u, sv[j].v = hv[j].v;
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, sv, nv, sizeof sv[0]);
                continue;
            }
            if (i >= ns + nq + nf) {   /* type 25's FX: list 5, common image 110 */
                PartVert hv[12];
                StsVertex sv[12];
                if (!pass || !(t = text_texture(dev, w, 110)) ||
                    !part_shield_quads(&pp->tl[shq[i - ns - nq - nf]], &cam, hv))
                    continue;
                const PartTimer *ot = bt ? bt_timer(&pp->tl[shq[i - ns - nq - nf]]) : NULL;
                PartVert ov[12];
                if (ot && ot->pw_on && part_shield_quads(ot, &cam, ov)) bt_mix(hv, ov, sizeof hv[0], 12, bt_a);
                for (int j = 0; j < 12; j++) {
                    sv[j].x = hv[j].x, sv[j].y = hv[j].y, sv[j].z = hv[j].z;
                    sv[j].color = hv[j].c;
                    sv[j].u = hv[j].u, sv[j].v = hv[j].v;
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, sv, 12, sizeof sv[0]);
                continue;
            }
            if (i >= ns + nq) {   /* a butterfly of tool 4 or of an area: list 4 */
                const FlutterQuad *q = i >= ns + nq + nf0 ? &g_areaq[i - ns - nq - nf0] : &w->flutq[i - ns - nq];
                if (pass || !(t = text_texture(dev, w, q->img))) continue;
                StsVertex fv[12];
                for (int j = 0; j < 12; j++) {
                    fv[j].x = q->v[j].x, fv[j].y = q->v[j].y, fv[j].z = q->v[j].z;
                    fv[j].color = q->v[j].c;
                    fv[j].u = q->v[j].u, fv[j].v = q->v[j].v;
                }
                const int ar = i >= ns + nq + nf0, k = i - ns - nq - (ar ? nf0 : 0);
                const int of = bt ? g_bt.from[ar ? BT_AREA : BT_FLUT][k] : -1;
                if (of >= 0) {
                    StsVertex ov[12];
                    const FlutterQuad *oq = ar ? &g_bt.area[of] : &g_bt.flut[of];
                    for (int j = 0; j < 12; j++) ov[j].x = oq->v[j].x, ov[j].y = oq->v[j].y, ov[j].z = oq->v[j].z;
                    bt_mix(fv, ov, sizeof fv[0], 12, bt_a);
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, fv, 12, sizeof fv[0]);
                continue;
            }
            if (i >= ns + nc) {   /* type 220's quad: list 4, its material's texture ([0x50c584]+8) */
                Sway *sw = &w->sway[swq[i - ns - nc]];
                if (pass) continue;
                if (sw->material < w->mat.nmat && w->tex) {
                    uint32_t fi = w->mat.mat[sw->material].first;
                    t = fi < w->mat.nframe ? w->tex[fi] : NULL;
                } else
                    t = text_texture(dev, w, TEXT_TEX_WHITE);
                if (!t) continue;
                StsVertex sv[6];
                sway_quad(sw, cam.r, sv);
                Sway *os = bt && swq[i - ns - nc] < g_bt.nsway ? &g_bt.sway[swq[i - ns - nc]] : NULL;
                if (os && os->drawn && os->slot == sw->slot) {
                    StsVertex ov[6];
                    sway_quad(os, cam.r, ov);
                    bt_mix(sv, ov, sizeof sv[0], 6, bt_a);
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, sv, 6, sizeof sv[0]);
                continue;
            }
            if (i >= ns) {   /* a cloud: list 4 */
                const Cloud *c = &w->cloud[cl[i - ns]];
                if (pass || !(t = cloud_texture(dev, w, c))) continue;
                StsVertex cv[CLOUD_PUFFS * 6];
                const Cloud *oc = bt && cl[i - ns] < g_bt.ncloud ? &g_bt.cloud[cl[i - ns]] : NULL;
                for (int j = 0; j < CLOUD_PUFFS; j++) {
                    cloud_quad(&c->p[j], c->c[j], cam.r, cam.u, &cv[j * 6]);
                    if (!oc || !oc->built || oc->slot != c->slot) continue;
                    StsVertex ov[6];
                    cloud_quad(&oc->p[j], oc->c[j], cam.r, cam.u, ov);
                    bt_mix(&cv[j * 6], ov, sizeof cv[0], 6, bt_a);
                }
                rhi_set_texture(dev, 0, t);
                rhi_draw_immediate(dev, RHI_TRIANGLES, cv, CLOUD_PUFFS * 6, sizeof cv[0]);
                continue;
            }
            if ((i >= nb && i < nb + nm) || i >= nt + sq) {
                const PartMat *m = i >= nt + sq ? &g_spr.m[i - nt - sq] : &pp->m[i - nb];
                if (m->kind != (pass ? 5 : 4) || !(t = text_texture(dev, w, m->img))) continue;
                part_mquad(m, pv);
                const int of = bt && i >= nt + sq ? g_bt.from[BT_SPRM][i - nt - sq] : -1;
                const PartMat *om = !bt ? NULL : i < nt + sq ? bt_mat(m) : of >= 0 ? &g_bt.spr.m[of] : NULL;
                if (om) {
                    PartVert ov[6];
                    part_mquad(om, ov);
                    bt_mix(pv, ov, sizeof pv[0], 6, bt_a);
                }
            } else {
                const Particle *p = i < nb ? &pp->b[i] : i < ng ? &g_glowq[i - nb - nm] : i < np ? &g_pickq[i - ng]
                                    : i < nk ? &g_hiveq[i - np] : i < nt ? &jetq[i - nk] : &g_spr.q[i - nt];
                if (pass == 0 ? p->kind != 4 : !(p->kind == 5 || p->streak)) continue;
                if (!(t = text_texture(dev, w, p->img))) continue;
                const int quad = pass == 0 || p->kind == 5;
                if (quad) part_quad(p, &cam, pv);
                else part_streak(p, eye, pv);
                const Particle *op = NULL;
                Particle oj;
                if (!bt) ;
                else if (i < nb) op = bt_particle(p);
                else if (i >= nk && i < nt) {
                    const PartTimer *ct = &pp->tl[jett[i - nk]], *ot = bt_timer(ct);
                    GasJet *j = ot ? ph_jet(w, ot->jet_idx) : NULL;
                    if (j && ot->life > 0) jet_quad(ot, j, &oj), op = &oj;
                } else {
                    const int kind = i < ng ? BT_GLOW : i < np ? BT_PICK : i < nk ? BT_HIVE : BT_SPRQ;
                    const int k = i - (i < ng ? nb + nm : i < np ? ng : i < nk ? np : nt), of = g_bt.from[kind][k];
                    if (of >= 0) op = kind == BT_GLOW ? &g_bt.glow[of] : kind == BT_PICK ? &g_bt.pick[of]
                                    : kind == BT_HIVE ? &g_bt.hive[of] : &g_bt.spr.q[of];
                }
                if (op && (quad || op->streak)) {
                    PartVert ov[6];
                    if (quad) part_quad(op, &cam, ov);
                    else part_streak(op, eye, ov);
                    bt_mix(pv, ov, sizeof pv[0], 6, bt_a);
                }
            }
            for (int j = 0; j < 6; j++) {
                v[j].x = pv[j].x, v[j].y = pv[j].y, v[j].z = pv[j].z;
                v[j].color = pv[j].c;
                v[j].u = pv[j].u, v[j].v = pv[j].v;
            }
            rhi_set_texture(dev, 0, t);
            rhi_draw_immediate(dev, RHI_TRIANGLES, v, 6, sizeof v[0]);
        }
    }
}

/* --px-dump: the packets as text, in the form of the shim's "px" lines (src/shim/shot.c) */
static void dump_parallax(const wchar_t *path, const Parallax *px)
{
    FILE *f = _wfopen(path, L"w");
    if (!f) return;
    for (uint32_t i = 0; i < px->npk; i++) {
        const PxPacket *k = &px->pk[i];
        fprintf(f, "px %u sky %u n %u", i, k->layer * 4 + k->frame, k->nvert / 3);
        for (uint32_t j = 0; j < k->nvert; j++)
            fprintf(f, "  (%.2f %.2f %.2f %.5f %.5f)", k->v[j].x, k->v[j].y, k->v[j].z, k->v[j].u, k->v[j].v);
        fputc(10, f);
    }
    fclose(f);
}

/* 0x431a80: the frame of layer 0 an animated material shows at time t (FORMAT_MAT.md §5); frame 0 otherwise */
static uint32_t material_frame(const Material *m, double t)
{
    uint32_t n = m->nframes[0];
    if (!(m->flags & MAT_FLAG_ANIMATED) || n < 2) return m->first;
    float d;
    memcpy(&d, &m->b[2], 4);
    if (!(d > 0)) return m->first;
    double x = t / d, fr = x - floor(x);
    long k;
    switch (m->b[1]) {
    case 1: k = x >= 1 ? (long)n - 1 : (long)(x * n); break;
    case 2: k = x >= 1 ? 0 : (long)((1 - x) * n); break;
    case 3:
    case 6: {
        double u = m->b[1] == 3 ? (x >= 1 ? 0 : x) : fr;
        k = (long)(u * (2 * n - 1));
        if (k >= (long)n) k = 2 * (long)n - 1 - k;
        break;
    }
    case 4: k = (long)(fr * n); break;
    case 5: k = (long)((1 - fr) * n); break;
    default: k = 0;
    }
    if (k < 0) k = 0;
    if (k >= (long)n) k = (long)n - 1;
    return m->first + (uint32_t)k;
}

static void draw_sub(RhiDevice *dev, World *w, uint32_t bi, const StsSub *s, RhiPipeline p, double t)
{
    const Material *m = &w->mat.mat[s->material];
    (void)bi;
    rhi_set_pipeline(dev, p);
    rhi_set_texture(dev, 0, w->tex[material_frame(m, t)]);
    rhi_draw_indexed(dev, RHI_TRIANGLES, s->first_index, s->nindex, s->base_vertex);
}

static void bind_batch(RhiDevice *dev, World *w, uint32_t bi)
{
    static const uint32_t stride = sizeof(StsVertex), off = 0;
    rhi_set_vertex_buffers(dev, 1, &w->batch[bi].vb, &stride, &off);
    rhi_set_index_buffer(dev, w->batch[bi].ib, 0);
}

/* ---- the objects: attached to a sector, listed by 0x4147b0, culled by 0x435590 ---- */

/* 0x413a50: when detached, find the sector and floor group at the object's position and put it at the head of the
 * sector's list. Without a .gel every object is in one list */
static void obj_attach_at(World *w, uint32_t slot, const float pos[3])
{
    Obj *o = &w->obj[slot];
    if (o->sector != -1 || o->model < 0) return;
    if (w->have_vis) {
        o->sector = gel_sector_at(&w->gel, pos);
        o->floor = gel_floor_group(&w->gel, pos, NULL);
    } else
        o->sector = 0, o->floor = 0;
    if (o->sector == -1) return;   /* "An object outside the world" */
    o->next = w->head[o->sector];
    w->head[o->sector] = (int32_t)slot;
}

/* 0x413a50 at the object's position +0xc: the .ins placement, or where a class put it */
static void obj_attach(World *w, uint32_t slot)
{
    Obj *o = &w->obj[slot];
    if (o->model < 0) return;
    float p[3];
    for (int r = 0; r < 3; r++) p[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
    obj_attach_at(w, slot, p);
}

/* 0x413b10: out of its sector's list; +0x1c = +0x18 = -1 */
static void obj_detach(World *w, uint32_t slot)
{
    Obj *o = &w->obj[slot];
    if (o->sector == -1) return;
    for (int32_t *p = &w->head[o->sector]; *p != -1; p = &w->obj[*p].next)
        if (*p == (int32_t)slot) {
            *p = o->next;
            break;
        }
    o->next = -1;
    o->sector = o->floor = -1;
}

/* the object table as the level loader leaves it: every .ins instance attached in file order (0x41e27e) */
/* the loader 0x41db3a: per instance, its model's UV-group materials with more than one frame (in their first layer,
 * or more than one layer), each once in the order they first appear, all shown at frame 0 (mode 0) */
static int obj_tex(World *w, Obj *o)
{
    const InsModel *md = &w->ins.model[o->model];
    if (!(o->tex.e = calloc(md->nmatref ? md->nmatref : 1, sizeof *o->tex.e))) return -1;
    for (uint32_t k = 0; k < md->nmatref; k++) {
        if (md->matref[k] >= w->mat.nmat) continue;
        const Material *mt = &w->mat.mat[md->matref[k]];
        if (mt->nlayers && (mt->nframes[0] > 1 || mt->nlayers > 1)) o->tex.e[o->tex.n++].mat = md->matref[k];
    }
    return 0;
}

static void face_logged(void *user, int32_t k)
{
    const Obj *o = user;
    if (g_facelog) fprintf(g_facelog, "FACE %d %u %d\n", g_facetime, (uint32_t)(((uintptr_t)o - g_obj0) / sizeof *o), k);
}

static void face_rand_logged(void *user, int kind)
{
    const Obj *o = user;
    if (g_facelog)
        fprintf(g_facelog, "FRAND %d %u %08x %d\n", g_facetime, (uint32_t)(((uintptr_t)o - g_obj0) / sizeof *o),
                crt_rand_seed(), kind);
}

/* FT t slot state closed blinks timer talk talk_timer hold0..4 dt own_dt: a face at its step 0x47bf75 (before the
 * holds and the timers take their dt), the floats as raw words, as facecmp's breakpoint there reads the original's
 * +0xc..+0x24, +0x34.., [0x55a110] and the clock's +0x28 */
static void face_step_logged(void *user, const void *face, float dt, float own_dt)
{
    const Obj *o = user;
    const Face *f = face;
    uint32_t u[9];
    memcpy(&u[0], &f->timer, 4);
    memcpy(&u[1], &f->talk_timer, 4);
    for (int k = 0; k < 5; k++) memcpy(&u[2 + k], &f->hold[k].timer, 4);
    memcpy(&u[7], &dt, 4);
    memcpy(&u[8], &own_dt, 4);
    if (g_facelog)
        fprintf(g_facelog, "FT %d %u %d %d %d %08x %d %08x %08x %08x %08x %08x %08x %08x %08x\n", g_facetime,
                (uint32_t)(((uintptr_t)o - g_obj0) / sizeof *o), f->state, f->closed, f->blinks, u[0], f->talk, u[1],
                u[2], u[3], u[4], u[5], u[6], u[7], u[8]);
}

/* SetTypeInstance's face (types 1 and 200): 0x47beb0 finds the eyes and the mouth by their materials' tags */
static void obj_face(World *w, Obj *o)
{
    free(o->face);
    o->face = NULL;
    uint32_t *tag = malloc((o->tex.n ? o->tex.n : 1) * sizeof *tag);
    if (o->model >= 0 && tag && (o->face = calloc(1, sizeof *o->face))) {
        for (uint32_t i = 0; i < o->tex.n; i++) tag[i] = w->mat.mat[o->tex.e[i].mat].tag;
        if (w->animlog) {   /* each 0x47c090 as FACE lines (tools/facecmp.py) */
            o->face->on_set = face_logged;
            o->face->on_rand = face_rand_logged;
            if (g_facelogx) o->face->on_step = face_step_logged;
            o->face->user = o;
        }
        face_init(o->face, &o->tex, tag);
        if (g_facelog)
            fprintf(g_facelog, "FACEINIT %d %u type=%u n=%u mouth=%d a=%d b=%d attached=%d\n", g_facetime,
                    (uint32_t)(o - w->obj), o->type, o->tex.n, o->face->mouth, o->face->eye_a, o->face->eye_b,
                    o->sector >= 0);
    }
    free(tag);
}

static int obj_setup(World *w)
{
    uint32_t n = w->ins.nslots ? w->ins.nslots : 1;
    w->nhead = w->have_vis ? (w->gel.nsect ? w->gel.nsect : 1) : 1;
    w->obj = calloc(n, sizeof *w->obj);
    w->head = malloc(w->nhead * sizeof *w->head);
    w->sect = malloc(w->nhead * sizeof *w->sect);
    w->gmark = calloc(w->gel.ngroup ? w->gel.ngroup : 1, 1);
    w->listed = malloc(n * sizeof *w->listed);
    w->tick_order = malloc(n * sizeof *w->tick_order);
    if (!w->obj || !w->head || !w->sect || !w->gmark || !w->listed || !w->tick_order) return -1;
    for (uint32_t i = 0; i < w->nhead; i++) w->head[i] = -1;
    for (uint32_t i = 0; i < n; i++) {
        Obj *o = &w->obj[i];
        o->model = o->inst = o->sector = o->floor = o->floor2 = o->next = o->own_ani = -1;
        o->color = 0xFF404040u;
        o->type = 0xFFFFFFFFu;
        o->clear_rate = 100;   /* the base init 0x456800 (slot 1 of 0x4bbc0c): +0x78 = +0x158 = 0, +0x15c = 100 */
        o->mask = 0xffffffffu;
    }
    w->cut[0] = 4000, w->cut[1] = 1200, w->cut[2] = 400;
    w->contact = w->soft_last = w->plat.slot = w->box_con.slot = -1;
    w->plat.col = w->box_con.col = -1;
    w->sbox = -1;
    w->nalways = 0;
    w->nzrec = w->nzon = w->zlog[0] = 0;
    for (int k = 0; k < 6; k++) w->friends[k] = -1;
    w->nfriend = 0;
    w->her_model = w->her_inst = -1;
    w->bfly = -1;
    w->gbf.slot = -1;
    sbird_init(&w->sbird, -1);
    dtank_init(&w->dtank, -1);
    w->lf.self = -1;
    w->pose_gen = 1;   /* Obj.pgen 0: never posed */
    wand_reset(&w->wand);   /* 0x455b10 from LoadLevel (0x406aa8) */
    swarm_reset(&w->swarm);
    for (uint32_t m = 0; m < w->ins.nmodel; m++)
        for (uint32_t k = 0; k < w->ins.model[m].ninst && k < 0x10000; k++) {
            uint32_t slot = w->ins.model[m].inst[k].id & 0xffffff;
            if (slot >= w->ins.nslots) continue;
            w->obj[slot].model = (int32_t)m;
            w->obj[slot].inst = (int32_t)k;
            w->obj[slot].sph = w->ins.model[m].nlight ? 2 : 0;   /* 0x41df59 / 0x41df73 */
            if (obj_tex(w, &w->obj[slot])) return -1;
            obj_attach(w, slot);
        }
    return 0;
}

/* The level's code in the C VM (src/ekovm.c), run as the game runs it: init, then a tick every 1/100 s, the messages
 * of each drained after it (MainLoad 0x406e30 drains after each object of the init, 0x402600 after each tick). The
 * visibility pairs (messages 91/92/95) need no engine event: the init and the first three ticks send as many as the
 * original sends live. PlayAnim 7 and 8 wait for the running animation's end, so the game offers them again each
 * frame (deferred, 0x401b20); here each tick. script_drain lists the messages the viewer acts on. */
#define MAX_DEFER 256
typedef struct {
    EkoVM *vm;
    World *w;                /* for the SENDNOWs that read an instance (9) */
    unsigned char *code;
    int vis_applied, anim_applied, obj_applied;
    int difficulty;          /* [0x534cf0]+0x3f4: 0..4 (0x407b74 caps it at 4) */
    EkoMsg defer[MAX_DEFER];
    int ndefer;
    int ticked0;             /* the first frame's walk at time 0 has run */
    int tick0_due;           /* its VM tick at 0 is still to run (at time 10, before that tick) */
} Script;

static Obj *msg_obj(World *w, uint32_t arg)   /* the object an instance argument names, NULL = none */
{
    uint32_t slot = arg & 0xffffff;
    return w->obj && slot < w->ins.nslots ? &w->obj[slot] : NULL;
}

/* the time a message of the tick at t starts an animation at: under --vm-frames with clocks the original's clock in
 * the frame whose VMFrame ran the tick (the frame before the next one's), else the tick's time */
static float vm_now(const World *w, int32_t t)
{
    return w->clock >= 0 ? w->clock : (float)t * 0.01f;
}

/* the VM time a frame at now runs under (the label of its logs and the ticks its tests compare with): under
 * --vm-frames with clocks the VM's own (now is the original's clock, a tick or two past it: Level_03's frames at 10
 * read 0.1087 and 0.1717), else now's */
static int32_t frame_t(const World *w, float now)
{
    return w->clock >= 0 ? g_facetime : (int32_t)lroundf(now * 100);
}

static int script_anim(World *w, Script *sc, const EkoMsg *m)   /* 1 = defer */
{
    Obj *o = msg_obj(w, m->args[0]);
    if (!w->astate || !o || o->model < 0) return 0;
    int r = anim_msg(&w->astate[o->model][o->inst], &w->ins.model[o->model], m->id, m->args, m->nargs,
                     vm_now(w, sc->vm->time));
    if (!r) sc->anim_applied++;
    if (!r && (m->id == 3 || m->id == 4) && o->sph != 2) o->sph = 0;   /* 0x43abb8, 0x43ae9b: the cull poses it again */
    return r;
}

/* ---- mocap: the .ani files and the classes that play them (FORMAT_ANI.md §8) ---- */
/* the file of an App slot as LoadMocap 0x406ff0 fills them per level (jump table 0x407600, FORMAT_ANI.md §1): +0x38
 * the player's, +0x3c MocapChb, +0x40 the bat's, +0x44 the bird's, +0x48 MocapSbu, +0x4c MocapTan, +0x50 MocapCha */
static const char *app_ani(const wchar_t *level, int off)
{
    static const struct {
        const wchar_t *level;
        const char *f[7];
    } t[] = {
        { L"MG_01", { "Mocapdre", 0, 0, 0, 0, 0, "MocapCha" } },
        { L"MG_06", { "Mocapdre", 0, 0, 0, 0, 0, "MocapCha" } },
        { L"MG_03", { "Mocapbut", 0, 0, 0, 0, 0, "MocapCha" } },
        { L"MG_04", { "MocapCha", "MocapChb", 0, 0, 0, "Mocaptan", "MocapCha" } },
        { L"MG_05", { "Mocapcar", 0, "Mocapbat", "Mocapbir", "MocapSbu", 0, "MocapCha" } },
        { L"LvlMenu", { 0 } },
    };
    static const char *story[7] = { "MocapCha", "MocapChb", "Mocapbat", "Mocapbir", "MocapSbu", 0, "MocapCha" };
    int k = (off - 0x38) / 4;
    if (k < 0 || k > 6) return NULL;
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (!_wcsicmp(t[i].level, level)) return t[i].f[k];
    return story[k];   /* Level_01..08, MG_02, Garden */
}

/* the file named (".ani" optional), loaded at its first use; -1 when it cannot be read */
static int32_t ani_get(World *w, const char *name)
{
    char base[32];
    size_t n = strlen(name);
    if (n > 4 && !_stricmp(name + n - 4, ".ani")) n -= 4;
    if (!n || n >= sizeof base) return -1;
    memcpy(base, name, n);
    base[n] = 0;
    for (uint32_t i = 0; i < w->nani; i++)
        if (!_stricmp(w->ani[i].name, base)) return w->ani[i].ok ? (int32_t)i : -1;
    if (w->nani >= MAX_ANI) return -1;
    AniFile *f = &w->ani[w->nani++];
    wchar_t path[MAX_PATH * 2];
    char err[256];
    memcpy(f->name, base, n + 1);
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%hs.ani", w->gamedir, base);
    path[MAX_PATH * 2 - 1] = 0;
    f->ok = !ani_load(path, &f->ani, err, sizeof err);
    if (!f->ok) say_err(L"%ls: %hs\n", path, err);
    return f->ok ? (int32_t)(f - w->ani) : -1;
}

/* 0x435900: the object gets the file and its nodes their tracks (0x43f800) */
static void obj_set_ani(World *w, const Obj *o, int32_t ai)
{
    if (o->model < 0 || !w->astate || ai < 0) return;
    InsAnimState *st = &w->astate[o->model][o->inst];
    const InsModel *m = &w->ins.model[o->model];
    if (!w->bind && !(w->bind = calloc((size_t)w->ins.nmodel * MAX_ANI, sizeof *w->bind))) return;
    int32_t **b = &w->bind[(size_t)o->model * MAX_ANI + (uint32_t)ai];
    if (!*b) {
        if (!(*b = malloc((m->nnode ? m->nnode : 1) * sizeof **b))) return;
        ani_bind(&w->ani[ai].ani, m, &w->names, *b);
    }
    st->ani = &w->ani[ai].ani;
    st->bind = *b;
}

static const char *ani_name(const World *w, const Ani *a)
{
    for (uint32_t i = 0; i < w->nani; i++)
        if (&w->ani[i].ani == a) return w->ani[i].name;
    return "?";
}

/* The player's automatic blends (0x441e70 from her ctor 0x4506d0, and from 0x454230 when she moves to another
 * instance), by the level index [0x534cf0]+0x3f0: 5 (MG_03), 1 and 12 (MG_01, MG_06; the same entries as MG_03's),
 * 10 (MG_05), the rest (Garden, the story levels, MG_02, MG_04). docs/DIALOG.md §3 */
static const AniAuto blend_story[106] = {   /* 0x4ccec8 */
    { 1000, 1007, 0.25f, 1 }, { 1000, 1008, 0.25f, 1 }, { 1000, 1009, 0.25f, 1 }, { 1025, 1007, 0.25f, 1 },
    { 1025, 1008, 0.25f, 1 }, { 1025, 1009, 0.25f, 1 }, { 1000, 1025, 0.25f, 1 }, { 1025, 1000, 0.25f, 1 },
    { 1000, 1004, 0.25f, 1 }, { 1000, 1029, 0.25f, 1 }, { 1000, 1030, 0.25f, 1 }, { 1000, 1031, 0.25f, 1 },
    { 1000, 1049, 0.25f, 1 }, { 1000, 1050, 0.25f, 1 }, { 1029, 1000, 0.25f, 1 }, { 1030, 1000, 0.25f, 1 },
    { 1031, 1000, 0.25f, 1 }, { 1049, 1000, 0.25f, 1 }, { 1050, 1000, 0.25f, 1 }, { 1029, 1001, 0.20f, 1 },
    { 1030, 1001, 0.20f, 1 }, { 1031, 1001, 0.20f, 1 }, { 1049, 1001, 0.20f, 1 }, { 1050, 1001, 0.20f, 1 },
    { 1029, 1003, 0.20f, 1 }, { 1030, 1003, 0.20f, 1 }, { 1031, 1003, 0.20f, 1 }, { 1049, 1003, 0.20f, 1 },
    { 1050, 1003, 0.20f, 1 }, { 1012, 1012, 0.25f, 1 }, { 1000, 1012, 0.25f, 1 }, { 1001, 1012, 0.25f, 1 },
    { 1040, 1012, 0.25f, 1 }, { 1002, 1012, 0.25f, 1 }, { 1024, 1012, 0.25f, 1 }, { 1041, 1012, 0.25f, 1 },
    { 1004, 1012, 0.25f, 1 }, { 1003, 1012, 0.25f, 1 }, { 1012, 1000, 0.25f, 1 }, { 1012, 1002, 0.25f, 1 },
    { 1012, 1024, 0.25f, 1 }, { 1012, 1041, 0.25f, 1 }, { 1012, 1004, 0.25f, 1 }, { 1012, 1005, 0.25f, 1 },
    { 1012, 1007, 0.25f, 1 }, { 1012, 1011, 0.25f, 1 }, { 1004, 1000, 0.15f, 1 }, { 1002, 1000, 0.15f, 1 },
    { 1041, 1000, 0.15f, 1 }, { 1024, 1000, 0.15f, 1 }, { 1004, 1025, 0.15f, 1 }, { 1002, 1025, 0.15f, 1 },
    { 1024, 1025, 0.15f, 1 }, { 1025, 1026, 0.15f, 1 }, { 1004, 1002, 0.20f, 0 }, { 1004, 1024, 0.20f, 0 },
    { 1004, 1041, 0.20f, 0 }, { 1002, 1004, 0.20f, 0 }, { 1002, 1024, 0.20f, 0 }, { 1002, 1041, 0.20f, 0 },
    { 1024, 1004, 0.20f, 0 }, { 1024, 1002, 0.20f, 0 }, { 1041, 1002, 0.20f, 0 }, { 1041, 1004, 0.20f, 0 },
    { 1007, 1002, 0.20f, 1 }, { 1008, 1002, 0.20f, 1 }, { 1009, 1002, 0.20f, 1 }, { 1007, 1024, 0.20f, 1 },
    { 1008, 1024, 0.20f, 1 }, { 1009, 1024, 0.20f, 1 }, { 1007, 1041, 0.20f, 1 }, { 1008, 1041, 0.20f, 1 },
    { 1009, 1041, 0.20f, 1 }, { 1007, 1004, 0.20f, 1 }, { 1008, 1004, 0.20f, 1 }, { 1007, 1011, 0.20f, 1 },
    { 1008, 1011, 0.20f, 1 }, { 1009, 1011, 0.20f, 1 }, { 1009, 1004, 0.20f, 1 }, { 1002, 1007, 0.20f, 1 },
    { 1024, 1007, 0.20f, 1 }, { 1041, 1007, 0.20f, 1 }, { 1011, 1024, 0.20f, 1 }, { 1011, 1041, 0.20f, 1 },
    { 1011, 1002, 0.20f, 1 }, { 1004, 1007, 0.20f, 1 }, { 1005, 1000, 0.20f, 1 }, { 1006, 1000, 0.20f, 1 },
    { 1007, 1009, 0.20f, 1 }, { 1007, 1000, 0.20f, 1 }, { 1008, 1000, 0.20f, 1 }, { 1009, 1000, 0.20f, 1 },
    { 1013, 1001, 0.20f, 1 }, { 1013, 1003, 0.20f, 1 }, { 1013, 1004, 0.20f, 1 }, { 1013, 1002, 0.20f, 1 },
    { 1018, 1000, 0.20f, 1 }, { -1, 1032, 0.20f, 1 }, { -1, 1028, 0.20f, 1 }, { 1028, -1, 0.20f, 1 },
    { -1, 1035, 0.30f, 1 }, { -1, 1039, 0.20f, 1 }, { -1, 1038, 0.20f, 1 }, { -1, 1036, 0.10f, 1 },
    { -1, 1037, 0.10f, 1 }, { 1035, -1, 0.15f, 1 },
};
static const AniAuto blend_mg03[21] = {   /* 0x4cd568 */
    { 1000, 1001, 0.25f, 1 }, { 1000, 1002, 0.25f, 1 }, { 1000, 1003, 0.25f, 1 }, { 1000, 1004, 0.25f, 1 },
    { 1000, 1005, 0.25f, 1 }, { 1001, 1002, 0.25f, 1 }, { 1001, 1003, 0.25f, 1 }, { 1001, 1004, 0.25f, 1 },
    { 1001, 1005, 0.25f, 1 }, { 1002, 1001, 0.25f, 1 }, { 1002, 1003, 0.25f, 1 }, { 1002, 1004, 0.25f, 1 },
    { 1002, 1005, 0.25f, 1 }, { 1003, 1001, 0.25f, 1 }, { 1003, 1002, 0.25f, 1 }, { 1003, 1004, 0.25f, 1 },
    { 1003, 1005, 0.25f, 1 }, { 1004, 1001, 0.25f, 1 }, { 1004, 1002, 0.25f, 1 }, { 1004, 1003, 0.25f, 1 },
    { 1004, 1005, 0.25f, 1 },
};
static const AniAuto blend_mg01[21] = {   /* 0x4cd6b8 */
    { 1000, 1001, 0.25f, 1 }, { 1000, 1002, 0.25f, 1 }, { 1000, 1003, 0.25f, 1 }, { 1000, 1004, 0.25f, 1 },
    { 1000, 1005, 0.25f, 1 }, { 1001, 1002, 0.25f, 1 }, { 1001, 1003, 0.25f, 1 }, { 1001, 1004, 0.25f, 1 },
    { 1001, 1005, 0.25f, 1 }, { 1002, 1001, 0.25f, 1 }, { 1002, 1003, 0.25f, 1 }, { 1002, 1004, 0.25f, 1 },
    { 1002, 1005, 0.25f, 1 }, { 1003, 1001, 0.25f, 1 }, { 1003, 1002, 0.25f, 1 }, { 1003, 1004, 0.25f, 1 },
    { 1003, 1005, 0.25f, 1 }, { 1004, 1001, 0.25f, 1 }, { 1004, 1002, 0.25f, 1 }, { 1004, 1003, 0.25f, 1 },
    { 1004, 1005, 0.25f, 1 },
};
static const AniAuto blend_mg05[12] = {   /* 0x4cd808 */
    { 1000, 1009, 0.25f, 1 }, { 1009, 1000, 0.25f, 1 }, { 1000, 1001, 0.25f, 1 }, { 1000, 1002, 0.25f, 1 },
    { 1000, 1003, 0.25f, 1 }, { 1000, 1004, 0.25f, 1 }, { 1001, 1002, 0.25f, 1 }, { 1001, 1004, 0.25f, 1 },
    { 1001, 1003, 0.25f, 1 }, { 1002, 1001, 0.25f, 1 }, { 1002, 1004, 0.25f, 1 }, { 1002, 1003, 0.25f, 1 },
};

static void player_autos(const wchar_t *level, const AniAuto **t, uint32_t *n)
{
#define PICK(x) (*t = (x), *n = sizeof (x) / sizeof (x)[0])
    if (!_wcsicmp(level, L"MG_03")) PICK(blend_mg03);
    else if (!_wcsicmp(level, L"MG_01") || !_wcsicmp(level, L"MG_06")) PICK(blend_mg01);
    else if (!_wcsicmp(level, L"MG_05")) PICK(blend_mg05);
    else PICK(blend_story);
#undef PICK
}

/* The descriptor tables of the two controller subclasses: the player's (0x4d1358, slot 3 0x47c6a0) and that of types
 * 100..102 (0x4d1c60, 0x4809f0): {animation and queue, priority, speed, sync} */
static const AnimDesc player_anims[] = {
    { { 1000, 1000, 1000, 1000 }, 1100, 1.0f, 0 }, { { 1025, 1025, 1025, 1025 }, 1100, 1.0f, 0 },
    { { 1000, 1000, 1000, 1000 }, 6500, 1.0f, 0 }, { { 1001, 1002, 1002, 1002 }, 1501, 1.0f, 1 },
    { { 1002, 1002, 1002, 1002 }, 1500, 1.0f, 0 }, { { 1026, 1024, 1024, 1024 }, 1501, 1.7f, 1 },
    { { 1024, 1024, 1024, 1024 }, 1500, 1.7f, 0 }, { { 1040, 1041, 1041, 1041 }, 1501, 1.0f, 1 },
    { { 1041, 1041, 1041, 1041 }, 1500, 1.0f, 0 }, { { 1003, 1004, 1004, 1004 }, 1501, 1.0f, 1 },
    { { 1004, 1004, 1004, 1004 }, 1500, 1.0f, 0 }, { { 1011, 1004, 1004, 1004 }, 1502, 1.0f, 1 },
    { { 1011, 1042, 1042, 1042 }, 1502, 1.0f, 1 }, { { 1003, 1042, 1042, 1042 }, 1501, 1.0f, 1 },
    { { 1042, 1042, 1042, 1042 }, 1500, 1.0f, 0 }, { { 1012, 1002, 1002, 1002 }, 1503, 1.5f, 1 },
    { { 1012, 1004, 1004, 1004 }, 1503, 1.5f, 1 }, { { 1012, 1042, 1042, 1042 }, 1503, 1.0f, 1 },
    { { 1012, 1024, 1024, 1024 }, 1503, 1.0f, 1 }, { { 1012, 1041, 1041, 1041 }, 1503, 1.0f, 1 },
    { { 1005, 1006, 1006, 1006 }, 1503, 1.0f, 1 }, { { 1007, 1008, 1008, 1008 }, 1000, 1.0f, 1 },
    { { 1007, 1008, 1008, 1008 }, 1000, 1.0f, 1 }, { { 1009, 1000, 1000, 1000 }, 1500, 1.0f, 1 },
    { { 1008, 1000, 1000, 1000 }, 1600, 1.0f, 0 }, { { 1015, 1000, 1000, 1000 }, 1900, 1.0f, 1 },
    { { 1008, 1008, 1008, 1008 }, 1000, 1.0f, 0 }, { { 1013, 1000, 1000, 1000 }, 1900, 1.4f, 1 },
    { { 1014, 1000, 1000, 1000 }, 2600, 1.0f, 1 }, { { 1032, 1000, 1000, 1000 }, 2605, 1.0f, 1 },
    { { 1016, 1000, 1000, 1000 }, 2600, 1.0f, 1 }, { { 1016, 1000, 1000, 1000 }, 2600, 1.0f, 1 },
    { { 1033, 1000, 1000, 1000 }, 2600, 1.0f, 1 }, { { 1017, 1000, 1000, 1000 }, 2600, 1.0f, 1 },
    { { 1018, 1000, 1000, 1000 }, 2600, 1.0f, 1 }, { { 1043, 1044, 1044, 1044 }, 2601, 1.0f, 1 },
    { { 1044, 1044, 1044, 1044 }, 2600, 1.0f, 1 }, { { 1045, 1046, 1046, 1046 }, 2601, 1.0f, 1 },
    { { 1046, 1046, 1046, 1046 }, 2600, 1.0f, 1 }, { { 1047, 1044, 1044, 1044 }, 2601, 1.0f, 1 },
    { { 1048, 1000, 1000, 1000 }, 2602, 1.0f, 1 }, { { 1029, 1000, 1000, 1000 }, 1010, 1.0f, 1 },
    { { 1030, 1000, 1000, 1000 }, 1010, 1.0f, 1 }, { { 1031, 1000, 1000, 1000 }, 1010, 1.0f, 1 },
    { { 1049, 1000, 1000, 1000 }, 1010, 1.0f, 1 }, { { 1050, 1000, 1000, 1000 }, 1010, 1.0f, 1 },
    { { 1027, 1027, 1027, 1027 }, 2000, 1.0f, 1 }, { { 1028, 1028, 1028, 1028 }, 2000, 1.0f, 1 },
    { { 1035, 1035, 1035, 1035 }, 2000, 1.0f, 1 }, { { 1036, 1035, 1035, 1035 }, 2001, 1.5f, 1 },
    { { 1037, 1035, 1035, 1035 }, 2001, 1.5f, 1 }, { { 1038, 1039, 1039, 1039 }, 2010, 1.0f, 1 },
    { { 1039, 1039, 1039, 1039 }, 2005, 1.0f, 1 }, { { 1012, 1039, 1039, 1039 }, 2006, 1.5f, 1 },
    { { 1040, 1041, 1041, 1041 }, 1501, 1.0f, 1 }, { { 1041, 1041, 1041, 1041 }, 1500, 1.0f, 0 },
    { { 1000, 1000, 1000, 1000 }, 1010, 1.0f, 1 }, { { 1001, 1000, 1000, 1000 }, 1020, 1.0f, 1 },
    { { 1002, 1000, 1000, 1000 }, 1020, 1.0f, 1 }, { { 1003, 1000, 1000, 1000 }, 1020, 1.0f, 1 },
    { { 1004, 1000, 1000, 1000 }, 1020, 1.0f, 1 }, { { 1005, 1000, 1000, 1000 }, 1030, 1.0f, 1 },
    { { 1000, 1000, 1000, 1000 }, 1010, 1.0f, 1 }, { { 1001, 1000, 1000, 1000 }, 1020, 1.0f, 1 },
    { { 1002, 1000, 1000, 1000 }, 1020, 1.0f, 1 }, { { 1003, 1000, 1000, 1000 }, 1020, 1.0f, 1 },
    { { 1004, 1000, 1000, 1000 }, 1020, 1.0f, 1 }, { { 1005, 1000, 1000, 1000 }, 1030, 1.0f, 1 },
    { { 1000, 1000, 1000, 1000 }, 1010, 1.0f, 1 }, { { 1001, 1000, 1000, 1000 }, 1020, 1.0f, 1 },
    { { 1002, 1000, 1000, 1000 }, 1020, 1.0f, 1 }, { { 1003, 1000, 1000, 1000 }, 1030, 1.0f, 1 },
    { { 1004, 1005, 1005, 1005 }, 1025, 0.55f, 1 }, { { 1005, 1005, 1005, 1005 }, 1025, 1.0f, 1 },
    { { 1006, 1007, 1007, 1007 }, 1025, 1.0f, 1 }, { { 1008, 1000, 1000, 1000 }, 1025, 1.0f, 1 },
    { { 1009, 1009, 1009, 1009 }, 1020, 1.0f, 1 },
};
static const AnimDesc flyer_anims[] = {   /* 0: perched (0x462940), 1 and 2: flying, gliding or flapping */
    { { 1000, 1000, 1000, 1000 }, 1000, 1.0f, 1 },
    { { 1002, 1002, 1002, 1002 }, 1000, 1.0f, 1 },
    { { 1001, 1001, 1001, 1001 }, 1000, 1.0f, 1 },
};

static void player_drop(World *w, float now);

/* the teleport 311 (0x450b40): her feet at pos, on the Way's height there when there is one, facing backwards along
 * it (+0x29f) when the way ahead runs against her facing, then dropped onto the floor (0x479910) unless mode 2 */
static void player_place(World *w, const float pos[3], int drop, float now)
{
    Player *p = &w->player;
    memcpy(p->pos, pos, sizeof p->pos);
    p->reverse = 0;
    float dir[3];
    if (way_query(&w->ways, p->pos, dir, 1, NULL, NULL) &&
        ((double)dir[1] * p->face[1] + (double)dir[0] * p->face[0]) + (double)dir[2] * p->face[2] < 0)
        p->reverse = 1;
    if (drop) player_drop(w, now);
}

/* After the init script, 0x44b6a0 -> 0x450cb0 then the reset 0x450c40 (docs/PLAYER_MOVE.md §4). Each runs her start
 * 0x4513c0, whose Way snap 0x451690 (two forward Way queries; every Way exists by then) writes her feet +0x240 and her
 * +0x414 from where she stands, and faces her along +0x414 (0x479b70):
 * - 0x450cb0: her feet = +0x408 (the .ins position), the start, the follow camera's start again from her +0x40 (minus
 *   her facing before that start: the one her creation's start left; cam_restart), the drop 0x479910;
 * - 0x450c40: the start again, from the feet the drop left (so her facing is the Way's there: Garden's x 0.568243444,
 *   not the 0.568242192 the .ins position gives), then her feet = +0x3fc (the .ins position), the snap alone, the
 *   drop. Both drops find the same floor */
static void instance_rows(const InsInstance *in, float rows[3][4]);
static void instance_rot(const InsInstance *in, float R[3][3]);
static void plat_reset(Contact *c);
static void reset_add(World *w, uint32_t slot);
static void player_save(World *w, const Obj *so, float now);
static void player_loss(World *w, int32_t kind);
static void player_axes(const float f0[3], float ax[9]);

/* her start 0x4513c0(1) before its turn (0x451457): her axes from the facing she has (0x453650) and the frame +0x2a8
 * from them (0x451419), set (+0x2cc) */
static void player_start_frame(Player *p)
{
    player_axes(p->face, p->ax);
    p->ax_own = 0;
    memcpy(p->frame, p->ax, sizeof p->frame);
    p->frame_set = 1;
}

/* 0x48b540 from her start 0x4513c0 (0x4515f8): tool 4's butterflies put about her +0xc again (25 rand()); --anim-log
 * FLUTR her, the stream's seed after it */
static void flutter_start(World *w, const float at[3])
{
    flutter_reset(&w->flutter, at);
    if (w->animlog) fprintf(w->animlog, "FLUTR %.9g %.9g %.9g seed=%u\n", at[0], at[1], at[2], crt_rand_seed());
}

static void player_begin(World *w)
{
    if (w->player_slot < 0 || w->player_started) return;
    const Obj *o = &w->obj[w->player_slot];
    const float *ins = w->ins.model[o->model].inst[o->inst].pos;
    /* +0x414: the ctor's minus her +0x40 axis (0x4507c5, normalised; her scale is 1 then), which a Way's snap
     * replaces; her facing from it (0x451457). In the original her start runs after the init script's messages, so
     * this also faces her after message 335 (the mini-games: no Way, she turns onto the ride's curve from here) */
    Mat34 im;
    instance_rows(&w->ins.model[o->model].inst[o->inst], im.m);
    float dir[3] = { -im.m[0][1], -im.m[1][1], -im.m[2][1] };
    /* 0x450f79's +0x40: minus her facing as the start at her creation left it (the start below sets +0x40 from
     * the facing it finds, before its snap: Level_02's (-1, 0, 0), not the Way's) */
    const float ax[3] = { -w->player.face[0], 0, -w->player.face[2] };
    memcpy(w->player.pos, ins, sizeof w->player.pos);   /* 0x450cb0 */
    player_way_snap(&w->ways, w->player.pos, dir);
    player_start_frame(&w->player);
    player_face(&w->player, dir);
    flutter_start(w, w->player.pos);
    cam_restart(&w->camera, ax);
    player_drop(w, 0);
    player_way_snap(&w->ways, w->player.pos, dir);   /* 0x450c40: the start from her feet */
    player_start_frame(&w->player);
    player_face(&w->player, dir);
    flutter_start(w, w->player.pos);
    w->player.reverse = 0;   /* 0x4514fe */
    /* 0x45146f: her controller's slot 6 (+0x7dc, 0x4359d0) drops what was posted before her start: the creation's
     * request 0 and the init's (MG_05's ride start 0x44), so the ride's first 0x4c (1009) wins in the frame that
     * closes page 0x20 */
    if (o->ctl) o->ctl->nreq = 0, o->ctl->hold = 0, o->ctl->cur = -1;
    plat_reset(&w->plat);   /* 0x451578: the start's reset of her contact +0x314 */
    memcpy(w->player.pos, ins, sizeof w->player.pos);   /* +0x3fc, the snap alone */
    player_way_snap(&w->ways, w->player.pos, dir);
    player_drop(w, 0);
    w->player_started = 1;
    w->lose_state = 0, w->lose_clock = 1.0f;   /* 0x44b760 from 0x44b6a0 */
}

/* 0x450cb0(0) from 0x44b760 when she starts again after a loss: her feet +0x240 = +0x408 (SaveAuto's, else the .ins
 * place), her start 0x4513c0 (the snap 0x451690 along +0x414, which it rewrites; the axes, the facing, her
 * controller's slot 6, the jumper's reset 0x44cb40, the contact's 0x4b6aa0, the start's fields, state 0); then, with
 * +0x420 set, SaveAuto's copy of the 2DCAMERA back into it, else 0x40e930 from her +0x40 as before the start; the
 * drop 0x479910 */
static void player_restart(World *w)
{
    Obj *o = &w->obj[w->player_slot];
    Player *p = &w->player;
    float dir[3];
    const float ax[3] = { -p->face[0], 0, -p->face[2] };
    if (w->save_on || w->save_set) {
        memcpy(p->pos, w->save_pos, sizeof p->pos);
        memcpy(dir, w->save_dir, sizeof dir);
    } else {
        Mat34 im;
        instance_rows(&w->ins.model[o->model].inst[o->inst], im.m);
        dir[0] = -im.m[0][1], dir[1] = -im.m[1][1], dir[2] = -im.m[2][1];
        memcpy(p->pos, w->ins.model[o->model].inst[o->inst].pos, sizeof p->pos);
    }
    player_way_snap(&w->ways, p->pos, dir);
    if (w->save_on || w->save_set) memcpy(w->save_dir, dir, sizeof dir);
    player_start_frame(p);
    player_face(p, dir);
    p->reverse = 0;
    if (o->ctl) o->ctl->nreq = 0, o->ctl->hold = 0, o->ctl->cur = -1;
    player_jump_reset(p);
    plat_reset(&w->plat);
    player_start(p);
    flutter_start(w, p->pos);
    if (w->save_on) *cam_follow(&w->camera) = w->save_cam;
    else cam_restart(&w->camera, ax);
    player_drop(w, 0);
}

static void obj_pose(World *w, const Obj *o, float now, int *anim, float *frame);
static int obj_clock(World *w, int32_t slot, float now);
static int obj_bit20(const World *w, int32_t slot);
/* the pickup classes' slot 3 is a stub (0x402ff0, ret 4): a call through it poses nothing */
static int slot3_stub(uint32_t type) { return type == 20 || type == 21 || (type >= 23 && type <= 26); }
static int obj_scale(const World *w, const Obj *o, float s[3]);
static void mat34_inverse_scaled(const Mat34 *a, const float sc[3], Mat34 *o);
static void obj_base(const World *w, const Obj *o, Mat34 *base);
static void obj_at(const World *w, const Obj *o, float p[3]);
static void obj_pose_at(World *w, const Obj *o, const Mat34 *base, float now, int *anim, float *frame);
static void npc_volumes(World *w, Obj *o, float now);
static void actor_volumes(World *w, const Obj *o, const float pt[3], float now);
static void traj_fresh(World *w, Obj *o, float now);

/* 0x4372c0 (mask 1, the first match), as the teleport 311 asks it of its target (0x4546b8): the first of the
 * model's marker nodes whose N+8 holds the mask, its points through the node's matrix; dir = the second minus the
 * first. 0 = no such marker */
static int obj_marker_dir(World *w, const Obj *o, float now, float dir[3])
{
    if (o->model < 0) return 0;
    const InsModel *md = &w->ins.model[o->model];
    for (uint32_t i = 0; i < md->nmarker; i++) {
        uint32_t nd = md->marker[i];
        const InsNode *n = &md->node[nd - 1];
        if (!(n->head1 & 1)) continue;
        if (n->npoints < 2 || !md->pt || n->first_pt + 2 > md->npt) return 0;
        int anim;
        float frame, q[2][3];
        if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);   /* slot 3 (1) (0x43732e) */
        obj_pose(w, o, now, &anim, &frame);
        const float (*m)[4] = w->pose[nd].m;
        for (int k = 0; k < 2; k++) {
            const float *v = md->pt[n->first_pt + k];
            for (int r = 0; r < 3; r++)
                q[k][r] = (float)(((double)v[2] * m[r][2] + (double)v[0] * m[r][0]) + (double)m[r][1] * v[1] + m[r][3]);
        }
        for (int r = 0; r < 3; r++) dir[r] = (float)((double)q[1][r] - q[0][r]);
        return 1;
    }
    return 0;
}

/* 0x4372c0(mask, out, idx): the idx-th marker node whose N+8 holds the mask, its pose asked again (slot 3 with 1),
 * its two points through the node's posed matrix in the x87's float steps: ((z m2 + x m0) + m1 y) + m3. 0 = none */
static int obj_marker_mask_pts(World *w, const Obj *o, float now, uint32_t mask, int32_t idx, float p0[3],
                               float p1[3])
{
    if (o->model < 0 || idx < 0) return 0;
    const InsModel *md = &w->ins.model[o->model];
    int32_t k = 0;
    for (uint32_t i = 0; i < md->nmarker; i++) {
        uint32_t nd = md->marker[i];
        const InsNode *n = &md->node[nd - 1];
        if ((n->head1 & mask) != mask) continue;
        if (k++ != idx) continue;
        if (n->npoints < 2 || !md->pt || n->first_pt + 2 > md->npt) return 0;
        int anim;
        float frame;
        if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);   /* slot 3 (1) (0x43732e) */
        obj_pose(w, o, now, &anim, &frame);
        const float (*m)[4] = w->pose[nd].m;
        float *q[2] = { p0, p1 };
        for (int c = 0; c < 2; c++) {
            const float *v = md->pt[n->first_pt + c];
            for (int r = 0; r < 3; r++) q[c][r] = ((v[2] * m[r][2] + v[0] * m[r][0]) + m[r][1] * v[1]) + m[r][3];
        }
        return 1;
    }
    return 0;
}

/* 0x4372c0(1, out, 0): the first marker node whose N+8 holds bit 1, its two points through the node's posed matrix
 * (the gas jet's source and way). 0 = none */
static int obj_marker1_pts(World *w, const Obj *o, float now, float p0[3], float p1[3])
{
    if (o->model < 0) return 0;
    const InsModel *md = &w->ins.model[o->model];
    for (uint32_t i = 0; i < md->nmarker; i++) {
        uint32_t nd = md->marker[i];
        const InsNode *n = &md->node[nd - 1];
        if (!(n->head1 & 1)) continue;
        if (n->npoints < 2 || !md->pt || n->first_pt + 2 > md->npt) return 0;
        int anim;
        float frame;
        if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);   /* slot 3 (1) (0x43732e) */
        obj_pose(w, o, now, &anim, &frame);
        const float (*m)[4] = w->pose[nd].m;
        float *q[2] = { p0, p1 };
        for (int k = 0; k < 2; k++) {
            const float *v = md->pt[n->first_pt + k];
            for (int r = 0; r < 3; r++)
                q[k][r] = (float)(((double)v[2] * m[r][2] + (double)v[0] * m[r][0]) + (double)m[r][1] * v[1] + m[r][3]);
        }
        return 1;
    }
    return 0;
}

/* 0x438bd0, the instance's share of the floor query (docs/PLAYER_MOVE.md §5.1): ref is the .col (or dynamic) entry
 * that named it. Tested once a query (the stamp +0x20), when attached, not faded out (+8 bit 0x40) and its pose's
 * phase bit (+0xfc, 0x443cd6) is in the ref's mask. Per press node: unless the node is out of reach (uniform scale
 * only: farther in xz than its radius times the scale, or its origin higher above p than that), p and p - (0, 1, 0)
 * go into the node's frame (the
 * inverse of its posed matrix); a polygon p is in front of, whose edges all see the ray on the same side
 * (dir . (a x b) > 0), with the ray not parallel to it (|dir . n| > 1e-5), is hit at t = -(n.lp + d) / (dir . n),
 * which must be below the best so far. The world's best starts the query, 0 when it found nothing: an instance is
 * only found above the world's floor */
static void inst_floor(World *w, Obj *o, const float p[3], uint32_t ref, float now, GelFloor *f)
{
    if (o->model < 0 || o->sector < 0 || o->fstamp == w->floor_gen || o->gone) return;
    const InsModel *md = &w->ins.model[o->model];
    if (!md->npress || !md->pt) return;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* slot 3 (the clock) when the pose is stale: a path moves it first */
    obj_pose(w, o, now, &anim, &frame);
    float ph = anim >= 0 && anim < 1000 && (uint32_t)anim < md->nanim && md->anim[anim].nframes ?
                   frame / (float)md->anim[anim].nframes : 0;
    uint32_t mask = (1u << lrintf((ph < 1 ? ph : 1) * 15.0f)) << 16;   /* 0x443cd6 */
    if (!(mask & ref & 0xffff0000u)) return;
    o->fstamp = w->floor_gen;
    float scl[3];
    int uniform = obj_scale(w, o, scl);
    float q[3] = { p[0], p[1] - 1.0f, p[2] };
    /* floats throughout, in 0x438bd0's order (the x87 at 24 bits) */
    for (uint32_t i = 0; i < md->npress; i++) {
        uint32_t nd = md->press[i];
        const InsNode *n = &md->node[nd - 1];
        if (n->head0 & 8) continue;   /* N+4 */
        const Mat34 *M = &w->pose[nd];
        const float (*m)[4] = M->m;
        if (uniform) {   /* 0x438d1f */
            float R = scl[0] * n->radius;
            float dx = p[0] - m[0][3], dz = p[2] - m[2][3];
            if (R * R < dz * dz + dx * dx) continue;
            float h = m[1][3] - p[1];
            if (h > 0 && h > R) continue;
        }
        Mat34 inv;
        mat34_inverse_scaled(M, scl, &inv);
        const float (*a)[4] = inv.m;
        float lp[3], d[3];
        for (int r = 0; r < 3; r++) lp[r] = ((a[r][1] * p[1] + a[r][2] * p[2]) + a[r][0] * p[0]) + a[r][3];
        for (int r = 0; r < 3; r++) d[r] = (((a[r][2] * q[2] + a[r][0] * q[0]) + a[r][1] * q[1]) + a[r][3]) - lp[r];
        for (uint32_t k = 0; k < n->npoly; k++) {
            const InsPoly *y = &n->poly[k];
            const float *pl = y->plane;
            if (!y->n) continue;
            if (((lp[2] * pl[2] + lp[1] * pl[1]) + lp[0] * pl[0]) + pl[3] < 0) continue;
            const float *v0 = md->pt[y->idx[y->n - 1]];
            float ax = v0[0] - lp[0], ay = v0[1] - lp[1], az = v0[2] - lp[2];
            uint32_t e = 0;
            for (; e < y->n; e++) {
                const float *v = md->pt[y->idx[e]];
                float bx = v[0] - lp[0], by = v[1] - lp[1], bz = v[2] - lp[2];
                float s = (bz * ay - by * az) * d[0] + (bx * az - bz * ax) * d[1];
                s = s + (by * ax - bx * ay) * d[2];
                if (!(s > 0)) break;
                ax = bx, ay = by, az = bz;
            }
            if (e != y->n) continue;
            float den = (d[0] * pl[0] + d[2] * pl[2]) + d[1] * pl[1];
            if (!(fabsf(den) > 1e-5f)) continue;   /* 0x4bbe98 */
            float num = ((lp[1] * pl[1] + lp[0] * pl[0]) + lp[2] * pl[2]) + pl[3];
            float t = -(num / den);
            if (!(t < f->dist)) continue;
            /* 0x4390b7: the plane in world space, the normal through the matrix, normalized, and a vertex */
            float wx = (pl[2] * m[0][2] + pl[1] * m[0][1]) + m[0][0] * pl[0];
            float wy = (pl[2] * m[1][2] + pl[1] * m[1][1]) + m[1][0] * pl[0];
            float wz = (m[2][0] * pl[0] + pl[2] * m[2][2]) + pl[1] * m[2][1];
            float len = sqrtf((wz * wz + wy * wy) + wx * wx);
            float nx = wx / len, ny = wy / len, nz = wz / len;
            float vx = ((v0[2] * m[0][2] + v0[1] * m[0][1]) + v0[0] * m[0][0]) + m[0][3];
            float vy = ((m[1][0] * v0[0] + m[1][2] * v0[2]) + m[1][1] * v0[1]) + m[1][3];
            float vz = ((v0[2] * m[2][2] + v0[1] * m[2][1]) + v0[0] * m[2][0]) + m[2][3];
            f->plane[0] = nx, f->plane[1] = ny, f->plane[2] = nz;
            f->plane[3] = -((vz * nz + vy * ny) + vx * nx);
            f->type = 3;
            f->dist = t;
            f->poly = (int32_t)i;
            f->inst = ref & 0xffff;
        }
    }
}

/* 0x402780 (from Game::Frame 0x4030cd, before the objects' update 0x4028b0): the dynamic list 0x4eb1d4 (count
 * 0x4ec214, at most 1023) the floor (0x4169e0) and wall (0x414e10) queries test after the .col refs of their cells.
 * The .vis entry at the player's feet + 71 (0x4bb270; App+0x9c's +0xc) through 0x4143c0, none without one; each of its
 * pairs' sectors once (stamp +4), its attached objects (+0x18 != -1) once (+0x20) with +8 bit 0x20, kind 1 (+8 & 0x1f)
 * and press or volume nodes (S+0x54, S+0x44). Bit 0x20 marks the objects that move; the port sets it (Obj.moves) for
 * the dream plant and its leaves, the wand's replacements while they grow and what the ported classes carry: the
 * objects 0x43fe40 poses and those the classes not ported carry are not on the port's list */
static void dyn_list(World *w)
{
    w->ndyn = 0;
    if (!w->obj || !w->have_vis || w->player_slot < 0) return;
    float p[3] = { w->player.pos[0], (float)((double)w->player.pos[1] + 71.0f), w->player.pos[2] };
    const VisEntry *e = vis_entry(&w->gel, &w->vis, p, NULL, NULL);
    if (!e) return;
    uint32_t ns = 0;
    for (uint32_t k = 0; k < e->npair; k++) {
        uint32_t sc = e->pair[2 * k], j = 0;
        if (sc >= w->nhead) continue;
        while (j < ns && w->sect[j] != sc) j++;
        if (j < ns) continue;
        w->sect[ns++] = sc;
        for (int32_t i = w->head[sc]; i != -1; i = w->obj[i].next) {
            const Obj *o = &w->obj[i];
            if (o->floor == -1 || !o->moves || o->model < 0) continue;
            const InsModel *md = &w->ins.model[o->model];
            if (!md->npress && !md->nvol) continue;
            w->dyn[w->ndyn++] = i;
            if (w->ndyn == 1023) return;
        }
    }
}

/* ---- the instances' paths: messages 10, 11, 12 and 17 of the base handler 0x43a7d0, the follower 0x43fe40 ---- */
#define TJ_ON 0x20000u      /* it runs */
#define TJ_PAUSED 0x40000u  /* message 12 stopped it, 17 runs it on */
#define TJ_REV 0x80000u     /* from the last point to the first */
#define TJ_LOOP 0x100000u   /* message 11: again and again */
#define TJ_PP 0x200000u     /* and there and back */

/* T+0x10 (0x43fcf0, at the load): the path's length, its segments' in order */
static float traj_len(const InsInstance *in)
{
    float tot = 0;
    for (uint32_t i = 0; i + 1 < in->ntraj; i++) {
        const float *a = in->traj[i], *b = in->traj[i + 1];
        float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        tot = sqrtf((dy * dy + dz * dz) + dx * dx) + tot;
    }
    return tot;
}

/* Messages 10 [obj, dir, time] (0x43fd60: once) and 11 [obj, dir, time, pp] (0x43fda0: looping, there and back when
 * pp is 1): dir 1 from the first point, else from the last; time in 1/100 s; the clock now; message 11 also sets T+0xc.
 * The handler then puts +0xc at that end and re-cells it there (0x413ab0(0)). 12 [obj] (0x43fdf0): a running path
 * pauses, T+0xc = the time it ran. 17 [obj] (0x43fe20): a paused path runs on from there. Only for an instance with a
 * trajectory. --anim-log: TRAJ t slot id flags */
static void traj_msg(World *w, Obj *o, const EkoMsg *m, float now)
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!in->traj || !in->ntraj) return;
    uint32_t f = o->tj_flags;
    if (m->id == 10 || m->id == 11) {
        if ((int)m->nargs < (m->id == 10 ? 3 : 4)) return;
        uint32_t rev = (int32_t)m->args[1] != 1;
        o->tj_dur = (float)((double)(int32_t)m->args[2] * 0.01f);   /* fild, fmul 0x4bb248 */
        if (m->id == 10)
            f = (f & ~(TJ_REV | TJ_LOOP | TJ_PP)) | (rev ? TJ_REV : 0) | TJ_ON;
        else
            f = (f & ~(TJ_REV | TJ_PP)) | (rev ? TJ_REV : 0) | ((int32_t)m->args[3] == 1 ? TJ_PP : 0) | TJ_ON | TJ_LOOP;
        o->tj_flags = f & ~TJ_PAUSED;
        o->tj_start = now;
        if (m->id == 11) o->tj_pause = now;
        if (!o->placed) instance_rows(in, o->rows), o->placed = 1;
        const float *e = in->traj[rev ? in->ntraj - 1 : 0];
        for (int r = 0; r < 3; r++) o->rows[r][3] = e[r];
        o->tj_own = 1;
        uint32_t slot = (uint32_t)(o - w->obj);
        if (o->sector >= 0) {
            obj_detach(w, slot);
            obj_attach(w, slot);
        }
    } else if (m->id == 12) {
        if (f & TJ_ON) f |= TJ_PAUSED;
        o->tj_flags = f & ~TJ_ON;
        o->tj_pause = (float)(now - o->tj_start);
    } else if (m->id == 17) {
        if (!(f & TJ_PAUSED)) return;
        o->tj_flags = f | TJ_ON;
        o->tj_start = (float)(now - o->tj_pause);
    }
    if (w->animlog)
        fprintf(w->animlog, "TRAJ %d %u %u flags=%x dur=%.9g start=%.9g\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), m->id, o->tj_flags, o->tj_dur, o->tj_start);
}

/* 0x43fe40, from the clock 0x4438a0 when it poses an instance with a trajectory: +8 |= 0x20 (on the dynamic list from
 * then on, Obj.moves), and while the path runs, the time since its start over its time: past it, not looping, the
 * path stops at its end (frac 1); else frac is that ratio's fraction (from its floor, 1 - it below 0) and the floor's
 * parity turns a there-and-back path round. +0xc is the point frac x the length along the path from its first point
 * (from its last when reversed): the segment's start plus its unit vector times what is left, the sums in the
 * original's order. A point past the sums' end leaves +0xc as it was. The facing of message 13 (0x4402a0, bits 22 and
 * 23) is not ported: no script sends it. --anim-log: TRAJF t slot frac pos (each pose of a running path) */
static void traj_step(World *w, Obj *o, float now)
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!in->traj || !in->ntraj) return;
    o->moves = 1;
    uint32_t f = o->tj_flags;
    if (!(f & TJ_ON)) return;
    float t = (float)(now - o->tj_start), frac;
    double ip = 0;
    if (!(f & TJ_LOOP) && !(t < o->tj_dur)) {
        o->tj_flags = f & ~TJ_ON;
        frac = 1.0f;
    } else {
        float q = t / o->tj_dur;
        ip = floor(q);
        frac = (float)(q - ip);
        if (q < 0 && frac > 0) frac = 1.0f - frac, ip += 1.0;
    }
    f = o->tj_flags;
    int fwd = !(f & TJ_REV);
    if ((f & TJ_PP) && ((int32_t)ip & 1)) fwd = !fwd;
    const float d = frac * traj_len(in);
    float rem = d, acc = 0;
    const int32_t n = (int32_t)in->ntraj;
    for (int32_t s = 0; s < n - 1; s++) {
        int32_t i = fwd ? s : n - 1 - s, j = fwd ? i + 1 : i - 1;
        const float *a = in->traj[i], *b = in->traj[j];
        float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
        float len = sqrtf((dz * dz + dy * dy) + dx * dx);
        acc = acc + len;
        if (d > acc) {
            rem = rem - len;
            continue;
        }
        float l = sqrtf((dy * dy + dz * dz) + dx * dx);
        if (l > 0) {
            float inv = 1.0f / l;
            dx = dx * inv, dy = dy * inv, dz = dz * inv;
        }
        if (!o->placed) instance_rows(in, o->rows), o->placed = 1;
        o->rows[0][3] = dx * rem + a[0];
        o->rows[1][3] = dy * rem + a[1];
        o->rows[2][3] = rem * dz + a[2];
        o->tj_own = 1;
        break;
    }
    if (w->animlog)
        fprintf(w->animlog, "TRAJF %d %u %.9g %.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj), frac,
                o->rows[0][3], o->rows[1][3], o->rows[2][3]);
}

/* The queries of the base class (the floor 0x438bd0, the walls, the ray 0x439210 at 0x43926b, the volumes) call slot 3
 * (1) when +0x64 is not this frame's, so the clock 0x4438a0 moves an instance along its path (0x43fe40) and relinks it
 * (step 172: the camera feed's ray poses Level_04's 261 so, after her tools) before they test it. Not for the classes
 * whose slot 3 is the stub 0x402ff0 (slot3_stub), unless it has a path */
static int obj_clock(World *w, int32_t slot, float now);
static void traj_fresh(World *w, Obj *o, float now)
{
    if (o->pgen != w->pose_gen && (w->ins.model[o->model].inst[o->inst].traj || !slot3_stub(o->type)))
        obj_clock(w, (int32_t)(o - w->obj), now);
}

/* 0x4169e0: the floor under p. The world's (0x416ad0), then each instance named by the .col refs of the cells it
 * walked, then the objects of the frame's dynamic list (0x402780, dyn_list). The height is p.y - dist */
static void floor_query(World *w, const float p[3], float now, GelFloor *f)
{
    gel_floor_world(&w->gel, p, -1, w->floor_stamp, ++w->floor_gen, f);
    if (f->type != 2) memcpy(f->plane, w->qplane, sizeof f->plane);   /* 0x416cf9 writes it only on a hit */
    for (uint32_t c = 0; c < f->ncell && w->obj; c++) {
        const GelCell *cl = &w->gel.cell[f->cells[c]];
        for (uint32_t k = 0; k < cl->nref; k++) {
            uint32_t slot = cl->ref[k] & 0xffff;
            if (slot < w->ins.nslots) inst_floor(w, &w->obj[slot], p, cl->ref[k], now, f);
        }
    }
    for (uint32_t k = 0; k < w->ndyn; k++)   /* every phase: the ref +4 | 0xffff0000 */
        inst_floor(w, &w->obj[w->dyn[k]], p, (uint32_t)w->dyn[k] | 0xffff0000u, now, f);
    f->height = p[1] - f->dist;
    memcpy(w->qplane, f->plane, sizeof w->qplane);
}

/* 0x4a9b80 (inst, prim): the ring of the last 16 contacts the walls' objects gave, each stamped with 0x4c613c, which
 * the sweep 0x4b7490 bumps at its start (0x4b74c1) */
static void contact_push(World *w, int32_t slot, int32_t prim)
{
    w->cring[w->chead].stamp = w->cstamp;
    w->cring[w->chead].slot = slot;
    w->cring[w->chead].prim = prim;
    w->chead = (w->chead + 1) & 15;
}
/* 0x4a9a90: the newest contact of this stamp, -1 = none; 0x4a9ae0: the next older one of an object not given yet,
 * until the stamp changes or the walk comes round; 0x4a9b70: the contact's press node index */
static int32_t contact_first(World *w)
{
    w->nseen = 0;
    w->cidx = w->cstart = (w->chead - 1) & 15;
    if (w->cring[w->cidx].stamp != w->cstamp) return -1;
    w->nseen = 1;
    return w->cseen[0] = w->cring[w->cidx].slot;
}
static int32_t contact_next(World *w)
{
    w->cidx = (w->cidx - 1) & 15;
    while (w->cring[w->cidx].stamp == w->cstamp && w->cidx != w->cstart) {
        uint32_t k = 0;
        while (k < w->nseen && w->cseen[k] != w->cring[w->cidx].slot) k++;
        if (k == w->nseen) {
            if (w->nseen < 16) w->cseen[w->nseen++] = w->cring[w->cidx].slot;
            return w->cring[w->cidx].slot;
        }
        w->cidx = (w->cidx - 1) & 15;
    }
    return -1;
}

/* the x87's C0 after a compare: below, or unordered */
static int x87_lt(float a, float b)
{
    return !(a >= b);
}

/* a press node's point in world space (its posed matrix m), then through the wall query's frame F when there is one:
 * 0x439950's uniform-scale copy (0x439bf8, 0x439c49) or its general one (0x43a2d2, 0x43a322), in their orders */
static void wall_point(const float (*m)[4], int uniform, const float *F, const float p[3], float out[3])
{
    float wx, wy, wz;
    if (uniform) {
        wx = ((p[2] * m[0][2] + m[0][1] * p[1]) + p[0] * m[0][0]) + m[0][3];
        wy = ((p[2] * m[1][2] + p[1] * m[1][1]) + m[1][0] * p[0]) + m[1][3];
        wz = ((p[2] * m[2][2] + m[2][0] * p[0]) + p[1] * m[2][1]) + m[2][3];
    } else {
        wx = ((m[0][0] * p[0] + p[2] * m[0][2]) + m[0][1] * p[1]) + m[0][3];
        wy = ((m[1][0] * p[0] + p[2] * m[1][2]) + p[1] * m[1][1]) + m[1][3];
        wz = ((p[2] * m[2][2] + p[1] * m[2][1]) + m[2][0] * p[0]) + m[2][3];
    }
    if (!F) {
        out[0] = wx, out[1] = wy, out[2] = wz;
    } else if (uniform) {
        out[0] = ((wx * F[0] + wz * F[6]) + wy * F[3]) + F[9];
        out[1] = ((wy * F[4] + wx * F[1]) + wz * F[7]) + F[10];
        out[2] = ((wy * F[5] + wx * F[2]) + wz * F[8]) + F[11];
    } else {
        out[0] = ((wx * F[0] + wz * F[6]) + wy * F[3]) + F[9];
        out[1] = ((wx * F[1] + wz * F[7]) + wy * F[4]) + F[10];
        out[2] = ((wx * F[2] + wz * F[8]) + wy * F[5]) + F[11];
    }
}

/* 0x439950 (base slot 0x30), an instance's share of the wall query (docs/PLAYER_MOVE.md §9.3). Skipped as the floor's
 * 0x438bd0 is (detached, tested in this query, faded out, no press nodes, the phase mask). Per press node: unless out
 * of reach (its origin, through the frame F when there is one, farther in xz than its radius times the scale plus r,
 * or more than that plus up above c, or plus down below), its polygons in world space (the posed matrix times the
 * points, then through F) with the plane n' = M n in world space, times 1 / scale (uniform) or normalized (0x43a4b7),
 * d = -n'.v0 (v0 the first vertex in world space). A polygon c is not more than 0.001 in front of counts as behind;
 * the others go to 0x43d010 (gel_cyl_poly). Any contact makes the hit type 3 (*type); a node with the head bit 8 gives
 * no push. A node whose every polygon is behind c (c inside it) is a hit of type 3 with no push. Returns 1 with mx /
 * mn the instance's largest pushes when a polygon pushed. In floats, in the order of the uniform (0x439a5c) and
 * general (0x43a139) copies (the x87 at 24 bits) */
static int inst_wall(World *w, Obj *o, const float c[3], float r, float up, float down, uint32_t ref, float now,
                     const float *F, float mx[3], float mn[3], int *type)
{
    if (o->model < 0 || o->sector < 0 || o->fstamp == w->floor_gen || o->gone) return 0;
    const InsModel *md = &w->ins.model[o->model];
    if (!md->npress || !md->pt) return 0;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* slot 3 (the clock) when the pose is stale: a path moves it first */
    obj_pose(w, o, now, &anim, &frame);
    float ph = anim >= 0 && anim < 1000 && (uint32_t)anim < md->nanim && md->anim[anim].nframes ?
                   frame / (float)md->anim[anim].nframes : 0;
    uint32_t mask = (1u << lrintf((ph < 1 ? ph : 1) * 15.0f)) << 16;   /* 0x443cd6 */
    if (!(mask & ref & 0xffff0000u)) return 0;
    o->fstamp = w->floor_gen;
    float sc[3];
    const int uniform = obj_scale(w, o, sc);
    float big = sc[0];   /* 0x43a0ca: the largest of the three in size */
    if (!uniform) {
        float a0 = fabsf(sc[0]), a1 = fabsf(sc[1]), a2 = fabsf(sc[2]), m = a1 > a2 ? a1 : a2;
        big = a0 > m ? a0 : m;
    }
    const float inv = 1.0f / sc[0];   /* 0x439a3c */
    int got = 0;
    for (uint32_t i = 0; i < md->npress; i++) {
        uint32_t nd = md->press[i];
        const InsNode *n = &md->node[nd - 1];
        const float (*m)[4] = w->pose[nd].m;
        float O[3] = { m[0][3], m[1][3], m[2][3] };
        if (F) {   /* 0x439ad4: the origin through the frame */
            const float x = O[0], y = O[1], z = O[2];
            O[0] = ((z * F[6] + y * F[3]) + x * F[0]) + F[9];
            O[1] = ((z * F[7] + y * F[4]) + x * F[1]) + F[10];
            O[2] = ((z * F[8] + y * F[5]) + x * F[2]) + F[11];
        }
        float dx = O[0] - c[0], dz = O[2] - c[2];
        float R = uniform ? n->radius * sc[0] : big * n->radius, Rr = R + r;
        if (x87_lt(Rr * Rr, dz * dz + dx * dx)) continue;
        float dy = O[1] - c[1];
        if (dy > 0) {
            if (dy > R + up) continue;
        } else if (x87_lt(R + down, -dy)) continue;
        uint32_t behind = 0;
        int pushed = 0;   /* [esp+0x60], 1 per node (0x439a78) */
        for (uint32_t k = 0; k < n->npoly; k++) {
            const InsPoly *y = &n->poly[k];
            if (!y->n || y->n > 32) continue;
            float v[32][3];
            for (uint32_t e = 0; e < y->n; e++) wall_point(m, uniform, F, md->pt[y->idx[e]], v[e]);
            const float *pn = y->plane, *p0 = md->pt[y->idx[0]];
            float pl[4];
            if (uniform) {   /* 0x439d7b */
                pl[0] = ((pn[0] * m[0][0] + pn[2] * m[0][2]) + m[0][1] * pn[1]) * inv;
                pl[1] = ((pn[2] * m[1][2] + pn[1] * m[1][1]) + pn[0] * m[1][0]) * inv;
                pl[2] = ((pn[2] * m[2][2] + pn[1] * m[2][1]) + pn[0] * m[2][0]) * inv;
            } else {   /* 0x43a452 */
                pl[0] = (m[0][0] * pn[0] + pn[2] * m[0][2]) + m[0][1] * pn[1];
                pl[1] = (pn[2] * m[1][2] + pn[1] * m[1][1]) + pn[0] * m[1][0];
                pl[2] = (pn[2] * m[2][2] + pn[1] * m[2][1]) + pn[0] * m[2][0];
                float len = sqrtf((pl[2] * pl[2] + pl[1] * pl[1]) + pl[0] * pl[0]);
                if (len > 0) {
                    float k1 = 1.0f / len;
                    for (int a = 0; a < 3; a++) pl[a] = k1 * pl[a];
                }
            }
            /* d from the first vertex in world space: the turned one's own without a frame, else the point again */
            float x0, y0, z0;
            if (!F) x0 = v[0][0], y0 = v[0][1], z0 = v[0][2];
            else if (uniform) {   /* 0x439e0d */
                x0 = ((m[0][1] * p0[1] + p0[0] * m[0][0]) + p0[2] * m[0][2]) + m[0][3];
                y0 = ((m[1][0] * p0[0] + p0[2] * m[1][2]) + p0[1] * m[1][1]) + m[1][3];
                z0 = ((p0[2] * m[2][2] + p0[1] * m[2][1]) + p0[0] * m[2][0]) + m[2][3];
            } else {   /* 0x43a50e */
                x0 = ((m[0][1] * p0[1] + p0[2] * m[0][2]) + m[0][0] * p0[0]) + m[0][3];
                y0 = ((p0[0] * m[1][0] + p0[2] * m[1][2]) + p0[1] * m[1][1]) + m[1][3];
                z0 = ((p0[2] * m[2][2] + p0[1] * m[2][1]) + p0[0] * m[2][0]) + m[2][3];
            }
            float dist;
            if (uniform) {
                pl[3] = -((x0 * pl[0] + z0 * pl[2]) + y0 * pl[1]);
                dist = ((pl[0] * c[0] + pl[2] * c[2]) + pl[1] * c[1]) + pl[3];
            } else {
                pl[3] = -((z0 * pl[2] + y0 * pl[1]) + x0 * pl[0]);
                dist = ((pl[1] * c[1] + pl[0] * c[0]) + pl[2] * c[2]) + pl[3];
            }
            if (!(dist > 0.001f)) {   /* 0x4bbe94 */
                behind++;
                continue;
            }
            float a1[3], a2[3];
            if (!gel_cyl_poly((const float (*)[3])v, y->n, pl, c, r, up, down, 1, a1, a2)) continue;
            if (!pushed) {   /* 0x439f0d: the node's first touching polygon is a contact */
                pushed = 1;
                contact_push(w, (int32_t)(ref & 0xffff), (int32_t)i);
            }
            *type = 3;
            w->wall_inst = (int32_t)(ref & 0xffff);   /* 0x4ec204 */
            o->touched = 1;
            if (n->head0 & 8) continue;   /* N+4 bit 8: a contact without a push */
            if (!got) {
                got = 1;
                memcpy(mx, a1, sizeof a1);
                memcpy(mn, a2, sizeof a2);
            } else
                for (int a = 0; a < 3; a++) {
                    if (a1[a] > mx[a]) mx[a] = a1[a];
                    if (x87_lt(a2[a], mn[a])) mn[a] = a2[a];
                }
        }
        if (n->npoly && behind == n->npoly) {   /* 0x43a05e: c inside the node */
            contact_push(w, (int32_t)(ref & 0xffff), (int32_t)i);
            *type = 3;
            w->wall_inst = (int32_t)(ref & 0xffff);
        }
    }
    return got;
}

/* 0x414e10 (c, r, up, down, 0, frame): the body against the walls. The cells its band touches (0x417700, flooding
 * from c's cell), each of their .gel polygons once (the stamp +4) through 0x4179c0, then the objects their .col refs
 * name through their slot 0x30 (inst_wall); the dynamic list 0x4eb1d4 is not modelled (as for the floor). The push
 * is the largest positive plus the most negative of every contact, per axis. Returns the hit type 0x4ec1f0: 0 none,
 * 2 a .gel polygon, 3 an object (the last to touch wins). The frame F (12 floats, the sweep's, or NULL): each .gel
 * polygon's vertices go through it (0x414f2f, in place in the vertex array and put back after; the plane stays) and
 * the objects take it on (inst_wall); the push comes back in the frame's space */
static int wall_test(World *w, const float c[3], float r, float up, float down, float now, const float *F,
                     float push[3])
{
    push[0] = push[1] = push[2] = 0;
    if (!w->cell_stamp) return 0;
    uint32_t gen = ++w->floor_gen;
    uint32_t nc = gel_walk_cyl(&w->gel, c, r, up, down, -1, w->cell_stamp, gen, w->wall_cell);
    float mx[3] = { 0, 0, 0 }, mn[3] = { 0, 0, 0 };
    int type = 0;
    for (uint32_t k = 0; k < nc; k++) {
        const GelCell *cl = &w->gel.cell[w->wall_cell[k]];
        for (uint32_t j = 0; j < cl->np; j++) {
            uint32_t pi = cl->poly[j];
            const GelPoly *q = &w->gel.poly[pi];
            if (pi >= w->gel.npoly || w->floor_stamp[pi] == gen) continue;
            w->floor_stamp[pi] = gen;
            if (!q->n || q->n > 32) continue;
            float v[32][3], a1[3], a2[3];
            for (uint32_t e = 0; e < q->n; e++) {
                const float *p = &w->gel.vert[3 * q->idx[e]];
                if (F) gel_frame_point(F, p, v[e]);
                else memcpy(v[e], p, sizeof v[e]);
            }
            if (!gel_cyl_poly((const float (*)[3])v, q->n, q->plane, c, r, up, down, 0, a1, a2)) continue;
            type = 2;
            for (int a = 0; a < 3; a++) {
                if (a1[a] > mx[a]) mx[a] = a1[a];
                if (x87_lt(a2[a], mn[a])) mn[a] = a2[a];
            }
        }
    }
    for (uint32_t k = 0; k < nc && w->obj; k++) {
        const GelCell *cl = &w->gel.cell[w->wall_cell[k]];
        for (uint32_t j = 0; j < cl->nref; j++) {
            uint32_t slot = cl->ref[j] & 0xffff;
            float a1[3], a2[3];
            if (slot >= w->ins.nslots ||
                !inst_wall(w, &w->obj[slot], c, r, up, down, cl->ref[j], now, F, a1, a2, &type))
                continue;
            for (int a = 0; a < 3; a++) {
                if (a1[a] > mx[a]) mx[a] = a1[a];
                if (x87_lt(a2[a], mn[a])) mn[a] = a2[a];
            }
        }
    }
    for (uint32_t k = 0; k < w->ndyn && w->obj; k++) {   /* the dynamic list, every phase */
        float a1[3], a2[3];
        if (!inst_wall(w, &w->obj[w->dyn[k]], c, r, up, down, (uint32_t)w->dyn[k] | 0xffff0000u, now, F, a1, a2,
                       &type))
            continue;
        for (int a = 0; a < 3; a++) {
            if (a1[a] > mx[a]) mx[a] = a1[a];
            if (x87_lt(a2[a], mn[a])) mn[a] = a2[a];
        }
    }
    for (int a = 0; a < 3; a++) push[a] = mx[a] + mn[a];   /* 0x415327 */
    return type;
}

/* the object's scale +0x58..+0x60: the instance's, or for an object a class placed, its matrix's column lengths
 * (equal when within 1e-5). Returns whether it is uniform, as 0x4a9e60 and the queries' reach tests ask */
static int obj_scale(const World *w, const Obj *o, float s[3])
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!o->placed) {
        memcpy(s, in->scale, 3 * sizeof(float));
        return s[0] == s[1] && s[0] == s[2];
    }
    double l[3];
    for (int c = 0; c < 3; c++)
        l[c] = sqrt((double)o->rows[0][c] * o->rows[0][c] + (double)o->rows[1][c] * o->rows[1][c] +
                    (double)o->rows[2][c] * o->rows[2][c]);
    for (int c = 0; c < 3; c++) s[c] = (float)l[c];
    if (fabs(l[1] - l[0]) <= 1e-5 * l[0] && fabs(l[2] - l[0]) <= 1e-5 * l[0]) s[1] = s[2] = s[0];
    return s[0] == s[1] && s[0] == s[2];
}

static void mat34_inverse_x87(const Mat34 *a, Mat34 *o);
/* 0x4a9e60(M, sx, sy, sz, out) at the game's 24-bit x87: for a uniform scale the transpose times 1 / s^2, else the
 * general inverse (mat34_inverse_x87); then the translation from the inverse's entries */
static void mat34_inverse_scaled(const Mat34 *a, const float sc[3], Mat34 *o)
{
    if (!(sc[0] == sc[2] && sc[0] == sc[1])) {
        mat34_inverse_x87(a, o);
        return;
    }
    const float (*m)[4] = a->m;
    float k = 1.0f / (sc[0] * sc[0]);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) o->m[r][c] = k * m[c][r];
    const float (*v)[4] = o->m;
    const float T9 = m[0][3], T10 = m[1][3], T11 = m[2][3];
    o->m[1][3] = -((v[1][2] * T11 + T10 * v[1][1]) + v[1][0] * T9);
    o->m[2][3] = -((T9 * v[2][0] + T10 * v[2][1]) + T11 * v[2][2]);
    o->m[0][3] = -((T9 * v[0][0] + T10 * v[0][1]) + T11 * v[0][2]);
}

/* 0x439210 (base slot 0x24), an instance's share of the ray a -> b (docs/RAY.md §3). Skipped as the floor's 0x438bd0
 * is (detached, tested in this query, faded out, no press nodes, the phase mask). Per press node but those with the
 * head bit 8: with a uniform scale, out of reach when the ray's line misses the sphere of radius x scale about the
 * node's origin or meets it only before a or past b; then a and b go into the node's frame (0x4a9e60). A polygon a is
 * in front of (>= 0) and b not (<= 0), whose edges all see b - a on the same side ((v[e] - a) x (v[e+1] - a) . (b -
 * a) > 0, from vertex 0 round), is hit at -(n.a + d) / (n.(b - a)); it wins over a hit of the world or of another
 * instance only nearer. A node with a behind every polygon holds a: a hit at 0, polygon 0 */
static void inst_ray(World *w, Obj *o, const float A[3], const float B[3], uint32_t ref, float now, GelRay *r)
{
    if (o->model < 0 || o->sector < 0 || o->fstamp == w->floor_gen || o->gone) return;
    const InsModel *md = &w->ins.model[o->model];
    if (!md->npress || !md->pt) return;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* slot 3 (the clock) when the pose is stale: a path moves it first */
    obj_pose(w, o, now, &anim, &frame);
    float ph = anim >= 0 && anim < 1000 && (uint32_t)anim < md->nanim && md->anim[anim].nframes ?
                   frame / (float)md->anim[anim].nframes : 0;
    uint32_t mask = (1u << lrintf((ph < 1 ? ph : 1) * 15.0f)) << 16;   /* 0x443cd6 */
    if (!(mask & ref & 0xffff0000u)) return;
    o->fstamp = w->floor_gen;
    float scl[3];
    int uniform = obj_scale(w, o, scl);
    const float sc = scl[0];
    for (uint32_t i = 0; i < md->npress; i++) {
        uint32_t nd = md->press[i];
        const InsNode *n = &md->node[nd - 1];
        if (n->head0 & 8) continue;   /* N+4 */
        const Mat34 *M = &w->pose[nd];
        const float (*m)[4] = M->m;
        if (uniform) {   /* 0x43934f: the ray's line against the node's sphere; floats (the x87 at 24 bits) */
            float cx = m[0][3] - A[0], cy = m[1][3] - A[1], cz = m[2][3] - A[2];
            float dx = B[0] - A[0], dy = B[1] - A[1], dz = B[2] - A[2];
            float R = sc * n->radius;
            float qa = (dz * dz + dy * dy) + dx * dx;
            float qb = ((dy * cy + dz * cz) + dx * cx) * -2.0f;
            float disc = qb * qb - ((((cz * cz + cy * cy) + cx * cx) - R * R) * qa) * 4.0f;
            if (disc < 0) continue;
            float sq = sqrtf(disc), h = 0.5f / qa;
            float t0 = (-qb - sq) * h, t1 = (sq - qb) * h;
            if (t0 > t1) {
                float x = t0;
                t0 = t1, t1 = x;
            }
            if (t1 < 0 || t0 > 1) continue;
        }
        Mat34 inv;
        mat34_inverse_scaled(M, scl, &inv);
        const float (*a)[4] = inv.m;
        float l0[3], l1[3];
        for (int k = 0; k < 3; k++) {
            l0[k] = ((a[k][2] * A[2] + a[k][0] * A[0]) + a[k][1] * A[1]) + a[k][3];
            l1[k] = ((a[k][0] * B[0] + a[k][2] * B[2]) + a[k][1] * B[1]) + a[k][3];
        }
        uint32_t behind = 0;
        for (uint32_t k = 0; k < n->npoly; k++) {
            const InsPoly *y = &n->poly[k];
            const float *pl = y->plane;
            if (((l0[0] * pl[0] + l0[2] * pl[2]) + l0[1] * pl[1]) + pl[3] < 0) {
                behind++;
                continue;
            }
            if (((l1[0] * pl[0] + l1[2] * pl[2]) + l1[1] * pl[1]) + pl[3] > 0) continue;
            if (!y->n) continue;
            const float *p0 = md->pt[y->idx[0]];
            uint32_t e = 0;
            for (; e < y->n; e++) {
                const float *p1 = md->pt[y->idx[e + 1 < y->n ? e + 1 : 0]];
                float ux = p0[0] - l0[0], uy = p0[1] - l0[1], uz = p0[2] - l0[2];
                float vx = p1[0] - l0[0], vy = p1[1] - l0[1], vz = p1[2] - l0[2];
                float cx = vz * uy - vy * uz, cy = vx * uz - vz * ux, cz = vy * ux - vx * uy;
                float s = -((cz * l0[2] + cy * l0[1]) + cx * l0[0]);
                s = ((s + cz * l1[2]) + cy * l1[1]) + cx * l1[0];
                if (!(s > 0)) break;
                p0 = p1;
            }
            if (e != y->n) continue;
            float num = ((l0[0] * pl[0] + l0[2] * pl[2]) + l0[1] * pl[1]) + pl[3];
            float den = ((l1[2] - l0[2]) * pl[2] + (l1[1] - l0[1]) * pl[1]) + (l1[0] - l0[0]) * pl[0];
            float t = -(num / den);
            int none = r->type == 0 || r->type == 1;
            if (!none && !(t < r->frac)) continue;
            const float *v0 = md->pt[y->idx[0]];   /* the plane in world space: the normal through M, a vertex */
            /* 0x4397a8, in the original's order */
            float wx = (pl[2] * m[0][2] + pl[1] * m[0][1]) + m[0][0] * pl[0];
            float wy = (m[1][0] * pl[0] + pl[2] * m[1][2]) + pl[1] * m[1][1];
            float wz = (pl[2] * m[2][2] + pl[1] * m[2][1]) + m[2][0] * pl[0];
            float len = sqrtf((wz * wz + wy * wy) + wx * wx);
            float nx = wx / len, ny = wy / len, nz = wz / len;
            float vx = ((m[0][2] * v0[2] + m[0][1] * v0[1]) + v0[0] * m[0][0]) + m[0][3];
            float vy = ((m[1][2] * v0[2] + m[1][1] * v0[1]) + v0[0] * m[1][0]) + m[1][3];
            float vz = ((m[2][0] * v0[0] + v0[2] * m[2][2]) + v0[1] * m[2][1]) + m[2][3];
            r->plane[0] = nx, r->plane[1] = ny, r->plane[2] = nz;
            r->plane[3] = -((vz * nz + vy * ny) + vx * nx);
            r->type = 3;
            r->frac = t;
            r->poly = (int32_t)k;
            r->node = (int32_t)i;
            r->inst = ref & 0xffff;
        }
        if (n->npoly && behind == n->npoly) {   /* 0x4398d4: a inside the node; the plane 0x4ec1e0 is not written */
            r->type = 3;
            r->frac = 0;
            r->poly = 0;
            r->node = (int32_t)i;
            r->inst = ref & 0xffff;
        }
    }
}

/* 0x416410(a, b, -1): the ray from a to b. The world's (0x4164f0, gel_ray_world), then each instance named by the
 * .col refs of the cells it walked (slot 0x24, inst_ray), then the objects of the frame's dynamic list (dyn_list).
 * The result is in r as the original leaves its globals: the type 0x4ec1f0 and the fraction 0x4ec1f4 along a -> b */
static void ray_test(World *w, const float A[3], const float B[3], float now, GelRay *r)
{
    if (!w->floor_stamp) {
        memset(r, 0, sizeof *r);
        return;
    }
    gel_ray_world(&w->gel, A, B, -1, w->floor_stamp, ++w->floor_gen, r);
    if (r->type != 2) memcpy(r->plane, w->qplane, sizeof r->plane);   /* 0x41695c writes it only on a hit */
    ++w->floor_gen;   /* 0x416441: the instances' stamp 0x4eb190 */
    for (uint32_t c = 0; c < r->ncell && w->obj; c++) {
        const GelCell *cl = &w->gel.cell[r->cells[c]];
        for (uint32_t k = 0; k < cl->nref; k++) {
            uint32_t slot = cl->ref[k] & 0xffff;
            if (slot < w->ins.nslots) inst_ray(w, &w->obj[slot], A, B, cl->ref[k], now, r);
        }
    }
    for (uint32_t k = 0; k < w->ndyn && w->obj; k++)   /* every phase: the ref +4 | 0xffff0000 */
        inst_ray(w, &w->obj[w->dyn[k]], A, B, (uint32_t)w->dyn[k] | 0xffff0000u, now, r);
    memcpy(w->qplane, r->plane, sizeof w->qplane);
}

/* Her body (docs/PLAYER_MOVE.md §3, §8): +0x184 = 43 (column 0 of 0x4d11d4), the height the drop and the ground test
 * probe from; the sweep's centre is half her height above her feet, 0x478f20 = +0x190 (170) x +0x60 (1) / 2 */
#define PLAYER_PROBE 43.0f
#define PLAYER_HALF  85.0f
#define SWEEP_STEP   20.0f   /* the sweep's substep length (its 7th argument) */
#define SWEEP_SNAP   32.0f
#define PLAYER_RADIUS 50.0f  /* +0x188, the sweep's 4th argument */   /* how far below her feet the floor may fall away and she still follows it (6th) */

/* 0x479910: her feet raised by +0x184 (43) and put down by the floor query's dist from there; with no floor at all
 * (dist 0) she stays 43 higher. Then she is on the ground, the jumper too (0x44cb40). Her start and the teleport 311
 * end with it */
static void player_drop(World *w, float now)
{
    Player *p = &w->player;
    if (!w->floor_stamp) return;
    p->pos[1] = (float)((double)PLAYER_PROBE + p->pos[1]);
    GelFloor f;
    floor_query(w, p->pos, now, &f);
    p->pos[1] = (float)((double)p->pos[1] - f.dist);
    p->floor_y = p->pos[1];
    p->on_ground = 1;
    if (f.type != 1) memcpy(p->ground, f.plane, sizeof p->ground);
    player_jump_reset(p);
}

/* 0x4b7767..0x4b79aa: the walls' push (in the frame's space) back to world space through the inverse of the frame's
 * 3 x 3 by cofactors over the determinant (0 for a zero determinant), in its order */
static void sweep_unturn(const float F[12], const float p[3], float out[3])
{
    const float a = F[8] * F[4], b = F[5] * F[7], c = F[8] * F[3], d = F[5] * F[6];
    float det = ((((F[0] * a - F[0] * b) - F[1] * c) + (F[2] * F[7]) * F[3]) + F[1] * d) - (F[2] * F[4]) * F[6];
    if (det != 0) det = 1.0f / det;
    const float I0 = (a - b) * det, I1 = (F[2] * F[7] - F[8] * F[1]) * det, I2 = (F[1] * F[5] - F[2] * F[4]) * det;
    const float I3 = (d - c) * det, I4 = (F[0] * F[8] - F[2] * F[6]) * det, I5 = (F[3] * F[2] - F[0] * F[5]) * det;
    const float I6 = (F[3] * F[7] - F[4] * F[6]) * det, I7 = (F[6] * F[1] - F[0] * F[7]) * det;
    const float I8 = (F[4] * F[0] - F[3] * F[1]) * det;
    out[0] = (I6 * p[2] + I3 * p[1]) + I0 * p[0];
    out[1] = (I7 * p[2] + I4 * p[1]) + I1 * p[0];
    out[2] = (I8 * p[2] + I5 * p[1]) + I2 * p[0];
}

/* The sweep 0x4b7490 (feet, start, target, radius, height, 32, 20, +0x184, frame) with its centre S half her height
 * above her feet. Its mode: rising (3) or falling (2) when the target is more than 0.1 above or below the start, else
 * level (1) when the start stood within 1 of the floor, or 0. It moves S to the target in substeps of at most 20, and
 * after each one asks the floor under S (0x4169e0; no floor = S's own height): falling, her feet are not let below it;
 * level, they follow it down by less than 32. Before that, the walls (0x414e10, wall_test): the body of radius 50
 * from her feet + the step-up (2, or 34 = 32 + 2 when she starts within 1 of the floor) to her head is pushed out by
 * 0.9 of the push in xz, again while the push is longer than 5 (25 = 0x4bead8 squared), at most 5 times a substep.
 * The walls see the level in her frame: a copy of +0x2a8 (0x479202) turned about the vertical through her feet
 * (0x4b76c1), and the push comes back through its inverse (sweep_unturn); y moves by the push's y times the length of
 * the frame's (F1, F7), 0 upright. Not ported: the head check (two rays 0x416410 up to 11 above her head) */
static void player_sweep(World *w, float now, const float start[3], const float target[3], float out[3])
{
    /* in floats, in 0x4b7490's order (the x87 at 24 bits) */
    const float hh = PLAYER_HALF;   /* the height 170 x 0.5 */
    const float *fr = w->player.frame;   /* 0x479202: her frame +0x2a8's rows 1, 2, 0 as the turned x, y, z */
    float F[12] = { fr[3], fr[6], fr[0], fr[4], fr[7], fr[1], fr[5], fr[8], fr[2], 0, 0, 0 };
    w->cstamp++;   /* 0x4b74c1: the contacts of this sweep */
    float S[3] = { start[0], hh + start[1], start[2] };
    float ty = hh + target[1];
    int mode = 0;
    float rise = target[1] - start[1];
    if (rise > 0.1f) mode = 3;
    else if (rise < -0.1f) mode = 2;
    float D[3] = { target[0] - S[0], ty - S[1], target[2] - S[2] };
    float len = sqrtf((D[2] * D[2] + D[1] * D[1]) + D[0] * D[0]) / SWEEP_STEP;
    float nsub = floorf(len) + 1.0f;
    int count = (int)(nsub + 0.5f);   /* _ftol */
    float inv = 1.0f / nsub;
    for (int i = 0; i < 3; i++) D[i] = inv * D[i];
    memcpy(out, start, 3 * sizeof(float));
    GelFloor f;
    floor_query(w, S, now, &f);
    float stepup = 2.0f;   /* [esp+0x90]: 2, or the 6th argument + 2 on the ground (0x4b760d) */
    if ((S[1] - hh) - 1.0f < S[1] - f.dist) {
        stepup = SWEEP_SNAP + 2.0f;
        if (mode == 0) mode = 1;
    }
    for (int k = 0; k < count; k++) {
        const float S0[3] = { S[0], S[1], S[2] };   /* 0x4b7660 */
        for (int i = 0; i < 3; i++) S[i] = D[i] + S[i];
        float band = (S[1] - hh) + stepup, head = (S[1] - hh) + 2 * hh;
        for (int pass = 1;; pass++) {   /* 0x4b76bc */
            float fp[3], push[3];
            {   /* 0x4b76c1: the frame turns about the vertical through her feet */
                const float fy = S[1] - hh;
                F[9] = ((S[0] - S[0] * F[0]) - fy * F[3]) - S[2] * F[6];
                F[10] = ((fy - S[0] * F[1]) - fy * F[4]) - S[2] * F[7];
                F[11] = ((S[2] - S[0] * F[2]) - fy * F[5]) - S[2] * F[8];
            }
            float up = head - S[1], down = S[1] - band;
            if (!wall_test(w, S, PLAYER_RADIUS, up, down, now, F, fp)) break;
            sweep_unturn(F, fp, push);
            if (w->animlog)   /* as tools/movecmp.py logs the original's: S before the push, the push in world space */
                fprintf(w->animlog, "WALL %d S=%.3f,%.3f,%.3f up=%g down=%g push=%.4f,%.4f,%.4f inst=%d\n",
                        (int)frame_t(w, now), S[0], S[1], S[2], up, down, push[0], push[1], push[2], w->wall_inst);
            S[0] = push[0] * 0.9f + S[0];   /* 0x4b79b0, 0x4bbd40 */
            S[1] = (sqrtf(F[7] * F[7] + F[1] * F[1]) * push[1]) * 0.9f + S[1];   /* y through a tilted frame */
            S[2] = push[2] * 0.9f + S[2];
            if (pass >= 5 || !(push[2] * push[2] + push[0] * push[0] > 25.0f)) break;
        }
        floor_query(w, S, now, &f);
        float fy = f.type == 1 ? S[1] : S[1] - f.dist;
        float feet = S[1] - hh;
        if (mode == 2) {
            if (feet < fy) S[1] = fy + hh;
        } else if (mode == 1) {
            if (feet - fy < SWEEP_SNAP && feet > fy) S[1] = fy + hh;
        }
        /* 0x4b7adf, the head check, upright only: the ray from the substep's start to 11 above her head. A hit past its
         * start puts her head 11 below it; one at the start (S inside an object: a collision box about a whole place, as
         * Level_03's 1454 about the last butterfly) is cast again from 0.1 above the floor, her head at that hit. Never
         * below the floor */
        if (F[4] > 0.99f && hh + D[1] > 0) {
            const float k11 = hh + 11.0f;   /* 0x4bf0b0 */
            float B[3] = { S[0], k11 + S[1], S[2] };
            GelRay ray;
            ray_test(w, S0, B, now, &ray);
            int hit = ray.type == 2 || ray.type == 3;
            if (hit && ray.frac > 0.001f)   /* 0x4bbe94 */
                S[1] = ((B[1] - S0[1]) * ray.frac + S0[1]) - k11;
            else if (hit) {
                const float A[3] = { B[0], fy + 0.1f, B[2] };   /* 0x4bb240 */
                ray_test(w, A, B, now, &ray);
                hit = ray.type == 2 || ray.type == 3;
                if (hit) S[1] = ((B[1] - A[1]) * ray.frac + A[1]) - hh;
            }
            if (hit && S[1] - hh < fy) S[1] = fy + hh;   /* 0x4b7c43 */
        }
        out[0] = S[0], out[1] = S[1] - hh, out[2] = S[2];
    }
}

static void player_hurt(World *w, int kind, int32_t obj);
static void wade_take(World *w, uint32_t slot);
/* 0x479324..0x47945c, her physics after the sweep: its contacts, the newest first and one per object. The first whose
 * press node has bit 8 (N+4) ends the walk: an object of class word 5 | 0x60 (type 325, 0x466a60) is taken through
 * 0x466b20 (wade_take), any other hurts her with kind 2 (hit {obj, ..., 1.0, 2, slot}) unless the lock +0x2f8 runs */
static void player_contacts(World *w)
{
    Player *p = &w->player;
    for (int32_t slot = contact_first(w); slot != -1; slot = contact_next(w)) {
        if ((uint32_t)slot >= w->ins.nslots) continue;
        const Obj *o = &w->obj[slot];
        if (o->model < 0) continue;
        const InsModel *md = &w->ins.model[o->model];
        int32_t prim = w->cring[w->cidx].prim;
        if (prim < 0 || (uint32_t)prim >= md->npress || !(md->node[md->press[prim] - 1].head0 & 8)) continue;
        if (o->type == 325) wade_take(w, (uint32_t)slot);
        else if (!(p->hurt_lock > 0))
            player_hurt(w, 2, slot);
        break;
    }
}

/* Her physics 0x478f50: the sweep from her feet to feet + step, then the ground test 0x4b7210 (-1, feet + 43 n, 43,
 * n), n being her contact's normal (0x4b6d40, plat_normal), or (0, 1, 0) once in the air (0x4b6aa0). It casts the ray
 * 0x416410 from 43 along n down to 2.2 past her feet; a floor there puts her feet on it and she is on the ground
 * (+0x26c), else she is in the air. Then 0x4798a0 keeps the floor's normal for the slide (player_slope). Without a
 * floor in reach it asks the floor under the ray's start: within 43.2 she is still on the ground, flat (no floor at
 * all counts, at the ray's start). +0x264 is the floor's height, +0x268 her feet above it. All in floats, in the
 * original's order (the x87 at 24 bits) */
/* 0x4a9e60's general path (its scales unequal: 0x4b6ef0 passes 1, 2, 3) at the game's 24-bit x87, so in floats: the
 * inverse by cofactors, the six products of the last two columns first, the reciprocal of the determinant (0 for a
 * zero determinant), then the translation from the inverse's entries. */
static void mat34_inverse_x87(const Mat34 *a, Mat34 *o)
{
    const float (*m)[4] = a->m;
    /* the original's column order: M0..M2 the x column, M3..M5 y, M6..M8 z, then the translation */
    const float M0 = m[0][0], M1 = m[1][0], M2 = m[2][0], M3 = m[0][1], M4 = m[1][1], M5 = m[2][1];
    const float M6 = m[0][2], M7 = m[1][2], M8 = m[2][2], T9 = m[0][3], T10 = m[1][3], T11 = m[2][3];
    float f8 = M8 * M4, fc = M7 * M5, f14 = M8 * M3, f18 = M7 * M3, f10 = M6 * M5, f1c = M6 * M4;
    float det = ((((f8 * M0 - fc * M0) - f14 * M1) + f10 * M1) + f18 * M2) - f1c * M2;
    float r = det == 0 ? det : 1.0f / det;
    float v[12];
    v[0] = (f8 - fc) * r, v[1] = (M7 * M2 - M8 * M1) * r, v[2] = (M5 * M1 - M4 * M2) * r;
    v[3] = (f10 - f14) * r, v[4] = (M8 * M0 - M6 * M2) * r, v[5] = (M3 * M2 - M5 * M0) * r;
    v[6] = (f18 - f1c) * r, v[7] = (M6 * M1 - M7 * M0) * r, v[8] = (M4 * M0 - M3 * M1) * r;
    v[10] = -((v[7] * T11 + T10 * v[4]) + v[1] * T9);
    v[11] = -((T9 * v[2] + T10 * v[5]) + T11 * v[8]);
    v[9] = -((T9 * v[0] + T10 * v[3]) + T11 * v[6]);
    for (int k = 0; k < 3; k++)
        o->m[0][k] = v[3 * k], o->m[1][k] = v[3 * k + 1], o->m[2][k] = v[3 * k + 2];
    o->m[0][3] = v[9], o->m[1][3] = v[10], o->m[2][3] = v[11];
}

/* 0x4b6aa0: no contact (type 0) and the normal +0x30 up */
static void plat_reset(Contact *c)
{
    c->slot = -1;
    c->n[0] = 0, c->n[1] = 1, c->n[2] = 0;
}

/* 0x4b6ef0 from the ground test: the contact on object slot (her feet pt on its press node nd), or the world's / none
 * (slot -1). The point goes into the node's frame through the inverse of its posed matrix (0x4a9e60). The contact's
 * normal in that frame (+0x24) is not kept: nothing the port runs reads it */
static void plat_store(World *w, Contact *c, int32_t slot, int32_t press, const float pt[3], const float n[3], float now)
{
    c->slot = -1;
    memcpy(c->pt, pt, sizeof c->pt);   /* +0x32c, on the world's floor too */
    memcpy(c->n, n, sizeof c->n);      /* +0x30 (0x4b6f23) */
    if (slot < 0 || (uint32_t)slot >= w->ins.nslots) return;
    Obj *o = &w->obj[slot];
    if (o->model < 0 || press < 0 || (uint32_t)press >= w->ins.model[o->model].npress) return;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* 0x438490 poses a stale object through its clock: the path's point now */
    obj_pose(w, o, now, &anim, &frame);
    uint32_t nd = w->ins.model[o->model].press[press];
    Mat34 inv;
    mat34_inverse_x87(&w->pose[nd], &inv);
    const float (*a)[4] = inv.m;
    for (int r = 0; r < 3; r++)
        c->local[r] = ((a[r][2] * pt[2] + a[r][1] * pt[1]) + a[r][0] * pt[0]) + a[r][3];
    const float q[3] = { pt[0] + n[0], n[1] + pt[1], n[2] + pt[2] };   /* 0x4b6f38 */
    for (int r = 0; r < 3; r++)
        c->nloc[r] = (((a[r][2] * q[2] + a[r][1] * q[1]) + a[r][0] * q[0]) + a[r][3]) - c->local[r];
    c->nd = nd;
    c->slot = slot;
}

/* The VM's collision events at the end of 0x4b7210 (0x4b731e), for the body whose id is actor: on the ground on an
 * instance's press node (its index press) whose flags' second byte is 1, the VM collision inst+0x84[S+0x44 +
 * (flags >> 16)] is pressed (0x449b70, the old one unpressed first by 0x449bf0) or, the same as +0x54, pressed still
 * (0x449bb0); otherwise (slot -1: the world or the air) the one in +0x54 is unpressed. Her box calls the same three as
 * she does, the "perso" ones, so the scripts' COL_FLAG4..6 take it for her: a button goes down under either.
 * --anim-log: tag t press / unpress id */
static void contact_col(World *w, Contact *c, int32_t slot, int32_t press, uint32_t actor, const char *tag)
{
    int64_t col = -1;
    if (slot >= 0 && (uint32_t)slot < w->ins.nslots) {
        const Obj *o = &w->obj[slot];
        const InsModel *md = o->model >= 0 ? &w->ins.model[o->model] : NULL;
        const InsInstance *in = md ? &md->inst[o->inst] : NULL;
        if (md && md->ncol && in->vol && press >= 0 && (uint32_t)press < md->npress) {
            const InsNode *n = &md->node[md->press[press] - 1];
            int32_t k = (int32_t)md->nvol + ((int32_t)n->flags >> 16);
            if (((n->flags >> 8) & 0xff) == 1 && k >= 0 && (uint32_t)k < md->nvol + md->ncol) col = in->vol[k];
        }
    }
    if (col >= 0 && col == c->col) {
        eko_col_perso_in(w->vm, (uint32_t)col, actor);
        return;
    }
    if (c->col >= 0) {
        eko_col_perso_unpress(w->vm, (uint32_t)c->col, actor);
        if (w->animlog) fprintf(w->animlog, "%s %d unpress %u\n", tag, w->vm->time, (uint32_t)c->col);
    }
    if (col >= 0) {
        eko_col_perso_press(w->vm, (uint32_t)col, actor);
        if (w->animlog) fprintf(w->animlog, "%s %d press %u\n", tag, w->vm->time, (uint32_t)col);
    }
    c->col = col;
}

/* 0x4b6ac0, the platform motion: the contact point carried by its node's pose now (0x438490, the object posed first
 * when it was not this frame), less where it was. Zero on the world or in the air. A soft press she stands on sinks
 * between her updates (its tick comes after hers, SOFT_PRESS.md §4), and this carries her down with it: a step of
 * 2.53 at Level_03's 2.17 s, past the ground test's 2.2 */
static void plat_motion(World *w, const Contact *c, float now, float mv[3])
{
    mv[0] = mv[1] = mv[2] = 0.0f;
    if (c->slot < 0) return;
    Obj *o = &w->obj[c->slot];
    if (o->model < 0) return;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* 0x438490 poses a stale object through its clock: the path's point now */
    obj_pose(w, o, now, &anim, &frame);
    const float (*m)[4] = w->pose[c->nd].m;
    const float *l = c->local;
    for (int r = 0; r < 3; r++) {
        float q = ((m[r][2] * l[2] + m[r][1] * l[1]) + m[r][0] * l[0]) + m[r][3];
        mv[r] = q - c->pt[r];
    }
}

/* 0x4b6d40's normal (+0x18 of the frame it builds): on an object, the stored point and point + normal in the press
 * node's frame carried by its pose now (0x438490), less each other; else the plane's normal kept (+0x30) */
static int plat_normal(World *w, float now, float n[3])
{
    if (w->plat.slot < 0) return 0;
    Obj *o = &w->obj[w->plat.slot];
    if (o->model < 0) return 0;
    int anim;
    float frame;
    traj_fresh(w, o, now);   /* 0x438490 poses a stale object through its clock: the path's point now */
    obj_pose(w, o, now, &anim, &frame);
    const float (*m)[4] = w->pose[w->plat.nd].m;
    const float *l = w->plat.local;
    float q[3] = { l[0] + w->plat.nloc[0], l[1] + w->plat.nloc[1], l[2] + w->plat.nloc[2] };
    for (int r = 0; r < 3; r++) {
        float a = ((m[r][2] * l[2] + m[r][1] * l[1]) + m[r][0] * l[0]) + m[r][3];
        float b = ((m[r][2] * q[2] + m[r][1] * q[1]) + m[r][0] * q[0]) + m[r][3];
        n[r] = b - a;
    }
    return 1;
}

/* 0x4b6d40's whole frame on an object (her contact on a press node), row after row: the point carried through the
 * node's pose now (0x438490) is P; row 2 = the normal (the point + nloc carried, less P), row 1 = the point + floc
 * carried, less P, row 0 = row 1 x row 2. 0 off an object (the world's frame is never asked for here) */
static int plat_frame(World *w, float now, float T[9])
{
    if (w->plat.slot < 0) return 0;
    Obj *o = &w->obj[w->plat.slot];
    if (o->model < 0) return 0;
    int anim;
    float frame;
    obj_pose(w, o, now, &anim, &frame);
    const float (*m)[4] = w->pose[w->plat.nd].m;
    const float *l = w->plat.local;
    float a[3], b[3], P[3], N[3], F[3];
    for (int i = 0; i < 3; i++) a[i] = l[i] + w->plat.nloc[i], b[i] = l[i] + w->plat.floc[i];
    for (int r = 0; r < 3; r++) {
        P[r] = ((m[r][2] * l[2] + m[r][1] * l[1]) + m[r][0] * l[0]) + m[r][3];
        N[r] = (((m[r][2] * a[2] + m[r][1] * a[1]) + m[r][0] * a[0]) + m[r][3]) - P[r];
        F[r] = (((m[r][2] * b[2] + m[r][1] * b[1]) + m[r][0] * b[0]) + m[r][3]) - P[r];
    }
    T[0] = N[2] * F[1] - N[1] * F[2];
    T[1] = N[0] * F[2] - N[2] * F[0];
    T[2] = N[1] * F[0] - N[0] * F[1];
    memcpy(T + 3, F, sizeof F);
    memcpy(T + 6, N, sizeof N);
    return 1;
}

/* 0x4b6b30(dir), dir being her facing negated (0x478fc1 at the start of her physics; 0x479556 after the ground test
 * when it gave her a contact she did not have): on an object whose normal now (plat_normal) is not within 0.01 of
 * flat (0x4bb28c), dir's x and z with the y that lays it on the normal's plane, -((nz z + nx x) / ny), normalized
 * (times 1 / its length, +0x48), then carried into the press node's frame by 0x4a9e60 with the object's scale
 * (+0x3c, floc). Off an object it sets +0x48 alone, which only the world's frame reads */
static void plat_fwd(World *w, float now, const float dir[3])
{
    float n[3];
    if (!plat_normal(w, now, n) || !(fabsf(n[1]) > 0.01f)) return;   /* 0x4bb28c */
    float x = dir[0], z = dir[2];
    float y = -((n[2] * z + n[0] * x) / n[1]);
    float len = sqrtf((y * y + z * z) + x * x);
    if (len > 0) {
        float k = 1.0f / len;
        x = k * x, y = k * y, z = k * z;
    }
    const Obj *o = &w->obj[w->plat.slot];   /* posed by plat_normal */
    float sc[3];
    obj_scale(w, o, sc);
    Mat34 inv;
    mat34_inverse_scaled(&w->pose[w->plat.nd], sc, &inv);
    const float (*a)[4] = inv.m;
    for (int r = 0; r < 3; r++) w->plat.floc[r] = (a[r][1] * y + a[r][2] * z) + a[r][0] * x;
}

/* 0x452624's matrix to quaternion (x, y, z, w), at the game's 24-bit x87: the trace first (in the order given), else
 * the largest diagonal entry i with j, k after it (0x4cd908: 1, 2, 0) */
static void smooth_quat(const float M[9], float tr, float q[4])
{
    if (tr > 0) {
        float s = sqrtf(tr + 1.0f);
        q[3] = s * 0.5f;
        s = 0.5f / s;
        q[0] = (M[7] - M[5]) * s;
        q[1] = (M[2] - M[6]) * s;
        q[2] = (M[3] - M[1]) * s;
        return;
    }
    static const int nxt[3] = { 1, 2, 0 };
    int i = M[4] > M[0] ? 1 : 0;
    if (M[8] > M[4 * i]) i = 2;
    int j = nxt[i], k = nxt[j];
    float s = sqrtf((M[4 * i] - (M[4 * k] + M[4 * j])) + 1.0f);
    q[i] = s * 0.5f;
    if (s != 0) s = 0.5f / s;
    q[3] = (M[3 * k + j] - M[3 * j + k]) * s;
    q[j] = (M[3 * i + j] + M[3 * j + i]) * s;
    q[k] = (M[3 * i + k] + M[3 * k + i]) * s;
}

/* Her update's smoothing of her axes (0x4524db..0x452ded, docs/TOOLS.md §4), after 0x453650 built them from her
 * facing. The first time the frame +0x2a8 takes them. On the ground on an object with a behaviour (her contact
 * +0x318, its +0x98) the frame turns toward the press node's frame (0x4b6d40) at rate 1; else, while the frame's up
 * +0x2c4 is below 0.99, toward her axes at 1/3; else (upright) the frame takes her axes and they stay. The turn: the
 * two as quaternions (q the target, p the frame), their angle acos |p.q|; past 1 degree (0x4bd3b8) the rate is scaled
 * by min(dt x 4.712, angle) / angle (270 degrees a second), within it the rate is 1; then p.q > 0.999 lerps p toward
 * q, < -0.999 toward -q, else the slerp toward q or -q, whichever is nearer. The result's matrix goes to her axes
 * and the frame both */
static void player_smooth(World *w, float now)
{
    Player *p = &w->player;
    player_axes(p->face, p->ax);   /* 0x453650 */
    p->ax_own = 0;
    if (!p->frame_set) {
        memcpy(p->frame, p->ax, sizeof p->frame);
        p->frame_set = 1;
    }
    float T[9], rate = 1.0f;
    int press = p->on_ground && w->plat.slot >= 0 && w->obj[w->plat.slot].soft && plat_frame(w, now, T);
    if (!press) {
        if (!(p->frame[7] < 0.99f)) {   /* 0x4bd3c0 */
            memcpy(p->frame, p->ax, sizeof p->frame);
            return;
        }
        memcpy(T, p->ax, sizeof T);
        rate = 1.0f / 3.0f;   /* 0x3eaaaaab */
    }
    const float *F = p->frame;
    float q[4], pq[4];
    smooth_quat(T, (T[8] + T[4]) + T[0], q);
    smooth_quat(F, (F[8] + F[0]) + F[4], pq);
    float d = ((pq[3] * q[3] + pq[2] * q[2]) + pq[1] * q[1]) + pq[0] * q[0];
    double ang = x87_acos(d < 0 ? -d : d);   /* _CIacos */
    if (ang > 0.017453292222222222) {   /* 0x4bd3b8 */
        double lim = (float)(w->fdt * 4.71238899f);   /* +0x3ec x 0x4bd3b0 */
        rate = (float)((lim > ang ? ang : lim) / ang) * rate;
    } else
        rate = 1.0f;
    float r[4];
    if (d > 0.999f || d < -0.999f) {   /* 0x4bbda8, 0x4bbf6c */
        float k = 1.0f - rate;
        for (int i = 0; i < 4; i++) r[i] = d > 0.999f ? pq[i] * k + q[i] * rate : pq[i] * k - q[i] * rate;
    } else {
        float sv[4], dv[4];
        for (int i = 0; i < 4; i++) dv[i] = pq[i] - q[i], sv[i] = pq[i] + q[i];
        float S = ((sv[3] * sv[3] + sv[2] * sv[2]) + sv[1] * sv[1]) + sv[0] * sv[0];
        float D = ((dv[3] * dv[3] + dv[2] * dv[2]) + dv[1] * dv[1]) + dv[0] * dv[0];
        float qq[4];
        for (int i = 0; i < 4; i++) qq[i] = D > S ? -q[i] : q[i];
        float c = ((qq[3] * pq[3] + qq[2] * pq[2]) + qq[1] * pq[1]) + qq[0] * pq[0];
        float sn = sqrtf(fabsf(1.0f - c * c));
        double th = atan2((double)sn, (double)c);   /* fpatan, at the x87's width */
        float A = (float)(sin((double)(float)((double)(1.0f - rate) * th)) / sn);
        float B = (float)(sin((double)(float)(th * rate)) / sn);
        for (int i = 0; i < 4; i++) r[i] = A * pq[i] + B * qq[i];
    }
    /* 0x452b6c: the matrix of (-x, -y, -z, w) */
    float X = -r[0], Y = -r[1], Z = -r[2], qw = r[3], ww = qw * qw;
    float n = ((Z * Z + Y * Y) + X * X) + ww;
    float s = n == 0 ? 1.0f : 2.0f / n;
    float sX = s * X, sY = s * Y, sZ = s * Z;
    float wx = qw * sX, wy = qw * sY, wz = qw * sZ, xx = sX * X, xy = sY * X, xz = sZ * X;
    float yy = sY * Y, yz = sZ * Y, zz = sZ * Z;
    const float M[9] = { 1.0f - (zz + yy), xy + wz, xz - wy, xy - wz, 1.0f - (zz + xx), yz + wx,
                         xz + wy, yz - wx, 1.0f - (yy + xx) };
    memcpy(p->ax, M, sizeof M);
    memcpy(p->frame, M, sizeof M);
    p->ax_own = 1;
}

static void wind_push(World *w, AnimCtl *c);
static void player_move(World *w, float now)
{
    Player *p = &w->player;
    float t[3], s[3], mv[3];
    const float back[3] = { -p->face[0], -p->face[1], -p->face[2] };   /* 0x478f8c: her facing negated */
    plat_fwd(w, now, back);   /* 0x478fc1 (her contact's type is never 3 here) */
    if (w->player_slot >= 0) wind_push(w, w->obj[w->player_slot].ctl);   /* 0x479012: the blowers */
    int had = w->plat.slot >= 0;   /* 0x47948b: the contact's type before the ground test */
    /* 0x4791aa: the sweep's target, her feet + the platform motion + the step */
    plat_motion(w, &w->plat, now, mv);
    for (int i = 0; i < 3; i++) t[i] = (p->pos[i] + mv[i]) + p->step[i];
    if (!w->floor_stamp) {
        memcpy(p->pos, t, sizeof t);
        return;
    }
    for (int k = 0; k < w->nnocol; k++) w->obj[w->nocol[k]].gone = 1;   /* 0x479292: +8 bit 0x40 on the list */
    player_sweep(w, now, p->pos, t, s);
    for (int k = 0; k < w->nnocol; k++) w->obj[w->nocol[k]].gone = 0;   /* 0x47930c: cleared, whatever it was */
    memcpy(p->pos, s, sizeof s);   /* the sweep's out is her feet +0x240; the ground test below moves them again */
    player_contacts(w);
    float n[3];   /* 0x479474: her contact's normal (0x4b6d40): off an object, the one the record keeps (+0x30), up after
                   * her start's reset (Garden's first frame casts the ray straight down: her feet 2.71348572) */
    if (!plat_normal(w, now, n)) memcpy(n, w->plat.n, sizeof n);
    /* 0x479479: the ray's start, 43 along n from her feet; the ground test 0x4b7210 then casts the ray 0x416410 to
     * 2.2 past her feet (q), all in floats (the x87 at 24 bits) */
    float pt[3], q[3];
    const float reach = PLAYER_PROBE + 2.2f;   /* 0x4bde28 */
    for (int i = 0; i < 3; i++) pt[i] = n[i] * PLAYER_PROBE + s[i];
    for (int i = 0; i < 3; i++) q[i] = pt[i] - reach * n[i];
    GelRay ray;
    GelFloor f;
    ray_test(w, pt, q, now, &ray);
    const float *plane = NULL;   /* 0x4ec1e0 after the ground test */
    int ground = 0, hit_type = 0;
    int32_t contact = -1, hit_node = -1;   /* 0x4ec1f0, 0x4ec208 (an object's press node), 0x4ec204 */
    if ((ray.type == 2 || ray.type == 3) && ray.frac < 1.0f) {   /* 0x4b7272: the ray's hit, her feet on it */
        plane = ray.plane;
        for (int i = 0; i < 3; i++) p->pos[i] = (q[i] - pt[i]) * ray.frac + pt[i];
        memcpy(p->ground, ray.plane, sizeof p->ground);
        p->floor_y = p->pos[1];
        ground = 1;
        hit_type = ray.type;
        if (ray.type == 3) contact = (int32_t)ray.inst, hit_node = ray.node;   /* 0x4b731e: it becomes her contact */
    } else {   /* 0x4b72c1: the floor under the ray's start, within 43.2 below it (0x4bbde4) */
        floor_query(w, pt, now, &f);
        if (f.type != 1) plane = f.plane;
        float fy = pt[1] - f.dist;
        hit_type = f.type;
        if (pt[1] - (fy + PLAYER_PROBE) < 0.2f) {
            p->pos[0] = pt[0], p->pos[1] = fy, p->pos[2] = pt[2];
            if (f.type != 1) memcpy(p->ground, f.plane, sizeof p->ground);
            p->floor_y = p->pos[1];
            ground = 1;
            if (f.type == 3) contact = (int32_t)f.inst, hit_node = f.poly;
        } else {
            memcpy(p->pos, s, sizeof s);
            p->floor_y = fy;
            p->ground[0] = 0, p->ground[1] = 1, p->ground[2] = 0;   /* 0x4b6aa0 */
        }
    }
    /* the hit is the ray's or, past it, the floor query's under the ray's start (0x4ec204 the object, 0x4ec208 the press
     * node) */
    if (w->vm && w->player_slot >= 0)
        contact_col(w, &w->plat, ground ? contact : -1, hit_node, w->player_id, "PCOL");
    if (ground) plat_store(w, &w->plat, contact, hit_type == 3 ? hit_node : -1, p->pos, p->ground, now);   /* 0x4b7353, 0x4b740e */
    else plat_reset(&w->plat);
    player_slope(p, plane);   /* 0x4798a0, still with the last frame's +0x26c */
    if (!had && w->plat.slot >= 0) plat_fwd(w, now, back);   /* 0x479556: a contact she did not have */
    p->on_ground = (uint8_t)ground;
    p->above = (float)((double)p->pos[1] - p->floor_y);
    /* 0x4795b9: the weight comes off the last object she pressed (its behaviour's slot 3), then, on the ground, goes
     * on the object she stands on (slot 5, at the contact point +0x32c: her feet), which becomes the last (+0x3d4) */
    w->contact = ground && contact >= 0 && (uint32_t)contact < w->ins.nslots ? contact : -1;
    if (w->soft_last >= 0 && w->obj[w->soft_last].soft) soft_clear(w->obj[w->soft_last].soft);
    if (w->contact >= 0) {
        Obj *o = &w->obj[w->contact];
        o->touched = 1;
        if (o->soft) {
            soft_press(o->soft, p->pos);
            w->soft_last = w->contact;
        }
    }
}

/* --ray-replay: each RAY line of the original's log (tools/raycmp.py: "RAY t caller ax ay az bx by bz -> type frac
 * nx ny nz d inst") up to tick t cast again by ray_test, written to the --anim-log as RAYREP t caller, then the
 * original's result and the port's */
static void ray_test(World *w, const float A[3], const float B[3], float now, GelRay *r);
static void ray_replay(World *w, int32_t t, float now)
{
    static char line[512];
    static int have;
    for (;;) {
        if (!have) {
            if (!fgets(line, sizeof line, w->rayrep)) return;
            if (strncmp(line, "RAY ", 4)) continue;
            have = 1;
        }
        int lt;
        unsigned caller, inst;
        float A[3], B[3], frac, pl[4];
        int typ;
        if (sscanf(line + 4, "%d", &lt) != 1) {
            have = 0;
            continue;
        }
        if (lt > t) return;
        have = 0;
        if (sscanf(line, "RAY %*d %x %f %f %f %f %f %f -> %d %f %f %f %f %f %u", &caller, &A[0], &A[1], &A[2], &B[0],
                   &B[1], &B[2], &typ, &frac, &pl[0], &pl[1], &pl[2], &pl[3], &inst) != 14)
            continue;
        GelRay r;
        ray_test(w, A, B, now, &r);
        fprintf(w->animlog, "RAYREP %d %x %.3f %.3f %.3f %.3f %.3f %.3f %d %.5f %.4f %.4f %.4f %.3f %u | %d %.5f %.4f "
                "%.4f %.4f %.3f %u\n", lt, caller, A[0], A[1], A[2], B[0], B[1], B[2], typ, frac, pl[0], pl[1], pl[2], pl[3],
                inst, r.type, r.frac, r.plane[0], r.plane[1], r.plane[2], r.plane[3], r.type == 3 ? r.inst : 0);
    }
}

/* --wall-replay: each WALL line of the original's log (tools/movecmp.py: "WALL t type=T S=x,y,z r=R up=U down=D
 * push=x,y,z") up to tick t asked again of wall_test at the same S, written to the --anim-log as WALLREP (the
 * original's type and push, then the port's). The soft presses the original logged (its SOFT lines: position, then
 * the matrix in the order --anim-log writes rows) are put where the original had them for the query, so only the
 * wall code is compared, not where the springs left them */
#define REP_SOFT 16
static void wall_replay(World *w, int32_t t, float now)
{
    static char line[1024];
    static int have, nsoft;
    static uint32_t sslot[REP_SOFT];
    static float srows[REP_SOFT][3][4];
    for (;;) {
        if (!have) {
            if (!fgets(line, sizeof line, w->wallrep)) return;
            if (strncmp(line, "WALL ", 5) && strncmp(line, "SOFT ", 5)) continue;
            have = 1;
        }
        int lt;
        if (sscanf(line + 5, "%d", &lt) != 1) {
            have = 0;
            continue;
        }
        if (lt > t) return;
        have = 0;
        if (line[0] == 'S') {
            unsigned slot;
            float v[12];
            if (sscanf(line, "SOFT %*d %u %f %f %f %f %f %f %f %f %f %f %f %f", &slot, &v[0], &v[1], &v[2], &v[3],
                       &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11]) != 13)
                continue;
            int k = 0;
            while (k < nsoft && sslot[k] != slot) k++;
            if (k == REP_SOFT) continue;
            if (k == nsoft) sslot[nsoft++] = slot;
            for (int r = 0; r < 3; r++) {
                srows[k][r][3] = v[r];
                for (int c = 0; c < 3; c++) srows[k][r][c] = v[3 + 3 * c + r];
            }
            continue;
        }
        int typ;
        float S[3], r, up, down, op[3];
        if (sscanf(line, "WALL %*d type=%d S=%f,%f,%f r=%f up=%f down=%f push=%f,%f,%f", &typ, &S[0], &S[1], &S[2], &r,
                   &up, &down, &op[0], &op[1], &op[2]) != 10)
            continue;
        float keep[REP_SOFT][3][4];
        for (int k = 0; k < nsoft; k++)
            if (sslot[k] < w->ins.nslots && w->obj[sslot[k]].soft) {
                memcpy(keep[k], w->obj[sslot[k]].soft->rows, sizeof keep[k]);
                memcpy(w->obj[sslot[k]].soft->rows, srows[k], sizeof srows[k]);
            }
        float push[3];
        w->wall_inst = -1;
        int pt = wall_test(w, S, r, up, down, now, NULL, push);
        for (int k = 0; k < nsoft; k++)
            if (sslot[k] < w->ins.nslots && w->obj[sslot[k]].soft)
                memcpy(w->obj[sslot[k]].soft->rows, keep[k], sizeof keep[k]);
        fprintf(w->animlog, "WALLREP %d S=%.3f,%.3f,%.3f orig type=%d push=%.4f,%.4f,%.4f port type=%d "
                "push=%.4f,%.4f,%.4f inst=%d\n", lt, S[0], S[1], S[2], typ, op[0], op[1], op[2], pt, push[0],
                push[1], push[2], w->wall_inst);
    }
}

/* the NPCs' host (src/npc.c): the floor, 0x4169e0's hit type and distance down, and the path's kinds 7 and 8 */
typedef struct {
    World *w;
    float now;
    Obj *self;   /* the NPC (npc_carry); NULL outside its step */
} NpcHost;

static int npc_floor(void *user, const float p[3], float *dist)
{
    NpcHost *h = user;
    if (!h->w->floor_stamp) return -1;
    GelFloor f;
    floor_query(h->w, p, h->now, &f);
    *dist = f.dist;
    return f.type;
}

static void instance_rows(const InsInstance *in, float rows[3][4]);

/* 0x413ab0 at an NPC's point: out of its sector's list, then at the head of the one there */
static void npc_recell(World *w, Obj *o, float up)
{
    float p[3] = { o->npc->pos[0], (float)((double)o->npc->pos[1] + up), o->npc->pos[2] };
    uint32_t slot = (uint32_t)(o - w->obj);
    obj_detach(w, slot);
    obj_attach_at(w, slot, p);
}

/* the NPC's matrix in the object's rows: 0x463b80's axes times the .ins scale, its position in column 3 */
static void npc_rows(World *w, Obj *o, int axes)
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!o->placed) instance_rows(in, o->rows);
    o->placed = 1;
    if (axes) {
        float rot[3][3];
        npc_axes(o->npc, rot);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) o->rows[r][c] = rot[c][r] * in->scale[c];
    }
    for (int r = 0; r < 3; r++) o->rows[r][3] = o->npc->pos[r];
}

/* ---- type 270, what the NPCs carry (vtable 0x4bb710, 0x188 bytes; docs/NPC.md §5.4) ---- */
static uint32_t f2u(float f)   /* a float's raw word, for the logs */
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

/* --anim-log: CARRYF t slot state p= vy= clock= clear= (raw words; out/b156's pairing) */
static void carry_log(World *w, const Obj *o, const char *what)
{
    if (!w->animlog) return;
    fprintf(w->animlog, "CARRYF %d %u %s state=%d p=%08x,%08x,%08x vy=%08x clock=%08x clear=%08x ax=",
            w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj), what, o->cr.state, f2u(o->rows[0][3]), f2u(o->rows[1][3]), f2u(o->rows[2][3]),
            f2u(o->cr.vy), f2u(o->cr.clock), f2u(o->clear));
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) fprintf(w->animlog, "%08x%s", f2u(o->rows[r][c]), c == 2 && r == 2 ? "\n" : ",");
}

/* its slot 1 0x461cd0 (from the 1200): the base init (class_start), +0x16c = 0, detached (SetTypeInstance attaches
 * it again after slot 2: the tick's state 0 detaches it the first time it is listed), +0x170 = 0, +8 |= 0x20, its
 * behaviour's +4 = 0 (none: the scripts give these no message 122) */
static void carry_init(World *w, Obj *o)
{
    o->cr.npc = -1;
    o->cr.state = 0;
    o->cr.fall = 0;
    o->cr.clock = o->cr.vy = 0;
    obj_detach(w, (uint32_t)(o - w->obj));
    o->moves = 1;
}

/* 0x461f90: at the NPC's first marker point with bit 1 (0x4372c0(1, out, 0): "pas de tag dans le NPC pour porter un
 * objet" without one), with the NPC's axes +0x34..+0x54 (0x463b80's, times its own scale here), re-celled there
 * (0x413ab0(0)) */
static void carry_place(World *w, Obj *o, float now)
{
    if (o->cr.npc < 0) return;
    Obj *n = &w->obj[o->cr.npc];
    if (!n->npc || n->model < 0) return;
    float p0[3], p1[3];
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!o->placed) instance_rows(in, o->rows);
    if (!obj_marker_mask_pts(w, n, now, 1, 0, p0, p1)) {   /* the original goes on with its stack's leftovers */
        fprintf(stderr, "pas de tag dans le NPC pour porter un objet : instance %x\n", (uint32_t)o->cr.npc);
        for (int r = 0; r < 3; r++) p0[r] = o->rows[r][3];
    }
    o->placed = 1;
    float rot[3][3];
    npc_axes(n->npc, rot);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) o->rows[r][c] = rot[c][r] * in->scale[c];
        o->rows[r][3] = p0[r];
    }
    uint32_t slot = (uint32_t)(o - w->obj);
    obj_detach(w, slot);
    obj_attach(w, slot);
}

/* 0x461d10(npc), the path's kind 7 (the NPC's slot 61 0x463030): +0x16c = npc, state 1, placed at its marker; the
 * fade at 2 a second from 0.95 at once to 0 (slots 28, 29 (0.95, 1), 29 (0, 0)), clip 0 looped from now
 * (0x435d70(1, 0, 0, 0, 0)), its behaviour's +4 = 0 */
static void carry_pick(World *w, Obj *o, int32_t npc, float now)
{
    o->cr.npc = npc;
    o->cr.state = 1;
    carry_place(w, o, now);
    o->clear_rate = 2.0f;
    o->clear = o->clear_to = 0.95f;   /* 0x3f733333 */
    o->clear_to = 0;
    if (w->astate) anim_play(&w->astate[o->model][o->inst], &w->ins.model[o->model], now, 1.0f, 0, 0, 0, 0);
    if (w->animlog)
        fprintf(w->animlog, "CARRY %d %u pick npc=%d\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj), npc);
    carry_log(w, o, "pick");
}

/* 0x461d80, the path's kind 8 (slot 60 0x462ff0): state 2, its behaviour's +4 = 1 and 0x4ae8a0((0, 1, 0)) (none
 * here), +0x178 = 0.5, +0x174 = 1, +0x17c = -300. Where it is it falls from */
static void carry_drop(World *w, Obj *o)
{
    o->cr.state = 2;
    o->cr.clock = 0.5f;
    o->cr.fall = 1;
    o->cr.vy = -300.0f;   /* 0xc3960000 */
    if (w->animlog) fprintf(w->animlog, "CARRY %d %u drop\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj));
}

/* the NPC follower's kinds 7 and 8 (src/npc.c NpcCarry) */
static void npc_carry(void *user, int32_t obj, int drop)
{
    NpcHost *h = user;
    if (!h->self || obj < 0 || (uint32_t)obj >= h->w->ins.nslots) return;
    Obj *o = &h->w->obj[obj];
    if (o->type != 270 || o->model < 0) return;   /* 0x461d10 / 0x461d80 are type 270's: the lists hold only those */
    if (drop) carry_drop(h->w, o);
    else carry_pick(h->w, o, (int32_t)(h->self - h->w->obj), h->now);
}

/* its tick, slot 6 0x461df0 (the frame's listed objects), after the base's fade 0x456920, with the game's dt of the
 * frame before ([0x55a110]; the fade its own, [0x50d174]+0x28):
 * 0: detached (0x413b10);  1: at the NPC's marker (0x461f90);
 * 2: +0x17c -= dt x 2000 (0x4bb268), y += +0x17c x dt; with +0x174, its +8 bit 0x40 set for the floor query under
 *    its +0xc (0x4169e0(p, -1)) and put back: once y - [0x4ec1f8] < 100 (0x4bb258) the splash 0x490350((x, [0x4ec1f8]
 *    + 35, z), 1, 0) (0x4bd4a8; docs/PARTICLE.md §31), sound 0x1b 3D at it (0x45ef80(0x1b, this, 600, 0.8, 1, +0xc)),
 *    state 0 and detached. Without +0x174 (never: the drop sets it) +0x178 -= dt, at 0 state 3, +0x178 = 0.5 and the
 *    fade out at 2 (slots 28 (2), 29 (1, 0));
 * 3: +0x178 -= dt, at 0 state 0 and detached */
static void clear_step(Obj *o, float dt);
static void carry_tick(World *w, Obj *o, float now)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    float dt = w->vip_dt;
    clear_step(o, w->fdt);   /* 0x456920, with the frame's own dt ([0x50d174]+0x28) */
    switch (o->cr.state) {
    case 0:
        obj_detach(w, slot);
        break;
    case 1:
        carry_place(w, o, now);
        carry_log(w, o, "tick");
        break;
    case 2: {
        o->cr.vy = o->cr.vy - dt * 2000.0f;
        o->rows[1][3] = o->cr.vy * dt + o->rows[1][3];
        if (o->cr.fall) {
            uint8_t g = o->gone;
            o->gone = 1;
            float p[3] = { o->rows[0][3], o->rows[1][3], o->rows[2][3] };
            GelFloor f;
            floor_query(w, p, now, &f);
            if (p[1] - f.height < 100.0f) {
                float at[3] = { p[0], f.height + 35.0f, p[2] };
                uint32_t s0 = crt_rand_seed();
                if (w->part) part_splash(w->part, at, 1.0f, 0);
                else
                    for (int k = 0; k < 20 * 6 + 1; k++) crt_rand();
                snd_play(0x1b, p, 600.0f, 0.799999952f, 1.0f, 0, 0);   /* 0x3f4ccccc */
                if (w->animlog)
                    fprintf(w->animlog, "CARRYSPLASH %d %u fy=%08x at=%.9g,%.9g,%.9g seed=%u,%u\n",
                            w->vm ? w->vm->time : 0, slot, f2u(f.height), at[0], at[1], at[2], s0, crt_rand_seed());
                o->cr.state = 0;
                obj_detach(w, slot);
            }
            o->gone = g;
        } else {
            o->cr.clock = o->cr.clock - dt;
            if (o->cr.clock <= 0) {
                o->cr.state = 3;
                o->cr.clock = 0.5f;
                o->clear_rate = 2.0f;
                o->clear_to = 1.0f;
            }
        }
        carry_log(w, o, "fall");
        break;
    }
    case 3:
        o->cr.clock = o->cr.clock - dt;
        if (o->cr.clock <= 0) {
            o->cr.state = 0;
            obj_detach(w, slot);
        }
        break;
    }
}

static void wand_register(World *w, int32_t obj, int32_t a, int32_t other);
/* While tool 3's sequence is on screen (App+0x190 bit 0x40), 0x402990 clears +8 bit 0x80 of every listed object but
 * her and her target (0x456090): the others are neither posed nor drawn (slot 3) and skip slot 4. Her tools are posed
 * by her slot 4 and drawn with her */
static int wand_shown(const World *w, int32_t slot)
{
    if (slot == w->player_slot || slot == wand_target(&w->player, &w->wand)) return 1;
    for (int k = 0; k < TOOL_NCTL; k++)
        if (w->tools.ctl[k].obj == slot) return 1;
    return slot == w->tools.extra;
}

/* --press: a key down this frame. "seq" (PRESS_SEQ) is the arrow tool 3's sequence asks for next (state 5), so tests
 * can give the keys without knowing the draw (tools/wandcmp.py holds the same in the original) */
#define PRESS_SEQ 100
static void press_set(World *w, InputTable *in, int code)
{
    if (code == PRESS_SEQ) {
        static const int act[4] = { ACT_DOWN, ACT_RIGHT, ACT_LEFT, ACT_UP };   /* 0x455652: actions 3, 1, 0, 2 */
        const Player *p = &w->player;
        if (p->wand_state == 5 && p->wand_n < 4) input_set(in, act[p->wand_seq[p->wand_n] & 3],
                                                             press_value(act[p->wand_seq[p->wand_n] & 3]));
        return;
    }
    input_set(in, code, press_value(code));
}

/* --pad-press: the controls down at pt added to the controller's state x; 1 when one is */
static int pad_press_state(PadPress *q, int n, double pt, PadX *x)
{
    int any = 0;
    for (int i = 0; i < n; i++, q++) {
        if (q->at > pt + 1e-9 || (q->hold > 0 ? pt >= q->at + q->hold - 1e-9 : q->fired)) continue;
        q->fired = any = 1;
        int16_t v = (int16_t)(q->v * 32767.0f);
        if (q->k < 0) x->buttons |= q->bit;
        else if (q->k == 0) x->lx = v;
        else if (q->k == 1) x->ly = v;
        else if (q->k == 2) x->rx = v;
        else if (q->k == 3) x->ry = v;
        else if (q->k == 4) x->lt = (uint8_t)(q->v * 255.0f);
        else x->rt = (uint8_t)(q->v * 255.0f);
    }
    return any;
}

static int g_pad_last;   /* the player's last input came from the controller: the hints name its buttons */

/* the hints' key names, before the voice lines' step sets a box's text; not under a box that is shown */
static void hints_step(World *w)
{
    static const int row[HINT_N] = { GT_JUMP - GT_UP, GT_USE - GT_UP, GT_NEXT - GT_UP, GT_PREV - GT_UP };
    wchar_t name[HINT_N][24];
    if (!w->cfg || !w->have_text || w->box.state == 1 || w->box.state == 2) return;
    for (int k = 0; k < HINT_N; k++) controls_hint(w->cfg, g_pad_last, row[k], name[k], 24);
    gametext_hints(&w->hints, &w->bank, name);
}

/* 0x404b30's pads: a controller's state into table 0 */
static void pad_input(World *w, InputTable *in, const PadX *x)
{
    Pad p;
    pad_from_xinput(&p, x, &w->keys);
    int on = pad_axis(&p, 0) != 0 || pad_axis(&p, 1) != 0;
    for (int i = 0; i < 12; i++) on |= p.button[i] != 0;
    if (on) g_pad_last = 1;
    input_pad(in, &w->keys, &p);
}

/* The input frame 0x403e90 of the tick at t: the original has one before each of its frames, so what goes down is
 * "pressed" in one frame of the game and no more. In --time's ticks the keys of --press on the VM's clock; in the
 * window's the keyboard and the controller too, as the window last saw them, and a key that went down and up again
 * since the last tick is down in this one. Read once a drawn frame, a press was lost when no tick fell in that frame
 * (above 100 frames a second) and seen twice when two did */
static void tick_input(World *w, int32_t t)
{
    const double pt = w->preroll || w->press_vm ? t * 0.01 : w->run_t;   /* the original's update at VM time t sees the
                                                                          * keys vmtrace.py --keys-vm holds from t */
    input_begin(&w->in, 0.01f);
    PadX px = w->live_pad;
    int on = w->live_pad_on;
    on |= pad_press_state(w->pad_press, w->npad_press, pt, &px);
    if (on) pad_input(w, &w->in, &px);
    if (w->live) {
        input_keyboard(&w->in, &w->keys, w->live_dik);
        memcpy(w->live_dik, w->live_down, sizeof w->live_dik);
        w->live_used = 1;
    }
    for (int k = 0; k < w->npress; k++) {
        Press *q = &w->press[k];
        if (q->at <= pt + 1e-9 && (q->hold > 0 ? pt < q->at + q->hold - 1e-9 : !q->fired))
            press_set(w, &w->in, q->code), q->fired = 1;
    }
    input_end(&w->in);
}

/* Type 325 (0x466a60, docs/TOOLS.md §6.4): its reset, slot 2 0x466ae0: the base reset 0x456840 (the fade and +8 bit
 * 0x40 cleared), the mesh mask +0x150 = 2, +0x178 = +0x17c = 0, the wade +0x180 = 10 */
static void wade_reset(Obj *o)
{
    o->clear = o->clear_to = 0;
    o->gone = 0;
    o->mask = 2;
    o->taken = 0;
    o->pick_clock = 0;
    o->wade_len = 10.0f;
}

/* the screen in the pixels of its splashes and blots (0x495cf0, 0x48f790): their sizes and the wipe's reach are in
 * pixels, made for a screen of 480 to 768 lines. A higher one is 768 lines high for them, and draw_2d scales what they
 * make by the factor returned */
static float fx_screen(const World *w, int *sw, int *sh)
{
    float W = w->q2d.sw > 0 ? w->q2d.sw : 640, H = w->q2d.sh > 0 ? w->q2d.sh : 480, k = H > 768 ? H / 768 : 1;
    *sw = (int)(W / k), *sh = (int)(H / k);
    return k;
}

/* 0x466b20, from her contacts: once (+0x178), her wade +0xd30 = +0x180 (0x454ea0); the splash 0x490350(its
 * position + (0, 75, 0), 1.5, 1: 20 drops of 6 rand() and a flash of 1) and the screen's 0x495cf0(10, +0x180: 10
 * splashes of 5 rand(), docs/PARTICLE.md §31); +0x17c = +0x180, the mesh mask +0x150 = 4, +0x178 = 1, sound 10 (2D),
 * +8 bit 0x40 (the queries skip it). --anim-log: WADEFX t seed=before,after */
static void wade_take(World *w, uint32_t slot)
{
    Obj *o = &w->obj[slot];
    if (o->taken) return;
    w->player.wade = o->wade_len;
    uint32_t seed0 = crt_rand_seed();
    float at[3];
    obj_at(w, o, at);
    at[1] = at[1] + 75.0f;   /* 0x4bdd00 */
    if (w->part) {
        part_splash(w->part, at, 1.5f, 1);
        int sw, sh;
        fx_screen(w, &sw, &sh);
        part_splats(w->part, 10, o->wade_len, sw, sh);
    } else
        for (int k = 0; k < 20 * 6 + 1 + 10 * 5; k++) crt_rand();
    if (w->animlog)
        fprintf(w->animlog, "WADEFX %d seed=%u,%u at=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, seed0,
                crt_rand_seed(), at[0], at[1], at[2]);
    o->pick_clock = o->wade_len;
    o->mask = 4;
    o->taken = 1;
    snd_event(10, NULL, NULL);
    o->gone = 1;
    if (w->animlog) fprintf(w->animlog, "WADE %d take %u %.3f\n", w->vm ? w->vm->time : 0, slot, o->wade_len);
}

/* +0x174 of the sphere tick 0x466390: the camera [0x4efea8] (its eye +0x38) within sqrt(+0x16c) of the object, 5000
 * (25000 on the levels of index 1, 5, 10, 12: MG_01, 03, 05, 06, 0x466330), and its sphere of radius +0x170 in the
 * view (0x423610 -> 0x4234e0, in_frustum's test). The port asks camera 0's holder, its axes and its fov across at 4:3,
 * widened to the window's (view_aspect); no live camera: not in view */
static int cam_sees(const World *w, const float c[3], float radius);


/* width / height of the picture for the tests of what the camera sees: the window's, which shows more at the sides than
 * the original's 4:3 (the height's angle is kept), never less than 4:3; 4:3 before the first frame. With a fixed 4:3 the
 * pickups' quads, which are made only while the camera sees them, were missing at the sides of a wide window */
static float view_aspect(const World *w)
{
    float a = w->aspect_hw > 0 ? 1 / w->aspect_hw : 0;
    return a > 4.0f / 3.0f ? a : 4.0f / 3.0f;
}

/* the tangents of half the picture's angles, from a holder's fov: across at the original's 4:3, so the height's angle
 * comes from it and the width's follows the screen's shape */
static void screen_tan(const World *w, float fov, float *tx, float *ty)
{
    float hw = w->aspect_hw > 0 ? w->aspect_hw : 0.75f, t = tanf(fov * 3.14159265f / 360);
    *tx = t, *ty = t * hw;
    if (hw != 0.75f) *ty = t * 0.75f, *tx = *ty / hw;
}

/* the same of the part of the screen the 640 x 480 of the HUD's middle lie on (src/text.c's map) */
static void box_tan(const World *w, float fov, float *tx, float *ty)
{
    screen_tan(w, fov, tx, ty);
    if (w->q2d.layout == TEXT_STRETCH) return;
    if (*tx * 0.75f > *ty) *tx = *ty / 0.75f;
    else if (*tx * 0.75f < *ty) *ty = *tx * 0.75f;
}

static int sphere_seen(const World *w, const float c[3], float radius)
{
    if (!cam_live(&w->camera)) return 0;
    const CamHolder *ch = cam_cur(&w->camera);
    float d[3] = { c[0] - ch->eye[0], c[1] - ch->eye[1], c[2] - ch->eye[2] };
    float lim = w->level_index == 1 || w->level_index == 5 || w->level_index == 10 || w->level_index == 12 ? 25000.0f
                                                                                                         : 5000.0f;
    if (!(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < lim * lim)) return 0;
    return cam_sees(w, c, radius);
}

/* 0x423610 -> 0x4234e0 on the camera [0x4efea8]: the sphere (c, radius) in its view (camera 0's holder here) */
static int cam_sees(const World *w, const float c[3], float radius)
{
    if (!cam_live(&w->camera)) return 0;
    const CamHolder *ch = cam_cur(&w->camera);
    float d[3] = { c[0] - ch->eye[0], c[1] - ch->eye[1], c[2] - ch->eye[2] };
    float x = d[0] * ch->r[0] + d[1] * ch->r[1] + d[2] * ch->r[2];
    float y = d[0] * ch->u[0] + d[1] * ch->u[1] + d[2] * ch->u[2];
    float z = d[0] * ch->f[0] + d[1] * ch->f[1] + d[2] * ch->f[2];
    float tx = tanf(ch->fov * 3.14159265f / 360), ty = tx * 0.75f, r2 = radius * 1.4142f;
    if (!(tx > 0)) return 0;
    if (view_aspect(w) > 4.0f / 3.0f) tx = ty * view_aspect(w);
    float xs = 1 / tx, ys = 1 / ty;   /* in_frustum's: out when |x xs| > z + r2 xs, or |y ys| > z + r2 ys */
    return !(fabsf(x) * xs > z + r2 * xs || fabsf(y) * ys > z + r2 * ys);
}

/* Its tick, slot 6 0x466bd0 (the original ticks the frame's listed objects): the base tick 0x466390 (the fade, and
 * +0x174), +0x17c down by dt while above 0; back (slot 2) once taken, out of view, the clock out and her +0xc more
 * than 200 away (40000, 0x4bbd44) */
static void wade_tick(World *w, Obj *o, float dt)
{
    o->seen = (uint8_t)sphere_seen(w, w->ins.model[o->model].inst[o->inst].pos, 150.0f);   /* +0x170 = 150 */
    if (o->pick_clock > 0) o->pick_clock = (float)((double)o->pick_clock - dt);
    if (o->seen || !o->taken || w->player_slot < 0) return;
    const float *p = w->ins.model[o->model].inst[o->inst].pos, *f = w->player.pos;
    float dx = p[0] - f[0], dy = p[1] - f[1], dz = p[2] - f[2];
    if (!(dx * dx + dy * dy + dz * dz > 40000.0f) || o->pick_clock > 0) return;
    wade_reset(o);
    if (w->animlog) fprintf(w->animlog, "WADE %d back %u\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj));
}

/* type 102's hidden flag +0x2e3 onto its object: 0x4638f0 detaches it (0x413b10) with the fade snapped to 1, 0x463910
 * attaches it (0x413a50) with the fade snapped to 0 */
static void twister_shown(World *w, Obj *o)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    if (o->npc->hidden) {
        obj_detach(w, slot);
        o->clear = o->clear_to = 1;
        o->gone = 1;
    } else {
        if (o->sector < 0) obj_attach(w, slot);
        o->clear = o->clear_to = 0;
        o->gone = 0;
    }
}

/* SetTypeInstance 0x404ea0 for the classes that play mocap: the case binds the file (type 1: App+0x38, 100: +0x44,
 * 101: +0x40), the init (slot 1) makes the controller and the start (slot 2) posts the first request. The player's
 * controller is made in 0x451710 (+0x7dc), that of 100 and 101 in 0x462230 (+0x32c); 0x462360 posts request 0 */
static void class_start(World *w, Obj *o)
{
    free(o->ctl);
    o->ctl = NULL;
    free(o->face);
    o->face = NULL;
    /* SetTypeInstance's copy 0x4342e0 keeps +0x78, then the class's init: 0x456800 (from 18 of them) clears the
     * fade and sets the rate back to 100 */
    o->clear = o->clear_to = 0;
    o->clear_rate = 100;
    o->gone = 0;   /* the base reset 0x456840 (slot 2) clears +8 bit 0x40 */
    /* the face (0x47beb0, then 0x47bef0): type 200's init 0x462040 (+0x16c), the player's ctor 0x4505a0 (+0xc58,
     * reset by her start 0x4513c0) */
    if (o->type == 1 || o->type == 200) obj_face(w, o);
    if (o->npc && o->npc->loop_on) snd_event_stop(0x34, o);
    free(o->npc);
    o->npc = NULL;
    free(o->npts);
    o->npts = NULL;
    if (o->tbonus) town_bonus_free(o->tbonus);
    free(o->tbonus);
    o->tbonus = NULL;
    free(o->tgame);
    o->tgame = NULL;
    free(o->mark);
    o->mark = NULL;
    free(o->bag);
    o->bag = NULL;
    if (o->farea) free(o->farea->b);
    free(o->farea);
    o->farea = NULL;
    free(o->hive);
    o->hive = NULL;
    free(o->firefly);
    o->firefly = NULL;
    free(o->dandelion);
    o->dandelion = NULL;
    if (o->crate) crate_free(o->crate);
    free(o->crate);
    o->crate = NULL;
    if (o->type == 71 && (o->tgame = malloc(sizeof *o->tgame))) town_game_init(o->tgame);   /* slot 1 0x45f1b0 */
    if (o->type == 50 && o->model >= 0) {   /* NpcPath: its init 0x46d8e0 makes a zeroed record per point */
        const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
        if (in->ntraj) o->npts = calloc(in->ntraj, sizeof *o->npts);
    }
    if ((o->type == 100 || o->type == 101) && o->model >= 0 && (o->npc = malloc(sizeof *o->npc))) {
        /* the init 0x462230 (0x463690: lifted to 70 above the world's floor, 2 rand()s) and the reset 0x462360 */
        const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
        float rows[3][4], rot[3][3];
        instance_rows(in, rows);
        for (int k = 0; k < 3; k++)
            for (int r = 0; r < 3; r++) rot[k][r] = in->scale[k] != 0 ? rows[r][k] / in->scale[k] : rows[r][k];
        NpcHost h = { w, vm_now(w, g_facetime), NULL };
        npc_init(o->npc, in->pos, rot, npc_floor, &h);
        o->npc->chat_bird = o->type == 100;   /* +0x2fb: the ctor's 1, SetTypeInstance's 0x463050(0) for type 101 */
        o->placed = 0;
        npc_rows(w, o, 0);
        if (w->animlog)   /* tools/npccmp.py: against the original's first step before a path */
            fprintf(w->animlog, "NPCINIT %d %u %.3f %.3f %.3f %.4f\n", g_facetime, (uint32_t)(o - w->obj),
                    o->npc->pos[0], o->npc->pos[1], o->npc->pos[2], o->npc->turn.b);
    }
    /* type 102, the whirlwind (docs/WHIRLWIND.md): its init 0x4631a0 runs 0x463690 too, so one rand() (0x420010);
     * no glow, no 0x41fff0. Its reset (SetTypeInstance's slot 2, 0x4632b0) hides it unless sub-id 100 came first */
    if (o->type == 102 && o->model >= 0 && (o->npc = malloc(sizeof *o->npc))) {
        const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
        float rows[3][4], rot[3][3];
        instance_rows(in, rows);
        for (int k = 0; k < 3; k++)
            for (int r = 0; r < 3; r++) rot[k][r] = in->scale[k] != 0 ? rows[r][k] / in->scale[k] : rows[r][k];
        NpcHost h = { w, vm_now(w, g_facetime), NULL };
        npc_init_twister(o->npc, in->pos, rot, npc_floor, &h);
        o->placed = 0;
        npc_rows(w, o, 0);
        twister_shown(w, o);
    } else if (o->type == 102)
        crt_rand();
    /* the dream convertible objects (src/wand.c): types 100 and 101 list themselves in their init (0x46227e, a = 0),
     * type 326 in its (0x46068a, a = 2) */
    if (o->type == 100 || o->type == 101 || o->type == 326)
        wand_register(w, (int32_t)(o - w->obj), o->type == 326 ? 2 : 0, -1);
    o->t326.state = 0, o->t326.timer = 0, o->t326.back = 5.0f;   /* type 326's init 0x460640 */
    memset(&o->t340, 0, sizeof o->t340);   /* type 340's init 0x464310 */
    o->t340.holder = o->t340.gift = -1;
    o->pick_clock = 0;   /* types 20, 21, 23: zeroed memory; type 20's reset 0x465350 and 21/23's 0x465f40 clear it */
    if (o->type >= 24 && o->type <= 26) o->pow_len = 10.0f;   /* the ctors 0x46de00, 0x46dff0, 0x46e1e0 */
    memset(&o->kfx, 0, sizeof o->kfx);   /* type 22's init 0x464cb0: 0x494b90 */
    o->taken = o->seen = 0;
    if (o->type == 325) wade_reset(o);   /* its start, slot 2 0x466ae0 */
    memset(&o->seed, 0, sizeof o->seed);
    if (o->type == 20) collect_made(&w->coll);   /* the ctor 0x465240 */
    if (o->type == 150) {   /* the StrawberryBox lock: its ctor 0x46d470 lists it (0x559858, 16) at radius 1000 */
        int k = 0;
        while (k < w->nlock && w->lock[k] != (int32_t)(o - w->obj)) k++;
        if (k == w->nlock) {
            if (w->nlock < 16) w->lock[w->nlock++] = (int32_t)(o - w->obj);
            else fprintf(stderr, "Trop de StrawberryBox Lock !!!\n");
        }
        /* 0x46d546: its glow at +0x16c, 0x48dfc0(obj, 0, 0), takes one rand() (0x41fff0, the phase); 0x48e680(100) */
        int32_t r = crt_rand();
        if (k < 16) {
            w->lock_r[k] = 1000.0f;
            WandObj *g = &w->lock_glow[k];
            memset(g, 0, sizeof *g);
            g->obj = (int32_t)(o - w->obj);
            wand_glow_init(g, r, 0);
            g->height = 100.0f;
            w->lock_lit[k] = 0;
        }
    }
    if (o->type == 310) {   /* the bonus collectors' lock: listed by its ctor 0x466f50, emptied by its init 0x4670a0 */
        int k = 0;
        while (k < w->nklock && w->klock[k].slot != (int32_t)(o - w->obj)) k++;
        if (k == w->nklock) {
            if (w->nklock < 16) w->klock[w->nklock++].slot = (int32_t)(o - w->obj);
            else fprintf(stderr, "Trop d'instance lock\n");
        }
        if (k < 16) w->klock[k].n = 0, w->klock[k].active = 0, w->klock[k].state = 0, w->klock[k].idx = -1;
    }
    if (o->type == 350 && (int32_t)(o - w->obj) == w->sbox)   /* its init 0x45f8e0 and reset 0x45f930 */
        w->box_vy = w->box_slide = 0, w->box_fall = w->box_ground = 0;
    if (o->type == 60) {   /* the ctor 0x46c570 lists it, the init 0x46c6c0 clears its leaves, the reset 0x46c700 its
                            * state and +0x18c; SetTypeInstance's tail attaches it again where it is */
        Plant *pl = plant_of(&w->plants, (int32_t)(o - w->obj));
        if (!pl) pl = plant_add(&w->plants, (int32_t)(o - w->obj));
        if (!pl) fprintf(stderr, "No more DreamPlant than %d. Increase e_MaxDreamPlant.\n", PLANT_MAX);
        else {
            int32_t slot = pl->slot;
            memset(pl, 0, sizeof *pl);
            pl->slot = slot;
            pl->leaf[0] = pl->leaf[1] = -1;
            pl->scale = 1.0f;
        }
    }
    if (o->type == 110) {   /* the ctor 0x45c4a0 makes it the holder ([0x558638]), the reset (slot 1) clears it */
        if (!w->dial) w->dial = malloc(sizeof *w->dial);
        if (w->dial) dialog_reset(w->dial, (int32_t)(o - w->obj));
    }
    if (o->type == 210) {   /* the ctor 0x45bbe0 makes it [0x558618]; its init (slot 1) 0x45bcd0 clears it */
        w->lf.self = (int32_t)(o - w->obj);
        w->lf.obj[0] = w->lf.obj[1] = w->lf.obj[2] = -1;
        w->lf.n = 0, w->lf.on = w->lf.sparked = 0;
    }
    /* +0x128 (copied from the instance by 0x4342e0, so earlier bits stay): the player 0x61 (0x4506d0), types 100 and
     * 101 0x60 (their init 0x462230), type 111 0x60 (0x45e3d0) */
    if (o->type == 1) o->look |= 0x61, o->shadow_n = 1, o->shadow_a = 0, o->shadow_b = 1;   /* 0x450708 */
    else if (o->type == 100 || o->type == 101 || o->type == 111) o->look |= 0x60;
    int off = o->type == 1 ? 0x38 : o->type == 100 ? 0x44 : o->type == 101 ? 0x40 : 0;
    if (!off || o->model < 0 || !w->astate) return;
    const char *f = app_ani(w->level, off);
    if (f) obj_set_ani(w, o, ani_get(w, f));
    if (!(o->ctl = malloc(sizeof *o->ctl))) return;
    if (o->type == 1) {
        anim_ctl_init(o->ctl, player_anims, sizeof player_anims / sizeof player_anims[0]);
        InsAnimState *ps = &w->astate[o->model][o->inst];   /* her blender: 0x4348d0, then 0x441e70 (0x4506d0) */
        if (!ps->blend) ps->blend = ani_blend_new(w->ins.model[o->model].nnode);
        if (ps->blend) {
            const AniAuto *t;
            uint32_t n;
            player_autos(w->level, &t, &n);
            ani_blend_autos(ps->blend, t, n);
        }
        player_init(&w->player, w->early_save);   /* the ctor 0x4505a0, then the start 0x4513c0 */
        player_owned_init(&w->player, w->level_index, w->difficulty);
        player_start(&w->player);
        w->player_slot = (int32_t)(o - w->obj);
        w->her_model = o->model, w->her_inst = o->inst;
        {   /* her ctor's 0x48b1a0 (30 rand()), then the start's 0x48b540 (25), both about her +0xc then */
            const float *at = w->ins.model[o->model].inst[o->inst].pos;
            flutter_ctor(&w->flutter, at);
            flutter_start(w, at);
        }
        w->logged_req = -2;
        const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
        w->player_id = in->id;
        memcpy(w->player.pos, in->pos, sizeof w->player.pos);   /* +0x240 */
        {   /* her start 0x4513c0 from the ctor: the snap 0x451690 to the Ways made before her (the init's 1200s so
             * far: Garden's, none on Level_02), +0x414 (the ctor's minus her +0x40 axis when there is none) and her
             * facing from it, which 0x450cb0's camera restart reads (player_begin) */
            Mat34 im;
            instance_rows(in, im.m);
            float dir[3] = { -im.m[0][1], -im.m[1][1], -im.m[2][1] };
            player_way_snap(&w->ways, w->player.pos, dir);
            player_start_frame(&w->player);
            player_face(&w->player, dir);
        }
        memcpy(w->cam_target, w->player.pos, sizeof w->cam_target);   /* 0x450854, 0x4514f8: her +0x2d0, which the
                                                                        * init's 526 reads before her start (MG_05) */
        w->player_started = 0;
    } else
        anim_ctl_init(o->ctl, flyer_anims, sizeof flyer_anims / sizeof flyer_anims[0]);
    anim_ctl_post(o->ctl, 0);
}

/* The CSTM events' listeners (inst+0x30 slot 0, FORMAT_ANI.md §2.4), as far as they touch the port: the faces (type
 * 7) and the rand() a footstep draws (type 1, rand() % (b - a + 1) for its sound: 0x41ffc0).
 * - the player's 0x454be0: 0 a sound, 1 a footstep unless a type-310 lock is active (0x467c80; the locks start
 *   inactive and only a collected bonus activates one), 6 her wade's step (0x48c180, docs/PARTICLE.md §32), 7 her
 *   face (0x47c5b0), the others 0x44a9b0;
 * - the characters' 0x44a9b0 (types 100..102): 0 a sound, 1 a footstep, 5 a random texture frame (none in the data);
 * - type 200's 0x4620d0: 7 its face, the others to the player's listener (0x456be0 -> 0x44cab0(0)).
 * Plain instances never run the window: their slot 5 is empty (and their listener a pure call) */
typedef struct {
    World *w;
    Obj *o;
    int32_t anim;            /* the object's +0xd4 */
} EvCtx;

static float rec_f(const AniEvent *e, int k)
{
    float f = 0;
    if (e->rec && e->nrec >= 4u * (k + 1)) memcpy(&f, e->rec + 4 * k, 4);
    return f;
}

static void obj_pos(const Obj *o, float p[3])   /* the instance's +0xc */
{
    p[0] = o->rows[0][3], p[1] = o->rows[1][3], p[2] = o->rows[2][3];
}

/* a footstep {a, b, volume, pitch, min}: sound a + rand() % (b - a + 1) (0x41ffc0); the player's 2D (0x45ef00), a
 * character's 3D at its position with that min distance (0x45ef80) */
static void footstep(const AniEvent *e, const Obj *o)
{
    int32_t a, b;
    if (!e->rec || e->nrec < 8) return;
    memcpy(&a, e->rec, 4);
    memcpy(&b, e->rec + 4, 4);
    int32_t n = b - a + 1, r = n != 0 ? (int32_t)crt_rand() % n : 0;
    if (e->nrec < (o ? 20u : 16u)) return;
    float p[3];
    if (o) obj_pos(o, p);
    snd_play((uint32_t)(a + r), o ? p : NULL, rec_f(e, 4), rec_f(e, 2), rec_f(e, 3), 0, 0);
}

/* type 0 {sound, volume, ., ., pitch, min}: the player's 2D, a character's 3D */
static void ev_sound(const AniEvent *e, const Obj *o)
{
    int32_t id;
    if (!e->rec || e->nrec < (o ? 24u : 20u)) return;
    memcpy(&id, e->rec, 4);
    float p[3];
    if (o) obj_pos(o, p);
    snd_play((uint32_t)id, o ? p : NULL, rec_f(e, 5), rec_f(e, 1), rec_f(e, 4), 0, 0);
}

static void on_event(void *user, const AniEvent *e)
{
    EvCtx *c = user;
    World *w = c->w;
    Obj *o = c->o;
    if (w->animlog)
        fprintf(w->animlog, "EV %d %u %d %.4f %u\n", g_facetime, (uint32_t)(o - w->obj), e->clip, e->time, e->type);
    if (o->type >= 100 && o->type <= 102) {
        if (e->type == 1) footstep(e, o);
        else if (e->type == 0) ev_sound(e, o);
        return;
    }
    if (o->type == 200 && e->type == 7) {
        if (o->face && e->nrec >= 12) face_event(o->face, e->rec, c->anim);
        return;
    }
    if (e->type == 1) footstep(e, NULL);
    else if (e->type == 0) ev_sound(e, NULL);
    else if (e->type == 6 && w->part && e->rec && e->nrec >= 4) {   /* 0x454c47: 0x48c180(her, mask) */
        int32_t r;
        memcpy(&r, e->rec, 4);
        uint32_t mask = r != 0 ? 1u << 25 : 1u << 26, seed0 = crt_rand_seed();
        float at[3] = { 0, 0, 0 };
        int ok = part_wade_step(w->part, mask, at);
        if (w->animlog)
            fprintf(w->animlog, "WSTEP %d mask=%x node=%d seed=%u,%u at=%.9g,%.9g,%.9g\n", g_facetime, mask, ok, seed0,
                    crt_rand_seed(), at[0], at[1], at[2]);
    }
    else if (e->type == 7 && w->player_slot >= 0) {
        Obj *p = &w->obj[w->player_slot];
        if (p->face && p->model >= 0 && e->nrec >= 12)
            face_event(p->face, e->rec, w->astate[p->model][p->inst].slot[0]);
    }
}

/* slot 5 (0x456c10, the characters' 0x44a730, the player's 0x451b70) after the pose: 0x435200. The original runs it
 * for the objects posed this frame (+0x64); the viewer, which has no game camera, for every attached one */
static void obj_events(World *w, Obj *o, InsAnimState *st, int32_t frame)
{
    EvCtx c = { w, o, st->slot[0] };
    anim_events(st, frame - w->nskip, on_event, &c);   /* frames, not VM times: a --vm-gaps frame spans its gap */
}

/* Slot 62 of types 100/101, 0x4629f0, from their step when their sphere (+0xc, twice the radius) is in the camera's
 * view: for each player (0x5349b4) the cylinders' test 0x43c0e0 (the NPC's +0xc, radius +0x1b0 and height +0x1a8, 25
 * and 25 on Level_03's five; her +0xc, her radius +0x188 (50) and height +0x190 x +0x60 (170) both x 0.8, 0x4bd29c):
 * within the radii's sum in xz and each one's base below the other's top. Then her slot 36, the hurt, with the hit
 * {npc, 0, her +0xc - its +0xc normalized, ..., kind 0}: kind 0 pushes her back from her facing, so the direction is
 * not read. It runs every step of the contact; the hurt refuses it while the push or the lock runs */
#define NPC_RADIUS 25.0f
#define NPC_HEIGHT 25.0f
static void npc_contact(World *w, Obj *o)
{
    if (w->player_slot < 0) return;
    const float *a = o->npc->pos, *b = w->player.pos;
    float rb = (float)(50.0f * 0.8f), hb = (float)(170.0f * 0.8f), r = NPC_RADIUS + rb;
    float dx = a[0] - b[0], dz = a[2] - b[2];
    float d2 = dz * dz + dx * dx;
    if (!(d2 < r * r) || !((float)(NPC_HEIGHT + a[1]) > b[1]) || !((float)(hb + b[1]) > a[1])) return;
    player_hurt(w, 0, (int32_t)(o - w->obj));
}

/* Type 102's slot 62, 0x463310, from the step's camera test (its sphere: twice its radius, 400): once (+0x418), for
 * each player, her xz distance from it, sqrt(dz dz + dx dx), under its radius (+0x1b0, 200) plus hers (+0x188 x 0.8,
 * 40): her slot 36 with the hit {it, 0, her +0xc - its +0xc normalized, ..., kind 4, -1}, which makes her loss of
 * kind 4 (player_loss: the spin about it); then +0x418 = 1 and +0x414 = its speed +0x1c8, which slot 58 gives the
 * follower from then on, 500 a second less each step */
static void twister_contact(World *w, Obj *o)
{
    Npc *n = o->npc;
    if (n->hit || w->player_slot < 0) return;
    const float *b = w->player.pos;
    float rb = (float)(50.0f * 0.800000012f);   /* her slot 39 x 0x4bd29c */
    float dx = b[0] - n->pos[0], dz = b[2] - n->pos[2];
    float d = sqrtf((float)(dz * dz) + (float)(dx * dx));
    if (w->animlog)
        fprintf(w->animlog, "TWC %d %u her=%.9g,%.9g,%.9g pos=%.9g,%.9g,%.9g d=%.9g\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), b[0], b[1], b[2], n->pos[0], n->pos[1], n->pos[2], d);
    if (!((float)(n->radius + rb) > d)) return;
    player_hurt(w, 4, (int32_t)(o - w->obj));
    n->hit = 1;                  /* 0x46348f */
    n->slow = n->speed_max;      /* +0x414 = +0x1c8 */
}

/* An NPC's step 0x462470 (src/npc.c), for a shown one: the follower and the turn, then 0x413ab0 at its point 20
 * up (12.5 up for a flying one, which slot 49 re-cells last) and the matrix 0x463b80. Hidden at the end of its path
 * with sub-id 47 (0x4638f0: detached, the fade snapped to 1). --anim-log writes its state first, as tools/npccmp.py
 * reads the original's at the step's start */
static void npc_tick(World *w, Obj *o, float now, int32_t t)
{
    Npc *n = o->npc;
    uint32_t slot = (uint32_t)(o - w->obj);
    if (w->animlog) {
        const float *sc = w->ins.model[o->model].inst[o->inst].scale;
        float f[3];
        for (int r = 0; r < 3; r++) f[r] = sc[1] != 0 ? o->rows[r][1] / sc[1] : o->rows[r][1];
        fprintf(w->animlog, "NPC %d %u %.3f %.3f %.3f %.4f %d %d %.3f %.3f 0 %d %.4f %.4f %.4f\n", t, slot, n->pos[0],
                n->pos[1], n->pos[2], n->turn.b, n->on_path ? n->i : -1, n->on_path ? n->j : -1,
                n->on_path ? n->speed : 0, n->on_path ? n->wait : 0, n->on_path, f[0], f[1], f[2]);
        if (w->npc_logx)
            fprintf(w->animlog, "NPCX %d %u %.9g %.9g %.9g %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %d %.9g\n",
                    t, slot, n->pos[0], n->pos[1], n->pos[2], n->on_path ? n->i : -1, n->on_path ? n->j : -1,
                    n->on_path ? n->speed : 0, n->on_path ? n->wait : 0, n->turn.a, n->turn.a_to, n->turn.a_vel,
                    n->turn.b, n->turn.b_to, n->turn.b_vel, n->on_path ? n->looped : 0, n->on_path, w->fdt);
    }
    if (n->bfly) {   /* 0x4624aa: in the butterfly mode, 0x462e10 in place of the follower, the turn, the cell and the
                      * tests: the fade snapped to 1 (slot 29), its butterflies about the mesh's point, with the game's
                      * dt of the frame before, into list 4 with type 302's. Then 0x4625fb: the loop stopped, no chatter */
        o->clear = o->clear_to = 1;
        FlutterQuad q[FLUTTER_NPC_N];
        flutter_npc_fly(n->bug, n->mesh_pos, n->spread, w->vip_dt, now, q);
        for (int k = 0; k < FLUTTER_NPC_N && g_nareaq < AREAQ_MAX; k++) g_areaq[g_nareaq++] = q[k];
        if (w->animlog)
            fprintf(w->animlog, "NPCBF %d %u seed=%u %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", t, slot, crt_rand_seed(),
                    n->bug[0].pos[0], n->bug[0].pos[1], n->bug[0].pos[2], n->bug[0].off[0], n->bug[0].off[1],
                    n->bug[0].off[2], n->bug[0].timer);
        if (n->loop_on) {   /* 0x462655: 0x456240(0x34, self) */
            n->loop_on = 0;
            snd_event_stop(0x34, o);
        }
        return;
    }
    NpcHost h = { w, now, o };
    if (w->npc_speed > 0 && n->on_path) n->speed_max = w->npc_speed;
    if (n->twister) {   /* type 102's step 0x4634c0, before the base step */
        if (!n->fx_on) {   /* its first: the whirlwind (0x493000) at its +0x3fc about +0x408, and sound 0x1f */
            n->fx_on = 1;
            memcpy(n->fx_pos, n->pos, sizeof n->fx_pos);
            n->fx_up[0] = 0, n->fx_up[1] = 1.0f, n->fx_up[2] = 0;
            uint32_t seed0 = crt_rand_seed();
            if (w->part) part_twister(w->part, (int32_t)slot, n->fx_h, n->fx_r, n->fx_c);
            snd_event(0x1f, o, n->pos);   /* 0x456200(0x1f, it) */
            if (w->animlog)
                fprintf(w->animlog, "TWFX %d %u seed=%u pos=%.9g,%.9g,%.9g a=%.9g,%.9g,%.9g\n", t, slot, seed0,
                        n->fx_pos[0], n->fx_pos[1], n->fx_pos[2], n->fx_h, n->fx_r, n->fx_c);
        }
        if (n->hit) {   /* +0x414 -= +0x2ac x 500, not under 0 */
            n->slow = n->slow - (float)(w->fdt * 500.0f);   /* 0x4bd4f4 */
            if (n->slow < 0) n->slow = 0;
        }
    }
    if (npc_step(n, w->fdt, npc_floor, npc_carry, &h)) {
        obj_detach(w, slot);
        o->clear = o->clear_to = 1;
        o->gone = 1;
        n->hidden = 1;   /* 0x4638f0 */
    } else {
        npc_recell(w, o, n->flying ? 12.5f : 20.0f);
        npc_rows(w, o, 1);
        if (n->twister) {
            if (cam_sees(w, n->pos, 2 * n->radius)) twister_contact(w, o);   /* slot 62 0x463310 */
        } else if (cam_sees(w, n->pos, 2 * NPC_RADIUS)) npc_contact(w, o);   /* 0x46257e; else +8 &= 0x7f */
        npc_volumes(w, o, now);   /* 0x4625b7; a hide jumps past it (0x462565) */
    }
    if (n->twister) {   /* 0x46356b..: +0x3fc = +0xc, +0x41c counted down to 0; its class word's sub-kind 4 (0x80)
                         * skips the loop and the chatter (0x4625fb) */
        memcpy(n->fx_pos, n->pos, sizeof n->fx_pos);
        if (n->kill > 0) n->kill--;
        if (w->animlog)
            fprintf(w->animlog, "TW %d %u pos=%.9g,%.9g,%.9g hid=%d hit=%d slow=%.9g kill=%d i=%d j=%d spd=%.9g\n", t,
                    slot, n->pos[0], n->pos[1], n->pos[2], n->hidden, n->hit, n->slow, n->kill, n->on_path ? n->i : -1,
                    n->on_path ? n->j : -1, n->on_path ? n->speed : 0);
        return;
    }
    /* 0x4625fb, after the hide too: the loop and the chatter. Only a listed NPC steps (class_tick), and slot 18
     * (npc_unlisted) stops the loop of one that leaves the list. The chatter's timer drops by the game's dt
     * [0x55a110] (0x4630b6), which the walk reads before 0x487a70 stores it: the frame before's, as the swarm's and
     * the bird's calls (Level_07's bursts at the original's frames under --vm-frames) */
    if (npc_loop_start(n)) snd_event(0x34, o, n->pos);
    int32_t ev = npc_chatter(n, w->vip_dt);
    if (ev >= 0) snd_event(ev, o, n->pos);
}

/* 0x4149d0 (from 0x4026a0): each object that was in the last list and is not in this one gets slot 18; an NPC's
 * (0x4626b0) stops its loop. Slot 17, for one that comes in, does nothing for them. A loop is on only for an NPC
 * stepped while listed, or before the first list (the ticks ahead of it), so every NPC out of this list with its
 * loop on gets it */
static void npc_unlisted(World *w)
{
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if (!o->npc || o->stamp == w->stamp || !o->npc->loop_on) continue;
        o->npc->loop_on = 0;
        snd_event_stop(0x34, o);
    }
}

/* The classes' share of a tick (dt = 1/100 s). Types 100 and 101 step along their NpcPath (npc_tick) and post the
 * request 0x462940 picks (slot 51 from their tick 0x463a90): 0, or 1 / 2 when flying at height 0. The
 * player's request comes from src/player.c: the scripts' walks, standing and her idle fidgets (FORMAT_ANI.md §9);
 * the original runs it once a rendered frame, the viewer once a tick. Then the controller runs. npc_only: the NPCs'
 * share alone (the walk at time 0, script_run) */
/* 0x4372c0(0, out, idx): mask 0 matches every marker node, so the idx-th of the model's list; its two points through
 * the node's posed matrix. 0 = no such marker */
static int obj_marker_pts(World *w, const Obj *o, float now, uint32_t idx, float p0[3], float p1[3])
{
    if (o->model < 0) return 0;
    const InsModel *md = &w->ins.model[o->model];
    if (idx >= md->nmarker) return 0;
    uint32_t nd = md->marker[idx];
    const InsNode *n = &md->node[nd - 1];
    if (n->npoints < 2 || !md->pt || n->first_pt + 2 > md->npt) return 0;
    int anim;
    float frame;
    if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);   /* slot 3 (1) (0x43732e) */
    obj_pose(w, o, now, &anim, &frame);
    const float (*m)[4] = w->pose[nd].m;
    float *q[2] = { p0, p1 };
    for (int k = 0; k < 2; k++) {
        const float *v = md->pt[n->first_pt + k];
        for (int r = 0; r < 3; r++)
            q[k][r] = (float)(((double)v[2] * m[r][2] + (double)v[0] * m[r][0]) + (double)m[r][1] * v[1] + m[r][3]);
    }
    return 1;
}

/* 0x4372c0(0, out, idx)'s first point alone (a marker of one point is enough there) */
static int obj_marker_pt(World *w, const Obj *o, float now, uint32_t idx, float p[3])
{
    if (o->model < 0) return 0;
    const InsModel *md = &w->ins.model[o->model];
    if (idx >= md->nmarker) return 0;
    uint32_t nd = md->marker[idx];
    const InsNode *n = &md->node[nd - 1];
    if (n->npoints < 1 || !md->pt || n->first_pt + 1 > md->npt) return 0;
    int anim;
    float frame;
    if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);   /* slot 3 (1) (0x43732e) */
    obj_pose(w, o, now, &anim, &frame);
    const float (*m)[4] = w->pose[nd].m;
    const float *v = md->pt[n->first_pt];
    for (int r = 0; r < 3; r++)
        p[r] = (float)(((double)v[2] * m[r][2] + (double)v[0] * m[r][0]) + (double)m[r][1] * v[1] + m[r][3]);
    return 1;
}

/* 0x4b31a0 on a leaf's soft press: its new frame, then the reset (slot 2) with the leaf posed there. A leaf without
 * one (the original's "Leafs for Dream plant must be physics object") takes the rows as they are */
static void leaf_frame(World *w, int32_t slot, const float rows[3][4], float now)
{
    Obj *o = &w->obj[slot];
    if (o->model < 0) return;
    if (!o->soft) {
        memcpy(o->rows, rows, sizeof o->rows);
        o->placed = 1;
        return;
    }
    soft_place(o->soft, rows);
    Mat34 rest;
    int a;
    float f;
    memcpy(rest.m, rows, sizeof rest.m);
    obj_pose_at(w, o, &rest, now, &a, &f);
    soft_reset(o->soft, &w->ins.model[o->model], w->pose);
}

static void plant_set_rows(World *w, const Plant *p)
{
    Obj *o = &w->obj[p->slot];
    plant_rows(p, o->rows);
    o->placed = 1;
}

/* 0x46c720: the plant and both leaves detached */
static void plant_detach(World *w, const Plant *p)
{
    obj_detach(w, (uint32_t)p->slot);
    for (int k = 0; k < 2; k++)
        if (p->leaf[k] >= 0) obj_detach(w, (uint32_t)p->leaf[k]);
}

/* 0x46d280, outfit 4's bob: the leaf of marker rev ? 2 : 1 is set 75 (1 - cos(6.28 bob)) below its marker, bob
 * going round at 0.3 a second; then the first leaf is re-celled with the plant's scale */
static void plant_bob(World *w, Plant *p, float dt, float now)
{
    int32_t leaf = p->rev ? p->leaf[0] : p->leaf[1];
    double b = (double)dt * 0.30000001192092896 + p->bob;
    p->bob = (float)b;
    if (b > 1.0) p->bob = (float)(b - 1.0);
    float p0[3], p1[3], rows[3][4];
    if (!obj_marker_pts(w, &w->obj[p->slot], now, p->rev ? 2 : 1, p0, p1)) return;
    float y = p0[1];
    plant_leaf_rows(p0, p1, p->scale, rows);
    rows[1][3] = (float)(cos((double)p->bob * 6.28000020980835) * 75.0f - 75.0f + y);
    leaf_frame(w, leaf, (const float (*)[4])rows, now);
    if (p->leaf[0] >= 0) {
        Obj *l = &w->obj[p->leaf[0]];
        float q[3];
        for (int r = 0; r < 3; r++) q[r] = l->soft ? l->soft->rows[r][3] : l->rows[r][3];
        obj_detach(w, (uint32_t)p->leaf[0]);
        obj_attach_at(w, (uint32_t)p->leaf[0], q);
    }
}

/* The tick of each dream plant (slot 6 0x46ca10, from the objects' walk 0x402990 after her update), before the fade
 * tick, which it ends with (0x456920). Not while a type 310 runs (0x467c80, not ported). +0x190 counts its age; its
 * mesh masks +0x150 follow her outfit. State 1 (1.5 s): it grows (plant_grow) and each leaf is put at a marker of
 * the plant (rev ? 2, 3 : 0, 1), turned along it, re-celled there with the plant's scale and fade; then state 2, and
 * the three can be stood on (+8 bit 0x40 cleared). State 2 (plant_hold s, or until the walls at +0x180 touch something
 * but the plant and its leaves: 0x414e10, radius 150, 300 up): then state 3, or 4 with outfit 2, and +0x190 = the
 * hold + 1.5; outfit 1 detaches the leaves (with sparkles 0x49a330). State 3 (1 s): +0x78 = t, the leaves' too.
 * State 4 (3.5 s): the plant and one leaf fade from 2.5 s, the other leaf in the first second. At the end it and
 * its leaves are detached. Not ported: outfit 4's ray from its bobbing leaf (0x46ceb2), which ends state 2 */
static void plant_tick_all(World *w, float dt, float now)
{
    for (int i = 0; i < w->plants.n; i++) {
        Plant *p = &w->plants.p[i];
        if (!p->state || p->slot < 0) continue;
        Obj *o = &w->obj[p->slot];
        Obj *l[2] = { p->leaf[0] >= 0 ? &w->obj[p->leaf[0]] : NULL, p->leaf[1] >= 0 ? &w->obj[p->leaf[1]] : NULL };
        if (w->animlog) {   /* tools/plantcmp.py: as the previous tick left it */
            fprintf(w->animlog, "PLANT %d %d %d %.4f %.4f %.4f %.4f %d %.3f %.3f %.3f %.4f %.4f %.4f", (int)frame_t(w, now),
                    p->slot, p->state, p->t, p->age, p->scale, o->clear, o->sector, p->pos[0], p->pos[1], p->pos[2],
                    p->axis[0][0], p->axis[0][1], p->axis[0][2]);
            for (int k = 0; k < 2; k++) {
                const Obj *q = l[k];
                const float (*r)[4] = q ? (q->soft ? (const float (*)[4])q->soft->rows : (const float (*)[4])q->rows) : NULL;
                fprintf(w->animlog, " %d %.4f %d %.3f %.3f %.3f", q ? p->leaf[k] : -1, q ? q->clear : 0.0f,
                        q ? q->sector : -1, r ? r[0][3] : 0.0f, r ? r[1][3] : 0.0f, r ? r[2][3] : 0.0f);
            }
            fputc('\n', w->animlog);
        }
        p->age = (float)((double)dt + p->age);
        o->mask = plant_mask(w->outfit);
        for (int k = 0; k < 2; k++)
            if (l[k]) l[k]->mask = plant_leaf_mask(w->outfit);
        switch (p->state) {
        case 1: {   /* 0x46cac7 */
            p->t = (float)((double)dt + p->t);
            p->scale = plant_grow(p->t);
            /* the markers come from the pose 0x4372c0 asks for (slot 3 with 1), which still has the matrix of the
             * last frame's scale: the leaves lag the plant by a frame (seen live) */
            for (int k = 0; k < 2; k++) {
                float p0[3], p1[3], rows[3][4];
                if (!obj_marker_pts(w, o, now, (p->rev ? 2u : 0u) + (uint32_t)k, p0, p1)) {
                    fprintf(stderr, "Not GameTag for leaf %d not in dream plant\n", k + 1);
                    continue;
                }
                if (!l[k]) continue;
                plant_leaf_rows(p0, p1, p->scale, rows);
                leaf_frame(w, p->leaf[k], (const float (*)[4])rows, now);
                obj_detach(w, (uint32_t)p->leaf[k]);
                obj_attach_at(w, (uint32_t)p->leaf[k], p0);
            }
            plant_set_rows(w, p);
            if (p->t >= 1.5f) {   /* 0x46cd9d */
                p->state = 2;
                p->t = 0;
                o->gone = 0;
                for (int k = 0; k < 2; k++)
                    if (l[k]) l[k]->gone = 0;
                p->bob = 0;
            }
            break;
        }
        case 2: {   /* 0x46cdea */
            o->gone = 1;   /* 0x46cdea: +8 bit 0x40 for the wall test, then cleared, whatever it was */
            for (int k = 0; k < 2; k++)
                if (l[k]) l[k]->gone = 1;
            float push[3];
            int hit = wall_test(w, p->probe, 150.0f, 300.0f, 0, now, NULL, push);
            o->gone = 0;
            for (int k = 0; k < 2; k++)
                if (l[k]) l[k]->gone = 0;
            p->t = (float)((double)dt + p->t);
            float hold = plant_hold(w->outfit);
            if (w->outfit == 4) plant_bob(w, p, dt, now);
            if (p->t >= hold || hit) {
                if (w->outfit == 2) p->state = 4;
                else {
                    p->state = 3;
                    if (w->outfit == 1)
                        for (int k = 0; k < 2; k++)
                            if (l[k]) obj_detach(w, (uint32_t)p->leaf[k]);
                }
                p->t = 0;
                p->age = (float)((double)hold + 1.5f);
            }
            break;
        }
        case 3:   /* 0x46d01a */
            p->t = (float)((double)dt + p->t);
            if (w->outfit == 4) plant_bob(w, p, dt, now);
            o->clear = o->clear_to = p->t;   /* +0x78 = t, slot 28 (4), slot 29 (+0x78, 0) */
            o->clear_rate = 4;
            for (int k = 0; k < 2; k++)
                if (l[k]) l[k]->clear = p->t;
            if (p->t >= 1.0f) {
                p->state = 0;
                p->t = 0;
                plant_detach(w, p);
            }
            break;
        case 4: {   /* 0x46d0ac */
            p->t = (float)((double)dt + p->t);
            double f = (double)p->t - 2.5f;
            if (f < 0) f = 0;
            o->clear = o->clear_to = (float)f;
            o->clear_rate = 4;
            Obj *a = p->rev ? l[1] : l[0], *b = p->rev ? l[0] : l[1];
            int32_t as = p->rev ? p->leaf[1] : p->leaf[0];
            if (b) b->clear = o->clear;
            if (a) {
                if (p->t > 1.0f) {
                    obj_detach(w, (uint32_t)as);
                    a->clear = 1.0f;
                } else
                    a->clear = p->t;
            }
            if (p->t >= 3.5f) {
                p->state = 0;
                p->t = 0;
                plant_detach(w, p);
            }
            break;
        }
        }
    }
}

/* tool 1's use (src/tool.c tool_use) against the world */
static int tool_probe(World *w, float now, float pos[3], float at[3], float dir[3])
{
    float d[3];
    float y50 = (float)((double)pos[1] + 50.0f);   /* 0x48398c, before the Way query moves pos */
    if (!way_query(&w->ways, pos, d, 0, at, dir)) return 0;
    at[1] = y50;
    GelFloor f;
    floor_query(w, at, now, &f);   /* 0x4816b0: down from (x, y + 50, z); no floor keeps that height */
    double h = (f.type == 0 || f.type == 1 ? (double)at[1] : (double)at[1] - f.dist) + 20.0f;
    at[1] = (float)h;
    if (f.type == 3) return 0;   /* 0x4839c3: on an object */
    if (!(fabs((double)y50 - h) <= 200.0f)) return 0;
    float push[3];
    if (wall_test(w, at, 150.0f, 300.0f, 0, now, NULL, push)) return 0;   /* 0x414e10(at, 150, 300, 0, 0, 0) */
    memcpy(pos, at, 3 * sizeof *at);   /* 0x483a21: room; pos becomes the point 20 up */
    at[1] = (float)((double)at[1] - 20.0f);
    return 1;
}


static void tool_plant(World *w, float now, const float at[3], const float b[3], const float probe[3], int rev)
{
    Plant *p = plant_pick(&w->plants);
    if (!p) return;
    if (p->leaf[0] < 0 || p->leaf[1] < 0) {   /* 0x46c9f6 */
        fprintf(stderr, "No physical leafs assigned to the dream plant...\n");
        return;
    }
    Obj *o = &w->obj[p->slot];
    plant_detach(w, p);
    plant_start(p, at, b, probe, rev);
    plant_set_rows(w, p);
    obj_attach(w, (uint32_t)p->slot);   /* 0x413ab0(0) */
    o->clear = o->clear_to = 0;   /* +0x78 = 0, slot 28 (4), slot 29 (0, 0) */
    o->clear_rate = 4;
    o->gone = 1;
    for (int k = 0; k < 2; k++) {
        Obj *l = &w->obj[p->leaf[k]];
        l->clear = 0;
        l->gone = 1;
    }
    o->moves = 1;   /* 0x46c9b5: +8 |= 0x20, the plant on the dynamic list (its leaves have it since message 360) */
    if (w->part) part_sparkle(w->part, at);   /* 0x493ce0 */
    snd_event(9, o, p->pos);   /* 0x483f2d */
    if (w->animlog)
        fprintf(w->animlog, "PLANTED %d %d %.3f %.3f %.3f %.4f %.4f %.4f %.3f %.3f %.3f %d\n",
                (int)frame_t(w, now), p->slot, at[0], at[1], at[2], b[0], b[1], b[2], probe[0], probe[1],
                probe[2], rev);
}

typedef struct {
    World *w;
    Obj *me;
    InsAnimState *st;
    const InsModel *md;
    float now;
} ToolCtx;

static int tc_probe(void *c, float p[3], float a[3], float d[3])
{
    ToolCtx *t = c;
    return tool_probe(t->w, t->now, p, a, d);
}
static int tc_have(void *c) { return plant_pick(&((ToolCtx *)c)->w->plants) != NULL; }
static void tc_plant(void *c, const float a[3], const float b[3], const float p[3], int r)
{
    ToolCtx *t = c;
    tool_plant(t->w, t->now, a, b, p, r);
}
static double tc_len(void *c)
{
    ToolCtx *t = c;
    return anim_ctl_len(t->me->ctl, t->st, t->md, 29, 0);
}
static void tc_post(void *c, int32_t req) { anim_ctl_post(((ToolCtx *)c)->me->ctl, req); }
static void tc_sound(void *c, int32_t id) { (void)c; snd_event(id, NULL, NULL); }

/* ---- tool 2, the StrawberryBox (src/tool.c tool_box, docs/TOOLS.md §8) ---- */

/* the box's position +0xc and matrix live in its rows (placed); the .ins placement until the first use */
static float *box_pos(World *w, Obj *o)
{
    if (!o->placed) {
        instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
        o->placed = 1;
    }
    (void)w;
    static float p[3];
    for (int r = 0; r < 3; r++) p[r] = o->rows[r][3];
    return p;
}

static void box_set(World *w, Obj *o, const float p[3], float scale, int axes)
{
    if (axes && w->player_slot >= 0) {   /* her +0x34, +0x40, +0x4c (her scale is 1) */
        Mat34 m;
        obj_base(w, &w->obj[w->player_slot], &m);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) o->rows[r][c] = (float)((double)m.m[r][c] * scale);
    }
    for (int r = 0; r < 3; r++) o->rows[r][3] = p[r];
}

/* 0x46d5e0(p, out): the nearest lock whose radius +0x240 is more than its distance from p; out = its position, and
 * it lights up for the frame (0x46d6a0: +0x23c, its glow +0x16c forced to 1; lock_tick). 0 = none */
static int lock_find(World *w, const float p[3], float out[3])
{
    float best = 1e20f;
    int k = -1;
    for (int i = 0; i < w->nlock; i++) {
        const Obj *l = &w->obj[w->lock[i]];
        if (l->model < 0) continue;
        float q[3];
        for (int r = 0; r < 3; r++) q[r] = l->placed ? l->rows[r][3] : w->ins.model[l->model].inst[l->inst].pos[r];
        double dx = (double)p[0] - q[0], dy = (double)p[1] - q[1], dz = (double)p[2] - q[2];
        float d = (float)sqrt((dz * dz + dy * dy) + dx * dx);
        if (d < best && w->lock_r[i] > d) best = d, k = i;
    }
    if (k < 0) return 0;
    const Obj *l = &w->obj[w->lock[k]];
    for (int r = 0; r < 3; r++) out[r] = l->placed ? l->rows[r][3] : w->ins.model[l->model].inst[l->inst].pos[r];
    w->lock_lit[k] = 1;   /* 0x46d6a0 */
    w->lock_glow[k].forced = 1.0f, w->lock_glow[k].forced_on = 1;
    if (w->animlog) fprintf(w->animlog, "LOCKLIT %d %d\n", w->vm ? w->vm->time : 0, w->lock[k]);
    return 1;
}

/* her walk direction +0x674 normalized, and 100 along it, back with +0x29f */
static float box_ahead(const Player *p, float d[3])
{
    double x = p->walk_dir[0], y = p->walk_dir[1], z = p->walk_dir[2];
    double len = sqrt((y * y + x * x) + z * z);
    if (len > 0) x *= 1.0 / len, y *= 1.0 / len, z *= 1.0 / len;
    d[0] = (float)x, d[1] = (float)y, d[2] = (float)z;
    return (float)((p->reverse ? -1.0f : 1.0f) * 100.0f);
}

static int tc_box_have(void *c) { return ((ToolCtx *)c)->w->sbox >= 0; }
static int tc_box_out(void *c)
{
    World *w = ((ToolCtx *)c)->w;
    return w->sbox >= 0 && w->obj[w->sbox].sector >= 0;
}

/* 0x483332: a lock near her, or the ray from 25 above her feet to 100 ahead meets nothing (0x4ec1f0 = 0) */
static int tc_box_room(void *c)
{
    ToolCtx *t = c;
    World *w = t->w;
    const Player *p = &w->player;
    float out[3], d[3];
    if (lock_find(w, p->pos, out)) return 1;
    float s = box_ahead(p, d);
    float a[3] = { p->pos[0], (float)((double)p->pos[1] + 25.0f), p->pos[2] };
    float b[3] = { (float)((double)s * d[0] + p->pos[0]), (float)((double)s * d[1] + p->pos[1] + 25.0f),
                   (float)((double)s * d[2] + p->pos[2]) };
    GelRay r;
    ray_test(w, a, b, t->now, &r);
    return r.type == 0;
}

static void box_reset(World *w)   /* the box's slot 2 0x45f930 */
{
    Obj *o = &w->obj[w->sbox];
    obj_detach(w, (uint32_t)w->sbox);
    o->gone = 0;   /* the base reset 0x456840 */
    w->box_fall = w->box_ground = 0;
    w->box_vy = w->box_slide = 0;
    if (w->box_con.col >= 0) {   /* 0x45f959: off its button, by the plain unpress 0x449cb0 */
        if (w->vm) eko_col_unpress(w->vm, (uint32_t)w->box_con.col, w->ins.model[o->model].inst[o->inst].id);
        if (w->animlog) fprintf(w->animlog, "BCOL %d reset %u\n", w->vm ? w->vm->time : 0, (uint32_t)w->box_con.col);
        w->box_con.col = -1;
    }
    plat_reset(&w->box_con);
}

static void tc_box_take(void *c)
{
    box_reset(((ToolCtx *)c)->w);
}

static void tc_box_fade(void *c, float dt)   /* 0x483812 */
{
    World *w = ((ToolCtx *)c)->w;
    Obj *o = &w->obj[w->sbox];
    o->clear = (float)((double)dt + o->clear);
    if (!(o->clear < 1.0f)) obj_detach(w, (uint32_t)w->sbox);
}

/* 0x483538: at a lock (tool 2 picked), else 100 ahead of her, raised to the floor under the ceiling 50 above it
 * (0x415f20 up, then 0x4169e0) when that floor is higher; then 50 up, less 125 (1 - u^2), scale u + 0.2 sin(12.56
 * u), u = 1 - t / 2; +0x78 = 0, attached with her axes */
static void tc_box_grow(void *c, float t, int tool2, float floor[3])
{
    ToolCtx *x = c;
    World *w = x->w;
    Obj *o = &w->obj[w->sbox];
    float p[3];
    memcpy(p, box_pos(w, o), sizeof p);
    if (!(tool2 && lock_find(w, w->player.pos, p))) {
        float d[3], s = box_ahead(&w->player, d);
        for (int r = 0; r < 3; r++) p[r] = (float)((double)s * d[r] + w->player.pos[r]);
        float y0 = p[1];
        p[1] = (float)((double)p[1] + 50.0f);
        uint8_t g = o->gone;
        o->gone = 1;   /* +8 bit 0x40: not its own floor */
        float up[3] = { p[0], (float)((double)p[1] + 100000.0f), p[2] };   /* 0x415f20(p, (0, 1, 0)): a half line */
        GelRay r;
        ray_test(w, p, up, x->now, &r);
        if (r.type != 0 && r.type != 1) p[1] = (float)(((double)r.frac * 100000.0f - 1.0f) + p[1]);
        GelFloor f;
        floor_query(w, p, x->now, &f);
        p[1] = y0;
        if (f.height > p[1]) p[1] = (float)((((double)f.height - y0) + y0) + 1.0f);
        o->gone = g;
    }
    memcpy(floor, p, sizeof p);   /* 0x4836f9: the throw's a */
    p[1] = (float)((double)p[1] + 50.0f);
    double u = 1.0 - (double)t * 0.5f;
    float w1 = (float)(1.0 - u);
    float scale = (float)(sin(u * 12.5600004196167) * 0.2f + u);
    double u2 = 1.0 - w1;
    p[1] = (float)((double)p[1] - (1.0 - u2 * u2) * 125.0f);
    o->clear = 0;
    obj_detach(w, (uint32_t)w->sbox);
    box_set(w, o, p, scale, 1);
    obj_attach(w, (uint32_t)w->sbox);   /* 0x413ab0(0), +0x64 = -1 */
}

static void tc_box_end(void *c)   /* 0x483889 */
{
    World *w = ((ToolCtx *)c)->w;
    Obj *o = &w->obj[w->sbox];
    if (w->contact == w->sbox) w->contact = -1, plat_reset(&w->plat);   /* her contact +0x314 (0x4b6aa0) */
    float p[3];
    memcpy(p, box_pos(w, o), sizeof p);
    obj_detach(w, (uint32_t)w->sbox);
    box_set(w, o, p, 1.0f, 1);
    obj_attach(w, (uint32_t)w->sbox);
    w->box_fall = 1;   /* 0x45fd50 */
}

static void tc_box_at(void *c, float out[3])
{
    World *w = ((ToolCtx *)c)->w;
    memcpy(out, box_pos(w, &w->obj[w->sbox]), 3 * sizeof *out);
}

static double tc_box_len(void *c)
{
    ToolCtx *t = c;
    return anim_ctl_len(t->me->ctl, t->st, t->md, 32, 0);
}

/* ---- tool 3, the dream wand (src/wand.c, docs/TOOLS.md §9): the world side of the table 0x534d48 ---- */

static Obj *wand_obj(World *w, int32_t slot)
{
    return slot >= 0 && (uint32_t)slot < w->ins.nslots && w->obj[slot].model >= 0 ? &w->obj[slot] : NULL;
}

static int wh_pos(void *c, int32_t slot, float out[3])
{
    World *w = c;
    Obj *o = wand_obj(w, slot);
    if (!o) return 0;
    for (int r = 0; r < 3; r++) out[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
    return 1;
}
static int wh_attached(void *c, int32_t slot)
{
    Obj *o = wand_obj(c, slot);
    return o && o->sector >= 0;
}
static float *wh_clear(void *c, int32_t slot)
{
    Obj *o = wand_obj(c, slot);
    return o ? &o->clear : NULL;
}
/* +0x64 within 5 frames: posed by slot 3, which the frame's list and cull decide. Taken as attached and not hidden by
 * the sequence (a --time run draws no frame per tick, so the cull's answer is not there) */
static int wh_posed(void *c, int32_t slot)
{
    World *w = c;
    Obj *o = wand_obj(w, slot);
    return o && o->sector >= 0 && !(w->wand_hide && !wand_shown(w, slot));
}
static int wh_kind(void *c, int32_t slot)   /* the class word +0x164 (vtable slot 8) */
{
    Obj *o = wand_obj(c, slot);
    if (!o || o->type == 0xFFFFFFFFu) return WAND_PLAIN;
    if (o->type == 100 || o->type == 101) return WAND_NPC;   /* 2 | 0x60 */
    if (o->type == 326) return WAND_T326;                    /* 5 | 0x80 (0x460640) */
    return WAND_OTHER;
}
/* 0x456100 on the replacement (0x455b20's third argument, at 0x455bf5): none gives 0; then no class word (the base
 * instance's slot 8 0x472f20 returns 0), class 0 sub 0 or class 4 sub 0x40 give 1. The class words as the table
 * 0x534d48 of the original shows them at 4 s (tools/wandcmp.py's TABLE lines, Level_07 96 entries, Level_08 65):
 * types 0, 22, 27 and 150 give 1, types 20, 23 and 170 give 0; the others' (NPCs 2 | 0x60, type 326 5 | 0x80, the
 * rest not measured) are taken as 0 */
static int wand_simple(World *w, int32_t other)
{
    const Obj *o = wand_obj(w, other);
    if (!o) return 0;
    switch (o->type) {
    case 0xFFFFFFFFu: case 0: case 22: case 27: case 150: return 1;
    default: return 0;
    }
}
/* +0x58..+0x60: the matrix's columns rescaled (the rows hold the scale, src/view.c obj_base) */
static void wh_scale(void *c, int32_t slot, const float s[3])
{
    World *w = c;
    Obj *o = wand_obj(w, slot);
    if (!o) return;
    if (!o->placed) instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
    o->placed = 1;
    for (int k = 0; k < 3; k++) {
        double n = sqrt((double)o->rows[0][k] * o->rows[0][k] + (double)o->rows[1][k] * o->rows[1][k] +
                        (double)o->rows[2][k] * o->rows[2][k]);
        if (n <= 0) continue;
        for (int r = 0; r < 3; r++) o->rows[r][k] = (float)(o->rows[r][k] / n * s[k]);
    }
}
static void wand_scale_of(World *w, int32_t slot, float s[3])
{
    Obj *o = wand_obj(w, slot);
    s[0] = s[1] = s[2] = 1;
    if (!o) return;
    if (!o->placed) {
        memcpy(s, w->ins.model[o->model].inst[o->inst].scale, 3 * sizeof *s);
        return;
    }
    for (int k = 0; k < 3; k++)
        s[k] = (float)sqrt((double)o->rows[0][k] * o->rows[0][k] + (double)o->rows[1][k] * o->rows[1][k] +
                           (double)o->rows[2][k] * o->rows[2][k]);
}
static void wh_detach(void *c, int32_t slot)
{
    if (wand_obj(c, slot)) obj_detach(c, (uint32_t)slot);
}
static void wh_appear(void *c, int32_t slot)   /* slot 29 (1, snap), slot 28 (4), slot 29 (0), 0x413ab0(0), bit 0x20 */
{
    Obj *o = wand_obj(c, slot);
    if (!o) return;
    o->clear = o->clear_to = 1;
    o->clear_rate = 4;
    o->clear_to = 0;
    obj_detach(c, (uint32_t)slot);
    obj_attach(c, (uint32_t)slot);
    o->moves = 1;
}
static void wh_grown(void *c, int32_t slot)   /* +0xac = 0, +0xc4 = 1, slot 3 (1), +8 bit 0x20 off */
{
    Obj *o = wand_obj(c, slot);
    if (o) o->moves = 0;
}
static void wh_gone(void *c, int32_t slot)
{
    Obj *o = wand_obj(c, slot);
    if (o) o->gone = 1;
}
/* the wand's conversion of a type 326, 0x4608c0: state 4 for 0.5 s, +8 bit 0x40 */
static void wh_t326(void *c, int32_t slot)
{
    Obj *o = wand_obj(c, slot);
    if (!o) return;
    o->t326.state = 4;
    o->t326.timer = 0.5f;
    o->gone = 1;
}

/* the NPC's slot 63 0x462c80, the butterfly mode (docs/NPC.md §5.5): the fade snapped to 1 (slot 29), its clip's
 * speed 0 (0x434930) and its controller stopped (+0x32c slot 6), +0x2fa = 1, three butterflies about it (18 rand()),
 * then slot 60 0x462ff0: the list's current object let go (0x461d80) and the next one current */
static void wh_npc_convert(void *c, int32_t slot)
{
    World *w = c;
    Obj *o = wand_obj(w, slot);
    if (!o || !o->npc) return;
    Npc *n = o->npc;
    if (n->mesh < 0) fprintf(stderr, "pas de mesh de papillon associ\xc3\xa9 %x\n", (unsigned)slot);
    o->clear = o->clear_to = 1;
    n->bfly = 1;
    uint32_t seed0 = crt_rand_seed();
    flutter_npc_start(n->bug, n->pos);
    int32_t ob = n->list_i >= 0 && n->list_i < 5 ? n->list[n->list_i] : -1;
    if (ob >= 0) {
        NpcHost h = { w, w->wand_now, o };
        npc_carry(&h, ob, 1);
        if (++n->list_i >= n->nlist) n->list_i = 0;   /* 0x463015 */
    }
    if (w->animlog)
        fprintf(w->animlog, "NPCBFLY %d %d seed=%u mesh=%d spread=%.9g at=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0,
                slot, seed0, n->mesh, n->spread, n->mesh_pos[0], n->mesh_pos[1], n->mesh_pos[2]);
}
static int wh_tip(void *c, float out[3])   /* the wand (kind 1, +0xc80) where her slot 4 put it; marker 1 not read */
{
    World *w = c;
    int32_t s = w->tools.ctl[1].obj;
    if (wh_pos(w, s, out)) return 1;
    memcpy(out, w->player.pos, 3 * sizeof *out);
    return 1;
}
static double wh_clip_len(void *c, int32_t clip)
{
    World *w = c;
    if (w->player_slot < 0) return 0;
    Obj *o = &w->obj[w->player_slot];
    if (!o->ctl || !w->astate) return 0;
    return anim_ctl_len(o->ctl, &w->astate[o->model][o->inst], &w->ins.model[o->model], clip, 0);
}
static void wh_post(void *c, int32_t req)
{
    World *w = c;
    if (w->player_slot >= 0 && w->obj[w->player_slot].ctl) anim_ctl_post(w->obj[w->player_slot].ctl, req);
}
static void wh_blend(void *c, float t)
{
    World *w = c;
    if (w->player_slot < 0 || !w->astate) return;
    Obj *o = &w->obj[w->player_slot];
    InsAnimState *st = &w->astate[o->model][o->inst];
    if (st->blend) ani_blend_start(st->blend, t, w->wand_now);
}
static void wh_layer(void *c, float t)   /* 0x45523b: {1, 0, t, +0xd4, 1016, 29} into 0x4423c0 */
{
    World *w = c;
    if (w->player_slot < 0 || !w->astate) return;
    Obj *o = &w->obj[w->player_slot];
    InsAnimState *st = &w->astate[o->model][o->inst];
    AniLayer l = { 1.0f, 0.0f, t, st->slot[0], 1016, 29 };
    ani_blend_layer(st->blend, &l);
}
static void wh_sound(void *c, int32_t id) { (void)c; snd_event(id, NULL, NULL); }
static void wh_sound_stop(void *c, int32_t id) { (void)c; snd_event_stop(id, NULL); }
static float wh_fov(void *c) { return cam_fov(&((World *)c)->camera); }
static void wh_set_fov(void *c, float f) { cam_set_fov(&((World *)c)->camera, f); }
static int32_t wh_rand(void *c) { (void)c; return (int32_t)crt_rand(); }

/* --wand-hud-replay, a test: tools/wandhudcmp.py's WHG lines of the original; at each of their ticks the HUD takes the
 * original's clock (its frame's, [0x50d174]+0x20, 0.01 to 0.1 s ahead of the VM's), which turns the spirals */
static int wand_hud_replay_load(World *w, const wchar_t *path)
{
    FILE *f = _wfopen(path, L"r");
    if (!f) return -1;
    char ln[8192];
    int cap = 0;
    while (fgets(ln, sizeof ln, f)) {
        int32_t t;
        const char *c = strstr(ln, " clock="), *q = strstr(ln, " herq=");
        if (strncmp(ln, "WHG ", 4) || sscanf(ln + 4, "%d", &t) != 1 || !c || !q) continue;
        if (w->nwhrep == cap) {
            cap = cap ? cap * 2 : 256;
            void *n = realloc(w->whrep, (size_t)cap * sizeof *w->whrep);
            if (!n) break;
            w->whrep = n;
        }
        w->whrep[w->nwhrep].t = t;
        w->whrep[w->nwhrep].clock = (float)atof(c + 7);
        if (sscanf(q + 6, "%f,%f", &w->whrep[w->nwhrep].x, &w->whrep[w->nwhrep].y) == 2) w->nwhrep++;
    }
    fclose(f);
    return 0;
}

/* what tool 3's HUD reads of the frame (0x48d060, [0x50d174]+0x20, [0x55a110], [0x4ec378]); its lists emptied */
static void wand_hud_in(World *w, float now, int32_t t)
{
    WandHud *h = &w->whud;
    wandhud_clear(h);
    h->bank = w->have_text ? &w->bank : NULL;
    h->clock = now;
    h->dt = w->vip_dt;   /* [0x55a110] in her update: the frame before's */
    h->screen_aspect = 0.75f, h->tan_k = h->cover = 1;
    if (w->aspect_hw > 0 && w->aspect_hw != 0.75f) {
        float sx, sy, bx, by;
        screen_tan(w, 90, &sx, &sy);
        box_tan(w, 90, &bx, &by);
        h->screen_aspect = by / bx, h->tan_k = bx, h->cover = sx / bx;   /* tan(90 / 2) = 1 */
    }
    for (int i = w->nwhrep - 1; i >= 0; i--)   /* the last frame of the tick, as the original's lines keep */
        if (w->whrep[i].t == t) {
            h->clock = w->whrep[i].clock;
            break;
        }
    /* her feet +0x240 (slot 38), 100 up, through 0x413790 to 640 x 480: camera 0's holder, as the frame will draw
     * it (--time runs its ticks before any frame) */
    if (!cam_live(&w->camera)) return;
    const CamHolder *ch = cam_cur(&w->camera);
    const float *f = w->player.pos;
    float d[3] = { f[0] - ch->eye[0], (float)((double)f[1] + 100.0) - ch->eye[1], f[2] - ch->eye[2] };
    float r[3], u[3], fw[3];
    camera_axes(atan2f(ch->f[0], ch->f[2]), asinf(ch->f[1] > 1 ? 1 : ch->f[1] < -1 ? -1 : ch->f[1]), r, u, fw);
    float x = d[0] * r[0] + d[1] * r[1] + d[2] * r[2], y = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
    float z = d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2];
    float tx, ty;
    box_tan(w, ch->fov, &tx, &ty);
    if (z > 0 && tx > 0) h->her[0] = (x / (z * tx) + 1) * 320, h->her[1] = (1 - y / (z * ty)) * 240;
}

/* --anim-log: the HUD's pictures of the tick, as tools/wandhudcmp.py reads the original's lists (WH3: a quad of list
 * 4 in 640 x 480 and depth, its image, vertex count and colour, then x,y,d,u,v of each vertex; WH2: a 2D sprite,
 * 0x457c10's arguments) */
static void wand_hud_log(World *w, int32_t t)
{
    const WandHud *h = &w->whud;
    if (!h->nq && !h->ns) return;
    fprintf(w->animlog, "WHG %d idx=%d tan=%.5f asp=%.5f pulse=%.4f slide=%.4f blink=%.4f on=%d st=%d clock=%.4f her=%.2f,%.2f\n",
            t, h->idx, h->tanh, h->aspect, h->pulse, h->slide, h->blink, h->blink_on, w->player.wand_state, h->clock,
            h->her[0], h->her[1]);
    for (int i = 0; i < h->nq; i++) {
        const WhQuad *q = &h->q[i];
        fprintf(w->animlog, "WH3 %d %d img=%d n=%d c=%08x", t, i, q->img, q->n, q->n ? h->v[q->first].c : 0);
        for (int k = 0; k < q->n; k++) {
            const WhVert *v = &h->v[q->first + k];
            fprintf(w->animlog, " %.2f,%.2f,%.0f,%.4f,%.4f", v->x, v->y, v->d, v->u, v->v);
        }
        fputc('\n', w->animlog);
    }
    for (int i = 0; i < h->ns; i++) {
        const WhSprite *s = &h->s[i];
        fprintf(w->animlog, "WH2 %d %d sprite=%d x=%.2f y=%.2f sx=%.4f sy=%.4f c=%08x flag=%x\n", t, i, s->sprite, s->x,
                s->y, s->sx, s->sy, s->c, s->flag);
    }
}

/* --anim-log: the glows after tool 3's use (tools/wandpartcmp.py). GLOW: an entry lit or fading, its clocks, pulse and
 * light. GLOWQ: the quads made, in order */
static void glow_log(World *w, int32_t t)
{
    for (int i = 0; i < w->wand.n; i++) {
        const WandObj *e = &w->wand.e[i];
        if (!(e->glow > 0) && !e->fading && w->player.wand_near != i) continue;
        fprintf(w->animlog, "GLOW %d %d obj=%d ph=%.4f c1=%.4f c2=%.4f pu=%.4f gl=%.4f tm=%.4f fd=%d fw=%.4f\n", t, i,
                e->obj, e->phase, e->clk1, e->clk2, e->pulse, e->glow, e->timer, e->fading, e->fade_wait);
    }
    for (int k = 0; k < g_nglow; k++) {
        const Particle *q = &g_glowq[k];
        fprintf(w->animlog, "GLOWQ %d %d img=%d kind=%d pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%02x%02x%02x%02x uv=%d\n",
                t, k, q->img, q->kind, q->pos[0], q->pos[1], q->pos[2], q->size, q->ang, q->rgba[0], q->rgba[1],
                q->rgba[2], q->rgba[3], q->uv);
    }
}

/* camera 0's eye [0x55a118] from its holder, as the frame will draw it (--time runs its ticks before any frame) */
static int wh_eye(void *c, float out[3])
{
    World *w = c;
    if (!cam_live(&w->camera)) return 0;
    memcpy(out, cam_cur(&w->camera)->eye, 3 * sizeof *out);
    return 1;
}
static void wh_glow(void *c, const Particle *q)
{
    (void)c;
    if (g_nglow < GLOW_MAX) g_glowq[g_nglow++] = *q;
}

static WandHost wand_host(World *w)
{
    WandHost h = { w, wh_pos, wh_attached, wh_clear, wh_posed, wh_kind, wh_scale, wh_detach, wh_appear, wh_grown,
                   wh_gone, wh_npc_convert, wh_t326, wh_tip, wh_clip_len, wh_post, wh_blend, wh_layer, wh_sound, wh_sound_stop, wh_fov,
                   wh_set_fov, wh_rand, NULL, w->part, wh_eye, wh_glow, w->wand_now, w->vm ? w->vm->time : 0 };
    return h;
}

/* 0x455b20(obj, a, other) from message 1111 (1110: no other), and the inits of types 100/101 (0x462230, a = 0) and
 * 326 (0x460640, a = 2) */
static void wand_register(World *w, int32_t obj, int32_t a, int32_t other)
{
    if (!wand_obj(w, obj)) return;
    if (other >= 0 && !wand_obj(w, other)) other = -1;
    WandHost h = wand_host(w);
    float s[3];
    wand_scale_of(w, other, s);
    int i = wand_add(&w->wand, &h, obj, a, other, wand_simple(w, other), s);
    if (i >= 0 && w->obj[obj].type == 326) w->wand.e[i].height = 150.0f;   /* 0x4606a0: 0x48e680(150) */
    if (i < 0)
        fprintf(stderr, "Too many DreamConvertibleObject\n");
    else if (w->animlog)   /* as tools/wandcmp.py's TABLE lines of the original: index, object, other, a, simple */
        fprintf(w->animlog, "WANDADD %d %d %d %d %d\n", w->wand.n - 1, obj, other, a, w->wand.e[w->wand.n - 1].simple);
}

/* ---- tool 4, the butterfly (src/tool.c tool_ride, docs/TOOLS.md §10): +0xc00, message 334 ---- */

static int rh_have(void *c)
{
    World *w = ((ToolCtx *)c)->w;
    return w->bfly >= 0 && w->obj[w->bfly].model >= 0;
}
static double rh_len(void *c, int32_t r)
{
    ToolCtx *t = c;
    return anim_ctl_len(t->me->ctl, t->st, t->md, r, 0);
}
static void rh_sound_stop(void *c, int32_t id) { (void)c; snd_event_stop(id, NULL); }
static void rh_mount(void *c)   /* 0x48017e */
{
    ToolCtx *t = c;
    World *w = t->w;
    Obj *o = &w->obj[w->bfly];
    if (w->astate)   /* 0x435d70(obj, 1, 1000, 1000, 1000, 1000): clip 1000 of MocapChb, looped */
        anim_play(&w->astate[o->model][o->inst], &w->ins.model[o->model], t->now, 1.0f, 1000, 1000, 1000, 1000);
    if (t->st->blend) ani_blend_start(t->st->blend, 0.2f, t->now);   /* 0x442390 on her instance's +0x90 */
    o->clear = o->clear_to = 0.95f;   /* slot 29 (0.95, 1): at once */
    o->clear_rate = 0.5f;             /* slot 28 */
    o->clear_to = 0.75f;              /* slot 29 (0.75, 0) */
}
static void rh_leave(void *c)   /* 0x48009d */
{
    World *w = ((ToolCtx *)c)->w;
    Obj *o = &w->obj[w->bfly];
    o->clear_rate = 0.5f;
    o->clear_to = 1.0f;
}
static void rh_gone(void *c)   /* 0x47ff01 */
{
    World *w = ((ToolCtx *)c)->w;
    obj_detach(w, (uint32_t)w->bfly);
}
/* 0x49ba20(her +0xc, 100, 250, up) (docs/PARTICLE.md §30). --anim-log: RIDEFX t up x y z draws */
static void rh_fx(void *c, int up)
{
    ToolCtx *t = c;
    World *w = t->w;
    if (!w->part) return;
    uint32_t d0 = crt_rand_seed();
    part_ride_fx(w->part, w->player.pos, 100.0f, 250.0f, up);
    if (w->animlog)
        fprintf(w->animlog, "RIDEFX %d %d %.9g %.9g %.9g seed=%u,%u\n", (int)frame_t(w, t->now), up, w->player.pos[0],
                w->player.pos[1], w->player.pos[2], d0, crt_rand_seed());
}
static void rh_tex(void *c)   /* 0x47fe84: inst+0x120 > 0: entry 0 in mode 7 at frame +0xc0c (0 from the ctor) */
{
    World *w = ((ToolCtx *)c)->w;
    Obj *o = &w->obj[w->bfly];
    if (o->tex.n) o->tex.e[0].mode = 7, o->tex.e[0].frame = 0;
}

/* 0x452e13, the end of her update 0x451e10 in the flight (+0xbfc = 2): the butterfly at her +0xc with her axes +0x34,
 * +0x40, +0x4c (its own scale +0x58 kept), +0x134 = 0xff808080, and attached there (0x413ab0) */
static void ride_place(World *w)
{
    if (w->player.ride != 2 || w->bfly < 0 || w->player_slot < 0 || !w->player_started) return;
    Obj *o = &w->obj[w->bfly];
    if (o->model < 0) return;
    float s[3];
    wand_scale_of(w, w->bfly, s);
    const float *f = w->player.face;
    const float ax[3][3] = { { f[2], 0, -f[0] }, { -f[0], 0, -f[2] }, { 0, 1, 0 } };
    obj_detach(w, (uint32_t)w->bfly);
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) o->rows[r][k] = (float)((double)ax[k][r] * s[k]);
        o->rows[r][3] = w->player.pos[r];
    }
    o->placed = 1;
    o->color = 0x808080;
    obj_attach(w, (uint32_t)w->bfly);
}

/* ---- type 320, the swarm (src/swarm.c, docs/TOOLS.md §6), and her hurt (0x453c70, docs/PLAYER_MOVE.md §13) ---- */

static Obj *swarm_obj(World *w, int32_t slot)
{
    return slot >= 0 && (uint32_t)slot < w->ins.nslots && w->obj[slot].model >= 0 ? &w->obj[slot] : NULL;
}
static Obj *sw_placed(World *w, int32_t slot)   /* the class places it from now on: its rows from the .ins first */
{
    Obj *o = swarm_obj(w, slot);
    if (o && !o->placed) instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
    if (o) o->placed = 1;
    return o;
}
static int sw_get(void *c, int32_t slot, float p[3])   /* +0xc: column 3 of its rows */
{
    Obj *o = sw_placed(c, slot);
    if (!o) return 0;
    obj_pos(o, p);
    return 1;
}
static void sw_set(void *c, int32_t slot, const float p[3])
{
    Obj *o = sw_placed(c, slot);
    if (o) o->rows[0][3] = p[0], o->rows[1][3] = p[1], o->rows[2][3] = p[2];
}
static void sw_axes(void *c, int32_t slot, const float x[3], const float y[3], const float z[3])
{
    World *w = c;
    float s[3];
    wand_scale_of(w, slot, s);   /* +0x58..+0x60, from the rows as they are */
    Obj *o = sw_placed(w, slot);
    if (!o) return;
    const float *ax[3] = { x, y, z };
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 3; k++) o->rows[r][k] = (float)((double)ax[k][r] * s[k]);
}
static void sw_attach(void *c, int32_t slot) { if (swarm_obj(c, slot)) obj_attach(c, (uint32_t)slot); }
static void sw_detach(void *c, int32_t slot) { if (swarm_obj(c, slot)) obj_detach(c, (uint32_t)slot); }
static void sw_fly(void *c, int32_t slot)   /* 0x435d70(obj, 2, 1000, 1000, 1000, 1000) */
{
    World *w = c;
    Obj *o = swarm_obj(w, slot);
    if (o && w->astate)
        anim_play(&w->astate[o->model][o->inst], &w->ins.model[o->model], w->sw_now, 2.0f, 1000, 1000, 1000, 1000);
}
static void sw_sound(void *c, int32_t id, int32_t slot)
{
    World *w = c;
    Obj *o = swarm_obj(w, slot);
    float p[3] = { 0, 0, 0 };
    if (o) obj_pos(o, p);
    snd_event(id, o, o ? p : NULL);
}
static void sw_sound_stop(void *c, int32_t id, int32_t slot) { snd_event_stop(id, swarm_obj(c, slot)); }
static const float *sw_feet(void *c) { return ((World *)c)->player.pos; }
static void sw_catch_mode(void *c, int on)
{
    World *w = c;
    player_catch_mode(&w->player, on);
    if (w->animlog) fprintf(w->animlog, "CATCHMODE %d %d\n", w->vm ? w->vm->time : 0, on);
}

/* 0x480210, the ride's end when she is hurt: the butterfly detached, +0xbfc = +0x280 = 0, the jumper reset and
 * dropped from where she is (0x44d030(0)), sound 1 stopped */
static void ride_end(World *w)
{
    if (w->bfly >= 0) obj_detach(w, (uint32_t)w->bfly);
    w->player.ride = 0;
    w->player.jump_hold = 0;
    w->player.jump.fly = 0;
    player_jump_reset(&w->player);
    player_jump_drop(&w->player, 0);
    snd_event_stop(1, NULL);
}

/* [0x5593e4], which the seeds' ctor sets on the levels 1, 5, 10 and 12 (MG_01, MG_03, MG_05, MG_06) */
static int mini_game(int level) { return level == 1 || level == 5 || level == 10 || level == 12; }

/* The queries of a dropped seed's flight (src/collect.c seed_fly) */
typedef struct { World *w; float now; } SeedCtx;

static int seed_ray(void *user, const float a[3], const float b[3], float *ny)
{
    SeedCtx *c = user;
    GelRay r;
    ray_test(c->w, a, b, c->now, &r);
    *ny = r.plane[1];   /* 0x4ec1e4 */
    return r.type == 2 || r.type == 3;
}

static int seed_way(void *user, float pos[3], float dir[3], float point[3])
{
    SeedCtx *c = user;
    return way_query(&c->w->ways, pos, dir, 1, point, NULL);
}

/* the seed's rows: its .ins axes, its position +0xc in column 3 */
static void seed_place(World *w, Obj *o)
{
    if (!o->placed) instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
    o->placed = 1;
    for (int r = 0; r < 3; r++) o->rows[r][3] = o->seed.pos[r];
}

/* --seed-replay, a test: the original's next SEED line for this slot ("SEED t slot x y z vx vy vz bounce", from
 * tools/seedcmp.py; on the mini-games "MGSEED t slot x y z vx vy vz", tools/mgseedcmp.py) gives the thrown seed its
 * speed and bounce, which follow the CRT rand the viewer does not draw as the original does */
static void seed_replay(World *w, int32_t slot, SeedFly *s)
{
    char ln[256];
    long at = ftell(w->seedrep);
    while (fgets(ln, sizeof ln, w->seedrep)) {
        int t, k;
        float x, y, z, v[3], b;
        if (sscanf(ln, "SEED %d %d %f %f %f %f %f %f %f", &t, &k, &x, &y, &z, &v[0], &v[1], &v[2], &b) != 9 &&
            (b = s->bounce, sscanf(ln, "MGSEED %d %d %f %f %f %f %f %f", &t, &k, &x, &y, &z, &v[0], &v[1], &v[2])) != 8)
            continue;
        if (k != slot) continue;
        memcpy(s->v, v, sizeof s->v);
        s->bounce = b;
        return;
    }
    fseek(w->seedrep, at, SEEK_SET);
}

/* 0x454cc0(n, dy) -> 0x465540(n, her feet + (0, 85, 0) + (0, dy, 0), in that order; the hurt's dy 0, a long fall's 50): the last n seeds taken (at most the count) go back out
 * and the count drops by n. The Way nearest that point (0x46ec10, forward) gives where they start, at the point's
 * height, and their direction; with no Way the original reads its stack, the port starts them at the point with no
 * direction. The floor under the start (0x4169e0) gives their bounce. Each seed, the last taken first, is thrown
 * (0x465630, seed_throw) with its index % 5 as the steer's count, attached there (0x413ab0) and shown at once
 * (+0x78 = 0); +8 bit 0x20 puts it on the dynamic list; its sparkle 0x495270 draws 3 rand(). --anim-log: SEEDSDROP
 * time n count, then SEED time slot x y z vx vy vz bounce per seed (tools/seedcmp.py) */
static void seeds_drop(World *w, int32_t n, float dy, float now)
{
    if (n > w->coll.count) n = w->coll.count;
    Player *p = &w->player;
    float at[3] = { p->pos[0], (float)((double)(float)((double)p->pos[1] + PLAYER_HALF) + dy), p->pos[2] };
    float q[3] = { at[0], at[1], at[2] }, dir[3] = { 0, 0, 0 }, pt[3];
    if (!way_query(&w->ways, q, dir, 1, pt, NULL)) memcpy(pt, at, sizeof pt);
    pt[1] = at[1];
    GelFloor f;
    if (w->floor_stamp) floor_query(w, pt, now, &f);
    else f.height = pt[1];
    if (w->animlog) fprintf(w->animlog, "SEEDSDROP %d %d %d\n", w->vm ? w->vm->time : 0, n, w->coll.count - n);
    for (int32_t i = 0; i < n; i++) {
        int32_t k = w->coll.count - 1 - i;
        int32_t slot = k < COLLECT_MAX ? w->coll.list[k] : -1;
        if (slot < 0 || (uint32_t)slot >= w->ins.nslots || w->obj[slot].model < 0) {
            for (int j = 0; j < 5; j++) crt_rand();
            continue;
        }
        Obj *o = &w->obj[slot];
        obj_detach(w, (uint32_t)slot);   /* 0x413ab0(0) */
        memcpy(o->seed.pos, pt, sizeof pt);
        seed_place(w, o);
        obj_attach(w, (uint32_t)slot);
        seed_throw(&o->seed, pt, dir, f.height);
        if (w->seedrep) seed_replay(w, slot, &o->seed);
        o->seed.step = i % 5;
        o->clear = o->clear_to = 0;   /* slot 29 (0, 1) */
        o->moves = 1;
        if (w->animlog) fprintf(w->animlog, "PORB %d %d 0 seed=%u\n", w->vm ? w->vm->time : 0, slot, crt_rand_seed());
        part_orbit(w->part, pt, slot, 0);   /* 0x495270(pos, this): 3 particles, rand() % 0x200 each */
        if (w->animlog)
            fprintf(w->animlog, "SEED %d %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", w->vm ? w->vm->time : 0, slot,
                    pt[0], pt[1], pt[2], o->seed.v[0], o->seed.v[1], o->seed.v[2], o->seed.bounce);
    }
    w->coll.count -= n;
}

/* --give-seeds N, a test (tools/seedcmp.py): the first N attached seeds, by slot, put on the taken list as they are
 * (not detached), so that a hurt has seeds to drop; the tool writes the same objects into the original's list.
 * --anim-log: GIVE time n slot... */
static void give_seeds(World *w)
{
    if (w->animlog) fprintf(w->animlog, "GIVE %d %d", w->vm ? w->vm->time : 0, w->give_seeds);
    for (uint32_t i = 0; i < w->ins.nslots && w->give_seeds > 0 && w->coll.count < COLLECT_MAX; i++) {
        const Obj *o = &w->obj[i];
        if (o->type != 20 || o->model < 0 || o->sector < 0) continue;
        w->coll.list[w->coll.count++] = (int32_t)i;
        w->give_seeds--;
        if (w->animlog) fprintf(w->animlog, " %u", i);
    }
    if (w->animlog) fprintf(w->animlog, "\n");
}

/* slot 33 of the sphere classes, 0x466410: +0x175 = +0x174, +0x174 = 0, then detached (0x413b10). Clearing +0x174
 * (Obj.seen) is what turns its sparkles (0x495270) to their fade: without it they orbited the spot for good */
static void seed_end(World *w, Obj *o)
{
    o->seen = 0;
    obj_detach(w, (uint32_t)(o - w->obj));
}

/* type 20's tick 0x465400 while it flies (+0x178, not on the mini-games): 0x465830 (seed_fly); at 1 s left it fades
 * out in 1 s (slot 28 (1), slot 29 (1, 0)), at 0 it is detached (slot 33). Not re-celled as it moves.
 * --anim-log: SEEDFLY time slot x y z left */
static void seed_tick(World *w, Obj *o, float now, float dt)
{
    SeedCtx c = { w, now };
    SeedHost h = { &c, seed_ray, seed_way };
    int r = seed_fly(&o->seed, dt, &h);
    if (r & SEED_FADE) o->clear_rate = 1.0f, o->clear_to = 1.0f;
    if (r & SEED_END) seed_end(w, o);
    seed_place(w, o);
    if (w->animlog)
        fprintf(w->animlog, "SEEDFLY %d %d %.3f %.3f %.3f %.3f\n", (int)frame_t(w, now), (int)(o - w->obj),
                o->seed.pos[0], o->seed.pos[1], o->seed.pos[2], o->seed.left);
}

/* type 20's tick 0x465400 while it flies on the mini-games: 0x465dd0 (seed_mg_fly) from her +0xc, the object the
 * base tick last ran on ([0x50d110]; tools/mgseedcmp.py's anchor), its fade and end as seed_tick's.
 * --anim-log: MGFLY t slot x y z left anchor ax ay az */
static void seed_mg_tick(World *w, Obj *o, float now, float dt)
{
    const float *at = w->player_slot >= 0 ? w->player.pos : o->seed.pos;
    float a[3] = { at[0], at[1], at[2] };
    int r = seed_mg_fly(&o->seed, dt, a);
    if (r & SEED_FADE) o->clear_rate = 1.0f, o->clear_to = 1.0f;
    if (r & SEED_END) seed_end(w, o);
    seed_place(w, o);
    if (w->animlog)
        fprintf(w->animlog, "MGFLY %d %d %.3f %.3f %.3f %.4f %d %.3f %.3f %.3f\n", (int)frame_t(w, now),
                (int)(o - w->obj), o->seed.pos[0], o->seed.pos[1], o->seed.pos[2], o->seed.left, w->player_slot, a[0],
                a[1], a[2]);
}

/* --anim-log: the pool after its frame (tools/partcmp.py, tools/wandpartcmp.py). PART: list B's index, update, t,
 * centre, side, turn, colour, list, image, age, and a star's start and way out or a petal's centre, radius, turn and
 * speed or the smoke's way. PARTT: list T's timers. PARTM: list M with its matrix */
static void part_log(World *w, int32_t t)
{
    const ParticlePool *pp = w->part;
    if (w->ride.on)   /* [0x559aa0], [0x559ac0], which type 8's particles read, and the pool's dt (tools/wakecmp.py) */
        fprintf(w->animlog, "FX %d dir=%.5f,%.5f,%.5f pt=%.3f,%.3f,%.3f dt=%.6f\n", t, pp->ride_dir[0],
                pp->ride_dir[1], pp->ride_dir[2], pp->ride_pt[0], pp->ride_pt[1], pp->ride_pt[2], w->vip_dt);
    for (int i = 0; i < pp->nt; i++) {
        const PartTimer *p = &pp->tl[i];
        if (p->fn == PART_T_JET || p->fn == PART_T_SPIN) continue;   /* the gas jets' puffs: out/b123's trace check;
                                                                      * type 240's timers: out/b128's */
        fprintf(w->animlog, "PARTT %d %d fn=%d t=%.4f life=%.4f age=%.4f pos=%.2f,%.2f,%.2f start=%.2f,%.2f,%.2f "
                "target=%d na=%.4f ang=%.4f nb=%.4f\n", t, i, p->fn, p->t, p->life, p->age, p->pos[0], p->pos[1],
                p->pos[2], p->start[0], p->start[1], p->start[2], p->target, p->next_a, p->ang, p->next_b);
        if (p->fn == PART_T_HELIX)   /* tool 4's spirals (0x49bc30) */
            fprintf(w->animlog, "HELIX %d %d h=%.9g n=%d ax=%g r=%.9g,%.9g ph=%.9g top=%g foot=%.9g,%.9g,%.9g\n", t, i,
                    p->hx_h, p->hx_n, p->hx_ax[1], p->hx_r0, p->hx_r1, p->hx_ph, p->hx_top, p->pos[0], p->pos[1],
                    p->pos[2]);
        if (p->fn == PART_T_WADE) {   /* her wade's steps (0x48ba90): the step's point, then each ribbon's Q, corners */
            fprintf(w->animlog, "WRIB %d %d mask=%x on=%d img=%d at=%.9g,%.9g,%.9g", t, i, p->wd_mask, p->wd_on,
                    p->wd_img, p->wd_at[0], p->wd_at[1], p->wd_at[2]);
            for (int e = 0; e < 2 && p->wd_on; e++) {
                fprintf(w->animlog, " q=%.9g,%.9g,%.9g", p->wd_q[e][0], p->wd_q[e][1], p->wd_q[e][2]);
                for (int c = 0; c < 4; c++)
                    fprintf(w->animlog, " %.9g,%.9g,%.9g", p->wd_c[e][c][0], p->wd_c[e][c][1], p->wd_c[e][c][2]);
            }
            fputc('\n', w->animlog);
        }
        if (p->fn == PART_T_SHOE || p->fn == PART_T_SHIELD || p->fn == PART_T_BOUNCE)   /* the power-ups' FX */
            fprintf(w->animlog, "POWFX %d %d fn=%d on=%d pw=%.9g,%.9g,%.9g,%d u=%d col=%08x s=%.9g last=%.9g,%.9g,%.9g\n",
                    t, i, p->fn, p->pw_on, p->pw_a, p->pw_b, p->pw_c, p->pw_n, p->pw_u, p->pw_col, p->pw_s, p->last[0],
                    p->last[1], p->last[2]);
    }
    if (pp->scr.nv)   /* 0x495e00's splashes (the screen's) */
        for (int i = 0; i < pp->scr.n; i++) {
            const PartSplat *e = &pp->scr.e[i];
            fprintf(w->animlog, "SPLAT %d %d on=%d xy=%.9g,%.9g w=%.9g h=%.9g v=%.9g time=%.9g idx=%d\n", t, i, pp->scr.on,
                    e->x, e->y, e->w, e->h, e->v, e->time, e->idx);
        }
    for (int i = 0; i < pp->nb; i++) {
        const Particle *p = &pp->b[i];
        fprintf(w->animlog, "PART %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%02x%02x%02x%02x kind=%d "
                "img=%d age=%.4f", t, i, p->fn, p->t, p->pos[0], p->pos[1], p->pos[2], p->size, p->ang, p->rgba[0],
                p->rgba[1], p->rgba[2], p->rgba[3], p->kind, p->img, p->age);
        if (p->fn == PART_STAR) fprintf(w->animlog, " org=%.2f,%.2f,%.2f dir=%.4f,%.4f,%.4f", p->org[0], p->org[1],
                                        p->org[2], p->dir[0], p->dir[1], p->dir[2]);
        else if (p->fn == PART_PETAL || p->fn == PART_RIDE_SPARK)
            fprintf(w->animlog, " org=%.2f,%.2f,%.2f pr=%.4f phi=%.4f om=%.4f", p->org[0], p->org[1], p->org[2],
                    p->pr, p->phi, p->omega);
        else if (p->fn == PART_SMOKE || p->fn == PART_SMOKE_ADD)
            fprintf(w->animlog, " way=%.4f,%.4f,%.4f uv=%d", p->org[0], p->org[1], p->org[2], p->uv);
        else if (p->fn == PART_WAKE)
            fprintf(w->animlog, " dir=%.4f,%.4f,%.4f", p->org[0], p->org[1], p->org[2]);
        else if (p->fn == PART_MOTE || p->fn == PART_MOTE_ADD)
            fprintf(w->animlog, " phase=%.4f", p->phase);
        else if (p->fn == PART_LOSSFADE)
            fprintf(w->animlog, " owner=%d turn=%.4f way=%.0f,%.0f,%.0f", p->owner, p->phi, p->dir[0], p->dir[1],
                    p->dir[2]);
        else if (p->fn == PART_ORBIT || p->fn == PART_ORBIT_FADE)
            fprintf(w->animlog, " owner=%d phase=%.3f r=%.1f org=%.2f,%.2f,%.2f", p->owner, p->phase, p->pr, p->org[0],
                    p->org[1], p->org[2]);
        else if (p->fn == PART_SPIN_NEAR || p->fn == PART_SPIN_FAR)
            fprintf(w->animlog, " owner=%d idx=%d life=%.4f", p->owner, p->idx, p->life);
        else if (p->fn == PART_PICKBURST)
            fprintf(w->animlog, " org=%.2f,%.2f,%.2f phi=%.4f om=%.4f delay=%.4f launch=%d", p->org[0], p->org[1],
                    p->org[2], p->phi, p->omega, p->delay, p->launch);
        fputc('\n', w->animlog);
    }
    for (int i = 0; i < pp->nm; i++) {
        const PartMat *p = &pp->m[i];
        fprintf(w->animlog, "PARTM %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f rgba=%02x%02x%02x%02x kind=%d img=%d "
                "age=%.4f org=%.2f,%.2f,%.2f pr=%.4f phi=%.4f om=%.4f m=", t, i, p->fn, p->t, p->pos[0], p->pos[1],
                p->pos[2], p->size, p->rgba[0], p->rgba[1], p->rgba[2], p->rgba[3], p->kind, p->img, p->age,
                p->org[0], p->org[1], p->org[2], p->r, p->phi, p->omega);
        for (int k = 0; k < 9; k++) fprintf(w->animlog, k ? ",%.4f" : "%.4f", p->m[k]);
        fputc('\n', w->animlog);
    }
}

/* the pool's host (src/particle.c): an object's +0xc, her outfit, a common texture record's width */
static int ph_obj_pos(void *c, int32_t slot, float out[3]) { return wh_pos(c, slot, out); }
static int ph_outfit(void *c) { return ((World *)c)->outfit; }
static int ph_img_w(void *c, int img)
{
    World *w = c;
    return w->have_text && img >= 0 && (uint32_t)img < w->bank.nimg ? w->bank.img[img].w : 256;
}

static int ph_obj_seen(void *c, int32_t slot)
{
    World *w = c;
    return w->obj && slot >= 0 && (uint32_t)slot < w->ins.nslots && w->obj[slot].seen;
}
static int ph_frozen(void *c) { return ((World *)c)->wand_hide; }
static float *ph_obj_d2(void *c, int32_t slot)
{
    World *w = c;
    return w->obj && slot >= 0 && (uint32_t)slot < w->ins.nslots ? &w->obj[slot].pw_d2 : NULL;
}
static int ph_marker1(void *c, int32_t slot, int32_t idx, float p0[3], float p1[3])
{
    World *w = c;
    if (!w->obj || slot < 0 || (uint32_t)slot >= w->ins.nslots) return 0;
    return obj_marker_mask_pts(w, &w->obj[slot], w->vm ? vm_now(w, w->vm->time) : 0, 1, idx, p0, p1);
}
static float ph_power(void *c, int k)
{
    const Player *p = &((World *)c)->player;
    return ((World *)c)->player_slot < 0 ? 0.0f : k == 0 ? p->boost : k == 1 ? p->bounce : p->shield;
}
static int ph_her_pos(void *c, float out[3])
{
    World *w = c;
    if (w->player_slot < 0) return 0;
    memcpy(out, w->player.pos, 3 * sizeof *out);
    return 1;
}
/* 0x452ee0(0), 0x435360(mask, out, 2): the world matrix of her first mesh node whose N+0xc holds the mask, posed now */
static int ph_her_node(void *c, uint32_t mask, float m[3][4])
{
    World *w = c;
    if (w->player_slot < 0 || !w->obj) return 0;
    const Obj *me = &w->obj[w->player_slot];
    if (me->model < 0) return 0;
    const InsModel *md = &w->ins.model[me->model];
    int node = -1;
    for (uint32_t i = 0; i < md->nmesh && node < 0; i++)
        if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & mask) == mask)
            node = (int)md->mesh[i];
    if (node < 0) return 0;
    int a;
    float f;
    obj_pose(w, me, w->vm ? vm_now(w, w->vm->time) : 0, &a, &f);
    if (!w->pose) return 0;
    memcpy(m, w->pose[node].m, 12 * sizeof(float));
    return 1;
}
/* 0x423200 for camera 0, as 0x436060 (Game::Frame's 0x4025d0, before the pool's walk) gives it the holder's right
 * +0xc and up +0x18, its eye +0x30 and the scale (1 / tan(fov x pi / 360), that x the screen's width / height): the
 * view matrix's columns x and y. The port takes the game's 4:3 */
static int ph_view2(void *c, float m[2][4])
{
    World *w = c;
    if (!cam_live(&w->camera)) return 0;
    const CamHolder *ch = cam_cur(&w->camera);
    const float *e = ch->eye, *r = ch->r, *u = ch->u;
    float s0 = (float)(1.0 / tan((double)(ch->fov * 0.00872664619f)));   /* 0x4bbd9c, fptan, fdivr 1 */
    float s1 = 1.33333337f * s0;   /* fild / fidiv: 640 / 480 */
    float tx = -((r[1] * e[1] + r[0] * e[0]) + e[2] * r[2]);
    float ty = -((u[0] * e[0] + u[2] * e[2]) + u[1] * e[1]);
    for (int k = 0; k < 3; k++) m[0][k] = r[k] * s0, m[1][k] = u[k] * s1;
    m[0][3] = s0 * tx, m[1][3] = s1 * ty;
    return 1;
}
/* camera 0's forward +0x24 (0x48ba90's 0x40c280 / 0x40c130 / 0x40dd50: the holder's rows into a buffer) */
static int ph_cam_f(void *c, float out[3])
{
    World *w = c;
    if (!cam_live(&w->camera)) return 0;
    memcpy(out, cam_cur(&w->camera)->f, 3 * sizeof *out);
    return 1;
}
/* the blots' wipe (0x48f8e0): type 321's +0x1b4, the render size, the frame's clock, the 2D sound events */
static float ph_bird_lvl(void *c) { World *w = c; return w->sbird.slot >= 0 ? w->sbird.lvl : 0; }
static void ph_screen(void *c, int *sw, int *sh)
{
    fx_screen(c, sw, sh);
}
static float ph_clock(void *c) { return ((World *)c)->sb_now; }
/* type 102's NPC for its whirlwind (docs/WHIRLWIND.md): +0x3fc, +0x408, +0x41c, +0x2e3 */
static int ph_twist(void *c, int32_t slot, float pos[3], float up[3], int32_t *kill, int *hidden)
{
    World *w = c;
    if (!w->obj || slot < 0 || (uint32_t)slot >= w->ins.nslots || !w->obj[slot].npc) return 0;
    const Npc *n = w->obj[slot].npc;
    memcpy(pos, n->fx_pos, 3 * sizeof *pos);
    memcpy(up, n->fx_up, 3 * sizeof *up);
    *kill = n->kill, *hidden = n->hidden;
    return 1;
}
static void ph_sound(void *c, int32_t id, int stop)
{
    World *w = c;
    if (stop) snd_event_stop(id, NULL);
    else snd_event(id, NULL, NULL);
    if (w->animlog) fprintf(w->animlog, "BLOTSND %d %x %d\n", w->vm ? w->vm->time : 0, id, stop);
}
static GasJet *ph_jet(void *c, int32_t slot)
{
    World *w = c;
    for (int k = 0; k < w->njet; k++)
        if (w->jet[k].slot == slot) return &w->jet[k];
    return NULL;
}
static int wh_eye(void *c, float out[3]);
static int mh_project(void *c, const float p[3], float out[2]);
/* 0x49577b, the take's burst once its first particle is a fifth of its way: her +0xc, 100 up, on camera 0's screen
 * (0x40c270, 0x413790) and its distance from the eye [0x55a118] go to 0x494190 (a seed) or 0x4943a0 (an energy
 * pickup), the dashboard's particle that flies to the panel (src/hud.c, docs/HUD.md §8). --anim-log: DASH t kind x
 * y dist */
static void ph_launch(void *c, int kind)
{
    World *w = c;
    if (w->player_slot < 0) return;
    const float *f = w->player.pos;
    float p[3] = { f[0], (float)((double)f[1] + 100.0f), f[2] }, s[2] = { 0, 0 }, eye[3] = { 0, 0, 0 };
    mh_project(w, p, s);
    wh_eye(w, eye);
    float dx = p[0] - eye[0], dy = p[1] - eye[1], dz = p[2] - eye[2];
    float zz = dz * dz, yy = dy * dy, q = zz + yy, xx = dx * dx, dist = sqrtf(q + xx);
    float x = s[0] * 640.0f, y = s[1] * 480.0f;   /* 0x4bbeac, 0x4bbea8 */
    if (w->animlog) fprintf(w->animlog, "DASH %d %d %.2f %.2f %.2f\n", w->vm ? w->vm->time : 0, kind, x, y, dist);
    if (kind == 1) hud_dash_seed(&w->hud, x, y, dist, 70.0f, 150.0f, 0.0f);   /* 0x494190 */
    else hud_dash_energy(&w->hud, x, y, dist);   /* 0x4943a0 */
}

/* camera 0's axes 0x55a0dc / 0x55a0e8 / 0x55a0f4 (the unmirrored right, up, forward) from its holder, as the frame will
 * draw it: --time runs its ticks before any frame */
static void cam0_axes(World *w, PartAxes *a)
{
    float r[3] = { 1, 0, 0 }, u[3] = { 0, 1, 0 }, f[3] = { 0, 0, 1 };
    if (cam_live(&w->camera)) {
        const CamHolder *ch = cam_cur(&w->camera);
        camera_axes(atan2f(ch->f[0], ch->f[2]), asinf(ch->f[1] > 1 ? 1 : ch->f[1] < -1 ? -1 : ch->f[1]), r, u, f);
        for (int k = 0; k < 3; k++) r[k] = -r[k];
    }
    memcpy(a->r, r, sizeof r), memcpy(a->u, u, sizeof u), memcpy(a->f, f, sizeof f);
}

/* her slot 36, 0x453c70(hit {obj, ..., kind, index}): the swarm's {0, kind 0} (src/swarm.c) and her physics' contacts
 * {obj, kind 2} (player_contacts). Refused in state 2 (+0x25c), while a push runs (+0x75c), while the lock +0x2f8 runs
 * or tool 3's sequence is on. With an object and +0xd2c running (0x454e60, from type 25's take 0x46e170)
 * the object would be converted by the wand's table (0x4560c0, 0x455de0) in place of the hurt. Kinds 0 and 2: pushed
 * for clip 28's length (0x479d10), kind 0 back from her facing, kind 2 back along the Way she is on (+0x674 negated
 * unless +0x29f, that is the Way's tangent negated) or else from her facing; then request 28 after a reset; the
 * stars 0x48b690 (src/particle.c: a glow and 8 stars, 4 rand() each); the pad's rumble 0x454b80 (nothing on the PC:
 * the pad's slot 2 is 0x484ec0, a bare ret 8); 5 seeds
 * dropped (0x454cc0); the ride's end; the lock = the push's length + 0.1 (0x454200); +0x7f4 = -1; tool 1's use cut
 * (+0xbb0, the hold +0x278 forced to 0); sound 0x5c stopped and 0x42 + rand() % 6 */
static void player_hurt(World *w, int kind, int32_t obj)
{
    Player *p = &w->player;
    if (w->player_slot < 0 || p->state == 2) return;
    if (p->push_t > 0 && kind != 4) return;   /* [0x534cfb] (a debug flag) is taken as 0 */
    if (kind != 4 && p->hurt_lock > 0) return;
    if (kind != 4 && p->tool == 3 && p->wand_state) return;
    if (p->shield > 0 && obj >= 0) {   /* 0x453cf3: type 25's +0xd2c, the object converted in place of the hurt */
        int i = wand_find(&w->wand, obj);
        if (i >= 0) {
            WandHost wh = wand_host(w);
            wand_convert(&w->wand, &wh, i);
            if (w->animlog) fprintf(w->animlog, "SHIELD %d obj=%d entry=%d\n", w->vm ? w->vm->time : 0, obj, i);
            return;
        }
    }
    Obj *me = &w->obj[w->player_slot];
    if (!me->ctl || me->model < 0) return;
    if (kind == 4) {   /* 0x4540fc, a whirlwind's catch: +0x290 = 0, +0xc74 = it; no push, stars or seeds dropped */
        p->tw_obj = obj;
        ride_end(w);
        player_hurt_lock(p, (float)((double)p->push_t + 0.1f), 0);
        p->gait = -1;
        if (p->use_t > 0) p->use_t = 0, p->land = 0;
        snd_event_stop(0x5c, NULL);
        snd_event(0x42 + (int32_t)(crt_rand() % 6), NULL, NULL);
        if (w->animlog)
            fprintf(w->animlog, "HURT %d kind=4 obj=%d lock=%.4f pos=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, obj,
                    p->hurt_lock, p->pos[0], p->pos[1], p->pos[2]);
        player_loss(w, 4);   /* 0x4540dd: +0x290 was 0, so her slot 50 with kind 4 */
        return;
    }
    InsAnimState *st = &w->astate[me->model][me->inst];
    const InsModel *md = &w->ins.model[me->model];
    float back[3] = { (float)(p->face[0] * -1.0f), (float)(p->face[1] * -1.0f), (float)(p->face[2] * -1.0f) };
    if (kind == 2 && p->on_way)   /* 0x453d6e: +0x674, times -1 (0x4bbd94) unless +0x29f */
        for (int i = 0; i < 3; i++) back[i] = p->reverse ? p->walk_dir[i] : (float)(p->walk_dir[i] * -1.0f);
    if (kind == 1) back[0] = back[1] = back[2] = 0;   /* 0x453f8c: 0x4475f0(0, 0, 0), the push straight down */
    player_push(p, back, (float)anim_ctl_len(me->ctl, st, md, 28, 0));
    me->ctl->nreq = 0, me->ctl->hold = 0, me->ctl->cur = -1;   /* slot 6 */
    anim_ctl_post(me->ctl, 28);
    {   /* 0x48b690(her feet + (0, slot 40 x 0.5, 0), her cameras +0x24): camera 0's axes, as the frame will draw it
         * (--time runs its ticks before any frame) */
        float at[3] = { p->pos[0], (float)((double)p->pos[1] + PLAYER_HALF), p->pos[2] };
        PartAxes cam[4];
        int on[4] = { 1, 0, 0, 0 };
        cam0_axes(w, &cam[0]);
        part_stars(w->part, at, 1, on, cam);
        if (w->animlog)
            fprintf(w->animlog, "STARS %d at=%.2f,%.2f,%.2f mask=1 r=%.4f,%.4f,%.4f u=%.4f,%.4f,%.4f f=%.4f,%.4f,%.4f\n",
                    w->vm ? w->vm->time : 0, at[0], at[1], at[2], cam[0].r[0], cam[0].r[1], cam[0].r[2], cam[0].u[0],
                    cam[0].u[1], cam[0].u[2], cam[0].f[0], cam[0].f[1], cam[0].f[2]);
    }
    seeds_drop(w, 5, 0.0f, w->vm ? vm_now(w, w->vm->time) : 0.0f);
    ride_end(w);
    player_hurt_lock(p, (float)((double)p->push_t + 0.1f), 0);
    p->gait = -1;
    if (p->use_t > 0) p->use_t = 0, p->land = 0;
    snd_event_stop(0x5c, NULL);
    snd_event(0x42 + (int32_t)(crt_rand() % 6), NULL, NULL);
    if (w->animlog)
        fprintf(w->animlog, "HURT %d kind=%d obj=%d push=%.4f lock=%.4f pos=%.3f,%.3f,%.3f dir=%.4f,%.4f,%.4f\n",
                w->vm ? w->vm->time : 0, kind, obj, p->push_t, p->hurt_lock, p->pos[0], p->pos[1], p->pos[2],
                p->push.dir[0], p->push.dir[1], p->push.dir[2]);
}
/* 0x4523ba..0x452443, in her update after her physics and 0x453650, before the clip choice: the landing of a long
 * fall (+0x2fc, set by the air choice's state 4 the update before) hurts her, whatever her state, push or lock: the
 * pad's rumble 0x454b80 (nothing on the PC); the hold +0x278 = max(+0x278, clip 25's length) (0x435bf0(25), 0x4541d0);
 * the controller reset (slot 6) and request 25 again (slot 4); 5 seeds dropped 50 higher than the hurt's
 * (0x454cc0(5, 50.0)); sound 0x14, then 0x42 + rand() % 6. No push, stars, lock or ride's end. +0x2fc is cleared
 * every update (0x452443) */
static void fall_hurt(World *w, AnimCtl *c, InsAnimState *st, const InsModel *md)
{
    Player *p = &w->player;
    if (!p->fall_hurt) return;
    p->fall_hurt = 0;
    float len = (float)anim_ctl_len(c, st, md, 25, 0);   /* fstp to the argument */
    if (len > p->land) p->land = len;
    c->nreq = 0, c->hold = 0, c->cur = -1;
    anim_ctl_post(c, 25);
    seeds_drop(w, 5, 50.0f, w->vm ? vm_now(w, w->vm->time) : 0.0f);
    snd_event(0x14, NULL, NULL);
    snd_event(0x42 + (int32_t)(crt_rand() % 6), NULL, NULL);
    if (w->animlog)
        fprintf(w->animlog, "FALLHURT %d hold=%.4f pos=%.3f,%.3f,%.3f count=%d\n", w->vm ? w->vm->time : 0, p->land,
                p->pos[0], p->pos[1], p->pos[2], w->coll.count);
}
static void sw_hurt(void *c) { player_hurt(c, 0, -1); }

/* 0x47dac0, from her update in state 2 (0x45233e) before her physics, for a loss of kind 4 only (the whirlwind's
 * catch; the steering 0x453370 is skipped then): her facing's speed and her speed about it each gain 2 dt; her
 * facing (and the move's direction, S+0x40) turns to (cos a, 0, sin a), normalized in xz ((1, 0, 0)... when under
 * 0.01); her rise's speed gains 50 dt and lifts her; her distance from it shrinks 150 a second down to 100; she is
 * put at that distance about it, at her angle about it. Her physics then runs as ever */
static void twister_spin(World *w)
{
    Player *p = &w->player;
    if (p->loss_kind != 4 || p->tw_obj < 0 || !w->obj[p->tw_obj].npc) return;
    float dt = w->fdt;   /* +0x3ec */
    float d2 = dt + dt;
    p->tw_spin = d2 + p->tw_spin;
    p->tw_face = (float)(p->tw_spin * dt) + p->tw_face;
    p->tw_orb_v = d2 + p->tw_orb_v;
    p->tw_orb = (float)(p->tw_orb_v * dt) + p->tw_orb;
    float v[3] = { (float)cos((double)p->tw_face), 0, (float)sin((double)p->tw_face) };
    float len = sqrtf((float)(v[0] * v[0]) + (float)(v[2] * v[2]));
    if (len > 0) {
        float inv = 1.0f / len;
        v[0] = inv * v[0], v[2] = inv * v[2];
    }
    if (sqrtf((float)((float)(v[0] * v[0]) + (float)(v[1] * v[1])) + (float)(v[2] * v[2])) < 0.00999999978f)   /* 0x4bb28c */
        v[0] = 1.0f;
    memcpy(p->move.dir, v, sizeof v);   /* +0x6a4, +0x68c (S+0x40: her physics sets it again) */
    memcpy(p->face, v, sizeof v);       /* +0x65c */
    p->tw_rise = (float)(dt * 50.0f) + p->tw_rise;        /* 0x4bbdac */
    float y = (float)(p->tw_rise * dt) + p->pos[1];
    double co = cos((double)p->tw_orb), so = sin((double)p->tw_orb);   /* fcos / fsin: kept on the x87 */
    if (p->tw_r > 100.0f) p->tw_r = p->tw_r - (float)(dt * 150.0f);   /* 0x4bb258, 0x4bbd8c */
    const float *W = w->obj[p->tw_obj].npc->pos;   /* its +0xc */
    p->pos[0] = (float)(p->tw_r * co) + W[0];
    p->pos[2] = (float)(p->tw_r * so) + W[2];
    p->pos[1] = y;
    if (w->animlog)
        fprintf(w->animlog, "TWSPIN %d dt=%.9g a=%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g pos=%.9g,%.9g,%.9g\n",
                w->vm ? w->vm->time : 0, dt, p->tw_face, p->tw_spin, p->tw_rise, p->tw_orb, p->tw_orb_v, p->tw_r,
                0.0, p->pos[0], p->pos[1], p->pos[2]);
}

static SwarmHost swarm_host(World *w)
{
    SwarmHost h = { w, sw_get, sw_set, sw_axes, sw_attach, sw_detach, sw_fly, sw_sound, sw_sound_stop, sw_feet, sw_catch_mode,
                    sw_hurt };
    return h;
}

/* her catch, 0x454d40 (CatchHost) */
static void ch_caught(void *c)
{
    World *w = c;
    if (!w->swarm.alive) return;
    SwarmHost h = swarm_host(w);
    swarm_caught(&w->swarm, &h, w->sw_now);
    if (w->animlog) fprintf(w->animlog, "CATCH %d left=%d\n", w->vm ? w->vm->time : 0, w->swarm.left);
}
static void ch_sound(void *c, int32_t id) { (void)c; snd_event(id, NULL, NULL); }
static double ch_len(void *c, int32_t r)
{
    World *w = c;
    Obj *me = &w->obj[w->player_slot];
    return anim_ctl_len(me->ctl, &w->astate[me->model][me->inst], &w->ins.model[me->model], r, 0);
}
static void ch_post(void *c, int32_t r) { World *w = c; anim_ctl_post(w->obj[w->player_slot].ctl, r); }

/* 0x45d190 from Game::Frame (0x403154), after the objects' walk */
static void swarm_frame(World *w, float now)
{
    if (!w->swarm.alive) return;
    w->sw_now = now;
    SwarmHost h = swarm_host(w);
    swarm_tick(&w->swarm, &h, w->vip_dt, now);   /* [0x55a110] before 0x487a70 sets it: the frame before's */
    if (w->animlog && w->swarm.state) {   /* tools/swarmcmp.py */
        const Swarm *s = &w->swarm;
        fprintf(w->animlog, "SWARM %d st=%d left=%d ht=%.4f stt=%.4f blink=%d n=%d", w->vm ? w->vm->time : 0, s->state,
                s->left, s->hurt_t, s->state_t, s->blink, s->n);
        for (int i = 0; i < s->n; i++) {
            const Obj *o = swarm_obj(w, s->e[i].obj);
            float p[3] = { 0, 0, 0 };
            if (o) obj_pos(o, p);
            fprintf(w->animlog, " %d:%.2f,%.2f,%.2f:%.2f,%.2f,%.2f:%.3f", s->e[i].obj, p[0], p[1], p[2], s->e[i].off[0],
                    s->e[i].off[1], s->e[i].off[2], s->e[i].retarget);
        }
        fputc('\n', w->animlog);
    }
}

/* 0x4b7210(-1, p, r, obj, n) with n = (0, -1, 0), as the box asks it: the ray from p to p - (r + 2.2) n (up), a hit
 * before its end counts (frac in *f4); else the floor under p, on the ground when p is less than r + 0.2 above it
 * (its distance in *f4). What it stands on goes into its contact +0x17c, and the collision of a press node there is
 * pressed with its id: the buttons */
static int box_ground_test(World *w, const Obj *o, const float p[3], float r, float now, float *f4)
{
    float b[3] = { p[0], (float)(((double)r + 2.2f) + p[1]), p[2] }, pt[3];
    int32_t slot = -1, press = -1;   /* 0x4ec204, 0x4ec208 */
    int ground;
    GelRay ray;
    ray_test(w, p, b, now, &ray);
    if ((ray.type == 2 || ray.type == 3) && ray.frac < 1.0f) {
        *f4 = ray.frac;
        for (int i = 0; i < 3; i++) pt[i] = (b[i] - p[i]) * ray.frac + p[i];
        if (ray.type == 3) slot = (int32_t)ray.inst, press = ray.node;
        ground = 1;
    } else {
        GelFloor f;
        floor_query(w, p, now, &f);
        *f4 = f.dist;
        double h = (double)p[1] - f.dist;
        pt[0] = p[0], pt[1] = (float)h, pt[2] = p[2];
        if (f.type == 3) slot = (int32_t)f.inst, press = f.poly;
        ground = (double)p[1] - (h + r) < 0.2f;
    }
    if (ground) plat_store(w, &w->box_con, slot, press, pt, w->qplane, now);   /* 0x4b7353, 0x4b740e */
    else plat_reset(&w->box_con), slot = -1;                                   /* 0x4b744d */
    if (w->vm) contact_col(w, &w->box_con, slot, press, w->ins.model[o->model].inst[o->inst].id, "BCOL");
    return ground;
}

/* 0x43bc90(p, p, r1, q, r2, h): does a ball of radius r1 at p meet an upright body, radius r2 and height h from its feet
 * q? The original sweeps the ball between two points; its one caller, the box, passes the same one twice, which leaves
 * the test at rest: the cylinder between the body's two end balls, then each of them (0x43bf30) */
static int ball_meets_body(const float p[3], float r1, const float q[3], float r2, float h)
{
    const float dx = p[0] - q[0], dz = p[2] - q[2], sum = r1 + r2, rr = sum * sum;
    if (!((dz * dz + dx * dx) - rr < 0)) return 0;
    if (q[1] - r1 > p[1] || (r1 + h) + q[1] < p[1]) return 0;
    const float lo = r2 + q[1], hi = (h + q[1]) - r2;
    if (hi > p[1] && lo < p[1]) return 1;
    const float a = p[1] - lo, b = p[1] - hi;
    return ((dz * dz + a * a) + dx * dx) - rr < 0 || ((dz * dz + b * b) + dx * dx) - rr < 0;
}

/* type 350's slot 6 0x45f990 once +0x178 is set (her box after a use), from the walk 0x402990 over the frame's list, so
 * not once it has faded out: it falls at 500 per s^2 (at most 0.9 x 50 a frame), what it stands on carries it (the
 * platform motion 0x4b6ac0: a button that goes down), message 330 slides it along the Way (the conveyor belts), and it
 * sits on the ground test's floor at 50 above it. A move toward her that brings it against her is taken back in x and z.
 * Then the volumes it is in, with its id as the actor (0x43ced0), which the belts wait for */
static void box_tick(World *w, float now)
{
    if (w->sbox < 0 || !w->box_fall) return;
    Obj *o = &w->obj[w->sbox];
    if (o->model < 0 || o->sector < 0 || (w->stamp && o->stamp != w->stamp)) return;
    const float dt = w->vip_dt, r = 50.0f;   /* the game's dt [0x55a110], in the walk the frame before's */
    float p[3], was[3], mv[3];
    memcpy(p, box_pos(w, o), sizeof p);
    memcpy(was, p, sizeof was);
    w->box_vy = (float)((double)w->box_vy - (double)dt * 500.0f);
    double dy = (double)w->box_vy * dt, lim = (float)((double)r * 0.9f);
    if (dy > lim) dy = lim;
    p[1] = (float)(dy + p[1]);
    plat_motion(w, &w->box_con, now, mv);   /* 0x45fa0a */
    for (int i = 0; i < 3; i++) p[i] = mv[i] + p[i];
    if (w->box_slide != 0) {   /* 0x45fa2b: the Way's direction there, flat; behind it, turned round, for a negative slide */
        float q[3] = { p[0], p[1], p[2] }, d[3];
        if (way_query(&w->ways, q, d, w->box_slide >= 0, NULL, NULL)) {
            float k = dt * w->box_slide;
            if (w->box_slide < 0) k = -k;
            p[0] = d[0] * k + p[0], p[2] = d[2] * k + p[2];
        }
    }
    if (w->box_slide > 0) {   /* the slide's decay */
        w->box_slide = (float)(w->box_slide - (double)dt * 200.0f);
        if (w->box_slide < 0) w->box_slide = 0;
    } else if (w->box_slide < 0) {
        w->box_slide = (float)((double)dt * 200.0f + w->box_slide);
        if (w->box_slide > 0) w->box_slide = 0;
    }
    uint8_t g = o->gone;
    o->gone = 1;
    float f4;
    w->box_ground = (uint8_t)box_ground_test(w, o, p, r, now, &f4);
    if (w->box_ground) {
        p[1] = (float)(((double)r - f4) + p[1]);
        w->box_vy = 0;
    }
    if (w->player_slot >= 0 && w->contact != w->sbox) {   /* 0x45fbee: she is not on it */
        const float *h = w->player.pos;
        /* 0x45fcbb: the sign of its move . the way to her, both normalized in the original */
        if ((p[2] - was[2]) * (h[2] - p[2]) + (p[0] - was[0]) * (h[0] - p[0]) > 0 &&
            ball_meets_body(p, r * 1.2f, h, 50.0f, 170.0f))
            p[0] = was[0], p[2] = was[2];
    }
    o->gone = g;
    actor_volumes(w, o, p, now);   /* 0x45fd35 */
    obj_detach(w, (uint32_t)w->sbox);   /* 0x413ab0(0) */
    box_set(w, o, p, 1.0f, 0);
    obj_attach(w, (uint32_t)w->sbox);
}

/* ---- the mini-games' ride (src/ride.c): what 0x47e2f0 asks of the game ---- */
static int mh_down(void *c, int a) { return input_active(&((World *)c)->in, a); }
static int mh_pressed(void *c, int a) { return input_pressed(&((World *)c)->in, a); }
static float mh_value(void *c, int a) { return input_value(&((World *)c)->in, a); }
static void mh_post(void *c, int32_t r)
{
    World *w = c;
    if (w->player_slot >= 0 && w->obj[w->player_slot].ctl) anim_ctl_post(w->obj[w->player_slot].ctl, r);
}
static void mh_reset(void *c)   /* her controller's slot 6, 0x4359d0 */
{
    World *w = c;
    AnimCtl *a = w->player_slot >= 0 ? w->obj[w->player_slot].ctl : NULL;
    if (a) a->nreq = 0, a->hold = 0, a->cur = -1;
}
static void mh_sound(void *c, int32_t id) { (void)c; snd_event(id, NULL, NULL); }
static int32_t mh_sample(void *c, int32_t k)   /* 0x4711e0 */
{
    World *w = c;
    return k >= 0 && k < 20 ? w->smp[k] : -1;
}
/* 0x45ef00(s, vol, pitch): 2D, group 0. --anim-log: MGSMP t sample vol pitch (tools/mghitcmp.py) */
static void mh_play(void *c, int32_t s, float vol, float pitch)
{
    World *w = c;
    if (w->animlog)
        fprintf(w->animlog, "MGSMP %d %d %.2f %.2f\n", w->vm ? w->vm->time : 0, s, vol, pitch);
    snd_play((uint32_t)s, NULL, 0, vol, pitch, 0, 0);
}
/* 0x45ef40(sample, vol, pitch, -1): event ev's sample at its volume x 0.01, 2D, group 0, looping. --anim-log: MGLOOP
 * t sample vol pitch (tools/mghitcmp.py) */
static int32_t mh_loop(void *c, int32_t ev, float pitch)
{
    World *w = c;
    uint32_t s = snd_event_sample(ev);
    float vol = (float)(snd_event_volume(ev) * 0.01f);
    if (w->animlog)
        fprintf(w->animlog, "MGLOOP %d %u %.2f %.2f\n", w->vm ? w->vm->time : 0, s, vol, pitch);
    return snd_play(s, NULL, 0, vol, pitch, -1, 0) + 1;
}
/* [0x50bb88]'s slot 0x2c (0x42e090). --anim-log: MGPITCH t pitch, each frame */
static void mh_pitch(void *c, int32_t v, float p)
{
    World *w = c;
    if (w->animlog) fprintf(w->animlog, "MGPITCH %d %.4f\n", w->vm ? w->vm->time : 0, p);
    snd_set_pitch(v, p);
}
/* 0x4353f0(out, mask, 2) on the object of the table [0x4ec204] names (0x47f01e): its mesh nodes (S+0x2c/0x30), then its
 * marker nodes (S+0x4c/0x50), the first whose N+0xc holds every bit of the mask answers 0 (and its point, which the
 * ride does not read). The walls' last object hit: a crash into the .gel's polygons alone would read the object of
 * an older query in the original. --anim-log: MGHIT t type slot found, once the tests are done (tools/mghitcmp.py) */
static int mh_hit(void *c, uint32_t mask)
{
    World *w = c;
    int32_t slot = w->wall_inst;
    int got = 0;
    if (slot >= 0 && (uint32_t)slot < w->ins.nslots && w->obj[slot].model >= 0) {
        const InsModel *md = &w->ins.model[w->obj[slot].model];
        for (uint32_t i = 0; i < md->nmesh && !got; i++)
            got = md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & mask) == mask;
        for (uint32_t i = 0; i < md->nmarker && !got; i++)
            got = md->marker[i] >= 1 && md->marker[i] <= md->nnode &&
                  (md->node[md->marker[i] - 1].head2 & mask) == mask;
    }
    if (w->animlog && (got || mask == 8))
        fprintf(w->animlog, "MGHIT %d %d %d %u\n", w->vm ? w->vm->time : 0, w->ride_wall, slot, got ? mask : 0);
    return got;
}
static void mh_blend(void *c, float t)
{
    World *w = c;
    const Obj *o = w->player_slot >= 0 ? &w->obj[w->player_slot] : NULL;
    if (o && o->model >= 0 && w->astate) ani_blend_start(w->astate[o->model][o->inst].blend, t, w->cam_now);
}
static void mh_set_fov(void *c, float f) { cam_set_fov(&((World *)c)->camera, f); }
static int mh_rnd(void *c, int n) { (void)c; return n ? (int32_t)crt_rand() % n : 0; }
/* 0x413790(0, p, out): p on camera 0's holder's screen, 0..1 */
static int mh_project(void *c, const float p[3], float out[2])
{
    World *w = c;
    if (!cam_live(&w->camera)) return 0;
    const CamHolder *ch = cam_cur(&w->camera);
    float d[3] = { p[0] - ch->eye[0], p[1] - ch->eye[1], p[2] - ch->eye[2] };
    float r[3], u[3], fw[3];
    camera_axes(atan2f(ch->f[0], ch->f[2]), asinf(ch->f[1] > 1 ? 1 : ch->f[1] < -1 ? -1 : ch->f[1]), r, u, fw);
    float x = d[0] * r[0] + d[1] * r[1] + d[2] * r[2], y = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
    float z = d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2];
    float tx, ty;
    screen_tan(w, ch->fov, &tx, &ty);
    if (!(z > 0) || !(tx > 0)) return 0;
    out[0] = (x / (z * tx) + 1) * 0.5f, out[1] = (1 - y / (z * ty)) * 0.5f;
    return 1;
}
static int mh_wall(void *c, const float p[3], float r, float up)
{
    World *w = c;
    float push[3];
    return w->ride_wall = wall_test(w, p, r, up, 0, w->cam_now, NULL, push);
}
/* 0x465b70(difficulty x 3 + 5, her feet +0x240, her axes +0x34) from the crash (0x47ef44): the last n seeds taken
 * (n at most the count), the last first, are thrown by 0x465bd0 (seed_mg_throw) from where they are: attached there
 * (0x413ab0(0)), shown at once (slot 29 (0, 1)), their sparkle at her feet (0x495270: 3 rand()). The count drops by n
 * (0x47ef49 keeps it at least 0). Her axes are her matrix of this frame (0x453670 ran before the wall test):
 * +0x34 = (fz, 0, -fx), +0x40 = -f. --anim-log: MGDROP t n count feet axes, MGSEED t slot x y z vx vy vz
 * (tools/mgseedcmp.py) */
static void seeds_drop_mg(World *w)
{
    int32_t n = w->difficulty * 3 + 5, c = w->coll.count;
    if (n > c) n = c;
    const Player *p = &w->player;
    const float *f = p->face;
    const float ax[6] = { f[2], 0.0f, -f[0], -f[0], -0.0f, -f[2] };
    int32_t t = w->vm ? w->vm->time : 0;
    if (w->animlog)
        fprintf(w->animlog, "MGDROP %d %d %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", t, n, c, p->pos[0],
                p->pos[1], p->pos[2], ax[0], ax[1], ax[2], ax[3], ax[4], ax[5]);
    for (int32_t i = 0; i < n; i++) {
        int32_t k = c - 1 - i;
        int32_t slot = k < COLLECT_MAX ? w->coll.list[k] : -1;
        Obj *o = slot >= 0 && (uint32_t)slot < w->ins.nslots ? &w->obj[slot] : NULL;
        if (!o || o->model < 0) {
            for (int j = 0; j < 7; j++) crt_rand();
            continue;
        }
        seed_mg_throw(&o->seed, ax, w->level_index == 10);
        if (w->seedrep) seed_replay(w, slot, &o->seed);
        for (int r = 0; r < 3; r++)   /* +0xc as it was: where she took it, or where its last flight left it */
            o->seed.pos[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
        obj_attach(w, (uint32_t)slot);   /* 0x413ab0(0) */
        o->clear = o->clear_to = 0;   /* slot 29 (0, 1) */
        o->moves = 1;
        if (w->animlog) fprintf(w->animlog, "PORB %d %d 0 seed=%u\n", t, slot, crt_rand_seed());
        part_orbit(w->part, p->pos, slot, 0);   /* 0x495270(feet, this): 3 particles, rand() % 0x200 each */
        if (w->animlog)
            fprintf(w->animlog, "MGSEED %d %d %.3f %.3f %.3f %.3f %.3f %.3f\n", t, slot, o->seed.pos[0],
                    o->seed.pos[1], o->seed.pos[2], o->seed.v[0], o->seed.v[1], o->seed.v[2]);
    }
    w->coll.count = c - n < 0 ? 0 : c - n;
}

static void mh_crash(void *c)   /* 0x401e20(0.5, 0x80ffffff), then the seeds she drops (0x465b70) */
{
    World *w = c;
    menu_fade_in(&w->menu, 0.5f, 0x80ffffffu);
    seeds_drop_mg(w);
}
/* the camera's shake (docs/CAMERA.md §4.4). 0x489570(cam, len, amp), from message 1058 and MG_05's crash: a timer
 * of the pool's list T that lives len seconds and steps the shake (0x4895d0), then the scripts' holder's 0x40e720
 * with the size amp x 0.01 x 0.05. 0x489530(cam, len, amp) from message 1057: the same with amp x 0.05 (0x40dbb0).
 * Nothing when the list is full. --anim-log: SHAKE t cam len size */
static void shake_start(World *w, int32_t cam, float len, float amp, int coarse)
{
    if (!part_shake(w->part, cam, len)) return;
    float size = coarse ? (float)((double)amp * 0.05000000074505806f)
                        : (float)((double)amp * 0.009999999776482582f * 0.05000000074505806f);
    if (cam == 0) cam_shake(&w->camera, len, size);   /* one player: camera 0 */
    if (w->animlog) fprintf(w->animlog, "SHAKE %d %d %.4f %.6f\n", w->vm ? w->vm->time : 0, cam, len, size);
}
static void ph_shake(void *c, int32_t cam, float dt)   /* 0x40dbf0 from the timer's update */
{
    if (cam == 0) cam_shake_step(&((World *)c)->camera, dt);
}
static void mh_shake(void *c) { shake_start(c, 0, 0.5f, 30.0f, 0); }   /* 0x47effe: 0x489570(0, 0.5, 30) */
static int obj_marker_pt(World *w, const Obj *o, float now, uint32_t idx, float p[3]);
/* 0x49b930(her, v): her model's markers 0 and 1 (0x4372c0(0, out, 0 / 1)), their first points posed. --anim-log:
 * WAKE t have p0 p1 v her clock side, the clock and toggle after the call (tools/wakecmp.py) */
static void mh_wake(void *c, const float v[3])
{
    World *w = c;
    float p0[3] = { 0 }, p1[3] = { 0 };
    int have = 0;
    if (w->player_slot >= 0) {
        const Obj *o = &w->obj[w->player_slot];
        have = obj_marker_pt(w, o, w->cam_now, 0, p0) && obj_marker_pt(w, o, w->cam_now, 1, p1);
    }
    part_wake(w->part, have, p0, p1, v, w->fdt);
    if (w->animlog) {
        int32_t t = w->vm ? w->vm->time : 0;
        float ck;
        int sd;
        part_wake_state(&ck, &sd);
        const float *f = w->player.pos;
        fprintf(w->animlog, "WAKE %d %d p0=%.3f,%.3f,%.3f p1=%.3f,%.3f,%.3f v=%.3f,%.3f,%.3f her=%.3f,%.3f,%.3f "
                "clock=%.4f side=%d seed=%u\n", t, have, p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], v[0], v[1], v[2],
                f[0], f[1], f[2], ck, sd, crt_rand_seed());
    }
}

static MgHost ride_host(World *w, float now)
{
    MgHost h = { w, w->level_index, now, mh_down, mh_pressed, mh_value, mh_post, mh_reset, mh_sound, mh_sample,
                   mh_blend, mh_set_fov, mh_project, mh_wall, mh_crash, mh_shake, mh_rnd, mh_wake, mh_play,
                   mh_hit, mh_loop, mh_pitch };
    return h;
}

/* her update 0x451e10 while +0xa78 is set: the HUD's +0x58 = 1, 0x47e2f0 (unless +0x800), 0x451ce0 */
static void ride_tick(World *w, int32_t t, float now, float dt)
{
    Ride *r = &w->ride;
    Player *p = &w->player;
    if (w->animlog) {   /* tools/mgcmp.py: the state the last tick left */
        fprintf(w->animlog, "MG %d pt=%.3f,%.3f,%.3f sp=%.3f boost=%.4f side=%.3f h=%.3f hop=%.3f,%d,%.4f time=%.4f "
                "wait=%.4f hold=%.4f pos=%.3f,%.3f,%.3f face=%.4f,%.4f,%.4f anim=%d lr=%.4f,%.4f ud=%.4f,%.4f "
                "ring=%.4f,%.2f,%.2f,%.4f dt=%.5f scale=%.3f\n", t, r->pt[0], r->pt[1], r->pt[2], r->speed, r->boost,
                r->side, r->height, r->hop, r->hop_state, r->hop_t, w->mg_time, r->wait, p->land, p->pos[0], p->pos[1],
                p->pos[2], p->face[0], p->face[1], p->face[2],
                w->astate ? w->astate[w->obj[w->player_slot].model][w->obj[w->player_slot].inst].slot[0] : -1,
                r->lt, r->rt, r->ut, r->dn, w->hud.ring_a, w->hud.ring_x, w->hud.ring_y, w->hud.ring_t, dt,
                w->ride_scale[0]);
        if (w->ride_log)   /* --ride-log: the same at full precision, as mgcmp's MGX line of the original */
            fprintf(w->animlog, "MGX %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g "
                    "%.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", t, r->pt[0], r->pt[1], r->pt[2], r->speed, r->boost, r->side,
                    r->height, r->hop, r->hop_t, w->mg_time, r->wait, p->land, p->pos[0], p->pos[1], p->pos[2],
                    p->face[0], p->face[1], p->face[2], r->lt, r->rt, r->ut, r->dn, dt);
        for (int k = 0; k < w->forks.n; k++) {
            const Fork *f = &w->forks.f[k];
            fprintf(w->animlog, "FORK %d %d id=%u st=%d t=%.4f ch=%d,%d blink=%.4f sp=%.3f\n", t, k, f->slot, f->state,
                    f->t, f->right, f->blink, f->blink_t, f->speed_from);
        }
    }
    MgHost h = ride_host(w, now);
    RideRing ring = { w->hud.ring_a, w->hud.ring_x, w->hud.ring_y };
    ride_frame(r, &w->forks, &h, dt, &p->land, p->pos, p->face, w->ride_scale, &w->mg_time, &ring);
    memcpy(w->part->ride_dir, r->fx_dir, sizeof r->fx_dir);   /* [0x559aa0], [0x559ac0] */
    memcpy(w->part->ride_pt, r->fx_pt, sizeof r->fx_pt);
    w->hud.ring_a = ring.alpha, w->hud.ring_x = ring.x, w->hud.ring_y = ring.y;
}

static const float *fork_branch_pos(void *c, uint32_t slot)
{
    World *w = c;
    if (!w->obj || slot >= w->ins.nslots) return NULL;
    const Obj *o = &w->obj[slot];
    if (o->model < 0) return NULL;
    static float q[3];
    for (int k = 0; k < 3; k++)
        q[k] = o->placed ? o->rows[k][3] : w->ins.model[o->model].inst[o->inst].pos[k];
    return q;
}

static CamHost cam_host(World *w);
static int cam_ref(void *ctx, CamRef *r);

/* 0x4567c0: off the reset list, the last one into its place */
static void reset_del(World *w, uint32_t slot)
{
    for (int k = 0; k < w->nreset; k++)
        if (w->reset[k] == (int32_t)slot) {
            w->reset[k] = w->reset[w->nreset - 1];
            w->nreset--;
            return;
        }
}

static int klock_of(const World *w, uint32_t slot)
{
    for (int k = 0; k < w->nklock; k++)
        if (w->klock[k].slot == (int32_t)slot) return k;
    return -1;
}

/* 0x467300: the sequence's look-at (+0x1f8) is b's +0xc, or the placed object's; its eye (+0x1ec) a's +0xc, or the
 * look-at less the placed object's axis +0x40 x 400, plus its +0x34 and +0x4c x 150 (its matrix's columns, scaled) */
static void klock_view(World *w, int k)
{
    int i = w->klock[k].idx;
    int32_t ps = w->klock[k].e[i].placed, a = w->klock[k].e[i].a, b = w->klock[k].e[i].b;
    float *T = w->klock[k].tgt, *E = w->klock[k].eye;
    const Obj *pl = ps >= 0 ? msg_obj(w, (uint32_t)ps) : NULL;
    if (pl && pl->model < 0) pl = NULL;
    CamRef r = { .slot = b };   /* an object's +0xc, or a CAMERA point's (a and b are such points on Level_03) */
    if (b >= 0 && cam_ref(w, &r) && r.p) memcpy(T, r.p, 3 * sizeof *T);
    else if (pl) obj_at(w, pl, T);
    r.slot = a, r.p = NULL;
    if (a >= 0 && cam_ref(w, &r) && r.p) {
        memcpy(E, r.p, 3 * sizeof *E);
        return;
    }
    memcpy(E, T, 3 * sizeof *E);
    if (!pl) return;
    for (int r = 0; r < 3; r++) E[r] = E[r] - pl->rows[r][1] * 400.0f;   /* 0x4bd478 */
    for (int r = 0; r < 3; r++) E[r] = pl->rows[r][0] * 150.0f + E[r];   /* 0x4bbd8c */
    for (int r = 0; r < 3; r++) E[r] = pl->rows[r][2] * 150.0f + E[r];
}

/* anim_play(obj, 3.0, clip 1, -1, -1, -1), +0x64 = 0 and slot 3 (1): posed now */
static void klock_play(World *w, int32_t slot, float now)
{
    Obj *o = slot >= 0 && (uint32_t)slot < w->ins.nslots ? &w->obj[slot] : NULL;
    if (!o || o->model < 0 || !w->astate) return;
    InsAnimState *st = &w->astate[o->model][o->inst];
    anim_play(st, &w->ins.model[o->model], now, 3.0f, 1, -1, -1, -1);
    if (w->pose) {
        int a;
        float f;
        obj_pose(w, o, now, &a, &f);
    }
}

/* 0x494770(placed, its +0xc, its +0x40 x -1, len): only the object and the length matter (src/particle.c).
 * --anim-log: LOCKFX t obj len A B (the object's first two markers of bit 1) */
static void klock_fx(World *w, int32_t ps, float len)
{
    if (!w->part || ps < 0 || (uint32_t)ps >= w->ins.nslots) return;
    part_lock_fx(w->part, ps, len);
    if (w->animlog) {
        float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 }, q[3];
        ph_marker1(w, ps, 0, a, q), ph_marker1(w, ps, 1, b, q);
        fprintf(w->animlog, "LOCKFX %d %d %.2f %.3f %.3f %.3f %.3f %.3f %.3f\n", w->vm ? w->vm->time : 0, ps, len, a[0],
                a[1], a[2], b[0], b[1], b[2]);
    }
}

/* 0x467100(collector), from type 22's take: each active lock's 0x467140. The entry with that collector is done
 * (+0x180) and the one filled (+0x208); none: "Bonus collector %x n'est pas dans l'instance lock active". State 1
 * for 1 s, the camera's glides cut (0x40cfa0, 0x40d1a0 in 0 s), holder 1 looking at +0x1f8 (0x40cd40) from +0x1ec
 * (0x40ca00, kind 2); the placed object plays clip 1 at speed 3 posed at its start and held there (+0xc4 = 0); the
 * FX 0x494770 (part_lock_fx, life 1); 2D sound 0x18. --anim-log: KLOCK t lock state idx eye look */
static void klock_fill(World *w, uint32_t key, float now)
{
    for (int k = 0; k < w->nklock; k++) {
        if (!w->klock[k].active) continue;
        int i = 0;
        w->klock[k].idx = -1;
        while (i < w->klock[k].n && w->klock[k].e[i].collector != (int32_t)key) i++;
        if (i == w->klock[k].n) {
            fprintf(stderr, "Bonus collector %x n'est pas dans l'instance lock active !!\n", key);
            continue;
        }
        w->klock[k].idx = i;
        w->klock[k].e[i].done = 1;
        w->klock[k].state = 1;
        w->klock[k].t = 1.0f;
        klock_view(w, k);
        CamHost ch = cam_host(w);
        cam_snap_glides(&w->camera);
        cam_look_ptr(&w->camera, w->klock[k].tgt, 0);
        cam_at_ptr(&w->camera, &ch, w->klock[k].eye);
        int32_t ps = w->klock[k].e[i].placed;
        klock_play(w, ps, now);
        if (ps >= 0 && (uint32_t)ps < w->ins.nslots && w->obj[ps].model >= 0 && w->astate)
            w->astate[w->obj[ps].model][w->obj[ps].inst].speed = 0;   /* +0xc4 */
        klock_fx(w, ps, 1.0f);
        snd_event(0x18, NULL, NULL);
        if (w->animlog) {
            const float *E = w->klock[k].eye, *T = w->klock[k].tgt;
            fprintf(w->animlog, "KLOCK %d %d 1 %d %.3f %.3f %.3f %.3f %.3f %.3f\n", w->vm ? w->vm->time : 0,
                    w->klock[k].slot, i, E[0], E[1], E[2], T[0], T[1], T[2]);
        }
    }
}

/* type 310's tick 0x4674a0 (slot 6, the frame's listed objects), with the game's dt [0x55a110] (the last frame's
 * here, before 0x487a70 sets it): 0x467300 while a state runs, then
 * 1: the VM held ([0x5349b4]+8 = 1); after 1 s the placed object's mask 0xffffffff, state 2 at 0;
 * 2: at 0 the clip again at speed 3 (+0x64 = 0), state 3 for 2.5 s;
 * 3: sound 0x19 crossing 2.2, the FX 0x494770 crossing 0.5 (life 0.7); at 0 sound 0x1a, state 4 for 1 s;
 * 4: the placed object's +0x78 = 1 - t; at 0 it is 1 and the object detached, state 5 for 1 s;
 * 5: at 0 holder 1 looks at her slot 16 vector and follows it (kind 10, 0x40c900 without its init), state 0, the
 *    VM let go */
static void klock_tick(World *w, Obj *o, uint32_t slot, int32_t tm)
{
    int k = klock_of(w, slot);
    if (k < 0 || w->klock[k].state == 0 || w->klock[k].idx < 0) return;
    (void)o;
    float dt = w->vip_dt, now = vm_now(w, tm);
    klock_view(w, k);
    int32_t ps = w->klock[k].e[w->klock[k].idx].placed;
    Obj *pl = ps >= 0 && (uint32_t)ps < w->ins.nslots ? &w->obj[ps] : NULL;
    int st = w->klock[k].state;
    float old = w->klock[k].t, t = old - dt;
    w->klock[k].t = t;
    switch (st) {
    case 1:
        w->hud.vm8 = 1;
        if (!(t > 0)) {
            if (pl) pl->mask = 0xffffffffu;
            w->klock[k].state = 2, w->klock[k].t = 0;
        }
        break;
    case 2:
        if (!(t > 0)) {
            klock_play(w, ps, now);
            w->klock[k].state = 3, w->klock[k].t = 2.5f;
        }
        break;
    case 3:
        if (t < 2.2f && !(old < 2.2f)) snd_event(0x19, NULL, NULL);   /* 0x4bde28 */
        if (!(t > 0.5f) && old > 0.5f) klock_fx(w, ps, 0.7f);   /* 0x4bbd50, 0x3f333333 */
        if (!(t > 0)) {
            w->klock[k].t = 1.0f, w->klock[k].state = 4;
            snd_event(0x1a, NULL, NULL);
        }
        break;
    case 4:
        if (pl) pl->clear = 1.0f - t;
        if (!(t > 0)) {
            if (pl) pl->clear = 1.0f;
            if (pl) obj_detach(w, (uint32_t)ps);
            w->klock[k].state = 5, w->klock[k].t = 1.0f;
        }
        break;
    case 5:
        if (!(t > 0)) {
            CamHost ch = cam_host(w);
            cam_look_ptr(&w->camera, w->cam_target, 0);
            cam_follow_ptr(&w->camera, &ch, w->cam_target);
            w->klock[k].state = 0;
            w->hud.vm8 = 0;
        }
        break;
    }
    if (w->animlog && w->klock[k].state != st) {
        const float *E = w->klock[k].eye, *T = w->klock[k].tgt;
        fprintf(w->animlog, "KLOCK %d %u %d %d %.3f %.3f %.3f %.3f %.3f %.3f\n", tm, slot, w->klock[k].state,
                w->klock[k].idx, E[0], E[1], E[2], T[0], T[1], T[2]);
    }
}

/* type 22's tick 0x464d90 (slot 6, the frame's listed objects): the sphere tick 0x466390 (the fade ran in
 * clear_tick_all; +0x174 in view at radius 40), then with the take's clock running: down by the App's dt; crossing
 * 0.5625 the FX 0x494e70 and the object gone at once (slot 29 (1, 1), slot 28 (2)); out (<= 0) and her not in state
 * 2 (her slot 46 0x453ba0: +0x25c = 2): slot 33 0x466410 (+0x174 = 0, detached), off the reset list, the locks'
 * fill 0x467100 and one more collected. Not taken and in view: its sparkles 0x494bb0 with the game's dt (the last
 * frame's here). --anim-log: KEY t slot clock got, on the take's events */
static void key_tick(World *w, Obj *o, uint32_t slot, int32_t tm)
{
    float at[3];
    obj_at(w, o, at);
    uint8_t was = o->seen;
    o->seen = (uint8_t)sphere_seen(w, at, 40.0f);
    if (o->seen != was && w->animlog) fprintf(w->animlog, "PSEEN %d %u %d\n", tm, slot, o->seen);
    if (o->pick_clock > 0) {
        float old = o->pick_clock, c = old - w->fdt;
        o->pick_clock = c;
        if (c < 0.5625f && !(old < 0.5625f)) {   /* 0x4bd9f0 */
            if (w->part) part_key_take(w->part, at);
            o->clear = o->clear_to = 1.0f;
            o->clear_rate = 2.0f;
            if (w->animlog) fprintf(w->animlog, "KEY %d %u %.4f %d gone\n", tm, slot, c, w->key_got);
        }
        if (!(c > 0) && !(w->player_slot >= 0 && w->player.state == 2)) {
            o->seen = 0;
            obj_detach(w, slot);
            reset_del(w, slot);
            klock_fill(w, slot, vm_now(w, tm));
            w->key_got++;
            if (w->animlog) fprintf(w->animlog, "KEY %d %u %.4f %d got\n", tm, slot, c, w->key_got);
        }
        return;
    }
    float eye[3];
    if (o->seen && w->part && wh_eye(w, eye)) part_key_fx(w->part, &o->kfx, at, eye, w->vip_dt);
}

/* The pickups' part of slot 6 (the seed 0x465400, types 21 and 23 0x465f60), after the fade: the sphere tick's +0x174
 * (0x466390: +0x175 keeps the last one; an energy pickup skips it while its clock runs), and while it is set the two
 * quads of the frame (0x495090 / 0x495860 with 1 - +0x78), and on the frame it became set the three sparkles
 * (0x495270 / 0x495bf0). The original runs it in the objects' walk, after the cameras, for the objects of the
 * frame's list in its order (0x402990: gel+0x44, next +0x2c): one off the list keeps its +0x174, so its sparkles go
 * on turning, and comes back without new ones if it is still in view. Before the first list (tick_list) every
 * attached one, in slot order. --anim-log: PSEEN t slot on when the flag changes, PORB t slot energy seed for
 * each three sparkles */
static void gift_tick(World *w, Obj *o, uint32_t slot, int32_t tm);

/* Type 150's slot 6 0x46d6c0 (the StrawberryBox lock, docs/TOOLS.md §8.1): after the base tick (the fade, elsewhere),
 * its glow's light is forced to 0 unless 0x46d5e0 picked it this frame (forced to 1, lock_find), then the glow ticks
 * (0x48e080, src/wand.c: dark and idle until lit; the rings and the disc at 100 above it while it fades in and out)
 * and +0x23c is cleared. --anim-log: LOCKGLOW t slot dt w=+0x9c..+0xc0 (raw words, out/b150/ltr.py's G lines:
 * the phase, clocks, pulse, light, forced light, its flag | simple << 8, height, base, timer) on entry while it is
 * awake (light or forced light > 0) */
static void lock_tick(World *w, Obj *o, uint32_t slot, int32_t t)
{
    int k = 0;
    while (k < w->nlock && w->lock[k] != (int32_t)slot) k++;
    if (k == w->nlock) return;
    (void)o;
    WandObj *g = &w->lock_glow[k];
    if (!w->lock_lit[k]) g->forced = 0, g->forced_on = 1;   /* 0x48e660(0) */
    if (w->animlog && (g->glow > 0 || g->forced > 0))
        fprintf(w->animlog, "LOCKGLOW %d %u dt=%08x w=%08x %08x %08x %08x %08x %08x %08x %08x %08x %08x\n", t, slot,
                f2u(w->vip_dt), f2u(g->phase), f2u(g->clk1), f2u(g->clk2), f2u(g->pulse), f2u(g->glow), f2u(g->forced),
                (uint32_t)g->forced_on | (uint32_t)g->simple << 8, f2u(g->height), f2u(g->base), f2u(g->timer));
    WandHost h = wand_host(w);
    wand_glow_tick(g, &h, 0, wand_frozen(&w->player), w->vip_dt);   /* her +0xbe8's object is never a lock */
    w->lock_lit[k] = 0;
}

static void pick_fx_tick(World *w, int32_t t)
{
    g_npick = 0;
    if (!w->obj || !w->part) return;
    float eye[3] = { 0, 0, 0 };
    int have_eye = wh_eye(w, eye);
    uint32_t n = w->stamp ? w->nlisted : w->ins.nslots;
    for (uint32_t k = 0; k < n; k++) {
        uint32_t i = w->stamp ? (uint32_t)w->listed[k] : k;
        Obj *o = &w->obj[i];
        if (o->type == 27 && o->model >= 0 && o->sector >= 0) {
            gift_tick(w, o, i, t);
            continue;
        }
        if ((o->type == 22 || o->type == 310) && o->model >= 0 && o->sector >= 0) {
            if (o->type == 22) key_tick(w, o, i, t);
            else klock_tick(w, o, i, t);
            continue;
        }
        if (o->type == 150 && o->model >= 0 && o->sector >= 0) {
            lock_tick(w, o, i, t);
            continue;
        }
        int pow = o->type >= 24 && o->type <= 26;   /* the power-ups' slot 6 0x46de60 / 0x46e050 / 0x46e260 */
        if (o->type != 20 && o->type != 21 && o->type != 23 && !pow) continue;
        if (o->model < 0 || o->sector < 0) continue;
        if (o->type != 20 && o->pick_clock > 0) continue;   /* 0x465f77 */
        float at[3];
        for (int r = 0; r < 3; r++) at[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
        uint8_t was = o->seen;
        o->seen = (uint8_t)sphere_seen(w, at, 40.0f);   /* +0x170 = 40 */
        if (o->seen != was && w->animlog) fprintf(w->animlog, "PSEEN %d %u %d\n", t, i, o->seen);
        if (!o->seen) continue;
        if (!w->wand_hide && have_eye && g_npick + 2 <= PICKQ_MAX) {
            if (pow)   /* 0x49a600(+0xc, 0x10069 + type - 24, 0x10031, 1 - +0x78) */
                part_power_glow(at, eye, 1.0f - o->clear, 105 + (int)o->type - 24, &g_pickq[g_npick],
                                g_picksort[g_npick]);
            else part_pick_glow(at, eye, 1.0f - o->clear, o->type == 20 ? 0 : 1, &g_pickq[g_npick], g_picksort[g_npick]);
            memcpy(g_picksort[g_npick + 1], at, sizeof at);
            g_npick += 2;
        }
        if (!was) {
            if (w->animlog) fprintf(w->animlog, "PORB %d %u %d seed=%u\n", t, i, o->type != 20, crt_rand_seed());
            part_orbit(w->part, at, (int32_t)i, pow ? 2 : o->type != 20);   /* 0x49a960 for a power-up */
        }
    }
}

/* Type 280, the gas jets (src/gasjet.c, docs/GASJET.md). SetTypeInstance's init (slot 1, 0x4608f0) appends it to the
 * list [0x5586dc] and reads its marker */
static GasJet *jet_of(World *w, uint32_t slot)
{
    for (int k = 0; k < w->njet; k++)
        if (w->jet[k].slot == (int32_t)slot) return &w->jet[k];
    return NULL;
}
static void jet_make(World *w, uint32_t slot, float now)
{
    GasJet *j = jet_of(w, slot);
    if (!j) {
        if (w->njet >= (int)(sizeof w->jet / sizeof w->jet[0])) return;
        j = &w->jet[w->njet++];
    }
    float p0[3], p1[3];
    int have = obj_marker1_pts(w, &w->obj[slot], now, p0, p1);
    gasjet_init(j, (int32_t)slot, have, p0, p1);
    if (w->animlog)
        fprintf(w->animlog, "JETINIT %d %u have=%d src=%.3f,%.3f,%.3f dir=%.5f,%.5f,%.5f\n", w->vm ? w->vm->time : 0, slot,
                have, j->src[0], j->src[1], j->src[2], j->dir[0], j->dir[1], j->dir[2]);
}

/* its tick, slot 6 0x460b10 (the frame's listed objects): the puffs due, then the cone's test on player 0; inside it
 * she is hurt with kind 0 and no object (0x461450: hit {0, 0, .., its +0xc, 0, 0, -1}) */
static void jet_tick(World *w, Obj *o, float now)
{
    GasJet *j = jet_of(w, (uint32_t)(o - w->obj));
    if (!j) return;
    float p0[3], p1[3];
    int have = obj_marker1_pts(w, o, now, p0, p1);
    int her = w->player_slot >= 0 && w->obj[w->player_slot].model >= 0;
    if (gasjet_tick(j, w->part, w->fdt, have, p0, p1, her, w->player.pos, PLAYER_HALF)) {
        if (w->animlog)
            fprintf(w->animlog, "JETHIT %d %u feet=%.3f,%.3f,%.3f\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                    w->player.pos[0], w->player.pos[1], w->player.pos[2]);
        player_hurt(w, 0, -1);
    }
}

/* 0x461740 from the pool's frame, before its walk: each jet's batch for camera 0 (its +0xc seen within 2000) */
static void jets_batch(World *w)
{
    for (int k = 0; k < w->njet; k++) {
        GasJet *j = &w->jet[k];
        const Obj *o = &w->obj[j->slot];
        int seen = 0;
        if (o->model >= 0) {
            float c[3];
            for (int r = 0; r < 3; r++) c[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
            seen = cam_sees(w, c, 2000.0f);   /* 0x44fa0000 */
        }
        gasjet_batch(j, seen);
    }
}

/* ---- type 240, the pinwheels (docs/PINWHEEL.md): the class 0x468750 on the sphere base 0x466260; its sparks are
 * the pool's (part_spin, src/particle.c) ---- */

/* SetTypeInstance: the ctor 0x468750 (+0x178 = 0; the base's +0x174 = +0x175 = 0), slot 1 0x468800 (+0x170 = 120,
 * +0x164 &= ~0x1f, the sparks' FX 0x490fc0(0.05, 0.3, 0, 100, 1): with +0x174 clear its timer ends at its first
 * update), slot 2 0x468850 (the base reset 0x456840, +0x178 = 0) */
static void spin_make(World *w, Obj *o, uint32_t slot)
{
    o->pw_on = o->pw_was = o->pw_listed = 0;
    o->seen = 0;
    if (w->part) part_spin(w->part, (int32_t)slot, 0.05f, 0.3f, 0, 100.0f, 1);   /* 0x46883c */
}

/* its tick, slot 6 0x468890 (the frame's listed objects). On: the sphere tick 0x466390 (+0x175 = +0x174, +0x174 =
 * within 5000 of the camera and the sphere of radius 120 in its view) and, unless it was seen the tick before, the
 * sparks' FX again (0x4688c6: every tick while unseen, each timer ending at its first update). Off: +0x174 = 0 alone.
 * Then sound event 0x1c starts as it comes into view and stops as it leaves it */
static void spin_tick_obj(World *w, Obj *o)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    if (o->model < 0) return;
    float at[3];
    obj_at(w, o, at);
    uint8_t s0 = o->seen, w0 = o->pw_was;
    o->pw_listed = 1;
    if (o->pw_on == 1) {
        o->pw_was = o->seen;
        o->seen = (uint8_t)sphere_seen(w, at, 120.0f);
        if (!o->pw_was && w->part) part_spin(w->part, (int32_t)slot, 0.05f, 0.3f, 0, 100.0f, 1);
    } else
        o->seen = 0;
    if (o->seen) {
        if (!o->pw_was) snd_event(0x1c, o, at);   /* 0x456200 */
    } else if (o->pw_was)
        snd_event_stop(0x1c, o);   /* 0x456240 */
    if (w->animlog && (o->seen != s0 || o->pw_was != w0))
        fprintf(w->animlog, "SPIN %d %u seen=%d was=%d d2=%.1f seed=%u\n", w->vm ? w->vm->time : 0, slot, o->seen,
                o->pw_was, o->pw_d2, crt_rand_seed());
}

/* slot 18 0x468870 for one that leaves the frame's list (0x4149d0): the base's 0x42de10, then sound event 0x1c
 * stopped; type 160's 0x46aa50 the same with 0x1e (+0x179 = 0) */
static void spin_unlisted(World *w)
{
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if ((o->type != 240 && o->type != 160) || !o->pw_listed || o->stamp == w->stamp) continue;
        o->pw_listed = 0;
        snd_event_stop(o->type == 240 ? 0x1c : 0x1e, o);
        if (o->type == 160) o->t160_snd = 0;
    }
}

/* ---- type 160 (class 0x46a820 on the sphere base 0x466260; Level_07's 1223..1225 at its end, MG_05's 1375 and 1376
 * at volume 572): a spray of rings that the scripts start with message 420 (docs/PARTICLE.md §38) ---- */

/* its start, slot 34 0x46a940 (message 420): the way from its first marker of bit 1 (0x4372c0(1, out, 0): the second
 * point less the first), normalized, kept at +0x17c; the pool's 100 (0x499860, part_t160) at its +0xc, which read its
 * +0x174; +0x178 = 1. --anim-log: T160 t slot start seen was way seed */
static void t160_start(World *w, Obj *o, float now)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    float p0[3], p1[3], at[3];
    o->pw_on = 1;
    if (o->model < 0 || !obj_marker_mask_pts(w, o, now, 1, 0, p0, p1)) return;   /* the original reads its stack */
    float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
    float l = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (l > 0) {
        float r = 1.0f / l;
        d[0] = d[0] * r, d[1] = d[1] * r, d[2] = d[2] * r;
    }
    obj_at(w, o, at);
    if (w->part) part_t160(w->part, at, d, (int32_t)slot);
    if (w->animlog)
        fprintf(w->animlog, "T160 %d %u start seen=%d was=%d way=%.9g,%.9g,%.9g seed=%u\n", w->vm ? w->vm->time : 0,
                slot, o->seen, o->pw_was, d[0], d[1], d[2], crt_rand_seed());
}

/* its tick, slot 6 0x46a8b0 (the frame's listed objects). Started (+0x178): the start again when +0x174 is set and
 * +0x175 is not (the tick after it came into view), then the sphere tick 0x466390 (+0x175 = +0x174, +0x174 = within
 * 5000 of the camera and the sphere of radius 40 in its view). Then sound event 0x1e (0x456200 / 0x456240) on while
 * it is seen and started, off otherwise. --anim-log: T160 t slot seen was snd */
static void t160_tick(World *w, Obj *o, float now)
{
    uint8_t s0 = o->seen, w0 = o->pw_was, n0 = o->t160_snd;
    float at[3];
    obj_at(w, o, at);
    o->pw_listed = 1;
    if (o->pw_on) {
        if (o->seen && !o->pw_was) t160_start(w, o, now);
        o->pw_was = o->seen;
        o->seen = (uint8_t)sphere_seen(w, at, 40.0f);
    }
    if (o->seen && o->pw_on) {
        if (!o->t160_snd) snd_event(0x1e, o, at), o->t160_snd = 1;
    } else if (o->t160_snd)
        snd_event_stop(0x1e, o), o->t160_snd = 0;
    if (w->animlog && (o->seen != s0 || o->pw_was != w0 || o->t160_snd != n0))
        fprintf(w->animlog, "T160 %d %u seen=%d was=%d snd=%d\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                o->seen, o->pw_was, o->t160_snd);
}

/* ---- type 302, the butterfly areas (src/flutter.c, docs/TOOLS.md §10.7): the class 0x466ce0 on the sphere base
 * 0x466260. Their wings of the frame go to list 4 with tool 4's (g_areaq) ---- */
/* SetTypeInstance: the ctor 0x466ce0 (+0x178 = 1; +0x180's count 0, 0x496220), slot 1 0x466e20 (+0x170 = 100,
 * +0x164 &= ~0x1f), slot 2 0x466e40 (the base reset 0x456840, +0x178 = 1, 0x4967d0 on no butterflies). The owner's
 * axes, scale and +0xc are its .ins placement's: nothing moves it */
static void area_make(World *w, Obj *o)
{
    if (o->model < 0 || !(o->farea = calloc(1, sizeof *o->farea))) return;
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    instance_rot(in, o->farea->rot);
    memcpy(o->farea->scale, in->scale, sizeof o->farea->scale);
    memcpy(o->farea->pos, in->pos, sizeof o->farea->pos);
    o->fa_on = 1;
    o->seen = 0;
}

/* its handler 0x466ea0: 490 [obj, n] (SetButterflyArea) its butterflies (0x496730: n rand() and 0x4967d0's 5 each),
 * +0x17c = n, +0x178 = 1; 491 [obj, on] +0x178 = on == 1 (no script sends it). --anim-log: AREA t slot n seed */
static void area_msg(World *w, Obj *o, const EkoMsg *m, int32_t t)
{
    if (!o->farea || m->nargs < 2) return;
    if (m->id == 491) {
        o->fa_on = m->args[1] == 1;
        return;
    }
    flutter_area_set(o->farea, (int32_t)m->args[1]);
    o->fa_on = 1;
    if (w->animlog)
        fprintf(w->animlog, "AREA %d %u n=%d seed=%u\n", t, (uint32_t)(o - w->obj), o->farea->n, crt_rand_seed());
}

/* its tick, slot 6 0x466e60 (the frame's listed objects): on, the sphere tick 0x466390 (+0x174 = within 5000 of the
 * camera and the sphere of radius 100 about +0xc in its view) and, when seen, 0x4968b0 with the game's dt of the
 * frame before and the game clock; off, +0x174 = 0. --anim-log: AREAF t slot seed and the first one's pos */
static void area_tick_obj(World *w, Obj *o, float now)
{
    if (!o->farea) return;
    if (o->fa_on != 1) {
        o->seen = 0;
        return;
    }
    o->seen = (uint8_t)sphere_seen(w, o->farea->pos, 100.0f);
    if (!o->seen) return;
    g_nareaq += flutter_area_fly(o->farea, w->vip_dt, now, g_areaq + g_nareaq, AREAQ_MAX - g_nareaq);
    if (w->animlog && o->farea->n)
        fprintf(w->animlog, "AREAF %d %u seed=%u %.9g %.9g %.9g\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                crt_rand_seed(), o->farea->b[0].pos[0], o->farea->b[0].pos[1], o->farea->b[0].pos[2]);
}

/* ---- type 301, the beehives (src/flutter.c, docs/TOOLS.md §10.8): the class 0x467fb0 on the sphere base 0x466260. Their
 * billboards of the frame go to list 4 (g_hiveq) ---- */
/* SetTypeInstance: the ctor 0x467fb0 (+0x178 = +0x424 = 1), slot 1 0x4680a0 (+0x170 = 800, +0x164 &= ~0x1f, attached
 * (0x413a50); +0x418 = its first bit-1 marker's second point (0x4372c0(1, out, 0)) less +0xc, normalized; the bees
 * 0x496e90(this, +0x424): 3 rand() a bee; +0x410 = +0x414 = 0), slot 2 0x468680 (the base reset 0x456840,
 * +0x178 = 1). Nothing moves it. --anim-log: HIVE t slot what mode seed (make: its pos and way) */
static void hive_make(World *w, Obj *o, float now)
{
    if (o->model < 0 || !(o->hive = calloc(1, sizeof *o->hive))) return;
    Hive *f = o->hive;
    obj_at(w, o, f->pos);
    float p0[3], p1[3];
    if (obj_marker_mask_pts(w, o, now, 1, 0, p0, p1)) {
        float *v = f->way;
        for (int k = 0; k < 3; k++) v[k] = p1[k] - f->pos[k];
        float l = sqrtf((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
        if (l > 0) {
            float r = 1.0f / l;
            v[0] = r * v[0], v[1] = r * v[1], v[2] = r * v[2];
        }
    }
    o->hv_mode = 1;
    hive_set(f, o->hv_mode);
    o->hv_snd = -1;
    o->hv_vol = 0;
    o->hv_on = 1;
    o->hv_listed = 0;
    o->seen = 0;
    if (w->animlog)
        fprintf(w->animlog, "HIVE %d %u make mode=%d seed=%u pos=%.9g,%.9g,%.9g way=%.9g,%.9g,%.9g\n",
                w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj), f->mode, crt_rand_seed(), f->pos[0], f->pos[1],
                f->pos[2], f->way[0], f->way[1], f->way[2]);
}

/* its handler 0x4682c0: 485 [obj, on] +0x424 = on == 1 (on: +0x178 = 2), then 0x496e90(this, +0x424); 486 [obj, on]
 * the bees called (0x497540 .. 0x497500; mode 1: +0x178 = 1 on, 2 off); 487 [obj] +0x178 = 1 and 0x496e90(this, 1)
 * (+0x424 kept); 488 [obj] +0x178 = 0 */
static void hive_msg(World *w, Obj *o, const EkoMsg *m, int32_t t)
{
    Hive *f = o->hive;
    if (!f) return;
    int on = m->nargs >= 2 && m->args[1] == 1;
    switch (m->id) {
    case 485:
        if (on) o->hv_mode = 1, o->hv_on = 2;
        else o->hv_mode = 0;
        hive_set(f, o->hv_mode);
        break;
    case 486:
        if (f->mode == 1) o->hv_on = on ? 1 : 2;
        hive_call(f, on);
        break;
    case 487:
        o->hv_on = 1;
        hive_set(f, 1);
        break;
    case 488:
        o->hv_on = 0;
        break;
    }
    if (w->animlog)
        fprintf(w->animlog, "HIVE %d %u m%u on=%d mode=%d seed=%u\n", t, (uint32_t)(o - w->obj), m->id, on, f->mode,
                crt_rand_seed());
}

/* 0x4683d0 (and slot 18 0x4681a0): its sound stopped (0x42cb70) */
static void hive_sound_stop(Obj *o)
{
    if (o->hv_snd < 0) return;
    snd_stop(o->hv_snd);
    o->hv_snd = -1;
}

/* its tick, slot 6 0x4681b0 (the frame's listed objects), with the game's dt of the frame before: +0x178 1 or 2, the
 * sphere tick 0x466390 (radius 800) and, when seen, the bees 0x4971d0; mode 2 sets +0x178 = 0 (no script gives it);
 * otherwise +0x174 = 0. Then its sound: while the first bee is out (0x4975b0) sound event 0xb loops at the object
 * (0x468400: 0x45efc0(sample, this, range x 100, volume x 0.01, 1, -1, 0)), its volume up by dt x 0.5 to 1; else
 * down to 0, where it stops. Each tick sets the voice's volume (0x468460: volume x the event's x 0.01).
 * --anim-log: HIVEF t slot seed, the first bee's state and pos; HIVESND t slot on/off */
static void hive_tick_obj(World *w, Obj *o)
{
    Hive *f = o->hive;
    if (!f) return;
    uint32_t slot = (uint32_t)(o - w->obj);
    float dt = w->vip_dt;
    o->hv_listed = 1;
    if (o->hv_on == 1 || o->hv_on == 2) {
        o->seen = (uint8_t)sphere_seen(w, f->pos, 800.0f);   /* +0x170 = 800 */
        if (o->seen) {
            g_nhive += hive_tick(f, dt, g_hiveq + g_nhive, HIVEQ_MAX - g_nhive);
            if (w->animlog)
                fprintf(w->animlog, "HIVEF %d %u seed=%u %d %.9g %.9g %.9g\n", w->vm ? w->vm->time : 0, slot,
                        crt_rand_seed(), f->b[0].state, f->b[0].pos[0], f->b[0].pos[1], f->b[0].pos[2]);
        }
        if (f->mode == 2) o->hv_on = 0;
    } else
        o->seen = 0;
    float ev = snd_event_volume(0xb);
    if (hive_active(f)) {
        if (o->hv_snd < 0) {   /* 0x468400 */
            o->hv_snd = snd_play(snd_event_sample(0xb), f->pos, snd_event_range(0xb) * 100.0f, ev * 0.01f, 1.0f,
                                 -1.0f, 0);
            if (w->animlog && o->hv_snd >= 0)
                fprintf(w->animlog, "HIVESND %d %u on\n", w->vm ? w->vm->time : 0, slot);
        }
        o->hv_vol = dt * 0.5f + o->hv_vol;   /* 0x4bbd50 */
        if (o->hv_vol > 1.0f) o->hv_vol = 1.0f;
        if (o->hv_snd >= 0) snd_set_volume(o->hv_snd, (o->hv_vol * ev) * 0.01f);
        return;
    }
    o->hv_vol = o->hv_vol - dt * 0.5f;
    if (o->hv_vol < 0) o->hv_vol = 0;
    if (o->hv_snd >= 0) snd_set_volume(o->hv_snd, (o->hv_vol * ev) * 0.01f);
    if (!(o->hv_vol > 0) && o->hv_snd >= 0) {
        hive_sound_stop(o);
        if (w->animlog) fprintf(w->animlog, "HIVESND %d %u off\n", w->vm ? w->vm->time : 0, slot);
    }
}

/* slot 18 0x4681a0 for one that leaves the frame's list (0x4149d0): its sound stopped */
static void hive_unlisted(World *w)
{
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if (o->type != 301 || !o->hv_listed || o->stamp == w->stamp) continue;
        o->hv_listed = 0;
        hive_sound_stop(o);
    }
}

/* ---- type 303, the fireflies (src/flutter.c, docs/TOOLS.md §10.10): the class 0x467d30 on the sphere base 0x466260. Its
 * billboards of the frame go to lists 5 and 4 with the hives' (g_hiveq) ---- */
/* SetTypeInstance: the ctor 0x467d30 (+0x178 = 1), slot 1 0x467e20 (+0x170 = 100, +0x164 &= ~0x1f, attached
 * (0x413a50); +0x27c = its first bit-1 marker's second point less +0xc, normalized, which nothing reads; then
 * 0x496a60(this): 8 rand() a billboard), slot 2 0x468680 (the base reset 0x456840, +0x178 = 1). Nothing moves it.
 * --anim-log: FIREFLY t slot what seed */
static void firefly_make(World *w, Obj *o)
{
    if (o->model < 0 || !(o->firefly = calloc(1, sizeof *o->firefly))) return;
    obj_at(w, o, o->firefly->pos);
    firefly_set(o->firefly);
    o->ff_on = 1;
    o->seen = 0;
    if (w->animlog)
        fprintf(w->animlog, "FIREFLY %d %u make seed=%u pos=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), crt_rand_seed(), o->firefly->pos[0], o->firefly->pos[1],
                o->firefly->pos[2]);
}

/* its handler 0x467f50: 483 [obj, on] on == 1: +0x178 = 1 and the set 0x496a60 again; else +0x178 = 0. Other
 * messages go to the base handler 0x456a40 */
static void firefly_msg(World *w, Obj *o, const EkoMsg *m, int32_t t)
{
    if (!o->firefly || m->nargs < 2) return;
    if (m->args[1] == 1) {
        o->ff_on = 1;
        firefly_set(o->firefly);
    } else
        o->ff_on = 0;
    if (w->animlog)
        fprintf(w->animlog, "FIREFLY %d %u m483 on=%d seed=%u\n", t, (uint32_t)(o - w->obj), o->ff_on,
                crt_rand_seed());
}

/* its tick, slot 6 0x467f10 (the frame's listed objects): +0x178 = 1, the sphere tick 0x466390 (radius 100) and, when
 * seen, 0x496c00 with the game's dt of the frame before and the game clock; otherwise +0x174 = 0.
 * --anim-log: FIREFLYF t slot seed dt and the first one's pos */
static void firefly_tick_obj(World *w, Obj *o, float now)
{
    Firefly *f = o->firefly;
    if (!f) return;
    if (o->ff_on != 1) {
        o->seen = 0;
        return;
    }
    o->seen = (uint8_t)sphere_seen(w, f->pos, 100.0f);
    if (!o->seen) return;
    g_nhive += firefly_tick(f, w->vip_dt, now, g_hiveq + g_nhive, HIVEQ_MAX - g_nhive);
    if (w->animlog)
        fprintf(w->animlog, "FIREFLYF %d %u seed=%u dt=%.9g %.9g %.9g %.9g\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), crt_rand_seed(), w->vip_dt, f->b[0].pos[0], f->b[0].pos[1], f->b[0].pos[2]);
}

/* ---- type 300, the dandelions (src/flutter.c, docs/TOOLS.md §10.11): the class 0x4684c0 on the sphere base
 * 0x466260, a billboard over the object that blows its seeds. Its billboards of the frame go to list 4 with the
 * hives' (g_hiveq) ---- */
/* its +0xc and +0x228: the first bit-1 marker's second point (0x4372c0(1, out, 0)) less +0xc, normalized */
static void dandelion_way(World *w, Obj *o, float now, float pos[3], float way[3])
{
    obj_at(w, o, pos);
    float p0[3], p1[3];
    way[0] = way[1] = way[2] = 0;
    if (!obj_marker_mask_pts(w, o, now, 1, 0, p0, p1)) return;
    for (int k = 0; k < 3; k++) way[k] = p1[k] - pos[k];
    float l = sqrtf((way[0] * way[0] + way[1] * way[1]) + way[2] * way[2]);
    if (l > 0) {
        float r = 1.0f / l;
        way[0] = r * way[0], way[1] = r * way[1], way[2] = r * way[2];
    }
}

/* SetTypeInstance: the ctor 0x4684c0 (+0x178 = 1), slot 1 0x4685b0 (+0x170 = 100 (0x466380), +0x164 &= ~0x1f,
 * attached (0x413a50); +0x228 its way; the set 0x497930(+0xc, +0x228)), slot 2 0x468680 (the base reset 0x456840,
 * +0x178 = 1). Nothing moves it. --anim-log: DANDELION t slot what seed */
static void dandelion_make(World *w, Obj *o, float now)
{
    if (o->model < 0 || !(o->dandelion = calloc(1, sizeof *o->dandelion))) return;
    float pos[3], way[3];
    dandelion_way(w, o, now, pos, way);
    dandelion_set(o->dandelion, pos, way);
    o->dd_on = 1;
    o->seen = 0;
    if (w->animlog)
        fprintf(w->animlog, "DANDELION %d %u make pos=%.9g,%.9g,%.9g way=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), pos[0], pos[1], pos[2], way[0], way[1], way[2]);
}

/* its handler 0x4686e0: 475 [obj] the burst 0x497b00; 476 [obj] +0x178 = 1 and the set 0x497930(+0xc, +0x228) again;
 * 477 [obj] +0x178 = 0. Other messages go to the base handler 0x456a40 */
static void dandelion_msg(World *w, Obj *o, const EkoMsg *m, int32_t t, float now)
{
    if (!o->dandelion) return;
    if (m->id == 475) {
        if (w->part) dandelion_blow(o->dandelion, w->part);
    } else if (m->id == 476) {
        float pos[3], way[3];
        o->dd_on = 1;
        dandelion_way(w, o, now, pos, way);
        dandelion_set(o->dandelion, pos, way);
    } else
        o->dd_on = 0;
    if (w->animlog)
        fprintf(w->animlog, "DANDELION %d %u m%u on=%d seed=%u\n", t, (uint32_t)(o - w->obj), m->id, o->dd_on,
                crt_rand_seed());
}

/* its tick, slot 6 0x4686a0 (the frame's listed objects): +0x178 = 1, the sphere tick 0x466390 (radius 100) and, when
 * seen, 0x4979c0 with the game's dt of the frame before; otherwise +0x174 = 0.
 * --anim-log: DANDELIONF t slot dt on timer alpha */
static void dandelion_tick_obj(World *w, Obj *o)
{
    Dandelion *f = o->dandelion;
    if (!f) return;
    if (o->dd_on != 1) {
        o->seen = 0;
        return;
    }
    float pos[3];
    obj_at(w, o, pos);
    o->seen = (uint8_t)sphere_seen(w, pos, 100.0f);
    if (!o->seen) return;
    g_nhive += dandelion_tick(f, w->vip_dt, g_hiveq + g_nhive, HIVEQ_MAX - g_nhive);
    if (w->animlog)
        fprintf(w->animlog, "DANDELIONF %d %u dt=%.9g on=%d %.9g %u\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                w->vip_dt, f->on, f->timer, f->q.rgba[3]);
}

/* ---- type 370, the sound emitters (Level_02's 15, model 23: a node that flies a 15 s loop) ---- */

/* rand() / 32767 (0x41fff0: fild, fdiv 0x4ca688) */
static float emit_rand01(void) { return (float)crt_rand() / 32767.0f; }

/* slot 1 0x466130, after the base init 0x456800: +0x170 = +0xc, +0x16c = 0x45efc0(the 1130 table's sample rand() % 2
 * + 5 (0x4711e0), this, 500, 1, 1, -1, +0x170), a loop at the object that nothing stops (its slots 17 and 18 are the
 * empty 0x42de10), then +0x17c = rand01 x 2. --anim-log: EMIT t slot make sample seed */
static void emit_make(World *w, Obj *o)
{
    obj_at(w, o, o->em_pos);
    int32_t s = mh_sample(w, (int32_t)crt_rand() % 2 + 5);
    o->em_snd = s >= 0 ? snd_play((uint32_t)s, o->em_pos, 500.0f, 1.0f, 1.0f, -1.0f, 0) : -1;
    o->em_clock = emit_rand01() * 2.0f;
    if (w->animlog)
        fprintf(w->animlog, "EMIT %d %u make %d seed=%u clock=%.9g\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                s, crt_rand_seed(), o->em_clock);
}

/* slot 4 0x4661a0, from the walk's third loop (0x402a5e: each listed object whose cull passed, after their slot 3):
 * +0x170 = the posed point of the model's first mesh node, else marker node, whose N+8 holds bit 2 (0x4353f0(+0x170,
 * 2, 1), kept when none), which its loop follows (+0x16c's +0x64); +0x17c -= the game's dt (the frame before's, as
 * the walk runs before 0x487a70 sets it), and when that leaves it at 0 or below, +0x17c = rand01 x 4 + 2 and the
 * sample rand() % 3 + 7 plays once there (0x45ef80(s, 0, 500, 1, 1, +0x170)). --anim-log: EMITF t slot seed clock
 * pos; EMIT t slot play sample */
static void emit_tick(World *w, Obj *o, float now)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    const InsModel *md = &w->ins.model[o->model];
    int nd = -1;
    for (uint32_t i = 0; i < md->nmesh && nd < 0; i++)
        if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head1 & 2)) nd = (int)md->mesh[i];
    for (uint32_t i = 0; i < md->nmarker && nd < 0; i++)
        if (md->marker[i] >= 1 && md->marker[i] <= md->nnode && (md->node[md->marker[i] - 1].head1 & 2))
            nd = (int)md->marker[i];
    if (nd > 0 && w->pose && w->astate) {
        int a;
        float f;
        obj_clock(w, (int32_t)slot, now);   /* posed by slot 3 first when not this frame */
        obj_pose(w, o, now, &a, &f);
        for (int k = 0; k < 3; k++) o->em_pos[k] = w->pose[nd].m[k][3];
    }
    if (o->em_snd >= 0) snd_set_pos(o->em_snd, o->em_pos);
    o->em_clock = (float)(o->em_clock - w->vip_dt);
    if (w->animlog)
        fprintf(w->animlog, "EMITF %d %u seed=%u clock=%.9g pos=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, slot,
                crt_rand_seed(), o->em_clock, o->em_pos[0], o->em_pos[1], o->em_pos[2]);
    if (o->em_clock > 0.0f) return;
    o->em_clock = emit_rand01() * 4.0f + 2.0f;   /* 0x4bbe24, 0x4bbdc0 */
    int32_t s = mh_sample(w, (int32_t)crt_rand() % 3 + 7);
    if (s >= 0) snd_play((uint32_t)s, o->em_pos, 500.0f, 1.0f, 1.0f, 0, 0);
    if (w->animlog) fprintf(w->animlog, "EMIT %d %u play %d\n", w->vm ? w->vm->time : 0, slot, s);
}

/* the walk 0x402990's third loop: slot 4 of each listed object whose cull passed, but the players', in the list's
 * order. Only type 370's does anything */
static void walk_slot4(World *w, float now)
{
    for (uint32_t i = 0; w->obj && i < w->nlisted; i++) {
        Obj *o = &w->obj[w->listed[i]];
        if (o->drawn && o->model >= 0 && o->type == 370) emit_tick(w, o, now);
    }
}

/* ---- type 11, the exploding boxes (src/crate.c, docs/TOOLS.md §10.9) ---- */
/* slot 2 0x46f490: +0x164 bit 0x800 by the kind (not ported: her aim reads it), the base reset 0x456840, the
 * message mask's bit 4 cleared, +8 &= ~0x60, +0x178 = +0x174, +0x150 = 1 (the whole box's packs), +0x170 = 0,
 * +0x180 = -1, slot 29 (0, 1) (the fade snapped to 0), re-celled where it is (0x413ab0(0)), the arrays cleared */
static void crate_reset_obj(World *w, Obj *o)
{
    uint32_t slot = (uint32_t)(o - w->obj);
    crate_reset(o->crate);
    if (w->vm) eko_msgmask_clear(w->vm, slot, 4);
    o->moves = o->gone = 0;
    o->mask = 1;
    o->clear = o->clear_to = 0;
    if (o->sector >= 0) {
        obj_detach(w, slot);
        obj_attach(w, slot);
    }
}

/* SetTypeInstance: the ctor 0x46f080, slot 1 0x46f240 (the base init 0x456800, the arrays, 6 rand()), slot 2.
 * --anim-log: CRATE t slot make seed */
static void crate_make(World *w, Obj *o)
{
    if (o->model < 0 || !(o->crate = calloc(1, sizeof *o->crate))) return;
    if (!crate_init(o->crate, w->ins.model[o->model].nmesh)) {   /* 0: no room */
        free(o->crate);
        o->crate = NULL;
        return;
    }
    crate_reset_obj(w, o);
    if (w->animlog)
        fprintf(w->animlog, "CRATE %d %u make seed=%u\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                crt_rand_seed());
}

/* the posed mesh nodes as the original's frame matrices (rows the images of x, y, z, then the translation), their
 * N+0x60 and whether each is a piece (N+0x20 & +0x150) */
static void crate_mats(const World *w, const Obj *o, float (*M)[12], float (*cen)[3], uint8_t *on)
{
    const InsModel *md = &w->ins.model[o->model];
    for (uint32_t i = 0; i < md->nmesh; i++) {
        uint32_t k = md->mesh[i];
        const InsNode *n = &md->node[k - 1];
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) M[i][3 * a + b] = w->pose[k].m[b][a];
            M[i][9 + a] = w->pose[k].m[a][3];
            cen[i][a] = n->center[a];
        }
        on[i] = (n->group & o->mask) != 0;
    }
}

/* 345 0x46f890: +0x150 = 0x100000 (the pieces' packs), the burst 0x492de0 at +0xc less 50 in y, then sound 0x6a or
 * 0x6b (one rand()). 340 0x46f8f0(0): sound 0x6c (0x46f860, kind 0), +0x150 = 0x100000, +0x64 = 0xfff and slot 3 (1)
 * (posed now), the ground under +0xc + (0, 1, 0) (0x4816b0) + 75, the pieces thrown (crate_blow), then +8 |= 0x60
 * (on the dynamic list; skipped by the floor and the walls), state 1 for 2 s, slot 28 (0.01), slot 29 (1, 0) and the
 * message mask's bit 4. --anim-log: CRATE t slot m345 / m340 seed ground */
static void crate_msg(World *w, Obj *o, uint32_t id, float now)
{
    Crate *c = o->crate;
    if (!c) return;
    uint32_t slot = (uint32_t)(o - w->obj);
    float p[3];
    obj_at(w, o, p);
    if (id == 345) {
        o->mask = 0x100000;
        float at[3] = { p[0], p[1] - 50.0f, p[2] };   /* 0x4bbdac */
        if (w->part) part_crate_hit(w->part, at);
        int32_t ev = (int32_t)(crt_rand() % 2u) + 0x6a;   /* 0x41ffc0(2) */
        snd_event(ev, NULL, NULL);
        if (w->animlog)
            fprintf(w->animlog, "CRATE %d %u m345 seed=%u\n", w->vm ? w->vm->time : 0, slot, crt_rand_seed());
        return;
    }
    snd_event(0x6c, NULL, NULL);
    o->mask = 0x100000;
    o->pgen = 0;
    if (!obj_clock(w, (int32_t)slot, now)) return;
    const InsModel *md = &w->ins.model[o->model];
    float (*M)[12] = malloc(md->nmesh * sizeof *M);
    float (*cen)[3] = malloc(md->nmesh * sizeof *cen);
    uint8_t *on = malloc(md->nmesh);
    if (M && cen && on) {
        crate_mats(w, o, M, cen, on);
        float q[3] = { p[0], p[1] + 1.0f, p[2] };
        GelFloor f;
        floor_query(w, q, now, &f);
        float ground = f.type == 0 || f.type == 1 ? q[1] : q[1] - f.dist;
        crate_blow(c, (const float (*)[12])M, (const float (*)[3])cen, on, ground);
        c->igen = w->pose_gen;   /* posed in this frame: its pieces move from the next */
        o->moves = o->gone = 1;
        o->clear_rate = 0.01f;   /* 0x3c23d70a */
        o->clear_to = 1.0f;
        if (w->vm) eko_msgmask_set(w->vm, slot, 4);
    }
    free(M);
    free(cen);
    free(on);
    if (w->animlog)
        fprintf(w->animlog, "CRATE %d %u m340 seed=%u ground=%.9g\n", w->vm ? w->vm->time : 0, slot, crt_rand_seed(),
                c->floor);
}

/* its tick, slot 6 0x46f610 (the frame's listed objects), with the game's dt: state 1 counts +0x17c down (at 0 state
 * 2; from 1 the fade's rate 1/s), state 2 waits for the fade past 0.99 (0x4bd3c0), then state 3 for +0x18c s (or
 * detached without +0x188), state 3 counts +0x190 down and then slot 2, slot 29 (1, 1), slot 28 (1), slot 29 (0, 0):
 * back, faded in over 1 s. The base fade 0x456920 that ends it is clear_tick_all's. Message 346's variable is not
 * ported (no script sends it). --anim-log: CRATE t slot state */
static void crate_tick_obj(World *w, Obj *o)
{
    Crate *c = o->crate;
    if (!c) return;
    uint32_t slot = (uint32_t)(o - w->obj);
    int32_t was = c->state;
    float dt = w->fdt;
    switch (c->state) {
    case 1:
        c->t17c = c->t17c - dt;
        if (c->t17c <= 0.0f) c->state = 2;
        if (c->t17c <= 1.0f) o->clear_rate = 1.0f;
        break;
    case 2:
        if (!(o->clear > 0.99f)) break;
        if (c->respawn) {
            c->state = 3;
            c->t190 = c->back;
        } else
            obj_detach(w, slot);   /* 0x413b10 */
        break;
    case 3:
        c->t190 = c->t190 - dt;
        if (c->t190 > 0.0f) break;
        crate_reset_obj(w, o);
        o->clear = o->clear_to = 1.0f;
        o->clear_rate = 1.0f;
        o->clear_to = 0.0f;
        break;
    }
    if (w->animlog && c->state != was)
        fprintf(w->animlog, "CRATE %d %u state=%d\n", w->vm ? w->vm->time : 0, slot, c->state);
}

/* slot 3 0x4701e0 in state 1: posed without the clock (0x43de80, +0x64 = the frame), then once a frame (not paused)
 * the pieces moved by the game's dt (crate_step) and each piece's matrix turned and moved (crate_place). The port
 * poses into a scratch w->pose from the box's (still) animation, so each pose places the pieces again; they move in
 * the first pose of a frame whose clock has run (Obj.pgen). --anim-log: CRATEF t slot dt, each piece's offset */
static void crate_pose(World *w, const Obj *o)
{
    Crate *c = o->crate;
    const InsModel *md = &w->ins.model[o->model];
    if (!md->nmesh || md->nmesh != c->n) return;
    float (*M)[12] = malloc(md->nmesh * sizeof *M);
    float (*cen)[3] = malloc(md->nmesh * sizeof *cen);
    uint8_t *on = malloc(md->nmesh);
    if (M && cen && on) {
        crate_mats(w, o, M, cen, on);
        if (o->pgen == w->pose_gen && c->igen != w->pose_gen) {
            c->igen = w->pose_gen;
            crate_step(c, w->fdt, (const float (*)[12])M, (const float (*)[3])cen, on);
            if (w->animlog) {
                fprintf(w->animlog, "CRATEF %d %u dt=%.9g", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj), w->fdt);
                for (uint32_t i = 0; i < c->n; i++)
                    if (on[i]) fprintf(w->animlog, " %.9g,%.9g,%.9g", c->off[i][0], c->off[i][1], c->off[i][2]);
                fputc('\n', w->animlog);
            }
        }
        crate_place(c, M, (const float (*)[3])cen, on);
        for (uint32_t i = 0; i < md->nmesh; i++) {
            uint32_t k = md->mesh[i];
            if (!on[i]) continue;
            for (int a = 0; a < 3; a++) {
                for (int b = 0; b < 3; b++) w->pose[k].m[b][a] = M[i][3 * a + b];
                w->pose[k].m[a][3] = M[i][9 + a];
            }
        }
    }
    free(M);
    free(cen);
    free(on);
}

/* ---- type 170, the blowers (src/wind.c, docs/WIND.md) ---- */
static Wind *wind_of(World *w, uint32_t slot)
{
    for (int k = 0; k < w->nwind; k++)
        if (w->wind[k].slot == (int32_t)slot) return &w->wind[k];
    return NULL;
}

static void obj_at(const World *w, const Obj *o, float p[3]);

/* SetTypeInstance: the ctor 0x46a080 lists it (0x5594b8, at most 64), then slots 1 and 2 each start the leaves */
static void wind_make(World *w, uint32_t slot)
{
    Wind *b = wind_of(w, slot);
    if (!b) {
        if (!w->wind && !(w->wind = calloc(WIND_MAX, sizeof *w->wind))) return;
        if (w->nwind >= WIND_MAX) {
            fprintf(stderr, "Too many Blowing Instance (max is %d)\n", WIND_MAX);
            return;
        }
        b = &w->wind[w->nwind++];
    }
    wind_ctor(b, (int32_t)slot);
    wind_start(b);   /* slot 1 0x46a220 */
    wind_start(b);   /* slot 2 0x46a250 */
    if (w->animlog)
        fprintf(w->animlog, "WINDINIT %d %u n=%d seed=%u\n", w->vm ? w->vm->time : 0, slot, w->nwind, crt_rand_seed());
}

/* its tick, slot 6 0x46a280 (the frame's listed objects): the strength, the sphere test of radius len (0x466390), the
 * sound started as it comes into view and stopped out of it, the leaves in view into the frame's quads */
static void wind_tick_obj(World *w, Obj *o)
{
    Wind *b = wind_of(w, (uint32_t)(o - w->obj));
    if (!b || o->model < 0) return;
    float at[3];
    obj_at(w, o, at);
    int seen = sphere_seen(w, at, b->len);
    float p0 = b->power;
    WindOut out = { g_spr.q, g_spr.nq, SPR_MAX, g_spr.m, g_spr.nm, SPR_MAX };
    int s = wind_tick(b, w->fdt, seen, w->vip_dt, w->wand_hide ? NULL : &out);
    if (!w->wand_hide) g_spr.nq = out.nq, g_spr.nm = out.nm;
    if (s > 0) snd_event(wind_sound(b), o, at);
    else if (s < 0) snd_event_stop(wind_sound(b), o);
    if (w->animlog && (s > 0 || (s < 0 && b->was_seen) || p0 != b->power))
        fprintf(w->animlog, "WIND %d %u power=%.4f seen=%d\n", w->vm ? w->vm->time : 0, (uint32_t)(o - w->obj),
                b->power, b->seen);
}

/* her physics 0x478fd1..0x479148, before the sweep: 0x46a560 on her feet +0x240 (entering: +0x3d8 clear). In a cone
 * her step +0x250 gains its way (normalized again) x +0x3ec x 400, her controller is posted 47 (slot 4) and the jumper
 * reset (0x44cb40); entering, sound 0x15 and 0x68 + rand() % 2. Leaving, sound 0x16 and, one time in three, 0x71 */
static void wind_push(World *w, AnimCtl *c)
{
    Player *p = &w->player;
    const Wind *list[WIND_MAX];
    uint8_t att[WIND_MAX];
    for (int k = 0; k < w->nwind; k++) {
        list[k] = &w->wind[k];
        att[k] = w->obj[w->wind[k].slot].sector >= 0;
    }
    float d[3];
    if (wind_test(list, att, w->nwind, p->pos, !w->in_wind, d)) {
        float n = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
        if (n > 0) {
            float k = 1.0f / n;
            d[0] = d[0] * k, d[1] = d[1] * k, d[2] = d[2] * k;
        }
        float f = w->fdt * 400.0f;   /* 0x4bd478 */
        for (int i = 0; i < 3; i++) p->step[i] = d[i] * f + p->step[i];
        anim_ctl_post(c, 47);
        player_jump_reset(p);
        if (!w->in_wind) {
            snd_event(0x15, NULL, NULL);
            snd_event(0x68 + (int32_t)(crt_rand() % 2), NULL, NULL);
            if (w->animlog)
                fprintf(w->animlog, "WINDIN %d 1 dir=%.5f,%.5f,%.5f feet=%.3f,%.3f,%.3f\n", w->vm ? w->vm->time : 0,
                        d[0], d[1], d[2], p->pos[0], p->pos[1], p->pos[2]);
        }
        w->in_wind = 1;
    } else {
        if (w->in_wind) {
            snd_event(0x16, NULL, NULL);
            if (crt_rand() % 3 == 0) snd_event(0x71, NULL, NULL);
            if (w->animlog)
                fprintf(w->animlog, "WINDIN %d 0 feet=%.3f,%.3f,%.3f\n", w->vm ? w->vm->time : 0, p->pos[0],
                        p->pos[1], p->pos[2]);
        }
        w->in_wind = 0;
    }
}

/* ---- types 230..232, the clouds (src/cloud.c, docs/CLOUD.md) ---- */
static int is_cloud(uint32_t type) { return type >= 230 && type <= 232; }

static Cloud *cloud_of(World *w, uint32_t slot)
{
    for (int k = 0; k < w->ncloud; k++)
        if (w->cloud[k].slot == (int32_t)slot) return &w->cloud[k];
    return NULL;
}

/* one call of a cloud's slot 3 (0x487f00), by whatever caller: its count; the call that finds it at 0 adds the cloud
 * to player 0's no-collide list (0x44cab0(0), 0x4799d0) */
static void cloud_tap(World *w, uint32_t slot)
{
    Cloud *c = cloud_of(w, slot);
    if (!c || !cloud_count(c)) return;
    if (w->nnocol >= (int)(sizeof w->nocol / sizeof w->nocol[0])) {
        fprintf(stderr, "Too many no collide instance!!!\n");
        return;
    }
    w->nocol[w->nnocol++] = (int32_t)slot;
    if (w->animlog) fprintf(w->animlog, "NOCOL %d %u n=%d\n", w->vm ? w->vm->time : 0, slot, w->nnocol);
}

/* message 1200 with 230..232: SetTypeInstance's 0x488900(type), then the init 0x488090: after the base init and its
 * attach, its own slot 3 (1) poses it; then the puffs over the top face of its first press node (cloud_init), and its
 * texture list's first entry shows the cloud's frame (+0x124: mode 7, frame +0x61c) */
static void cloud_make(World *w, uint32_t slot, uint32_t type, float now)
{
    Cloud *c = cloud_of(w, slot);
    if (!c) {
        if (w->ncloud >= w->ccap) {
            int cap = w->ccap ? w->ccap * 2 : 64;
            Cloud *n = realloc(w->cloud, (size_t)cap * sizeof *n);
            if (!n) return;
            w->cloud = n, w->ccap = cap;
        }
        c = &w->cloud[w->ncloud++];
    }
    cloud_setup(c, (int32_t)slot, type);
    Obj *o = &w->obj[slot];
    if (o->model < 0) return;
    obj_clock(w, (int32_t)slot, now);
    cloud_tap(w, slot);
    int anim;
    float frame;
    obj_pose(w, o, now, &anim, &frame);
    const InsModel *md = &w->ins.model[o->model];
    int ok = md->npress && cloud_init(c, md, &w->pose[md->press[0]]);
    if (o->tex.n) {
        o->tex.e[0].mode = 7;
        o->tex.e[0].frame = c->frame;
    }
    if (w->animlog)   /* --anim-log: CLOUDINIT t slot type ok puff0 puff4 puff14 (their points), the rand() seed after */
        fprintf(w->animlog, "CLOUDINIT %d %u %u ok=%d p0=%.3f,%.3f,%.3f p4=%.3f,%.3f,%.3f p14=%.3f,%.3f,%.3f seed=%u\n",
                w->vm ? w->vm->time : 0, slot, type, ok, c->p[0].pt[0], c->p[0].pt[1], c->p[0].pt[2], c->p[4].pt[0],
                c->p[4].pt[1], c->p[4].pt[2], c->p[14].pt[0], c->p[14].pt[1], c->p[14].pt[2], crt_rand_seed());
}

/* ---- type 220 but on the Garden, the swaying quads (src/sway.c, docs/SWAY.md) ---- */
/* SetTypeInstance's case 0x4058eb: the base object when App+0xe4 is 14 (the Garden), else this class */
static int is_sway(const World *w, uint32_t type) { return type == 220 && w->level_index != 14; }

static Sway *sway_of(World *w, uint32_t slot)
{
    for (int k = 0; k < w->nsway; k++)
        if (w->sway[k].slot == (int32_t)slot) return &w->sway[k];
    return NULL;
}

/* message 1200 with 220: slot 1 0x488f20, the record's init 0x4889d0 (3 rand()) and +0x214 = 0; no base init */
static void sway_make(World *w, uint32_t slot)
{
    Sway *s = sway_of(w, slot);
    if (!s) {
        if (w->nsway >= w->swcap) {
            int cap = w->swcap ? w->swcap * 2 : 64;
            Sway *n = realloc(w->sway, (size_t)cap * sizeof *n);
            if (!n) return;
            w->sway = n, w->swcap = cap;
        }
        s = &w->sway[w->nsway++];
    }
    sway_init(s, (int32_t)slot);
    if (w->animlog)   /* --anim-log: SWAY t slot phase0 phase1 flip, the rand() seed after */
        fprintf(w->animlog, "SWAY %d %u ph=%.9g,%.9g flip=%d seed=%u\n", w->vm ? w->vm->time : 0, slot, s->c[0].phase,
                s->c[1].phase, s->flip, crt_rand_seed());
}

/* The render loop's slot 3 (4) of type 220 (0x488e80): the base pose 0x434950 less bit 4 (so no blocks: its mesh is
 * never drawn); the first time, the corners of its model's kept groups (sway_build, +0x214 = 1); then 0x488a90: the
 * phases by the pool's dt [0x55a110] (0x488c60) and a batch in list 4 (0x488ab0) sorted by the object's +0xc. The
 * move along the camera's right is made at the draw, with the frame's camera, as the clouds' quads */
static void sways_render(World *w, float now)
{
    for (int k = 0; k < w->nsway; k++) w->sway[k].drawn = 0;
    for (uint32_t i = 0; w->obj && i < w->nlisted; i++) {
        uint32_t sl = w->listed[i];
        Obj *o = &w->obj[sl];
        if (!o->drawn || o->model < 0 || !is_sway(w, o->type) || (int32_t)sl == w->player_slot) continue;
        Sway *s = sway_of(w, sl);
        if (!s) continue;
        obj_clock(w, (int32_t)sl, now);
        if (!s->built) {
            int anim;
            float frame;
            obj_pose(w, o, now, &anim, &frame);
            int n = sway_build(s, &w->ins.model[o->model], w->pose, o->mask);
            if (w->animlog)   /* --anim-log: SWAYB t slot corners c0 c1 c2 c3 width material colour0 */
                fprintf(w->animlog, "SWAYB %d %u n=%d c0=%.9g,%.9g,%.9g c1=%.9g,%.9g,%.9g c2=%.9g,%.9g,%.9g "
                        "c3=%.9g,%.9g,%.9g w=%.9g mat=%d col=%08x\n", w->vm ? w->vm->time : 0, sl, n,
                        s->c[0].rest[0], s->c[0].rest[1], s->c[0].rest[2], s->c[1].rest[0], s->c[1].rest[1],
                        s->c[1].rest[2], s->c[2].rest[0], s->c[2].rest[1], s->c[2].rest[2], s->c[3].rest[0],
                        s->c[3].rest[1], s->c[3].rest[2], s->width, (int)s->material, s->c[0].color);
        }
        sway_step(s, w->vip_dt);
        obj_at(w, o, s->sort);
        s->drawn = 1;
    }
}

/* The render loop 0x402df0 (Game::Frame 0x40314a, after the walk 0x402990): slot 3 with 4 for each listed object
 * whose cull passed, in the list's order, but hers. A cloud's (0x487f00) counts, poses (0x434950 without bit 4) and
 * makes its batch for the renderer's list 4: the wobble by the pool's dt [0x55a110] (0x488580), then each puff's
 * centre, its point through the first press node's pose now (0x438490) + (0, lift, 0) (0x4885d0). The texture is its
 * list's frame (0x4a9bc0), else the white [0x50c570]. The quads, which face the frame's camera, are made at the draw */
static void clouds_render(World *w, float now)
{
    for (int k = 0; k < w->ncloud; k++) w->cloud[k].built = 0;
    for (uint32_t i = 0; w->obj && i < w->nlisted; i++) {
        uint32_t s = w->listed[i];
        Obj *o = &w->obj[s];
        if (!o->drawn || o->model < 0 || !is_cloud(o->type) || (int32_t)s == w->player_slot) continue;
        Cloud *c = cloud_of(w, s);
        if (!c) continue;
        cloud_tap(w, s);
        obj_clock(w, (int32_t)s, now);
        const InsModel *md = &w->ins.model[o->model];
        if (!md->npress) continue;
        int anim;
        float frame;
        obj_pose(w, o, now, &anim, &frame);
        const float (*m)[4] = w->pose[md->press[0]].m;
        cloud_wobble(c, w->vip_dt);
        for (int j = 0; j < CLOUD_PUFFS; j++) {
            const float *l = c->p[j].pt;
            for (int r = 0; r < 3; r++) c->c[j][r] = ((m[r][2] * l[2] + m[r][1] * l[1]) + m[r][0] * l[0]) + m[r][3];
            c->c[j][1] = c->c[j][1] + c->p[j].lift;
        }
        memcpy(c->sort, c->c[CLOUD_PUFFS - 1], sizeof c->sort);
        c->built = 1;
    }
}

/* ---- MG_02's game (src/town.c, docs/TOWN.md): type 70, the bonuses, and type 71, the game ---- */

/* each marker's first point (0x4372c0(0, out, j)), j < n; 0 = none of them */
static float (*town_pts(World *w, const Obj *o, float now))[3]
{
    static float pts[256][3];
    const TownBonus *b = o->tbonus;
    if (!b || b->n > 256) return NULL;
    for (uint32_t j = 0; j < b->n; j++)
        if (!obj_marker_pt(w, o, now, j, pts[j])) pts[j][0] = pts[j][1] = pts[j][2] = 0;
    return pts;
}

/* the init, slot 1 0x46c370 (its ctor 0x46bec0 lists it at 0x5595f8, at most 128), then slot 2 0x46c4c0. The floor
 * under its +0xc (0x4169e0) becomes the bonuses' height [0x5597fc]: the last one made sets it for all */
static void town_make(World *w, Obj *o, float now)
{
    if (o->tbonus) town_bonus_free(o->tbonus);
    else o->tbonus = malloc(sizeof *o->tbonus);
    if (!o->tbonus) return;
    if (w->ntown >= 128) fprintf(stderr, "Trop de bonus Town !!!\n");
    else w->ntown++;
    const InsModel *md = &w->ins.model[o->model];
    uint8_t good[256] = { 0 };
    uint32_t n = md->nmarker < 256 ? md->nmarker : 256;
    for (uint32_t j = 0; j < n; j++) good[j] = !(md->node[md->marker[j] - 1].head1 & 1);   /* 0x46c520(1, j) */
    if (town_bonus_init(o->tbonus, n, good)) {
        free(o->tbonus);
        o->tbonus = NULL;
        return;
    }
    float p[3];
    obj_at(w, o, p);
    GelFloor f;
    floor_query(w, p, now, &f);
    w->town_y = f.height;   /* [0x4ec1f8] -> [0x5597fc] */
    town_bonus_reset(o->tbonus);
    if (w->animlog) {
        int ng = 0;
        for (uint32_t j = 0; j < n; j++) ng += good[j];
        fprintf(w->animlog, "TOWNINIT %d %u n=%u good=%d y=%.3f seed=%u", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), n, ng, w->town_y, crt_rand_seed());
        float (*pts)[3] = town_pts(w, o, now);
        for (uint32_t j = 0; pts && j < n; j++)
            fprintf(w->animlog, " %c%.1f,%.1f,%.1f", good[j] ? '+' : '-', pts[j][0], pts[j][1], pts[j][2]);
        fputc('\n', w->animlog);
    }
}

/* the ripples [0x5585e8] (LoadLevel's 0x45b8c0): 32 clocks the traps' flashes take for 4 s (0x45b8f0), counted down
 * by Game::Frame 0x45b940 with the pool's dt; nothing reads their places */
static int town_ripple(void *c, const float pos[3], float life)
{
    World *w = c;
    for (int k = 0; k < 32; k++)
        if (!(w->ripple[k].t > 0)) {
            w->ripple[k].t = life;
            memcpy(w->ripple[k].pos, pos, sizeof w->ripple[k].pos);
            return 1;
        }
    return 0;
}
static void ripple_tick(World *w, float dt)
{
    for (int k = 0; k < 32; k++)
        if (w->ripple[k].t > 0) w->ripple[k].t = (float)(w->ripple[k].t - dt);
}
/* event 0x60's sample at pos, 3D: 0x45ef80(sample, 0, range x 100, volume x 0.01, 1, pos) */
static void town_splash(void *c, const float pos[3])
{
    World *w = c;
    snd_play(snd_event_sample(0x60), pos, (float)(snd_event_range(0x60) * 100.0f),
             (float)(snd_event_volume(0x60) * 0.01f), 1.0f, 0, 0);
    if (w->animlog) fprintf(w->animlog, "TOWNSPLASH %d %.1f %.1f %.1f\n", w->vm ? w->vm->time : 0, pos[0], pos[1], pos[2]);
}

/* type 70's tick, slot 6 0x46c040 (the frame's listed objects), with the pool's dt */
static void town_bonus_tick_obj(World *w, Obj *o, float now)
{
    TownBonus *b = o->tbonus;
    if (!b) return;
    float (*pts)[3] = town_pts(w, o, now);
    if (!pts) return;
    SprHost h = { { 0 }, { 0 }, w->level_index, w, town_ripple, town_splash };
    wh_eye(w, h.eye);
    PartAxes ax;
    cam0_axes(w, &ax);
    memcpy(h.up, ax.u, sizeof h.up);
    if (town_bonus_tick(b, (const float (*)[3])pts, w->town_y, w->vip_dt, w->wand_hide ? NULL : w->part, &g_spr, &h))
        obj_detach(w, (uint32_t)(o - w->obj));
}

/* ---- types 360 and 130, the sprite module's other users (docs/TOWN.md §4.4, src/sprite.c) ---- */

/* the flash's host as type 70's: the eye, camera 0's up axis, the ripples and event 0x60's sample */
static SprHost spr_host(World *w)
{
    SprHost h = { { 0 }, { 0 }, w->level_index, w, town_ripple, town_splash };
    wh_eye(w, h.eye);
    PartAxes ax;
    cam0_axes(w, &ax);
    memcpy(h.up, ax.u, sizeof h.up);
    return h;
}

/* type 360, a lightning mark (66: Level_02 27, Level_03 27, Level_07 12) on the sphere base 0x466260. Its init, slot
 * 1 0x466600: the base's 0x456800, +0x170 = 100 (0x466380), the icon's turn 0 (0x491bf0), the quads' defaults
 * (0x491a20), its mark +0x178 (0x491de0) with the period 1 (0x491e40: 6 rand() in all), the defaults again */
static void bolt_make(World *w, Obj *o)
{
    (void)w;
    if (!(o->mark = calloc(1, sizeof *o->mark))) return;
    spr_turn_clear();
    spr_begin();
    spr_mark_init(o->mark);
    spr_mark_period(o->mark, 1.0f);
    spr_begin();
}

/* its tick, slot 6 0x466640 (the frame's listed objects): the sphere tick 0x466390 (+0x174: within 5000 of the camera,
 * the sphere of radius 100 in its view) and, while seen and not faded out (+0x78 < 1), "Lightning": picture 8, grey
 * 0x80 at alpha fistp((1 - +0x78) x 255), side 400 pulsing, the shadow's alpha 0 and the flash's side 400 left in the
 * module's statics, then the flash 0x491e60 at +0xc with its mark (the game's dt). Its cull, slot 7 0x466430, is
 * obj_cull's class_radius 100. Not ported: slot 33 0x466410 (+0x175 = +0x174, +0x174 = 0, detached), which no
 * ported message calls */
/* type 326 (vtable 0x4bb56c on the sphere class 0x466260: Level_01 1, Level_04 8, Level_05 3, Level_06 1), slot 6
 * 0x4606b0 from the walk, by the game's dt [0x55a110] (there the frame before's, docs/VM.md §5). Its init 0x460640
 * lists it with the wand (a = 2) in state 0 with no wait, so the first tick it is listed in brings it out:
 *   0: the wait out: clip 1 at speed 1 (0x435d70(1, 1, 1, 1)), 2 s, the FX 0x492670 at +0xc (part_t326_rise);
 *   1: the 2 s out: clip 2 then 3 looped, the wait clip 2's pass less 2 (0x435e30), the FX 0x492630
 *      (part_t326_puff), +8 bit 0x40 cleared (the queries see it again) and sound 0x5a at it;
 *   2: the wait out: its wand entry's +0xd (the spark sent) cleared, so the wand can take it again; 3: nothing;
 *   4 (from the wand's conversion 0x4608c0: 0.5 s, +8 bit 0x40): the fade 1 - 2 x the wait (slot 29 (v, 1), before the
 *      step), out: clip 0, 0.3 s; 5: the fade the wait x 3.3333333, out: state 0, +0x180 less 2 (3 s), the fade 0 */
static void t326_tick(World *w, Obj *o, float now)
{
    if (o->model < 0 || !w->astate) return;
    InsAnimState *st = &w->astate[o->model][o->inst];
    const InsModel *md = &w->ins.model[o->model];
    float dt = w->vip_dt, at[3], ax[3] = { 0, 0, 0 };
    int32_t s0 = o->t326.state;
    switch (o->t326.state) {
    case 0:
        o->t326.timer = o->t326.timer - dt;
        if (o->t326.timer > 0.0f) return;
        o->t326.state = 1;
        o->t326.timer = 2.0f;
        anim_play(st, md, now, 1.0f, 1, 1, 1, 1);
        float R[3][3];
        instance_rot(&md->inst[o->inst], R);   /* +0x34: its first axis */
        ax[0] = R[0][0], ax[1] = R[1][0], ax[2] = R[2][0];
        obj_at(w, o, at);
        if (w->part) part_t326_rise(w->part, at, ax);
        break;
    case 1:
        o->t326.timer = o->t326.timer - dt;
        if (o->t326.timer > 0.0f) return;
        o->t326.state = 2;
        anim_play(st, md, now, 1.0f, 2, 3, 3, 3);
        o->t326.timer = anim_pass_len(st, md, 2) - 2.0f;   /* 0x4bbdc0 */
        obj_at(w, o, at);
        if (w->part) part_t326_puff(w->part, at);
        o->gone = 0;
        snd_event(0x5a, o, at);   /* 0x456200(0x5a, it) */
        break;
    case 2: {
        o->t326.timer = o->t326.timer - dt;
        if (o->t326.timer > 0.0f) return;
        o->t326.state = 3;
        int i = wand_find(&w->wand, (int32_t)(o - w->obj));   /* its entry, +0x184 */
        if (i >= 0) w->wand.e[i].done = 0;
        break;
    }
    case 4:
        o->clear = o->clear_to = 1.0f - (float)(o->t326.timer + o->t326.timer);   /* slot 29 (v, 1) */
        o->t326.timer = o->t326.timer - dt;
        if (o->t326.timer > 0.0f) return;
        o->t326.state = 5;
        o->t326.timer = 0.3f;   /* 0x3e99999a */
        anim_play(st, md, now, 1.0f, 0, 0, 0, 0);
        break;
    case 5:
        o->clear = o->clear_to = o->t326.timer * 3.3333333f;   /* 0x4bd3cc */
        o->t326.timer = o->t326.timer - dt;
        if (o->t326.timer > 0.0f) return;
        o->t326.state = 0;
        o->t326.timer = o->t326.back - 2.0f;
        o->clear = o->clear_to = 0;
        break;
    default:
        return;
    }
    if (w->animlog)
        fprintf(w->animlog, "T326 %d %u %d>%d tm=%.9g fade=%.9g gone=%d ax=%.9g,%.9g,%.9g\n", frame_t(w, now),
                (unsigned)(o - w->obj), s0, o->t326.state, o->t326.timer, o->clear, o->gone, ax[0], ax[1], ax[2]);
}

/* ---- type 340, a gift stand of the Garden (vtable 0x4bb4dc on the base 0x4345b0; docs/COLLECT.md §9) ---- */

static DialogHost dial_host(World *w);
static VoiceHost voice_host(World *w);

/* 0x45eaf0(i): a bonus's price, 300 (0..4, the friends), 400 (5, a video), 200 (6..9, the recipes), 150 (10..15, the
 * songs) */
static int32_t gift_price(int32_t i)
{
    static const uint8_t k[16] = { 0, 0, 0, 0, 0, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3 };   /* 0x45eb40 */
    static const int32_t p[4] = { 300, 400, 200, 150 };
    return i >= 0 && i < 16 ? p[k[i]] : 0;
}

static Obj *t340_other(World *w, int32_t slot)
{
    return slot >= 0 && w->obj && (uint32_t)slot < w->ins.nslots ? &w->obj[slot] : NULL;
}

/* +0x58..+0x60 = s: the rows' columns rescaled (wh_scale) */
static void wh_scale(void *c, int32_t slot, const float s[3]);
static void t340_scale(World *w, Obj *o, float s)
{
    const float v[3] = { s, s, s };
    wh_scale(w, (int32_t)(o - w->obj), v);
}

static void t340_play(World *w, Obj *o, float now, float speed, int32_t a, int32_t b, int32_t c, int32_t d)
{
    if (!o || o->model < 0 || !w->astate) return;
    anim_play(&w->astate[o->model][o->inst], &w->ins.model[o->model], now, speed, a, b, c, d);   /* 0x435d70 */
}

/* 0x45c6c0(0, 1e10) on the holder: the intro's length; 0x45c750: the outro's */
static float t340_card(World *w, const Obj *o, int out, float now)
{
    if (o->t340.holder < 0 || !w->dial) return 0;
    DialogHost h = dial_host(w);
    if (out) {
        dialog_outro(w->dial, &h, now);
        return w->dial->hold;
    }
    dialog_start(w->dial, &h, 0, 1e10f, now);   /* 0x51ba43b7; +0x184 is 0 */
    return w->dial->intro;
}

static void t340_voice(World *w, uint32_t a, uint32_t b, uint32_t c)
{
    VoiceHost vh = voice_host(w);
    voice_start(&w->voice, &vh, a, b, c, -1);   /* 0x471c80 */
}

static void t340_voice_end(World *w)
{
    VoiceHost vh = voice_host(w);
    voice_end(&w->voice, &vh);   /* 0x471e60 */
}

/* 0x464840(i), message 351 [obj, i] (i above 15: 3): the bonus it sells; bought, clip 8 at speed 3 (0x435d70), else clip
 * 0 and the scale 0.01 (+0x58..+0x60): it is not there until bought. Its line by the bonus (0x202b5 + ..: the friends,
 * a video, a recipe, a song), and its texture list's first three entries show the sign of that kind (+0x124: mode 7,
 * frame 2, 0, 1 or 3) */
static void t340_set(World *w, Obj *o, int32_t i, float now)
{
    o->t340.item = i;
    o->t340.owned = w->menu.game.owned[i & 15] != 0;   /* 0x45eb90 */
    if (o->t340.owned) t340_play(w, o, now, 3.0f, 8, 8, 8, 8);
    else {
        t340_play(w, o, now, 3.0f, 0, 0, 0, 0);
        t340_scale(w, o, 0.01f);   /* 0x3c23d70a */
    }
    static const uint8_t k[16] = { 0, 1, 2, 3, 4, 5, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7 };   /* 0x4649d0 */
    static const uint32_t text[8] = { 0x202be, 0x202c1, 0x202b8, 0x202b5, 0x202bb, 0x202c7, 0x202e5, 0x202c4 };
    static const uint32_t sign[8] = { 2, 2, 2, 2, 2, 0, 1, 3 };
    uint32_t v = 2;
    o->t340.text = 0x202b5;
    if (i >= 0 && i < 16) o->t340.text = text[k[i]], v = sign[k[i]];
    for (uint32_t e = 0; e < 3 && e < o->tex.n; e++) o->tex.e[e].mode = 7, o->tex.e[e].frame = v;
}

/* 0x464350, the buy: state 5 for 1.5 s, the sparkle at it (0x493ce0), the card's outro and the line's end, the bonus
 * owned and its price taken off the seeds (0x45eb50(i, 0)), sound event 0x2a */
static void t340_buy(World *w, Obj *o, float now)
{
    o->t340.state = 5;
    o->t340.timer = 1.5f;   /* 0x3fc00000 */
    float at[3];
    obj_at(w, o, at);
    if (w->part) part_sparkle(w->part, at);
    t340_card(w, o, 1, now);
    t340_voice_end(w);
    int32_t i = o->t340.item;
    if (i >= 0 && i < 16) {
        w->menu.game.owned[i] = 1;
        w->menu.game.seeds -= gift_price(i);
    }
    snd_event(0x2a, NULL, NULL);
}

/* its tick, slot 6 0x4643b0 from the walk (the frame's listed objects), by the game's dt [0x55a110] (there the frame
 * before's, docs/VM.md §5). Message 352 sets +0x18d while she is in its volume; each tick clears it.
 *   0: the pulse 0; she in: state 2, the holder's card 0 held (0x45c6c0(0, 1e10)) for its intro's length, and its line
 *      (owned: "You have already unlocked this gift!", 0x202ca)
 *   2: the price (0x459750) unless owned; the intro out: 3
 *   3: the pulse down to 0 and the price unless owned; she out: the card's outro (0x45c750) for its length, the line's
 *      end (0x471e60), 4
 *   4: the outro out: 0
 *   5 (the buy): a seed flies from the panel (70, 150) to it on the screen (0x4941c0 with its distance as d0: it
 *      shrinks), and it grows to its size, cos(1.5708 u) + 0.15 sin(31.416 u (1 - u)) at least 0.01 with u the
 *      time left / 1.5; out: 6, scale 1, clips 1, 2, 2, 2 at speed 3, the gift shown again (slot 29 (0, 0))
 *   6: until message 355; 7: 4 s, then 1 (done), the card's outro, the line's end and the level's music (0x456ce0(1))
 * Then, past state 0 with her out: the time before "I'm sorry!" down, and with her in, the use pressed (0x484210(4))
 * and not owned, nor in 5 or 6: with the seeds (0x45eb80) the buy, else (that time out) 0x471bc0's length + 1.5 s,
 * the pulse 1, sound event 0x72 and "I'm sorry! You don't have enough seeds to unlock this gift!". --anim-log: T340
 * t slot state>state timer pulse scale */
static void t340_tick(World *w, Obj *o, float now)
{
    float dt = w->vip_dt;
    int32_t s0 = o->t340.state;
    float sc = -1;
    switch (o->t340.state) {
    case 0:
        o->t340.pulse = 0;
        if (!o->t340.in) return;
        o->t340.state = 2;
        o->t340.timer = t340_card(w, o, 0, now);
        if (o->t340.owned) t340_voice(w, 0x202ca, 0x202cb, 0x202cc);
        else t340_voice(w, o->t340.text, o->t340.text + 1, o->t340.text + 2);
        break;
    case 2:
        if (!o->t340.owned) w->price.on = 1, w->price.price = gift_price(o->t340.item), w->price.pulse = o->t340.pulse;
        o->t340.timer = o->t340.timer - dt;
        if (!(o->t340.timer > 0.0f)) o->t340.state = 3;
        break;
    case 3:
        if (!o->t340.owned) {
            o->t340.pulse = o->t340.pulse > 0.0f ? o->t340.pulse - dt : 0.0f;
            w->price.on = 1, w->price.price = gift_price(o->t340.item), w->price.pulse = o->t340.pulse;
        }
        if (o->t340.in) break;
        o->t340.state = 4;
        o->t340.timer = t340_card(w, o, 1, now);
        t340_voice_end(w);
        break;
    case 4:
        o->t340.timer = o->t340.timer - dt;
        if (!(o->t340.timer > 0.0f)) o->t340.state = 0;
        break;
    case 5: {
        float at[3], s[2] = { 0, 0 }, eye[3] = { 0, 0, 0 };
        obj_at(w, o, at);
        mh_project(w, at, s);   /* 0x40c270, 0x413790 */
        wh_eye(w, eye);
        float dx = at[0] - eye[0], dy = at[1] - eye[1], dz = at[2] - eye[2];
        float dist = sqrtf((dz * dz + dy * dy) + dx * dx);
        hud_dash_seed(&w->hud, 70.0f, 150.0f, 0.0f, s[0] * 640.0f, s[1] * 480.0f, dist);   /* 0x4941c0 */
        if (w->animlog)
            fprintf(w->animlog, "T340FL %d %u %.9g %.9g %.9g\n", frame_t(w, now), (unsigned)(o - w->obj),
                    s[0] * 640.0f, s[1] * 480.0f, dist);
        o->t340.timer = o->t340.timer - dt;
        float u = o->t340.timer * 0.6666667f;   /* 0x4bd474 */
        float a = (float)((float)(1.0f - u) * u) * 31.415998f;   /* 0x4bd9ec: 0x41fb53f7, not 31.416f */
        float sn = (float)(sin((double)a) * (double)0.15f);   /* 0x4bb284: fsin stays extended, the fmul rounds */
        float b = u * 1.5708f;   /* 0x4bd9e8 */
        sc = (float)(cos((double)b) + (double)sn);
        if (sc < 0.01f) sc = 0.01f;   /* 0x4bb28c */
        t340_scale(w, o, sc);
        if (o->t340.timer > 0.0f) break;
        o->t340.state = 6;
        t340_scale(w, o, 1.0f);
        t340_play(w, o, now, 3.0f, 1, 2, 2, 2);
        Obj *g = t340_other(w, o->t340.gift);
        if (g) g->clear_to = 0, g->hold0 = g->hold1 = 0;   /* slot 29 (0, 0) */
        break;
    }
    case 7:
        o->t340.timer = o->t340.timer - dt;
        if (o->t340.timer > 0.0f) break;
        o->t340.state = 1;
        t340_card(w, o, 1, now);
        t340_voice_end(w);
        snd_director(1);   /* 0x456ce0(1) */
        break;
    default:
        break;
    }
    if (o->t340.cool > 0.0f) o->t340.cool = o->t340.cool - dt;
    if (o->t340.in && input_pressed(&w->in, ACT_USE) && !o->t340.owned && o->t340.state != 5 &&
        o->t340.state != 6) {
        if (gift_price(o->t340.item) <= w->menu.game.seeds) {
            t340_buy(w, o, now);
        } else if (!(o->t340.cool > 0.0f)) {
            VoiceHost vh = voice_host(w);
            o->t340.cool = voice_len(&w->voice, &vh, 0x202af, -1);   /* 0x471bc0 */
            o->t340.pulse = 1.0f;
            snd_event(0x72, NULL, NULL);
            t340_voice(w, 0x202af, 0x202b0, 0x202b1);
            if (w->animlog)
                fprintf(w->animlog, "T340ASK %d %u cool=%.9g seeds=%d\n", frame_t(w, now), (unsigned)(o - w->obj),
                        o->t340.cool, w->menu.game.seeds);
        }
    }
    o->t340.in = 0;
    if (w->animlog && (s0 != o->t340.state || o->t340.state == 5))
        fprintf(w->animlog, "T340 %d %u %d>%d tm=%.9g pulse=%.9g cool=%.9g sc=%.9g seeds=%d\n", frame_t(w, now),
                (unsigned)(o - w->obj), s0, o->t340.state, o->t340.timer, o->t340.pulse, o->t340.cool, sc,
                w->menu.game.seeds);
}

/* its handler 0x4649e0: 351 [obj, i] the bonus (0x464840); 352 [obj] she is in its volume (+0x18d); 353 [obj, holder]
 * the dialogue holder (+0x174); 354 [obj, gift] what it shows once bought (+0x178), faded out now (its slot 29 (1, 0):
 * +0x158 = 1, toward gone); 355 [obj], in state 6 (the script: she in the gift's volume): the gift's clip 1 at speed 3,
 * "Great! You have unlocked a new gift!", the card for good, owned, state 7 for 4 s and the jingle (0x456ce0(3)) */
static void t340_msg(World *w, Obj *o, const EkoMsg *m, float now)
{
    int32_t a = m->nargs >= 2 ? (int32_t)(m->args[1] & 0xffffff) : -1;
    switch (m->id) {
    case 351:
        t340_set(w, o, m->nargs >= 2 && (uint32_t)m->args[1] <= 15 ? (int32_t)m->args[1] : 3, now);
        break;
    case 352:
        o->t340.in = 1;
        break;
    case 353:
        o->t340.holder = a;
        break;
    case 354: {
        o->t340.gift = a;
        Obj *g = t340_other(w, a);
        if (g) g->clear_to = 1.0f, g->hold0 = g->hold1 = 0;
        break;
    }
    case 355:
        if (o->t340.state != 6) break;
        t340_play(w, t340_other(w, o->t340.gift), now, 3.0f, 1, -1, -1, -1);
        o->t340.state = 7;
        t340_voice(w, 0x202a9, 0x202aa, 0x202ab);
        t340_card(w, o, 0, now);
        o->t340.owned = 1;
        o->t340.timer = 4.0f;   /* 0x40800000 */
        snd_director(3);
        break;
    }
    if (w->animlog)
        fprintf(w->animlog, "T340MSG %d %u %u a=%d item=%d owned=%d state=%d\n", w->vm ? w->vm->time : 0,
                (unsigned)(o - w->obj), (unsigned)m->id, a, o->t340.item, o->t340.owned, o->t340.state);
}

static void bolt_tick_obj(World *w, Obj *o)
{
    if (!o->mark || o->model < 0) return;
    float at[3];
    obj_at(w, o, at);
    o->seen = (uint8_t)sphere_seen(w, at, 100.0f);
    if (!o->seen || !(o->clear < 1.0f)) return;
    spr_icon(8);
    const uint8_t c[4] = { 0x80, 0x80, 0x80, (uint8_t)lrintf((float)((float)(1.0f - o->clear) * 255.0f)) };
    spr_colour(c);
    spr_size(400.0f, 1);
    spr_shadow_alpha(0);
    spr_flash_size(400.0f);
    SprHost h = spr_host(w);
    spr_mark_flash(o->mark, &g_spr, &h, at, w->town_y, w->vip_dt);
}

/* type 130, a bag of icons (11: Level_02 3, Level_03 3, Level_07 4, MG_02 1), vtable 0x4bbaf4 on the base 0x4345b0.
 * Its state +0x188: 0 resting, 1 carried by +0x16c at the offset +0x170 in its frame (message 400), 2 falling
 * (message 401) with the way +0x17c; +0x18c the one icon (set by its init and by 400, cleared by the landing), else
 * the seven at its markers; +0x190 the variable the landing sets */
typedef struct Bag {
    int32_t state;     /* +0x188 */
    int32_t carrier;   /* +0x16c, an object slot; -1 none */
    float off[3];      /* +0x170 */
    float vel[3];      /* +0x17c */
    int32_t var;       /* +0x190 */
    uint8_t one;       /* +0x18c */
} Bag;

/* its init, slot 1 0x45fd90: +8 |= 0x20, the state and offset 0, +0x190 = -1, +0x18c = 1, its seven marks +0x194
 * (0x491de0 each: 35 rand()), the quads' defaults (0x491a20) */
static void bag_make(World *w, Obj *o)
{
    (void)w;
    if (!(o->mark = calloc(7, sizeof *o->mark)) || !(o->bag = calloc(1, sizeof *o->bag))) {
        free(o->mark), o->mark = NULL;
        return;
    }
    o->moves = 1;
    o->bag->carrier = -1;
    o->bag->var = -1;
    o->bag->one = 1;
    for (int k = 0; k < 7; k++) spr_mark_init(&o->mark[k]);
    spr_begin();
}

/* its handler 0x460260: 400 [bag, obj] keeps the bag where it is in obj's frame (+0x170 = obj's matrix, inverted, at
 * +0xc: 0x4602b4) and carries it (state 1, +0x18c = 1); 401 [bag, var] drops it (state 2, +0x190 = var, way 0) */
static void bag_msg(World *w, Obj *o, const EkoMsg *m)
{
    Bag *b = o->bag;
    if (!b || m->nargs < 2) return;
    if (m->id == 401) {
        b->state = 2;
        b->var = (int32_t)(m->args[1] & 0xffffff);
        b->vel[0] = b->vel[1] = b->vel[2] = 0;
        return;
    }
    uint32_t cs = m->args[1] & 0xffffff;
    if (cs >= w->ins.nslots || w->obj[cs].model < 0) return;
    Mat34 c;
    obj_base(w, &w->obj[cs], &c);
    float p[3];
    obj_at(w, o, p);
    /* the carrier's axes +0x34.. (columns) and +0xc, inverted in 0x4602b4's order: the determinant by cofactors,
     * the inverse's rows, its translation, each step a float */
    const float a34 = c.m[0][0], a38 = c.m[1][0], a3c = c.m[2][0], a40 = c.m[0][1], a44 = c.m[1][1], a48 = c.m[2][1];
    const float a4c = c.m[0][2], a50 = c.m[1][2], a54 = c.m[2][2], tx = c.m[0][3], ty = c.m[1][3], tz = c.m[2][3];
    const float s24 = a54 * a44, s28 = a50 * a48, s30 = a54 * a40, s2c = a4c * a48;
    float det = s24 * a34 - s28 * a34;
    det = det - s30 * a38;
    det = det + (a50 * a40) * a3c;
    det = det + s2c * a38;
    det = det - (a4c * a44) * a3c;
    const float inv = det == 0 ? det : 1.0f / det;
    const float r38 = (s24 - s28) * inv, r3c = (a50 * a3c - a54 * a38) * inv, r40 = (a48 * a38 - a44 * a3c) * inv;
    const float r44 = (s2c - s30) * inv, r48 = (a54 * a34 - a4c * a3c) * inv, r4c = (a40 * a3c - a48 * a34) * inv;
    const float r50 = (a50 * a40 - a4c * a44) * inv, r54 = (a4c * a38 - a50 * a34) * inv;
    const float P = a44 * a34, Q = a40 * a38, r58 = (P - Q) * inv;
    const float A1 = ty * a54, A2 = ty * a4c;
    float v = (a4c * a44 - a50 * a40) * tz;
    v = v + A1 * a40;
    v = v - A2 * a48;
    v = v - (tx * a54) * a44;
    v = v + (tx * a50) * a48;
    const float T0 = v * inv;
    v = (tz * a50) * a34 - A1 * a34;
    v = v - (tz * a4c) * a38;
    v = v + (tx * a54) * a38;
    v = v + A2 * a3c;
    v = v - (tx * a50) * a3c;
    const float T1 = v * inv;
    v = (Q - P) * tz;
    v = v + (ty * a48) * a34;
    v = v - (ty * a40) * a3c;
    v = v - (tx * a48) * a38;
    v = v + (tx * a44) * a3c;
    const float T2 = inv * v;
    b->off[0] = ((r50 * p[2] + r44 * p[1]) + r38 * p[0]) + T0;
    b->off[1] = ((r54 * p[2] + r48 * p[1]) + r3c * p[0]) + T1;
    b->off[2] = ((r58 * p[2] + r4c * p[1]) + r40 * p[0]) + T2;
    if (w->animlog)   /* --anim-log: M400 t bag c t, then OFF t off (out/b131/btr.py's lines) */
        fprintf(w->animlog, "M400 %d bag=%.9g,%.9g,%.9g c=%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g t=%.9g,%.9g,%.9g\nOFF %d %.9g,%.9g,%.9g\n",
                w->vm ? w->vm->time : 0, p[0], p[1], p[2], a34, a38, a3c, a40, a44, a48, a4c, a50, a54, tx, ty, tz,
                w->vm ? w->vm->time : 0, b->off[0], b->off[1], b->off[2]);
    b->carrier = (int32_t)cs;
    b->state = 1;
    b->one = 1;
}

/* the bag's +0xc set and re-celled (0x413ab0(0)) */
static void bag_move(World *w, Obj *o, const float p[3])
{
    if (!o->placed) {
        instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
        o->placed = 1;
    }
    for (int r = 0; r < 3; r++) o->rows[r][3] = p[r];
    uint32_t s = (uint32_t)(o - w->obj);
    obj_detach(w, s);
    obj_attach(w, s);
}

/* its tick, slot 6 0x45fdf0 (the frame's listed objects), after the base's fade 0x456920, with the game's dt:
 * state 1: +0xc = the carrier's matrix at the offset, in 0x45ff25's order; state 2: the way's y less dt x 900, the
 * ray 0x416410 from +0xc a step along the way: nothing, +0xc moves there; a hit: +0xc's y = the floor under it + 1,
 * state 0, the variable set to 1 (0x4493e0), +0x18c = 0, the burst 0x492420 50 above it and the sample 0x13 (2D) */
static void bag_tick_obj(World *w, Obj *o, float now)
{
    Bag *b = o->bag;
    if (!b || o->model < 0) return;
    float p[3];
    obj_at(w, o, p);
    if (w->animlog && b->state)   /* --anim-log: BAG t state pos way dt, as the tick finds it (out/b131/btr.py's TICK) */
        fprintf(w->animlog, "BAG %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", w->vm ? w->vm->time : 0, b->state, p[0],
                p[1], p[2], b->vel[0], b->vel[1], b->vel[2], w->vip_dt);
    if (b->state == 1) {
        if (b->carrier < 0) return;
        Mat34 c;
        obj_base(w, &w->obj[b->carrier], &c);
        const float (*m)[4] = c.m;
        const float *f = b->off;
        float q[3] = { ((m[0][2] * f[2] + m[0][1] * f[1]) + m[0][0] * f[0]) + m[0][3],
                       ((m[1][0] * f[0] + m[1][2] * f[2]) + m[1][1] * f[1]) + m[1][3],
                       ((m[2][0] * f[0] + m[2][2] * f[2]) + m[2][1] * f[1]) + m[2][3] };
        bag_move(w, o, q);
    } else if (b->state == 2) {
        float dt = w->vip_dt;
        b->vel[1] = b->vel[1] - (float)(dt * 900.0f);   /* 0x4bd7c0 */
        float q[3];
        for (int r = 0; r < 3; r++) q[r] = (float)(dt * b->vel[r]) + p[r];
        GelRay ray;
        ray_test(w, p, q, now, &ray);
        if (!ray.type) {
            bag_move(w, o, q);
            return;
        }
        GelFloor f;
        floor_query(w, p, now, &f);
        p[1] = (float)(f.height + 1.0f);
        b->state = 0;
        if (w->vm && b->var != 0xffffff) eko_set_var(w->vm, (uint32_t)b->var, 1);
        b->one = 0;
        const float at[3] = { p[0], (float)(p[1] + 50.0f), p[2] };   /* 0x4bbdac */
        PartTimer *made[20] = { 0 };
        if (w->part) part_spr_burst(w->part, at, made);
        for (int k = 0; k < 20 && w->animlog; k++)   /* --anim-log: BURST t pos way mark (out/b131/btr.py's lines) */
            if (made[k])
                fprintf(w->animlog, "BURST %d pos=%.9g,%.9g,%.9g vel=%.9g,%.9g,%.9g mk=%d,%d,%.9g,%.9g,%.9g\n",
                        w->vm ? w->vm->time : 0, made[k]->pos[0], made[k]->pos[1], made[k]->pos[2], made[k]->vel[0],
                        made[k]->vel[1], made[k]->vel[2], made[k]->mk.a, made[k]->mk.b, made[k]->mk.clock, made[k]->mk.period,
                        made[k]->mk.emit);
        int32_t s = mh_sample(w, 0x13);
        if (s >= 0) mh_play(w, s, 1.0f, 1.0f);
        bag_move(w, o, p);
        if (w->animlog)
            fprintf(w->animlog, "BAGLAND %d %u %.3f %.3f %.3f seed=%u\n", w->vm ? w->vm->time : 0,
                    (uint32_t)(o - w->obj), p[0], p[1], p[2], crt_rand_seed());
    }
}

/* 100 from p toward the eye [0x55a118] (0x460000's step, floats) */
static void toward_eye(const float p[3], const float eye[3], float out[3])
{
    float dx = eye[0] - p[0], dy = eye[1] - p[1], dz = eye[2] - p[2];
    float l = sqrtf((float)((float)(dz * dz) + (float)(dy * dy)) + (float)(dx * dx));
    if (l > 0) {
        float k = 1.0f / l;
        dx = k * dx, dy = dy * k, dz = dz * k;
    }
    out[0] = (float)(dx * 100.0f) + p[0];   /* 0x4bb258 */
    out[1] = (float)(dy * 100.0f) + p[1];
    out[2] = (float)(dz * 100.0f) + p[2];
}

/* The render loop's slot 3 (4) for the bags (0x460620 -> 0x460000), each listed one whose cull passed, in the
 * list's order: the bag's +8 bit 0x20 (its init) has the list's walk 0x414963 mark it drawn without its cull, so
 * every listed bag (the original's shot of Level_02 has bag 584 drawn, 0xa1, and its sphere never computed). With +0x18c: picture 7 (image 39), side 130 still, grey 0x80 at alpha fistp((1 - +0x78) x 255), 50
 * above +0xc and 100 toward the eye, then glows that follow it 50 above (0x4922b0 on the first mark, side 130).
 * Else each of its seven markers k (0x4372c0(1 << (k + 1), out, 0)): picture k, side 100 still, alpha 0xff, 50
 * above the marker's first point and 100 toward the eye, and a glow there (0x4921a0, side 100) by the first mark:
 * its clock falls seven times a frame. The game's dt */
static void bags_render(World *w, float now)
{
    float eye[3];
    if (!wh_eye(w, eye)) return;
    for (uint32_t i = 0; w->obj && i < w->nlisted; i++) {
        uint32_t s = w->listed[i];
        Obj *o = &w->obj[s];
        if (o->stamp != w->stamp || o->model < 0 || o->type != 130 || !o->bag || (int32_t)s == w->player_slot) continue;
        ParticlePool *pp = w->wand_hide ? NULL : w->part;
        if (o->bag->one) {
            float at[3], p[3];
            obj_at(w, o, at);
            at[1] = (float)(at[1] + 50.0f);   /* 0x4bbdac */
            toward_eye(at, eye, p);
            const uint8_t c[4] = { 0x80, 0x80, 0x80, (uint8_t)lrintf((float)((float)(1.0f - o->clear) * 255.0f)) };
            spr_size(130.0f, 0);
            spr_colour(c);
            spr_icon(7);
            spr_draw(&g_spr, p, w->town_y);
            spr_mark_glow_obj(&o->mark[0], pp, (int32_t)s, -1, 130.0f, 50.0f, w->vip_dt);
            continue;
        }
        for (int k = 0; k < 7; k++) {
            float m0[3], m1[3], p[3];
            if (!obj_marker_mask_pts(w, o, now, 1u << (k + 1), 0, m0, m1)) continue;
            m0[1] = (float)(m0[1] + 50.0f);
            toward_eye(m0, eye, p);
            const uint8_t c[4] = { 0x80, 0x80, 0x80, 0xff };
            spr_size(100.0f, 0);
            spr_colour(c);
            spr_icon(k);
            spr_draw(&g_spr, p, w->town_y);
            spr_mark_glow(&o->mark[0], pp, m0, 100.0f, w->vip_dt);
        }
    }
}

/* the pool's PartHost.spr_flash: 0x492560's draw of a flash of the landing's burst */
static void ph_spr_flash(void *c, SprMark *m, const float pos[3], uint8_t a, float dt)
{
    World *w = c;
    spr_icon(8);
    spr_size(100.0f, 1);
    const uint8_t col[4] = { 0x80, 0x80, 0x80, a };
    spr_colour(col);
    SprHost h = spr_host(w);
    spr_mark_flash(m, &g_spr, &h, pos, w->town_y, dt);
}


static TownBonus *th_bonus(void *c, int32_t slot)
{
    World *w = c;
    return slot >= 0 && (uint32_t)slot < w->ins.nslots ? w->obj[slot].tbonus : NULL;
}
static void th_show(void *c, int32_t slot, int hide)   /* 0x46c550 */
{
    World *w = c;
    TownBonus *b = th_bonus(c, slot);
    if (!b) return;
    b->hidden = (uint8_t)hide;
    if (hide) obj_detach(w, (uint32_t)slot);
    else obj_attach(w, (uint32_t)slot);
}
/* slot 33 0x46c210 on player 0's +0xc: a trap hurts her with kind 1 (hit {0, 0, 0, .., 0, kind 1, -1}: 0x479a80,
 * no way, so she is pushed straight down), an icon plays sound 0x13 */
static void th_test(void *c, int32_t slot)
{
    World *w = c;
    TownBonus *b = th_bonus(c, slot);
    if (!b || w->player_slot < 0) return;
    float now = w->vm ? vm_now(w, w->vm->time) : 0.0f;
    float (*pts)[3] = town_pts(w, &w->obj[slot], now);
    if (!pts) return;
    uint8_t hit[256];
    town_bonus_test(b, (const float (*)[3])pts, w->player.pos, hit);
    for (uint32_t j = 0; j < b->n; j++) {
        if (!hit[j]) continue;
        if (w->animlog)
            fprintf(w->animlog, "TOWNHIT %d %d %u %s feet=%.3f,%.3f,%.3f\n", w->vm ? w->vm->time : 0, slot, j,
                    hit[j] == 1 ? "icon" : "trap", w->player.pos[0], w->player.pos[1], w->player.pos[2]);
        if (hit[j] == 1) snd_event(0x13, NULL, NULL);
        else player_hurt(w, 1, -1);
    }
}
/* 0x450fa0(0, 0, 0): unless she is in state 2, +0x408 = her feet +0x240, +0x414 = her facing (0x44caf0), both moved
 * onto a Way (0x451690); +0x420 (SaveAuto's camera) is left */
static void th_save(void *c)
{
    World *w = c;
    Player *p = &w->player;
    if (w->player_slot < 0 || p->state == 2) return;
    memcpy(w->save_pos, p->pos, sizeof w->save_pos);
    float d[3];
    memcpy(d, p->face, sizeof d);
    player_way_snap(&w->ways, w->save_pos, d);
    memcpy(w->save_dir, d, sizeof d);
    w->save_set = 1;
    if (w->animlog)
        fprintf(w->animlog, "TOWNSAVE %d %.3f %.3f %.3f %.5f %.5f %.5f\n", w->vm ? w->vm->time : 0, w->save_pos[0],
                w->save_pos[1], w->save_pos[2], d[0], d[1], d[2]);
}
static void th_restart(void *c)
{
    World *w = c;
    if (w->player_slot >= 0) player_restart(w);
}
static void th_set_var(void *c, int32_t var)
{
    World *w = c;
    if (w->vm) eko_set_var(w->vm, (uint32_t)var, 1);
}
static void th_fade(void *c, int out)
{
    World *w = c;
    if (out) menu_fade_out(&w->menu, 1.0f, 0);   /* 0x401e70(1, 0) */
    else menu_fade_in(&w->menu, 1.0f, 0);       /* 0x401e20(1, 0) */
}
static TownHost town_host(World *w)
{
    TownHost h = { w, th_bonus, th_show, th_test, th_save, th_restart, th_set_var, th_fade };
    return h;
}

/* type 71's tick, slot 6 0x45f320 (the frame's listed objects). --anim-log: TOWN t slot state n done bad fade */
static void town_game_tick_obj(World *w, Obj *o)
{
    TownGame *g = o->tgame;
    if (!g) return;
    int32_t st = g->state, done = g->done, bad = g->bad;
    TownHost h = town_host(w);
    town_game_tick(g, &h, w->fdt, w->vip_dt);
    if (w->animlog && (g->state != st || g->done != done || g->bad != bad))
        fprintf(w->animlog, "TOWN %d %u state=%d n=%d done=%d bad=%d fade=%.4f\n", w->vm ? w->vm->time : 0,
                (uint32_t)(o - w->obj), g->state, g->n, g->done, g->bad, g->fade);
}

/* the sound events her jumps and her idle clips queued (Player.snd: 0x456200(id, 0), 2D) */
static void her_sounds(Player *p)
{
    for (int i = 0; i < p->nsnd; i++) snd_event(p->snd[i], NULL, NULL);
    p->nsnd = 0;
}

/* The classes' ticks in Game::Frame's order: the players' update first (0x4028b0), then the walk 0x402990 over the
 * frame's list in its order (slot 6: an NPC's step, a seed's flight, type 200's face, ...), then, in slot order, what
 * the viewer still ticks off the list (the controllers' clocks, the pickups' clocks). The walk's order is the list's,
 * which the relinks set (obj_clock; Level_07's NPCs step in the reverse order after the tick at 10 re-cells them through
 * 0x481411 from 1113 down to 605, as in the original). mode: CT_ALL, CT_NPC (the NPCs only), CT_HER (her update
 * alone), CT_WALK (all but her) */
enum { CT_ALL, CT_NPC, CT_HER, CT_WALK };
static void dtank_frame(World *w, float now);   /* type 120's tick (below, with the splat bird) */
static void dtank_her(World *w);                /* the end of her update: 0x451ce0's tank (below) */
static void class_tick(World *w, float now, int mode)
{
    if (!w->obj) return;
    uint32_t n = 0, ns = w->ins.nslots;
    uint8_t *seen = calloc(ns ? ns : 1, 1);
    if (!seen) return;
    if (w->player_slot >= 0 && (uint32_t)w->player_slot < ns)
        seen[w->player_slot] = 1, w->tick_order[n++] = (uint32_t)w->player_slot;
    for (uint32_t k = 0; k < w->nlisted; k++)
        if (!seen[w->listed[k]]) seen[w->listed[k]] = 1, w->tick_order[n++] = (uint32_t)w->listed[k];
    for (uint32_t k = 0; k < ns; k++)
        if (!seen[k]) w->tick_order[n++] = k;
    free(seen);
    if (mode != CT_NPC && mode != CT_HER) w->price.on = 0;   /* a stand's price: queued again by this walk */
    for (uint32_t kk = 0; kk < n; kk++) {
        uint32_t i = w->tick_order[kk];
        Obj *o = &w->obj[i];
        if (o->model < 0 || !w->astate || (mode == CT_NPC && !o->npc)) continue;
        if ((mode == CT_HER) != ((int32_t)i == w->player_slot) && (mode == CT_HER || mode == CT_WALK)) continue;
        InsAnimState *st = &w->astate[o->model][o->inst];
        const InsModel *md = &w->ins.model[o->model];
        int me = o->type == 1 && (int32_t)i == w->player_slot;
        int32_t t = frame_t(w, now);
        if (o->type == 20 && o->seed.fly && o->sector >= 0) {   /* 0x465830 / 0x465dd0 with the game's dt [0x55a110],
                                                                  * in the walk the frame before's (docs/VM.md §5) */
            if (!mini_game(w->level_index)) seed_tick(w, o, now, w->vip_dt);
            else seed_mg_tick(w, o, now, w->vip_dt);
        }
        if (o->type == 325 && o->sector >= 0 && o->stamp == w->stamp) wade_tick(w, o, w->fdt);
        /* the gas jets: the frame's listed ones, not before the port's first list (stamp 0). Under page 0x20 they
         * tick in the page's frames too, with the clock's dt (page_frames): tick 9 is the frame that closes the
         * page, or with --vm-frames the last page frame (its P line's dt; none in a file without P lines) */
        if (o->type == 280 && o->sector >= 0 && w->stamp && o->stamp == w->stamp &&
            (!(w->first_frame && w->page20) || !(w->nvf && w->vf_x >= 0) || w->page_jet_dt >= 0)) {
            const float fdt = w->fdt;
            if (w->first_frame && w->page20 && w->nvf && w->vf_x >= 0) w->fdt = w->page_jet_dt;
            jet_tick(w, o, now);
            w->fdt = fdt;
        }
        /* the blowers tick as the jets, the frame's listed ones. Their slot 6 0x46a280 first writes +0xc4 = -1
         * (0x46a28f): the original's walk runs it in the frames under page 0x20 too (+0xc4 = -1 in the second frame
         * at time 0, out/b174/py/ctr.py), so the cull poses them from then on (obj_cull, 0x4665d3) */
        if (o->type == 170 && o->sector >= 0 && w->stamp && o->stamp == w->stamp) {
            w->astate[o->model][o->inst].speed = -1.0f;   /* +0xc8 kept */
            if (!(w->first_frame && w->page20)) wind_tick_obj(w, o);
        }
        /* the pinwheels too, and the lightning marks and the bags (types 360, 130) */
        if (o->type == 240 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            spin_tick_obj(w, o);
        if (o->type == 302 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            area_tick_obj(w, o, now);
        if (o->type == 301 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            hive_tick_obj(w, o);
        if (o->type == 303 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            firefly_tick_obj(w, o, now);
        if (o->type == 300 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            dandelion_tick_obj(w, o);
        if (o->type == 160 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            t160_tick(w, o, now);
        if (o->type == 326 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            t326_tick(w, o, now);
        if (o->type == 340 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            t340_tick(w, o, now);
        if (o->type == 11 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            crate_tick_obj(w, o);
        /* type 270 (what the NPCs carry): the frame's listed ones, in the list's order with the NPCs' steps */
        if (o->type == 270 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            carry_tick(w, o, now);
        if ((o->type == 360 || o->type == 130) && o->sector >= 0 && w->stamp && o->stamp == w->stamp &&
            !(w->first_frame && w->page20)) {
            if (o->type == 360) bolt_tick_obj(w, o);
            else bag_tick_obj(w, o, now);
        }
        /* MG_04's game, type 120, the same */
        if (o->type == 120 && o->sector >= 0 && w->stamp && o->stamp == w->stamp && !(w->first_frame && w->page20))
            dtank_frame(w, now);
        /* MG_02's game: the bonuses and the game tick as the jets, the frame's listed ones */
        if ((o->type == 70 || o->type == 71) && o->sector >= 0 && w->stamp && o->stamp == w->stamp &&
            !(w->first_frame && w->page20)) {
            if (o->type == 70) town_bonus_tick_obj(w, o, now);
            else town_game_tick_obj(w, o);
        }
        if ((o->type == 21 || o->type == 23 || (o->type >= 24 && o->type <= 26)) && o->pick_clock > 0 && o->sector >= 0 &&
            w->player_slot >= 0) {
            /* slot 6 0x465f60 (the power-ups' 0x46de60, 0x46e050, 0x46e260 the same): the respawn clock; back (0x465f40
             * -> 0x456840, 0x46e240) once she is 130 away; by the game's dt [0x55a110], the frame before's */
            const float *p = md->inst[o->inst].pos, *f = w->player.pos;
            float dx = f[0] - p[0], dy = f[1] + 70.0f - p[1], dz = f[2] - p[2];
            if (energy_tick(&o->pick_clock, w->vip_dt, dx * dx + dy * dy + dz * dz)) {
                o->clear = o->clear_to = 0;
                o->gone = 0;
                if (w->animlog) fprintf(w->animlog, "BACK %d %u\n", t, i);
            }
        }
        if (!o->ctl && o->npc && o->npc->twister) {   /* type 102 (no mocap): slot 6 0x463a90 from the frame's list.
                                                        * Not before the port's first list: the original's Level_05
                                                        * steps none of its NPCs then, and 794 (shown at home) not
                                                        * in 12 s, where its first step would start its FX */
            if (o->sector >= 0 && w->stamp && o->stamp == w->stamp &&
                !(w->first_frame && w->page20 && w->nvf && w->vf_x >= 0))   /* a page frame, as the NPCs' */
                npc_tick(w, o, now, t);
            continue;
        }
        if (!o->ctl) {   /* type 200's tick (slot 6, 0x462080): the base's 0x456920, then its face 0x47bf60; the
                          * original ticks the frame's listed objects (0x402990), and so does the viewer since its
                          * lists are the original's (steps 171..174): Level_02's 1166 is out of view until 3.12 s,
                          * where its face takes its first step (facecmp --frames on a fresh run: every step equal),
                          * and Level_08's 1114..1922 are never listed in the first 20 s (the port stepped each once,
                          * in the frame after the tick at 0, until step 187) */
            if (o->type == 200 && o->face && o->sector >= 0 && (!w->stamp || o->stamp == w->stamp)) {
                int a;
                float f;
                face_tick(o->face, w->vip_dt, w->fdt, st->slot[0]);   /* 0x47bf60: the game's dt, the frame
                                                                        * before's; the mouth the frame's own */
                anim_clock(st, md, now, w->fdt, &a, &f);
                obj_events(w, o, st, t);
            }
            continue;
        }
        int32_t picked = me ? w->player.picked : -1;
        if (me && w->hud.vm8) {
            /* 0x4028b0 (0x4028bb): while the VM's hold [0x5349b4]+8 (App+0x94's +8) is set (the lock's sequence,
             * type 310's tick 0x4674a0 states 1..5; message 1172) Game::Frame updates no player: her update 0x451e10
             * (the input 0x453370, her requests 0x47c6c0, her face, the ride's frame) and 0x455ab0 are skipped; her
             * bodies' slot 3 (the clock, below) and her slot 4 still run. So she cannot move while a gate opens */
        } else if (me && w->ride.on) {
            /* 0x451e48, once in the load's frame as her update below (tick 1) */
            if (o->face && !(w->first_frame && !w->page20 && t != 1)) face_tick(o->face, w->vip_dt, w->fdt, st->slot[0]);
            /* the load's frame is one frame of 0.1 s in the original, the viewer's ticks 1..9: the ride's frame runs
             * once, over all of it (MG_01's wait -0.1 and hold 0.4 at 10, and one turn of her facing; mgcmp's MGX
             * lines). Under page 0x20 script_run does the same */
            if (w->first_frame && !w->page20) {
                if (t == 1) ride_tick(w, 0, now, 0.1f), w->her_ran = 1;   /* VM_FIRST_JUMP x 0.01 */
            } else if (!(w->page20 && w->first_frame) && !w->frame_p)   /* nor in the frame that closes the page: the
                                                                         * original's ride frames are 0 (0.1 s), then
                                                                         * the first after the page (MG_03, MG_05) */
                ride_tick(w, t, now, w->fdt), w->her_ran = 1;
            dtank_her(w);   /* 0x451e79: 0x451ce0 after the ride's frame */
        } else if (me) {
            /* the load's frame is one frame of 0.1 s in the original, the viewer's ticks 1..9: her update runs once,
             * over all of it, as the ride's above (Garden: her feet's y 2.71350098 -> 2.71348572 on the floor's
             * slope, not 2.71349716 after the first of nine 0.01 s steps; camcmp's look-at) */
            const float fdt_tick = w->fdt;
            if (w->first_frame && !w->page20) {
                if (t != 1) goto her_done;
                w->fdt = 0.1f;   /* [0x4bb240] */
            }
            /* 0x451e48: first in her update; 0x47bf60 steps by the game's dt [0x55a110], not her +0x3ec: the frame
             * before's (docs/VM.md §5) */
            if (o->face) face_tick(o->face, w->vip_dt, w->fdt, st->slot[0]);
            if (w->animlog)   /* her feet and this frame's walk as her update finds them (tools/movecmp.py) */
                fprintf(w->animlog, "POS %d %.3f %.3f %.3f %g %d state=%d way=%d rev=%d dir=%.4f,%.4f,%.4f "
                        "face=%.4f,%.4f\n", t, w->player.pos[0], w->player.pos[1], w->player.pos[2], w->player.speed,
                        w->player.walk, w->player.state, w->player.on_way, w->player.reverse, w->player.walk_dir[0],
                        w->player.walk_dir[1], w->player.walk_dir[2], w->player.face[0], w->player.face[2]);
            if (w->animlog && w->nsoft_log)   /* --soft-log: her feet, step, floor, press point, slope in full */
                fprintf(w->animlog, "POSX %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", t,
                        w->player.pos[0], w->player.pos[1], w->player.pos[2], w->player.step[0], w->player.step[1],
                        w->player.step[2], w->player.floor_y, w->player.above, w->plat.pt[0], w->plat.pt[1],
                        w->plat.pt[2], w->player.slope[0], w->player.slope[1], w->player.slope[2],
                        w->player.walk_dir[0], w->player.walk_dir[1], w->player.walk_dir[2], w->fdt);
            if (w->animlog && w->nsoft_log)   /* --soft-log: her contact in its node's frame (+0x320) and the world */
                fprintf(w->animlog, "ONX %d %d loc=%.9g,%.9g,%.9g pt=%.9g,%.9g,%.9g\n", t, w->plat.slot, w->plat.local[0],
                        w->plat.local[1], w->plat.local[2], w->plat.pt[0], w->plat.pt[1], w->plat.pt[2]);
            if (w->animlog)   /* the soft presses she has stood on: their matrix and position (tools/movecmp.py) */
                for (uint32_t k = 0; k < w->ins.nslots; k++) {
                    const Obj *so = &w->obj[k];
                    int listed = 0;
                    for (int q = 0; q < w->nsoft_log; q++) listed |= w->soft_log[q] == k;
                    if (!(so->touched || listed) || !so->soft) continue;
                    const float (*r)[4] = so->soft->rows;
                    fprintf(w->animlog, "SOFT %d %u %.3f %.3f %.3f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f "
                            "acc=%.9g\n", t, k, r[0][3], r[1][3], r[2][3], r[0][0], r[1][0], r[2][0], r[0][1], r[1][1],
                            r[2][1], r[0][2], r[1][2], r[2][2], so->soft->acc);
                    if (listed) {   /* --soft-log: W, node 0's points and the matrix at full precision */
                        const Soft *sf = so->soft;
                        fprintf(w->animlog, "SOFTX %d %u C %d W", t, k, sf->collide);
                        for (int q = 0; q < 12; q++) fprintf(w->animlog, " %.9g", sf->W[q]);
                        fprintf(w->animlog, " P");
                        for (uint32_t q = 0; q < 3 * sf->node[0].n; q++) fprintf(w->animlog, " %.9g", sf->node[0].cur[q / 3][q % 3]);
                        fprintf(w->animlog, " M %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",
                                r[0][3], r[1][3], r[2][3], r[0][0], r[1][0], r[2][0], r[0][1], r[1][1], r[2][1],
                                r[0][2], r[1][2], r[2][2]);
                    }
                }
            if (w->animlog) {
                const Jumper *j = &w->player.jump;
                fprintf(w->animlog, "JUMP %d js=%d k=%d t=%.5f y=%.4f vy=%.4f dy=%.4f f2c=%.3f floor=%.3f "
                        "above=%.3f g=%d\n", t, j->state, j->set, j->t, j->y, j->vy, j->dy, j->fall,
                        w->player.floor_y, w->player.above, w->player.on_ground);
                const Player *pl = &w->player;   /* the slide (S+0x8c, S+0xf4, S+0x100, +0x28c, S+0x124) */
                fprintf(w->animlog, "SLIDE %d sp=%.4f mode=%d up=%.5f down=%.5f dir=%.4f,%.4f,%.4f n=%.4f,%.4f,%.4f "
                        "on=%d steep=%d air=%d\n", t, pl->slide.speed, pl->slide.mode, pl->slide.up, pl->slide.down,
                        pl->slide.dir[0], pl->slide.dir[1], pl->slide.dir[2], pl->slope[0], pl->slope[1], pl->slope[2],
                        pl->sliding, pl->steep, pl->slide_air);
                const Ramp *mr = &pl->move;   /* her input (docs/PLAYER_MOVE.md §12), as tools/movecmp.py logs it */
                fprintf(w->animlog, "INPUT %d sub=%d sp=%.4f tg=%.4f full=%g mode=%d up=%.5f down=%.5f dir=%.4f,%.4f,%.4f "
                        "in=%d mv=%d,%d half=%.4f wait=%.4f mag=%.4f pace=%.4f gait=%d anim=%d\n", t, pl->sub, mr->speed,
                        mr->target, mr->full, mr->mode, mr->up, mr->down, mr->dir[0], mr->dir[1], mr->dir[2], pl->in_on,
                        pl->moving, pl->no_input, pl->half_turn, pl->turn_wait, pl->mag, pl->pace, pl->gait, st->slot[0]);
            }
            const InputTable *it = &w->in;   /* her +0x3e4: App's table 0 (0x451800) */
            if (w->player.lost_mark == 0) {   /* 0x451fbf: two updates after the respawn, the mask's bit 1 goes */
                if (w->vm) eko_msgmask_clear(w->vm, w->player_id, 1);
                w->player.lost_mark = -1;
            } else if (w->player.lost_mark > 0) w->player.lost_mark--;
            if (w->player.land > 0) w->player.land -= w->fdt;   /* 0x452019, before the tools and her state's frame */
            player_timers(&w->player, w->fdt);   /* 0x45204e, 0x45208f: +0x27c, +0x2f8 */
            player_params(&w->player);          /* 0x4520ef */
            g_nglow = 0;   /* the renderer's lists of the frame: the glows are made again by tool 3's use */
            {   /* 0x4520f6: 0x47dc90, the tools: the switch, then tool 1's use (src/tool.c, src/plant.c) */
                ToolIn ti = { w->level_index, w->hud.state != 0, (uint8_t)input_pressed(it, ACT_USE),
                              (uint8_t)input_pressed(it, ACT_NEXT), (uint8_t)input_pressed(it, ACT_PREV),
                              w->hud.vm8 };
                if (tool_switch(&w->player, &ti)) {
                    ani_blend_layers_clear(st->blend);   /* 0x47de46: her blender's layers, before the uses */
                    ToolCtx tc = { w, o, st, md, now };
                    ToolHost th = { &tc, tc_probe, tc_have, tc_plant, tc_len, tc_post, tc_sound, tc_box_have,
                                    tc_box_out, tc_box_room, tc_box_take, tc_box_fade, tc_box_grow, tc_box_end,
                                    tc_box_len, tc_box_at, &w->tools, &w->tools.ctl[0].fx_t };
                    tool_use(&w->player, &th, &ti, w->fdt);
                    {   /* 0x454fb0, tool 3 (src/wand.c): the sequence's keys are actions 3, 1, 0, 2 held past 0.9 */
                        static const int act[4] = { ACT_DOWN, ACT_RIGHT, ACT_LEFT, ACT_UP };
                        WandIn wi = { ti.use, { 0 }, w->outfit };
                        for (int k = 0; k < 4; k++)
                            wi.down[k] = (uint8_t)(input_active(it, act[k]) && fabsf(input_value(it, act[k])) > 0.9f);
                        w->wand_now = now;
                        WandHost wh = wand_host(w);
                        wand_hud_in(w, now, t);
                        wh.hud = &w->whud;
                        tool_wand(&w->player, &w->wand, &wh, &wi, w->fdt, w->vip_dt);
                        if (w->animlog) wand_hud_log(w, t), glow_log(w, t);
                    }
                    {   /* 0x47de5b: tool 4, the butterfly (src/tool.c tool_ride) */
                        RideHost rh = { &tc, rh_have, rh_len, tc_post, tc_sound, rh_sound_stop, rh_mount, rh_leave,
                                        rh_gone, rh_tex, rh_fx };
                        tool_ride(&w->player, &rh, &ti, w->fdt);
                    }
                    tool_box(&w->player, &th, &ti, w->fdt);   /* 0x47de62, after 0x454fb0 and 0x47fd30 */
                }
                {   /* 0x45210b: 0x454d40, her catch in the swarm's catch mode (action 2 pressed) */
                    w->sw_now = now;
                    CatchHost chh = { w, ch_caught, ch_sound, ch_len, ch_post };
                    player_catch(&w->player, &chh, input_pressed(it, ACT_UP), w->fdt);
                }
                w->wand_hide = wand_frozen(&w->player);   /* 0x4028ec: App+0x190 bit 0x40 */
                if (w->setpos_t >= 0 && w->vm && w->vm->time * 0.01 >= w->setpos_t) {
                    /* --set-pos, a test: as tools/wandcmp.py writes +0xc and +0x240 after the use (0x47de59) */
                    memcpy(w->player.pos, w->setpos, sizeof w->setpos);
                    w->setpos_t = -1;
                    if (w->give_seeds > 0) give_seeds(w);
                    if (w->animlog) fprintf(w->animlog, "SETPOS %d %.3f %.3f %.3f\n", w->vm->time, w->setpos[0],
                                            w->setpos[1], w->setpos[2]);
                    if (w->nsetpos_more) {
                        w->setpos_t = w->setpos_more_t[0];
                        memcpy(w->setpos, w->setpos_more[0], sizeof w->setpos);
                        w->nsetpos_more--;
                        memmove(w->setpos_more_t, w->setpos_more_t + 1, w->nsetpos_more * sizeof w->setpos_more_t[0]);
                        memmove(w->setpos_more, w->setpos_more + 1, w->nsetpos_more * sizeof w->setpos_more[0]);
                    }
                }
                if (w->animlog && w->swarm.alive && (w->swarm.state || w->player.catch_on)) {   /* tools/swarmcmp.py */
                    const Player *pl = &w->player;
                    const Swarm *s = &w->swarm;
                    fprintf(w->animlog, "SW %d st=%d left=%d ht=%.4f stt=%.4f blink=%d cm=%d ct=%.4f push=%.4f "
                            "lock=%.4f cl=%.4f pos=%.3f,%.3f,%.3f", t, s->state, s->left, s->hurt_t, s->state_t,
                            s->blink, pl->catch_on, pl->catch_t, pl->push_t, pl->hurt_lock, pl->catch_lock, pl->pos[0],
                            pl->pos[1], pl->pos[2]);
                    for (int i = 0; i < s->n; i++) {
                        float q[3] = { 0, 0, 0 };
                        sw_get(w, s->e[i].obj, q);
                        fprintf(w->animlog, " %d:%.2f,%.2f,%.2f", s->e[i].obj, q[0], q[1], q[2]);
                    }
                    fputc('\n', w->animlog);
                }
                if (w->animlog && (w->player.wade > 0 || w->wade_logged)) {   /* tools/wadecmp.py */
                    const Player *pl = &w->player;
                    fprintf(w->animlog, "WD %d wade=%.4f full=%g sp=%.4f anim=%d pos=%.3f,%.3f,%.3f\n", t, pl->wade,
                            pl->move.full, pl->move.speed, st->slot[0], pl->pos[0], pl->pos[1], pl->pos[2]);
                }
                w->wade_logged = w->player.wade > 0;
                if (w->animlog)   /* tools/wadecmp.py: type 325's taken objects */
                    for (uint32_t k = 0; k < w->ins.nslots; k++) {
                        const Obj *q = &w->obj[k];
                        if (q->type == 325 && q->taken)
                            fprintf(w->animlog, "OB %d %u seen=%d clock=%.4f taken=%d\n", t, k, q->seen,
                                    q->pick_clock, q->taken);
                    }
                {   /* 0x45211e: the power-ups' clocks (+0xd24, +0xd28, +0xd2c) down by her dt; one that runs out
                     * asks the music director for the level's music again (0x456ce0(1)). Skipped with +0x800 (not
                     * modelled) */
                    float *pc[3] = { &w->player.boost, &w->player.bounce, &w->player.shield };
                    for (int k = 0; k < 3; k++)
                        if (*pc[k] > 0) {
                            *pc[k] = (float)((double)*pc[k] - w->fdt);
                            if (!(*pc[k] > 0)) {
                                snd_director(1);
                                if (w->animlog) fprintf(w->animlog, "POWEREND %d %d\n", t, k);
                            }
                        }
                }
                player_wade_tick(&w->player, w->fdt);   /* 0x4521e9, after her catch */
                if (w->animlog && (w->player.tool == 3 || w->player.wand_state)) {   /* tools/wandcmp.py */
                    const Player *pl = &w->player;
                    if (pl->wand_spark >= 0) w->wand_log_spark = pl->wand_spark + 1;   /* kept past +0xd14's reset */
                    int32_t ei = pl->wand_conv >= 0 ? pl->wand_conv : w->wand_log_spark ? w->wand_log_spark - 1
                                                                                       : pl->wand_near;
                    const WandObj *e = ei >= 0 && ei < w->wand.n ? &w->wand.e[ei] : NULL;
                    const Obj *eo = e ? wand_obj(w, e->obj) : NULL, *ro = e ? wand_obj(w, e->other) : NULL;
                    float rs[3] = { 0, 0, 0 };
                    if (ro) wand_scale_of(w, e->other, rs);
                    fprintf(w->animlog, "WAND %d tool=%d st=%d wt=%.4f n=%d ok=%d seq=%d,%d,%d,%d g=%.4f hold=%.4f "
                            "fov=%.4f near=%d obj=%d cell=%d clear=%.4f fl=%.4f other=%d ocell=%d oclear=%.4f "
                            "oscale=%.4f pos=%.3f,%.3f,%.3f\n", t, pl->tool, pl->wand_state, pl->wand_t, pl->wand_n,
                            pl->wand_ok,
                            pl->wand_seq[0], pl->wand_seq[1], pl->wand_seq[2], pl->wand_seq[3], pl->gauge, pl->land,
                            cam_fov(&w->camera), pl->wand_near >= 0 ? w->wand.e[pl->wand_near].obj : -1,
                            e ? e->obj : -1, eo ? eo->sector : -1, eo ? eo->clear : 0, e ? e->flight : 0,
                            e ? e->other : -1, ro ? ro->sector : -1, ro ? ro->clear : 0, rs[0], pl->pos[0],
                            pl->pos[1], pl->pos[2]);
                }
                if (w->animlog && w->sbox >= 0) {   /* tools/boxcmp.py: +0xbd8, the box's state */
                    const Obj *bo = &w->obj[w->sbox];
                    float sc = 1, bp[3];
                    if (bo->placed)
                        sc = (float)sqrt((double)bo->rows[0][0] * bo->rows[0][0] + (double)bo->rows[1][0] * bo->rows[1][0] +
                                         (double)bo->rows[2][0] * bo->rows[2][0]);
                    for (int r = 0; r < 3; r++)
                        bp[r] = bo->placed ? bo->rows[r][3] :
                                bo->model >= 0 ? w->ins.model[bo->model].inst[bo->inst].pos[r] : 0;
                    fprintf(w->animlog, "BOX %d tool=%d bt=%.4f g=%.4f hold=%.4f clear=%.4f cell=%d pos=%.3f,%.3f,%.3f "
                            "scale=%.4f fall=%d vy=%.3f gr=%d slide=%.3f on=%d col=%d\n", t, w->player.tool, w->player.box_t,
                            w->player.gauge, w->player.land, bo->clear, bo->sector, bp[0], bp[1], bp[2], sc, w->box_fall,
                            w->box_vy, w->box_ground, w->box_slide, w->box_con.slot, (int)w->box_con.col);
                }
                if (w->animlog && (w->player.tool == 4 || w->player.ride)) {   /* tools/ridecmp.py */
                    const Player *pl = &w->player;
                    const Jumper *j = &pl->jump;
                    const Obj *bo = w->bfly >= 0 ? &w->obj[w->bfly] : NULL;
                    float bp[3] = { 0, 0, 0 };
                    if (bo && bo->model >= 0)
                        for (int r = 0; r < 3; r++)
                            bp[r] = bo->placed ? bo->rows[r][3] : w->ins.model[bo->model].inst[bo->inst].pos[r];
                    fprintf(w->animlog, "RIDE %d tool=%d st=%d rt=%.4f last=%d ok=%d g=%.4f hold=%.4f jh=%.4f js=%d "
                            "jt=%.4f gr=%d pos=%.3f,%.3f,%.3f bclear=%.4f bcell=%d bpos=%.3f,%.3f,%.3f\n", t, pl->tool,
                            pl->ride, pl->ride_t, pl->ride_last, pl->ride_ok, pl->gauge, pl->land, pl->jump_hold,
                            j->state, j->t, pl->on_ground, pl->pos[0], pl->pos[1], pl->pos[2], bo ? bo->clear : 0,
                            bo ? bo->sector : -1, bp[0], bp[1], bp[2]);
                }
                if (w->animlog) {   /* tools/plantcmp.py: tool index, +0xbb0, gauge +0xbac, hold +0x278, the target */
                    const Player *pl = &w->player;
                    fprintf(w->animlog, "USE %d tool=%d t=%.4f g=%.4f hold=%.4f at=%.3f,%.3f,%.3f dir=%.4f,%.4f,%.4f "
                            "pr=%.3f,%.3f,%.3f pos=%.3f,%.3f,%.3f\n", t, pl->tool, pl->use_t, pl->gauge, pl->land,
                            pl->plant_at[0], pl->plant_at[1], pl->plant_at[2], pl->plant_dir[0], pl->plant_dir[1],
                            pl->plant_dir[2], pl->plant_probe[0], pl->plant_probe[1], pl->plant_probe[2], pl->pos[0],
                            pl->pos[1], pl->pos[2]);
                }
            }
            float y0 = w->player.pos[1], p0[3];
            memcpy(p0, w->player.pos, sizeof p0);
            w->player.keys_down = input_active(it, ACT_LEFT) || input_active(it, ACT_RIGHT) ||
                                  input_active(it, ACT_UP) || input_active(it, ACT_DOWN) ||
                                  input_active(it, ACT_JUMP) || input_active(it, ACT_USE);
            if (w->player.state == 3) {
                player_fly(&w->player, &w->ways, o->ctl, w->fdt);   /* 0x47d500 */
                if (w->player.state != 3) ani_blend_start(st->blend, 0.3f, now);   /* 0x47d8b8: the landing's */
                /* her physics 0x478f50 still runs after the flight, with no step (+0x250 is 0 from the flight's
                 * first frame, movecmp): the sweep in place, the ground test, which finds her in the air once the
                 * curve lifts her and lifts her weight off the soft press she left (Level_03's 1165 at 2.22 s), and
                 * +0x298 = 0, the distance it moved her */
                float p1[3];
                memcpy(p1, w->player.pos, sizeof p1);
                memset(w->player.step, 0, sizeof w->player.step);
                player_move(w, now);
                w->player.ax_own = 0;   /* 0x47d76e..0x47d827: the flight's 0x453650 */
                double dx = (double)w->player.pos[0] - p1[0], dy = (double)w->player.pos[1] - p1[1],
                       dz = (double)w->player.pos[2] - p1[2];
                w->player.pace = (float)(sqrt(dz * dz + dy * dy + dx * dx) / w->fdt / w->player.speed_ref);
            } else if (w->player.state == 2 && w->player.loss_kind == 4) {   /* 0x45233e: the spin, no steering */
                twister_spin(w);
                player_move(w, now);
                w->player.ax_own = 0;
                double dx = (double)w->player.pos[0] - p0[0], dy = (double)w->player.pos[1] - p0[1],
                       dz = (double)w->player.pos[2] - p0[2];
                w->player.pace = (float)(sqrt(dz * dz + dy * dy + dx * dx) / w->fdt / w->player.speed_ref);
            } else {
                PlayerIn pin = { 0 };   /* 0x47a29c: the value of the first of each pair that is down */
                pin.y = input_active(it, ACT_UP) ? input_value(it, ACT_UP) :
                        input_active(it, ACT_DOWN) ? input_value(it, ACT_DOWN) : 0;
                pin.x = input_active(it, ACT_LEFT) ? input_value(it, ACT_LEFT) :
                        input_active(it, ACT_RIGHT) ? input_value(it, ACT_RIGHT) : 0;
                pin.jump = input_active(it, ACT_JUMP) && w->level_index != 3 && w->level_index != 8;   /* 0x4534b5 */
                pin.turn_len = (float)anim_ctl_len(o->ctl, st, md, 16, 0);   /* 0x435bf0(16), kept as a double */
                pin.cam_at = w->camera.h[1].at;           /* 0x40c030: holder B's +0x15e0 */
                pin.cam_eye = cam_cur(&w->camera)->eye;   /* 0x40c070: the selected holder's eye */
                pin.ctl = o->ctl;
                pin.cur_anim = st->slot[0];
                player_steer(&w->player, &w->ways, &pin, w->fdt);
                her_sounds(&w->player);   /* her jumps' voices (0x44d0d0) */
                player_move(w, now);
                w->player.ax_own = 0;   /* 0x4523b5: 0x453650 builds her axes from her facing again */
                /* 0x479645, the end of her physics: +0x298 = the distance moved / dt / +0x198 */
                double dx = (double)w->player.pos[0] - p0[0], dy = (double)w->player.pos[1] - p0[1],
                       dz = (double)w->player.pos[2] - p0[2];
                w->player.pace = (float)(sqrt(dz * dz + dy * dy + dx * dx) / w->fdt / w->player.speed_ref);
            }
            player_moved(&w->player, y0);
            w->her_ran = 1;   /* her relink 0x452326 comes next (her_recell) */
            fall_hurt(w, o->ctl, st, md);   /* 0x4523ba */
            if (!dtank_free(&w->dtank)) {   /* in MG_04's tank 0x47c6c0 does nothing; 0x452ded's clears stay */
                w->player.speed = 0;
                w->player.walk = w->player.hurry = w->player.f29d = 0;
            } else player_update(&w->player, o->ctl, st, md, w->fdt, t, now);
            her_sounds(&w->player);   /* her voice as she fidgets (0x47d13d) */
            player_smooth(w, now);   /* 0x4524db */
            if (w->animlog && w->tool_logx) {   /* SMX t ax[9] frame[9] dt: her axes and frame at 0x452ded */
                fprintf(w->animlog, "SMX %d", t);
                for (int k = 0; k < 9; k++) fprintf(w->animlog, " %.9g", w->player.ax[k]);
                for (int k = 0; k < 9; k++) fprintf(w->animlog, " %.9g", w->player.frame[k]);
                fprintf(w->animlog, " %.9g\n", w->fdt);
            }
            dtank_her(w);    /* 0x452e0e: 0x451ce0, its tank */
            ride_place(w);   /* 0x452e13 */
            if (w->wallrep && w->animlog) wall_replay(w, t, now);
            if (w->rayrep && w->animlog) ray_replay(w, t, now);
        her_done:
            w->fdt = fdt_tick;
        }
        else {
            /* slot 6 (0x463a90) from 0x402990, which walks the frame's list only (gel+0x44): an NPC off it stands
             * still. Before the first list (stamp 0: live runs before their first drawn frame) every attached one;
             * --time's ticks list from (0, 0, 0) until the game camera has a motion (tick_list) */
            if (o->npc && w->first_frame && w->page20 && w->nvf && w->vf_x >= 0)
                continue;   /* --vm-frames: tick 9 is a page frame ([0x545160]): the first step is frame_x's */
            if (o->npc && o->sector >= 0 && (!w->stamp || o->stamp == w->stamp)) npc_tick(w, o, now, t);
            else if (o->npc)   /* nor its controller (the step's), its clock (slot 3, 0x4438a0) or their events: back
                                * on the list, its first clock carries the time since the last one on by one pass (the
                                * pose of what it carries, docs/NPC.md §5.4) */
                continue;
            if (o->npc && o->npc->bfly)   /* the butterfly mode: no request (0x462949), its controller stopped and its
                                           * clip's speed 0 (0x462cbe, 0x462cc4), hidden */
                continue;
            anim_ctl_post(o->ctl, o->npc ? o->npc->req : 0);
        }
        /* in MG_04's tank her controller does not run (0x47c6c0), nor her clock: 0x452ee0 gives 0x402d90 no body, and
         * the walk skips her slot 3 (kind 1) */
        if (me && !dtank_free(&w->dtank)) continue;
        if (!(w->wand_hide && !wand_shown(w, (int32_t)i)))   /* 0x4029ec: slot 3, which runs the clock, skipped */
            anim_ctl_tick(o->ctl, st, md, w->fdt, now);
        {   /* then the object's tick (slot 3, 0x434950) runs the clock 0x4438a0, which sets +0xe4 for the next
             * choice: 0x4028b0 updates the player (0x451e10) before her objects' slot 3 */
            int a;
            float f;
            AniBlend *b = st->blend;
            int32_t from = b ? b->last : -1;
            float frac = b ? b->frac : 0;
            int own = b && b->dur >= 0 && b->start == now;   /* started before the clock: one of her own calls */
            anim_clock(st, md, now, w->fdt, &a, &f);
            o->pgen = w->pose_gen;   /* +0x64: the list's cull and the walk find it posed (obj_clock); they are all
                                      * pinned (types 1, 100, 101), so no relink is lost */
            if (me && b && w->pose) {   /* her clock poses her once a frame, which fills the blend's slot (0x441f70):
                                         * a blend started in a frame after one that did not pose her (no tool, no
                                         * camera mark: Level_02's walk at 10) blended from the slot's identity */
                Mat34 base;
                obj_base(w, o, &base);
                anim_pose(st, md, &w->names, a, f, &base, w->pose);
            }
            if (me && b && w->animlog) {   /* tools/blendcmp.py: 0x442390 and 0x435ce0 */
                if (b->dur >= 0 && b->start == now)
                    fprintf(w->animlog, "PBLEND %d %d %.4f %d %d %s\n", t, (int)i, b->dur, from, st->slot[0],
                            own ? "own" : "441f03");
                if (b->sync && b->sync_now == now) fprintf(w->animlog, "PSYNC %d %d %.4f\n", t, (int)i, frac);
            }
        }
        if (me || o->sector >= 0) obj_events(w, o, st, t);
        if (me && w->animlog) {
            if (w->player.picked != picked)
                fprintf(w->animlog, "PICK %d %08x %d\n", t, w->player.pick_seed, w->player.tool);
            if (o->ctl->cur != w->logged_req) fprintf(w->animlog, "REQ %d %d\n", t, o->ctl->cur);
            w->logged_req = o->ctl->cur;
        }
    }
}

/* The fade, in the base tick 0x456920 (slot 6 of 0x4bbc0c; the classes' own ticks call it too: the player 0x44a690,
 * the sphere classes 0x466390, types 11, 60, 130, 150, 200, 270): +0x78 moves toward +0x158 by dt x +0x15c and stops
 * there. The draw then gives the object the alpha (1 - +0x78)(1 - +0x7c) (0x442790). First, the hold of slot 31
 * 0x4568f0 (target 0.75 at 4 per s while the camera feed's ray hits the object every frame, feed_ray): when +0x161 is
 * clear and +0x160 set it ends (0x4568c0(0, 0) at 4 per s); +0x160 = +0x161, +0x161 = 0. The whole tick is skipped
 * while the byte 0x545160 (Game::Frame's copy of App+0x190 bit 3, 0x403077) is set. Crossing 0.9 upward sets +8 bit 0x40 and crossing it downward
 * clears it: the queries of the base class (the floor 0x438bd0, the walls 0x439950 and 0x438520, 0x439210, 0x43c180,
 * 0x43ca80) skip such an object, so one faded out can no longer be stood on. The draw does not test it (0x402f4c).
 * The original ticks the frame's listed objects (0x402990), the viewer every attached one. A plain .ins instance
 * (vtable 0x4bc270, no message 1200) has 0x4358f0 in slot 6 instead: no fade tick, so what sets its +0x78 (her
 * tools, src/tool.c) keeps it */
static void clear_step(Obj *o, float dt)
{
    float old = o->clear;
    if (!o->hold1 && o->hold0) o->clear_rate = 4, o->clear_to = 0;   /* the hold ended: 0x4568c0(0, 0) at 4 per s */
    o->hold0 = o->hold1, o->hold1 = 0;
    if (o->clear < o->clear_to) {
        o->clear += dt * o->clear_rate;
        if (o->clear > o->clear_to) o->clear = o->clear_to;
    } else if (o->clear > o->clear_to) {
        o->clear -= dt * o->clear_rate;
        if (o->clear < o->clear_to) o->clear = o->clear_to;
    }
    if (o->clear > 0.9f && !(old > 0.9f)) o->gone = 1;          /* 0x456a08 */
    else if (o->clear < 0.9f && !(old < 0.9f)) o->gone = 0;     /* 0x456a31 */
}

static void clear_tick_all(World *w, float dt)
{
    if (!w->obj) return;
    for (uint32_t i = 0; i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if (o->model < 0 || (o->sector < 0 && (int32_t)i != w->player_slot)) continue;
        if (o->type == 0xFFFFFFFFu) continue;
        if ((o->type == 21 || o->type == 23 || (o->type >= 24 && o->type <= 26)) && o->pick_clock > 0)
            continue;   /* 0x465f60 (and the power-ups' slot 6) skips 0x466390 */
        if (o->type == 350) continue;   /* the box's slot 6 0x45f990 does not run the base tick */
        if (o->type == 270) continue;   /* its slot 6 runs it, the listed ones (carry_tick) */
        clear_step(o, dt);
    }
}

/* Her slot 4 0x451a60, which 0x4028b0 runs after her instances' slot 3 (so on her pose of this frame): the
 * tool controllers +0xc98, +0xc7c and +0xcb8 (src/tool.c, docs/TOOLS.md). A tool put at her hand takes the world
 * matrix of the first of her mesh nodes (S+0x30) whose N+0xc holds 0x10000000 (0x452ee0(0), 0x435360(0x10000000,
 * m, 2) -> 0x435510) as its axes +0x34..+0x4c and position +0xc, is re-celled there (0x413b10, 0x413a50) and posed
 * (slot 3); kinds 0 and 2 show frame +0xba4 + 1 of their first texture entry (mode 7; +0xba4 = -1, the outfit, is
 * not modelled). --anim-log: a TOOL line per controller and tick (tools/toolcmp.py) */
/* 0x451a60 first (her slot 4): her camera target +0x2d0, the world position of her first mesh node with bit 2
 * (0x435360(2, m, 1)), her feet without one (+0xa78's vehicle is not ported); 1 = w->pose now holds her pose.
 * 0x4028b0 runs her slot 4 at the end of the players' update, before the feed and the cameras of the same frame
 * (0x402990's walk leaves the players out of its slots 3 and 4), so the tick sets the target there (set = 1); the
 * follow camera then adds its lead to it, and it stays so until the next frame's. The tools' part of her slot 4
 * (tool_tick_all, later in the tick) only asks for her pose (set = 0) */
static int player_cam_target(World *w, float now, int set)
{
    if (!set) {
        float keep[3];
        memcpy(keep, w->cam_target, sizeof keep);
        int posed = player_cam_target(w, now, 1);
        memcpy(w->cam_target, keep, sizeof keep);
        return posed;
    }
    if (w->player_slot < 0) return 0;
    Obj *me = &w->obj[w->player_slot];
    int mark = -1;
    if (me->model >= 0) {
        const InsModel *md = &w->ins.model[me->model];
        for (uint32_t i = 0; i < md->nmesh && mark < 0; i++)
            if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & 2))
                mark = (int)md->mesh[i];
    }
    if (mark > 0 && w->pose) {
        int a;
        float f;
        obj_pose(w, me, now, &a, &f);
        for (int k = 0; k < 3; k++) w->cam_target[k] = w->pose[mark].m[k][3];
    } else
        memcpy(w->cam_target, w->player.pos, sizeof w->cam_target);
    if (w->ride.on) {   /* 0x451a66: on a trajectory (+0xa78), her point +0xa80; on MG_05 plus "decal Y target" (the
                         * tweak 0x4cd8c8, -100; 0x41b850 registers it with the step 20) */
        memcpy(w->cam_target, w->ride.pt, sizeof w->cam_target);
        if (w->level_index == 10) w->cam_target[1] = (float)((double)w->cam_target[1] + -100.0);
    }
    return mark > 0 && w->pose;
}

/* the particles of kinds 0 and 1 after the placement (0x48a52c, 0x48ac30): the tool's first bit-1 marker
 * (0x4372c0(1, out, 0)), a its first point; shown this frame, the sparkle 0x48b5a0 at a. Kind 0 (tool 1): when its
 * timer ran out and a is more than 20 from the last drops with her on the ground (slot 41, +0x26c), or while she
 * waters, drops along the marker's way (b - a, normalized): 1 (life 0.8), or 3 spread by 0.6 (life 0.5) while she
 * waters. Kind 1 (tool 3): when its timer ran out and a is more than 20 from the last, a sparkle of its trail.
 * --anim-log: TOOLFX t k flags water timer step a made */
static void tool_fx(World *w, int k, const Obj *o, int r, int water, float now)
{
    ToolCtl *c = &w->tools.ctl[k];
    float a[3], b[3];
    if (!w->part || !obj_marker_mask_pts(w, o, now, 1, 0, a, b)) return;
    float d[3];
    if (k == 0) {
        for (int j = 0; j < 3; j++) d[j] = b[j] - a[j];
        float len = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
        if (len > 0) {
            float inv = 1.0f / len;
            for (int j = 0; j < 3; j++) d[j] = d[j] * inv;
        }
    }
    if (r & TOOL_SHOWN) part_flutter_spark(w->part, a);
    int made = 0;
    if (r & TOOL_FX) {
        float e[3];
        for (int j = 0; j < 3; j++) e[j] = c->fx_last[j] - a[j];
        float d2 = (e[2] * e[2] + e[1] * e[1]) + e[0] * e[0];
        if (k == 0 && ((d2 > 400.0f && w->player.on_ground) || water))   /* 0x4bd478 */
            made = part_drip(w->part, a, d, water ? 3 : 1, water ? 0.6f : 0.0f, water ? 0.5f : 0.8f);
        else if (k == 1 && d2 > 400.0f)
            made = part_wand_trail(w->part, a);
        if (made) memcpy(c->fx_last, a, sizeof c->fx_last);
    }
    if (w->animlog && (r & (TOOL_SHOWN | TOOL_FX)))
        fprintf(w->animlog, "TOOLFX %d %d %d %d %.9g %d %.9g %.9g %.9g %d\n", (int)frame_t(w, now), k, r, water,
                c->fx_t, c->fx_i, a[0], a[1], a[2], made);
}

/* kind 2's throw (0x489952..0x489efb, docs/TOOLS.md §2.2), before its placement: the seeds detached past 4.37 s;
 * a glint at the seeds' first bit-1 marker (0x4372c0(1, out, 0), as their last placement left them; (0, 0, 0) and
 * "pas de vecteur dans le sac de graine" without one), the ring about a and the two sparkles about b. --anim-log:
 * THROW t on back time glint-time spark-time flags a b made */
static void tool_throw_fx(World *w, int f, float now)
{
    const ToolThrow *h = &w->tools.thr;
    int32_t ex = w->tools.extra;
    int made = 0;
    if ((f & THR_HIDE) && ex >= 0) obj_detach(w, (uint32_t)ex);
    if (w->part && (f & THR_GLINT)) {
        float a[3] = { 0, 0, 0 }, b[3];
        if (ex < 0 || !obj_marker_mask_pts(w, &w->obj[ex], now, 1, 0, a, b)) {
            memset(a, 0, sizeof a);
            fprintf(stderr, "pas de vecteur dans le sac de graine\n");
        }
        made += part_seed_glint(w->part, a);
    }
    if (w->part && (f & THR_RING)) made += part_seed_ring(w->part, h->a);
    if (w->part && (f & THR_SPARK)) made += part_seed_spark(w->part, h->b, h->t);
    if (w->animlog)
        fprintf(w->animlog, "THROW %d %d %d %.9g %.9g %.9g %d %.9g %.9g %.9g %.9g %.9g %.9g %d\n", (int)frame_t(w, now),
                h->on, h->back, h->t, h->ta, h->tb, f, h->a[0], h->a[1], h->a[2], h->b[0], h->b[1], h->b[2], made);
}

/* the seeds (kind 3's object, +0xcb8+4) at her node 0x8000000 (0x48a00a): its world matrix, detached and attached */
static void tool_seeds_place(World *w, const InsModel *md, float now)
{
    int32_t ex = w->tools.extra;
    if (ex < 0 || (uint32_t)ex >= w->ins.nslots || w->obj[ex].model < 0 || !w->pose) return;
    int node = -1;
    for (uint32_t i = 0; i < md->nmesh && node < 0; i++)
        if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & 0x8000000))
            node = (int)md->mesh[i];
    if (node < 0) return;
    Obj *o = &w->obj[ex];
    const float (*m)[4] = w->pose[node].m;
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    for (int rr = 0; rr < 3; rr++) {
        for (int c = 0; c < 3; c++) o->rows[rr][c] = m[rr][c] * in->scale[c];
        o->rows[rr][3] = m[rr][3];
    }
    o->placed = 1;
    float p[3] = { m[0][3], m[1][3], m[2][3] };
    obj_detach(w, (uint32_t)ex);
    obj_attach_at(w, (uint32_t)ex, p);
    if (w->animlog) fprintf(w->animlog, "SEEDS %d %.9g %.9g %.9g\n", (int)frame_t(w, now), p[0], p[1], p[2]);
}

static void tool_tick_all(World *w, float dt, float now)
{
    if (w->player_slot < 0) return;
    Obj *me = &w->obj[w->player_slot];
    if (me->model < 0) return;
    const InsModel *md = &w->ins.model[me->model];
    int32_t anim = w->astate ? w->astate[me->model][me->inst].slot[0] : -1;
    int hand = -1, posed = 0;
    for (uint32_t i = 0; i < md->nmesh && hand < 0; i++)
        if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & 0x10000000))
            hand = (int)md->mesh[i];
    posed = player_cam_target(w, now, 0);
    int water = 0;   /* 0x483f50: she waters, +0xbb0 within [len - 2.3, len - 0.3] of clip 29's length */
    if (w->player.use_t > 0 && w->astate && me->ctl) {
        double len = anim_ctl_len(me->ctl, &w->astate[me->model][me->inst], md, 29, 0);
        float lo = (float)(len - 2.299999952316284), hi = (float)(len - 0.30000001192092896);   /* 0x4bee40, 0x4bc314 */
        water = !(w->player.use_t < lo) && !(hi < w->player.use_t);
    }
    if (w->animlog && w->tool_logx && w->astate) {   /* her clock after the frame's pose, the clock, her blender */
        const InsAnimState *st = &w->astate[me->model][me->inst];
        const AniBlend *b = st->blend;
        fprintf(w->animlog, "ANIMX %d %d %.9g %.9g %.9g %.9g %d %.9g %.9g %.9g %d\n", (int)frame_t(w, now),
                st->slot[0], st->speed, st->start, st->pos, now, b ? b->last : -1, b ? b->frac : 0.0f,
                b ? b->dur : 0.0f, b ? b->left : 0.0f, b ? (int)b->nlayer : -1);
    }
    if (w->animlog && w->tools.ctl[0].obj >= 0) {   /* the original's INFO line: tool index, +0xd4, layers */
        const AniBlend *b = w->astate ? w->astate[me->model][me->inst].blend : NULL;
        fprintf(w->animlog, "INFO %d tool %d anim %d layers %u feet %.3f %.3f %.3f\n", (int)frame_t(w, now),
                w->player.tool, anim, b ? b->nlayer : 0, w->player.pos[0], w->player.pos[1], w->player.pos[2]);
    }
    /* 0x48b450, the first of the controllers: tool 4's butterflies, with the game clock [0x50d174]+0x20; --anim-log:
     * FLUT t state fade last n and the first one's pos (while shown) */
    w->nflutq = flutter_frame(&w->flutter, w->part, w->player.tool, w->player.pos, dt, now, w->flutq);
    if (w->animlog && (w->nflutq || w->flutter.state))
        fprintf(w->animlog, "FLUT %d %d %.9g %.9g %d %.9g %.9g %.9g\n", (int)frame_t(w, now), w->flutter.state,
                w->flutter.fade, w->flutter.last, w->nflutq, w->flutter.b[0].pos[0], w->flutter.b[0].pos[1],
                w->flutter.b[0].pos[2]);
    /* her slot 4's order (0x451b41..0x451b62): +0xc7c (kind 1, 0x48aa70), +0xc98 (kind 0, 0x48a2f0), +0xcb8 (kind 2,
     * 0x489880); each placement puts its tool at its sector's head, so the order is the list's (Level_04: 50, 51, 44) */
    static const int ctl_order[TOOL_NCTL] = { 1, 0, 2 };
    for (int j = 0; j < TOOL_NCTL; j++) {
        const int k = ctl_order[j];
        int32_t slot = w->tools.ctl[k].obj;
        if (slot < 0 || (uint32_t)slot >= w->ins.nslots || w->obj[slot].model < 0) continue;
        Obj *o = &w->obj[slot];
        if (w->animlog && w->tool_logx) {   /* as the frame before left it: the original's slot 4 at its start */
            const float (*q)[4] = w->tools.ctl[k].at;
            fprintf(w->animlog, "TOOLX %d %d %d %d %.9g %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g "
                    "%.9g %.9g\n", (int)frame_t(w, now), k, slot, w->tools.ctl[k].on, o->clear, o->sector, q[0][3],
                    q[1][3], q[2][3], q[0][0], q[1][0], q[2][0], q[0][1], q[1][1], q[2][1], q[0][2], q[1][2], q[2][2],
                    dt);
        }
        int shown = w->player.tool == tool_pick(k) && tool_anim_holds(anim);
        int r = tool_step(&w->tools, k, &o->clear, shown, water, dt);
        if (r & TOOL_DETACH) obj_detach(w, (uint32_t)slot);
        int thr = 0;
        if (k == 2 && r) {   /* 0x489952: the throw runs before the placement */
            int on = w->tools.thr.on;
            thr = tool_throw(&w->tools, dt);
            if (on) tool_throw_fx(w, thr, now);
        }
        if ((r & TOOL_PLACE) && hand > 0 && w->pose) {
            if (!posed) {
                int a;
                float f;
                obj_pose(w, me, now, &a, &f);
                posed = 1;
            }
            const float (*m)[4] = w->pose[hand].m;
            memcpy(w->tools.ctl[k].at, m, sizeof w->tools.ctl[k].at);
            const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
            for (int rr = 0; rr < 3; rr++) {
                for (int c = 0; c < 3; c++) o->rows[rr][c] = m[rr][c] * in->scale[c];
                o->rows[rr][3] = m[rr][3];
            }
            o->placed = 1;
            float p[3] = { m[0][3], m[1][3], m[2][3] };
            obj_detach(w, (uint32_t)slot);
            obj_attach_at(w, (uint32_t)slot, p);
            if (k != 1 && o->tex.n) o->tex.e[0].mode = 7, o->tex.e[0].frame = 0;
            if (k < 2) tool_fx(w, k, o, r, water, now);
            if (thr & THR_SEEDS) tool_seeds_place(w, md, now);   /* 0x489ffd */
        }
        if (w->animlog) {   /* the position +0xc and the axis +0x34 (unscaled) */
            const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
            float ax[3];
            for (int rr = 0; rr < 3; rr++) ax[rr] = o->placed && in->scale[0] ? o->rows[rr][0] / in->scale[0] : 0.0f;
            fprintf(w->animlog, "TOOL %d %d %d %d %.4f %d %.3f %.3f %.3f %.4f %.4f %.4f\n", (int)frame_t(w, now), k,
                    slot, w->tools.ctl[k].on, o->clear, o->sector, o->placed ? o->rows[0][3] : 0.0f,
                    o->placed ? o->rows[1][3] : 0.0f, o->placed ? o->rows[2][3] : 0.0f, ax[0], ax[1], ax[2]);
        }
    }
}

/* 0x402990's last loop: the behaviour (+0x98) of each listed object (+8 bit 0x80, kind 1) ticks (slot 1); when its
 * slot 9 says so, as the soft press's 0x44f750 does, only within 800 of the player (App+0x9c: squared distance below
 * 640000, 0x4bb25c). The viewer has no game camera, so every attached soft press in range ticks, seen or not */
static void soft_tick_all(World *w, float dt)
{
    if (!w->obj) return;
    for (uint32_t i = 0; i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if (!o->soft || o->sector < 0) continue;
        if (w->stamp && (o->stamp != w->stamp || !o->drawn)) continue;   /* on the frame's list, past its cull */
        Mat34 b;
        obj_base(w, o, &b);
        if (w->player_slot >= 0) {
            double dx = (double)w->player.pos[0] - b.m[0][3], dy = (double)w->player.pos[1] - b.m[1][3],
                   dz = (double)w->player.pos[2] - b.m[2][3];
            if (!((dz * dz + dy * dy) + dx * dx < 640000.0f)) continue;
        }
        float fp[3], tp[3];
        const float *follow = NULL, *target = NULL;
        if (o->soft->follow >= 0 && w->obj[o->soft->follow].model >= 0) {
            obj_base(w, &w->obj[o->soft->follow], &b);
            for (int r = 0; r < 3; r++) fp[r] = b.m[r][3];
            follow = fp;
        }
        if (o->soft->target >= 0 && w->obj[o->soft->target].model >= 0) {
            obj_base(w, &w->obj[o->soft->target], &b);
            for (int r = 0; r < 3; r++) tp[r] = b.m[r][3];
            target = tp;
        }
        soft_tick(o->soft, dt, follow, target);
        if (!(o->tj_flags & TJ_ON)) o->tj_own = 0;   /* its +0xc is the body's again (obj_base) */
    }
}

static void obj_pose(World *w, const Obj *o, float now, int *anim, float *frame);

/* pt in the v-th volume of the object, whose nodes are posed into w->pose: behind every face in the node's frame. In
 * floats in the order of 0x437d1d and 0x438076 (the x87 at 24 bits), which decides a point on a face */
static int vol_holds(World *w, const Obj *o, uint32_t v, const float pt[3])
{
    const InsModel *md = &w->ins.model[o->model];
    const InsNode *n = &md->node[md->volnode[v] - 1];
    Mat34 inv;
    float sc[3], q[3];
    obj_scale(w, o, sc);
    mat34_inverse_scaled(&w->pose[md->volnode[v]], sc, &inv);
    for (int r = 0; r < 3; r++)
        q[r] = ((inv.m[r][2] * pt[2] + inv.m[r][1] * pt[1]) + inv.m[r][0] * pt[0]) + inv.m[r][3];
    uint32_t k = 0;
    while (k < n->nface &&
           !(((n->face[k][2] * q[2] + n->face[k][1] * q[1]) + n->face[k][0] * q[0]) + n->face[k][3] > 0))
        k++;
    return k == n->nface;
}

/* One owner's volumes about pt for an actor: the player's slot 20 (0x437fd0, or 0x464f40 for the pickup classes; perso:
 * the player's events, VOL lines) or an NPC's slot 19 (0x437df0, from 0x43ced0: the volume events 101 / 103 / 102
 * through 0x449840, NVOL lines). Each refreshes a stale pose first and takes the same test: pt in the frame of each
 * volume node (the inverse of its posed matrix, 0x4a9e60), behind every face (distance <= 0, stopping at the first it
 * is in front of) is inside. Inside and not listed in the VM's volume (0x449570): enter; inside and listed: in; outside
 * and listed: leave. Slot 19 refreshes through the owner's slot 3, which the pickup classes (types 20, 21, 23..26)
 * have as a stub (0x402ff0, ret 4): it then reads the matrices at the frame's pool + its +0x68 as they are, its own
 * only when something posed it in this frame, which before an NPC's step is the player's query (0x464f40, Obj.vstamp);
 * else another object's, or with +0x68 = -1 (never posed) the pool's first. The port takes those as outside */
static void obj_volume(World *w, EkoVM *vm, Obj *o, const float pt[3], uint32_t actor, int perso, float now)
{
    if (o->model < 0 || o->sector < 0) return;   /* +0x1c = -1 */
    const InsModel *md = &w->ins.model[o->model];
    const InsInstance *in = &md->inst[o->inst];
    if (!md->nvol || !in->vol) return;
    int stale = !perso && ((o->type >= 20 && o->type <= 26 && o->type != 22) && o->vstamp != w->vol_gen);
    if (!stale) {
        int anim;
        float frame;
        obj_pose(w, o, now, &anim, &frame);
    }
    for (uint32_t v = 0; v < md->nvol; v++) {
        const int inside = !stale && vol_holds(w, o, v, pt);
        int had = eko_vol_has_actor_f1(vm, in->vol[v], actor);
        if (perso) {
            if (inside && had) eko_vol_perso_in(vm, in->vol[v], actor);
            else if (inside) eko_vol_perso_enter(vm, in->vol[v], actor);
            else if (had) eko_vol_perso_leave(vm, in->vol[v], actor);
        } else {   /* 0x437f41: 0x449570, then 0x449840(0x65 / 0x67 / 0x66, its id, the volume, the actor's id, 0) */
            if (inside && had) eko_vol_in(vm, in->vol[v], actor);
            else if (inside) eko_vol_enter(vm, in->vol[v], actor);
            else if (had) eko_vol_leave(vm, in->vol[v], actor);
        }
        if (w->animlog && inside != had) {
            if (perso)
                fprintf(w->animlog, "VOL %d %s %u\n", (int)frame_t(w, now), inside ? "enter" : "leave", in->vol[v]);
            else
                fprintf(w->animlog, "NVOL %d %s %u %u\n", (int)frame_t(w, now), inside ? "enter" : "leave",
                        in->vol[v], actor);
        }
    }
}

/* The player's volumes (0x479700 from her update): the point 71 above her feet (+0x240) goes to 0x43cf50, which bumps
 * the stamp 0x4eb190 and asks slot 20 of each object the .gel cell under the point lists (0x414330, its .col refs
 * & 0xffff, no phase mask), then of the frame's dynamic list (0x4eb1d4, dyn_list): each once (+0x20), kind 1 */
static void player_volumes(World *w, EkoVM *vm, float now)
{
    if (!vm || !w->obj || !w->pose || !w->astate || w->player_slot < 0) return;
    float pt[3] = { w->player.pos[0], w->player.pos[1] + 71.0f, w->player.pos[2] };   /* 0x428e0000 */
    uint32_t gen = ++w->vol_gen;
    int32_t cell = gel_cell_at(&w->gel, pt);
    const GelCell *cl = cell >= 0 && (uint32_t)cell < w->gel.ncell ? &w->gel.cell[cell] : NULL;
    for (uint32_t k = 0; cl && k < cl->nref; k++) {
        uint32_t i = cl->ref[k] & 0xffff;
        if (i >= w->ins.nslots || w->obj[i].vstamp == gen) continue;
        w->obj[i].vstamp = gen;
        obj_clock(w, (int32_t)i, now);   /* slot 20 poses first: through slot 3, or the clock (0x464f40) */
        obj_volume(w, vm, &w->obj[i], pt, w->player_id, 1, now);
    }
    for (uint32_t k = 0; k < w->ndyn; k++) {
        Obj *o = &w->obj[w->dyn[k]];
        if (o->vstamp == gen) continue;
        o->vstamp = gen;
        obj_clock(w, w->dyn[k], now);
        obj_volume(w, vm, o, pt, w->player_id, 1, now);
    }
}

/* 0x43ced0(pt, -1, o) asks slot 19 of each kind-1 object the .gel cell under pt lists (0x414330, its .col refs &
 * 0xffff), with no stamp and no dynamic list, o's id as the actor. Its two callers: an NPC's step and her box's tick */
static void actor_volumes(World *w, const Obj *o, const float pt[3], float now)
{
    if (!w->vm || !w->obj || !w->pose || !w->astate) return;
    int32_t cell = gel_cell_at(&w->gel, pt);   /* 0x43cee6: 0x414330 */
    if (cell < 0 || (uint32_t)cell >= w->gel.ncell) return;
    const GelCell *cl = &w->gel.cell[cell];
    uint32_t id = w->ins.model[o->model].inst[o->inst].id;
    for (uint32_t k = 0; k < cl->nref; k++) {
        uint32_t i = cl->ref[k] & 0xffff;
        if (i >= w->ins.nslots) continue;
        const Obj *t = &w->obj[i];   /* slot 19 poses through slot 3 first, a stub for the pickups */
        if (!slot3_stub(t->type)) obj_clock(w, (int32_t)i, now);
        obj_volume(w, w->vm, &w->obj[i], pt, id, 0, now);
    }
}

/* 0x4625b7, in an NPC's step after the camera's test: with +0x2fc (sub-id 48 [1]) 0x43ced0 at its +0xc + (0, 71, 0).
 * MG_05's slot 431 runs ahead of her this way and its volumes start the obstacles' animations (docs/NPC.md §5,
 * MINIGAME.md §7) */
static void npc_volumes(World *w, Obj *o, float now)
{
    if (!o->npc->volumes) return;
    const float *p = o->npc->pos;
    const float pt[3] = { p[0], (float)((double)p[1] + 71.0f), p[2] };   /* 0x4bb270 */
    actor_volumes(w, o, pt, now);
}

/* Type 190 (handler 0x468ca0): the scripts' mocap. 445 [obj, name] loads StrawData\name into obj (0x468ac0, +0x16c);
 * 446 / 447 [obj, clip, inst, var] give inst that file (0x468c30 -> 0x435900) and play clip once (446) or looped (447)
 * at speed 1 from now (0x435d70), and var gets the pass's length in 1/100 s (0x435e30 x 100, truncated) */
static void mocap_msg(World *w, Script *sc, Obj *o, const EkoMsg *m)
{
    if (o->type != 190) return;
    if (m->id == 445) {
        const char *nm = eko_str(sc->vm, m->args[1]);
        if (nm) o->own_ani = ani_get(w, nm);
        return;
    }
    Obj *t = m->nargs >= 3 ? msg_obj(w, m->args[2]) : NULL;
    if (!t || t->model < 0 || o->own_ani < 0 || !w->astate) return;
    obj_set_ani(w, t, o->own_ani);
    InsAnimState *st = &w->astate[t->model][t->inst];
    const InsModel *md = &w->ins.model[t->model];
    int32_t a = 1000 + (int32_t)m->args[1], q = m->id == 447 ? a : -1;
    anim_play(st, md, vm_now(w, sc->vm->time), 1.0f, a, q, q, q);
    if (m->nargs >= 4) eko_set_var(sc->vm, m->args[3], (int32_t)((double)anim_pass_len(st, md, a) * 100.0));
    sc->anim_applied++;
}

/* ---- type 110's host (src/dialog.c): its cards are type-200 objects of the table ---- */
static int dial_card(void *user, int32_t slot, DialogCard *c)
{
    World *w = user;
    if (slot < 0 || (uint32_t)slot >= w->ins.nslots || !w->astate) return 0;
    Obj *o = &w->obj[slot];
    if (o->model < 0) return 0;
    c->st = &w->astate[o->model][o->inst];
    c->md = &w->ins.model[o->model];
    c->face = o->type == 200 ? o->face : NULL;   /* slot 8's word: kind 1 or 2, sub-kind 0x40 (0x45cd76) */
    return 1;
}

static void dial_detach(void *user, int32_t slot)
{
    World *w = user;
    if (slot >= 0 && (uint32_t)slot < w->ins.nslots) obj_detach(w, (uint32_t)slot);
}

static void dial_place(void *user, int32_t slot, const float rows[3][4], const float cell[3], float now)
{
    World *w = user;
    if (slot < 0 || (uint32_t)slot >= w->ins.nslots) return;
    Obj *o = &w->obj[slot];
    o->placed = 1;
    memcpy(o->rows, rows, sizeof o->rows);
    obj_detach(w, (uint32_t)slot);   /* 0x413ab0: out, then in again where +0xc is then: the camera */
    obj_attach_at(w, (uint32_t)slot, cell);
    if (o->model >= 0 && w->astate && w->pose) {   /* +0x64 = 0 and slot 3: posed now, the blender's slots filled */
        int a;
        float f;
        obj_pose(w, o, now, &a, &f);
    }
    /* slot 3 with -1 made its render blocks at +0x78 = 0 (drawn in this frame only), then +0x78 = 10: the render
     * loop's slot 3 skips it (0x434c67: above 0.98), so once no placer draws it, it is not drawn (obj_clear) */
    o->sgen = w->pose_gen;
    o->clear = 10.0f;
}

static void dial_log(void *user, const char *tag, int32_t card, int32_t a, float f)
{
    World *w = user;
    if (!w->animlog || !w->dial) return;
    if (!strcmp(tag, "DSTART"))
        fprintf(w->animlog, "DSTART %d %d %d %d %.4f\n", g_facetime, w->dial->self, card, a, f);
    else if (!strcmp(tag, "DQUEUE"))
        fprintf(w->animlog, "DQUEUE %d %d %d %d\n", g_facetime, w->dial->self, card, a);
    else if (!strcmp(tag, "DBLEND"))
        fprintf(w->animlog, "DBLEND %d %d %.4f\n", g_facetime, card, f);
    else
        fprintf(w->animlog, "%s %d %d %d\n", tag, g_facetime, w->dial->self, card);
}

/* DX t holder card state intro hold dt fov eye c0 c1 c2 pos ax0 ax1 ax2 sc: a placement once the card is posed
 * (0x45cb6d), the floats as raw words, as dialcmp's breakpoints read the original's holder +0x28c..+0x294,
 * [0x55a110], the camera 0x45c920 read and the card's +0xc, +0x34.. and +0x58.. */
static void dial_trace(void *user, const Dialog *d, const DialogCam *cam, const DialogPlace *pl, float dt)
{
    World *w = user;
    if (!w->animlog) return;
    fprintf(w->animlog, "DX %d %d %d %d %08x %08x %08x %08x", g_facetime, d->self, d->cur, d->state, f2u(d->intro),
            f2u(d->hold), f2u(dt), f2u(cam->fov));
    for (int k = 0; k < 3; k++) fprintf(w->animlog, " %08x", f2u(cam->eye[k]));
    for (int k = 0; k < 9; k++) fprintf(w->animlog, " %08x", f2u(cam->c[k / 3][k % 3]));
    for (int k = 0; k < 3; k++) fprintf(w->animlog, " %08x", f2u(pl->pos[k]));
    for (int k = 0; k < 9; k++) fprintf(w->animlog, " %08x", f2u(pl->ax[k / 3][k % 3]));
    for (int k = 0; k < 3; k++) fprintf(w->animlog, " %08x", f2u(pl->sc[k]));
    fputc('\n', w->animlog);
}

static DialogHost dial_host(World *w)
{
    DialogHost h = { w, dial_card, dial_detach, dial_place, dial_log, g_diallogx ? dial_trace : NULL };
    return h;
}

/* ---- type 210, the fade of her loss (0x45bbe0 .. 0x45c45c; docs/PLAYER_MOVE.md §14.1) ---- */

/* 0x45bd50(len): a fade that runs takes its three objects out of their sectors (0x413b10); then +0x17c = 1 and
 * +0x180 = +0x184 = len. --anim-log: LFADE t len */
static void lf_start(World *w, float len)
{
    if (w->lf.self < 0) return;
    if (w->lf.on)
        for (int k = 0; k < 3; k++)
            if (w->lf.obj[k] >= 0) obj_detach(w, (uint32_t)w->lf.obj[k]);
    w->lf.on = 1;
    w->lf.t = w->lf.len = len;
    if (w->animlog) fprintf(w->animlog, "LFADE %d %.3f\n", w->vm ? w->vm->time : 0, len);
}

/* the camera object 0x45c920 and 0x45bea0 read (DIALOG.md 2): camera 0's holder (+0xc r, u, f, +0x30, its fov
 * across) once the game camera runs, else World.cam, the free camera's (--cam, the window's without G, --vis-pos) */
static const DialogCam *cam_obj(const World *w, DialogCam *gc)
{
    if (!w->game_cam || w->pre_eye_fixed || !cam_live(&w->camera)) return &w->cam;
    const CamHolder *ch = cam_cur(&w->camera);
    gc->fov = ch->fov;
    memcpy(gc->eye, ch->eye, sizeof gc->eye);
    memcpy(gc->c[0], ch->r, sizeof gc->c[0]), memcpy(gc->c[1], ch->u, sizeof gc->c[1]);
    memcpy(gc->c[2], ch->f, sizeof gc->c[2]);
    return gc;
}

/* 0x45bea0, each frame of a fade: the three objects in front of camera 0's holder (lossfade_place), each re-celled at
 * the eye (0x413ab0), then +0x64 = +0x78 = 0, the pose (slot 3) and +0x78 = 10 as type 110's cards (dial_place). In
 * the fade's first half its first frame starts the particles 0x490d40 (each object's: way (0, 1, 0), object 1's
 * (0, -1, 0)), +0x18c set after object 2. --anim-log: LFCAM t +0x180 fov eye axes (the camera object it read), LFOBJ
 * t k slot u pos axes (scaled) */
static void lf_place(World *w, float now)
{
    DialogCam gc;
    const DialogCam *c = cam_obj(w, &gc);
    float half = w->lf.len * 0.5f;
    if (w->animlog) {
        fprintf(w->animlog, "LFCAM %d %.6f %.6f %.6f %.6f %.6f", w->vm ? w->vm->time : 0, w->lf.t, c->fov, c->eye[0],
                c->eye[1], c->eye[2]);
        for (int j = 0; j < 9; j++) fprintf(w->animlog, " %.6f", c->c[j / 3][j % 3]);
        fputc('\n', w->animlog);
    }
    for (int k = 0; k < 3; k++) {
        int32_t slot = w->lf.obj[k];
        LossFadeObj lo;
        float rows[3][4];
        lossfade_place(c, w->lf.t, w->lf.len, k, &lo);
        for (int r = 0; r < 3; r++) {   /* the world matrix: the axes times the scale */
            for (int j = 0; j < 3; j++) rows[r][j] = lo.ax[j][r] * lo.scale;
            rows[r][3] = lo.pos[r];
        }
        if (slot >= 0) dial_place(w, slot, rows, c->eye, now);
        if (w->animlog) {
            fprintf(w->animlog, "LFOBJ %d %d %d %.6f %.4f %.4f %.4f", w->vm ? w->vm->time : 0, k, slot,
                    w->lf.t / w->lf.len, rows[0][3], rows[1][3], rows[2][3]);
            for (int j = 0; j < 3; j++)
                fprintf(w->animlog, " %.6f %.6f %.6f", rows[0][j], rows[1][j], rows[2][j]);
            fputc('\n', w->animlog);
        }
        if (w->lf.t > half) {
            if (!w->lf.sparked && slot >= 0 && w->part) {
                const float way[3] = { 0, k == 1 ? -1.0f : 1.0f, 0 };
                part_lossfade(w->part, slot, way, half, 0.2f, half, 0.261799395f, 300.0f, 3);
            }
            if (k == 2) w->lf.sparked = 1;
        }
    }
}

/* 0x45bd10 from Game::Frame 0x40317c, after the dialogue's: +0x180 -= the game's dt (the frame before's, [0x55a110]);
 * at 0 or below the fade ends (+0x17c = +0x18c = 0; its objects stay where they are, undrawn: +0x78 = 10 from their
 * last placement, dial_place), else 0x45bea0 */
static void lf_tick(World *w, float dt, float now)
{
    if (!w->lf.on) return;
    w->lf.t = w->lf.t - dt;
    if (!(w->lf.t > 0)) {
        w->lf.on = w->lf.sparked = 0;
        if (w->animlog) fprintf(w->animlog, "LFEND %d\n", w->vm ? w->vm->time : 0);
        return;
    }
    lf_place(w, now);
}

/* ---- the voice controller's host (src/voice.c): the holder's speaker and the VM's variables ---- */
static void voice_face(void *user, int talk)
{
    World *w = user;
    if (!w->dial) return;   /* [0x558638] = 0: 0x4718e4 skips the reset (the original's other calls would fault) */
    DialogHost h = dial_host(w);
    dialog_face(w->dial, &h, talk, talk ? "VTALK" : "VRESET");
}

static int32_t voice_get_var(void *user, uint32_t var)
{
    World *w = user;
    var &= 0xffffff;
    return w->vm && var < w->vm->nvars ? w->vm->varval[var] : 0;
}

static void voice_set_var(void *user, uint32_t var, int32_t v)
{
    World *w = user;
    if (w->vm) eko_set_var(w->vm, var, v);
}

static void voice_log(void *user, const char *tag, int32_t a, float f)
{
    World *w = user;
    if (w->animlog) fprintf(w->animlog, "%s %d %d %d\n", tag, g_facetime, a, (int32_t)f);
}

static VoiceHost voice_host(World *w)
{
    VoiceHost h = { w, voice_face, voice_get_var, voice_set_var, voice_log };
    return h;
}

/* 0x45c920's camera for the log (tools/dialcmp.py), once a second as the original's breakpoint writes it */
static void dial_log_cam(World *w)
{
    static int32_t last = -1000;
    const Dialog *d = w->dial;
    if (!w->animlog || !d || d->state == 0 || d->cur < 0 || g_facetime - last < 100) return;
    last = g_facetime;
    DialogCam gc;
    const DialogCam *c = cam_obj(w, &gc);
    const Obj *o = &w->obj[d->cur];
    fprintf(w->animlog, "DCAM %d %.4f %.4f %.4f %.4f", g_facetime, c->fov, c->eye[0], c->eye[1], c->eye[2]);
    for (int r = 0; r < 3; r++) fprintf(w->animlog, " %.4f %.4f %.4f", c->c[r][0], c->c[r][1], c->c[r][2]);
    fprintf(w->animlog, "\nDCARD %d %d %.4f %.4f %.4f", g_facetime, d->cur, o->rows[0][3], o->rows[1][3], o->rows[2][3]);
    for (int k = 0; k < 3; k++) {   /* the rows +0x34, +0x40, +0x4c are the axes, without their scale */
        float n = sqrtf(o->rows[0][k] * o->rows[0][k] + o->rows[1][k] * o->rows[1][k] + o->rows[2][k] * o->rows[2][k]);
        for (int r = 0; r < 3; r++) fprintf(w->animlog, " %.4f", n > 0 ? o->rows[r][k] / n : 0);
    }
    for (int k = 0; k < 3; k++)
        fprintf(w->animlog, " %.4f", sqrtf(o->rows[0][k] * o->rows[0][k] + o->rows[1][k] * o->rows[1][k] +
                                           o->rows[2][k] * o->rows[2][k]));
    fputc('\n', w->animlog);
}

/* The messages the viewer acts on, in the order the game drains them:
 * - 1..5, 7, 8: PlayAnim (anim_msg);
 * - 30 [inst, on]: show (0x413a50) or hide (0x413b10) the object (0x43af26): Woody's message 6;
 * - 91, 92, 95 [inst, other]: the .vis group table, each object standing for its floor group (+0x18), ignored when
 *   either has none (0x43b3c3, 0x43b402, 0x43b441);
 * - 93 [inst, other]: +0x80 = other's floor group (0x43b480); 94 [inst, on]: +0x118 = on != 0 (0x43b4a9);
 * - 1200 [inst, type]: SetTypeInstance 0x404ea0 builds the class object and links it in afresh: detached, then
 *   attached at the head of its sector's list (0x4061c4, 0x40621d), except type 70, which starts hidden. The
 *   class itself is not modelled;
 * - 1180 [inst, mask]: the difficulty filter; 1111 [inst, a, other]: other is detached as inst's replacement;
 *   332, 333, 334 [player, obj] and 495 [player, kind, obj]: the player takes obj, which is detached;
 *   302 [types 100..102, 44, obj], 372 [type 110, i, obj], 426 [type 321, obj] and 473 [type 27, obj]: the owner keeps
 *   obj, detached;
 * - 445 [obj, name], 446 and 447 [obj, clip, inst, var]: type 190's mocap (mocap_msg);
 * - how an object is lit (+0x128, +0x134; FORMAT_VSH.md §4.4): 1191 / 1192 [obj] (0x44abc7, 0x44ac12) set its
 *   +0x128 bits 0x61 / 0x60, 60 [inst, bits] (0x43b634) ORs bits 1, 2, 0x20 and 0x40 of bits in, 65 [inst, r, g, b]
 *   (0x43b6b3) sets the colour; the classes that take an object over mark it as well (372: 0x20, 302: 0x60, the player's
 *   332: 0x61, 415 and 416 of type 320: 0x60, which also detach it, 0x45cfc0);
 * - its fade (the base handler 0x456a40): 320 [obj, n] fades it toward n % (100 = gone), 321 [obj, n] sets the speed
 *   to n % per second (clear_tick_all, obj_alpha). */
static float class_radius(uint32_t type);

/* whether the HUD's frame 0x458da0 runs: Game::Frame's call (0x402d10) needs App+0, which every page clears, and
 * App::StateMachine calls it itself on page 0 only (0x408069); so with no page or page 0, and not paused */
static int hud_runs(const World *w) { return !w->paused && w->menu.cur <= 0; }

/* what the HUD 0x458da0 reads: the level index, her outfit +0xba4 (-1 but for page 0x20's choice), the collectibles
 * taken [0x5593e0] (src/collect.c; on Garden the progress App+0xc0's +4), her tool, the tools she has and her gauge */
static HudIn hud_in(World *w)
{
    HudIn hi = { w->level_index, w->outfit, w->level_index == 14 ? w->menu.game.seeds : w->coll.count, 0, NULL, 1, NULL, 0, 0, 0, 0, 0, NULL };
    if (w->player_slot >= 0) {
        hi.tool = w->player.tool;
        hi.owned = w->player.owned;
        hi.be1 = w->player.be1;
        hi.gauge = &w->player.gauge;
    }
    hi.mg_time = w->mg_time;
    hi.game_clock = w->cam_now;
    hi.ride = w->ride.on && w->ride.drawn;
    hi.ride_dist = w->ride.dist, hi.ride_len = w->ride.length;
    hi.lbank = w->lbank.data ? &w->lbank : NULL;
    return hi;
}

/* ---- the gift boxes (type 27) and the gift's butterfly (type 111), docs/COLLECT.md §7 ---- */

/* 0x46dd50 on a gift box: its seeds are given from now (state 3, the first in 1 s) */
static void gift_give(Obj *b)
{
    b->gift.state = 3;
    b->gift.clock = 1.0f;
    b->gift.next = 0;
}

/* its matrix in the object's rows: the axes times the .ins scale, +0xc in column 3 */
static void gbf_rows(World *w, Obj *o)
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!o->placed) instance_rows(in, o->rows);
    o->placed = 1;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) o->rows[r][c] = w->gbf.ax[c][r] * in->scale[c];
        o->rows[r][3] = w->gbf.pos[r];
    }
}

/* 0x45ea70: where it flies, the eye (0x40c070(0)) and 150 up (0x4bbd8c) */
static void gbf_target(World *w, float t[3])
{
    t[0] = t[1] = t[2] = 0;
    wh_eye(w, t);
    t[1] = t[1] + 150.0f;
}

/* type 111's ctor 0x45e2f0 ([0x558698] = it, +0x18c = 0, the trail's clock 0x4914a0) and init 0x45e3d0 (the base
 * init, +8 |= 0x20, +0x128 |= 0x60 (class_start), App+0x48's file (MocapSbu, 0x435900), +0x16c = +0x184 = 0) */
static void gbf_make(World *w, Obj *o)
{
    memset(&w->gbf, 0, sizeof w->gbf);
    w->gbf.slot = (int32_t)(o - w->obj);
    o->moves = 1;
    const char *f = app_ani(w->level, 0x48);
    if (f) obj_set_ani(w, o, ani_get(w, f));
}

/* 0x45e7a0(at, box), from a gift box's tick: the butterfly is put at at (re-celled, 0x413ab0(0)), plays MocapSbu's
 * clip 1000 looped at speed 2 and faces away from its target; +0x170 and +0x174 start at 0 or 0.5 (rand() % 2 each).
 * A flight still on ("attention, prise de gift bonus ...") gives the last box its seeds at once (0x46dd50).
 * --anim-log: GBF t state pos */
static void gbf_call(World *w, const float at[3], int32_t box, float now)
{
    if (w->gbf.slot < 0) return;
    Obj *o = &w->obj[w->gbf.slot];
    if (o->model < 0) return;
    if (w->gbf.state != 0) {
        fprintf(stderr, "attention, prise de gift bonus alors que fx de git bonus d'avant pas finie\n");
        gift_give(&w->obj[w->gbf.box]);
    }
    memcpy(w->gbf.pos, at, sizeof w->gbf.pos);
    obj_detach(w, (uint32_t)w->gbf.slot);
    obj_attach_at(w, (uint32_t)w->gbf.slot, w->gbf.pos);
    if (w->astate)
        anim_play(&w->astate[o->model][o->inst], &w->ins.model[o->model], now, 2.0f, 1000, 1000, 1000, 1000);
    float t[3];
    gbf_target(w, t);
    gift_fly_start(&w->gbf, t, box);
    gbf_rows(w, o);
    if (w->animlog)
        fprintf(w->animlog, "GBF %d %d box=%d pos=%.3f,%.3f,%.3f wob=%.1f sway=%.1f\n", w->vm ? w->vm->time : 0,
                w->gbf.slot, box, at[0], at[1], at[2], w->gbf.wob, w->gbf.sway);
}

/* 0x45e450, Game::Frame 0x403115 (after the frame's list and before the walk), with the game's dt [0x55a110] (the
 * frame before's here). State 1: its trail (0x4914b0); the target (the eye, 150 up); half of the target's move since
 * the last frame, 400 a second toward it, a bob in y (sin(6.28 +0x170) dt 70, +0x170 at 0.7 a second) and a sway
 * along its +0x34 (sin(6.28 +0x174) dt 200, +0x174 at 0.5 a second); it faces away from the target less 0.4 sin
 * of the sway in y. Within 50 of the target (before the step) or after 2.5 s: detached, a friend (0x45cc60) says
 * her line of the six (0x471c80 with its two text ids), shown as her card for the line's length + 0.5 s
 * (0x471bc0 - 1, 0x45c6c0), and the box gives its seeds (0x46dd50). State 2 waits for the line's length + 1.5 s and
 * ends it (0x471e60). --anim-log: GBF t state pos dist time, GBFLINE t friend line len */
static void gbf_tick(World *w, float now)
{
    if (w->gbf.slot < 0 || !w->obj) return;
    float dt = w->vip_dt;
    int32_t tm = w->vm ? w->vm->time : 0;
    if (w->gbf.state == 2) {
        float c = w->gbf.sway - dt;
        w->gbf.sway = c;
        if (c <= 0.0f) {
            w->gbf.state = 0;
            VoiceHost vh = voice_host(w);
            voice_end(&w->voice, &vh);
            if (w->animlog) fprintf(w->animlog, "GBF %d %d end\n", tm, w->gbf.slot);
        }
        return;
    }
    if (w->gbf.state != 1) return;
    Obj *o = &w->obj[w->gbf.slot];
    float *p = w->gbf.pos;
    if (w->part) part_gift_trail(w->part, &w->gbf.trail, p, dt);
    float t[3];
    gbf_target(w, t);
    float dist = gift_fly_step(&w->gbf, t, dt);
    gbf_rows(w, o);
    if (w->animlog)
        fprintf(w->animlog, "GBF %d %d 1 pos=%.3f,%.3f,%.3f dist=%.3f time=%.4f\n", tm, w->gbf.slot, p[0], p[1], p[2],
                dist, w->gbf.time);
    if (dist < 50.0f || !(w->gbf.time < 2.5f)) {   /* 0x4bbdac, 0x4bd784 */
        w->gbf.state = 0;
        obj_detach(w, (uint32_t)w->gbf.slot);
        int32_t fi = gift_friend(w->outfit);
        static const uint32_t line[6] = { 0x2018a, 0x20190, 0x20193, 0x20196, 0x20199, 0x2018d };
        uint32_t id = line[fi];
        VoiceHost vh = voice_host(w);
        voice_start(&w->voice, &vh, id, id + 1, id + 2, -1);
        w->gbf.state = 2;
        float len = voice_len(&w->voice, &vh, id, -1);
        w->gbf.sway = len;
        if (w->dial) {
            DialogHost h = dial_host(w);
            dialog_start(w->dial, &h, fi, len - 1.0f, now);
        }
        if (w->animlog) {
            fprintf(w->animlog, "GBFLINE %d %d friend=%d line=0x%x len=%.4f\n", tm, w->gbf.slot, fi, id, len);
            fprintf(w->animlog, "GIFT %d %d state=3\n", tm, w->gbf.box);
        }
        gift_give(&w->obj[w->gbf.box]);
    }
}

/* ---- type 321, the splat bird (src/splatbird.c, docs/SPLATBIRD.md) ---- */

static Obj *sb_obj(World *w, int32_t slot) { return swarm_obj(w, slot); }
static void sb_cam(void *c, float eye[3], float f[3], float u[3])
{
    World *w = c;   /* [0x55a118] and 0x4864e0's copy of the view's columns: the holder's +0x30, +0x24, +0x18 */
    static const float e0[3] = { 0, 0, 0 }, f0[3] = { 0, 0, 1 }, u0[3] = { 0, 1, 0 };
    const CamHolder *ch = cam_live(&w->camera) ? cam_cur(&w->camera) : NULL;
    memcpy(eye, ch ? ch->eye : e0, 12), memcpy(f, ch ? ch->f : f0, 12), memcpy(u, ch ? ch->u : u0, 12);
}
static float sb_fade(void *c, int32_t slot) { Obj *o = sb_obj(c, slot); return o ? o->clear : 0; }
static void sb_set_fade(void *c, int32_t slot, float v)
{
    Obj *o = sb_obj(c, slot);
    if (o) o->clear = o->clear_to = v;   /* +0x78 written; the plain instances have no fade tick to move it */
}
static void sb_place(void *c, int32_t slot, const float pos[3], const float ax[3][3])
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o) return;
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!o->placed) instance_rows(in, o->rows);
    o->placed = 1;
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) o->rows[r][k] = ax[k][r] * in->scale[k];
        o->rows[r][3] = pos[r];
    }
    obj_detach(w, (uint32_t)slot);   /* 0x413ab0(0): out of its cell, into the one there */
    obj_attach(w, (uint32_t)slot);
}
static int sb_marker(void *c, int32_t slot, float p[3])
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    float q[3];
    return o && obj_marker_mask_pts(w, o, w->sb_now, 1, 0, p, q);
}
static void sb_detach(void *c, int32_t slot) { if (sb_obj(c, slot)) obj_detach(c, (uint32_t)slot); }
static void sb_fly(void *c, int32_t bird, int32_t load)
{
    World *w = c;
    Obj *a = sb_obj(w, bird), *b = sb_obj(w, load);
    if (a) {
        a->moves = 1;
        const char *f = app_ani(w->level, 0x44);   /* App+0x44: the bird's mocap (0x435900) */
        if (f) obj_set_ani(w, a, ani_get(w, f));
        if (w->astate)
            anim_play(&w->astate[a->model][a->inst], &w->ins.model[a->model], w->sb_now, 2.0f, 1000, 1000, 1000, 1000);
    }
    if (b) b->moves = 1;   /* and its +0xac = 0 */
}
static void sb_sound(void *c, int32_t id, int32_t slot, int stop)
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (stop) {
        snd_event_stop(id, o);
        return;
    }
    float p[3] = { 0, 0, 0 };
    if (o) obj_pos(o, p);
    snd_event(id, o, o ? p : NULL);
}
static void sb_splash(void *c, const float at[3])
{
    World *w = c;
    if (w->part) part_splash(w->part, at, 1.0f, 0);
    if (w->animlog)
        fprintf(w->animlog, "SBSPLASH %d at=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, at[0], at[1], at[2]);
}
static void sb_blots(void *c, int32_t n)
{
    World *w = c;
    int sw, sh;
    fx_screen(w, &sw, &sh);
    if (w->part) part_blots(w->part, n, sw, sh);
}
static void sb_wipe(void *c) { World *w = c; if (w->part) part_blots_wipe(w->part); }
static void sb_blots_end(void *c) { World *w = c; if (w->part) part_blots_end(w->part); }
static int sb_blots_on(void *c) { World *w = c; return w->part && w->part->blot.on; }
static void sb_card(void *c, int32_t i, float hold)
{
    World *w = c;
    if (!w->dial) return;   /* the original calls through [0x558638] as it is */
    DialogHost h = dial_host(w);
    dialog_start(w->dial, &h, i, hold, w->sb_now);
}
static void sb_card_out(void *c)
{
    World *w = c;
    if (!w->dial) return;
    DialogHost h = dial_host(w);
    dialog_outro(w->dial, &h, w->sb_now);
}
static void sb_card_stop(void *c)
{
    World *w = c;
    if (!w->dial) return;
    DialogHost h = dial_host(w);
    dialog_stop(w->dial, &h);
}
static void sb_voice(void *c, uint32_t l1, uint32_t l2, uint32_t l3)
{
    World *w = c;
    VoiceHost vh = voice_host(w);
    voice_start(&w->voice, &vh, l1, l2, l3, -1);
}
static void sb_voice_end(void *c)
{
    World *w = c;
    VoiceHost vh = voice_host(w);
    voice_end(&w->voice, &vh);
}
/* 0x471880: the voice controller's reset (state 0, the box's 0x471f40, +0xc = +0xd = 0) */
static void voice_reset_all(World *w)
{
    w->voice.state = 0, w->voice.starting = w->voice.playing = 0, w->voice.shown = 0;
    if (w->voice.box) textbox_init(w->voice.box);
}
static void sb_voice_reset(void *c) { voice_reset_all(c); }
static int sb_pressed(void *c) { return input_pressed(&((World *)c)->in, ACT_UP); }   /* 0x484210(2) */
static float sb_clock(void *c) { return ((World *)c)->sb_now; }

static SplatHost sbird_host(World *w)
{
    SplatHost h = { w, sb_cam, sb_fade, sb_set_fade, sb_place, sb_marker, sb_detach, sb_fly, sb_sound, sb_splash,
                    sb_blots, sb_wipe, sb_blots_end, sb_blots_on, sb_card, sb_card_out, sb_card_stop, sb_voice,
                    sb_voice_end, sb_voice_reset, sb_pressed, sb_clock };
    return h;
}

/* --anim-log SB t tag state=.. w=<the fields in the original's order, as hex words> a=<the bird> b=<its load>: the
 * fields +0x16c..+0x174, +0x184..+0x1c0, +0x1c8, +0x1cc, +0x1d8; an object as slot,+0xc,axes,+0x78 */
static void sbird_log(World *w, const char *tag)
{
    if (!w->animlog) return;
    const SplatBird *s = &w->sbird;
    union { float f; uint32_t u; } x;
#define SBW(v) (x.f = (v), x.u)
    fprintf(w->animlog, "SB %d %s state=%d seed=%u w=", w->vm ? w->vm->time : 0, tag, s->state, crt_rand_seed());
    for (int j = 0; j < 3; j++) fprintf(w->animlog, "%08x ", SBW(s->v16c[j]));
    for (int j = 0; j < 3; j++) fprintf(w->animlog, "%08x ", SBW(s->p0[j]));
    for (int j = 0; j < 3; j++) fprintf(w->animlog, "%08x ", SBW(s->mid[j]));
    for (int j = 0; j < 3; j++) fprintf(w->animlog, "%08x ", SBW(s->end[j]));
    fprintf(w->animlog, "%08x %08x %08x %08x %08x %08x %08x %08x %08x", SBW(s->t), (uint32_t)s->presses, SBW(s->press_at),
            SBW(s->lvl), SBW(s->vel), SBW(s->k1bc), SBW(s->blink), (uint32_t)s->ch_n, SBW(s->ch_t));
    const int32_t ob[2] = { s->bird, s->load };
    for (int k = 0; k < 2; k++) {
        const Obj *o = sb_obj(w, ob[k]);
        fprintf(w->animlog, " %c=", k ? 'b' : 'a');
        if (!o || !o->placed) {
            fprintf(w->animlog, "-");
            continue;
        }
        fprintf(w->animlog, "%d", ob[k]);
        for (int r = 0; r < 3; r++) fprintf(w->animlog, ",%08x", SBW(o->rows[r][3]));
        for (int k2 = 0; k2 < 3; k2++)
            for (int r = 0; r < 3; r++) fprintf(w->animlog, ",%08x", SBW(o->rows[r][k2]));
        fprintf(w->animlog, ",%08x", SBW(o->clear));
    }
    fprintf(w->animlog, "\n");
#undef SBW
}

/* 0x456fa0, Game::Frame 0x403133: after type 111 (and the holder's 0x45cc10), before the walk, with the game's dt
 * [0x55a110] (the frame before's here, as type 111's) */
static void sbird_frame(World *w, float now)
{
    if (w->sbird.slot < 0 || !w->obj) return;
    w->sb_now = now;
    int was = w->sbird.state;
    SplatHost h = sbird_host(w);
    if (w->sbird.state) sbird_log(w, "in");
    if (w->animlog && (w->sbird.state == 1 || w->sbird.state == 2)) {   /* SBCAM t eye f u: what the placement reads */
        float c[9];
        h.cam(h.ctx, c, c + 3, c + 6);
        fprintf(w->animlog, "SBCAM %d", w->vm ? w->vm->time : 0);
        for (int j = 0; j < 9; j++) {
            uint32_t u;
            memcpy(&u, &c[j], 4);
            fprintf(w->animlog, " %08x", u);
        }
        fprintf(w->animlog, "\n");
    }
    sbird_tick(&w->sbird, &h, w->vip_dt);
    if (was || w->sbird.state) sbird_log(w, "out");
}

/* ---- type 120, MG_04's game (src/dreamtank.c, docs/DREAMTANK.md) ---- */

static void tk_eye(void *c, float e[3]) { wh_eye(c, e); }
static void tk_her(void *c, float p[3]) { memcpy(p, ((World *)c)->player.pos, 12); }
static float tk_her_hold(void *c) { return ((World *)c)->player.land; }
static void tk_her_hold_set(void *c, float t)   /* 0x454b30 -> 0x4541d0(t, 1) */
{
    World *w = c;
    w->player.land = t;
    union { float f; uint32_t u; } x = { t };
    if (w->animlog) fprintf(w->animlog, "DTHB %d %08x\n", w->vm ? w->vm->time : 0, x.u);
}
static int tk_down(void *c, int code) { return input_active(&((World *)c)->in, code); }   /* her +0x3e4: table 0 */
static int tk_marker(void *c, int32_t slot, float p[3])
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    float q[3];
    return o && obj_marker_mask_pts(w, o, w->tk_now, 1, 0, p, q);
}
/* the axes +0x34.. of an object, as the class copies them */
static void tk_axes(World *w, const Obj *o, float ax[3][3])
{
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    float R[3][3];
    if (o->placed) {
        for (int k = 0; k < 3; k++)
            for (int r = 0; r < 3; r++) ax[k][r] = in->scale[k] != 0 ? o->rows[r][k] / in->scale[k] : 0;
        return;
    }
    instance_rot(in, R);
    for (int k = 0; k < 3; k++)
        for (int r = 0; r < 3; r++) ax[k][r] = R[r][k];
}
static void tk_place(void *c, int32_t slot, int32_t from)
{
    World *w = c;
    Obj *o = sb_obj(w, slot), *f = sb_obj(w, from);
    if (!o || !f || o->model < 0 || f->model < 0) return;
    float pos[3], ax[3][3];
    obj_at(w, f, pos);
    tk_axes(w, f, ax);
    sb_place(w, slot, pos, ax);   /* +0xc and the axes, re-celled (0x413ab0(0)) */
}
static void tk_detach(void *c, int32_t slot) { if (sb_obj(c, slot)) obj_detach(c, (uint32_t)slot); }
static void tk_attach_at(void *c, int32_t slot, const float p[3])
{
    World *w = c;
    if (!sb_obj(w, slot)) return;
    if (p) obj_attach_at(w, (uint32_t)slot, p);
    else obj_attach(w, (uint32_t)slot);
}
static void tk_set_pos(void *c, int32_t slot, const float p[3])
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o || o->model < 0) return;
    if (!o->placed) instance_rows(&w->ins.model[o->model].inst[o->inst], o->rows);
    o->placed = 1;
    for (int r = 0; r < 3; r++) o->rows[r][3] = p[r];
}
static void tk_pos(void *c, int32_t slot, float p[3])
{
    if (!wh_pos(c, slot, p)) p[0] = p[1] = p[2] = 0;
}
static void tk_play(void *c, int32_t slot, float speed, int32_t a, int32_t b, int32_t cc, int32_t d, int blend)
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o || o->model < 0 || !w->astate) return;
    InsAnimState *st = &w->astate[o->model][o->inst];
    anim_play(st, &w->ins.model[o->model], w->tk_now, speed, a, b, cc, d);
    if (blend && st->blend) ani_blend_start(st->blend, 0.3f, w->tk_now);   /* 0x442390(0.3) on +0x90 */
    if (w->animlog) {
        union { float f; uint32_t u; } x = { speed };
        fprintf(w->animlog, "DTAP %d %d %08x %d %d %d %d\n", w->vm ? w->vm->time : 0, slot, x.u, a, b, cc, d);
    }
}
static float tk_pass_len(void *c, int32_t slot, int32_t clip)
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o || o->model < 0 || !w->astate) return -1.0f;
    return anim_pass_len(&w->astate[o->model][o->inst], &w->ins.model[o->model], clip);
}
static void tk_lane(void *c, int32_t slot, uint32_t id, int32_t a, int32_t b, int32_t cc)
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o || o->model < 0) return;
    const uint32_t arg[4] = { (uint32_t)slot, (uint32_t)a, (uint32_t)b, (uint32_t)cc };
    if (id == 4 || id == 5) {   /* the base handler 0x43a7d0, at once */
        if (w->astate) anim_msg(&w->astate[o->model][o->inst], &w->ins.model[o->model], id, arg, 4, w->tk_now);
    } else tex_msg(&o->tex, id, arg, 4, w->tk_now);
}
static void tk_tank_make(void *c, int32_t slot)
{
    World *w = c;
    Obj *o = sb_obj(w, slot);
    if (!o || o->model < 0) return;
    if (w->astate) {
        const char *f = app_ani(w->level, 0x4c);   /* App+0x4c: Mocaptan (0x435900) */
        if (f) obj_set_ani(w, o, ani_get(w, f));
    }
    o->moves = 1;   /* +8 |= 0x20 */
    o->look |= 0x61;
    o->shadow_n = 1, o->shadow_a = 0, o->shadow_b = 1;
    if (w->astate) {   /* its blender (0x4348d0) */
        InsAnimState *st = &w->astate[o->model][o->inst];
        if (!st->blend) st->blend = ani_blend_new(w->ins.model[o->model].nnode);
    }
    obj_detach(w, (uint32_t)slot);
    tk_play(w, slot, 2.5f, 1000, 1000, 1000, 1000, 0);   /* 0x40200000 */
}
static void tk_sound(void *c, int32_t id)
{
    World *w = c;
    snd_event(id, NULL, NULL);
    if (w->animlog) fprintf(w->animlog, "DTSND %d %x\n", w->vm ? w->vm->time : 0, id);
}
static void tk_set_var(void *c, int32_t var, int32_t v)
{
    World *w = c;
    if (w->vm) eko_set_var(w->vm, (uint32_t)var, v);
}
static void tk_camera(void *c, float *eye, float *look, float fov)
{
    World *w = c;
    CamHost ch = cam_host(w);
    cam_look_ptr(&w->camera, look, 0);   /* 0x40cd40(0, look, 0) */
    cam_at_ptr(&w->camera, &ch, eye);    /* 0x40ca00(0, eye) */
    cam_set_fov(&w->camera, fov);        /* 0x40bf80(0, 85) */
}
static void tk_trail(void *c, float *clock, const float at[3])
{
    World *w = c;
    float e[3];
    wh_eye(w, e);
    if (w->part) part_tank_trail(w->part, clock, at, e, w->vip_dt);
}
static void tk_burst(void *c, const float at[3], int bad)
{
    World *w = c;
    if (w->part) part_tank_burst(w->part, at, bad);
}
static void tk_flash(void *c, SprMark *m, const float pos[3])
{
    World *w = c;
    SprHost h = spr_host(w);
    if (w->animlog) {   /* DTFL t at mark: 0x491e60's input */
        union { float f; uint32_t u; } x;
#define TKW(v) (x.f = (v), x.u)
        fprintf(w->animlog, "DTFL %d seed=%u at=%08x %08x %08x m=%08x %08x %08x %08x %08x %02x\n", w->vm ? w->vm->time : 0,
                crt_rand_seed(), TKW(pos[0]), TKW(pos[1]), TKW(pos[2]), (uint32_t)m->a, (uint32_t)m->b, TKW(m->clock),
                TKW(m->period), TKW(m->emit), m->flip);
#undef TKW
    }
    spr_mark_flash(m, &g_spr, &h, pos, w->town_y, w->vip_dt);
}
static void tk_log(void *c, const char *s)
{
    World *w = c;
    if (w->animlog) fprintf(w->animlog, "DTSAY %d %s\n", w->vm ? w->vm->time : 0, s);
}

/* --tank-seeds: the seed of the original's next TK line at this VM time (those before it skipped) */
static void tank_seed(World *w)
{
    if (!w->tk_seeds || !w->vm) return;
    char ln[256];
    for (;;) {
        long at = ftell(w->tk_seeds);
        if (!fgets(ln, sizeof ln, w->tk_seeds)) return;
        int32_t t;
        uint32_t sd;
        if (strncmp(ln, "TK ", 3) || sscanf(ln + 3, "%d", &t) != 1) continue;
        const char *p = strstr(ln, "seed=");
        if (!p || sscanf(p + 5, "%u", &sd) != 1) continue;
        if (t < w->vm->time) continue;
        if (t > w->vm->time) {
            fseek(w->tk_seeds, at, SEEK_SET);
            return;
        }
        crt_srand(sd);
        if (w->animlog) fprintf(w->animlog, "DTSEED %d %u\n", t, sd);
        return;
    }
}

static TankHost tank_host(World *w)
{
    TankHost h = { w, tk_eye, tk_her, tk_her_hold, tk_her_hold_set, tk_down, tk_marker, tk_place, tk_detach,
                   tk_attach_at, tk_set_pos, tk_pos, tk_play, tk_pass_len, tk_lane, tk_tank_make, tk_sound, tk_set_var,
                   tk_camera, tk_trail, tk_burst, tk_flash, tk_log };
    return h;
}

/* --anim-log DT t tag seed=S c=<+0xd04..+0xd54 as the original's words, its bytes as words> it=[obj:fx_t,mark(6),
 * life,good ...] tk=<the tank> tank=x,y,z */
static void dtank_log(World *w, const char *tag)
{
    if (!w->animlog) return;
    const DreamTank *g = &w->dtank;
    union { float f; uint32_t u; } x;
#define TKW(v) (x.f = (v), x.u)
    fprintf(w->animlog, "DT %d %s seed=%u c=%08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x "
            "%08x %08x n=%d it=[", w->vm ? w->vm->time : 0, tag, crt_rand_seed(), (uint32_t)g->lanes_on, TKW(g->p_good),
            (uint32_t)g->target, TKW(g->speed), TKW(g->period), (uint32_t)g->penalty, (uint32_t)g->score,
            TKW(g->clock), TKW(g->fade), TKW(g->pulse), (uint32_t)g->last_good, (uint32_t)g->state,
            (uint32_t)g->move, (uint32_t)g->free, (uint32_t)g->var, (uint32_t)g->ntank, g->n);
    for (int i = 0; i < g->n; i++) {
        const TankItem *it = &g->it[i];
        fprintf(w->animlog, "%s%d:%08x,%08x,%08x,%08x,%08x,%08x,%02x,%08x,%d", i ? " " : "", it->obj, TKW(it->fx_t),
                (uint32_t)it->mark.a, (uint32_t)it->mark.b, TKW(it->mark.clock), TKW(it->mark.period),
                TKW(it->mark.emit), it->mark.flip, TKW(it->life), it->good);
    }
    fprintf(w->animlog, "] tk=%d", g->tank);
    const Obj *t = sb_obj(w, g->tank);
    if (t && t->placed) fprintf(w->animlog, " tank=%08x,%08x,%08x", TKW(t->rows[0][3]), TKW(t->rows[1][3]), TKW(t->rows[2][3]));
    fprintf(w->animlog, "\n");
#undef TKW
}

/* 332 [player, obj] (0x4543e1): obj becomes one of her friends ("Too many friends !!!" past 5). It is posed (slot 3),
 * and its place is the first bit 1 << 1..6 that one of its mesh nodes' tags holds (0x435360(bit, m, 2)): +0xb8c +
 * (bit - 1) x 4 ("ADD_FRIEND : Votre amie n'a pas de grouptag" without one, counted all the same). It gets her mocap
 * set (0x435900(her +0x94)), +8 bit 0x20, +0x128 | 0x61, a shadow (+0x13c = 1, +0x140 = 0, +0x144 = 1), a blender
 * (0x4348d0) with her automatic blends (0x441e70: the story levels' table 0x4ccec8 but on MG_02, MG_01 / MG_06 and
 * MG_05), and kind 1 in its class word (0x454526): the render loop never draws it, only as her body (0x451ba0) */
static void friend_add(World *w, uint32_t slot)
{
    Obj *b = &w->obj[slot];
    if (w->nfriend >= 5) {
        fprintf(stderr, "Too many friends !!!\n");
        return;
    }
    w->nfriend++;
    b->look |= 0x61;
    b->shadow_n = 1, b->shadow_a = 0, b->shadow_b = 1;
    b->moves = 1;
    if (b->model < 0) return;
    const InsModel *md = &w->ins.model[b->model];
    int k = 0;
    for (int bit = 1; bit <= 6 && !k; bit++)
        for (uint32_t i = 0; i < md->nmesh && !k; i++)
            if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head2 & (1u << bit)))
                k = bit;
    if (!k) {
        fprintf(stderr, "ADD_FRIEND : Votre amie n'a pas de grouptag (fichier xml) pour la reconnaitre.\n");
        return;
    }
    w->friends[k - 1] = (int32_t)slot;
    const char *f = app_ani(w->level, 0x38);
    if (f) obj_set_ani(w, b, ani_get(w, f));
    if (w->astate) {
        InsAnimState *st = &w->astate[b->model][b->inst];
        if (!st->blend) st->blend = ani_blend_new(md->nnode);
        if (st->blend) {
            const AniAuto *t;
            uint32_t n;
            player_autos(w->level, &t, &n);
            ani_blend_autos(st->blend, t, n);
        }
    }
}

/* 0x451ba0's swap: every friend is detached (0x413b10); the one worn takes her clock's fields (+0xc0..+0xcc,
 * +0xd4..+0xfc, from the body she wore), and her controller (+0x7dc's +0x54), her face (+0xc58, 0x47c640: its tags
 * found again) and the frame's bodies (0x452ee0(0): 0x402d90 draws it, 0x402928 runs its clock) are that friend from
 * then on. Each update's end (0x451ce0) puts it at her place (+0xc, rows, +0x134) and re-cells it. The port draws her
 * slot with the friend's model and instance instead (Obj.model / inst; obj_base keeps her own scale, as the copied
 * rows do) and keeps the friend detached */
static void friend_wear(World *w)
{
    for (int k = 0; k < 6; k++)
        if (w->friends[k] >= 0) obj_detach(w, (uint32_t)w->friends[k]);
    if (w->player_slot < 0 || w->her_model < 0 || !w->astate) return;
    Obj *me = &w->obj[w->player_slot];
    int32_t to_model = w->her_model, to_inst = w->her_inst;   /* -1 (or a friend not filed): her own */
    if (w->outfit >= 0 && w->outfit < 6 && w->friends[w->outfit] >= 0 && w->obj[w->friends[w->outfit]].model >= 0)
        to_model = w->obj[w->friends[w->outfit]].model, to_inst = w->obj[w->friends[w->outfit]].inst;
    if (me->model < 0 || (to_model == me->model && to_inst == me->inst)) return;
    const InsAnimState *a = &w->astate[me->model][me->inst];   /* esi: the body she wore */
    InsAnimState *b = &w->astate[to_model][to_inst];
    if (to_model != w->her_model || to_inst != w->her_inst) {   /* 0x451bff: only a friend takes the fields */
        b->ended = a->ended, b->speed = a->speed, b->base_speed = a->base_speed, b->start = a->start;
        memcpy(b->slot, a->slot, sizeof b->slot);
        b->loops = a->loops, b->ev_frame = a->ev_frame, b->ev_anim = a->ev_anim, b->ev_pos = a->ev_pos;
        b->memo.ok = 0;
    }
    me->model = to_model, me->inst = to_inst;
    free(me->tex.e);
    memset(&me->tex, 0, sizeof me->tex);
    obj_tex(w, me);   /* its materials' frames, then the face on them */
    if (me->face) obj_face(w, me);
}

/* slot 6 0x46aca0 from the walk (the frame's listed objects), with the game's dt */
/* 0x451ce0, the end of her update, as far as the port needs it (the worn friend is drawn as her: friend_wear): her box
 * +0xc10 shows the packs of her outfit (+0x150: 0x20 her own, else 1 << 3, 2, 4, 1, 6 for the friends 0..4); with
 * [0x5595e0] set, 0x46be10(+0xba4) puts her outfit's tank in place of the current one */
static void dtank_her(World *w)
{
    static const uint8_t bit[5] = { 3, 2, 4, 1, 6 };
    if (w->sbox >= 0)
        w->obj[w->sbox].mask = w->outfit >= 0 && w->outfit < w->nfriend && w->outfit < 5 ? 1u << bit[w->outfit] : 0x20;
    if (w->dtank.slot < 0) return;
    TankHost h = tank_host(w);
    dtank_outfit(&w->dtank, &h, w->outfit);
}

static void dtank_frame(World *w, float now)
{
    if (w->dtank.slot < 0) return;
    w->tk_now = now;
    tank_seed(w);
    TankHost h = tank_host(w);
    dtank_log(w, "in");
    dtank_tick(&w->dtank, &h, w->vip_dt);
    dtank_log(w, "out");
    const TankHud *u = &w->dtank.hud;
    uint16_t s[16];
    float xy[4];
    if (w->animlog && u->on && hud_tank_layout(&w->font, &w->bank, u->left, u->size, s, xy)) {
        /* DTHUD t the sprite's colour, then the shadow's and the count's x y colour and the digits' codes */
        union { float f; uint32_t u; } x;
#define TKW(v) (x.f = (v), x.u)
        fprintf(w->animlog, "DTHUD %d %08x %08x %08x %08x %08x %08x %08x", w->vm ? w->vm->time : 0, u->alpha + 0x808080u,
                TKW(xy[0]), TKW(xy[1]), u->alpha + 0x330033u, TKW(xy[2]), TKW(xy[3]), u->alpha + u->col);
#undef TKW
        for (int k = 0; s[k]; k++) fprintf(w->animlog, " %04x", s[k]);
        fprintf(w->animlog, "\n");
    }
}

/* type 27's take, slot 34 0x46db80 (message 300), shut boxes only: clip 1 at speed 1.8 (0x435d70(this, 1.8, 1, -1,
 * -1, -1)), state 1 for one pass of it less 0.5 s (0x435e30), its sparkles (0x4916b0) and sound 0x12 (2D) */
static int gift_take(World *w, Obj *o, uint32_t slot, float now)
{
    if (o->gift.state != 0) return 0;
    float len = -1.0f;
    if (w->astate && o->model >= 0) {
        InsAnimState *st = &w->astate[o->model][o->inst];
        const InsModel *md = &w->ins.model[o->model];
        anim_play(st, md, now, 1.8f, 1, -1, -1, -1);   /* 0x3fe66666 */
        len = anim_pass_len(st, md, 1);
    }
    o->gift.state = 1;
    o->gift.clock = len - 0.5f;   /* 0x4bbd50 */
    if (w->part) part_gift_fx(w->part, (int32_t)slot);
    snd_event(0x12, NULL, NULL);
    if (w->animlog)
        fprintf(w->animlog, "GIFT %d %u open clock=%.9g seeds=%d\n", w->vm ? w->vm->time : 0, slot, o->gift.clock,
                o->gift.n);
    return 1;
}

static int seed_take(World *w, EkoVM *vm, Obj *o, uint32_t slot, int32_t tm, float now);
/* type 27's tick, slot 6 0x46dbe0 (the frame's listed objects), with the game's dt [0x55a110] (the frame before's
 * here). State 1: once its clock is out, state 2 and the butterfly called to 30 above it (0x45e7a0). State 3: each
 * 0.2 s (the first after 1 s) its next seed is taken (the seed's slot 34, without the burst: 473 set its +0x17c) and
 * flies to the HUD's count (0x494190(150, 350, 1000)); after the last, state 4. Then, but in state 4, the sphere tick
 * (+0x174, radius 40) and, on the frame it comes into view, the three sparkles 0x495bf0 at 30 above it; in state 4
 * +0x174 = +0x175 = 0. --anim-log: GIFT t slot state, TAKE for each seed */
static void gift_tick(World *w, Obj *o, uint32_t slot, int32_t tm)
{
    float dt = w->vip_dt, now = vm_now(w, tm);
    int32_t was_state = o->gift.state;
    float at[3];
    obj_at(w, o, at);
    float up[3] = { at[0], (float)(at[1] + 30.0f), at[2] };   /* 0x4bd470 */
    if (o->gift.state == 1) {
        o->gift.clock = o->gift.clock - dt;
        if (o->gift.clock <= 0.0f) {
            o->gift.state = 2;
            if (w->gbf.slot >= 0) gbf_call(w, up, (int32_t)slot, now);
            else fprintf(stderr, "Pas de ButterflyGift dans le niveau, veuillez en inserer 1 (et 1 seul)\n");
        }
    } else if (o->gift.state == 3) {
        o->gift.clock = o->gift.clock - dt;
        if (o->gift.clock <= 0.0f) {
            int32_t k = o->gift.next;
            if (k >= 0 && k < o->gift.n) {
                uint32_t s = (uint32_t)o->gift.seed[k];
                if (s < w->ins.nslots && w->obj[s].type == 20 && seed_take(w, w->vm, &w->obj[s], s, tm, now) &&
                    w->animlog)
                    fprintf(w->animlog, "TAKE %d %u 20 %d %.3f\n", tm, s, w->coll.count,
                            w->player_slot >= 0 ? w->player.gauge : 0.0f);
            }
            hud_dash_seed(&w->hud, 150.0f, 350.0f, 1000.0f, 70.0f, 150.0f, 0.0f);   /* 0x494190 */
            o->gift.clock = o->gift.clock + 0.2f;   /* 0x4bbde4 */
            if (++o->gift.next >= o->gift.n) o->gift.state = 4;
        }
    }
    if (o->gift.state != was_state && w->animlog)
        fprintf(w->animlog, "GIFT %d %u state=%d\n", tm, slot, o->gift.state);
    if (o->gift.state == 4) {
        if (o->seen && w->animlog) fprintf(w->animlog, "PSEEN %d %u 0\n", tm, slot);
        o->seen = 0;
        return;
    }
    uint8_t was = o->seen;
    o->seen = (uint8_t)sphere_seen(w, at, 40.0f);
    if (o->seen != was && w->animlog) fprintf(w->animlog, "PSEEN %d %u %d\n", tm, slot, o->seen);
    if (o->seen && !was && w->part) {
        if (w->animlog) fprintf(w->animlog, "PORB %d %u 2 seed=%u\n", tm, slot, crt_rand_seed());
        part_orbit(w->part, up, (int32_t)slot, 1);   /* 0x495bf0 */
    }
}

/* a seed's take, slot 34 0x465470 (from message 300, or a gift box's tick): listed and counted; slot 33 (0x466410)
 * clears +0x174 and detaches it; with +0x17c clear (all but a gift box's, which 473 sets; the dropped seeds' throw
 * clears it) the burst 0x4954f0(pos, 0x1000b) and her leave of its first volume at once (0x44cab0(0), 0x449b30), as
 * the detached object is no longer tested. 1 = taken */
static int seed_take(World *w, EkoVM *vm, Obj *o, uint32_t slot, int32_t tm, float now)
{
    if (!collect_take(&w->coll, (int32_t)slot, o->seed.left, now)) return 0;
    snd_event(0x20 + w->coll.seq, NULL, NULL);   /* 0x4654cc: 2D */
    reset_add(w, slot);   /* 0x4654dc */
    obj_detach(w, slot);
    if (o->seen && w->animlog) fprintf(w->animlog, "PSEEN %d %u 0\n", tm, slot);
    o->seen = 0;   /* slot 33 0x466410 */
    if (o->in_gift) return 1;
    if (o->model >= 0 && w->part) {   /* 0x465501: the burst 0x4954f0(pos, 0x1000b) */
        float at[3];
        for (int r = 0; r < 3; r++)
            at[r] = o->placed ? o->rows[r][3] : w->ins.model[o->model].inst[o->inst].pos[r];
        if (w->animlog)
            fprintf(w->animlog, "PBURST %d %u 11 %.3f %.3f %.3f seed=%u\n", tm, slot, at[0], at[1], at[2],
                    crt_rand_seed());
        part_pickburst(w->part, at, 11, 1);
    }
    if (o->model >= 0) {
        const InsModel *md = &w->ins.model[o->model];
        const InsInstance *in = &md->inst[o->inst];
        if (md->nvol && in->vol && w->player_slot >= 0 && vm) {
            if (w->animlog && eko_vol_has_actor_f1(vm, in->vol[0], w->player_id))
                fprintf(w->animlog, "VOL %d leave %u\n", tm, in->vol[0]);
            eko_vol_perso_leave(vm, in->vol[0], w->player_id);
        }
    }
    return 1;
}

/* Message 300 [obj] (0x465210 -> slot 34) to what she picks up (src/collect.c, docs/COLLECT.md):
 * - a seed (type 20, 0x465470): listed and counted; slot 33 (0x466410) clears +0x174 and detaches it; with +0x17c
 *   clear (always, but for the dropped seeds' flight) she leaves its first volume at once (0x44cab0(0), 0x449b30), as
 *   the detached object is no longer tested;
 * - an energy pickup (types 21, 23, 0x466070): her gauge goes up, the object hides (+0x78 = 1) for 4 s;
 * - a gift box (type 27, 0x46db80): it opens (gift_take).
 * --anim-log: TAKE time slot type count gauge */
static void pickup(World *w, Script *sc, Obj *o, uint32_t slot)
{
    float now = vm_now(w, sc->vm->time);
    int taken = 0;
    if (o->type == 20) {
        taken = seed_take(w, sc->vm, o, slot, sc->vm->time, now);
    } else if (o->type == 22) {   /* slot 34 0x464d20: on the current list only; the take's clock 0.75 s */
        int k = 0;
        while (k < w->nkey && w->key[k] != (int32_t)slot) k++;
        if (k == w->nkey) fprintf(stderr, "Bonus collector got but not in current list!!!\n");
        else if (!(o->pick_clock > 0)) {
            snd_event(4, NULL, NULL);   /* 0x464d6c: 2D */
            o->pick_clock = 0.75f;      /* 0x3f400000 */
            reset_add(w, slot);
            taken = 1;
        }
    } else if (o->type == 27) {
        taken = gift_take(w, o, slot, now);
    } else if (o->type == 21 || o->type == 23) {
        float none = 0, *gauge = w->player_slot >= 0 ? &w->player.gauge : &none;
        if ((taken = energy_take(&o->pick_clock, gauge))) {
            if (o->model >= 0 && w->part) {   /* 0x46608f: the burst 0x495cd0(pos) = 0x4954f0(pos, 0x10051), first */
                const float *at = w->ins.model[o->model].inst[o->inst].pos;
                if (w->animlog)
                    fprintf(w->animlog, "PBURST %d %u 81 %.3f %.3f %.3f seed=%u\n", sc->vm->time, slot, at[0], at[1],
                            at[2], crt_rand_seed());
                part_pickburst(w->part, at, 0x51, 2);
            }
            snd_event(5, NULL, NULL);   /* 0x4660a1 */
            o->clear = o->clear_to = 1.0f;   /* +0x78 = 1; +0x174 = 0 */
            if (o->seen && w->animlog) fprintf(w->animlog, "PSEEN %d %u 0\n", sc->vm->time, slot);
            o->seen = 0;
        }
    } else if (o->type >= 24 && o->type <= 26) {
        /* the power-ups' slot 34 (0x46df80, 0x46e170, 0x46e380), while the respawn clock +0x178 is not above 0: the
         * take's FX (0x49b370, 0x49b000, 0x49b200: list T, part_power_fx), sound 6, her field = +0x17c through 0x454e40
         * (24: +0xd24), 0x454e60 (25: +0xd2c) or 0x454e80 (26: +0xd28), each of which asks the music director for
         * mode 2 (Bonus); then +0x178 = 4, +0x78 = 1 (hidden), +0x174 = 0 */
        if (!(o->pick_clock > 0) && w->player_slot >= 0) {
            if (w->part) part_power_fx(w->part, (int)o->type, o->pow_len);
            snd_event(6, NULL, NULL);
            snd_director(2);
            Player *p = &w->player;
            if (o->type == 24) p->boost = o->pow_len;
            else if (o->type == 25) p->shield = o->pow_len;
            else p->bounce = o->pow_len;
            o->pick_clock = 4.0f;   /* 0x40800000 */
            o->clear = o->clear_to = 1.0f;
            if (o->seen && w->animlog) fprintf(w->animlog, "PSEEN %d %u 0\n", sc->vm->time, slot);
            o->seen = 0;
            taken = 1;
            if (w->animlog)
                fprintf(w->animlog, "POWER %d %u type=%u len=%.4f\n", sc->vm->time, slot, o->type, o->pow_len);
        }
    }
    if (taken && w->animlog)
        fprintf(w->animlog, "TAKE %d %u %u %d %.3f\n", sc->vm->time, slot, o->type, w->coll.count,
                w->player_slot >= 0 ? w->player.gauge : 0.0f);
}

/* 0x4079f0, the level's end (message 1076, the cheat 0x404120): src/menu.c's, with the seeds taken [0x5593e0]; a
 * page it opens runs with App+0 = 0 (0x401d60(0)) */
static void level_end(World *w)
{
    if (!w->have_text) return;
    w->menu.taken = w->coll.count;
    MenuReq r = menu_level_end(&w->menu, w->req.pending, w->mg_time);
    say(L"the end of %ls (0x4079f0): ", k_level_name[w->level_index < 0 || w->level_index > 17 ? 15 : w->level_index]);
    if (r.kind == MENU_REQ_LEVEL) {
        request_level(w, r.fade, r.level, r.mode, r.page);
        say(L"RequestLevel(%g, %d, %d, 0x%02x): %ls\n", r.fade, r.level, r.mode, r.page,
            k_level_name[r.level < 0 || r.level > 17 ? 15 : r.level]);
    } else if (r.kind == MENU_REQ_MENU) {
        w->paused = 1;
        say(L"page 0x%02x, %d seeds (the progress: level %d, %d seeds, difficulty %d)\n", w->menu.cur, w->menu.taken,
            w->menu.game.level, w->menu.game.seeds, w->menu.game.difficulty);
    } else
        say(L"nothing (a level change is pending)\n");
}

static const World *g_sndw;   /* for the log's object slots */
static int32_t snd_obj_slot(const void *obj)
{
    const Obj *o = obj;
    if (!g_sndw || !g_sndw->obj || o < g_sndw->obj || o >= g_sndw->obj + g_sndw->ins.nslots) return -1;
    return (int32_t)(o - g_sndw->obj);
}

/* 1717: the instance's +0xc. Its base's translation: the rows only once something placed it, else its .ins place.
 * Level_01's eight river loops (level sample 6, at plain instances 1813..1820) all read (0, 0, 0) from the rows
 * before, so they played in phase from one point, eight times as loud as one */
static const float *snd_inst_pos(void *user, uint32_t arg)
{
    static float p[3];
    const World *w = user;
    const Obj *o = msg_obj(user, arg);
    if (!o || (!o->placed && !o->soft && o->model < 0)) return NULL;
    obj_at(w, o, p);
    return p;
}

/* The camera's host (src/camera.h): an instance argument's slot 16 vector, the player's +0x2d0 (0x454bd0), any other
 * object's +0xc (0x40dd20) as its matrix has it now */
static int cam_ref(void *ctx, CamRef *r)
{
    World *w = ctx;
    if (!w->obj || r->slot < 0 || (uint32_t)r->slot >= w->ins.nslots) return 0;
    if (r->slot == w->player_slot) {
        r->p = w->cam_target;
        return 1;
    }
    const Obj *o = &w->obj[r->slot];
    if (o->model < 0) {   /* one of the .ins's CAMERA points (FORMAT_INS.md §5): its +0xc */
        for (uint32_t i = 0; i < w->ins.ncamera; i++)
            if ((w->ins.camera[i].id & 0xffffff) == (uint32_t)r->slot) {
                memcpy(r->v, w->ins.camera[i].pos, sizeof r->v);
                r->p = r->v;
                return 1;
            }
        return 0;
    }
    Mat34 b;
    obj_base(w, o, &b);
    r->v[0] = b.m[0][3], r->v[1] = b.m[1][3], r->v[2] = b.m[2][3];
    r->p = r->v;
    return 1;
}

static int cam_axis(void *ctx, int32_t slot, float out[3])   /* the object's +0x40 axis, unscaled */
{
    World *w = ctx;
    if (!w->obj || slot < 0 || (uint32_t)slot >= w->ins.nslots || w->obj[slot].model < 0) return 0;
    Mat34 b;
    obj_base(w, &w->obj[slot], &b);
    float l = sqrtf(b.m[0][1] * b.m[0][1] + b.m[1][1] * b.m[1][1] + b.m[2][1] * b.m[2][1]);
    if (!(l > 0)) return 0;
    for (int k = 0; k < 3; k++) out[k] = b.m[k][1] / l;
    return 1;
}

/* holder C (0x40f7c0): the object posed now, its first mesh node with the flag 0x800 (N+4, head0) */
static int cam_node(void *ctx, int32_t slot, float m[3][4])
{
    World *w = ctx;
    if (!w->obj || slot < 0 || (uint32_t)slot >= w->ins.nslots || w->obj[slot].model < 0 || !w->pose) return 0;
    const Obj *o = &w->obj[slot];
    const InsModel *md = &w->ins.model[o->model];
    int node = -1;
    for (uint32_t i = 0; i < md->nmesh && node < 0; i++)
        if (md->mesh[i] >= 1 && md->mesh[i] <= md->nnode && (md->node[md->mesh[i] - 1].head0 & 0x800))
            node = (int)md->mesh[i];
    if (node < 0) return 0;
    int a;
    float f;
    obj_pose(w, o, w->cam_now, &a, &f);
    memcpy(m, w->pose[node].m, sizeof w->pose[node].m);
    return 1;
}

/* kind 6's ray (0x416410(a, b, -1)) */
static int cam_ray(void *ctx, const float a[3], const float b[3], float *frac, float n[3])
{
    World *w = ctx;
    GelRay r;
    ray_test(w, a, b, w->cam_now, &r);
    *frac = r.frac;
    memcpy(n, r.plane, 3 * sizeof *n);
    return r.type;
}

/* an instance's trajectory (+0x8c): 522, 523 and 530's path; "L'instance CameraPath n'a pas de polyline" without */
static int cam_path(void *ctx, uint32_t inst, CamPath *out)
{
    World *w = ctx;
    if (!w->obj || inst >= w->ins.nslots || w->obj[inst].model < 0) return 0;
    const Obj *o = &w->obj[inst];
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    if (!in->traj || !in->ntraj) return 0;
    out->pt = (const float (*)[3])in->traj;
    out->n = (int32_t)in->ntraj;
    return 1;
}

static CamHost cam_host(World *w)
{
    CamHost h = { w, cam_ref, cam_axis, cam_node, cam_ray, cam_path };
    return h;
}

/* the objects' vectors the camera reads, as they are this frame (the player's +0x2d0 is her own) */
static void cam_refresh(World *w, Camera *c)
{
    CamHost h = cam_host(w);
    for (int k = 0; k < 3; k++) {
        CamRef *r[6] = { &c->h[k].m.pos, &c->h[k].m.target, &c->h[k].look, &c->h[k].m.circ.ref,
                         &c->h[k].m.slide.ref, &c->h[k].m.rail.ref };
        for (int i = 0; i < 6; i++)
            if (r[i]->slot >= 0 && r[i]->slot != w->player_slot) cam_ref(h.ctx, r[i]);
    }
}

static void vip_start(World *w, EkoVM *vm, const EkoMsg *m);

/* The messages the port handles, by the class word type (1200's) of the object they go to; t0 = -1: whatever it is.
 * script_drain and script_now do the work; this only says, once per message and class, what reaches neither: a dropped
 * message was behind the rides that never ran out of time (348) and the Garden's exit that did nothing (1078).
 * tools/msgaudit.py reads the two tables and sets the 16 levels' scripts against them. docs/VM.md §6.1 */
typedef struct { uint16_t lo, hi; int16_t t0, t1; } MsgTaker;
static const MsgTaker k_msg_sent[] = {
    { 1, 5, -1, -1 }, { 7, 8, -1, -1 }, { 10, 12, -1, -1 }, { 17, 17, -1, -1 }, { 21, 21, -1, -1 }, { 23, 25, -1, -1 },
    { 30, 30, -1, -1 }, { 60, 60, -1, -1 }, { 65, 65, -1, -1 }, { 90, 95, -1, -1 }, { 115, 115, -1, -1 },
    { 122, 123, -1, -1 }, { 300, 300, 20, 27 }, { 302, 302, 100, 102 }, { 304, 304, 50, 50 }, { 305, 305, 24, 26 },
    { 310, 311, 1, 1 }, { 315, 315, 5, 5 }, { 316, 316, 1, 1 }, { 320, 321, -1, -1 }, { 325, 325, 1, 1 },
    { 330, 330, 1, 1 }, { 330, 330, 350, 350 }, { 331, 339, 1, 1 }, { 340, 340, 11, 11 }, { 345, 345, 11, 11 },
    { 349, 349, 1, 1 }, { 351, 355, 340, 340 }, { 360, 360, 60, 60 }, { 365, 365, 150, 150 }, { 368, 368, 1, 1 },
    { 370, 371, 71, 71 }, { 372, 376, 110, 110 }, { 380, 387, 120, 120 }, { 395, 397, 330, 330 }, { 400, 401, 130, 130 },
    { 405, 406, 310, 310 }, { 410, 410, 1, 1 }, { 415, 419, 320, 320 }, { 420, 421, 160, 160 }, { 425, 426, 321, 321 },
    { 430, 432, 170, 170 }, { 436, 436, 102, 102 }, { 445, 447, 190, 190 }, { 450, 452, -1, -1 }, { 455, 457, 210, 210 },
    { 460, 460, 220, 220 }, { 465, 466, 240, 240 }, { 470, 470, 280, 280 }, { 473, 473, 27, 27 }, { 475, 477, 300, 300 },
    { 480, 481, 22, 22 }, { 483, 483, 303, 303 }, { 485, 488, 301, 301 }, { 490, 491, 302, 302 }, { 493, 493, 325, 325 },
    { 495, 495, 1, 1 }, { 500, 564, -1, -1 },
    { 1010, 1010, -1, -1 },   /* 0x44b028: the scripts' debug print, through the empty 0x42de10: nothing to do */
    { 1020, 1020, -1, -1 }, { 1030, 1030, -1, -1 }, { 1057, 1058, -1, -1 }, { 1061, 1063, -1, -1 }, { 1075, 1076, -1, -1 },
    { 1078, 1078, -1, -1 }, { 1080, 1085, -1, -1 }, { 1100, 1100, -1, -1 }, { 1105, 1105, -1, -1 }, { 1110, 1111, -1, -1 },
    { 1120, 1122, -1, -1 }, { 1130, 1130, -1, -1 }, { 1140, 1140, -1, -1 }, { 1150, 1151, -1, -1 }, { 1172, 1173, -1, -1 },
    { 1180, 1181, -1, -1 }, { 1190, 1192, -1, -1 }, { 1195, 1197, -1, -1 }, { 1200, 1202, -1, -1 }, { 1510, 1512, -1, -1 },
    { 1700, 1700, -1, -1 }, { 1702, 1756, -1, -1 },
};
static const MsgTaker k_msg_now[] = {
    { 9, 9, -1, -1 }, { 30, 30, -1, -1 }, { 110, 110, -1, -1 }, { 348, 348, 1, 1 }, { 482, 482, 22, 22 },
    { 1064, 1064, -1, -1 }, { 1082, 1082, -1, -1 }, { 1100, 1100, -1, -1 }, { 1175, 1175, -1, -1 }, { 1181, 1181, -1, -1 },
    { 1701, 1701, -1, -1 },
};

static void msg_check(World *w, const EkoMsg *m, int t, int now)
{
    const MsgTaker *k = now ? k_msg_now : k_msg_sent;
    const int n = (int)(now ? sizeof k_msg_now : sizeof k_msg_sent) / (int)sizeof *k;
    const Obj *o = m->id < 500 && m->nargs >= 1 ? msg_obj(w, m->args[0]) : NULL;
    const int32_t type = o ? (int32_t)o->type : -1;   /* -1: no class, or no object */
    int known = 0;
    for (int i = 0; i < n; i++)
        if (m->id >= k[i].lo && m->id <= k[i].hi) {
            if (k[i].t0 < 0 || (type >= k[i].t0 && type <= k[i].t1)) return;
            known = 1;
        }
    for (int i = 0; i < w->ndropped; i++)
        if (w->dropped[i].id == m->id && w->dropped[i].type == type && w->dropped[i].now == now) return;
    if (w->ndropped >= (int)(sizeof w->dropped / sizeof w->dropped[0])) return;
    w->dropped[w->ndropped].id = m->id, w->dropped[w->ndropped].type = type, w->dropped[w->ndropped++].now = now;
    say(L"dropped message %u%ls at %.2f s of %ls: ", m->id, now ? L" (SENDNOW)" : L"", t * 0.01,
        k_level_name[w->level_index < 0 || w->level_index > 17 ? 15 : w->level_index]);
    if (known) say(L"not for class %d;", type);
    else say(L"not ported;");
    for (uint32_t i = 0; i < m->nargs; i++) say(L" 0x%x", m->args[i]);
    say(L"\n");
}

/* 1080..1085 [n] (0x44ae33 .. 0x44ae9b): App's screen fades, to and from black or white, and the full screens of
 * 1082 / 1085, for this frame */
static void screen_msg(World *w, const EkoMsg *m)
{
    uint32_t colour = m->id >= 1083 ? 0xffffffu : 0;
    int k = (int)(m->id - 1080) % 3;
    float len = m->nargs >= 1 ? eko_arg_k(m->args[0], 0.01f) : 0;
    if (k == 0 && m->nargs >= 1) menu_fade_in(&w->menu, len, colour);          /* 0x401e20 */
    else if (k == 1 && m->nargs >= 1) menu_fade_out(&w->menu, len, colour);    /* 0x401e70 */
    else if (k == 2 && w->nscreen < 8) w->screen[w->nscreen++] = colour;       /* 0x401ec0, 0x401ed0 */
}

/* 30 [inst, on] (the base handler 0x43a7d0, 0x43af26): attached or detached */
static void show_msg(World *w, const EkoMsg *m)
{
    Obj *o = m->nargs >= 2 ? msg_obj(w, m->args[0]) : NULL;
    if (!o) return;
    if (m->args[1]) obj_attach(w, m->args[0] & 0xffffff);
    else obj_detach(w, m->args[0] & 0xffffff);
    if (o->npc) {   /* 0x4628be: 0x463910 shows it (fade snapped to 0), 0x4638f0 hides it (snapped to 1) */
        o->clear = o->clear_to = m->args[1] == 1 ? 0.0f : 1.0f;
        o->gone = m->args[1] != 1;
        o->npc->hidden = m->args[1] != 1;   /* +0x2e3 */
    }
}

static void script_drain(World *w, Script *sc)
{
    EkoVM *vm = sc->vm;
    int nd = sc->ndefer;
    sc->ndefer = 0;
    for (int i = 0; i < nd; i++)
        if (script_anim(w, sc, &sc->defer[i]) && sc->ndefer < MAX_DEFER) sc->defer[sc->ndefer++] = sc->defer[i];
    for (int i = 0; i < eko_msg_count(vm); i++) {
        const EkoMsg *m = eko_msg_get(vm, i);
        msg_check(w, m, vm->time, 0);
        if (m->id >= 1080 && m->id <= 1085 && w->in_game) {
            screen_msg(w, m);
            continue;
        }
        if (m->nargs < 1) continue;
        if (m->id >= 500 && m->id <= 564) {   /* the cameras (0x40d260, src/camera.c) */
            CamHost ch = cam_host(w);
            cam_msg(&w->camera, &ch, m->id, m->args, (int)m->nargs);
            continue;
        }
        if (m->id == 1076) {   /* [n] (0x44aab0): the level's end, 0x4079f0 */
            level_end(w);
            continue;
        }
        if (m->id == 1078) {   /* [n] (0x44b097 -> 0x407fe0), from the Garden's volume 78, its way out: page 0x1e "Are
                                * you sure?" over the level (App+0 = 0), with no page before it, so No goes back to
                                * the game; Yes goes to page 6 there, then where the Garden was entered from */
            if (!w->have_text) continue;
            menu_goto(&w->menu, 0x1e);
            w->paused = 1;
            say(L"page 0x1e (message 1078) at %.2f s of the level's code\n", vm->time * 0.01);
            continue;
        }
        if (m->id == 1075) {   /* [level] (0x44aab0): RequestLevel(1.5, level, 1, 1); only Level_03 sends it */
            int32_t lv = (int32_t)m->args[0];
            if (lv >= 0 && lv < 18) request_level(w, 1.5f, lv, 1, 1);
            continue;
        }
        if ((m->id >= 1 && m->id <= 5) || m->id == 7 || m->id == 8) {
            if (script_anim(w, sc, m) && sc->ndefer < MAX_DEFER) sc->defer[sc->ndefer++] = *m;
            continue;
        }
        if (m->id == 1057 || m->id == 1058) {   /* [cam, n, amp] (0x44b2cb, 0x44b2f1): the camera shakes for n / 100
                                                  * s; 1058's size is amp x 0.0005, 1057's amp x 0.05 */
            if (m->nargs >= 3)
                shake_start(w, (int32_t)m->args[0], (float)((double)(int32_t)m->args[1] * 0.009999999776482582f),
                            (float)(int32_t)m->args[2], m->id == 1057);
            continue;
        }
        if (m->id == 1105) {   /* [on] (0x44aaf7): the feed's +0x78 */
            w->cam_stick = m->args[0] == 1;
            continue;
        }
        if (hud_msg(&w->hud, m->id)) continue;   /* 1150, 1151, 1172, 1173: the VM's +0x10 and +8 (src/hud.c) */
        if (m->id >= 1195 && m->id <= 1197) {   /* 0x44ab0a, 0x44ab42, 0x44ab80: a cut-scene's own line on the voice
                                                  * stream, not the controller's: 1195 [track] stops the line and
                                                  * queues the track, 1196 plays it with the music at half, 1197 [n]
                                                  * stops it over n / 100 s with the music back to 1 */
            w->vm11 = m->id == 1195;
            if (m->id == 1195 && m->nargs >= 1) {
                snd_voice_stop(0);
                snd_voice_queue((int32_t)m->args[0]);
            } else if (m->id == 1196) {
                snd_voice_play();
                snd_music_duck(0.5f, 0.5f);
            } else if (m->id == 1197 && m->nargs >= 1) {
                snd_voice_stop(eko_arg_k(m->args[0], 0.01f));
                snd_music_duck(1.0f, 0.5f);
            }
            continue;
        }
        if (m->id >= 1120 && m->id <= 1122) {   /* the ambience (0x44b31a, 0x44b361, 0x44b3a3): x / 100 */
            const uint32_t *g = m->args;
            if (m->id == 1120 && m->nargs >= 4)
                snd_amb_add(g[0], eko_arg_k(g[1], 0.01f), eko_arg_k(g[2], 0.01f), eko_arg_k(g[3], 0.01f));
            else if (m->id == 1121 && m->nargs >= 2) snd_amb_loop(g[0], eko_arg_k(g[1], 0.01f));
            else if (m->id == 1122) snd_amb_volume(eko_arg_k(g[0], 0.01f));
            continue;
        }
        if (m->id >= 1700 && m->id <= 1756) {   /* the sound's (0x42a750); 1701 is a SENDNOW (script_now) */
            if (m->id != 1701) snd_script(m->id, m->args, m->nargs, snd_inst_pos, w, NULL);
            continue;
        }
        if (m->id == 1030) {   /* [inst] (0x44b0c0), SaveAuto: where she starts again, then the reset list cleared */
            Obj *so = m->nargs >= 1 ? msg_obj(w, m->args[0]) : NULL;
            if (so && w->player_slot >= 0) player_save(w, so, vm_now(w, sc->vm->time));
            w->nreset = 0;   /* 0x456730 */
            continue;
        }
        if (m->id == 1020) {   /* [x] (0x44b13d): with one player, her loss of kind 1 unless she is in state 2 */
            if (w->player_slot >= 0 && w->player.state != 2) player_loss(w, 1);
            continue;
        }
        if (m->id == 1063 && m->nargs >= 1) {   /* [k] (0x44b29f): the cloud box's portrait, 0x471f20 */
            voice_portrait(&w->voice, (int32_t)m->args[0]);
            continue;
        }
        if (m->id == 1062) {   /* [n] (0x44b2b7 -> 0x471ec0): a skipped cutscene's line and box go */
            VoiceHost vh = voice_host(w);
            voice_reset(&w->voice, &vh);
            continue;
        }
        if (m->id == 1061 && m->nargs >= 4) {   /* [line, text 2, text 3, var] (0x44b275): a voice line, 0x471c80 */
            VoiceHost vh = voice_host(w);
            voice_start(&w->voice, &vh, m->args[0], m->args[1], m->args[2], (int32_t)(m->args[3] & 0xffffff));
            continue;
        }
        Obj *o = msg_obj(w, m->args[0]), *b = m->nargs >= 2 ? msg_obj(w, m->args[1]) : NULL;
        uint32_t slot = m->args[0] & 0xffffff;
        if (m->id == 349 && m->nargs >= 2 && (int32_t)slot == w->player_slot) {   /* [player, n] (0x454599): +0xb84 */
            w->mg_time = (float)(int32_t)m->args[1];
            continue;
        }
        if ((int32_t)slot == w->player_slot && w->player_slot >= 0 && (m->id == 335 || m->id == 336 || m->id == 337)) {
            if (m->id == 335 && m->nargs >= 2) {   /* [player, inst] (0x4545a9): the instance's trajectory, 0x47dea0 */
                Obj *ti = msg_obj(w, m->args[1]);
                if (ti && ti->model >= 0) {
                    const InsInstance *in = &w->ins.model[ti->model].inst[ti->inst];
                    MgHost h = ride_host(w, vm_now(w, vm->time));
                    ride_start(&w->ride, (const float (*)[3])in->traj, (int32_t)in->ntraj, w->level_index, &h,
                               w->player.pos, w->player.face, &w->mg_time);
                }
            } else if (m->id == 336 && m->nargs >= 2)   /* [player, n] (0x4545d7): +0xa90 */
                w->ride.speed = (float)(int32_t)m->args[1];
            else if (m->id == 337) {   /* (0x45480d) the hop, 0x47f750 */
                MgHost h = ride_host(w, vm_now(w, vm->time));
                ride_hop(&w->ride, &h);
            }
            continue;
        }
        if (m->id == 1100) {   /* SEND or SENDNOW */
            vip_start(w, vm, m);
            continue;
        }
        if (m->id == 1181) {   /* [var] (0x44ad40) sent, not SENDNOW (Level_01's object 1): var = the difficulty */
            if (m->nargs >= 1) eko_set_var(vm, m->args[0], sc->difficulty);
            continue;
        }
        if (m->id == 1130) {   /* [sample, k] (0x44b38a -> 0x4711d0): the ride's samples, 0x559df4[k] = sample */
            if (m->nargs >= 2 && (uint32_t)m->args[1] < 20) w->smp[m->args[1]] = (int32_t)m->args[0];
            continue;
        }
        if (m->id >= 395 && m->id <= 397 && fork_msg(&w->forks, slot, m->id, m->args, m->nargs, &w->player.land)) {
            if (w->forks.cam_hold) cam_hold(&w->camera), w->forks.cam_hold = 0;   /* 0x45e0f9 */
            continue;   /* type 330's handler 0x45ddb0 */
        }
        if (o && (m->id == 1191 || m->id == 1192)) {   /* App messages on any object of the table */
            o->look |= m->id == 1191 ? 0x61 : 0x60;
            o->shadow_n = m->id == 1191;   /* +0x13c: 1191 1 (0x44abe5), 1192 0 (0x44ac45); +0x140 0, +0x144 1 */
            o->shadow_a = 0, o->shadow_b = 1;
            continue;
        }
        if (o && m->id == 1190) {
            /* [obj] (0x44ac57 -> 0x459af0): obj joins the objects drawn every frame (at most 32, "Trop d'objets a
             * tracer tout le temps..."), its sphere at its +0xc with radius 100, +0x7c = 0, and attached (0x413a50).
             * Level_01's opening sends it for 1678 (her double), 1706 (the butterfly) and the friend who calls her,
             * whose clips take them far from the sphere their bbox node gives (the bridge at "Strawberry
             * Shortcake!"); Level_08 for 1114 */
            if (w->nalways >= 32) fprintf(stderr, "Trop d'objets a tracer tout le temps...\n");
            else {
                w->always[w->nalways++] = (int32_t)slot;
                obj_at(w, o, o->center);
                o->radius = 100.0f, o->fade = 0;
                obj_attach(w, slot);
            }
            continue;
        }
        if (o && o->tgame && (m->id == 370 || m->id == 371)) {   /* type 71's handler 0x45f1d0 (src/town.c) */
            TownHost th = town_host(w);
            int32_t a[3] = { 0, -1, -1 };
            for (int k = 0; k < 3 && k < (int)m->nargs; k++) a[k] = (int32_t)m->args[k];
            town_game_msg(o->tgame, &th, m->id, a, (int)m->nargs);
            if (w->animlog)
                fprintf(w->animlog, "TOWNMSG %d %u %u %d %d\n", vm->time, slot, m->id, a[1], a[2]);
            continue;
        }
        if (!o || (m->nargs < 2 && m->id != 24 && m->id != 451 && m->id != 452 && m->id != 374 && m->id != 376 && m->id != 300 &&
                   m->id != 418 && m->id != 419 && m->id != 406 && m->id != 457 &&
                   m->id != 480 && m->id != 481 && m->id != 465 && m->id != 466 && m->id != 487 &&
                   m->id != 488 && m->id != 340 && m->id != 345 && m->id != 12 && m->id != 17 && m->id != 1510 &&
                   m->id != 1511 && m->id != 325 && m->id != 339 && m->id != 475 && m->id != 476 &&
                   m->id != 477 && m->id != 420 && m->id != 421 && m->id != 352 && m->id != 355))
            continue;
        switch (m->id) {
        case 115:   /* [inst, on] (the base handler 0x43a7d0, 0x43a7fa): +8 bit 0x40 = on != 0, so the floor, wall
                     * and ray queries skip it (docs/FADE.md §3). The scripts send [inst, 1] at the load to plain
                     * instances (vtable 0x4bc270, no message 1200): Level_01's 120 and Level_08's 63 bramble bushes
                     * (model 23 / 22, one press node each), which she falls through into the pit, and one of
                     * Level_03's model 17. Nothing clears it there: they have no fade tick and no class reset */
            o->gone = m->args[1] != 0;
            if (w->animlog) fprintf(w->animlog, "NOQUERY %d %u %u\n", vm->time, slot, o->gone);
            break;
        case 1510: case 1511: case 1512:
            /* 1510 [obj], 1511 [obj], 1512 [obj, a, b, n, img, flag] (0x487ba0 on [0x55a118], cases 3..5): the
             * object's first marker of bit 1 (0x4372c0(1, out, 0)), its way normalized, and the FX there: 0x49d650's
             * 14 billboards, 0x49cdc0's 29, 0x49c570's n quads of list M and its sound (src/particle.c part_fx1510,
             * part_fx1511, part_fx1512; docs/PARTICLE.md §22..24). The scripts chain 1510 along 18 objects
             * (Level_01, Level_08, MG_05) and send it with 1511 on Level_02; 1512 [obj, 100, 200, 10, 0x1000d, 1]
             * on Level_01 and the Garden. --anim-log: FX151x t slot at way */
            if (o->model >= 0 && w->part) {
                float p0[3], p1[3];
                if (!obj_marker_mask_pts(w, o, vm_now(w, vm->time), 1, 0, p0, p1)) break;
                float d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
                float l = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
                if (l > 0) {
                    float r = 1.0f / l;
                    d[0] = d[0] * r, d[1] = d[1] * r, d[2] = d[2] * r;
                }
                if (m->id == 1510) part_fx1510(w->part, p0, d);
                else if (m->id == 1511) part_fx1511(w->part, p0, d);
                else if (m->nargs >= 6 && m->args[5] == 1)   /* +0x1c == 1: list M (list B's 0x49cb10: not ported) */
                    snd_event(part_fx1512(w->part, p0, d, (float)(int32_t)m->args[1],
                                          eko_arg_k(m->args[2], 0.01f), (int32_t)m->args[3],
                                          (int32_t)m->args[4]), NULL, NULL);
                if (w->animlog)
                    fprintf(w->animlog, "FX%u %d %u %.9g,%.9g,%.9g %.9g,%.9g,%.9g\n", m->id, vm->time, slot, p0[0],
                            p0[1], p0[2], d[0], d[1], d[2]);
            }
            break;
        case 10: case 11: case 12: case 17:   /* the base handler 0x43a7d0: an instance's path */
            if (o->model >= 0) traj_msg(w, o, m, vm_now(w, vm->time));
            break;
        case 30:
            show_msg(w, m);
            sc->obj_applied++;
            break;
        case 1180:   /* [inst, mask] (0x44ad62): kept only when mask has the difficulty's bit, else detached */
            if (!(m->args[1] & (1u << sc->difficulty))) obj_detach(w, slot);
            break;
        case 1140:   /* [inst, mask] (0x44ae0d): the mesh mask +0x150, the packs the draw shows. Level_04 sends it at
                      * 0.01 s to 669..672 and 1023 with 1 */
            o->mask = m->args[1];
            break;
        case 1110: case 1111:   /* [inst, a, other] (0x44ac9c, 0x44acad -> 0x455b20): inst joins the dream
                                 * convertible objects (src/wand.c) with other as its replacement, which leaves the
                                 * world at scale 0.01; 1110 [inst, a] has none */
            if (m->nargs >= 2)
                wand_register(w, (int32_t)slot, (int32_t)m->args[1],
                              m->id == 1111 && m->nargs >= 3 && msg_obj(w, m->args[2]) ?
                              (int32_t)(m->args[2] & 0xffffff) : -1);
            break;
        case 332: case 333: case 334:   /* [player, obj], the player class's handler 0x454230: */
            /* 332 (0x4543e1) makes obj one of her up to 5 friends (+0xb8c), all detached by 0x451ba0 when the
             * character is chosen (0x403290); 333 / 334 (0x454333, 0x454369): she carries obj (+0xc10, or +0xc00
             * with MocapChb bound), detached at once with +8 bit 0x20 */
            if (o->type == 1 && b && m->id == 332) {
                friend_add(w, m->args[1] & 0xffffff);
                /* the original leaves it attached, but its kind 1 keeps it out of the render loop (0x402df0); the
                 * port detaches it, so that it is neither drawn nor met by her queries */
                obj_detach(w, m->args[1] & 0xffffff);
                break;
            }
            if (o->type == 1 && b) {
                if (m->id == 333) {   /* the StrawberryBox of tool 2 (docs/TOOLS.md §8); +8 bit 0x20 */
                    w->sbox = (int32_t)(m->args[1] & 0xffffff);
                    b->moves = 1;
                }
                if (m->id == 334) {   /* tool 4's butterfly (docs/TOOLS.md §10): MocapChb (App+0x3c, 0x435900), +8
                                       * bit 0x20; its class word's kind 1 (0x4543bc, "Butterfly for dream must be
                                       * Instance_Game" without one) */
                    w->bfly = (int32_t)(m->args[1] & 0xffffff);
                    b->moves = 1;
                    const char *f = app_ani(w->level, 0x3c);
                    if (f) obj_set_ani(w, b, ani_get(w, f));
                }
                obj_detach(w, m->args[1] & 0xffffff);
            }
            break;
        case 311:   /* [player, inst, mode 0..2] (0x45464c .. 0x4547b1): she is put at inst, leaves every volume
                     * (0x449730, so the scripts waiting on a leave run) and enters them anew from there */
            if (o->type == 1 && (int32_t)slot == w->player_slot && m->nargs >= 3 && m->args[2] <= 2 && b &&
                b->model >= 0) {
                float face[3];
                if (obj_marker_dir(w, b, vm_now(w, vm->time), face)) player_face(&w->player, face);   /* 0x4546f9 */
                const float *to = w->ins.model[b->model].inst[b->inst].pos;
                player_place(w, to, m->args[2] != 2, vm_now(w, vm->time));
                eko_actor_leave_all(vm, w->player_id);
                memcpy(w->ride.pt, to, sizeof w->ride.pt);   /* 0x47f950: the ride's point +0xa80, ride or not (MG_05's
                                                              * restart at 20.70 s puts it back at 1417) */
                if (w->sbox >= 0) box_reset(w);   /* +0xc10's slot 2 (0x4547d4) */
            }
            break;
        case 338:   /* [player, kind] (0x4542c0, START_JUMPER): the scripts make her jump (src/player.c) */
            /* the start's step 0x44d0d0 takes her +0x3ec, the dt of her update in the frame this tick ends (w->fdt
             * in the drain; movecmp Level_03 under --frames: J+0x20 -0.30937 -> -0.30126 with the frame's 0.00811) */
            if (o->type == 1 && (int32_t)slot == w->player_slot && o->ctl) {
                if (!player_jump_msg(&w->player, o->ctl, m->args[1], w->fdt))
                    fprintf(stderr, "START_JUMPER : Type de saut inconnu !!!\n");
                her_sounds(&w->player);   /* the voice, and kind 0's sound 7: the jump pads' */
            }
            break;
        case 410:   /* [player, target, middle, cs] (0x45481b): the bumper. The target's first marker (0x4372c0, mask 1)
                     * gives the direction she walks on, flat and normalized ("pas de vecteur dans l'objet destination
                     * de DIRECTION BUMPER" without one); 0x47d8e0 puts the target on the floor under it (0x4169e0) */
            if (o->type == 1 && (int32_t)slot == w->player_slot && m->nargs >= 4 && b && b->model >= 0) {
                const Obj *mid = msg_obj(w, m->args[2]);
                float dir[3], end[3];
                if (!mid || mid->model < 0 || !obj_marker_dir(w, b, vm_now(w, vm->time), dir)) break;
                dir[1] = 0;
                double l = sqrt((double)dir[2] * dir[2] + (double)dir[0] * dir[0]);
                if (l > 0) {
                    double k = 1.0 / l;
                    dir[0] = (float)(k * dir[0]), dir[2] = (float)(k * dir[2]);
                }
                memcpy(end, w->ins.model[b->model].inst[b->inst].pos, sizeof end);
                if (w->floor_stamp) {
                    GelFloor f;
                    floor_query(w, end, vm_now(w, vm->time), &f);
                    end[1] = f.height;
                }
                player_bumper(&w->player, end, w->ins.model[mid->model].inst[mid->inst].pos, dir,
                              (float)((double)(int32_t)m->args[3] * 0.01f));
                if (o->model >= 0 && w->astate) {   /* 0x47da78: a 0.3 s blend into the flight */
                    InsAnimState *st = &w->astate[o->model][o->inst];
                    AniBlend *bl = st->blend;
                    int go = bl && bl->dur != bl->left;
                    ani_blend_start(bl, 0.3f, vm_now(w, vm->time));
                    /* under --vm-frames the drain's clock is the frame before's, which her next clock's PBLEND line
                     * (start == now) never sees: logged here, at the tick as the original's 0x442390 (blendcmp) */
                    if (go && w->animlog && w->clock >= 0)
                        fprintf(w->animlog, "PBLEND %d 0 %.4f %d %d own\n", w->drain_t, bl->dur, bl->last, st->slot[0]);
                }
                /* 0x47da7d, its last step: the sound 0x456200(id, 0), 2D. While the VM's +0x10 is set (message 1150,
                 * the intro: hud.vm10) id = 0x48 + rand() % 6 (0x41ffc0), else 8 (Level_02's bumper at 1.47 s draws
                 * it, which the port's stream missed until 2026-12-19) */
                snd_event(w->hud.vm10 ? 0x48 + (int32_t)(crt_rand() % 6u) : 8, NULL, NULL);
            }
            break;
        case 315:   /* [way, prio], WAY_2D's handler 0x46f000 */
            if (o->type == 5) way_set_prio(&w->ways, slot, (int32_t)m->args[1]);
            break;
        case 310: case 316: case 325: case 330: case 331: case 339: case 368:   /* hold, Ways, walk, speed, flags, tool */
            if (o->type == 1 && (int32_t)slot == w->player_slot && player_msg(&w->player, m->id, m->args, m->nargs) &&
                m->id == 368)
                hud_tool_given(&w->hud, w->player.tool);   /* 0x4549d8 -> 0x459070 */
            if (m->id == 330 && o->type == 350 && (int32_t)slot == w->sbox && w->box_ground && m->nargs >= 2)
                w->box_slide = (float)(int32_t)m->args[1];   /* type 350's handler 0x45fd60: +0x174, on the ground */
            break;
        case 480: case 481:   /* type 22's handler 0x464e80: 480 [obj] appends it to the current list, 481 [obj] empties
                               * the list and the collected count */
            if (o->type != 22) break;
            if (m->id == 481) w->nkey = w->key_got = 0;
            else if (w->nkey < 20) w->key[w->nkey++] = (int32_t)slot;
            else fprintf(stderr, "Too many Collector bonus in current list\n");
            if (w->animlog) {   /* --anim-log: KEYLIST t slot msg count collected pos */
                float at[3];
                obj_at(w, o, at);
                fprintf(w->animlog, "KEYLIST %d %u %d %d %d %.1f %.1f %.1f\n", vm->time, slot, m->id, w->nkey,
                        w->key_got, at[0], at[1], at[2]);
            }
            break;
        case 405: case 406:   /* type 310's handler 0x4677f0: 405 [lock, placed, collector, a, b, f] an entry, 406
                               * [lock] the active lock (0x4670c0) */
            if (o->type != 310) break;
            for (int k = 0; k < w->nklock; k++) {
                if (w->klock[k].slot != (int32_t)slot) continue;
                if (m->id == 406) {
                    for (int j = 0; j < w->nklock; j++) w->klock[j].active = 0;
                    w->klock[k].active = 1;
                } else if (w->klock[k].n < 5 && m->nargs >= 3) {
                    int n = w->klock[k].n;
                    Obj *pl = msg_obj(w, m->args[1]);
                    float p0[3], p1[3];
                    const InsModel *lmd = o->model >= 0 ? &w->ins.model[o->model] : NULL;
                    if (pl && pl->model >= 0 && lmd && (int)lmd->nmarker - n - 1 >= 0 &&
                        obj_marker_pts(w, o, vm_now(w, vm->time), lmd->nmarker - (uint32_t)n - 1, p0, p1)) {
                        /* 0x467826: the placed object at the lock's marker count - n - 1 (0x4372c0(0, out, idx)):
                         * +0xc its first point, +0x40 (first - second) normalized, +0x4c (0, 1, 0), +0x34 their
                         * cross product (+0x4c x +0x40), re-celled (0x413ab0); +0xac = 0 and the mesh mask +0x150 =
                         * 0xffefffff */
                        float f[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
                        float xx = f[0] * f[0], yy = f[1] * f[1], zz = f[2] * f[2], len = sqrtf((xx + yy) + zz);
                        if (len > 0) {
                            float rl = 1.0f / len;
                            f[0] = rl * f[0], f[1] = rl * f[1], f[2] = rl * f[2];
                        }
                        const float up[3] = { 0, 1, 0 };
                        const float a0[3] = { up[2] * f[1] - up[1] * f[2], up[0] * f[2] - f[0] * up[2],
                                              f[0] * up[1] - up[0] * f[1] };
                        const float *ax[3] = { a0, f, up };
                        float sc[3];
                        wand_scale_of(w, (int32_t)(m->args[1] & 0xffffff), sc);
                        obj_detach(w, m->args[1] & 0xffffff);
                        for (int r = 0; r < 3; r++) {
                            for (int c = 0; c < 3; c++) pl->rows[r][c] = (float)((double)ax[c][r] * sc[c]);
                            pl->rows[r][3] = p0[r];
                        }
                        pl->placed = 1;
                        pl->mask = 0xffefffffu;
                        obj_attach(w, m->args[1] & 0xffffff);
                        if (w->animlog)   /* --anim-log: LOCKP t lock n placed pos axes(+0x34, +0x40, +0x4c) scale */
                            fprintf(w->animlog,
                                    "LOCKP %d %u %d %u %.4f %.4f %.4f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f "
                                    "%.4f %.4f %.4f\n", vm->time, slot, n, m->args[1] & 0xffffff, p0[0], p0[1], p0[2],
                                    a0[0], a0[1], a0[2], f[0], f[1], f[2], up[0], up[1], up[2], sc[0], sc[1], sc[2]);
                    } else if (pl)
                        fprintf(stderr, "Pas de vecteur dans l'instance lock pour placer les lock\n");
                    w->klock[k].n++;
                    w->klock[k].e[n].placed = (int32_t)(m->args[1] & 0xffffff);
                    w->klock[k].e[n].collector = (int32_t)(m->args[2] & 0xffffff);
                    w->klock[k].e[n].a = m->nargs >= 4 && m->args[3] != 0xffffffffu ? (int32_t)(m->args[3] & 0xffffff) : -1;
                    w->klock[k].e[n].b = m->nargs >= 5 && m->args[4] != 0xffffffffu ? (int32_t)(m->args[4] & 0xffffff) : -1;
                    if (m->nargs >= 6 && m->args[5] != 0xffffffffu) w->klock[k].e[n].f = (float)(int32_t)m->args[5];
                    w->klock[k].e[n].done = 0;
                }
            }
            break;
        case 365:   /* [lock, n], type 150's handler 0x46d700: its radius +0x240 */
            if (o->type == 150 && m->nargs >= 2)
                for (int k = 0; k < w->nlock; k++)
                    if (w->lock[k] == (int32_t)slot) w->lock_r[k] = (float)(int32_t)m->args[1];
            break;
        case 495:   /* [player, kind 0..3, obj] (0x454904): one of her four tools (+0xc98, +0xc7c, +0xcb8), detached */
            if (o->type == 1 && m->nargs >= 3 && msg_obj(w, m->args[2])) {
                obj_detach(w, m->args[2] & 0xffffff);
                tools_set(&w->tools, m->args[1], (int32_t)(m->args[2] & 0xffffff));
            }
            break;
        case 455:   /* [fade, obj], type 210's handler 0x45bda0: obj's listener +0x9c = 0x4d62ec, +0x128 and +8 bit
                     * 0x20, then +0x16c[+0x188++] (not detached: it stays where it is until a fade) */
            if (o->type == 210 && (int32_t)slot == w->lf.self && msg_obj(w, m->args[1])) {
                Obj *c = msg_obj(w, m->args[1]);
                c->look |= 0x20, c->moves = 1, c->late = 1;
                if (w->lf.n < 3) w->lf.obj[w->lf.n] = (int32_t)(m->args[1] & 0xffffff);
                w->lf.n++;
            }
            break;
        case 456:   /* [fade, n]: 0x45bd50(n x 0.01, not below 0); no script sends it */
            if (o->type == 210 && (int32_t)slot == w->lf.self) {
                float len = eko_arg_k(m->args[1], 0.01f);
                lf_start(w, len < 0 ? 0 : len);
            }
            break;
        case 457:   /* [fade]: a fade that runs stops, its objects out of their sectors; no script sends it */
            if (o->type == 210 && (int32_t)slot == w->lf.self && w->lf.on) {
                for (int k = 0; k < 3; k++)
                    if (w->lf.obj[k] >= 0) obj_detach(w, (uint32_t)w->lf.obj[k]);
                w->lf.on = 0;
            }
            break;
        case 372:   /* [owner, i, obj], type 110's handler 0x45c7c0 (0x45c7df): obj gets MocapCha (App+0x50, 0x435900),
                     * the listener +0x9c = 0x4d62ec, +8 and +0x128 bit 0x20 and a blender (0x4348d0) when it has
                     * none, becomes the owner's i-th card (+0x16c) and is detached (0x45c846) */
            if (o->type == 110 && m->nargs >= 3 && msg_obj(w, m->args[2])) {
                Obj *c = msg_obj(w, m->args[2]);
                c->look |= 0x20;   /* 0x45c82b */
                c->late = 1;       /* 0x45c812 */
                if (c->model >= 0 && w->astate) {
                    const char *f = app_ani(w->level, 0x50);
                    if (f) obj_set_ani(w, c, ani_get(w, f));
                    InsAnimState *cs = &w->astate[c->model][c->inst];
                    if (!cs->blend) cs->blend = ani_blend_new(w->ins.model[c->model].nnode);
                }
                obj_detach(w, m->args[2] & 0xffffff);
            }
            /* fall through */
        case 373: case 374: case 375: case 376:   /* 373 [owner, i, t] shows card i (src/dialog.c) */
            if (o->type == 110 && w->dial && (int32_t)slot == w->dial->self) {
                DialogHost h = dial_host(w);
                dialog_msg(w->dial, &h, m->id, m->args, (uint32_t)m->nargs, vm_now(w, vm->time));
            }
            break;
        case 302:   /* [owner, sub, a, n], the handler 0x4626e0 of types 100 and 101 (vtable 0x4bd7dc; 102 reaches it
                     * through 0x463600), sub-ids 40..50 (src/npc.c): 40 [path] walks it along an NpcPath, 41 its
                     * height, 42 its speed, 43 flying, 44 [obj, n] it carries obj (+0x300), detached (0x4627ca),
                     * 45 the path again from its start, 46 the same when hidden, 47 hidden at the path's end, 48
                     * the volumes, 49 facing as placed, 50 [obj] a list (0x462888: what its path's kinds 7 and 8
                     * pick up and drop, type 270) */
            if (o->type >= 100 && o->type <= 102 && m->args[1] == 44 && m->nargs >= 3 && msg_obj(w, m->args[2])) {
                msg_obj(w, m->args[2])->look |= 0x60;   /* 0x462802, 0x462816 */
                obj_detach(w, m->args[2] & 0xffffff);
                if (o->npc) {   /* 0x462790: +0x300, +0x310 = n, +0x304 = its +0xc (the butterfly mode's point) */
                    o->npc->mesh = (int32_t)(m->args[2] & 0xffffff);
                    o->npc->spread = m->nargs >= 4 ? (float)(int32_t)m->args[3] : 0.0f;
                    obj_at(w, msg_obj(w, m->args[2]), o->npc->mesh_pos);
                }
            }
            if (o->npc && m->nargs >= 3) {
                Npc *n = o->npc;
                int32_t ps = -1;
                if (m->args[1] == 40) {   /* 0x46271b: the follower's slot 4 (0x480570), then slot 54 (0x463960) */
                    const Obj *b2 = msg_obj(w, m->args[2]);
                    if (b2 && b2->model >= 0) ps = (int32_t)(m->args[2] & 0xffffff);
                } else if (m->args[1] == 45 || (m->args[1] == 46 && o->sector < 0))   /* 0x462830, 0x462822 */
                    ps = n->path;
                else if (m->args[1] == 44)   /* above */
                    ;
                else if (m->args[1] == 50)   /* the table's entry: the object as it is now ([0x4eb1b8]+0x40) */
                    npc_list_add(n, msg_obj(w, m->args[2]) ? (int32_t)(m->args[2] & 0xffffff) : -1);
                else if (m->args[1] == 100 && n->twister)   /* type 102's handler 0x463600: +0x42d */
                    n->back = m->args[2] == 1;
                else
                    npc_msg(n, m->args[1], (int32_t)m->args[2]);
                if (ps >= 0) {
                    const Obj *b2 = &w->obj[ps];
                    const InsInstance *in = &w->ins.model[b2->model].inst[b2->inst];
                    if (in->ntraj < 2) fprintf(stderr, "A path for an Npc must have at least 2 vertex\n");
                    else {
                        npc_set_path(n, ps, (const float (*)[3])in->traj, (int32_t)in->ntraj, b2->npts);
                        if (o->sector >= 0) npc_recell(w, o, 12.5f);   /* 0x481411 */
                        npc_rows(w, o, 0);
                    }
                }
            }
            break;
        case 304:   /* [path, point, kind, n, obj], NpcPath's handler 0x46d9a0: the point's record (+0x16c) */
            if (o->type == 50 && o->npts && m->nargs >= 3) {
                const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
                uint32_t k = m->args[1], kind = m->args[2];
                if (k < in->ntraj && kind <= 8 && kind != 5 && kind != 6) {
                    o->npts[k].kind = (int32_t)kind;
                    if (kind >= 1 && kind <= 4 && m->nargs >= 4) o->npts[k].value = eko_arg_k(m->args[3], 0.01f);
                    if (kind == 2 && m->nargs >= 5) o->npts[k].obj = (int32_t)(m->args[4] & 0xffffff);
                }
            }
            break;
        case 415: case 416:   /* [owner, obj], type 320's handler 0x45d0f0: obj joins its list (+0x16c, 0x45cfc0) */
            if (o->type == 320 && b) {
                /* +8 bit 0x20, +0xac = 0; the bird's (App+0x44, 415) or the bat's (App+0x40) mocap when it has none */
                b->moves = 1;
                if (b->model >= 0 && w->astate && !w->astate[b->model][b->inst].ani) {
                    const char *f = app_ani(w->level, m->id == 415 ? 0x44 : 0x40);
                    if (f) obj_set_ani(w, b, ani_get(w, f));
                }
                b->look |= 0x60;
                obj_detach(w, m->args[1] & 0xffffff);
                swarm_add(&w->swarm, (int32_t)(m->args[1] & 0xffffff), m->id == 415);
            }
            break;
        case 417:   /* [owner, n] 0x45d430: the swarm comes */
            if (o->type == 320 && w->swarm.alive && w->player_slot >= 0) {
                SwarmHost h = swarm_host(w);
                swarm_start(&w->swarm, &h, (int32_t)m->args[1], vm_now(w, vm->time));
                if (w->animlog) fprintf(w->animlog, "SWMSG %d 417 %d\n", vm->time, (int32_t)m->args[1]);
            }
            break;
        case 418:   /* [owner] 0x45d960: the swarm leaves */
            if (o->type == 320) swarm_dismiss(&w->swarm);
            break;
        case 419:   /* [owner]: the list emptied (+0x39c = 0) */
            if (o->type == 320) w->swarm.n = 0;
            break;
        case 60:
            o->look |= (uint32_t)m->args[1] & 0x63;
            if (o->model >= 0 && w->ins.model[o->model].nhull)   /* 0x43b68f: one light, 0 + 1 x its weight */
                o->shadow_n = 1, o->shadow_a = 0, o->shadow_b = 1;
            break;
        case 21: case 23: case 24: case 25:   /* the base handler 0x43a7d0 (cases 16..19): the texture list */
            tex_msg(&o->tex, m->id, m->args, (uint32_t)m->nargs, vm_now(w, vm->time));
            break;
        case 450: case 451: case 452:   /* 0x47c3d0, from type 200's handler 0x4620a0 and the player's 0x454230 */
            if (o->face) face_msg(o->face, m->id, m->args, (uint32_t)m->nargs);
            break;
        case 65:
            if (m->nargs >= 4)
                o->color = ((uint32_t)m->args[1] << 16 | (uint32_t)m->args[2] << 8 | (uint32_t)m->args[3]) & 0xFFFFFFu;
            break;
        case 380: case 381: case 382: case 383: case 384: case 385: case 386: case 387:   /* type 120's handler
                                                                                       * 0x46b060 (src/dreamtank.c) */
            if (o->type == 120 && (int32_t)slot == w->dtank.slot) {
                w->tk_now = vm_now(w, vm->time);
                TankHost h = tank_host(w);
                dtank_msg(&w->dtank, &h, m->id, m->args, (uint32_t)m->nargs);
                if (m->id == 383 && w->tk_target > 0) w->dtank.target = w->tk_target;
                if (w->animlog) {
                    fprintf(w->animlog, "DTMSG %d %u", vm->time, m->id);
                    for (uint32_t k = 1; k < m->nargs; k++) fprintf(w->animlog, " %d", (int32_t)m->args[k]);
                    fprintf(w->animlog, "\n");
                    dtank_log(w, "msg");
                }
            }
            break;
        case 436:   /* [obj, h, r, c], type 102's handler 0x463600 (0x46361f): its whirlwind's height +0x428, radius at
                     * the foot +0x420 and at the top +0x424 */
            if (o->npc && o->npc->twister && m->nargs >= 4) {
                o->npc->fx_h = (float)(int32_t)m->args[1];
                o->npc->fx_r = (float)(int32_t)m->args[2];
                o->npc->fx_c = (float)(int32_t)m->args[3];
            }
            break;
        case 426:   /* [owner, obj], type 321's handler 0x456ef0: obj goes to +0x180 with +8 bit 0x20, detached */
            if (o->type == 321 && b) {
                b->late = 1;   /* +0x9c = 0x4d62ec (0x456f57) */
                obj_detach(w, m->args[1] & 0xffffff);
                if ((int32_t)slot == w->sbird.slot) w->sbird.hidden = (int32_t)(m->args[1] & 0xffffff);
            }
            break;
        case 425:   /* [owner, bird, load], type 321's handler 0x456ef0 -> 0x457490: the flight starts */
            if (o->type == 321 && (int32_t)slot == w->sbird.slot && m->nargs >= 3) {
                int32_t a = (int32_t)(m->args[1] & 0xffffff), c = (int32_t)(m->args[2] & 0xffffff);
                if (!sb_obj(w, a)) a = -1;
                if (!sb_obj(w, c)) c = -1;
                w->sb_now = vm_now(w, vm->time);
                SplatHost h = sbird_host(w);
                sbird_start(&w->sbird, &h, a, c);
                if (w->animlog) {
                    float e[3], f[3], u[3];
                    sb_cam(w, e, f, u);
                    fprintf(w->animlog, "SBSTART %d a=%d b=%d cam=%.9g,%.9g,%.9g f=%.9g,%.9g,%.9g u=%.9g,%.9g,%.9g\n",
                            vm->time, a, c, e[0], e[1], e[2], f[0], f[1], f[2], u[0], u[1], u[2]);
                    sbird_log(w, "start");
                }
            }
            break;
        case 473:   /* [owner, obj], type 27's handler 0x46dd70: obj joins the owner's list (+0x184) and its slot 33
                     * runs, which for the classes of 0x466430 is 0x466410: detach */
            if (o->type == 27 && b) {
                if (o->gift.n < 10) o->gift.seed[o->gift.n] = (int32_t)(m->args[1] & 0xffffff);   /* no bound there */
                o->gift.n++;
                if (class_radius(b->type) > 0) obj_detach(w, m->args[1] & 0xffffff);
                if (b->type == 20) b->in_gift = 1;   /* +0x17c = 1 */
            }
            break;
        case 93:
            if (b) o->floor2 = b->floor;
            break;
        case 94:
            o->cut = m->args[1] != 0;
            break;
        case 300:   /* [obj] (0x465210 -> slot 34): the scripts send it when she enters the object's volume */
            pickup(w, sc, o, slot);
            break;
        case 305:   /* [obj, n], the power-ups' handler 0x46e3f0: +0x17c = n x 0.01 (0x4bb248), what the take gives */
            if (o->type >= 24 && o->type <= 26 && m->nargs >= 2)
                o->pow_len = (float)((double)(int32_t)m->args[1] * 0.01f);
            break;
        case 320:   /* [obj, n], the base handler 0x456a40 -> slot 29 0x4568c0(n * 0.01, 0): fade toward n % (100 =
                     * gone), no snap; the tick moves +0x78 there */
            if (m->nargs >= 2) o->clear_to = (float)m->args[1] * 0.01f;
            o->hold0 = o->hold1 = 0;   /* 0x4568c0 clears +0x160 and +0x161 */
            break;
        case 1201: case 1202:   /* [inst, flags], SetTypeInstance 0x404ea0 (0x404f44, 0x404ed8): on the class word
                                 * slot 8 gives (none for a plain instance, 0x472f20), flags 1, 4 and 8 set (1201) or
                                 * clear (1202) 0x800, 0x1000 and 0x2000; flag 2 sets or clears +8 bit 0x100. The
                                 * scripts send 1201 with 4 only: 423 on MG_01, MG_03, MG_05, MG_06 and Level_06 */
            if (m->nargs >= 2 && o->type != 0xFFFFFFFFu) {
                uint32_t f = (uint32_t)m->args[1], b = (f & 1 ? 0x800u : 0) | (f & 4 ? 0x1000u : 0) | (f & 8 ? 0x2000u : 0);
                o->cword = m->id == 1201 ? o->cword | b : o->cword & ~b;
            }
            break;
        case 321:   /* [obj, n], 0x456a40 -> slot 28 0x4065d0: the fade's rate +0x15c = n * 0.01 per second */
            if (m->nargs >= 2) o->clear_rate = (float)m->args[1] * 0.01f;
            break;
        case 460:   /* [obj, a, b, flag], type 220's handler 0x4894c0 (but on the Garden); no script sends it */
            if (is_sway(w, o->type) && m->nargs >= 4 && sway_of(w, slot))
                sway_msg460(sway_of(w, slot), (int32_t)m->args[1], (int32_t)m->args[2], (int32_t)m->args[3]);
            break;
        case 340: case 345:   /* [obj], type 11's handler 0x46fff0: 340 the break 0x46f8f0(0), 345 the hit 0x46f890 */
            if (o->type == 11) crate_msg(w, o, m->id, vm_now(w, vm->time));
            break;
        case 485: case 486: case 487: case 488:   /* type 301's handler 0x4682c0 */
            if (o->type == 301) hive_msg(w, o, m, vm->time);
            break;
        case 483:   /* [obj, on], type 303's handler 0x467f50 */
            if (o->type == 303) firefly_msg(w, o, m, vm->time);
            break;
        case 420: case 421:   /* [obj], type 160's handler 0x46aa20: 420 its start (slot 34 0x46a940), 421 its reset
                               * (slot 2 0x46a890: the base reset 0x456840, +0x174 = +0x175 = +0x178 = 0; no script
                               * sends it) */
            if (o->type == 160) {
                if (m->id == 420) t160_start(w, o, vm_now(w, vm->time));
                else {
                    o->clear = o->clear_to = 0, o->gone = 0;
                    o->seen = o->pw_was = o->pw_on = 0;
                }
            }
            break;
        case 351: case 352: case 353: case 354: case 355:   /* type 340's handler 0x4649e0 (docs/COLLECT.md §9) */
            if (o->type == 340) t340_msg(w, o, m, vm_now(w, vm->time));
            break;
        case 475: case 476: case 477:   /* [obj], type 300's handler 0x4686e0 */
            if (o->type == 300) dandelion_msg(w, o, m, vm->time, vm_now(w, vm->time));
            break;
        case 490: case 491:   /* [obj, n] / [obj, on], type 302's handler 0x466ea0 */
            if (o->type == 302) area_msg(w, o, m, vm->time);
            break;
        case 465: case 466:   /* [obj], type 240's handler 0x468910: slot 34 0x468950 (on) / 35 0x468960 (off) */
            if (o->type == 240) {
                o->pw_on = m->id == 465;
                if (w->animlog) fprintf(w->animlog, "SPINMSG %d %u %u\n", vm->time, slot, (unsigned)m->id);
            }
            break;
        case 430: case 431: case 432:   /* type 170's handler 0x46a370 (src/wind.c): 430 [obj, len, r0, r1] the cone
                                         * on its marker, 431 [obj, on, ms, mode] the wind, 432 [obj, on, ms, mode]
                                         * the leaves alone */
            if (o->type == 170) {
                Wind *b = wind_of(w, slot);
                float p0[3], p1[3];
                int have = m->id == 430 && obj_marker1_pts(w, o, vm_now(w, vm->time), p0, p1);
                if (b && wind_msg(b, (int32_t)m->id, (const int32_t *)m->args, (int)m->nargs, have, p0, p1))
                    snd_event_stop(wind_sound(b), o);
                if (w->animlog && b && m->nargs >= 4)
                    fprintf(w->animlog, "WINDMSG %d %u %u %d %d %d have=%d pos=%.3f,%.3f,%.3f dir=%.5f,%.5f,%.5f "
                            "seed=%u\n", vm->time, slot, (unsigned)m->id, (int)m->args[1], (int)m->args[2],
                            (int)m->args[3], have, b->pos[0], b->pos[1], b->pos[2], b->dir[0], b->dir[1], b->dir[2],
                            crt_rand_seed());
            }
            break;
        case 470:   /* [obj, sub, a, b, c, d, e], type 280's handler 0x460d70 (src/gasjet.c); sub 2's picture by 0x4282c0:
                     * a texture of the common bank (bank 0, type 1) or the level's */
            if (o->type == 280) {
                GasJet *j = jet_of(w, slot);
                int img = -1;
                if (m->nargs >= 3 && m->args[1] == 2) {
                    uint32_t ref = (uint32_t)m->args[2];
                    if ((ref >> 16 & 0xff) == 1) img = (ref >> 24 ? TEXT_TEX_LEVEL : 0) + (int)(ref & 0xffff);
                    if (w->animlog) fprintf(w->animlog, "JETIMG %d %u ref=0x%08x img=%d\n", vm->time, slot, ref, img);
                }
                if (j) gasjet_msg(j, (const int32_t *)m->args, (int)m->nargs, img);
                if (w->animlog && m->nargs >= 3)
                    fprintf(w->animlog, "JETMSG %d %u %d %d\n", vm->time, slot, (int)m->args[1], (int)m->args[2]);
            }
            break;
        case 493:   /* [obj, n], type 325's handler 0x466c90: its wade +0x180 = n s (0 below 0) */
            if (o->type == 325 && m->nargs >= 2) o->wade_len = (int32_t)m->args[1] < 0 ? 0 : (float)(int32_t)m->args[1];
            break;
        case 400: case 401:   /* [bag, obj] / [bag, var], type 130's handler 0x460260 */
            if (o->type == 130) bag_msg(w, o, m);
            break;
        case 360:   /* [plant, leaf1, leaf2], type 60's handler 0x46d1a0: its leaves (+0x174, +0x178), each +8 bit 0x20;
                     * they must be soft presses ("Leafs for Dream plant must be platform physics object") */
            if (o->type == 60 && m->nargs >= 3) {
                Plant *pl = plant_of(&w->plants, (int32_t)slot);
                if (pl && msg_obj(w, m->args[1]) && msg_obj(w, m->args[2])) {
                    pl->leaf[0] = (int32_t)(m->args[1] & 0xffffff);
                    pl->leaf[1] = (int32_t)(m->args[2] & 0xffffff);
                    /* 0x46d1fe, 0x46d20c: +8 |= 0x20 on both, for good: wherever the plant puts them they are on
                     * the frame's dynamic list (dyn_list), which the floor and the walls test */
                    w->obj[pl->leaf[0]].moves = 1;
                    w->obj[pl->leaf[1]].moves = 1;
                }
            }
            break;
        case 1200:
            o->type = m->args[1];
            o->cword = 0;   /* a new object: its ctor's word */
            o->hold0 = o->hold1 = 0;
            obj_detach(w, slot);
            class_start(w, o);
            if (o->type == 5 && o->model >= 0) {   /* WAY_2D: its ctor 0x46e9f0 lists it (way.h) */
                const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
                if (way_add(&w->ways, (const float (*)[3])in->traj, in->ntraj, slot))
                    fprintf(stderr, "Trop d'instance WAY_2D\n");
            }
            /* type 70 starts hidden: its init 0x46c370 sets +0x180 and its tick 0x46c040 detaches it until
             * 0x46c550(0), called by another class (0x45f1d0, 0x45f320), shows it */
            if (o->type != 70) obj_attach(w, slot);
            if (o->type == 320) {
                swarm_make(&w->swarm);   /* the ctor 0x45ce10 sets [0x558654] */
                reset_add(w, slot);   /* its slot 1, 0x45cf40 */
            }
            if (o->type == 330) fork_add(&w->forks, slot);   /* its init 0x45dad0 lists it (0x55866c) */
            if (o->type == 280) jet_make(w, slot, vm_now(w, vm->time));
            if (o->type == 170) wind_make(w, slot);
            if (o->type == 240) spin_make(w, o, slot);
            if (o->type == 160)   /* slot 1 0x46a870 (+0x164 &= ~0x1f, +0x179 = 0), slot 2 0x46a890 */
                o->pw_on = o->pw_was = o->pw_listed = o->t160_snd = o->seen = 0;
            if (o->type == 302) area_make(w, o);
            if (o->type == 301) hive_make(w, o, vm_now(w, vm->time));
            if (o->type == 303) firefly_make(w, o);
            if (o->type == 300) dandelion_make(w, o, vm_now(w, vm->time));
            if (o->type == 11) crate_make(w, o);
            if (o->type == 27) o->gift.state = o->gift.n = o->gift.next = 0;   /* slot 1 0x46dde0 */
            if (o->type == 270) {   /* slot 1 0x461cd0, then SetTypeInstance's 0x413a50 above */
                carry_init(w, o);
                obj_attach(w, slot);
            }
            if (o->type == 111) gbf_make(w, o);
            if (o->type == 321) sbird_init(&w->sbird, (int32_t)slot);   /* the ctor 0x456d20 sets [0x545184] */
            if (o->type == 120) dtank_init(&w->dtank, (int32_t)slot);   /* the ctor 0x46aa70 sets [0x5595e0] */
            if (o->type == 370) emit_make(w, o);
            if (o->type == 360) bolt_make(w, o);
            if (o->type == 130) bag_make(w, o);
            if (is_cloud(o->type)) cloud_make(w, slot, o->type, vm_now(w, vm->time));
            if (is_sway(w, o->type)) sway_make(w, slot);
            if (o->type == 70 && o->model >= 0) town_make(w, o, vm_now(w, vm->time));
            if (o->type == 8) {   /* the ctor 0x46e420: +0x174 = [0x559acc]++; slots 1 and 2 clear +0x16c, +0x170 */
                o->mote.idx = w->nmote++;
                o->mote.phase = o->mote.clock = 0;
            }
            break;
        case 445: case 446: case 447:
            mocap_msg(w, sc, o, m);
            break;
        case 122:   /* [inst, kind] (0x43a820): a behaviour at +0x98, its init (slot 11) and its reset (slot 2). Kind 3 is
                     * the soft press (vtable 0x4bc354, src/soft.c), 137 on Level_03; kind 1 (0x4bc324: Level_04,
                     * Level_06, Garden) and the others (0x4bc384, none in the scripts) are not ported */
            if (m->args[1] == 3 && o->model >= 0) {
                Mat34 rest;
                int a;
                float f;
                obj_base(w, o, &rest);   /* the init keeps the matrix as it is (0x4b217a) */
                obj_pose_at(w, o, &rest, vm_now(w, vm->time), &a, &f);
                soft_free(o->soft);
                o->soft = soft_new(&w->ins.model[o->model], (const float (*)[4])rest.m, w->pose,
                                   w->ins.model[o->model].inst[o->inst].traj != NULL);
                /* the reset 0x4b25b0 on its object: +0xa0 = +0xa8 = 0 (never in the pose cache: every clock relinks
                 * it), +0x64 = -1, then slot 3: the presses go to their sectors' heads in the scripts' order of 122
                 * (Level_03's 93..97, 124..128 in slot order, out/b171/py/rtr.py) */
                o->pc_e = 0, o->pc_no = 1, o->pgen = 0;
                obj_clock(w, (int32_t)slot, vm_now(w, vm->time));
            }
            break;
        case 123:   /* [inst, sub, a, b] (0x43a8ba -> slot 6, 0x4b5120): 0 reset, 1 follow object a (B+0x18), 2 push
                     * towards object a (B+0x94; also +8 |= 0x20), 3 parameter set a, 4 parameter a = b. The scripts
                     * send none */
            if (!o->soft) break;
            if (m->args[1] == 0) {
                Mat34 rest;
                int a;
                float f;
                memcpy(rest.m, o->soft->rest, sizeof rest.m);
                obj_pose_at(w, o, &rest, vm_now(w, vm->time), &a, &f);
                soft_reset(o->soft, &w->ins.model[o->model], w->pose);
            } else if ((m->args[1] == 1 || m->args[1] == 2) && m->nargs >= 3 && msg_obj(w, m->args[2])) {
                if (m->args[1] == 1) o->soft->follow = (int32_t)(m->args[2] & 0xffffff);
                else o->soft->target = (int32_t)(m->args[2] & 0xffffff);
            } else if (m->args[1] == 3 && m->nargs >= 3)
                soft_preset(o->soft, (int32_t)m->args[2]);
            else if (m->args[1] == 4 && m->nargs >= 4)
                soft_param(o->soft, m->args[2], (int32_t)m->args[3]);
            break;
        case 90: {   /* [zone, x, kind] (0x43b19b): a camera zone's record (ZoneRec, zones_at) */
            const uint32_t kind = m->nargs >= 3 ? m->args[2] : 5;
            if (kind > 4 || !b || !w->have_vis) break;
            const int32_t target = kind == 0 || kind == 3 ? (int32_t)(m->args[1] & 0xffffff) : b->floor;
            if (target < 0) break;   /* 0x43b239: no floor group under x */
            int k = 0;   /* the same record again changes nothing */
            while (k < w->nzrec && !(w->zrec[k].zone == (int32_t)slot && w->zrec[k].target == target &&
                                     w->zrec[k].kind == kind))
                k++;
            if (k == w->nzrec && k < (int)(sizeof w->zrec / sizeof w->zrec[0]))
                w->zrec[w->nzrec++] = (ZoneRec){ (int32_t)slot, target, kind };
            sc->vis_applied++;
            break;
        }
        case 91: case 92: case 95:
            if (!w->have_vis || !b || o->floor < 0 || b->floor < 0) break;
            if (m->id == 91) vis_hide(&w->vis, o->floor, b->floor);
            else if (m->id == 92) vis_show(&w->vis, o->floor, b->floor);
            else vis_show_one(&w->vis, o->floor, b->floor);
            sc->vis_applied++;
            break;
        }
    }
    eko_msg_reset(vm);
}

static void script_free(Script *sc)
{
    if (sc->w && sc->w->vm == sc->vm) sc->w->vm = NULL;
    if (sc->vm) eko_free(sc->vm);
    free(sc->vm);
    free(sc->code);
    memset(sc, 0, sizeof *sc);
}

/* load the code and run its init; -1 when the code file cannot be run */
/* The SENDNOWs answered at once from inside the run (VM::SetVar 0x4493e0):
 * - 1181 [var] (0x44ad40): var = the difficulty;
 * - 9 [inst, anim, var] (0x43a7d0 case 9, 0x43aab3): var = GetAnimDuration(anim) x 100, truncated; the cutscene of
 *   Level_01 waits a third of that between its clips. An id the instance cannot play logs "L'anim %d n'existe pas
 *   dans cet objet..." and leaves var alone; the original lets anim = nanim through (one past the table), not
 *   followed here;
 * - 482 [obj, n, all] (type 22, the "Collector bonus" list, 0x464e80): n = the bonuses collected (0x558738), all = 1
 *   when that equals the list's count (480 adds, 481 clears) and is not 0 (key_tick, the take's end, adds them).
 *   Level_07's opening waits on it before it makes her run (message 331);
 * - 1175 [var, x] (0x44ad01): var = 0x4841d0(6) on the first table: the action button down, 1 or 0;
 * - 1064 [line, var] (0x44b252 -> 0x471bc0): var = (the voice line's length + 1.5 s) x 100 (src/voice.c) */
static void snd_set_var(void *vm, uint32_t var, int32_t v) { eko_set_var(vm, var, v); }

/* App::EnterLevel 0x4069b1, after the player's init 0x406f40: 0x44a7e0 calls slot 2 of every object of the VM's
 * table whose class kind (slot 8, & 0x1f) is 2. On Level_01 and Level_07 those are the NPCs (vtable 0x4bd7dc, the reset
 * 0x462360) and type 102 (0x4632b0, not ported). The reset takes the height the init's messages gave (sub-id 41), so
 * one flying at height 0 comes down to the floor, and it attaches and shows every NPC, the ones the init's messages
 * hid too (0x46379a, 0x463910). The animation controller's reset and request 0 (0x462377, 0x462384) change nothing
 * before the first step */
static void npc_reset_all(World *w)
{
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++) {
        Obj *o = &w->obj[i];
        if (!o->npc || o->model < 0) continue;
        NpcHost h = { w, 0, NULL };
        if (o->npc->twister) {   /* 0x4632b0 */
            npc_reset_twister(o->npc, npc_floor, &h);
            if (o->sector < 0) obj_attach(w, i);   /* 0x463797 */
            npc_rows(w, o, 0);
            twister_shown(w, o);
            if (w->animlog)
                fprintf(w->animlog, "TWRESET %d %u hid=%d pos=%.9g,%.9g,%.9g\n", w->vm ? w->vm->time : 0, i,
                        o->npc->hidden, o->npc->pos[0], o->npc->pos[1], o->npc->pos[2]);
            continue;
        }
        npc_reset(o->npc, npc_floor, &h);
        npc_rows(w, o, 0);
        int we = wand_find(&w->wand, (int32_t)i);   /* 0x462387: its entry's +0xd = 0, so the wand finds it again */
        if (we >= 0) w->wand.e[we].done = 0;
        o->clear = o->clear_to = 0;   /* 0x463910: the fade snapped to 0 */
        o->gone = 0;
        if (o->sector < 0) obj_attach(w, i);
        if (w->animlog)
            fprintf(w->animlog, "NPCRESET 0 %u %.3f %.3f %.3f %.4f\n", i, o->npc->pos[0], o->npc->pos[1],
                    o->npc->pos[2], o->npc->turn.b);
    }
}

/* message 1100 [var, from, to, kind, n] (0x44adcb -> 0x472ba0): one of the 64 VarInterpolators of [0x5349b4]+0x12c
 * takes var from from to to, at n a second (kind 0) or over n / 100 s with the function kind - 1 (1..3); var = from
 * at once, then each frame's 0x472ca0 (Game::Frame 0x4032c6) sets it to the value, truncated */
static void vip_start(World *w, EkoVM *vm, const EkoMsg *m)
{
    if (m->nargs < 5) return;
    int k = 0;
    while (k < 64 && w->vip[k].on) k++;
    if (k == 64) return;   /* 'Error : No more VarInterpolator !!!' */
    float from[3] = { (float)(int32_t)m->args[1], 0, 0 };
    w->vip[k].on = 1;
    w->vip[k].to[0] = (float)(int32_t)m->args[2], w->vip[k].to[1] = w->vip[k].to[2] = 0;
    w->vip[k].var = m->args[0];
    int kind = (int32_t)m->args[3];
    if (kind == 0)
        cam_interp_start(&w->vip[k].ip, (float)(int32_t)m->args[4], 0, from, w->vip[k].to, 1);
    else if (kind >= 1 && kind <= 3)
        cam_interp_start(&w->vip[k].ip, eko_arg_k(m->args[4], 0.01f), kind - 1, from, w->vip[k].to, 0);
    eko_set_var(vm, m->args[0], (int32_t)m->args[1]);
}

static void script_now(EkoVM *vm, const EkoMsg *m, void *user)
{
    Script *sc = user;
    if (sc->w) msg_check(sc->w, m, vm->time, 1);
    if (m->id == 1100 && sc->w) vip_start(sc->w, vm, m);
    /* the same handlers as when they are sent: MG_01 and MG_06 show and hide object 40 with 30, MG_02 blacks the screen
     * with 1082 as its last fade ends */
    if (m->id == 30 && sc->w) show_msg(sc->w, m);
    if (m->id == 1082 && sc->w && sc->w->in_game) screen_msg(sc->w, m);
    if (m->id == 1181 && m->nargs >= 1) eko_set_var(vm, m->args[0], sc->difficulty);
    /* 348 [player, var] (her handler's case 0x45457a): var = _ftol(+0xb84), the mini-game's time. MG_01, 03, 05 and
     * 06 poll it each tick; at 0 she is held and stopped, the time-up dialogue plays and the button's 1076 plays the
     * mini-game again (0x4079f0) */
    if (m->id == 348 && m->nargs >= 2 && sc->w && (int32_t)(m->args[0] & 0xffffff) == sc->w->player_slot)
        eko_set_var(vm, m->args[1], (int32_t)sc->w->mg_time);
    if (m->id == 482 && m->nargs >= 3 && sc->w) {   /* type 22's handler 0x464e80 */
        World *w = sc->w;
        const Obj *o = msg_obj(w, m->args[0]);
        if (o && o->type == 22) {
            eko_set_var(vm, m->args[1], w->key_got);
            eko_set_var(vm, m->args[2], w->nkey == w->key_got && w->nkey != 0);
        }
    }
    if (m->id == 1175 && m->nargs >= 1)
        eko_set_var(vm, m->args[0], sc->w ? input_active(&sc->w->in, ACT_JUMP) : 0);
    /* 110 [inst] (the base handler 0x43a7d0's case 0x43aa9b, which the classes' handlers fall back to): VM::CancelDelays
     * 0x449e40 on the instance's object. A cutscene skipped with the button (1175, global 1 = 99) sends it to itself
     * first, so the DELAYs of the lines it had queued (the next 1061, 373) never run */
    if (m->id == 110 && m->nargs >= 1 && sc->w && msg_obj(sc->w, m->args[0])) eko_cancel_delays(vm, m->args[0]);
    if (m->id == 1701) snd_script(m->id, m->args, m->nargs, NULL, vm, snd_set_var);   /* a voice into var */
    if (m->id == 1064 && m->nargs >= 2 && sc->w) {   /* [line, var] (0x44b252 -> 0x471bc0) */
        VoiceHost vh = voice_host(sc->w);
        voice_len(&sc->w->voice, &vh, m->args[0], (int32_t)(m->args[1] & 0xffffff));
    }
    if (m->id == 9 && m->nargs >= 3 && sc->w && sc->w->astate) {
        World *w = sc->w;
        uint32_t slot = m->args[0] & 0xffffff;
        const Obj *o = w->obj && slot < w->ins.nslots ? &w->obj[slot] : NULL;
        if (!o || o->model < 0) return;
        const InsAnimState *st = &w->astate[o->model][o->inst];
        const InsModel *md = &w->ins.model[o->model];
        int a = (int)m->args[1];
        if (a < 0 || !anim_valid(st, md, a)) return;
        eko_set_var(vm, m->args[2], (int32_t)((double)anim_len(st, md, a) * 100.0));   /* x87: no float rounding */
    }
}

static int script_start(World *w, Script *sc, const wchar_t *gamedir, const wchar_t *level, int difficulty)
{
    wchar_t path[MAX_PATH * 2];
    char err[256];
    size_t size;
    memset(sc, 0, sizeof *sc);
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\code", gamedir, level);
    path[MAX_PATH * 2 - 1] = 0;
    sc->code = level_read_file(path, &size, err, sizeof err);
    sc->vm = sc->code ? calloc(1, sizeof *sc->vm) : NULL;
    if (!sc->vm || eko_load(sc->vm, sc->code, size)) {
        if (sc->vm && !sc->vm->w) free(sc->vm), sc->vm = NULL;
        script_free(sc);
        return -1;
    }
    sc->difficulty = difficulty;
    sc->w = w;
    w->vm = sc->vm;
    sc->vm->on_now = script_now;
    sc->vm->user = sc;
    crt_srand(1);   /* LoadLevel 0x406760 */
    sc->vm->time = 0;
    eko_init_pass1(sc->vm);
    eko_msg_reset(sc->vm);
    while (eko_init_next(sc->vm)) script_drain(w, sc);
    player_begin(w);   /* after the init script (0x44b6a0 -> 0x450c40), before the first tick's messages */
    npc_reset_all(w);
    player_volumes(w, sc->vm, 0);   /* her first frame: the level's "confirm" screen, before the first tick */
    return 0;
}

/* the ticks up to time t (1/100 s) */
#define VM_FIRST_JUMP 10   /* the VM's first tick after time 0: the first frame's dt, 0.1 s, times 100 */
static void tick_list(World *w);

/* --vm-gaps FILE: lines "A B" (or tools/vmtrace.py's "# GAP A B"): the original's run ticked its VM at A and next at B.
 * Its long frames (the music's start, 0.06 to 0.11 s, docs/SOUND.md §5; the tracer's breakpoints) make the next
 * frame's dt jump, and a thread waiting for a time in between wakes at B (docs/VM.md §5, the stalls). The first
 * frame's 0 -> 10 is the viewer's own (script_run) and is left out. Returns -1 when the file cannot be read */
static int vm_gaps_load(World *w, const wchar_t *path)
{
    FILE *f = _wfopen(path, L"r");
    if (!f) return -1;
    char ln[256];
    int cap = 0;
    while (fgets(ln, sizeof ln, f)) {
        const char *s = strstr(ln, "GAP");
        int32_t a, b;
        if (sscanf(s ? s + 3 : ln, "%d %d", &a, &b) != 2) continue;
        if (a == VM_FIRST_JUMP && b == a) w->twice10 = 1;   /* tools/vmtrace.py twice_at_10 */
        if (a < VM_FIRST_JUMP || b <= a + 1) continue;
        if (w->ngap == cap) {
            cap = cap ? cap * 2 : 64;
            int32_t (*g)[2] = realloc(w->gap, (size_t)cap * sizeof *g);
            if (!g) break;
            w->gap = g;
        }
        w->gap[w->ngap][0] = a, w->gap[w->ngap][1] = b;
        w->ngap++;
    }
    fclose(f);
    return 0;
}

/* --vm-frames FILE: the original's frames, one line "T dt" each, in order (tools/vmtrace.py frame_args): T the VM time
 * it ran under, which is also the tick that ends it (Game::VMFrame 0x402600 ticks at the time the frame before set),
 * dt App::UpdateTime's (0x402470: +0x28). The lines from the frame that closes page 0x20 (or the load's frame) on: its
 * frames last the machine's 0.006 to 0.008 s, one or two a VM time, and the tracer's long ones skip times (docs/VM.md
 * §5), so what counts a frame's dt crosses its thresholds in other frames than the viewer's whole ticks (Level_03's
 * jumps, PLAYER_MOVE.md §8). The viewer runs them in the original's order: frame k under its label T(k), after the
 * tick that ended frame k - 1, at T(k - 1), so a time with two frames ticks twice and a time with none is not ticked
 * (as a --vm-gaps gap). Under page 0x20 the frame that closes the page is the viewer's frame_x, with that frame's dt
 * and her moves off (the page's bit at its UpdateTime), run before the tick at 0 that ends it, and the second frame
 * comes after that tick with no tick of its own; on the Garden, MG_01 and MG_06 the viewer's ticks 1..9 are the load's
 * frame and frame_x is the second. Lines "P dt n" (since step 188) are the frames before the tick at 0: the load's,
 * page 0x20's and the one that closes it, with the clock's dt and the panel's draws in each (page_frames). Past the
 * last frame the viewer's own 0.01 s frames go on. by_label (--vm-frames-label, a test) ticks before each frame at
 * its own label, as the viewer's own frame T follows its tick at T. Returns -1 when the file cannot be read */
static int vm_frames_load(World *w, const wchar_t *path, int by_label)
{
    FILE *f = _wfopen(path, L"r");
    if (!f) return -1;
    char ln[256];
    int cap = 0, n = 0;
    int32_t *t = NULL;
    float *d = NULL, *c = NULL;
    long long *sd = NULL;
    w->vf_x = -1.0f;
    w->vf_x_clock = -1.0f;
    w->vf_x_seed = -1;
    while (fgets(ln, sizeof ln, f)) {
        int32_t a;
        float b, k = -1.0f;
        unsigned u = 0;
        int pn = 0;
        if (ln[0] == 'P' && sscanf(ln + 1, "%f %d", &b, &pn) >= 1 && b >= 0.0f) {   /* a page frame (vp) */
            void *v2 = realloc(w->vp, (size_t)(w->nvp + 1) * sizeof *w->vp);
            if (v2) w->vp = v2, w->vp[w->nvp].dt = b, w->vp[w->nvp].panel = pn, w->nvp++;
            continue;
        }
        int m = sscanf(ln, "%d %f %f %u %d", &a, &b, &k, &u, &pn);
        if (m < 2 || !(b >= 0.0f)) continue;
        if (a < VM_FIRST_JUMP) {   /* the frame that closes the page, or the load's */
            if (!n)
                w->vf_x = b, w->vf_x_clock = k, w->vf_x_seed = m >= 4 ? (long long)u : -1, w->vf_x_panel = m == 5 ? pn : 0;
            continue;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 1024;
            int32_t *t2 = realloc(t, (size_t)cap * sizeof *t);
            if (t2) t = t2;
            float *d2 = realloc(d, (size_t)cap * sizeof *d);
            if (d2) d = d2;
            float *c2 = realloc(c, (size_t)cap * sizeof *c);
            if (c2) c = c2;
            long long *s2 = realloc(sd, (size_t)cap * sizeof *sd);
            if (s2) sd = s2;
            if (!t2 || !d2 || !c2 || !s2) break;
        }
        t[n] = a, d[n] = b, c[n] = k, sd[n] = m >= 4 ? (long long)u : -1, n++;
    }
    fclose(f);
    if (n > 0 && (w->vf = malloc((size_t)n * sizeof *w->vf)) != NULL) {
        for (int j = 0; j < n; j++)
            w->vf[j].t = t[j], w->vf[j].tick = by_label ? t[j] : j ? t[j - 1] : -1, w->vf[j].dt = d[j],
            w->vf[j].clock = c[j], w->vf[j].seed = sd[j];
        w->nvf = n, w->vfi = 0, w->vf_cur = -1;
    }
    free(t);
    free(d);
    free(c);
    free(sd);
    return 0;
}

/* the draws of the CRT's LCG (crt_rand) from seed a to seed b: > 0 when b is that many draws after a, < 0 before it,
 * 0 equal; LONG_MIN past 100,000 either way */
static long vf_draws(uint32_t a, uint32_t b)
{
    uint32_t x = a, y = b;
    for (long k = 0; k <= 100000; k++) {
        if (x == b) return k;
        if (y == a) return -k;
        x = x * 214013u + 2531011u, y = y * 214013u + 2531011u;
    }
    return LONG_MIN;
}

/* --vm-frames with seeds, as the VM's tick at t starts: the original's holdrand at its own tick at t (orig; -1 = none).
 * The tick at 0 (first) takes it: page 0x20's frames draw a machine-timed count of rand() (its panel), and the load's
 * frame what the original's load drew, so from there the two streams start equal (VFSEED: the port's seed, the
 * original's, the draws between). Later ticks only check it (VFRAND at each tick whose seed differs: the draws the
 * port made more, + , or fewer, -), as a run that parts shows where; --vm-frames-reseed (a test) takes it at every
 * tick, so each VFRAND line is a frame of its own that draws another count */
static void vf_seed(World *w, int32_t t, long long orig, int first)
{
    if (orig < 0) return;
    uint32_t port = crt_rand_seed();
    long dn = vf_draws((uint32_t)orig, port);
    if (first) {
        if (w->animlog) fprintf(w->animlog, "VFSEED %d %u %u %ld\n", t, port, (uint32_t)orig, dn);
        crt_srand((uint32_t)orig);
        return;
    }
    if (port == (uint32_t)orig) return;
    if (w->animlog && (w->vf_reseed || !w->vf_nrand)) fprintf(w->animlog, "VFRAND %d %u %u %ld\n", t, port, (uint32_t)orig, dn);
    w->vf_nrand++;
    if (w->vf_reseed) crt_srand((uint32_t)orig);
}

/* --vm-frames: the time t (after the tick at 10) has no frame of the original's after it, so no tick */
static int vf_skip(const World *w, int32_t t)
{
    return w->nvf && t > VM_FIRST_JUMP && w->vfi < w->nvf && w->vf[w->vfi].t > t;
}

/* --vm-gaps at time t: -1 inside a gap (A < t < B), where the original had no frame and no tick; B - A at its start
 * A; else 0. So the threads that wait for a time up to B wake at B's tick */
static int vm_gap(const World *w, int32_t t)
{
    for (int k = 0; k < w->ngap; k++) {
        if (t == w->gap[k][0]) return w->gap[k][1] - w->gap[k][0];
        if (w->gap[k][0] < t && t < w->gap[k][1]) return -1;
    }
    return 0;
}

/* the VM's tick after the one at t */
static int32_t vm_next_tick(const World *w, int32_t t)
{
    if (w->nvf && t >= VM_FIRST_JUMP && w->vf_cur + 1 < w->nvf) return w->vf[w->vf_cur + 1].t;   /* --vm-frames */
    int g = vm_gap(w, t);
    return g > 0 ? t + g : t + 1;
}

/* The dt of the frame after the tick at t. Game::VMFrame (0x402600) ends a frame: it ticks at the time the frame
 * before set, then sets the time from this frame's clock (docs/VM.md §5). So the frame between the ticks T(i-1) and
 * T(i) has the dt T(i+1) - T(i): traced on Level_07 (the wall clock of vmtrace.py's TICK lines), the frame after the
 * tick at 58 starts the music and lasts 0.08 s, the next one takes it as its dt (the eye moves 49, her walk 38) and
 * ticks at 59, the one after that ticks at 68. The viewer runs that long frame after its tick at 58: its walk, timers,
 * the 2DCAMERA's one turn and her walk of the scripts' 331 (sent once a tick) over (68 - 59) / 100 s. The frame
 * between the ticks at 0 and 10 (script_run, vm_frame_x_dt) either was the long one, or ticked at 10 and set 10 again
 * (twice10): then the frame after the viewer's tick at 10 is the original's second at 10, and a gap from 10 is its
 * dt. 0.01 s without --vm-gaps */
static float vm_frame_dt(const World *w, int32_t t)
{
    if (!w->ngap || t < VM_FIRST_JUMP) return 0.01f;
    int32_t n1 = vm_next_tick(w, t), n2 = vm_next_tick(w, n1), d = n2 - n1;
    if (t == VM_FIRST_JUMP && w->twice10) d += n1 - t - 1;
    return d == 1 ? 0.01f : (float)d * 0.01f;
}

/* The dt of the frame between the ticks at 0 and 10 (script_run). Traced per frame on Level_02 (App::UpdateTime's dt
 * and clock with vmtrace's ticks; docs/VM.md 5): the frame that closes page 0x20 ticks at 0 with the clock still at the
 * load's 0.1 s, the next one lasts the machine's 0.0069 s (0.0061 .. 0.0084 on MG_03, Level_07) and ticks at 10, and
 * the VM ticks at 10 again at the end of the frame after it (0, 10, 10, 15 under the tracer). On other runs that frame
 * is itself the tracer's long one (MG_01: 0, 10, 14; Level_08: 0, 10, 11). With --vm-gaps' "10 10" (twice10) the
 * first: 0.007 s; else the jump from 10 its tick sets, a tick's 0.01 s without --vm-gaps */
static float vm_frame_x_dt(const World *w)
{
    if (w->twice10) return 0.007f;
    return (float)(vm_next_tick(w, VM_FIRST_JUMP) - VM_FIRST_JUMP) * 0.01f;
}

/* The second loop of the walk 0x402990 (0x4029f6): slot 3 of each listed object whose cull passed (+8 bit 0x80), in
 * the list's order, but for the objects whose slot 8 has kind 1 (her and her instances, which her update poses). The
 * pickups' slot 3 is a stub (0x402ff0: types 20, 21, 23..26). Through the clock (obj_clock): an object the list's
 * cull already posed in this frame is not posed again; the others move to their sectors' heads in the list's order,
 * which keeps a sector's order, where the cull's walk reverses it */
static void walk_pose(World *w, float now)
{
    for (uint32_t i = 0; w->obj && i < w->nlisted; i++) {
        Obj *o = &w->obj[w->listed[i]];
        if (!o->drawn || o->model < 0 || (o->type == 1 && w->listed[i] == w->player_slot)) continue;
        if (slot3_stub(o->type)) continue;
        if (is_cloud(o->type)) cloud_tap(w, w->listed[i]);   /* 0x402a48: a cloud's slot 3 (1) counts */
        obj_clock(w, w->listed[i], now);
    }
}

/* The clock of a frame: its VM time. The frame between the ticks at 0 and 10 (frame_x) runs at 10 as the next one
 * does, where the original's clocks differ (0.1 s plus that frame's dt, then plus the next one's): it takes a quarter
 * tick less, so the tests of a clock against the frame's (a blend started this frame 0x442390, the sync 0x435ce0, the
 * blend's weight) see two frames, and its logs still round to 10 */
static float frame_now(const World *w, const Script *sc)
{
    /* --vm-frames: a later frame after a tick at the same time is half its predecessors' dt on, within the tick's
     * rounding as the frame_x's quarter tick */
    if (w->clock >= 0) return w->clock;   /* the original's own clock */
    return (float)sc->vm->time * 0.01f - (w->frame_x ? 0.0025f : 0.0f) + (w->vf_off < 0.009f ? w->vf_off : 0.009f) * 0.5f;
}

/* The end of the camera feed 0x44bc40 (0x44c83c..0x44c9f8), after the cameras ran (0x40c300): a ray (0x416410, mask -1)
 * from her camera's eye (0x40c070 on her slot 0xd4's, (0, 0, 0) before its first motion) pushed back 50 units, to
 * her +0xc plus 100 times her +0x4c (her up, (0, 1, 0)), every frame while there is a player. It poses what it tests
 * (slot 3 when stale: Level_04's 261). When it hits an object (type 3) whose class word has 0x1000 (message 1201's
 * flag 4), that object's slot 31 0x4568f0 holds it: +0x15c = 4, 0x4568c0(0.75, 0), +0x160 = +0x161 = 1, so it
 * fades toward 0.75 while the ray keeps hitting it, and back to 0 at 4 per s the frame after (clear_step).
 * out/b172/py/fray.py logs the original's (FRAY, FHIT, FHOLD); --anim-log the port's */
static void feed_ray(World *w, Script *sc)
{
    if (w->player_slot < 0 || !w->obj) return;
    static const float origin[3] = { 0, 0, 0 };
    const float *e = cam_live(&w->camera) ? cam_cur(&w->camera)->eye : origin;
    const float *f = w->player.pos;
    const float B[3] = { f[0], f[1] + 100.0f, f[2] };   /* her +0x4c x 100 (0x4bb258) */
    float d[3] = { B[0] - e[0], B[1] - e[1], B[2] - e[2] };
    float l1 = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]) + 50.0f;
    float l2 = sqrtf((d[2] * d[2] + d[1] * d[1]) + d[0] * d[0]);
    if (l2 > 0) {
        float inv = 1.0f / l2;
        for (int k = 0; k < 3; k++) d[k] = d[k] * inv;
    }
    const float s = -l1;
    const float A[3] = { d[0] * s + B[0], d[1] * s + B[1], d[2] * s + B[2] };
    GelRay r;
    ray_test(w, A, B, frame_now(w, sc), &r);
    int held = -1;
    if (r.type == 3 && r.inst < w->ins.nslots) {
        Obj *o = &w->obj[r.inst];
        if (o->type != 0xFFFFFFFFu && (o->cword & 0x1000)) {
            o->clear_rate = 4, o->clear_to = 0.75f;
            o->hold0 = o->hold1 = 1;
            held = (int)r.inst;
        }
    }
    if (w->animlog && w->feed_log)
        fprintf(w->animlog, "FRAY %d %.4f %.4f %.4f %.4f %.4f %.4f %d %.5f %d %d\n", sc->vm->time, A[0], A[1], A[2],
                B[0], B[1], B[2], r.type, r.frac, r.type == 3 ? (int)r.inst : -1, held);
}

/* The cameras' step of a frame (0x4025d0, after the players' update and before the list): see script_run. paused:
 * a frame under page 0x20 (App+0x190 bit 8), whose cameras run with dt 0 (docs/VM.md §5) */
static void cam_frame(World *w, Script *sc, int paused)
{
    if (paused || sc->vm->time >= VM_FIRST_JUMP - 1) {   /* 0x4025d0 after the player's update 0x4028b0, which ends
         * with her slot 4 (the +0x2d0 the cameras read): 0x44bc40 feeds the follow camera her facing, then
         * 0x40c300 runs the cameras. Ticks 1..9 are the original's first frame (above), so the cameras run
         * once, at 9, over its 0.09 s: the 2DCAMERA turns once a frame, whatever its length (CAMERA.md §4.2).
         * Under page 0x20 tick 9 is the frame that closes the page, the machine's (a tick) */
        /* --vm-frames under page 0x20: the frame that closes the page is the file's first (frame_p, with its dt), so
         * tick 9 is one more of the page's frames, with dt 0 (MG_05's circle: its radius 300 + 450 x that frame's
         * and the next one's dt at 10, camcmp's CAMX) */
        const int page9 = w->nvf && w->page20 && w->vf_x >= 0 && w->first_frame;
        const float cdt = paused || page9 ? 0.0f : sc->vm->time < VM_FIRST_JUMP && !w->page20 ? (VM_FIRST_JUMP - 1) * 0.01f
                                                                                               : w->fdt;
        CamHost ch = cam_host(w);
        player_cam_target(w, frame_now(w, sc), 1);   /* her slot 4 from 0x4028b0, after her update */
        if (w->player_slot >= 0) {
            const Player *p = &w->player;
            float ax[3] = { p->face[0] * -1.0f, p->face[1] * -1.0f, p->face[2] * -1.0f };   /* her +0x40 */
            float st[4];
            for (int k = 0; k < 4; k++)   /* 0x4841d0 then 0x4842a0 of 0x16..0x19 */
                st[k] = input_active(&w->in, ACT_RSTICK + k) ? input_value(&w->in, ACT_RSTICK + k) : 0;
            cam_feed(&w->camera, cdt, p->face, p->reverse, p->half_turn, ax, st, w->cam_stick);   /* +0x134 */
        }
        cam_refresh(w, &w->camera);
        w->cam_now = frame_now(w, sc);
        cam_tick(&w->camera, &ch, cdt);
        if (w->animlog) {
            cam_log(&w->camera, w->animlog, sc->vm->time);
            if (w->cam_logx) cam_logx(&w->camera, w->animlog, sc->vm->time, cdt);
            if (w->cam_stick != w->cam_stick_log)   /* STICK t on: the feed's +0x78, when it changes */
                fprintf(w->animlog, "STICK %d %d\n", sc->vm->time, w->cam_stick), w->cam_stick_log = w->cam_stick;
        }
    }
    feed_ray(w, sc);
}

/* Game::Frame 0x403228, after its VMFrame: App+0x17c counts the frames down (page 0x20's confirm sets 5, 0x40818d);
 * at 0 the character the page showed is put on (0x451ba0 on the player, slot 0: friend_wear; the HUD's icon
 * follows). Its end points her face (+0xc58, 0x47c640) and her controller's +0x54 at the one worn,
 * then drops the controller's request (slot 6, 0x451ccb): what her update posts next starts again, with sync
 * (Level_03 in the frame of 0.18 s: 20, clip 1005, restarts from 0, as the original's ANIMX) */
static void char_tick(World *w)
{
    if (w->char_wait <= 0 || --w->char_wait) return;
    if (w->player_slot >= 0 && w->obj[w->player_slot].ctl) {
        AnimCtl *c = w->obj[w->player_slot].ctl;
        c->nreq = 0, c->hold = 0, c->cur = -1;
    }
    w->outfit = menu_character(&w->menu);
    say(L"character %d (0x451ba0)\n", w->outfit);
    friend_wear(w);
}

/* Game::Frame 0x403000 after the VM tick that ended the last frame (script_run), with w->fdt its dt */
/* 0x467ba0(her, 17e6) on the active lock (0x467cc0): of its entries not done, the collector attached (+0x18 != -1)
 * whose floor group sees hers (the .vis table, as 0x414710 and co. keep it) and nearest to her, its squared distance
 * ((dz dz + dy dy) + dx dx, in floats) below 17e6; NULL = none */
static const Obj *keyfinder_key(World *w, const float me[3])
{
    int k = 0;
    while (k < w->nklock && !w->klock[k].active) k++;
    if (k == w->nklock || w->klock[k].n < 1) return NULL;
    int32_t pf = w->have_vis ? gel_floor_group(&w->gel, me, NULL) : 0;   /* her +0x18, re-celled at her +0xc */
    const Obj *key = NULL;
    float best = 17000000.0f;   /* 0x4b81b320 */
    for (int i = 0; i < w->klock[k].n; i++) {
        int32_t cs = w->klock[k].e[i].collector;
        if (w->klock[k].e[i].done || cs < 0 || (uint32_t)cs >= w->ins.nslots) continue;
        const Obj *c = &w->obj[cs];
        if (c->floor == -1) continue;
        if (w->have_vis && (pf < 0 || (uint32_t)c->floor >= w->vis.ngroup || (uint32_t)pf >= w->vis.ngroup ||
                            w->vis.table[(uint32_t)c->floor * w->vis.ngroup + (uint32_t)pf] != 1))
            continue;
        float p[3];
        obj_at(w, c, p);
        float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2];
        float zz = dz * dz, yy = dy * dy, s = zz + yy, xx = dx * dx;
        float d2 = s + xx;
        if (d2 < best && 17000000.0f > d2) best = d2, key = c;
    }
    return key;
}

/* 0x459250, the KeyFinder (difficulty 0; docs/HUD.md §7), from the HUD's frame 0x458da0: state 0 while
 * keyfinder_key finds a collector, else 2 (a state 0 becomes 2; 0x459230 starts it at 2). In state 0: d = her
 * distance to it; its point on camera 0's screen (0x413790, 0..1, with no test of the side) minus (0.5, 0.5),
 * normalized; both negated when it is behind the camera (the eye to it against the view's third row), then y
 * negated. The alpha by d: 0 from 4000 (and state 2), (4000 - d) x 0.002 above 3500, 1 down to 1500, (d - 1000) x
 * 0.002 above 1000, 0 below (no dot); at 1000, 0 and state 2. The angle: _CIacos(x) / 2 pi x 512 rounded (fistp),
 * 512 - that for y < 0. The blink's clock +0x3c += dt; past 0.1 with an alpha above 0.001 the lit arrow moves on
 * (0, 1, 2) and the clock restarts. --anim-log: KEYF t state d x y angle alpha blink */
static void keyfinder_tick(World *w, int32_t t)
{
    Hud *h = &w->hud;
    const Obj *pl = w->player_slot >= 0 ? &w->obj[w->player_slot] : NULL;
    float me[3] = { 0, 0, 0 };
    if (pl) obj_at(w, pl, me);
    const Obj *key = pl ? keyfinder_key(w, me) : NULL;
    if (!key) {
        if (h->kf_state == 0) h->kf_state = 2;
    } else
        h->kf_state = 0;
    h->kf_draw = 0;
    if (h->kf_state == 2) return;
    float a = 0, d = 0;
    int close = 0;
    if (h->kf_state == 1) {   /* the fade (nothing sets state 1) */
        h->kf_fade -= w->fdt;
        if (h->kf_fade <= 0) h->kf_state = 2;
        else a = h->kf_fade * 3.3333333f;   /* 0x4bd3cc */
    } else if (h->kf_state == 0) {
        if (!cam_live(&w->camera)) return;
        float tp[3];
        obj_at(w, key, tp);
        float dx = me[0] - tp[0], dy = me[1] - tp[1], dz = me[2] - tp[2];
        float zz = dz * dz, yy = dy * dy, s = zz + yy, xx = dx * dx;
        d = sqrtf(s + xx);
        /* 0x413790(0, key +0xc): camera 0's holder, as mh_project, without its test of the side */
        const CamHolder *ch = cam_cur(&w->camera);
        float e[3] = { tp[0] - ch->eye[0], tp[1] - ch->eye[1], tp[2] - ch->eye[2] };
        float r[3], u[3], fw[3];
        camera_axes(atan2f(ch->f[0], ch->f[2]), asinf(ch->f[1] > 1 ? 1 : ch->f[1] < -1 ? -1 : ch->f[1]), r, u, fw);
        float x = e[0] * r[0] + e[1] * r[1] + e[2] * r[2], y = e[0] * u[0] + e[1] * u[1] + e[2] * u[2];
        float z = e[0] * fw[0] + e[1] * fw[1] + e[2] * fw[2];
        float tx, ty;
        box_tan(w, ch->fov, &tx, &ty);   /* the arrows' circle is in the HUD's middle */
        float sx = 0.5f, sy = 0.5f;
        if (z != 0 && tx > 0) sx = (x / (z * tx) + 1) * 0.5f, sy = (1 - y / (z * ty)) * 0.5f;
        float kx = sx - 0.5f, ky = sy - 0.5f;
        float vv = ky * ky, uu = kx * kx, len = sqrtf(vv + uu);
        if (len > 0) {
            float rl = 1.0f / len;
            kx *= rl, ky *= rl;
        }
        float fz = fw[2] * e[2], fy = fw[1] * e[1], fx = fw[0] * e[0];
        float side = fz + fy;
        side += fx;
        if (side < 0) kx = -kx, ky = -ky;
        ky = -ky;
        h->kf_x = kx, h->kf_y = ky;
        if (d < 4000.0f) {   /* 0x4bc064 */
            if (d > 3500.0f) a = (4000.0f - d) * 0.002f;   /* 0x4bd4e8, 0x4bb290 */
            else if (!(d < 1500.0f)) a = 1;   /* 0x4bb26c */
            else if (d > 1000.0f) a = (d - 1000.0f) * 0.002f;   /* 0x4bbe20 */
            else if (d < 1000.0f) close = 1;
            else h->kf_state = 2;
        } else
            h->kf_state = 2;
        if (a > 1) a = 1;
        if (a < 0) a = 0;
    }
    if (a > 1) a = 1;
    float ang = (float)(x87_acos(h->kf_x) * (double)0.15915494f) * 512.0f;   /* 0x4bc150, 0x4bd4ac */
    int32_t angle = (int32_t)lrintf(ang);
    if (h->kf_y < 0) angle = 512 - angle;
    h->kf_t += w->fdt;
    if (a > 0.001f && h->kf_t > 0.1f) {   /* 0x4bbe94, 0x4bb240 */
        if (++h->kf_blink > 2) h->kf_blink = 0;
        h->kf_t = 0;
    }
    h->kf_a = a, h->kf_angle = angle, h->kf_close = (uint8_t)close, h->kf_draw = 1;
    if (w->animlog)
        fprintf(w->animlog, "KEYF %d %d %.3f %.5f %.5f %d %.4f %d\n", t, h->kf_state, d, h->kf_x, h->kf_y, angle, a,
                h->kf_blink);
}

/* 0x456790: an object on the reset list (room for 1024: "Liste des instances de jeu a reseter trop petite.") */
static void reset_add(World *w, uint32_t slot)
{
    if (w->nreset < 1024) w->reset[w->nreset++] = (int32_t)slot;
}

/* slot 2 of an object on the reset list: type 20's 0x465350 (the base reset 0x456840: +0x78 = 0, the message mask's
 * bit 8 cleared; +0x178, +0x18c, +0x190 = 0, back to +0x198, its place at the init 0x4653d0, re-celled, and off the
 * list of the seeds taken, whose count drops), type 22's 0x464cf0 (a take cut short) and type 320's 0x45cf70
 * (swarm_stop) */
static void obj_reset(World *w, EkoVM *vm, uint32_t slot)
{
    if (slot >= w->ins.nslots) return;
    Obj *o = &w->obj[slot];
    if (o->type == 20 && o->model >= 0) {
        eko_msgmask_clear(vm, slot, 8);
        o->clear = o->clear_to = 0;
        o->seed.fly = 0, o->seed.left = 0, o->seed.step = 0;
        memcpy(o->seed.pos, w->ins.model[o->model].inst[o->inst].pos, sizeof o->seed.pos);
        seed_place(w, o);
        obj_detach(w, slot);
        obj_attach(w, slot);
        for (int32_t i = 0; i < w->coll.count && i < COLLECT_MAX; i++)
            if (w->coll.list[i] == (int32_t)slot) {
                w->coll.list[i] = w->coll.list[w->coll.count - 1 < COLLECT_MAX ? w->coll.count - 1 : COLLECT_MAX - 1];
                w->coll.count--;
                break;
            }
    } else if (o->type == 22) {   /* 0x464cf0: the base reset 0x456840, +0x178 = 0, slot 29 (0, 1), slot 28 (2) */
        eko_msgmask_clear(vm, slot, 8);
        o->pick_clock = 0;
        o->clear = o->clear_to = 0;
        o->clear_rate = 2.0f;
    } else if (o->type == 320 && w->swarm.alive) {
        SwarmHost h = swarm_host(w);
        swarm_stop(&w->swarm, &h);
    }
    if (w->animlog) fprintf(w->animlog, "RESET %d %u %d count=%d\n", vm->time, slot, o->type, w->coll.count);
}

/* SaveAuto, 0x451120(inst) from message 1030 (none while she is in state 2): +0x408 = the instance's +0xc; +0x414 =
 * its marker 0's second point minus its first, flat (0x4372c0(1, buf, 0)), or with no marker her facing (0x44caf0);
 * +0x420 = 1; +0x414 normalized (1 / its length, in floats); the snap 0x451690(+0x408, +0x414) moves both onto the
 * Way; then the 2DCAMERA's fields from +4 into +0x424. --anim-log: SAVE t slot pos dir */
static void player_save(World *w, const Obj *so, float now)
{
    Player *p = &w->player;
    if (p->state == 2) return;
    float d[3], p0[3], p1[3];
    obj_at(w, so, w->save_pos);
    if (obj_marker_pts(w, so, now, 0, p0, p1)) {
        d[0] = p1[0] - p0[0], d[1] = 0, d[2] = p1[2] - p0[2];
    } else memcpy(d, p->face, sizeof d);
    w->save_on = 1;
    float l = sqrtf((d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]);
    if (l > 0) {
        float k = 1.0f / l;
        for (int i = 0; i < 3; i++) d[i] = k * d[i];
    }
    player_way_snap(&w->ways, w->save_pos, d);
    memcpy(w->save_dir, d, sizeof d);
    w->save_cam = *cam_follow(&w->camera);
    if (w->animlog)
        fprintf(w->animlog, "SAVE %d %u %.3f %.3f %.3f %.5f %.5f %.5f\n", w->vm ? w->vm->time : 0,
                (uint32_t)(so - w->obj), w->save_pos[0], w->save_pos[1], w->save_pos[2], d[0], d[1], d[2]);
}

/* her loss, 0x453890(kind) (her vtable +0xc8): nothing while one runs (+0x2e8) or the front end is up (0x407e50:
 * App+0x190 bit 0x20, not ported). +0x300 = 3; kind 1 (message 1020): 0.5, the jumper's drop 0x44d030(0) (nothing
 * while she falls) and the contact's reset 0x4b6aa0. (Kinds 2 to 4, from her update with +0x290 spent, a hurt of
 * kind 4 and type 102's 0x463ae0, are not reached in the port.) Then +0x290 = +0x2f0 = 0, +0x2e8 = kind, her
 * controller's slot 6, sounds 0x17 and 0x6e, and state 2. --anim-log: LOSS t kind */
static void player_loss(World *w, int32_t kind)
{
    Player *p = &w->player;
    if (p->loss_kind) return;
    p->loss_t = 3.0f;
    if (kind == 1) {
        p->loss_t = 0.5f;
        player_jump_drop(p, 0);
        plat_reset(&w->plat);
    }
    if (kind == 4 && p->tw_obj >= 0 && w->obj[p->tw_obj].npc) {   /* 0x453a83: the spin about the whirlwind */
        const float *W = w->obj[p->tw_obj].npc->pos;
        p->tw_face = npc_heading_of(p->face);   /* 0x44caf0, 0x4474e0 */
        p->tw_spin = 3.0f;
        p->tw_rise = 0;
        float dx = p->pos[0] - W[0], dz = p->pos[2] - W[2];
        p->tw_orb_v = 1.0f;
        p->tw_r = sqrtf((float)(dz * dz) + (float)(dx * dx));
        p->tw_orb = npc_heading(W, p->pos);     /* 0x447450 */
        static const uint32_t a[5] = { 0, 3, 1, 1, 0 };   /* 560 [cam, 3, 1, 1, 0] (0x40d260) */
        CamHost ch = cam_host(w);
        cam_msg(&w->camera, &ch, 560, a, 5);
        if (w->animlog)
            fprintf(w->animlog, "TWLOSS %d obj=%d face=%.9g r=%.9g orb=%.9g\n", w->vm ? w->vm->time : 0, p->tw_obj,
                    p->tw_face, p->tw_r, p->tw_orb);
    }
    p->loss_kind = kind;
    Obj *o = &w->obj[w->player_slot];
    if (o->ctl) o->ctl->nreq = 0, o->ctl->hold = 0, o->ctl->cur = -1;
    snd_event(0x17, NULL, NULL);
    snd_event(0x6e, NULL, NULL);
    player_set_state(p, 2);
    if (w->animlog) fprintf(w->animlog, "LOSS %d %d\n", w->vm ? w->vm->time : 0, kind);
}

/* the respawn, from the controller's state 2 when its clock is out: 0x453bb0 (she leaves every volume 0x449730, the
 * message mask's bit 1 set 0x4495a0, +0x2f4 = 2), the reset list's walk 0x456740 (slot 2 of each, then its delays
 * dropped 0x449e40; the list emptied), 0x459fe0 (the active entries of the pool at 0x5451b8: its manager is not
 * ported), the NPCs' reset 0x44a7e0, and her start 0x44b760(0): the controller's state 0 with 1 s, her restart
 * 0x450cb0(0), the HUD's 0x457b30 (the KeyFinder's state 2, 0x459230), 0x487a50 (the pool's 0x48d630 calls each live
 * entry's +0x18, which no take sets, so every particle lives on; [0x5cafe8]++; 0x4902e0 stops sound event 0x61 and
 * clears the flags 0x5cdab4, 0x5cdac8, 0x5cdac4 of 0x48f8e0, not ported), the camera feed's stick switch 0x44b7b2,
 * the voice controller's reset 0x471880, the stream's stop with +0x11 (0x44b846) and
 * the swarm's slot 2 ([0x558654]). --anim-log: RESPAWN t */
static void player_respawn(World *w, Script *sc)
{
    EkoVM *vm = sc->vm;
    if (w->animlog) fprintf(w->animlog, "RESPAWN %d n=%d\n", vm->time, w->nreset);
    eko_actor_leave_all(vm, w->player_id);
    eko_msgmask_set(vm, w->player_id, 1);
    w->player.lost_mark = 2;
    for (int i = 0; i < w->nreset; i++) {
        obj_reset(w, vm, (uint32_t)w->reset[i]);
        eko_cancel_delays(vm, (uint32_t)w->reset[i]);
    }
    w->nreset = 0;
    npc_reset_all(w);
    w->lose_state = 0, w->lose_clock = 1.0f;
    player_restart(w);
    w->hud.kf_state = 2;
    if (w->part) part_blots_reset(w->part, 1);   /* 0x4902e0 */
    else snd_event_stop(0x61, NULL);
    w->cam_stick = 1;
    voice_reset_all(w);   /* 0x471880 */
    if (w->vm11) {
        w->vm11 = 0;
        snd_voice_stop(0);
        snd_music_duck(1.0f, 0.5f);
    }
    if (w->swarm.alive) {
        SwarmHost h = swarm_host(w);
        swarm_stop(&w->swarm, &h);
    }
    if (w->sbird.slot >= 0) {   /* 0x44b88d: [0x545184]'s slot 2 */
        SplatHost h = sbird_host(w);
        sbird_stop(&w->sbird, &h);
    }
}

/* 0x44baf0 for player 0, each frame with its dt: state 0 counts the clock down to 0 or below, then state 1; state 1
 * waits for her state 2 (her +0xb8, 0x453ba0), then state 2 with the clock = her +0x300, the fade (type 210's
 * 0x45bd50(2.0), lf_start) at once when that is not above 0.5; state 2 counts down, the fade when it passes 0.5,
 * and at 0 or below the respawn. --anim-log: LOSE t state clock on each change, LFADE t len */
static void lose_tick(World *w, Script *sc, float dt)
{
    Player *p = &w->player;
    int32_t was = w->lose_state;
    switch (w->lose_state) {
    case 0:
        w->lose_clock = w->lose_clock - dt;
        if (!(w->lose_clock > 0)) w->lose_state = 1;
        break;
    case 1:
        if (p->state != 2) break;
        w->lose_state = 2;
        w->lose_clock = p->loss_t;
        if (!(w->lose_clock > 0.5f)) lf_start(w, 2.0f);   /* [0x558618]'s 0x45bd50(2.0) */
        break;
    case 2: {
        int above = w->lose_clock > 0.5f;
        w->lose_clock = w->lose_clock - dt;
        if (!(w->lose_clock > 0.5f) && above) lf_start(w, 2.0f);
        if (!(w->lose_clock > 0)) player_respawn(w, sc);
        break;
    }
    }
    if (w->lose_state != was && w->animlog)
        fprintf(w->animlog, "LOSE %d %d %.5f\n", sc->vm->time, w->lose_state, w->lose_clock);
}

/* 0x4537c0, at the end of her physics in her update (0x452326, before her volume query 0x479700) and of the ride's
 * frame (0x47ee45): her +0xc = her feet (+0x240), then the relink 0x413ab0 at her feet raised by +0x184 (43, in float):
 * out of her sector's list and in again at its head, in the sector under that point. So her sector follows her, and
 * she goes to its head once a frame, before the tools at her hand (Level_04's list at 0.17 s: 0, then 50, 51, 44;
 * out/b171/py/rtr.py). Not while the VM's hold skips her update */
static void her_recell(World *w)
{
    if (!w->her_ran || w->player_slot < 0 || !w->obj) return;
    w->her_ran = 0;
    const float *f = w->player.pos;
    const float p[3] = { f[0], (float)(PLAYER_PROBE + f[1]), f[2] };
    obj_detach(w, (uint32_t)w->player_slot);
    obj_attach_at(w, (uint32_t)w->player_slot, p);
}

/* 0x402d10 at Game::Frame's 0x4032f6, after its VM tick and 0x487a70's store of the game's dt (the frame's own, dt):
 * the HUD's clocks (0x458da0, before 0x44cac0), the voice lines and the text box (0x44cac0), type 321's prompt
 * (0x402d84 -> 0x457a40) */
static void frame_hud(World *w, Script *sc, float dt)
{
    if (hud_runs(w)) {
        HudIn hi = hud_in(w);
        uint8_t was[20];
        for (int k = 0; k < 20; k++) was[k] = w->hud.dash[k].used;
        hud_tick(&w->hud, &hi, dt);
        for (int k = 0; k < 20 && w->animlog; k++) {   /* --anim-log: DASHS t kind slot x y angle (a new dashboard particle) */
            const DashPart *p = &w->hud.dash[k];
            if (!p->used || (was[k] && p->t > dt)) continue;
            if (p->kind == DASH_SPARK)
                fprintf(w->animlog, "DASHS %d %d %d %d %d %d\n", sc->vm->time, p->kind, k, p->ix, p->iy, p->ang);
            else
                fprintf(w->animlog, "DASHS %d %d %d %.2f %.2f %d\n", sc->vm->time, p->kind, k, p->x, p->y, p->a);
        }
        if (hud_shown(&w->hud) && w->difficulty == 0) keyfinder_tick(w, sc->vm->time);
    }
    VoiceHost vh = voice_host(w);
    hints_step(w);
    voice_tick(&w->voice, &vh, dt);
    if (w->have_text) textbox_tick(&w->box, &w->font, dt, voice_get_var, w);
    w->sb_prompt = w->sbird.slot >= 0 && sbird_prompt(&w->sbird, dt);
}

/* 0x487a70 (Game::Frame 0x4032ef): the gas jets' batches 0x461740, the pool's walk 0x48d700 with the game's dt, the
 * sprite module's clock 0x492130; game_frame runs it at its start for the frame before, page_frames for the page's */
static void pool_frame(World *w, Script *sc, float gdt)
{
    jets_batch(w);
    g_nareaq = 0;              /* the butterfly areas' wings, made again by the walk */
    g_nhive = 0;               /* the hives' bees too */
    g_spr.nq = g_spr.nm = 0;   /* the sprite module's quads are made again: by the pool's timers (type 130's landing
                                * flashes), then by the walk */
    GasJet *(*jf)(void *, int32_t) = NULL;
    if (w->pool_nojet && w->part) jf = w->part->host.jet, w->part->host.jet = NULL;
    part_frame(w->part, gdt);
    if (jf) w->part->host.jet = jf;
    for (int i = 0; w->part && i < w->part->nxq && g_nhive < HIVEQ_MAX; i++) g_hiveq[g_nhive++] = w->part->xq[i];
    spr_clock(gdt);   /* 0x492130, the end of 0x487a70: the sprite module's clock */
    if (w->animlog) part_log(w, sc->vm->time);
}

/* Under page 0x20 the original's page frames (App::StateMachine's Game::Frame with App+0x190 bit 8) walk the frame's
 * list: [0x545160] stops the NPCs' step, the fades and type 60, but the gas jets' tick 0x460b10 steps by the clock's
 * own dt (+0x28, the machine's: the load's 0.1, then 0.006 to 0.06 s), so they puff through the page (Level_08's two
 * jets at 0.2 s: 2 puffs in the load's frame, 20 over a long page). Then 0x487a70(1) sets the game's dt to 0 and the
 * pool's walk moves each puff by its jet's +0x1d4, the tick's dt (GASJET.md §5), and the panel 0x44eba0 draws its
 * sparkles (MENU.md §6). Tick 1 runs the load's frame's walk (its jets after the pickups' orbits), and with P lines
 * (--vm-frames) the page's later frames but the last, which is tick 9's (page_jet_dt); each frame's pool step comes
 * at the next one's start, as game_frame's. Without P lines the panel's draws all come here, after the orbits as
 * the original's (VFPANEL). --anim-log: VFPANEL n, VFPAGE n (the page frames) */
static void page_jets(World *w, float now)
{
    for (uint32_t k = 0; w->stamp && k < w->nlisted; k++) {   /* the walk's, in the list's order */
        Obj *o = &w->obj[w->listed[k]];
        if (o->type == 280 && o->sector >= 0 && o->stamp == w->stamp) jet_tick(w, o, now);
    }
}

static void page_frames(World *w, Script *sc)
{
    const float fdt = w->fdt;
    const float now = frame_now(w, sc);
    const int npage = w->nvp >= 2 ? w->nvp - 2 : 0;   /* P lines: the load's, the page's, the closing one */
    int npanel = 0;
    for (int f = 0; f < (npage ? npage : 1); f++) {   /* the load's frame (f 0), the page's but the last */
        if (f) pool_frame(w, sc, 0.0f);   /* the frame before's 0x487a70(1) */
        w->fdt = f ? w->vp[f].dt : 0.1f;   /* [0x4bb240] */
        page_jets(w, now);
        for (int k = 0; f < w->nvp && k < w->vp[f].panel; k++, npanel++) crt_rand();   /* 0x44ed8e */
    }
    w->fdt = fdt;
    w->page_jet_dt = npage ? w->vp[npage].dt : -1.0f;
    w->page_panel = npage ? w->vp[npage].panel : 0;
    /* a file without P lines: the panel's draws all here, after the load's frame */
    for (int k = npanel; !w->nvp && w->nvf && k < w->vf_x_panel; k++) crt_rand();
    if (w->animlog && w->nvf && (w->vf_x_panel || npage)) fprintf(w->animlog, "VFPANEL %d\nVFPAGE %d\n", w->vf_x_panel, npage);
}

static void game_frame(World *w, Script *sc)
{
    char_tick(w);   /* 0x403228 of the frame before, after its tick: before the interpolators' step 0x4032c6 */
    const float now = frame_now(w, sc);
    const float gdt = w->vip_dt;   /* the game's dt [0x55a110] until 0x487a70 (0x4032ef) sets it: the frame before's */
    /* App::UpdateTime 0x402470: a new frame, whose count the clocks test (obj_clock); ticks 1..9 are the first, but
     * under page 0x20 tick 9 is a frame of its own (the one that closes the page, or with --vm-frames one more of
     * the page's), after tick 1's: its cull and the feed's ray pose Level_03's presses again, which flips their
     * order in sector 32 as every one of the original's frames does (FORMAT_INS.md §9.1) */
    if (sc->vm->time >= VM_FIRST_JUMP || (w->page20 && w->first_frame)) w->pose_gen++;
    /* Game::Frame 0x4032c6 of the frame before: 0x44baf0 -> 0x472ca0 steps the VarInterpolators with that frame's dt
     * (the clock's +0x28), after its VMFrame 0x403223 ticked. The tick is the viewer's last step before this frame,
     * so the step comes here: an interpolator that tick started takes its first step in the same frame of the
     * original, and the tick after reads the value (MG_01's speed 997, 995, 993 from 1000 at 3.11 s: mgcmp's MGX) */
    if (w->player_slot >= 0) lose_tick(w, sc, w->vip_dt);   /* 0x44baf0's loop over the players, before 0x472ca0 */
    for (int k = 0; k < 64; k++)
        if (w->vip[k].on) {
            float v[3];
            if (!cam_interp_step(&w->vip[k].ip, w->vip_dt, v)) w->vip[k].on = 0;
            eko_set_var(sc->vm, w->vip[k].var, (int32_t)v[0]);   /* _ftol */
        }
    /* Game::Frame 0x4032ef of the frame before, also after its VM tick: 0x487a70 -> 0x48d700 steps the particle
     * pool with that frame's dt. So what the tick's messages put in the pool is stepped once before the next
     * frame's cameras: the shake's timer (0x4895d0) gives the scripts' holder its step, and the next frame's camera
     * swings (MG_05's shake of 3.65 s: its clock is the dt of the frame that sent it at the next camera; camcmp) */
    pool_frame(w, sc, w->vip_dt);
    /* Game::Frame 0x4032f6 of the frame before, after its VM tick and 0x487a70: 0x402d10 with that frame's dt. So a
     * voice line the tick's drain starts (message 1061) counts that frame's dt in its box's rise, as the original's
     * 0x4718b0 does (the Garden's first line: shown at 1.14 s, not a frame later; its FACE lines before the
     * friend's face step at that time: facecmp --frames) */
    if (w->hud_due) {
        w->hud_due = 0;
        frame_hud(w, sc, w->hud_dt);
    }
    /* Game::Frame 0x403000 from here (the VM's tick above ends the last one, 0x402600): the dynamic list
     * (0x402780), the players' update with her volume query (0x4028b0), the cameras (0x4025d0), the frame's list
     * and its cull (0x4026a0), then the walk 0x402990 over that list */
    dyn_list(w);
    class_tick(w, now, CT_HER);
    her_recell(w);
    player_volumes(w, sc->vm, now);   /* 0x479700 in her update; the VM's next tick has them */
    /* her slot 4 runs in the players' update 0x4028b0, before the frame's list 0x4026a0 (so the tools it puts at
     * her hand, attached anew in their sectors, join this frame's list: Level_04's 44, 50 and 51 at 0.10 s, which
     * 495 had detached) and before Game::Frame's 0x487a70 sets the game's dt [0x55a110] to this frame's (0x4032ef):
     * the controllers 0x48a2f0, 0x48aa70 and 0x489880 step by the last frame's */
    tool_tick_all(w, w->vip_dt, now);
    cam_frame(w, sc, 0);
    if (w->preroll || w->live) tick_list(w);
    /* MG_02's HUD is made again by the walk */
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++)
        if (w->obj[i].tgame) w->obj[i].tgame->hud.on = 0;
    gbf_tick(w, now);   /* Game::Frame 0x403115: the gift's butterfly, before the walk */
    sbird_frame(w, now);   /* 0x403133: type 321 */
    class_tick(w, now, CT_WALK);
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++)   /* 0x402990 after her update: type 8's slot 6 */
        if (w->obj[i].type == 8) {   /* --anim-log: MOTE t slot idx n phase seed, on each spawn (tools/wakecmp.py) */
            /* 0x46e980 (0x46e540, 0x46e770) with the game's dt [0x55a110]: the frame before's */
            int fire = !((float)((double)w->obj[i].mote.clock - w->vip_dt) > 0);
            part_mote_tick(w->part, &w->obj[i].mote, w->nmote, w->vip_dt);
            if (fire && w->animlog)
                fprintf(w->animlog, "MOTE %d %u idx=%d n=%d phase=%.4f seed=%u\n", sc->vm->time, i,
                        w->obj[i].mote.idx, w->nmote, w->obj[i].mote.phase, crt_rand_seed());
        }
    walk_pose(w, now);   /* 0x402990's second loop */
    walk_slot4(w, now);  /* and its third */
    for (int k = 0; k < w->nalways; k++) obj_clock(w, w->always[k], now);   /* 0x459b60's slot 3 (1): message 1190's
                                                                             * objects, whatever the list */
    plant_tick_all(w, w->fdt, now);   /* slot 6 of type 60, before the fades it ends with */
    box_tick(w, now);   /* slot 6 of type 350, her box */
    clear_tick_all(w, w->fdt);
    clouds_render(w, now);   /* 0x402df0 after the walk: the clouds' slot 3 (4) */
    sways_render(w, now);    /* and type 220's */
    bags_render(w, now);     /* and the bags' (type 130) */
    pick_fx_tick(w, sc->vm->time);
    fork_tick(&w->forks, w->ride.on ? &w->ride : NULL, w->fdt, fork_branch_pos, w);   /* Game::Frame 0x403000 */
    if (w->forks.cam_circle) {   /* 0x45dcc4: kind 6 about her slot 16 vector, behind her */
        CamHost ch = cam_host(w);
        const float *f = w->player.face;
        float d[3] = { f[0] * -1.0f, f[1] * -1.0f, f[2] * -1.0f };
        if (w->player_slot >= 0) cam_circle(&w->camera, &ch, (uint32_t)w->player_slot, d);
        w->forks.cam_circle = 0;
    }
    swarm_frame(w, now);   /* Game::Frame 0x403154 */
    if (w->dial) {   /* Game::Frame 0x40316d: after the objects' ticks (0x402990) and the camera */
        DialogHost h = dial_host(w);
        DialogCam gc;
        dialog_tick(w->dial, &h, cam_obj(w, &gc), w->vip_dt, now);   /* [0x55a110]: the frame before's */
        dial_log_cam(w);
    }
    lf_tick(w, w->vip_dt, now);   /* Game::Frame 0x40317c: type 210's 0x45bd10 with the frame before's dt */
    ripple_tick(w, w->vip_dt);    /* Game::Frame 0x403190: 0x45b940, the traps' ripples */
    /* without page 0x20 ticks 1..9 are the load's one frame, whose readers before the store read the game dt the
     * menus left, 0 (the Garden's face tick 0x47bf8b: [0x55a110] 0 until the frame after the load; docs/VM.md §5):
     * so they step by 0 in each of them, and by the load's 0.1 s in the second frame (script_run) */
    w->vip_dt = w->first_frame && !w->page20 ? 0.0f : w->fdt;   /* the VarInterpolators' and the particles' step,
                                                                  * after this frame's VM tick: at the next
                                                                  * game_frame's start */
    /* 0x402d10 runs after this frame's VM tick: at the next game_frame's start (hud_due). Without page 0x20 the
     * load's frame runs it once, after its VM tick at 0: script_run, with its 0.1 s. Under page 0x20 with --vm-frames
     * tick 9 is one more of the page's frames, whose own dt is 0 (the clock's +0x28 under the page: the original's
     * "# F 0 0" lines), so the HUD's clocks do not move in it: the gauge's fill and its sparkle clock [0x5451ac]
     * start with the frame that closes the page (Level_07's sparkles 0x490ce0 at the original's frames) */
    if (!(w->first_frame && !w->page20))
        w->hud_due = 1, w->hud_dt = w->nvf && w->page20 && w->vf_x >= 0 && w->first_frame ? 0.0f : w->fdt;
    /* under page 0x20 with --vm-frames the presses' first tick is in the frame that closes the page (frame_p), with
     * its dt (movecmp's acc: B+0x24 is that frame's 0.0070425 s at Level_03's next frame), not in tick 9's 0.01 s
     * (SOFT_PRESS.md §4) */
    if (!(w->nvf && w->page20 && w->vf_x >= 0 && w->first_frame)) soft_tick_all(w, w->fdt);
    /* 0x402b50: the music director (0x456c30) and the sound events (0x456300) with the game's dt; the manager's
     * frame runs with the window's (below), or here without one. The first frame's runs after its VM's tick at 0
     * (script_run, at 10). The ambience (Game::Frame 0x40318b, before 0x487a70 sets the game's dt) reads the
     * last frame's: under page 0x20 the first frame's 0.1 s is the page's, with the game's dt 0 */
    if (!w->first_frame && !w->frame_p) {   /* the original runs it after its VMFrame set the next tick's time
         * (0x4032fd after 0x403223; frametrace: TICK 57, then DIR vm=58), so what it plays carries the next tick's:
         * the frame between the ticks at 0 and 10 the 10 it set again (twice10, the untraced machine's), or its
         * jump. The frame that closes page 0x20 (frame_p) runs it in script_run, after its tick at 0 */
        snd_set_time(w->frame_x ? (w->twice10 || !w->ngap ? VM_FIRST_JUMP : vm_next_tick(w, VM_FIRST_JUMP))
                                : vm_next_tick(w, sc->vm->time));
        snd_director_tick(w->fdt, snd_level(w));
        snd_events_tick(w->fdt);
        snd_set_time(sc->vm->time);
    }
    if (!(w->first_frame && w->page20)) snd_amb_tick(gdt);
    if (w->animlog) snd_frame(w->fdt);
    if (w->preroll) {   /* no frame drawn: App::Frame's 0x44d1c0 would have moved them by the frames' dt; in the
                         * menus App::StateMachine draws them with dt 0 (0x408079) */
        if (w->in_game) menu_fades_advance(&w->menu, w->fdt);
        w->nscreen = 0;
    }
}

/* frame_x, the frame between the ticks at 0 and 10 (script_run): the second frame, or with --vm-frames under page
 * 0x20 the one that closes the page (frame_p), before the tick at 0 */
static void vm_frame_x(World *w, Script *sc)
{
    /* the second frame, between the ticks at 0 and 10 (Game::Frame, then its VMFrame ticks at 10): its
     * walk, her update and her volume query, which the tick at 10 reads (Level_02's 331 from a volume
     * test at 10, which ran a tick late without it). Its dt: vm_frame_x_dt. Its animation events count
     * it as a frame of its own (nskip) */
    w->fdt = vm_frame_x_dt(w);
    float walk_speed = w->player.speed;
    int walk = w->player.walk, still = 0;
    if (w->nvf && w->page20 && w->vf_x >= 0) {
        /* --vm-frames under page 0x20: the frame that closes the page, whose UpdateTime still has the
         * page's bit, so her update does not move her (every page level's original logs her at her start
         * until the frame after it, movecmp); her walk of the tick at 0 (331), after it, is the next frame's */
        w->fdt = w->vf_x, still = w->frame_p = 1;
        w->clock = w->vf_x_clock;
        w->player.speed = 0, w->player.walk = 0;
    } else if (w->nvf) {   /* the Garden, MG_01, MG_06: the load's frame is ticks 1..9 here, this the second */
        w->vf_cur = 0;
        w->clock = w->vf[w->vfi].clock;
        w->fdt = w->vf[w->vfi++].dt;
    }
    /* what reads the frame before's game dt in it ([0x55a110]: the walk's classes, the particles, the
     * fades) reads the page's, 0 (0x487a70 under App+0x190 bit 8): Level_08's type 303 ticks there with
     * dt 0 in the original, where the page's skipped frames left the port's 0.01. Without the page it
     * is the load's frame's 0.1 s, whole: the readers before the store stepped by 0 in ticks 1..9, as
     * they do in the original's one load frame (the Garden's face tick 0x47bf8b and her update alike) */
    w->vip_dt = w->page20 ? 0.0f : 0.1f;   /* [0x4bb240]; not 10 x 0.01f, 0x3dcccccc */
    w->frame_x = 1;
    /* P lines with no page frame between the load's and the closing one: tick 9 had no frame in the original, so its
     * pool step (at this frame's start) does not move the jets' puffs by their step (Level_08's 0.1 s twice) */
    w->pool_nojet = w->frame_p && w->nvp == 2;
    /* the closing frame's walk runs at VM time 0 (what it queues: the NPCs' first sounds at 0.00 s); its 0x402b50
     * after its VMFrame (script_run, after the tick at 0) */
    if (w->frame_p) snd_set_time(0);
    game_frame(w, sc);
    if (w->frame_p) snd_set_time(sc->vm->time);
    w->pool_nojet = 0;
    w->frame_x = w->frame_p = 0;
    if (w->page20) w->char_wait = 5;   /* the page's confirm in the frame that closes it (0x40818d) */
    if (still) w->player.speed = walk_speed, w->player.walk = walk;
    w->nskip--;
}

static void script_run(World *w, Script *sc, int32_t t)
{
    if (!sc->vm) return;
    if (t - sc->vm->time > 1000) t = sc->vm->time + 1000;   /* a long stall: catch up a little at a time */
    if (!sc->ticked0 && sc->vm->time == 0 && t > 0) {   /* the level's first frame ticks the VM at 0 after its walk
                                                         * (vmtrace: TICK time=0, then 10): what a volume starts there
                                                         * comes a tick before the threads that wait for time 1 */
        sc->ticked0 = 1;
        g_facetime = 0;
        snd_set_time(0);
        /* the original's first frame after the level's "confirm" screen walks the objects at time 0 (0x402990)
         * before its VM ticks at 0, then at 10 (its long first frame), where the threads behind DELAY 1 resume:
         * Level_01's NPCs 1822 .. 1958 are stepped here, then detached by those threads (30 [obj, 0], 1180). Each
         * later viewer tick runs the VM at t before the walk at t, as the original's frames pair them, so without
         * this walk they are never stepped (docs/NPC.md §6). The NPCs alone: the player's share of that frame is
         * not ported (her first frames, PLAYER_MOVE.md) */
        w->pose_gen++;   /* App::UpdateTime: the first frame, ticks 1..9 included */
        if (w->preroll || w->live) tick_list(w);   /* the "confirm" screen's last list (docs/NPC.md §6.1, step 4) */
        /* under page 0x20 the load's frame is the page's first, whose walk steps no NPC ([0x545160]), and their
         * first step is the frame that closes the page's (tick 9, or frame_x with --vm-frames): Level_04's 358, 364
         * and 366 and Level_07's six step twice before the tick at 10, not three times (out/b188/py/ftr.py) */
        if (!w->page20) class_tick(w, 0.0f, CT_NPC);
        sc->tick0_due = w->first_frame = 1;   /* the VM's tick at 0 comes after that frame's walk: below, at 10 */
        /* --vm-frames with clocks: the load's frame (or under page 0x20 the page's frames and the one that closes it)
         * reads the clock of the file's first frame, 0.1 (the load's), which the page's frames do not advance */
        if (w->nvf && w->vf_x_clock >= 0) w->clock = w->vf_x_clock;
    }
    /* --vm-frames: the drain reads the last frame's dt (her +0x3ec, [0x55a110]) even when no frame ran since the
     * last call (Level_03's jump at 17 after the long frame at 10: its first step 0.0695, not 0.01) */
    if (!w->nvf) w->fdt = 0.01f;
    while (sc->vm->time < t) {
        if (sc->vm->time + 1 >= VM_FIRST_JUMP
            && ((w->ngap && vm_gap(w, sc->vm->time + 1) < 0) || vf_skip(w, sc->vm->time + 1))) {
            sc->vm->time++;   /* --vm-gaps: inside the original's long frame, no frame and no tick (vm_gap) */
            w->nskip++;
            g_facetime = sc->vm->time;
            snd_set_time(sc->vm->time);
            continue;
        }
        if (w->live) between_tick(w, sc->vm->time, sc->vm->time + 1 == t);   /* the tick before it, for the draw */
        if (w->live || (w->preroll && (w->npress || w->npad_press))) tick_input(w, sc->vm->time + 1);
        w->nscreen = 0;   /* the screens of the tick before (1082, 1085) */
        sc->vm->time++;
        g_facetime = sc->vm->time;
        snd_set_time(sc->vm->time);
        if (w->page20 && w->first_frame && sc->vm->time < VM_FIRST_JUMP - 1) {
            /* under page 0x20 the load's 0.1 s frame is the page's first (docs/VM.md §5): App::StateMachine runs
             * Game::Frame with App+0x190 bit 8, so [0x545160] is set (the fades' tick 0x456920, the NPCs' step
             * 0x463a90, type 60's 0x46ca10 do nothing), her update has "not paused" 0, the cameras run with dt 0,
             * the game's dt [0x55a110] is 0 (the particles, the faces) and the VM does not tick. Traced on MG_03
             * and Level_07: in that frame her update puts her on her start, the cameras take their place, and
             * the list built from that eye throws every sparkle of the first frame (MG_03's 834 .. 845, 992,
             * 833 .. 830); the page's later frames (about 1.5 s under the tracer) move nothing. Tick 1 is that
             * frame, ticks 2..8 the page's, and tick 9 the frame that closes the page (below) */
            if (sc->vm->time == 1) {
                w->pose_gen++;
                dyn_list(w);
                /* her update 0x451e10 on a ride (+0xa78) calls the ride's frame 0x47e2f0 whatever the pause: once
                 * before the VM's time is 10, in this frame and over its 0.1 s (MG_03's and MG_05's wait -0.1 and
                 * hold 0.4 at 10, and the one turn of her facing); not in the page's later frames nor in the one
                 * that closes it */
                if (w->ride.on && w->player_slot >= 0) ride_tick(w, 0, 0.0f, 0.1f);   /* [0x4bb240], not 10 x 0.01f */
                cam_frame(w, sc, 1);
                if (w->preroll || w->live) tick_list(w);
                pick_fx_tick(w, sc->vm->time);
                {   /* 0x402d10's 0x44cac0 under the page, with dt 0: the voice lines (VIDLE at 0.00 s) */
                    VoiceHost vh = voice_host(w);
                    voice_tick(&w->voice, &vh, 0.0f);
                    if (w->have_text) textbox_tick(&w->box, &w->font, 0.0f, voice_get_var, w);
                }
                page_frames(w, sc);
                if (w->preroll) w->nscreen = 0;
            }
            continue;
        }
        if (sc->vm->time >= VM_FIRST_JUMP) {   /* the original's first frame after the "confirm" screen is held to
                                                * 0.1 s (the load, [0x4bb240]): it walks the objects, then the VM
                                                * ticks at 0 and sets its time to 10, the clock (vmtrace: TICK time=0,
                                                * then 10). So times 1..9 never tick, the walk of 1..9 here is that
                                                * frame's, what tick 0 starts begins at 0.1 s, and the threads behind
                                                * DELAY 1 resume at 10. The second frame, between the ticks at 0 and
                                                * 10, runs after the tick at 0 below (vm_frame_x_dt, docs/VM.md §5) */
            if (sc->tick0_due) {
                sc->tick0_due = w->first_frame = 0;
                int32_t now = sc->vm->time;
                /* --vm-frames under page 0x20: frame_x is the frame that closes the page, whose walk (the NPCs' first
                 * step, the jets) runs before its VMFrame ticks at 0 (out/b188/py/ftr8.py: UPDT, WALK, NSTEP .., VMT
                 * 0): so before the tick here, and the file's first line is the second frame (between the ticks at
                 * 0 and 10). Otherwise frame_x is that second frame, after the tick at 0 */
                const int closing = w->nvf && w->page20 && w->vf_x >= 0;
                if (closing) vm_frame_x(w, sc);
                sc->vm->time = 0;
                if (w->nvf) vf_seed(w, 0, w->vf_x_seed, 1);   /* the original's seed at its tick at 0 */
                eko_tick(sc->vm);
                sc->vm->time = now;   /* Game::VMFrame sets the next tick's time before it drains (0x402600) */
                script_drain(w, sc);
                /* without the page that frame's 0x402d10 (0x4032f6) runs here, after its tick at 0, over its 0.1 s:
                 * the HUD's clocks, the voice lines and the text box (game_frame skipped it in ticks 1..9). Under
                 * the page the frame that closes it is tick 9's, a frame of its own */
                if (!w->page20) frame_hud(w, sc, 0.1f);   /* [0x4bb240] */
                {   /* that frame's 0x402b50 (below): the queue plays what its walk at time 0 queued (Level_01's
                     * NPCs' loops at 0.10 s, which the threads at 10 stop) and the director counts its dt: the load's
                     * 0.1 s, or under page 0x20 the machine's (0.007 s under the debugger; a tick here), as page
                     * 0x20's frames have none. Level_01's and Level_07's music at 0.59 / 0.60 s, MG_01's at 0.50, in
                     * the frame that ends at that time (game_frame's sound step logs its next tick's). With
                     * --vm-frames under the page that frame is frame_x, run above: its own dt */
                    float fdt = closing ? w->vf_x : w->page20 ? 0.01f : 0.1f;   /* [0x4bb240] */
                    snd_director_tick(fdt, snd_level(w));
                    snd_events_tick(fdt);
                }
                if (!closing) vm_frame_x(w, sc);
                else   /* the closing frame's panel draws after its VMFrame (the next # F line's count) */
                    for (int k = 0; w->nvp >= 2 && k < w->vp[w->nvp - 1].panel; k++) crt_rand();   /* 0x44ed8e */
            }
            for (int k = 0;; k++) {   /* --vm-frames: each of the original's frames after a tick of its own */
                int32_t now_t = sc->vm->time, next_t = -1;
                if (w->nvf && w->vfi < w->nvf && w->vf[w->vfi].t == now_t) {
                    w->vf_cur = w->vfi;
                    sc->vm->time = w->vf[w->vfi].tick;   /* the frame before's label (-1: the second frame's,
                                                          * the tick at 0 above) */
                    if (sc->vm->time != now_t) next_t = now_t;
                    /* that tick ends the frame before, whose line has the original's seed as it starts */
                    if (w->vfi > 0 && sc->vm->time >= 0) vf_seed(w, sc->vm->time, w->vf[w->vfi - 1].seed, 0);
                }
                if (k) w->nskip--;   /* a second frame at this time: obj_events count it */
                if (sc->vm->time >= 0) eko_tick(sc->vm);
                if (w->send_t >= 0 && sc->vm->time >= 0 && sc->vm->time * 0.01 >= w->send_t - 1e-9 &&
                    sc->vm->nmsgs < EKO_MAX_MSGS) {   /* --send */
                    sc->vm->msgs[sc->vm->nmsgs++] = w->send_msg;
                    w->send_t = -1;
                    if (w->animlog) fprintf(w->animlog, "SENDTEST %d %u\n", sc->vm->time, w->send_msg.id);
                }
                /* Game::VMFrame drains after it set the next tick's time (0x402600): what the drain plays carries it
                 * (SOUND.md §5). The VM's own time stays the tick's here (set to the next, camcmp Level_01 0.053 ->
                 * 0.283) */
                w->drain_t = next_t >= 0 ? next_t : vm_next_tick(w, sc->vm->time);
                snd_set_time(w->drain_t);
                script_drain(w, sc);
                sc->vm->time = now_t;
                snd_set_time(sc->vm->time);
                if (!w->nvf || w->vfi >= w->nvf) break;
                if (w->vf[w->vfi].t != sc->vm->time) goto ticked;   /* none after the tick at 10 (MG_01: 0, 10, 14) */
                w->clock = w->vf[w->vfi].clock;   /* its UpdateTime: the tick before it ran in the frame before's */
                w->fdt = w->vf[w->vfi++].dt;
                game_frame(w, sc);
                w->vf_off += w->fdt;
                if (w->vfi >= w->nvf || w->vf[w->vfi].t != sc->vm->time) goto ticked;
            }
        }
        w->fdt = vm_frame_dt(w, sc->vm->time);   /* its dt: a tick's, or the original's long frame (--vm-gaps) */
        /* without page 0x20 ticks 1..9 are the load's one frame of 0.1 s ([0x4bb240]): what reads its own dt (the
         * clock's +0x28: the plants, the fades, the soft presses, the NPCs' step) takes the 0.1 once, in tick 9,
         * after the cameras (the list of the original's frame); 0 in ticks 1..8. Her update runs in tick 1 with its
         * own 0.1 (class_tick), 0x402d10 after the tick at 0 (above) */
        if (w->first_frame && !w->page20) w->fdt = sc->vm->time == VM_FIRST_JUMP - 1 ? 0.1f : 0.0f;
        w->clock = -1.0f;   /* the viewer's own frames */
        game_frame(w, sc);
        /* --vm-frames under page 0x20: tick 9 is the page's last frame, whose panel draws after its walk */
        if (w->first_frame && w->page20 && w->nvf)
            for (int k = 0; k < w->page_panel; k++) crt_rand();   /* 0x44ed8e */
        continue;
    ticked:
        w->vf_off = 0.0f;
    }
}

/* 0x41c150: message 90's records that count for the eye at p, into w->zon in the order of 0x4efc68. The zones are the
 * objects with a record and a volume that the .col refs of p's cell name (0x41c090), each once; each is posed by its
 * slot 3 (tick; the draw between two ticks leaves the state alone), and with p in one of its volumes (0x437cb0) its
 * records, the newest first, go one by one to the list's head. --anim-log: ZONE t slot.. when the zones change */
static void zones_at(World *w, const float p[3], float now, int tick)
{
    w->nzon = 0;
    if (!w->nzrec || !w->obj || !w->pose || !w->astate) return;
    int32_t cell = gel_cell_at(&w->gel, p), zone[64];
    int nz = 0, n = 0;
    if (cell < 0 || (uint32_t)cell >= w->gel.ncell) return;
    const GelCell *cl = &w->gel.cell[cell];
    for (uint32_t k = 0; k < cl->nref; k++) {
        const int32_t i = (int32_t)(cl->ref[k] & 0xffff);
        int r = 0, j = 0;
        while (r < w->nzrec && w->zrec[r].zone != i) r++;
        while (j < nz && zone[j] != i) j++;
        if (r == w->nzrec || j < nz || w->obj[i].model < 0 || !w->ins.model[w->obj[i].model].nvol) continue;
        zone[nz++] = i;   /* at most one a record */
    }
    for (int k = 0; k < nz; k++) {
        const Obj *o = &w->obj[zone[k]];
        const InsModel *md = &w->ins.model[o->model];
        int anim, inside = 0;
        float frame;
        if (tick && !slot3_stub(o->type)) obj_clock(w, zone[k], now);
        if (tick) obj_pose(w, o, now, &anim, &frame);
        else pose_apart(w, o, now, &anim, &frame);
        for (uint32_t v = 0; v < md->nvol && !inside; v++) inside = vol_holds(w, o, v, p);
        for (int r = w->nzrec - 1; r >= 0 && inside; r--)
            if (w->zrec[r].zone == zone[k]) w->zon[n++] = r;
    }
    for (int a = 0, b = n - 1; a < b; a++, b--) {
        const int t = w->zon[a];
        w->zon[a] = w->zon[b], w->zon[b] = t;
    }
    w->nzon = n;
    const int first = n ? w->zrec[w->zon[0]].zone : -1;
    if (tick && w->animlog && w->vm && (n != w->zlog[0] || (n && first != w->zlog[1]))) {
        w->zlog[0] = n, w->zlog[1] = first;
        fprintf(w->animlog, "ZONE %d", w->vm->time);
        for (int k = 0; k < n; k++)
            if (!k || w->zrec[w->zon[k]].zone != w->zrec[w->zon[k - 1]].zone)
                fprintf(w->animlog, " %d", w->zrec[w->zon[k]].zone);
        fputc(10, w->animlog);
    }
}

/* The batches of this frame: those the .vis entry under pos names (0x4143c0, 0x4147b0, then the walk of 0x40b1ff),
 * without those a camera zone hides (0x41c2a0) and with those one shows, at the list's head (0x41c300); or all of them
 * without .vis data or when pos has no entry. Returns the entry, NULL when every batch is drawn. gmark is left as
 * 0x4147b0 leaves the groups, the zones' own marked 4, for obj_list */
static const VisEntry *cull_world(World *w, const float pos[3], int32_t *sector, int32_t *floor, float now, int tick)
{
    const VisEntry *e = w->have_vis ? vis_entry(&w->gel, &w->vis, pos, sector, floor) : NULL;
    if (w->have_vis) zones_at(w, pos, now, tick);
    if (w->gmark) memset(w->gmark, 0, w->gel.ngroup);
    if (e) {
        uint32_t n = vis_groups(&w->gel, &w->vis, e, *floor, w->list);
        w->nlist = 0;
        for (uint32_t i = 0; i < n && w->gmark; i++) w->gmark[w->list[i]] = 3;
        for (int k = 0; k < w->nzon && w->gmark; k++) {   /* stamped before the walk: only its viewport bit is set */
            const ZoneRec *z = &w->zrec[w->zon[k]];
            if (z->kind == 4 && (uint32_t)z->target < w->gel.ngroup) w->gmark[z->target] &= ~1;
        }
        for (uint32_t i = 0; i < n; i++)
            if (w->list[i] < w->sts.nbatch && (!w->gmark || (w->gmark[w->list[i]] & 1)))
                w->list[w->nlist++] = w->list[i];
        for (int k = 0; k < w->nzon && w->gmark; k++) {
            const ZoneRec *z = &w->zrec[w->zon[k]];
            const uint32_t g = (uint32_t)z->target;
            if ((z->kind != 1 && z->kind != 2) || g >= w->gel.ngroup || g >= w->sts.nbatch || (w->gmark[g] & 5)) continue;
            w->gmark[g] |= 4;
            memmove(w->list + 1, w->list, w->nlist * sizeof *w->list);
            w->list[0] = g;
            w->nlist++;
        }
        return e;
    }
    for (w->nlist = 0; w->nlist < w->sts.nbatch; w->nlist++) w->list[w->nlist] = w->nlist;
    return NULL;
}

/* the lookup and the batch list as text, for tools/shotcmp.py (which reads the original's from its memory) */
static void dump_vis(const wchar_t *path, const World *w, const float pos[3], const VisEntry *e, int32_t sector,
                     int32_t floor)
{
    FILE *f = _wfopen(path, L"w");
    if (!f) return;
    fprintf(f, "vispos %.3f %.3f %.3f\nsector %d\nfloor %d\nentry %d\ngroups", pos[0], pos[1], pos[2], sector, floor,
            e ? 1 : 0);
    for (uint32_t i = 0; e && i < w->nlist; i++) fprintf(f, " %u", w->list[i]);
    fputc(10, f);
    fclose(f);
}

/* 0x4208b0 (opaque and alpha-tested subs), then (blended = 1) 0x420c20 (blended subs in 100 layers, additive before
 * alpha). The original draws its first instance list (the parallax backdrop among it) between the two */
static void draw_world(RhiDevice *dev, World *w, double t, int blended)
{
    for (uint32_t li = 0; li < w->nlist && !blended; li++) {
        uint32_t bi = w->list[li];
        const StsBatch *b = &w->sts.batch[bi];
        if (!w->batch[bi].vb) continue;
        bind_batch(dev, w, bi);
        for (uint32_t si = 0; si < b->nsub; si++) {
            const StsSub *s = &b->subs[si];
            if (s->material >= w->mat.nmat || !s->nindex) continue;
            uint32_t mode = w->mat.mat[s->material].mode;
            if (mode & MAT_MODE_BACKDROP) continue;   /* the sky pass draws it */
            mode &= 0xF;
            if (mode == MAT_MODE_ADD || mode == MAT_MODE_BLEND) continue;
            draw_sub(dev, w, bi, s, mode == MAT_MODE_ALPHATEST ? RHI_PIPE_WORLD_AT : RHI_PIPE_WORLD, t);
        }
    }
    for (int layer = 0; layer < 100 && blended; layer++)
        for (int pass = 0; pass < 2; pass++) {
            uint32_t want = pass ? MAT_MODE_BLEND : MAT_MODE_ADD;
            for (uint32_t li = 0; li < w->nlist; li++) {
                uint32_t bi = w->list[li];
                const StsBatch *b = &w->sts.batch[bi];
                int bound = 0;
                if (!w->batch[bi].vb) continue;
                for (uint32_t si = 0; si < b->nsub; si++) {
                    const StsSub *s = &b->subs[si];
                    if (s->material >= w->mat.nmat || !s->nindex) continue;
                    const Material *m = &w->mat.mat[s->material];
                    int l = m->a[0] > 99 ? 99 : (int)m->a[0];
                    if ((m->mode & MAT_MODE_BACKDROP) || (m->mode & 0xF) != want || l != layer) continue;
                    if (want == MAT_MODE_ADD) {   /* no world material is additive, so the list has no WORLD_ADD */
                        if (!w->warned_add) say_err(L"view: material %u is additive: not in the pipeline list\n",
                                                    s->material);
                        w->warned_add = 1;
                        continue;
                    }
                    if (!bound) bind_batch(dev, w, bi), bound = 1;
                    draw_sub(dev, w, bi, s, m->a[1] ? RHI_PIPE_WORLD_BLEND : RHI_PIPE_WORLD_BLEND_ZWRITE, t);
                }
            }
        }
}

/* The instance's world matrix as the three rows the shader dots (pos, 1) with: R(quat) * scale + position. The
 * engine negates the file quaternion's x, y, z and builds a row-vector matrix (FORMAT_INS.md §3), which is this
 * column-vector rotation; the Blender export places the models the same way and lays over the original's picture.
 * R as LoadIns builds inst+0x34..+0x54 (0x41e04a), with the x87 at 24 bits as Direct3D leaves it (movecmp's FPU line:
 * control word 0x007f, so every operation rounds to a float): the quaternion negated twice, s = 2 / |q|^2 (1 for 0),
 * then the products and the nine sums. Exact zeros and ones come out where the turn is a right angle (Level_01's
 * start object, whose file quaternion (1.4142135, 0, 0, -1.4142135) gives x (1, 0, 0), y (0, 0, -1) as in the
 * original; the formula this replaced made -1.2e-7 and -1.00000012 there, and the platform motion through that
 * walked her 0.13 in 60 s) */
static void instance_rot(const InsInstance *in, float R[3][3])
{
    const float x = in->quat[0], y = in->quat[1], z = in->quat[2], w = in->quat[3];
    float n = ((w * w + z * z) + y * y) + x * x;
    float sc = n == 0 ? 1.0f : 2.0f / n;
    float A = sc * x, B = sc * y, C = sc * z;
    float wx = w * A, wy = w * B, wz = w * C, xx = A * x, xy = B * x, xz = C * x, yy = B * y, yz = C * y, zz = C * z;
    /* column c is inst+0x34 + 12 c */
    R[0][0] = 1.0f - (zz + yy), R[0][1] = xy - wz, R[0][2] = xz + wy;
    R[1][0] = xy + wz, R[1][1] = 1.0f - (zz + xx), R[1][2] = yz - wx;
    R[2][0] = xz - wy, R[2][1] = yz + wx, R[2][2] = 1.0f - (yy + xx);
}

static void instance_rows(const InsInstance *in, float rows[3][4])
{
    float R[3][3];
    instance_rot(in, R);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) rows[r][c] = R[r][c] * in->scale[c];
        rows[r][3] = in->pos[r];
    }
}

/* Light 0 as 0x402df0 places it every frame (FORMAT_COL_VIS_LIT.md §3.2): at the eye + 1500 right + 1250 up + 2000
 * forward, with right the camera object's forward x up (camera_axes), and a range of the distance to the player
 * (App+0x9c, the type 1 object, at +0xc) + 800. Level index 3 (MG_02) skips it: light 0 stays where 0x406ef0 put it
 * at the load, (1e5, 1e5, 1e5) with range sqrt(6.75e10). The other lights' range is 0, so no query finds them */
static void light_place(World *w, const float eye[3], float yaw, float pitch)
{
    if (!w->nlight || w->light_fixed) return;
    float r[3], u[3], f[3];
    camera_axes(yaw, pitch, r, u, f);
    for (int k = 0; k < 3; k++) w->light[k] = eye[k] + 1500 * r[k] + 1250 * u[k] + 2000 * f[k];
    for (uint32_t i = 0; w->obj && i < w->ins.nslots; i++) {
        const Obj *o = &w->obj[i];
        if (o->type != 1 || o->model < 0) continue;
        float p[3];
        obj_at(w, o, p);   /* her +0xc, not the .ins placement she started from */
        float dx = p[0] - w->light[0], dy = p[1] - w->light[1], dz = p[2] - w->light[2];
        w->light_range = sqrtf(dx * dx + dy * dy + dz * dz) + 800;
        break;
    }
}

/* c5..c16 of an object's skinned draws (0x442790 fills its render block, 0x426650 uploads it; FORMAT_VSH.md §4.4).
 * Mode 5 (SkinnedCartoon) when +0x128 has 0x20, else 7 (2bones_skin). c5 = +0x134 bytes / 128. c6 = 1, or for mode 5
 * the renderer's ambient (0x423660: white) x 0.5. Mode 5 takes its lights from the query 0x434950 ran in the object's
 * tick when +0x128 has 0x41 (0x41fc20, list 2): the lights whose sphere reaches the object's, dist < +0xbc + range, by
 * weight, at most 4; c13.xy = (1, 0) with light 0, (0, 1) without. Mode 7 takes the renderer's list (+0x407b8), empty
 * in every scene probed. c6.w = the object's alpha (obj_alpha). Returns the mode */
static int obj_look(const World *w, const Obj *o, SkinBlock *cb, float alpha)
{
    int mode = o->look & 0x20 ? 5 : 7;
    for (int k = 0; k < 3; k++) cb->ambient[k] = (float)(o->color >> (16 - 8 * k) & 0xFF) * (1.0f / 128);
    cb->ambient[3] = 1;
    for (int k = 0; k < 4; k++) {
        cb->modulate[k] = k == 3 ? alpha : mode == 5 ? 0.5f : 1;
        cb->add[k] = 0;
        cb->light_pos[k][0] = cb->light_pos[k][1] = cb->light_pos[k][2] = 1e10f, cb->light_pos[k][3] = 1;
        cb->inv_radius[k] = 1e10f;
        memset(cb->light_color[k], 0, sizeof cb->light_color[k]);
    }
    int lit = 0;
    if (mode == 5 && (o->look & 0x41) && w->nlight) {
        float p[3];
        obj_at(w, o, p);
        float dx = p[0] - w->light[0], dy = p[1] - w->light[1], dz = p[2] - w->light[2];
        lit = sqrtf(dx * dx + dy * dy + dz * dz) < o->radius + w->light_range;
    }
    if (lit) {   /* the .lit colour is white: 255 / 128 */
        memcpy(cb->light_pos[0], w->light, sizeof w->light);
        cb->inv_radius[0] = 1 / w->light_range;
        cb->light_color[0][0] = cb->light_color[0][1] = cb->light_color[0][2] = 255.0f / 128;
    }
    if (mode == 5) cb->light_color[0][0] = lit ? 1.0f : 0.0f, cb->light_color[0][1] = lit ? 0.0f : 1.0f;
    return mode;
}

/* the skinned pipeline for a material, by its blend mode as the world pass picks them (0x423780 sets the states;
 * the faded objects' *_ALPHAONLY / *_ZWRITE_A are draw_obj's, docs/FADE.md §4; the *_2S, SKIN_BLEND_A and SKIN_ADD_*
 * variants are still open, RENDER_STATES.md §8). -1 = skip */
static int skin_pipeline(const World *w, uint32_t mi, int pass)
{
    if (mi >= w->mat.nmat) return -1;   /* 0xFFFFFFFF: no material, nothing to draw */
    const Material *m = &w->mat.mat[mi];
    if (m->mode & MAT_MODE_BACKDROP) return -1;
    switch (m->mode & 0xF) {
    case MAT_MODE_ALPHATEST: return pass == 0 ? RHI_PIPE_SKIN_AT : -1;
    case MAT_MODE_BLEND: return pass == 1 ? (m->a[1] ? RHI_PIPE_SKIN_BLEND : RHI_PIPE_SKIN_BLEND_ZWRITE) : -1;
    case MAT_MODE_ADD: return pass == 1 ? RHI_PIPE_SKIN_ADD : -1;
    default: return pass == 0 ? RHI_PIPE_SKIN : -1;
    }
}

/* skin_pipeline for draw_obj's pass: 1 every blended pack, 4, 5 and 6 those of render mode 1, 4 and 5 */
static int pack_pipeline(const World *w, uint32_t mi, int pass)
{
    int pipe = skin_pipeline(w, mi, pass == 1 || pass >= 4);
    if (pass >= 4 && pipe != (pass == 4 ? RHI_PIPE_SKIN_BLEND_ZWRITE : pass == 5 ? RHI_PIPE_SKIN_BLEND
                                                                                 : RHI_PIPE_SKIN_ADD)) return -1;
    return pipe;
}

/* +0x78 as the draw reads it: 0 in the frame a placer drew the object (Obj.sgen, dial_place), which then set 10 */
static float obj_clear(const World *w, const Obj *o)
{
    return o->sgen && o->sgen == w->pose_gen ? 0.0f : o->clear;
}

/* The alpha of 0x442790: a = (1 - +0x78)(1 - +0x7c). At 0.99216 (253/255) and above the object is opaque (a = 1, render
 * mode 0). Below, its opaque and alpha-tested packs get render mode 1 when the distance cut fades it (+0x7c != 0),
 * else 3 (only +0x78); blended and additive packs keep their own modes (4 or 1, 5), and additive ones also get
 * c6.rgb x a (0x442e73). *fmode = 0, 1 or 3 */
static float obj_alpha(const World *w, const Obj *o, int *fmode)
{
    float a = (1 - obj_clear(w, o)) * (1 - o->fade);
    if (!(a < 0.99215686f)) {
        *fmode = 0;
        return 1;
    }
    *fmode = o->fade != 0 ? 1 : 3;
    return a;
}

/* The instances' animation state: every instance starts on animation 0, held at its start (ctor 0x4345b0), until a
 * message moves it. Returns -1 when out of memory */
static int anim_setup(World *w)
{
    uint32_t most = 0;
    w->astate = calloc(w->ins.nmodel ? w->ins.nmodel : 1, sizeof *w->astate);
    if (!w->astate) return -1;
    for (uint32_t i = 0; i < w->ins.nmodel; i++) {
        const InsModel *m = &w->ins.model[i];
        if (m->nnode > most) most = m->nnode;
        if (!(w->astate[i] = calloc(m->ninst ? m->ninst : 1, sizeof **w->astate))) return -1;
        for (uint32_t k = 0; k < m->ninst; k++) anim_state_init(&w->astate[i][k]);
    }
    if (!(w->pc = calloc(PC_N, sizeof *w->pc))) return -1;
    for (uint32_t k = 0; k < PC_N; k++) w->pc[k].stamp = 0xffffffffu;   /* 0x4446ce */
    return (w->pose = malloc((most + 1) * sizeof *w->pose)) ? 0 : -1;
}

/* The second half of 0x4147b0: the objects of the sectors of the entry's kept pairs, each sector once, in the
 * order of its list, an object only when its floor group (+0x18) is in this frame's group list. Each one goes to the
 * head of gel+0x44 (0x41494c), so the list is the walk backwards: the last pair's sector first (tools/pickfxcmp.py
 * --list-at, docs/FORMAT_INS.md). Without an entry (or without .vis data) the viewer offers every attached object,
 * as it draws every batch. With cv each object taken gets +8 bit 0x80 there, as the walk does: set at once with bit
 * 0x20 (0x414963), else its cull (slot 7), whose clock can move it to a sector's head (obj_clock) */
/* The cull's view for obj_list: frustum 0 = no view known (the free eye of --vis-pos): every object passes, and the
 * base class's cull still poses it */
typedef struct {
    Mat4 vp;
    float xs, ys, now;
    const float *eye;
    int frustum;
} CullView;

static int obj_cull(World *w, Obj *o, const Mat4 *vp, float xs, float ys, const float eye[3], float now);
static void draw_pose(World *w, const Obj *o, float now, int *anim, float *frame);
static float class_radius(uint32_t type);

static int cull_view(World *w, Obj *o, const CullView *cv)
{
    if (cv->frustum) return obj_cull(w, o, &cv->vp, cv->xs, cv->ys, cv->eye, cv->now);
    const InsModel *md = &w->ins.model[o->model];
    int sphere = class_radius(o->type) > 0;
    if ((md->nmesh || md->nhull) && (sphere ? !slot3_stub(o->type) : md->bbox >= 1 && md->bbox <= md->nnode)) {
        if (is_cloud(o->type)) cloud_tap(w, (uint32_t)(o - w->obj));   /* 0x4355dd: its slot 3 (1) counts */
        obj_clock(w, (int32_t)(o - w->obj), cv->now);
        if (o->dark) return 0;
    }
    return 1;
}

static void list_put(World *w, int32_t i, const CullView *cv)   /* 0x414949: i joins the frame's list, then its cull */
{
    Obj *o = &w->obj[i];
    o->stamp = w->stamp;
    o->drawn = 0;
    w->listed[w->nlisted++] = i;
    if (cv && o->model >= 0) o->drawn = obj_bit20(w, i) || cull_view(w, o, cv);   /* +8 bit 0x80 (slot 7) */
}

/* 0x41c300: what the camera zones show, after the walk of the sectors */
static void zones_list(World *w, const CullView *cv)
{
    for (int k = 0; k < w->nzon; k++) {
        const ZoneRec *z = &w->zrec[w->zon[k]];
        if (z->kind == 0) {
            Obj *o = (uint32_t)z->target < w->ins.nslots ? &w->obj[z->target] : NULL;
            if (!o || o->model < 0 || o->stamp == w->stamp || o->floor == -1) continue;
            o->dark = !(w->gmark[o->floor] & 2) && !(o->floor2 >= 0 && (w->gmark[o->floor2] & 3) == 3);
            list_put(w, z->target, cv);
        } else if ((z->kind == 1 || z->kind == 2) && (uint32_t)z->target < w->gel.ngroup) {
            w->gmark[z->target] |= 3;
            for (uint32_t i = 0; i < w->ins.nslots && z->kind == 2; i++) {
                Obj *o = &w->obj[i];
                if (o->model < 0 || o->stamp == w->stamp || o->floor != z->target) continue;
                o->dark = 0;
                list_put(w, (int32_t)i, cv);
            }
        }
    }
}

static void obj_list(World *w, const VisEntry *e, int32_t floor, const CullView *cv)
{
    uint32_t ns;
    w->stamp++;
    w->nlisted = 0;
    if (!w->obj) return;
    for (int k = 0; k < w->nzon; k++) {   /* 0x41c2d9: stamped as listed already, so nothing below lists it */
        const ZoneRec *z = &w->zrec[w->zon[k]];
        if (z->kind == 3 && (uint32_t)z->target < w->ins.nslots)
            w->obj[z->target].stamp = w->stamp, w->obj[z->target].drawn = 0;
    }
    if (e)
        ns = vis_sectors(&w->gel, &w->vis, e, floor, w->sect);
    else if (w->have_vis)
        ns = 0;   /* an eye with no .vis entry: 0x4145f0 keeps the lookup's 0 (0x4143c0) and 0x4147b0 lists nothing
                   * (Level_05's (0, 0, 0) before the camera's first motion: an empty list, out/b170/py/ltr.py) */
    else
        for (ns = 0; ns < w->nhead; ns++) w->sect[ns] = ns;
    for (uint32_t k = 0; k < ns; k++)
        for (int32_t i = w->head[w->sect[k]], nx; i != -1; i = nx) {
            Obj *o = &w->obj[i];
            nx = o->next;   /* read before the cull, whose clock can move o to a sector's head (obj_clock) */
            if (o->stamp == w->stamp || o->floor == -1 || (e && !(w->gmark[o->floor] & 1))) continue;
            o->dark = 0;
            list_put(w, i, cv);
        }
    zones_list(w, cv);
    for (uint32_t a = 0, b = w->nlisted; a + 1 < b; a++, b--) {
        int32_t t = w->listed[a];
        w->listed[a] = w->listed[b - 1];
        w->listed[b - 1] = t;
    }
}

/* The frame's list in --time's ticks, which draw no frame: 0x4026a0, which Game::Frame (0x4030f1) calls after the
 * players' update (her volume query) and the cameras and before the walk 0x402990, from camera 0's eye as the tick's
 * cameras left it (the frame's cull, cull_world), then slot 18 for the objects that left it. The game camera's
 * holder once it has a motion, before that the point (0, 0, 0) with no view (camera 0's eye until its first motion:
 * Level_04's list there steps 3 of its 31 NPCs, Level_05's (0, 0, 0) has no .vis entry and lists nothing); the free
 * camera's eye with --cam, --vis-pos's point with it */
static void tick_list(World *w)
{
    static const float origin[3] = { 0, 0, 0 };
    const float *at = w->pre_eye;
    int live = w->game_cam && !w->pre_eye_fixed && cam_live(&w->camera);
    if (w->game_cam && !w->pre_eye_fixed)
        at = live ? cam_cur(&w->camera)->eye : origin;   /* camera 0's eye before its first motion is (0, 0, 0):
                                                          * 0x4026a0's point at 0x402722 on Level_04 until the walk
                                                          * after the VM's tick at 10 (out/b170/py/ltr.py) */
    int32_t sect = -1, floor = -1;
    const VisEntry *e = cull_world(w, at, &sect, &floor, w->vm ? vm_now(w, w->vm->time) : 0, 1);
    /* the list's cull with camera 0's view (its holder, as the window draws it) at the original's 640 x 480 (the
     * shots' frustum (P00, P11) = (1.428, 1.904)) or the window's wider picture; only the free eye's point without it */
    CullView cv = { .now = w->vm ? vm_now(w, w->vm->time) : 0, .eye = at };
    if (live) {
        const CamHolder *ch = cam_cur(&w->camera);
        float yaw = atan2f(ch->f[0], ch->f[2]), pitch = asinf(ch->f[1] > 1 ? 1 : ch->f[1] < -1 ? -1 : ch->f[1]);
        float fov = 2 * atanf(tanf(ch->fov * 3.14159265f / 360) * 0.75f);
        Mat4 v = view_matrix(ch->eye, yaw, pitch), p = proj_matrix(fov, view_aspect(w), 6, 70000);
        cv.vp = mul(&v, &p);
        cv.xs = p.m[0][0], cv.ys = p.m[1][1];
        cv.frustum = 1;
    }
    obj_list(w, e, floor, &cv);
    w->lists = 1;
    npc_unlisted(w);
    spin_unlisted(w);
    hive_unlisted(w);
    /* OLIST t n slot:sector .. in the list's order (tools/pickfxcmp.py, out/b170/py/ltr.py): the list of the first
     * frame at S or later, as the original's at its walk 0x402990; once (a second frame at the same time wrote it
     * again before step 174) */
    for (int k = 0; w->animlog && w->vm && k < w->nlist_log; k++)
        if (w->list_log[k] <= w->vm->time) {
            w->list_log[k] = INT32_MAX;
            fprintf(w->animlog, "OLIST %d %u", w->vm->time, w->nlisted);
            for (uint32_t i = 0; i < w->nlisted; i++)
                fprintf(w->animlog, " %d:%d", w->listed[i], w->obj[w->listed[i]].sector);
            fputc(10, w->animlog);
        }
}

/* her axes +0x34, +0x40, +0x4c as 0x453670 builds them from her facing f (S+0x10), unscaled, row after row: f once
 * more normalized (1 / sqrt((z z + y y) + x x) times each), d = (-fx, fy, -fz), +0x34 = d x up = (fz, 0, -fx),
 * +0x40 = up x +0x34 = -f, +0x4c = up = (0, 1, 0) (exact for up = (0, 1, 0); docs/TOOLS.md §4) */
static void player_axes(const float f0[3], float ax[9])
{
    float len = sqrtf((f0[2] * f0[2] + f0[1] * f0[1]) + f0[0] * f0[0]), f[3] = { f0[0], f0[1], f0[2] };
    if (len > 0) {
        float inv = 1 / len;
        for (int k = 0; k < 3; k++) f[k] = inv * f0[k];
    }
    const float a[9] = { f[2], 0, -f[0], -f[0], 0, -f[2], 0, 1, 0 };
    memcpy(ax, a, sizeof a);
}

/* the object's world matrix (inst+0x34..+0x54, +0xc): the .ins placement, or what its soft press made of it. A soft
 * press with a running path: +0xc is one field that the soft tick (0x4b32b6, from its body) and the path follower
 * (0x43fe40, before each pose) both write, and the follower's comes last before every pose, the floor's, the walls',
 * the platform motion's and the draw's (the queries pose a stale object first, 0x438490); so the body's matrix at the
 * path's point (Level_01's leaf 0x48, Level_03's 0x19, 0x9a, 0x188, 0x189: 122 [inst, 3] and a path). The body never reads
 * +0xc (0x4b3570: only the trajectory test 0x4b4ba5). Once the path has stopped its next tick has the body's again */
static void obj_base(const World *w, const Obj *o, Mat34 *base)
{
    if (o->soft) {
        memcpy(base->m, o->soft->rows, sizeof base->m);
        if (o->tj_own)
            for (int r = 0; r < 3; r++) base->m[r][3] = o->rows[r][3];
    } else if (o->placed) memcpy(base->m, o->rows, sizeof base->m);
    else instance_rows(&w->ins.model[o->model].inst[o->inst], base->m);
    if (o->type == 1 && (int32_t)(o - w->obj) == w->player_slot) {   /* she stands on the floor (player_feet) */
        if (w->player_started) {   /* and turns with her facing (player_axes), or as her update's smoothing left
                                    * her axes (player_smooth), times her scale */
            float built[9];
            const float *ax = w->player.ax;
            if (!w->player.ax_own) player_axes(w->player.face, built), ax = built;
            /* her own scale: 0x451ce0 copies her rows into the friend she wears */
            const float *s = w->ride.on ? w->ride_scale : w->her_model >= 0 ?
                             w->ins.model[w->her_model].inst[w->her_inst].scale : w->ins.model[o->model].inst[o->inst].scale;
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++) base->m[r][c] = ax[3 * c + r] * s[c];
        }
        for (int r = 0; r < 3; r++) base->m[r][3] = w->player.pos[r];
    }
}

/* the object's +0xc as the frame has it: the translation of its base (her feet for the player) */
static void obj_at(const World *w, const Obj *o, float p[3])
{
    Mat34 b;
    obj_base(w, o, &b);
    p[0] = b.m[0][3], p[1] = b.m[1][3], p[2] = b.m[2][3];
}

/* the object's nodes posed at now from base into w->pose (its clock, then 0x43e1c0) */
static void obj_pose_at(World *w, const Obj *o, const Mat34 *base, float now, int *anim, float *frame)
{
    const InsModel *md = &w->ins.model[o->model];
    anim_clock(&w->astate[o->model][o->inst], md, now, w->fdt, anim, frame);
    anim_pose(&w->astate[o->model][o->inst], md, &w->names, *anim, *frame, base, w->pose);
    if (o->type == 11 && o->crate && o->crate->state == 1) crate_pose(w, o);   /* its slot 3 0x4701e0 */
}

/* the object's nodes posed at now into w->pose from its world matrix */
static void obj_pose(World *w, const Obj *o, float now, int *anim, float *frame)
{
    Mat34 base;
    obj_base(w, o, &base);
    obj_pose_at(w, o, &base, now, anim, frame);
}

/* +8 bit 0x20 at the clock's end, which skips the relink. The original's object tables at the shots (tools/shotcmp.py's
 * .insts) have it on every attached object of types 1, 100..102, 111, 130 and 270, on the instances with a trajectory
 * (+0x8c: the clock's 0x43fe40 sets it before the test), on what the classes carry (Obj.moves) and on her tools, which
 * she re-cells at her hand. The list's walk (0x414963) marks these drawn without their cull */
static int obj_bit20(const World *w, int32_t slot)
{
    const Obj *o = &w->obj[slot];
    if (o->moves || w->ins.model[o->model].inst[o->inst].traj) return 1;
    switch (o->type) {
    case 1: case 100: case 101: case 102: case 111: case 130: case 270: return 1;
    }
    for (int k = 0; k < TOOL_NCTL; k++)
        if (w->tools.ctl[k].obj == slot) return 1;
    return w->tools.extra == slot;
}

/* The clock 0x4438a0 as slot 3 (0x434950) and the pickups' slot 20 (0x464f40) reach it: nothing for a detached object
 * (+0x1c = -1), else once a frame (+0x64 against [[0x50d174]], World.pose_gen) it poses the object and ends
 * (0x44449f) with the relink 0x413ab0(+0x6c) unless +8 & 0x20: out of its sector's list, then at the head of the list
 * of the sector under +0x6c, with the floor group there. +0x6c is the translation of the posed matrix of the model's
 * first top-level node (S+0x68), or of the next sibling after it that is not of kind 0x80. So the objects posed in a
 * frame move to their sectors' heads in the order they are posed, and one whose root node has left its sector changes
 * sector (docs/FORMAT_INS.md §9). Returns 1 when it posed: w->pose then holds the object's nodes.
 * Both callers first ask the pose cache (pc_test; slot 3 only while the fade +0x78 is below 0.01): on a hit the clock
 * copies the cached pose (0x4439e5) and ends there, with no relink, unless the object has a path (+0x8c). After a
 * clock that ran without a hit, pc_keep files the pose when the object stands still. So a still object moves to its
 * sector's head only in the frame its pose is filed, and not again while the entry lasts (FORMAT_INS.md §9.1) */
static int pc_test(World *w, Obj *o);
static void pc_keep(World *w, Obj *o);

static int obj_clock(World *w, int32_t slot, float now)
{
    Obj *o = &w->obj[slot];
    if (o->model < 0 || o->sector == -1 || o->pgen == w->pose_gen || !w->pose || !w->astate || w->hold) return 0;
    if (o->type == 11) {   /* type 11's slot 3 (0x4701e0) poses without the clock */
        o->pgen = w->pose_gen;
        int a;
        float f;
        obj_pose(w, o, now, &a, &f);
        return 1;
    }
    /* slot 20 of the pickups (0x464f40) asks the cache whatever the fade; slot 3 (0x434950) below 0.01 (0x4bb28c) */
    const int hit = w->pc && (slot3_stub(o->type) || o->clear < 0.01f) && pc_test(w, o);
    o->pgen = w->pose_gen;
    traj_step(w, o, now);   /* 0x4438d8: 0x43fe40 when +0x8c is set */
    int a;
    float f;
    obj_pose(w, o, now, &a, &f);
    const InsInstance *in = &w->ins.model[o->model].inst[o->inst];
    const int path = in->traj && in->ntraj;
    if (!hit && w->pc) pc_keep(w, o);   /* 0x434e10 / 0x434e50 after a clock that ran (0x434a2a) */
    if (hit && !path) return 1;   /* 0x4439e5: the cached pose, no relink */
    if (o->sph != 2) o->sph = 0;   /* 0x443977: the full clock; the cull keeps the sphere again (obj_cull) */
    if (obj_bit20(w, slot)) return 1;
    const InsModel *md = &w->ins.model[o->model];
    int32_t k = (int32_t)md->first_top;
    while (k >= 1 && (uint32_t)k <= md->nnode && (md->node[k - 1].flags & 0xff) == 0x80) k = md->node[k - 1].next_sibling;
    if (k < 1 || (uint32_t)k > md->nnode) return 1;
    float p[3] = { w->pose[k].m[0][3], w->pose[k].m[1][3], w->pose[k].m[2][3] };
    obj_detach(w, (uint32_t)slot);
    obj_attach_at(w, (uint32_t)slot, p);
    return 1;
}

/* 0x434d70: a hit when the object stands still (+0xc4 = 0) and its entry still holds its +0xc, +0xd0 and +0xd4 (another
 * object may have taken it since); the entry becomes its bucket's newest (0x4447c0). A miss forgets the entry, unless
 * the object moves: then the test is skipped and the entry kept (pc_keep forgets it) */
static int pc_test(World *w, Obj *o)
{
    const InsAnimState *st = &w->astate[o->model][o->inst];
    if (st->speed != 0 || !o->pc_e) return 0;
    PoseCacheEntry *e = &w->pc[o->pc_e - 1];
    float p[3];
    obj_at(w, o, p);
    if (e->pos[0] == p[0] && e->pos[1] == p[1] && e->pos[2] == p[2] && e->frame == st->pos && e->anim == st->slot[0]) {
        e->use = ++w->pc_use;
        e->stamp = w->pose_gen;
        return 1;
    }
    o->pc_e = 0;
    return 0;
}

/* 0x434e10, then 0x434e50(0, 0): a still object (+0xc4 = 0, +0xa8 set) files its pose: the first bucket large
 * enough (none: +0xa8 = 0, never again), then 0x444820 from it upward: the bucket's oldest entry unless it was taken
 * or hit in this frame (0x4447f0), else the next bucket; none at all: no entry this time. A moving one forgets its entry */
static void pc_keep(World *w, Obj *o)
{
    const InsAnimState *st = &w->astate[o->model][o->inst];
    if (st->speed != 0 || o->pc_no) {
        o->pc_e = 0;
        return;
    }
    const InsModel *md = &w->ins.model[o->model];
    const uint32_t need = (3 * md->nnode + md->nmesh) * 16 + 4;
    uint32_t b = 0, base = 0;
    while (b < PC_NB && !(need < (uint32_t)pc_size[b] - 0x40)) base += pc_count[b++];
    o->pc_e = 0;
    if (b == PC_NB) {
        o->pc_no = 1;
        return;
    }
    for (; b < PC_NB; base += pc_count[b++]) {
        uint32_t old = base;
        for (uint32_t k = base + 1; k < base + pc_count[b]; k++)
            if (w->pc[k].use < w->pc[old].use) old = k;
        PoseCacheEntry *e = &w->pc[old];
        if (e->stamp == w->pose_gen) continue;
        obj_at(w, o, e->pos);
        e->anim = st->slot[0];
        e->frame = st->pos;
        e->stamp = w->pose_gen;
        e->use = ++w->pc_use;
        o->pc_e = (int32_t)old + 1;
        return;
    }
}

/* ---- the shadows (class_429850, the manager [0x50ba3c]; RENDER_STATES.md §4.1) ----
 * 0x429620(obj), from the frame's update for the listed objects of kind 1 (0x402fad) and for the player's bodies
 * (0x4031da), with vertex shaders (Renderer+0x29): only an object whose model has hull nodes (S+0x34), posed since
 * its last shadow (+0x148 against +0x64: the port builds once a drawn frame, as its draw poses the listed objects
 * then) and whose +0x128 has bit 1. Its lights are those of its light record (+0x130,
 * list 2: the query of 0x434950 for +0x128 & 0x41; light 0 when the object's sphere reaches its range), at most +0x13c
 * of them. Each light at distance d and range r weighs f = 1 - d / r (0 past r); the last one allowed less the next
 * one's weight when there are more; f at most 1, then the darkness a + (b - a) f (+0x140, +0x144), 1 at most, and no
 * shadow at 0.005 or below (0x4bbff0). The object is its own root: no game object ever gets a parent (+0x138 is 0
 * from the base ctor 0x4345e8 and SetTypeInstance's copy), and her second body (0x452ee0(1), the butterfly +0xc00 in
 * her states 2 and 3) never has +0x128 bit 1 or a +0x13c, so it casts nothing (RENDER_STATES.md §4.1) */
static void shadow_add(World *w, const StsVertex *v, uint32_t n, float key)
{
    if (w->nshv == w->capshv) {
        uint32_t c = w->capshv ? 2 * w->capshv : 64;
        ShadowStrip *p = realloc(w->shv, c * sizeof *p);
        if (!p) return;
        w->shv = p, w->capshv = c;
    }
    if (w->nshv_v + n > w->capshv_v) {
        uint32_t c = w->capshv_v ? 2 * w->capshv_v : 4096;
        while (c < w->nshv_v + n) c *= 2;
        StsVertex *p = realloc(w->shv_v, c * sizeof *p);
        if (!p) return;
        w->shv_v = p, w->capshv_v = c;
    }
    memcpy(w->shv_v + w->nshv_v, v, n * sizeof *v);
    w->shv[w->nshv++] = (ShadowStrip){ key, w->nshv_v, n };
    w->nshv_v += n;
}

/* 0x428e90(obj, light, key): per hull node of the model (S+0x38, the nodes whose +0x88's node shares a bit with the
 * object's +0x150: the base ctor's -1, all), the light into the node's frame (0x4a9e60 with the object's scale), each
 * polygon lit when n.(-l) - n.p0 > 0 (p0 its first point; floats at the game's 24-bit x87, in its order). An edge of a
 * lit polygon whose neighbour beyond it (the node's extra list N+0x8c) is not lit is on the outline: up to 64 edges
 * (its stack buffer), chained by moving, for each edge j, every later edge that starts where j ends to j + 1. With more
 * than 2 edges: their starts into the world (the node's matrix), then two strips, colour 0: the sides, each point and
 * itself + 100 (0x4bb258) x (it - the light), closed on the first (2n + 2 points), and the cap, the points taken from
 * both ends in turn (0, 1, n - 1, 2, n - 2, ...) */
static void shadow_volume(World *w, const Obj *o, const float L[3], float key)
{
    const InsModel *md = &w->ins.model[o->model];
    float sc[3];
    obj_scale(w, o, sc);
    for (uint32_t h = 0; h < md->nhull; h++) {
        uint32_t nd = md->hull[h];
        const InsNode *n = &md->node[nd - 1];
        if (!n->npoly || !n->adj || !md->pt) continue;
        Mat34 inv;
        mat34_inverse_scaled(&w->pose[nd], sc, &inv);
        const float (*a)[4] = inv.m;
        float lx = -(((a[0][0] * L[0] + a[0][2] * L[2]) + a[0][1] * L[1]) + a[0][3]);
        float ly = -(((a[1][0] * L[0] + a[1][2] * L[2]) + a[1][1] * L[1]) + a[1][3]);
        float lz = -(((a[2][2] * L[2] + a[2][1] * L[1]) + a[2][0] * L[0]) + a[2][3]);
        uint8_t lit[512];
        uint32_t np = n->npoly < 512 ? n->npoly : 512;
        for (uint32_t k = 0; k < np; k++) {
            const InsPoly *y = &n->poly[k];
            const float *pl = y->plane, *p = md->pt[y->idx[0]];
            float d = -((pl[2] * p[2] + pl[1] * p[1]) + pl[0] * p[0]);
            lit[k] = ((pl[2] * lz + pl[1] * ly) + pl[0] * lx) + d > 0;
        }
        uint32_t e[64][2], ne = 0, off = 0;
        for (uint32_t k = 0; k < np; off += n->poly[k].n, k++) {
            const InsPoly *y = &n->poly[k];
            if (!lit[k]) continue;
            for (uint32_t j = 0; j < y->n && off + j < n->nadj; j++) {
                uint32_t q = n->adj[off + j];
                if (q < np && lit[q]) continue;
                if (ne == 64) break;
                e[ne][0] = y->idx[j], e[ne][1] = y->idx[j + 1 < y->n ? j + 1 : 0], ne++;
            }
        }
        for (uint32_t j = 0; j + 2 < ne; j++)   /* 0x42911a */
            for (uint32_t m = j + 2; m < ne; m++)
                if (e[m][0] == e[j][1]) {
                    uint32_t t0 = e[j + 1][0], t1 = e[j + 1][1];
                    e[j + 1][0] = e[m][0], e[j + 1][1] = e[m][1];
                    e[m][0] = t0, e[m][1] = t1;
                }
        if (ne <= 2) continue;
        const float (*m)[4] = w->pose[nd].m;
        float wp[64][3];
        for (uint32_t k = 0; k < ne; k++) {
            const float *p = md->pt[e[k][0]];
            wp[k][0] = ((p[0] * m[0][0] + m[0][1] * p[1]) + m[0][2] * p[2]) + m[0][3];
            wp[k][1] = ((m[1][1] * p[1] + p[0] * m[1][0]) + m[1][2] * p[2]) + m[1][3];
            wp[k][2] = ((m[2][1] * p[1] + p[0] * m[2][0]) + m[2][2] * p[2]) + m[2][3];
        }
        StsVertex v[2 * 64 + 2];
        memset(v, 0, sizeof v);
        for (uint32_t k = 0; k <= ne; k++) {
            const float *p = wp[k < ne ? k : 0];
            float dx = p[0] - L[0], dy = p[1] - L[1], dz = p[2] - L[2];
            v[2 * k].x = p[0], v[2 * k].y = p[1], v[2 * k].z = p[2];
            v[2 * k + 1].x = dx * 100.0f + p[0], v[2 * k + 1].y = dy * 100.0f + p[1], v[2 * k + 1].z = dz * 100.0f + p[2];
        }
        shadow_add(w, v, 2 * ne + 2, key);
        memset(v, 0, sizeof v);
        v[0].x = wp[0][0], v[0].y = wp[0][1], v[0].z = wp[0][2];
        for (uint32_t k = 1, lo = 1, hi = ne - 1, back = 0; k < ne; k++, back = !back) {
            const float *p = back ? wp[hi--] : wp[lo++];
            v[k].x = p[0], v[k].y = p[1], v[k].z = p[2];
        }
        shadow_add(w, v, ne, key);
    }
}

static void shadow_obj(World *w, int32_t slot, float now)
{
    Obj *o = &w->obj[slot];
    if (o->model < 0 || o->sector == -1 || !w->ins.model[o->model].nhull || !(o->look & 1)) return;
    if (!o->pgen || o->shadow_gen == w->shv_frame) return;   /* +0x148 against +0x64: the draw poses it this frame */
    o->shadow_gen = w->shv_frame;
    if (o->shadow_n < 1 || !(o->look & 0x41) || !w->nlight) return;
    float p[3];
    obj_at(w, o, p);
    float dx = w->light[0] - p[0], dy = w->light[1] - p[1], dz = w->light[2] - p[2];
    float d = sqrtf((dz * dz + dy * dy) + dx * dx);
    if (!(d < o->radius + w->light_range)) return;   /* light 0 not in its record: no light */
    float f = d <= w->light_range ? 1.0f - d / w->light_range : 0.0f;
    if (f > 1) f = 1;   /* one light: no next one to take off */
    float k = (o->shadow_b - o->shadow_a) * f + o->shadow_a;
    if (k > 1) k = 1;
    else if (!(k > 0.005f)) return;
    int anim;
    float frame;
    draw_pose(w, o, now, &anim, &frame);
    shadow_volume(w, o, w->light, k);
}

/* the frame's shadows: the listed objects drawn this frame (0x402f4c), then the player (0x4031bd) */
static void shadow_build(World *w, float now)
{
    w->nshv = w->nshv_v = 0;   /* 0x428e80 at the frame's start */
    w->shv_frame++;
    if (!w->obj || !w->pose || !w->astate) return;
    for (uint32_t i = 0; i < w->nlisted; i++)
        if (w->listed[i] >= 0 && w->obj[w->listed[i]].drawn) shadow_obj(w, w->listed[i], now);
    /* her bodies (0x4031a4): Game::Frame casts them only while the VM's hold [0x5349b4]+8 is clear, read after the
     * frame's walks (the lock's sequence 0x4674a0 states 1..5, message 1172): no shadow from her while a gate opens */
    if (w->player_slot >= 0 && !w->hud.vm8) shadow_obj(w, w->player_slot, now);
}

/* 0x429b90 (the manager's slot 0, at the end of 0x40adf0's first pass over the views, before the instances): with a stencil (Renderer+0x28), per darkness of the list (the
 * head's +8, compared as bits) the volumes of that darkness, faces culled CCW with stencil +1 (wrapping), then culled
 * CW with -1, adding their black; then a full-screen quad, no depth test, black with alpha darkness x 255, alpha
 * blended where 0x80 <= stencil, which it sets back to 0 */
static void draw_shadows(RhiDevice *dev, World *w, const Mat4 *vp, int rw, int rh)
{
    if (!w->nshv) return;
    rhi_set_constants(dev, 1, vp, sizeof *vp);   /* no texture: the pipelines' WHITE reads none, and stage 1 keeps
                                                 * the ramp the skinned draws bind once */
    uint8_t *done = calloc(w->nshv, 1);
    if (!done) return;
    for (uint32_t g = 0; g < w->nshv; g++) {
        if (done[g]) continue;
        float key = w->shv[g].key;
        uint32_t kb, b;
        memcpy(&kb, &key, 4);
        for (int pass = 0; pass < 2; pass++) {
            rhi_set_pipeline(dev, pass ? RHI_PIPE_SHADOW_VOLUME_DECR : RHI_PIPE_SHADOW_VOLUME_INCR);
            for (uint32_t i = g; i < w->nshv; i++) {
                memcpy(&b, &w->shv[i].key, 4);
                if (done[i] || b != kb || w->shv[i].n < 3) continue;
                rhi_draw_immediate(dev, RHI_TRIANGLE_STRIP, w->shv_v + w->shv[i].first, w->shv[i].n, sizeof(StsVertex));
            }
        }
        for (uint32_t i = g; i < w->nshv; i++) {
            memcpy(&b, &w->shv[i].key, 4);
            if (b == kb) done[i] = 1;
        }
        uint32_t c = (uint32_t)(int32_t)(key * 255.0f) << 24;   /* _ftol: towards 0 */
        TextVtx q[4] = { { 0, 0, 0, 1, c, 0, 0 }, { 0, (float)rh, 0, 1, c, 0, 0 },
                         { (float)rw, 0, 0, 1, c, 0, 0 }, { (float)rw, (float)rh, 0, 1, c, 0, 0 } };
        rhi_set_pipeline(dev, RHI_PIPE_SHADOW_FILL);
        rhi_draw_immediate(dev, RHI_TRIANGLE_STRIP, q, 4, sizeof q[0]);
    }
    free(done);
}

/* 0x4234e0 for one viewport: in view space scaled by the projection (x' = xs x, y' = ys y, z' = z) a sphere is out
 * when |x'| > z' + 1.4142 r xs or |y'| > z' + 1.4142 r ys; no near or far plane. x', y', z' are the clip x, y, w */
static int in_frustum(const Mat4 *vp, float xs, float ys, const float c[3], float r)
{
    float x = c[0] * vp->m[0][0] + c[1] * vp->m[1][0] + c[2] * vp->m[2][0] + vp->m[3][0];
    float y = c[0] * vp->m[0][1] + c[1] * vp->m[1][1] + c[2] * vp->m[2][1] + vp->m[3][1];
    float z = c[0] * vp->m[0][3] + c[1] * vp->m[1][3] + c[2] * vp->m[2][3] + vp->m[3][3];
    float r2 = r * 1.4142f;
    return !(x > z + r2 * xs || -x > z + r2 * xs || y > z + r2 * ys || -y > z + r2 * ys);
}

/* with message 94 on (+0x118): out beyond lim = cut0 + cut1 r / 100 from the eye; within the last cut2 units +0x7c =
 * how far in (0..1). Both culls take the sphere +0xb0/+0xbc, which only the base class's computes */
static int distance_cut(const World *w, Obj *o, const float eye[3])
{
    if (!o->cut) return 1;
    const float *c = o->center;
    float ex = eye[0] - c[0], ey = eye[1] - c[1], ez = eye[2] - c[2], d2 = ex * ex + ey * ey + ez * ez;
    float lim = w->cut[0] + w->cut[1] * o->radius * 0.01f, in = lim - w->cut[2];
    if (lim * lim < d2) return 0;
    if (d2 > in * in) o->fade = (sqrtf(d2) - in) / w->cut[2];
    return 1;
}

/* The radius +0x170 of the classes whose slot 7 is 0x466430: 40 from their constructor 0x466260, unless the
 * class's init (slot 1) sets its own through 0x466380. 0 = the class culls as the base class does. Type 170's tick
 * sets its length +0x198 (obj_cull reads it, src/wind.c); types 11 (0x4701c0) and 290 (0x466700) have culls of their
 * own, not ported */
static float class_radius(uint32_t type)
{
    switch (type) {
    case 20: case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 160: case 170: return 40;
    case 240: return 120;                               /* 0x468800 */
    case 300: case 302: case 303: case 360: return 100; /* 0x4685b0, 0x466e20, 0x467e20, 0x466600 */
    case 301: return 800;                               /* 0x4680a0 */
    case 325: return 150;                               /* 0x466ab0 */
    case 326: return 200;                               /* 0x460640 */
    default: return 0;
    }
}

/* An object's cull, vtable slot 7, for one viewport: 1 = draw (+8 bit 0x80).
 * Base class (0x435590; .ins instances and most classes):
 * - a model without mesh and hull nodes passes at once;
 * - the sphere: the centre is the mean of the 8 points of the bbox node (S+0x20) through its posed matrix, the
 *   radius the distance from it to the last point (+0xb0, +0xbc); then the frustum and the distance cut.
 * Classes of 0x466430 (types 20..27 and others, class_radius): the frustum with a sphere of radius +0x170 at the
 * object's position, then the distance cut. No mesh shortcut: they are culled whatever they draw.
 * Both and the viewport mask with the bits of the floor groups +0x18 and +0x80, which with one viewport keeps it: a
 * listed object's floor group is in the list */
static int obj_cull(World *w, Obj *o, const Mat4 *vp, float xs, float ys, const float eye[3], float now)
{
    const InsModel *md = &w->ins.model[o->model];
    float cr = class_radius(o->type);
    if (o->type == 170) {   /* +0x170: its tick sets the length (0x466380) */
        const Wind *b = wind_of(w, (uint32_t)(o - w->obj));
        if (b) cr = b->radius;
    }
    o->fade = 0;
    if (o->type == 11 && o->crate && o->crate->state == 1) return 1;   /* 0x4701c0: flying, +0x7c = 0 and drawn */
    if (cr > 0) {
        if (!in_frustum(vp, xs, ys, md->inst[o->inst].pos, cr) || o->dark) return 0;
        if ((md->nmesh || md->nhull) && !slot3_stub(o->type))   /* 0x4664dd: in view, slot 3 (1) */
            obj_clock(w, (int32_t)(o - w->obj), now);
        if (!distance_cut(w, o, eye)) return 0;
        /* 0x4665d3: passed, slot 3 (1) when not posed in this frame, as the base cull's 0x435897: so a model with
         * no mesh (Level_03's blowers 1052 and 888, type 170) is posed and relinked while it is in view */
        if (!slot3_stub(o->type)) obj_clock(w, (int32_t)(o - w->obj), now);
        return 1;
    }
    const int32_t slot = (int32_t)(o - w->obj);
    if (!md->nmesh && !md->nhull) {   /* 0x4355ab -> 0x435897: slot 3 (1) when not posed in this frame, then in */
        obj_clock(w, slot, now);
        return 1;
    }
    if (md->bbox < 1 || md->bbox > md->nnode) return 1;   /* every model with a mesh has one (FORMAT_INS.md §2) */
    const InsAnimState *st = &w->astate[o->model][o->inst];
    if (!(o->sph == 1 && st->speed == 0)) {   /* 0x4355b1: a kept sphere of a still object is not posed again */
        int a;
        float f;
        if (is_cloud(o->type) && !w->hold) cloud_tap(w, (uint32_t)slot);   /* 0x4355dd: a cloud's slot 3 (1) counts */
        if (w->hold) draw_pose(w, o, now, &a, &f);
        else if (!obj_clock(w, slot, now)) {   /* slot 3: posed already in this frame, the clock not run */
            Mat34 base;
            obj_base(w, o, &base);
            anim_held(&w->astate[o->model][o->inst], md, &a, &f);
            anim_pose(&w->astate[o->model][o->inst], md, &w->names, a, f, &base, w->pose);
        }
        const Mat34 *M = &w->pose[md->bbox];
        float c[3] = { 0, 0, 0 }, q[3] = { 0, 0, 0 };
        for (int i = 0; i < 8; i++) {
            const float *p = md->bbox_pt[i];
            for (int r = 0; r < 3; r++) {
                q[r] = M->m[r][0] * p[0] + M->m[r][1] * p[1] + M->m[r][2] * p[2] + M->m[r][3];
                c[r] += q[r];
            }
        }
        for (int r = 0; r < 3; r++) o->center[r] = c[r] * 0.125f;
        float dx = o->center[0] - q[0], dy = o->center[1] - q[1], dz = o->center[2] - q[2];
        o->radius = sqrtf(dx * dx + dy * dy + dz * dz);
        /* 0x435747..0x435773: kept from now on when it stands still, has no bit 0x20, may be cached and casts no
         * shadow of its own kind (+0x128 bit 0) */
        if (o->sph == 0 && st->speed == 0 && !obj_bit20(w, slot) && !o->pc_no && !(o->look & 1)) o->sph = 1;
    }
    if (!in_frustum(vp, xs, ys, o->center, o->radius) || o->dark || !distance_cut(w, o, eye)) return 0;
    obj_clock(w, slot, now);   /* 0x435897: slot 3 (1) when not posed in this frame (a kept sphere's object) */
    return 1;
}

/* this frame's list and its cull, as text for tools/shotcmp.py, which reads the original's (gel+0x44 and the
 * object table) at its shot */
static void dump_objs(const wchar_t *path, const World *w, int32_t tick)
{
    FILE *f = _wfopen(path, L"w");
    if (!f) return;
    fprintf(f, "cut %g %g %g\ntick %d\n", w->cut[0], w->cut[1], w->cut[2], tick);
    for (uint32_t i = 0; i < w->nlisted; i++) {
        const Obj *o = &w->obj[w->listed[i]];
        fprintf(f, "inst %d %x %x %d %d %d %x %.4g %.3f %.3f %.3f %.3f\n", w->listed[i], o->drawn ? 0x81 : 1,
                o->drawn ? 1 : 0, o->floor, o->floor2, o->cut, o->type, o->fade, o->center[0], o->center[1],
                o->center[2], o->radius);
    }
    for (uint32_t k = 0; k < w->ins.nslots; k++)
        if (w->obj[k].model >= 0)
            fprintf(f, "slot %u %x %d %d %x %.1f %.1f %.1f\n", k, w->obj[k].type, w->obj[k].sector, w->obj[k].floor, 1,
                    w->ins.model[w->obj[k].model].inst[w->obj[k].inst].pos[0],
                    w->ins.model[w->obj[k].model].inst[w->obj[k].inst].pos[1],
                    w->ins.model[w->obj[k].model].inst[w->obj[k].inst].pos[2]);
    fclose(f);
}

/* Each listed object that passes the cull, drawn in list order with its pose, each pack with its palette: bone k =
 * the posed matrix of palette node k times translate(-tail) (ins_skin). Opaque and alpha-tested packs first, then the
 * blended ones. Mode 7 objects through 2bones_skin with no light (ambient x vertex colour, which MODULATE2X makes
 * texture x vertex colour at the default 0.5); mode 5 through SkinnedCartoon and the ramp (obj_look). */
/* The frame an object's pack shows: the .ins path 0x442790 asks 0x4a9bc0 for a material with more than one frame
 * (in its first layer, or more than one layer) when the instance has a texture list, which then holds it: frame 0
 * unless messages 21..25 or a face set it. Otherwise the material's own clock (0x431a80) */
static uint32_t obj_frame(const World *w, const Obj *o, uint32_t mi, double t, float now)
{
    const Material *m = &w->mat.mat[mi];
    if (o->tex.n && m->nlayers && (m->nframes[0] > 1 || m->nlayers > 1)) {
        uint32_t total = 0;
        for (uint32_t l = 0; l < m->nlayers && l < 4; l++) total += m->nframes[l];
        for (uint32_t k = 0; k < o->tex.n; k++)
            if (o->tex.e[k].mat == mi) return m->first + tex_frame(&o->tex.e[k], m->nframes[0], total, now);
    }
    return material_frame(m, t);
}

/* The packs of one object for one pass: 0 = opaque (pass 0 of skin_pipeline), 1 = blended, 2 and 3 = the two halves
 * of the fade pass (the opaque and alpha-tested packs of an object with an alpha below 1), 4, 5 and 6 = the blended
 * packs of render mode 1, 4 and 5 alone (the renderer's lists).
 * Fade pass, as the original drew Level_03's stars (alpha 0.5, render mode 3: each one twice, the shot's skinned
 * draws, and the pipelines of the instance pass 0x425c00 that only these give, RENDER_STATES.md §4): for mode 3 first
 * the depth and alpha only (SKIN_BLEND_ALPHAONLY), then the colour blended with depth write (SKIN_BLEND_ZWRITE_A), so
 * the object shows as one layer; mode 1 (the distance cut) once, SKIN_BLEND_ZWRITE (slot 7 of the renderer, 0x423960:
 * SRCALPHA / INVSRCALPHA over the sorted list 1; logged on MG_05 and MG_06 only). A SkinnedCartoon object keeps the
 * blend off (CARTOON_A: no blended cartoon draw was ever logged), so only its destination alpha fades.
 * Returns 1 when something was drawn */
static int draw_obj(RhiDevice *dev, World *w, const Obj *o, SkinBlock *cb, int pass, int32_t *bound, double t,
                    float now, FILE *dump)
{
    static const uint32_t offs[HSM_NSTREAM] = { 0 };
    uint32_t mi = (uint32_t)o->model, ii = (uint32_t)o->inst;
    const HsmObject *ho = &w->hsm.obj[mi];
    const InsModel *md = &w->ins.model[mi];
    int fmode, cartoon = (o->look & 0x20) != 0;
    float alpha = obj_alpha(w, o, &fmode);
    if (!w->mesh[mi].ib) return 0;
    /* a cloud's slot 3 (0x487f00) passes its argument to 0x434950 less bit 4: its model's blocks (0x443320) are never
     * made, only its puffs (clouds_render) */
    if (is_cloud(o->type)) return 0;
    /* type 220's slot 3 (0x488e80, but on the Garden) does the same: only its quad (sways_render) */
    if (is_sway(w, o->type)) return 0;
    /* the pickups' slot 3 is the stub 0x402ff0: the render loop's call (4) makes no blocks, so their model (one for all
     * of them, a seed: Level_01's model 46, material 97) is never drawn; only their quads are (pick_fx_tick) */
    if (slot3_stub(o->type)) return 0;
    /* the base slot 3 makes no blocks for an object faded past 0.98 (0x434c67, [0x4bc2e8]; it still poses it): the
     * cards and the loss's cones once their placer stops (+0x78 = 10, dial_place), what scripts fade to 1 */
    if (obj_clear(w, o) > 0.98f) return 0;
    /* a cartoon object at alpha 0 (an NPC in the butterfly mode, its fade snapped to 1: the only one) shows nothing in
     * the original (step 167's shot of Level_07 at 10.5 s), where CARTOON_A would draw it whole */
    if (cartoon && !(alpha > 0)) return 0;
    const int blend = pass == 1 || pass >= 4;
    if ((pass >= 2) != (fmode != 0) && !blend) return 0;   /* opaque packs: pass 0, or 2 and 3 when faded */
    if (pass == 2 && (fmode == 1 || cartoon)) return 0;      /* one draw: the second half only */
    int any = 0;
    for (uint32_t k = 0; k < ho->npack && !any; k++) any = pack_pipeline(w, ho->pack[k].material, pass) >= 0;
    if (!any) return 0;
    if (*bound != (int32_t)mi) {
        rhi_set_vertex_buffers(dev, HSM_NSTREAM, w->mesh[mi].vb, hsm_stride, offs);
        rhi_set_index_buffer(dev, w->mesh[mi].ib, 0);
        *bound = (int32_t)mi;
    }
    int a;
    float f;
    draw_pose(w, o, now, &a, &f);   /* same now: the clock gives the same anim and frame */
    int mode = obj_look(w, o, cb, alpha);
    if (dump && !blend && pass != 2) {   /* c5, c6, c8, c12, c13 as uploaded, for tools/skincmp.py --view */
        fprintf(dump, "look %u %u %d %x", mi, ii, mode, o->look);
        const float *r[5] = { cb->ambient, cb->modulate, cb->light_pos[0], cb->inv_radius, cb->light_color[0] };
        for (int q = 0; q < 5; q++) fprintf(dump, " %.7g %.7g %.7g %.7g", r[q][0], r[q][1], r[q][2], r[q][3]);
        fputc('\n', dump);
    }
    float rgb[3] = { cb->modulate[0], cb->modulate[1], cb->modulate[2] };
    for (uint32_t k = 0; k < ho->npack; k++) {
        const HsmPack *p = &ho->pack[k];
        int pipe = pack_pipeline(w, p->material, pass);
        if (pipe < 0 || !p->ntri || !(p->field4 & o->mask)) continue;   /* 0x44283f: +0x150 against the pack's field4 */
        if (pass == 2 || pass == 3) {
            /* a cut-out keeps its alpha test while it fades: 0x423780 sets it by the bound material's mode alone, so
             * its clear texels write no depth, and below an alpha of 0x80 none of it is drawn */
            int at = pipe == RHI_PIPE_SKIN_AT;
            pipe = cartoon ? RHI_PIPE_CARTOON_A
                 : fmode == 1 ? (at ? RHI_PIPE_SKIN_BLEND_ZWRITE_AT : RHI_PIPE_SKIN_BLEND_ZWRITE)
                 : pass == 2 ? (at ? RHI_PIPE_SKIN_BLEND_ALPHAONLY_AT : RHI_PIPE_SKIN_BLEND_ALPHAONLY)
                             : (at ? RHI_PIPE_SKIN_BLEND_ZWRITE_A_AT : RHI_PIPE_SKIN_BLEND_ZWRITE_A);
        }
        /* mode 5 keeps the material's states and changes the program and stage 1: no blended or
         * alpha-tested SkinnedCartoon draw was ever logged (RENDER_STATES.md §4) */
        else if (mode == 5 && (pipe == RHI_PIPE_SKIN || pipe == RHI_PIPE_SKIN_AT)) pipe = RHI_PIPE_CARTOON;
        float s = pipe == RHI_PIPE_SKIN_ADD ? alpha : 1;   /* render mode 5: c6.rgb x the alpha */
        for (int c = 0; c < 3; c++) cb->modulate[c] = rgb[c] * s;
        for (uint32_t b = 0; b < p->npal && b < 16; b++)
            ins_skin(md, w->pose, p->pal[b], (float (*)[4])cb->bone[3 * b]);
        if (dump && pass != 2) {   /* --skin-dump: what tools/skincmp.py --view recomputes */
            if (a >= 1000 && k == 0) fprintf(dump, "ani %u %u %s\n", mi, ii, ani_name(w, w->astate[mi][ii].ani));
            fprintf(dump, "skin %u %u %u %d %.6f", mi, ii, k, a, f);
            for (uint32_t b = 0; b < p->npal && b < 16; b++)
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 4; c++) fprintf(dump, " %.7g", cb->bone[3 * b + r][c]);
            fputc('\n', dump);
        }
        rhi_set_constants(dev, 0, cb, sizeof *cb);
        rhi_set_pipeline(dev, (RhiPipeline)pipe);
        rhi_set_texture(dev, 0, w->tex[obj_frame(w, o, p->material, t, now)]);
        rhi_set_texture(dev, 1, pipe == RHI_PIPE_CARTOON || pipe == RHI_PIPE_CARTOON_A ? w->ramp : NULL);
        rhi_draw_indexed(dev, RHI_TRIANGLES, 3 * p->first_tri, 3 * p->ntri, 0);
    }
    return 1;
}

/* the view depth of a listed object's sphere centre (+0xb0), for the far-to-near order of 0x4261b0 */
static const World *g_sort_world;
static const float *g_sort_eye;
static int by_depth(const void *x, const void *y)
{
    const Obj *a = &g_sort_world->obj[*(const int32_t *)x], *b = &g_sort_world->obj[*(const int32_t *)y];
    float da = 0, db = 0;
    for (int r = 0; r < 3; r++) {
        float ea = a->center[r] - g_sort_eye[r], eb = b->center[r] - g_sort_eye[r];
        da += ea * ea, db += eb * eb;
    }
    return da < db ? 1 : da > db ? -1 : *(const int32_t *)x - *(const int32_t *)y;
}

/* ---- the 2D of the frame (src/text.c): the voice lines' clouds (0x49b430 from 0x4718b0) and the text box (0x4724f0),
 * in the order 0x44cac0 queues them, drawn after the 3D as the flush 0x423d00 draws them: SPRITE (flag 0x107 >> 8 = 1,
 * SRCALPHA / INVSRCALPHA). dump: the quads as the shim's "q2d" lines (src/shim/shot.c, tools/textcmp.py) ---- */
static RhiTexture *text_texture(RhiDevice *dev, World *w, int tex)
{
    if (tex >= TEXT_TEX_WHITE) {   /* the engine's white 32 x 32 */
        if (!w->wtex) {
            const TextImage *im = &text_white_bank()->img[0];
            const void *lv = im->px;
            w->wtex = rhi_texture_create(dev, im->w, im->h, 1, &lv);
        }
        return w->wtex;
    }
    if (tex >= TEXT_TEX_LEVEL) {   /* the level's bank */
        uint32_t k = (uint32_t)(tex - TEXT_TEX_LEVEL);
        if (k >= w->lbank.nimg || !w->lbank.img[k].px) return NULL;
        if (!w->ltex && !(w->ltex = calloc(w->lbank.nimg, sizeof *w->ltex))) return NULL;
        if (w->ltex[k]) return w->ltex[k];
        const TextImage *im = &w->lbank.img[k];
        uint32_t *px = text_image_pixels(im);
        if (!px) return NULL;
        w->ltex[k] = texpack_texture(dev, px, im->w, im->h, 1);
        free(px);
        return w->ltex[k];
    }
    uint32_t i = tex >= TEXT_TEX_FONT ? w->bank.nimg + (uint32_t)(tex - TEXT_TEX_FONT) : (uint32_t)tex;
    if (i >= w->bank.nimg + w->bank.npages) return NULL;
    if (!w->ttex && !(w->ttex = calloc(w->bank.nimg + w->bank.npages, sizeof *w->ttex))) return NULL;
    if (w->ttex[i]) return w->ttex[i];
    if (i < w->bank.nimg) {   /* the file's rows in the file's order (0x4323b0), A forced to 255 without alpha */
        const TextImage *im = &w->bank.img[i];
        if (!im->px) return NULL;
        uint32_t *px = text_image_pixels(im);
        if (!px) return NULL;
        w->ttex[i] = texpack_texture(dev, px, im->w, im->h, 1);
        free(px);
    } else {
        uint32_t pg = i - w->bank.nimg, n = w->bank.page;
        w->ttex[i] = texpack_texture(dev, w->bank.pages + (size_t)pg * n * n, (int)n, (int)n, 0);
    }
    return w->ttex[i];
}

static void draw_2d(RhiDevice *dev, World *w, const wchar_t *dump)
{
    Boot *boot = w->boot;
    if (!w->have_text) {   /* no bank, nothing drawn: a pending request still counts down (App::Frame 0x4022ff) */
        if (w->req.pending) w->req.t -= w->frame_dt;
        return;
    }
    text_begin(&w->q2d);
    int fw, fh;
    float fk = fx_screen(w, &fw, &fh);
    /* 0x402d10: the HUD 0x458da0 first, then 0x44cac0; not while App+0 is 0 (a paused game); in the menus only
     * App::StateMachine's 0x458da0(.., 2), on page 0 (0x408069) */
    for (int i = 0; i < w->nscreen; i++) menu_draw_screen(&w->q2d, w->screen[i]);   /* queued by the VM's
                                                                                          * last tick, which the next
                                                                                          * one's clears */
    if (!w->paused)   /* tool 3's 2D sprites (0x457c10 from its use, in the objects' walk) */
        for (int i = 0; i < w->whud.ns; i++) {
            const WhSprite *s = &w->whud.s[i];
            hud_sprite(&w->q2d, &w->bank, s->x, s->y, s->sprite, s->sx, s->sy, s->c, s->flag);
        }
    for (uint32_t i = 0; !w->paused && w->obj && i < w->ins.nslots; i++) {   /* MG_02's counts (0x45f650), from the walk */
        const TownGame *g = w->obj[i].tgame;
        if (!g || !g->hud.on) continue;
        const int32_t n[2] = { g->hud.left, g->hud.lives };
        hud_town_draw(&w->q2d, &w->font, &w->bank, g->hud.alpha, n, g->hud.size, g->hud.col);
    }
    if (!w->paused && w->dtank.slot >= 0 && w->dtank.hud.on)   /* MG_04's count (0x46ba40), from the walk */
        hud_tank_draw(&w->q2d, &w->font, &w->bank, w->dtank.hud.alpha, w->dtank.hud.left, w->dtank.hud.size,
                      w->dtank.hud.col);
    if (!w->paused && w->price.on)   /* a stand's price (0x459750), queued by the last walk */
        hud_price_draw(&w->q2d, &w->font, &w->bank, w->price.price, w->price.pulse);
    if (!w->paused && w->ride.on && w->ride.drawn) {   /* her frame's bar (0x47f9b0), then the forks' (0x45de60) */
        HudIn hi = hud_in(w);
        hud_ride_draw(&w->q2d, &w->font, &w->bank, &hi);
    }
    if (!w->paused)
        for (int k = 0; k < w->forks.n; k++) {
            const Fork *f = &w->forks.f[k];
            if (f->overlay || f->fade >= 0)
                hud_fork_draw(&w->q2d, &w->font, &w->bank, w->lbank.data ? &w->lbank : NULL, f->overlay_y, f->blink,
                              f->right, f->img, f->overlay, f->fade);
        }
    if (w->part && !w->paused)   /* type 321's blots (0x48f8e0, the pool's frame before the splashes'): list 7 */
        for (int i = 3; i + 6 <= w->part->blot.nv; i += 6) {
            TextVtx v[6];
            memcpy(v, &w->part->blot.v[i], sizeof v);
            for (int k = 0; k < 6; k++) v[k].x *= fk, v[k].y *= fk;
            text_quad_raw(&w->q2d, &w->bank, 86, v, 0x107);   /* + 0x68d0 */
        }
    if (w->part && !w->paused)   /* the splashes on the screen (0x495e00, the pool's frame before its walk): list 7 */
        for (int i = 3; i + 6 <= w->part->scr.nv; i += 6) {
            TextVtx v[6];
            _Static_assert(sizeof(TextVtx) == sizeof(PartSVert), "FVF 0x144");
            memcpy(v, &w->part->scr.v[i], sizeof v);
            for (int k = 0; k < 6; k++) v[k].x *= fk, v[k].y *= fk;
            text_quad_raw(&w->q2d, &w->bank, 86, v, 0x107);   /* + 0x68d0 */
        }
    for (int i = 0; w->part && !w->paused && i < w->part->nspr; i++) {   /* 0x457c10 from the walk: the wipe's foam,
                                                                         * bubbles and glints */
        const PartSpr *q = &w->part->spr[i];
        text_anchor_point(&w->q2d, q->x, q->y);   /* along the blots, over the whole screen */
        hud_sprite(&w->q2d, &w->bank, q->x, q->y, q->sprite, q->sx, q->sy, q->c, q->flag);
    }
    for (int i = 0; w->part && !w->paused && i < w->part->nt; i++) {   /* the shoe's strips (0x49b240, the pool's walk) */
        const PartTimer *t = &w->part->tl[i];
        if (t->fn != PART_T_SHOE || !t->pw_on) continue;
        const uint32_t cc[4] = { t->pw_col, t->pw_col, t->pw_col, t->pw_col };
        text_anchor(&w->q2d, -1, 0);   /* from the left edge, 1524 long */
        if (1524 * w->q2d.sh < 480 * w->q2d.sw) text_anchor_fill(&w->q2d);
        text_quad_int(&w->q2d, &w->bank, 113, 0, t->pw_n, 1524, 254, t->pw_u, 0, 381, 127, cc, 0x207);
    }
    if (w->swarm.icon && w->have_vp && !w->paused) {   /* 0x45da10 from Game::Frame, before the HUD's quads */
        const float *c = w->swarm.icon_at;
        const Mat4 *vp = &w->frame_vp;
        float x = c[0] * vp->m[0][0] + c[1] * vp->m[1][0] + c[2] * vp->m[2][0] + vp->m[3][0];
        float y = c[0] * vp->m[0][1] + c[1] * vp->m[1][1] + c[2] * vp->m[2][1] + vp->m[3][1];
        float z = c[0] * vp->m[0][3] + c[1] * vp->m[1][3] + c[2] * vp->m[2][3] + vp->m[3][3];
        if (z > 0) text_anchor_point(&w->q2d, (x / z + 1) * 320, (1 - y / z) * 240);
        if (z > 0)   /* 0x413790's projection to 640 x 480, here through the frame's own; 0x45da70: sprite 0x50 at 0.7 */
            hud_sprite(&w->q2d, &w->bank, (x / z + 1) * 320, (1 - y / z) * 240, 0x50, 0.7f, 0.7f, 0xfe808080u, 0x107);
    }
    text_anchor(&w->q2d, 0, 0);
    if (hud_runs(w)) {
        HudIn hi = hud_in(w);
        hud_draw(&w->hud, &w->q2d, &w->font, &w->bank, &hi);
    }
    if (w->voice.placed) {
        text_cloud_box(&w->q2d, &w->bank, w->voice.box_y);
        int k = w->voice.portrait;   /* 0x49b430 at 0x49b53d: 0..5 -> the table 0x4cde50's -1, 0, 2, 3, 4, 1 (sprites 21,
                                      * 22, 24, 25, 26, 23) at (35, y + 15 rounded), scale 1 */
        if (k >= 0 && k < 6) {
            static const int8_t spr[6] = { 21, 22, 24, 25, 26, 23 };
            float py = w->voice.box_y + 15.0f;   /* 0x4bbdf0 */
            hud_sprite_at(&w->q2d, &w->bank, 35, (int)lrintf(py), spr[k], 1, 1, 0xff808080u, 0x107);
        }
    }
    textbox_draw(&w->box, &w->font, &w->q2d);
    if (w->sb_prompt && !w->paused)   /* 0x457a40 -> 0x45da70 after 0x44cac0: up, blinking */
        hud_sprite(&w->q2d, &w->bank, 320.0f, 240.0f, 0x50, 2.5f * 0.699999988f, 2.5f * 0.699999988f, 0xfe808080u, 0x107);
    if (w->in_game && !w->paused) menu_draw_fades(&w->menu, &w->q2d, w->frame_dt);   /* App::Frame 0x402256 */
    if (w->have_menu || w->paused) {   /* App::StateMachine 0x408000: the backdrop 0x4080d8, the page's update 0x44dc80 */
        menu_draw_fades(&w->menu, &w->q2d, 0);
        if (menu_backdrop(&w->menu)) menu_draw_backdrop(&w->q2d, &w->bank);
        int page = w->menu.cur;
        w->menu.hud = &w->hud;
        int32_t act = menu_frame(&w->menu, &w->q2d, &w->font, &w->bank, &w->lbank, w->frame_dt, w->menu_keys);
        /* 0x408151: the switch on the page runs every frame (pages 0xc, 0xd and 0xf read or write game.sav there),
         * but not while a level change is pending (App+0x150) */
        MenuReq r = { MENU_REQ_NONE, 0, 0, 0, 0 };
        if (!w->req.pending && page >= 0) r = menu_action(&w->menu, act);
        if (!w->req.pending && page >= 0 && (act || r.kind != MENU_REQ_NONE || w->menu.cur != page)) {
            if (r.kind == MENU_REQ_PAGE) {   /* not ported: LvlMenu's page 2, or the game */
                say(L"menu page 0x%02x: page 0x%02x is not ported", page, r.page);
                if (!w->in_game) menu_goto(&w->menu, 2), say(L": page 2 instead");
                else r.kind = MENU_REQ_RESUME;
                say(L"\n");
            }
            say(L"menu page 0x%02x: action %d (cursor %d)", page, act, w->menu.page[page].cursor);
            if (w->menu.cur != page) say(L" -> page 0x%02x", w->menu.cur);
            if (r.kind == MENU_REQ_LEVEL) {
                /* the page stays up (App+0 is still 0) until App::Frame changes level */
                request_level(w, r.fade, r.level, r.mode, r.page);
                say(L" -> RequestLevel(%g, %d, %d, %d): %ls", r.fade, r.level, r.mode, r.page,
                    k_level_name[r.level < 0 || r.level > 17 ? 15 : r.level]);
            } else if (w->in_game) {   /* from the pause page (0x408dc4) and the pages it opens */
                if (r.kind == MENU_REQ_GAME) {   /* page 0x20 (0x408172): App+0x17c = 5 */
                    w->char_wait = 5;
                    say(L" -> the game starts (0x401d60(1)), character %d", menu_character(&w->menu));
                } else if (r.kind == MENU_REQ_RESUME) say(L" -> back to the game (0x401d60(1))");
                else if (w->menu.cur >= 0 && !menu_ported(w->menu.cur))
                    say(L": page 0x%02x is not ported, back to the game", w->menu.cur);
                if (r.kind != MENU_REQ_NONE || (w->menu.cur >= 0 && !menu_ported(w->menu.cur))) {
                    menu_clear(&w->menu);   /* 0x401d60(1): App+0 = 1, the manager's +0xb0 = 0 */
                    w->paused = 0;
                }
            } else if (r.kind == MENU_REQ_RESUME)
                say(L" -> back to the game (0x401d60(1)): not followed on LvlMenu");
            else if (r.kind == MENU_REQ_QUIT) {   /* as RequestLevel, with App+0x151 set: after the fade the run ends */
                request_level(w, r.fade, -1, 0, 0);
                say(L" -> the game quits (0x407dd0(%g))", r.fade);
            }
            else if (r.kind == MENU_REQ_VIDEO && boot) {   /* 0x408641: App+0xf0 = 0, +0xf4, +0xf8 = 0, 0x401d60(2),
                                                            * the music stopped (0x42d420(0)), one sound frame */
                boot->on = 1, boot->sub = 0, boot->idx = r.level;
                snd_music_stop(0);
                snd_frame(w->frame_dt);
                say(L" -> the trailer, Videos\\%d.avi (0x401d60(2))", r.level);
            }
            say(L"\n");
        }
    }
    /* App::Frame 0x4022f7: a pending request's time goes down by the frame's dt; from 0.08 s its black screen
     * (0x401ec0 -> 0x401ee0(0)) is drawn over everything */
    if (w->req.pending) {
        w->req.t -= w->frame_dt;
        if (w->req.t <= 0.08f && w->have_text) menu_draw_screen(&w->q2d, 0);
    }
    FILE *f = dump ? _wfopen(dump, L"w") : NULL;
    int pipe = -1;
    for (int i = 0; i < w->q2d.n; i++) {
        const TextQuad *q = &w->q2d.q[i];
        if (pipe != q->add) rhi_set_pipeline(dev, q->add ? RHI_PIPE_SPRITE_ADD : RHI_PIPE_SPRITE), pipe = q->add;
        rhi_set_texture(dev, 0, text_texture(dev, w, q->tex));
        rhi_draw_immediate(dev, RHI_TRIANGLES, q->v, 6, sizeof q->v[0]);
        if (!f) continue;
        const TextImage *ti = q->tex >= TEXT_TEX_WHITE ? &text_white_bank()->img[0]
                              : q->tex >= TEXT_TEX_LEVEL ? &w->lbank.img[q->tex - TEXT_TEX_LEVEL]
                              : q->tex < TEXT_TEX_FONT ? &w->bank.img[q->tex] : NULL;
        int tw = ti ? ti->w : (int)w->bank.page, th = ti ? ti->h : (int)w->bank.page;
        fprintf(f, "q2d %d prim 4 n 2 tex %d %dx%d blend 1 %s", i, q->tex, tw, th, q->add ? "2/2" : "5/6");
        for (int k = 0; k < 6; k++)
            fprintf(f, "  (%.3f %.3f %.3f %.3f #%08lx %.5f %.5f)", q->v[k].x, q->v[k].y, q->v[k].z, q->v[k].rhw,
                    (unsigned long)q->v[k].c, q->v[k].u, q->v[k].v);
        fputc('\n', f);
    }
    if (f) fclose(f);
}

/* The objects' packs in the four places of the frame where the original draws them (RENDER_STATES.md §2.1). The
 * blocks of 0x443320 go into the renderer's lists by render mode (R+0x464 + mode x 4) with the key [0x50d3e8] =
 * the object's id + 0x80000000, or + 0x40000000 when its +0x128 has bit 1 (the player, the cutscenes' characters of
 * 1191, a friend taken with 332). which:
 *   0: the opaque and alpha-tested packs (list 0) of the objects without bit 1: the renderer's slot 1 (0x424180, key
 *      0x80000000), called by 0x40adf0's first pass right after the sky, before the world. So the world hides them by
 *      its depth, the shadows fall on them, and the blended world, drawn twice, goes over them (MG_02's far house)
 *   1: those of the objects with bit 1: slot 3 (0x424230, key 0x40000000), after the shadows
 *   2: queued only, for draw_lists: the faded objects (list 3), the blended and the additive packs (lists 4 and 5),
 *      drawn by 0x425bd0 (lists 3..6) with the particles after the second blended world
 *   4: list 1, after those (slot 7 0x423960 at 0x40b50d): the objects of the distance cut and the blended packs that
 *      write depth, unsorted, the last made first
 *   3: the objects whose listener +0x9c is the list 0x4d62ec (the dialogue cards of 372, the fade's objects of 455,
 *      type 321's of 426): 0x443014 links all their blocks there, not into the renderer's lists, and 0x40adf0 draws
 *      that list at its end through slot 1, after clearing the depth (0x40b53f): over the whole 3D, before the 2D
 * which 0 also runs the clocks and the culls of the frame */
static void draw_models(RhiDevice *dev, World *w, const Mat4 *vp, float xs, float ys, const float eye[3], double t,
                        float now, FILE *dump, int which)
{
    static SkinBlock cb;
    memcpy(cb.vp, vp->m, sizeof cb.vp);
    cb.cam[0] = eye[0], cb.cam[1] = eye[1], cb.cam[2] = eye[2], cb.cam[3] = 1;
    uint32_t nm = w->ins.nmodel < w->hsm.nobj ? w->ins.nmodel : w->hsm.nobj;
    if (!w->astate || !w->pose || !w->obj) return;
    /* the clocks once a frame, whatever is drawn; not over a tick's list, whose walk ran them */
    for (uint32_t mi = 0; mi < nm && which == 0 && !w->hold; mi++)
        for (uint32_t ii = 0; ii < w->ins.model[mi].ninst; ii++) {
            int a;
            float f;
            anim_clock(&w->astate[mi][ii], &w->ins.model[mi], now, w->fdt, &a, &f);
        }
    /* Her body is not drawn through the list: Game::Frame's 0x402d90 (0x403106) calls slot 3 with 4 for each player's
     * bodies (0x452ee0) whatever the list holds, and the render loop 0x402df0 skips the listed objects whose slot 8
     * has kind 1. Her bit 0x20 skips the clock's relink; her update re-cells her once a frame (0x4537c0, her_recell),
     * and the list holds her only while that sector is in view. The base slot 3 0x434950 draws nothing
     * for a detached object (+0x1c = -1, 0x434960) */
    int32_t me = -1;
    if (w->player_slot >= 0 && (uint32_t)w->player_slot < w->ins.nslots) {
        const Obj *p = &w->obj[w->player_slot];
        if (p->stamp != w->stamp && p->sector >= 0) me = w->player_slot;   /* not listed this frame */
    }
    /* and message 1190's objects: Game::Frame's 0x459b60 (0x4032d7) runs slot 3 (1), then (4), on each whatever the
     * list holds, unless App+0x190 bit 0x40 (the wand's hide, below); slot 3 draws nothing once one is detached */
    int32_t extra[33];
    uint32_t nextra = 0;
    if (me >= 0) extra[nextra++] = me;
    for (int k = 0; k < w->nalways; k++) {
        const Obj *a = &w->obj[w->always[k]];
        if (a->stamp != w->stamp && a->sector >= 0 && w->always[k] != me) extra[nextra++] = w->always[k];
    }
    const uint32_t ndraw = w->nlisted + nextra;
#define DRAW_AT(i) ((i) < w->nlisted ? w->listed[i] : extra[(i) - w->nlisted])
    if (which == 0 && w->hold && draw_keep(w, ndraw)) return;
    for (uint32_t i = 0; i < ndraw && which == 0; i++) {
        const int32_t s = DRAW_AT(i);
        Obj *o = &w->obj[s];
        if (w->hold)
            w->dkeep[w->ndkeep++] = (DrawKeep){ s, o->drawn, o->sph, o->radius, o->fade,
                                                { o->center[0], o->center[1], o->center[2] } };
        /* one the walk took out of its sector after the tick's list draws nothing (slot 3, 0x434960) */
        o->drawn = (uint32_t)o->model < nm && (!w->hold || o->sector >= 0) && obj_cull(w, o, vp, xs, ys, eye, now);
        if (s == w->player_slot && o->type == 1)   /* 0x402d90: her bodies (0x452ee0), none in MG_04's tank */
            o->drawn = (uint32_t)o->model < nm && o->sector >= 0 && dtank_free(&w->dtank);
        for (int k = 0; k < w->nalways; k++)   /* 0x459b60: whatever the cull */
            if (w->always[k] == s) o->drawn = (uint32_t)o->model < nm && o->sector >= 0;
        if (o->drawn && w->wand_hide && !wand_shown(w, s)) o->drawn = 0;
    }
    int32_t bound = -1;
    if (which < 2) {
        for (uint32_t i = 0; i < ndraw; i++) {
            const Obj *o = &w->obj[DRAW_AT(i)];
            if (o->drawn && !o->late && (int)(o->look & 1) == which) draw_obj(dev, w, o, &cb, 0, &bound, t, now, dump);
        }
        return;
    }
    if (which == 2) {
        if (g_blocks.cap < 4 * ndraw) {
            ObjBlock *q = realloc(g_blocks.q, 4 * ndraw * sizeof *q);
            if (!q) return;
            g_blocks.q = q, g_blocks.cap = 4 * ndraw;
        }
        g_blocks.cb = cb, g_blocks.t = t, g_blocks.now = now, g_blocks.dump = dump;
        for (uint32_t i = 0; i < ndraw; i++) {
            const int32_t s = DRAW_AT(i);
            const Obj *o = &w->obj[s];
            if (!o->drawn || o->late) continue;
            int fmode, has[7] = { 0 };
            obj_alpha(w, o, &fmode);
            const HsmObject *ho = &w->hsm.obj[o->model];
            for (uint32_t k = 0; k < ho->npack; k++)
                for (int ps = 4; ps < 7; ps++) has[ps] |= pack_pipeline(w, ho->pack[k].material, ps) >= 0;
            if (fmode == 3) g_blocks.q[g_blocks.n++] = (ObjBlock){ s, 3 };
            if (fmode == 1 || has[4]) g_blocks.q[g_blocks.n++] = (ObjBlock){ s, 1 };
            if (has[5]) g_blocks.q[g_blocks.n++] = (ObjBlock){ s, 4 };
            if (has[6]) g_blocks.q[g_blocks.n++] = (ObjBlock){ s, 5 };
        }
        return;
    }
    if (which == 4) {
        for (uint32_t i = g_blocks.n; i-- > 0;) {
            if (g_blocks.q[i].list != 1) continue;
            const Obj *o = &w->obj[g_blocks.q[i].slot];
            int fmode;
            obj_alpha(w, o, &fmode);
            if (fmode == 1) draw_obj(dev, w, o, &cb, 3, &bound, t, now, dump);
            draw_obj(dev, w, o, &cb, 4, &bound, t, now, dump);
        }
        return;
    }
    /* which == 3 */
    int32_t *faded = malloc((ndraw ? ndraw : 1) * sizeof *faded);
    uint32_t nfaded = 0;
    for (uint32_t i = 0; i < ndraw && faded; i++) {
        int fmode;
        const Obj *o = &w->obj[DRAW_AT(i)];
        if (o->drawn && o->late && (obj_alpha(w, o, &fmode), fmode)) faded[nfaded++] = DRAW_AT(i);
    }
    for (uint32_t i = 0; i < ndraw; i++) {   /* the late list: opaque packs first, as the other objects' */
        const Obj *o = &w->obj[DRAW_AT(i)];
        if (o->drawn && o->late) draw_obj(dev, w, o, &cb, 0, &bound, t, now, dump);
    }
    if (nfaded) {
        g_sort_world = w, g_sort_eye = eye;
        qsort(faded, nfaded, sizeof *faded, by_depth);
        for (uint32_t i = 0; i < nfaded; i++)
            for (int pass = 2; pass < 4; pass++) draw_obj(dev, w, &w->obj[faded[i]], &cb, pass, &bound, t, now, dump);
    }
    free(faded);
    for (uint32_t i = 0; i < ndraw; i++) {
        const Obj *o = &w->obj[DRAW_AT(i)];
        if (o->drawn && o->late) draw_obj(dev, w, o, &cb, 1, &bound, t, now, dump);
    }
#undef DRAW_AT
}

/* ---- window ---- */
typedef struct {
    RhiDevice *dev;
    int keys[256];
    uint8_t dik[256];   /* the same keys by DirectInput code: the scan code, | 0x80 when extended (what the
                         * keyboard device's GetDeviceState gives the original, 0x4847e0) */
    uint8_t hit[256];   /* the keys that went down since the game's last tick */
    int look;           /* right button held */
    POINT last;
    float dyaw, dpitch;
    int quit, borderless, shot_key, esc_hit, focused;
    int exclusive;      /* --fullscreen: F11 / Alt+Enter toggle the exclusive full screen, not the borderless window */
    int released;       /* keys let go since the last frame (the input object's +0x204, 0x484310), not Esc/F11/F12 */
    WINDOWPLACEMENT place;
    int capture;        /* the controls page waits for a key: the next one goes to cap_code (-1 none), not to the game */
    int cap_code, swallow;   /* swallow: 1 + the code of the key taken, until it is let go */
} Ui;

static Ui ui;

/* a key the player gave to an action (docs/INPUT.md 10) is no longer the viewer's own */
static int vk_bound(const InputBindings *b, UINT vk)
{
    uint32_t c = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    for (int a = 0; a < 18; a++)
        if (c && (b->key[a][0] == c || b->key[a][1] == c)) return 1;
    return 0;
}

static void toggle_borderless(HWND h)
{
    DWORD st = (DWORD)GetWindowLongW(h, GWL_STYLE);
    if (!ui.borderless) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof mi);
        mi.cbSize = sizeof mi;
        if (!GetWindowPlacement(h, &ui.place) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi))
            return;
        SetWindowLongW(h, GWL_STYLE, (LONG)(st & ~WS_OVERLAPPEDWINDOW));
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(h, GWL_STYLE, (LONG)(st | WS_OVERLAPPEDWINDOW));
        SetWindowPlacement(h, &ui.place);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                     SWP_FRAMECHANGED);
    }
    ui.borderless = !ui.borderless;
}

/* a key message while the controls page waits for one, or of the key it has just taken: 1 = not the game's */
static int capture_key(UINT msg, WPARAM wp, LPARAM lp)
{
    int code = (int)(((lp >> 16) & 0x7f) | ((lp >> 17) & 0x80));
    if (msg == WM_SYSKEYDOWN && wp == VK_F4) return 0;
    if (ui.swallow && ui.swallow == code + 1) {
        if (msg == WM_KEYUP || msg == WM_SYSKEYUP) ui.swallow = 0;
        return 1;
    }
    if (!ui.capture || (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN)) return 0;
    if (!(lp & (1 << 30)) && ui.cap_code < 0) ui.cap_code = code, ui.swallow = code + 1;   /* not one held before */
    return 1;
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYUP) && capture_key(msg, wp, lp))
        return 0;
    switch (msg) {
    case WM_CLOSE: ui.quit = 1; return 0;
    case WM_SIZE:
        if (ui.dev && wp != SIZE_MINIMIZED) rhi_resize(ui.dev, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (wp == VK_ESCAPE && !(lp & (1 << 30))) ui.esc_hit = 1;
        else if (wp == VK_F11 || (wp == VK_RETURN && (lp & (1 << 29)))) {
            if (!ui.exclusive) toggle_borderless(h);
            else if (ui.dev && rhi_set_fullscreen(ui.dev, !rhi_fullscreen(ui.dev)))
                say_err(L"%hs\n", rhi_error());
        }
        else if (wp == VK_F12) ui.shot_key = 1;
        if (wp < 256) ui.keys[wp] = 1;
        ui.dik[((lp >> 16) & 0x7f) | ((lp >> 17) & 0x80)] = 1;
        if (!(lp & (1 << 30))) ui.hit[((lp >> 16) & 0x7f) | ((lp >> 17) & 0x80)] = 1;   /* not a repeat */
        g_pad_last = 0;
        if (msg == WM_SYSKEYDOWN && wp != VK_F4) return 0;
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (wp < 256) ui.keys[wp] = 0;
        ui.dik[((lp >> 16) & 0x7f) | ((lp >> 17) & 0x80)] = 0;
        if (wp != VK_ESCAPE && wp != VK_F11 && wp != VK_F12) ui.released++;
        break;
    case WM_SETFOCUS: ui.focused = 1; break;
    case WM_KILLFOCUS: ui.focused = 0; ui.esc_hit = 0; memset(ui.keys, 0, sizeof ui.keys), memset(ui.dik, 0, sizeof ui.dik), memset(ui.hit, 0, sizeof ui.hit); ui.look = 0; ui.swallow = 0; ReleaseCapture(); break;
    case WM_RBUTTONDOWN:
        ui.look = 1;
        GetCursorPos(&ui.last);
        SetCapture(h);
        return 0;
    case WM_RBUTTONUP: ui.look = 0; ReleaseCapture(); return 0;
    case WM_MOUSEMOVE:
        if (ui.look) {
            POINT p;
            GetCursorPos(&p);
            ui.dyaw += (float)(p.x - ui.last.x) * 0.004f;
            ui.dpitch -= (float)(p.y - ui.last.y) * 0.004f;
            ui.last = p;
        }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ---- the settings pages (src/menu.c's 0x2c and 0x2d; docs/MENU.md 11): the graphics in GAME\graphics.ini, the keys,
 * the buttons and the volumes in GAME\general.cfg, as the original keeps them ---- */
static struct {
    MenuSettings s;
    uint8_t cfg[GENCFG_FILE_SIZE];
    const wchar_t *dir;
    wchar_t ini[MAX_PATH * 2];
    int keep;                  /* write the files: not for the checks (--shot, --anim-log) */
    uint32_t pad_was;          /* the buttons down at the last look, while a button is waited for */
    int smooth;                /* graphics.ini's Smooth: the draw between the ticks (docs/FRAME_RATE.md) */
    int renderer;              /* its Renderer, an RhiBackend; read at the start, on no page */
    int pad_hold;              /* the controller is not the game's until its buttons are all up */
} g_set;

static void settings_cells(void)
{
    for (int r = 0; r < CONTROLS_ROWS; r++)
        for (int k = 0; k < 2; k++) controls_text(g_set.cfg, k, r, g_set.s.cell[r][k], 24);
}

static int renderer_named(const wchar_t *s)   /* an RhiBackend, -1 none */
{
    static const wchar_t *const name[] = { L"auto", L"d3d11", L"vulkan", L"d3d9" };   /* RhiBackend's order */
    int i = 3;
    while (i >= 0 && _wcsicmp(s, name[i])) i--;
    return i;
}

/* the files read; the graphics only where the command line says nothing (the pointers not NULL) */
static void settings_load(const wchar_t *dir, int keep, int *rw, int *rh, int *msaa, int *vsync, int *full)
{
    _Static_assert(CONTROLS_ROWS == MENU_SET_ROWS && CONTROLS_DIRS == MENU_SET_DIRS, "the controls page's rows");
    _Static_assert(GT_PAUSE - GT_UP + 1 == CONTROLS_ROWS, "the actions' names");
    memset(&g_set, 0, sizeof g_set);
    g_set.dir = dir, g_set.keep = keep;
    g_set.smooth = 1;
    if (gencfg_read(dir, g_set.cfg)) gencfg_defaults(g_set.cfg);
    settings_cells();
    wchar_t rel[MAX_PATH * 2];
    _snwprintf(rel, MAX_PATH * 2 - 1, L"%ls\\graphics.ini", dir);
    rel[MAX_PATH * 2 - 1] = 0;
    if (!GetFullPathNameW(rel, MAX_PATH * 2, g_set.ini, NULL)) g_set.ini[0] = 0;   /* the ini calls need a full path */
    if (!keep || !g_set.ini[0]) return;
    int w = (int)GetPrivateProfileIntW(L"Graphics", L"Width", 0, g_set.ini);
    int h = (int)GetPrivateProfileIntW(L"Graphics", L"Height", 0, g_set.ini);
    int n = (int)GetPrivateProfileIntW(L"Graphics", L"Antialiasing", 1, g_set.ini);
    if (rw && w >= 64 && h >= 64 && w <= 8192 && h <= 8192) *rw = w, *rh = h;
    if (msaa && (n == 1 || n == 2 || n == 4 || n == 8)) *msaa = n;
    if (vsync) *vsync = GetPrivateProfileIntW(L"Graphics", L"VSync", 1, g_set.ini) != 0;
    if (full) *full = GetPrivateProfileIntW(L"Graphics", L"FullScreen", 0, g_set.ini) != 0;
    g_set.smooth = GetPrivateProfileIntW(L"Graphics", L"Smooth", 1, g_set.ini) != 0;
    wchar_t r[16];
    GetPrivateProfileStringW(L"Graphics", L"Renderer", L"auto", r, 16, g_set.ini);
    if ((g_set.renderer = renderer_named(r)) < 0) {
        say_err(L"%ls: Renderer=%ls: use auto, d3d11, vulkan or d3d9\n", g_set.ini, r);
        g_set.renderer = RHI_BACKEND_AUTO;
    }
}

static int res_place(MenuSettings *s, int w, int h)   /* the size's place in the list, by width then height */
{
    int i = 0, cap = (int)(sizeof s->res / sizeof s->res[0]);
    while (i < s->nres && (s->res[i].w < w || (s->res[i].w == w && s->res[i].h < h))) i++;
    if (i < s->nres && s->res[i].w == w && s->res[i].h == h) return i;
    if (s->nres == cap) return -1;
    memmove(&s->res[i + 1], &s->res[i], sizeof s->res[0] * (size_t)(s->nres - i));
    s->res[i].w = w, s->res[i].h = h;
    s->nres++;
    return i;
}

static const wchar_t *const k_layout[3] = { L"wide", L"4:3", L"stretch" };   /* TEXT_WIDE .. TEXT_STRETCH */

static int hud_size_step(int percent)   /* the step of MENU_HUD_PERCENT, -1 none */
{
    for (int i = 0; i < MENU_HUD_SIZES; i++)
        if (MENU_HUD_PERCENT(i) == percent) return i;
    return -1;
}

/* the HUD's layout and size: the command line's (-1: nothing said), else the file's, else wide and 100 % */
static void settings_hud(int layout, int hud)
{
    MenuSettings *s = &g_set.s;
    int file = g_set.keep && g_set.ini[0];
    if (layout < 0 && file) layout = (int)GetPrivateProfileIntW(L"Graphics", L"HudLayout", TEXT_WIDE, g_set.ini);
    if (hud < 0 && file) hud = hud_size_step((int)GetPrivateProfileIntW(L"Graphics", L"HudSize", 100, g_set.ini));
    s->layout = layout < TEXT_WIDE || layout > TEXT_STRETCH ? TEXT_WIDE : layout;
    s->hud = hud < 0 ? hud_size_step(100) : hud;
}

static void settings_list(TextList *l, int rw, int rh)
{
    l->sw = (float)rw, l->sh = (float)rh;
    l->layout = g_set.s.layout;
    l->hud = (float)MENU_HUD_PERCENT(g_set.s.hud) * 0.01f;
}

/* what the pages show at the start: the render size among the display's modes */
static void settings_start(HWND hwnd, int rw, int rh, int msaa, int vsync)
{
    MenuSettings *s = &g_set.s;
    MONITORINFOEXW mi;
    DEVMODEW dm;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    s->nres = 0;
    res_place(s, rw, rh);   /* first, so that a full list has it */
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&mi))
        for (DWORD i = 0; EnumDisplaySettingsW(mi.szDevice, i, &dm); i++)
            if (dm.dmPelsWidth >= 640 && dm.dmPelsHeight >= 480 && dm.dmPelsWidth <= 8192 && dm.dmPelsHeight <= 8192)
                res_place(s, (int)dm.dmPelsWidth, (int)dm.dmPelsHeight);
    s->cur_res = res_place(s, rw, rh);
    s->vsync = vsync;
    s->nmsaa = 4;
    for (s->msaa = 0; 2 << s->msaa <= msaa && s->msaa < 3;) s->msaa++;
}

static int is_full(void) { return ui.exclusive ? rhi_fullscreen(ui.dev) : ui.borderless; }

static void set_full(HWND h, int on)
{
    if (!on == !is_full()) return;
    if (!ui.exclusive) toggle_borderless(h);
    else if (rhi_set_fullscreen(ui.dev, on)) say_err(L"%hs\n", rhi_error());
}

/* a window (not full screen, not maximized) takes the render size, moved to stay on its screen */
static void window_size(HWND h, int rw, int rh)
{
    RECT r = { 0, 0, rw, rh }, at;
    MONITORINFO mi;
    if (ui.exclusive && rhi_fullscreen(ui.dev)) return;
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    int w = r.right - r.left, hh = r.bottom - r.top;
    if (ui.borderless) {   /* the window it goes back to */
        ui.place.rcNormalPosition.right = ui.place.rcNormalPosition.left + w;
        ui.place.rcNormalPosition.bottom = ui.place.rcNormalPosition.top + hh;
        return;
    }
    if (IsZoomed(h) || !GetWindowRect(h, &at)) return;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    int x = at.left, y = at.top;
    if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
        if (y + hh > mi.rcWork.bottom) y = mi.rcWork.bottom - hh;
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
    }
    SetWindowPos(h, NULL, x, y, w, hh, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void settings_save_ini(int rw, int rh, int msaa, int vsync)
{
    const struct { const wchar_t *k; int v; } e[7] = { { L"Width", rw }, { L"Height", rh }, { L"FullScreen", is_full() },
                                                       { L"VSync", vsync }, { L"Antialiasing", msaa },
                                                       { L"HudLayout", g_set.s.layout },
                                                       { L"HudSize", MENU_HUD_PERCENT(g_set.s.hud) } };
    int ok = g_set.ini[0] != 0;
    if (!g_set.keep) return;
    for (int i = 0; i < 7 && ok; i++) {
        wchar_t t[16];
        _snwprintf(t, 15, L"%d", e[i].v);
        t[15] = 0;
        ok = WritePrivateProfileStringW(L"Graphics", e[i].k, t, g_set.ini) != 0;
    }
    if (!ok) say_err(L"%ls: cannot write the graphics settings\n", g_set.ini);
}

static void settings_save_cfg(void)
{
    if (g_set.keep && gencfg_save(g_set.dir, g_set.cfg)) say_err(L"%ls\n", disc_err);
}

static void settings_keys(World *w, InputBindings *keep)   /* the tables changed: shown, used and kept */
{
    settings_cells();
    input_bindings_cfg(keep, g_set.cfg, 0x150);
    w->keys = *keep;
    settings_save_cfg();
}

/* the controls page waits for a key or a button: the key wndproc took, or a button that went down. The page and the
 * game get nothing meanwhile, nor the controller after it until its buttons are up */
static void settings_wait(World *w, InputBindings *keep, PadX *gp)
{
    MenuSettings *s = &g_set.s;
    Pad p;
    InputBindings k;
    uint32_t down = 0;
    input_bindings_default(&k);
    pad_from_xinput(&p, gp, &k);
    for (int i = 0; i < 12; i++)
        if (p.button[i]) down |= 1u << i;
    if (s->wait) {
        if (!ui.capture) ui.capture = 1, ui.cap_code = -1, g_set.pad_was = ~0u;
        uint32_t fresh = down & ~g_set.pad_was;
        int code = -1, done = 0;
        g_set.pad_was = down;
        if (ui.cap_code >= 0) {   /* Esc leaves it as it was, and so does the other device */
            if (ui.cap_code == 0x01 || s->wait == 2) done = 1;
            else if (controls_refused((uint32_t)ui.cap_code)) snd_menu(0x43);
            else code = ui.cap_code;
            ui.cap_code = -1;
        } else if (fresh) {
            done = 1;
            for (int i = 0; i < 12 && s->wait == 2 && code < 0; i++)
                if (fresh >> i & 1) code = 0x200 + i;
        }
        if (code >= 0) {
            controls_assign(g_set.cfg, s->wait == 2, s->wait_row, (uint32_t)code);
            settings_keys(w, keep);
            say(L"controls: row %d is now %ls\n", s->wait_row, s->cell[s->wait_row][s->wait == 2]);
        }
        if (code >= 0 || done) {
            snd_menu(code >= 0 ? 0x3f : 0x40);
            s->wait = ui.capture = 0;
        }
        g_set.pad_hold = 1;
    } else if (!down)
        g_set.pad_hold = 0;
    if (g_set.pad_hold) memset(gp, 0, sizeof *gp);
}

/* between two frames: what the pages changed */
static void settings_apply(World *w, HWND hwnd, InputBindings *keep, int *rw, int *rh, int *msaa, int *vsync,
                           uint32_t **pixels)
{
    MenuSettings *s = &g_set.s;
    int ch = s->changed;
    s->changed = 0;
    if (ch & MENU_SET_DEFAULTS) gencfg_default_keys(g_set.cfg), settings_keys(w, keep);
    if ((ch & MENU_SET_VOLUMES) && memcmp(g_set.cfg + 0x84, w->menu.vol, 8))   /* the sound effects', the music's */
        memcpy(g_set.cfg + 0x84, w->menu.vol, 8), settings_save_cfg();
    if (ch & MENU_SET_HUD) {
        settings_list(&w->q2d, *rw, *rh);
        settings_save_ini(*rw, *rh, *msaa, *vsync);
        say(L"HUD: %ls, %d %%\n", k_layout[s->layout], MENU_HUD_PERCENT(s->hud));
    }
    if (!(ch & MENU_SET_GRAPHICS)) return;
    int nw = s->res[s->cur_res].w, nh = s->res[s->cur_res].h, want = 1 << s->msaa;
    int got = rhi_set_options(ui.dev, nw, nh, want, s->vsync);
    if (got > 0 && got < want) {   /* more than the device has: round to none, and never offered again */
        for (s->nmsaa = 1; 1 << s->nmsaa <= got;) s->nmsaa++;
        got = rhi_set_options(ui.dev, nw, nh, 1, s->vsync);
    }
    if (got < 0) {
        say_err(L"%hs\n", rhi_error());
        nw = *rw, nh = *rh, got = *msaa;
        s->cur_res = res_place(s, nw, nh);
    }
    for (s->msaa = 0; 2 << s->msaa <= got;) s->msaa++;
    *msaa = got, *vsync = s->vsync;
    if (nw != *rw || nh != *rh) {
        *rw = nw, *rh = nh;
        free(*pixels);
        *pixels = malloc((size_t)nw * nh * 4);   /* NULL: the screenshot says so */
        text_font_init(&w->font, &w->bank, (float)nw, (float)nh);
        settings_list(&w->q2d, nw, nh);
        window_size(hwnd, nw, nh);
    }
    set_full(hwnd, s->full);
    settings_save_ini(*rw, *rh, *msaa, *vsync);
    say(L"graphics: %dx%d, %d sample%ls, vsync %ls, %ls\n", *rw, *rh, *msaa, *msaa > 1 ? L"s" : L"",
        *vsync ? L"on" : L"off", is_full() ? L"full screen" : L"a window");
}

/* --menu-sync: the shim's "menu" line (src/shim/shot.c) at the original's shot: the page's cursor, the panel's clock
 * [0x5349dc], the pulse [0x5349d8] and the sparkles' counters [0x4cba40], as the frame drew them (the 2D flush comes
 * after the menu's update) */
static int menu_read_sync(Menu *m, const wchar_t *path)
{
    FILE *f = _wfopen(path, L"r");
    if (!f) return -1;
    char line[1024];
    int rc = -1;
    while (fgets(line, sizeof line, f)) {
        int page, cursor, n = 0;
        float a, u;
        if (sscanf(line, "menu page %d cursor %d clock %f pulse %f%n", &page, &cursor, &a, &u, &n) != 4) continue;
        const char *q = strstr(line, " spark ");
        if (!q) continue;
        q += 7;
        int k = 0;
        for (; k < 20; k++) {
            char *e;
            long v = strtol(q, &e, 10);
            if (e == q) break;
            m->sync_spark[k] = (int32_t)v;
            q = e;
        }
        if (k < 20) continue;
        if (m->cur >= 0 && cursor >= 0 && cursor < m->page[m->cur].nitem) m->page[m->cur].cursor = cursor;
        if (m->cur == 0x24 && cursor >= 0) m->page[0x24].i18 = cursor;   /* its flag +0x18 */
        m->sync_a = a, m->sync_pulse = u;   /* applied at the shot frame (view_run) */
        const char *t = strstr(q, " dt ");   /* the dt of the shot frame's update [0x4cb994] */
        m->sync_dt = t ? strtof(t + 4, NULL) : 0;
        int v0, v1;
        if ((t = strstr(q, " vol ")) && sscanf(t + 5, "%d %d", &v0, &v1) == 2) {   /* [0x4d5468], [0x4d546c] */
            m->vol[0] = v0, m->vol[1] = v1;
            m->page[0x1d].item[0].value = v0;   /* as the page's ctor 0x478b60 and enter 0x478c00 take them */
            m->page[0x1d].item[1].value = v1 == 1 ? 0 : v1;
            m->page[0x1d].vol_in[0] = v0, m->page[0x1d].vol_in[1] = v1;
        }
        float t1c;
        m->sync_page = page;
        if ((page == 1 || page == 0x25 || page == 0x29) && (t = strstr(q, " p18 ")) && sscanf(t + 5, "%d p1c %f", &v0, &t1c) == 2)
            m->sync_st = v0, m->sync_t = t1c;   /* page 1's intro: its state and clock; page 0x25's two clocks;
                                                 * page 0x29's state and page */
        else
            m->sync_st = -1;
        rc = 0;
    }
    fclose(f);
    return rc;
}

static int hex_bytes(const char *q, uint8_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(q + 2 * i, "%2x", &v) != 1) return -1;
        out[i] = (uint8_t)v;
    }
    return 0;
}

/* --menu-raw: tools/menucmp.py's "menuraw" line, the original's menu state before its shot frame's update (0x44dc80),
 * with that update's dt: menu_set_raw applies it at the shot frame */
static int menu_read_raw(MenuRaw *r, int *page, float *dt, const wchar_t *path)
{
    FILE *f = _wfopen(path, L"r");
    if (!f) return -1;
    static char line[4096];
    int rc = -1;
    while (rc && fgets(line, sizeof line, f)) {
        int n = 0;
        if (sscanf(line, "menuraw page %d dt %f mdt %f pulse %f a %f b %f state %d vol %d %d spark%n", page, dt, &r->dt,
                   &r->pulse, &r->clock_a, &r->clock_b, &r->state, &r->vol[0], &r->vol[1], &n) != 9 || !n)
            continue;
        const char *q = line + n;
        int k = 0;
        for (; k < 20; k++) {
            char *e;
            r->spark[k] = (int32_t)strtol(q, &e, 10);
            if (e == q) break;
            q = e;
        }
        const char *o = strstr(q, " obj "), *fr = strstr(q, " frame ");
        if (k == 20 && o && fr && !hex_bytes(o + 5, r->page, MENU_RAW_PAGE) && !hex_bytes(fr + 7, r->frame, MENU_RAW_FRAME))
            rc = 0;
        const char *fa = strstr(q, " fades ");
        r->have_fades = fa && !hex_bytes(fa + 7, r->fades, sizeof r->fades);
        const char *sc = strstr(q, " scroll ");
        int done = 0;
        r->have_scroll = sc && sscanf(sc, " scroll %f %d", &r->scroll, &done) == 2;
        r->scroll_done = (uint8_t)done;
    }
    fclose(f);
    return rc;
}

/* --press S:KEY[:D][,S:KEY[:D]..]: the keys pressed at S seconds of the run (all levels; with --press-vm, of the
 * level's VM time), for tests without a hand on the keyboard. KEY: left, right, up, down, enter, back, p (actions
 * 0..3, 6, 7, 0xb); use, next, prev (4, 9, 10); seq: the arrow tool 3's sequence asks for (PRESS_SEQ); hold: enter
 * pressed and kept down 1.5 s (0x4841d0, page 0x21's fast count); camup, camdown: a pad's second stick pushed all
 * the way up or down (actions 0x18 with -1, 0x19 with 1: the follow camera's height, tools/camcmp.py --stick). D: the
 * key is held D seconds (her walk, tools/movecmp.py --keys); without it the key is down for one frame */
#define MAX_PRESS 64

static int parse_press(const wchar_t *s, Press *out, int *n)
{
    static const struct { const wchar_t *name; int code; double hold; } k[] = {
        { L"left", 0, 0 }, { L"right", 1, 0 }, { L"up", 2, 0 }, { L"down", 3, 0 }, { L"enter", 6, 0 }, { L"back", 7, 0 },
        { L"p", 0xb, 0 }, { L"hold", 6, 1.5 }, { L"use", 4, 0 }, { L"next", 9, 0 }, { L"prev", 10, 0 },
        { L"seq", PRESS_SEQ, 0 }, { L"camup", ACT_RSTICK + 2, 0 }, { L"camdown", ACT_RSTICK + 3, 0 } };
    while (*s) {
        wchar_t *e;
        double at = wcstod(s, &e);
        if (e == s || *e != L':' || *n >= MAX_PRESS) return -1;
        s = e + 1;
        size_t len = wcscspn(s, L",:");
        int code = -1;
        double hold = 0;
        for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
            if (wcslen(k[i].name) == len && !_wcsnicmp(s, k[i].name, len)) code = k[i].code, hold = k[i].hold;
        if (code < 0) return -1;
        s += len;
        if (*s == L':') {
            hold = wcstod(s + 1, &e);
            if (e == s + 1 || !(hold > 0)) return -1;
            s = e;
        }
        out[*n].at = at, out[*n].code = code, out[*n].hold = hold, out[*n].fired = 0, (*n)++;
        if (*s == L',') s++;
    }
    return 0;
}

/* --pad-press S:CONTROL[=V][:D][,..]: a game controller's controls from S seconds (as --press counts them) for D
 * seconds, else one frame, for tests without a controller. CONTROL: a, b, x, y, lb, rb, back, start, ls, rs, dup,
 * ddown, dleft, dright; lx, ly, rx, ry (V -1..1, y up) and lt, rt (V 0..1), all the way without V */
static int parse_pad_press(const wchar_t *s, PadPress *out, int *n)
{
    static const struct { const wchar_t *name; uint16_t bit; int k; } c[] = {
        { L"a", 0x1000, -1 }, { L"b", 0x2000, -1 }, { L"x", 0x4000, -1 }, { L"y", 0x8000, -1 }, { L"lb", 0x100, -1 },
        { L"rb", 0x200, -1 }, { L"back", 0x20, -1 }, { L"start", 0x10, -1 }, { L"ls", 0x40, -1 }, { L"rs", 0x80, -1 },
        { L"dup", 1, -1 }, { L"ddown", 2, -1 }, { L"dleft", 4, -1 }, { L"dright", 8, -1 }, { L"lx", 0, 0 },
        { L"ly", 0, 1 }, { L"rx", 0, 2 }, { L"ry", 0, 3 }, { L"lt", 0, 4 }, { L"rt", 0, 5 } };
    while (*s) {
        wchar_t *e;
        PadPress q;
        memset(&q, 0, sizeof q);
        q.at = wcstod(s, &e), q.v = 1;
        if (e == s || *e != L':' || *n >= MAX_PRESS) return -1;
        s = e + 1;
        size_t len = wcscspn(s, L",:="), i = 0;
        while (i < sizeof c / sizeof c[0] && (wcslen(c[i].name) != len || _wcsnicmp(s, c[i].name, len))) i++;
        if (i == sizeof c / sizeof c[0]) return -1;
        q.bit = c[i].bit, q.k = c[i].k;
        s += len;
        if (*s == L'=') {
            q.v = (float)wcstod(s + 1, &e);
            if (e == s + 1 || q.k < 0 || !(q.v >= (q.k < 4 ? -1.0f : 0.0f) && q.v <= 1.0f)) return -1;
            s = e;
        }
        if (*s == L':') {
            q.hold = wcstod(s + 1, &e);
            if (e == s + 1 || !(q.hold > 0)) return -1;
            s = e;
        }
        if (*s == L',') s++;
        else if (*s) return -1;
        out[(*n)++] = q;
    }
    return 0;
}

/* 0x404120, App::Frame's key sequences (the table 0x4c57a0: a position, eight codes, a flag): the next code let go
 * (0x484260) moves a sequence on; else any other of the 26 codes let go or down (0x4841d0) puts it back to the start.
 * The first, left left up up right right down down, ends the level (0x4079f0(0.5)) unless App+0xe4 is 15 or 16
 * (LvlMenu); the second, down down right right up up left left, on LvlMenu's (16) page 5 opens all sixteen of the
 * progress's bonus bytes at no cost (0x45eb50(i, 1), sound 0x6e) */
static void cheats(World *w)   /* once a drawn frame: the window's table */
{
    static const int seq[2][8] = { { 0, 0, 2, 2, 1, 1, 3, 3 }, { 3, 3, 1, 1, 2, 2, 0, 0 } };
    for (int i = 0; i < 2; i++) {
        int want = seq[i][w->cheat[i]], other = 0;
        for (int k = 0; k < INPUT_NACT; k++)
            if (k != want) other |= input_released(&w->uin, k) | input_active(&w->uin, k);
        if (!input_released(&w->uin, want)) {
            if (other) w->cheat[i] = 0;
            continue;
        }
        if (++w->cheat[i] < 8) continue;
        w->cheat[i] = 0;
        int lv = snd_level(w);
        if (i == 0 && lv != 15 && lv != 16) {
            say(L"the key sequence of the level's end\n");
            level_end(w);
        } else if (i == 1 && lv == 16 && w->have_menu && w->menu.cur == 0x05) {
            for (int k = 0; k < 16; k++) w->menu.game.owned[k] = 1;
            snd_play(0x6e, NULL, 0, 1.0f, 1.0f, 0, 1);   /* 0x404260: 0x45eec0(0x6e, 1, 1) */
            say(L"the key sequence of the bonuses\n");
        }
    }
}

static int parse_cam(const wchar_t *s, float eye[3], float *yaw, float *pitch)
{
    float y, p;
    if (swscanf(s, L"%f,%f,%f,%f,%f", &eye[0], &eye[1], &eye[2], &y, &p) != 5) return -1;
    *yaw = y * 3.14159265f / 180;
    *pitch = p * 3.14159265f / 180;
    return 0;
}


/* App::BootStep and the video (Boot, above World) */
static int boot_trailer(const Boot *b) { return b->idx == 10 || b->idx == 20; }

/* the end of state 2: after the trailer (0x402044, 0x402150) page 0x2a's enter again (the page's vtable +0x50),
 * 0x401d60(0) and the title music 0x42d300(0, 1); after the logos (0x40210a) LvlMenu (15) and page 0x24, which
 * --view loaded before the videos and keeps as they were */
static void boot_end(Boot *b, World *w)
{
    b->on = 0;
    if (boot_trailer(b)) {
        if (w->have_menu) menu_reenter(&w->menu);
        snd_music_play(0, 1);
        say(L"video %d over: page 0x%02x's enter again, the title music\n", b->idx, w->menu.cur);
    } else
        say(L"the logos are over: LvlMenu, page 0x24\n");
}

/* one frame of App::BootStep; released: a key was let go this frame ([0x559fbc]'s slot 7 with 0, 0x484380) */
static void boot_step(Boot *b, World *w, const wchar_t *gamedir, int released)
{
    if (b->sub == 0) {   /* 0x40207a */
        wchar_t path[MAX_PATH * 2];
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\Videos\\%d.avi", gamedir, b->idx);
        path[MAX_PATH * 2 - 1] = 0;
        int r = b->skip_logos && b->idx >= 0 && b->idx <= 3 ? -2 : video_open(&b->v, path, b->vol);
        if (r < 0) {   /* 0x40210a: 0x432e00, App+0xf8 = 0 */
            say(L"video %d: %ls\n", b->idx, r == -2 ? L"missing" : L"cannot be played");
            video_close(b->v), b->v = NULL;
            boot_end(b, w);
        } else if (r == 1) {   /* 0x4020f2 */
            say(L"video %d: StrawData\\Videos\\%d.avi\n", b->idx, b->idx);
            b->wait = 60, b->sub = 1;
        }
        return;
    }
    int skip = 0;   /* 0x401f9d */
    b->wait--;
    if (!video_done(b->v)) {
        if (!released || b->wait > 0) {
            video_run(b->v);   /* slot 2: Run, the first time */
            return;
        }
        skip = 1;   /* slots 4 and 5: Stop, the graph released; a logo skips the ones after it */
        if (!boot_trailer(b)) b->idx = -10;
    }
    say(L"video %d: %ls at %.2f s\n", skip && !boot_trailer(b) ? -10 : b->idx, skip ? L"skipped" : L"over",
        video_time(b->v));
    video_close(b->v), b->v = NULL;   /* 0x402003: 0x432e00 */
    if (boot_trailer(b)) boot_end(b, w);
    else b->idx++, b->sub = 0;   /* the next, -9 after a skip: missing, so the language page */
}

/* the video's window over the game's: the picture stretched to the client area (0x4332a0), here kept 4:3 */
static void boot_draw(Boot *b, RhiDevice *dev, int rw, int rh)
{
    rhi_begin_frame(dev);
    rhi_clear(dev, RHI_CLEAR_COLOR | RHI_CLEAR_DEPTH | RHI_CLEAR_STENCIL, 0xFF000000u, 1, 0);
    int w, h, serial;
    const uint32_t *pic = video_picture(b->v, &w, &h, &serial);
    if (!pic) return;
    if (!b->tex || b->tw != w || b->th != h) {
        rhi_texture_destroy(dev, b->tex);
        b->tex = rhi_texture_create_dynamic(dev, w, h), b->tw = w, b->th = h, b->serial = -1;
        if (!b->tex) return;
    }
    if (serial != b->serial) rhi_texture_update(dev, b->tex, pic), b->serial = serial;
    float qw = (float)rw, qh = (float)rh;
    if (qw * h > qh * w) qw = qh * w / h;
    else qh = qw * h / w;
    float x0 = (rw - qw) / 2, y0 = (rh - qh) / 2, x1 = x0 + qw, y1 = y0 + qh;
    /* white for stage 0's MODULATE2X (rgb = 2 x tex x diffuse): 0x80 */
    TextVtx q[6] = { { x0, y0, 0, 1, 0xFF808080u, 0, 0 }, { x0, y1, 0, 1, 0xFF808080u, 0, 1 },
                     { x1, y1, 0, 1, 0xFF808080u, 1, 1 }, { x0, y0, 0, 1, 0xFF808080u, 0, 0 },
                     { x1, y1, 0, 1, 0xFF808080u, 1, 1 }, { x1, y0, 0, 1, 0xFF808080u, 1, 0 } };
    float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    rhi_set_constants(dev, 1, ident, sizeof ident);
    rhi_set_pipeline(dev, RHI_PIPE_SPRITE);
    rhi_set_texture(dev, 0, b->tex);
    rhi_draw_immediate(dev, RHI_TRIANGLES, q, 6, sizeof q[0]);
}

int view_run(const wchar_t *gamedir, int argc, wchar_t **argv)
{
    const wchar_t *level = NULL, *shot = NULL, *cam = NULL, *pxdump = NULL, *q2ddump = NULL, *visdump = NULL, *skindump = NULL,
                  *objdump = NULL, *animlog = NULL, *wallrep = NULL,
                  *rayrep = NULL;
    float vispos[3];
    int have_vispos = 0, use_vis = 1, difficulty = 0, early_save = 0, lang = VOICE_ENG, mute = 0, skip_intro = -1;
    Boot boot;
    memset(&boot, 0, sizeof boot);
    const wchar_t *sound_wav = NULL, *sound_log = NULL;
    FILE *slog = NULL;
    float npc_speed = 0, hud_clock[2] = { -1, -1 };
    const wchar_t *save_opt = NULL;
    int menu_page = 0x24, menu_synced = 0, menu_from = -1, slot_opt = -1;   /* the first page after the logo videos (0x402129) */
    int menu_page_set = 0, raw_page = -1, npress = 0, next_press = 0;
    int press_vm = 0;        /* --press-vm: --press counts the level's VM time */
    int smooth = -1;         /* --smooth, --no-smooth: the draw between the ticks; else graphics.ini's, off for --shot */
    double sim_fps = 0;      /* --frame-rate N: each frame drawn is 1/N s after the last, however long it took */
    double live_end = 0;     /* --live S: with --anim-log the window's frames run the level to S and then quit */
    double setpos_t = -1;    /* --set-pos */
    double send_t = -1;      /* --send */
    EkoMsg send_msg = { 0 };
    int32_t list_log[8] = { 0 };   /* --list-log */
    int nlist_log = 0;
    int feed_log = 0;   /* --feed-log */
    uint32_t soft_log[8] = { 0 };   /* --soft-log */
    int nsoft_log = 0;
    int ride_log = 0;   /* --ride-log */
    int cam_logx = 0;   /* --cam-log */
    int npc_logx = 0;   /* --npc-log */
    int tool_logx = 0;   /* --tool-log */
    int face_logx = 0;   /* --face-log */
    int dial_logx = 0;   /* --dial-log */
    int give_n = 0;          /* --give-seeds */
    int seeds_n = -1;        /* --seeds */
    int character = -1;      /* --character: page 0x20's character (0..5), put on as the level starts under the page */
    const wchar_t *tank_seeds = NULL;   /* --tank-seeds */
    int32_t tank_target = 0;            /* --tank-target */
    const wchar_t *seedrep = NULL;   /* --seed-replay */
    const wchar_t *whrep = NULL;     /* --wand-hud-replay */
    const wchar_t *vmgaps = NULL;    /* --vm-gaps */
    const wchar_t *vmframes = NULL;  /* --vm-frames */
    int vmframes_label = 0;          /* --vm-frames-label */
    int vmframes_reseed = 0;         /* --vm-frames-reseed */
    float setpos[3] = { 0, 0, 0 };
    double setpos_more_t[3];
    float setpos_more[3][3];
    int nsetpos_more = 0;
    Press press[MAX_PRESS];
    PadPress pad_press[MAX_PRESS];
    int npad_press = 0, use_pad = 1, had_pad = 0, pad_was = 0;
    double run_t = 0;   /* seconds of the run, over every level: --press's clock */
    double shot_at = 0;  /* --shot-at: --shot and --q2d-dump at the first frame from these seconds of the run, not frame 2 */
    const wchar_t *menu_sync = NULL, *menu_raw = NULL;
    MenuRaw raw;
    float raw_dt = 0;
    int rw = 1280, rh = 720, msaa = 1, vsync = 1, debug = 0, dev_keys = 0, show_sky = 1, show_world = 1, show_models = 1;
    int hud_layout = -1, hud_size = -1;   /* --hud-layout, --hud-size */
    int mods = 1;   /* --no-mods */
    int fullscreen = 0, start_full = 0, size_set = 0, msaa_set = 0, vsync_set = 0;
    int renderer = -1;   /* --renderer: an RhiBackend; -1 graphics.ini's */
    float pscroll[PX_MAXLAYER][2];
    int npscroll = 0;
    float fov = 55.41f;   /* the original: 70 degrees across at 4:3 (xs = 1.428, ys = 1.904 live) */
    float fov_free = fov;   /* the free camera's; the game camera's holder sets fov while it runs */
    float pre_time = 0;   /* --time: seconds of the level's code before the first frame */
    for (int i = 0; i < argc; i++) {
        const wchar_t *a = argv[i];
        if (!wcscmp(a, L"--size") && i + 1 < argc) {
            if (swscanf(argv[++i], L"%dx%d", &rw, &rh) != 2 || rw < 64 || rh < 64 || rw > 8192 || rh > 8192) {
                say_err(L"--size %ls: use WIDTHxHEIGHT\n", argv[i]);
                return 1;
            }
            size_set = 1;
        } else if (!wcscmp(a, L"--msaa") && i + 1 < argc) msaa = _wtoi(argv[++i]), msaa_set = 1;
        else if (!wcscmp(a, L"--hud-layout") && i + 1 < argc) {
            for (hud_layout = TEXT_STRETCH, i++; hud_layout >= 0 && wcscmp(argv[i], k_layout[hud_layout]);) hud_layout--;
            if (hud_layout < 0) {
                say_err(L"--hud-layout %ls: use wide, 4:3 or stretch\n", argv[i]);
                return 1;
            }
        } else if (!wcscmp(a, L"--hud-size") && i + 1 < argc) {
            if ((hud_size = hud_size_step(_wtoi(argv[++i]))) < 0) {
                say_err(L"--hud-size %ls: use 75, 100, 125 or 150\n", argv[i]);
                return 1;
            }
        } else if (!wcscmp(a, L"--fov") && i + 1 < argc) fov = fov_free = (float)_wtof(argv[++i]);
        else if (!wcscmp(a, L"--no-vsync")) vsync = 0, vsync_set = 1;
        else if (!wcscmp(a, L"--time") && i + 1 < argc) pre_time = (float)_wtof(argv[++i]);
        else if (!wcscmp(a, L"--skin-dump") && i + 1 < argc) skindump = argv[++i];   /* the palettes of frame 3 */
        else if (!wcscmp(a, L"--obj-dump") && i + 1 < argc) objdump = argv[++i];     /* the object list of frame 3 */
        else if (!wcscmp(a, L"--anim-log") && i + 1 < argc) animlog = argv[++i];   /* the player's requests; no window */
        else if (!wcscmp(a, L"--early-save")) early_save = 1;
        else if (!wcscmp(a, L"--menu-page") && i + 1 < argc)   /* LvlMenu's first page; on a story level, paused */
            menu_page = (int)wcstol(argv[++i], NULL, 0), menu_page_set = 1;
        else if (!wcscmp(a, L"--menu-raw") && i + 1 < argc) menu_raw = argv[++i];   /* tools/menucmp.py's "menuraw" */
        else if (!wcscmp(a, L"--menu-sync") && i + 1 < argc) menu_sync = argv[++i];   /* the shim's "menu" line */
        else if (!wcscmp(a, L"--menu-from") && i + 1 < argc) menu_from = (int)wcstol(argv[++i], NULL, 0);
        else if (!wcscmp(a, L"--save") && i + 1 < argc) save_opt = argv[++i];   /* game.sav's path */
        else if (!wcscmp(a, L"--slot") && i + 1 < argc) slot_opt = _wtoi(argv[++i]);   /* the progress of a slot */
        else if (!wcscmp(a, L"--shot-at") && i + 1 < argc) shot_at = _wtof(argv[++i]);   /* with --press: the run's s */
        else if (!wcscmp(a, L"--press-vm")) press_vm = 1;
        else if (!wcscmp(a, L"--no-smooth")) smooth = 0;
        else if (!wcscmp(a, L"--smooth")) smooth = 1;
        else if (!wcscmp(a, L"--frame-rate") && i + 1 < argc) sim_fps = _wtof(argv[++i]);
        else if (!wcscmp(a, L"--live") && i + 1 < argc) live_end = _wtof(argv[++i]);
        else if (!wcscmp(a, L"--press") && i + 1 < argc) {   /* a test: keys at seconds of the run */
            if (parse_press(argv[++i], press, &npress)) {
                say_err(L"--press %ls: use S:KEY[:D][,S:KEY[:D]..], KEY left, right, up, down, enter, back, p, "
                        L"hold, use, next, prev or seq\n", argv[i]);
                return 1;
            }
        }
        else if (!wcscmp(a, L"--no-pad")) use_pad = 0;
        else if (!wcscmp(a, L"--no-mods")) mods = 0;   /* GAME\mods\textures left out (src/texpack.c) */
        else if (!wcscmp(a, L"--pad-press") && i + 1 < argc) {   /* a test: a controller's state */
            if (parse_pad_press(argv[++i], pad_press, &npad_press)) {
                say_err(L"--pad-press %ls: use S:CONTROL[=V][:D][,..], CONTROL a, b, x, y, lb, rb, back, start, ls, rs, "
                        L"dup, ddown, dleft, dright, lx, ly, rx, ry (-1..1), lt or rt (0..1)\n", argv[i]);
                return 1;
            }
        }
        else if (!wcscmp(a, L"--lang") && i + 1 < argc) {   /* App+0x18c: the voice lines' lengths */
            const wchar_t *l = argv[++i];
            lang = !_wcsicmp(l, L"fra") ? VOICE_FRA : !_wcsicmp(l, L"dan") ? VOICE_DAN
                 : !_wcsicmp(l, L"nor") ? VOICE_NOR : VOICE_ENG;
        }
        else if (!wcscmp(a, L"--wall-replay") && i + 1 < argc) wallrep = argv[++i];   /* with --anim-log */
        else if (!wcscmp(a, L"--ray-replay") && i + 1 < argc) rayrep = argv[++i];   /* with --anim-log */
        else if (!wcscmp(a, L"--set-pos") && i + 1 < argc) {   /* T:X,Y,Z, a test: her feet moved at VM time T s */
            const wchar_t *q = argv[++i];
            if (swscanf(q, L"%lf:%f,%f,%f", &setpos_t, &setpos[0], &setpos[1], &setpos[2]) != 4) setpos_t = -1;
            for (nsetpos_more = 0; setpos_t >= 0 && (q = wcschr(q, L';')) && nsetpos_more < 3; nsetpos_more++)
                if (swscanf(++q, L"%lf:%f,%f,%f", &setpos_more_t[nsetpos_more], &setpos_more[nsetpos_more][0],
                            &setpos_more[nsetpos_more][1], &setpos_more[nsetpos_more][2]) != 4)
                    break;
        }
        else if (!wcscmp(a, L"--send") && i + 1 < argc) {   /* T:ID,ARG,..: a test, a message queued at VM time T s */
            const wchar_t *q = argv[++i];
            unsigned id = 0;
            int n = 0;
            if (swscanf(q, L"%lf:%u%n", &send_t, &id, &n) < 2) send_t = -1;
            send_msg.id = id, send_msg.nargs = 0;
            for (q += n; send_t >= 0 && *q == L',' && send_msg.nargs < EKO_MAX_MSG_ARGS; send_msg.nargs++) {
                long long v = wcstoll(q + 1, (wchar_t **)&q, 10);
                send_msg.args[send_msg.nargs] = (uint32_t)v;
            }
        }
        else if (!wcscmp(a, L"--feed-log")) feed_log = 1;   /* a test: the camera feed's ray, FRAY in --anim-log */
        else if (!wcscmp(a, L"--list-log") && i + 1 < argc) {   /* S[,S..], a test: the frame's list at VM time S */
            for (wchar_t *q = argv[++i]; *q && nlist_log < 8;) {
                list_log[nlist_log++] = (int32_t)lround(wcstod(q, &q) * 100);
                if (*q == L',') q++;
                else break;
            }
        }
        else if (!wcscmp(a, L"--soft-log") && i + 1 < argc) {   /* N[,N..], a test: these soft presses' SOFT lines */
            for (wchar_t *q = argv[++i]; *q && nsoft_log < 8;) {
                soft_log[nsoft_log++] = (uint32_t)wcstoul(q, &q, 10);
                if (*q == L',') q++;
                else break;
            }
        }
        else if (!wcscmp(a, L"--cam-log")) cam_logx = 1;   /* a test: the camera's CAMX lines (tools/camcmp.py) */
        else if (!wcscmp(a, L"--npc-log")) npc_logx = 1;   /* a test: the NPCs' NPCX lines (tools/npccmp.py) */
        else if (!wcscmp(a, L"--tool-log")) tool_logx = 1;   /* a test: the tools' TOOLX lines (tools/toolcmp.py) */
        else if (!wcscmp(a, L"--face-log")) face_logx = 1;   /* a test: the faces' FT lines (tools/facecmp.py) */
        else if (!wcscmp(a, L"--dial-log")) dial_logx = 1;   /* a test: the cards' DX lines (tools/dialcmp.py) */
        else if (!wcscmp(a, L"--ride-log")) ride_log = 1;   /* a test: the ride's MGX lines (tools/mgcmp.py) */
        else if (!wcscmp(a, L"--seed-replay") && i + 1 < argc) seedrep = argv[++i];   /* a test */
        else if (!wcscmp(a, L"--wand-hud-replay") && i + 1 < argc) whrep = argv[++i];   /* a test */
        else if (!wcscmp(a, L"--vm-gaps") && i + 1 < argc) vmgaps = argv[++i];   /* the original's skipped ticks */
        else if (!wcscmp(a, L"--vm-frames") && i + 1 < argc) vmframes = argv[++i];   /* the original's frames */
        else if (!wcscmp(a, L"--vm-frames-label")) vmframes_label = 1;   /* a test: the tick before at the frame's own */
        else if (!wcscmp(a, L"--vm-frames-reseed")) vmframes_reseed = 1;   /* a test: the original's seed at every tick */
        else if (!wcscmp(a, L"--give-seeds") && i + 1 < argc) give_n = _wtoi(argv[++i]);   /* a test, with --set-pos */
        else if (!wcscmp(a, L"--seeds") && i + 1 < argc) seeds_n = _wtoi(argv[++i]);   /* a test: the progress's seeds */
        else if (!wcscmp(a, L"--character") && i + 1 < argc) {   /* a test: 0 her own, 1..5 the friends' (0x44fc30) */
            character = _wtoi(argv[++i]);
            if (character < 0 || character > 5) {
                say_err(L"--character %ls: use 0..5\n", argv[i]);
                return 1;
            }
        }
        else if (!wcscmp(a, L"--tank-seeds") && i + 1 < argc) tank_seeds = argv[++i];   /* a test (World.tk_seeds) */
        else if (!wcscmp(a, L"--tank-target") && i + 1 < argc) tank_target = _wtoi(argv[++i]);   /* a test */
        else if (!wcscmp(a, L"--npc-speed") && i + 1 < argc) npc_speed = (float)_wtof(argv[++i]);   /* a test */
        else if (!wcscmp(a, L"--difficulty") && i + 1 < argc) {   /* 0..4, what the scripts ask with 1181 */
            difficulty = _wtoi(argv[++i]);
            if (difficulty < 0 || difficulty > 4) {
                say_err(L"--difficulty %ls: use 0..4\n", argv[i]);
                return 1;
            }
        }
        else if (!wcscmp(a, L"--debug")) debug = 1;
        else if (!wcscmp(a, L"--dev-keys")) dev_keys = 1;
        else if (!wcscmp(a, L"--renderer") && i + 1 < argc) {   /* the backend; default d3d11, then vulkan, then d3d9 */
            if ((renderer = renderer_named(argv[++i])) < 0) {
                say_err(L"--renderer %ls: use d3d11, vulkan, d3d9 or auto\n", argv[i]);
                return 1;
            }
        }
        else if (!wcscmp(a, L"--fullscreen")) fullscreen = 1;   /* exclusive, in the desktop's mode */
        else if (!wcscmp(a, L"--mute")) mute = 1;   /* the sound runs (and logs) without an output */
        else if (!wcscmp(a, L"--skip-intro")) skip_intro = 1;   /* the logos, as the shim's SkipIntro */
        else if (!wcscmp(a, L"--intro")) skip_intro = 0;
        else if (!wcscmp(a, L"--sound-wav") && i + 1 < argc) sound_wav = argv[++i];   /* the mix recorded */
        else if (!wcscmp(a, L"--sound-log") && i + 1 < argc) sound_log = argv[++i];   /* tools/soundcmp.py's lines */
        else if (!wcscmp(a, L"--shot") && i + 1 < argc) shot = argv[++i];
        else if (!wcscmp(a, L"--cam") && i + 1 < argc) cam = argv[++i];
        else if (!wcscmp(a, L"--px-dump") && i + 1 < argc) pxdump = argv[++i];   /* the packets of frame 3 */
        else if (!wcscmp(a, L"--hud-clock") && i + 1 < argc) {   /* a test */
            const wchar_t *v = argv[++i], *c = wcschr(v, L',');
            hud_clock[0] = (float)_wtof(v);
            if (c) hud_clock[1] = (float)_wtof(c + 1);
        }
        else if (!wcscmp(a, L"--q2d-dump") && i + 1 < argc) q2ddump = argv[++i];   /* the 2D quads of frame 3 */
        else if (!wcscmp(a, L"--no-vis")) use_vis = 0;
        else if (!wcscmp(a, L"--vis-dump") && i + 1 < argc) visdump = argv[++i];  /* the lookup of frame 3 */
        else if (!wcscmp(a, L"--vis-pos") && i + 1 < argc) {   /* look up visibility here, not at the eye */
            if (swscanf(argv[++i], L"%f,%f,%f", &vispos[0], &vispos[1], &vispos[2]) != 3) {
                say_err(L"--vis-pos %ls: use X,Y,Z\n", argv[i]);
                return 1;
            }
            have_vispos = 1;
        }
        else if (!wcscmp(a, L"--parallax") && i + 1 < argc) {
            /* each layer's scrolls, TURN:MOVE (0x50c5e0 +0x60 and +0x5c), layers separated by commas */
            const wchar_t *q = argv[++i];
            for (npscroll = 0; npscroll < PX_MAXLAYER && *q;) {
                wchar_t *end;
                float *ps = pscroll[npscroll];
                ps[0] = (float)wcstod(q, &end);
                ps[1] = 0;
                if (end == q) break;
                if (*end == L':') q = end + 1, ps[1] = (float)wcstod(q, &end);
                npscroll++;
                q = *end == L',' ? end + 1 : end;
            }
        }
        else if (!wcscmp(a, L"--only") && i + 1 < argc) {   /* one pass alone, for checks */
            const wchar_t *o = argv[++i];
            show_sky = !wcscmp(o, L"sky");
            show_world = !wcscmp(o, L"world");
            show_models = !wcscmp(o, L"models");
            if (!show_sky && !show_world && !show_models) {
                say_err(L"--only %ls: use sky, world or models\n", o);
                return 1;
            }
        } else if (!wcscmp(a, L"--no-models")) show_models = 0;
        else if (a[0] != L'-' && !level) level = a;
        else {
            say_err(L"--view: unexpected argument %ls\n", a);
            return 1;
        }
    }
    if (!level) {
        say_err(L"usage: StrawberryRE.exe --view LEVEL [--dir GAME] [--size WxH] [--msaa N] [--fov DEG] [--no-vsync]\n"
                L"                [--hud-layout wide|4:3|stretch] [--hud-size 75|100|125|150] [--no-mods]\n"
                L"                [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world|models]\n"
                L"                [--parallax TURN:MOVE[,TURN:MOVE]]\n"
                L"                [--no-models] [--no-vis] [--vis-pos X,Y,Z] [--vis-dump FILE] [--time S] [--skin-dump FILE]\n"
                L"                [--obj-dump FILE] [--difficulty 0..4] [--anim-log FILE] [--early-save]\n"
                L"                [--lang eng|fra|dan|nor] [--q2d-dump FILE] [--hud-clock S[,G]] [--debug] [--renderer d3d11|vulkan|d3d9] [--fullscreen] [--mute] [--sound-wav FILE] [--sound-log FILE]\n"
                L"                [--menu-page N] [--menu-from PAGE] [--menu-sync ORIG.png.txt]\n"
                L"                [--menu-raw ORIG.raw] [--press S:KEY[:D][,S:KEY[:D]..]] [--press-vm]\n"
                L"                [--shot-at S] [--save GAME.SAV] [--smooth|--no-smooth] [--frame-rate N] [--live S]\n"
                L"                [--slot 0..3] [--vm-gaps FILE] [--vm-frames FILE [--vm-frames-reseed]] [--dev-keys]\n"
                L"LEVEL is a folder of StrawData: Garden, Level_01..08, LvlMenu, MG_01..06.\n"
                L"On LvlMenu the menus run: the arrows, Enter and Backspace drive them (P the pause key, Esc goes back or asks to quit).\n"
                L"On the other levels P or Esc pauses and goes on again (page 0x1a; --menu-page 0x1a, 0x1d or 0x1e starts paused there).\n"
                L"The levels' camera (the scripts' messages 500..564, docs/CAMERA.md) shows them unless --cam is given;\n"
                L"with --cam, --debug or --dev-keys, G switches to the free camera (WASD, QE, arrows; C prints --cam).\n");
        return 1;
    }

    /* the window and the device outlive a level: App::Frame's level change (0x40234d) loads the next one into them */
    HWND hwnd = NULL;
    RhiDevice *dev = NULL;
    int rc = 0, nshot = 0;
    uint32_t *pixels = NULL;
    int req_level = -1;    /* the level a request loaded (App+0x15c), -1 the command line's */
    int32_t keep_vol[2] = { 0, 0 };   /* [0x4d5468], [0x4d546c]: they outlive the level */
    InputBindings keep_bind;          /* Settings (App+0xbc): the keys */
    int have_vol = 0;
    {   /* the boot (0x403a80): general.cfg read to 0x4d53e8 after its 4-byte version, so the sound effects' volume is
         * the file's +0x84 and the music's +0x88 */
        wchar_t cp[MAX_PATH * 2];
        _snwprintf(cp, MAX_PATH * 2 - 1, L"%ls\\general.cfg", gamedir);
        cp[MAX_PATH * 2 - 1] = 0;
        FILE *cf = _wfopen(cp, L"rb");
        uint8_t cb[0x150];
        size_t got = cf ? fread(cb, 1, sizeof cb, cf) : 0;
        if (input_bindings_cfg(&keep_bind, got >= 0x14c ? cb : NULL, (uint32_t)got))   /* Settings::Load's keys */
            say(L"general.cfg: no key tables, Setup's default keys\n");
        if (got >= 0x8c) {
            memcpy(&keep_vol[0], cb + 0x84, 4);
            memcpy(&keep_vol[1], cb + 0x88, 4);
            if (keep_vol[0] >= 0 && keep_vol[0] <= 100 && keep_vol[1] >= 0 && keep_vol[1] <= 100) have_vol = 1;
            else keep_vol[0] = keep_vol[1] = 0;
        }
        if (cf) fclose(cf);
        boot.vol = (float)keep_vol[1] * 0.01f;   /* [0x4cb018] = [0x4d546c] (0x403b15), once */
    }
    {   /* the logos: the shim's SkipIntro in StrawberryRE.ini [Original], or STRAWBERRYRE_SKIPINTRO, or the options */
        wchar_t ini[MAX_PATH * 2], env[8];
        _snwprintf(ini, MAX_PATH * 2 - 1, L"%ls\\StrawberryRE.ini", gamedir);
        ini[MAX_PATH * 2 - 1] = 0;
        boot.skip_logos = (int)GetPrivateProfileIntW(L"Original", L"SkipIntro", 0, ini) != 0;
        DWORD n = GetEnvironmentVariableW(L"STRAWBERRYRE_SKIPINTRO", env, 8);
        if (n && n < 8) boot.skip_logos = _wtoi(env) != 0;
        if (skip_intro >= 0) boot.skip_logos = skip_intro;
    }
    settings_load(gamedir, !shot && !animlog, size_set ? NULL : &rw, &rh, msaa_set ? NULL : &msaa,
                  vsync_set ? NULL : &vsync, &start_full);
    if (smooth < 0) smooth = !shot && g_set.smooth;
    settings_hud(hud_layout, hud_size);
    texpack_open(mods && !animlog ? gamedir : NULL);
    /* App+0xc0 and App+0xc4: the progress and the save object outlive the level too */
    SaveProgress keep_game;
    SaveFile keep_save;
    int keep_from = 16;
    static Menu keep_menu;   /* the menu code's globals ([0x4cb994], the pulse, the panel's clocks and sparkles) */
    int have_keep_menu = 0;
    memset(&keep_game, 0, sizeof keep_game);
    memset(&keep_save, 0, sizeof keep_save);
    /* game.sav: --save, else <game>\saves\game.sav (the original's is game.sav in its own folder) */
    wchar_t save_path[MAX_PATH * 2];
    if (save_opt) wcsncpy(save_path, save_opt, MAX_PATH * 2 - 1);
    else _snwprintf(save_path, MAX_PATH * 2 - 1, L"%ls\\saves\\game.sav", gamedir);
    save_path[MAX_PATH * 2 - 1] = 0;
    const int interactive = !shot && !animlog && !(live_end > 0) && !menu_sync && !menu_raw && !npress && !npad_press;
    int lost = 0;   /* the graphics device stopped while someone played */
    if (!save_opt && interactive && save_check(save_path) != 0) {
        wchar_t orig_save[MAX_PATH * 2];
        _snwprintf(orig_save, MAX_PATH * 2 - 1, L"%ls\\game.sav", gamedir);
        orig_save[MAX_PATH * 2 - 1] = 0;
        SaveFile imp;
        if (save_check(orig_save) == 0 && save_read(&imp, orig_save)) {
            int used = 0;
            for (int k = 0; k < SAVE_SLOTS; k++)
                if (!save_slot_free(&imp.slot[k])) used++;
            wchar_t q[512];
            _snwprintf(q, 511,
                       L"Found progress from the original game (%d used %ls) in:\n%ls\n\n"
                       L"Copy it into StrawberryRE's saves\\game.sav? (The original file is not changed.)",
                       used, used == 1 ? L"slot" : L"slots", orig_save);
            q[511] = 0;
            if (MessageBoxW(NULL, q, L"StrawberryRE", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                if (save_write(&imp, save_path)) say(L"imported original save into %ls\n", save_path);
                else say_err(L"%ls: cannot copy original save\n", save_path);
            }
        }
    }
    Press press_ui[MAX_PRESS];       /* --press and --pad-press as the window's frames take them: the menus, the pause key */
    PadPress pad_ui[MAX_PRESS];
    memcpy(press_ui, press, sizeof press_ui);
    memcpy(pad_ui, pad_press, sizeof pad_ui);
    World w;
next_level:
    memset(&w, 0, sizeof w);
    w.fdt = 0.01f;
    w.clock = -1.0f;   /* the VM's time stands in for the original's clock (frame_now) */
    {
        static ParticlePool g_part;
        w.part = &g_part;   /* the pool's lists are emptied with the level (0x48d610 from 0x4879b0, in LoadLevel at 0x40679d) */
        part_clear(w.part);
        w.part->host = (PartHost){ &w, ph_obj_pos, ph_outfit, ph_img_w, ph_shake, ph_obj_seen, ph_frozen, ph_launch,
                                   ph_jet, wh_eye, ph_obj_d2, ph_marker1, ph_spr_flash, ph_power, ph_her_pos,
                                   ph_her_node, ph_view2, ph_cam_f, ph_bird_lvl, ph_screen, ph_clock, ph_sound,
                                   ph_twist };
        static int once;
        if (!once) g_part.blot.snd_at = -1.0f, once = 1;   /* [0x4d231c]'s -1, kept by the process, not the level */
        g_nglow = g_npick = 0;
    }
    w.between = smooth, w.bt_tick = -1, w.bt_a = 1;
    w.keys = keep_bind;   /* the tables are reset as the level starts (0x484060 from 0x4069f5): all 0 */
    w.cam.fov = 70;   /* until the window's camera sets it: --anim-log has none */
    w.cam.c[0][0] = w.cam.c[1][1] = w.cam.c[2][2] = 1;
    w.sky = -1;
    w.outfit = -1;   /* the player's +0xba4 from her ctor */
    w.player_slot = -1;
    memset(&w.ride, 0, sizeof w.ride);
    for (int k = 0; k < 20; k++) w.smp[k] = -1;   /* 0x4711b0 from the load 0x406a20 */
    memset(w.vip, 0, sizeof w.vip);
    memset(&w.forks, 0, sizeof w.forks);
    tools_init(&w.tools);
    w.cam_stick = 1;   /* 0x44b7b2, from the level's start (0x44b760) */
    w.cam_stick_log = 0xff;
    cam_init(&w.camera);   /* 0x40bed0 from the level's load (0x406a20): every holder, the free one selected */
    w.game_cam = !cam;
    /* 0x4509c9: tool 0 when the difficulty App+0x3f4 is 0 and the level index App+0x3f0 is at most 2 (Level_01,
     * MG_01, Level_02; VM.md 9.1); --early-save forces it */
    w.early_save = early_save || (difficulty <= 0 && (!_wcsicmp(level, L"Level_01") || !_wcsicmp(level, L"MG_01") ||
                                                      !_wcsicmp(level, L"Level_02")));
    w.npc_speed = npc_speed;
    w.difficulty = difficulty;
    {   /* the level index App+0x3f0: the slot of the level table 0x4c585c (VM.md 9.1) */
        static const wchar_t *const order[] = { L"Level_01", L"MG_01", L"Level_02", L"MG_02", L"Level_03", L"MG_03",
                                                L"Level_04", L"Level_05", L"MG_04", L"Level_06", L"MG_05", L"Level_07",
                                                L"MG_06", L"Level_08", L"Garden" };
        int index = 15;   /* LvlMenu: 15..17 */
        for (int k = 0; k < (int)(sizeof order / sizeof order[0]); k++)
            if (!_wcsicmp(level, order[k])) index = k;
        voice_init(&w.voice, lang, index);
        w.level_index = index;
        /* a request's page (mode 0, page 0x20); the command line's level as tools/vmtrace.py's warp starts it, the
         * level select's (1, 1) for the Garden, MG_01 and MG_06, else (0, 0x20) */
        w.page20 = req_level >= 0 ? menu_page_set && menu_page == 0x20
                                  : index < 15 && index != 1 && index != 12 && index != 14;
        w.camera.level = index;
    }
    {   /* MainInit 0x403ca0: StrawData\common.<ext>, the extension of the language (App+0x184) */
        static const wchar_t *const ext[] = { L"fra", L"eng", L"dan", L"nor" };
        wchar_t bp[MAX_PATH * 2];
        char berr[256];
        _snwprintf(bp, MAX_PATH * 2 - 1, L"%ls\\StrawData\\common.%ls", gamedir, ext[lang]);
        bp[MAX_PATH * 2 - 1] = 0;
        if (text_bank_load(bp, &w.bank, berr, sizeof berr)) {
            say_err(L"%ls: %hs; no text\n", bp, berr);
            if (lang != VOICE_ENG) {   /* only the installed language's bank may be there */
                _snwprintf(bp, MAX_PATH * 2 - 1, L"%ls\\StrawData\\common.eng", gamedir);
                if (!text_bank_load(bp, &w.bank, berr, sizeof berr)) say_err(L"%ls used instead\n", bp);
            }
        }
        if (w.bank.have_font) {
            w.have_text = 1;
            text_font_init(&w.font, &w.bank, (float)rw, (float)rh);
            textbox_init(&w.box);
            gametext_hints_init(&w.hints);
            w.cfg = g_set.cfg;
            hud_init(&w.hud);
            w.hud_clock[0] = hud_clock[0], w.hud_clock[1] = hud_clock[1];
            w.voice.box = &w.box;
            w.voice.font = &w.font;
            settings_list(&w.q2d, rw, rh);
        }
    }
    if (w.have_text && w.level_index == 15) {   /* LvlMenu: the menus (src/menu.c) and the level's bank */
        char berr[256];
        wchar_t path0[MAX_PATH * 2];
        _snwprintf(path0, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.rck", gamedir, level, level);
        path0[MAX_PATH * 2 - 1] = 0;
        if (text_bank_load_level(path0, &w.lbank, berr, sizeof berr)) say_err(L"%ls: %hs; no pictures\n", path0, berr);
        w.lbank.tex_base = TEXT_TEX_LEVEL;
        menu_init(&w.menu, lang, req_level >= 0 ? req_level : menu_page == 0x24 ? 15 : 16);
        menu_keep(&w.menu, have_vol ? keep_vol : NULL, &keep_game, &keep_save, keep_from, difficulty, save_path);
        if (have_keep_menu) menu_keep_globals(&w.menu, &keep_menu);
        if (!menu_sync && !menu_raw) menu_settings(&w.menu, &g_set.s);   /* a comparison has the original's items */
        w.menu.hud = &w.hud;   /* the dashboard's particles, shared */
        if (menu_page < 0 || menu_page >= MENU_PAGES || !w.menu.page[menu_page].ported) {
            say_err(L"--menu-page 0x%x: no such page (0x00..0x2d)\n", menu_page);
            return 1;
        }
        /* LoadLevel's fade from black, frozen while a menu runs; the language page is level 15 (the boot, 0x402129),
         * the others level 16 (its confirm: RequestLevel(16, 0, page 1), 0x408f71), which LoadLevel gives none
         * (0x4068f0: App+0xe4 == 16) */
        if (menu_page == 0x24) menu_level_fade(&w.menu, 0);
        /* the slot pages come after page 0xc or 0xf, which read game.sav */
        if (menu_page == 0x03 || menu_page == 0x04) save_read(&w.menu.save, save_path);
        /* --slot I: game.sav's slot I loaded as page 3's confirm loads it (0x408486), for the pages after it */
        if (slot_opt >= 0 && slot_opt < SAVE_SLOTS && req_level < 0 && save_read(&w.menu.save, save_path)) {
            w.menu.game = w.menu.save.slot[slot_opt];
            w.menu.difficulty = w.menu.game.difficulty;
            w.menu.vol[1] = w.menu.save.music[slot_opt] ? w.menu.save.music[slot_opt] : 1;
            w.menu.vol[0] = w.menu.save.sfx[slot_opt];
        }
        /* --menu-from: the page before it (the manager's +0xb8), which some pages' enters look at (0x1d, 0x1e, 0x1a) */
        if (menu_from >= 0 && menu_from < MENU_PAGES) w.menu.cur = menu_from;
        menu_goto(&w.menu, menu_page);
        if (menu_page == 0x29) menu_recipe(&w.menu, 0);   /* page 0x28's first recipe (App::StateMachine 0x4086a2) */
        w.have_menu = 1;
        if (menu_sync && !(menu_synced = !menu_read_sync(&w.menu, menu_sync)))
            say_err(L"%ls: no \"menu\" line\n", menu_sync);
        if (menu_synced && !menu_raw) {   /* the original's shot is taken once its page has settled: run its intro first */
            TextList scratch = { 0 };
            scratch.sw = w.q2d.sw, scratch.sh = w.q2d.sh, scratch.layout = w.q2d.layout;
            for (int k = 0; k < 300; k++) {
                text_begin(&scratch);
                menu_frame(&w.menu, &scratch, &w.font, &w.bank, &w.lbank, 1.0f / 60, 0);
            }
            free(scratch.q);
        }
    }
    if (w.have_text && w.level_index != 15) {   /* a story level: the pause page and the pages it opens */
        menu_init(&w.menu, lang, w.level_index);
        menu_keep(&w.menu, have_vol ? keep_vol : NULL, &keep_game, &keep_save, keep_from, difficulty, save_path);
        if (have_keep_menu) menu_keep_globals(&w.menu, &keep_menu);
        if (!menu_sync && !menu_raw) menu_settings(&w.menu, &g_set.s);
        w.menu.hud = &w.hud;   /* the dashboard's particles, shared */
        menu_clear(&w.menu);
        menu_level_fade(&w.menu, 0);   /* LoadLevel 0x4068fa: 0x401e20(1, black) */
        w.in_game = 1;
        if (menu_page_set) {
            /* the pause page and its pages; App::NextLevel's 0x20; the level's end's 0x21, 0x2b and the save pages;
             * App::Frame's 0x1b when the pad goes (0x4040bc: never on the PC) */
            if (menu_page != 0x1a && menu_page != 0x1b && menu_page != 0x1d && menu_page != 0x1e && menu_page != 0x20 &&
                menu_page != 0x21 && !(menu_page >= 0x2b && menu_page <= 0x2d) && !(menu_page >= 0x06 && menu_page <= 0x0d)) {
                say_err(L"--menu-page 0x%x: in a game only 0x06..0x0d, 0x1a, 0x1b, 0x1d, 0x1e, 0x20, 0x21 and 0x2b..0x2d\n",
                        menu_page);
                return 1;
            }
            /* 0x407fa0 from App::Frame's pause key (no page before), or --menu-from's page */
            if (menu_from >= 0 && menu_from < MENU_PAGES) w.menu.cur = menu_from;
            if (menu_page == 0x1d || menu_page >= 0x2c) w.menu.back = 0x1a;   /* App+0xe0 (0x408dc4) */
            menu_goto(&w.menu, menu_page);
            w.paused = 1;
        }
    }
    if (menu_raw && menu_read_raw(&raw, &raw_page, &raw_dt, menu_raw)) {
        say_err(L"%ls: no \"menuraw\" line\n", menu_raw);
        return 1;
    }
    if (menu_raw && raw_page != w.menu.cur) {
        say_err(L"%ls: page 0x%x, not --menu-page's 0x%x\n", menu_raw, raw_page, w.menu.cur);
        return 1;
    }
    if (animlog && !(w.animlog = _wfopen(animlog, L"w"))) {
        say_err(L"%ls: cannot write\n", animlog);
        return 1;
    }
    if (w.have_text && w.level_index != 15) {   /* 0x406d80: the level's bank, its sounds (bank 1) */
        char berr[256];
        wchar_t path0[MAX_PATH * 2];
        _snwprintf(path0, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.rck", gamedir, level, level);
        path0[MAX_PATH * 2 - 1] = 0;
        if (text_bank_load_level(path0, &w.lbank, berr, sizeof berr)) say_err(L"%ls: %hs; no level sounds\n", path0, berr);
        w.lbank.tex_base = TEXT_TEX_LEVEL;
    }
    {   /* the sound manager (App+0x54, docs/SOUND.md): once; the banks are the level's. LoadLevel resets the music
         * director and asks for the level's music (0x40697f, 0x456ce0(1)); the language page after the logos has none
         * (docs/VIDEO.md §3) */
        static int snd_started;
        static const char *const vdir[4] = { "Fra", "Eng", "Dan", "Nor" };
        if (!snd_started) {
            wchar_t sd[MAX_PATH * 2];
            _snwprintf(sd, MAX_PATH * 2 - 1, L"%ls\\StrawData", gamedir);
            sd[MAX_PATH * 2 - 1] = 0;
            snd_init(sd, vdir[lang & 3], !mute && !w.animlog);
            snd_started = 1;
            if (!w.animlog) say(L"sound: %ls\n", snd_output() ? L"WASAPI, 48 kHz stereo" : L"no output (silent)");
            if (sound_wav && snd_output() && audio_record(sound_wav)) say_err(L"%ls: cannot write\n", sound_wav);
            if (sound_log && !w.animlog && !(slog = _wfopen(sound_log, L"w"))) say_err(L"%ls: cannot write\n", sound_log);
        }
        snd_set_lang(vdir[lang & 3]);   /* after the language page, its voices and title music */
        snd_set_log(w.animlog ? w.animlog : slog);
        g_sndw = &w;
        snd_set_obj_slot(snd_obj_slot);
        snd_set_banks(w.have_text ? &w.bank : NULL, w.lbank.data ? &w.lbank : NULL);
        if (w.have_text) snd_volumes(w.menu.vol[0], w.menu.vol[1]);
        snd_mode(w.in_game && !w.paused);
        snd_amb_reset();   /* the level's objects: 0x45b970 */
        snd_director_reset();
        snd_director(1);
    }
    if (wallrep && !(w.wallrep = _wfopen(wallrep, L"r"))) {
        say_err(L"%ls: cannot read\n", wallrep);
        return 1;
    }
    w.setpos_t = setpos_t;
    w.send_t = send_t, w.send_msg = send_msg;
    memcpy(w.list_log, list_log, sizeof list_log);
    w.nlist_log = nlist_log;
    w.feed_log = feed_log;
    memcpy(w.soft_log, soft_log, sizeof soft_log);
    w.nsoft_log = nsoft_log;
    w.ride_log = ride_log;
    w.cam_logx = cam_logx;
    w.npc_logx = npc_logx;
    w.tool_logx = tool_logx;
    g_facelogx = face_logx;
    g_diallogx = dial_logx;
    w.give_seeds = give_n;
    if (seeds_n >= 0) w.menu.game.seeds = seeds_n;   /* App+0xc0's +4: the Garden's count, its stands' price */
    if (character >= 0) w.menu.page[0x20].chr = character;
    w.tk_target = tank_target;
    if (tank_seeds && !(w.tk_seeds = _wfopen(tank_seeds, L"r"))) say_err(L"%ls: cannot read\n", tank_seeds);
    memcpy(w.setpos, setpos, sizeof setpos);
    memcpy(w.setpos_more_t, setpos_more_t, sizeof setpos_more_t);
    memcpy(w.setpos_more, setpos_more, sizeof setpos_more);
    w.nsetpos_more = nsetpos_more;
    if (vmgaps && vm_gaps_load(&w, vmgaps) < 0) {
        say_err(L"%ls: cannot read\n", vmgaps);
        return 1;
    }
    if (vmframes && vm_frames_load(&w, vmframes, vmframes_label) < 0) {
        say_err(L"%ls: cannot read\n", vmframes);
        return 1;
    }
    w.vf_reseed = vmframes_reseed;
    vmgaps = vmframes = NULL;   /* the command line's level only: the next level's VM starts over */
    if (whrep && wand_hud_replay_load(&w, whrep) < 0) {
        say_err(L"%ls: cannot read\n", whrep);
        return 1;
    }
    if (seedrep && !(w.seedrep = _wfopen(seedrep, L"r"))) {
        say_err(L"%ls: cannot read\n", seedrep);
        return 1;
    }
    if (rayrep && !(w.rayrep = _wfopen(rayrep, L"r"))) {
        say_err(L"%ls: cannot read\n", rayrep);
        return 1;
    }
    wchar_t path[MAX_PATH * 2];
    char err[512];
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.mat", gamedir, level, level);
    path[MAX_PATH * 2 - 1] = 0;
    if (mat_load(path, &w.mat, err, sizeof err)) {
        say_err(L"%ls: %hs\n", path, err);
        return 1;
    }
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.sts", gamedir, level, level);
    if (sts_load(path, &w.sts, err, sizeof err)) {
        say_err(L"%ls: %hs\n", path, err);
        mat_free(&w.mat);
        return 1;
    }
    /* the visibility data is optional too: without it every batch is drawn */
    if (use_vis) {
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.gel", gamedir, level, level);
        if (gel_load(path, &w.gel, err, sizeof err)) say_err(L"%ls: %hs; no culling\n", path, err);
        else if ((w.qplane[0] = w.qplane[2] = w.qplane[3] = 0, w.qplane[1] = 1,   /* 0x414b10 at the load (0x406a5d) */
                  !(w.floor_stamp = calloc(w.gel.npoly ? w.gel.npoly : 1, sizeof *w.floor_stamp))) ||
                 !(w.cell_stamp = calloc(w.gel.ncell ? w.gel.ncell : 1, sizeof *w.cell_stamp)) ||
                 !(w.wall_cell = calloc(w.gel.ncell ? w.gel.ncell : 1, sizeof *w.wall_cell))) {
            say_err(L"out of memory\n");
            return 1;
        } else {
            /* the objects per cell, for the floor under the player (floor_query) */
            _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.col", gamedir, level, level);
            if (col_load(path, &w.gel, err, sizeof err)) say_err(L"%ls: %hs; the floor is the world's only\n", path, err);
            _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.vis", gamedir, level, level);
            if (vis_load(path, &w.gel, &w.vis, err, sizeof err)) say_err(L"%ls: %hs; no culling\n", path, err);
            else if (w.gel.ngroup != w.sts.nbatch)
                say_err(L"%ls: %u .gel groups for %u .sts batches; no culling\n", path, w.gel.ngroup, w.sts.nbatch);
            else w.have_vis = 1;
        }
    }
    w.list = malloc(((w.sts.nbatch > w.gel.ngroup ? w.sts.nbatch : w.gel.ngroup) + 1) * sizeof *w.list);
    if (!w.list) {
        say_err(L"out of memory\n");
        world_free(NULL, &w);
        return 1;
    }
    /* the models are optional: a level without them still shows its world. The .ins is also where the visibility
     * script's instances stand. --no-models / --only only stop drawing them: the level's code and the classes still
     * run on the instances, their clocks and poses */
    int have_ins = 0;
    {
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.ins", gamedir, level, level);
        if (ins_load(path, &w.ins, err, sizeof err)) {
            say_err(L"%ls: %hs; no models\n", path, err);
            show_models = 0;
        } else
            have_ins = 1;
    }
    if (have_ins) {
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.hsm", gamedir, level, level);
        if (hsm_load(path, &w.hsm, err, sizeof err)) {
            say_err(L"%ls: %hs; no models\n", path, err);
            show_models = 0;
        } else if (w.hsm.nobj != w.ins.nmodel)
            say_err(L"%ls: %u objects for %u .ins models\n", path, w.hsm.nobj, w.ins.nmodel);
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.mb2", gamedir, level, level);
        if (mb2_load(path, &w.names, err, sizeof err)) say_err(L"%ls: %hs; node names unknown\n", path, err);
        if (anim_setup(&w)) {
            say_err(L"out of memory\n");
            world_free(NULL, &w);
            return 1;
        }
    }
    w.gamedir = gamedir;
    w.level = level;
    {   /* the .lit: only its light count matters (0x41f880, then 0x406ef0 moves every light) */
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.lit", gamedir, level, level);
        size_t n = 0;
        unsigned char *lit = level_read_file(path, &n, err, sizeof err);
        if (lit && n >= 8) memcpy(&w.nlight, lit + 4, 4);
        free(lit);
        w.light[0] = w.light[1] = w.light[2] = 100000;
        w.light_range = sqrtf(6.75e10f);
        w.light_fixed = !_wcsicmp(level, L"MG_02");
    }
    if (have_ins && obj_setup(&w)) {   /* before the level's code: its init shows, hides and relinks objects */
        say_err(L"out of memory\n");
        world_free(NULL, &w);
        return 1;
    }
    g_facelog = w.animlog;
    g_obj0 = (uintptr_t)w.obj;

    /* the camera: given, or at a corner of the world above the ground, looking at its middle. Set before the level's
     * code runs: --time's ticks place the dialogue cards in front of it */
    float eye[3], yaw, pitch, size = 0;
    for (int k = 0; k < 3; k++) size += (w.sts.hi[k] - w.sts.lo[k]) * (w.sts.hi[k] - w.sts.lo[k]);
    size = sqrtf(size);
    if (!cam || parse_cam(cam, eye, &yaw, &pitch)) {
        if (cam) say_err(L"--cam %ls: use X,Y,Z,YAW,PITCH (degrees); ignored\n", cam);
        float mid[3];
        for (int k = 0; k < 3; k++) mid[k] = (w.sts.lo[k] + w.sts.hi[k]) / 2;
        eye[0] = w.sts.lo[0];
        eye[1] = w.sts.hi[1];
        eye[2] = w.sts.lo[2];
        float dx = mid[0] - eye[0], dy = mid[1] - eye[1], dz = mid[2] - eye[2];
        yaw = atan2f(dx, dz);
        pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
    }
    cam_object(&w.cam, eye, yaw, pitch, fov);
    memcpy(w.pre_eye, have_vispos ? vispos : eye, sizeof w.pre_eye);   /* the preroll's lists (tick_list) */
    w.pre_eye_fixed = have_vispos;
    Script sc;
    memset(&sc, 0, sizeof sc);
    if (have_ins) {
        if (script_start(&w, &sc, gamedir, level, difficulty))
            say_err(L"%ls: the level's code could not be run: no animation%ls\n", level,
                    w.have_vis ? L", each group is seen from itself only" : L"");
        else {
            w.preroll = 1;
            w.press = press, w.npress = npress;   /* --press in the ticks of --time */
            w.pad_press = pad_press, w.npad_press = npad_press;
            script_run(&w, &sc, VM_FIRST_JUMP + 1);   /* the first ticks (0, 10, 11) open the visibility pairs */
            if (w.have_vis)
                say(L"%ls: %u .gel groups, %u sectors; the level's code opens %d group pairs\n", level, w.gel.ngroup,
                    w.gel.nsect, sc.vis_applied);
            while (sc.vm->time < (int32_t)(pre_time * 100)) script_run(&w, &sc, (int32_t)(pre_time * 100));
            w.preroll = 0;
        }
    }
    for (int k = 0; k < npress; k++) press_ui[k].fired |= press[k].fired;   /* the window's own (below) */
    for (int k = 0; k < npad_press; k++) pad_ui[k].fired |= pad_press[k].fired;
    w.press_vm = press_vm;
    if (w.animlog && !(live_end > 0)) {   /* --anim-log: the level's code and the classes only, no window */
        /* the rand() stream's state at the end (srand(1) at the level's load: tools/randcount.py's draws in as many
         * seconds are the LCG's steps from 1 to it) */
        fprintf(w.animlog, "RANDEND %d seed=%u\n", sc.vm ? sc.vm->time : 0, crt_rand_seed());
        fclose(w.animlog);
        w.animlog = NULL;
        g_facelog = NULL;
        if (w.wallrep) fclose(w.wallrep);
        if (w.rayrep) fclose(w.rayrep);
        if (w.seedrep) fclose(w.seedrep);
        free(w.whrep);
        say(L"%ls written (%.2f s of the level's code)\n", animlog, sc.vm ? sc.vm->time * 0.01f : 0);
        script_free(&sc);
        snd_shutdown();
        world_free(NULL, &w);
        return 0;
    }
    int32_t tick0 = sc.vm ? sc.vm->time : 0;   /* the viewer's clock starts there */

    if (!dev) {
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"StrawberryREView";
    RegisterClassExW(&wc);
    RECT r = { 0, 0, rw, rh };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"StrawberryRE", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!hwnd) {
        say_err(L"cannot create the window\n");
        script_free(&sc);
        world_free(NULL, &w);
        return 1;
    }
    RhiDesc rd = { (RhiBackend)(renderer < 0 ? g_set.renderer : renderer), hwnd, rw, rh, vsync && !shot, msaa, debug };
    dev = rhi_create(&rd);
    if (!dev && renderer < 0 && rd.backend != RHI_BACKEND_AUTO) {   /* the file names one that this machine has not */
        say_err(L"graphics.ini's renderer does not start: %hs\n", rhi_error());
        rd.backend = RHI_BACKEND_AUTO;
        dev = rhi_create(&rd);
    }
    if (!dev) {
        say_err(L"no renderer: %hs\n", rhi_error());
        DestroyWindow(hwnd);
        script_free(&sc);
        world_free(NULL, &w);
        return 1;
    }
    memset(&ui, 0, sizeof ui);
    ui.dev = dev;
    ui.focused = 1;
    ShowWindow(hwnd, SW_SHOWNORMAL);
    if (fullscreen) {   /* with --shot it still works: the picture is read from the off-screen target */
        ui.exclusive = 1;
        RECT fr;
        if (rhi_set_fullscreen(dev, 1)) say_err(L"%hs; staying in a window\n", rhi_error());
        else if (GetClientRect(hwnd, &fr))
            say(L"exclusive full screen, %ldx%ld\n", fr.right - fr.left, fr.bottom - fr.top);
    } else if (start_full)
        toggle_borderless(hwnd);   /* graphics.ini's */
    settings_start(hwnd, rw, rh, msaa, vsync);
    pixels = malloc((size_t)rw * rh * 4);
    }
    if (world_upload(dev, &w)) {
        say_err(L"upload failed: %hs\n", rhi_error());
        script_free(&sc);
        world_free(dev, &w);
        rhi_destroy(dev);
        DestroyWindow(hwnd);
        return 1;
    }
    /* the scrolling backdrop, on the levels whose sky material is layered (0x433430) */
    Parallax *px = w.sky >= 0 ? malloc(sizeof *px) : NULL;
    if (px && !px_init(px, &w.mat.mat[w.sky], w.mat.frame)) free(px), px = NULL;
    uint64_t nsub = 0, ntri = 0;
    for (uint32_t i = 0; i < w.sts.nbatch; i++) {
        nsub += w.sts.batch[i].nsub;
        ntri += w.sts.batch[i].nindex / 3;
    }
    say(L"%ls: %u batches, %llu subs, %llu triangles, %u materials; %hs\n", level, w.sts.nbatch,
        (unsigned long long)nsub, (unsigned long long)ntri, w.mat.nmat, rhi_backend_name(dev));
    if (show_models) {
        uint64_t ninst = 0, nmesh = 0, npack = 0, mtri = 0;
        for (uint32_t i = 0; i < w.ins.nmodel; i++) ninst += w.ins.model[i].ninst;
        for (uint32_t i = 0; i < w.hsm.nobj; i++)
            if (!w.hsm.obj[i].skip) nmesh++, npack += w.hsm.obj[i].npack, mtri += w.hsm.obj[i].ntri;
        say(L"%ls: %u models, %llu instances, %llu meshes, %llu packs, %llu mesh triangles\n", level, w.ins.nmodel,
            (unsigned long long)ninst, (unsigned long long)nmesh, (unsigned long long)npack,
            (unsigned long long)mtri);
    }
    float speed = size / 20;   /* world units (cm) a second */

    LARGE_INTEGER freq, t0, last;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    last = t0;
    int frame = 0, fps_frames = 0, focus_paused = 0;
    const int dev_cam = dev_keys || debug || cam != NULL;
    long long nloop = 0;   /* --frame-rate: the frames so far */
    double fps_t = 0, t_prev = 0, pause_acc = 0;   /* the wall time paused: the game clock is t - pause_acc */
    w.boot = &boot;
    /* the boot (App's ctor: App+0 = 2, App+0xf4 = 0): the logos before LvlMenu's language page, when --view starts
     * there as the game does; not for the checks that go to a page or shoot at once */
    if (req_level < 0 && w.level_index == 15 && !menu_page_set && !menu_raw && !menu_sync && !w.animlog &&
        !(shot && shot_at <= 0))
        boot.on = 1, boot.sub = 0, boot.idx = 0;
    ui.released = 0;
    while (!ui.quit) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (ui.quit) break;
        if (rhi_lost(dev)) {   /* nothing more can be drawn: said at the end, once the window is gone */
            say_err(L"%hs\n", rhi_error());
            lost = interactive, rc = 1;
            ui.quit = 1;
            break;
        }
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double t = (double)(now.QuadPart - t0.QuadPart) / freq.QuadPart;
        float dt = (float)((double)(now.QuadPart - last.QuadPart) / freq.QuadPart);
        last = now;
        if (sim_fps > 0) t = (double)nloop++ / sim_fps, dt = (float)(1 / sim_fps);
        if (dt > 0.1f) dt = 0.1f;
        run_t += dt;
        w.run_t = run_t;
        int released = ui.released;
        ui.released = 0;
        int esc = ui.esc_hit;
        ui.esc_hit = 0;
        if (interactive && !ui.focused) {
            if (!focus_paused) {
                focus_paused = 1;
                snd_mode(0);
                if (!w.have_text || w.menu.vol[1] > 0) snd_music_pause(0);
                if (boot.on) video_pause(boot.v, 1);
            }
            pause_acc += t - t_prev;
            t_prev = t;
            snd_frame(dt);   /* as under the pause page: the game's voices, the loops too, fade out */
            rhi_present(dev);
            Sleep(16);
            continue;
        }
        if (focus_paused) {
            focus_paused = 0;
            if (w.in_game && !w.paused) snd_resume_voice(), snd_mode(1);
            if (!w.have_text || w.menu.vol[1] > 0) snd_music_resume(0);
            if (boot.on) video_pause(boot.v, 0);
            QueryPerformanceCounter(&last);
            t_prev = t;
        }
        /* the game controller, read only while the window has the focus (the original's pads are read in every frame
         * too, whatever general.cfg's controller mode: 0x404b30) */
        PadX gp;
        memset(&gp, 0, sizeof gp);
        if (live_end > 0) {   /* --live: --press and --pad-press alone, whoever is at the keyboard */
            memset(ui.dik, 0, sizeof ui.dik), memset(ui.hit, 0, sizeof ui.hit), memset(ui.keys, 0, sizeof ui.keys);
            released = 0;
        }
        int pad_on = use_pad && !(live_end > 0) && GetForegroundWindow() == hwnd && pad_poll(&gp, run_t);
        if (pad_on && !had_pad) say(L"game controller found\n"), had_pad = 1;
        w.live_pad = gp, w.live_pad_on = pad_on;   /* the ticks add --pad-press themselves (tick_input) */
        pad_on |= pad_press_state(pad_ui, npad_press,
                                  !press_vm ? run_t : w.in_game && sc.vm && !boot.on ? sc.vm->time * 0.01 : -1, &gp);
        if (pad_was & ~gp.buttons) released++;   /* a video is skipped by a button let go, as by a key */
        pad_was = gp.buttons;
        if (boot.on) {   /* App+0 = 2: App::Frame 0x402224 runs App::BootStep alone; the level's clock stands */
            if (esc && !vk_bound(&w.keys, VK_ESCAPE)) released++;
            for (; next_press < npress && press[next_press].at <= run_t; next_press++) {   /* --press: a key let go */
                released++;
                say(L"--press: key %d at %.2f s (a video's frame)\n", press[next_press].code, run_t);
            }
            boot_step(&boot, &w, gamedir, released);
            pause_acc += t - t_prev;
            t_prev = t;
            boot_draw(&boot, dev, rw, rh);
            if (shot && shot_at > 0 && run_t >= shot_at) {   /* --shot-at in a video */
                if (!pixels || rhi_read_pixels(dev, pixels) || write_png(shot, pixels, rw, rh)) rc = 1;
                else say(L"%ls written\n", shot);
                ui.quit = 1;
            }
            rhi_present(dev);
            continue;
        }

        /* App's input frame 0x403e90 (docs/INPUT.md): each table's 0x484090 with the frame's dt, the keyboard's keys
         * through the settings' two key tables (0x404b30 -> 0x404850), Return let go in the menus (App+0 = 0:
         * 0x4040c1) as the confirm 6, the pause key (below), the key sequences 0x404120, then 0x4840c0. The menus
         * and the game read the table after it: Input::Pressed (0x484210) and 0x4841d0 as MENU_KEY bits */
        w.frame_dt = dt;
        w.menu_keys = 0;
        w.menu.held = 0;
        g_set.s.has_pad = pad_on;
        g_set.s.full = is_full();
        int waiting = g_set.s.wait;
        if (waiting || g_set.pad_hold) settings_wait(&w, &keep_bind, &gp);
        if (waiting || g_set.pad_hold) memset(&w.live_pad, 0, sizeof w.live_pad), w.live_pad_on = 0;
        {
            static uint8_t was[256];
            input_begin(&w.uin, dt);
            if (pad_on) pad_input(&w, &w.uin, &gp);   /* 0x404b30: the pads, then the keyboard */
            input_keyboard(&w.uin, &w.keys, ui.dik);
            if (!(w.in_game && !w.paused) && was[0x1c] && !ui.dik[0x1c]) input_set(&w.uin, ACT_JUMP, 1.0f);
            memcpy(was, ui.dik, sizeof was);
            /* --press-vm: the level's VM time, as tools/vmtrace.py --keys-vm reads it (before this frame's ticks) */
            double pt = !press_vm ? run_t : w.in_game && sc.vm ? sc.vm->time * 0.01 : -1;
            for (; next_press < npress && press[next_press].at <= pt; next_press++)
                say(L"--press: key %d at %.2f s\n", press[next_press].code, pt);
            for (int k = 0; k < next_press; k++)   /* down the frame it comes, or from S to S + D */
                if (press[k].hold > 0 ? pt < press[k].at + press[k].hold : !press_ui[k].fired)
                    press_set(&w, &w.uin, press[k].code), press_ui[k].fired = 1;
            for (int k = 0; k < 12; k++) {
                if (input_pressed(&w.uin, k)) w.menu_keys |= MENU_KEY(k);
                if (input_active(&w.uin, k)) w.menu.held |= MENU_KEY(k);
            }
        }
        if (waiting) w.menu_keys = 0, w.menu.held = 0;
        if (esc && !waiting && !vk_bound(&w.keys, VK_ESCAPE)) {
            if (w.in_game && !w.paused) {
                if (!w.vm11 && !w.voice.starting) w.menu_keys |= MENU_KEY(0xb);
            } else if (w.have_menu || w.paused) {
                w.menu_keys |= menu_escape(&w.menu);
            } else if (!w.have_text) {
                ui.quit = 1;
            }
        }
        if (w.have_menu || w.in_game) {
            if (frame == 2 && menu_synced) {   /* the original's values, with the dt of its frame */
                w.menu.sync = 3 | (w.menu.sync_st >= 0 && w.menu.sync_page == 1 ? 4 : 0) |
                              (w.menu.sync_st >= 0 && (w.menu.sync_page == 0x25 || w.menu.sync_page == 0x29) ? 8 : 0);
                if (w.menu.sync_dt > 0) w.frame_dt = w.menu.sync_dt;
            }
            if (frame == 2 && menu_raw) {   /* the original's state before its shot frame's update, and its dt */
                menu_set_raw(&w.menu, &raw);
                w.frame_dt = raw_dt;
            }
        }
        /* App::Frame 0x403fd1, before the state's frame: the pause key (0xb) in a game (App+0 = 1) opens page 0x1a
         * (0x407fa0, App+0 = 0) unless the VM's +0x11 (message 1195) is set or a voice line is starting (0x44bad0) */
        if (w.in_game && !w.paused && (w.menu_keys & MENU_KEY(0xb)) && !w.vm11 && !w.voice.starting) {
            menu_goto(&w.menu, 0x1a);
            w.paused = 1;
            say(L"pause (page 0x1a) at %.2f s of the level's code\n", sc.vm ? sc.vm->time * 0.01f : 0);
        }
        cheats(&w);          /* 0x4040e6 */
        input_end(&w.uin);   /* 0x4040f4 */
        const int stands = !sc.vm || (w.paused && menu_stops_world(&w.menu));   /* no tick in this frame */
        if (stands) {   /* the game's table follows the menus': a key held as the page closes is held in the game's */
            w.in = w.uin;
            memset(ui.hit, 0, sizeof ui.hit);
            for (int k = 0; k < npress; k++) press[k].fired |= press_ui[k].fired;
            for (int k = 0; k < npad_press; k++) pad_press[k].fired |= pad_ui[k].fired;
        }
        for (int k = 0; k < 256; k++) w.live_down[k] = ui.dik[k], w.live_dik[k] = ui.dik[k] | ui.hit[k];
        w.live_used = 0;
        /* App+0x190 bit 8 while paused: the game's clock (+0x10) stands, the VM does not tick, the frame's dt is 0 */
        if (w.paused && menu_stops_world(&w.menu)) pause_acc += t - t_prev;
        else if (t - t_prev > 0.1) pause_acc += t - t_prev - 0.1;   /* a frame steps 0.1 s at most ([0x4bb240]): after a
                                                                      * stall the game goes on from where it stood */
        t_prev = t;
        double gt = t - pause_acc;
        {   /* the sound's frame: App+0 (0x401d60), the volumes, the listener (0x42de70) and the manager 0x42b380 */
            static int game = -1;
            int g = w.in_game && !w.paused;
            if (g != game) {
                if (g && game == 0) snd_resume_voice();   /* App::Frame 0x40222b */
                snd_mode(g);
                game = g;
            }
            if (w.have_text) snd_volumes(w.menu.vol[0], w.menu.vol[1]);
        }
        /* free camera: right drag or arrows to look (not in the menus), WASD to move, Q/E down/up, Shift faster, C
         * prints it */
        if (!w.have_menu && !w.paused) {
            yaw += (ui.keys[VK_RIGHT] - ui.keys[VK_LEFT]) * 1.5f * dt;
            pitch += (ui.keys[VK_UP] - ui.keys[VK_DOWN]) * 1.5f * dt;
        }
        yaw += ui.dyaw;
        pitch += ui.dpitch;
        ui.dyaw = ui.dpitch = 0;
        if (pitch > 1.55f) pitch = 1.55f;
        if (pitch < -1.55f) pitch = -1.55f;
        float sp = speed * dt * (ui.keys[VK_SHIFT] ? 5.0f : 1.0f);
        float fw = (float)(ui.keys['W'] - ui.keys['S']), st = (float)(ui.keys['D'] - ui.keys['A']),
              up = (float)(ui.keys['E'] - ui.keys['Q']);
        eye[0] += sp * (fw * cosf(pitch) * sinf(yaw) - st * cosf(yaw));   /* right = (-cos yaw, 0, sin yaw) */
        eye[1] += sp * (fw * sinf(pitch) + up);
        eye[2] += sp * (fw * cosf(pitch) * cosf(yaw) + st * sinf(yaw));
        if (dev_cam && ui.keys['C'] && !vk_bound(&w.keys, 'C')) {
            say(L"--cam %.0f,%.0f,%.0f,%.1f,%.1f\n", eye[0], eye[1], eye[2], yaw * 180 / 3.14159265f,
                pitch * 180 / 3.14159265f);
            ui.keys['C'] = 0;
        }
        if (dev_cam && ui.keys['G'] && !vk_bound(&w.keys, 'G')) {   /* the game camera on or off; off, the free camera starts where it was */
            w.game_cam = !w.game_cam;
            ui.keys['G'] = 0;
            say(L"game camera %ls\n", w.game_cam ? L"on" : L"off");
        }
        /* the frame's ticks, then the eye they left: the original's Game::Frame updates the cameras and the objects,
         * then draws them from that camera. Taking the eye before the ticks drew her a tick or two ahead of the
         * camera that follows her, and as 1 or 2 ticks of 0.01 s alternate at 60 Hz, she shook on screen (a
         * playtester's report, step 146). The ticks still read the camera object as the last frame left it */
        cam_object(&w.cam, eye, yaw, pitch, fov);
        if (!w.pre_eye_fixed) memcpy(w.pre_eye, eye, sizeof w.pre_eye);   /* the ticks' lists without the game camera */
        double ticks = gt * 100;
        int32_t tick = tick0 + (int32_t)ticks;
        if (live_end > 0 && tick > (int32_t)(live_end * 100 + 0.5)) tick = (int32_t)(live_end * 100 + 0.5);
        w.live = 1;
        script_run(&w, &sc, tick);
        w.live = 0;
        if (w.live_used) memset(ui.hit, 0, sizeof ui.hit);
        if (w.game_cam && cam_live(&w.camera)) {   /* camera 0's holder (src/camera.c): no roll, its fov across */
            const CamHolder *ch = cam_cur(&w.camera);
            CamAt at = { .ok = 1, .fov = ch->fov };
            memcpy(at.eye, ch->eye, sizeof at.eye);
            memcpy(at.f, ch->f, sizeof at.f);
            between_draw(&w, sc.vm ? sc.vm->time : -1, (float)(ticks - floor(ticks)), &at);
            memcpy(eye, at.eye, sizeof eye);
            yaw = atan2f(at.f[0], at.f[2]);
            pitch = asinf(at.f[1] > 1 ? 1 : at.f[1] < -1 ? -1 : at.f[1]);
            fov = 2 * atanf(tanf(at.fov * 3.14159265f / 360) * 0.75f) * 180 / 3.14159265f;
        } else {
            CamAt at = { 0 };
            between_draw(&w, sc.vm ? sc.vm->time : -1, (float)(ticks - floor(ticks)), &at);
            fov = fov_free;
        }

        /* near 6 cm as measured; the far plane covers the whole level (the original's is about 700 m) */
        w.aspect_hw = (float)rh / (float)rw;   /* [0x4ec378]+8 / +4, read by tool 3's HUD (0x48c4a0) */
        Mat4 v = view_matrix(eye, yaw, pitch), p = proj_matrix(fov * 3.14159265f / 180, (float)rw / rh, 6,
                                                               size * 2 > 70000 ? size * 2 : 70000);
        Mat4 vp = mul(&v, &p);

        int32_t vsect = -1, vfloor = -1;
        const float *vis_at = have_vispos ? vispos : eye;
        const VisEntry *ve = cull_world(&w, vis_at, &vsect, &vfloor, sc.vm ? sc.vm->time * 0.01f : 0, !w.lists);
        if (visdump && frame == 2) dump_vis(visdump, &w, vis_at, ve, vsect, vfloor);

        rhi_begin_frame(dev);
        rhi_clear(dev, RHI_CLEAR_COLOR | RHI_CLEAR_DEPTH | RHI_CLEAR_STENCIL, 0xFF8098B0u, 1, 0);
        rhi_set_constants(dev, 1, &vp, sizeof vp);
        cam_object(&w.cam, eye, yaw, pitch, fov);   /* this frame's eye, for the draw below and the next ticks */
        {
            float lr[3], lu[3], lf[3];
            camera_axes(yaw, pitch, lr, lu, lf);
            snd_listener(eye, lr, lu, lf);
            if (!w.animlog) snd_frame(dt);   /* else the ticks run it */
        }
        if (!w.lists) {   /* no tick has made one (no level's code) */
            CullView cv = { .vp = vp, .xs = p.m[0][0], .ys = p.m[1][1], .eye = eye, .frustum = 1,
                            .now = sc.vm ? sc.vm->time * 0.01f : 0 };
            obj_list(&w, ve, vfloor, &cv);
            npc_unlisted(&w);   /* after the frame's messages: 0x402640 drains them before 0x4147b0 */
        }
        w.hold = w.lists;   /* until draw_release: the draw leaves the ticks' state as it was */
        FILE *sd = skindump && frame == 2 ? _wfopen(skindump, L"w") : NULL;
        light_place(&w, eye, yaw, pitch);
        if (show_models) shadow_build(&w, sc.vm ? sc.vm->time * 0.01f : 0);   /* the shadows the frame's update built (0x429620) */
        /* 0x40adf0's two passes over the views (RENDER_STATES.md §2.1): the first draws the sky, the objects of the
         * renderer's slot 1, the world (0x4208b0(n, list, 1, 1): opaque, then blended) and the shadows; the second the
         * objects of slot 3, the instance pass on the parallax's list (0x434280), the blended world again
         * (0x4208b0(n, list, 0, 1)) and the instance pass on the renderer's lists 3..6 (0x425bd0) */
        if (show_sky) draw_sky(dev, &w, eye);
        if (show_models) draw_models(dev, &w, &vp, p.m[0][0], p.m[1][1], eye, gt, sc.vm ? sc.vm->time * 0.01f : 0, sd, 0);
        if (show_world) draw_world(dev, &w, gt, 0);
        if (show_world) draw_world(dev, &w, gt, 1);
        if (show_models)   /* at the end of the first pass, after the world and the objects of slot 1: their volumes
                            * test against that depth, and the darkening falls on those objects too */
            draw_shadows(dev, &w, &vp, rw, rh);
        if (show_models) draw_models(dev, &w, &vp, p.m[0][0], p.m[1][1], eye, gt, sc.vm ? sc.vm->time * 0.01f : 0, sd, 1);
        if (show_sky && px) {
            PxCamera pc;
            camera_axes(yaw, pitch, pc.right, pc.up, pc.fwd);
            for (int k = 0; k < 3; k++) pc.right[k] = -pc.right[k];   /* the camera object's right is up x forward */
            memcpy(pc.eye, eye, sizeof pc.eye);
            pc.fov = 2 * atanf(tanf(fov * 3.14159265f / 360) * rw / rh) * 180 / 3.14159265f;   /* across */
            pc.vw = (float)rw;
            pc.vh = (float)rh;
            if (frame == 0) {
                px_reset(px, &pc);
                for (int l = 0; l < npscroll; l++) px_set_scroll(px, (uint32_t)l, pscroll[l][0], pscroll[l][1], &pc);
            }
            px_build(px, &pc);
            if (pxdump && frame == 2) dump_parallax(pxdump, px);
            draw_parallax(dev, &w, px);
        }
        if (show_world) draw_world(dev, &w, gt, 1);
        draw_wand_hud(dev, &w, eye, yaw, pitch);
        g_blocks.n = 0;
        if (show_models) draw_models(dev, &w, &vp, p.m[0][0], p.m[1][1], eye, gt, sc.vm ? sc.vm->time * 0.01f : 0, sd, 2);
        draw_lists(dev, &w, eye, yaw, pitch);
        if (show_models) draw_models(dev, &w, &vp, p.m[0][0], p.m[1][1], eye, gt, sc.vm ? sc.vm->time * 0.01f : 0, sd, 4);
        if (show_models) {   /* 0x40b53f: the depth cleared to 1, then the list 0x4d62ec (slot 1 at 0x40b65e) */
            rhi_clear(dev, RHI_CLEAR_DEPTH, 0, 1, 0);
            draw_models(dev, &w, &vp, p.m[0][0], p.m[1][1], eye, gt, sc.vm ? sc.vm->time * 0.01f : 0, sd, 3);
        }
        if (sd) fclose(sd);
        if (objdump && frame == 2) dump_objs(objdump, &w, sc.vm ? sc.vm->time : 0);
        draw_release(&w);
        if (frame == 2) {   /* the original's clocks at its shot */
            if (w.hud_clock[0] >= 0) w.hud.spin_d = w.hud_clock[0];
            if (w.hud_clock[1] >= 0) w.hud.spin2_d = w.hud_clock[1];
        }
        int shoot = shot_at > 0 ? run_t >= shot_at && !ui.quit : frame == 2;
        w.frame_vp = vp, w.have_vp = 1;
        draw_2d(dev, &w, q2ddump && shoot ? q2ddump : NULL);
        if (shot_at > 0 && shoot) shot_at = -1;   /* once; the shot below quits */

        frame++;
        if ((shot && shoot) || ui.shot_key) {
            wchar_t name[MAX_PATH];
            if (shot) wcsncpy(name, shot, MAX_PATH - 1), name[MAX_PATH - 1] = 0;
            else _snwprintf(name, MAX_PATH - 1, L"view_%ls_%d.png", level, ++nshot), name[MAX_PATH - 1] = 0;
            ui.shot_key = 0;
            if (!pixels || rhi_read_pixels(dev, pixels) || write_png(name, pixels, rw, rh)) {
                say_err(L"%ls: cannot write the screenshot (%hs)\n", name, rhi_error());
                rc = 1;
            } else
                say(L"%ls written\n", name);
            if (shot) ui.quit = 1;
        }
        rhi_present(dev);
        if (live_end > 0 && sc.vm && sc.vm->time >= (int32_t)(live_end * 100 + 0.5)) {
            if (w.animlog) fprintf(w.animlog, "RANDEND %d seed=%u\n", sc.vm->time, crt_rand_seed());
            say(L"--live: %d frames, %.0f a second\n", frame, frame / ((double)(now.QuadPart - t0.QuadPart) / freq.QuadPart));
            ui.quit = 1;
        }
        if (g_set.s.changed) settings_apply(&w, hwnd, &keep_bind, &rw, &rh, &msaa, &vsync, &pixels);
        /* App::Frame 0x40234d, after the present: a request whose time is up changes level, or quits (level -1) */
        if (w.req.pending && w.req.t <= 0) break;

        fps_frames++;
        if (t - fps_t >= 0.5) {
            wchar_t title[256];
            wchar_t vs[96];
            if (!w.have_vis) _snwprintf(vs, 95, L"no culling");
            else if (!ve) _snwprintf(vs, 95, L"sector %d floor %d: no entry, all %u batches", vsect, vfloor, w.nlist);
            else _snwprintf(vs, 95, L"sector %d floor %d: %u of %u batches", vsect, vfloor, w.nlist, w.sts.nbatch);
            vs[95] = 0;
            _snwprintf(title, 255, L"StrawberryRE --view %ls - %hs - %ls - %.0f fps", level, rhi_backend_name(dev), vs,
                       fps_frames / (t - fps_t));
            title[255] = 0;
            SetWindowTextW(hwnd, title);
            fps_t = t;
            fps_frames = 0;
        }
    }
    free(px);
    if (sc.vm)
        say(L"%ls: %.2f s of the level's code, %d animation messages\n", level, sc.vm->time * 0.01f, sc.anim_applied);
    script_free(&sc);
    if (!ui.quit && w.req.pending && w.req.level >= 0 && w.req.level < 18) {
        /* 0x407650, App::ChangeLevel (0x4066e0: LoadLevel 0x406760 clears the manager's page and App's fades, and
         * starts the fade from black but on level 16), then 0x401d60(mode): 1 a game (App+0 = 1), 0 the front end,
         * which opens the request's page (0x402449; 0x407fc0 for page 1). Level 16's LoadLevel after level 15 reads
         * the language's common bank again (0x403ca0, App+0x179); the save object's checks there (App+0x17a,
         * 0x4023a7) never fire on the PC: its slot +4 is 0x472f20 (0) and +0xc 0x45ebf0 (0 or 7) */
        int lv = w.req.level, mode = w.req.mode, pg = w.req.page;
        if (w.have_text) {
            lang = w.menu.lang;
            memcpy(keep_vol, w.menu.vol, sizeof keep_vol);
            have_vol = 1;
            keep_game = w.menu.game, keep_save = w.menu.save, keep_from = w.menu.garden_from;
            difficulty = w.menu.difficulty;   /* [0x534cf0]+0x3f4: a new game's 0, a loaded slot's */
            keep_menu = w.menu, have_keep_menu = 1;   /* the menu code's globals */
        }
        g_set.s.wait = ui.capture = 0;
        snd_level_end();   /* 0x407650 */
        snd_set_banks(NULL, NULL);
        world_free(dev, &w);
        level = k_level_name[lv];
        req_level = lv;
        say(L"level change: %ls (index %d, mode %d, page 0x%02x)\n", level, lv, mode, pg);
        /* the command line's first-level options are done with */
        {   /* --shot-at's shot may come in a later level */
            const wchar_t *ks = shot, *kq = q2ddump;
            cam = shot = pxdump = q2ddump = visdump = skindump = objdump = NULL;
            if (shot_at > 0) shot = ks, q2ddump = kq;
        }
        menu_sync = menu_raw = NULL;
        menu_synced = 0, menu_from = -1, pre_time = 0, early_save = 0;
        hud_clock[0] = hud_clock[1] = -1;
        menu_page_set = 0;
        if (lv >= 15) {
            menu_page = pg;
            if (pg < 0 || pg >= MENU_PAGES || !menu_ported(pg)) {
                say(L"page 0x%02x is not ported: page 2 instead\n", pg);
                menu_page = 2;
            }
        } else if (mode == 0) {   /* the front end's page over the level (App+0 = 0): App::NextLevel's 0x20 */
            if (pg >= 0 && pg < MENU_PAGES && menu_ported(pg)) menu_page = pg, menu_page_set = 1;
            else say(L"page 0x%02x over the level is not ported: the game starts\n", pg);
        }
        goto next_level;
    }
    video_close(boot.v);
    rhi_texture_destroy(dev, boot.tex);
    free(pixels);
    snd_shutdown();
    if (slog) fclose(slog);
    world_free(dev, &w);
    ui.dev = NULL;
    rhi_destroy(dev);
    DestroyWindow(hwnd);
    if (lost)
        MessageBoxW(NULL, L"The graphics device stopped (a driver update or a reset does that), so the game had to close.\n\n"
                          L"Start it again to go on from your last save.", L"StrawberryRE", MB_OK | MB_ICONWARNING);
    return rc;
}
