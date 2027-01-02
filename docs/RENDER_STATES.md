# What the original draws with: render states and the closed pipeline list

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This file records the D3D9 state that `Strawberry.exe` has
set at each of its draws, measured live on every level, and how that state reduces to the **32 pipelines** (plus 5
for paths that never drew, §4.3, and 3 for fading cut-outs, §8 item 4) of the
Phase 5 render interface (`src/render/rhi.h`, `src/render/rhi_pipelines.h`). It is the dynamic side of
[ANALYSE.md](ANALYSE.md) §6.2, which lists the states the code sets with constants. The shader side is in
[FORMAT_VSH.md](FORMAT_VSH.md). Addresses are VAs in `Strawberry.exe`. Measured 2026-12-03.

## 1. Method

**Logger** (`src/shim/renderlog.c`, part of the d3d9 shim `build.bat shim`). It is off by default. The environment
variable `STRAWBERRYRE_RENDERLOG=<file>` or `[Original] RenderLog=1` in `StrawberryRE.ini` turns it on. It hooks the
device's four draw calls and `Present` through the vtable, as the rest of the shim does. At each draw it reads the
current state back with the `Get*` methods: the device is created with flags `0x44`, so it is not a pure device. Reading
the state back stays correct even after a D3DX state block restores state behind the game's back, which a shadow of
the `Set*` calls would miss. A record is one distinct combination of:

- 59 render states, the texture-stage states of stages 0–2 and the sampler states of samplers 0–1;
- the draw call, primitive type, FVF and vertex declaration (identified by a hash of its elements), and the vertex
  and pixel shaders. Shaders are named through the exe's own tables: the shader table at `0x4caa28` and the inline
  pair at `0x50aef8`/`0x50aefc`;
- the texture of stages 0–1: its format, size if it is a render target, and whether it is the toon ramp
  (`[[0x50c580]+0x18]`, §5);
- the render target (the backbuffer or not, with its size and format) and whether a depth buffer is bound.

Each record keeps a draw count, a primitive count, the first and last frame it was seen in and up to 8 call sites
(return addresses). The table is rewritten every 120 frames, because `tools/dbglib.py` kills the process and there is
no clean exit.

**Driver and report** (`tools/rstates.py`):

```
python tools/rstates.py run [GAME_DIR] [--levels all|menu|Garden,Level_01,...] [--seconds 45] [--logdir out/rstates]
python tools/rstates.py report [LOG...] [--out FILE] [--check src/render/rhi_pipelines.h]
```

`run` starts the game once per level through `tools/vmtrace.py` (its `--level` warp), with the logger writing to
`<logdir>/<level>.log`. `report` merges the logs. It prints the fields that never change, the fields that do (with
draw counts), and the distinct pipelines with their levels and sites. `--check` maps every logged draw to the
`RhiPipelineDesc` it needs and looks that up in the closed list. Exit status 1 means a draw has no entry, or the
interface cannot express it.

**Coverage.** There were 16 runs of 45 s: the menus (boot, language screen, title, main menu) and each of Garden,
Level_01…08 and MG_01…06, standing at the warp point. That makes 418 records and **24.6 million draws**. As with
FORMAT_VSH.md, this covers what each scene shows from its start. Cutscenes, story videos and later parts of the
levels were not played.

## 2. The frame

`0x40adf0` draws a frame. Its first call is `0x41a400`, the clear: `Clear(TARGET|ZBUFFER|STENCIL)` with stencil 0
when the device has a stencil buffer (`Renderer+0x28`), and without the stencil flag otherwise. It then sets most of the
fixed-function state (stage 0 `MODULATE2X`, samplers, `COLORWRITEENABLE RGB`, `FOGENABLE FALSE`). After that comes
this order:

| Step | Function → draw site | Pipelines (§4) |
|---|---|---|
| sky backdrop, no depth | `0x40a5c0` → `0x40aa18`, `0x40aaf8`, `0x40abe0`, `0x40acc0` (+ `0x40ada2`), triangle fans (§9) | `SKY`, `SKY_BLEND` |
| static world, opaque | `0x4208b0` → `0x420b58` (`.sts` batches, [FORMAT_STS.md](FORMAT_STS.md)) | `WORLD`, `WORLD_AT` |
| static world, blended | `0x420c20` → `0x420fcb` (sorted) | `WORLD_BLEND`, `WORLD_BLEND_ZWRITE` |
| shadows | `0x429b90` (a vtable method of `class_429850`) → `0x42a227`, `0x42a29e`, `0x42a3ad` (§4.1) | `SHADOW_*` |
| instances | `0x425c00`: skinned through `0x426650` → `0x426ae2`; others `0x425f81` (blend), `0x426178` (add) | `CARTOON*`, `SKIN*`, `EFFECT*` |
| 2D | `0x423d00` → `0x423e15` (alpha only), `0x423f79` | `SPRITE*` |

Then `0x41a440` presents (§3). The table gives the kinds of draws; §2.1 gives their order, which is not this one.

### 2.1 The two passes and where the objects go (2026-12-15, step 168)

