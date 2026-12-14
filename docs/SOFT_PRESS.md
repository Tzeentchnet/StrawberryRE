# The soft presses: message 122 [inst, 3]

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe makes an object's floor give way
under the player and spring back. Examples are Level_03's mushrooms and the many plants and props the levels' init
scripts list. Ported in `src/soft.c` and `src/view.c` (`--view`), checked live against the original with
`tools/movecmp.py` (§6). Written for ROADMAP Phase 5 (2026-12-04).

The x87 runs at 24-bit precision: Direct3D sets it so when the device is created without `D3DCREATE_FPU_PRESERVE`
(the flags are 0x44), and `tools/movecmp.py` reads the control word 0x007f in her update (2026-12-11). So every x87
operation rounds to a float. Since 2026-12-11, `src/soft.c` computes in `float` throughout, in the original's order
of operations, which gives the original's results bit for bit (§6).

## 1. Message 122 and the behaviours

Message 122 [inst, kind] (base instance handler `0x43a7d0`, case `0x43a820`) gives the object a behaviour at
`inst+0x98`, then calls the behaviour's slot 11 (its init), which ends with slot 2 (its reset). An earlier behaviour
is replaced and not freed.

| kind | vtable | size | init | Scripts |
|---|---|---|---|---|
| 1 | `0x4bc324` | 0x88 | `0x4adf50` | Garden 1, Level_04 5, Level_06 5. Not ported |
| 3 | `0x4bc354` | 0xd0 | `0x4b2160` | Level_01 157, Level_02 126, Level_03 137, Level_04 13, Level_05 29, Level_06 16, Level_07 63, Level_08 101 |
| any other | `0x4bc384` | 0xc4 | `0x4aa550` | none |

This document covers kind 3, the soft press. Its slots:

| slot | function | |
|---|---|---|
| 0 | `0x43bc50` | the dtor (`0x4b2040`) |
| 1 | `0x4b3210` | the tick (§4) |
| 2 | `0x4b25b0` | the reset (§2) |
| 3 | `0x4b55b0` | the weight is lifted: every point's force is set to 0 |
| 5 | `0x4b5600` | the player stands at p (§5) |
| 6 | `0x4b5120` | message 123 (§3) |
| 9 | `0x44f750` | returns 1: tick only near the player (§4) |
| 11 | `0x4b2160` | the init |

Almost every object the scripts give one has a single press node: a box of 8 points and 6 quads. On Level_02, 11 of
them have 18 points (two 9-gons and 9 quads).

## 2. The body

**The init** `0x4b2160` keeps the instance's matrix and position (`inst+0x34..+0x54`, `+0xc`) at B`+0x58..+0x84`,
and the position at B`+0xc` (the base) and B`+0x7c` (home). Each press node (S`+0x54`/S`+0x58`) gets a 32-byte entry
at B`+0x20`:

| Field | Meaning |
|---|---|
| `+0` | N`+0x44` points |
| `+4`, `+8` | per point: 10.0 and 3.0 (used only by the world collision, §4) |
| `+0xc`, `+0x10` | per point: the last step's position and the current one, in world space |
| `+0x14` | per point: the force; only y is written (§5) |
| `+0x18`, `+0x1c` | the springs: {?, a, b, rest length}, 16 bytes each |

It sets the parameters B`+0x98..+0xb0` to 10, 100, 0, 300, 30, 0, 200 and B`+0xb8` = 2 (§3).

**The reset** `0x4b25b0` (slot 2):

1. B`+4` = 1 (active). The instance's matrix and position go back to B`+0x58..+0x84`. The instance is posed with them
   (its slot 3, with `+0x98` cleared for the call).
2. Each node's points go through its posed matrix into world space. The last step's positions equal the current ones,
   and the forces are 0.
