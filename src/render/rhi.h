/* rhi.h - the render interface of StrawberryRE: a thin layer shaped around what this game draws (ROADMAP Phase 5).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The game code never calls a graphics API; it calls this. Backends: render_d3d11.c (the default on Windows),
 * render_vk.c (Linux/Steam Deck to come), render_d3d9.c (where neither starts). Nothing here is a general engine: the states
 * are a CLOSED LIST, the pipelines that the original Strawberry.exe was seen drawing with, measured by the d3d9 shim's
 * render-state logger on every level (docs/RENDER_STATES.md, tools/rstates.py). A backend builds every pipeline of
 * RHI_PIPELINES once at start-up (D3D11 state objects, Vulkan pipelines + an on-disk cache), so nothing is compiled
 * while playing. A draw the list does not cover is a bug in the list, not something to build on the fly.
 *
 * Conventions kept from the original, so data and maths carry over unchanged:
 *   - row vectors, matrices as D3D9/D3DX store them (pos * World * View * Proj), D3D clip space (z in 0..1);
 *   - colours as D3DCOLOR bytes (B, G, R, A in memory) = RHI_FMT_BGRA8, read by the shaders with D3D9's swizzle;
 *   - the frame is drawn into an off-screen RHI_FMT_BGRA8 target with alpha (the original needs destination alpha),
 *     then copied to the window (rhi_present), as Strawberry.exe 0x41a440 does with StretchRect.
 */
#ifndef STRAWBERRYRE_RHI_H
#define STRAWBERRYRE_RHI_H

#include <stddef.h>
#include <stdint.h>

/* ---- programs (src/shaders/game.hlsl, compiled by build.bat into build/shaders/shaders_dxbc.h) ---- */
typedef enum {
    RHI_VS_SKIN2,      /* 2bones_skin.vsh, instance mode 7: lit by ambient + 4 point lights */
    RHI_VS_CARTOON,    /* SkinnedCartoon.vsh, instance mode 5: unlit colour + a ramp coordinate */
    RHI_VS_XYZ,        /* fixed function, world-space positions (FVF 0x142 / 0x152) */
    RHI_VS_RHW,        /* fixed function, pre-transformed screen positions (FVF 0x144) */
    /* the node programs (constant slot 2, FORMAT_VSH.md §5, §6): in the exe, never seen drawing in the scenes probed */
    RHI_VS_STRAIGHT,   /* straight.vsh: m4x4, colour and uv passed on */
    RHI_VS_LIGHTSOURCE,/* lightsource.vsh: colour * (ambient + 4 point lights) */
    RHI_VS_TOON,       /* the inline toon program 0x4ca778: colour + a ramp coordinate towards one light */
    RHI_VS_OUTLINE,    /* the inline outline program 0x4ca8c0: pushed out along the normal, coloured by c10 */
    RHI_VS_COUNT
} RhiVertexProgram;

typedef enum {
    RHI_PS_STAGE0,     /* rgb = 2 * tex * diffuse, a = tex.a * diffuse.a (stage 0 as the game always sets it) */
    RHI_PS_STAGE0_AT,  /* the same with the alpha test (GREATEREQUAL 0x80) */
    RHI_PS_WHITE,      /* the same with no texture bound: D3D9 reads it as white */
    RHI_PS_CARTOON,    /* stage 0, then stage 1 = 2 * ramp(uv1) * current */
    RHI_PS_TOON,       /* stage 0, then stage 1 = ramp(uv1) * current (MODULATE: the inline toon of 0x426bc0) */
    RHI_PS_COUNT
} RhiPixelProgram;

/* ---- vertex layouts ---- */
typedef enum {
    RHI_LAYOUT_SKIN,       /* declaration 1 (FORMAT_VSH.md §2): 6 streams = position f3, normal f3, weights f4,
                            * bone slots D3DCOLOR, colour D3DCOLOR, uv f2: the .hsm buffers as they are */
    RHI_LAYOUT_XYZ_C_T,    /* FVF 0x142: position f3, colour D3DCOLOR, uv f2 (stride 24): .sts world, sky, effects */
    RHI_LAYOUT_XYZ_N_C_T,  /* FVF 0x152 = declaration 0: position f3, normal f3, colour, uv (stride 36): the node
                            * programs, unseen */
    RHI_LAYOUT_RHW_C_T,    /* FVF 0x144: x, y, z, rhw f4, colour, uv (stride 28): 2D, full-screen passes */
    RHI_LAYOUT_COUNT
} RhiLayout;

