# The particle pool, the hurt's stars and tool 3's glows

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe keeps its particles, how it puts
them into the renderer's lists, and how the hurt's stars (`0x48b690`), tool 3's glows, spark and bursts, the
mini-games' wake and motes (§11), the pickups' sparkles and take's burst (§13), the pinwheels' glitter (§19) and the
wade's splashes (§31) use them. Ported in
`src/particle.c` (lists T, B and M, the stars, the spark, the bursts, the wake, the motes, the sparkles),
`src/wand.c` (the glow) and `src/view.c` (the tick and the draw, `--view`). Checked against the original with
`tools/partcmp.py`, `tools/wandpartcmp.py` (§9), `tools/wakecmp.py` (§11.4) and `tools/pickfxcmp.py` (§13.5).
Written for ROADMAP Phase 5 (2026-12-07; §11 2026-12-08; §13 2026-12-09).

## 1. The pool

The pool is one object at `0x55a328`, and `[0x5cd0cc]` points to it (`0x48d600`). LoadLevel clears its four counts
(`0x40679d` → `0x4879b0` → `0x48d610`). It holds four lists. Each list is an array with a count, and a dead entry is
replaced by the last one (`0x48de70(list, i)`, a copy):

| List | Entry | At | Count | Most | Taken by | What |
|---|---|---|---|---|---|---|
| T (0) | 0x58 | `+0` | `+0x70cb0` | 1000 | `0x48dd80` (25 callers) | timers: an update `+0x4c`, one per camera `+0x50`, an end `+0x54`; nothing drawn (§6) |
| B (1) | 0x94 | `+0x157c0` | `+0x70cb4` | 1000 | `0x48ddc0` (41 callers) | billboards (§2) |
| V (2) | 0x90 | `+0x399e0` | `+0x70cb8` | — | — | quads drawn through `0x485880`; nothing adds to it (only the walk, the clear and the removal touch `+0x70cb8`; the power-ups' FX are timers of T, §26) |
| M (3) | 0xa4 | `+0x5cc60` | `+0x70cbc` | 500 | `0x48de20` (`0x48eb30`, `0x49c570`) | quads by their own matrix (§7) |

**The frame.** Game::Frame calls `0x487a70` at `0x4032ef`, after the VM's tick and before the HUD's `0x402d10`. It
sets the pool's dt `[0x55a110]` to the game's dt (`[0x50d174]+0x28`), or to 0 when Game`+0x190` bit 3 is set
(paused). It then runs `0x461740`, `0x49c300`, `0x48f8e0`, `0x495e00`, the pool's walk `0x48d700`, `0x461a50` and
`0x492130`. The walk takes each list in turn (the debug lines "Nb Particles T / B / V / M"). For an entry of T, B or V:

- if its age `+4` is below its life `+0`: `+8` = age / life; then its updates (below); then age += dt;
- else its end (T `+0x54`, B `+0x90`, V `+0x68`) and it is taken out, so the walk looks at the same index again.

Her start after a loss (PLAYER_MOVE.md §14) calls `0x487a50`, which does not empty the pool: `0x48d630` calls each live
entry's `+0x18` in the four lists, and no take sets it (`0x48dd80` and `0x48ddc0` clear it), so every particle lives
on. It then counts `[0x5cafe8]` up and calls `0x4902e0` (sound event 0x61 stopped, the flags `0x5cdab4`, `0x5cdac8`
and `0x5cdac4` of `0x48f8e0` cleared).

`0x48dd80` clears a T entry's `+4`, `+0x4c`, `+0x50`, `+0x54` and `+0x18`; `0x48de20` clears an M entry's `+4`,
`+0x98`, `+0x9c`, `+0xa0`, `+0x18` and `+0x64`. A live M entry gets its update `+0x98`, then, unless `+0x64` is set,
its quad `0x485d50` and its draw `0x4862f0` → `0x422b40`. Both draws (`0x486600`, `0x4862f0`) skip the quad while
`App+0x190` bit `0x40` is set (tool 3's sequence frozen, states 3..7, TOOLS.md §9.2).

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
| `+0x34` | the corners' uvs: 0..3 (below), 6 from the rect `+0x40..+0x4c` (u0, v0, u1, v1) |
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
| 6 | (u0, v0) | (u0, v1) | (u1, v1) | (u1, v0) |

The colour is D3DCOLOR (B, G, R, A in memory). `0x486600` puts the 6 vertices v0 v1 v2 v0 v2 v3 into an entry of the
renderer's list `+0x38`: entry `+0x10` the texture, `+0x14` the camera's bit, `+0x18` the centre (for the sort),
`+0x24` 100, FVF 0x142 (24 bytes).

## 3. The renderer's lists

The renderer `[0x4efea8]` keeps 32 lists of 64-byte entries at R`+0x464` + 4 k. An entry's `+0xc` is its k.
`0x422e80` links the pending entry (`[R+0x450]`) into its list when the next one is taken (docs/TOOLS.md §9.4).

The instance pass draws lists 3..6. The frame calls `0x425bd0` at `0x40b4dd`, which calls `0x425c00` on R`+0x470`,
with COLOROP 5 (MODULATE). The sort `0x4261b0` puts each list into 256 depth buckets (the entry's `+0x18` against the
camera, `0x426630`; list 3 kept in runs of the same `+8`): the same 256 for the four lists, bucket = round(depth × 254
/ (the farthest + 1)), the depth at least 1. The pass walks the buckets from the farthest and in each draws the four
blocks in the order below, so an added quad farther away is under a blended one nearer: a pickup's glow, sorted 200
behind it (§13.2), is under its picture. Until step 189 the port drew all of list 4 and then all of list 5, and the
glow washed the pictures out. `draw_lists` (`src/view.c`) now merges the objects' blocks and the quads:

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

## 5. Tool 3's glow `0x48dfc0`

Each entry of the dream table (TOOLS.md §9.1) has a glow at `+0x10`. Its init `0x48dfc0(obj, a, simple)`, called by
the registration, takes **one rand()**: the phase `+0x9c` = r·512. It sets the clocks `+0xa0`, `+0xa4` to 0, the
pulse `+0xa8` to 0.1, the light `+0xac` to 0, the height `+0xb8` to 30 (type 326 sets 150 through `0x48e680` in
`0x460640`), the base side `+0xbc` to 150, the timer `+0xc0` to 0 and `+0xb5` = simple. `+0xb0` with flag `+0xb4`
forces the light (`0x48e660`, the box locks only). Its quads are a B-shaped struct at `+8`, drawn by
`0x486d90(B, cam, centre)` without a pool entry.

**Its tick** `0x48e080`, from the table's tick (`0x455ed0`; an entry ticks while its object was posed in the last
200 frames, `0x455ede`):

1. Nothing when she has no target here, the light and the forced light are 0 and it is not fading; nothing while
   frozen (`0x455ab0`).
2. The clocks: `+0xa0` += dt, `+0xa4` += dt·0.5, both wrapping at 1.
3. The centre: the object's position + (0, height, 0), moved 50 away from the eye `[0x55a118]` (c − (eye − c) / |eye −
   c| × 50).
4. Dim: pulse target 0.1, speed 80, light target 0. Bright (she targets it, or the timer, counting down, is ≥ 0):
   0.4, 160, 0.6. A forced light replaces the target.
5. The phase += dt·speed, wrapping at 512; the turn is fistp(phase). The pulse moves to its target at 2/s, the light
   at 3/s.
6. The quads:
   - ring, image 44, list 5, rgb fistp(light·128), side (sin[fistp(clk1·512)]·pulse + 1)·base;
   - ring, image 45, the turn negated, by clk2;
   - disc, image 46, list 4, rgb 0x80, alpha fistp(light·255), side 195;
   - when simple and v = light·1.6667 > 0: a sign, image 112, 140 higher, alpha fistp(v·255), side 100, uvs 2, turn
     fistp(sin[fistp(clock·512)]·48.9172) by the game clock `[0x50d174]+0x20`.

The x87 runs at 24 bits, so each `fmul`, `fadd` and `fsub` above rounds to a float: dt·speed, dt·3 and dt·4 (the fade)
round before their sums, and a clock wraps by subtracting from the rounded sum. The port does these steps in float
(step 150; before, dt·3 + light in double put the light 1 ulp off after a few frames).

**The StrawberryBox locks** (type 150, TOOLS.md §8.1) have one at `+0x16c`: the ctor `0x46d470` calls `0x48dfc0(obj, 0,
0)` and `0x48e680(100)` (height 100). The lock's slot 6 `0x46d6c0` runs the base tick, then `0x48e660(0)` (forced light
0, flag set) unless `+0x23c` is set, then the glow's tick and clears `+0x23c`; `0x46d5e0`, when it picks the lock, calls
`0x46d6a0`: `+0x23c` = 1 and `0x48e660(1)`. Her target `+0xbe8` is a wand entry, never a lock, so a lock's glow sleeps
until the box's use picks it (the press, and each frame of the box's last 2 s), its light then rising to 1 at 3 a second
and falling back once no longer picked. Ported in `lock_tick` (`src/view.c`, through `wand_glow_tick`); `--anim-log`
LOCKLIT and LOCKGLOW lines. `out/b150/ltr.py` traces the original raw; on Level_07 (her set beside lock 0x266 at 20 s,
NEXT NEXT USE) all 106 awake states (phase, clocks, pulse, light, forced light, timer) equal the port's under
`--vm-frames`, and the shots show the same rings at the lock.

## 6. The spark `0x48e6c0` (list T)

`0x48e6c0(tip, &obj+0xc, flag, entry)` takes a T entry with life = distance·0.00125 and returns that life as the
flight (0 when the list is full); its end sets the flag, which converts (TOOLS.md §9.1). Its update `0x48e760`, with
d = target − start:

- the angle += dt·50, wrapping at 6.28;
- V = normalize(dz, 0, −dx), W = normalize(d × V);
- P = start + d·t + W·45 cos(angle) + V·45 sin(angle) + W·150 sin(3.14 t): a corkscrew on an arc;
- every 0.015 s a sparkle at P (image 66, side 50, list 5, life 1);
- every 0.05 s a glow at start + d·t + W·150 sin(3.14 t) (image 15, side 70).

Both use the update `0x48ead0`: side += 60 dt, v = fistp((1 − t)·255), rgb = v >> 1 in list 5, else alpha = v. Each
takes rand() % 512 (`0x41ffc0`), throws it away and sets the turn to 256.

## 7. The bursts `0x48f6d0` (lists B and M)

At the conversion (`0x455de0`), `0x48f6d0(entry)` takes the object's position (+100 in y when a = 2) and calls
`0x48eb30(at, a == 0, simple)`. When simple it also adds a T entry of 0.4 s whose end (`0x48f770`) calls
`0x48eb30(at, 0, 1)`. `0x48eb30(at, A, B)` has two paths. `0x41b850` only registers debug tweaks, so their static
values are the ones used.

**Petals** (A and B clear): 20, i = 0..19, odd ones in list M (image 13, update `0x48f2d0`), even ones in list B
(image 12, update `0x48f590`). Each: side 100, colour (80, 80, 80, 0), life 0.8, age −((r·0.02 + 0.02)·i), then
φ = r·π, ω = r·5.5 + 0.5 and R = r·250 in that order; an M petal first takes three r·π for its matrix
rotY · rotX · rotZ. With s = age·1.25, a petal is at (0, 200 s − 30, s R + 50) turned about y by θ = s ω π + φ
(through the quaternion matrix `0x40f660`) from `at`; its alpha is 255, then _ftol((1 − (s − 0.6 s + 0.6))·255)
once s > 0.6. An M petal also turns: rows 1 and 2 by s / 6, then M · Ry(0.5 cos[n] + (φ + ωπ) dt / 0.8). Its quad
`0x485d50` uses its matrix `+0x40`'s rows 0 and 1 as N0, N1 (turned by rotZ(`+0x20`) first when that is not 0):
v0 = C − hN0 + hN1, v1 = C − hN0 − hN1, v2 = C + hN0 − hN1, v3 = C + hN0 + hN1, uvs as list B's.

**Smoke** (otherwise):

- 25 of image 14, or with B 20 of image 82 by uvs 6, the rect of her outfit's index (table `0x4ce0e4`; outfit + 1
  = 0..5 → 0, 5, 1, 2, 4, 3): life 0.8, list 4, side 50, update `0x48f150` (speed 200, growth 100, colour halved).
  Each takes rand() % 512 and four r for its way (2r − 1, 0.7 r overwritten by 1.5 r, 2r − 1), normalized; it
  starts at `at` + way·30;
- 20 of image 11: life 1.1, list 5, side 20, update `0x48f210` (speed 250, growth 30, colour not halved). Each takes
  rand() % 512, three r for its way and one for its start, `at` + way·(55 r + 5).

So a direct use (a = 0, not simple) gives petals, and a sequence's object (a = 0, simple) gives image 82's smoke
with image 11's, then the same again 0.4 s later.

## 8. The port

- `src/particle.c`: lists T, B and M (`part_frame`), the stars (`part_stars`), the spark (`part_spark`), the bursts
  (`part_burst`, `part_convert`), their updates, the quads (`part_quad`, `part_mquad`) and the streak
  (`part_streak`). The pool's host (`PartHost`) gives the bursts the object's position, her outfit and the common
  bank's image width.
- `src/wand.c`: the glow's fields in `WandObj`, its init in `wand_add` (the one rand()) and its tick (`sub_tick`),
  which hands its quads to the view (`WandHost.glow`); the spark's flight from `part_spark`; `posed_at` for the
  200-frame window.
- In `src/view.c`:
  - `player_hurt` calls `part_stars` with camera 0's axes from its holder (`cam0_axes`; `--time` runs its ticks before
    any frame);
  - the tick runs `part_frame` with dt 0.01 after the dialog, before the HUD's clocks, as `0x4032ef`;
  - `draw_particles` draws list 4's quads (lists B and M and the glows) after the models (EFFECT_BLEND, farthest
    first), then the streaks and list 5 (EFFECT_ADD); none of the pool's while tool 3's sequence is frozen;
  - the pool is static (`g_part`) and cleared with the level.
- `--anim-log` writes the STARS, PARTT, PART, PARTM, GLOW and GLOWQ lines (§9). The quads are made at draw time from the last tick's state, with
  the frame's camera.

## 9. Checked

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

