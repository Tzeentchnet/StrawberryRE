/* rhi.c - the backend-independent part of the render interface: the pipeline table.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "rhi.h"

const RhiPipelineDesc rhi_pipeline_desc[RHI_PIPE_COUNT] = {
#define X(name, vs, ps, layout, blend, depth, stencil, cull, color) \
    { RHI_VS_##vs, RHI_PS_##ps, RHI_LAYOUT_##layout, RHI_BLEND_##blend, RHI_DEPTH_##depth, RHI_STENCIL_##stencil, \
      RHI_CULL_##cull, RHI_COLOR_##color },
    RHI_PIPELINES(X)
#undef X
};
