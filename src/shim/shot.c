/* shot.c - screenshots of the ORIGINAL Strawberry.exe from the d3d9 shim, with the camera they were taken from, to
 * compare with StrawberryRE.exe --view --shot at the same camera (ROADMAP Phase 5, docs/RENDER_STATES.md §7).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * On when StrawberryRE.ini has [Original] Shot=1, or when STRAWBERRYRE_SHOT=<file.png> is set (tools/shotcmp.py).
 *   F12 (the game's window in front) saves the next presented frame. With Shot=1 it goes to shots\orig_NNNN.png next
 *   to the DLL; with STRAWBERRYRE_SHOT to <file>_NNNN.png.
 *   With STRAWBERRYRE_SHOT=<file.png>, the file <file.png>.req appearing also asks for a shot: it is written to
 *   <file.png> and the .req file is deleted. That is how a script asks for one without the window having focus.
 * Each picture gets a text file next to it (<name>.txt): the camera of that frame and the --view arguments that
 * show the same view. The camera is read back (GetTransform: the device is not PURE) at the frame's first draw that
 * is fixed function (no vertex shader), FVF 0x142 or 0x144, an indexed triangle list, with depth on. That is the
 * world pass 0x4208b0 (the sky draws before it, with fans and no depth). The view x projection is then taken apart as
 * src/view.c builds it: right, up and forward rows, eye, xs/ys, near and far plane. The original's camera is
 * mirrored (right = forward x up), so "mirrored 1" is expected.
 * The picture is the backbuffer at Present: what the player sees, 2D included, at the backbuffer's size.
 * The sky of that frame goes with it: every DrawPrimitiveUP triangle fan with FVF 0x142 and no depth test (the
 * backdrop 0x40a5c0, RENDER_STATES.md §2) is listed in the .txt with its 4 vertices, blending and texture, and each
 * texture's level 0 is written as <name>.skyN.png. A request through the .req file also writes <name>.aftersky.png:
 * the off-screen target at the first world draw of the frame, so the sky pass alone. The parallax backdrop of the
 * frame (RENDER_STATES.md §9: DrawPrimitiveUP triangle lists of 2 or 4 triangles, FVF 0x142, every colour 0xFF808080)
 * goes into the .txt as "px" lines, with the sky fan of the same texture. With STRAWBERRYRE_PROBE="x,y;x,y"
 * (target pixels, up to 8) every draw after that point of the same frame is followed by a read-back of those pixels,
 * and each draw that changes one is listed in <name>.probe.txt (call site, draw, FVF, shader, texture, colour). That
 * frame is slow; it answers "which draw put this pixel there".
 * The skinned draws of that frame (an indexed list with a vertex shader bound, after the world pass) are listed as
 * "skin" lines: call site, base vertex, min vertex, vertex count, start index, triangle count, then the 65 constant
 * registers c0..c64 (c17.. = the bone palette, FORMAT_VSH.md §4). tools/skincmp.py matches them to the .hsm packs.
 * The 2D of that frame (every DrawPrimitiveUP of FVF 0x144: the batches 0x423d00 flushes, docs/TEXT.md) is listed as
 * "q2d" lines: primitive type, count, the texture (its size and an index; each texture's level 0 is written once as
 * <name>.q2dN.png), the blend state and every vertex (x, y, z, rhw, colour, u, v). tools/textcmp.py compares them with
 * --view's. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "renderlog.h"
#include "shot.h"
#include "../png.h"

#define SLOT(m) ((int)(offsetof(IDirect3DDevice9Vtbl, m) / sizeof(void *)))

typedef HRESULT (STDMETHODCALLTYPE *PFN_DIP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DPUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, const void *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND,
                                                 const RGNDATA *);
static PFN_DIP g_DIP;
static PFN_Present g_Present;
static PFN_DPUP g_DPUP;
typedef HRESULT (STDMETHODCALLTYPE *PFN_DP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DIPUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void *,
                                               D3DFORMAT, const void *, UINT);
static PFN_DP g_DP;
static PFN_DIPUP g_DIPUP;

#define MAX_PROBE 8
static int g_nprobe, g_probe[MAX_PROBE][2];
static DWORD g_probe_val[MAX_PROBE];
static FILE *g_probe_f;
static IDirect3DSurface9 *g_probe_sys;
static void probe_after(IDirect3DDevice9 *d, const char *what, D3DPRIMITIVETYPE t, UINT n, void *site);


static int g_on;
static char g_dir[MAX_PATH];
static char g_base[MAX_PATH];      /* STRAWBERRYRE_SHOT, or "" */
static char g_req[MAX_PATH + 8];
static DWORD g_frame, g_seq;
static int g_key_down, g_want_key;

typedef struct { float m[4][4]; } M4;
static struct {
    int have;
    DWORD frame;
    M4 world, view, proj;
} g_cam, g_cam_frame;              /* g_cam_frame: being filled in the current frame */