**Tool 3.** `tools/wandpartcmp.py --run bush|seq` runs tools/wandcmp.py's two Level_07 runs (TOOLS.md §9.6) with two
more breakpoints: the glow's state at the use (the table entry's `+0x10`, GLOW lines) with its quads from the
renderer's lists 4 and 5 and the pending entry (images 44, 45, 46, 112: GLOWQ), and just after the walk lists T, B
(updates other than the stars') and M (PARTT, PART, PARTM). The viewer writes the same lines. 2026-12-07:

- **bush** (a direct use): the glows' light and pulse per object within 0.04 (median 0), their quads' centres a
  median 0 apart; the spark at 7.10 in both, life 0.162 / 0.186 (from the wand's tip, TOOLS.md §9.6); the petals,
  10 in B and 10 in M, at 7.28 / 7.29 from the same point. The viewer's model on the original's lines (age = t·0.8)
  gives the B petals within 0.22 and the M petals within 0.15; the M matrices stay orthonormal; the fades within 1.
- **seq** (object 59, simple): the glow's light within 0.015 and pulse within 0.01 over 851 ticks, and it ends at
  15.42 in both; its quads' centres within 0.77, sides within 6.5, alphas within 7. The smoke, 20 of image 82 and
  20 of image 11, at 14.97 / 14.96 and again at 15.37 in both; the sides within 0.006, the burst point within 0.031.
- The registration's rand() moves every later draw, so against the last build the viewer's rand()-driven lines
  differ (FRAND, FACE, SPLAY, SQUEUE, PICK, the swarm, the keys' shuffle), but not its POS, CAM or NPC lines; Garden
  is unchanged. A build without that rand() is byte-equal to the last build's on Level_01–08, MG_02, Garden and
  the swarm's run, and in the wand runs differs only after the spark's and the bursts' draws. The sequence's timeline
  is unchanged, and the keys drawn are now the original's (1 0 1 0).

## 10. Not ported

- Cameras 1..3 (the viewer has one).

Not used by the original: list V (§1: no code adds an entry), and 1512's list-B mode (§24: all nine sends carry
flag 1, and no code sends 1512). The dashboard's particles (`0x494190`, `0x4943a0`) are HUD.md §8 (step 118),
`0x49c570` is §24 (step 144), the menus' particles `0x49b710` HUD.md §8.1 (step 165).

## 11. The mini-games' wake and motes

Both read what the ride (MINIGAME.md §1.2) leaves each frame. At `0x47f29b`, after her animation request, the ride
copies her new facing (the turned, normalized direction) to `[0x559aa0]` and her point on the trajectory `+0xa80` to
`[0x559ac0]`, on every mini-game. The pool's statics keep them between frames.

### 11.1 The wake `0x49b930(her, v)` (MG_01 and MG_06)

The ride calls it at `0x47f304` when the level is MG_01 or MG_06 (App`+0x3f0` 1 or 12), with v = her new facing ×
the frame's speed (after a fork's forced speed).

1. The clock `[0x5ceb30]` −= the game's dt.
2. It asks her model for markers 0 and 1 (`0x4372c0(0, out, 0)` and `(0, out, 1)`: mask 0 matches any marker node,
   FORMAT_INS.md §2.1). Without both it prints "No vector in the boat for the FX" and stops. Otherwise each marker's
   first point, posed, goes to `0x5ceb18` and `0x5ceb24`.
3. When the clock is at or below 0, it is set to 0.5. One billboard is thrown (`0x49b7c0`) from the point the toggle
   `[0x4d23d0]` picks (set: `0x5ceb18`, clear: `0x5ceb24`), and the toggle is flipped. The toggle starts at 1; the
   clock, toggle and points are statics that no level load resets.

**The billboard** `0x49b7c0(&point, &v)`: life 1, update `0x49b8b0`, common image 8 (`+0x9c0`), list 4, uvs 0, turn
rand() % 512 (its one draw), side 0, white. `+0x58` keeps the pointer to the static point, and `+0x5c` holds v,
normalized when its length is above 0.

**Its update** `0x49b8b0`, with t = age / life in the x87's precision:

- centre = the point as the statics hold it now + t × −200 × `+0x5c`, then + t × 100 in y. So it follows the boat's
  marker, drifts 200 behind and rises 100 over its second;
- side = (t + 0.25) × 64;
- alpha = _ftol((1 − t) × 255).

On a 100 Hz tick the clock needs 51 ticks to go from 0.5 to 0 or below (0.5 − 50 × 0.01 in floats is 1.9e−7). The
original counts each rendered frame's dt, so its period is 0.5 s plus part of a frame.

### 11.2 Type 8, the motes (MG_01 and MG_06)

Type 8 (12 instances in the scripts, vtable `0x4be858`, ctor `0x46e420`, size 0x180) has no model of its own. The ctor
sets `+0x174` = `[0x559acc]` and increments that count; the dtor `0x46e4e0` sets the count back to 0. Slot 1
(`0x46e520`) clears the phase `+0x16c` and slot 2 (`0x46e530`) the clock `+0x170`.

**Its tick** (slot 6, `0x46e980`), from the objects' walk `0x402990` after her update:

1. The clock `+0x170` −= the pool's dt `[0x55a110]`.
2. When it is at or below 0: the phase `+0x16c` += 0.1416, then rand() % 2. If that is non-zero, a mote
   (`0x46e540`), else a glow (`0x46e770`). The clock is then set to 0.25.

| | The mote `0x46e540` | The glow `0x46e770` |
|---|---|---|
| life | 7.5 | 7.5 |
| image | 4 + rand() % 3 (`0x41ffd0(0, 3)`) | 7 (`+0x888`) |
| list | 4 | 5 (added) |
| turn | rand() % 512 | rand() % 512 |
| side | r × 256 + 192 | (r × 128 + 192) × 2 |
| colour | (0x80, 0x80, 0x80), alpha 0 | 0 |
| update | `0x46e600` | `0x46e810` |

Here r is rand() / 32767 (`0x41fff0`). That is 3 draws for a glow and 4 for a mote, besides the tick's %2. Both
set `+0x58` = `+0x174` × 6.2832 / `[0x559acc]` + the phase (fild, fidiv) and `+0x5c` = `+0x174`.

**Their update** (`0x46e600`, `0x46e810`), with F = `[0x559aa0]` and P = `[0x559ac0]`:

- d = (1 − age × 0.2) × 4000, stored as a float. The mote starts 4000 ahead of her point, passes her at 5 s and is
  2000 behind at the end;
- centre = P + F × d;
- a = `+0x58` × 0.5, and the quaternion (sin a · F, cos a) goes through `0x40f660`;
- the turn += _ftol(the pool's dt × 250), or × 125 for the glow;
- u = 1 − d × 0.00025 and w = (1 − u) × 525 + 700, so the radius is 1225 far ahead, 700 at her and 437 behind;
- `+0x58` += the pool's dt × 0.31416;
- centre += w × row 1 of the matrix (its elements 3, 4, 5). Each mote circles her path in a tunnel that narrows as
  it comes;
- the mote's alpha = _ftol(min(u × 383, 255) × 0.75); the glow's grey (R = G = B) = _ftol(min(u × 92, 92)).

### 11.3 The port

- `src/ride.c` keeps `fx_dir` and `fx_pt` (`0x47f29b`) and calls the host's `wake` on MG_01 and MG_06.
- `src/particle.c` has `part_wake` (the clock, toggle and points as statics or in the pool, which `part_clear` does
  not reset) with its update `wake`, and `part_mote_tick` with its update `mote`.
- In `src/view.c`:
  - `mh_wake` takes her model's markers 0 and 1 (`obj_marker_pt`, posed now);
  - `ride_tick` copies the ride's two vectors into the pool;
  - the tick runs type 8's slot 6 for each type 8 object, in slot order, after `class_tick` (her update);
  - message 1200 numbers the type 8 objects (`World.nmote`).
- `--anim-log` writes WAKE, MOTE and FX lines, and the PART lines of updates 7 (the wake: `dir`), 8 and 9 (the mote and
  the glow: `phase`).

### 11.4 Checked

`tools/wakecmp.py LEVEL` runs the original under `tools/vmtrace.py`'s level warp with breakpoints:

- in `0x49b930` once both points are read (WAKE), and on its "No vector" branch;
- after either spawn in `0x46e980` (MOTE: slot, `+0x174`, the count, the phase and the CRT's holdrand `0x4d2470`);
- just after the pool's walk (FX: the ride's vectors and the pool's dt, then PART lines of updates `0x49b8b0`,
  `0x46e600` and `0x46e810`).

It compares them with the viewer's lines. The draws are counted from holdrand back to the level's srand(1). The
results, 2026-12-08 (20 s each):

- **MG_01.** The wake runs on every frame of the ride in both, never without its points. Her boat's two points
  from her `+0xc` agree within 2.1 (median 1.4), and their spacing within 0.002. 39 spawns after the first in both.
  The original's period is 50–51 ticks (its frame clock), the viewer's 51. The original's particles fit the update
  above within 0.014 and the viewer's within 0.007; size and alpha are within 1 in both.
- **MG_06.** The same, with the points a median of 1.4 apart. 36 of 1905 ticks are more than 5 apart, up to 55,
  all in the crash's animation at 19.0–19.2 s, which starts a tick apart. Type 8: the same six objects (slots 2–7, `+0x174` 0–5, count 6) in both. The spawns
  come every 25.7 ticks in the original (468) and every 25 in the viewer (480). Each of the 274,686 / 294,750 particle
  lines fits the update within 0.078 / 0.080, with alpha within 1.
- **Not in step.** The original draws rand() about once a tick there: 1985 draws by the crash at 18.86 s. The viewer
  had 83 with the wake alone, and has 1565 by 18.0 s with the motes. The wake and the motes run on the frame's dt, so their spawns, and
  so the draws, follow the original's frame rate. The ported rand() users cannot put the stream in step with a 100 Hz
  tick. The crash seeds' directions (COLLECT.md §3.2) therefore still differ. `tools/randcount.py LEVEL` lists the
  original's rand() callers. On MG_06 over 19 s: type 8 1830 draws, the seeds' sparkle `0x495270` 96, the pickup burst
  `0x4954f0` 150, `0x494230` 70, tool 4's controller (`0x48b130`, `0x48b220`) 100, the wake 37, the ambience 6.
- The viewer's logs are byte-equal to the last build's on Level_01–08, MG_02 and Garden (60 s). MG_03 and MG_05
  differ only by the new FX lines (they have no type 8 object and no wake). MG_01 and MG_06 change from their first
  tick.

A screenshot of MG_01 at 12 s shows the motes (the gold stars and glows of images 4–7) around the boat.

## 12. The camera shake's timer (list T)

`0x489570(cam, T, amp)` and `0x489530(cam, T, amp)` (messages 1058 and 1057, and MG_05's crash) take an entry of
list T with the life T, the camera in `+0x1c` and the update `0x4895d0`, then set that camera's shake
([CAMERA.md](CAMERA.md) §4.4). With the list full they return before setting it. The update calls
`0x40dbf0(cam, [0x55a110])`, which leaves the pool's dt in the scripts' holder of that camera; the holder's next
frame adds it to the shake's clock. The entry has no end function.

- **Ported.** `src/particle.c` (`part_shake`, the `PART_T_SHAKE` update, the host's `shake`); the PARTT lines show
  the timer as fn 3.
- **Checked** with `tools/camcmp.py` (CAMERA.md §8).

## 13. The pickups' sparkles and the take's burst

The seeds (type 20) and the energy pickups (types 21 and 23, [COLLECT.md](COLLECT.md) §1, §4) use the pool in three
ways. Their slot 6 runs the sphere tick `0x466390`, which sets `+0x174` while the camera `[0x4efea8]` sees the
pickup, and keeps the last frame's value in `+0x175`.

### 13.1 The sparkles `0x495270(at, seed)` / `0x495bf0(at, pickup)`

Slot 6 throws them on the frame `+0x174` becomes set, and a seed she drops gets them at once (COLLECT.md §3.1, §3.2).
Each throw takes three particles of list B, one for each k = 0, 0xaa, 0x154:

| | The seed's `0x495270` | The energy pickup's `0x495bf0` |
|---|---|---|
| life | 1, held at age 0 by the update | 1, the same |
| image | 11 (common `+0xd68`) | 81 (`+0x62b8`) |
| list | 5 | 5 |
| turn | rand() % 512 (`0x41ffc0(0x200)`, its one draw) | the same |
| side | 100 | 100 |
| colour | grey 0x80, alpha 0xff | the same |
| `+0x58` / `+0x5c` / `+0x60` / `+0x64` | the seed / k / 35 / at | the pickup / k / 55 / at |
| update | `0x495350` | `0x495b20` |

**Their update** sets the age back to 0 (so it never ends), adds the pool's dt × 400 (`0x4bd478`) to the phase
`+0x5c`, and puts the centre at c + (sin[k] × r, 0, cos[k] × r), with k = fistp(phase) & 0x1ff on the 512-step
tables `0x5cb804` / `0x5cc814`. The seed's c is the seed's own `+0xc` in that frame (`[+0x58]+0xc`), so the sparkles
follow it. The energy pickup's c is the at it kept, `+0x64`. The grey is 0 while `App+0x190` has bit 0x40 (tool 3's
sequence), else 0x80. When the owner's `+0x174` is clear, the life becomes 0.3 and the update the fade
(`0x495430` / `0x495a70`). The fade still turns them about c. Its grey is _ftol((1 − age × 3.3333) × 128), where the
age is the one before the walk adds dt.

The walk `0x402990` runs slot 6 only for the objects of the frame's list (`gel+0x44`, next `+0x2c`), in that list's
order. A pickup that leaves the list keeps its `+0x174` and `+0x175`. So its sparkles go on turning out of sight, and
when it comes back still in view it throws no new ones.

### 13.2 The glow `0x495090(at, a)` / `0x495860(at, a, flag)`

While `+0x174` is set, slot 6 also makes the pickup's two quads for the frame through `0x486d90`, with
a = 1 − `+0x78` (the fade). Kind 0 is a seed. Kind 1 is an energy pickup with the flag, and kind 2 is one without it.

- The glow: image 9 / 49, list 5, side 230, grey fistp(a × 255). It is sorted by the point at pushed 200 away from
  the eye.
- The picture: image 47 / 48 / 55, list 4, side 55 / 90, grey 0x80, alpha the same fistp(a × 255).

The energy pickups' two quads are turned by 256 steps. None are made in tool 3's sequence.

### 13.3 The take's burst `0x4954f0(at, id)`

A seed taken calls it with 0x1000b at `0x465501` (COLLECT.md §3). An energy pickup taken calls it with 0x10051,
through `0x495cd0` at `0x46608f`. Ten particles of list B, i = 0..9:

- life 0.4 + w, where the wait w = r × 0.3 (`+0x84`). The image is id & 0xffff (11 or 81), on list 5, side 100, black;
- the turn is rand() % 512, the speed `+0x64` = 1 + r × 0.5, and the start angle `+0x60` = i × 1.3. That is three
  draws per particle, with r = rand() / 32767;
- `+0x70` = at, `+0x68` = 100, `+0x6c` = 10, `+0x7c` = −30, `+0x80` = 100;
- `+0x58` = 1 (waiting). `+0x5c` = 1 (a seed) or 2 (an energy pickup) on particle 0, else 0.

**Its update** `0x495620`. While the age is below w, it stays black and waiting. After that, with
u = (age − w) × 2.5 (`0x4bf064`):

- grey = _ftol((1 − u) × 128);
- the centre = at + the turn about y by θ = i × 1.3 − 4u × speed (the quaternion (0, sin θ/2, 0, cos θ/2) through
  `0x40f660`) of (0, 100u − 30, 100(1 − u) + 10). So the ten close in from a ring of 110 to one of 10 while they rise
  from 30 below at to 70 above it.

Once u ≥ 0.2 (`0x4bbde4`), particle 0 projects her `+0xc` + 100 up onto camera 0's screen (`0x40c270`, `0x413790`).
With that point and its distance from the eye `[0x55a118]` it starts the dashboard's particle: `0x494190` for a seed,
`0x4943a0` for an energy pickup. That particle flies to the panel (HUD.md §8). Then `+0x5c` = 0.

### 13.4 The port

- `src/particle.c`: `part_orbit` and its update `orbit` (both kinds, the fade included), `part_pickburst` and its
  update `pickburst`, `part_pick_glow` (the two quads). The pool's host gives `obj_seen` (the owner's `+0x174`),
  `frozen` (tool 3's sequence) and `launch`.
- `src/view.c`:
  - `pick_fx_tick` is the pickups' part of slot 6. It ticks the frame's listed objects in the list's order
    (`obj_list`), or every attached one before the first list (the ticks `--time` runs ahead). It skips an energy
    pickup while its clock runs (`0x465f77`);
  - `pickup` throws the take's burst; the seeds she drops throw their sparkles;
  - `ph_launch` projects her point for the dashboard;
  - `draw_particles` draws the glow quads (`g_pickq`) with the pool's lists.
- `--anim-log` writes PSEEN, PORB (with the CRT's holdrand before the throw), PBURST (the same), DASH, and the PART
  lines of fn 10 (a sparkle: owner, phase, r, org), 11 (its fade) and 12 (the burst: org, phi, om, delay, launch).

### 13.5 Checked

`tools/pickfxcmp.py [LEVEL] [--set-pos T:X,Y,Z] [--watch SLOTS] [--list-at S,..]` runs the original under `tools/vmtrace.py`'s level
warp. It sets breakpoints on the three throws (PORB, PBURST), at the launch (`0x495781`: DASH), after her catch
(`--set-pos`), and just after the pool's walk (`0x487abf`). After the walk it logs the PART lines of the five updates,
the pool's dt, the eye of `[0x4efea8]`, and for the watched slots `+0x174` (PSEEN) and their place on the frame's list
(PLIST). `--list-at` logs the whole list on both sides (OLIST: slot and sector in the list's order, the original's at
its first walk from S, the viewer's as its tick at S built it). It then runs the viewer with the same `--set-pos`.
Each line is checked against its update's closed form. Results, 2026-12-09:

- **Level_01, her feet on seed 2181 at 46 s**, after the intro's cut-scene (56 s): the same four seeds throw their
  sparkles at 46.00 in both, in the same order since 2026-12-09 (2182, 2181, 1129, 1095: her query in the frame of
  the move relinks them, FORMAT_INS.md §9; the viewer threw them 2181, 2182, 1095, 1129 before), the burst is at
  46.01 at the same point, and the launch is
  kind 1 in both. The sparkles' centres are within 0.009 of the closed form in both, the fades within 0.009 with
  grey within 1. The bursts are within 0.113 / 0.079 with grey within 1, all with the turn's sense negative. Seeds 2181
  and 2182 come into view in the cut-scene at 12.13–12.14 / 12.04 s and leave it at 14.95 / 14.86 and 13.86 / 13.77:
  the cinematic camera cuts 9 ticks later in the original.
- **Level_02, her feet at (149240, 2950, 62197) at 5 s** (`tools/seedcmp.py`'s place), 14 s: the same 16 throws in
  both, 13 of them at the teleport. Energy pickup 1385: its burst at 9.23 / 9.24 (image 81, the same point), launch kind 2, back with
  its sparkles at 13.23 / 13.24 (the 4 s clock). Seed 503 leaves the original's list at the teleport, so its
  sparkles turn on to the end, while the viewer, whose list still holds it in the tick that moves her, fades them
  at once. The original's
  extra throw (energy pickup 910 at 8.35 s, in the swarm's hurt) and the viewer's clear of 1385 at 13.35 s are the
  follow camera's gap there: the eye is about 80 apart, at the edge of the view.
- **The launch** comes when particle 0's wait + 0.08 s has passed: 12 / 23 ticks after the burst on Level_01 (waits
  0.030 / 0.149) and 14 / 24 on Level_02 (0.060 / 0.155).
- **The CRT's draws** are not in step: 12,232 in the original by Level_01's 46 s against 862 in the viewer.
- **The order of the throws** is the frame's list's. Since `--time`'s ticks build the list (`tick_list`, the
  head insertion of `0x4147b0`), Level_02's 14 at the teleport come in the original's order (1554, 1555, 1556, 1385,
  1565, 1557 .. 1564), and Level_01's two in the cut-scene too (2181, 2182 at 12.13 / 12.04 s). At 46.00 the original
  throws 2182, 2181, 1129, 1095 and the viewer 2181, 2182, 1095, 1129: each sector's own order differs
  ([FORMAT_INS.md](FORMAT_INS.md), the sector lists' order). The lists hold the same objects on Level_01 at 5 and
  46 s, but for five cameras of the `.ins` the original attaches too (slots 1811, 2286, 2287, 2293, 2294; inert,
  [FORMAT_INS.md](FORMAT_INS.md) §9), and
  their sectors come in the same order.
- The viewer's logs (60 s) were byte-equal to the last build's on Level_01–08, MG_01–06 and Garden, apart from the
  new `seed=` of the PORB and PBURST lines. With the lists in `--time` (step 90) MG_03 throws 148 times in 60 s
  (174 before) and MG_05 208 (369): a pickup that leaves the list keeps `+0x174`.
- The glow quads (§13.2): since step 189 the same picture over the same glow in shots of both next to seeds, energy
  pickups, a power-up and a key (Level_02, 04, 07).
- `+0x174` is the camera's view at 4:3 in the original. In a wider window the port widens the test with the picture
  (`view_aspect`, step 189); before, the pickups at the sides of a wide window were not drawn.
- The splashes (§31) and blots (§33) on the screen are sized in pixels; above 768 lines the port scales them
  (`fx_screen`, step 194, [HUD.md](HUD.md) §11).

## 14. The loss's fade (list T)

Type 210's fade (PLAYER_MOVE.md §14.1) starts its particles in the first frame of the fade's first half, one call
for each of its three objects: `0x490d40(&obj+0xc, way, life, period, blife, spread, dist, n)` from `0x45c434`, with
way (0, 1, 0) for objects 0 and 2 and (0, −1, 0) for object 1, life = blife = half the fade's length (1 s), period
0.2, spread 0.2618 (15 degrees), dist 300 and n 3.

- **`0x490d40`** takes n T entries (`0x48dd80`): life `+0`, the update `+0x4c` = `0x490df0`, the object's `+0xc`
  pointer at `+0x1c`, way at `+0x20`, period `+0x30`, clock `+0x34` = 0, blife `+0x38`, dist `+0x40`, and the turn
  `+0x3c` = i × spread / (n − 1) − spread × 0.5 (−0.1309, 0, 0.1309).
- **`0x490df0`**, the timer's update: clock −= the pool's dt; at 0 or below clock = period and a billboard
  (`0x48ddc0`): life = blife, list 5 (added), uv 0, side 100, image 51 (the common bank's `+0x3e28`), the turn
  `+0x20` = `0x41ffd0(0, 0x200)` (one rand()), white (`0xffffffff`), the update `+0x88` = `0x490ea0`, and from the
  timer the object's pointer `+0x58`, way `+0x5c`, turn `+0x70` and dist `+0x74`. So each timer drops one at once and
  then every 0.2 s: 45 in the fade (9 every 0.2 s).
- **`0x490ea0`**, the billboard's update: t = age / life; grey (R = G = B) = _ftol((1 − t) × 255); w = row 2 of
  `0x40f660`'s matrix of (0, sin h, 0, cos h), h = turn × 0.5, times t × dist; F = `0x489640`(way); the position =
  ((F₆ w.z + F₃ w.y) + F₀ w.x, …) + the object's `+0xc` of the frame. `0x489640` makes a frame whose row 2 is v: near
  the vertical (|v.x|, |v.z| < 0.001) A = (0, v.z, −v.y) normalized and the rows (A × v, A, v), else A = (v.z, 0,
  −v.x) normalized and the rows (A, v × A, v). For the fade's ways the billboards fly 300 straight up (or down for
  object 1) in the world, fanned ±7.5 degrees in x, from the object as it moves.

**The port**: `src/particle.c` `part_lossfade`, the timer `lossfade_t` (`PART_T_LOSSFADE`), the billboard `lossfade`
(`PART_LOSSFADE`, its `phi`, `pr` and `dir` the turn, dist and way), `way_frame` (`0x489640`) and `quat_matf`
(`0x40f660` in floats), all in floats. `--anim-log` PART lines with `owner=`, `turn=` and `way=`.

**Checked** (`out/b121/lftr.py`, the original's run with her moved into Level_03's pit at 4 s: the spawns at
`0x490e5b` and each update's end `0x490fb9`): a harness that runs the port's `lossfade` on the original's inputs (age,
life, turn, way, the object's place of the frame) gives the same position and grey, bit for bit, in all 3,510 updates
of the 8 s run. The original drops its 45 in five bursts of 9 at VM times 429, 450, 470, 490 and 511, the port at 429,
449, 470, 491 and 511 (its loss is a frame earlier, PLAYER_MOVE.md §14.1), and they live on through the respawn
(above).

## 15. The gas jets' puffs (list T)

Type 280's puffs are entries of list T (`0x48dd80`) whose update `0x460f00` moves them and writes their quad into
the jet's own batch (`0x461740` before the walk, `0x4875e0`, `0x461a50` after it): [GASJET.md](GASJET.md) §4–§6.
Ported since step 123 (`PART_T_JET`); the trace check there covers 7,591 updates bit for bit.

## 16. The bonus collectors' sparkles (lists B and T)

Type 22 (COLLECT.md §6) has two effects.

**While it is in view and not taken**, `0x494bb0` on its FX (`+0x17c`: the clock +0, the turn +8). Nothing while
App+0x190 bit 0x40 is set (tool 3's sequence). The clock goes down by the game's dt `[0x55a110]` and the turn up by
dt × 512 (`0x4bd4ac`), less 512 once it is not below it. When the clock is out (≤ 0) it is 0.03 and two sparkles
start. d = the object's `+0xc` − the camera's eye `[0x55a118]`; v = (−dz, 0, dx) normalized (`0x40e8a0`:
r = 1 / √((x² + y²) + z²)); u = (v.z dy − v.y dz, dz v.x − v.z dx, v.y dx − dy v.x) normalized. For b = 0, 256:
i = (`fistp`(turn) + b) & 511, the sparkle at `+0xc` + cos[i] · 60 · v, then + sin[i] · 60 · u (each component
c · v + p, in that order). Each sparkle (`0x48ddc0`): size = rand01 · 20 + 50, then × 0.4; image 67 when
`rand() % 3` > 0, else 16 (the common bank's `+0x51a8` / `+0x1380`); added (kind 5), uv 0, a turn of `rand() % 512`,
life 0.45, grey 0x80, alpha 0xff. Its update `0x494e20`: grey = `fistp`((1 − t) · 128), size += dt · 20.

**The take's**, `0x494e70` at the crossing of 0.5625: a timer of list T (0.5 s, `+0x1c` = 0, at the object's `+0xc`)
whose update `0x494eb0` takes dt from `+0x1c`. When it is out (≤ 0) it adds 0.07 and starts one sparkle as above,
1.5 × the size, life 0.5, at the timer's point less 60 × the unit way to the eye (d = eye − p; l = √((dz² + dy²) +
dx²), d / l when l > 0). Its update `0x495030`: c = t below 0.5, else 1 − t; grey = `fistp`((c + c) · 128), size +=
dt · 20.

**The tables.** The 512-step tables `0x5cc814` (cos) and `0x5cb804` (sin) that `0x4895f0` fills hold
cos / sin of i × `0x4bef94` with the product rounded to a float (PC24): the original's 1,024 entries, read from its
memory (`out/b124/tabtr.py`), all equal that, where the port had kept the product in double (299 cosines and 288
sines one step off). Fixed in `src/hud.c` (step 124); the orbits of §13 move by 0.01 in the 60 s logs.

**Ported** (step 124): `part_key_fx`, `part_key_take`, `PART_KEY`, `PART_KEY_TAKE` and `PART_T_KEY` in
`src/particle.c`; the camera's eye through the host's `eye`. **Checked**: `out/b124/ktr.py` traces the original's
calls (clock, turn, dt, the object, the eye, the rand() values, the sparkles); `out/b124/chk.c` replays them through
the port: on Level_03 (her feet on collector 164 at 17 s, 19 s) 78 calls, 56 sparkles and 40 timer steps with 8
sparkles, all bit-exact. The FX `0x494770` of the lock's fill and of its state 3 (HUD.md §7) is §27 (step 148).

## 17. The Town's glows (list B)

MG_02's bonuses (type 70, TOWN.md §2) start a glow at each icon every 0.2 s (`0x4921a0`): a list-B particle of image
16, kind 5, life 0.7, alpha 0xff, turn `rand() % 512`, at the icon with its size (200). Its update `0x492250`: grey =
`fistp`(50 · 2t) up to t = 0.5, then `fistp`(50 · (1 − 2(t − 0.5))). Ported in step 125: `spr_mark_glow`
(`src/sprite.c`) and `PART_SPR_GLOW` (`src/particle.c`). The bonuses' icons, shadows and flashes are the sprite
module's own quads, not the pool's (TOWN.md §4).

## 18. The blowers' leaves (not the pool's)

Type 170's FX "WindyLeaf" (`0x498e40..0x499840`) keeps its 20 records of 0xa4 bytes (list M's layout) in the blower
itself, not in the pool: its init `0x498e80` (5 or 7 rand() a leaf), its step `0x499180` from the blower's tick with
the game's dt `[0x55a110]`, and the stop `0x499840`. Mode 0 draws them as quads turned by their own matrix
(`0x485d50` into `0x55a120`, `0x486320(0)`), mode 1 as billboards (`0x486d90`). Ported in step 127:
`part_wind_init`, `part_wind_tick`, `part_wind_stop` (`src/particle.c`); [WIND.md](WIND.md) §4.

## 19. The pinwheels' glitter (lists T and B)

Type 240's FX `0x490fc0` ([PINWHEEL.md](PINWHEEL.md) §2) is a timer of list T held while its object's `+0x174` is
set. Every 0.05 s it throws one billboard of list B from each of the model's markers with bit 1 (one rand() % 512
each, the turn). Near the eye (within 2,449.5) they are image 51, added, flying 100 out along the marker's way in
0.3 s, growing from 50 to 120 and fading (`0x491400`). Farther, one round of image 57, side 160, 40 out, turned by
the way's slope, held at age 0 while the object stays far and seen (`0x4912a0`). Ported in step 128: `part_spin`,
`PART_T_SPIN`, `PART_SPIN_NEAR`, `PART_SPIN_FAR` (`src/particle.c`); the host's `obj_d2` and `marker1`.

## 20. Tool 4's butterflies' sparkles (list B)

When tool 4 is picked, its controller ([TOOLS.md](TOOLS.md) §10.6) throws two sparkles at each of its five
butterflies (`0x48b5a0`): list B, life 0.35, image 65, kind 5 (added), side 20, grey 0x80, alpha 0xff, one rand() %
512 each (the turn). Their update `0x48b640`: side += dt × 150, grey `fistp((1 − t) × 255)`. Ported in step 129:
`part_flutter_spark` and `PART_FLUTTER` (`src/particle.c`); 623 of 623 updates traced on Level_07 equal. The same
function's two other callers, kind 0's and kind 1's controllers (`0x48a5b9`, `0x48ac4d`), throw them at the tool's
marker when it is shown (step 151, §28).

## 21. The bags' flashes and glows (lists T and B)

Type 130 ([TOWN.md](TOWN.md) §4.4) uses two of the pool's lists.

- **The landing's burst `0x492420`.** It takes 20 list-T entries, each with life 1.5 and its own sprite mark
  (`0x491de0`, 5 rand()). Each entry's way is (2r − 1, 2r + 1, 2r − 1), normalized. The entry moves rand01 × 70 + 30
  along that way, then the way is scaled by 200 (9 rand() an entry).
  - Its update `0x492560`: way y −= dt × 200, pos += dt × way, alpha 255, or 255 × (1 − 2(t − 0.5)) after half its
    life. Then the module's flash (picture 8, side 100 pulsing) with its mark, through `PartHost.spr_flash`.
  - Ported in step 131: `part_spr_burst` and `PART_T_SPRFLASH`. Its 20 entries are bit-exact against the
    original's for the traced seed and point (`out/b131/chk.c`).
- **The glows that follow a bag `0x4922b0`.** Every 0.2 s it adds a list-B particle: image 16, kind 5, life 0.7,
  one rand() % 512 for the turn.
  - Its update `0x492360`: grey `fistp(f × 90)`, set at the object's `+0xc` plus a lift.
  - Ported as `spr_mark_glow_obj` (`src/sprite.c`) and `PART_SPR_FOLLOW`.

## 22. Message 1510's FX (list B)

The FX router `0x487ba0` (on `[0x55a118]`, [VM.md](VM.md) §6), case 3, for 1510 [obj]: the object's first marker
of bit 1 (`0x4372c0(1, out, 0)`), its two points p0, p1; the way p1 − p0, normalized when its length is above 0;
then `0x49d650(p0, way)`. The scripts send it to chains of 18 objects with delays (Level_01's 1734..1751 from
`0x33ab`, Level_08's 2172..2189 from `0xba53`, MG_05's 1442..1459 from `0x6439`). On Level_08 the chain starts when
the opening's state machine (global 1: 0, 1, 99, then 1 at `0x9f00`) jumps into it (`0x9f04`), at 11.5 s, and loops
every 1.5 s.

**The FX `0x49d650`** takes 14 list-B entries; for entry i (a NULL take is skipped):

| field | value |
|---|---|
| life, age | 1, 0 |
| update `+0x88` | `0x49d760` |
| image `+0x30`, list `+0x38`, uv `+0x34` | 51 (the common bank's `+0x3e28`), 5 (added), 0 |
| turn `+0x20` | rand() % 512 (`0x41ffc0(0x200)`, its one draw) |
| side `+0x24` | 250 |
| centre `+0xc`, start `+0x60` | p0 |
| `+0x58` | (i / 2) × 73: its turn in the 512-step tables |
| `+0x5c` | 300 / (i % 2 + 1) (`0x4bbe10`): 300 or 150 |
| way `+0x6c` | the way |
| `+0x78..+0x80` | 1, 1, 1: the colour's scale |

The colour `+0x1c` is not set: the update writes it before the first quad.

**The update `0x49d760`**, with a the age (the life is 1):

1. (c, s) = the tables' cos and sin of `+0x58` & 511, normalized by sqrt(s² + c²) when above 0.
2. v = (a k c, a k · 0, a k (s − a²)), with k = `+0x5c` (the products as the x87 rounds them: −a·a + s, then a k
   times it).
3. w = F v with F the frame of the way (`0x489640`, rows A, B, way): w_r = (F[6+r] v_z + F[3+r] v_y) + F[r] v_x.
4. The eye (`0x40c070(0)`) less the start, normalized when its length is above 0, gives a second frame G; the
   centre = G w + the start, in the same order.
5. g = cos[fistp(a × 128) & 511] × 255 (`0x4bb234`, `0x4bbf60`); R, G, B = `_ftol`(g × `+0x78..+0x80`), A =
   `_ftol`(g): a quarter turn, from 255 to 0 over its life.

So each pair leaves the marker along its turn in the plane across the way, one at 300 a second and one at 150, and
falls back along the way's frame by a², the whole turned to face the eye.

**The port** (step 143): `part_fx1510` and `PART_FX1510` (`fx1510`) in `src/particle.c`; message 1510 in
`src/view.c` (`obj_marker_mask_pts`, `--anim-log` FX1510 lines). 1511 and 1512 are §23 and §24.

**Checked.** `out/b142/fxtr.py LEVEL S DIR` traces the original raw (the handler's call, the rand() values, the 14
made, each update's entry, eye and end); `sh out/b142/run.sh TRACE` replays them through `out/b142/chk.c`. Level_08,
14 s: 132 FX (1,848 particles) and 19,936 updates bit-exact. The 18 objects' points and ways equal the original's
bit for bit. The original's first FX at 11.61 s and the port's at 11.60 s, the next 30 within a tick or two (one
fresh run started the chain at 2.51 s: its opening went otherwise). Level_08's draws in 30 s: 21,234, the census's
21,247 (step 142's build 18,134).

## 23. Message 1511's FX (list B)

The router's case 4, for 1511 [obj]: the object's marker and way as for 1510 (§22), then `0x49cdc0(p0, way)`. Only
Level_02 sends it: the chain of object 228 (`0xbf9`), started when she enters volume 21 (`VOL_ACTOR_F2 21 0`), sends
1510 and 1511 to objects 1547..1553 0.4 s apart (1511 to 1548 and 1551) and loops every 2.8 s.

**The FX `0x49cdc0`** takes 36 list-B entries, each with one rand() (`0x41ffd0(0, 0x200)`, its turn `+0x20`), grey
0x80 and alpha 255, list 5, uv 0, centre `+0xc` = start `+0x5c` = p0 and way `+0x68`. It does not test its takes
for NULL.

| entry | life, age | image `+0x30` | side | update `+0x88` | the rest |
|---|---|---|---|---|---|
| the head | 0.5, 0 | 43 (`+0x3468`) | 200 | `0x49d060` | |
| 7 spokes, turn k = 0, 73, .., 438 | 1.1, −0.1 | 43 | 50 | `0x49d1b0` | `+0x58` = k |
| 4 followers of each, j = 1..4 | j × 0.1 + 1.1, −0.1 | 42 (`+0x3330`) | 50 | `0x49d400` | `+0x58` = k; t = 200 − (200 − 55 j): `+0x74` = 200 − 55 j, `+0x78` = t × 0.0018181818, `+0x7c` = t × 0.018181818 × 3 |

In order: the head, then each spoke followed by its four. The follower loop tests j < 4 before j steps, so it runs
four times (j = 1..4).

**The updates**, with a the age, u = 2a and dt the game's (`[0x55a110]`, the walk's own):

- The head (`0x49d060`): d = the eye (`0x40c070(0)`) less the start, normalized when its length is above 0; m =
  ((1 − u) u + 1) × −1/3 (`0x4bf118`); the centre = the start + d + m × the way (row 2 of `0x489640`'s frame). The
  side grows by 750 / (0.5 / dt). Grey `_ftol`((1 − u) × 128), alpha `_ftol`((1 − u) × 255).
- A spoke (`0x49d1b0`) and a follower (`0x49d400`) do nothing before age 0, so for 0.1 s they stand at p0 in their
  first grey. Then G = `0x489640`'s frame of d (as the head's); v = cos(k) G₀ + sin(k) G₁ (the 512-step tables at
  `+0x58`), normalized; plus m × the way, m = ((1 − u) u + 1) × −1/3 (a follower: −((1 − u) u + 1) / `+0x7c`); the
  centre = the start + v × u × 200 (a follower: × u × `+0x74`). The side grows by 70 (a follower: 50) / (0.5 / dt).
  Past age 0.5 (a follower: `+0x78` + 0.5) f = 1 − (a − that) × 1.6666666, grey `_ftol`(f × 128), alpha `_ftol`(f ×
  255).

So a ring of seven spokes opens across the line of sight, each with its four followers trailing back along the same
spoke, and the whole drifts back along the way.

**The port** (step 144): `part_fx1511`, `fx1511_head` and `fx1511_spoke` in `src/particle.c` (`PART_FX1511_HEAD`,
`_SPOKE`, `_TAIL`); the start in `org`, the way in `dir`, k in `idx`, `+0x74..+0x7c` in `pr`, `phi`, `omega`.
Message 1511 in `src/view.c` with 1510's marker and way (`--anim-log` FX1511 lines).

**Checked.** `out/b144/fxtr2.py LEVEL S DIR [--setpos T:X,Y,Z]` traces the original (the router's calls with the seed,
the particles made, each update's entry, eye, dt and end); `sh out/b144/run.sh TRACE` replays it through
`out/b144/chk2.c` (MSVC's rand() from the traced seed). Level_02 with her set into volume 21 at 3 s
(`142420.9,4093.3,77697.9`), 7 s: 3 FX (108 particles), the seed after each, and 4,604 updates bit-exact. The FX's
points and ways equal the original's; the original's chain started 7 ticks later (her fall into the volume after the
set), its spacing within the traced run's frames (122 and 159 ticks for 120 and 160).

## 24. Message 1512's FX (list M)

The router's case 5, for 1512 [obj, a, b, n, img, flag]: the marker and way as for 1510, then `0x49c570(p0, way,
(float)a, (float)b × 0.01, n, img, flag == 1)`. The scripts send [obj, 100, 200, 10, `0x1000d`, 1] when she enters a
volume (`VOL_FLAG4`): on the Garden to 614 (volume 63, again after 10 s) and 635 (volume 71), on Level_01 to 1752,
1755, 1757, 1759, 1761, 1763 (volumes 532..) and 1829 (volume 552).

**The FX `0x49c570`**: for i = 0 .. n − 1, with flag set (all the scripts' sends), an entry of list M (`0x48de20`, not
tested for NULL):

1. `+0x98` = `0x49c7f0`; three turns rand × π (`0x41fff0`, `0x4bbddc`), about y, x and z; its matrix `+0x40` = Rz
   (Rx Ry) through `0x40fb40` twice (`0x49cd40`, `0x49cd80`): the blower's leaves' matrix (WindyLeaf's mode 0).
2. List `+0x3c` 4 (blended), uv 0, side 50, turn 0, colour 0, image `img & 0xffff` (13: the leaf).
3. Age = rand × i × −0.07 (`fimul`, `0x4bf100`), life = rand × 0.1 + b.
4. `+0x68` = p0, `+0x74` = the way, `+0x80` = rand × 30 + a, `+0x84` = flag; then `+0x68..+0x70` each += rand × 40.

That is 9 rand() an entry. Then, n or not, sound 14 + rand() % 4 (`0x41ffc0(4)`) through `0x456200(id, 0)` (2D).
Without flag the entries are list B's (`0x48ddc0`, update `0x49cb10`, list 5, image `img`, the same fields from
`+0x58`); no script sends that and no code sends 1512 (step 165), and the port leaves it out.

**The update `0x49c7f0`**, from age 0, with s = age / life:

1. f = 1, or past s = 0.8, 1 − (s − 0.8) × 5. With `+0x84`: grey 0x80, alpha fistp(f × 255); else grey fistp(f ×
   128) and that alpha.
2. Between s = 0.33333 and 0.66666 (`0x4bf108`, `0x4bf104`): q = age / (life × 1/3) − 1, k = fistp((1 − q) × 512 +
   256), the speed `+0x80`. Otherwise q = age / (life × 1/3) × 0.5, less 0.5 when above 1, k = fistp((1 − q) × 128 −
   64 + 256), the speed × 10.
3. v = (0, c × speed + speed, s × speed) for (c, s) the tables at k & 511; the centre = `0x489640`'s frame of the
   way applied to v (w_r = (F[6+r] v_z + F[3+r] v_y) + F[r] v_x) + `+0x68`.
4. Rows 1 and 2 of its matrix turned by θ = q × 0.16666667: row 1 = cos θ row 1 − sin θ row 2, row 2 = sin θ row 1 +
   cos θ row 2 (each sum + 0; sin θ kept in the x87's precision where it multiplies, stored for the other row).

So ten leaves tumble out in a burst along the way's frame, swing on a fast arc for the first and last thirds and a
slower one in the middle, and fade over the last fifth of their two seconds.

**The port** (step 144): `part_fx1512` and `fx1512_m` in `src/particle.c` (`PART_M_FX1512`; the way in `r`, `phi`,
`omega`, `+0x80` in `speed`, `+0x84` in `grey`; the matrix in `mat_rand_turn`, shared with the blower's leaves);
message 1512 in `src/view.c` plays its sound (`--anim-log` FX1512 lines).

**Checked** (`out/b144/fxtr2.py`, `run.sh`, as §23): the Garden with her set into volume 63 at 3 s
(`4484.8,518.4,-136.1`), 6.5 s: the 10 entries, the sound id (15) and 2,205 updates bit-exact; Level_01 with her in
volume 532 (`7462.2,436.8,-110.7`): the 10 entries, sound 17 and 1,757 updates. Both FX at 3.28 s in the original and
the port. The points equal the original's; the Garden's way is (1, 0, 0) in the port and (1, 0, −2.5e−8) in the
original: its marker's second point one ulp off in z (the object's pose, not the FX). A shot at 4.0 s with the
original's camera shows the leaves in the same cluster in both.

## 25. The gift box's and its butterfly's sparkles (lists T and B)

From the gift box (type 27) and its butterfly (type 111), [COLLECT.md](COLLECT.md) §7.

**The box's** `0x4916b0(box)`, from its take: a timer of list T (`0x48dd80`): life 3, the box at `+0x1c`, a clock
`+0x20` = 1, the update `0x4916e0`. The update: clock −= dt; at 0 or below, clock += 0.05 (`0x4bbd98`), the box's
first marker of bit 1 (`0x4372c0(1, out, 0)`), its way normalized (the squares summed (z² + y²) + x²), and one
billboard (`0x48ddc0`; none: nothing more): at the marker's first point, side 30, grey 0x80, alpha 0xff, life 0.7,
image 67 (`+ 0x51a8`), a turn of rand() % 512, list 5, its speed `+0x58` = the way + (r − 0.5) on each axis (3 rand01,
x first), normalized, × 150. Its update `0x4918e0`: grey fistp((1 − t) × 128), side += dt × 50, turn += fistp(dt ×
256), `+0xc` += dt × the speed. So from 1 s after the take, for 2 s, 20 sparkles a second leave the box's lid along
its marker.

**The butterfly's trail** `0x4914b0(&clock, pos)`, from its update: clock −= dt; below 0, clock += 0.03 when pos is
within 3000 of the eye `[0x55a118]` (d² < 9e6, `0x4bf060`), else 0.3, and one billboard: life 1, age 0, a turn of
rand() % 512, list 5, image 16 (`+ 0x1380`), side 20, at pos + (rand01 × 40 − 20) on each axis, its colour `+0x58`..
`+0x5a` three `0x41ffd0(0x28, 0x80)` (rand() % 88 + 40), `+0x5b` 0xff: 7 rand() a sparkle. Its update `0x491610`:
each channel fistp((1 − t) × its colour) (`fimul`), side += dt × 10. Its alpha `+0x1f` is not set: what the slot's last
user left (0xff in the traces); the port sets 0xff.

**The port** (step 145): `part_gift_fx` / `gift_t` / `gift_upd` (`PART_T_GIFT`, `PART_GIFT`; the speed in `org`) and
`part_gift_trail` / `gift_trail` (`PART_GIFT_TRAIL`; the colour in `Particle.col`) in `src/particle.c`. Checked bit
for bit with `out/b145/run.sh` (COLLECT.md §7): 41 of the box's and 84 of the trail's on Level_01.

## 26. The power-ups' FX (lists T and B, a screen quad, a quad of list 5)

From the power-ups' takes (types 24..26, [COLLECT.md](COLLECT.md) §8), each with the take's length (`+0x17c`). Not
list V: all three are timers of list T (`0x48dd80`) whose update draws, or adds billboards, while her clock runs. Each
keeps the player (`[0x4d554c]+0x9c`) and, when her clock is no longer above 0, sets its life to 0 and draws nothing
(the walk takes it out at its next turn). A second take while one runs adds a second timer: both run.

**The shoe** `0x49b370(at, len)`: four timers (i, j in 0..1, i the outer): life len, the update `0x49b240`, `+0x1c`
(the scroll) = i × 64, `+0x20` (y) = 127 i + 300 j, `+0x24` (speed) = ((ij × 0.1 + j × 0.1) + i × 0.1) + 0.5, `+0x28`
(grey) = 0. The update, with her `+0xd24`: while age < 0.3 grey += dt × 423.33 (`0x4bf0dc`, 127 / 0.3); else once
life − 0.7 < age, grey −= dt × 181.43 (`0x4bf0d8`, 127 / 0.7), not below 0. scroll += dt × speed × 508 (`0x4bf0d4`), 0
once above 127. Then `0x421a20` (the integer screen quad, [TEXT.md](TEXT.md) §2) at (0, y), 1524 × 254, texels
(fistp(scroll), 0) + (381, 127) of common image 113 (`+ 0x89b8`), the four colours ((a | 0xfffffe00) << 16) | a << 8 |
a with a = fistp(grey) (grey a, alpha 0xfe), flag `0x207` (added). So four bands of speed lines, two of them half
hidden below the screen, sweep across it while the shoe runs, fading in over 0.3 s and out over its last 0.7 s.

**Type 25** `0x49b000(at, len)`: one timer: life len, the update `0x49aa50`, `+0x1c` a turn `0x41ffd0(0, 0x80)` (rand()
% 128), `+0x20` = 4, `+0x24` = 0.8, `+0x28` (fade) = 0. The update, with her `+0xd2c`:

- C = her `+0xc` (`0x44cab0(0)`), 100 up; camera 0's rows R, U, F (`0x40c130(0)`: c0 the unmirrored right, c1 up, c2
  forward, DIALOG.md §2);
- while age ≤ 0.4 fade += dt × 2.5; else while age < 0.6 fade −= dt (so it settles at 0.8);
- s = fade × 0.8 × 8; the turn r = fistp(4 × t × 512) + `+0x1c`;
- a = fistp((1 − (age − (life − 0.5)) × 2) × 64) in the last 0.5 s, else with n = fistp(age × 100) % 80: n + 64 up to
  40, 128 − n above (a pulse 64..104 over 0.8 s); the colour 0xff000000 | a × 0x10101;
- straight into the renderer's list 5 (`R+0x450`, as the streak; 12 vertices of FVF `0x142`, sorted at C): for k =
  0, 1 a quad of turn k × 256 + r (k = 0) or − r (k = 1): with A = (cos a, sin a) × s × 40 and B = (cos(a − 128),
  sin(a − 128)) × s × 40 from the 512-step tables, its corners C + F × 20 + R × x + U × y with (x, y) = (−A.x − B.x,
  A.y + B.y), (B.x − A.x, A.y − B.y), (B.x + A.x, −A.y − B.y), (A.x − B.x, B.y − A.y), uvs (0, 0), (1, 0), (1, 1),
  (0, 1), as two triangles v0 v2 v3, v1 v2 v0, of common image 110 (`+ 0x8610`).

So two glows (a starburst) turn about her middle in opposite ways, 20 toward the eye, for as long as the clock runs.
Not the pool's draw, so not hidden in tool 3's sequence.

**Type 26** `0x49b200(at, len)`: one timer: life len, the update `0x49b060`, `+0x1c` the mask `0x4000000`, `+0x24..`
(the last point) = 0. The update, with her `+0xd28`: the world matrix of her first mesh node of that mask
(`0x452ee0(0)`, `0x435360(mask, m, 2)`), and P = its point − its third row × 20; once P is more than 60 from the
last point (d² > 3600, the squares summed (z² + y²) + x²), one billboard (`0x48ddc0`) at P: life 1, image 111 (`+
0x8748`), list 5, uv 0, a turn of rand() % 512, grey 0x80, alpha 0xff, side 80, the update `0x49b1c0` (grey fistp((1 −
t) × 128)); the last point = P. A trail of bubbles behind her as she bounces.

**The port** (step 147): `part_power_fx` and the updates `shoe_t`, `shield_t`, `bounce_t` (`PART_T_SHOE`,
`PART_T_SHIELD`, `PART_T_BOUNCE`; the fields `pw_*` and `last` of `PartTimer`), `power_trail` (`PART_POWER_TRAIL`),
`part_shield_quads` in `src/particle.c`; the pool's host gives her clocks (`power`), her `+0xc` (`her_pos`) and the
node's matrix (`her_node`). In `src/view.c` the take calls `part_power_fx`; the draw adds the strips to the frame's
2D list before the swarm's icon and the HUD, and type 25's quads to list 5 of `draw_particles` (also in tool 3's
sequence). `--anim-log`: a POWFX line after each such PARTT line.

**Checked** with `out/b147/ptr.py LEVEL S DIR --setpos T:X,Y,Z [--shot T]` (the original's takes, each update's
inputs and outputs as raw words) and `sh out/b147/run.sh TRACE` (`out/b147/chk.c` runs them through `src/particle.c`):

- Level_08, her set beside the shoe 0x78f at 13 s: 1,864 strip updates bit-exact (y, scroll, colour, and the state
  each leaves for the next).
- Level_03, type 25 0x3b4 at 17 s: its rand() turn and 786 updates bit-exact (all 12 vertices, the fade).
- Level_03, type 26 0x224 at 17 s (three takes, two timers at a time): 923 updates and 238 billboards bit-exact
  (point, turn, seed after), 9,464 billboard updates. The original's node lookup found her node (answer 0). The
  port's own run lays its trail at the same cadence (17.01 s, 17.26, 17.37, … against 17.12, 17.38, 17.49, …).
- Shots of the original at 14 s (Level_08), 18 s and 19 s (Level_03) against the port's: the same strips, the
  starburst about her, the bubbles rising behind her.

## 27. The locks' sequence's FX (lists T and B)

`0x494770(obj, pos, v, len)`, from the bonus collectors' lock (type 310, [HUD.md](HUD.md) §7): its fill `0x467140`
with len 1 and its state 3, when the clock crosses 0.5 (≤ 0.5 now, above before), with 0.7; obj is the filled entry's
placed object (the key in its keyhole), pos its `+0xc`, v its `+0x40` × −1. One timer of list T (`0x48dd80`): life
len, the update `0x4947f0`, `+0xc` = pos + v × 100 with 30 more in y (nothing reads it), the clock `+0x1c` = 0, pos
again at `+0x20`, the object at `+0x2c`.

**The update** `0x4947f0`: the clock −= the game's dt `[0x55a110]`; while above 0 nothing. Else it gets 0.035 more
(`0x4befcc`) and one billboard (`0x48ddc0`):

- side (rand01 × 7 + 18) × 0.5 (`0x4bbe14`, `0x4beb04`), image 67 (`+ 0x51a8`) when `0x41ffc0(3)` > 0, else 16 (`+
  0x1380`), uv 0, list 5, a turn of rand() % 512, life 1, grey 0x80, alpha 0xff, the update `0x494b30`;
- the object's first two markers of bit 1 (`0x4372c0(1, out, 0)` = A, then `(1, out, 1)` = B, their first points
  through the posed nodes); d = (A − B) × 0.75 (`0x4bc4f0`); with u = rand01, pos = d × u + B; then each axis
  (rand01 × 60 + pos) − 30 (`0x4bd480`, `0x4bd470`);
- `+0x58..+0x68` = the timer's `+0x1c..+0x2c`, then `+0x5c..+0x64` = d × ((pos − B) × d) normalized (the squares
  summed (x² + y²) + z²): the way out from the axis, which nothing reads;
- pos += (eye − pos) normalized × 100 (`[0x55a118]`; the squares summed (z² + y²) + x²).

So 6 rand() a billboard, one every 0.035 s (one a frame when the frames are longer): about 29 glows and stars about
the keyhole for 1 s at the fill, 20 more for 0.7 s at the end of the key's turn, pulled 100 toward the eye.

**The billboards' update** `0x494b30`: f = t below 0.5, else 1 − t; grey fistp((f + f) × 128) (`0x4bb234`), alpha
kept; side += dt × 40 (`0x4bd2c4`). They fade in over half their life and out over the other half, growing.

**The port** (step 148): `part_lock_fx`, `lock_t` (`PART_T_LOCK`; the object in `target`, the clock in `kclock`) and
`lock_upd` (`PART_LOCK`) in `src/particle.c`; `klock_fx` in `src/view.c`, called by `klock_fill` and state 3 of
`klock_tick`. `--anim-log`: `LOCKFX t obj len A B` (the two markers' points then).

**Checked** with `out/b148/ftr.py LEVEL S DIR --setpos T:X,Y,Z [--shot T]` (the original's FX calls, each timer
update with its markers, billboard, eye and seed, each billboard update, as raw words) and `sh out/b148/run.sh TRACE`
(`out/b148/chk.c` runs them through `src/particle.c`). Level_03, her set on collector 164 at 19 s (at 17 s the
original's opening still held her in that run, and she fell): the fill at 20.03 s and state 3's FX at 23.14 s; 38
billboards (point, side, image, turn, seed after) and 836 billboard updates bit-exact. The port's markers at its fill
(17.84 s) and state 3 (20.87 s) equal the original's to the printed digits, and its billboards gather about the same
point (−42330, −1310, −30990). Shots of the original at 20.33 s and of the port at 18.17 s show the glows and stars at
the keyhole.

## 28. Tools 1 and 3 in her hand: the drops and the trail (list B)

Her controllers kinds 0 and 1 ([TOOLS.md](TOOLS.md) §2.1) decide when; a is the tool's first bit-1 marker's first
point, d its way (second point − first, normalized: the squares summed (z² + y²) + x²).

**Tool 1's drops** (`0x48a654`..`0x48a803`, kind 0, `0x48a2f0`): n of them (1, or 3 while she waters), each from
`0x48ddc0`: life 0.8 (0.5 watering), age 0, the update `0x48a840`, image 68 (`+ 0x52e0`), list 4 (blended), uv 0, a turn
of rand() % 512, side rand01 × 3 + 10 (`0x4bb288`, `0x4bb238`), grey 0x80, alpha 0xff, pos a, its way `+0x58` = d.
Watering, each axis of the way becomes (r × (s − (−s)) + w) + (−s) with s = 0.6 and r a rand01 (3 rand01), and the
way is normalized again (the squares summed (x² + y²) + z²). The way is then × 300 (`0x4bbe10`). So 2 rand() a walking
drop, 5 a watering one.

**The drop's update** `0x48a840`: alpha fistp((1 − t) × 255) (stored as a float first); the way's y −= dt × 800
(`0x4bb260`); pos += dt × way, axis by axis. Then its turn on the screen: p = pos and q = way × 50 + pos (`0x4bbdac`)
through the columns x and y of camera 0's view matrix (the renderer's R`+0x20c`, set by `0x423200` from Game::Frame's
`0x4025d0`, before the pool's walk: the holder's right `+0xc` and up `+0x18` against its eye `+0x30`, column x scaled
by s0 = 1 / tan(fov × π / 360) and column y by s0 × width / height; x = ((z m20 + y m10) + x m00) + m30); the
difference q − p normalized in 2D (the squares summed y² + x²); its angle `0x490770`: acos x in degrees (× 57.2958,
`0x4befc8`; `_CIacos`), 360 − that for y < 0, less 360 past 360; uv 0 when it is above 90 and below 270, else 1; the
turn fistp(angle × 1.4222 (512 / 360, `0x4befbc`)). So each drop falls in an arc, fading over its life, its picture
turned along its fall on the screen.

**Tool 3's trail** (`0x48ac9d`..`0x48ad25`, kind 1, `0x48aa70`): one billboard at a: life 1, the update `0x48ad30`,
image 67 (`+ 0x51a8`), list 5 (added), uv 0, a turn of rand() % 512, side 40, grey 0x80, alpha 0xff. Its update: grey
fistp((1 − t) × 128) (`0x4bb234`). At most one every 0.035 s, and only when the wand's tip has moved more than 20.

**The port** (step 151): `part_drip`, `drip` (`PART_DRIP`), `part_wand_trail`, `wand_trail` (`PART_WAND_TRAIL`) in
`src/particle.c`; `PartHost.view2` (`ph_view2` in `src/view.c`: the port's camera holder at the game's 4:3); the
timers in `tool_step` (`src/tool.c`), the rest in `tool_fx` (`src/view.c`). `--anim-log`: `TOOLFX t k flags water
timer step a made` (flags 4 shown, 8 fired).

**Checked** with `out/b151/ttr.py LEVEL S DIR [--keys ..] [--shot T]` (each controller's entry, its point and way,
`0x483f50`'s answers, each particle made and each update, with the matrix, as raw words), `sh out/b151/run.sh TRACE`
(`out/b151/chk.c` runs them through `src/particle.c`) and `out/b151/cmp.py ORIG VIEW` (the controllers' events
against the port's TOOLFX lines on the original's frames, `--vm-frames`):

- Level_07, "3:NEXT 4:PREV 4.5:NEXT 5:PREV 6:USE", 12 s: 133 drops (40 watering events) and 1 trail sparkle made,
  their seeds after, 4,068 drop updates and 94 trail updates bit-exact. Paired with the port: the 123 events of kind
  0 and 45 of kind 1 at the same frames with the same flags, timers and counts made (121 of 123 for kind 0); the
  points 0.0125 off (her hand's matrix on Level_07 is not the original's to the bit: the way 4e‑5 off).
- Level_03, 8 s (no keys): 11 drops and 1,059 updates bit-exact; all 73 events equal, points included; the port's own
  drops on those frames have the original's turn in all 1,059 updates (its view matrix from its camera holder).
- Shots of the original and the port at 6.62 s of the Level_07 run with "6:USE": the drops spray from the can in
  both; none before.

## 29. Tool 2's seeds: the throw of kind 2 (list B)

Kind 2's controller `0x489880` (player `+0xcb8`, tool 2; [TOOLS.md](TOOLS.md) §2.2) runs a throw while `+0x28` is
set, between its fade and its placement. Its time t (`+0x2c`) starts at 0 with the box's use; two timers count down
by the game's dt while t is in their windows: `+0x30` (set to 0 by the start) and `+0x34` (never reset by a start).

**The glints** (`0x489a44`..`0x489b1a`), t in [1.57, 2], [2.44, 2.75] or [3, 3.4], one each time `+0x30` runs out
(refilled with 0.08, `0x4bb24c`): a billboard at the seeds' first bit-1 marker (`0x4372c0(1, out, 0)` on kind 2's
`+4`; (0, 0, 0) and "pas de vecteur dans le sac de graine" without one): life 0.5, image 44 (`+ 0x35a0`), list 5,
uv 0, side 20, a turn of rand() % 512, grey 0x80, alpha 0xff. Its update `0x48a0f0`: y −= dt × 150 (`0x4bbd8c`), side
+= dt × 40 (`0x4bd2c4`), and past t 0.5 grey fistp((1 − t) × 2 × 128) (`(1 − t) + (1 − t)`, then `0x4bb234`).

**The sparkles** (`0x489b52`..), t in [0, 0.5] or [3, 4.5], each time `+0x34` runs out (refilled with 0.2,
`0x4bbde4`):

- from t = 3, first **the ring** (`0x489b90`): 6 billboards (i = 0..5) at a (`+0xc`): life 0.8, `+4` = 0, list 4, uv
  0, a turn of rand() % 512, the update `0x48a160`, side 65, image 18 (`+ 0x15f0`), grey 0x80, alpha 0xff; the way
  (cos α, 0, sin α) with α = i × 1.0466667 (`fild`, `0x4bef9c`; `fcos` and `fsin` rounded by their sum with 0),
  normalized ((z² + y²) + x²), at `+0x58`; the start a at `+0x64`, `+0x70` = 1. Its update is the crate's
  (`0x492c80`, type 11's shards, [TOOLS.md](TOOLS.md) §10.9) with 30 for 60: the start + t × 200 along the way, sin(3.14 t) ×
  `+0x70` × 30 up, side += dt × 100, alpha fistp((1 − t) × 255) (list 5 would take grey (that) / 2);
- then **two sparkles** (`0x489cd3`, i = 0, 1) at b (`+0x18`): side ((rand01 + 1) × 20) × 3, image 16 for i even,
  44 for i odd, list 5, uv 0, a turn of rand() % 512, life 1, grey 0x80, alpha 0xff, the update `0x48a250`; moved
  rand01 × 50 along a way of three rand01 × 100 − 50 (normalized, (z² + y²) + x²); then 30 up from t = 3, else 60
  toward the eye `[0x55a118]` (the way to it normalized). 6 rand() each.

Their update `0x48a250`: grey fistp((x + x) × 90) with x = t below 0.5, else 1 − t (`0x4bd494`), side += dt × 80
(`0x4bd4b0`).

So the old box gives off sparkles toward the eye as it starts to fade, the seeds in her hand glint and drop their
glints in three bursts, and the new box rises in a ring of puffs with sparkles about it.

**The port** (step 152): `part_seed_glint`, `seed_glint` (`PART_SEED_GLINT`), `part_seed_ring` (`PART_SEED_RING`,
`crate_shard` with 30), `part_seed_spark`, `seed_spark` (`PART_SEED_SPARK`) in `src/particle.c`; the throw's state
and windows in `tool_throw` (`src/tool.c`), its start and points in `tool_box`, the rest in `tool_throw_fx`
(`src/view.c`). `--anim-log`: `THROW t on back time glint-time spark-time flags a b made` (flags: 1 the seeds shown,
2 hidden, 4 a glint, 8 the ring, 16 the sparkles) and `SEEDS t x y z` (the seeds placed).

**Checked** with `out/b152/ktr.py LEVEL S DIR [--keys ..] [--shot T]` (the controller's 14 words at its entry and
after the throw, each seed before and particle made, each update in and out, as raw words), `sh out/b152/run.sh
TRACE` (`out/b152/chk.c` runs them through `src/particle.c`) and `out/b152/cmp.py ORIG VIEW` (the events and the
times against the port's THROW lines on the original's frames, `--vm-frames`). Level_07, "3:NEXT 3.5:NEXT 5:USE",
12 s: 15 glints, 7 rings (42 billboards) and 20 sparkles made with their seeds, and 592 + 1,782 + 1,280 updates,
bit-exact; the 24 events at the original's frames, and the throw's time and timers equal in all 421 frames; a and b
within 0.0086 (her place on Level_07). Shots at 8.4 s: the ring and sparkles about the new box in both.

## 30. Tool 4's take-off and landing: the spirals and their sparkles (lists T and B)

`0x49ba20(at, r, h, up)` is called by tool 4's use (`0x47fd30`, [TOOLS.md](TOOLS.md) §10.2) with her `+0xc`, 100 and
250: at the take-off (`0x47fe6d`, up = 1) and at the landing (`0x48004d`, up = 0). It takes 2 timers of list T and 10
billboards of list B.

**The spirals** (i = 0, 1; list T, update `0x49bc30`): life h × 0.0066667 + 1.2 (`0x4bf0ec`, `0x4bb274`: 2.87 s),
the foot `+0xc` = at, the axis `+0x1c` (0, 1, 0), the height `+0x28` = h, the head's climb `+0x2c` = 0, the radius at
the foot `+0x30` = (1 − i × 0.5 × 0.4) × r (100 and 80) and at the top `+0x34` = that × 1.2, the turn `+0x38` = i × 0.5
× 6.28 (0 and 3.14), `+0x40` = +1 then −1 (nothing reads it). Each takes one rand01 and drops it. For the landing the
axis is (0, −1, 0) and the foot h − 50 (200) higher, so the spirals come down to her.

Their update `0x49bc30`, unless paused (`[0x55a11c]`, set by the pool's frame `0x487a70`): the climb += the game's dt
× 150 (`0x4bbd8c`). It draws n = 12 points, or fistp(climb × 0.0666667) below 180 (`0x4bbda0`, `0x4bf0f0`), none
under 2. With a the axis, Q = (az, −ax, ay) and P = (ay ay + ax az, az az − ay ax, −ax ax − az ay) (for (0, ±1, 0): Q =
(0, 0, ±1), P = (1, 0, 0)), point j (`0x49bfe0`) at hj = climb − 15 j:

- r = (r1 − r0) × hj / height + r0;
- the turn k = fistp((hj × 0.0066667 × 10.44 + `+0x38`) × 81.528656) & 511 (`0x4bf090`, `0x4bd7cc`);
- the point = foot + ((cos k Q + sin k P) r + hj a), each product and sum rounded to a float;
- its alpha by f = hj / height: 255 below 0.7, fistp((1 − (f − 0.7) × 3.3333333) × 255) below 1 (`0x4bd3cc`), else 0.

Each point gives two vertices (FVF 0x142) 20 above (v = 0) and 20 below (v = 1), u = j / (n − 1), grey and alpha the
point's alpha, in the static buffer `0x5cebe0` (the points at `0x5ceb3c`). They go straight into the renderer's list 5
(R`+0x450`: image 71, `+0x5688`; the camera bit 1; `+0x18` the foot) as a strip of n − 1 quads, the triangles (top j,
bottom j, top j + 1) and (bottom j, bottom j + 1, top j + 1). So two ribbons 40 high wind up about her (or down onto
her) in 1.67 s, about 2.6 turns over the 250, widening by 1.2, their top 30 % fading out, the last 165 drawn.

**The sparkles** (i = 0..9; list B, update `0x49c0b0`): `+0x64` the turn = i × 0.628 (`0x4bf074`), the centre `+0x58` =
at + (0, rand01 × 180 + 20, 0), `+0x68` its way round = rand() % 2 ? 1 : −1, `+0x6c` its radius = (0.7 r − 1.2 r) ×
rand01 + 1.2 r (70..120), life rand01 × 0.5 + 1.5, image 72 (`+0x57c0`), grey 0x80, alpha 0xff, list 5, uv 0, side
rand01 × 15 + 50. 5 rand() each. Its update `0x49c0b0`: the turn += dt × way × 3; k = fistp(turn × 81.528656) & 511;
the centre + (cos k × radius, 0, sin k × radius); grey fistp(t × 640) while t < 0.2, fistp((1 − (t − 0.2) × 1.25) ×
128) once t > 0.8 (32 down to 0: a step down from 0x80), else 0x80.

**The port** (step 153): `part_ride_fx`, `helix_t` (`PART_T_HELIX`), `part_helix_points`, `part_helix_verts` and
`ride_spark` (`PART_RIDE_SPARK`) in `src/particle.c`; `RideHost.fx` from `tool_ride` (`src/tool.c`); `rh_fx` and the
strips drawn in `draw_particles` with type 25's quads (`src/view.c`). `--anim-log`: `RIDEFX t up x y z seed=before,after`,
`HELIX t index h n ax r=r0,r1 ph top foot`, and the sparkles' PART lines with their centre, turn, way and radius.

**Checked** with `out/b153/rtr.py LEVEL S DIR [--keys ..] [--shot T]` (`0x49ba20`'s entry and exit with the seed,
each entry made, each update's entry and exit as raw words, the spirals' points and vertices from the static
buffers), `sh out/b153/run.sh TRACE` (`out/b153/chk.c` runs them through `src/particle.c`) and `out/b153/cmp.py ORIG
VIEW` (the spirals' climb and point count against the port's HELIX lines on the original's frames, `--vm-frames`).
Level_07, "3:NEXT 3.5:NEXT 4:NEXT 5:USE", 17 s: the take-off at 5.00 s and the landing at 14.09 s, 4 spirals and 20
sparkles made with their seeds, 946 spiral updates with their 9,174 vertex pairs and 2,639 sparkle updates,
bit-exact; both calls at the original's frames, at her point within 0.015, and the climb and the point count equal
in all 946 updates. Shots at 6.0 s: the ribbons and the sparkles about her middle in both.

## 31. The splash and the screen's splashes: the wade's take (list B, list 7)

The wade's take (type 325, `0x466b20`, [TOOLS.md](TOOLS.md) §6.4) calls, after her `+0xd30`, `0x490350(its +0xc +
(0, 75, 0), 1.5, 1)` and `0x495cf0(10, +0x180)`.

**The splash** `0x490350(at, s, flag)` takes 21 billboards of list B. The other callers pass s = 1 and flag 0
(type 270's slot 6 `0x461df0` at a point 35 above, type 321's `0x456fa0` at its `+0x17c`'s `+0xc`) or s = 0.5
(`0x48c180`, the player's animation event of type 6, ported since step 155: §32). Type 270's (what the NPCs drop,
[NPC.md](NPC.md) §5.4) is ported since step 156, type 321's ([SPLATBIRD.md](SPLATBIRD.md)) since step 157.

- 20 drops (6 rand() each): life rand01 × 0.25 + 0.75 (`0x4bbf5c`, `0x4bc4f0`), the update `0x490580`, list 4,
  image 77 (`+ 0x5dd8`), uv 0, a turn of rand() % 512, side (s × 40 − s × 25) × rand01 + s × 25 (`0x4bd2c4`,
  `0x4bead8`), grey 0x80, alpha 0xff. A way `+0x58` = (r + r − 1, r, r + r − 1) (three rand01), normalized when its
  length ((x² + y²) + z², square-rooted) is above 0; the centre = at + s × 25 × way, then way × s × 400
  (`0x4bd478`).
- a flash (1 rand()): life 0.2, list 4, image 77 (the call first writes 74, `+ 0x5a30`, then 77), uv 0, a turn of
  rand() % 512, side s × 200 (`0x4bbd90`), grey 0x80, alpha 0xff, at at; the update `0x490810` with flag 1, else
  `0x4907a0`.

The drops' update `0x490580` is tool 1's drip's (`0x48a840`, §28) with a fall of 1000 (`0x4bbe20`) for 800: alpha
fistp((1 − t) × 255), the way's y less dt × 1000, a step along the way, then the turn on the screen through camera 0's
view matrix, uvs 0 between 90° and 270°. The flash's update picks its picture by its third of the life, _ftol(t ×
−3) reading a table of three backwards: 74, 75, 76 (`0x4907a0`) or 108, 109, 76 (`0x490810`, the wade's: a purple
splash), and grows its side by dt × 100.

**The screen's splashes** `0x495cf0(n, len)` sets `[0x5cea0c]` = 1, the mode `[0x5cea14]` = 0 (nothing else writes
it) and `[0x5cea10]` = n, and with W, H the render size (`[0x4ec378]` `+4`, `+8`) fills n elements of 0x20 bytes at
`0x5ce128` (room for 71), 5 rand() each:

| Offset | Set to |
|---|---|
| `+0`, `+4`, `+8` | x = (r × (W / n × 0.25 − c) + i × W / n) + c with c = W / n × −0.25; y = rand01 × (H − 120 − (H − 80)) + (H − 80); z = 0 |
| `+0xc`, `+0x10` | w = h = rand01 × 50 + 100 |
| `+0x14` | v, h's growth a second: rand01 × 15 + 7.5 |
| `+0x18` | time: len |
| `+0x1c` | its quarter of image 86: rand() % 3 |

So one splash in each tenth of the width, 80 to 120 above the screen's bottom, 100 to 150 across.

`0x495e00` runs in the pool's frame (`0x487a70`) before the walk, with the pool's dt, while `[0x5cea0c]` is set. It
takes an entry of the renderer's list 7 (`R+0x450`: image 86, `+ 0x68d0`; `+8` the flag 0x107, blended; `+0x14` all
cameras; `+0x30` 28 bytes a vertex) and first writes a triangle at (0, 0, 0, 1). Then for each element whose time is
above 0: alpha 0xcc; v −= dt × 1.6 while above 0 (not below 0); h += dt × v; under 0.3 s the alpha fistp(time × 680)
(`0x4bc314`, `0x4bf03c`); then the quad, x0 = x − w / 2 (`0x4bc4ec`): v0 (x0, y), v1 (x0 + w, y), v2 (x0 + w, y + h),
v0, v2, v5 (x0, y + h), z 0, rhw 1, colour alpha << 24 | 0x808080, its uvs (u0, v0, u1, v1) from (0, 1, 0.5, 0.5),
(0.5, 1, 1, 0.5), (0, 0.5, 0.5, 0) by its quarter: v0 (u0, v0), v1 (u1, v0), v2 (u1, v1), v5 (u0, v1); time −= dt.
When no element was drawn the flag is cleared. List 7 is drawn at the frame's end (`0x40b6ef`, `0x423d00`: FVF
0x144, z off, no culling), with the 2D. (The mode 1 branch, alpha fistp(time × 68) under 3 s and v += dt × 3, h +=
v × dt, is never taken.) So the screen gets ten purple splashes along its bottom that run down, h growing by 7.5 to
22.5 a second at first, and fade out over the last 0.3 s.

**The port** (step 154): `part_splash` (`PART_SPLASH`, `PART_SPLASH_FLASH`, `PART_WADE_FLASH`; the drops share
`drip`, the flash `splash_flash`), `part_splats` and `part_splats_tick` (`PartScreen`, `PartSplat`, `ParticlePool.scr`;
`part_frame` runs the tick first) in `src/particle.c`; `wade_take` calls both (the render size from the frame's 2D
list, 640 × 480 without one) and `draw_2d` adds the quads before the shoe's strips (`text_quad_raw` in `src/text.c`)
(`src/view.c`). `--anim-log`: `WADEFX t seed=before,after at=x,y,z`, and `SPLAT t i on= xy= w= h= v= time= idx=` for
each element in the frames the tick drew.

**Checked** with `out/b154/wtr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` (the splash's entry, each billboard made
with the seed, the drops' and flash's updates' entries and exits as raw words with camera 0's view matrix, `0x495cf0`'s
entry and elements, `0x495e00`'s elements before and after and its list entry's vertices) and `sh out/b154/run.sh
TRACE` (`out/b154/chk.c` runs them through `src/particle.c`). Level_03, her set above 760 at 5 s, 9 s: the take at
5.00 s in both; the 21 billboards with the seed after, the 10 splashes with theirs, 206 ticks of the screen (12,918
vertices), 1,216 drop updates and 13 flash updates, bit-exact. On the original's frames (`--vm-frames`) the port's
take comes one frame early with `--set-pos 5` and one late with 5.01: VM time 500 holds two of the original's frames,
and the original's set-pos lands after the first one's physics. Shots at 5.4 s: the splashes along the bottom in
both (at other places: the rand() stream on Level_03 was already off); the port's view of her at 5.1 s shows the
purple flash. The 60 s logs against step 153 byte-equal on all 15 levels, and the take's own run equal but for the
new lines (the same 171 rand(), the same seed at its end).

## 32. Her wade's steps: the splash and the ribbons (list T, list 4)

Her animation event of type 6 is in one clip, her wade's walk 1041 (`MocapCha`), at 0.3 and 0.8 s, with the record
0 or 1 (one u32). The player's listener `0x454be0` calls `0x48c180(her, mask)` with mask 1 << 26 for 0 and 1 << 25
for 1 (two of her marker nodes, `N+0xc`).

**The step** `0x48c180` takes a timer of list T (`0x48dd80`): +0 the life 10000 (`0x461c4000`), +4 0, the update
`0x48ba90`, +0x1c her, +0x20 the mask. Then `0x452ee0(0)`, `0x435360(mask, B, 2)`: the world matrix of her first
mesh node holding the mask, as 12 floats (rows 0..2 the axes, row 3 the point; −1 when her body was not posed this
frame, `+0x64` against the frame's counter). With it, +0x24..+0x38 = rows 0 and 1, +0x3c = the point, and the
splash `0x490350(the point, 0.5, 0)` (§31: 20 drops and a flash of 74, 75, 76, 121 rand()). Without it the timer is
kept with its words as they were.

**The update** `0x48ba90` finds the node again (`0x452ee0(0)`: player 0, not +0x1c); without it nothing happens
this frame. Its distance d from +0x3c, sqrt((z z + y y) + x x): past 100 (`0x4bb258`) +0 = 0 and the timer ends;
else

- the picture: fistp(d × 0.15) (`0x4befdc`), 14 at 15, through the table `0x4d21e8` (0x10057..0x10065, & 0xffff):
  the common images 87..101;
- for the two points (a, b, c) = (0, 0, −12) and (0, −13, −12) (`0x4d2224`): Q, the point through the node now,
  ((B6 c + B0 a) + B3 b) + B9 and so on, and P, the point through the step's levelled matrix (rows +0x24, +0x30,
  (0, 1, 0), +0x3c): x ((r1x b + r0x a) + px) + 0, y ((r1y b + r0y a) + py) + c, z as x;
- N = the node's axis 2 (B6..B8), negated when (0, 1, 0) · it is below 0; C = camera 0's forward (its `+0x24`,
  through `0x40c280` / `0x40c130` / `0x40dd50` into a buffer at +0x18), normalized ((z z + y y) + x x); R = N × C
  and F = C × R, normalized; W = C again, A = (0, 1, 0) × W and G = W × A, normalized (each when its length is above
  0, `0x4bb23c`, by 1 / it, `0x4bb250`);
- the ribbon for each point: the corners Q − 5 R (`0x4bbdd4`), Q + 5 R, P + 5 A, P − 5 A, the last three through
  `0x485cf0(M, v, out)` (v through rows 0..2 of M plus row 3, ((M6 vz + M3 vy) + M0 vx) + M9 for x, ((M7 vz + M1 vx)
  + M4 vy) + M10 for y, ((M8 vz + M2 vx) + M5 vy) + M11 for z) with M the matrix (R, F, C, Q) or (A, G, W, P) and v =
  (±5, 0, 0) (`0xc0a00000`, `0x40a00000`), into an entry of the renderer's list 4 (`0x48c250(image, 4, 0x18, 0)`:
  blended, all cameras, 24 bytes a vertex; +0x34 6 vertices, +0x18 sorted at Q, +0x24 a radius of 300): v0 = Q − 5 R
  (0, 0), v1 = Q + 5 R (1, 0), v2 = v3 = P + 5 A (1, 1), v4 = P − 5 A (0, 1), v5 = v0 (0, 0), all 0xff310f48.

So each step of her wade leaves two purple streaks 10 wide from her foot to where it stepped, whose picture follows
how far the foot has gone; they go once it is 100 away, and the steps she stands on stay until she moves.

**The port** (step 155): `part_wade_step`, `wade_t` and `part_wade_quad` (`PART_T_WADE`, `PartTimer.wd_*`; the
camera's forward through the host's `cam_f`) in `src/particle.c`; event 6 in `on_event`, `ph_cam_f` and the ribbons
in `draw_particles`' blended pass (`src/view.c`). `--anim-log`: `WSTEP t mask= node= seed=before,after at=` for each
step, and `WRIB t i mask= on= img= at=` with each ribbon's Q and four corners for each timer of the frame.

**Checked** with `out/b155/wtr.py LEVEL S DIR [--keys ...] [--setpos T:X,Y,Z] [--shot T]` (the step's entry and node
buffer, the update's timer, node and camera buffers, its ends and each ribbon's corners as raw words; the splash's
lines as in §31) and `sh out/b155/run.sh TRACE` (`out/b155/chk.c` runs them through `src/particle.c`, then step 154's
check for the splashes). Level_05, her set above 710 at 17 s, "17.7:RIGHT:9", 28 s: 14 steps in both, each within
a tick of the original's; their stored words, the 15 splashes' 315 billboards, 12,497 drop and 137 flash updates, and
1,124 updates of the steps (2,248 ribbons with their pictures), bit-exact; each step's end within 1 to 3 ticks of the
original's. Shots at 19.5 s: the purple streaks at her feet in both. The 60 s logs against step 154 byte-equal on
all 15 levels.

## 33. Type 321's blots: the screen splashed and wiped (list 7, list T)

Type 321 ([SPLATBIRD.md](SPLATBIRD.md)) splashes the screen when its bird's load lands: `0x48f790(70)` lays the
blots, `0x48f8b0` starts the wipe, and the pool's frame `0x487a70` runs `0x48f8e0` each frame (after `0x49c300`,
before the screen splashes' `0x495e00` of §31, with the game's dt `[0x55a110]`). The blots are the screen splashes'
twin: the same 0x20-byte elements (x, y, z, w, h, v, time, picture) in their own array of 70 (`0x5cd1e8`), drawn
the same way into the renderer's list 7, with a wipe across them.

| Static | Meaning |
|---|---|
| `0x5cdaa8` | the wipe's head (x, y, 0), in the render size's pixels |
| `0x5cdab4` | on: some blots are left |
| `0x5cdab8` | n |
| `0x5cdabc` | the wipe's clock |
| `0x5cdac0` | its emitter (the foam's, then the glints') |
| `0x5cdac4` | the bird's `+0x1b4` as the wipe last read it |
| `0x5cdac8`..`0x5cdacb` | the wipe on, the slide (`0x490310`), the ending, the glints' ping |
| `0x5cd1d4` | the reach squared, 10000 |
| `0x4d231c` | the frame clock of the last squeak (−1 at the start) |

**The blots** `0x48f790(n)`: on, the slide off; with W, H the render size (`[0x4ec378]` +4, +8), for each of n:
time 9999999 (`0x4b18967f`), v = rand01 × 15 + 7.5 (`0x4bbdf0`, `0x4bf020`), x = rand01 × (W + 100) − 100, y =
rand01 × (H + 100) − 100, z 0, w = h = rand01 × 270 + 80 (`0x4befc0`, `0x4bd4b0`), the picture rand() % 3 (a quarter
of image 86 each). `0x48f8b0`: the wipe on, its clock, emitter and level 0, the ending off.

**The frame** `0x48f8e0`: while on, a list-7 entry (image 86, flag 0x107, FVF 0x144) with a degenerate first
triangle, then for each blot whose time is above 0, alpha 0xcc unless:

- before the slide: within the wipe's reach (((dz dz + dy dy) + dx dx) < 10000, `0x48f860`) a time above 0.3 drops to
  0.3 (`0x3e99999a`); v −= dt × 1.6 (`0x4bedbc`), not under 0; h += dt × v; under 0.3 the alpha is fistp(time × 680)
  (`0x4bf03c`): wiped blots fade in 0.3 s;
- in the slide: under 3 s the alpha is fistp(time × 68) (`0x4bf038`); v += dt × 3, h += v × dt: they stretch down;

its six vertices (x − w / 2 .. + w, y .. + h, colour alpha << 24 + 0x808080) and time −= dt. None drawn: off.

The wipe, while on: in the ending (2 s): at 2 or more the wipe ends; clock += dt; on its first frame the sound 0x61
stops and 0x62 plays; every 0.4 s (`0x4bd2bc`) a glint (a timer of list T, life 1, at (rand01 × 520 + 60, rand01 ×
360 + 60), `0x4bf034`, `0x4bd480`, `0x4befc4`, the update `0x490240`), every other one with the sound 0x62. Else:
clock += dt, held to 5 × the bird's level (`0x4bdb38`, `0x4bbdd4`), k = clock × 0.2; the head at ((W + 100) k − 100,
cos(50 k) (H / 2 + 50) + (H / 2 − 50)) (`fcos`); when the clock moved, the squeak 0x63 if the frame clock is more
than 0.75 s past the last (`0x4bc4f0`); then foam along the head's path since the last frame, one each 0.025 of
the clock (`0x4bf024`): a timer of list T, life 0.6, at (kk × 740 − 100, cos(50 kk) × 290 + 190) for the point kk of
the path (fixed to 640 × 480, `0x4bf030`, `0x4bf02c`, `0x4bf028`), each shifted by rand01 × 20 − 10, the update
`0x4901b0` and the end `0x490040`. At a clock of 5 or with no blot left, the ending starts (clock 0).

**The timers**, each drawing a sprite through `0x457c10` (the 2D sprites, [HUD.md](HUD.md)):

- the foam `0x4901b0`: sprite 41 (`0x4cdfcc`: image 86's corner) at its point, scale ((1 − t) + 1) × 1.5, alpha
  fistp(255) until t 0.7, then fistp((1 − t) × 3.333 × 255), colour alpha << 24 + 0x909090, flag 0x107. Its end
  `0x490040` (the pool's walk calls it before the timer goes): 4 bubbles, each life rand01 × 0.4 + 0.3 (`0x4bf040`),
  at its point + rand01 × 60 − 30 in x and y, moving x at rand01 × 10 − 50 (`0x4bbdac`), the update `0x4900e0`;
- a bubble `0x4900e0`: vel.y −= dt × 160 (`0x4bead0`), the point += dt × vel; sprite 42, scale ((1 − t) × 0.5 + 1) ×
  0.5, past t 0.8 sprite 43 and scale × ((t − 0.8) × 10.000001 + 1) × 0.5 (`0x4bf044`); 0xff404040, flag 0x207;
- a glint `0x490240`: sprite 45 (`0x4ce01c`, image 102), scale t × 4 + 1, grey fistp(sin table[fistp(t × 256) &
  0x1ff] × 128) (`0x5cb804`), colour grey × 0x10101 − 0x1000000, flag 0x207.

`0x490310` (type 321's state 6): the slide on, each blot still there gets 7 s. `0x4902e0` (the respawn): off, the
wipe off, the sound 0x61 stopped, the level 0.

So the bird's load leaves 70 purple blots that drip down the screen; the player's presses push a foamy wipe across
in a wave, the blots it touches fade, and the end sparkles; given up, the blots slide off.

**The port** (step 157): `part_blots`, `part_blots_wipe`, `part_blots_end`, `part_blots_reset`, `part_blots_tick`,
`foam_t`, `foam_end`, `bubble_t`, `glint_t` (`PartBlots`, `PartSpr`, `PART_T_FOAM`, `PART_T_BUBBLE`, `PART_T_GLINT`) in
`src/particle.c`; the host's `bird_lvl`, `screen`, `clock` and `sound`, the blots' quads before the screen splashes'
and the timers' sprites before the shoe's strips in `draw_2d` (`src/view.c`). `--anim-log`: `BLOTSND t id stop`.

**Checked** with `out/b157/str.py` (SPLATBIRD.md §7) and `sh out/b157/run.sh TRACE` (`out/b157/chk.c`). Level_02's
wiped run: the blots' 70 places with their seed, the 1,680 frames (statics, the 70 elements, 15 sounds and the
vertices), 1,010 timers taken and 14,011 sprites, bit-exact (one frame's wipe byte differs in the trace only: the
hook at `0x48fd17` reads it before `0x48fd19` clears it); the given-up run: 3,974 frames with the slide and their
timers' 179 sprites, bit-exact. Shots at 36 s alike.

## 34. Type 120's dreams: the trails and the bursts (list B)

Type 120, MG_04's game ([DREAMTANK.md](DREAMTANK.md)), gives each good dream on the lanes a trail, and makes a burst
where the tank catches a dream (and at the win for each dream left). Both use the common bank's images 28..33. The
game's dt `[0x55a110]` drives them.

**The trail** `0x499cd0(at)` on an item's emitter (`+4`: the dream, `+8`: its clock), each tick of state 1. Here
`at` is the dream's marker (the first marker node with bit 1, its first point). The clock −= dt. At 0 or below:
clock += 0.05 (`0x4bbd98`), and one billboard (`0x48ddc0`). It starts at `at`, with side rand01 × 30 + 135
(`0x4bd470`, `0x4bf0c4`), turn rand() % 512, uvs 0, list 5 (added), alpha 0xff, image 28 (`+0x2220`), life 0.5 and
`+0x58` = 0x80 0x80 0x80 0xff. It then moves 100 towards the eye `[0x55a118]`: d = eye − pos, normalized when its
length ((dz dz + dy dy) + dx dx, sqrt) is above 0, pos = d × 100 + pos. Two rand() a billboard. The grey of the
first frame is what the slot's last particle left: the update sets it before the draw.

**Its update** `0x499e40`: each grey = fistp((1 − t) × its `+0x58` byte × 0.6) (`0x4bd2c0`), and side −= dt × 150
(`0x4bbd8c`). So the trail is a line of fading glows that shrink as the dream moves along the belt.

**The bursts** `0x499ef0(at)` (good) and `0x49a1a0(at)` (bad), on an item's emitter. Each makes 20 billboards. Each
starts at `at`, with side rand01 × 42 + 189 (`0x4bf0d0`, `0x4bf0cc`), turn rand() % 512, uvs 0, list 5, alpha 0xff,
the update `0x49a0c0`, life 0.5 and `+0x58` = 0x80 0x80 0x80 0xff. Its way `+0x5c` is (2r − 1, r × 0.9 + 0.1, 2r −
1) for three rand01 (`0x4bf0c8`, `0x4bb240`). The way is normalized when its length is above 0, then × (rand01 × 200
+ 300) (`0x4bbd90`, `0x4bbe10`). Then:

- good: k = rand() % 5. When k is odd, it is a heart: side × 0.5 (`0x4bbd50`), list 4 (blended), image 30
  (`+0x2490`), grey 0x80, turn 256, life 1. Otherwise image 29 (`+0x2358`) for k = 0, else 28;
- bad: always side × 0.5, list 4, image 33 (`+0x2838`), grey 0x80, turn 256 (life 0.5).

Six rand() a good billboard, five a bad one.

**Their update** `0x49a0c0`: on list 5 each grey = fistp((1 − t) × its `+0x58` byte), on list 4 the alpha =
fistp((1 − t) × 255) (`0x4bbf60`). The way's y −= dt × 800 (`0x4bb260`), then pos += dt × way. So a burst throws
sparkles and hearts (or dark puffs) up and out, and they fall and fade.

**The port** (step 158): `part_tank_trail`, `part_tank_burst`, and the updates `tank_trail` and `tank_burst`
(`PART_TANK_TRAIL`, `PART_TANK_BURST`; the way is `dir`, the start's grey `col`) in `src/particle.c`. The host is
`tk_trail` and `tk_burst` in `src/view.c`, with the game's dt.

**Checked** with `out/b158/ttr.py` and `sh out/b158/run.sh TRACE` (`out/b158/chk.c`, DREAMTANK.md §8). On three
runs of MG_04: 6,518 emitter calls (2,551 trails with their seeds), 9 bursts (180 billboards), 65,213 trail and
4,195 burst updates, all bit-exact. A reused slot keeps the grey and the way its last particle left, so the
replay's fresh slots cannot show them: those are not compared.

## 35. Type 102's whirlwind: the strips, the swirl and the ring (lists T and B, list 4)

Type 102 ([WHIRLWIND.md](WHIRLWIND.md)) has no mesh: what the player sees is this FX. Its first step calls
`0x493000(pos, up, h, r, c, npc)` with the NPC's `+0x3fc` (its point after each step), `+0x408` (0, 1, 0) and its
height h, radius r at the foot and radius c at the top (2000, 200, 1000 by default; Level_05 sends 436 [1000, 100,
300], Level_06 [500, 50, 300]).

**The emitter** is one timer of list T: life 1e6, update `0x493070`, `+0x1c` / `+0x20` the NPC's `+0x3fc` / `+0x408`,
`+0x24` h, `+0x28` r, `+0x2c` c, three clocks `+0x30`, `+0x34`, `+0x38` at 0, `+0x3c` the NPC. Each frame its update
asks the NPC (`0x4635b0`: 0 while its `+0x2e3` hides it, then nothing happens) and builds a frame about the axis u:
Q = (uz, −ux, uy), P = (uy uy − (−ux) uz, uz uz − uy ux, (−ux) ux − uz uy) (as tool 4's spirals, §30). Then:

- **Strips**, 5 a second on the frame's own dt (`[0x50d174]+0x28`): `+0x30` += dt, n = fistp(`+0x30` × 5),
  `+0x30` −= n × 0.2. Each is a timer of list T with update `0x493540` and four rand01: the turn `+0x38` = rand01 ×
  6.28; k = rand01 × (r − 0.2 r); its radii: lo = r − k, hi = 0.2 r + k, r0 `+0x30` = rand01 × (lo − hi) + hi, r1
  `+0x34` = r0 × c / r; θ = rand01 × 6.28 and `+0xc` = (sin θ P + cos θ Q) × k (fsin and fcos kept in the x87's
  precision). Its axis `+0x1c` = u, h `+0x28`, head `+0x2c` = 0, life h × 0.000909 + 0.3636 (`0x4bf080`,
  `0x4bf07c`), `+0x3c` the NPC's `+0x3fc`, `+0x44` the NPC.
- **The swirl**, 7 a second on the same dt: `+0x34` += dt, m = fistp(7 × `+0x34`), `+0x34` −= m / 7 (the rate is
  `0x4635b0`'s 1 × 600 × 0.011667). Each is a billboard of list B (two rand()): image 52, list 4, at the NPC's
  point, colour 0x65 0x71 0x80 with alpha 0x14, turn rand() % 500, side r, life h / 600, update `0x493b50`; `+0x58`
  = u, `+0x64` its climb (0), `+0x74` = 3 r, `+0x78` = 3 c, `+0x7c` = 600 its climb a second, `+0x80` = rand01 × 400
  + 600 its turn a second.
- **The ring** on the game's dt: `+0x38` −= dt; at 0 or below, `+0x38` += 0.2 and 10 billboards (two rand() each):
  image 18, list 4, side 220, life 0.8, turn rand() % 512, grey rand() % 28 + 100 (`0x41ffd0(100, 128)`), alpha
  0xff, update `0x493c30`; `+0x58` = (cos a, 0, sin a) normalized for a = i × 0.628, `+0x64` the NPC's point, `+0x68`
  = 1.

Every update below ends its entry (life 0) while the NPC's `+0x41c` is above 0, which its reset sets to 2.

**A strip's update** `0x493540`: head += the frame's own dt × 1100 (`0x4bf08c`). It has 15 points, or under 400
fistp(head × 0.0375) points (`0x4bf088`), none under 2. Point j is at h = head − j × 26.67 (`0x4bf084`). Its radius
is (r1 − r0) × h / height + r0. Its angle index k = fistp((h × 0.000909 × 10.44 + turn) × 81.53) & 511, through the
trig tables (`0x5cc814` cos, `0x5cb804` sin). The point is (cos Q + sin P) × the radius + h × the axis + the NPC's
`+0x3fc`. Then, per camera (`0x4936c8`), each point j gives a pair of vertices:

- (point + 2 w N, u, 0) and (point, u, 1);
- N = (point − eye) × the way along the strip (to the next point, the last one from the one before), normalized;
- w = (r1 × 30 / r0 − 30) × h / height + 30, that is 30 × the point's radius / r0;
- grey 100, alpha 255 below 0.7 of the height, then (1 − (h / height − 0.7) × 3.33) × 255 up to the top, then 0;
- u = j / (n − 1).

The pairs become triangles as tool 4's spirals do, in the renderer's list 4 with image 53, sorted at the NPC's
point.

**The swirl's update** `0x493b50`: climb += dt × `+0x7c` × u; pos = climb + the NPC's point; turn += fistp(dt ×
`+0x80`); side = (3 c − 3 r) × t + 3 r; past t = 0.8 the alpha is fistp((1 − (t − 0.8) × 5) × 20). So the haze
rises the whirlwind's height in its life and widens from its foot to its top.

**The ring's update** `0x493c30`: pos = the NPC's point + t × 500 × its way, then y += sin(t × 3.14) × 100;
side += dt × 200; alpha = fistp((1 − t) × 110). A ring of dust rolls out 400 from its foot every 0.2 s.

**The port** (step 159): `part_twister`, `twist_t`, `twist_strip`, `part_twist_verts`, `twist_swirl`, `twist_ring`
(`PART_T_TWIST`, `PART_T_TWSTRIP`, `PART_TW_SWIRL`, `PART_TW_RING`; `PartTimer.tw_*`) in `src/particle.c`. The host's
`twist` callback gives the NPC's point, axis, `+0x41c` and `+0x2e3` (`ph_twist`, `src/view.c`), and the pool's `fdt`
is the frame's own dt. The strips are drawn with the eye of the frame being drawn.

**Checked** with `out/b159/wtr.py` and `sh out/b159/run.sh TRACE` (`out/b159/chk.c`, WHIRLWIND.md §8). On Level_01:
334 emitter runs (22 strips and 250 billboards with their seeds), 924 strip updates (12,187 points, each with its two
vertices), 1,600 swirl and 4,200 ring updates, all bit-exact.

## 36. Type 326 comes back: the shards and the puffs (lists T and B)

Type 326 ([TOOLS.md](TOOLS.md) §9.5) starts two timers of list T as it comes back, both stepped by the pool's walk
with the frame's own dt `[0x55a110]`:

**`0x492670(pos, obj)`**, at its state 0's end: a timer of life 3 at the object's `+0xc`, `+0x1c` and `+0x20` 0,
the object at `+0x24`, the update `0x492910`: `+0x1c` and `+0x20` −= dt (only `+0x1c` is read); when `+0x1c` is out:

- while its age is 2 or less (`0x4bbdc0`): `+0x1c` += 0.13 (`0x4bf06c`) and 5 shards in a line, i = 0..4, each at f
  = ((0.25 i) − 0.5) × 200 along the object's `+0x34` (its first axis) from the timer's point, along (cos 1.256 i, 0,
  sin 1.256 i) normalized (`0x4bf000`) from its own point, with the update `0x492d30`;
- after: `+0x1c` += 0.2 and 8 shards in a ring from the timer's point, along (cos 0.785 i, 0, sin 0.785 i), with the
  update `0x492c80` (type 11's shard, [TOOLS.md](TOOLS.md) §10.9; unlike type 11's hit, no 50 along the way first).

Each shard (`0x48ddc0`): life 0.8, list 4, uv 0, the turn rand() % 512, side 100, image 18 (`+ 0x15f0`), grey 0x80,
alpha 0xff, its start `+0x64` = its point, both 50 up, `+0x70` = the timer's t. `0x492d30` is `0x492c80` with
fistp((1 − t) × 128) (`0x4bb234`) for 255: at start + t 200 along the way, plus sin(3.14 t) × `+0x70` × 60 up, side
+= dt × 100.

**`0x492630(pos)`**, at its state 1's end: a timer of life 1, the update `0x4926c0`: `+0x1c` and `+0x20` −= dt (only
`+0x20` is read); when `+0x20` is out, += 0.1 (`0x4bb240`) and 3 puffs (`0x48ddc0`), i = 0..2: life 2, uv 0, odd i
list 4, side 85, image 12 (`+ 0xea0`), even i list 5, side 35, image 16 (`+ 0x1380`), grey 0x80, alpha 0xff; a way
(2r − 1, r − 0.5, 2r − 1) of three rand01 (`0x41fff0`) normalized (the squares summed (x² + y²) + z²); the
timer's point with y = (rand01 × 230 + y) + 70 (`0x4bf068`, `0x4bd6f0`), then rand01 × 20 + 30 along the way; `+0x74`
= rand01 × 512 (7 rand() a puff). Their update `0x492870`: grey (list 5, halved) or alpha fistp((1 − t) × 255),
dt × 150 along the way (`0x4bbd8c`), `+0x74` += dt × 100 and the turn `+0x20` = fistp(`+0x74`).

So a type 326 coming back throws a line of shards across itself for 2 s, then rings for 1 s, and puffs rise out of
it for 1 s as it opens.

**The port** (step 176): `part_t326_rise`, `t326_rise_t`, `part_t326_puff`, `t326_puff_t`, `t326_puff_upd`
(`PART_T_T326_RISE`, `PART_T_T326_PUFF`, `PART_T326_SHARD`, `PART_T326_PUFF`; the ring is `PART_CRATE`;
`crate_shard` takes the alpha's full value) in `src/particle.c`. The object's axis is kept in the timer (`vel`):
type 326 never turns. `Particle.spin` is `+0x74`.

**Checked** with `out/b176/py/str.py Level_04 80 DIR --setpos "65:-1400,100,-3000" --keys "66:NEXT 68:USE"` (the
five planters 696..704 listed at 65 s, 700 converted at 68.79 s), `python out/b176/mk.py TRACE in.txt exp.txt;
out/b176/chk.exe < in.txt > got.txt; python out/b176/cmp.py exp.txt got.txt`: 760 shards and 198 puffs as made,
511 timer steps' seeds and 19,474 shard and puff updates, all bit-exact.

## 37. A dandelion's seeds (list B)

A dandelion (type 300, [TOOLS.md](TOOLS.md) §10.11) blows its seeds on message 475 (`0x497b00` → `0x4975d0(pos,
way)`, from its handler, so in the VM's tick): 20 of list B (`0x48ddc0`), each at the head's point (`+0xc` of its
billboard, 50 over the object) + 10 up (`0x4bb238`), life 10, list 4, uv 1, side 30, image 64 (`+ 0x4e00`), grey
0x80, alpha 0xff, the update `0x497760`. Their draws, 6 rand() a seed: the turn `+0x20` = 0x80 − `0x41ffd0(0, 0x80)`
(rand() % 128); its way `+0x58` = the dandelion's way + (r × 0.5, r × 0.5, r × 0.5 − 0.25) (`0x4bbd50`, `0x4bbf5c`),
normalized (the squares summed (z² + y²) + x²), × (r × 7 + 1) (`0x4bbe14`); `+0x6c` = `+0x6d` = 0; the phase `+0x68`
= r.

Its update `0x497760`, with the walk's dt `[0x55a110]` and its age before the step:

- while the turn is above −10, it goes down by fistp(dt × 80) (`0x4bd4b0`); then it wobbles: k = fistp((phase + age) ×
  1000) & 511 (`0x4bbe20`, the sign kept as `%` keeps it, then masked), turn += 1 − fistp(sin[k] × 2.5 + phase)
  (the table `0x5cb804`, `0x4bd784`);
- the first time its age is past 0.1 (`0x4bb240`), `+0x6c` = 1 and its way × 0.25;
- from 1.5 to 2.5 s (`0x4bbdec`, `0x4bd784`), with u = age − 1.5: image 64 at alpha fistp((1 − u) × 255), drawn at
  once (`0x486d90(this, 0, 0)`: a second quad), then image 62 (`+ 0x4b90`) at alpha fistp(u × 255), which the walk
  draws; after 2.5 s it stays image 62 at the last alpha;
- from 9 s (`0x4bbe04`), alpha fistp((1 − (age − 9)) × 255);
- then a step of its way: pos += way, a frame's, not dt's.

So the seeds fly off along the dandelion's way, slow to a quarter at once, turn and sway as they drift, change from
image 64 to 62 in their second second and fade out in their last.

**The port** (step 177): `part_dandelion` and `dandelion_upd` (`PART_DANDELION`) in `src/particle.c`; the way is
`Particle.org`, the phase `phase`, `+0x6c` `flag`. The second quads go to the pool's `xq` (cleared by each walk),
which `game_frame` adds to the hives' list after the walk, so they are drawn and sorted with the walk's.

**Checked** with `out/b177/py/ptr.py Garden 20 DIR --setpos "5:12613.8,506.7,181.8"` (her into volume 72, the three
dandelions blown at 5.38, 6.40 and 7.41 s), `python out/b177/mk.py TRACE in.txt exp.txt; out/b177/chk.exe < in.txt >
got.txt; python out/b177/cmp.py exp.txt got.txt`: the 60 seeds as made (seeds after each), their 24,700 updates and
2,060 second quads, bit-exact.

## 38. Type 160's spray (list B)

Type 160 (class `0x46a820` on the sphere base `0x466260`, vtable `0x4be254`, size 0x190) is a spray of glowing rings
that the scripts start with message 420 `[obj]`. There are five: Level_07's 1223, 1224 and 1225 (model 23, at the end
of the level: when its global state 50 starts, 420 to 1223, to 1224 0.5 s later and to 1225 at 1 s) and MG_05's 1375
and 1376 (model 38: when she enters volume 572, with message 1510's fireworks).

**The class.** Slot 1 `0x46a870`: `+0x164` &= ~0x1f, `+0x179` = 0. Slot 2 `0x46a890`: the base reset `0x456840`, then
`+0x174` = `+0x175` = `+0x178` = 0. Its handler `0x46aa20` (slot 15): 420 calls slot 34, 421 calls slot 2 (no script
sends 421), and anything else goes to the base handler `0x456a40`. The radius `+0x170` stays the constructor's 40.

- **The start**, slot 34 `0x46a940`: the object's first marker node of bit 1 (`0x4372c0(1, out, 0)`), the second point
  less the first, normalized (the squares summed (z² + y²) + x²), kept at `+0x17c`; then `0x499860(+0xc, +0x17c,
  &+0x174)` and `+0x178` = 1 (started).
- **Its tick**, slot 6 `0x46a8b0` (the walk's, for the frame's listed objects). When started: if `+0x174` is set and
  `+0x175` is not, the start again (slot 34 through the vtable); then the sphere tick `0x466390` (`+0x175` = `+0x174`,
  `+0x174` = within 5000 of the camera and the sphere of radius 40 in its view). Then, if `+0x174` and `+0x178` are
  both set, sound event 0x1e on the object (`0x456200`) unless `+0x179` already says it is on (`+0x179` = 1);
  otherwise, if `+0x179` is set, the sound stopped (`0x456240`) and `+0x179` = 0. So the spray starts a second time
  in the tick after the object first comes into view, and again each time it comes back into view.
- **Slot 18** `0x46aa50`, when it leaves the frame's list: the base's `0x42de10`, the sound stopped, `+0x179` = 0.
- Slot 35 `0x46aa00` clears `+0x174`, `+0x175` and `+0x178`. Slot 33 is the sphere classes' `0x466410`.

**The spray** `0x499860(pos, way, flag)`: 100 of list B (`0x48ddc0`), i = 0..99, each:

| Field | Value |
|---|---|
| `+0` life | 2 |
| `+4` age | −(i / 10) × 0.1 (`0x4bb240`): ring i / 10 waits that long |
| `+0x1c..+0x1f` | black, alpha 0xff (list 5 adds it, so it does not show while it waits) |
| `+0x20` turn | `0x41ffd0(0, 0x200)`: rand() % 512, its one draw |
| `+0x24` side | 90 |
| `+0x30` image | 42 (`[0x50ba1c]` + 0x3330) |
| `+0x34`, `+0x38` | uv 0, list 5 (added) |
| `+0xc`, `+0x58` | pos (the object's `+0xc`) |
| `+0x64` | way |
| `+0x70` | its place on the ring, (i % 10 + 5) × 14 steps of the 512-step tables (70 to 196) |
| `+0x78` | 1, not lit yet |
| `+0x7c` | flag (the object's `+0x174`) |
| `+0x80` | 0 |
| `+0x88` | the update `0x4999a0` |

**Its update** `0x4999a0`, with the walk's dt `[0x55a110]` (the frame's own, after Game::Frame's store) and its age:

1. While its age is below 0 (`0x4bb23c`), nothing.
2. The first time (`+0x78`): `+0x78` = 0, grey 0x80, alpha 0xff.
3. If the byte at `+0x7c` (the object's `+0x174`) is 0, `+0x80` = 1, for good.
4. Past age 1 (`0x4bb250`): with `+0x80` set its life = 0 and it returns (the walk takes it out at its next pass);
   else age −= 1, pos = `+0x58`, side 50, grey 0x80, alpha 0xff. So each ring goes round once a second while the
   object is in view, and ends at the end of its round once it is not.
5. Its place: with k = `+0x70` & 0x1ff, A = cos[k] (`0x5cc814`), B = sin[k] (`0x5cb804`), n = √(B² + A²); if n > 0,
   A and B are divided by it (× 1 / n). With a = age × 2.4 (`0x4bf0c0`), v = (0, A, (2 − a) × a + B) (`0x4bbdc0`).
   F = `0x489640(way)` (the frame whose row 2 is the way); w = v.z F2 + v.y F1 + v.x F0, summed as (F2.x z + F1.x y)
   + F0.x x for x, (F2.y z + F0.y x) + F1.y y for y and z.
6. Toward the camera: e = `0x40c070(0, out)` (camera 0's eye), d = e − `+0x58`, normalized ((z² + y²) + x²); G =
   `0x489640(d)`; r = w.z G2 + w.y G1 + w.x G0, summed (w.z G2 + w.y G1) + w.x G0 in each of x, y, z.
7. pos = r × (age × 300) + `+0x58` (`0x4bbe10`, the product stored as a float first).
8. side += 175 / (1 / dt) (`0x4befd8`; the division by 1 / dt, each step a float).
9. From age 0.875 (`0x4bf0bc`): f = 1 − (age − 0.875) × 8 (`0x4bb230`): grey `_ftol`(f × 128), alpha `_ftol`(f × 255)
   (`0x4bb234`, `0x4bbf60`): out over its last eighth of a second.

So each ring of ten sits on a quarter circle about the way, rises along it and falls back ((2 − 2.4 age) 2.4 age
peaks at age 0.42), all of it set in the frame that faces the camera, spreading 300 units a second while it grows
175 units a second, and fades in its last 1/8 s; the ten rings follow each other 0.1 s apart.

**The port** (step 178): `part_t160` and `t160_upd` (`PART_T160`) in `src/particle.c`, `Particle.dying` for `+0x80`
(org, dir, idx, flag and owner for the others; the owner is the object's slot, its `+0x174` asked through the host's
`obj_seen`, its eye through `eye`); the class in `src/view.c`: `t160_start` (messages 420 / 421 in the drain),
`t160_tick` from `class_tick` for the listed ones, `spin_unlisted` for slot 18 (`Obj.pw_on` is `+0x178`, `pw_was`
`+0x175`, `seen` `+0x174`, `t160_snd` `+0x179`). `--send T:ID,ARG,..` (a test) queues a message after the first VM
tick at T s or later, as if a script had sent it then (`SENDTEST` in `--anim-log`).

**Checked** with `python -I out/b178/py/ttr.py Level_07 76 DIR --setpos "70:122700,-3400,4200"` (her into the end's
volume: the scripts send the three 420s at 70.08, 70.70 and 71.20 s there): `python out/b178/mk.py TRACE in.txt
exp.txt; out/b178/chk.exe < in.txt > got.txt; python out/b178/cmp.py exp.txt got.txt` replays the 500 particles as
made (the seed after each) and their 23,660 updates bit-exact. On the original's frames (`--vm-frames`, the port's
`--set-pos 70.01:...`) the messages, the starts again, and the sound on come in the same frames for all three (1225
is never in view there). MG_05's pair is not reached in a free run (the ride crashes without steering).

## 39. The sparkle (list T, then list B)

`0x493ce0(pos)` has two callers: tool 2's planting of a dream plant (`0x483f1c`, at the point the plant starts at,
before its sound event 9) and a gift stand's buy (type 340's `0x464350`, at the stand's `+0xc`, [COLLECT.md](COLLECT.md)
§9). It takes a timer of list T (`0x48dd80`): life 1, age 0, pos, both clocks `+0x1c` and `+0x20` at 0, the update
`0x493d20`.

**Its update** `0x493d20`, with the game's dt `[0x55a110]`: both clocks −= dt. When `+0x1c` is at 0 or below, it
adds 0.2 (`0x4bbde4`) and throws a ring of 8 (i = 0..7) of list B: life 0.8, age 0, list 4, uv 0, the turn rand() %
512 (`0x41ffc0(0x200)`, its one draw), the update `0x494040`, side 100, image 18 (`[0x50ba1c]` + 0x15f0), grey 0x80,
alpha 0xff; its way (cos 0.785 i, 0, sin 0.785 i) normalized as type 326's ring (§36; no 50 up here), pos and its
start `+0x64` = the timer's pos, its lift `+0x70` = the timer's t. When `+0x20` is at 0 or below, it adds 0.05
(`0x4bbd98`) and makes 3 (i = 0..2): life 2, uv 0, the update `0x4940f0`; i odd: list 4, side 85, image 12 (+ 0xea0),
even: list 5, side 35, image 16 (+ 0x1380); grey 0x80, alpha 0xff; a way of three rand01 (2r − 1, r − 0.5, 2r − 1,
`0x41fff0`) normalized, pos = the timer's with y = (rand01 × 350 + y) + 150 (`0x4bc4d8`, `0x4bbd8c`), then rand01 ×
20 + 30 along the way, the turn `+0x74` = rand01 × 512 (7 draws each). Both clocks start at 0, so the first tick
throws a ring and three: the traced buy's made 6 rings (48 shards) and 21 threes (63) in its second.

`0x494040` is type 11's shard update `0x492c80` instruction for instruction (at start + t 200 along the way, + sin(3.14
t) × lift × 60 up, side += dt × 100, alpha `fistp`((1 − t) × 255), or grey half that in list 5), and `0x4940f0` type
326's puff update `0x492870` (§36).

**The port** (step 179): `part_sparkle` and `sparkle_t` (`PART_T_SPARKLE`; `+0x20` in `PartTimer.pw_a`) in
`src/particle.c`, the billboards as `PART_CRATE` and `PART_T326_PUFF`; `src/view.c` calls it from `tool_plant` and
`t340_buy`.

**Checked** with step 179's trace of a stand's buy (`out/b179/py/gtr.py`, its SU / SA lines: each timer update's words
and seed, each billboard as made): `python out/b179/mk.py TRACE in.txt exp.txt; out/b179/chk.exe < in.txt > got.txt;
python out/b179/cmp.py exp.txt got.txt` replays the 111 billboards made bit-exact (and the seed after each update but
two, where another caller drew once in between). plantcmp's saved Level_07 run is unchanged.