3. **The springs.** For each polygon of the node (N`+0x40`, in order), with its vertices v0 … v(n−1):
   - its ring: the edges from v(n−1) to v0, then from each vertex to the next;
   - the diagonals from v0 to v2 … v(n−2);
   - the edge from v1 to v3. A triangle would read its record's padding here; there are none in the press nodes of the
     scripts' objects.

   An edge goes in only if neither (a, b) nor (b, a) is there yet (`0x4b56c0`). Its rest length is the distance
   between the two points now. A box has 24 springs: 12 edges and two diagonals on each of its 6 faces.
4. B`+0xbc` (the anchor) = node 0's point 0.
5. **The map back.** q0, q1 and q2 are node 0's first three points minus the centroid of all its points. Each q goes
   into the instance's frame: the three dot products with the matrix's rows. The original treats the matrix as a
   rotation, so its transpose stands for the inverse. The centroid goes in the same way, less the position. Those four
   rows make an affine map, and its inverse is kept at B`+0x28..+0x54`.
6. B`+0x24` = 0, B`+0xb4` = 0, B`+0xc8` = B`+0xcc` = 0.

The centroid is summed on the FPU stack, x there and y and z stored, which at 24 bits comes to the same floats. The
inverse (`0x4b2ef7..0x4b3170`) rounds each 2 × 2 product first. Its determinant is ((((A22·A11)·A00 − (A21·A12)·A00)
− (A22·A10)·A01) + (A20·A12)·A01) + (A21·A10)·A02 − (A20·A11)·A02, and its translation row is summed term by term in
the same way (`soft_reset`).

## 3. Message 123 [inst, sub, a, b] (`0x43a8ba` → slot 6 `0x4b5120`)

| sub | |
|---|---|
| 0 | the reset (slot 2) |
| 1 | B`+0x18` = object a: each tick copies its position to the base B`+0xc` |
| 2 | object inst gets `+8` bit 0x20; B`+0x94` = object a, which the body is pushed towards in place of home |
| 3 | a parameter set (below) |
| 4 | parameter a (0–6: B`+0x98 + 4a`) = b as a float; a = 7: B`+0xb4` = b, which turns on the world collision |

| set | `+0x98` | `+0x9c` | `+0xa0` | `+0xa4` | `+0xa8` | `+0xac` | `+0xb0` | `+0xb8` |
|---|---|---|---|---|---|---|---|---|
| 0 | 2.5 | 100 | 190 | 450 | 4 | 0 | 200 | 2 |
| 1 | 10 | 100 | 180 | 300 | 25 | 0 | 500 | 1 |
| 2 | 10 | 2 | −35 | 150 | 50 | 6.6 | 12 | 1 |
| 3, 4 | 2 | 80 | −65 | 50 | 150 | 5 | 500 | — |
| other | 10 | 100 | 0 | 300 | 30 | 0 | 500 | — |

Set 3 runs on into set 4's stores, so both end the same. No script sends 123, so every soft press runs with the
init's parameters.

The parameters:

| Field | Meaning |
|---|---|
| `+0x98` | the base spring: a point below the base is pushed up by its depth × this / 100 a step |
| `+0x9c` | that push's cap |
| `+0xa0` | the base's depth below the object's position |
| `+0xa4` | the reach of her weight |
| `+0xa8` | her weight at the centre, tapering to 0 at the reach |
| `+0xac` | her weight everywhere within the reach |
| `+0xb0` | the vertical speed limit of a point below the base: this / 10 a step |
| `+0xb4` | the world collision (§4) |
| `+0xb8` | which bounce sound to play: 1 or 2 |

## 4. The tick (slot 1 `0x4b3210`) and the step `0x4b3570`

