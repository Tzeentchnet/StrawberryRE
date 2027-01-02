/* rhi_backend.h - what a backend of rhi.h exports, and how rhi.c reaches it (ROADMAP Phase 5).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Each backend (render_d3d11.c, render_vk.c, render_d3d9.c) implements the functions of rhi.h under its own names: it defines
 * RHI_IMPL(name) before including this header, e.g. "#define RHI_IMPL(n) rhi_vk_##n", so its rhi_draw is
 * rhi_vk_draw and so on, and ends with RHI_BACKEND_OPS(vk), its table of them. rhi.c includes this header without
 * RHI_IMPL and holds the public rhi_* functions: rhi_create tries the backends (rhi.h's order and --renderer) and the
 * others call the started one through its table. There is one device at a time, so the table is a global of rhi.c,
 * and RhiDevice, RhiBuffer and RhiTexture are each backend's own structs, opaque to rhi.c. */
#ifndef STRAWBERRYRE_RHI_BACKEND_H
#define STRAWBERRYRE_RHI_BACKEND_H

#ifdef RHI_IMPL
#define rhi_create RHI_IMPL(create)
#define rhi_error RHI_IMPL(error)
#define rhi_destroy RHI_IMPL(destroy)
#define rhi_backend_name RHI_IMPL(backend_name)
#define rhi_resize RHI_IMPL(resize)
#define rhi_set_fullscreen RHI_IMPL(set_fullscreen)
#define rhi_fullscreen RHI_IMPL(fullscreen)
#define rhi_lost RHI_IMPL(lost)
#define rhi_set_options RHI_IMPL(set_options)
#define rhi_buffer_create RHI_IMPL(buffer_create)
#define rhi_buffer_update RHI_IMPL(buffer_update)
#define rhi_buffer_destroy RHI_IMPL(buffer_destroy)
#define rhi_texture_create RHI_IMPL(texture_create)
#define rhi_texture_create_dynamic RHI_IMPL(texture_create_dynamic)
#define rhi_texture_update RHI_IMPL(texture_update)
#define rhi_target_create RHI_IMPL(target_create)
#define rhi_texture_destroy RHI_IMPL(texture_destroy)
#define rhi_begin_frame RHI_IMPL(begin_frame)
#define rhi_set_target RHI_IMPL(set_target)
#define rhi_clear RHI_IMPL(clear)
#define rhi_set_viewport RHI_IMPL(set_viewport)
#define rhi_set_pipeline RHI_IMPL(set_pipeline)
#define rhi_set_constants RHI_IMPL(set_constants)
#define rhi_set_texture RHI_IMPL(set_texture)
#define rhi_set_vertex_buffers RHI_IMPL(set_vertex_buffers)
#define rhi_set_index_buffer RHI_IMPL(set_index_buffer)
#define rhi_draw RHI_IMPL(draw)
#define rhi_draw_indexed RHI_IMPL(draw_indexed)
#define rhi_draw_immediate RHI_IMPL(draw_immediate)
#define rhi_present RHI_IMPL(present)
#define rhi_read_pixels RHI_IMPL(read_pixels)
#endif

#include "rhi.h"

/* the functions after rhi_create, rhi_error and rhi_destroy: R(ret, name, params, args) returns a value,
 * V(name, params, args) does not (C has no "return f();" in a void function) */
