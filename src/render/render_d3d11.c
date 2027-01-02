/* render_d3d11.c - the D3D11 backend of the render interface (rhi.h), the default on Windows (ROADMAP Phase 5).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Feature level 11_0, down to 10_0. Plain C through COBJMACROS; d3d11.dll is loaded at run time, so the exe still
 * starts (and can fall back) where it cannot be created. Every pipeline of the closed list (rhi_pipelines.h) is built
 * once in rhi_create. The frame goes into an off-screen BGRA8 target with a D24S8 depth/stencil buffer (multisampled
 * when asked, resolved at present), and rhi_present scales it onto a flip-model swap chain with the aspect kept. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RHI_IMPL(name) rhi_d3d11_##name   /* rhi_backend.h: rhi.c calls these through rhi_ops_d3d11 */
#include "rhi_backend.h"
#include "../../build/shaders/shaders_dxbc.h"

#define RING_SIZE (8u << 20)          /* rhi_draw_immediate: bytes of vertices per wrap of the ring */
#define SKIN_CB_SIZE (65 * 16)        /* c0..c64 */
#define FIXED_CB_SIZE (5 * 16)        /* WVP + ScreenToClip */
#define NODE_CB_SIZE (21 * 16)        /* c0..c20 of the node programs */
#define NCB 3

struct RhiBuffer {
    ID3D11Buffer *buf;
    RhiBufferKind kind;
    size_t size;
};

struct RhiTexture {
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    ID3D11RenderTargetView *rtv;      /* rhi_target_create only */
    int w, h;
};

typedef struct {
    ID3D11BlendState *blend;
    ID3D11DepthStencilState *depth;
    ID3D11RasterizerState *rast;
    UINT stencil_ref;
} Pipe;

struct RhiDevice {
    HMODULE dll;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGISwapChain1 *swap;
    ID3D11RenderTargetView *back_rtv;
    D3D_FEATURE_LEVEL level;
    UINT swap_flags;
    int tearing, vsync, msaa;
    int w, h, win_w, win_h;

    ID3D11Texture2D *color, *resolved, *depth_tex;   /* resolved = color when msaa == 1 */
    ID3D11RenderTargetView *color_rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *color_srv;             /* of resolved */

    ID3D11VertexShader *vs[RHI_VS_COUNT], *vs_blit;
    ID3D11PixelShader *ps[RHI_PS_COUNT], *ps_blit;
    ID3D11InputLayout *layout[RHI_LAYOUT_COUNT];
    Pipe pipe[RHI_PIPE_COUNT];
    ID3D11BlendState *blit_blend;
    ID3D11DepthStencilState *blit_depth;
    ID3D11RasterizerState *blit_rast;
    ID3D11SamplerState *samp, *blit_samp;
    ID3D11Buffer *cb[NCB];
    ID3D11ShaderResourceView *white;

    ID3D11Buffer *ring;
    UINT ring_pos;
    unsigned char *fan_tmp;
    size_t fan_cap;

    /* the caller's vertex buffers, put back after an immediate draw */
    ID3D11Buffer *vb[8];
    UINT vb_stride[8], vb_offset[8];
    int nvb, vb_dirty;
    int cur_target_main;
    float vp_w, vp_h;

    HWND hwnd;
    int want_fs;                 /* exclusive full screen asked for */
    ULONGLONG fs_retry;          /* when it was lost (Alt-Tab): the next try to take it again */
    int device_lost;             /* DXGI_ERROR_DEVICE_REMOVED / DXGI_ERROR_DEVICE_RESET seen at Present */

    ID3D11InfoQueue *iq;         /* --debug, when the debug layer is installed */
    struct { UINT id, n; } seen[128];   /* how many of each message were printed */
    UINT nseen, dropped;
};

static char err_buf[512];

const char *rhi_error(void) { return err_buf; }

static void set_err(const char *what, HRESULT hr)
{
    snprintf(err_buf, sizeof err_buf, "D3D11: %s failed (0x%08lx)", what, (unsigned long)hr);
}

#define REL(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* ---- the program table: rhi.h enums -> the bytecode of build/shaders/shaders_dxbc.h ---- */
static const struct { const unsigned char *code; size_t size; } vs_code[RHI_VS_COUNT] = {
    { sm4_vs_skin2, sizeof sm4_vs_skin2 },
    { sm4_vs_cartoon, sizeof sm4_vs_cartoon },
    { sm4_vs_xyz, sizeof sm4_vs_xyz },
    { sm4_vs_rhw, sizeof sm4_vs_rhw },
    { sm4_vs_straight, sizeof sm4_vs_straight },
    { sm4_vs_lightsource, sizeof sm4_vs_lightsource },
    { sm4_vs_toon, sizeof sm4_vs_toon },
    { sm4_vs_outline, sizeof sm4_vs_outline },
};
static const struct { const unsigned char *code; size_t size; } ps_code[RHI_PS_COUNT] = {
    { sm4_ps_stage0, sizeof sm4_ps_stage0 },
    { sm4_ps_stage0_at, sizeof sm4_ps_stage0_at },
    { sm4_ps_white, sizeof sm4_ps_white },
    { sm4_ps_cartoon, sizeof sm4_ps_cartoon },
    { sm4_ps_toon, sizeof sm4_ps_toon },
};