/* ---- the fixed-function state, as the closed sets the original uses ---- */
typedef enum {
    RHI_BLEND_OFF,
    RHI_BLEND_ALPHA,       /* SRCALPHA, INVSRCALPHA */
    RHI_BLEND_ADD,         /* ONE, ONE */
    RHI_BLEND_COUNT        /* the exe also has SRCALPHA/ONE, ONE/ZERO, DESTALPHA/INVDESTALPHA and BLENDFACTOR/ONE
                            * paths (ANALYSE.md §6.2) that no level drew with: add them when a draw needs them */
} RhiBlend;

typedef enum {
    RHI_DEPTH_OFF,         /* ZENABLE FALSE */
    RHI_DEPTH_TEST,        /* LESSEQUAL, no write */
    RHI_DEPTH_WRITE,       /* LESSEQUAL and write */
    RHI_DEPTH_COUNT
} RhiDepth;

typedef enum {
    RHI_STENCIL_OFF,
    RHI_STENCIL_SHADOW_INCR,  /* shadow volume, one face: ALWAYS, pass = INCR */
    RHI_STENCIL_SHADOW_DECR,  /* the other face: ALWAYS, pass = DECR */
    RHI_STENCIL_SHADOW_FILL,  /* the darkening quad: ref 0x80 LESSEQUAL stencil, pass = ZERO (resets as it draws) */
    RHI_STENCIL_COUNT
} RhiStencil;

typedef enum { RHI_CULL_NONE, RHI_CULL_CW, RHI_CULL_CCW, RHI_CULL_COUNT } RhiCull;   /* D3D9 names: CW culls
                                                                                      * clockwise triangles */
typedef enum { RHI_COLOR_RGB, RHI_COLOR_RGBA, RHI_COLOR_A, RHI_COLOR_COUNT } RhiColorWrite;

typedef struct {
    uint8_t vs, ps, layout;                     /* RhiVertexProgram, RhiPixelProgram, RhiLayout */
    uint8_t blend, depth, stencil, cull, color; /* RhiBlend, RhiDepth, RhiStencil, RhiCull, RhiColorWrite */
} RhiPipelineDesc;

/* the closed list (rhi_pipelines.h, docs/RENDER_STATES.md §4): X(name, vs, ps, layout, blend, depth, stencil, cull, color) */
#include "rhi_pipelines.h"

typedef enum {
#define X(name, vs, ps, layout, blend, depth, stencil, cull, color) RHI_PIPE_##name,
    RHI_PIPELINES(X)
#undef X
    RHI_PIPE_COUNT
} RhiPipeline;

extern const RhiPipelineDesc rhi_pipeline_desc[RHI_PIPE_COUNT];   /* rhi.c */

/* samplers: every draw of every level samples with WRAP and LINEAR min/mag/mip (MAXANISOTROPY 8 is set on stage 0,
 * but with a LINEAR filter it does nothing), so a backend makes that one sampler and binds it to both stages */

typedef enum {
    RHI_TRIANGLES, RHI_TRIANGLE_STRIP, RHI_LINES,
    RHI_TRIANGLE_FAN   /* only through rhi_draw_immediate: turned into a list (D3D11 and Vulkan have no fans) */
} RhiTopology;

/* ---- objects ---- */
typedef struct RhiDevice RhiDevice;
typedef struct RhiBuffer RhiBuffer;
typedef struct RhiTexture RhiTexture;

typedef enum { RHI_BACKEND_AUTO, RHI_BACKEND_D3D11, RHI_BACKEND_VULKAN, RHI_BACKEND_D3D9 } RhiBackend;
typedef enum { RHI_FMT_BGRA8, RHI_FMT_COUNT } RhiFormat;   /* the game's textures all end up 32-bit (FORMAT_MAT.md) */
typedef enum { RHI_BUF_VERTEX, RHI_BUF_INDEX16, RHI_BUF_CONSTANT } RhiBufferKind;

typedef struct {
    RhiBackend backend;          /* AUTO = D3D11, then Vulkan, then D3D9 (--renderer d3d11|vulkan|d3d9) */
    void *window;                /* HWND on Windows */
    int width, height;           /* the game's render size (the off-screen target) */
    int vsync, msaa;             /* msaa: 1, 2, 4, 8 */
    int debug;                   /* the API's validation layer when available; its warnings and errors go to stderr
                                  * (and the debugger), each kind of message a few times */
} RhiDesc;

