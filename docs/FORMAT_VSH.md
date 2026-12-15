# Vertex shaders `Shaders\*.vsh` and their constant registers

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). The shaders are plain-text D3D9 `vs.1.1` assembly, assembled
at start-up with D3DX. Woody (D3D7) had none. This file covers which programs the PC build uses, the vertex
declarations, every `SetVertexShaderConstantF` site and what each register holds, what each program computes (for the
Phase 5 HLSL rewrite), and the fixed-function texture stages around them. Static reading plus a live probe,
`tools/vsconst.py` (§8), in Garden, Level_01, Level_04, MG_01, MG_03, MG_05 and the menu (2026-12-03). Addresses are VAs in
`Strawberry.exe`.

## 1. Files and what the exe loads

The disc's NSIS payload has 14 `.vsh` files. Nine are PC files and five are Xbox files (`*XBOX*`); the installer copies
only the nine PC files. `CCactusPCShaders` (`[0x50af08]`, `Init` `0x427b00`) loads **four of them**, and `0x427220`
assembles **two more programs from strings in the exe**:

| Program | Source | Handle | Used by | Seen drawing |
|---|---|---|---|---|
| `straight` | `Shaders/straight.vsh` (table id 0) | `0x4caa28+0x10` | `0x424810`, `0x4253c0` | no |
| `lightsource` | `shaders/lightsource.vsh` (id 1) | `0x4caa40+0x10` | `0x424810`, `0x4253c0` → `0x4250d0` | no |
| `2bones_skin` | `shaders/2bones_skin.vsh` (id 2; id 3 loads the same file again) | `0x4caa58+0x10` | `0x426650`, instance mode 7 | **yes** |
| `SkinnedCartoon` | `shaders/SkinnedCartoon.vsh` (id 4) | `0x4caa88+0x10` | `0x426650`, instance mode 5 | **yes** |
| inline toon | string `0x4ca778` | `[0x50aefc]` | `0x426bc0`, `0x4274b0` | no |
| inline outline | string `0x4ca8c0` | `[0x50aef8]` | `0x426bc0`, `0x4274b0` | no |

"Seen drawing" means that the probe saw a draw with the program in the seven scenes above. Paths marked "no" did run their
setup every frame in some scenes, but no render node of their type passed the masks, so they drew nothing (§5, §6).

Never loaded: `Skinned.vsh` (the Cg original of `2bones_skin`: 26 bones from `c4`, lights at `c82..c93`, and it
declares a TANGENT; it matches declaration 2, which no table record uses), `2bones_skin_vs1_1.vsh` (byte-identical to
`2bones_skin.vsh`), `billboard.vsh`, `modifuv.vsh` (both `xvs.1.1` Xbox syntax: `c-38`, `rcc`, `#pragma screenspace`)
and `deform.vsh` (Cg, a DX8 effect sample). The installer still copies them (docs/INSTALL.md).

The shader table at `0x4caa28` has 5 records of 0x18 bytes:

| Offset | Meaning |
|---|---|
| `+0x00` | vertex shader file name, or 0 |
| `+0x04` | pixel shader file name: 0 in every record, so `InitPixelShaders` (`0x427ce0`) makes nothing |
| `+0x08` | id |
| `+0x0c` | vertex declaration index (§2) |
| `+0x10` | `IDirect3DVertexShader9*`, filled by `InitVertexShaders` (`0x427c20`, `D3DXAssembleShaderFromFileA`) |
| `+0x14` | `IDirect3DPixelShader9*` (always 0) |

`0x427b40(id)` returns the `+0x10` handle, `0x427b60(i)` the declaration, and `CCactusPCShaders::SetShader(id)`
(`0x427da0`) binds the declaration, the VS and the PS (when not 0). An assembly error is logged
(`"CCactusPCShaders::InitVertexShaders() error in shader %s"`) and stops the loop, leaving the remaining handles at 0.

## 2. Vertex declarations

`InitVertexDeclarations` (`0x427b70`) cuts the `D3DVERTEXELEMENT9` array at `0x4caaa0..0x4cab38` at each `D3DDECL_END`
(at most 100):

