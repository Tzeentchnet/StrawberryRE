/* render_d3d9.c - the Direct3D 9 backend of the render interface (rhi.h): the fallback where neither D3D11 nor Vulkan
 * starts (old GPUs and drivers, some virtual machines and remote sessions). ROADMAP Phase 5, docs/RENDER_STATES.md §11.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Direct3D 9Ex (every Windows since Vista; no D3DX): its resources outlive a resize, Alt-Tab and a locked screen, so
 * nothing has to be loaded again. d3d9.dll is loaded at run time. The programs are game.hlsl's SM 2.0 builds. Pipelines
 * are render states, set where they differ from the last ones. The frame goes into an off-screen A8R8G8B8 target with a
 * D24S8 buffer (multisampled when asked), and rhi_present stretches it onto the back buffer with the aspect kept.
 *
 * Pixel centres are on integers here and on halves in D3D11 and Vulkan. The 2D's positions are D3D9's own, so
 * ScreenToClip has no shift; the 3D matrices get half a pixel (shift_rows, shift_cols), so that the three backends
 * cover the same pixels. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RHI_IMPL(name) rhi_d3d9_##name   /* rhi_backend.h: rhi.c calls these through rhi_ops_d3d9 */
#include "rhi_backend.h"
#include "../../build/shaders/shaders_dxbc.h"

#define NBLOCK 3
static const struct { UINT reg, nreg; } block[NBLOCK] = {   /* game.hlsl's registers: skin, fixed, node */
    { 0, 65 }, { 80, 5 }, { 0, 21 },
};

struct RhiBuffer {
    IDirect3DVertexBuffer9 *vb;
    IDirect3DIndexBuffer9 *ib;
    size_t size;
    int dynamic;
};

struct RhiTexture {
    IDirect3DTexture9 *tex, *sys;   /* sys: rhi_texture_create_dynamic's copy in system memory */
    IDirect3DSurface9 *rt;          /* rhi_target_create only */
    int w, h;
};

struct RhiDevice {
    HMODULE dll;
    IDirect3D9Ex *d3d;
    IDirect3DDevice9Ex *dev;
    int soft_vp, debug;
    int vsync, msaa, w, h, win_w, win_h;
    int reset;                      /* the window's size or the vsync changed: ResetEx at the next present */
    ULONGLONG retry;                /* after a failed present or reset: not before this */
    HWND hwnd;
    RhiCover cover;
    int want_fs;

    IDirect3DSurface9 *color, *resolved, *depth;   /* resolved = color when msaa == 1 */
    IDirect3DVertexShader9 *vs[RHI_VS_COUNT];
    IDirect3DPixelShader9 *ps[RHI_PS_COUNT];
    IDirect3DVertexDeclaration9 *decl[RHI_LAYOUT_COUNT];
    RhiTexture *white;

    int in_scene;
    DWORD rs[256];                  /* the render states as set, where rs_known */
    unsigned char rs_known[256];
    int pipe;                       /* the current RhiPipeline, -1 none */
    float data[NBLOCK][65 * 4];     /* the constant blocks as uploaded; skin and node share their registers */
    UINT nreg[NBLOCK];              /* how many registers rhi_set_constants gave */
    unsigned dirty;                 /* bit per block */

    RhiBuffer *vb[8], *ib;
    UINT vb_stride[8], vb_offset[8], ib_offset;
    int nvb, vb_dirty;              /* a DrawPrimitiveUP has cleared stream 0 */

    struct { const char *what; HRESULT hr; UINT n; } bad[32];   /* the calls that failed (--debug prints them) */
    UINT nbad;
};

static char err_buf[512];

const char *rhi_error(void) { return err_buf; }

static void set_err(const char *what, HRESULT hr)
{
    snprintf(err_buf, sizeof err_buf, "D3D9: %s failed (0x%08lx)", what, (unsigned long)hr);
}

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* D3D9 has no debug layer on today's Windows: --debug counts the calls that fail instead, and prints each kind once */
static HRESULT chk(RhiDevice *d, const char *what, HRESULT hr)
{
    if (SUCCEEDED(hr)) return hr;
    UINT k = 0;
    while (k < d->nbad && (d->bad[k].what != what || d->bad[k].hr != hr)) k++;
    if (k == sizeof d->bad / sizeof d->bad[0]) return hr;
    if (k == d->nbad) {
        d->bad[d->nbad].what = what, d->bad[d->nbad].hr = hr, d->bad[d->nbad++].n = 0;
        if (d->debug) fprintf(stderr, "D3D9 debug error: %s failed (0x%08lx)\n", what, (unsigned long)hr);
    }
    d->bad[k].n++;
    return hr;
}

/* ---- the program table: rhi.h enums -> the bytecode of build/shaders/shaders_dxbc.h ---- */
static const unsigned char *const vs_code[RHI_VS_COUNT] = {
    sm2_vs_skin2, sm2_vs_cartoon, sm2_vs_xyz, sm2_vs_rhw, sm2_vs_straight, sm2_vs_lightsource, sm2_vs_toon,
    sm2_vs_outline,
};
static const unsigned char vs_block[RHI_VS_COUNT] = { 0, 0, 1, 1, 2, 2, 2, 2 };   /* the block each program reads */
static const unsigned char *const ps_code[RHI_PS_COUNT] = {
    sm2_ps_stage0, sm2_ps_stage0_at, sm2_ps_white, sm2_ps_cartoon, sm2_ps_toon,
};