#define MAX_SKY 16
static struct {
    unsigned char v[4][24];      /* xyz, D3DCOLOR, uv */
    IDirect3DBaseTexture9 *tex;  /* not held: the level's frames live as long as the level */
    DWORD blend;
} g_sky[MAX_SKY];
static int g_nsky;
/* the parallax backdrop of the tag-0x400 levels (RENDER_STATES.md §9): 0x433390's packets, which the instance pass
 * draws as DrawPrimitiveUP triangle lists of FVF 0x142 with every colour 0xFF808080 */
#define MAX_PX 128
static struct {
    unsigned char v[12][24];
    UINT n;                      /* triangles */
    IDirect3DBaseTexture9 *tex;
} g_px[MAX_PX];
static int g_npx;
static M4 g_sky_xf[3];             /* WORLD, VIEW, PROJECTION at the frame's first sky fan */
static int g_armed_frames;
static int g_armed;                /* .req seen: 1 = save the target at the next world draw, 2 = then take the shot */

static int save_rt(IDirect3DDevice9 *dev, const char *png);

/* the 2D draws of the shot frame (FVF 0x144) */
#define MAX_Q2D 2048
#define MAX_Q2DV 65536
static struct {
    D3DPRIMITIVETYPE t;
    UINT n, first, nv;
    IDirect3DBaseTexture9 *tex;   /* not held */
    DWORD blend, src, dst;
} g_q2d[MAX_Q2D];
static int g_nq2d;
static unsigned char (*g_q2dv)[28];
static UINT g_nq2dv;
/* the HUD's state at the frame's first 2D draw (docs/HUD.md): the spinner's clock [0x5451a4], the gauge's [0x5451b0]
 * and fill [0x5451a8], the frame's dt [[0x50d174]+0x28] and the collectibles taken [0x5593e0]; read in the process
 * (no relocations) */
static int g_hud_ok;
static float g_hud_spin, g_hud_gauge, g_hud_dt, g_hud_fill;
static int g_hud_count;

/* the menus' state at the frame's first 2D draw (docs/MENU.md): the manager [0x5349d4] (44 page pointers, the current
 * page +0xb0), the page's cursor +4 and +0x18, the panel's clock [0x5349dc], the pulse [0x5349d8] and the twenty
 * sparkles' counters [0x4cba40]. The 2D is flushed after the menu's update, so these are the values it drew with */
static int g_menu_ok, g_menu_page, g_menu_cursor, g_menu_i18;
static float g_menu_clock, g_menu_pulse, g_menu_dt, g_menu_f1c;
static int g_menu_vol[2], g_menu_st, g_menu_frame;
static int g_menu_spark[20];

static void read_menu(void)
{
    g_menu_ok = 0;
    if (IsBadReadPtr((const void *)0x5349d4, 0x18) || IsBadReadPtr((const void *)0x4cba40, 80)) return;
    const unsigned char *mgr = *(unsigned char *const *)0x5349d4;
    if (!mgr || IsBadReadPtr(mgr, 0xbc)) return;
    const unsigned char *cur = *(unsigned char *const *)(mgr + 0xb0);
    if (!cur || IsBadReadPtr(cur, 0x24)) return;
    g_menu_page = -1;
    for (int i = 0; i < 44; i++)
        if (*(unsigned char *const *)(mgr + 4 * i) == cur) g_menu_page = i;
    memcpy(&g_menu_cursor, cur + 4, 4);
    memcpy(&g_menu_i18, cur + 0x18, 4);
    memcpy(&g_menu_clock, (const void *)0x5349dc, 4);
    memcpy(&g_menu_pulse, (const void *)0x5349d8, 4);
    memcpy(g_menu_spark, (const void *)0x4cba40, 80);
    memcpy(&g_menu_dt, (const void *)0x4cb994, 4);   /* the dt of the last update */
    memcpy(g_menu_vol, (const void *)0x4d5468, 8);   /* the sound effects' and the music's volume */
    memcpy(&g_menu_st, cur + 0x20, 4);               /* the second base's state */
    memcpy(&g_menu_f1c, cur + 0x1c, 4);              /* page 1's intro clock (its state is +0x18) */
    g_menu_frame = -1;                               /* App+0xc8, App::Frame's counter: tools/menucmp.py's snapshot */
    const unsigned char *app = IsBadReadPtr((const void *)0x4d62d0, 4) ? NULL : *(unsigned char *const *)0x4d62d0;
    if (app && !IsBadReadPtr(app + 0xc8, 4)) memcpy(&g_menu_frame, app + 0xc8, 4);
    g_menu_ok = 1;
}

static void read_hud(void)
{
    read_menu();
    g_hud_ok = 0;
    if (IsBadReadPtr((const void *)0x5451a4, 16) || IsBadReadPtr((const void *)0x5593e0, 4) ||
        IsBadReadPtr((const void *)0x50d174, 4))
        return;
    const unsigned char *clock = *(unsigned char *const *)0x50d174;
    if (!clock || IsBadReadPtr(clock + 0x28, 4)) return;
    memcpy(&g_hud_spin, (const void *)0x5451a4, 4);
    memcpy(&g_hud_gauge, (const void *)0x5451b0, 4);
    memcpy(&g_hud_fill, (const void *)0x5451a8, 4);
    memcpy(&g_hud_dt, clock + 0x28, 4);
    memcpy(&g_hud_count, (const void *)0x5593e0, 4);
    g_hud_ok = 1;
}