| Decl | Elements | Used by |
|---|---|---|
| 0 | stream 0: `FLOAT3 POSITION` +0, `FLOAT3 NORMAL` +12, `D3DCOLOR COLOR` +24, `FLOAT2 TEXCOORD0` +28 (stride 36) | `straight`, `lightsource` |
| 1 | one stream each: 0 `FLOAT3 POSITION`, 1 `FLOAT3 NORMAL`, 2 `FLOAT4 BLENDWEIGHT`, 3 `D3DCOLOR BLENDINDICES`, 4 `D3DCOLOR COLOR`, 5 `FLOAT2 TEXCOORD0` | `2bones_skin`, `SkinnedCartoon` |
| 2 | as 1 plus a `FLOAT3 TANGENT` stream (7 streams) | nothing (`Skinned.vsh`) |

Declaration 1 is the `.hsm` layout ([FORMAT_HSM.md](FORMAT_HSM.md) §4). `0x426650` binds streams 0..5 to the `.hsm`
buffers in the order position, normal, weights (type 0x20), bone slots (0x21), colour, uv. Because the bone slots are a
`D3DCOLOR`, the shader sees them swizzled: `v2.x` is byte 2 and `v2.y` is byte 1. That is why FORMAT_HSM gives bone
*k* as byte `(2,1,0,3)[k]`. Only `.x`/`.y` of the weights and slots are read, so a vertex can have two bones.

`0x427220` builds its own declaration `[0x50af04]`, the same layout as declaration 0, and a 1 MB vertex buffer
`[0x50af00]` (`D3DUSAGE_DYNAMIC`, FVF `0x152`, `D3DPOOL_DEFAULT`) that the inline programs draw from.

## 3. The shared register block `c0..c11`

