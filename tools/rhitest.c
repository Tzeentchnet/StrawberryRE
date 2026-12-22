/* rhitest.c - the render backends compared without the game's data (ROADMAP Phase 5, docs/RENDER_STATES.md §12).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * usage: rhitest.exe [--backends d3d11,vulkan,d3d9] [--need N] [--size WxH] [--msaa N] [--out DIR] [--tolerance N]
 *                    [--max-bad F] [--debug]
 * Draws the same made-up scenes through each backend and compares the pictures, alpha included, with the first one's:
 * each pipeline of rhi_pipelines.h alone (the programs that no level uses too), then the topologies, the offsets, the
 * buffer and texture updates, the extra targets, the stencil shadows, and a frame after a change of size, samples and
 * window. With --msaa each API's driver has its own way to average the samples of an edge, so there a pixel only has to
 * lie between the reference's pixels around it. Lines, whose pixels the APIs leave to the driver, only have to draw. A backend that does not start is left out; --need N fails with fewer than N (default 2). --out keeps the
 * pictures of the cases that differ. Exit status 1 when a case differs, or draws nothing. build.bat rhitest. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/png.h"
#include "../src/render/rhi.h"

#define MAXB 3
#define GRID 12                         /* a mesh: GRID x GRID quads */
#define NV ((GRID + 1) * (GRID + 1))
#define NI (GRID * GRID * 6)
#define PAD 7                           /* vertices, and indices, before the mesh in its buffers: the offsets */
#define TEXN 64
#define CLEAR 0x60406080u

static uint32_t seed;
static float rnd(float a, float b)
{
    seed = seed * 214013u + 2531011u;
    return a + (b - a) * (float)(seed >> 16 & 0x7fff) / 32767.0f;
}
static uint32_t rnd_color(void)
{
    uint32_t c = 0;
    for (int i = 0; i < 4; i++) c = c << 8 | (uint32_t)rnd(0, 255.99f);
    return c;
}

typedef struct { float p[3], n[3], uv[2]; uint32_t c; } Vert;
typedef struct { float p[3]; uint32_t c; float uv[2]; } VertC;
typedef struct { float p[3], n[3]; uint32_t c; float uv[2]; } VertN;
typedef struct { float p[4]; uint32_t c; float uv[2]; } VertR;

typedef struct {
    RhiDevice *dev;
    int w, h;
    RhiBuffer *skin[6], *xyz, *nrm, *rhw, *ib, *dyn;
    RhiTexture *tex, *ramp, *dtex, *target;
} Scene;

static const uint32_t skin_stride[6] = { 12, 12, 16, 4, 4, 8 };
static Vert mesh[NV];
static uint16_t index_[PAD + NI];
static float vp[16];                    /* row vectors: pos * vp */

static void mul(float o[16], const float a[16], const float b[16])
{
    float t[16];
    for (int i = 0; i < 16; i++) {
        t[i] = 0;
        for (int k = 0; k < 4; k++) t[i] += a[i / 4 * 4 + k] * b[k * 4 + i % 4];
    }
    memcpy(o, t, sizeof t);
}

/* a bumpy sheet that turns over, so that both windings and overlapping depths show */
static void make_mesh(void)
{
    seed = 1;
    for (int y = 0; y <= GRID; y++)
        for (int x = 0; x <= GRID; x++) {
            Vert *v = &mesh[y * (GRID + 1) + x];
            float a = (float)x / GRID * 7.0f, b = (float)y / GRID;
            v->p[0] = cosf(a) * (60 + 50 * b) + rnd(-6, 6);
            v->p[1] = (b - 0.5f) * 170 + rnd(-6, 6);
            v->p[2] = sinf(a) * (60 + 50 * b) + rnd(-6, 6);
            v->n[0] = cosf(a), v->n[1] = 0.2f, v->n[2] = sinf(a);
            v->uv[0] = (float)x / GRID * 3, v->uv[1] = b * 2;
            v->c = rnd_color();
        }
    memset(index_, 0, sizeof index_);
    uint16_t *i = index_ + PAD;
    for (int y = 0; y < GRID; y++)
        for (int x = 0; x < GRID; x++) {
            uint16_t a = (uint16_t)(y * (GRID + 1) + x), q[6] = { a, (uint16_t)(a + 1), (uint16_t)(a + GRID + 1),
                (uint16_t)(a + 1), (uint16_t)(a + GRID + 2), (uint16_t)(a + GRID + 1) };
            memcpy(i, q, sizeof q), i += 6;
        }
}