/* the skinned draws of the shot frame */
#define MAX_SKIN 1024
static struct {
    void *site;
    INT base;
    UINT minv, nv, start, n;
    float c[65][4];
} *g_skin;
static int g_nskin;

static M4 mul(const M4 *a, const M4 *b)
{
    M4 r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j] +
                        a->m[i][3] * b->m[3][j];
    return r;
}

static HRESULT STDMETHODCALLTYPE hk_DIP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, INT base, UINT minv, UINT nv,
                                        UINT start, UINT n)
{
    if (!g_cam_frame.have && t == D3DPT_TRIANGLELIST) {
        DWORD fvf = 0, z = 0;
        IDirect3DVertexShader9 *vs = NULL;
        IDirect3DDevice9_GetVertexShader(d, &vs);
        if (vs) IDirect3DVertexShader9_Release(vs);
        IDirect3DDevice9_GetFVF(d, &fvf);
        IDirect3DDevice9_GetRenderState(d, D3DRS_ZENABLE, &z);
        if (!vs && z && (fvf == 0x142 || fvf == 0x144)) {
            IDirect3DDevice9_GetTransform(d, D3DTS_WORLD, (D3DMATRIX *)&g_cam_frame.world);
            IDirect3DDevice9_GetTransform(d, D3DTS_VIEW, (D3DMATRIX *)&g_cam_frame.view);
            IDirect3DDevice9_GetTransform(d, D3DTS_PROJECTION, (D3DMATRIX *)&g_cam_frame.proj);
            g_cam_frame.frame = g_frame;
            g_cam_frame.have = 1;
            if (g_armed == 1) {
                char name[MAX_PATH + 32];
                snprintf(name, sizeof name, "%s.aftersky.png", g_base);
                save_rt(d, name);
                g_armed = 2;
            }
        }
    }
    if (g_armed == 2 && t == D3DPT_TRIANGLELIST && g_nskin < MAX_SKIN &&
        (g_skin || (g_skin = calloc(MAX_SKIN, sizeof *g_skin)))) {
        IDirect3DVertexShader9 *vs = NULL;
        IDirect3DDevice9_GetVertexShader(d, &vs);
        if (vs) {
            IDirect3DVertexShader9_Release(vs);
            g_skin[g_nskin].site = __builtin_return_address(0);
            g_skin[g_nskin].base = base, g_skin[g_nskin].minv = minv, g_skin[g_nskin].nv = nv;
            g_skin[g_nskin].start = start, g_skin[g_nskin].n = n;
            if (SUCCEEDED(IDirect3DDevice9_GetVertexShaderConstantF(d, 0, &g_skin[g_nskin].c[0][0], 65))) g_nskin++;
        }
    }
    HRESULT hr = g_DIP(d, t, base, minv, nv, start, n);
    probe_after(d, "DIP", t, n, __builtin_return_address(0));
    return hr;
}

static void put_m4(FILE *f, const char *name, const M4 *m)
{
    fprintf(f, "%s", name);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) fprintf(f, " %.9g", m->m[i][j]);
    fprintf(f, "\n");
}

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* the camera text: the matrices, and the view x projection taken apart (see the top comment) */
static void write_camera(FILE *f, int w, int h)
{
    fprintf(f, "image %dx%d\nframe %lu\n", w, h, (unsigned long)g_frame);
    if (!g_cam.have) {
        fprintf(f, "camera none\n");
        return;
    }
    fprintf(f, "camera_frame %lu\n", (unsigned long)g_cam.frame);
    put_m4(f, "world", &g_cam.world);
    put_m4(f, "view", &g_cam.view);
    put_m4(f, "proj", &g_cam.proj);
    M4 vp = mul(&g_cam.view, &g_cam.proj);
    put_m4(f, "viewproj", &vp);
    const float (*m)[4] = vp.m;
    float c0[3] = { m[0][0], m[1][0], m[2][0] }, c1[3] = { m[0][1], m[1][1], m[2][1] };
    float c2[3] = { m[0][2], m[1][2], m[2][2] }, fw[3] = { m[0][3], m[1][3], m[2][3] };
    float xs = sqrtf(dot3(c0, c0)), ys = sqrtf(dot3(c1, c1)), fl = sqrtf(dot3(fw, fw));
    if (!(xs > 0) || !(ys > 0) || !(fl > 0)) {
        fprintf(f, "camera unreadable\n");
        return;
    }
    float r[3], u[3];
    for (int k = 0; k < 3; k++) r[k] = c0[k] / xs, u[k] = c1[k] / ys, fw[k] /= fl;
    float a = dot3(c2, fw) / fl, b = m[3][2] - a * m[3][3];
    float zn = a ? -b / a : 0, zf = a != 1 ? a * zn / (a - 1) : 0;
    float re = -m[3][0] / xs, ue = -m[3][1] / ys, fe = -m[3][3] / fl;
    float eye[3];
    for (int k = 0; k < 3; k++) eye[k] = re * r[k] + ue * u[k] + fe * fw[k];
    const float pi = 3.14159265f;
    float yaw = atan2f(fw[0], fw[2]), pitch = asinf(fw[1] > 1 ? 1 : fw[1] < -1 ? -1 : fw[1]);
    /* the mirrored right of src/view.c, forward x up, and the roll against it */
    float mr[3] = { -fw[2], 0, fw[0] }, ml = sqrtf(dot3(mr, mr));
    float cr[3] = { r[1] * u[2] - r[2] * u[1], r[2] * u[0] - r[0] * u[2], r[0] * u[1] - r[1] * u[0] };
    int mirrored = dot3(cr, fw) < 0;
    float roll = 0;
    if (ml > 1e-6f) {
        float d = dot3(r, mr) / ml;
        if (!mirrored) d = -d;
        roll = acosf(d > 1 ? 1 : d < -1 ? -1 : d) * 180 / pi;
    }
    float fovy = 2 * atanf(1 / ys) * 180 / pi;
    fprintf(f, "right %.6f %.6f %.6f\nup %.6f %.6f %.6f\nforward %.6f %.6f %.6f\n", r[0], r[1], r[2], u[0], u[1],
            u[2], fw[0], fw[1], fw[2]);
    fprintf(f, "eye %.3f %.3f %.3f\nyaw %.3f\npitch %.3f\nroll %.3f\nmirrored %d\n", eye[0], eye[1], eye[2],
            yaw * 180 / pi, pitch * 180 / pi, roll, mirrored);
    fprintf(f, "xs %.6f\nys %.6f\naspect %.6f\nfovy %.4f\nznear %.4f\nzfar %.1f\n", xs, ys, ys / xs, fovy, zn, zf);
    fprintf(f, "view_args --size %dx%d --fov %.4f --cam %.3f,%.3f,%.3f,%.4f,%.4f\n", w, h, fovy, eye[0], eye[1],
            eye[2], yaw * 180 / pi, pitch * 180 / pi);
}