Every path uploads 12 registers at `c0`, built from the view object `[0x4efea8]` (made by `0x424000`; the light code
uses the same object, [FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §3.2). The block is not the same for every path:

| Reg | `0x424810` / `0x4253c0` (straight, lightsource) | `0x426bc0` / `0x4274b0` (inline pair) | `0x426650` (skinned, §4) |
|---|---|---|---|
| `c0..c3` | VP, one **column** per register (for `m4x4`) | same | VP, one **row** per register (for `mul/mad`) |
| `c4..c7` | a second 4×4 (§3.1) | same | `c4` camera, `c5..c7` see §4 |
| `c8` | camera position, w = 1 | same | light 0 |
| `c9` | 0 | 0.5 | light 1 |
| `c10` | 0.5 | outline colour: 0.2 ×4 (`0x426bc0`), (0.3, 0.3, 0.6, 1) (`0x4274b0`) | light 2 |
| `c11` | 1 | outline: (0.0025, max, 5, 0); max = 0.5 (`0x426bc0`), 1.5 (`0x4274b0`) | light 3 |

VP = `[0x4efea8]+0x44` (view) × `[0x4efea8]+0xc4` (projection), both stored for row vectors (D3DX style). The camera
position is `[0x4efea8]+0x38..+0x40`. The comments in `straight.vsh`/`lightsource.vsh` (`c4` = world→view, `c8`
camera, `c9`..`c11` = 0, 0.5, 1) describe the first column. The skinned files carry Cg's own register list, and it is
the third column. Positions are world space: no path uploads a world matrix (instances are baked or skinned on
the CPU side).

### 3.1 `c4..c7` in the first two columns

Live, `c4` = −`c0`, `c5` = `c1`, `c6` = `c3` and `c7` = (0, 0, 0, 1). None of the programs that load reads `c4..c7`,
so this was not traced further.

## 4. The skinned path `0x426650` (the one that draws)

It is called for render nodes of type 7 (`0x426b70`, and from the list walkers at `0x4239e1`, `0x425d28`, …). The
instance's render block is at `node+0x3c` (`R` below). `R+4` is the **mode**, and the mode picks the shader:

- mode 7: `SetShader(2)` → `2bones_skin`, with the texture stages as `0x423780` left them for the material;
- mode 5: stage 0 `MODULATE2X(TEXTURE, CURRENT)`, stage 1 `MODULATE2X(TEXTURE, CURRENT)` with the ramp texture
  `[0x50c580]` (§7), then `SetShader(4)` → `SkinnedCartoon`;
- any other mode: no `SetShader`, so the previous program stays bound.

The function returns early unless the node is type 7, its `+0x14` has bit `[Renderer+0x410]` set and `Renderer+0x29`
(vertex shaders) is set. At the end it restores stage 1 (texture 0, `DISABLE`), stage 0 `MODULATE2X`, no vertex
shader and FVF `0x142`.

`SetRenderState(CULLMODE, [0x4ca768 + 4 × node+4])` (table `{1 NONE, 2 CW, 3 CCW}`, indexed by the node's `+4`, not the mode). Then `c0..c16` go up in one call:

| Reg | Cg name (`SkinnedCartoon.vsh`) | Value |
|---|---|---|
| `c0..c3` | `ProjectionViewMatrix` | VP rows (§3) |
| `c4` | `CamPos` | camera position, w = 1 (not read by either program) |
| `c5` | `Ambient` | live 0.5, 0.5, 0.5, 1 in every scene |
| `c6` | `ModulateVertexColor` | per instance; live rgb 0.5..1, **w = output alpha** 0.05..1 (fades) |
| `c7` | `AddVertexColor` | live 0 |
| `c8..c11` | `PosLight[0..3]` | light `R+0x20+4k` (`0x41fdc0(id)`, .lit light): position `+0xc..+0x14`, w = 1. An id of −1 gives 1e10 |
| `c12` | `InvLightRadius` | component *k* = 1.0 (`0x4bb250`) / range (`+0x34`) of light *k*; 1e10 when absent |
| `c13..c16` | `ColorLight[0..3]` | light `+0x40, +0x3c, +0x38` × 1/128 (`0x4bbfc8`), w = 0; 0 when absent |
| `c13.xy` | (mode 5 only, overwrites the above) | ramp scale/offset: (1, 0) if light 0 exists, else (0, 1) |
| `c17..` | `BoneMatrices[16]` | per pack, `3 × palette size` registers (§4.1) |

Light colours are bytes over 128, so white (255) is 1.99. That is the same 2× overbright as the texture stages'
`MODULATE2X`. In practice only light 0 exists: the key light that follows the camera, with range = distance to the
player + 800 ([FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §3.2). Live, its `c12.x` was about 1/3750. Many `2bones_skin`
instances get no light at all (all of Level_01's), and ambient × vertex colour is all that lights them.

### 4.1 Bone palettes and draws

For each `.hsm` pack ([FORMAT_HSM.md](FORMAT_HSM.md) §5) the loop copies `3 × palette[pack]` registers (palette size
at mesh `+0x98`) from a running pointer into the instance's matrix array (`R+0x54`). The matrices are already laid
out per pack, 3×4 rows each (`dp4` with the position). It uploads them at `c17` and draws
`DrawIndexedPrimitive(TRIANGLELIST, 0, 0, nvert, 3 × first_tri, ntri)`. Live counts were 3..48 registers (1..16
bones). 16 bones × 3 = 48 registers, so the highest register used is `c64`, and `SkinnedCartoon`'s constants
`c65`/`c66` sit right after it. `2bones_skin` puts its constant at `c95`.

### 4.2 What `2bones_skin` computes

```
i0, i1 = round(v2.x * 765.01), round(v2.y * 765.01)        // slot*3: D3DCOLOR bytes 2 and 1 (vs_1_1 a0 rounds)
P      = w.x * B[i0]·pos + w.y * B[i1]·pos                  // B[i] = c[17+i .. 19+i], pos.w = 1
oPos   = P.x*c0 + P.y*c1 + P.z*c2 + c3
N      = normalize(w.x * B[i0]₃ₓ₃·n + w.y * B[i1]₃ₓ₃·n)
for k in 0..3:  D = c[8+k].xyz − P,  d = |D|
                lit_k = max(0, N·D/d) * max(0, 1 − d * c12[k])
light  = c5.rgb + Σ lit_k * c[13+k].rgb
oD0    = (light * (v5.rgb * c6.rgb + c7.rgb), c6.a)         // vs_1_1 clamps oD0 to 0..1
oT0    = v7.xy
```

The vertex colour's alpha is not used: alpha comes from `c6.w`. The register comments in the file are those of
`Skinned.vsh` with the registers moved (`c82..c93` → `c5..c16`, bones `c4` → `c17`).

### 4.3 What `SkinnedCartoon` computes

```
i0, i1 = floor(v2.xy * 255.01) * 3                          // expp/frac: same slots, floor instead of round
P, oPos as in 4.2 (position only)
oD0    = (v5.rgb * c6.rgb + c7.rgb, c6.a)                   // no lighting in the colour
a_k    = max(0, 1 − c12[k] * |c[8+k].xyz − P|)
Lc     = Σ a_k * c[8+k].xyz / Σ a_k                         // attenuation-weighted light centre
L      = normalize(Lc − P),   N as in 4.2
t      = 0.5 * N·L + 0.5                                    // half-Lambert, 0..1
oT1.xy = t * c13.x + c13.y                                  // into the ramp texture
oT0    = v7.xy
```

With the stages of mode 5 the pixel is `sat(2 · sat(2 · tex · oD0) · ramp(t))`: ramp is 0.8 for t < 0.5 and 1.0
above (§7), so the shading is a two-band cel step on the side away from the key light. With no light 0, `c13` = (0, 1)
gives t = 1, the lit band. With light 0 present but every `a_k` = 0 (the player more than range away),
`Σ a_k` = 0 and `rcp` returns +inf; a rewrite should guard that case. The Cg comment lists `TEXCOORD1` but
no `dcl` for it: it is an output only.

### 4.4 Which instances are mode 5, and their constants (Phase 5, 2026-12-04)

The render block is filled each frame by `0x442790`. Its caller `0x443320` picks the mode: **5 when the instance's
`+0x128` has bit `0x20`**, else 7. This applies to meshes whose `[+0x14c]+0x6c` object has `+8` set (the skinned
ones). The others go through the shader-less paths `0x445a40` (with `0x20`) or `0x444870` + `0x446420`. Without
vertex shaders (`Renderer+0x29` clear), `0x443320` first clears bits `0x60`.

`+0x128` is 0 after the `.ins` load (`0x41e004`). `SetTypeInstance` copies it into the class object (`0x4342e0`), so
bits set earlier stay. Who sets the bits:

| Bits | Where |
|---|---|
| `0x61` | App message 1191 [obj] (`0x44abc7`, also `+0x13c` = 1, `+0x140` = 0, `+0x144` = 1: one shadow, RENDER_STATES.md §4.1); the player (type 1) at creation (`0x4506d0`); a friend the player takes with 332 (`0x45449f`); the object type 120 takes (`0x46b2b6`) |
| `0x60` | App message 1192 [obj] (`0x44ac12`); types 100/101 (`0x462230`) and 111 (`0x45e3d0`) on themselves; what types 100..102 carry (302 sub-id 44, `0x462802`); what type 320 lists (415/416, `0x45cfc0`) |
| `0x20` | a card of type 110 (372, `0x45c82b`) |
| any of 1, 2, `0x20`, `0x40` | instance message 60 [inst, bits] (`0x43b634`); no script sends it |

The scripts send 1191 to the characters of their cutscenes (Level_01, Level_06, Level_07, Level_08, the Dreamboat on
Level_02) and 1192 to Lemon on Level_03. A live break on every `+0x128` writer showed where the type-200
friends get their `0x20` on Level_02: message 372 of the type-110 card holder.

The other fields of the block (`0x442790`):

- `c5` = `+0x134` bytes (`0x00RRGGBB`) / 128. The default is `0xFF404040` (0.5) with vertex shaders and `0xFFFFFFFF`
  without (`0x4cb388`, set at `0x40374a`, applied by `0x434860`). Instance message 65 [inst, r, g, b] (`0x43b6b3`)
  sets it; Garden, Level_01, Level_02 and Level_08 send it.
- `c6.rgb` = 1 for mode 7. For mode 5 it is the renderer's ambient colour (`Renderer+0x41c..+0x424`, set by `0x423660`
  from `0x402580`; white in every scene) × 0.5. `c6.w` = the alpha (1 − `+0x78`)(1 − `+0x7c`), 1 for fully visible
  objects ([FADE.md](FADE.md)). Only an additive pack (render mode 5, `0x442e73`) also gets `c6.rgb` × the alpha; the
  test is on the pack's render mode, not on shader mode 5. Level_03's faded stars (mode 7) have `c6` = (1, 1, 1, 0.5).
  The fog modes of `[0x50d3b8]` scale `c6` (mode 1) or set `c7` (mode 2).
- Lights for mode 7 come from the renderer's list (`+0x407b8` count, ids from `+0x407bc`). It was empty in every scene
  probed: no `2bones_skin` draw had a light.
- Lights for mode 5 come from the object's light record `+0x130`. The base tick `0x434950` (vtable slot 3 of every
  class) fills it once a frame, for objects whose `+0x128` has `0x41`. It takes a 0x2c-byte record from the light
  system's ring of 16 (`0x41f850`) and asks `0x41fc20(record, +0xc position, +0xbc radius, 4, 3)` (see
  FORMAT_COL_VIS_LIT.md §3.2). The draw uses the second list (`+0x28` count, ids at `+0x14`). Objects with only `0x20`
  keep a `+0x130` of 0 (from `0x4346a0`) and get no light: `c8..c11` = 1e10, `c13.xy` = (0, 1).

**Checked.** `tools/shotcmp.py` now also records each listed object's `+0x128`, `+0x134` and light record ("look"
lines of the `.insts`). `tools/skincmp.py --view` compares each object's `c5`, `c6`, `c8`, `c12` and `c13` from
`--view --skin-dump` with the original's draw of the same object. On all 15 levels, every object drawn at the same
place (42 in all) has the original's mode, light and constants. That includes the Level_01 cutscene: Ginger and
Charlotte in mode 5 with light 0, the same position and the same range. The player and the classes' objects are
drawn elsewhere by the original (their classes move them), so only their light position can be compared. It is equal
(Level_07, MG_03).

