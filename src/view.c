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
 * The code keeps running while the viewer is open, 100 ticks a second, with nothing from the engine (no player, no
 * volumes): the instances play the animations its PlayAnim messages (1..5, 7, 8) start. --time S runs it S seconds
 * before the first frame. Not drawn yet: the mocap (.ani) instances' clips, which their classes choose.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "view.h"
#include "crtrand.h"
#include "ekovm.h"
#include "png.h"
#include "parallax.h"
#include "level/level.h"
#include "render/rhi.h"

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

typedef struct {
    Sts sts;
    Mat mat;
    Ins ins;
    Hsm hsm;
    Gel gel;
    Vis vis;
    Mb2 names;           /* the .mb2: the pose walk tests the first letter of node names */
    InsAnimState **astate;   /* per model, per instance */
    Mat34 *pose;         /* scratch: the largest model's nodes + 1 */
    int have_vis;        /* .gel and .vis loaded and --no-vis not given */
    uint32_t *list;      /* the batches to draw this frame, in the original's order */
    uint32_t nlist;
    GpuMesh *mesh;       /* per .hsm object; empty for SKIP */
    GpuBatch *batch;
    RhiTexture **tex;    /* per .mat frame; NULL when no world sub or the sky uses it */
    int sky;             /* the backdrop material (0x50c574), -1 = none */
    int warned_add;
} World;

static void world_free(RhiDevice *dev, World *w)
{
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
    free(w->mesh);
    free(w->batch);
    free(w->tex);
    free(w->list);
    gel_free(&w->gel);
    vis_free(&w->vis);
    if (w->astate)
        for (uint32_t i = 0; i < w->ins.nmodel; i++) free(w->astate[i]);
    free(w->astate);
    free(w->pose);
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
        const void *lv = f->bgra;
        if (!(w->tex[fi] = rhi_texture_create(dev, (int)f->w, (int)f->h, 1, &lv))) return -1;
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

/* the packets as text, in the form of the shim's "px" lines (src/shim/shot.c), for tools/pxcmp.py */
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

/* The level's code in the C VM (src/ekovm.c), run as the game runs it: init, then a tick every 1/100 s, the messages
 * of each drained after it (MainLoad 0x406e30 drains after each object of the init, 0x402600 after each tick). The
 * viewer acts on two kinds:
 * - the visibility table: the levels' scripts open its group pairs in their first ticks, with the instance messages
 *   92 (both ways, 0x414750), 95 (one way, 0x414790) and 91 (closed, 0x414710): arg 0 the instance the message goes
 *   to, arg 1 another instance, each standing for its floor group (inst+0x18, 0x416d90 at its .ins position). They
 *   need no engine event: the init and the first three ticks send as many as the original sends live;
 * - the PlayAnim messages 1..5, 7, 8 to an instance (anim_msg). 7 and 8 wait for the running animation's end, so
 *   the game offers them again each frame (deferred, 0x401b20); here each tick. */
#define MAX_DEFER 256
typedef struct {
    EkoVM *vm;
    unsigned char *code;
    int32_t *floor;      /* per object slot: the floor group under its instance, -1 = none */
    int32_t *owner;      /* per object slot: model << 16 | instance, -1 = no instance */
    uint32_t nslot;
    int vis_applied, anim_applied;
    EkoMsg defer[MAX_DEFER];
    int ndefer;
} Script;

static int script_anim(World *w, Script *sc, const EkoMsg *m)   /* 1 = defer */
{
    uint32_t slot = m->args[0] & 0xffffff;
    if (!w->astate || slot >= sc->nslot || sc->owner[slot] < 0) return 0;
    uint32_t mi = (uint32_t)sc->owner[slot] >> 16, ii = (uint32_t)sc->owner[slot] & 0xffff;
    int r = anim_msg(&w->astate[mi][ii], &w->ins.model[mi], m->id, m->args, m->nargs, sc->vm->time * 0.01f);
    if (!r) sc->anim_applied++;
    return r;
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
        if (m->nargs < 1) continue;
        if ((m->id >= 1 && m->id <= 5) || m->id == 7 || m->id == 8) {
            if (script_anim(w, sc, m) && sc->ndefer < MAX_DEFER) sc->defer[sc->ndefer++] = *m;
            continue;
        }
        if ((m->id != 91 && m->id != 92 && m->id != 95) || m->nargs < 2 || !w->have_vis) continue;
        uint32_t a = m->args[0] & 0xffffff, b = m->args[1] & 0xffffff;
        if (a >= sc->nslot || b >= sc->nslot || sc->floor[a] < 0 || sc->floor[b] < 0) continue;   /* +0x18 == -1 */
        if (m->id == 91) vis_hide(&w->vis, sc->floor[a], sc->floor[b]);
        else if (m->id == 92) vis_show(&w->vis, sc->floor[a], sc->floor[b]);
        else vis_show_one(&w->vis, sc->floor[a], sc->floor[b]);
        sc->vis_applied++;
    }
    eko_msg_reset(vm);
}

