// game.hlsl - the vertex and pixel programs of StrawberryRE, one source for every backend (ROADMAP Phase 5).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What they reproduce (docs/FORMAT_VSH.md, docs/RENDER_STATES.md):
//   vs_skin2     = Shaders/2bones_skin.vsh       (FORMAT_VSH §4.2), declaration 1, instance mode 7
//   vs_cartoon   = Shaders/SkinnedCartoon.vsh    (FORMAT_VSH §4.3), declaration 1, instance mode 5
//   vs_xyz       = fixed function, FVF 0x142/0x152 (positions in world space; LIGHTING is always FALSE, so the
//                  normal of 0x152 is never used)
//   vs_rhw       = fixed function, FVF 0x144 (pre-transformed screen positions)
//   vs_straight  = Shaders/straight.vsh          (FORMAT_VSH §5), declaration 0, the node block
//   vs_lightsource = Shaders/lightsource.vsh     (FORMAT_VSH §5), declaration 0, the node block
//   vs_toon      = the inline program 0x4ca778   (FORMAT_VSH §6), FVF 0x152, the node block
//   vs_outline   = the inline program 0x4ca8c0   (FORMAT_VSH §6), FVF 0x152, the node block
//   ps_stage0    = the texture stages the game always sets for stage 0: rgb = 2 * tex * diffuse, a = tex.a * diffuse.a
//   ps_cartoon   = stage 0 as above, then stage 1: rgb = 2 * ramp(uv1) * current (FORMAT_VSH §4, mode 5; 0x4274b0)
//   ps_toon      = the same with stage 1 MODULATE: rgb = ramp(uv1) * current (0x426bc0)
// Defines: ALPHATEST (D3DRS_ALPHATESTENABLE with ALPHAFUNC GREATEREQUAL, ALPHAREF 0x80: the only test the game uses),
// NOTEX (stage 0 has no texture bound: D3D9 then reads the TEXTURE argument as white, see RENDER_STATES.md).
//
// Constant layout: the skinned block is the original's c0..c64 register by register, so the D3D9 fallback uploads it
// as it is and D3D11/Vulkan read the same bytes from one constant buffer. SM 4+ (D3D11, SPIR-V) gets cbuffers; SM 2/3
// (the D3D9 fallback) gets the same variables at fixed c registers.
//
// SPIR-V (DXC -spirv, __spirv__ defined; render_vk.c): the resources get Vulkan sets and bindings instead of registers.
// Set 0 = the three blocks (bindings 0, 1, 2: dynamic uniform buffers in a per-frame ring) and the two samplers
// (bindings 3, 4: immutable), set 1 = stage 0's texture, set 2 = stage 1's (one descriptor set per texture, made with
// it). Vertex inputs and the VS -> PS interface take their locations in declaration order. D3D clip space is kept: the
// Vulkan backend flips its viewports (negative height), so the programs are the same as D3D11's.

// SHADER_MODEL is the profile's major version, defined by tools/hlslc.c
#ifdef __spirv__
#define VKB(b, s) [[vk::binding(b, s)]]
#else
#define VKB(b, s)
#endif
#if SHADER_MODEL >= 4
#define SM4 1
#define CB_BEGIN(name, slot, vkbinding) VKB(vkbinding, 0) cbuffer name : register(slot) {
#define CB_END };
#define C(n) : packoffset(c##n)
#define CF(n, d3d9) : packoffset(c##n)
#else
#define CB_BEGIN(name, slot, vkbinding)
#define CB_END
#define C(n) : register(c##n)
#define CF(n, d3d9) : register(c##d3d9)
#endif

// ---- skinned block: c0..c64, exactly as 0x426650 uploads it (FORMAT_VSH §4) ----
CB_BEGIN(Skin, b0, 0)
    float4 VP[4]            C(0);    // view x projection, one row per register: pos = P.x*VP[0] + ... + VP[3]
    float4 CamPos           C(4);    // not read by either program
    float4 Ambient          C(5);    // 0.5 in every scene probed
    float4 ModulateColor    C(6);    // per instance; .w = the output alpha (fades)
    float4 AddColor         C(7);
    float4 LightPos[4]      C(8);    // .xyz; an absent light sits at 1e10
    float4 InvLightRadius   C(12);   // component k = 1 / range of light k
    float4 LightColor[4]    C(13);   // bytes / 128 (white = 1.99); for vs_cartoon LightColor[0].xy = ramp scale, offset
    float4 Bones[48]        C(17);   // 16 bones x 3 rows (3x4, row k . (pos, 1) = component k)