## 5. `straight` / `lightsource` (`0x424810`, `0x4253c0`, lights `0x4250d0`)

`0x424810` (called from `0x424201`, `0x4242ce`) binds a table shader by id with `0x427b40`, binds its declaration,
uploads `c0..c11` (§3), then walks a node list and calls `0x4250d0` for every node of type 4 whose masks match
(`node+0x14 & arg`, `node+8 & arg`). `0x4253c0` does the same for another list (5 callers, `0x425d39`, …). The other
branch of `0x424810` (`0x424c06`) draws its type-4 nodes with `0x424d30` and **no shader** (FVF `0x152`).

`0x4250d0` uploads `c12..c20` (9 registers) and draws with `DrawPrimitiveUP`:

| Reg | Value |
|---|---|
| `c12` | ambient: the packed colour at `0x423fc0()+0x134`, each byte × 1/128, w = 1 |
| `c13 + 2k` | light *k* of the node's list (`node+0x3c`: count, ids): position, w = 1.0 / range |
| `c14 + 2k` | its colour `+0x40, +0x3c, +0x38` × 1/128, w = 0 |
| | unused lights: position 1e6, colour 0 (from the defaults written first) |

`lightsource.vsh` computes `oD0 = v2·c12 + Σ v2 · c[14+2k] · max(0, N·L_k) · max(0, 1 − d_k · c[13+2k].w)` (L to
the light, normalized), `oPos = m4x4(v0, c0)`, `oT0 = v3`. `straight.vsh` is `oPos = m4x4(v0, c0)`, `oD0 = v2`,
`oT0 = v3` (its ambient multiply is commented out).