static HRESULT STDMETHODCALLTYPE hk_DPUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT n, const void *v, UINT stride)
{
    if (t == D3DPT_TRIANGLEFAN && n == 2 && stride == 24 && g_nsky < MAX_SKY) {
        DWORD fvf = 0, z = 1;
        IDirect3DDevice9_GetFVF(d, &fvf);
        IDirect3DDevice9_GetRenderState(d, D3DRS_ZENABLE, &z);
        if (fvf == 0x142 && !z) {
            if (!g_nsky) {
                IDirect3DDevice9_GetTransform(d, D3DTS_WORLD, (D3DMATRIX *)&g_sky_xf[0]);
                IDirect3DDevice9_GetTransform(d, D3DTS_VIEW, (D3DMATRIX *)&g_sky_xf[1]);
                IDirect3DDevice9_GetTransform(d, D3DTS_PROJECTION, (D3DMATRIX *)&g_sky_xf[2]);
            }
            memcpy(g_sky[g_nsky].v, v, sizeof g_sky[g_nsky].v);
            IDirect3DBaseTexture9 *tex = NULL;
            IDirect3DDevice9_GetTexture(d, 0, &tex);
            if (tex) IDirect3DBaseTexture9_Release(tex);
            g_sky[g_nsky].tex = tex;
            IDirect3DDevice9_GetRenderState(d, D3DRS_ALPHABLENDENABLE, &g_sky[g_nsky].blend);
            g_nsky++;
        }
    }
    if (t == D3DPT_TRIANGLELIST && (n == 2 || n == 4) && stride == 24 && g_npx < MAX_PX) {
        const unsigned char *b = v;
        int ok = 1;
        for (UINT k = 0; k < n * 3 && ok; k++) {
            DWORD c;
            memcpy(&c, b + 24 * k + 12, 4);
            ok = c == 0xFF808080u;
        }
        DWORD fvf = 0;
        IDirect3DDevice9_GetFVF(d, &fvf);
        if (ok && fvf == 0x142) {
            memcpy(g_px[g_npx].v, v, 24 * 3 * n);
            g_px[g_npx].n = n;
            IDirect3DBaseTexture9 *tex = NULL;
            IDirect3DDevice9_GetTexture(d, 0, &tex);
            if (tex) IDirect3DBaseTexture9_Release(tex);
            g_px[g_npx].tex = tex;
            g_npx++;
        }
    }
    if (g_armed == 2 && stride == 28 && g_nq2d < MAX_Q2D) {
        DWORD fvf = 0;
        IDirect3DDevice9_GetFVF(d, &fvf);
        UINT nv = t == D3DPT_TRIANGLELIST ? n * 3 : t == D3DPT_TRIANGLESTRIP || t == D3DPT_TRIANGLEFAN ? n + 2 : 0;
        if (!g_q2dv) g_q2dv = malloc(sizeof *g_q2dv * MAX_Q2DV);
        if (fvf == 0x144 && nv && g_q2dv && g_nq2dv + nv <= MAX_Q2DV) {
            if (!g_nq2d) read_hud();
            g_q2d[g_nq2d].t = t, g_q2d[g_nq2d].n = n, g_q2d[g_nq2d].first = g_nq2dv, g_q2d[g_nq2d].nv = nv;
            memcpy(g_q2dv[g_nq2dv], v, 28 * nv);
            g_nq2dv += nv;
            IDirect3DBaseTexture9 *tex = NULL;
            IDirect3DDevice9_GetTexture(d, 0, &tex);
            if (tex) IDirect3DBaseTexture9_Release(tex);
            g_q2d[g_nq2d].tex = tex;
            IDirect3DDevice9_GetRenderState(d, D3DRS_ALPHABLENDENABLE, &g_q2d[g_nq2d].blend);
            IDirect3DDevice9_GetRenderState(d, D3DRS_SRCBLEND, &g_q2d[g_nq2d].src);
            IDirect3DDevice9_GetRenderState(d, D3DRS_DESTBLEND, &g_q2d[g_nq2d].dst);
            g_nq2d++;
        }
    }
    HRESULT hr = g_DPUP(d, t, n, v, stride);
    probe_after(d, "DPUP", t, n, __builtin_return_address(0));
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_DP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT start, UINT n)
{
    HRESULT hr = g_DP(d, t, start, n);
    probe_after(d, "DP", t, n, __builtin_return_address(0));
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_DIPUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT minv, UINT nv, UINT n,
                                          const void *ix, D3DFORMAT fmt, const void *v, UINT stride)
{
    HRESULT hr = g_DIPUP(d, t, minv, nv, n, ix, fmt, v, stride);
    probe_after(d, "DIPUP", t, n, __builtin_return_address(0));
    return hr;
}