`0x402990` (from the frame `0x403000`, after the player's update in `0x4028b0`) walks the frame's object list. For each
listed object with `+8` bit 0x80 (it passed its cull) and kind 1 that has a behaviour, it calls slot 9. If that returns
1, as the soft press's does, the behaviour ticks only when the player's position (App`+0x9c`, `+0xc`) is less than 800
from the object (squared distance below 640,000, `0x4bb25c`). Otherwise it always ticks. Nothing ticks while App`+0x190`
has bit 8.

The viewer (2026-12-11) takes the frame's list and its cull from `tick_list` (`Obj.stamp`, `Obj.drawn`): before the
first list, every attached press within 800 ticks. On Level_03, 1162 stops at 1.46 s in both, where she is still
about 630 from it; on distance alone the viewer ticked it until 1.67 s.

Under page 0x20 the first tick is in the frame that closes the page, with that frame's dt: on a fresh Level_03 run,
B`+0x24` is 0 under the page and 0.0070425 s, that frame's dt, at the next frame. With `--vm-frames` the viewer ticks
the presses in that frame (`frame_p`) and not in its tick 9 ([VM.md](VM.md) §5). It had ticked them in tick 9 with
0.01 s, so every press stepped about 0.003 s early (one frame early at times) for the whole run.

**The tick**, when active (B`+4`):

1. With a followed object (B`+0x18`), the base B`+0xc` = its position.
2. B`+0x24` += the frame's dt (`[0x50d174]+0x28`). While it is at least 0.02 (`0x4bbdb8`): a step, then B`+0x24` −=
   0.02. The collision globals are saved around the steps (`0x414be0`, `0x414d00`).
3. **The matrix.** c = node 0's centroid, and q0, q1, q2 = its first three points minus c. The instance's matrix row r
   = Σk W[3r + k] q_k and its position = Σk W[9 + k] q_k + c, with W at B`+0x28`. Undeformed and at rest, that gives
   back the reset's matrix. So the model, its floor and its volumes follow the body: it sinks, tilts and squashes as a
   whole. On an instance whose path runs, the path follower overwrites the position before each pose
   ([FORMAT_INS.md](FORMAT_INS.md) §4.1): it moves along the path with the body's tilt.

**The step**, for each node:

1. **The velocities.** v = position − last position, then v.y −= 1.3199999 (`0x4bf820`, the gravity: the float
   0x3fa8f5c2, one ulp under the float nearest 1.32, §6). The last position =
   the position. c1 = the centroid now and c2 = the centroid after v. k = 3 · max(10 − |c2 − c1|, 0).
2. **The substeps.** n = ⌊|v|max / 180⌋ + 1 (`0x4bf834`). Each substep moves every point by v / n, then:
   - **the collision** (B`+0xb4` set): the points against the world's polygons (`0x415740`, `0x415a80`, `0x415b80`,
     `0x4ad3b0`), which give each point a push D. Not ported: no script turns it on, so D = 0;
   - **home** (first substep only). From c2 to home (B`+0x7c`, or B`+0x94`'s position) in xz, normalized: a distance
     over 42 (`0x4bf0d0`) moves every point 0.42 (`0x4bf818`) that way;
   - **each point:** y −= its force (§5). Below the base (the base's y − B`+0xa0`) it is pushed up by depth ×
     B`+0x98` / 100, at most B`+0x9c`. Its rise since the last step is then kept within ±B`+0xb0` / 10. B`+0xb8` picks
     a bounce sound through the callback B`+0xc8` (`0x4b49c6`, `0x4b4a51`), gated by B`+0xcc` against the clock
     `[0x50d174]+0x20` (+1600.2 for sound 1, +0.1 for sound 2). The callback is 0 after the reset;
   - **the anchor:** its y follows node 0's point 0. Unless the instance has a trajectory (`inst+0x8c`), a point 0
     more than 15 from it (`0x4bbdf0`) is moved by (distance − 15) × 0.001 (`0x4bee08`) times the vector to it;
   - **the springs**, 8 times: every spring from the last to the first, then from the first to the last. With the
     weights wa = |D_a| + k + 0.1 and wb = |D_b| + k + 0.1, the length L and the unit vector u from a to b,
     a moves by −(rest − L) wb / (wa + wb) · u and b by (rest − L) wa / (wa + wb) · u. With D = 0, the weights are
     equal and each spring is restored in full.
3. **The damping.** The last position's x and z move 0.02 of the way to the position: the next step keeps 98 % of the
   horizontal velocity.

## 5. Her weight

Her physics `0x478f50`, after the ground test (`0x4795b9`):

1. the last object she pressed (`+0x3d4`) has its weight lifted (its behaviour's slot 3);
2. if she is on the ground and her contact `+0x318` is an object with a behaviour, its slot 5 runs with the contact
   point `+0x32c` (her feet) and (0, 1, 0), and the object becomes `+0x3d4`.

The ground test makes the object her contact whenever the floor it settles on is an instance's (`0x4b731e`: floor type
3 in `0x4ec1f0`): from the ray, or from the floor under the ray's start. A floor of the world makes the contact 0.

**The platform motion** (ported 2026-12-11). On every hit the ground test keeps the contact (`0x4b6ef0`, her `+0x314`
record C; type 3 in C`+0` keeps the old one):

- an object hit: C`+4` = the object, C`+8` = its press node (`0x4ec208`), C`+0x18` = the hit point (her feet),
  C`+0xc` = that point in the node's frame (the inverse of its posed matrix, `0x4a9e60`), C`+0x30` = the floor's
  normal and C`+0x24` the normal in the node's frame; then type 2;
- a world hit: the same with no object, type 0;
- no hit: `0x4b6aa0` clears C`+0`, C`+4` and the normal (0, 1, 0).

Her physics (`0x4791aa`) then aims the sweep at her feet + the platform motion (`0x4b6ac0`) + the step. The motion is
C`+0xc` through the node's posed matrix now (`0x438490`; the object is posed first when its `+0x64` is not the
frame's count), less C`+0x18`; 0 without an object. A press ticks after her update, so she rides it down one frame
later: on Level_03 at 2.17 s 1165 sinks 2.53 in one step, past the ground test's reach of 2.2. Without the motion,
she stayed up and fell after it.

`0x4a9e60` (M, s1, s2, s3, out) inverts by cofactors. `0x4b6ef0` passes the scales 1, 2 and 3, which are unequal, so
the general path runs (`mat34_inverse_x87`). With equal scales it returns the transpose over s².

**The press** `0x4b5600`(0, p, dir). For each point, d = its distance to p in xz, at most R = B`+0xa4`. Its force =
(((R − d) / R) · B`+0xa8` + B`+0xac`) · 0.1 · dir.y. With the init's parameters that is up to 3 a substep under her
feet, and nothing 300 away. The force stays until the next physics frame lifts it, so it acts in every step in between.

## 6. Check

`tools/movecmp.py` also logs, per frame, every object she has stood on (contact type 2): its position `+0xc`, its
matrix `+0x34..+0x54`, its behaviour's node 0 point 0 and B`+0x24` (SOFT lines, `acc=`). The viewer's `--anim-log`
writes the same for the soft presses she has stood on. `--soft N[,N..]` logs those objects from the start
(`StrawberryRE.exe --soft-log`). Each body springs from its reset on, before she reaches it. The tool aligns the two
by the lag that best fits the object's height over its first 2 s.

**With the original's frames** (`--frames`, 2026-12-11), on three runs of Level_03 (the saved one and two fresh ones):
B`+0x24` is the original's to 7 digits in every frame, and all four presses are within 0.01 to 0.17 of it for the
whole run, 1162 included. Her path is within 0.08 of the original's at every tick (580 of 580; 415 before). It took
these fixes:

- the presses' first tick in the frame that closes the page (§4);
- the first step of a scripted jump with the frame's dt ([PLAYER_MOVE.md](PLAYER_MOVE.md) §8.1);
- the platform motion (§5);
- her physics during the bumper's flight, whose ground test lifts her weight off 1165 at 2.22 s
  ([PLAYER_MOVE.md](PLAYER_MOVE.md) §7.2);
- the cull (§4).

**In float** (2026-12-11): all the press code in `float`, with the reset's inverse in the original's order (§2).
movecmp `--soft` also writes SOFTX lines at full precision: W, node 0's points, the matrix, and B`+0xb4`. On the
fresh run that logs the four presses from the start, under `--frames`:
- 1162 and 1163 equal the original's in all 395 frames, position and matrix (before, their matrices were up to
  1.6e-4 off from ticks 23 and 31);
- 1165 is exact in 310 of the 395 frames;
- 1164 is exact in 102 of them. One y of one point (node 0's point 2) is one ulp off at 0.25 s, while the press sinks
  under its own weight with nobody on it and every other point is exact.

On the other fresh run, 1162 matches in all 819 frames, and 1163 matched until 0.25 s after she landed on it: her
feet, where the press weighs, came from her own `double` code. With her physics in float too (step 104,
[PLAYER_MOVE.md](PLAYER_MOVE.md) §8.5), 1163 is exact in all 741 frames of that run, and in all 834 of a third fresh
run, on which her feet equal the original's up to her landing on 1164.

**The gravity constant** (2026-12-10, step 105). 1164's one ulp was the gravity. The exe's float at `0x4bf820` is
0x3fa8f5c2 = 1.31999993, and the float nearest 1.32, which the port had, is 0x3fa8f5c3. The code followed the
disassembly operation by operation; only the constant differed. The difference shows only where a point's velocity
rounds the other way, and then only where its position does: one y in 25 steps. `tools/constcmp.py` now checks every
constant the sources name by its address against the exe's bytes, and lists none off. The exe has 17 floats one or
two ulps from a short decimal; the port uses ten of them, and had five as the decimal: the gravity, the menus' panel
corners 212.3, 427.7 and 379.6 and the pause page's 1.8, all now the exe's.

With it, on the three fresh runs under `--frames`, all four presses equal the original's in every frame, position
and matrix (834 frames each on one run, 395 on another, 554 to 819 on the third), and her POSX lines equal the
original's in all 832 frames of the 6 s
run: through her three jumps, the landings on 1163, 1164 and 1165, the bumper and its landing
([PLAYER_MOVE.md](PLAYER_MOVE.md) §8.5).

**Without `--frames`** (the table below, from 2026-12-04), the viewer's 0.01 s frames step the presses at other
moments than the original's, and her jumps start 5 or 6 units off.

Level_03, 4 s: the mushroom she starts on (1162) and the three she jumps to (1163, 1164, 1165):

| Object | Stood on from (original, viewer) | Viewer ahead by | Largest gap in its position | in its matrix |
|---|---|---|---|---|
| 1162 | 0, 2 | 9 ticks | 0.03 for 1 s, then up to 2.7 | 0.0068 |
| 1163 | 77, 68 | 10 ticks | 3.2 | 0.0032 |
| 1164 | 150, 140 | 5 ticks | 3.1 | 0.0029 |
| 1165 | 209, 200 | 12 ticks | 5.9 | 0.0081 |

On 1162, settling from its reset with her on it, the two curves agree within 0.03: at the 9-tick lag it reaches
−292.704 in the original and −292.701 in the viewer, and −309.065 and −309.067 half a second later. The others bob
under her landings, which come a few ticks apart on the two sides, with the same amplitude and period, and settle
within 0.4. Once she is more than 800 away a body stops ticking where it is.

Her jumps now start where the original's do. She lands on 1163 at −115.53 in the original and −116.70 in the viewer;
the static floor left her 8–11 lower. The second jump starts at −116.96 and −119.65 (7–25 apart before), the third at
12.12 and 11.28. Both land on 1165 at 185.27.

## 7. Not ported

- The world collision (B`+0xb4`, message 123 [inst, 4, 7, n]) and its pushes D.
- The bounce sounds (B`+0xb8`, the callback B`+0xc8`, B`+0xcc`).
- Behaviour kinds 1 (`0x4bc324`) and the rest (`0x4bc384`).