#define EL(sem, idx, fmt, slot, off) { sem, idx, fmt, slot, off, D3D11_INPUT_PER_VERTEX_DATA, 0 }
static const D3D11_INPUT_ELEMENT_DESC el_skin[] = {          /* declaration 1: six streams (FORMAT_VSH.md §2) */
    EL("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0),
    EL("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 0),
    EL("BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 0),
    EL("BLENDINDICES", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 3, 0),
    EL("COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 4, 0),
    EL("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 5, 0),
};
static const D3D11_INPUT_ELEMENT_DESC el_xyz_c_t[] = {       /* FVF 0x142 */
    EL("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0),
    EL("COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12),
    EL("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16),
};
static const D3D11_INPUT_ELEMENT_DESC el_xyz_n_c_t[] = {     /* FVF 0x152 */
    EL("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0),
    EL("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12),
    EL("COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 24),
    EL("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28),
};
static const D3D11_INPUT_ELEMENT_DESC el_rhw_c_t[] = {       /* FVF 0x144 */
    EL("POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0),
    EL("COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 16),
    EL("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20),
};
static const struct { const D3D11_INPUT_ELEMENT_DESC *el; UINT n; RhiVertexProgram vs; } layouts[RHI_LAYOUT_COUNT] = {
    { el_skin, 6, RHI_VS_SKIN2 },
    { el_xyz_c_t, 3, RHI_VS_XYZ },
    { el_xyz_n_c_t, 4, RHI_VS_LIGHTSOURCE },   /* a program that reads all four, the normal included */
    { el_rhw_c_t, 3, RHI_VS_RHW },
};

static HRESULT make_pipe(RhiDevice *d, const RhiPipelineDesc *p, Pipe *out)
{
    HRESULT hr;
    D3D11_BLEND_DESC bd;
    memset(&bd, 0, sizeof bd);
    D3D11_RENDER_TARGET_BLEND_DESC *rt = &bd.RenderTarget[0];
    rt->BlendEnable = p->blend != RHI_BLEND_OFF;
    rt->SrcBlend = p->blend == RHI_BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA;
    rt->DestBlend = p->blend == RHI_BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
    rt->BlendOp = D3D11_BLEND_OP_ADD;
    /* SEPARATEALPHABLENDENABLE is FALSE in every draw: alpha blends with the colour factors */
    rt->SrcBlendAlpha = p->blend == RHI_BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA;
    rt->DestBlendAlpha = p->blend == RHI_BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
    rt->BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt->RenderTargetWriteMask = p->color == RHI_COLOR_RGBA ? D3D11_COLOR_WRITE_ENABLE_ALL
                              : p->color == RHI_COLOR_A ? D3D11_COLOR_WRITE_ENABLE_ALPHA
                              : D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
                                D3D11_COLOR_WRITE_ENABLE_BLUE;
    if (FAILED(hr = ID3D11Device_CreateBlendState(d->dev, &bd, &out->blend))) return hr;

    D3D11_DEPTH_STENCIL_DESC dd;
    memset(&dd, 0, sizeof dd);
    dd.DepthEnable = p->depth != RHI_DEPTH_OFF;
    dd.DepthWriteMask = p->depth == RHI_DEPTH_WRITE ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    dd.StencilEnable = p->stencil != RHI_STENCIL_OFF;
    dd.StencilReadMask = dd.StencilWriteMask = 0xFF;
    D3D11_DEPTH_STENCILOP_DESC so = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP,
                                      D3D11_COMPARISON_ALWAYS };
    out->stencil_ref = 0;
    switch (p->stencil) {   /* RENDER_STATES.md §4.1; INCR/DECR wrap as D3D9's do */
    case RHI_STENCIL_SHADOW_INCR: so.StencilPassOp = D3D11_STENCIL_OP_INCR; out->stencil_ref = 1; break;
    case RHI_STENCIL_SHADOW_DECR: so.StencilPassOp = D3D11_STENCIL_OP_DECR; out->stencil_ref = 1; break;
    case RHI_STENCIL_SHADOW_FILL:
        so.StencilFunc = D3D11_COMPARISON_LESS_EQUAL;    /* ref 0x80 <= stencil */
        so.StencilPassOp = D3D11_STENCIL_OP_ZERO;
        out->stencil_ref = 0x80;
        break;
    default: break;
    }
    dd.FrontFace = dd.BackFace = so;
    if (FAILED(hr = ID3D11Device_CreateDepthStencilState(d->dev, &dd, &out->depth))) return hr;

    D3D11_RASTERIZER_DESC rd;
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    /* FrontCounterClockwise FALSE: clockwise = front, so D3D9's CULL_CW (cull clockwise) = cull front faces */
    rd.CullMode = p->cull == RHI_CULL_CW ? D3D11_CULL_FRONT : p->cull == RHI_CULL_CCW ? D3D11_CULL_BACK
                                                                                     : D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.MultisampleEnable = d->msaa > 1;
    return ID3D11Device_CreateRasterizerState(d->dev, &rd, &out->rast);
}

static void free_main_target(RhiDevice *d)
{
    REL(d->color_srv);
    REL(d->dsv);
    REL(d->color_rtv);
    if (d->resolved == d->color) d->resolved = NULL;
    REL(d->resolved);
    REL(d->color);
    REL(d->depth_tex);
}

static HRESULT make_main_target(RhiDevice *d)
{
    HRESULT hr;
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)d->w;
    td.Height = (UINT)d->h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = (UINT)d->msaa;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | (d->msaa > 1 ? 0 : D3D11_BIND_SHADER_RESOURCE);
    if (FAILED(hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &d->color))) return hr;
    if (FAILED(hr = ID3D11Device_CreateRenderTargetView(d->dev, (ID3D11Resource *)d->color, NULL, &d->color_rtv)))
        return hr;
    if (d->msaa > 1) {
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &d->resolved))) return hr;
    } else
        d->resolved = d->color;
    if (FAILED(hr = ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource *)d->resolved, NULL,
                                                          &d->color_srv)))
        return hr;
    td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    td.SampleDesc.Count = (UINT)d->msaa;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &d->depth_tex))) return hr;
    return ID3D11Device_CreateDepthStencilView(d->dev, (ID3D11Resource *)d->depth_tex, NULL, &d->dsv);
}

/* the most samples the device has, up to n */
static int samples(RhiDevice *d, int n)
{
    UINT q = 0;
    while (n > 1 && (FAILED(ID3D11Device_CheckMultisampleQualityLevels(d->dev, DXGI_FORMAT_B8G8R8A8_UNORM, (UINT)n,
                                                                       &q)) || !q))
        n >>= 1;
    return n > 1 ? n : 1;
}

/* the main target at another size or with other samples, and the pipelines, whose rasterizer states know of them */
static HRESULT remake(RhiDevice *d, int w, int h, int msaa)
{
    HRESULT hr;
    int pipes = (msaa > 1) != (d->msaa > 1);
    free_main_target(d);
    d->w = w, d->h = h, d->msaa = msaa;
    if (FAILED(hr = make_main_target(d)) || !pipes) return hr;
    for (int i = 0; i < RHI_PIPE_COUNT; i++) {
        REL(d->pipe[i].blend);
        REL(d->pipe[i].depth);
        REL(d->pipe[i].rast);
        if (FAILED(hr = make_pipe(d, &rhi_pipeline_desc[i], &d->pipe[i]))) return hr;
    }
    return S_OK;
}

int rhi_set_options(RhiDevice *d, int w, int h, int msaa, int vsync)
{
    int ow = d->w, oh = d->h, om = d->msaa, rc;
    msaa = samples(d, msaa);
    d->vsync = vsync;
    if (w == ow && h == oh && msaa == om) return msaa;
    ID3D11DeviceContext_ClearState(d->ctx);   /* nothing of the old target stays bound */
    HRESULT hr = remake(d, w, h, msaa);
    rc = msaa;
    if (FAILED(hr)) {
        snprintf(err_buf, sizeof err_buf, "D3D11: no %dx%d target with %d samples (0x%08lx)", w, h, msaa,
                 (unsigned long)hr);
        if (FAILED(remake(d, ow, oh, om)))
            snprintf(err_buf, sizeof err_buf, "D3D11: %dx%d target failed and restoring %dx%d failed", w, h, ow, oh);
        rc = -1;
    }
    return rc;
}

static HRESULT make_back_rtv(RhiDevice *d)
{
    ID3D11Texture2D *bb = NULL;
    HRESULT hr = IDXGISwapChain1_GetBuffer(d->swap, 0, &IID_ID3D11Texture2D, (void **)&bb);
    if (FAILED(hr)) return hr;
    hr = ID3D11Device_CreateRenderTargetView(d->dev, (ID3D11Resource *)bb, NULL, &d->back_rtv);
    ID3D11Texture2D_Release(bb);
    return hr;
}

static HRESULT make_swap_chain(RhiDevice *d, HWND hwnd)
{
    IDXGIDevice *dxdev = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory = NULL;
    HRESULT hr = ID3D11Device_QueryInterface(d->dev, &IID_IDXGIDevice, (void **)&dxdev);
    if (SUCCEEDED(hr)) hr = IDXGIDevice_GetAdapter(dxdev, &adapter);
    if (SUCCEEDED(hr)) hr = IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&factory);
    if (SUCCEEDED(hr)) {
        IDXGIFactory5 *f5 = NULL;
        BOOL allow = FALSE;
        if (SUCCEEDED(IDXGIFactory2_QueryInterface(factory, &IID_IDXGIFactory5, (void **)&f5))) {
            if (SUCCEEDED(IDXGIFactory5_CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow,
                                                            sizeof allow)))
                d->tearing = allow != FALSE;
            IDXGIFactory5_Release(f5);
        }
        DXGI_SWAP_CHAIN_DESC1 sd;
        memset(&sd, 0, sizeof sd);
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.Scaling = DXGI_SCALING_NONE;
        sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        d->swap_flags = d->tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        sd.Flags = d->swap_flags;
        /* flip model: FLIP_DISCARD (Windows 10), else FLIP_SEQUENTIAL (8.1); SCALING_NONE wants a flip model */
        static const DXGI_SWAP_EFFECT effects[] = { DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL };
        for (int i = 0; i < 2; i++) {
            sd.SwapEffect = effects[i];
            hr = IDXGIFactory2_CreateSwapChainForHwnd(factory, (IUnknown *)d->dev, hwnd, &sd, NULL, NULL, &d->swap);
            if (SUCCEEDED(hr)) break;
        }
        if (SUCCEEDED(hr)) IDXGIFactory2_MakeWindowAssociation(factory, hwnd, DXGI_MWA_NO_ALT_ENTER);
    }
    REL(factory);
    REL(adapter);
    REL(dxdev);
    return hr;
}

/* ---- the debug layer: its messages, read from the info queue at present and at the end ---- */
#define DEBUG_REPEAT 3   /* each message id is printed this many times, then only counted */

static void debug_drain(RhiDevice *d)
{
    if (!d->iq) return;
    UINT64 n = ID3D11InfoQueue_GetNumStoredMessagesAllowedByRetrievalFilter(d->iq);
    for (UINT64 i = 0; i < n; i++) {
        SIZE_T len = 0;
        if (FAILED(ID3D11InfoQueue_GetMessage(d->iq, i, NULL, &len)) || !len) continue;
        D3D11_MESSAGE *m = malloc(len);
        if (!m) break;
        if (SUCCEEDED(ID3D11InfoQueue_GetMessage(d->iq, i, m, &len))) {
            UINT k = 0;
            while (k < d->nseen && d->seen[k].id != (UINT)m->ID) k++;
            if (k == d->nseen && k < sizeof d->seen / sizeof d->seen[0]) d->seen[d->nseen++].id = (UINT)m->ID;
            if (k < d->nseen && d->seen[k].n++ < DEBUG_REPEAT) {
                static const char *sev[] = { "corruption", "error", "warning", "info", "message" };
                char buf[1200];
                snprintf(buf, sizeof buf, "D3D11 debug %s #%u: %.*s\n", m->Severity <= 4 ? sev[m->Severity] : "?",
                         (unsigned)m->ID, (int)(m->DescriptionByteLength > 1 ? m->DescriptionByteLength - 1 : 0),
                         m->pDescription);
                fputs(buf, stderr);
                OutputDebugStringA(buf);
            } else
                d->dropped++;
        }
        free(m);
    }
    ID3D11InfoQueue_ClearStoredMessages(d->iq);
}

static void debug_start(RhiDevice *d)
{
    if (FAILED(ID3D11Device_QueryInterface(d->dev, &IID_ID3D11InfoQueue, (void **)&d->iq))) {
        d->iq = NULL;
        return;
    }
    /* warnings and worse: the info messages (object creation and the like) are many and say nothing */
    D3D11_MESSAGE_SEVERITY deny[] = { D3D11_MESSAGE_SEVERITY_INFO, D3D11_MESSAGE_SEVERITY_MESSAGE };
    D3D11_INFO_QUEUE_FILTER f;
    memset(&f, 0, sizeof f);
    f.DenyList.NumSeverities = 2;
    f.DenyList.pSeverityList = deny;
    /* the device itself in debug_end's live-object report: expected, the info queue holds it */
    D3D11_MESSAGE_ID deny_id[] = { D3D11_MESSAGE_ID_LIVE_DEVICE };
    f.DenyList.NumIDs = 1;
    f.DenyList.pIDList = deny_id;
    ID3D11InfoQueue_AddStorageFilterEntries(d->iq, &f);
    ID3D11InfoQueue_SetMessageCountLimit(d->iq, 4096);
}

static void debug_end(RhiDevice *d)
{
    if (!d->iq) return;
    /* what is still alive now that everything of ours is released: only the device itself should be (held by the
     * info queue and this query); a leak shows as a warning per kind of object */
    ID3D11Debug *dbg = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(d->dev, &IID_ID3D11Debug, (void **)&dbg))) {
        ID3D11Debug_ReportLiveDeviceObjects(dbg, D3D11_RLDO_DETAIL | 0x4 /* D3D11_RLDO_IGNORE_INTERNAL: not in mingw's headers */);
        ID3D11Debug_Release(dbg);
    }
    debug_drain(d);
    UINT total = 0;
    for (UINT k = 0; k < d->nseen; k++) total += d->seen[k].n;
    fprintf(stderr, "D3D11 debug layer: %u warning%s or errors of %u kinds (%u repeats not printed)\n", total,
            total == 1 ? "" : "s", d->nseen, d->dropped);
    REL(d->iq);
}

