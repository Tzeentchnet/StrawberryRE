/* renderlog.c - the render-state logger of the d3d9 shim: what the ORIGINAL Strawberry.exe draws with, for Phase 5.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Off unless STRAWBERRYRE_RENDERLOG names a file (tools/rstates.py sets it) or StrawberryRE.ini has
 * [Original] RenderLog=1 (file d3d9_render.log next to the DLL). It hooks the four draw calls and Present of the
 * device (vtable slots, as the rest of the shim) and, at every draw, reads the device's current state back with the
 * Get* methods: the device is not PURE (CreateDevice flags 0x44), and reading it back is right even after D3DX's font
 * restores its state blocks, which a shadow of the Set* calls would miss. Every distinct combination of
 *   - the render states of RS_LIST, the texture-stage states of stages 0..2, the sampler states of samplers 0..1,
 *   - the draw call and primitive type, FVF, vertex declaration, vertex/pixel shader (named from Strawberry.exe's own
 *     tables, docs/FORMAT_VSH.md), the texture of stages 0..1 (format, size, levels, and whether it is the toon ramp),
 *   - the render target (backbuffer or not, its size and format) and whether a depth buffer is bound,
 * becomes one record with a draw count, a primitive count, the frames it was seen in and up to 8 call sites (the
 * return address of the draw: an address in Strawberry.exe, or d3dx9_29+offset for the font). The whole table is
 * rewritten every 120 frames (tools/dbglib.py kills the process, so there is no clean exit to wait for) and at
 * process detach. The format is text, one record per line group; tools/rstates.py reads it. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "renderlog.h"

#define SLOT(m) ((int)(offsetof(IDirect3DDevice9Vtbl, m) / sizeof(void *)))

static const D3DRENDERSTATETYPE RS_LIST[] = {
    D3DRS_ZENABLE, D3DRS_FILLMODE, D3DRS_SHADEMODE, D3DRS_ZWRITEENABLE, D3DRS_ALPHATESTENABLE, D3DRS_SRCBLEND,
    D3DRS_DESTBLEND, D3DRS_CULLMODE, D3DRS_ZFUNC, D3DRS_ALPHAREF, D3DRS_ALPHAFUNC, D3DRS_DITHERENABLE,
    D3DRS_ALPHABLENDENABLE, D3DRS_FOGENABLE, D3DRS_SPECULARENABLE, D3DRS_FOGCOLOR, D3DRS_FOGTABLEMODE,
    D3DRS_FOGSTART, D3DRS_FOGEND, D3DRS_FOGDENSITY, D3DRS_RANGEFOGENABLE, D3DRS_STENCILENABLE, D3DRS_STENCILFAIL,
    D3DRS_STENCILZFAIL, D3DRS_STENCILPASS, D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK,
    D3DRS_STENCILWRITEMASK, D3DRS_TEXTUREFACTOR, D3DRS_WRAP0, D3DRS_CLIPPING, D3DRS_LIGHTING, D3DRS_AMBIENT,
    D3DRS_FOGVERTEXMODE, D3DRS_COLORVERTEX, D3DRS_LOCALVIEWER, D3DRS_NORMALIZENORMALS, D3DRS_DIFFUSEMATERIALSOURCE,
    D3DRS_SPECULARMATERIALSOURCE, D3DRS_AMBIENTMATERIALSOURCE, D3DRS_EMISSIVEMATERIALSOURCE, D3DRS_VERTEXBLEND,
    D3DRS_CLIPPLANEENABLE, D3DRS_POINTSIZE, D3DRS_POINTSPRITEENABLE, D3DRS_MULTISAMPLEANTIALIAS,
    D3DRS_COLORWRITEENABLE, D3DRS_BLENDOP, D3DRS_SCISSORTESTENABLE, D3DRS_SLOPESCALEDEPTHBIAS,
    D3DRS_TWOSIDEDSTENCILMODE, D3DRS_SRGBWRITEENABLE, D3DRS_DEPTHBIAS, D3DRS_SEPARATEALPHABLENDENABLE,
    D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA, D3DRS_BLENDFACTOR,
};
static const char *const RS_NAMES[] = {
    "ZENABLE", "FILLMODE", "SHADEMODE", "ZWRITEENABLE", "ALPHATESTENABLE", "SRCBLEND", "DESTBLEND", "CULLMODE",
    "ZFUNC", "ALPHAREF", "ALPHAFUNC", "DITHERENABLE", "ALPHABLENDENABLE", "FOGENABLE", "SPECULARENABLE", "FOGCOLOR",
    "FOGTABLEMODE", "FOGSTART", "FOGEND", "FOGDENSITY", "RANGEFOGENABLE", "STENCILENABLE", "STENCILFAIL",
    "STENCILZFAIL", "STENCILPASS", "STENCILFUNC", "STENCILREF", "STENCILMASK", "STENCILWRITEMASK", "TEXTUREFACTOR",
    "WRAP0", "CLIPPING", "LIGHTING", "AMBIENT", "FOGVERTEXMODE", "COLORVERTEX", "LOCALVIEWER", "NORMALIZENORMALS",
    "DIFFUSEMATERIALSOURCE", "SPECULARMATERIALSOURCE", "AMBIENTMATERIALSOURCE", "EMISSIVEMATERIALSOURCE",
    "VERTEXBLEND", "CLIPPLANEENABLE", "POINTSIZE", "POINTSPRITEENABLE", "MULTISAMPLEANTIALIAS", "COLORWRITEENABLE",
    "BLENDOP", "SCISSORTESTENABLE", "SLOPESCALEDEPTHBIAS", "TWOSIDEDSTENCILMODE", "SRGBWRITEENABLE", "DEPTHBIAS",
    "SEPARATEALPHABLENDENABLE", "SRCBLENDALPHA", "DESTBLENDALPHA", "BLENDOPALPHA", "BLENDFACTOR",
};
#define NRS ((int)(sizeof RS_LIST / sizeof RS_LIST[0]))

static const D3DTEXTURESTAGESTATETYPE TSS_LIST[] = {
    D3DTSS_COLOROP, D3DTSS_COLORARG1, D3DTSS_COLORARG2, D3DTSS_ALPHAOP, D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2,
    D3DTSS_TEXCOORDINDEX, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTSS_COLORARG0, D3DTSS_ALPHAARG0, D3DTSS_RESULTARG,
};
static const char *const TSS_NAMES[] = {
    "COLOROP", "COLORARG1", "COLORARG2", "ALPHAOP", "ALPHAARG1", "ALPHAARG2", "TEXCOORDINDEX",
    "TEXTURETRANSFORMFLAGS", "COLORARG0", "ALPHAARG0", "RESULTARG",
};
#define NTSS ((int)(sizeof TSS_LIST / sizeof TSS_LIST[0]))
#define NSTAGE 3

static const D3DSAMPLERSTATETYPE SS_LIST[] = {
    D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_MAGFILTER, D3DSAMP_MINFILTER, D3DSAMP_MIPFILTER,
    D3DSAMP_MIPMAPLODBIAS, D3DSAMP_MAXMIPLEVEL, D3DSAMP_MAXANISOTROPY,
};
static const char *const SS_NAMES[] = {
    "ADDRESSU", "ADDRESSV", "MAGFILTER", "MINFILTER", "MIPFILTER", "MIPMAPLODBIAS", "MAXMIPLEVEL", "MAXANISOTROPY",
};
#define NSS ((int)(sizeof SS_LIST / sizeof SS_LIST[0]))
#define NSAMP 2

enum { DRAW_DP, DRAW_DIP, DRAW_DPUP, DRAW_DIPUP };
static const char *const DRAW_NAMES[] = { "DrawPrimitive", "DrawIndexedPrimitive", "DrawPrimitiveUP",
                                          "DrawIndexedPrimitiveUP" };

/* what makes a record distinct; only plain DWORDs, so it can be hashed and compared as bytes */
typedef struct {
    DWORD draw, prim, fvf, decl, vs, ps;
    DWORD rs[NRS];
    DWORD tss[NSTAGE][NTSS];
    DWORD ss[NSAMP][NSS];
    DWORD tex[NSAMP][4];           /* format, width, height, levels (0 = no texture; format 0xFFFFFFFF = ramp) */
    DWORD rt[3];                   /* 1 = backbuffer, width, height ... see rt_info */
    DWORD rtfmt, depth;
} Key;