CB_END

// ---- fixed-function block: what SetTransform and the viewport give the original (D3D9: c80..c84) ----
CB_BEGIN(Fixed, b1, 1)
    float4 WVP[4]           CF(0, 80);   // world x view x projection, one row per register (row vectors, as D3D9)
    float4 ScreenToClip     CF(4, 84);   // xy = 2 / viewport size, zw = the D3D9 -> D3D10 half-pixel shift (0 for D3D9)
CB_END

// ---- node block: c0..c20 as 0x424810/0x4253c0 (straight, lightsource) and 0x426bc0/0x4274b0 (the inline toon pair)
// upload them (FORMAT_VSH §3, §5, §6). The D3D9 fallback uploads it at c0 as the original does; the skinned block
// above uses the same registers, which is fine because a program reads only one of the two. ----
CB_BEGIN(Node, b2, 2)
    float4 VPc[4]           C(0);    // view x projection, one COLUMN per register (for m4x4: oPos.k = dot(v, VPc[k]))
    float4 NodeExtra[4]     C(4);    // c4..c7: not read by any of the four programs
    float4 NodeCam          C(8);    // camera position, w = 1
    float4 NodeK9           C(9);    // 0 (straight/lightsource) or 0.5 (toon: the half-Lambert constant)
    float4 NodeK10          C(10);   // 0.5, or the outline colour (0.2 x4 in 0x426bc0)
    float4 NodeK11          C(11);   // 1, or the outline's (grow per unit of distance, max grow, 5, 0)
    float4 NodeC12          C(12);   // lightsource: ambient (bytes / 128, w = 1); toon: the light position
    float4 NodeLight[8]     C(13);   // lightsource: (position, 1 / range), colour per light k (c13 + 2k, c14 + 2k);
                                     // toon: NodeLight[0].xy = the ramp's scale, offset
CB_END

struct SkinIn {
    float3 pos    : POSITION;
    float3 nrm    : NORMAL;
    float4 weight : BLENDWEIGHT;
    float4 slots  : BLENDINDICES;    // a D3DCOLOR: .x = byte 2, .y = byte 1 (FORMAT_HSM §4); B8G8R8A8_UNORM in D3D11
    float4 color  : COLOR0;          // a D3DCOLOR, the same swizzle
    float2 uv     : TEXCOORD0;
};

struct FixedIn {
    float4 pos   : POSITION;         // xyz (0x142/0x152) or xyz + rhw (0x144)
    float4 color : COLOR0;
    float2 uv    : TEXCOORD0;
};

struct NodeIn {                     // declaration 0 / FVF 0x152 (stride 36)
    float3 pos   : POSITION;
    float3 nrm   : NORMAL;
    float4 color : COLOR0;
    float2 uv    : TEXCOORD0;
};

struct VOut {
    float4 pos   : SV_Position;
    float4 color : COLOR0;
    float2 uv0   : TEXCOORD0;
    float2 uv1   : TEXCOORD1;
};

float3 bone_point(int r, float3 p) { float4 q = float4(p, 1); return float3(dot(Bones[r], q), dot(Bones[r + 1], q), dot(Bones[r + 2], q)); }
float3 bone_vector(int r, float3 n) { return float3(dot(Bones[r].xyz, n), dot(Bones[r + 1].xyz, n), dot(Bones[r + 2].xyz, n)); }