static void make_camera(int w, int h)
{
    float s = sinf(0.5f), c = cosf(0.5f), zn = 10, zf = 1000, ys = 1.9f, xs = ys * (float)h / (float)w;
    const float view[16] = { c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 3, -5, 330, 1 };
    const float proj[16] = { xs, 0, 0, 0, 0, ys, 0, 0, 0, 0, zf / (zf - zn), 1, 0, 0, -zn * zf / (zf - zn), 0 };
    mul(vp, view, proj);
}

static VertR to_screen(const Vert *v, int w, int h)   /* where the camera puts it: the 2D's vertex */
{
    float q[4];
    for (int k = 0; k < 4; k++) q[k] = v->p[0] * vp[k] + v->p[1] * vp[4 + k] + v->p[2] * vp[8 + k] + vp[12 + k];
    VertR r = { { (q[0] / q[3] + 1) * 0.5f * (float)w, (1 - q[1] / q[3]) * 0.5f * (float)h, q[2] / q[3], 1 / q[3] },
                v->c, { v->uv[0], v->uv[1] } };
    return r;
}

static uint32_t *noise(int n, uint32_t s)
{
    uint32_t *p = malloc((size_t)n * n * 4);
    seed = s;
    for (int i = 0; p && i < n * n; i++) p[i] = rnd_color();
    return p;
}

/* a texture with every mip level, each its own noise: a wrong level shows */
static RhiTexture *make_tex(RhiDevice *dev, int n)
{
    const void *lv[16];
    int k = 0;
    for (int s = n; s; s >>= 1, k++) lv[k] = noise(s < 8 ? s : s / 8 * 8, 77u + (uint32_t)k);
    RhiTexture *t = rhi_texture_create(dev, n, n, k, lv);
    for (int i = 0; i < k; i++) free((void *)lv[i]);
    return t;
}

static int scene_make(Scene *s, RhiDevice *dev, int w, int h)
{
    enum { N = PAD + NV };
    static float f3[2][N][3], f4[N][4], f2[N][2];
    static uint32_t u4[2][N];
    static VertC xc[N];
    static VertN xn[N];
    static VertR xr[N];
    memset(s, 0, sizeof *s);
    s->dev = dev, s->w = w, s->h = h;
    make_camera(w, h);
    seed = 5;
    for (int i = 0; i < NV; i++) {
        const Vert *v = &mesh[i];
        int k = PAD + i;
        float a = rnd(0, 1);
        memcpy(f3[0][k], v->p, 12), memcpy(f3[1][k], v->n, 12), memcpy(f2[k], v->uv, 8);
        f4[k][0] = a, f4[k][1] = 1 - a;
        u4[0][k] = (uint32_t)rnd(0, 15.99f) << 16 | (uint32_t)rnd(0, 15.99f) << 8;   /* two bones of sixteen */
        u4[1][k] = v->c;
        memcpy(xc[k].p, v->p, 12), xc[k].c = v->c, memcpy(xc[k].uv, v->uv, 8);
        memcpy(xn[k].p, v->p, 12), memcpy(xn[k].n, v->n, 12), xn[k].c = v->c, memcpy(xn[k].uv, v->uv, 8);
        xr[k] = to_screen(v, w, h);
    }
    const void *sk[6] = { f3[0], f3[1], f4, u4[0], u4[1], f2 };
    int ok = 1;
    for (int i = 0; i < 6; i++)
        ok &= (s->skin[i] = rhi_buffer_create(dev, RHI_BUF_VERTEX, (size_t)N * skin_stride[i], sk[i], 0)) != NULL;
    ok &= (s->xyz = rhi_buffer_create(dev, RHI_BUF_VERTEX, sizeof xc, xc, 0)) != NULL;
    ok &= (s->nrm = rhi_buffer_create(dev, RHI_BUF_VERTEX, sizeof xn, xn, 0)) != NULL;
    ok &= (s->rhw = rhi_buffer_create(dev, RHI_BUF_VERTEX, sizeof xr, xr, 0)) != NULL;
    ok &= (s->ib = rhi_buffer_create(dev, RHI_BUF_INDEX16, sizeof index_, index_, 0)) != NULL;
    ok &= (s->dyn = rhi_buffer_create(dev, RHI_BUF_VERTEX, sizeof xc, NULL, 1)) != NULL;
    ok &= (s->tex = make_tex(dev, TEXN)) != NULL;
    uint32_t ramp[256];
    for (uint32_t i = 0; i < 256; i++) ramp[i] = 0xFF000000u | (i < 90 ? 0x505060u : i < 170 ? 0x90A0A0u : 0xF0E0D0u);
    const void *lv = ramp;
    ok &= (s->ramp = rhi_texture_create(dev, 256, 1, 1, &lv)) != NULL;
    ok &= (s->dtex = rhi_texture_create_dynamic(dev, 32, 16)) != NULL;
    ok &= (s->target = rhi_target_create(dev, 128, 64)) != NULL;
    return ok ? 0 : -1;
}