static RhiDevice *fail(RhiDevice *d, const char *what, HRESULT hr)
{
    set_err(what, hr);
    rhi_destroy(d);
    return NULL;
}

RhiDevice *rhi_create(const RhiDesc *desc)
{
    if (desc->backend != RHI_BACKEND_AUTO && desc->backend != RHI_BACKEND_D3D11) {
        snprintf(err_buf, sizeof err_buf, "D3D11: backend %d is not handled here", (int)desc->backend);
        return NULL;
    }
    RhiDevice *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->w = desc->width;
    d->h = desc->height;
    d->vsync = desc->vsync;
    d->msaa = desc->msaa > 1 ? desc->msaa : 1;
    d->dll = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE create = d->dll ? (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(d->dll,
                                                                                               "D3D11CreateDevice")
                                            : NULL;
    if (!create) {
        snprintf(err_buf, sizeof err_buf, "D3D11: d3d11.dll not found");
        rhi_destroy(d);
        return NULL;
    }
    static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                                D3D_FEATURE_LEVEL_10_0 };
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = E_FAIL;
    d->hwnd = (HWND)desc->window;
    if (desc->debug) {   /* the debug layer is an optional Windows feature ("Graphics Tools"): without it, go on */
        hr = create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags | D3D11_CREATE_DEVICE_DEBUG, levels, 3,
                    D3D11_SDK_VERSION, &d->dev, &d->level, &d->ctx);
        if (FAILED(hr))
            fprintf(stderr, "D3D11: no debug layer (0x%08lx): install the optional Windows feature \"Graphics "
                    "Tools\"; going on without it\n", (unsigned long)hr);
    }
    if (FAILED(hr))
        hr = create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, flags, levels, 3, D3D11_SDK_VERSION, &d->dev, &d->level,
                    &d->ctx);
    else
        debug_start(d);
    if (FAILED(hr)) return fail(d, "D3D11CreateDevice (feature level 10_0 or better)", hr);

    d->msaa = samples(d, d->msaa);
    if (FAILED(hr = make_swap_chain(d, (HWND)desc->window))) return fail(d, "CreateSwapChainForHwnd", hr);
    RECT rc;
    GetClientRect((HWND)desc->window, &rc);
    d->win_w = rc.right - rc.left;
    d->win_h = rc.bottom - rc.top;
    if (FAILED(hr = make_back_rtv(d))) return fail(d, "swap chain buffer", hr);
    if (FAILED(hr = make_main_target(d))) return fail(d, "main render target", hr);

    for (int i = 0; i < RHI_VS_COUNT; i++)
        if (FAILED(hr = ID3D11Device_CreateVertexShader(d->dev, vs_code[i].code, vs_code[i].size, NULL, &d->vs[i])))
            return fail(d, "CreateVertexShader", hr);
    for (int i = 0; i < RHI_PS_COUNT; i++)
        if (FAILED(hr = ID3D11Device_CreatePixelShader(d->dev, ps_code[i].code, ps_code[i].size, NULL, &d->ps[i])))
            return fail(d, "CreatePixelShader", hr);
    if (FAILED(hr = ID3D11Device_CreateVertexShader(d->dev, sm4_vs_blit, sizeof sm4_vs_blit, NULL, &d->vs_blit)) ||
        FAILED(hr = ID3D11Device_CreatePixelShader(d->dev, sm4_ps_blit, sizeof sm4_ps_blit, NULL, &d->ps_blit)))
        return fail(d, "blit shaders", hr);
    for (int i = 0; i < RHI_LAYOUT_COUNT; i++)
        if (FAILED(hr = ID3D11Device_CreateInputLayout(d->dev, layouts[i].el, layouts[i].n,
                                                       vs_code[layouts[i].vs].code, vs_code[layouts[i].vs].size,
                                                       &d->layout[i])))
            return fail(d, "CreateInputLayout", hr);
    for (int i = 0; i < RHI_PIPE_COUNT; i++)
        if (FAILED(hr = make_pipe(d, &rhi_pipeline_desc[i], &d->pipe[i]))) return fail(d, "pipeline states", hr);
    {
        static const RhiPipelineDesc blit = { 0, 0, 0, RHI_BLEND_OFF, RHI_DEPTH_OFF, RHI_STENCIL_OFF, RHI_CULL_NONE,
                                              RHI_COLOR_RGBA };
        Pipe p;
        int keep = d->msaa;
        d->msaa = 1;   /* the backbuffer is not multisampled */
        hr = make_pipe(d, &blit, &p);
        d->msaa = keep;
        if (FAILED(hr)) return fail(d, "blit states", hr);
        d->blit_blend = p.blend;
        d->blit_depth = p.depth;
        d->blit_rast = p.rast;
    }

    /* the one sampler of every draw (RENDER_STATES.md §3), and a clamped one for present */
    D3D11_SAMPLER_DESC sd;
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxAnisotropy = 1;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(hr = ID3D11Device_CreateSamplerState(d->dev, &sd, &d->samp))) return fail(d, "sampler", hr);
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(hr = ID3D11Device_CreateSamplerState(d->dev, &sd, &d->blit_samp))) return fail(d, "sampler", hr);

    static const UINT cb_size[NCB] = { SKIN_CB_SIZE, FIXED_CB_SIZE, NODE_CB_SIZE };
    for (int i = 0; i < NCB; i++) {
        D3D11_BUFFER_DESC bd = { cb_size[i], D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE,
                                 0, 0 };
        if (FAILED(hr = ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->cb[i]))) return fail(d, "constants", hr);
    }
    {
        D3D11_BUFFER_DESC bd = { RING_SIZE, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0,
                                 0 };
        if (FAILED(hr = ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->ring))) return fail(d, "ring buffer", hr);
    }
    {   /* stage 0 with no texture reads white, as D3D9 does (RENDER_STATES.md §4.2) */
        static const uint32_t px = 0xFFFFFFFFu;
        const void *lv = &px;
        RhiTexture *t = rhi_texture_create(d, 1, 1, 1, &lv);
        if (!t) return fail(d, "white texture", E_FAIL);
        d->white = t->srv;
        ID3D11ShaderResourceView_AddRef(d->white);
        rhi_texture_destroy(d, t);
    }
    return d;
}