RhiDevice *rhi_create(const RhiDesc *d);         /* NULL when no backend could start; rhi_error() says why */
void rhi_destroy(RhiDevice *dev);
const char *rhi_error(void);
const char *rhi_backend_name(const RhiDevice *dev);
int rhi_resize(RhiDevice *dev, int window_w, int window_h);   /* the window; the render size stays */
/* exclusive full screen (on = 1) on the window's monitor, in the desktop's own mode, or back to the window (0). The
 * backend takes it again when the window comes back to the front after Alt-Tab. 0 = done; rhi_fullscreen says
 * whether it is asked for */
int rhi_set_fullscreen(RhiDevice *dev, int on);
int rhi_fullscreen(const RhiDevice *dev);
/* 1 once the device is gone (a driver update or reset) and nothing more can be drawn with it; rhi_error says why.
 * D3D9 makes its own again and never says so */
int rhi_lost(const RhiDevice *dev);
/* the render size, the samples and the vsync changed between two frames (the settings page): the main target is made
 * again. Returns the samples it got (the most the device has, up to msaa), or -1 with the old ones back */
int rhi_set_options(RhiDevice *dev, int w, int h, int msaa, int vsync);

RhiBuffer *rhi_buffer_create(RhiDevice *dev, RhiBufferKind kind, size_t size, const void *data, int dynamic);
void rhi_buffer_update(RhiDevice *dev, RhiBuffer *b, const void *data, size_t size);  /* dynamic: discards */
void rhi_buffer_destroy(RhiDevice *dev, RhiBuffer *b);

/* levels[i] = BGRA8 rows of mip i, top-down */
RhiTexture *rhi_texture_create(RhiDevice *dev, int w, int h, int nlevels, const void *const *levels);
RhiTexture *rhi_texture_create_dynamic(RhiDevice *dev, int w, int h);   /* one level, rewritten by rhi_texture_update */
void rhi_texture_update(RhiDevice *dev, RhiTexture *t, const void *bgra);  /* the whole level 0, BGRA8 rows, top-down */
RhiTexture *rhi_target_create(RhiDevice *dev, int w, int h);  /* a render target that can also be sampled */
void rhi_texture_destroy(RhiDevice *dev, RhiTexture *t);

/* ---- a frame ---- */
void rhi_begin_frame(RhiDevice *dev);                         /* binds the main off-screen target */
void rhi_set_target(RhiDevice *dev, RhiTexture *target);      /* NULL = the main target; extra targets have no depth */
enum { RHI_CLEAR_COLOR = 1, RHI_CLEAR_DEPTH = 2, RHI_CLEAR_STENCIL = 4 };
void rhi_clear(RhiDevice *dev, int what, uint32_t bgra, float depth, uint8_t stencil);
void rhi_set_viewport(RhiDevice *dev, int x, int y, int w, int h, float zmin, float zmax);

void rhi_set_pipeline(RhiDevice *dev, RhiPipeline p);
/* slot 0 = the skin block (c0..c64), slot 1 = the fixed block: the caller gives WVP (4 rows, 64 bytes); the backend
 * fills ScreenToClip from the current viewport, with its own half-pixel shift; slot 2 = the node block (c0..c20, as
 * 0x424810 / 0x4250d0 / 0x426bc0 upload it: VP as columns, game.hlsl) */
void rhi_set_constants(RhiDevice *dev, int slot, const void *data, size_t size);
void rhi_set_texture(RhiDevice *dev, int stage, RhiTexture *t);   /* stage 0..1; NULL = none (RHI_PS_WHITE) */
void rhi_set_vertex_buffers(RhiDevice *dev, int n, RhiBuffer *const *b, const uint32_t *strides,
                            const uint32_t *offsets);
void rhi_set_index_buffer(RhiDevice *dev, RhiBuffer *b, uint32_t offset);

void rhi_draw(RhiDevice *dev, RhiTopology t, uint32_t first_vertex, uint32_t nvertices);
void rhi_draw_indexed(RhiDevice *dev, RhiTopology t, uint32_t first_index, uint32_t nindices, int32_t base_vertex);
/* DrawPrimitiveUP: vertices from the caller's memory, through a per-frame ring buffer (half of the original's draws
 * are of this kind: 2D, sky, particles, shadow volumes). The buffers of rhi_set_vertex_buffers stay set for the next
 * rhi_draw / rhi_draw_indexed. */
void rhi_draw_immediate(RhiDevice *dev, RhiTopology t, const void *vertices, uint32_t nvertices, uint32_t stride);

void rhi_present(RhiDevice *dev);   /* the main target, scaled to the window (aspect kept), then present */

/* the main target as it is now (before rhi_present), w x h BGRA8 top-down rows into out (w * h * 4 bytes): for
 * screenshots and the screenshot comparisons between backends. 0 = done */
int rhi_read_pixels(RhiDevice *dev, void *out);

#endif