static void script_free(Script *sc)
{
    if (sc->vm) eko_free(sc->vm);
    free(sc->vm);
    free(sc->code);
    free(sc->floor);
    free(sc->owner);
    memset(sc, 0, sizeof *sc);
}

/* load the code, run its init and the first three ticks; -1 when the code file cannot be run */
static int script_start(World *w, Script *sc, const wchar_t *gamedir, const wchar_t *level)
{
    wchar_t path[MAX_PATH * 2];
    char err[256];
    size_t size;
    const Ins *ins = &w->ins;
    memset(sc, 0, sizeof *sc);
    _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\code", gamedir, level);
    path[MAX_PATH * 2 - 1] = 0;
    sc->code = level_read_file(path, &size, err, sizeof err);
    sc->vm = sc->code ? calloc(1, sizeof *sc->vm) : NULL;
    sc->nslot = ins->nslots;
    sc->floor = malloc((sc->nslot ? sc->nslot : 1) * sizeof *sc->floor);
    sc->owner = malloc((sc->nslot ? sc->nslot : 1) * sizeof *sc->owner);
    if (!sc->vm || !sc->floor || !sc->owner || eko_load(sc->vm, sc->code, size)) {
        if (sc->vm && !sc->vm->w) free(sc->vm), sc->vm = NULL;
        script_free(sc);
        return -1;
    }
    for (uint32_t i = 0; i < sc->nslot; i++) sc->floor[i] = -1, sc->owner[i] = -1;
    for (uint32_t m = 0; m < ins->nmodel; m++)
        for (uint32_t k = 0; k < ins->model[m].ninst && k < 0x10000; k++) {
            const InsInstance *in = &ins->model[m].inst[k];
            uint32_t slot = in->id & 0xffffff;
            if (slot >= sc->nslot) continue;
            if (w->have_vis) sc->floor[slot] = gel_floor_group(&w->gel, in->pos, NULL);
            sc->owner[slot] = (int32_t)(m << 16 | k);
        }
    crt_srand(1);   /* LoadLevel 0x406760 */
    sc->vm->time = 0;
    eko_init_pass1(sc->vm);
    eko_msg_reset(sc->vm);
    while (eko_init_next(sc->vm)) script_drain(w, sc);
    return 0;
}

/* the ticks up to time t (1/100 s) */
static void script_run(World *w, Script *sc, int32_t t)
{
    if (!sc->vm) return;
    if (t - sc->vm->time > 1000) t = sc->vm->time + 1000;   /* a long stall: catch up a little at a time */
    while (sc->vm->time < t) {
        sc->vm->time++;
        eko_tick(sc->vm);
        script_drain(w, sc);
    }
}

/* The batches of this frame: those the .vis entry under pos names (0x4143c0, 0x4147b0, then the walk of 0x40b1ff),
 * or all of them without .vis data or when pos has no entry. Returns the entry, NULL when every batch is drawn */