`0x40adf0` walks the active views twice (`0x419f10`, from the last down). A trace of one MG_02 frame at 23 s
(`out/b168/py/ordtr.py`: the functions below hooked in order, with the renderer's vtable `0x4bbfa4`):

1. **First pass**, per view: the sky `0x40a5c0`; the renderer's **slot 1** `0x424180` on list 0 with the key
   `0x80000000`; the world `0x4208b0(n, list, 1, 1)`, opaque then blended (`0x420c20`); the shadows (§4.1).
2. **Second pass**, per view: **slot 3** `0x424230` on list 0 with the key `0x40000000`; slot 4 `0x424cf0` (list 2,
   `DrawPrimitiveUP`); the instance pass `0x425c00` on the four lists of `0x434280` (`0x50c5bc`: the parallax's
   packets, §9); the world again, **blended only**: `0x4208b0(n, list, 0, 1)`; the instance pass on `App+0x84`
   (`0x403340`); `0x425bd0`, the instance pass on the renderer's lists 3..6 (`R+0x470`); slot 7 `0x423960` on list 1
   (sorted, key `0x80000000`).
3. After both: `Clear(ZBUFFER, 1.0)` (`0x40b53f`), then the list `[0x4d62ec]` through slot 1 (`0x40b65e`, with vertex
   shaders), the 2D (`0x423d00`) and `0x4342a0`, which empties `0x50c5bc`.

The render blocks of an object (`0x443320` → `0x442790`) go into the renderer's lists by render mode, `R+0x464 +
mode × 4` (`0x442a15`; FADE.md §4 for the modes), with the key `[0x50d3e8]` = (the object's `+4` & 0xffffff) +
`0x80000000`, or + `0x40000000` when its `+0x128` has bit 1 (`0x4433d4`). The slots draw only the blocks whose `+8` has
their mask (`0x4274b0`, `0x424310`). An object whose `+0x9c` (its listener) is set gets render mode `0x20` and its
blocks go into the list `+0x9c` points to (`0x443014`) instead; the only value ever stored there is `0x4d62ec`
(messages 372, 426 and 455). So:

| What | Drawn | Seen |
|---|---|---|
| the opaque and alpha-tested packs of an object without bit 1 (plain instances, the NPCs, most classes) | slot 1, **before the world** | the world hides them by depth; the shadows fall on them; the blended world goes over them twice |
| the same of an object with bit 1 (the player, 1191's characters, 332's friend, what type 120 takes) | slot 3, after the shadows | no shadow on them; the second blended world goes over them |
| faded objects (render mode 3), blended and additive packs (4, 5), the particles of lists 4 and 5 | `0x425bd0`, after the second blended world | |
| the dialogue cards (372), the fade's objects (455), type 321's object (426) | after the depth clear | over the whole 3D: the world never hides them |

**Drawn whatever the cull: message 1190 [obj].** Besides the list and her bodies, Game::Frame (`0x4032d7`) runs
`0x459b60`, which gives each object of the list `[App+0x94]+0x1334` (at most 32, emptied per level by `0x459ae0`)
`+0x24` = −1 and slot 3 (1), then (4), unless `App+0x190` has bit 0x40 (the wand's hide). 1190 (`0x44ac57` →
`0x459af0`, "Trop d'objets à tracer tout le temps..." past 32) adds obj, puts its sphere at its `+0xc` with radius
100, `+0x7c` = 0, and attaches it (`0x413a50`). Only Level_01's opening (1678 her double, 1706 the butterfly, the
friend who calls her: var 0, the difficulty, picks which) and Level_08 (1114) send it. The friend's clip runs her
across the bridge while the sphere of her bbox node stays at her rest place, so the cull alone drops her: the port
had no 1190 until step 169, and the opening's "Strawberry Shortcake!" showed an empty bridge (a playtester's report
on 0.6.0). `draw_models` now draws these objects as her bodies.

The blended world twice is what MG_02's step-131 shot showed as a fog: the far house (a plain instance) and the
path of pieces lie behind the level's cloud sheets (blended `.sts` subs, `WORLD_BLEND`), which the original composites
over them twice. The pixel probe on the house's roof (612, 243): `fed0de` (the house) → `b8caee` → `a4c8f3`, each
step a `0x420fcb` draw of the same sub (112 triangles). The port drew the blended world once and the objects after it,
so the house stayed pink.

**Ported** in `src/view.c` (`draw_models` with which = 0..3 and the frame's sequence). Checked: the 15 levels' 60 s logs
byte-equal to the previous build's; `tools/shotcmp.py --view-only` on the saved shots, the mean difference to the
original against the previous build's: Level_02 9.71 → 2.08, Level_07 6.69 → 2.86, Level_08 6.57 → 2.52, MG_03
12.75 → 6.93, MG_05 11.67 → 8.61 (the card whole, not cut by the floor), Level_03 8.27 → 7.20, Garden 9.25 → 8.86, the
others unchanged; MG_02 at 23.72 s 7.55 → 2.07 (the house's roof `a4c7f2` against `a4c8f3`). `tools/backendcmp.py`:
Vulkan within 1/255 of D3D11 on Level_02, Level_07, Garden, MG_03, MG_05 and the menus (Level_07 without `--time`
differs by up to 14 run to run, with the previous build too).

**Everything is drawn into an off-screen target, never into the backbuffer.** On every draw of every level the
target was a 1024×768 `A8R8G8B8` render target with the depth/stencil buffer bound. The backbuffer that was asked for
is `X8R8G8B8`. `Renderer::Init` (`0x419ff0`) makes two such textures through `0x41a780` (`Renderer+0x48c`, `+0x490`,
the screen size from `Renderer+4/+8`) and binds one with `0x41a8a0`. `0x41a880` returns the current one by
`Renderer+0x38 & 1`. At the end of the frame, `0x41a440` takes the current texture's surface, `StretchRect`s it onto
the backbuffer, binds the backbuffer, calls `Present`, and binds the off-screen surface again for the next frame.
`Renderer::Reset` (`0x41b110`) frees the two textures and makes them again (`0x41a810`).

Why a target with alpha: the shadow pass, the 2D alpha mask (`SPRITE_ALPHA_MASK`) and the skinned `*_ALPHAONLY` and
`*_A` pipelines write destination alpha. The exe also has a `DESTALPHA/INVDESTALPHA` blend in `0x423d00` and a
downsample chain over two smaller targets (§6). Neither drew in these runs, so nothing read that alpha back. The
interface keeps the BGRA8 target anyway (rhi.h), so the alpha writes land where the original put them.

## 3. What never changes

96 of the logged fields have one value over all 24.6 M draws. Among them, for the renderer:

- no pixel shader; `FILLMODE SOLID`, `SHADEMODE GOURAUD`, `LIGHTING FALSE`, `FOGENABLE FALSE`, `SPECULARENABLE FALSE`,
  `DITHERENABLE FALSE`, no clip planes, no scissor, no point sprites, `SRGBWRITEENABLE FALSE`;
- `ZFUNC LESSEQUAL`; `DEPTHBIAS` and `SLOPESCALEDEPTHBIAS` 0;
- alpha test, when it is on, is always `GREATEREQUAL 0x80`;
- `BLENDOP ADD`, `SEPARATEALPHABLENDENABLE FALSE`; stencil `FAIL`/`ZFAIL` `KEEP`, masks `0xFFFFFFFF`;
- `TEXTUREFACTOR 0xFFFFFFFF`, `MULTISAMPLEANTIALIAS TRUE` (with no multisampled target it does nothing);
- stage 0: color `MODULATE2X(TEXTURE, CURRENT)` (or `DIFFUSE` for the sky fans, which is the same at stage 0), alpha
  `MODULATE(TEXTURE, DIFFUSE)`, texture coordinates 0, no texture transform; stage 2 is always off;
- both samplers: `WRAP`/`WRAP`, `LINEAR` min, mag and mip, no LOD bias. `MAXANISOTROPY` is 8 on sampler 0, but with
  a `LINEAR` (not `ANISOTROPIC`) min filter that does nothing. **So the renderer needs one sampler state.**

## 4. The pipelines

The fields that do change are the program (fixed function with FVF `0x142`/`0x144`, `2bones_skin` or `SkinnedCartoon`
with declaration 1), blend (`off`, `SRCALPHA/INVSRCALPHA`, `ONE/ONE`), depth (`off`, test only, test and write),
stencil (§4.1), cull (`NONE`, `CW`, `CCW`), colour write mask (`RGB`, `RGBA`, `A`), stage 1 (off, or the ramp),
whether stage 0 has a texture, and the alpha test. **32 combinations** occur. They are the entries of
`src/render/rhi_pipelines.h`, ordered by draw count:

| Entry | Program | PS | Blend | Depth | Stencil | Cull | Mask | Draws |
|---|---|---|---|---|---|---|---|---|
| `SPRITE` | RHW | stage0 | alpha | off | off | none | RGBA | 5 212 957 |
| `WORLD` | XYZ | stage0 | off | write | off | CW | RGB | 3 374 175 |
| `SHADOW_VOLUME_INCR` | XYZ | white | add | test | incr | CCW | RGB | 2 648 572 |
| `SHADOW_VOLUME_DECR` | XYZ | white | add | test | decr | CW | RGB | 2 648 572 |
| `EFFECT_ADD` | XYZ | stage0 | add | test | off | none | RGB | 2 426 973 |
| `EFFECT_BLEND` | XYZ | stage0 | alpha | test | off | none | RGB | 2 274 146 |
| `SKIN` | skin2 | stage0 | off | write | off | CW | RGB | 1 829 396 |
| `CARTOON` | cartoon | cartoon | off | write | off | CW | RGB | 1 419 018 |
| `SKIN_AT` | skin2 | stage0 + test | off | write | off | CW | RGB | 443 513 |
| `SPRITE_ADD` | RHW | stage0 | add | off | off | none | RGBA | 431 143 |
| `SKY` | XYZ | stage0 | off | off | off | CW | RGB | 383 341 |
| `SKIN_BLEND` | skin2 | stage0 | alpha | test | off | none | RGB | 335 047 |
| `WORLD_AT` | XYZ | stage0 + test | off | write | off | CW | RGB | 196 451 |
| `SKIN_ADD` | skin2 | stage0 | add | test | off | none | RGB | 194 287 |
| `WORLD_BLEND` | XYZ | stage0 | alpha | test | off | CW | RGB | 174 980 |
| `SKY_BLEND` | XYZ | stage0 | alpha | off | off | CW | RGB | 151 776 |
| `SKIN_2SIDED` | skin2 | stage0 | off | write | off | none | RGB | 125 696 |
| `SPRITE_ALPHA_MASK` | RHW | white | off | off | off | none | A | 89 068 |
| `EFFECT_BLEND_A` | XYZ | stage0 | alpha | test | off | none | RGBA | 63 161 |
| `SHADOW_FILL` | RHW | white | alpha | off | fill | CW | RGB | 56 098 |
| `EFFECT_ADD_A` | XYZ | stage0 | add | test | off | none | RGBA | 46 212 |
| `WORLD_BLEND_ZWRITE` | XYZ | stage0 | alpha | write | off | CW | RGB | 27 670 |
| `CARTOON_A` | cartoon | cartoon | off | write | off | CW | RGBA | 16 640 |
| `SKIN_BLEND_ZWRITE_A` | skin2 | stage0 | alpha | write | off | CW | RGBA | 11 131 |
| `SKIN_BLEND_ALPHAONLY` | skin2 | stage0 | alpha | write | off | CW | A | 10 534 |
| `SKIN_BLEND_A` | skin2 | stage0 | alpha | test | off | none | RGBA | 1 018 |
| `SKIN_BLEND_ZWRITE` | skin2 | stage0 | alpha | write | off | CW | RGB | 1 010 |
| `SKIN_ADD_ALPHAONLY` | skin2 | stage0 | add | write | off | CW | A | 597 |
| `SKIN_ADD_A` | skin2 | stage0 | add | test | off | none | RGBA | 413 |
| `SKIN_BLEND_ZWRITE_2S_A` | skin2 | stage0 | alpha | write | off | none | RGBA | 154 |
| `SKIN_ADD_ALPHAONLY_2S` | skin2 | stage0 | add | write | off | none | A | 100 |
| `SKIN_BLEND_ALPHAONLY_2S` | skin2 | stage0 | alpha | write | off | none | A | 54 |

"XYZ" is FVF `0x142` (`RHI_LAYOUT_XYZ_C_T`), "RHW" is `0x144` (`RHI_LAYOUT_RHW_C_T`), and skin2/cartoon use
declaration 1 (`RHI_LAYOUT_SKIN`). The menus use 7 of the entries: `WORLD`, `WORLD_AT`, `WORLD_BLEND`, `SKY`,
`CARTOON`, `SPRITE` and `SPRITE_ALPHA_MASK`. The title scene is a small 3D level.

The many skinned variants come from `0x426650` leaving blend, depth write, cull and colour mask as the material and
the instance set them (FORMAT_VSH.md §4). A backend builds all of them at start-up. In D3D11 that is about 32 blend/depth/
rasterizer state triples and 4 + 4 shader objects. In Vulkan the topology is baked too, so each entry needs one pipeline
per topology it is drawn with.

`--check` keeps this list honest. A new log (another scene, a cutscene) that needs an entry the list lacks makes it
exit 1 and print the missing `RhiPipelineDesc`.

*Corrected 2026-12-12 (step 115): the shadows come before the instances.* `0x40adf0` goes over the active views
twice. The first pass draws the sky, the world through `0x4208b0(n, list, 1, 1)` (opaque, then `0x420c20`) and ends
with the shadows (`0x40b2b1`, when `Renderer+0x29`); the second draws the instances `0x425c00`, the world again with
`0x4208b0(n, list, 0, 1)` (`0x420c20` alone), the instances again and the particles `0x425bd0`. A trace of one
Level_02 frame (`out/b115/py/ordtr.py`): SKY, WORLD(1, 1), WBLEND, SHADOW, INST, WORLD(0, 1), WBLEND, INST, PART,
INST, 2D, PARALLAX, PRESENT. So the volumes test against the depth of the world and of the objects drawn before it
(§2.1: those without `+0x128` bit 1); the characters that cast shadows (bit 1) are drawn after, so none shadows
itself.

### 4.1 Stencil shadows

`0x429b90` draws shadow volumes in two passes with additive blending and no depth write. Front faces are culled
(`CCW`) with stencil `ALWAYS`, pass = `INCR`. Then back faces are culled (`CW`) with pass = `DECR`. The stencil was
cleared to 0, and the reference is 1. Then one full-screen `XYZRHW` strip, with no depth test, draws with
`SRCALPHA/INVSRCALPHA` where `0x80 <= stencil` (`LESSEQUAL`, ref `0x80`) and sets stencil to 0 as it goes (pass
`ZERO`). `INCR`/`DECR` wrap (they are not the `SAT` variants), so a net count below zero reads as `0x80..0xFF` and passes
`0x80 ≤ s`, and a count of zero or above does not. The volume passes draw with no texture (`RHI_PS_WHITE`) and
`ONE/ONE` into `RGB`; their vertex colour is 0, so they add nothing.

*Answered 2026-12-12 (step 115, ported in `src/view.c`):* the manager `[0x50ba3c]` is made by `0x428d70(4, 1)` (mode
1: `+0x10`; `0x429850` makes a 256×256 and two half-screen targets only in mode 2, the downsample chain of §6). Its list
`+8` holds the frame's strips, emptied by `0x428e80` at the frame's start. Mode 1 draws, per darkness k (a node's
`+8`, compared as bits, the list's head first): the strips of that k with the `INCR` pass, the same with `DECR`, then
the quad (0, 0), (0, H), (W, 0), (W, H) (`Renderer+4/+8`), black with alpha `ftol(k × 255)` (`0x4bbf60`), no depth
test. Who builds the strips: below. Checked against the original's picture on Level_02 at tick 1968 (`tools/shotcmp.py`
`--view-only` with the saved shot): the shadow's outline on the ground equal, its darkening 0.7529 of the colour
under it against the original's 0.7541 (median over 4,147 pixels; k = 0.2472, the original's trace 0.2471).

#### Who casts a shadow (`0x429620`, `0x428e90`)

The frame's update runs `0x429620(obj)` for the listed objects whose `+8` has 0x80 and kind 1 (`0x402fad`, after
their slot 3 and after light 0 is placed, `0x402df0`) and for each player's bodies `0x452ee0(i)` (`0x4031da`; skipped while the VM's hold `[0x5349b4]+8` is
set, `0x4031aa`: no shadow from her while a gate opens, HUD.md §7), with vertex shaders. It builds nothing unless the model has hull nodes (`S+0x34`), `+0x148` differs from `+0x64` (it is set
to it: once a pose) and `+0x128` has bit 1. Through the parents (`+0x138`) to the root it reads the root's `+0x13c`
(how many lights at most), `+0x140`, `+0x144` (a, b), its light record `+0x130` (list 2, FORMAT_VSH.md §4.4: none
without `+0x128 & 0x41`) and its position `+0xc`. Per light of the record, at distance d and of range r: f = 1 − d / r
(0 past r); the last one allowed less the next one's f when the record has more; f at most 1; k = a + (b − a) f, at
most 1, and nothing at 0.005 or below (`0x4bbff0`). `+0x13c`, `+0x140`, `+0x144` are 1, 0, 1 for the player
(`0x450708`), message 1191 (`0x44abe5`) and message 60 on a model with hulls (`0x43b68f`); 0, 0, 1 for 1192; 0 from
the base ctor (`0x4345ee`). Light 0's range is the player's distance to it + 800, so her k is 800 / (d + 800).

*Step 162 (2026-12-15):* the parents and the second body never matter. A game object's `+0x138` is 0 from the base
ctor (`0x4345e8`) and SetTypeInstance's copy of the `.ins` instance (`0x434557`); its other writers (`0x42affa`,
`0x42d760`, `0x44ff03`, `0x4857af`, `0x479cb8`) are other structures (a stream, the settings, the particles, her
controller). `0x452ee0(1)` is her `+0xc00` in her states `+0xbfc` 2 and 3: the butterfly of message 334 (TOOLS.md
§10.1). 334 sets neither `+0x128` bit 1 nor `+0x13c`, and no script sends 1191, 1192 or 60 to any level's butterfly,
so it casts nothing.

`0x428e90(obj, light, k)`, per hull node (`S+0x38`, 1-based; the test of the node `+0x88` names against the object's
`+0x150` passes with the ctor's −1): the light into the node's frame (`0x4a9e60` with the object's scale `+0x58`), l;
polygon i (N`+0x40`, its plane at `+8`, u16 indices at `+0x18`) is lit when n · (−l) − n · p₀ > 0, p₀ its first point
(the model's points `S+0x1c`, minus the pivot). An edge e (from index e to e + 1) of a lit polygon is on the outline when
the polygon beyond it, the node's extra list N`+0x8c` (FORMAT_INS.md §2.2) at the polygon's first edge + e, is not
lit; up to 64 edges in a stack buffer. The chain `0x42911a`: for each edge j, every later edge m ≥ j + 2 that starts
where j ends is swapped with j + 1. With more than 2 edges, their starts through the node's matrix (the pose,
`[0x50d174]+0x2c`), then two nodes from the frame's pool (`[0x4efea8]+0x450`, stride 0x18, colour 0): the sides, each
point and the point + 100 (`0x4bb258`) × (point − light), closed on the first (2n + 2 vertices), and the cap, the
points from both ends in turn (0, 1, n − 1, 2, n − 2, …; n vertices), both triangle strips, `+0x14` = the object's
`+0x24` (the views it shows in; the manager's own mask `+0x14` = 0xf, `0x44ba70` only adds bits).


### 4.2 Textures that are not bound

`SHADOW_*` and `SPRITE_ALPHA_MASK` draw with stage 0 set to `MODULATE2X(TEXTURE, CURRENT)` and no texture bound. The
interface reads the `TEXTURE` argument as white (`RHI_PS_WHITE`). This is what D3D9 does with no texture bound, and the
shadow quad shows it: its alpha is `MODULATE(TEXTURE, DIFFUSE)`, so with black it would be 0 and the alpha blend would
draw nothing. To confirm on screen together with §4.1.

### 4.3 The node programs' entries (unseen)

`straight`, `lightsource` and the inline toon/outline (FORMAT_VSH.md §5, §6) never drew in these runs (the toon and
outline never can: FORMAT_VSH.md §6.1), but the
exe has them, so the list carries five entries for them, after the 32 measured ones: `NODE_STRAIGHT` (`0x424810`),
`NODE_LIGHTSOURCE` (`0x4253a6`), `NODE_TOON` (`0x42713f`, stage 1 `MODULATE`: `RHI_PS_TOON`), `NODE_OUTLINE`
(`0x42718f`, `CULLMODE CCW`) and `NODE_TOON_2X` (`0x427a75`, `MODULATE2X`: `RHI_PS_CARTOON`), all with
`RHI_LAYOUT_XYZ_N_C_T` (declaration 0 and the inline declaration are both FVF `0x152`'s layout). Their blend, depth
and mask are the frame's defaults (no blend, depth write, `RGB`), and cull `CW` but for the outline: none of these
functions sets them, so they draw with whatever the previous draw left, and `0x4250d0` sets `CULLMODE` from the node.
`rstates.py --check` maps the four programs (`vs` 1, 2, 6, 7 in the logger) to these entries, so a log that shows one
drawing with other states makes it fail and print what it needs.

## 5. The ramp texture

`[0x50c580]` is a texture object, not the texture: the `IDirect3DTexture9*` is at `+0x18`, and `0x42691c` binds that
(corrected in FORMAT_VSH.md §7). The logger compares against `[[0x50c580]+0x18]`. Logs written before that fix show the
ramp as a plain `A8R8G8B8` texture, and `rstates.py` accepts either. Every stage-1 draw is the ramp with
`SkinnedCartoon`: 1.44 M draws, the `CARTOON*` entries.

## 6. Paths that exist but did not draw

Seen in the code (ANALYSE.md §6.2, `comcalls.py --states`), but not in any draw of these runs:

- blends `SRCALPHA/ONE`, `ONE/ZERO`, `DESTALPHA/INVDESTALPHA` (`0x423d00`), `BLENDFACTOR/ONE` (`0x4208b0`), and
  `SEPARATEALPHABLENDENABLE` (`0x423d00`);
- `ZENABLE USEW` (`0x425c00`); stage 0 `MODULATE4X` (`0x40adf0`, `0x424230`, the inline toon pair);
- the downsample chain of `class_429850`. `0x42a460` halves the picture repeatedly between two smaller targets
  (`+0x80`/`+0x84`, made by `0x429850`, 256×256 and smaller) with `0x41acf0`. `0x42a6c0` then draws the result with
  `0x41a8f0`. Both use FVF `0x144` full-screen quads, with no depth buffer bound and the previous target restored after.
  It looks like a glow or blur, and it never ran;
- the `straight`/`lightsource` and inline toon/outline programs (FORMAT_VSH.md §5, §6): the list has entries for them
  anyway (§4.3), as they are short and their maths is checked against the exe's (FORMAT_VSH.md §10);
- `ID3DXFont` (the game's text is `SPRITE` quads of the `.rck` fonts).

`rhi.h` leaves the others out, and its comments name them. When a log needs one, `--check` says so, and the list grows by
that entry.

## 7. The camera

Measured live on Garden at the warp point (`tools/vsconst.py --level Garden`, the `c0..c3` that `0x426650` uploads).
The view × projection, row vectors, was:

```
 0.811531   0         -0.822934  -0.822863
 0          1.9042     0          0
-1.17517    0         -0.568289  -0.56824
 3321.61   -386.007   -1178.03   -1171.92
```

- **The camera is mirrored.** The determinant is −16.3. A D3DX `LookAtLH` × `PerspectiveFovLH` camera has a positive
  one. The camera's right axis (column 0) is forward × up, (0.568, 0, −0.823), not up × forward. Read as a
  left-handed D3D scene, the picture is flipped left to right. That is why the world and the skinned meshes draw with
  `CULL_CW` where D3D9's default is `CCW`: the mirror turns the winding round. A standard LH camera with these
  pipelines shows every hill from the inside (seen in `--view` before the fix). `src/view.c` builds the same mirrored
  basis.
- **Projection:** `xs` = 1.428 and `ys` = 1.904, so 70° across at 4:3 (55.4° vertical). The near plane is about
  6 cm. The far plane is about 700 m, from `zf / (zf − zn)` = 1.0000863, which these figures only give roughly.
- The camera here is at (−2286, 203, 1248), yaw −124.6°, level (pitch 0). `--view Garden --cam
  -2286,203,1248,-124.6,0` shows the same view.

**Checked against the original's own picture** (2026-12-03). The d3d9 shim takes a screenshot together with the
camera of that frame (`src/shim/shot.c`: F12 with `[Original] Shot=1`, or `STRAWBERRYRE_SHOT=<file.png>`).
`tools/shotcmp.py --level Garden` warps there, asks for one and runs `--view --shot` with the camera from the `.txt`.
The camera is read back with `GetTransform` at the frame's first fixed-function draw of the world pass. Its
VIEW × PROJECTION, taken apart, gave the same figures as the shader constants above: mirrored, no roll, 55.41°
vertical, near 6.0, far 694 m (69 430 units). The static world in `--view` lines up with the original's picture, with
the same left and right. In a right-handed scene, right = forward × up is the normal camera. So **the data is
right-handed, y up**, as in glTF, and front faces are counter-clockwise on screen.

Consequence for the Blender exports (Phase 4): `tools/export_gltf.py` treated the data as left-handed and negated z,
so every export until 2026-12-03 was a mirror image of the game. It now keeps the axes and the file winding (and the
`--anim` root turns Z-up models up by −90° about x). `tools/blender_check.py --game-cam orig_<LEVEL>.png.txt`
renders the export from the original's camera. On Garden it lays over the screenshot.

## 8. Open

1. Cutscenes, story videos with 3D overlays, and the later parts of each level were not probed. Running
   `rstates.py run` with `vmtrace.py --keys` input would reach more.
2. *Answered 2026-12-12 (§4.1):* the shadow pass and who casts one.
3. What triggers the downsample chain (§6), and whether `Renderer+0x38` ever flips, which would make the two main
   targets ping-pong.
4. Which materials or instance flags give the skinned `*_A` / `*_ALPHAONLY` / `*_2S` variants. *Partly answered
   (2026-12-05, [FADE.md](FADE.md) §4):* an object with an alpha below 253/255 (`+0x78`, the scripts' message 320) is
   drawn by `0x425c00` twice, `SKIN_BLEND_ALPHAONLY` then `SKIN_BLEND_ZWRITE_A` (Level_03's stars). The three `*_AT`
   entries of the fade (step 189) come from the code (`0x423780`), not the log: no fading cut-out was in a scene logged. The `*_2S`,
   `SKIN_BLEND_A` and `SKIN_ADD_*` variants are still open.
5. ~~A screenshot of the original from the shim.~~ Done 2026-12-03 (§7).

## 9. The sky

Measured 2026-12-03 with the shim's sky capture (`src/shim/shot.c`: every `DrawPrimitiveUP` fan with FVF `0x142` and
no depth, its vertices, blending, transforms and texture) and `tools/skyprobe.py` (the frame objects of `[0x50c574]`
under the debugger).

**The box (`0x40a5c0`).** It draws the material kept in `0x50c574` (FORMAT_MAT.md §3) as a box around the eye
(`[0x4efea8]+0x38`): z-write and z-test off, one triangle fan per frame, up to 5 frames per layer. Frames 0–3 are the
sides +z, +x, −z, −x (each from y = eye − 4000 to eye + 8000, x and z = eye ± 4000), and frame 4 is the top. The
vertex colour is `0xFF7F7F7F`, which `MODULATE2X` makes white. The UVs are inset by half a texel of the material's
first frame, with v = 0 on the bottom edge. A layer with `a[i]` = 1 or 2 is drawn with `SRCALPHA/INVSRCALPHA`
(`SKY_BLEND`), any other value opaque (`SKY`). The layered backdrops (tag 0x400) have 4 frames a layer, so no top.
Layer 1 is drawn over layer 0. The single-layer ones (6 or 7 frames) get 5 faces, and frames 5–6 are not drawn here.
A second path turns the box about y by time × `b[i]` (corners at radius 40000, y ± 40000). It is taken only when the
record's `+0x2c` (`flags`) is exactly 4, and no material has that. The capture agrees with this vertex for vertex: the
fans' WORLD, VIEW and PROJECTION are the world pass's, and their textures are the `.mat` frames unchanged (the
CPU-buffer upload in `0x423780`, `+0x1c`/`+0x20` of a frame object, is empty for the backdrop). `--view --only sky`
reproduces the original's target after its sky pass (`.aftersky.png`) on Garden and Level_05, apart from instances
that the original draws before its first world draw.

**The parallax layer (tag 0x400).** On the 10 levels with a layered backdrop the box is not what the player sees.
The layered frames are tiles of two 512² panoramas, not cube faces: frames 0|1 are the sky over the horizon and
frames 2|3 near hills. So the box's −z and −x faces are grass, and they show as grass above the hills when only the
box is drawn. In the original, the pixel probe (`STRAWBERRYRE_PROBE`) on Garden shows the sky in those pixels coming
from `DrawPrimitiveUP` at `0x425f81` in the instance pass `0x425c00`: alpha-blended `EFFECT_BLEND` triangle lists
(4 or 2 triangles), with backdrop textures. They are built every frame by `0x433390` (from `0x403000` via
`0x433430`, tag 0x400 only). For each active camera slot (`0x419f10`), `0x4334f0` keeps a state block at
`0x50c5e0 + 0x1c0 × layer`. In it, `0x433980` turns the camera yaw into a horizontal scroll in [0, 1) at `+0x60`, and
`0x433a90` turns camera movement into a second wrapped scroll at `+0x5c`, scaled by `+0x1b4`. `0x433cb0` then lays
camera-facing quads along the camera's right and up vectors, slice by slice across the screen, with u from those
scrolls. The per-layer `b[i]` (1.0 / 1.5 / 2.5) and `c[i]` (a height offset, −200 on MG_06) feed this. The quads go
into a packet list (`0x433b70`, 24-byte FVF `0x142` vertices, colour `0xFF808080`), and the instance pass draws that
list. Porting `0x4334f0`/`0x433cb0` is the next sky step.

**The parallax layer, ported (2026-12-04): `src/parallax.c`.** The recipe, per layer `i` of the record and per active
camera slot (`0x419f10`; the viewer has slot 0 only):

- *State* (`0x50c5e0 + 0x1c0 × i + 0x64 × slot`): the camera's right, up and forward axes (+0x00), eye (+0x24), field
  of view (+0x30), forward with y = 0 normalised (+0x34), last yaw (+0x40), last right axis (+0x44), last eye (+0x50),
  move scroll (+0x5c), turn scroll (+0x60). Per layer: `c[i]` (+0x1b0), `b[i]` (+0x1b4), the packet list (+0x1bc:
  2 when `a[i]` = 1, else 1), frames 0–3 (+0x1a0..). `0x433750` resets both scrolls and the last yaw to 0.
- *The camera* (`0x4337c0`): the render camera when the slot is the current one (`0x40c280`), else the slot's camera
  object. Its right axis is **up × forward**, the unmirrored one (§7): the mirror is only in the view × projection.
  Its field of view is the horizontal one in degrees (70 in the levels, 60 on MG_06); `0x413940` builds the
  projection from it (`xs` = 1 / tan(fov / 2), `ys` = `xs` × width / height).
- *Turn* (`0x433980`): yaw = 2π − (atan2(f.x, f.z) + 3π/2) wrapped to [0, 2π]; the turn scroll moves by
  −(signed yaw change) × 1.25 / fov(radians) and wraps to [0, 1]. *Move* (`0x433a90`): the move scroll moves by
  −(eye change · last right, x and z only) × `b[i]` × 5e-5 and wraps the same way. The two wrap separately, so their
  sum `S` is in [0, 2].
- *The band* (`0x4334f0`): with `A` = viewport width / height and `t` = 22500 × tan(fov / 2), it starts at
  eye + 30000 × flat forward + (0, (`c[i]` / 256 + 1) `t`, 0) + 2`tA` × right and runs along −right, for u from `S − A`
  to `S + A`, cut at every multiple of ½ (by `_ftol`, so towards zero: below 0 a slice can be up to 1.5 long). A
  slice from u0 to u1 is 2`t` (u1 − u0) wide.
- *A slice* (`0x433cb0`): a sky quad `t` high with frame 0 (first half of a unit, `frac(u + ½) ≥ ½`) or 1, u from
  2u0 to 2u1 inset by half a texel, v from 1 to 0 (inset); under it a hills quad `t` high with frame 2 or 3 and the same
  UVs. On layer 0 only, each quad gets a second one from its outer edge 60000 back along −forward (over and under the
  camera; the lower one samples one texel row). Packets of 24-byte FVF `0x142` vertices, colour `0xFF808080`,
  6 or 12 vertices.
- *Drawn* by the instance pass right after the opaque world (`0x40b403` → `0x425c00` on the four lists at
  `0x50c5bc`, depth-sorted by `0x4261b0`), as `EFFECT_BLEND`; before the blended world.

Checked vertex by vertex (`tools/shotcmp.py`: the shim now also writes every such list of the shot's frame, `px` lines
in the `.txt`, and the original's scrolls go to `--view --parallax TURN:MOVE,...`): Garden, Level_02, Level_07 and
MG_03 give the same packets in the same order with the same textures and UVs, positions within 0.06–25 units (the
camera moves a little between the shot and the reading of the scrolls). On MG_06 the slot's camera is not the render
camera: its band lies about 300 km away, past the far plane, so the original shows only the box there. The viewer
always uses its own camera, so it draws the band on MG_06 too.

## 10. On Vulkan

`src/render/render_vk.c` builds the same list (§4) from the same programs (`game.hlsl` through DXC), so it has to give
D3D11's picture; `tools/backendcmp.py` checks that it does (within 1/255 on all but a few pixels, workdone.md step 69).
What differs from D3D11, and how it is made the same:

- *Clip space and winding.* The viewport is given upside down (y + height, negative height: core in Vulkan 1.1), so
  the programs' D3D clip space lands where it does in D3D11, the picture is the right way up and a triangle that is
  clockwise on screen is clockwise for the rasterizer too. Front faces are then `VK_FRONT_FACE_CLOCKWISE`, and D3D9's
  `CULL_CW` is `VK_CULL_MODE_FRONT_BIT` as it is `D3D11_CULL_FRONT`. Pixel centres are on halves as in D3D10+, so
  `vs_rhw` keeps D3D11's half-pixel shift (`ScreenToClip.zw`).
- *Strides and topology* are part of a Vulkan pipeline: each entry is built for the triangle list, the strip (with
  restart at 0xFFFF, as D3D11's strips always restart) and the line list, for the main target and for
  `rhi_target_create`'s (no depth, one sample). The strides are the layouts' own (`hsm_stride`, 24, 36, 28); a draw with
  another stride is reported once. A layout's attribute that the program does not read is left out (`vs_straight`
  and the 0x152 normal).
- *Stencil* (§4.1): `INCR`/`DECR` are `INCREMENT_AND_WRAP`/`DECREMENT_AND_WRAP`, references 1 and 0x80 baked in.
- *Depth/stencil format:* D24S8 as D3D11 where the GPU has it, else D32S8 (AMD has no D24S8). The shadow and depth
  tests compare the same values either way; only z-fighting between distinct surfaces could differ. Tried on an AMD GPU: §12.
- *Unbound textures* (§4.2) read a 1×1 white texture, as on D3D11: Vulkan has no null view without an extension.
- *The one sampler* (§3) is an immutable sampler of descriptor set 0, so no draw binds one.

## 11. On Direct3D 9

`src/render/render_d3d9.c` (step 199) is the fallback where neither D3D11 nor Vulkan starts. It draws the same list (§4)
through `game.hlsl`'s SM 2.0 programs, with no D3DX.

- *Direct3D 9Ex*, which every Windows since Vista has: its textures and buffers outlive a resize, Alt-Tab and a locked
  screen, so nothing is loaded again. It is loaded from the system folder, since our shim for the original is also called
  `d3d9.dll`.
- *What it asks for:* pixel shaders 2.0, the stencil's `INCR` and `DECR`, a D24S8 buffer. Without vertex shaders 2.0, six
  streams or stream offsets the vertex programs run on the CPU.
- *Pixel centres* are on integers, on halves in D3D11 and Vulkan. The 2D's positions are the original's, so
  `ScreenToClip` has no shift here; the 3D matrices get half a pixel as they are uploaded (`x -= w / width`,
  `y += w / height`), so that the three backends cover the same pixels.
- *Constants* are registers: the skinned and the node block share `c0..`, so a block is uploaded again when a pipeline of the
  other kind has drawn between.
- *Antialiasing:* NVIDIA's D3D9 driver averages an edge's samples in linear light, D3D11's averages the bytes: half of 64 and
  half of 32 give 51, not 48. Edges look slightly brighter; nothing else differs.
- *Full screen* is a window over the monitor, as on Vulkan. *`--debug`* counts the calls that fail, since Windows no longer
  has a D3D9 debug layer.

## 12. Comparing the backends

- `python tools/backendcmp.py --backends d3d11,vulkan,d3d9 --level NAME` compares pictures of the game. Until step 199 it
  shot a level's second frame, which is black or nearly so on most levels (the fade in), so it compared little. It now
  shoots at 4 s of the game's clock (`--at`) and fails a picture that is almost black.
- `build\rhitest.exe` (`build.bat rhitest`) needs no game data: each pipeline of §4 alone, the node programs that no level
  uses too, then the topologies, offsets, updates, extra targets, stencil shadows, and a change of size, samples and window.

Results of step 199 (GeForce RTX 5070): `rhitest`, 49 cases on the three backends, 0 different at 1, 2, 4 and 8 samples, also
with D3D9's vertex programs on the CPU. The 15 levels and the menu at 4 s (MG_04 at 20 s): Vulkan 0 to 5 pixels of 921,600
past 2/255, D3D9 0 to 30 and 126 on MG_06, all single pixels on edges, where rounding decides the coverage. With 4 samples
D3D9 differs in 1.1 % of the Garden's and Level_01's pixels, the edges of §11; `rhitest` allows for that by asking only that
a pixel lies between the reference's pixels around it.

**On an AMD GPU** (step 206: a Ryzen's own Radeon graphics, Vulkan only, D32S8). `VK_DRIVER_FILES`, set to the path of the
driver's `amd-vulkan64.json`, makes Vulkan see that GPU alone. The reference is still D3D11 on the RTX 5070, so what differs is
the GPU as much as the port: the limits above are meant for one GPU. At 4 s, without antialiasing: 14 of the 16 pictures within
the limit (0 to 476 pixels of 921,600), MG_03 5,401 pixels, nearly all small steps in filtered textures, MG_06 1,297, mostly one
star where its glow meets it at nearly the same depth. Neither shows to the eye, and the same pictures agree on the RTX 5070.
With 4 samples 12 of 16 are within it, the most 0.97 % on MG_03. `rhitest` fails 43 of its 49 Vulkan cases at 1 sample, on the
filtering of its noise texture (outlines, blending and the stencil shadow are the same), and none at 4. No message from the
validation layer.

**Open:** with antialiasing the 2D's first row and column are half covered on every backend, as D3D9's 0 is the middle of the
first pixel. The menus show a slightly brighter line at the top and the left.