typedef struct {
    Key k;
    DWORD hash, used;
    unsigned long long draws, prims;
    DWORD first_frame, last_frame;
    DWORD sites[8], site_n[8];
} Rec;

#define MAXREC 8192
static Rec *g_rec;                 /* open addressing on hash */
static DWORD g_nrec, g_frame, g_overflow;
static char g_path[MAX_PATH + 32];
static CRITICAL_SECTION g_cs;
static int g_on;
static HMODULE g_exe;

typedef HRESULT (STDMETHODCALLTYPE *PFN_DP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DIP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DPUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, const void *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_DIPUP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void *,
                                               D3DFORMAT, const void *, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND,
                                                 const RGNDATA *);
static PFN_DP g_DP;
static PFN_DIP g_DIP;
static PFN_DPUP g_DPUP;
static PFN_DIPUP g_DIPUP;
static PFN_Present g_Present;

/* ---- names from Strawberry.exe (it has no relocations: base 0x400000) ---- */

#define EXE_BASE 0x400000u
#define SHADER_TABLE 0x4caa28u     /* 5 records of 0x18 bytes, +0x10 = IDirect3DVertexShader9* */
#define RAMP_OBJ 0x50c580u         /* the toon ramp's texture object; its +0x18 = the IDirect3DTexture9 (0x42691c) */
#define DECL_INLINE 0x50af04u      /* 0x427220's declaration */
#define INLINE_OUTLINE 0x50aef8u
#define INLINE_TOON 0x50aefcu