static const VisEntry *cull_world(World *w, const float pos[3], int32_t *sector, int32_t *floor)
{
    const VisEntry *e = w->have_vis ? vis_entry(&w->gel, &w->vis, pos, sector, floor) : NULL;
    if (e) {
        uint32_t n = vis_groups(&w->gel, &w->vis, e, *floor, w->list);
        w->nlist = 0;
        for (uint32_t i = 0; i < n; i++)
            if (w->list[i] < w->sts.nbatch) w->list[w->nlist++] = w->list[i];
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

/* The instance's world matrix as the three rows the shader dots (pos, 1) with: R(quat) * scale + position. The
 * engine negates the file quaternion's x, y, z and builds a row-vector matrix (FORMAT_INS.md §3), which is this
 * column-vector rotation; the Blender export places the models the same way and lays over the original's picture. */
static void instance_rows(const InsInstance *in, float rows[3][4])
{
    float x = in->quat[0], y = in->quat[1], z = in->quat[2], q = in->quat[3];
    float n = sqrtf(x * x + y * y + z * z + q * q);
    if (n > 0) x /= n, y /= n, z /= n, q /= n;
    else x = y = z = 0, q = 1;
    float R[3][3] = {
        { 1 - 2 * (y * y + z * z), 2 * (x * y - z * q), 2 * (x * z + y * q) },
        { 2 * (x * y + z * q), 1 - 2 * (x * x + z * z), 2 * (y * z - x * q) },
        { 2 * (x * z - y * q), 2 * (y * z + x * q), 1 - 2 * (x * x + y * y) },
    };
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) rows[r][c] = R[r][c] * in->scale[c];
        rows[r][3] = in->pos[r];
    }
}

/* the skinned pipeline for a material, by its blend mode as the world pass picks them (0x423780 sets the states;
 * which instance flags give the *_A / *_ALPHAONLY / *_2S variants is still open, RENDER_STATES.md §8). -1 = skip */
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
    return (w->pose = malloc((most + 1) * sizeof *w->pose)) ? 0 : -1;
}

/* Each instance posed at now (anim_clock, ins_pose from its world matrix) and each pack drawn with its palette:
 * bone k = the posed matrix of palette node k times translate(-tail) (ins_skin). Opaque and alpha-tested packs
 * first, then the blended ones. Lit as 2bones_skin with no light: ambient 0.5 x vertex colour, which MODULATE2X
 * makes texture x vertex colour (mode 5 / SkinnedCartoon is not told apart yet, FORMAT_VSH.md §9). */