void rhi_destroy(RhiDevice *d)
{
    if (!d) return;
    if (d->swap) IDXGISwapChain1_SetFullscreenState(d->swap, FALSE, NULL);   /* a swap chain is released windowed */
    if (d->ctx) ID3D11DeviceContext_ClearState(d->ctx);
    REL(d->white);
    REL(d->ring);
    for (int i = 0; i < NCB; i++) REL(d->cb[i]);
    REL(d->samp);
    REL(d->blit_samp);
    REL(d->blit_blend);
    REL(d->blit_depth);
    REL(d->blit_rast);
    for (int i = 0; i < RHI_PIPE_COUNT; i++) {
        REL(d->pipe[i].blend);
        REL(d->pipe[i].depth);
        REL(d->pipe[i].rast);
    }
    for (int i = 0; i < RHI_LAYOUT_COUNT; i++) REL(d->layout[i]);
    for (int i = 0; i < RHI_VS_COUNT; i++) REL(d->vs[i]);
    for (int i = 0; i < RHI_PS_COUNT; i++) REL(d->ps[i]);
    REL(d->vs_blit);
    REL(d->ps_blit);
    free_main_target(d);
    REL(d->back_rtv);
    REL(d->swap);
    if (d->ctx) ID3D11DeviceContext_Flush(d->ctx);
    REL(d->ctx);
    debug_end(d);
    REL(d->dev);
    free(d->fan_tmp);
    /* d3d11.dll stays loaded: DXGI keeps threads of its own that may still run in it */
    free(d);
}