static int exe_ok(void) { return g_exe == (HMODULE)(ULONG_PTR)EXE_BASE; }
static DWORD exe_u32(DWORD va)
{
    if (!exe_ok()) return 0;
    return *(volatile DWORD *)(ULONG_PTR)va;   /* .data of Strawberry.exe: always mapped */
}

/* vertex shader: 1..5 = table record 0..4 (straight, lightsource, 2bones_skin, 2bones_skin#2, SkinnedCartoon),
 * 6 = inline toon, 7 = inline outline, 0 = none, 0x100+n = an unknown one (n-th seen) */
static void *g_unknown[64];
static DWORD unknown_id(void *p)
{
    for (DWORD i = 0; i < 64; i++) {
        if (g_unknown[i] == p) return 0x100 + i;
        if (!g_unknown[i]) { g_unknown[i] = p; return 0x100 + i; }
    }
    return 0x1ff;
}
static DWORD vs_id(void *p)
{
    if (!p) return 0;
    for (DWORD i = 0; i < 5; i++)
        if ((void *)(ULONG_PTR)exe_u32(SHADER_TABLE + i * 0x18 + 0x10) == p) return 1 + i;
    if ((void *)(ULONG_PTR)exe_u32(INLINE_TOON) == p) return 6;
    if ((void *)(ULONG_PTR)exe_u32(INLINE_OUTLINE) == p) return 7;
    return unknown_id(p);
}
static DWORD decl_id(IDirect3DVertexDeclaration9 *d)
{
    if (!d) return 0;
    if ((void *)(ULONG_PTR)exe_u32(DECL_INLINE) == (void *)d) return 0x80;
    /* the declaration's elements identify it across runs: hash them */
    D3DVERTEXELEMENT9 el[MAXD3DDECLLENGTH + 1];
    UINT n = MAXD3DDECLLENGTH + 1;
    if (FAILED(IDirect3DVertexDeclaration9_GetDeclaration(d, el, &n))) return 0x7f;
    DWORD h = 2166136261u;
    const BYTE *b = (const BYTE *)el;
    for (UINT i = 0; i < n * sizeof el[0]; i++) h = (h ^ b[i]) * 16777619u;
    return (h & 0x7ffffff0u) | (n & 0xf) | 0x80000000u;   /* bit 31: a hash; low 4 bits: element count */
}

