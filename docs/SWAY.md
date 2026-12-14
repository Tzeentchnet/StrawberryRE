# Type 220 away from the Garden: the swaying quads

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers the tufts of grass of Level_01 and
Level_08: how Strawberry.exe turns each one's model into a single quad whose top sways, and why the port drew them
standing still. The port is in `src/sway.c`, with the hooks in `src/view.c`. Written for ROADMAP Phase 5 (step 137,
2026-12-13). The rand() census of step 129 listed the class's init `0x4889d0` among the users not ported (Level_01
945 draws, Level_08 792).

## 1. Two classes for one type

SetTypeInstance's case `0x4058eb` for type 220 tests `App+0xe4`, the level's index ([VM.md](VM.md) §8):

- 14, the Garden: the base object (0x174 bytes, vtable `0x4bbc0c`), as the port always made it;
- any other level: 0x220 bytes, the base ctor `0x4345b0`, vtable `0x4bb93c` (33 slots), `+0x21c` = `0x4bbd28`.

The scripts make 900 objects of type 220: the Garden 321 (models 7, 8, 9), Level_01 315 (model 14) and Level_08
264 (model 8). Only Level_01's and Level_08's are of this class. Its own slots:

| slot | function | what |
|---|---|---|
| 1 | `0x488f20` | the init: `0x4889d0(obj)` on the record at `+0x16c`, `+0x214` = 0; no base init (§2) |
| 3 | `0x488e80` | the pose and, with bit 4, the quad (§3, §4) |
| 15 | `0x4894c0` | the handler: 460 (§5), the rest to the base's `0x456a40` |

The others are the base's: the reset `0x456840`, the tick (the fade) `0x456920`, the cull `0x435590`.

Both models are the same: a mesh node of 4 points (a 250 × 160 square in x, z), and a bounding-box node. Their one
UV group (2 triangles; material 63 on Level_01, 53 on Level_08) is one of the 7 of the data whose `keep` is set
([FORMAT_INS.md](FORMAT_INS.md) §2.5), so the engine keeps it under the `.hsm` option: this class is what reads it.
The instances stand the square upright (a quarter turn about x). The points' colours are (98, 98, 98) on
Level_01 and (50, 50, 100) on Level_08.

## 2. The init `0x4889d0`

The record at `+0x16c` (0xa8 bytes):

| offset | object | value |
|---|---|---|
| `+0` | `+0x16c` | the object |
| `+4` | `+0x170` | the texture: the white 32 × 32 `[0x50c570]` |
| `+8 + 0x24 i` | `+0x174..` | corner i: its rest point `+0`, its drawn point `+0xc`, its sway `+0x18`, its phase `+0x1c`, its colour `+0x20` |
| `+0x98` | `+0x204` | the width, 150 |
| `+0x9c` | `+0x208` | the speed, 0.4 |
| `+0xa0` | `+0x20c` | the amplitude, 0.13 (`0x3e051eb8`) |
| `+0xa4` | `+0x210` | the sync flag, 0 |
| `+0xa5` | `+0x211` | the flip, rand() % 2 == 0 |

Corners 0 and 1 take rand() / 32767 × 6.28 as their phase (`0x41fff0`, `0x4bd788`), in that order; 2 and 3 take 0.
Every corner's colour is `0xff808080`. Then the flip (`0x41ffc0(2)`). So 3 rand() an object, all at the load.

## 3. Slot 3 `0x488e80(flags)`: the corners, once

Each call runs the base pose `0x434950` with the flags less bit 4, so the model's blocks are never made and its
mesh is never drawn. With bit 4 (the render loop `0x402df0`, for each listed object whose cull passed), the first
call (`+0x214` = 0) reads the model's kept groups (`S+0x6c`, 20 bytes each) and sets `+0x214` = 1. For each group
whose mask `+4` meets the object's `+0x150` and whose material is not −1: the texture `+0x170` = the material's
(`[0x50c584]+8`), then `0x488f40(group)`, which does nothing for fewer than 2 triangles. So the last such group
wins. `0x488f40`:

1. The corners: of the triangles' points in order (3 u16 indices at each 32-byte triangle's start), the first 4
   whose squared distance to each earlier one is not below 25 (`0x4bead8`). Each point comes from `0x4891d0(index)`:
   the index counts through the mesh nodes' points (the model's list `S+0x30` in order), and the point less its
   node's pivot goes through that node's posed matrix (`[0x50d174]+0x2c`), x' = ((z m₆ + y m₃) + x m₀) + m₉, the same
   for y, z' = ((x m₂ + z m₈) + y m₅) + m₁₁. Its colour is the point's, rounded (`fistp`); the level's colour mode
   `[0x50d3b8]` would scale or add to it, but nothing sets the mode but to 0.