#define EL(slot, off, type, usage) { slot, off, D3DDECLTYPE_##type, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_##usage, 0 }
static const D3DVERTEXELEMENT9 el_skin[] = {          /* declaration 1: six streams (FORMAT_VSH.md §2) */
    EL(0, 0, FLOAT3, POSITION), EL(1, 0, FLOAT3, NORMAL), EL(2, 0, FLOAT4, BLENDWEIGHT),
    EL(3, 0, D3DCOLOR, BLENDINDICES), EL(4, 0, D3DCOLOR, COLOR), EL(5, 0, FLOAT2, TEXCOORD), D3DDECL_END()
};
static const D3DVERTEXELEMENT9 el_xyz_c_t[] = {       /* FVF 0x142 */
    EL(0, 0, FLOAT3, POSITION), EL(0, 12, D3DCOLOR, COLOR), EL(0, 16, FLOAT2, TEXCOORD), D3DDECL_END()
};
static const D3DVERTEXELEMENT9 el_xyz_n_c_t[] = {     /* FVF 0x152 */
    EL(0, 0, FLOAT3, POSITION), EL(0, 12, FLOAT3, NORMAL), EL(0, 24, D3DCOLOR, COLOR), EL(0, 28, FLOAT2, TEXCOORD),
    D3DDECL_END()
};
static const D3DVERTEXELEMENT9 el_rhw_c_t[] = {       /* FVF 0x144, but POSITION: vs_rhw does what POSITIONT would */
    EL(0, 0, FLOAT4, POSITION), EL(0, 16, D3DCOLOR, COLOR), EL(0, 20, FLOAT2, TEXCOORD), D3DDECL_END()
};
static const D3DVERTEXELEMENT9 *const layouts[RHI_LAYOUT_COUNT] = { el_skin, el_xyz_c_t, el_xyz_n_c_t, el_rhw_c_t };

/* ---- states ---- */
static void rs(RhiDevice *d, D3DRENDERSTATETYPE s, DWORD v)
{
    if (d->rs_known[s] && d->rs[s] == v) return;
    d->rs_known[s] = SUCCEEDED(chk(d, "SetRenderState", IDirect3DDevice9Ex_SetRenderState(d->dev, s, v)));
    d->rs[s] = v;
}