static void tex_info(IDirect3DDevice9 *dev, DWORD stage, DWORD out[4])
{
    IDirect3DBaseTexture9 *bt = NULL;
    out[0] = out[1] = out[2] = out[3] = 0;
    if (FAILED(IDirect3DDevice9_GetTexture(dev, stage, &bt)) || !bt) return;
    DWORD ramp = exe_u32(RAMP_OBJ);
    if (ramp && (void *)(ULONG_PTR)exe_u32(ramp + 0x18) == (void *)bt) {
        out[0] = 0xFFFFFFFFu;
    } else if (IDirect3DBaseTexture9_GetType(bt) == D3DRTYPE_TEXTURE) {
        D3DSURFACE_DESC sd;
        IDirect3DTexture9 *t = (IDirect3DTexture9 *)bt;
        if (SUCCEEDED(IDirect3DTexture9_GetLevelDesc(t, 0, &sd))) {
            out[0] = sd.Format;
            /* sizes vary per material; keep power-of-two classes only for render targets, else 0 */
            out[1] = (sd.Usage & D3DUSAGE_RENDERTARGET) ? sd.Width : 0;
            out[2] = (sd.Usage & D3DUSAGE_RENDERTARGET) ? sd.Height : 0;
            out[3] = (sd.Usage & D3DUSAGE_RENDERTARGET) ? 1 : 0;
        }
    } else {
        out[0] = 0xFFFFFFF0u | (DWORD)IDirect3DBaseTexture9_GetType(bt);   /* cube or volume */
    }
    IDirect3DBaseTexture9_Release(bt);
}

static void rt_info(IDirect3DDevice9 *dev, Key *k)
{
    IDirect3DSurface9 *rt = NULL, *bb = NULL, *ds = NULL;
    D3DSURFACE_DESC d;
    if (SUCCEEDED(IDirect3DDevice9_GetRenderTarget(dev, 0, &rt)) && rt) {
        if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
            k->rt[0] = rt == bb;
            IDirect3DSurface9_Release(bb);
        }
        if (!k->rt[0] && SUCCEEDED(IDirect3DSurface9_GetDesc(rt, &d))) {
            k->rt[1] = d.Width;
            k->rt[2] = d.Height;
            k->rtfmt = d.Format;
        }
        IDirect3DSurface9_Release(rt);
    }
    if (SUCCEEDED(IDirect3DDevice9_GetDepthStencilSurface(dev, &ds)) && ds) {
        k->depth = 1;
        IDirect3DSurface9_Release(ds);
    }
}

static void fill_key(IDirect3DDevice9 *dev, Key *k, DWORD draw, DWORD prim)
{
    memset(k, 0, sizeof *k);
    k->draw = draw;
    k->prim = prim;
    IDirect3DDevice9_GetFVF(dev, &k->fvf);
    IDirect3DVertexDeclaration9 *decl = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexDeclaration(dev, &decl)) && decl) {
        k->decl = k->fvf ? 0 : decl_id(decl);   /* with an FVF the runtime made the declaration: the FVF says it all */
        IDirect3DVertexDeclaration9_Release(decl);
    }
    IDirect3DVertexShader9 *vs = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetVertexShader(dev, &vs)) && vs) {
        k->vs = vs_id(vs);
        IDirect3DVertexShader9_Release(vs);
    }
    IDirect3DPixelShader9 *ps = NULL;
    if (SUCCEEDED(IDirect3DDevice9_GetPixelShader(dev, &ps)) && ps) {
        k->ps = unknown_id(ps);
        IDirect3DPixelShader9_Release(ps);
    }
    for (int i = 0; i < NRS; i++) IDirect3DDevice9_GetRenderState(dev, RS_LIST[i], &k->rs[i]);
    for (int s = 0; s < NSTAGE; s++)
        for (int i = 0; i < NTSS; i++) IDirect3DDevice9_GetTextureStageState(dev, s, TSS_LIST[i], &k->tss[s][i]);
    for (int s = 0; s < NSAMP; s++) {
        for (int i = 0; i < NSS; i++) IDirect3DDevice9_GetSamplerState(dev, s, SS_LIST[i], &k->ss[s][i]);
        tex_info(dev, s, k->tex[s]);
    }
    rt_info(dev, k);
}

static DWORD hash_key(const Key *k)
{
    DWORD h = 2166136261u;
    const BYTE *b = (const BYTE *)k;
    for (size_t i = 0; i < sizeof *k; i++) h = (h ^ b[i]) * 16777619u;
    return h | 1;
}