**Live, `0x424810` ran in every scene with `lightsource` bound, but `0x4250d0` (site `0x425371`) was never reached,
and `0x4253c0` never ran at all.** No node of type 4 passed the masks, so neither file program drew anything in the
seven scenes. Whatever they drew outside `0x426650` went through fixed function (ANALYSE.md §6.2).

## 6. The inline pair (`0x426bc0`, `0x4274b0`)

Both functions handle render nodes of type 5. When `Renderer+0x29` (vertex shaders available, FORMAT_HSM.md §1) is
clear, they draw them fixed function from the node's own vertices (`DrawPrimitiveUP`, FVF `0x152`, stride 36). With
shaders, `0x427220` first creates the two programs and the buffer once. Then, per node, they:

1. upload `c0..c11` (§3), then `c12..c13`: `c12.xyz` = a position kept in the node (`node+0x3c` → `+4..+0xc`), `c13` =
   (1, 0) when that block's count is non-zero, else (0, 1);
2. copy the vertices into `[0x50af00]` and draw with the **toon** program. Stage 0 is `MODULATE2X(TEXTURE, CURRENT)`.
   Stage 1 is the ramp `[0x50c580]`, with `MODULATE` in `0x426bc0` (draw `0x42713f`) and `MODULATE2X` in `0x4274b0`
   (draw `0x427a75`);
3. **`0x426bc0` only**: draw again with the **outline** program (`0x42718f`), texture stage 1 off and `CULLMODE CCW`
   (front faces culled, so only the back faces of the enlarged mesh show: an inverted hull), then `CULLMODE CW`.
   `0x4274b0` binds only `[0x50aefc]`, the toon, and draws once: it uploads an outline colour and width (`c10`, `c11`)
   that nothing reads. *Corrected 2026-12-06 from the disassembly: this file said both functions drew the outline.*
   Both then restore FVF `0x142` and fixed function.