2. The order: the highest by y is corner 0 (a later point must be strictly higher to take it), and the one it
   passes, or else the highest of the rest (strictly), corner 1. Of the other two, the one farther from corner 0 in
   x, z (squared, z first) is corner 2, the nearer corner 3. So 2 is below 1 and 3 below 0.
3. `0x488dc0`: the four rest points, and the width = |c0 − c1| (`fsqrt` of ((dz² + dy²) + dx²)).
4. `0x488e40`: the four colours, ORed with `0xff000000`.

A group that yields fewer than 4 points leaves the stack's leftovers in the corners; no kept group of the data does.
On both levels the corners are the square's: width 250 (111.4 for the instances scaled down), colour `0xff626262`
(Level_01) or `0xff323264` (Level_08).

## 4. Each frame: the sway and the batch (`0x488a90`)

`0x488c60`, with the amplitude a = width × 0.13:

- each corner's drawn point = its rest point;
- corners 0 and 1: phase += dt × speed (dt the pool's `[0x55a110]`), less 1 when above 1 (once; a phase of the
  init above 1 comes down by 1 a frame);
- each corner's sway = sin(phase × 6.28) (`fsin`), 0 for 2 and 3;
- each drawn point += R × (a × sway), R the camera's right (`0x55a0dc`).

`0x488ab0` then adds a batch to the renderer's list 4 (blended; `[0x4efea8]+0x450`), as the clouds' ([CLOUD.md](CLOUD.md)
§4): the texture `+0x170`, 6 vertices of 0x18 bytes (xyz, colour, uv), the sort point `+0x18` = the object's `+0xc`.
The triangles are (c0, c1, c2) and (c0, c2, c3), each vertex with its corner's colour. The uv do not come from the
model: u = 0.01 at c0 and c3 and 0.99 at c1 and c2 (the other way with the flip), v = 0.99 at the top (c0, c1) and
0.01 at the bottom.

So the tuft's top leans left and right along the screen, each top corner on its own phase, at about 0.4 cycles a
second, by up to 13 % of its width.

## 5. Message 460 `[obj, a, b, flag]`

The handler `0x4894c0`: `0x488a60(flag == 1)` sets the sync flag; with it corner 1 takes corner 0's phase (the top
then moves as one piece), without it a new rand() / 32767 × 6.28. Then speed = a × 0.01 and amplitude = b × 0.001.
No script sends 460.

## 6. The port

- `src/level/ins.c` keeps the kept UV groups (`InsModel.group`: material, mask, u16 corners) and, for a model with
  one, its points less their pivots with their colours (`InsModel.vpt`).
- `src/sway.c`: the init, message 460, the build (`0x488f40` with `0x4891d0`, `0x488dc0`, `0x488e40`), the step and
  the quad, in the original's float order.
- `src/view.c`: `is_sway` (type 220 when the level is not the Garden), `sway_make` at message 1200, `sways_render`
  after the clouds' (the render loop's slot 3 with 4: the build the first time, then the step by the pool's dt),
  and the quads among the blended list's entries in `draw_particles`, moved along the frame's camera right at the
  draw as the clouds' are. `draw_obj` skips the class's model.
- `--anim-log` gains SWAY (the init: the two phases, the flip, the seed after) and SWAYB (the build: the corners,
  the width, the material, corner 0's colour) lines.

## 7. Checked

- `out/b137/wtr.py` traces the original as raw words: the inits, the builds and each step's record before and after,
  with the pool's dt and the camera's right.
- Level_01, 4 s: the 315 inits (phases, flips and the seed after each) equal the port's; the 27 builds' corners,
  widths and colours are bit-exact; `out/b137/chk.c` replays the 2,944 traced steps through `src/sway.c`: phases,
  sways and drawn points bit-exact. The same 21 objects build in the first frame and 6 in the second, in both.
- Level_08, 4 s: 264 inits, 7 builds and 2,071 steps, the same.
- Matching the inits' seeds needed two draws the port was missing at the load, hidden from step 129's census because
  their helpers were ported for other callers: type 102's init `0x4631a0` runs `0x463690`, whose `0x420010` draws
  once ([NPC.md](NPC.md)); type 150's ctor `0x46d470` inits its glow with `0x48dfc0`, one draw ([TOOLS.md](TOOLS.md) §8).
  With them the blowers' inits of Level_05, 06 and 07 also take the original's seeds (6 of 6, 20 of 20 and 6 of 6;
  before, 3, 16 and 0).
- Shots: the tufts of Level_01 stand upright and lean; Vulkan equals D3D11 pixel for pixel.
- The 60 s logs against step 136: 10 levels byte-equal; Level_01 and 08 gain SWAY and SWAYB lines; on Level_05, 06
  and 07 the rand() stream moves (blinks, her idle picks).

Not traced: the quads on screen against the original's (the drawn points are checked through the harness).
