/* rhi.c - the backend-independent part of the render interface: the pipeline table, the choice of backend and the
 * calls into the one started (rhi_backend.h).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "rhi_backend.h"

const RhiPipelineDesc rhi_pipeline_desc[RHI_PIPE_COUNT] = {
#define X(name, vs, ps, layout, blend, depth, stencil, cull, color) \
    { RHI_VS_##vs, RHI_PS_##ps, RHI_LAYOUT_##layout, RHI_BLEND_##blend, RHI_DEPTH_##depth, RHI_STENCIL_##stencil, \
      RHI_CULL_##cull, RHI_COLOR_##color },
    RHI_PIPELINES(X)
#undef X
};

static const RhiOps *ops;   /* the started backend's (one device at a time) */
static char err_buf[1024];

const char *rhi_error(void) { return ops ? ops->error() : err_buf; }

/* AUTO: D3D11, then Vulkan, then D3D9; a named backend is that one alone */
RhiDevice *rhi_create(const RhiDesc *desc)
{
    const RhiOps *order[3];
    int n = 0;
    switch (desc->backend) {
    case RHI_BACKEND_AUTO: order[n++] = &rhi_ops_d3d11; order[n++] = &rhi_ops_vk;
        order[n++] = &rhi_ops_d3d9; break;
    case RHI_BACKEND_D3D11: order[n++] = &rhi_ops_d3d11; break;
    case RHI_BACKEND_VULKAN: order[n++] = &rhi_ops_vk; break;
    case RHI_BACKEND_D3D9: order[n++] = &rhi_ops_d3d9; break;
    default: snprintf(err_buf, sizeof err_buf, "unknown render backend %d", (int)desc->backend); return NULL;
    }
    err_buf[0] = 0;
    for (int i = 0; i < n; i++) {
        RhiDesc d = *desc;
        d.backend = RHI_BACKEND_AUTO;   /* each backend's own create takes AUTO as "me" */
        RhiDevice *dev = order[i]->create(&d);
        if (dev) {
            ops = order[i];
            return dev;
        }
        size_t len = strlen(err_buf);
        snprintf(err_buf + len, sizeof err_buf - len, "%s%s", len ? "; " : "", order[i]->error());
    }
    return NULL;
}

#ifdef _WIN32
int rhi_cover_monitor(HWND h, RhiCover *c, int on)
{
    if (on) {
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        c->place.length = sizeof c->place;
        if (!GetWindowPlacement(h, &c->place) || !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi))
            return -1;
        c->style = GetWindowLongW(h, GWL_STYLE);
        SetWindowLongW(h, GWL_STYLE, (LONG)(c->style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(h, GWL_STYLE, c->style);
        SetWindowPlacement(h, &c->place);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                     SWP_FRAMECHANGED);
    }
    return 0;
}
#endif

#define RHI_CALL_R(ret, name, params, args) ret rhi_##name params { return ops->name args; }
#define RHI_CALL_V(name, params, args) void rhi_##name params { ops->name args; }
RHI_FUNCS(RHI_CALL_R, RHI_CALL_V)

void rhi_destroy(RhiDevice *d)
{
    if (!d || !ops) return;
    ops->destroy(d);
    ops = NULL;
}
