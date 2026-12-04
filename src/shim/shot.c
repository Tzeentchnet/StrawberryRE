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
 * The picture is the backbuffer at Present: what the player sees, 2D included, at the backbuffer's size. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "renderlog.h"
#include "shot.h"
#include "../png.h"

#define SLOT(m) ((int)(offsetof(IDirect3DDevice9Vtbl, m) / sizeof(void *)))

typedef HRESULT (STDMETHODCALLTYPE *PFN_DIP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND,
                                                 const RGNDATA *);
static PFN_DIP g_DIP;
static PFN_Present g_Present;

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
        }
    }
    return g_DIP(d, t, base, minv, nv, start, n);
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
    if (g_req[0] && (g_frame & 7) == 0 && GetFileAttributesA(g_req) != INVALID_FILE_ATTRIBUTES) {
        take(d, g_base);
        DeleteFileA(g_req);
    }
    return g_Present(d, a, b, w, rg);
}

int shot_init(const char *dir)
{
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    DWORD n = GetEnvironmentVariableA("STRAWBERRYRE_SHOT", g_base, sizeof g_base);
    if (n && n < sizeof g_base) {
        snprintf(g_req, sizeof g_req, "%s.req", g_base);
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
}