static void scene_free(Scene *s)
{
    for (int i = 0; i < 6; i++) rhi_buffer_destroy(s->dev, s->skin[i]);
    RhiBuffer *b[5] = { s->xyz, s->nrm, s->rhw, s->ib, s->dyn };
    RhiTexture *t[4] = { s->tex, s->ramp, s->dtex, s->target };
    for (int i = 0; i < 5; i++) rhi_buffer_destroy(s->dev, b[i]);
    for (int i = 0; i < 4; i++) rhi_texture_destroy(s->dev, t[i]);
}

static void constants(Scene *s, const RhiPipelineDesc *p)
{
    if (p->layout == RHI_LAYOUT_SKIN) {
        float c[65][4];
        memset(c, 0, sizeof c);
        memcpy(c, vp, sizeof vp);
        for (int k = 0; k < 4; k++) c[5][k] = 0.5f, c[6][k] = k == 3 ? 0.8f : 0.9f, c[7][k] = 0.05f;
        for (int k = 0; k < 4; k++) {
            c[8 + k][0] = k & 1 ? 200.0f : -200.0f, c[8 + k][1] = 40.0f * (float)k, c[8 + k][2] = k & 2 ? 180.0f : -180.0f;
            c[12][k] = 1 / (300.0f + 60 * (float)k);
            c[13 + k][0] = 1.2f - 0.3f * (float)k, c[13 + k][1] = 0.5f, c[13 + k][2] = 0.2f + 0.4f * (float)k;
        }
        if (p->vs == RHI_VS_CARTOON) c[13][0] = 0.9f, c[13][1] = 0.04f;
        for (int b = 0; b < 16; b++) {
            float a = 0.03f * (float)b;
            const float r[3][4] = { { cosf(a), 0, sinf(a), (float)b - 8 }, { 0, 1, 0, 4 - (float)b * 0.5f },
                                    { -sinf(a), 0, cosf(a), (float)(b % 5) } };
            memcpy(c[17 + 3 * b], r, sizeof r);
        }
        rhi_set_constants(s->dev, 0, c, sizeof c);
    } else if (p->layout == RHI_LAYOUT_XYZ_N_C_T) {
        float c[21][4];
        memset(c, 0, sizeof c);
        for (int i = 0; i < 16; i++) c[i % 4][i / 4] = vp[i];   /* columns */
        c[8][2] = -330, c[8][3] = 1;
        c[9][0] = p->vs == RHI_VS_TOON ? 0.5f : 0;
        for (int k = 0; k < 4; k++) c[10][k] = p->vs == RHI_VS_OUTLINE ? 0.6f : 0.5f, c[11][k] = 1, c[12][k] = 0.4f;
        if (p->vs == RHI_VS_OUTLINE) c[11][0] = 0.02f, c[11][1] = 5;
        if (p->vs == RHI_VS_TOON) c[12][0] = 200, c[12][1] = 150, c[12][2] = -300, c[13][0] = 0.9f, c[13][1] = 0.04f;
        else {
            c[12][3] = 1;
            for (int k = 0; k < 4; k++) {
                const float l[2][4] = { { k & 1 ? 200.0f : -200.0f, 60, k & 2 ? 150.0f : -150.0f, 1 / 400.0f },
                                        { 0.9f, 0.3f * (float)k, 0.5f, 0 } };
                memcpy(c[13 + 2 * k], l, sizeof l);
            }
        }
        rhi_set_constants(s->dev, 2, c, sizeof c);
    } else
        rhi_set_constants(s->dev, 1, vp, sizeof vp);
}