/* level 0 of a 2D A8R8G8B8 texture -> png */
static void dump_texture(IDirect3DBaseTexture9 *bt, const char *png)
{
    IDirect3DTexture9 *t = (IDirect3DTexture9 *)bt;
    D3DSURFACE_DESC sd;
    D3DLOCKED_RECT lr;
    if (IDirect3DBaseTexture9_GetType(bt) != D3DRTYPE_TEXTURE || FAILED(IDirect3DTexture9_GetLevelDesc(t, 0, &sd)) ||
        (sd.Format != D3DFMT_A8R8G8B8 && sd.Format != D3DFMT_X8R8G8B8) ||
        FAILED(IDirect3DTexture9_LockRect(t, 0, &lr, NULL, D3DLOCK_READONLY)))
        return;
    FILE *f = fopen(png, "wb");
    if (f) {
        png_write(f, lr.pBits, (int)sd.Width, (int)sd.Height, (size_t)lr.Pitch);
        fclose(f);
    }
    IDirect3DTexture9_UnlockRect(t, 0);
}

static void write_sky(FILE *f, const char *png)
{
    if (g_nsky) {
        put_m4(f, "sky_world", &g_sky_xf[0]);
        put_m4(f, "sky_view", &g_sky_xf[1]);
        put_m4(f, "sky_proj", &g_sky_xf[2]);
    }
    for (int i = 0; i < g_nsky; i++) {
        int same = -1;
        for (int j = 0; j < i && same < 0; j++)
            if (g_sky[j].tex == g_sky[i].tex) same = j;
        fprintf(f, "sky %d tex %p (= sky%d) blend %lu", i, (void *)g_sky[i].tex, same < 0 ? i : same,
                (unsigned long)g_sky[i].blend);
        for (int k = 0; k < 4; k++) {
            float p[3], uv[2];
            DWORD c;
            memcpy(p, g_sky[i].v[k], 12);
            memcpy(&c, g_sky[i].v[k] + 12, 4);
            memcpy(uv, g_sky[i].v[k] + 16, 8);
            fprintf(f, "  (%.1f %.1f %.1f #%08lx %.4f %.4f)", p[0], p[1], p[2], (unsigned long)c, uv[0], uv[1]);
        }
        fputc('\n', f);
        if (same < 0 && g_sky[i].tex) {
            char name[MAX_PATH + 32];
            snprintf(name, sizeof name, "%s.sky%d.png", png, i);
            dump_texture(g_sky[i].tex, name);
        }
    }
    for (int i = 0; i < g_npx; i++) {   /* tex = the sky fan with the same texture: layer x 4 + frame */
        int same = -1;
        for (int j = 0; j < g_nsky && same < 0; j++)
            if (g_sky[j].tex == g_px[i].tex) same = j;
        fprintf(f, "px %d sky %d n %u", i, same, g_px[i].n);
        for (UINT k = 0; k < g_px[i].n * 3; k++) {
            float p[3], uv[2];
            memcpy(p, g_px[i].v[k], 12);
            memcpy(uv, g_px[i].v[k] + 16, 8);
            fprintf(f, "  (%.2f %.2f %.2f %.5f %.5f)", p[0], p[1], p[2], uv[0], uv[1]);
        }
        fputc('\n', f);
    }
}