const char *rhi_backend_name(const RhiDevice *d)
{
    switch (d->level) {
    case D3D_FEATURE_LEVEL_11_0: return "D3D11 (feature level 11_0)";
    case D3D_FEATURE_LEVEL_10_1: return "D3D11 (feature level 10_1)";
    case D3D_FEATURE_LEVEL_10_0: return "D3D11 (feature level 10_0)";
    default: return "D3D11";
    }
}

int rhi_resize(RhiDevice *d, int w, int h)
{
    if (w <= 0 || h <= 0 || (w == d->win_w && h == d->win_h)) return 0;
    ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 0, NULL, NULL);
    REL(d->back_rtv);
    HRESULT hr = IDXGISwapChain1_ResizeBuffers(d->swap, 0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, d->swap_flags);
    if (FAILED(hr) || FAILED(hr = make_back_rtv(d))) {
        set_err("ResizeBuffers", hr);
        return -1;
    }
    d->win_w = w;
    d->win_h = h;
    return 0;
}

/* exclusive full screen: the containing output's desktop mode (no mode change, so leaving is quick), set as the
 * target's size first, then the state, then the buffers at that size (DXGI's order for flip-model swap chains) */
static HRESULT enter_fullscreen(RhiDevice *d)
{
    IDXGIOutput *out = NULL;
    HRESULT hr = IDXGISwapChain1_GetContainingOutput(d->swap, &out);
    if (FAILED(hr)) return hr;
    DXGI_OUTPUT_DESC od;
    DXGI_MODE_DESC want, got;
    memset(&want, 0, sizeof want);
    hr = IDXGIOutput_GetDesc(out, &od);
    if (SUCCEEDED(hr)) {
        want.Width = (UINT)(od.DesktopCoordinates.right - od.DesktopCoordinates.left);
        want.Height = (UINT)(od.DesktopCoordinates.bottom - od.DesktopCoordinates.top);
        want.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        if (FAILED(IDXGIOutput_FindClosestMatchingMode(out, &want, &got, (IUnknown *)d->dev))) got = want;
        hr = IDXGISwapChain1_ResizeTarget(d->swap, &got);
    }
    if (SUCCEEDED(hr)) hr = IDXGISwapChain1_SetFullscreenState(d->swap, TRUE, out);
    IDXGIOutput_Release(out);
    if (SUCCEEDED(hr)) {
        RECT rc;
        GetClientRect(d->hwnd, &rc);
        d->win_w = -1;   /* force the resize: the window may already have this size */
        if (rhi_resize(d, rc.right - rc.left, rc.bottom - rc.top)) hr = E_FAIL;
    }
    return hr;
}