#define RHI_FUNCS(R, V) \
    R(const char *, backend_name, (const RhiDevice *d), (d)) \
    R(int, resize, (RhiDevice *d, int w, int h), (d, w, h)) \
    R(int, set_fullscreen, (RhiDevice *d, int on), (d, on)) \
    R(int, fullscreen, (const RhiDevice *d), (d)) \
    R(int, lost, (const RhiDevice *d), (d)) \
    R(int, set_options, (RhiDevice *d, int w, int h, int msaa, int vsync), (d, w, h, msaa, vsync)) \
    R(RhiBuffer *, buffer_create, (RhiDevice *d, RhiBufferKind kind, size_t size, const void *data, int dynamic), \
      (d, kind, size, data, dynamic)) \
    V(buffer_update, (RhiDevice *d, RhiBuffer *b, const void *data, size_t size), (d, b, data, size)) \
    V(buffer_destroy, (RhiDevice *d, RhiBuffer *b), (d, b)) \
    R(RhiTexture *, texture_create, (RhiDevice *d, int w, int h, int nlevels, const void *const *levels), \
      (d, w, h, nlevels, levels)) \
    R(RhiTexture *, texture_create_dynamic, (RhiDevice *d, int w, int h), (d, w, h)) \
    V(texture_update, (RhiDevice *d, RhiTexture *t, const void *bgra), (d, t, bgra)) \
    R(RhiTexture *, target_create, (RhiDevice *d, int w, int h), (d, w, h)) \
    V(texture_destroy, (RhiDevice *d, RhiTexture *t), (d, t)) \
    V(begin_frame, (RhiDevice *d), (d)) \
    V(set_target, (RhiDevice *d, RhiTexture *t), (d, t)) \
    V(clear, (RhiDevice *d, int what, uint32_t bgra, float depth, uint8_t stencil), (d, what, bgra, depth, stencil)) \
    V(set_viewport, (RhiDevice *d, int x, int y, int w, int h, float zmin, float zmax), (d, x, y, w, h, zmin, zmax)) \
    V(set_pipeline, (RhiDevice *d, RhiPipeline p), (d, p)) \
    V(set_constants, (RhiDevice *d, int slot, const void *data, size_t size), (d, slot, data, size)) \
    V(set_texture, (RhiDevice *d, int stage, RhiTexture *t), (d, stage, t)) \
    V(set_vertex_buffers, (RhiDevice *d, int n, RhiBuffer *const *b, const uint32_t *strides, \
                           const uint32_t *offsets), (d, n, b, strides, offsets)) \
    V(set_index_buffer, (RhiDevice *d, RhiBuffer *b, uint32_t offset), (d, b, offset)) \
    V(draw, (RhiDevice *d, RhiTopology t, uint32_t first, uint32_t n), (d, t, first, n)) \
    V(draw_indexed, (RhiDevice *d, RhiTopology t, uint32_t first_index, uint32_t n, int32_t base_vertex), \
      (d, t, first_index, n, base_vertex)) \
    V(draw_immediate, (RhiDevice *d, RhiTopology t, const void *vertices, uint32_t n, uint32_t stride), \
      (d, t, vertices, n, stride)) \
    V(present, (RhiDevice *d), (d)) \
    R(int, read_pixels, (RhiDevice *d, void *out), (d, out))

typedef struct RhiOps {
    const char *name;                         /* "D3D11", "Vulkan", "D3D9": rhi_error's prefix when it could not start */
    RhiDevice *(*create)(const RhiDesc *d);
    const char *(*error)(void);
    void (*destroy)(RhiDevice *d);
#define RHI_OPS_R(ret, name, params, args) ret (*name) params;
#define RHI_OPS_V(name, params, args) void (*name) params;
    RHI_FUNCS(RHI_OPS_R, RHI_OPS_V)
#undef RHI_OPS_R
#undef RHI_OPS_V
} RhiOps;

extern const RhiOps rhi_ops_d3d11, rhi_ops_vk, rhi_ops_d3d9;

#ifdef _WIN32
#include <windows.h>
/* rhi_set_fullscreen without an exclusive mode: the window over its whole monitor (on), or back where it was. 0 = done */
typedef struct { WINDOWPLACEMENT place; LONG style; } RhiCover;
int rhi_cover_monitor(HWND h, RhiCover *c, int on);   /* rhi.c */
#endif

/* at the end of a backend: its table. rhi_##name is pasted, then rescanned into the backend's own name */
#define RHI_OPS_INIT_R(ret, name, params, args) rhi_##name,
#define RHI_OPS_INIT_V(name, params, args) rhi_##name,
#define RHI_BACKEND_OPS(id, label) \
    const RhiOps rhi_ops_##id = { label, rhi_create, rhi_error, rhi_destroy, RHI_FUNCS(RHI_OPS_INIT_R, RHI_OPS_INIT_V) };

#endif