static void write_q2d(FILE *f, const char *png)
{
    if (g_nq2d && g_hud_ok)
        fprintf(f, "hud spin %.9g gauge %.9g fill %.9g dt %.9g count %d\n", g_hud_spin, g_hud_gauge, g_hud_fill,
                g_hud_dt, g_hud_count);
    if (g_nq2d && g_menu_ok) {
        /* page 0x24 keeps its flag in +0x18; the others' cursor is +4 */
        fprintf(f, "menu page %d cursor %d clock %.9g pulse %.9g spark", g_menu_page,
                g_menu_page == 0x24 ? g_menu_i18 : g_menu_cursor, g_menu_clock, g_menu_pulse);
        for (int i = 0; i < 20; i++) fprintf(f, " %d", g_menu_spark[i]);
        fprintf(f, " dt %.9g vol %d %d st %d p18 %d p1c %.9g frame %d\n", g_menu_dt, g_menu_vol[0], g_menu_vol[1],
                g_menu_st, g_menu_i18, g_menu_f1c, g_menu_frame);
    }
    for (int i = 0; i < g_nq2d; i++) {
        int same = -1;
        for (int j = 0; j < i && same < 0; j++)
            if (g_q2d[j].tex == g_q2d[i].tex) same = j;
        int idx = same < 0 ? i : same;
        UINT w = 0, h = 0;
        if (g_q2d[i].tex && IDirect3DBaseTexture9_GetType(g_q2d[i].tex) == D3DRTYPE_TEXTURE) {
            D3DSURFACE_DESC sd;
            if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9 *)g_q2d[i].tex, 0, &sd)))
                w = sd.Width, h = sd.Height;
        }
        fprintf(f, "q2d %d prim %d n %u tex %d %ux%u blend %lu %lu/%lu", i, (int)g_q2d[i].t, g_q2d[i].n,
                g_q2d[i].tex ? idx : -1, w, h, (unsigned long)g_q2d[i].blend, (unsigned long)g_q2d[i].src,
                (unsigned long)g_q2d[i].dst);
        for (UINT k = 0; k < g_q2d[i].nv; k++) {
            float p[4], uv[2];
            DWORD c;
            memcpy(p, g_q2dv[g_q2d[i].first + k], 16);
            memcpy(&c, g_q2dv[g_q2d[i].first + k] + 16, 4);
            memcpy(uv, g_q2dv[g_q2d[i].first + k] + 20, 8);
            fprintf(f, "  (%.3f %.3f %.3f %.3f #%08lx %.5f %.5f)", p[0], p[1], p[2], p[3], (unsigned long)c, uv[0],
                    uv[1]);
        }
        fputc('\n', f);
        if (same < 0 && g_q2d[i].tex) {
            char name[MAX_PATH + 32];
            snprintf(name, sizeof name, "%s.q2d%d.png", png, i);
            dump_texture(g_q2d[i].tex, name);
        }
    }
}

/* the backbuffer -> <png>, the camera -> <png>.txt; both through a .tmp and a rename, the picture last */
static int take(IDirect3DDevice9 *dev, const char *png)
{
    IDirect3DSurface9 *bb = NULL, *rt = NULL, *sys = NULL;
    D3DSURFACE_DESC d;
    int rc = -1;
    if (FAILED(IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return -1;
    if (FAILED(IDirect3DSurface9_GetDesc(bb, &d))) goto done;
    if (d.Format != D3DFMT_X8R8G8B8 && d.Format != D3DFMT_A8R8G8B8) goto done;
    IDirect3DSurface9 *src = bb;
    if (d.MultiSampleType != D3DMULTISAMPLE_NONE) {   /* GetRenderTargetData needs a resolved surface */
        if (FAILED(IDirect3DDevice9_CreateRenderTarget(dev, d.Width, d.Height, d.Format, D3DMULTISAMPLE_NONE, 0,
                                                        FALSE, &rt, NULL)) ||
            FAILED(IDirect3DDevice9_StretchRect(dev, bb, NULL, rt, NULL, D3DTEXF_NONE)))
            goto done;
        src = rt;
    }
    if (FAILED(IDirect3DDevice9_CreateOffscreenPlainSurface(dev, d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM,
                                                            &sys, NULL)) ||
        FAILED(IDirect3DDevice9_GetRenderTargetData(dev, src, sys)))
        goto done;
    char tmp[MAX_PATH + 16], txt[MAX_PATH + 16];
    snprintf(txt, sizeof txt, "%s.txt", png);
    snprintf(tmp, sizeof tmp, "%s.tmp", txt);
    FILE *f = fopen(tmp, "w");
    if (!f) goto done;
    fprintf(f, "# StrawberryRE: screenshot of the original Strawberry.exe (src/shim/shot.c)\n");
    write_camera(f, (int)d.Width, (int)d.Height);
    write_sky(f, png);
    write_q2d(f, png);
    for (int i = 0; i < g_nskin; i++) {
        fprintf(f, "skin %p %d %u %u %u %u", g_skin[i].site, g_skin[i].base, g_skin[i].minv, g_skin[i].nv,
                g_skin[i].start, g_skin[i].n);
        for (int r = 0; r < 65; r++)
            for (int k = 0; k < 4; k++) fprintf(f, " %.7g", g_skin[i].c[r][k]);
        fputc('\n', f);
    }
    fclose(f);
    MoveFileExA(tmp, txt, MOVEFILE_REPLACE_EXISTING);
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) goto done;
    snprintf(tmp, sizeof tmp, "%s.tmp", png);
    f = fopen(tmp, "wb");
    if (f) {
        rc = png_write(f, lr.pBits, (int)d.Width, (int)d.Height, (size_t)lr.Pitch);
        if (fclose(f)) rc = -1;
    }
    IDirect3DSurface9_UnlockRect(sys);
    if (!rc && !MoveFileExA(tmp, png, MOVEFILE_REPLACE_EXISTING)) rc = -1;
done:
    if (sys) IDirect3DSurface9_Release(sys);
    if (rt) IDirect3DSurface9_Release(rt);
    IDirect3DSurface9_Release(bb);
    return rc;
}

/* the current render target (not multisampled, 32-bit) -> png */
static int save_rt(IDirect3DDevice9 *dev, const char *png)
{
    IDirect3DSurface9 *rt = NULL, *sys = NULL;
    D3DSURFACE_DESC d;
    D3DLOCKED_RECT lr;
    int rc = -1;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(dev, 0, &rt)) || !rt) return -1;
    if (SUCCEEDED(IDirect3DSurface9_GetDesc(rt, &d)) && d.MultiSampleType == D3DMULTISAMPLE_NONE &&
        (d.Format == D3DFMT_X8R8G8B8 || d.Format == D3DFMT_A8R8G8B8) &&
        SUCCEEDED(IDirect3DDevice9_CreateOffscreenPlainSurface(dev, d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM,
                                                               &sys, NULL)) &&
        SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(dev, rt, sys)) &&
        SUCCEEDED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) {
        FILE *f = fopen(png, "wb");
        if (f) {
            rc = png_write(f, lr.pBits, (int)d.Width, (int)d.Height, (size_t)lr.Pitch);
            if (fclose(f)) rc = -1;
        }
        IDirect3DSurface9_UnlockRect(sys);
    }
    if (sys) IDirect3DSurface9_Release(sys);
    IDirect3DSurface9_Release(rt);
    return rc;
}