/* what no pipeline changes (docs/RENDER_STATES.md §3), at every frame's start: a ResetEx puts the defaults back */
static void base_states(RhiDevice *d)
{
    memset(d->rs_known, 0, sizeof d->rs_known);
    rs(d, D3DRS_LIGHTING, FALSE);
    rs(d, D3DRS_ALPHATESTENABLE, FALSE);   /* the programs test */
    rs(d, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    rs(d, D3DRS_BLENDOP, D3DBLENDOP_ADD);
    rs(d, D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
    rs(d, D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
    rs(d, D3DRS_MULTISAMPLEANTIALIAS, TRUE);
    for (DWORD i = 0; i < 2; i++) {        /* the one sampler of every draw */
        IDirect3DDevice9Ex_SetSamplerState(d->dev, i, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
        IDirect3DDevice9Ex_SetSamplerState(d->dev, i, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
        IDirect3DDevice9Ex_SetSamplerState(d->dev, i, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        IDirect3DDevice9Ex_SetSamplerState(d->dev, i, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        IDirect3DDevice9Ex_SetSamplerState(d->dev, i, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
    }
}

static void begin_scene(RhiDevice *d)
{
    if (!d->in_scene) d->in_scene = SUCCEEDED(chk(d, "BeginScene", IDirect3DDevice9Ex_BeginScene(d->dev)));
}

static void end_scene(RhiDevice *d)
{
    if (d->in_scene) chk(d, "EndScene", IDirect3DDevice9Ex_EndScene(d->dev));
    d->in_scene = 0;
}

/* ---- the targets ---- */
static void free_main_target(RhiDevice *d)
{
    if (d->resolved == d->color) d->resolved = NULL;
    REL(d->resolved);
    REL(d->color);
    REL(d->depth);
}

static HRESULT make_main_target(RhiDevice *d)
{
    D3DMULTISAMPLE_TYPE ms = d->msaa > 1 ? (D3DMULTISAMPLE_TYPE)d->msaa : D3DMULTISAMPLE_NONE;
    HRESULT hr = IDirect3DDevice9Ex_CreateRenderTarget(d->dev, (UINT)d->w, (UINT)d->h, D3DFMT_A8R8G8B8, ms, 0, FALSE,
                                                       &d->color, NULL);
    if (SUCCEEDED(hr))
        hr = IDirect3DDevice9Ex_CreateDepthStencilSurface(d->dev, (UINT)d->w, (UINT)d->h, D3DFMT_D24S8, ms, 0, FALSE,
                                                          &d->depth, NULL);
    if (FAILED(hr)) return hr;
    if (d->msaa == 1) {
        d->resolved = d->color;
        return hr;
    }
    return IDirect3DDevice9Ex_CreateRenderTarget(d->dev, (UINT)d->w, (UINT)d->h, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE,
                                                 0, FALSE, &d->resolved, NULL);
}

/* the most samples the device has, up to n */
static int samples(RhiDevice *d, int n)
{
    static const D3DFORMAT f[2] = { D3DFMT_A8R8G8B8, D3DFMT_D24S8 };
    for (; n > 1; n >>= 1) {
        int ok = 1;
        for (int i = 0; i < 2; i++)
            ok &= SUCCEEDED(IDirect3D9Ex_CheckDeviceMultiSampleType(d->d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, f[i],
                                                                    TRUE, (D3DMULTISAMPLE_TYPE)n, NULL));
        if (ok) return n;
    }
    return 1;
}

static void present_params(RhiDevice *d, D3DPRESENT_PARAMETERS *pp)
{
    memset(pp, 0, sizeof *pp);
    pp->BackBufferWidth = (UINT)(d->win_w > 0 ? d->win_w : 1);
    pp->BackBufferHeight = (UINT)(d->win_h > 0 ? d->win_h : 1);
    pp->BackBufferFormat = D3DFMT_X8R8G8B8;
    pp->BackBufferCount = 1;
    pp->SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp->hDeviceWindow = d->hwnd;
    pp->Windowed = TRUE;
    pp->PresentationInterval = d->vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
}

/* the back buffer at the window's size and the vsync as asked. The frame just drawn and everything loaded stay */
static void reset(RhiDevice *d)
{
    D3DPRESENT_PARAMETERS pp;
    present_params(d, &pp);
    HRESULT hr = chk(d, "ResetEx", IDirect3DDevice9Ex_ResetEx(d->dev, &pp, NULL));
    if (SUCCEEDED(hr)) d->reset = 0;
    else d->retry = GetTickCount64() + 1000;
}

int rhi_set_options(RhiDevice *d, int w, int h, int msaa, int vsync)
{
    int ow = d->w, oh = d->h, om = d->msaa;
    msaa = samples(d, msaa);
    if (!vsync != !d->vsync) d->reset = 1;
    d->vsync = vsync;
    if (w == ow && h == oh && msaa == om) return msaa;
    end_scene(d);
    IDirect3DDevice9Ex_SetDepthStencilSurface(d->dev, NULL);   /* the next rhi_begin_frame binds the new ones */
    free_main_target(d);
    d->w = w, d->h = h, d->msaa = msaa;
    HRESULT hr = make_main_target(d);
    if (SUCCEEDED(hr)) return msaa;
    snprintf(err_buf, sizeof err_buf, "D3D9: no %dx%d target with %d samples (0x%08lx)", w, h, msaa, (unsigned long)hr);
    free_main_target(d);
    d->w = ow, d->h = oh, d->msaa = om;
    chk(d, "the old target again", make_main_target(d));
    return -1;
}

/* ---- the device ---- */
static RhiDevice *fail(RhiDevice *d, const char *what, HRESULT hr)
{
    set_err(what, hr);
    rhi_destroy(d);
    return NULL;
}

static RhiDevice *lacks(RhiDevice *d, const char *what)
{
    snprintf(err_buf, sizeof err_buf, "D3D9: the device has no %s", what);
    rhi_destroy(d);
    return NULL;
}

RhiDevice *rhi_create(const RhiDesc *desc)
{
    typedef HRESULT (WINAPI *CreateEx)(UINT, IDirect3D9Ex **);
    RhiDevice *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->hwnd = (HWND)desc->window;
    d->w = desc->width;
    d->h = desc->height;
    d->vsync = desc->vsync;
    d->debug = desc->debug;
    d->pipe = -1;
    d->dll = LoadLibraryExW(L"d3d9.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);   /* not the original's shim beside us */
    CreateEx create = d->dll ? (CreateEx)(void *)GetProcAddress(d->dll, "Direct3DCreate9Ex") : NULL;
    if (!create) {
        snprintf(err_buf, sizeof err_buf, "D3D9: d3d9.dll has no Direct3DCreate9Ex");
        rhi_destroy(d);
        return NULL;
    }
    HRESULT hr = create(D3D_SDK_VERSION, &d->d3d);
    if (FAILED(hr)) return fail(d, "Direct3DCreate9Ex", hr);

    D3DCAPS9 caps;
    if (FAILED(hr = IDirect3D9Ex_GetDeviceCaps(d->d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps)))
        return fail(d, "GetDeviceCaps", hr);
    const DWORD sten = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR;
    if (caps.PixelShaderVersion < D3DPS_VERSION(2, 0)) return lacks(d, "pixel shaders 2.0");
    if ((caps.StencilCaps & sten) != sten) return lacks(d, "stencil operations for the shadows");
    if (FAILED(IDirect3D9Ex_CheckDepthStencilMatch(d->d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8,
                                                   D3DFMT_A8R8G8B8, D3DFMT_D24S8)))
        return lacks(d, "24-bit depth buffer with a stencil");
    d->soft_vp = !(caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) || caps.VertexShaderVersion < D3DVS_VERSION(2, 0) ||
                 caps.MaxStreams < 6 || !(caps.DevCaps2 & D3DDEVCAPS2_STREAMOFFSET);

    RECT rc;
    GetClientRect(d->hwnd, &rc);
    d->win_w = rc.right - rc.left;
    d->win_h = rc.bottom - rc.top;
    for (;; d->soft_vp = 1) {   /* the vertex programs on the CPU where the GPU cannot run them */
        D3DPRESENT_PARAMETERS pp;
        present_params(d, &pp);
        hr = IDirect3D9Ex_CreateDeviceEx(d->d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, d->hwnd,
                                         D3DCREATE_FPU_PRESERVE | (d->soft_vp ? D3DCREATE_SOFTWARE_VERTEXPROCESSING
                                                                              : D3DCREATE_HARDWARE_VERTEXPROCESSING),
                                         &pp, NULL, &d->dev);
        if (SUCCEEDED(hr) || d->soft_vp) break;
    }
    if (FAILED(hr)) return fail(d, "CreateDeviceEx", hr);

    d->msaa = samples(d, desc->msaa > 1 ? desc->msaa : 1);
    if (FAILED(hr = make_main_target(d))) return fail(d, "main render target", hr);
    for (int i = 0; i < RHI_VS_COUNT; i++)
        if (FAILED(hr = IDirect3DDevice9Ex_CreateVertexShader(d->dev, (const DWORD *)(const void *)vs_code[i],
                                                              &d->vs[i])))
            return fail(d, "CreateVertexShader", hr);
    for (int i = 0; i < RHI_PS_COUNT; i++)
        if (FAILED(hr = IDirect3DDevice9Ex_CreatePixelShader(d->dev, (const DWORD *)(const void *)ps_code[i],
                                                             &d->ps[i])))
            return fail(d, "CreatePixelShader", hr);
    for (int i = 0; i < RHI_LAYOUT_COUNT; i++)
        if (FAILED(hr = IDirect3DDevice9Ex_CreateVertexDeclaration(d->dev, layouts[i], &d->decl[i])))
            return fail(d, "CreateVertexDeclaration", hr);
    static const uint32_t px = 0xFFFFFFFFu;
    const void *lv = &px;
    if (!(d->white = rhi_texture_create(d, 1, 1, 1, &lv))) return fail(d, "white texture", E_FAIL);
    return d;
}

void rhi_destroy(RhiDevice *d)
{
    if (!d) return;
    if (d->dev) {
        end_scene(d);
        for (DWORD i = 0; i < 2; i++) IDirect3DDevice9Ex_SetTexture(d->dev, i, NULL);
        for (UINT i = 0; i < 6; i++) IDirect3DDevice9Ex_SetStreamSource(d->dev, i, NULL, 0, 0);
        IDirect3DDevice9Ex_SetIndices(d->dev, NULL);
        IDirect3DDevice9Ex_SetVertexShader(d->dev, NULL);
        IDirect3DDevice9Ex_SetPixelShader(d->dev, NULL);
        IDirect3DDevice9Ex_SetDepthStencilSurface(d->dev, NULL);
    }
    rhi_texture_destroy(d, d->white);
    for (int i = 0; i < RHI_LAYOUT_COUNT; i++) REL(d->decl[i]);
    for (int i = 0; i < RHI_VS_COUNT; i++) REL(d->vs[i]);
    for (int i = 0; i < RHI_PS_COUNT; i++) REL(d->ps[i]);
    free_main_target(d);
    if (d->dev) {
        ULONG left = IDirect3DDevice9Ex_Release(d->dev);   /* every resource holds the device: a leak shows here */
        if (d->debug) {
            UINT n = 0;
            for (UINT i = 0; i < d->nbad; i++) n += d->bad[i].n;
            fprintf(stderr, "D3D9 debug: %u failed call%s of %u kinds, %lu object%s left\n", n, n == 1 ? "" : "s",
                    d->nbad, (unsigned long)left, left == 1 ? "" : "s");
        }
    }
    REL(d->d3d);
    if (d->dll) FreeLibrary(d->dll);
    free(d);
}

const char *rhi_backend_name(const RhiDevice *d)
{
    return d->soft_vp ? "D3D9 (vertex programs on the CPU)" : "D3D9";
}

int rhi_resize(RhiDevice *d, int w, int h)
{
    if (w <= 0 || h <= 0 || (w == d->win_w && h == d->win_h)) return 0;
    d->win_w = w;
    d->win_h = h;
    d->reset = 1;
    return 0;
}

/* a window over the whole monitor, as on Vulkan: D3D9's exclusive mode changes the display's mode and loses the device
 * at Alt-Tab */
int rhi_set_fullscreen(RhiDevice *d, int on)
{
    if (!on == !d->want_fs) return 0;
    if (rhi_cover_monitor(d->hwnd, &d->cover, on)) {
        snprintf(err_buf, sizeof err_buf, "D3D9: full screen: no monitor for the window");
        return -1;
    }
    d->want_fs = on != 0;
    return 0;
}

int rhi_fullscreen(const RhiDevice *d) { return d->want_fs; }

int rhi_lost(const RhiDevice *d) { (void)d; return 0; }   /* rhi_present resets it, once a second until it comes back */

/* ---- resources ---- */
static HRESULT buffer_fill(RhiBuffer *b, const void *data, size_t size, DWORD flags)
{
    void *p;
    HRESULT hr = b->vb ? IDirect3DVertexBuffer9_Lock(b->vb, 0, (UINT)size, &p, flags)
                       : IDirect3DIndexBuffer9_Lock(b->ib, 0, (UINT)size, &p, flags);
    if (FAILED(hr)) return hr;
    memcpy(p, data, size);
    return b->vb ? IDirect3DVertexBuffer9_Unlock(b->vb) : IDirect3DIndexBuffer9_Unlock(b->ib);
}

RhiBuffer *rhi_buffer_create(RhiDevice *d, RhiBufferKind kind, size_t size, const void *data, int dynamic)
{
    RhiBuffer *b = calloc(1, sizeof *b);
    HRESULT hr = E_INVALIDARG;   /* RHI_BUF_CONSTANT: D3D9 has registers, not buffers (rhi_set_constants) */
    DWORD usage = D3DUSAGE_WRITEONLY | (dynamic ? D3DUSAGE_DYNAMIC : 0);
    if (!b) return NULL;
    b->size = size;
    b->dynamic = dynamic;
    if (kind == RHI_BUF_VERTEX)
        hr = IDirect3DDevice9Ex_CreateVertexBuffer(d->dev, (UINT)size, usage, 0, D3DPOOL_DEFAULT, &b->vb, NULL);
    else if (kind == RHI_BUF_INDEX16)
        hr = IDirect3DDevice9Ex_CreateIndexBuffer(d->dev, (UINT)size, usage, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &b->ib,
                                                  NULL);
    if (SUCCEEDED(hr) && data) hr = buffer_fill(b, data, size, 0);
    if (FAILED(hr)) {
        set_err("buffer", hr);
        rhi_buffer_destroy(d, b);
        return NULL;
    }
    return b;
}

void rhi_buffer_update(RhiDevice *d, RhiBuffer *b, const void *data, size_t size)
{
    if (size > b->size) size = b->size;
    if (size) chk(d, "buffer update", buffer_fill(b, data, size, b->dynamic ? D3DLOCK_DISCARD : 0));
}

void rhi_buffer_destroy(RhiDevice *d, RhiBuffer *b)
{
    if (!b) return;
    for (int i = 0; i < 8; i++)   /* D3D9 keeps what is bound alive; forget it here too */
        if (d->vb[i] == b) d->vb[i] = NULL, d->vb_dirty = 1;
    if (d->ib == b) d->ib = NULL;
    REL(b->vb);
    REL(b->ib);
    free(b);
}

static HRESULT fill_level(IDirect3DTexture9 *t, UINT level, int w, int h, const void *bgra)
{
    D3DLOCKED_RECT r;
    HRESULT hr = IDirect3DTexture9_LockRect(t, level, &r, NULL, 0);
    if (FAILED(hr)) return hr;
    for (int y = 0; y < h; y++)
        memcpy((char *)r.pBits + (ptrdiff_t)y * r.Pitch, (const char *)bgra + (size_t)y * w * 4, (size_t)w * 4);
    return IDirect3DTexture9_UnlockRect(t, level);
}

/* a texture and, through it, its copy in system memory: 9Ex has no managed pool */
static HRESULT make_texture(RhiDevice *d, RhiTexture *t, int w, int h, int n)
{
    HRESULT hr = IDirect3DDevice9Ex_CreateTexture(d->dev, (UINT)w, (UINT)h, (UINT)n, 0, D3DFMT_A8R8G8B8,
                                                  D3DPOOL_DEFAULT, &t->tex, NULL);
    t->w = w, t->h = h;
    return FAILED(hr) ? hr : IDirect3DDevice9Ex_CreateTexture(d->dev, (UINT)w, (UINT)h, (UINT)n, 0, D3DFMT_A8R8G8B8,
                                                              D3DPOOL_SYSTEMMEM, &t->sys, NULL);
}

static HRESULT send_texture(RhiDevice *d, RhiTexture *t)
{
    return IDirect3DDevice9Ex_UpdateTexture(d->dev, (IDirect3DBaseTexture9 *)t->sys, (IDirect3DBaseTexture9 *)t->tex);
}

RhiTexture *rhi_texture_create(RhiDevice *d, int w, int h, int nlevels, const void *const *levels)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t || nlevels < 1 || nlevels > 16) {
        free(t);
        return NULL;
    }
    HRESULT hr = make_texture(d, t, w, h, nlevels);
    for (int i = 0; i < nlevels && SUCCEEDED(hr); i++)
        hr = fill_level(t->sys, (UINT)i, w >> i > 0 ? w >> i : 1, h >> i > 0 ? h >> i : 1, levels[i]);
    if (SUCCEEDED(hr)) hr = send_texture(d, t);
    REL(t->sys);
    if (FAILED(hr)) {
        set_err("texture", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    return t;
}

RhiTexture *rhi_texture_create_dynamic(RhiDevice *d, int w, int h)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    HRESULT hr = make_texture(d, t, w, h, 1);
    if (FAILED(hr)) {
        set_err("texture", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    return t;
}

void rhi_texture_update(RhiDevice *d, RhiTexture *t, const void *bgra)
{
    if (!t || !bgra || !t->sys) return;
    HRESULT hr = fill_level(t->sys, 0, t->w, t->h, bgra);
    chk(d, "texture update", FAILED(hr) ? hr : send_texture(d, t));
}

RhiTexture *rhi_target_create(RhiDevice *d, int w, int h)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    HRESULT hr = IDirect3DDevice9Ex_CreateTexture(d->dev, (UINT)w, (UINT)h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                                  D3DPOOL_DEFAULT, &t->tex, NULL);
    if (SUCCEEDED(hr)) hr = IDirect3DTexture9_GetSurfaceLevel(t->tex, 0, &t->rt);
    if (FAILED(hr)) {
        set_err("render target", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    t->w = w, t->h = h;
    return t;
}

void rhi_texture_destroy(RhiDevice *d, RhiTexture *t)
{
    (void)d;
    if (!t) return;
    REL(t->rt);
    REL(t->sys);
    REL(t->tex);
    free(t);
}

/* ---- a frame ---- */
void rhi_set_viewport(RhiDevice *d, int x, int y, int w, int h, float zmin, float zmax)
{
    D3DVIEWPORT9 vp = { (DWORD)x, (DWORD)y, (DWORD)w, (DWORD)h, zmin, zmax };
    chk(d, "SetViewport", IDirect3DDevice9Ex_SetViewport(d->dev, &vp));
}

void rhi_set_texture(RhiDevice *d, int stage, RhiTexture *t)
{
    if (stage < 0 || stage > 1) return;
    chk(d, "SetTexture", IDirect3DDevice9Ex_SetTexture(d->dev, (DWORD)stage,
                                                       (IDirect3DBaseTexture9 *)(t ? t : d->white)->tex));
}

void rhi_set_target(RhiDevice *d, RhiTexture *t)
{
    rhi_set_texture(d, 0, NULL);   /* a target may still be bound as a texture */
    rhi_set_texture(d, 1, NULL);
    /* the depth buffer goes first and comes last: it has to fit the target bound with it */
    chk(d, "SetDepthStencilSurface", IDirect3DDevice9Ex_SetDepthStencilSurface(d->dev, NULL));
    chk(d, "SetRenderTarget", IDirect3DDevice9Ex_SetRenderTarget(d->dev, 0, t ? t->rt : d->color));
    if (!t) chk(d, "SetDepthStencilSurface", IDirect3DDevice9Ex_SetDepthStencilSurface(d->dev, d->depth));
    rhi_set_viewport(d, 0, 0, t ? t->w : d->w, t ? t->h : d->h, 0, 1);
}

void rhi_begin_frame(RhiDevice *d)
{
    begin_scene(d);
    base_states(d);
    d->pipe = -1;
    d->dirty = 0;
    d->nvb = 0;
    d->ib = NULL;
    rhi_set_target(d, NULL);
}

/* the whole target: the viewport, which Clear is cut to, is always that when the game clears */
void rhi_clear(RhiDevice *d, int what, uint32_t bgra, float depth, uint8_t stencil)
{
    IDirect3DSurface9 *z = NULL;
    IDirect3DDevice9Ex_GetDepthStencilSurface(d->dev, &z);
    DWORD f = (what & RHI_CLEAR_COLOR ? D3DCLEAR_TARGET : 0) | (z && what & RHI_CLEAR_DEPTH ? D3DCLEAR_ZBUFFER : 0) |
              (z && what & RHI_CLEAR_STENCIL ? D3DCLEAR_STENCIL : 0);
    REL(z);
    if (f) chk(d, "Clear", IDirect3DDevice9Ex_Clear(d->dev, 0, NULL, f, bgra, depth, stencil));
}

void rhi_set_pipeline(RhiDevice *d, RhiPipeline p)
{
    const RhiPipelineDesc *pd = &rhi_pipeline_desc[p];
    if (d->pipe == (int)p) return;
    if (d->pipe < 0 || vs_block[rhi_pipeline_desc[d->pipe].vs] != vs_block[pd->vs])
        d->dirty |= 1u << vs_block[pd->vs];   /* the other block may have taken its registers */
    d->pipe = (int)p;
    chk(d, "SetVertexDeclaration", IDirect3DDevice9Ex_SetVertexDeclaration(d->dev, d->decl[pd->layout]));
    chk(d, "SetVertexShader", IDirect3DDevice9Ex_SetVertexShader(d->dev, d->vs[pd->vs]));
    chk(d, "SetPixelShader", IDirect3DDevice9Ex_SetPixelShader(d->dev, d->ps[pd->ps]));

    rs(d, D3DRS_ALPHABLENDENABLE, pd->blend != RHI_BLEND_OFF);
    if (pd->blend != RHI_BLEND_OFF) {   /* the alpha blends with the same factors: SEPARATEALPHABLENDENABLE is off */
        rs(d, D3DRS_SRCBLEND, pd->blend == RHI_BLEND_ADD ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
        rs(d, D3DRS_DESTBLEND, pd->blend == RHI_BLEND_ADD ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
    }
    rs(d, D3DRS_ZENABLE, pd->depth != RHI_DEPTH_OFF ? D3DZB_TRUE : D3DZB_FALSE);
    rs(d, D3DRS_ZWRITEENABLE, pd->depth == RHI_DEPTH_WRITE);
    rs(d, D3DRS_CULLMODE, pd->cull == RHI_CULL_CW ? D3DCULL_CW : pd->cull == RHI_CULL_CCW ? D3DCULL_CCW : D3DCULL_NONE);
    rs(d, D3DRS_COLORWRITEENABLE, (pd->color != RHI_COLOR_A ? D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                              D3DCOLORWRITEENABLE_BLUE : 0) |
                                  (pd->color != RHI_COLOR_RGB ? D3DCOLORWRITEENABLE_ALPHA : 0));
    rs(d, D3DRS_STENCILENABLE, pd->stencil != RHI_STENCIL_OFF);
    if (pd->stencil != RHI_STENCIL_OFF) {   /* RENDER_STATES.md §4.1 */
        int fill = pd->stencil == RHI_STENCIL_SHADOW_FILL;
        rs(d, D3DRS_STENCILFUNC, fill ? D3DCMP_LESSEQUAL : D3DCMP_ALWAYS);
        rs(d, D3DRS_STENCILREF, fill ? 0x80 : 1);
        rs(d, D3DRS_STENCILPASS, fill ? D3DSTENCILOP_ZERO : pd->stencil == RHI_STENCIL_SHADOW_INCR ? D3DSTENCILOP_INCR
                                                                                                  : D3DSTENCILOP_DECR);
    }
}

/* half a pixel left and up, in clip space: x -= w / width, y += w / height. m: 4 rows of (x, y, z, w) ... */
static void shift_rows(float m[16], float w, float h)
{
    for (int r = 0; r < 4; r++) m[r * 4] -= m[r * 4 + 3] / w, m[r * 4 + 1] += m[r * 4 + 3] / h;
}

static void shift_cols(float m[16], float w, float h)   /* ... or the columns x, y, z, w */
{
    for (int r = 0; r < 4; r++) m[r] -= m[12 + r] / w, m[4 + r] += m[12 + r] / h;
}

void rhi_set_constants(RhiDevice *d, int slot, const void *data, size_t size)
{
    if (slot < 0 || slot >= NBLOCK) return;
    size_t cap = slot == 1 ? 64 : block[slot].nreg * 16;
    if (size > cap) size = cap;
    float *c = d->data[slot];
    D3DVIEWPORT9 vp;
    memcpy(c, data, size);
    d->nreg[slot] = (UINT)((size + 15) / 16);
    d->dirty |= 1u << slot;
    if (size < 64 || FAILED(IDirect3DDevice9Ex_GetViewport(d->dev, &vp)) || !vp.Width || !vp.Height) return;
    float w = (float)vp.Width, h = (float)vp.Height;
    if (slot == 2) shift_cols(c, w, h);
    else shift_rows(c, w, h);
    if (slot == 1) {   /* ScreenToClip: the 2D's positions are D3D9's own, no shift */
        c[16] = 2 / w, c[17] = 2 / h, c[18] = c[19] = 0;
        d->nreg[1] = 5;
    }
}

void rhi_set_vertex_buffers(RhiDevice *d, int n, RhiBuffer *const *b, const uint32_t *strides,
                            const uint32_t *offsets)
{
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        d->vb[i] = b[i];
        d->vb_stride[i] = strides[i];
        d->vb_offset[i] = offsets ? offsets[i] : 0;
    }
    d->nvb = n;
    d->vb_dirty = 1;
}

void rhi_set_index_buffer(RhiDevice *d, RhiBuffer *b, uint32_t offset)
{
    d->ib = b;
    d->ib_offset = offset;
    chk(d, "SetIndices", IDirect3DDevice9Ex_SetIndices(d->dev, b ? b->ib : NULL));
}

/* before every draw: the constants its program reads, and the streams when it reads the caller's buffers */
static int ready(RhiDevice *d, int buffers)
{
    if (d->pipe < 0) return 0;
    begin_scene(d);
    int b = vs_block[rhi_pipeline_desc[d->pipe].vs];
    if (d->dirty >> b & 1) {
        if (d->nreg[b])
            chk(d, "SetVertexShaderConstantF", IDirect3DDevice9Ex_SetVertexShaderConstantF(d->dev, block[b].reg,
                                                                                          d->data[b], d->nreg[b]));
        d->dirty &= ~(1u << b);
    }
    if (buffers && d->vb_dirty) {
        for (int i = 0; i < d->nvb; i++)
            chk(d, "SetStreamSource", IDirect3DDevice9Ex_SetStreamSource(d->dev, (UINT)i, d->vb[i] ? d->vb[i]->vb : NULL,
                                                                         d->vb_offset[i], d->vb_stride[i]));
        d->vb_dirty = 0;
    }
    return 1;
}

static D3DPRIMITIVETYPE prims(RhiTopology t, uint32_t n, UINT *count)
{
    switch (t) {
    case RHI_TRIANGLE_STRIP: *count = n > 2 ? n - 2 : 0; return D3DPT_TRIANGLESTRIP;
    case RHI_TRIANGLE_FAN: *count = n > 2 ? n - 2 : 0; return D3DPT_TRIANGLEFAN;
    case RHI_LINES: *count = n / 2; return D3DPT_LINELIST;
    default: *count = n / 3; return D3DPT_TRIANGLELIST;
    }
}

void rhi_draw(RhiDevice *d, RhiTopology t, uint32_t first, uint32_t n)
{
    UINT count;
    D3DPRIMITIVETYPE pt = prims(t, n, &count);
    if (count && ready(d, 1)) chk(d, "DrawPrimitive", IDirect3DDevice9Ex_DrawPrimitive(d->dev, pt, first, count));
}

void rhi_draw_indexed(RhiDevice *d, RhiTopology t, uint32_t first_index, uint32_t n, int32_t base_vertex)
{
    UINT count;
    D3DPRIMITIVETYPE pt = prims(t, n, &count);
    if (!count || !d->nvb || !d->vb[0] || !d->vb_stride[0] || !ready(d, 1)) return;
    /* the vertices the indices may name: the rest of the first stream */
    int64_t nv = (int64_t)((d->vb[0]->size - d->vb_offset[0]) / d->vb_stride[0]) - base_vertex;
    if (nv > 65536) nv = 65536;
    if (nv > 0)
        chk(d, "DrawIndexedPrimitive", IDirect3DDevice9Ex_DrawIndexedPrimitive(d->dev, pt, base_vertex, 0, (UINT)nv,
                                                                              d->ib_offset / 2 + first_index, count));
}

void rhi_draw_immediate(RhiDevice *d, RhiTopology t, const void *vertices, uint32_t n, uint32_t stride)
{
    UINT count;
    D3DPRIMITIVETYPE pt = prims(t, n, &count);
    if (!count || !ready(d, 0)) return;
    chk(d, "DrawPrimitiveUP", IDirect3DDevice9Ex_DrawPrimitiveUP(d->dev, pt, count, vertices, stride));
    d->vb_dirty = 1;
}

static void resolve(RhiDevice *d)
{
    if (d->msaa > 1)
        chk(d, "StretchRect (samples)", IDirect3DDevice9Ex_StretchRect(d->dev, d->color, NULL, d->resolved, NULL,
                                                                       D3DTEXF_NONE));
}

int rhi_read_pixels(RhiDevice *d, void *out)
{
    IDirect3DSurface9 *s = NULL;
    D3DLOCKED_RECT r;
    end_scene(d);
    resolve(d);
    HRESULT hr = IDirect3DDevice9Ex_CreateOffscreenPlainSurface(d->dev, (UINT)d->w, (UINT)d->h, D3DFMT_A8R8G8B8,
                                                                D3DPOOL_SYSTEMMEM, &s, NULL);
    if (SUCCEEDED(hr)) hr = IDirect3DDevice9Ex_GetRenderTargetData(d->dev, d->resolved, s);
    if (SUCCEEDED(hr)) hr = IDirect3DSurface9_LockRect(s, &r, NULL, D3DLOCK_READONLY);
    if (SUCCEEDED(hr)) {
        for (int y = 0; y < d->h; y++)
            memcpy((char *)out + (size_t)y * d->w * 4, (char *)r.pBits + (ptrdiff_t)y * r.Pitch, (size_t)d->w * 4);
        IDirect3DSurface9_UnlockRect(s);
    } else
        set_err("read back", hr);
    REL(s);
    return FAILED(hr) ? -1 : 0;
}

void rhi_present(RhiDevice *d)
{
    IDirect3DSurface9 *bb = NULL;
    end_scene(d);
    resolve(d);
    if (GetTickCount64() < d->retry) return;
    if (d->reset) reset(d);
    if (d->reset || FAILED(chk(d, "GetBackBuffer", IDirect3DDevice9Ex_GetBackBuffer(d->dev, 0, 0,
                                                                                   D3DBACKBUFFER_TYPE_MONO, &bb))))
        return;
    /* the largest rectangle of the render size's aspect that fits the window */
    float sx = (float)d->win_w / d->w, sy = (float)d->win_h / d->h, s = sx < sy ? sx : sy;
    int vw = (int)(d->w * s + 0.5f), vh = (int)(d->h * s + 0.5f);
    RECT to = { (d->win_w - vw) / 2, (d->win_h - vh) / 2, 0, 0 };
    to.right = to.left + (vw > 0 ? vw : 1), to.bottom = to.top + (vh > 0 ? vh : 1);
    chk(d, "ColorFill", IDirect3DDevice9Ex_ColorFill(d->dev, bb, NULL, 0xFF000000u));
    chk(d, "StretchRect", IDirect3DDevice9Ex_StretchRect(d->dev, d->resolved, NULL, bb, &to,
                                                         vw == d->w && vh == d->h ? D3DTEXF_NONE : D3DTEXF_LINEAR));
    REL(bb);
    HRESULT hr = chk(d, "PresentEx", IDirect3DDevice9Ex_PresentEx(d->dev, NULL, NULL, NULL, NULL, 0));
    if (FAILED(hr)) d->reset = 1, d->retry = GetTickCount64() + 1000;   /* a hung or lost device: once a second */
}

RHI_BACKEND_OPS(d3d9, "D3D9")