int rhi_set_fullscreen(RhiDevice *d, int on)
{
    BOOL fs = FALSE;
    IDXGISwapChain1_GetFullscreenState(d->swap, &fs, NULL);
    d->want_fs = on != 0;
    d->fs_retry = 0;
    if (!on == !fs) return 0;
    HRESULT hr;
    if (on)
        hr = enter_fullscreen(d);
    else {
        hr = IDXGISwapChain1_SetFullscreenState(d->swap, FALSE, NULL);
        if (SUCCEEDED(hr)) {
            RECT rc;
            GetClientRect(d->hwnd, &rc);
            d->win_w = -1;
            if (rhi_resize(d, rc.right - rc.left, rc.bottom - rc.top)) hr = E_FAIL;
        }
    }
    if (FAILED(hr)) {
        set_err(on ? "SetFullscreenState (exclusive full screen)" : "SetFullscreenState (back to a window)", hr);
        if (on) {
            d->want_fs = 0;
            IDXGISwapChain1_SetFullscreenState(d->swap, FALSE, NULL);
        }
        return -1;
    }
    return 0;
}

int rhi_fullscreen(const RhiDevice *d) { return d->want_fs; }

int rhi_lost(const RhiDevice *d) { return d->device_lost; }

/* after Alt-Tab DXGI has left full screen on its own: take it again once the window is in front, at most once a
 * second (another window may hold the output) */
static void keep_fullscreen(RhiDevice *d)
{
    if (!d->want_fs) return;
    BOOL fs = FALSE;
    IDXGISwapChain1_GetFullscreenState(d->swap, &fs, NULL);
    if (fs) return;
    ULONGLONG now = GetTickCount64();
    if (GetForegroundWindow() != d->hwnd || IsIconic(d->hwnd) || now < d->fs_retry) return;
    d->fs_retry = now + 1000;
    if (SUCCEEDED(enter_fullscreen(d))) d->fs_retry = 0;
}

/* ---- resources ---- */
RhiBuffer *rhi_buffer_create(RhiDevice *d, RhiBufferKind kind, size_t size, const void *data, int dynamic)
{
    RhiBuffer *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = (UINT)(kind == RHI_BUF_CONSTANT ? (size + 15) & ~(size_t)15 : size);
    bd.Usage = dynamic ? D3D11_USAGE_DYNAMIC : data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    bd.BindFlags = kind == RHI_BUF_VERTEX ? D3D11_BIND_VERTEX_BUFFER
                 : kind == RHI_BUF_INDEX16 ? D3D11_BIND_INDEX_BUFFER : D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
    D3D11_SUBRESOURCE_DATA init = { data, 0, 0 };
    HRESULT hr = ID3D11Device_CreateBuffer(d->dev, &bd, data ? &init : NULL, &b->buf);
    if (FAILED(hr)) {
        set_err("CreateBuffer", hr);
        free(b);
        return NULL;
    }
    b->kind = kind;
    b->size = bd.ByteWidth;
    return b;
}

void rhi_buffer_update(RhiDevice *d, RhiBuffer *b, const void *data, size_t size)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (size > b->size) size = b->size;
    if (SUCCEEDED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)b->buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, data, size);
        ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)b->buf, 0);
    }
}

void rhi_buffer_destroy(RhiDevice *d, RhiBuffer *b)
{
    (void)d;
    if (!b) return;
    REL(b->buf);
    free(b);
}

RhiTexture *rhi_texture_create(RhiDevice *d, int w, int h, int nlevels, const void *const *levels)
{
    RhiTexture *t = calloc(1, sizeof *t);
    D3D11_SUBRESOURCE_DATA init[16];
    if (!t || w <= 0 || h <= 0 || !levels || nlevels < 1 || nlevels > 16) {
        free(t);
        return NULL;
    }
    for (int i = 0; i < nlevels; i++)
        if (!levels[i]) {
            free(t);
            return NULL;
        }
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = (UINT)nlevels;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    for (int i = 0; i < nlevels; i++) {
        int lw = w >> i > 0 ? w >> i : 1;
        init[i].pSysMem = levels[i];
        init[i].SysMemPitch = (UINT)lw * 4;
        init[i].SysMemSlicePitch = 0;
    }
    HRESULT hr = ID3D11Device_CreateTexture2D(d->dev, &td, init, &t->tex);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->srv);
    if (FAILED(hr)) {
        set_err("CreateTexture2D", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    t->w = w;
    t->h = h;
    return t;
}

RhiTexture *rhi_texture_create_dynamic(RhiDevice *d, int w, int h)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;   /* UpdateSubresource: a picture a few times a second */
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    HRESULT hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &t->tex);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->srv);
    if (FAILED(hr)) {
        set_err("CreateTexture2D", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    t->w = w;
    t->h = h;
    return t;
}

void rhi_texture_update(RhiDevice *d, RhiTexture *t, const void *bgra)
{
    if (t && bgra) ID3D11DeviceContext_UpdateSubresource(d->ctx, (ID3D11Resource *)t->tex, 0, NULL, bgra, (UINT)t->w * 4, 0);
}

RhiTexture *rhi_target_create(RhiDevice *d, int w, int h)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    HRESULT hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &t->tex);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->srv);
    if (SUCCEEDED(hr)) hr = ID3D11Device_CreateRenderTargetView(d->dev, (ID3D11Resource *)t->tex, NULL, &t->rtv);
    if (FAILED(hr)) {
        set_err("render target", hr);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    t->w = w;
    t->h = h;
    return t;
}

void rhi_texture_destroy(RhiDevice *d, RhiTexture *t)
{
    (void)d;
    if (!t) return;
    REL(t->rtv);
    REL(t->srv);
    REL(t->tex);
    free(t);
}