/* the probe pixels of the current target; 0 = read */
static int probe_read(IDirect3DDevice9 *d, DWORD *out)
{
    IDirect3DSurface9 *rt = NULL;
    D3DSURFACE_DESC sd;
    D3DLOCKED_RECT lr;
    int rc = -1;
    if (FAILED(IDirect3DDevice9_GetRenderTarget(d, 0, &rt)) || !rt) return -1;
    if (SUCCEEDED(IDirect3DSurface9_GetDesc(rt, &sd)) && sd.MultiSampleType == D3DMULTISAMPLE_NONE) {
        if (!g_probe_sys)
            IDirect3DDevice9_CreateOffscreenPlainSurface(d, sd.Width, sd.Height, sd.Format, D3DPOOL_SYSTEMMEM,
                                                         &g_probe_sys, NULL);
        D3DSURFACE_DESC ss;
        if (g_probe_sys && SUCCEEDED(IDirect3DSurface9_GetDesc(g_probe_sys, &ss)) && ss.Width == sd.Width &&
            ss.Height == sd.Height && ss.Format == sd.Format &&
            SUCCEEDED(IDirect3DDevice9_GetRenderTargetData(d, rt, g_probe_sys)) &&
            SUCCEEDED(IDirect3DSurface9_LockRect(g_probe_sys, &lr, NULL, D3DLOCK_READONLY))) {
            for (int i = 0; i < g_nprobe; i++) {
                int x = g_probe[i][0], y = g_probe[i][1];
                out[i] = x < (int)sd.Width && y < (int)sd.Height
                    ? *(const DWORD *)((const char *)lr.pBits + (size_t)y * lr.Pitch + (size_t)x * 4) : 0;
            }
            IDirect3DSurface9_UnlockRect(g_probe_sys);
            rc = 0;
        }
    }
    IDirect3DSurface9_Release(rt);
    return rc;
}

static void probe_after(IDirect3DDevice9 *d, const char *what, D3DPRIMITIVETYPE t, UINT n, void *site)
{
    if (g_armed != 2 || !g_nprobe) return;
    DWORD now[MAX_PROBE];
    if (!g_probe_f) {
        char name[MAX_PATH + 32];
        snprintf(name, sizeof name, "%s.probe.txt", g_base);
        if (!(g_probe_f = fopen(name, "w"))) return;
        if (probe_read(d, g_probe_val)) return;
        for (int i = 0; i < g_nprobe; i++)
            fprintf(g_probe_f, "start (%d,%d) %08lx\n", g_probe[i][0], g_probe[i][1], (unsigned long)g_probe_val[i]);
    }
    if (probe_read(d, now)) return;
    for (int i = 0; i < g_nprobe; i++) {
        if (now[i] == g_probe_val[i]) continue;
        DWORD fvf = 0, ab = 0, src = 0, dst = 0, z = 0;
        IDirect3DVertexShader9 *vs = NULL;
        IDirect3DBaseTexture9 *tex = NULL;
        IDirect3DDevice9_GetFVF(d, &fvf);
        IDirect3DDevice9_GetVertexShader(d, &vs);
        if (vs) IDirect3DVertexShader9_Release(vs);
        IDirect3DDevice9_GetTexture(d, 0, &tex);
        if (tex) IDirect3DBaseTexture9_Release(tex);
        IDirect3DDevice9_GetRenderState(d, D3DRS_ALPHABLENDENABLE, &ab);
        IDirect3DDevice9_GetRenderState(d, D3DRS_SRCBLEND, &src);
        IDirect3DDevice9_GetRenderState(d, D3DRS_DESTBLEND, &dst);
        IDirect3DDevice9_GetRenderState(d, D3DRS_ZENABLE, &z);
        fprintf(g_probe_f, "(%d,%d) %08lx -> %08lx  %s site %p prim %d n %u fvf %03lx vs %p tex %p blend %lu %lu/%lu z %lu\n",
                g_probe[i][0], g_probe[i][1], (unsigned long)g_probe_val[i], (unsigned long)now[i], what, site, (int)t,
                n, (unsigned long)fvf, (void *)vs, (void *)tex, (unsigned long)ab, (unsigned long)src,
                (unsigned long)dst, (unsigned long)z);
        g_probe_val[i] = now[i];
    }
}