```
toon:     oPos = m4x4(v0, c0);  oD0 = v2;  oT0 = v3
          t = 0.5 − 0.5 · N·normalize(v0 − c12)   (= 0.5 + 0.5 · N·L, L towards c12)
          oT1.xy = t · c13.x + c13.y
outline:  d = |v0 − c8|  (distance to the camera)
          P = v0 + N · min(d · c11.x, c11.y)
          oPos = m4x4(P, c0);  oD0 = v2 · c10;  oT0.xyz = v3
```

The outline therefore grows with distance, 0.0025 units per unit, up to 0.5 (`0x426bc0`; `0x4274b0` uploads 1.5 but
draws no outline). That keeps its screen width about constant. Its colour is the vertex colour × `c10` (dark grey, or a dark blue),
still × the texture through stage 0. `c11.z` = 5 is not read.

**Live, the setup of `0x4274b0` (site `0x427897`) ran in every scene, but its per-node upload (`0x4279b4`) never did,
and `0x426bc0` never ran.** No type-5 node passed the masks in these scenes, so the characters get their cel look
from `SkinnedCartoon` and the ramp alone, **with no outline**. No object is ever type 5 (§6.1).

### 6.1 Why no type-5 node exists (step 161, 2026-12-15)

Only `0x445a40` makes type-5 nodes (`0x445fc7`, stride 0x24, FVF `0x152`); the other stores of 5 at a pointer's
offset 0 (`0x42b7cf`, `0x42cbbf`, `0x471aa0`) are states of other state machines. `0x443320` calls it for an instance
with bit `0x20` whose mesh object `[+0x14c]+0x6c` has `+8` clear:

| `+8` | `+0x128 & 0x20` | path |
|---|---|---|
| 1 | set | `0x442790`(…, 5, …): type-7 nodes, `SkinnedCartoon` |
| 1 | clear | `0x442790`(…, 7, …): type-7 nodes, `2bones_skin` |
| 0 | set | `0x445a40`: type-5 nodes, the inline toon and, in `0x425c00`'s lists, the outline |
| 0 | clear | `0x444870` + `0x446420`: fixed function |