/* the mesh through one pipeline: base vertex or stream offsets, by odd */
static void draw_mesh(Scene *s, RhiPipeline pipe, int odd)
{
    const RhiPipelineDesc *p = &rhi_pipeline_desc[pipe];
    RhiBuffer *b[6] = { s->xyz };
    uint32_t st[6] = { sizeof(VertC) }, off[6];
    int n = 1;
    if (p->layout == RHI_LAYOUT_SKIN) n = 6, memcpy(b, s->skin, sizeof b), memcpy(st, skin_stride, sizeof st);
    else if (p->layout == RHI_LAYOUT_XYZ_N_C_T) b[0] = s->nrm, st[0] = sizeof(VertN);
    else if (p->layout == RHI_LAYOUT_RHW_C_T) b[0] = s->rhw, st[0] = sizeof(VertR);
    for (int i = 0; i < n; i++) off[i] = odd ? PAD * st[i] : 0;
    constants(s, p);
    rhi_set_pipeline(s->dev, pipe);
    rhi_set_texture(s->dev, 0, p->ps == RHI_PS_WHITE ? NULL : s->tex);
    rhi_set_texture(s->dev, 1, p->ps == RHI_PS_CARTOON || p->ps == RHI_PS_TOON ? s->ramp : NULL);
    rhi_set_vertex_buffers(s->dev, n, b, st, off);
    rhi_set_index_buffer(s->dev, s->ib, odd ? PAD * 2 : 0);
    rhi_draw_indexed(s->dev, RHI_TRIANGLES, odd ? 0 : PAD, NI, odd ? 0 : PAD);
}

static void quad(Scene *s, RhiPipeline pipe, float x0, float y0, float x1, float y1, float z, uint32_t c)
{
    const VertR v[4] = { { { x0, y0, z, 1 }, c, { 0, 0 } }, { { x1, y0, z, 1 }, c, { 1, 0 } },
                         { { x1, y1, z, 1 }, c, { 1, 1 } }, { { x0, y1, z, 1 }, c, { 0, 1 } } };
    rhi_set_constants(s->dev, 1, vp, sizeof vp);
    rhi_set_pipeline(s->dev, pipe);
    rhi_draw_immediate(s->dev, RHI_TRIANGLE_FAN, v, 4, sizeof v[0]);
}

/* the cases after the pipelines' own */
enum { C_SHADOW = RHI_PIPE_COUNT, C_IMMEDIATE, C_STRIP, C_LINES, C_DYNAMIC, C_DTEX, C_TARGET, C_MIX, C_AGAIN, C_COUNT };
static const char *const case_name[] = { "stencil shadow", "immediate after buffers", "strip", "lines", "dynamic buffer",
                                         "dynamic texture", "extra target", "blocks in turn", "other size and samples" };
static const char *const pipe_name[] = {
#define X(name, vs, ps, layout, blend, depth, stencil, cull, color) #name,
    RHI_PIPELINES(X)
#undef X
};