/* F12, on its way down, while a window of this process is in front */
static int key_pressed(void)
{
    int down = (GetAsyncKeyState(VK_F12) & 0x8000) != 0;
    int edge = down && !g_key_down;
    g_key_down = down;
    if (!edge) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

static HRESULT STDMETHODCALLTYPE hk_Present(IDirect3DDevice9 *d, const RECT *a, const RECT *b, HWND w,
                                            const RGNDATA *rg)
{
    g_frame++;
    if (g_cam_frame.have) g_cam = g_cam_frame;   /* a frame without a world draw (menus) keeps the last camera */
    g_cam_frame.have = 0;
    if (key_pressed()) g_want_key = 1;
    if (g_want_key) {
        char png[MAX_PATH + 32];
        if (g_base[0]) {
            size_t n = strlen(g_base);
            if (n > 4 && !_stricmp(g_base + n - 4, ".png")) n -= 4;
            snprintf(png, sizeof png, "%.*s_%04lu.png", (int)n, g_base, (unsigned long)++g_seq);
        } else {
            char sub[MAX_PATH + 8];
            snprintf(sub, sizeof sub, "%sshots", g_dir);
            CreateDirectoryA(sub, NULL);
            do snprintf(png, sizeof png, "%s\\orig_%04lu.png", sub, (unsigned long)++g_seq);
            while (GetFileAttributesA(png) != INVALID_FILE_ATTRIBUTES && g_seq < 10000);
        }
        take(d, png);
        g_want_key = 0;
    }
    if (g_armed == 2) {   /* the frame whose sky pass was saved: its picture and sky go with it */
        if (g_probe_f) fclose(g_probe_f), g_probe_f = NULL;
        take(d, g_base);
        DeleteFileA(g_req);
        g_armed = 0;
    } else if (g_req[0] && !g_armed && (g_frame & 7) == 0 && GetFileAttributesA(g_req) != INVALID_FILE_ATTRIBUTES)
        g_armed = 1;
    else if (g_armed == 1 && ++g_armed_frames > 120) {   /* no world draw (menus): take it without the sky pass */
        take(d, g_base);
        DeleteFileA(g_req);
        g_armed = 0;
    }
    if (!g_armed) g_armed_frames = 0;
    g_nsky = 0;
    g_npx = 0;
    g_nskin = 0;
    g_nq2d = 0;
    g_nq2dv = 0;
    return g_Present(d, a, b, w, rg);
}

int shot_init(const char *dir)
{
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    DWORD n = GetEnvironmentVariableA("STRAWBERRYRE_SHOT", g_base, sizeof g_base);
    if (n && n < sizeof g_base) {
        snprintf(g_req, sizeof g_req, "%s.req", g_base);
        char pr[256];
        DWORD m = GetEnvironmentVariableA("STRAWBERRYRE_PROBE", pr, sizeof pr);
        for (char *p = m && m < sizeof pr ? pr : NULL; p && *p && g_nprobe < MAX_PROBE;) {
            int x, y, used = 0;
            if (sscanf(p, "%d,%d%n", &x, &y, &used) != 2 || x < 0 || y < 0) break;
            g_probe[g_nprobe][0] = x, g_probe[g_nprobe][1] = y, g_nprobe++;
            p += used;
            while (*p == ';' || *p == ' ') p++;
        }
    } else {
        g_base[0] = 0;
        char ini[MAX_PATH + 32];
        snprintf(ini, sizeof ini, "%sStrawberryRE.ini", dir);
        if (!GetPrivateProfileIntA("Original", "Shot", 0, ini)) return 0;
    }
    g_on = 1;
    return 1;
}

void shot_device(IDirect3DDevice9 *dev, rlog_patch_fn patch)
{
    if (!g_on || !dev) return;
    void **vt = *(void ***)dev;
    patch(vt, SLOT(DrawIndexedPrimitive), (void *)hk_DIP, (void **)&g_DIP);
    patch(vt, SLOT(Present), (void *)hk_Present, (void **)&g_Present);
    patch(vt, SLOT(DrawPrimitiveUP), (void *)hk_DPUP, (void **)&g_DPUP);
    patch(vt, SLOT(DrawPrimitive), (void *)hk_DP, (void **)&g_DP);
    patch(vt, SLOT(DrawIndexedPrimitiveUP), (void *)hk_DIPUP, (void **)&g_DIPUP);
}