The `.ins` loader makes that object at `0x41d883` or `0x41daa1`. With the renderer's `+0x494` set (its ctor
`0x419f65`), vertex shaders (`Renderer+0x29`) and the level's `.hsm` present (`0x447260` only opens it), it takes
`0x41daa1`: the ctor `0x41eab0` → `0x41f690(1)` sets `+8` = 1 (`0x41f69f`) and nothing clears it. Without vertex
shaders `0x419f90` clears `+0x494` and `0x41d8bd` sets `+8` = 0, but then `0x443320` clears bits `0x60` of `+0x128`
at every draw (`0x443378`) before it chooses, so `0x444870` runs, not `0x445a40`. Every install has the `.hsm` of all
16 levels, and every model is in it (FORMAT_HSM.md §6). So neither case makes a type-5 node: the outline
(`0x426bc0`'s second draw) and the inline toon are dead code, as are the non-skinned paths wherever vertex
shaders exist. This agrees with the logs: no draw of the outline or toon programs in 24.6 M logged draws
(RENDER_STATES.md §4.3). The port keeps `vs_toon` / `vs_outline` and their pipeline entries but draws nothing
with them.

## 7. The ramp texture `[0x50c580]`

Made by `0x432ce0` after the level's materials (`0x43224f`). `CreateTexture(256, 256, 1, 0, A8R8G8B8, MANAGED)`; the
size argument 0x40 that the caller passes is not used. `[0x50c580]` is the texture *object*: the
`IDirect3DTexture9*` is its `+0x18`, which is what `0x42691c` binds. Every row is the same: texels 0..127 = `0xFFCCCCCC` (0.8 ×
255) and 128..255 = `0xFFFFFFFF`. With linear filtering and `WRAP` addressing (ANALYSE.md §6.2), u near 0, 0.5 and 1
blends the two bands. At u = 1 (the "no light" case) that gives about 0.9.

## 8. Tool: `tools/vsconst.py`

```
python tools/vsconst.py [GAME_DIR] [--level NAME] [--seconds N] [--out FILE] [--examples K]
```

Runs the original under `tools/dbglib.py`, through `tools/vmtrace.py` (its `--level` warp and menu confirmation; it
now takes a `setup(dbg, args)` hook). It puts a breakpoint on the 9 `SetVertexShaderConstantF` sites and on the
`SetVertexShader` sites that pass a handle. For each level code file loaded and each (site, program), it reports the
call count, the start register and counts, the min..max of every component, and the first upload in full. The program is the last
one bound before the call, except at `0x426bc0`/`0x4274b0`, which upload before they bind (labelled
`inline_toon+outline`). A run of 45 s per level showed every value in §3..§6.

## 9. For Phase 5, and open points

What the D3D11/Vulkan renderer has to reproduce, from this file:

- two skinned programs (§4.2, §4.3) with declaration 1, 16-bone palettes as 3×4 rows, two weights, D3DCOLOR slot
  bytes 2/1, and the per-instance `c6` colour/alpha;
- the ramp: two bands 0.8/1.0, sampled at `t · c13.x + c13.y`, with the stage-0/stage-1 `MODULATE2X` chain;
- `straight`, `lightsource` and the inline toon/outline only where a type-4/type-5 node turns out to exist: none drew in
  the seven scenes probed. They are short, so porting them costs little, but they are not on the critical path.

Open:

1. *Answered (§4.4):* mode 5 is bit `0x20` of the instance's `+0x128`, set by messages 1191/1192/60 and by the
   classes that take an object over. The characters are mode 5; the props are mode 7.
2. Whether any level, cutscene or mini-game has type-4 (lit) render nodes. The other nine levels and the cutscenes
   were not probed. *Type 5 answered (§6.1): never, so the outline is never drawn.*
3. *Answered (§4.4):* `c5` is the instance colour `+0x134` (0x404040 by default, message 65); `c6` is 1 or the
   renderer's ambient × 0.5, with the alpha in `c6.w` ([FADE.md](FADE.md)).
4. The contents of the bone matrices (FORMAT_ANI.md §7 item 3): the upload side is §4.1, and the pose maths is not
   traced.

## 10. The HLSL rewrite and its check (Phase 5, 2026-12-06)

All six programs are in `src/shaders/game.hlsl`, compiled for SM 4.0 (D3D11) and SM 2.0 (the D3D9 fallback):
`vs_skin2`, `vs_cartoon` (§4) and, for the node paths, `vs_straight`, `vs_lightsource` (§5), `vs_toon`, `vs_outline`
(§6). The node programs read their own constant block, slot 2 of `rhi_set_constants`: `c0..c20` as `0x424810`,
`0x4250d0` and `0x426bc0` upload them, VP as columns. The pixel side adds `ps_toon` (stage 1 `MODULATE`, for
`0x426bc0`); `0x4274b0`'s toon uses `ps_cartoon` (`MODULATE2X`). Their pipelines are the five `NODE_*` entries of
`rhi_pipelines.h` (RENDER_STATES.md §4.3).

**`tools/shadercmp.py`** checks every program against the original's assembly, which is the only reference while no
node draws: it runs the `.vsh` files and the exe's two strings in a vs.1.1 interpreter (the instructions these six
use, `a0` relative addressing, D3D9's legacy rule that 0 × anything is 0), and runs the compiled HLSL on the D3D11
WARP device through `build/vsout.exe` (`build.bat vsout`, stream output). Same vertices, same constants as the
original lays them out (Garden's VP, 4/1/3 lights, absent lights as the exe fills them, random bone palettes). The
interpreter tracks each value's magnitude (the sum of the absolute values of its terms), and differences are
measured in float32 ulps of that magnitude, so `oPos`'s cancellation against VP's translation (~3300) does not count.

```
python tools/shadercmp.py [GAME_DIR] [--programs ...] [--n N] [--seed S] [--tol ULPS] [-v]
```

Result: 6 programs × 3 constant sets × 2000 vertices, every output the original writes (`oPos`, `oD0` clamped,
`oT0`, `oT1`) within 1.2 ulps (tolerance 64). That includes `SkinnedCartoon` with no light (the original's
`rcp(0)` then 0 × inf = 0 gives `t` · 0 + 1, the lit band, as the HLSL's guard does). Swapping the toon source for the
outline's makes it fail (exit 1).