/* ---- a frame ---- */
void rhi_set_viewport(RhiDevice *d, int x, int y, int w, int h, float zmin, float zmax)
{
    D3D11_VIEWPORT vp = { (float)x, (float)y, (float)w, (float)h, zmin, zmax };
    ID3D11DeviceContext_RSSetViewports(d->ctx, 1, &vp);
    d->vp_w = (float)w;
    d->vp_h = (float)h;
}

void rhi_set_target(RhiDevice *d, RhiTexture *t)
{
    ID3D11ShaderResourceView *none[2] = { NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, 0, 2, none);   /* a target may still be bound as a texture */
    if (t) {
        ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 1, &t->rtv, NULL);
        rhi_set_viewport(d, 0, 0, t->w, t->h, 0, 1);
    } else {
        ID3D11DeviceContext_OMSetRenderTargets(d->ctx, 1, &d->color_rtv, d->dsv);
        rhi_set_viewport(d, 0, 0, d->w, d->h, 0, 1);
    }
    d->cur_target_main = t == NULL;
}

void rhi_begin_frame(RhiDevice *d)
{
    ID3D11DeviceContext *c = d->ctx;
    rhi_set_target(d, NULL);
    ID3D11SamplerState *s[2] = { d->samp, d->samp };
    ID3D11DeviceContext_PSSetSamplers(c, 0, 2, s);
    ID3D11DeviceContext_VSSetConstantBuffers(c, 0, NCB, d->cb);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &d->white);
    ID3D11DeviceContext_PSSetShaderResources(c, 1, 1, &d->white);
    d->ring_pos = RING_SIZE;   /* the first immediate draw of a frame discards */
}

void rhi_clear(RhiDevice *d, int what, uint32_t bgra, float depth, uint8_t stencil)
{
    if (what & RHI_CLEAR_COLOR) {
        ID3D11RenderTargetView *rtv = NULL;
        ID3D11DeviceContext_OMGetRenderTargets(d->ctx, 1, &rtv, NULL);
        if (rtv) {
            float c[4] = { ((bgra >> 16) & 255) / 255.0f, ((bgra >> 8) & 255) / 255.0f, (bgra & 255) / 255.0f,
                           (bgra >> 24) / 255.0f };
            ID3D11DeviceContext_ClearRenderTargetView(d->ctx, rtv, c);
            ID3D11RenderTargetView_Release(rtv);
        }
    }
    UINT f = (what & RHI_CLEAR_DEPTH ? D3D11_CLEAR_DEPTH : 0) | (what & RHI_CLEAR_STENCIL ? D3D11_CLEAR_STENCIL : 0);
    if (f && d->cur_target_main) ID3D11DeviceContext_ClearDepthStencilView(d->ctx, d->dsv, f, depth, stencil);
}

void rhi_set_pipeline(RhiDevice *d, RhiPipeline p)
{
    const RhiPipelineDesc *pd = &rhi_pipeline_desc[p];
    ID3D11DeviceContext *c = d->ctx;
    static const float factor[4] = { 1, 1, 1, 1 };
    ID3D11DeviceContext_IASetInputLayout(c, d->layout[pd->layout]);
    ID3D11DeviceContext_VSSetShader(c, d->vs[pd->vs], NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, d->ps[pd->ps], NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(c, d->pipe[p].blend, factor, 0xFFFFFFFF);
    ID3D11DeviceContext_OMSetDepthStencilState(c, d->pipe[p].depth, d->pipe[p].stencil_ref);
    ID3D11DeviceContext_RSSetState(c, d->pipe[p].rast);
}

void rhi_set_constants(RhiDevice *d, int slot, const void *data, size_t size)
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (slot < 0 || slot >= NCB) return;
    size_t cap = slot == 0 ? SKIN_CB_SIZE : slot == 1 ? 64 : NODE_CB_SIZE;
    if (size > cap) size = cap;
    if (FAILED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)d->cb[slot], 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        return;
    memcpy(m.pData, data, size);
    if (slot == 1) {   /* ScreenToClip: D3D9 pixel centres are on integers, D3D10+ on halves */
        float *s = (float *)((char *)m.pData + 64);
        s[0] = d->vp_w > 0 ? 2 / d->vp_w : 0;
        s[1] = d->vp_h > 0 ? 2 / d->vp_h : 0;
        s[2] = s[3] = 0.5f;
    }
    ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)d->cb[slot], 0);
}

void rhi_set_texture(RhiDevice *d, int stage, RhiTexture *t)
{
    if (stage < 0 || stage > 1) return;
    ID3D11DeviceContext_PSSetShaderResources(d->ctx, (UINT)stage, 1, t ? &t->srv : &d->white);
}

void rhi_set_vertex_buffers(RhiDevice *d, int n, RhiBuffer *const *b, const uint32_t *strides,
                            const uint32_t *offsets)
{
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        d->vb[i] = b[i] ? b[i]->buf : NULL;
        d->vb_stride[i] = strides[i];
        d->vb_offset[i] = offsets ? offsets[i] : 0;
    }
    d->nvb = n;
    ID3D11DeviceContext_IASetVertexBuffers(d->ctx, 0, (UINT)n, d->vb, d->vb_stride, d->vb_offset);
    d->vb_dirty = 0;
}

void rhi_set_index_buffer(RhiDevice *d, RhiBuffer *b, uint32_t offset)
{
    ID3D11DeviceContext_IASetIndexBuffer(d->ctx, b ? b->buf : NULL, DXGI_FORMAT_R16_UINT, offset);
}

static void set_topology(RhiDevice *d, RhiTopology t)
{
    static const D3D11_PRIMITIVE_TOPOLOGY map[] = { D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                                                    D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
                                                    D3D11_PRIMITIVE_TOPOLOGY_LINELIST,
                                                    D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST };
    ID3D11DeviceContext_IASetPrimitiveTopology(d->ctx, map[t]);
}

static void restore_vbs(RhiDevice *d)
{
    if (!d->vb_dirty) return;
    if (d->nvb) ID3D11DeviceContext_IASetVertexBuffers(d->ctx, 0, (UINT)d->nvb, d->vb, d->vb_stride, d->vb_offset);
    d->vb_dirty = 0;
}