static void draw_case(Scene *s, int c)
{
    RhiDevice *dev = s->dev;
    if (c == C_DTEX) {   /* twice: the second has to be the one seen */
        for (uint32_t k = 0; k < 2; k++) {
            uint32_t *p = noise(32, 900 + k);
            rhi_texture_update(dev, s->dtex, p);
            free(p);
        }
    }
    rhi_begin_frame(dev);
    rhi_clear(dev, RHI_CLEAR_COLOR | RHI_CLEAR_DEPTH | RHI_CLEAR_STENCIL, CLEAR, 1, 0);
    const float w = (float)s->w, h = (float)s->h;
    if (c < RHI_PIPE_COUNT) {
        if (rhi_pipeline_desc[c].stencil == RHI_STENCIL_SHADOW_FILL)   /* it needs a count to draw on */
            rhi_clear(dev, RHI_CLEAR_STENCIL, 0, 1, 0x85);
        else if (rhi_pipeline_desc[c].depth != RHI_DEPTH_OFF)          /* something in front of a part of it */
            quad(s, RHI_PIPE_SPRITE, 0, 0, w, h, 0.5f, 0x40808080u), draw_mesh(s, RHI_PIPE_WORLD, 1);
        draw_mesh(s, (RhiPipeline)c, c & 1);
        return;
    }
    switch (c) {
    case C_SHADOW:   /* the volume's two faces, then the fill, from the count 0x80 as the game */
        rhi_clear(dev, RHI_CLEAR_STENCIL, 0, 1, 0x80);
        draw_mesh(s, RHI_PIPE_WORLD, 0);
        draw_mesh(s, RHI_PIPE_SHADOW_VOLUME_INCR, 1);
        draw_mesh(s, RHI_PIPE_SHADOW_VOLUME_DECR, 1);
        rhi_set_texture(dev, 0, NULL);
        quad(s, RHI_PIPE_SHADOW_FILL, -1, h, w, -1, 0, 0x80000000u);
        quad(s, RHI_PIPE_SHADOW_FILL, -1, -1, w, h, 0, 0x80000000u);
        break;
    case C_IMMEDIATE:   /* the buffers set before an immediate draw stay set */
        draw_mesh(s, RHI_PIPE_SKIN, 0);
        rhi_set_texture(dev, 0, s->tex);
        quad(s, RHI_PIPE_SPRITE, 10.5f, 20, w * 0.4f, h * 0.7f, 0, 0xA0A0C0FFu);
        rhi_set_pipeline(dev, RHI_PIPE_SKIN_ADD);
        rhi_draw_indexed(dev, RHI_TRIANGLES, PAD, NI / 2, PAD);
        break;
    case C_STRIP:
    case C_LINES: {
        VertC v[2 * (GRID + 1)];
        for (int i = 0; i < 2 * (GRID + 1); i++) {
            const Vert *m = &mesh[(i & 1) * (GRID + 1) * (GRID / 2) + i / 2];
            memcpy(v[i].p, m->p, 12), v[i].c = m->c | 0xFF000000u, memcpy(v[i].uv, m->uv, 8);
        }
        rhi_set_constants(dev, 1, vp, sizeof vp);
        rhi_set_texture(dev, 0, s->tex);
        rhi_set_pipeline(dev, RHI_PIPE_EFFECT_BLEND);
        if (c == C_STRIP) rhi_draw_immediate(dev, RHI_TRIANGLE_STRIP, v, 2 * (GRID + 1), sizeof v[0]);
        for (int k = 0; c == C_LINES && k < 30; k++) {   /* side by side: a line alone covers few pixels */
            for (int i = 0; i < 2 * (GRID + 1); i++) v[i].p[1] += 3;
            rhi_draw_immediate(dev, RHI_LINES, v, 2 * (GRID + 1), sizeof v[0]);
        }
        break;
    }
    case C_DYNAMIC: {
        VertC v[6];
        const uint32_t st = sizeof v[0];
        rhi_set_constants(dev, 1, vp, sizeof vp);
        rhi_set_texture(dev, 0, s->tex);
        rhi_set_pipeline(dev, RHI_PIPE_EFFECT_BLEND);
        for (int k = 0; k < 3; k++) {   /* rewritten between draws of one frame */
            for (int i = 0; i < 6; i++) {
                const Vert *m = &mesh[index_[PAD + 200 * k + i]];
                for (int j = 0; j < 3; j++) v[i].p[j] = m->p[j] * 3;
                v[i].c = m->c | 0xFF000000u, memcpy(v[i].uv, m->uv, 8);
            }
            rhi_buffer_update(dev, s->dyn, v, sizeof v);
            rhi_set_vertex_buffers(dev, 1, &s->dyn, &st, NULL);
            rhi_draw(dev, RHI_TRIANGLES, 0, 6);
        }
        break;
    }
    case C_DTEX:
        rhi_set_texture(dev, 0, s->dtex);
        quad(s, RHI_PIPE_SPRITE, 5, 5, w - 9, h - 30, 0, 0xFF808080u);
        break;
    case C_TARGET:   /* drawn into, then drawn with */
        rhi_set_target(dev, s->target);
        rhi_clear(dev, RHI_CLEAR_COLOR | RHI_CLEAR_DEPTH, 0xFF204060u, 1, 0);
        rhi_set_texture(dev, 0, s->tex);
        quad(s, RHI_PIPE_SPRITE, 8, 4, 100, 60, 0, 0xD080A0FFu);
        rhi_set_target(dev, NULL);
        rhi_set_texture(dev, 0, s->target);
        quad(s, RHI_PIPE_SPRITE, 30, 10, w - 30, h - 10, 0, 0xFF808080u);
        break;
    default:         /* C_MIX, C_AGAIN: every constant block, in turn, twice */
        for (int k = 0; k < 2; k++) {
            draw_mesh(s, RHI_PIPE_WORLD, k);
            draw_mesh(s, RHI_PIPE_NODE_LIGHTSOURCE, k);
            draw_mesh(s, k ? RHI_PIPE_SKIN_BLEND : RHI_PIPE_CARTOON, k);
            draw_mesh(s, RHI_PIPE_NODE_TOON, k);
            draw_mesh(s, RHI_PIPE_SPRITE_ADD, k);
        }
        break;
    }
}