// the two bone slots as register offsets: vs_1_1 rounds v2.x * 765.01 (= slot * 3) through a0
void skin(SkinIn v, out float3 P, out float3 N)
{
    int r0 = (int)(v.slots.x * 255.0 + 0.5) * 3;
    int r1 = (int)(v.slots.y * 255.0 + 0.5) * 3;
    P = v.weight.x * bone_point(r0, v.pos) + v.weight.y * bone_point(r1, v.pos);
    N = normalize(v.weight.x * bone_vector(r0, v.nrm) + v.weight.y * bone_vector(r1, v.nrm));
}

float4 project(float3 P) { return P.x * VP[0] + P.y * VP[1] + P.z * VP[2] + VP[3]; }

VOut vs_skin2(SkinIn v)
{
    VOut o;
    float3 P, N;
    skin(v, P, N);
    o.pos = project(P);
    float3 light = Ambient.rgb;
    [unroll] for (int k = 0; k < 4; k++) {
        float3 D = LightPos[k].xyz - P;
        float d = length(D);
        light += max(0, dot(N, D / d)) * max(0, 1 - d * InvLightRadius[k]) * LightColor[k].rgb;
    }
    o.color = saturate(float4(light * (v.color.rgb * ModulateColor.rgb + AddColor.rgb), ModulateColor.a));
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

VOut vs_cartoon(SkinIn v)
{
    VOut o;
    float3 P, N;
    skin(v, P, N);
    o.pos = project(P);
    o.color = saturate(float4(v.color.rgb * ModulateColor.rgb + AddColor.rgb, ModulateColor.a));
    float sum = 0;
    float3 centre = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        float a = max(0, 1 - InvLightRadius[k] * length(LightPos[k].xyz - P));
        sum += a;
        centre += a * LightPos[k].xyz;
    }
    // the original divides by sum with rcp, so sum = 0 (light 0 present, the player out of its range) gives inf;
    // here that case takes the lit band, as having no light does
    float t = 1;
    if (sum > 0)
        t = 0.5 * dot(N, normalize(centre / sum - P)) + 0.5;
    o.uv1 = t * LightColor[0].x + LightColor[0].y;
    o.uv0 = v.uv;
    return o;
}