static void record(IDirect3DDevice9 *dev, DWORD draw, DWORD prim, UINT count, void *ret)
{
    Key k;
    fill_key(dev, &k, draw, prim);
    DWORD h = hash_key(&k);
    EnterCriticalSection(&g_cs);
    Rec *r = NULL;
    for (DWORD i = h % MAXREC, n = 0; n < MAXREC; i = (i + 1) % MAXREC, n++) {
        Rec *c = &g_rec[i];
        if (!c->used) {
            if (g_nrec >= MAXREC * 3 / 4) { g_overflow++; break; }
            c->used = 1;
            c->hash = h;
            c->k = k;
            c->first_frame = g_frame;
            g_nrec++;
            r = c;
            break;
        }
        if (c->hash == h && !memcmp(&c->k, &k, sizeof k)) { r = c; break; }
    }
    if (r) {
        r->draws++;
        r->prims += count;
        r->last_frame = g_frame;
        DWORD site = (DWORD)(ULONG_PTR)ret;
        for (int i = 0; i < 8; i++) {
            if (r->sites[i] == site) { r->site_n[i]++; break; }
            if (!r->sites[i]) { r->sites[i] = site; r->site_n[i] = 1; break; }
        }
    }
    LeaveCriticalSection(&g_cs);
}

static void site_name(DWORD a, char *buf, size_t n)
{
    HMODULE m = NULL;
    char path[MAX_PATH];
    if (exe_ok() && a >= EXE_BASE && a < 0x4bb000u) { snprintf(buf, n, "%06lx", (unsigned long)a); return; }
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(ULONG_PTR)a, &m) && m && GetModuleFileNameA(m, path, sizeof path)) {
        const char *base = strrchr(path, '\\');
        snprintf(buf, n, "%s+%lx", base ? base + 1 : path, (unsigned long)(a - (DWORD)(ULONG_PTR)m));
        return;
    }
    snprintf(buf, n, "?%08lx", (unsigned long)a);
}

static void dump(void)
{
    if (!g_rec) return;
    EnterCriticalSection(&g_cs);
    char tmp[MAX_PATH + 40];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "w");
    if (f) {
        fprintf(f, "# StrawberryRE render-state log v1 (src/shim/renderlog.c); frames %lu records %lu overflow %lu\n",
                (unsigned long)g_frame, (unsigned long)g_nrec, (unsigned long)g_overflow);
        fprintf(f, "# names RS");
        for (int i = 0; i < NRS; i++) fprintf(f, " %s=%d", RS_NAMES[i], (int)RS_LIST[i]);
        fprintf(f, "\n# names TSS");
        for (int i = 0; i < NTSS; i++) fprintf(f, " %s", TSS_NAMES[i]);
        fprintf(f, "\n# names SS");
        for (int i = 0; i < NSS; i++) fprintf(f, " %s", SS_NAMES[i]);
        fprintf(f, "\n");
        for (DWORD i = 0; i < MAXREC; i++) {
            Rec *r = &g_rec[i];
            if (!r->used) continue;
            const Key *k = &r->k;
            fprintf(f, "REC draws=%llu prims=%llu frames=%lu..%lu %s prim=%lu fvf=%lx decl=%lx vs=%lx ps=%lx "
                       "rt=%lu,%lu,%lu,%lu depth=%lu\n",
                    r->draws, r->prims, (unsigned long)r->first_frame, (unsigned long)r->last_frame,
                    DRAW_NAMES[k->draw], (unsigned long)k->prim, (unsigned long)k->fvf, (unsigned long)k->decl,
                    (unsigned long)k->vs, (unsigned long)k->ps, (unsigned long)k->rt[0], (unsigned long)k->rt[1],
                    (unsigned long)k->rt[2], (unsigned long)k->rtfmt, (unsigned long)k->depth);
            fprintf(f, " RS");
            for (int j = 0; j < NRS; j++) fprintf(f, " %lx", (unsigned long)k->rs[j]);
            for (int s = 0; s < NSTAGE; s++) {
                fprintf(f, "\n TSS%d", s);
                for (int j = 0; j < NTSS; j++) fprintf(f, " %lx", (unsigned long)k->tss[s][j]);
            }
            for (int s = 0; s < NSAMP; s++) {
                fprintf(f, "\n SS%d", s);
                for (int j = 0; j < NSS; j++) fprintf(f, " %lx", (unsigned long)k->ss[s][j]);
                fprintf(f, "\n TEX%d %lx %lu %lu %lu", s, (unsigned long)k->tex[s][0], (unsigned long)k->tex[s][1],
                        (unsigned long)k->tex[s][2], (unsigned long)k->tex[s][3]);
            }
            fprintf(f, "\n SITES");
            for (int j = 0; j < 8 && r->sites[j]; j++) {
                char nm[MAX_PATH + 16];
                site_name(r->sites[j], nm, sizeof nm);
                fprintf(f, " %s:%lu", nm, (unsigned long)r->site_n[j]);
            }
            fprintf(f, "\n");
        }
        fclose(f);
        MoveFileExA(tmp, g_path, MOVEFILE_REPLACE_EXISTING);
    }
    LeaveCriticalSection(&g_cs);
}