static void pump(void)
{
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

/* every case through one backend, into pic: C_COUNT pictures of w x h (the last one w2 x h2, which is smaller) */
static int run(const char *name, RhiBackend be, int w, int h, int msaa, int debug, uint32_t *pic)
{
    const int w2 = w / 2 + 3, h2 = h / 2 + 1;
    HWND wnd = CreateWindowExW(0, L"rhitest", L"rhitest", WS_OVERLAPPEDWINDOW, 40, 40, w, h, NULL, NULL,
                               GetModuleHandleW(NULL), NULL);
    RhiDesc rd = { be, wnd, w, h, 0, msaa, debug };
    RhiDevice *dev = wnd ? rhi_create(&rd) : NULL;
    Scene s;
    int rc = 1;
    if (!dev) {
        printf("%s: does not start here: %s\n", name, wnd ? rhi_error() : "no window");
        if (wnd) DestroyWindow(wnd);
        return -1;
    }
    ShowWindow(wnd, SW_SHOWNOACTIVATE);
    printf("%s: %s\n", name, rhi_backend_name(dev));
    if (scene_make(&s, dev, w, h)) printf("%s: %s\n", name, rhi_error());
    else
        for (int c = rc = 0; c < C_COUNT && !rc; c++) {
            if (c == C_AGAIN) {   /* the window's size and the target's, back and forth; the buffers and textures stay */
                Scene t;
                rhi_present(dev);
                SetWindowPos(wnd, NULL, 0, 0, w + 90, h - 40, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                rhi_resize(dev, w + 60, h - 80);
                rhi_present(dev);
                if (rhi_set_options(dev, w2, h2, msaa > 1 ? 1 : 4, 1) < 0) rc = 1;
                rhi_present(dev);
                rhi_begin_frame(dev);
                rhi_present(dev);
                if (rhi_set_options(dev, w2, h2, msaa, 0) < 0) rc = 1;
                t = s;
                t.w = w2, t.h = h2;
                make_camera(w2, h2);
                draw_case(&t, c);
            } else
                draw_case(&s, c);
            if (rhi_read_pixels(dev, pic + (size_t)c * w * h)) rc = 1;
            if (rc) printf("%s: %s\n", name, rhi_error());
            rhi_present(dev);
            pump();
        }
    scene_free(&s);
    rhi_destroy(dev);
    DestroyWindow(wnd);
    pump();
    return rc;
}

/* is q's pixel within the range of p's 3 x 3 there, channel by channel? */
static int near_enough(const uint8_t *p, const uint8_t *q, int x, int y, int w, int h, int tol)
{
    for (int k = 0; k < 4; k++) {
        int lo = 255, hi = 0, v = q[(y * w + x) * 4 + k];
        for (int j = y > 0 ? y - 1 : 0; j <= y + 1 && j < h; j++)
            for (int i = x > 0 ? x - 1 : 0; i <= x + 1 && i < w; i++) {
                int e = p[(j * w + i) * 4 + k];
                if (e < lo) lo = e;
                if (e > hi) hi = e;
            }
        if (v < lo - tol || v > hi + tol) return 0;
    }
    return 1;
}

static void save(const char *dir, const char *what, const char *be, const uint32_t *p, int w, int h)
{
    char path[600];
    snprintf(path, sizeof path, "%s/%s_%s.png", dir, what, be);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    png_write_alpha(f, p, w, h, (size_t)w * 4);
    fclose(f);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; RhiBackend be; } known[MAXB] = {
        { "d3d11", RHI_BACKEND_D3D11 }, { "vulkan", RHI_BACKEND_VULKAN }, { "d3d9", RHI_BACKEND_D3D9 },
    };
    const char *list = "d3d11,vulkan,d3d9", *out = NULL;
    int w = 320, h = 240, msaa = 1, debug = 0, need = 2, tol = 2;
    double max_bad = -1;                /* 0.2 % of the pixels, 1 % with samples */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--debug")) { debug = 1; continue; }
        if (!v) { fprintf(stderr, "rhitest: %s?\n", a); return 2; }
        if (!strcmp(a, "--backends")) list = v;
        else if (!strcmp(a, "--need")) need = atoi(v);
        else if (!strcmp(a, "--msaa")) msaa = atoi(v);
        else if (!strcmp(a, "--out")) out = v;
        else if (!strcmp(a, "--tolerance")) tol = atoi(v);
        else if (!strcmp(a, "--max-bad")) max_bad = atof(v);
        else if (!strcmp(a, "--size") && sscanf(v, "%dx%d", &w, &h) == 2 && w >= 200 && h >= 200 && w <= 4096 && h <= 4096) {}
        else { fprintf(stderr, "rhitest: %s %s?\n", a, v); return 2; }
        i++;
    }
    if (max_bad < 0) max_bad = msaa > 1 ? 0.01 : 0.002;
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = DefWindowProcW, wc.hInstance = GetModuleHandleW(NULL), wc.lpszClassName = L"rhitest";
    RegisterClassW(&wc);
    make_mesh();
    if (out) CreateDirectoryA(out, NULL);

    uint32_t *pic[MAXB] = { 0 };
    const char *name[MAXB];
    int n = 0, failed = 0, cases = 0;
    char buf[64];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *t = strtok(buf, ","); t && n < MAXB; t = strtok(NULL, ",")) {
        int k = 0;
        while (k < MAXB && strcmp(known[k].name, t)) k++;
        if (k == MAXB) { fprintf(stderr, "rhitest: no backend %s\n", t); return 2; }
        if (!(pic[n] = calloc((size_t)w * h * C_COUNT, 4))) return 2;
        int rc = run(name[n] = known[k].name, known[k].be, w, h, msaa, debug, pic[n]);
        if (rc > 0) failed++;
        if (rc) free(pic[n]), pic[n] = NULL;
        else n++;
        fflush(stdout);
    }
    for (int c = 0; c < C_COUNT && n; c++) {
        const char *what = c < RHI_PIPE_COUNT ? pipe_name[c] : case_name[c - RHI_PIPE_COUNT];
        const int cw = c == C_AGAIN ? w / 2 + 3 : w, ch = c == C_AGAIN ? h / 2 + 1 : h, np = cw * ch;
        const uint32_t *r = pic[0] + (size_t)c * w * h;
        int drawn = 0;
        for (int i = 0; i < np; i++) drawn += r[i] != r[0];
        if (drawn < np / 100) printf("%-26s %s draws nothing\n", what, name[0]), failed++;
        for (int b = 1; b < n; b++, cases++) {
            const uint8_t *p = (const uint8_t *)r, *q = (const uint8_t *)(pic[b] + (size_t)c * w * h);
            int bad = 0, worst = 0;
            for (int i = 0; i < np; i++) {
                int m = 0;
                for (int k = 0; k < 4; k++) {
                    int e = abs(p[i * 4 + k] - q[i * 4 + k]);
                    if (e > m) m = e;
                }
                if (m > tol && msaa > 1 && near_enough(p, q, i % cw, i / cw, cw, ch, tol)) m = 0;
                bad += m > tol;
                if (m > worst) worst = m;
            }
            int ok = bad <= max_bad * np || c == C_LINES;
            failed += !ok;
            if (!ok || debug)
                printf("%-26s %s vs %s: %d of %d pixels past %d, largest %d  %s\n", what, name[b], name[0], bad, np, tol,
                       worst, ok ? "OK" : "DIFFERENT");
            if (!ok && out) save(out, what, name[0], r, cw, ch), save(out, what, name[b], (const uint32_t *)q, cw, ch);
        }
    }
    for (int b = 0; b < n; b++) free(pic[b]);
    printf("%d cases on %d backends, %d comparisons, %d failed\n", (int)C_COUNT, n, cases, failed);
    if (n < need) printf("%d backends wanted\n", need), failed++;
    return failed != 0;
}