VOut vs_xyz(FixedIn v)
{
    VOut o;
    float3 p = v.pos.xyz;
    o.pos = p.x * WVP[0] + p.y * WVP[1] + p.z * WVP[2] + WVP[3];
    o.color = v.color;
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

VOut vs_rhw(FixedIn v)
{
    VOut o;
    float w = 1 / v.pos.w;
    float2 ndc = (v.pos.xy + ScreenToClip.zw) * ScreenToClip.xy - 1;
    o.pos = float4(ndc.x * w, -ndc.y * w, v.pos.z * w, w);
    o.color = v.color;
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

// ---- the node programs: declaration 0 / FVF 0x152, positions in world space, the node block (b2) ----
float4 project_cols(float3 p) { float4 q = float4(p, 1); return float4(dot(q, VPc[0]), dot(q, VPc[1]), dot(q, VPc[2]), dot(q, VPc[3])); }

// Shaders/straight.vsh: m4x4, the colour and uv passed on (its ambient multiply is commented out in the file)
VOut vs_straight(NodeIn v)
{
    VOut o;
    o.pos = project_cols(v.pos);
    o.color = v.color;
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

// Shaders/lightsource.vsh (FORMAT_VSH §5): colour * ambient + sum over 4 lights of colour * light colour *
// max(0, N.L) * max(0, 1 - d / range). The normal is used as it comes (the file does not normalize it); the alpha is
// the vertex alpha * c12.w, the light colours' w being 0
VOut vs_lightsource(NodeIn v)
{
    VOut o;
    float4 c = v.color * NodeC12;
    [unroll] for (int k = 0; k < 4; k++) {
        float3 D = NodeLight[2 * k].xyz - v.pos;
        float d = length(D);
        float att = max(-NodeLight[2 * k].w * d, -1) + 1;      // max r5, -c11; add r5, c11 (c11 = 1)
        float lit = max(0, dot(D / d * att, v.nrm));
        c += v.color * NodeLight[2 * k + 1] * lit;
    }
    o.pos = project_cols(v.pos);
    o.color = saturate(c);
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

// the inline toon program (string 0x4ca778, FORMAT_VSH §6): t = c9 - c9 * N.normalize(P - c12), i.e. the half-Lambert
// towards the light at c12, into the ramp at t * c13.x + c13.y
VOut vs_toon(NodeIn v)
{
    VOut o;
    o.pos = project_cols(v.pos);
    o.color = v.color;
    o.uv0 = v.uv;
    float n_l = dot(normalize(v.pos - NodeC12.xyz), v.nrm);
    float t = NodeK9.x - n_l * NodeK9.x;
    o.uv1 = t * NodeLight[0].x + NodeLight[0].y;
    return o;
}

// the inline outline program (string 0x4ca8c0): the vertex pushed out along its normal by min(d * c11.x, c11.y), d
// its distance to the camera, coloured by c10. Drawn with the front faces culled: an inverted hull
VOut vs_outline(NodeIn v)
{
    VOut o;
    float d = length(v.pos - NodeCam.xyz);
    float3 P = v.pos + v.nrm * min(d * NodeK11.x, NodeK11.y);
    o.pos = project_cols(P);
    o.color = saturate(v.color * NodeK10);
    o.uv0 = v.uv;
    o.uv1 = 0;
    return o;
}

// ---- pixel side: D3D9's fixed-function texture stages as the game sets them ----
// the pixel input is VOut without the position on SM 2 (ps_2_0 cannot read it; D3D11 wants the VS output order)
struct PIn {
#ifdef SM4
    float4 pos   : SV_Position;
#endif
    float4 color : COLOR0;
    float2 uv0   : TEXCOORD0;
    float2 uv1   : TEXCOORD1;
};

#ifdef SM4
VKB(0, 1) Texture2D Tex0 : register(t0);
VKB(0, 2) Texture2D Tex1 : register(t1);
VKB(3, 0) SamplerState Samp0 : register(s0);
VKB(4, 0) SamplerState Samp1 : register(s1);
#define SAMPLE0(uv) Tex0.Sample(Samp0, uv)
#define SAMPLE1(uv) Tex1.Sample(Samp1, uv)
#else
sampler2D Samp0 : register(s0);
sampler2D Samp1 : register(s1);
#define SAMPLE0(uv) tex2D(Samp0, uv)
#define SAMPLE1(uv) tex2D(Samp1, uv)
#endif

float4 stage0(PIn i)
{
#ifdef NOTEX
    float4 t = 1;
#else
    float4 t = SAMPLE0(i.uv0);
#endif
    float4 c;
    c.rgb = saturate(2 * t.rgb * i.color.rgb);      // MODULATE2X(TEXTURE, CURRENT = DIFFUSE)
    c.a = t.a * i.color.a;                          // MODULATE(TEXTURE, DIFFUSE)
#ifdef ALPHATEST
    clip(c.a - 127.5 / 255);                        // GREATEREQUAL 0x80 on the 8-bit alpha
#endif
    return c;
}

float4 ps_stage0(PIn i) : SV_Target { return stage0(i); }

float4 ps_cartoon(PIn i) : SV_Target
{
    float4 c = stage0(i);
    c.rgb = saturate(2 * SAMPLE1(i.uv1).rgb * c.rgb);   // stage 1: MODULATE2X(TEXTURE = ramp, CURRENT); alpha DISABLE
    return c;
}

// the inline toon of 0x426bc0: stage 1 is MODULATE, not MODULATE2X (0x4274b0's toon uses ps_cartoon)
float4 ps_toon(PIn i) : SV_Target
{
    float4 c = stage0(i);
    c.rgb = SAMPLE1(i.uv1).rgb * c.rgb;
    return c;
}

// ---- present: the main off-screen target scaled onto the window (rhi_present; the original StretchRects it,
// 0x41a440). One triangle that covers the viewport, made from SV_VertexID: no vertex buffer. SM 4 only. ----
#ifdef SM4
struct BlitOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

BlitOut vs_blit(uint id : SV_VertexID)
{
    BlitOut o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = t;
    return o;
}

float4 ps_blit(BlitOut i) : SV_Target { return float4(Tex0.Sample(Samp0, i.uv).rgb, 1); }
#endif
