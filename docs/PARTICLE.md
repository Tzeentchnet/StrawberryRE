# The particle pool and the hurt's stars

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe keeps its particles, how it puts
them into the renderer's lists, and how the hurt's stars (`0x48b690`) use them. Ported in `src/particle.c` (list B,
the stars), with the tick and the draw in `src/view.c` (`--view`). Checked against the original with
`tools/partcmp.py` (§6). Written for ROADMAP Phase 5 (2026-12-07).

## 1. The pool

The pool is one object at `0x55a328`, and `[0x5cd0cc]` points to it (`0x48d600`). LoadLevel clears its four counts
(`0x40679d` → `0x4879b0` → `0x48d610`). It holds four lists. Each list is an array with a count, and a dead entry is
replaced by the last one (`0x48de70(list, i)`, a copy):

| List | Entry | At | Count | Most | Taken by | What |
|---|---|---|---|---|---|---|
| T (0) | 0x58 | `+0` | `+0x70cb0` | 1000 | `0x48dd80` (25 callers) | timers: an update `+0x4c`, one per camera `+0x50`, an end `+0x54`; nothing drawn |
| B (1) | 0x94 | `+0x157c0` | `+0x70cb4` | 1000 | `0x48ddc0` (41 callers) | billboards (§2) |
| V (2) | 0x90 | `+0x399e0` | `+0x70cb8` | — | — | quads drawn through `0x485880` (not read further) |
| M (3) | 0xa4 | `+0x5cc60` | `+0x70cbc` | 500 | `0x48de20` (`0x48eb30`, `0x49c570`) | not read further |

**The frame.** Game::Frame calls `0x487a70` at `0x4032ef`, after the VM's tick and before the HUD's `0x402d10`. It
sets the pool's dt `[0x55a110]` to the game's dt (`[0x50d174]+0x28`), or to 0 when Game`+0x190` bit 3 is set
(paused). It then runs `0x461740`, `0x49c300`, `0x48f8e0`, `0x495e00`, the pool's walk `0x48d700`, `0x461a50` and
`0x492130`. The walk takes each list in turn (the debug lines "Nb Particles T / B / V / M"). For an entry of T, B or V:

- if its age `+4` is below its life `+0`: `+8` = age / life; then its updates (below); then age += dt;
- else its end (T `+0x54`, B `+0x90`, V `+0x68`) and it is taken out, so the walk looks at the same index again.

The updates of a live B entry:

- with a per-camera update `+0x8c`, for each camera i that is on (`0x419f10(i)`, the cameras `0x4d2244`) and in the
  entry's mask `+0x54`: `+0x8c(entry, i)`, then its quad (`0x485450`) and its draw in that camera (`0x486320`);
- else its update `+0x88(entry)`; then, unless `+0x50` is set, its quad (`0x485450`) and its draw in all cameras of
  its mask (`0x486600`).

So the walk both moves the entries and makes the frame's quads.

**`0x48ddc0`** returns the next B entry, or NULL when 1000 are live. It clears only `+4`, `+0x88`, `+0x8c`, `+0x90`,
`+0x18`, `+0x20`, `+0x3c`, `+0x34`, `+0x50` and sets `+0x54` = −1. The other fields keep what the slot's last entry
left there.

## 2. A billboard (list B)

| Offset | Meaning |
|---|---|
| `+0`, `+4`, `+8` | life, age, t = age / life (set before the update) |
| `+0xc` | the centre |
| `+0x1c..+0x1f` | R, G, B, A |
| `+0x20` | the turn, in steps of the 512-step tables (`0x5cc814` cos, `0x5cb804` sin) |
| `+0x24` | the side (with `+0x3c` = 1: `+0x28` across, `+0x2c` up) |
| `+0x30` | a texture record (the common bank's `[0x50ba1c]` + 0x138 n) |
| `+0x34` | the corners' uvs: 0..3 (below), 6 from `+0x40..+0x4c` |
| `+0x38` | the renderer's list (§3) |
| `+0x50` | no quad |
| `+0x54` | the cameras' mask (bit i: camera i) |
| `+0x58`, `+0x64`, `+0x70` | the stars' start, way out and turn direction (§4) |
| `+0x88`, `+0x8c`, `+0x90` | the update, the per-camera update, the end |

**The quad** `0x485450` → `0x486c40`. With h = side / 2, a = `+0x20` & 511 and b = (`+0x20` − 128) & 511:
A = (cos a, sin a) · h and B = (cos b, sin b) · h. Both go through the camera's axes (R, U at `0x55a0dc` for camera 0,
`0x55a034`, `0x55a0ac`, `0x55a07c` for 1..3): P = A.x·R + A.y·U, Q = B.x·R + B.y·U. The corners are v0 = C − P − Q,
v1 = C − P + Q, v2 = C + P + Q and v3 = C + P − Q. Their uvs, by `+0x34`:

| `+0x34` | v0 | v1 | v2 | v3 |
|---|---|---|---|---|
| 0 | (0, 0) | (0, 1) | (1, 1) | (1, 0) |
| 1 | (0, 1) | (0, 0) | (1, 0) | (1, 1) |
| 2 | (1, 0) | (1, 1) | (0, 1) | (0, 0) |
| 3 | (1, 1) | (1, 0) | (0, 0) | (0, 1) |

The colour is D3DCOLOR (B, G, R, A in memory). `0x486600` puts the 6 vertices v0 v1 v2 v0 v2 v3 into an entry of the
renderer's list `+0x38`: entry `+0x10` the texture, `+0x14` the camera's bit, `+0x18` the centre (for the sort),
`+0x24` 100, FVF 0x142 (24 bytes).

## 3. The renderer's lists

The renderer `[0x4efea8]` keeps 32 lists of 64-byte entries at R`+0x464` + 4 k. An entry's `+0xc` is its k.
`0x422e80` links the pending entry (`[R+0x450]`) into its list when the next one is taken (docs/TOOLS.md §9.4).

The instance pass draws lists 3..6. The frame calls `0x425bd0` at `0x40b4dd`, which calls `0x425c00` on R`+0x470`,
with COLOROP 5 (MODULATE). The sort `0x4261b0` puts each list into 256 depth buckets (the entry's `+0x18` against the
camera, `0x426630`; list 3 kept in runs of the same `+8`). Then four blocks draw them:

| List | Block | States | The port's pipeline |
|---|---|---|---|
| 3 | `0x425c94`.. | twice: alpha only with z write (COLORWRITE 8), then blended (SRCALPHA, INVSRCALPHA) | `SKIN_BLEND_ALPHAONLY`, `SKIN_BLEND_ZWRITE_A` (Level_03's faded stars, FADE.md) |
| 4 | `0x425e65`.. | blended, no z write, no cull; DrawPrimitiveUP at `0x425f81` | EFFECT_BLEND |
| 6 | `0x425f9c`.. | blended, z off | — |
| 5 | `0x4260af`.. | added (ONE, ONE); DrawPrimitiveUP at `0x426178` | EFFECT_ADD |

Within a block, an entry's `+0` picks its draw: 5 `0x426bc0`, 7 `0x426650`, 4 `0x4253c0`, 6 `0x425790`, else a plain
triangle list (the particles' 0). Tool 3's HUD quads use list 4 (TOOLS.md §9.4).

**A streak** `0x487330(a, b, colA, colB, tex, width, list, mask)`. Let n = normalize((b − a) × (a − eye)), with the
eye `[0x55a118]`. The quad's corners are a + n·w/2, b + n·w/2, b − n·w/2 and a − n·w/2, with the vertices v0 v1 v2
v0 v2 v5. The colours are colA at a and colB at b; their alpha is copied only for list 4. The uvs are (0, 0), (1, 0),
(1, 1) and (0, 1). The entry is that list's, `+0x18` = a.

## 4. The hurt's stars `0x48b690(at, mask)`

The hurt (`0x453c70`, TOOLS.md §6.2) calls it with her feet `+0x240` + (0, slot 40 × 0.5, 0), that is 85 above her
feet, and her cameras `+0x24`. For each camera i that is on and in the mask:

- **a glow**: life 0.3, at `at`, list 4, common image 0, uvs 0, colour (0x80, 0x80, 0x80, 0x80), mask 1 << i, update
  `0x48ba50`: the side is t·175, and the alpha is fistp((1 − t)·128). With no free entry, that camera gets no stars;
- **8 stars**, k = 0, 64, …, 448: life 0.4, update `0x48b940`, list 4, common image 0, uvs 0, colour (0xff, 0xff,
  0xff), mask 1 << i. Each takes four rand() (`0x41fff0`, rand() / 32767):
  1. `+0x70` = r·2 > 1;
  2. side = r·20 − 5 + 25;
  3. c = cos[_ftol(r·50 + k − 25) & 511];
  4. s = sin[_ftol(r·50 + k − 25) & 511].

  Its way out `+0x64` is normalize(s·U + c·R), in the camera's plane, and its start `+0x58` = at. A star without a
  free entry is skipped.

The star's update `0x48b940`: d = sin[fistp(t·128) & 511]·150, so it flies out to 150 at t = ½ and back by t = 1.
Its centre is start + way·d, and a streak (`0x487330`) runs from its start to it: 10 wide, black to (0x1a, 0x1a,
0x1a), common image 0, list 5 (added). Its alpha is fistp(255 − t·255), and its turn is fistp(t·256), or
fistp(511 − t·256) when `+0x70` is clear.

**The rumble** `0x454b80(a, b)`, called by the hurt right after the stars (with her `+0x224`, `+0x228`), by her
update's long fall (`0x4523d4`, with `+0x234`, `+0x238`) and by `0x47ef92`. In state 2 it does nothing. Otherwise it
calls slot 2 of the pad `[0x559fd8 + 4·+0x180]`, the DirectInput pad that `0x484a70` makes, with vtable `0x4bee94`.
That slot is `0x484ec0`, a bare `ret 8`, so **the PC has no rumble**.

## 5. The port

- `src/particle.c`: list B (`part_take`, `part_frame`), the stars (`part_stars`), their updates, the quad
  (`part_quad`) and the streak (`part_streak`).
- In `src/view.c`:
  - `player_hurt` calls `part_stars` with camera 0's axes from its holder (`cam0_axes`; `--time` runs its ticks before
    any frame);
  - the tick runs `part_frame` with dt 0.01 after the dialog, before the HUD's clocks, as `0x4032ef`;
  - `draw_particles` draws list 4's quads after the models (EFFECT_BLEND, farthest first), then the streaks and list
    5 (EFFECT_ADD);
  - the pool is static (`g_part`) and cleared with the level.
- `--anim-log` writes the STARS and PART lines (§6). The quads are made at draw time from the last tick's state, with
  the frame's camera.

## 6. Checked

`tools/partcmp.py [LEVEL] [--keys ...] [--set-pos T:X,Y,Z]` runs the original under `tools/vmtrace.py` with three
breakpoints:

- on the stars `0x48b690`: their point, the mask and camera 0's axes;
- just after the pool's walk (`0x487abf`): list B, the stars' entries only (updates `0x48ba50`, `0x48b940`);
- after her catch, for `--set-pos`.

The viewer writes the same STARS and PART lines.

Level_02 with tools/swarmcmp.py's run (her feet in volume 484 at 5 s), 16 s, 2026-12-07:

- The original's five bursts (8.34, 8.91, 10.34, 12.34, 14.34) and the viewer's are one tick apart, the same as the
  hurts.
- Each burst is 8 stars and a glow, seen for 0.40 s in both.
- The sides are 20..40. Each way out is within the ±25 steps (17.6°) of k × 45° in camera 0's plane: at most 16.8° in
  the original and 16.3° in the viewer. Camera 0's axes agree to 0.1 in the viewer's own camera.
- The viewer's updates on each of the original's 2461 lines (its t, start and way out) give its centre within 0.023,
  its side within 0.013, its alpha within 1 and its turn within 1.
- The rand() draws are the 32 the hurt already took, so the viewer's other lines are byte-equal to the last build's on
  Level_01–08, MG_02, Garden (30 s), the swarm's run and the NPCs' hurt run.

A screenshot (`--cam` in front of her at 8.45 s) shows the gold stars and their faint streaks about her middle.

## 7. Not ported

- Lists T, V and M, and the other 40 users of `0x48ddc0`:
  - tool 3's glows and sparks (`0x48dfc0`, `0x48f6d0`, TOOLS.md §9.5);
  - the wade's sparkles `0x490350`;
  - the seeds' sparkle;
  - the tools' particles (`0x48a2f0`);
  - the menus' particles (`0x49b710`).
- Cameras 1..3 (the viewer has one).