static void draw_models(RhiDevice *dev, World *w, const Mat4 *vp, const float eye[3], double t, float now, FILE *dump)
{
    static SkinBlock cb;
    memcpy(cb.vp, vp->m, sizeof cb.vp);
    cb.cam[0] = eye[0], cb.cam[1] = eye[1], cb.cam[2] = eye[2], cb.cam[3] = 1;
    for (int k = 0; k < 4; k++) {
        cb.ambient[k] = k < 3 ? 0.5f : 1;
        cb.modulate[k] = 1;
        cb.add[k] = 0;
        cb.light_pos[k][0] = cb.light_pos[k][1] = cb.light_pos[k][2] = 1e10f, cb.light_pos[k][3] = 1;
        cb.inv_radius[k] = 1e10f;
        memset(cb.light_color[k], 0, sizeof cb.light_color[k]);
    }
    static const uint32_t offs[HSM_NSTREAM] = { 0 };
    uint32_t nm = w->ins.nmodel < w->hsm.nobj ? w->ins.nmodel : w->hsm.nobj;
    if (!w->astate || !w->pose) return;
    for (uint32_t mi = 0; mi < nm; mi++)   /* the clocks once a frame, whatever is drawn */
        for (uint32_t ii = 0; ii < w->ins.model[mi].ninst; ii++) {
            int a;
            float f;
            anim_clock(&w->astate[mi][ii], &w->ins.model[mi], now, &a, &f);
        }
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t mi = 0; mi < nm; mi++) {
            const HsmObject *o = &w->hsm.obj[mi];
            const InsModel *md = &w->ins.model[mi];
            if (!w->mesh[mi].ib || !md->ninst) continue;
            int any = 0;
            for (uint32_t k = 0; k < o->npack && !any; k++) any = skin_pipeline(w, o->pack[k].material, pass) >= 0;
            if (!any) continue;
            rhi_set_vertex_buffers(dev, HSM_NSTREAM, w->mesh[mi].vb, hsm_stride, offs);
            rhi_set_index_buffer(dev, w->mesh[mi].ib, 0);
            for (uint32_t ii = 0; ii < md->ninst; ii++) {
                Mat34 base;
                int a;
                float f;
                instance_rows(&md->inst[ii], base.m);
                anim_clock(&w->astate[mi][ii], md, now, &a, &f);   /* same now: no change, gives anim and frame */
                ins_pose(md, &w->names, a, f, &base, w->pose);
                for (uint32_t k = 0; k < o->npack; k++) {
                    const HsmPack *p = &o->pack[k];
                    int pipe = skin_pipeline(w, p->material, pass);
                    if (pipe < 0 || !p->ntri) continue;
                    for (uint32_t b = 0; b < p->npal && b < 16; b++)
                        ins_skin(md, w->pose, p->pal[b], (float (*)[4])cb.bone[3 * b]);
                    if (dump) {   /* --skin-dump: what tools/skincmp.py --view recomputes */
                        fprintf(dump, "skin %u %u %u %d %.6f", mi, ii, k, a, f);
                        for (uint32_t b = 0; b < p->npal && b < 16; b++)
                            for (int r = 0; r < 3; r++)
                                for (int c = 0; c < 4; c++) fprintf(dump, " %.7g", cb.bone[3 * b + r][c]);
                        fputc('\n', dump);
                    }
                    rhi_set_constants(dev, 0, &cb, sizeof cb);
                    rhi_set_pipeline(dev, (RhiPipeline)pipe);
                    rhi_set_texture(dev, 0, w->tex[material_frame(&w->mat.mat[p->material], t)]);
                    rhi_draw_indexed(dev, RHI_TRIANGLES, 3 * p->first_tri, 3 * p->ntri, 0);
                }
            }
        }
}

/* ---- window ---- */
typedef struct {
    RhiDevice *dev;
    int keys[256];
    int look;           /* right button held */
    POINT last;
    float dyaw, dpitch;
    int quit, borderless, shot_key;
    WINDOWPLACEMENT place;
} Ui;