/* ---- hooks ---- */

static HRESULT STDMETHODCALLTYPE hk_DP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT start, UINT n)
{
    record(d, DRAW_DP, t, n, __builtin_return_address(0));
    return g_DP(d, t, start, n);
}
static HRESULT STDMETHODCALLTYPE hk_DIP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, INT base, UINT minv, UINT nv,
                                        UINT start, UINT n)
{
    record(d, DRAW_DIP, t, n, __builtin_return_address(0));
    return g_DIP(d, t, base, minv, nv, start, n);
}
static HRESULT STDMETHODCALLTYPE hk_DPUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT n, const void *v, UINT stride)
{
    record(d, DRAW_DPUP, t, n, __builtin_return_address(0));
    return g_DPUP(d, t, n, v, stride);
}
static HRESULT STDMETHODCALLTYPE hk_DIPUP(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT minv, UINT nv, UINT n,
                                          const void *idx, D3DFORMAT fmt, const void *v, UINT stride)
{
    record(d, DRAW_DIPUP, t, n, __builtin_return_address(0));
    return g_DIPUP(d, t, minv, nv, n, idx, fmt, v, stride);
}
static HRESULT STDMETHODCALLTYPE hk_Present(IDirect3DDevice9 *d, const RECT *a, const RECT *b, HWND w,
                                            const RGNDATA *rg)
{
    g_frame++;
    if (g_frame % 120 == 0) dump();
    return g_Present(d, a, b, w, rg);
}

int rlog_init(const char *dir)
{
    char env[MAX_PATH];
    DWORD n = GetEnvironmentVariableA("STRAWBERRYRE_RENDERLOG", env, sizeof env);
    if (n && n < sizeof env) {
        snprintf(g_path, sizeof g_path, "%s", env);
    } else {
        char ini[MAX_PATH + 32];
        snprintf(ini, sizeof ini, "%sStrawberryRE.ini", dir);
        if (!GetPrivateProfileIntA("Original", "RenderLog", 0, ini)) return 0;
        snprintf(g_path, sizeof g_path, "%sd3d9_render.log", dir);
    }
    g_rec = (Rec *)VirtualAlloc(NULL, sizeof(Rec) * MAXREC, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_rec) return 0;
    InitializeCriticalSection(&g_cs);
    g_exe = GetModuleHandleA(NULL);
    g_on = 1;
    return 1;
}

void rlog_device(IDirect3DDevice9 *dev, rlog_patch_fn patch)
{
    if (!g_on || !dev) return;
    void **vt = *(void ***)dev;
    patch(vt, SLOT(DrawPrimitive), (void *)hk_DP, (void **)&g_DP);
    patch(vt, SLOT(DrawIndexedPrimitive), (void *)hk_DIP, (void **)&g_DIP);
    patch(vt, SLOT(DrawPrimitiveUP), (void *)hk_DPUP, (void **)&g_DPUP);
    patch(vt, SLOT(DrawIndexedPrimitiveUP), (void *)hk_DIPUP, (void **)&g_DIPUP);
    patch(vt, SLOT(Present), (void *)hk_Present, (void **)&g_Present);
}

void rlog_shutdown(void)
{
    if (g_on) dump();
}
