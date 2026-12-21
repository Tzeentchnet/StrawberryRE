/* rhi_pipelines.h - the closed list of pipelines: every state combination the original Strawberry.exe drew with,
 * on the 15 playable levels and the menus (docs/RENDER_STATES.md §4). Measured with the d3d9 shim's logger and checked
 * by "python tools/rstates.py report --check src/render/rhi_pipelines.h": every logged draw must map to one entry.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * X(name, vs, ps, layout, blend, depth, stencil, cull, color), ordered by draw count, then the node programs' entries:
 * they are in the exe but no node of theirs drew in any scene logged, so their blend/depth/mask are the frame's
 * defaults (RENDER_STATES.md §4.3) until a log shows them. The draw site in Strawberry.exe
 * is in each comment. Cull names are D3D9's (CW = clockwise triangles are culled, the default). */
#ifndef STRAWBERRYRE_RHI_PIPELINES_H
#define STRAWBERRYRE_RHI_PIPELINES_H

#define RHI_PIPELINES(X) \
    /* 2D (0x423d00 → 0x423f79): HUD, menus, text, screen fades */ \
    X(SPRITE,                RHW,     STAGE0,    RHW_C_T, ALPHA, OFF,   OFF,         NONE, RGBA) \
    X(SPRITE_ADD,            RHW,     STAGE0,    RHW_C_T, ADD,   OFF,   OFF,         NONE, RGBA) \
    X(SPRITE_ALPHA_MASK,     RHW,     WHITE,     RHW_C_T, OFF,   OFF,   OFF,         NONE, A)    /* 0x423e15 */ \
    /* static world, .sts (0x4208b0 → 0x420b58 opaque; 0x420c20 → 0x420fcb blended, sorted) */ \
    X(WORLD,                 XYZ,     STAGE0,    XYZ_C_T, OFF,   WRITE, OFF,         CW,   RGB) \
    X(WORLD_AT,              XYZ,     STAGE0_AT, XYZ_C_T, OFF,   WRITE, OFF,         CW,   RGB) \
    X(WORLD_BLEND,           XYZ,     STAGE0,    XYZ_C_T, ALPHA, TEST,  OFF,         CW,   RGB) \
    X(WORLD_BLEND_ZWRITE,    XYZ,     STAGE0,    XYZ_C_T, ALPHA, WRITE, OFF,         CW,   RGB) \
    /* sky backdrop (0x40a5c0 → 0x40aa18..0x40ada2, 4-5 fans), drawn first with no depth */ \
    X(SKY,                   XYZ,     STAGE0,    XYZ_C_T, OFF,   OFF,   OFF,         CW,   RGB) \
    X(SKY_BLEND,             XYZ,     STAGE0,    XYZ_C_T, ALPHA, OFF,   OFF,         CW,   RGB) \
    /* stencil shadows (0x429b90): volume faces, then a full-screen quad where the count is not 0x80 */ \
    X(SHADOW_VOLUME_INCR,    XYZ,     WHITE,     XYZ_C_T, ADD,   TEST,  SHADOW_INCR, CCW,  RGB)  /* 0x42a227 */ \
    X(SHADOW_VOLUME_DECR,    XYZ,     WHITE,     XYZ_C_T, ADD,   TEST,  SHADOW_DECR, CW,   RGB)  /* 0x42a29e */ \
    X(SHADOW_FILL,           RHW,     WHITE,     RHW_C_T, ALPHA, OFF,   SHADOW_FILL, CW,   RGB)  /* 0x42a3ad */ \
    /* objects without a shader (0x425c00 → 0x425f81 blended, 0x426178 additive): effects, billboards */ \
    X(EFFECT_BLEND,          XYZ,     STAGE0,    XYZ_C_T, ALPHA, TEST,  OFF,         NONE, RGB) \
    X(EFFECT_BLEND_A,        XYZ,     STAGE0,    XYZ_C_T, ALPHA, TEST,  OFF,         NONE, RGBA) \
    X(EFFECT_ADD,            XYZ,     STAGE0,    XYZ_C_T, ADD,   TEST,  OFF,         NONE, RGB) \
    X(EFFECT_ADD_A,          XYZ,     STAGE0,    XYZ_C_T, ADD,   TEST,  OFF,         NONE, RGBA) \
    /* skinned instances (0x426650 → 0x426ae2): mode 5 cartoon, mode 7 lit; blend/cull/mask from the material */ \
    X(CARTOON,               CARTOON, CARTOON,   SKIN,    OFF,   WRITE, OFF,         CW,   RGB) \
    X(CARTOON_A,             CARTOON, CARTOON,   SKIN,    OFF,   WRITE, OFF,         CW,   RGBA) \
    X(SKIN,                  SKIN2,   STAGE0,    SKIN,    OFF,   WRITE, OFF,         CW,   RGB) \
    X(SKIN_AT,               SKIN2,   STAGE0_AT, SKIN,    OFF,   WRITE, OFF,         CW,   RGB) \
    X(SKIN_2SIDED,           SKIN2,   STAGE0,    SKIN,    OFF,   WRITE, OFF,         NONE, RGB) \
    X(SKIN_BLEND,            SKIN2,   STAGE0,    SKIN,    ALPHA, TEST,  OFF,         NONE, RGB) \
    X(SKIN_BLEND_A,          SKIN2,   STAGE0,    SKIN,    ALPHA, TEST,  OFF,         NONE, RGBA) \
    X(SKIN_BLEND_ZWRITE,     SKIN2,   STAGE0,    SKIN,    ALPHA, WRITE, OFF,         CW,   RGB) \
    X(SKIN_BLEND_ZWRITE_A,   SKIN2,   STAGE0,    SKIN,    ALPHA, WRITE, OFF,         CW,   RGBA) \
    X(SKIN_BLEND_ZWRITE_2S_A, SKIN2,  STAGE0,    SKIN,    ALPHA, WRITE, OFF,         NONE, RGBA) \
    X(SKIN_BLEND_ALPHAONLY,  SKIN2,   STAGE0,    SKIN,    ALPHA, WRITE, OFF,         CW,   A) \
    X(SKIN_BLEND_ALPHAONLY_2S, SKIN2, STAGE0,    SKIN,    ALPHA, WRITE, OFF,         NONE, A) \
    /* the same on a cut-out material: the bind 0x423780 (0x4268cd) turns the alpha test on by the material's mode, \
     * whatever the blend; no fading cut-out was in the logged scenes */ \
    X(SKIN_BLEND_ZWRITE_AT,  SKIN2,   STAGE0_AT, SKIN,    ALPHA, WRITE, OFF,         CW,   RGB) \
    X(SKIN_BLEND_ZWRITE_A_AT, SKIN2,  STAGE0_AT, SKIN,    ALPHA, WRITE, OFF,         CW,   RGBA) \
    X(SKIN_BLEND_ALPHAONLY_AT, SKIN2, STAGE0_AT, SKIN,    ALPHA, WRITE, OFF,         CW,   A) \
    X(SKIN_ADD,              SKIN2,   STAGE0,    SKIN,    ADD,   TEST,  OFF,         NONE, RGB) \
    X(SKIN_ADD_A,            SKIN2,   STAGE0,    SKIN,    ADD,   TEST,  OFF,         NONE, RGBA) \
    X(SKIN_ADD_ALPHAONLY,    SKIN2,   STAGE0,    SKIN,    ADD,   WRITE, OFF,         CW,   A) \
    X(SKIN_ADD_ALPHAONLY_2S, SKIN2,   STAGE0,    SKIN,    ADD,   WRITE, OFF,         NONE, A) \
    /* the node programs, unseen (FORMAT_VSH.md §5, §6). 0x4250d0 sets CULLMODE per node: CW here */ \
    X(NODE_STRAIGHT,         STRAIGHT, STAGE0,   XYZ_N_C_T, OFF, WRITE, OFF,        CW,   RGB)  /* 0x424810 */ \
    X(NODE_LIGHTSOURCE,      LIGHTSOURCE, STAGE0, XYZ_N_C_T, OFF, WRITE, OFF,       CW,   RGB)  /* 0x4253a6 */ \
    X(NODE_TOON,             TOON,    TOON,      XYZ_N_C_T, OFF, WRITE, OFF,        CW,   RGB)  /* 0x42713f */ \
    X(NODE_OUTLINE,          OUTLINE, STAGE0,    XYZ_N_C_T, OFF, WRITE, OFF,        CCW,  RGB)  /* 0x42718f */ \
    X(NODE_TOON_2X,          TOON,    CARTOON,   XYZ_N_C_T, OFF, WRITE, OFF,        CW,   RGB)  /* 0x427a75 */

#endif