static Ui ui;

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

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CLOSE: ui.quit = 1; return 0;
    case WM_SIZE:
        if (ui.dev && wp != SIZE_MINIMIZED) rhi_resize(ui.dev, LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (wp == VK_ESCAPE) ui.quit = 1;
        else if (wp == VK_F11 || (wp == VK_RETURN && (lp & (1 << 29)))) toggle_borderless(h);
        else if (wp == VK_F12) ui.shot_key = 1;
        if (wp < 256) ui.keys[wp] = 1;
        if (msg == WM_SYSKEYDOWN && wp != VK_F4) return 0;
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (wp < 256) ui.keys[wp] = 0;
        break;
    case WM_KILLFOCUS: memset(ui.keys, 0, sizeof ui.keys); ui.look = 0; ReleaseCapture(); break;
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

static int parse_cam(const wchar_t *s, float eye[3], float *yaw, float *pitch)
{
    float y, p;
    if (swscanf(s, L"%f,%f,%f,%f,%f", &eye[0], &eye[1], &eye[2], &y, &p) != 5) return -1;
    *yaw = y * 3.14159265f / 180;
    *pitch = p * 3.14159265f / 180;
    return 0;
}

int view_run(const wchar_t *gamedir, int argc, wchar_t **argv)
{
    const wchar_t *level = NULL, *shot = NULL, *cam = NULL, *pxdump = NULL, *visdump = NULL, *skindump = NULL;
    float vispos[3];
    int have_vispos = 0, use_vis = 1;
    int rw = 1280, rh = 720, msaa = 1, vsync = 1, debug = 0, show_sky = 1, show_world = 1, show_models = 1;
    float pscroll[PX_MAXLAYER][2];
    int npscroll = 0;
    float fov = 55.41f;   /* the original: 70 degrees across at 4:3 (xs = 1.428, ys = 1.904 live) */
    float pre_time = 0;   /* --time: seconds of the level's code before the first frame */
    for (int i = 0; i < argc; i++) {
        const wchar_t *a = argv[i];
        if (!wcscmp(a, L"--size") && i + 1 < argc) {
            if (swscanf(argv[++i], L"%dx%d", &rw, &rh) != 2 || rw < 64 || rh < 64 || rw > 8192 || rh > 8192) {
                say_err(L"--size %ls: use WIDTHxHEIGHT\n", argv[i]);
                return 1;
            }
        } else if (!wcscmp(a, L"--msaa") && i + 1 < argc) msaa = _wtoi(argv[++i]);
        else if (!wcscmp(a, L"--fov") && i + 1 < argc) fov = (float)_wtof(argv[++i]);
        else if (!wcscmp(a, L"--no-vsync")) vsync = 0;
        else if (!wcscmp(a, L"--time") && i + 1 < argc) pre_time = (float)_wtof(argv[++i]);
        else if (!wcscmp(a, L"--skin-dump") && i + 1 < argc) skindump = argv[++i];   /* the palettes of frame 3 */
        else if (!wcscmp(a, L"--debug")) debug = 1;
        else if (!wcscmp(a, L"--shot") && i + 1 < argc) shot = argv[++i];
        else if (!wcscmp(a, L"--cam") && i + 1 < argc) cam = argv[++i];
        else if (!wcscmp(a, L"--px-dump") && i + 1 < argc) pxdump = argv[++i];   /* the packets of frame 3 */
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
                L"                [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world|models]\n"
                L"                [--parallax TURN:MOVE[,TURN:MOVE]]\n"
                L"                [--no-models] [--no-vis] [--vis-pos X,Y,Z] [--vis-dump FILE] [--time S] [--skin-dump FILE] [--debug]\n"
                L"LEVEL is a folder of StrawData: Garden, Level_01..08, LvlMenu, MG_01..06.\n");
        return 1;
    }

    World w;
    memset(&w, 0, sizeof w);
    w.sky = -1;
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
        else {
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
     * script's instances stand */
    int have_ins = 0;
    if (show_models || w.have_vis) {
        _snwprintf(path, MAX_PATH * 2 - 1, L"%ls\\StrawData\\%ls\\%ls.ins", gamedir, level, level);
        if (ins_load(path, &w.ins, err, sizeof err)) {
            say_err(L"%ls: %hs; no models\n", path, err);
            show_models = 0;
        } else
            have_ins = 1;
    }
    if (show_models && have_ins) {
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
    Script sc;
    memset(&sc, 0, sizeof sc);
    if (have_ins) {
        if (script_start(&w, &sc, gamedir, level))
            say_err(L"%ls: the level's code could not be run: no animation%ls\n", level,
                    w.have_vis ? L", each group is seen from itself only" : L"");
        else {
            script_run(&w, &sc, 3);   /* the first three ticks open the visibility pairs */
            if (w.have_vis)
                say(L"%ls: %u .gel groups, %u sectors; the level's code opens %d group pairs\n", level, w.gel.ngroup,
                    w.gel.nsect, sc.vis_applied);
            while (sc.vm->time < (int32_t)(pre_time * 100)) script_run(&w, &sc, (int32_t)(pre_time * 100));
        }
    }
    int32_t tick0 = sc.vm ? sc.vm->time : 0;   /* the viewer's clock starts there */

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
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"StrawberryRE", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!hwnd) {
        say_err(L"cannot create the window\n");
        script_free(&sc);
        world_free(NULL, &w);
        return 1;
    }
    RhiDesc rd = { RHI_BACKEND_AUTO, hwnd, rw, rh, vsync && !shot, msaa, debug };
    RhiDevice *dev = rhi_create(&rd);
    if (!dev) {
        say_err(L"no renderer: %hs\n", rhi_error());
        DestroyWindow(hwnd);
        script_free(&sc);
        world_free(NULL, &w);
        return 1;
    }
    memset(&ui, 0, sizeof ui);
    ui.dev = dev;
    ShowWindow(hwnd, SW_SHOWNORMAL);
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

    /* the camera: given, or at a corner of the world above the ground, looking at its middle */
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
    float speed = size / 20;   /* world units (cm) a second */

    LARGE_INTEGER freq, t0, last;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    last = t0;
    int frame = 0, rc = 0, nshot = 0, fps_frames = 0;
    double fps_t = 0;
    uint32_t *pixels = malloc((size_t)rw * rh * 4);
    while (!ui.quit) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (ui.quit) break;
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double t = (double)(now.QuadPart - t0.QuadPart) / freq.QuadPart;
        float dt = (float)((double)(now.QuadPart - last.QuadPart) / freq.QuadPart);
        last = now;
        if (dt > 0.1f) dt = 0.1f;

        /* free camera: right drag or arrows to look, WASD to move, Q/E down/up, Shift faster, C prints it */
        yaw += ui.dyaw + (ui.keys[VK_RIGHT] - ui.keys[VK_LEFT]) * 1.5f * dt;
        pitch += ui.dpitch + (ui.keys[VK_UP] - ui.keys[VK_DOWN]) * 1.5f * dt;
        ui.dyaw = ui.dpitch = 0;
        if (pitch > 1.55f) pitch = 1.55f;
        if (pitch < -1.55f) pitch = -1.55f;
        float sp = speed * dt * (ui.keys[VK_SHIFT] ? 5.0f : 1.0f);
        float fw = (float)(ui.keys['W'] - ui.keys['S']), st = (float)(ui.keys['D'] - ui.keys['A']),
              up = (float)(ui.keys['E'] - ui.keys['Q']);
        eye[0] += sp * (fw * cosf(pitch) * sinf(yaw) - st * cosf(yaw));   /* right = (-cos yaw, 0, sin yaw) */
        eye[1] += sp * (fw * sinf(pitch) + up);
        eye[2] += sp * (fw * cosf(pitch) * cosf(yaw) + st * sinf(yaw));
        if (ui.keys['C']) {
            say(L"--cam %.0f,%.0f,%.0f,%.1f,%.1f\n", eye[0], eye[1], eye[2], yaw * 180 / 3.14159265f,
                pitch * 180 / 3.14159265f);
            ui.keys['C'] = 0;
        }

        /* near 6 cm as measured; the far plane covers the whole level (the original's is about 700 m) */
        Mat4 v = view_matrix(eye, yaw, pitch), p = proj_matrix(fov * 3.14159265f / 180, (float)rw / rh, 6,
                                                               size * 2 > 70000 ? size * 2 : 70000);
        Mat4 vp = mul(&v, &p);

        int32_t vsect = -1, vfloor = -1;
        const float *vis_at = have_vispos ? vispos : eye;
        const VisEntry *ve = cull_world(&w, vis_at, &vsect, &vfloor);
        if (visdump && frame == 2) dump_vis(visdump, &w, vis_at, ve, vsect, vfloor);

        rhi_begin_frame(dev);
        rhi_clear(dev, RHI_CLEAR_COLOR | RHI_CLEAR_DEPTH | RHI_CLEAR_STENCIL, 0xFF8098B0u, 1, 0);
        rhi_set_constants(dev, 1, &vp, sizeof vp);
        if (show_sky) draw_sky(dev, &w, eye);
        if (show_world) draw_world(dev, &w, t, 0);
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
        if (show_world) draw_world(dev, &w, t, 1);
        script_run(&w, &sc, tick0 + (int32_t)(t * 100));
        FILE *sd = skindump && frame == 2 ? _wfopen(skindump, L"w") : NULL;
        if (show_models) draw_models(dev, &w, &vp, eye, t, sc.vm ? sc.vm->time * 0.01f : 0, sd);
        if (sd) fclose(sd);

        frame++;
        if ((shot && frame == 3) || ui.shot_key) {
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
    free(pixels);
    free(px);
    if (sc.vm)
        say(L"%ls: %.2f s of the level's code, %d animation messages\n", level, sc.vm->time * 0.01f, sc.anim_applied);
    script_free(&sc);
    world_free(dev, &w);
    ui.dev = NULL;
    rhi_destroy(dev);
    DestroyWindow(hwnd);
    return rc;
}