void rhi_draw(RhiDevice *d, RhiTopology t, uint32_t first, uint32_t n)
{
    restore_vbs(d);
    set_topology(d, t);
    ID3D11DeviceContext_Draw(d->ctx, n, first);
}

void rhi_draw_indexed(RhiDevice *d, RhiTopology t, uint32_t first_index, uint32_t n, int32_t base_vertex)
{
    restore_vbs(d);
    set_topology(d, t);
    ID3D11DeviceContext_DrawIndexed(d->ctx, n, first_index, base_vertex);
}

void rhi_draw_immediate(RhiDevice *d, RhiTopology t, const void *vertices, uint32_t n, uint32_t stride)
{
    if (t == RHI_TRIANGLE_FAN) {   /* (0, k, k+1) for each k: the same triangles in the same winding */
        if (n < 3) return;
        size_t need = (size_t)(n - 2) * 3 * stride;
        if (need > d->fan_cap) {
            unsigned char *p = realloc(d->fan_tmp, need);
            if (!p) return;
            d->fan_tmp = p;
            d->fan_cap = need;
        }
        const unsigned char *v = vertices;
        unsigned char *o = d->fan_tmp;
        for (uint32_t k = 1; k + 1 < n; k++) {
            memcpy(o, v, stride);
            memcpy(o + stride, v + (size_t)k * stride, stride);
            memcpy(o + 2 * (size_t)stride, v + (size_t)(k + 1) * stride, stride);
            o += 3 * (size_t)stride;
        }
        vertices = d->fan_tmp;
        n = (n - 2) * 3;
        t = RHI_TRIANGLES;
    }
    size_t bytes = (size_t)n * stride;
    if (!n || bytes > RING_SIZE) return;
    UINT pos = (d->ring_pos + stride - 1) / stride * stride;   /* a multiple of the stride: Draw's first vertex */
    D3D11_MAP mode = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (pos + bytes > RING_SIZE) {
        pos = 0;
        mode = D3D11_MAP_WRITE_DISCARD;
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)d->ring, 0, mode, 0, &m))) return;
    memcpy((char *)m.pData + pos, vertices, bytes);
    ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)d->ring, 0);
    d->ring_pos = pos + (UINT)bytes;
    UINT off = 0;
    ID3D11DeviceContext_IASetVertexBuffers(d->ctx, 0, 1, &d->ring, &stride, &off);
    d->vb_dirty = 1;
    set_topology(d, t);
    ID3D11DeviceContext_Draw(d->ctx, n, pos / stride);
}

static void resolve(RhiDevice *d)
{
    if (d->msaa > 1)
        ID3D11DeviceContext_ResolveSubresource(d->ctx, (ID3D11Resource *)d->resolved, 0, (ID3D11Resource *)d->color,
                                               0, DXGI_FORMAT_B8G8R8A8_UNORM);
}

int rhi_read_pixels(RhiDevice *d, void *out)
{
    resolve(d);
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D_GetDesc(d->resolved, &td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    ID3D11Texture2D *st = NULL;
    HRESULT hr = ID3D11Device_CreateTexture2D(d->dev, &td, NULL, &st);
    if (FAILED(hr)) {
        set_err("staging texture", hr);
        return -1;
    }
    ID3D11DeviceContext_CopyResource(d->ctx, (ID3D11Resource *)st, (ID3D11Resource *)d->resolved);
    D3D11_MAPPED_SUBRESOURCE m;
    hr = ID3D11DeviceContext_Map(d->ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m);
    if (SUCCEEDED(hr)) {
        for (int y = 0; y < d->h; y++)
            memcpy((char *)out + (size_t)y * d->w * 4, (char *)m.pData + (size_t)y * m.RowPitch, (size_t)d->w * 4);
        ID3D11DeviceContext_Unmap(d->ctx, (ID3D11Resource *)st, 0);
    } else
        set_err("Map (read back)", hr);
    ID3D11Texture2D_Release(st);
    return FAILED(hr) ? -1 : 0;
}

void rhi_present(RhiDevice *d)
{
    if (d->device_lost || d->win_w <= 0 || d->win_h <= 0 || !d->back_rtv || !d->color_srv) return;
    ID3D11DeviceContext *c = d->ctx;
    resolve(d);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &d->back_rtv, NULL);
    static const float black[4] = { 0, 0, 0, 1 };
    ID3D11DeviceContext_ClearRenderTargetView(c, d->back_rtv, black);
    /* the largest rectangle of the render size's aspect that fits the window */
    float sx = (float)d->win_w / d->w, sy = (float)d->win_h / d->h, s = sx < sy ? sx : sy;
    float vw = d->w * s, vh = d->h * s;
    D3D11_VIEWPORT vp = { (d->win_w - vw) * 0.5f, (d->win_h - vh) * 0.5f, vw, vh, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, d->vs_blit, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, d->ps_blit, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &d->color_srv);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &d->blit_samp);
    ID3D11DeviceContext_OMSetBlendState(c, d->blit_blend, black, 0xFFFFFFFF);
    ID3D11DeviceContext_OMSetDepthStencilState(c, d->blit_depth, 0);
    ID3D11DeviceContext_RSSetState(c, d->blit_rast);
    ID3D11DeviceContext_Draw(c, 3, 0);
    ID3D11ShaderResourceView *none = NULL;
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &none);
    BOOL fs = FALSE;
    if (d->want_fs) IDXGISwapChain1_GetFullscreenState(d->swap, &fs, NULL);
    /* ALLOW_TEARING is for windows (and borderless) only: exclusive full screen without vsync tears anyway */
    UINT flags = !d->vsync && d->tearing && !fs ? DXGI_PRESENT_ALLOW_TEARING : 0;
    HRESULT hr = IDXGISwapChain1_Present(d->swap, d->vsync ? 1 : 0, flags);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        HRESULT why = ID3D11Device_GetDeviceRemovedReason(d->dev);
        d->device_lost = 1;
        set_err("Present (graphics device lost)", why);
        return;
    }
    keep_fullscreen(d);
    debug_drain(d);
}

RHI_BACKEND_OPS(d3d11, "D3D11")
