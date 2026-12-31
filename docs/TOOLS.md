# The tools the player holds, her matrix, the four tools in use, type 320's swarm and type 325's wade

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe keeps the player's tools at her
hand, how it turns her model with her facing, and what type 320 does with the objects messages 415 and 416 give it.
The tools and her matrix are ported in `src/tool.c` and `src/view.c` (`--view`), and checked against the original
with `tools/toolcmp.py` (§5). Tool 1 in use and type 60, the dream plant, are §7; tool 2 in use, the StrawberryBox,
is §8; tool 3 in use, the dream wand, is §9; tool 4 in use, the butterfly, is §10. Type 320, the swarm, and the
hurt are §6; type 325, the wade, is §6.4.
Written for ROADMAP Phase 5 (2026-12-05).

## 1. The four tools

Every level script hands her four objects at its start with message **495 [player, kind, obj]** (the player's handler
`0x454230`, case 21 at `0x454904`; Garden only kinds 0 and 1). Each object gets `+8` bit `0x20` and is detached, and
goes to one of her controllers:

| kind | controller | registration | its frame | shown for tool | notes |
|---|---|---|---|---|---|
| 0 | `+0xc98` (0x20 bytes) | `0x48a2c0`: `+0xc` player, `+8` obj, the rest 0 | `0x48a2f0` | 1 | the particles of its use (`0x48ddc0`, the nozzle marker `0x4372c0(1)`) |
| 1 | `+0xc7c` (0x1c bytes) | `0x48aa40`: `+8` player, `+4` obj | `0x48aa70` | 3 | |
| 2 | `+0xcb8` (0x38 bytes) | `0x489840`: `+8` player, `+0` obj | `0x489880` | 2 | runs only once kind 3 is given too; the seed bag ("pas de vecteur dans le sac de graine") |
| 3 | `+0xcb8` + 4 | `0x489860` | (with kind 2) | | the seeds, put at node `0x8000000` while the throw (`+0x28`) runs (§2.2) |

Tool 4 has its own controller `+0xc78` (`0x48b1a0`, `0x48b450`), with no object; it starts when tool 4 is picked.
Tool 4's butterfly comes from message 334 instead (§10).

The **tool index** `+0xba8` picks which one she holds. The ctor `0x4506d0` sets 1, then 0 when the difficulty
`App+0x3f4` is 0 and the level index `App+0x3f0` is at most 2 (Level_01, MG_01, Level_02: VM.md §9.1; `0x4509c9`).
Message **368 [player, 0, k]** (case 18, `0x454999`) sets it to k + 1. The viewer derives the start value the same way
(`--early-save` still forces 0; FORMAT_ANI.md §9 called the level index the save's progress).

## 2. The frame

The players' update `0x4028b0` runs, after each player's `0x451e10` and `0x455ab0`, slot 3 (the pose and the draw) of
each of her instances (`0x452ee0(i)`: her, and the butterfly in flight, §10.2), then her **slot 4**. The objects' walk
`0x402990` (slot 6 of each object of the frame's list, then slot 3 and slot 4 of each that passed the cull) comes
after the cameras and leaves her and her instances out of its slots 3 and 4 (the class words of kind 1, CAMERA.md
§2). The player's slot 4 is `0x451a60`: after her camera target and her decal target it runs the four controllers
(`0x48b450`, `0x48aa70`, `0x48a2f0`, `0x489880`), on the pose slot 3 has just made. The viewer sets her camera target
before the cameras and runs the controllers at the tick's end, on the same pose. The controllers step by the game's
dt `[0x55a110]`, which Game::Frame sets to the frame's own only near its end (`0x487a70` at `0x4032ef`): they take
the frame before's (`vip_dt` in the viewer; step 108).

Each of kinds 0, 1 and 2 has a shown flag (`+0x1c`, `+0xc`, `+0x24`) and uses its object's fade `+0x78`:

- **Hidden.** While `+0x78` < 1 it climbs by dt × 5; past 0.95 it is set to 1 and the object detached (`0x413b10`).
  Below that the tool is still put at her hand (it fades out there).
- **Shown** when the tool index is the controller's and her animation (`+0xd4`) is not 1029 nor 1035..1039
  (`0x454eb0`): `+0x78` = 0.95 and the flag set. While shown `+0x78` drops by dt × 3 to 0, and the tool is put at her
  hand every frame. It goes back to hidden as soon as either condition fails.
- Kind 2 is put at her hand every frame, hidden or not: its object stays attached at `+0x78` = 1 (invisible).

Plain `.ins` instances (vtable `0x4bc270`) have `0x4358f0` in slot 6, not the base tick `0x456920`, so nothing else
moves their `+0x78`; their handler `0x43a7d0` does not take messages 320/321 either (FADE.md). The viewer's fade tick
now leaves them alone.

**At her hand.** `0x452ee0(0)` picks her instance (her own while `+0xba4` = −1, the outfit), and `0x435360(0x10000000,
m, 2)` the world matrix of the first of her mesh nodes (S`+0x30`, S`+0x2c` of them) whose N`+0xc` holds `0x10000000`
(`0x435510`; it needs a node matrix, N`+0x88` ≠ −1, and her pose of this frame, `+0x64`). Each of her six models has
one such node (node 80, 82, 97 or 86) and one with `0x8000000` (the seeds). The tool's axes `+0x34`, `+0x40`, `+0x4c`
and position `+0xc` become that matrix's; it is detached and attached there (`0x413ab0`'s pair, `0x489f86`,
`0x48a4b5`), `+0xac` = 0, and posed (slot 3 with 1). Kinds 0 and 2 then set their first texture entry to mode 7 with
frame `+0xba4` + 1 (0 for −1).

The uses are §7 (tool 1), §8 (tool 2), §9 (tool 3) and §10 (tool 4). Kind 2's throw is §2.2.

### 2.1 The particles of kinds 0 and 1

After the placement both controllers take the tool's first bit-1 marker (`0x4372c0(1, out, 0)`), a its first point
and b its second. Each keeps a timer `+0` and the point of its last particles `+0x10` (kind 0 also a step `+4`; the
registration `0x48a2c0` clears all three, `0x48aa40` none).

- **Shown this frame** (hidden → shown, above): the sparkle `0x48b5a0(a)`, two billboards of list B
  ([PARTICLE.md](PARTICLE.md) §20). This was once read as a sound.
- **While shown**, from the second frame: the timer counts down by the game's dt. Run out (≤ 0), it is refilled and
  the frame fires. Kind 1 (tool 3, the wand) adds 0.035 s (`0x4befcc`). Kind 0 (tool 1, the can) adds the next of
  four steps at `0x4d21d4` (0.025, 0.035, 0.03, 0.35 s, the count `[0x4d21e4]` = 4), or 0.05 s (`0x4bbd98`) while she
  waters: `0x483f50`, her use timer `+0xbb0` > 0 and within [len − 2.3, len − 0.3] of clip 29's length (`0x435bf0(29,
  0)`). Tool 1's use sets the timer to 0 when the plant starts, 0.3 s into the use (`0x483f32`), so the spray starts
  at once.
- **Kind 0 fires**: when a is more than 20 from `+0x10` (squared, `0x4bd478`) and she is on the ground (slot 41,
  `+0x26c`), or whenever she waters: 1 drop (life 0.8), or 3 (life 0.5) spread by ±0.6 on each axis while she waters,
  along b − a normalized ([PARTICLE.md](PARTICLE.md) §28). Walking with the can drips one drop in a pattern of three
  quick ones and a pause; watering sprays three every 0.05 s.
- **Kind 1 fires**: when a is more than 20 from `+0x10`, a sparkle of its trail at the wand's tip (§28 too).
- `+0x10` becomes a whenever a particle is made.

### 2.2 Kind 2's throw: the seeds between the box and her bag

Kind 2's controller is 0x38 bytes: `+0` the bag (tool 2's object), `+4` the seeds (kind 3's object, message 495
[player, 3, obj]: `0x489860` detaches it), `+8` the player, `+0xc` a, `+0x18` b, `+0x24` shown, `+0x28` the throw,
`+0x29` back, `+0x2c` its time t, `+0x30` and `+0x34` two timers. The registration `0x489820` clears `+0`, `+4`, `+8`,
`+0x24`, `+0x28`, `+0x2c` and `+0x34`. The controller runs only with both objects.

Tool 2's use (§8.2) starts it: `0x48a210(box +0xc)` sets a, `0x48a0d0(back)` sets `+0x28` = 1, `+0x29` = back,
`+0x2c` = `+0x30` = 0 (not `+0x34`). Back is 0 for a use (a = the box where it was, before it fades) and 1 when the
gauge is short and the box is out (the box is then reset). While the box's 5 s run, each frame after the countdown
(`0x48383f`) `0x48a230(box +0xc)` sets b; under 2 s, before the box goes 50 up, `0x4836f9` sets a to its point on the
floor (or the lock's). Her use runs before her slot 4, so the throw reads that frame's points.

Each frame with `+0x28` set (`0x48995e`), before the placement: t += dt (the game's); past 5.5 (`0x4befb8`), or at 1
or more when back, `+0x28` = 0 (the rest still runs this frame). With 0.97 < t ≤ 4.37 and not back the seeds are
placed after the bag (`0x48a00a`: her node `0x8000000`, `0x435360(0x8000000, m, 2)`, detached and attached, `+0xac`
= 0); past 4.37 they are detached (`0x413b10`) each frame. The glints, the ring and the sparkles are
[PARTICLE.md](PARTICLE.md) §29.

Ported in step 152 (`tool_throw_start`, `tool_throw` in `src/tool.c`; `tool_throw_fx`, `tool_seeds_place` in
`src/view.c`). Checked on Level_07 (PARTICLE.md §29): the events and times at the original's frames, the seeds placed
in the same 260 frames within 0.0086. The back case was not run (a fifth use on Level_07 found no room).

## 3. The objects 415 and 416 give type 320

Type 320's handler `0x45d0f0` lists the object of **415 [owner, obj]** and **416 [owner, obj]** (`0x45cfc0`): `+8` bit
`0x20`, `+0xac` = 0, the mocap of `App+0x44` (415, the birds') or `App+0x40` (416, the bats') when it has no
animation yet (`+0x94`), `+0x128` bits `0x20` and `0x40`, detached. The viewer did this already (src/view.c, the
look). Level_02 lists five (1387..1391), Level_05 and Level_06 three each, all at the level's start.

## 4. Her matrix

Her `+0x34`, `+0x40`, `+0x4c` follow her facing f = S`+0x1c` (`+0x668`, flat and normalized, PLAYER_MOVE.md §2):
`+0x34` = (fz, 0, −fx), `+0x40` = −f, `+0x4c` = (0, 1, 0), at scale 1. The writer is `0x453670` (from `0x453650`,
which first sets `+0x60` = `+0x3cc`; found 2026-12-12, step 109): it takes the facing S`+0x10` (`0x44caf0` on S =
`+0x64c`), normalizes it once more (1 / √((z² + y²) + x²) times each, in float), sets d = (−x, y, −z) and up = (0, 1, 0),
and writes `+0x34` = d × up, `+0x40` = up × `+0x34`, `+0x4c` = up (the cross product `0x4103d0`). For up = (0, 1, 0)
that is the formula above, exact but for the extra normalization, which moves her axes by about 1e-7 (toolcmp `--frames`
on the Garden: 412 → 2,201 of 2,208 frames equal). The viewer drew her with her `.ins` rotation until 2026-12-07;
it builds her matrix this way once her start has given her a facing (`obj_base`), so she turns as she walks, and the
tools at her hand with her. Her update `0x451e10` then smooths `+0x34..+0x54` (`0x4524db`..`0x452ded`): the first
time it copies them to her frame `+0x2a8`; while she stands on a press with a node (`+0x318`, its `+0x98`) it slerps
the frame toward the press node's pose (`0x4b6d40`) at rate 1; else, while the frame's up `+0x2c4` is below 0.99
(`0x4bd3c0`), toward `+0x34` at 1/3 (`0x3eaaaaab`). Past an angle of 1° (`0x4bd3b8`) the rate is also scaled by
min(`+0x3ec` × 4.712, angle) / angle (`0x4bd3b0`: 270°/s), and below it the rate is 1. It writes the result to `+0x34` (`0x452b6c`..`0x452cb6`, quaternion to matrix); upright,
it copies `+0x34` to the frame and leaves it.

In detail (ported 2026-12-12, step 111: `src/view.c` `player_smooth`), all at the x87's 24 bits:

- **The quaternions.** The target T (9 floats, row after row) and the frame F each become a quaternion (x, y, z, w) by
  the same inline code: the trace, summed (T8 + T4) + T0 for the target and (F8 + F0) + F4 for the frame; above 0,
  s = √(trace + 1), w = s · 0.5, then s = 0.5 / s and x = (M7 − M5) s, y = (M2 − M6) s, z = (M3 − M1) s; else the
  largest diagonal entry i (M4 > M0, then M8 > that one), j and k after it (`0x4cd908`: 1, 2, 0), s = √((Mii −
  (Mkk + Mjj)) + 1), q[i] = s · 0.5, s = 0.5 / s unless 0, w = (M[3k+j] − M[3j+k]) s, q[j] = (M[3i+j] + M[3j+i]) s,
  q[k] = (M[3i+k] + M[3k+i]) s.
- **The rate.** d = ((pw qw + pz qz) + py qy) + px qx (p the frame's, q the target's); the angle is acos |d| (`_CIacos`:
  its (1 + x)(1 − x) and root in floats, `fpatan` wide, [PLAYER_MOVE.md](PLAYER_MOVE.md) §7.3) against the double `0x4bd3b8` (0.0174532922, 1°).
- **The turn.** d > 0.999 (`0x4bbda8`): p (1 − r) + q r per component; d < −0.999 (`0x4bbf6c`): p (1 − r) − q r;
  else the slerp toward q or −q, −q when |p − q|² > |p + q|² (each summed w, z, y, x): c = ((q'w pw + q'z pz) + q'y
  py) + q'x px, sn = √|1 − c²|, θ = `fpatan`(sn, c), then sin((1 − r) θ) / sn and sin(r θ) / sn (the products rounded
  to floats, the sines not).
- **The matrix** of (−x, −y, −z, w): n = ((z² + y²) + x²) + w² (w² first), s = 2 / n (1 for n = 0), the products
  s x · x and so on; row 0 = (1 − (zz + yy), xy + wz, xz − wy), row 1 = (xy − wz, 1 − (zz + xx), yz + wx), row 2 =
  (xz + wy, yz − wx, 1 − (yy + xx)). It goes to `+0x34` and to the frame alike (the code builds it twice).
- **The press node's frame** `0x4b6d40` on an object: P = the contact point `+0x320` carried through the node's pose
  now (`0x438490`); row 2 = (`+0x320` + `+0x338`) carried, less P (the normal); row 1 = (`+0x320` + `+0x350`)
  carried, less P; row 0 = row 1 × row 2 as (r2z r1y − r2y r1z, r2x r1z − r2z r1x, r2y r1x − r2x r1y). `+0x350` is set
  by `0x4b6b30`(−her facing) at the start of her physics (`0x478fc1`, unless the contact's type is 3) and after the
  ground test when it gave her a contact she had not (`0x479556`): on an object whose normal now has |y| > 0.01
  (`0x4bb28c`), the direction's x and z with y = −((nz z + nx x) / ny), times 1 / its length (`+0x35c`), carried into
  the node's frame by `0x4a9e60` with the object's scale `+0x58..+0x60` (`+0x350`: y, z, x summed in that order).

Her `+0x34` keeps the smoothed axes until her next physics, after which `0x453650` builds them from her facing again;
her clock poses her with them (the tool at her hand on Level_03's soft presses).

## 5. Checked

`tools/toolcmp.py LEVEL` breaks on `0x451a60` and logs, before the controllers run, each controller's tool: its slot,
the shown flag, `+0x78`, `+0x1c` (attached or not), position and `+0x34` axis, and the player's tool index, animation,
blender layer count and feet. `--view LEVEL --anim-log` writes the same lines after each tick. Since step 111 a fresh
run also logs her axes `+0x34` and the smoothing's frame `+0x2a8` at `0x452ded` (SMX lines, §4), which `--frames`
pairs with the viewer's (`--tool-log`). It compares when each
tool was shown, detached and at 0, the state at the end, and where it was put: as the offset from her feet, the
viewer's ticks shifted by the whole number that fits best.

On 7 levels, 6 s each (2026-12-05):

| level | tool index | the fades | at her hand: offset from her feet (median, max); `+0x34` axis median |
|---|---|---|---|
| Garden | 1 | tool 0 shown, at 0 after 0.33 s (viewer 0.32); tool 1 detached at +0.14 s (0.18) | 4.7, 53; 4.3° |
| Level_02 | 0 | tools 0 and 1 detached at +0.20 s (0.18); tool 2 kept at 1 | tool 2: 2.5, 41; 1.0° |
| Level_03 | 1 | as Garden (0.32 / 0.32; 0.19 / 0.18) | 12.1, 66; 17.5° |
| Level_05 | 1 | as Garden (0.33 / 0.32; 0.20 / 0.18) | 0.008, 0.047; 0.03° |
| Level_07 | 1 | as Garden (0.34 / 0.32; 0.20 / 0.18) | 0.026, 62; 0.11° |
| Level_08 | 1 | as Garden (0.33 / 0.32; 0.19 / 0.18) | 0.17, 13.5; 0.48° |
| MG_02 | 3 | no tools given | |

Every shown flag, detach and end state is the original's; the original starts 0.05–0.10 s later (its long first
frames), and its uneven first frames end its hidden fades after 0.14–0.20 s against the viewer's 0.18 s. The largest
hand gaps are her first frames (the original poses her before her start) and Level_03, where she bounces on soft
presses and takes a bumper: her matrix there still follows §4 (808 frames, within 0.011), so the gap is her pose. The
original's blender has no layers (`+0x1ac` = 0) on any of these runs.

Her matrix (§4) moved no path: `tools/movecmp.py --view-only` on Level_02, Level_07 and MG_02 and `tools/npccmp.py
--view-only` on Level_07 and Level_08 give the same numbers as before.

**Frame by frame** (2026-12-12, step 108). toolcmp also writes a TOOLX line per controller and frame on both sides
(the viewer with `--tool-log`): the fade, the cell, the position and all three axes at nine digits, and an ANIMX line
with her clock (`+0xc4`, `+0xcc`, `+0xd0`, `+0xd4`), the frame's clock and her blender (`+0x04`, `+0x08`, `+0xc`,
`+0x10`, `+0x1ac`). With `--frames` it pairs them frame by frame. On a fresh 8 s Garden run her clock and her blender
equal the original's in every frame. The fade equals it in every frame since the controllers take the frame before's
dt (up to 0.25 off before); the tool's position is within 2.5e-4 and its axes within 1.4e-6 since the blender counts
down by the frames' dt (up to 11 and 0.26 before). What is left is the rounding of her pose: the samplers, the slerp,
the blend and the walk `0x43e730` are not yet in the original's float order. On Level_03 the same holds but for her
first frames: the original restarts clip 1005 at 0.18 s (its `+0xcc` moves to that frame's clock), the viewer plays it
once at 0.17 s, and her pose there is up to 0.85 off.

## 6. Type 320: the swarm

Ported in `src/swarm.c` (wired in `src/view.c`, her part in `src/player.c`). Type 320 (ctor `0x45ce10`, vtable
`0x4bd654`, 0x3c8 bytes, one at most: `[0x558654]`) keeps up to 10 entries of 0x38 bytes from `+0x16c` (count
`+0x39c`): the object `+0`, its offset from her feet `+4`, its flat heading `+0x10`, a retarget clock `+0x1c`, its
calls (`0x463070`: count `+0x20`, clock `+0x24`, bird or bat `+0x34`) and the delay of its wing sound `+0x30`. Its
handler `0x45d0f0` takes messages 415..419:

| message | what |
|---|---|
| 415, 416 [owner, obj] | list obj (§3): +8 bit 0x20, the bird's (App+0x44, 415) or the bat's (App+0x40, 416) mocap when it has none, `+0x128` \|= 0x60, detached |
| 417 [owner, n] | `0x45d430`: each listed object is put at her feet + (rand × 2000 − 1000, rand × 300 + 700, rand × 2000 − 1000) with a random flat heading, plays `0x435d70(obj, 2, 1000 × 4)` (clip 1000 looped), is attached, its calls reset and its wing sound delayed rand × 0.999 + 0.001 s; state 1, `+0x3a0` = n, `+0x3a8` = 1, `+0x3ac` = 2 s, `+0x3b8` = 0.2 s, `+0x3b0` = `+0x3b4` = the clock |
| 418 [owner] | `0x45d960`: from state 2 only, state 3: each object a new offset as 417's and its retarget clock 7 s, `+0x3ac` = 3 s |
| 419 [owner] | the count `+0x39c` = 0 |

Its tick `0x45d190` runs from Game::Frame after the objects' walk (`0x403154`), with the frame's dt and clock
(`[0x50d174]+0x20`). The steering `0x45d610`, every object, in states 1..3:

- the calls `0x4630b0`: when its clock runs out, a new burst of rand % 3 calls (rand + 1) × 2 s away, or the next
  call of the burst in 0.5 s; each one sounds 0x35 + rand % 4 (a bird) or 0x39 + rand % 3 (a bat) at the object;
  its wing sound 0x34 starts when its delay runs out;
- a new offset (rand × 400 − 200, rand × 195 + 5, rand × 400 − 200) when its clock runs out (then + rand × 0.7 +
  0.3 s), or the next tick once within 60 of the target;
- the yaw (`0x4474e0`) turns toward the target's (`0x447450`) by dt × 4 of the gap (`0x447560`, the shorter way);
  it moves 800 per s along the heading, its height follows the target's (y += (ty − y) dt), and its matrix gets the
  axes (−heading × up, up, −heading), its scale kept.

| state | what |
|---|---|
| 1 | 2 s (`+0x3ac`), then state 2 and her catch mode on (`0x454d10(1)`) |
| 2 | the hurt clock `+0x3a8` counts down; at 0 it is 1 again if she caught one within the last second (`+0x3b0`), else + 2 and she is hurt (her slot 36, `0x453c70`, hit {0, kind 0}: §6.2). Its icon (`0x45da10`: sprite 0x50, image 129's (128, 0)–(255, 128), scale 0.7, colour 0xfe808080, flag 0x107) is drawn 200 above her feet (`0x413790` to 640 × 480), hidden every other 0.2 s (`+0x3bc`) |
| 3 | the retarget clocks held at 7 (no new offset): they fly off to 418's offsets; after 3 s slot 2 (`0x45cf70`): every object detached, its wing sound 0x34 stopped, state 0 |

Her catch `0x45d910` (from §6.1): `+0x3a0` − 1, `+0x3b0` = the clock; at 0 her catch mode ends (`0x454d10(0)`) and the
swarm leaves (`0x45d960`). LoadLevel's `0x44b87e` runs slot 2 as well (the viewer resets the swarm at the load).

Only volumes send 417, once each (Level_02: volume 484, n = 2 × var0 + 2, again 1 s later while she stays in it;
Level_05: volumes 203 and 204; Level_06: volume 662).

### 6.1 Her catch mode `+0xd18`

`0x454d10(on)`: `+0xd18` = on, `+0xd1c` = 0; on → `+0xd20` = 0; off → `+0x27c` = 0.5 s. Her update runs `0x454d40`
after the tools (`0x45210b`) unless `+0x800`:

- action 2 (up) pressed (`0x484210`): the swarm's catch (`0x45d910`) and sound 0x5e; if `+0xd1c` ≤ 0 and no ride,
  request 49 (50 on a reversed Way) and `+0xd1c` = its length;
- `+0xd1c` counts down; `+0xd20` counts down, and at 0 + rand + 4.5 s and sound 0x3c.

In the catch mode: her input is off while `+0xd1c` runs (`0x453370`), no jump (nor while `+0x27c` runs, which her
update counts down at `0x45204e`), the input ramp's full speed halved (`0x47b8f7`, as message 339's hurry), the tool
switch and the four tools' uses blocked; her clips (`0x47c710`, `0x47d320`): idle 48, start 51, walk 52 (its
rescale's threshold 2.0), the half turn 53, a scripted walk 52.

### 6.2 The hurt `0x453c70`

Her slot 36 with a hit {obj, …, 1.0, kind, index}. Refused in state 2 (`+0x25c`), while a push runs (S`+0x110` =
`+0x75c` > 0), with `[0x534cfb]` (a debug flag), while the lock `+0x2f8` runs or with tool 3's sequence on
(`+0xcf0`); kind 4 (type 102's, [WHIRLWIND.md](WHIRLWIND.md) §4) only by state 2 and the debug flag. With an
object in the hit and `+0xd2c` running (a clock `0x454e60` sets, from type 25's `0x46e170`; [COLLECT.md](COLLECT.md) §8) the object
is converted through the wand's table (`0x4560c0`, `0x455de0`, §9) and she is not hurt. Kinds 0 (the swarm's, the NPCs' contact: [NPC.md](NPC.md) §5.2, and the gas jets' cone: [GASJET.md](GASJET.md) §7) and 2 (the contacts', below), the switch
`0x454130`:

- the push `0x479d10`: S`+0xd0` = S`+0xd4`, the ramp S`+0xc0` started (full 1000, up 0.1 s, down 0.5 s: the physics
  table's column 0, `0x4d11d4`), S`+0x110` = clip 28's length; then the controller reset and request 28
  ([PLAYER_MOVE.md](PLAYER_MOVE.md) §13). Its direction (normalized; (0, −1, 0) if under 0.01): kind 0 her facing
  negated; kind 2 (`0x453d5c`) on a Way (S`+0x130`) the walk direction `+0x674` times −1 (`0x4bbd94`) unless `+0x29f`,
  that is the Way's tangent negated either way, off a Way her facing negated;
- the stars `0x48b690`: a glow and 8 stars thrown out across the screen from her middle, 4 rand() each, in the
  particle pool's list B ([PARTICLE.md](PARTICLE.md) §4, ported); the pad's rumble `0x454b80`, which does nothing on
  the PC (the pad's slot 2 `0x484ec0` is a bare `ret 8`);
- `0x454cc0(5, 0)` → `0x465540(5, feet + (0, 85, 0))`: the last 5 seeds taken go back out along the nearest Way,
  bounce and can be taken again from 0.5 s to 5 s; the count drops by 5 ([COLLECT.md](COLLECT.md) §3.1);
- the ride's end `0x480210` (the butterfly detached, `+0xbfc` = `+0x280` = 0, the jumper reset and dropped, sound 1
  stopped);
- the lock `+0x2f8` = max(`+0x2f8`, the push's length + 0.1) (`0x454200`), `+0x7f4` = −1, tool 1's use cut
  (`+0xbb0` = 0, the hold forced to 0), sound 0x5c stopped and 0x42 + rand % 6 played.

**A long fall's landing** is a hurt of its own, not slot 36 (ported in step 141: `src/view.c` `fall_hurt`). The clip
choice's air state 4 (a fall of more than 1,000, `0x47d006`) posts 25 on the ground when `+0xd28` and `+0xd2c` are 0
and sets `+0x2fc`; the next update (`0x4523ba`, after her physics and `0x453650`, before the clip choice) then, with
no test of her state, push or lock: the rumble `0x454b80` (nothing on the PC); the hold `+0x278` = max(`+0x278`, clip
25's length) (`0x435bf0(25)`, `0x4541d0`); the controller reset (slot 6) and request 25 (slot 4); `0x454cc0(5, 50.0)`:
5 seeds dropped from feet + (0, 85, 0) + (0, 50, 0); sound 0x14, then 0x42 + rand % 6. No push, stars, lock or ride's
end. `+0x2fc` is cleared every update (`0x452443`). `--anim-log`: `FALLHURT t hold pos count`. Checked with
`tools/seedcmp.py Level_02 --seconds 9 --set-pos 5:149240,4950,62197 --seeds 8` (she lands from 2,750 above): the
original drops 737..741 at 6.79 with 3 left, the port the same seeds at 6.80, starts 0.000 apart, |v| 380 both.

**The contacts** (ported in `src/view.c`: `contact_push`, `player_contacts`). An object's share of the wall test
(`0x439950`, [PLAYER_MOVE.md](PLAYER_MOVE.md) §9.3) keeps a contact {object, press node index} in the ring
`[0x4efd80]+4` (`0x4a9b80`: 16 entries {stamp, object, node}, the next one in its first word) for the first polygon of
a press node that touches the body (`[esp+0x60]`, once per node), and for a body inside the node (`0x43a05e`). Each
entry carries the stamp `0x4c613c`, which the sweep `0x4b7490` bumps at its start (`0x4b74c1`; the wall test bumps it
itself only when its fifth argument is set, which the sweep's is not), so the ring holds the contacts of the last
sweep. After the sweep, her physics (`0x478f50`, `0x479324`..`0x47945c`) walks them, the newest first, one per object
(`0x4a9a90`, `0x4a9ae0`; `0x4a9b70` gives the node): of a plain instance (`+8 & 0x1f` = 1), the first whose press node
has bit 8 (N`+4`, the contact without a push) ends the walk. If its class word (slot 8) is 5 | 0x60, type 325
(`0x466a60`, 20 instances), it is taken (`0x466b20`, §6.4); else, unless the lock `+0x2f8` runs, she is hurt
with kind 2, hit {obj, 0, …, 1.0, 2, slot} (slot 36 at `0x479456`). Level_02's object 1393 is one, past volume 484
along the Way: the swarm's push sends her into it.

### 6.3 Checked

`tools/swarmcmp.py [LEVEL] --keys ... --set-pos T:X,Y,Z` breaks after her catch (`0x452110`), moves her there at T
in both and logs the swarm (state, left, clocks, blink, the objects' positions), her catch mode and clock, the push,
the lock and her feet; `--view --anim-log` writes the same SW lines. A breakpoint on the hurt (`0x453c70`) writes a
HURT line with its kind and object, and the next tick's HURTDIR the push's direction (S`+0xc0`, `+0x70c`); the
viewer's HURT lines carry the same. Level_02, her feet set inside volume 484 at 5 s (2026-12-07):

- no keys, 16 s: 417 at 5.33 / 5.34, state 2 and her catch mode 7.34 / 7.35, the hurts (original / viewer, the
  original's frame dt) kind 0 at 8.34 / 8.35, kind 2 by object 1393 at 8.91 / 8.92 with the same direction
  (−0.0308, 0, −0.9995), then kind 0 at 10.33 / 10.35, 12.34 / 12.35 and 14.34 / 14.35; the push 0.4667 s and the
  lock 0.5667 s in both. The pushes follow the Way in both (her facing turns to the Way while a push runs,
  PLAYER_MOVE.md §13): the later kind 0 directions (−0.1589 / −0.1703, −0.1654 / −0.1654, −0.0051 / −0.0113, 0,
  −z) differ only by where she stands on the curve; her feet at rest after each push 1.4, 6.4, 5.7, 5.0 apart.
- "7.8:UP 8.0:UP", 14 s: the catches at 7.80 and 8.00 in both, state 3 and her catch mode off at 8.00 in both, the
  swarm stopped at 11.00 in both.

The objects' paths follow the CRT rand, which the original also draws elsewhere (the seeds' sparkles), so they
differ; their mean distance from her agrees (state 2: 274 / 257, 329 / 341; state 1: 834 / 782). Her landing from
the set position, before the swarm comes, is now 1.3 off in x (it was 14.5 before the ray, [RAY.md](RAY.md)). The
viewer's other lines are byte-equal to the last build's on Level_01–04, 08, MG_02, Garden and Level_07 (box, wand,
plant keys), and with the contacts on Level_02's catch run as well.

### 6.4 Type 325: the wade

Type 325 (class `0x466a60`, vtable `0x4bdc70`, size 0x18c; 20 instances: Level_01 2454, Level_03 604, 758, 760..762,
1000..1002, 1006..1009, Level_05 260..263, 710, 711, Level_06 1175) is a sphere class (`0x466260`, COLLECT.md §1) that
slows her when she runs into it. Ported in `src/view.c` (`wade_reset`, `wade_take`, `wade_tick`, `sphere_seen`) and
`src/player.c` (`+0xd30`).

- **Init**, slot 1 `0x466ab0`: the base init `0x456800`, the radius `+0x170` = 150 (`0x466380`), `+0x164` = (`+0x164`
  & 0xfffff865) | 0x65 (the class word of the contacts' walk, §6.2).
- **Reset**, slot 2 `0x466ae0` (SetTypeInstance runs it after the init, and the tick for its return): the base reset
  `0x456840` (the fade and `+8` bit 0x40 cleared), the mesh mask `+0x150` = 2, `+0x178` = `+0x17c` = 0, the wade
  `+0x180` = 10.
- **Message 493 [obj, n]** (its handler `0x466c90`; the rest to `0x456a40`): `+0x180` = n seconds, 0 below 0. The
  scripts send it right after 1200 to 16 of the 20, all with n = 2 (Level_01's, Level_03's twelve, Level_05's 260 and
  263, Level_06's); Level_05's 261, 262, 710 and 711 keep 10. The reset puts 10 back.
- **The take** `0x466b20`, from her contacts (§6.2) on the first contact whose press node has bit 8: once (`+0x178`),
  her `+0xd30` = `+0x180` (`0x454ea0`); the splash `0x490350`(its position + (0, 75, 0), 1.5, 1: 20 drops of 6
  rand() each and a purple flash of 1, list B) and the screen's splashes `0x495cf0`(10, `+0x180`: 10 elements of 5
  rand() each, `0x5ce128`), both ported since step 154 ([PARTICLE.md](PARTICLE.md) §31); `+0x17c` = `+0x180`,
  `+0x150` = 4 (the other mesh), `+0x178` = 1, sound 10 (2D, `0x456200`), `+8` |= 0x40 (the queries skip it, so the
  contacts no longer see it).
- **The tick**, slot 6 `0x466bd0`: the sphere tick `0x466390` (the fade, and `+0x174` = the camera `[0x4efea8]`
  within `sqrt(+0x16c)`, 5000, and the sphere of radius 150 in its view, `0x423610`), `+0x17c` down by dt while above
  0; it comes back (slot 2) when `+0x174` is clear, `+0x178` is set, her `+0xc` is more than 200 away (40000,
  `0x4bbd44`) and `+0x17c` <= 0. The original ticks the frame's listed objects; the port ticks the listed ones and
  reads `+0x174` from camera 0's holder (its axes and its fov across at 4:3), since `--time` runs the level's code
  before any frame.

**Her wade** `+0xd30` (`src/player.c`): 0 from her start (`0x451646`), counted down by dt in her update after the
catch (`0x4521e9`, while above 0). While above 0: the input ramp's full speed is halved (`0x47b8c0`, after `+0xd18`,
before `+0x29e`; her update also reads it before the tools, `0x4520ef`), no jump (`0x4533e2`), no fidget (the stand,
request 0: `0x47d107`), and the clip choice `0x47c710` walks as with `+0x29e` (pace threshold 2) with its own requests,
after the catch mode's and before `+0x29e`'s: the start 7, the walk 8 (rescaled by pace + 0.5 with `+0x7f0`), 19 in
the half turn, 8 for a scripted walk; from the run (10) and from 0x3ea it goes to 8, and only 0x411 (clip 8) without
the wade goes back to 4. Nothing else writes it (the hurt does not end it). The walk's clip 1041 carries her
animation event 6 at each footfall: a small splash and two purple streaks from the foot (`0x48c180`, ported since
step 155, [PARTICLE.md](PARTICLE.md) §32).

`tools/wadecmp.py [LEVEL] --set-pos T:X,Y,Z --keys ...` breaks on the take (`0x466b20`), the reset (`0x466ae0`, after
the level's start), the hurt and after her catch (`0x452110`), and writes WADE (take, back), HURT, WD (`+0xd30`, the
ramp's full speed and speed, her animation `+0xd4`, her feet) and OB (a taken object's `+0x174`, `+0x17c`, `+0x178`)
lines; the viewer's `--anim-log` writes the same. Checked (2026-12-07):

- Level_03, her feet set above 760 at 5 s: the take at 5.00 in both with the script's 2 s, the full speed 200 from
  5.01 in both, back to 400 at 7.01 / 7.02 (the original's frame dt), the same clips (her fall 1007, landing 1009,
  the stand), the feet within 4.9 (median 0).
- Level_05, her feet set above 710 at 17 s (10 s), "17.7:RIGHT:9", 30 s: the take at 17.00 in both, the wade's start
  1040 at 17.72 / 17.72, its walk 1041 at 17.93 / 17.92 to 26.71 in both, the stand at 26.73 / 26.72; her feet within
  1.7 (median 0.2) over the 9 s. "17.7:RIGHT:2 20.5:LEFT:1.5 23:RIGHT:0.5": the half turns and starts the same, the
  feet within 2.4 (median 0.5). `+0x174` set in both throughout (no return: she stays in view); the return itself is
  not checked against the original.
- With her input at 18 s on Level_03 the original's NPCs 405 and 408 (type 100) hurt her with kind 0 on contact
  (slot 62 of the NPC classes, `0x4629f0`: for each player the cylinders' test `0x43c0e0` against her, then the
  hurt with kind 0; ported since, [NPC.md](NPC.md) §5.2).
- The viewer's other lines byte-equal to the last build's on Level_01–08 (but Level_07 without keys), MG_02, Garden,
  Level_07 (plant, box, wand, ride keys) and the swarm's runs.

## 7. Tool 1 in use: the dream plant

Ported in `src/tool.c` (the switch, the use), `src/plant.c` (type 60's arithmetic) and `src/view.c` (its tick, the
probe, the dynamic list); checked with `tools/plantcmp.py` (§7.5). Written 2026-12-06.

### 7.1 The switch `0x47dc90`

Her update `0x451e10` counts her hold `+0x278` down (`0x452019`), then calls `0x47dc90` (`0x4520f6`) before her state's
frame (the steering `0x453370`) and the clip request `0x47c6c0`. On MG_02 and MG_04 (level index `App+0xe4` 3 or 8)
it sets the tool index to 3 and returns. Otherwise, unless a use runs (`+0xbb0` > 0), the level is the Garden (14),
the HUD's tool picture is changing (`+0x1c`) or she owns fewer than two tools (`+0xbdc..+0xbdf`), action 10 (the
previous one, default DIK `0x2a`) or else 9 (the next, `0x0f`) walks the order **1, 3, 2, 4** to the next owned one,
zeroes her idle time and sets `+0xbe1` (0 back, 1 on). Then the uses run: tool 3's `0x454fb0` (§9), tool 4's
`0x47fd30` (§10), tool 1's `0x483a50` (`0x47de4d`) and tool 2's `0x483180` (§8). `+0xd18` and `+0x800` are taken
as 0; a ride `+0xbfc` ≠ 0 (§10), `+0xbd8` > 0 (tool 2's box running, §8) and, with tool 3, its state `+0xcf0` ≠ 0
(`0x47dcf4`, §9) block the switch too.

### 7.2 The use `0x483a50`

Only with tool 1 owned (`+0xbdd`) or on the Garden. She can plant when the hold `+0x278` and `+0xbb0` are not above
0, the index is 1, she is on the ground (slot `0xa4`), the gauge `+0xbac` is at least 0.25 (any on the Garden), and no
half turn runs (`+0x780`); `+0x3d0`, `+0xd18` and `+0x800` are not modelled. Then, every frame and not only on the key,
it looks for room (`0x483b7a`): the probe `0x483940` from her feet moved 0, −150 and then +150 along her walk direction
`+0x674`, until one has room. Whatever the last try left is copied to `+0xbb4` (the point on the floor), `+0xbc0` (the
Way's tangent) and `+0xbcc` (the point 20 up) (`0x483c4f`), room or not.

**The probe** (pos, offset, point, tangent): pos += offset × `+0x674`; the Way query `0x46ec10`(pos, d, 0, point,
tangent) (none: no room); point.y = pos.y + 50 and the floor `0x4816b0` down from it (no floor keeps the height), plus
20. No room when the floor is an object's (type 3), when it is more than 200 from pos.y + 50, or when the walls
(`0x414e10`, radius 150, 300 up, 0 down) touch the point. Else pos = the point and the point goes 20 back down.

**On action 4** (use, DIK `0x38`) with room, when `0x46c740` finds a plant (or on the Garden): `+0xbb0` = clip 29's
length (`0x435bf0`: anim 1032 at priority 2605, 2.6667 s), the gauge −0.25, the hold at least `+0xbb0` (`0x4541d0`),
clip 29 asked for and sound `0x1b`. Without room: sound `0x66`, or `0x65` when the gauge is short (when nothing else
runs). While `+0xbb0` > 0 it counts down, clip 29 is asked for each frame, and when it passes the length − 0.3 (0.3 s
in) the plant starts at A = (P.x − 100 N.z, P.y + 2, P.z + 100 N.x), facing B = −N, with P = `+0xbb4`, N = `+0xbc0`,
the probe point `+0xbcc` and her reversed flag `+0x29f`; the sparkle `0x493ce0` ([PARTICLE.md](PARTICLE.md) §39, since step 179), sound event 9 on the
plant, and kind 0's timer `+0xc98` = 0.

### 7.3 Type 60, the dream plant

Ctor `0x46c570`, a list `0x559800` of at most 16. Each story level has three (Level_07: 46..48), and its script gives
each two leaves with **360 [plant, leaf1, leaf2]** (`0x46d1a0`; Level_07: 49..54), which are soft presses (122 [leaf,
3], SOFT_PRESS.md). The handler also sets `+8` bit `0x20` on both leaves for good (`0x46d1fe`, `0x46d20c`), so
wherever the plant puts them they are on the frame's dynamic list (§7.4) and can be stood on. A plant without leaves complains ("No physical leafs assigned to the dream plant...") and does not
start.

- **The pick** `0x46c740`: the first with `+0x18c` = 0, else the one with the largest age `+0x190` above 0.
- **The start** `0x46c7c0`(A, B, probe, rev): out of its sector; `+0xc` = A, `+0x34` = −B̂ (B flat, normalized),
  `+0x40` = (−B̂z, 0, B̂x), `+0x4c` = up, the scale 0.01; attached; `+0x78` = 0 at rate 4; `+8` bit `0x40` on it and its
  leaves (no floor and no walls while it grows), and **bit `0x20` on the plant** (`0x46c9b5`), which puts it on the
  frame's dynamic list (§7.4); `+0x170` = 0, the age 0, state 1, `+0x18c` = 1, `+0x17c` = rev, `+0x180` = the probe.
- **The tick** `0x46ca10` (slot 6): age += dt; its mesh mask `+0x150` = 1 << (outfit + 2), the leaves' the same except
  1 << 1 for outfit 3 (a pack is drawn only when its `field4 & +0x150`, `0x44283f`).
  - **State 1**, growing for 1.5 s: u = 2t / 3, scale = cos(π/2 (1 − u)) + 0.15 sin(31.416 u (1 − u)), at least
    0.01. Each leaf k (k = 0, 1) takes the plant's marker (rev ? 2 : 0) + k (`0x4372c0`, mask 0 = any): the first
    two points p0, p1 of that node, from the pose of the previous frame (the markers lag the plant's scale by a
    frame, seen live). Its frame: d = p0 − p1 normalized, rows (−dz, 0, dx), d, (0, 1, 0) at the plant's scale,
    at p0, set through its soft press (`0x4b31a0`) and reset; it is re-celled at p0. Then the plant's own matrix. At 1.5 s: state 2, bit `0x40` off all three.
  - **State 2**: the walls at `+0x180` (radius 150, 300 up), with bit `0x40` set on the three for the test only; it
    lasts T = 3 s (outfit 0), 3.5 (outfit 2) or 5, or ends when the walls touch something: state 3 (outfit 2: state
    4; outfit 1 detaches the leaves), t = 0, age = T + 1.5.
  - **State 3**: `+0x78` = t on the three; after 1 s all detached, state 0.
  - **State 4** (outfit 2): the plant's `+0x78` = max(t − 2.5, 0), one leaf (rev picks which) fades over 1 s and is
    detached, the other follows the plant; ends at 3.5 s.
  - Outfit 4 bobs (`0x46d280`): 75 (cos(6.28 bob) − 1) on its height, bob += 0.3 dt. Its ray check is not ported.

### 7.4 The dynamic list `0x4eb1d4`

`0x402780` (Game::Frame `0x4030cd`, before the objects' update) lists, at most 1023, the attached objects with `+8`
bit `0x20`, kind 1 and press or volume nodes, in the sectors of the `.vis` entry at her feet + 71 (`0x4bb270`) through
`0x4143c0` (none without an entry), each sector and object once. The floor (`0x4169e0`) and the walls (`0x414e10`) test
them after their cells' `.col` refs, at every phase (ref `+4 | 0xffff0000`). So a grown plant blocks the probe and
other plants' state 2. The port builds the list before each tick (`dyn_list`) and sets the bit for the plant, its
leaves (message 360, step 130), the wand's replacements while they grow and what the ported classes carry; the objects
`0x43fe40` poses along their paths and those the classes not ported carry (PLAYER_MOVE.md §5) are still not on it.

### 7.5 Checked

`tools/plantcmp.py LEVEL --keys "T:USE ..."` (also NEXT, PREV and movecmp's keys, in seconds of VM time) runs the
original under the tracer with breakpoints after the use (`0x47de52`: USE, with her `+0xba8`, `+0xbb0`, gauge, hold,
`+0xbb4`, `+0xbc0`, `+0xbcc`, feet), on the start (`0x46c7c0`: PLANTED), on the tick (`0x46ca10`: PLANT, state, t,
age, scale, `+0x78`, sector, position, axis, the leaves), in the probe (`0x4839c3`, `0x483a0b`: PROBE, the floor's
and the walls' types and the object) and on the key and the pick (PRESS, PICK); `--view LEVEL --press-vm --press ...
--anim-log` writes USE, PLANTED and PLANT. It compares the tool index's changes, the uses, the starts, the states'
times, the growth against the formula and the leaves.

Level_07, difficulty 0 (2026-12-06):

- "3:NEXT 4:PREV 4.5:NEXT 5:PREV 6:USE": the index 1, 3, 1, 3, 1 at the same ticks; the use at 6.00 s in both,
  clip 2.6575 / 2.6567, gauge 0.75, hold 2.6667; probe within 0.12 (her feet differ by that); the start at 6.30 s,
  axes exact; states 2 at +1.50 / +1.51, 3 at +6.50 / +6.51; the original's scale within 0.0002 of the formula.
- "6:USE 9.5:USE": the second probe finds room only 150 ahead in both (the walls hit plant 46, type 3, at 0 and −150),
  within 0.3; plant 47 starts at 9.79 / 9.80; plant 46's state 2 ends at +5.01 / +5.02 when plant 47 appears in its
  walls. The leaves are 5–13 units off: they keep the markers of state 1's last frame, whose scale differs with the
  frame's length (1.050 / 1.031).
- The tracer's keys sometimes miss: one run of "6:USE 9.5:USE" saw no PRESS at 9.5 s.
- The leaves can be stood on (step 130, a playtester's report: before it the port left them off the dynamic list and
  she fell through them). Her feet set to (807, 320, 149) at 8.5 s after "6:USE" (out/b130/wc.py, wandcmp logging
  every tick): in both she lands on leaf 49 at 8.9 s and rides its press at y 164..181. With the leaves on the list
  the free-running viewer finds no room at 9.5 s: the probe's +150 cylinder (top at y 316.8) touches leaf 50, which
  the frame lengths leave 2.8 lower than the original's. With the original's frames (`--vm-frames` from a fresh run's
  `# F` lines) both plants start as in the original: 46 at 6.29 s, 47 at 9.80 s from the probe at +150, within 0.011.

movecmp (Level_01, Level_02, Garden, MG_02, Level_07 with its keys), toolcmp (Level_02, Level_07, MG_02, Garden),
animcmp and blendcmp Level_02 give the same numbers as before.

## 8. Tool 2 in use: the StrawberryBox

Ported in `src/tool.c` (`tool_box`) and `src/view.c` (the box, the locks, its fall); checked with `tools/boxcmp.py`
(§8.5). Written 2026-12-06. The use `0x483180` is the last of the four `0x47dc90` calls (after `0x483a50`, `0x454fb0`
and `0x47fd30`), every frame whatever the tool index. The other two are tool 3's (`0x454fb0`: a list `+0xbe4` of
targets, a four-key sequence `+0xcfc` shown by the HUD `0x48c3c0`..`0x48d5d0`, states `+0xcf0` 0..8; §9) and tool 4's
(`0x47fd30`: the butterfly `+0xc00` of message 334, a ride `+0xbfc` 1..3 through her jumper `+0x5f8`; §10).

### 8.1 The box and the locks

Every story level from Level_02 on gives her one box with **333 [player, obj]** (`0x454333`: `+0xc10`, `+8` bit 0x20,
detached; Level_07: object 580). It is type 350 (vtable `0x4bb3bc`, 0x1dc bytes): its init `0x45f8e0` sets the
radius `+0x16c` = 50 and `+8` bit 0x20, its reset `0x45f930` detaches it and clears `+0x170`..`+0x179` and its
contact `+0x17c` (off its button by `0x449cb0`, §8.4), its handler `0x45fd60` takes **330 [box, v]** into `+0x174` only
while on the ground, and its tick `0x45f990` does nothing until `+0x178` is set (§8.4). The conveyor belts send the 330:
Level_05's volumes 238 to 241 and 19 of Level_06's, each while the box is in it (`VOL_HAS [volume, box]`). It does not run
the base tick `0x456920`, so nothing else moves its `+0x78`. On the dynamic list (`+8` bit 0x20) she can stand on it.
Each end of her update (`0x451ce0`) sets its mesh mask `+0x150`: 0x20 while she is herself (`+0xba4` = −1), else
`1 << 3, 2, 4, 1, 6` for the friends 0..4 (MENU.md §7.14), so the box shows the one look of the character worn. The
port drew all of them at once (mask −1) until step 169 (`dtank_her`).

Type 150 (ctor `0x46d470`, 0x24c bytes) is a **lock**, a place the box snaps to: the ctor lists it (`0x559858`, at
most 16, "Trop de StrawberryBox Lock !!!") with the radius `+0x240` = 1000, which **365 [lock, n]** sets (`0x46d700`;
the scripts give 150 to 800; Level_07's six 500). `0x46d5e0(p, out)` takes the nearest lock whose radius is more than its distance
from p (from 1e20 down), copies its position to out and lights it for the frame (`0x46d6a0`: `+0x23c`, its glow
`+0x16c`'s forced light at 1; its tick `0x46d6c0` puts it back to 0). Level_04..08 have 1, 4, 6, 6 and 9 locks, MG_02 one.
The 25 of Level_05..08 are the round floor buttons, which the box holds down (§8.4). The ctor inits
that glow with `0x48dfc0(obj, 0, 0)` (`0x46d546`), which draws one rand() (the phase), and sets its height to 100
(`0x48e680`). The glow wakes only while the lock is picked: [PARTICLE.md](PARTICLE.md) §5 (ported in step 150).

### 8.2 The use `0x483180`

On action 4 with tool 2 picked, the gauge `+0xbac` at least 0.25, the hold `+0x278` and the box's time `+0xbd8` at 0,
on the ground (slot `0xa4`), no half turn (`+0x780`), and `+0xd18`, `+0x800` clear (not modelled):

- **room** when a lock is near her feet (`0x46d5e0(+0xc)`; the point it gives is not used here), or else when the ray
  `0x416410` (RAY.md) from 25 above her feet to 100 along her walk direction `+0x674` (normalized; −100 with `+0x29f`),
  25 up, meets nothing (`0x4ec1f0` = 0);
- with room: the gauge −0.25, `+0xbd8` = 5, `+0xbb0` = 0, clip 32 asked for (5.3333 s on Level_07),
  the hold at least its length (`0x4541d0`); the seeds fly from the box to her bag (her kind 2 controller `+0xcb8`:
  `0x48a210(box)`, `0x48a0d0(0)`; §2.2) and the box's behaviour `+0x98` restarts;
- without room: sound `0x66`.

With the same conditions but the gauge short: sound `0x65`, and if the box is out (`+0x1c` ≠ −1) the seeds fly back
(`0x48a0d0(1)`) and the box is reset (slot 2).

### 8.3 The 5 seconds

While `+0xbd8` > 0 it counts down by dt (not while `+0x800`), and then:

- **5 to 2 s**: the box out before (or nothing) fades: `+0x78` += dt, detached once it reaches 1.
- **under 2 s** (`0x483538`): it is put at the lock near her (`0x46d5e0` writing the box's `+0xc`) when tool 2 is
  picked, else 100 ahead of her feet along `+0x674` (−100 with `+0x29f`). Then, with `+8` bit 0x40 set for the queries,
  50 up, raised under the ceiling above (`0x415f20`, a half line up: y += its distance − 1) and the floor under that
  (`0x4169e0`); the box goes back to its first height, or 1 above that floor if the floor is higher. Then, with u = 1 −
  `+0xbd8` / 2: y += 50 − 125 (1 − u²), the scale `+0x58..+0x60` = u + 0.2 sin(12.56 u), `+0x78` = 0, attached again
  (`0x413ab0(0)`), its pose stale (`+0x64` = −1) and her axes `+0x34..+0x4c`.
- the seeds' target is the box (`0x48a230`, §2.2), and under 2 s their start its point on the floor (`0x48a210`);
- **at 0** (`0x483889`; "Pas d'objet StrawberryBox pour le rêve Strawberry dans ce level." without a box): her contact
  `+0x314` is reset if it is the box, the box is attached where it is with her axes at scale 1, and `0x45fd50` sets
  its `+0x178`: it falls from then on.

### 8.4 The fall `0x45f990`

Each frame once `+0x178` is set: the speed `+0x170` −= 500 dt, y += `+0x170` dt (at most 0.9 × 50 up), the platform
motion of its contact (`0x4b6ac0`); along the Way by `+0x174` dt (its direction flat, back for a negative `+0x174`),
which decays by 200 a second. Then with bit 0x40 set, the ground test `0x4b7210(−1, pos, 50, its id, (0, −1, 0))`:
the ray from its centre to 52.2 above it, a hit counting as ground (y += 50 − the fraction); else the floor under it,
on the ground within 50.2 of it (y = the floor + 50). On the ground (`+0x179`) its speed is 0. If she is not standing
on it and it moved toward her since the frame began, `0x43bc90(pos, 60, her feet, 50, 170)` (not decompiled; a
radius 60 against her body of radius 50 and height 170) can put it back in x and z. Then `0x43ced0(pos, −1, the box)`
raises the enter / in / leave events of the volumes it is in, with its id as the actor (NPC.md §5.3; the belts wait for
them), and it is attached again.

**The buttons.** The ground test ends as hers does (§9.3): on a press node with a collision id it presses that collision
(`0x449b70`), with the box's id. These are the *player's* events, so the scripts' `COL_FLAG4` to `COL_FLAG6` cannot tell the
box from her: under either of them a button turns green (25) and goes down (3), and it comes back up when neither is on it.
The platform motion keeps the box on a button that sinks.

**When it lets go.** The tick is slot 6, run by the walk `0x402990` over the frame's list. A box that has faded out (§8.3, 5 to
2 s) is not listed and does not tick, so its button stays down until the box grows at its new place, falls and tests the ground
again. Its reset (slot 2 `0x45f930`) unpresses by the plain `0x449cb0`, not by the player's `0x449bf0`; `COL_FLAG6`, which
six of Level_08's nine buttons wait on to come up, does not see that one.

The port does all of it since step 205. Until then it left out the collision and volume events, the platform motion, the
slide and the push back from her: a box on a button did nothing, and a belt did not carry it. `ball_meets_body` is
`0x43bc90` for a ball at rest, since its only caller passes the same point twice. `0x415f20` is the ray to 100000 up (RAY.md §4).

### 8.5 Checked

`tools/boxcmp.py LEVEL --keys ...` breaks just after the use (`0x47de67`) and logs her tool index, `+0xbd8`, gauge,
hold and the box's `+0x78`, cell, position, scale, `+0x178`, `+0x170`, `+0x179`; `--view --anim-log` writes the same
BOX lines. Level_07, difficulty 0 (2026-12-06):

- "3:NEXT 3.5:NEXT 5:USE": tool 3 then 2 at the same ticks; the use at 5.00 s in both, gauge 0.75, hold 5.3333;
  attached at 8.00 / 7.99, falling at 10.00 / 9.99 and on the ground a tick later; the box within 1.1–1.6 of the
  original's (her feet's gap) and its scale within 0.016 (the original's longer frames) over its growth; at rest at
  y 46.79 / 46.80.
- "... 12:LEFT:1.5 14:USE": the second use at 14.00 with gauge 0.50; the first box detached at 14.99 / 15.00; the new
  one attached at 17.00 / 16.99, in the air until 18.64 / 18.63 (it grew over a drop); within 2.6 of the original's
  (her walk).

**On a button** (step 205, 2026-12-31). The BOX lines also hold `slide=` (`+0x174`), `on=` and `col=` (the contact's object and
collision), and `--set-pos` puts her near a lock. "21:NEXT 21.5:NEXT 23:USE" against the original:

- Level_07, her feet at (13680, −200, 849) at 20 s: the box snaps to lock 614 and presses collision 117440535 at 28.00 /
  28.01; it goes down with the button; at rest the two are within 0.193 (median 0.000).
- The same, then (13000, −200, 849) at 31.5 s and a second use at 33 s: the box is detached at 34.00 in both with the button
  still down, which comes up at 36.00 / 36.01. The box's last x is 20.3 off (step 204's build has the same difference: her place).
- Level_06, (20350, 450, −11469) at 20 s, on a belt: the box slides at 300 a second in both, leaves the belt, and stops at
  (22158.2, 49.1, −11461.0) in both. It started 69 apart, her own place on the belt.
- The same with her in the box's way beside the belt, at (21965.5, −0.8, −11532.0) (where she came to rest in the original
  after a move at 29 s): the push back stops it at x 21858.06 / 21860.07, within a frame's step of 3.

In the port alone, the box was used beside all 25 buttons (Level_05 at `--difficulty 1`: at 0 she
has tool 2 only from MG_04 on). It presses 23. The other two, Level_06's 709 and 713, are hidden by their own script (30 [obj, 0]) and
never shown. Level_08's 1844 and 1902 are the wand's replacements for 1853 and 1901 (1111, §9.1) and were made with it first.

No room (sound `0x66`) and the gauge's end were not run. movecmp (Level_01, 02, 07, MG_02, Garden), toolcmp (Level_02, 07, MG_02, Garden),
npccmp (Level_07, 08), plantcmp, animcmp and blendcmp Level_02 give the same numbers as before. With vmtrace's keyboard fix
(2026-12-07, the NEXT taps now released in the original) the first run's box is within 2.4 of the original's.

## 9. Tool 3 in use: the dream wand

Ported in `src/wand.c` (the table, its tick, the use) and `src/view.c` (the host: positions, fades, the fov, the
hiding); checked with `tools/wandcmp.py` (§9.6). Written 2026-12-07.

### 9.1 The table `0x534d48`

The dream convertible objects: at most 256 entries of 0xf4 bytes, the count at `0x544148`, emptied at each level load
(`0x455b10` from `0x406aa8`). `0x455b20(obj, a, other)` adds one ("Too many DreamConvertibleObject" past 256):

- message **1111 [obj, a, other]** (1110: no other), the NPCs' init (types 100 and 101, `0x462230`, a = 0) and type
  326's init (`0x460640`, a = 2);
- entry `+0` obj, `+4` other (what replaces it), `+8` a, `+0xe0` the spark's flight (−1);
- its glow at `+0x10` (`0x48dfc0`, [PARTICLE.md](PARTICLE.md) §5), whose init takes one rand();
- the replacement is detached; its scale `+0x58..+0x60` is kept at `+0xe8` and set to 0.01 until it grows;
- **`+0xc`, simple** = `0x456100(other)`: 0 with no replacement; else 1 when its class word (slot 8) is none (the
  plain instances' slot 8 `0x472f20` returns 0), class 0 sub 0, or class 4 sub `0x40`. Read in the original's table at
  4 s (wandcmp's TABLE lines): replacements of types 0, 22, 27 and 150 give 1, types 20, 23 and 170 give 0. The port
  takes every other class as 0. On Level_07 (96 entries) and Level_08 (65) its table equals the original's entry by
  entry, simple flags included.

**The tick** `0x455ed0` (from `0x455c80` at the top of the use, every frame, for every entry): the replacement grows
for 2 s after the conversion, scale (a + 0.2 sin(12.56 a)) × the kept scale with a = 1 − g / 2, then the kept scale.
Then, for an object attached (or with a, or not faded out) whose `+0x64` is at least the frame count − 200 (once past
frame 200, else − 5; `0x455ede`), that is posed within the last 200 frames: its glow (PARTICLE.md §5), the converted
object's fade (`0x48e080`: after `fade_wait`, 0 if simple, else 0.6 s, `+0x78` climbs by 4 dt; at 1 it is detached; not
during states 3..7), and the spark's flight (`0x48e6c0`, a timer in the pool's list T, PARTICLE.md §6), whose end converts. The
conversion's bursts are `0x48f6d0` (PARTICLE.md §7).

**The search** `0x455c90(her feet)`: the nearest entry within 600 (d² < 360000) whose object is attached, `+0x78` < 1
and not yet sparked (`+0xd`). Her target `+0xbe8`.

**The conversion** `0x455de0`: the replacement is attached (`+8` | 0x20), fades in and grows (2 s). The object then
goes by its class: an NPC gets slot 63 (`0x462c80`: three butterflies in its place, [NPC.md](NPC.md) §5.5) and sound `0x58`; a type 326 gets `0x4608c0` (§9.5) and sound `0x59`; a
plain object fades out (above) with `+8` | `0x40` and sound `0x59`.

### 9.2 The use `0x454fb0` and its states `+0xcf0`

State 0, with tool 3: the search each frame. Action 4 (use) pressed, gauge `+0xbac` ≥ 0.25, no hold:

- no target: sound `0x66` (gauge < 0.25: `0x65`);
- **not simple: the direct use** (`0x4550e0`, unless a direct use runs): gauge − 0.25, the entry kept at `+0xd14`,
  `+0xcf8` = the length of request 31, sound `0x57`. When `+0xcf8` passes 1.1 s the spark leaves (`0x455d60`): `+0xd`
  set, flight = the distance from the wand's tip to the object × 0.00125; `+0xd14` = 0. While `+0xcf8` > 0 (after
  its countdown) her blender gets a layer of anim 1016 at the clip's time on bit 29 of `N+0x1c`, her right arm
  ([DIALOG.md](DIALOG.md) §3.2: `0x455235`), which raises the wand. At the end a 0.2 s blend;
- **simple, on the ground: the sequence** (`0x45512d`): `+0xbf8` = the entry, gauge − 0.25, hold `0x4541d0(1e8, 0)`,
  request 35, `+0xcf8` = 0.8, the fov at the use kept, sound `0x5b`, state 1.

| state | `+0xcf8` | what | then |
|---|---|---|---|
| 1 | 0.8 s | zoom in, request 35 | |
| 2 | 1 s | the HUD comes in, request 36 | |
| 3 | 0.3 s | its flash | request 37, sound `0x5c` |
| 4 | 1 s | zoom out | the keys (below), 12 s |
| 5 | 12 s | the keys, request 38 | `+0xcf4` = time left, request 39 |
| 6 | 1 s | zoom in | request 40, sound `0x5c` stopped, `0x5d` |
| 7 | 0.3 s | the flash | |
| 8 | 0.6 s | zoom out | state 0, the hold 0 (forced); if `+0xcf4`: the conversion, and sound `0x70` when rand() % 3 = 0 |

**The zooms** (`0x40bf80`, the fov of `0x40c190` at the use × (ease(u) × 0.3 + 0.7), once t < 0.5, u = 2t or 1 − 2t;
ease `0x455a70`: 2u² up to 0.5, else 1 − 2(1 − u)²).

**The keys**: the outfit's set (`+0xba4` + 1, table `0x455a54`: B, A, B, C, A, C with A = 0 1 2 3, B = 0 1 0 1, C = 0 1
2 0), drawn without putting back by rand() % n (`0x41ffc0`) for three, the last the one left, into `+0xcfc..+0xd08`.
Key k is action 3, 1, 0, 2 (down, right, left, up) held past 0.9. In state 5 the asked key (`+0xd0c` counts them)
adds one with sound `0x5e`; four, or the 12 s, end it.

**Frozen** (`0x455ab0`, `App+0x190` bit `0x40`) in states 3..7: the objects' walk `0x402990` skips every object but
her and the target (`+8` bit `0x80` cleared: not posed, not drawn), the fades wait.

### 9.3 The press-collision events of her ground test

Her ground test `0x4b7210` ([PLAYER_MOVE.md](PLAYER_MOVE.md) §8.3) ends, on an instance's press node (`0x4ec1f0` = 3, the object
`0x4ec204`, the node `0x4ec208` in its press list), with the VM's collision events: when the node's flags' second byte
is 1 and the model has collision ids (S`+0x5c`), id = `inst+0x84`[S`+0x44` + (flags >> 16)] (the collision ids follow
the volume ids). The same as `+0x54`: `0x449bb0` (in); else the old one is unpressed (`0x449bf0`) and the new one
pressed (`0x449b70`), `+0x54` = id. Anything else, or not on the ground: the old one is unpressed, `+0x54` = −1. The
scripts' `COL_ACTOR_*` tests wake on them: Level_07's object 12 sends message 338 (her big jump) when she lands on it.
The box's ground test does the same with its own id (§8.4). Ported in `contact_col` (`src/view.c`), for both; the loader keeps
the collision ids (`src/level/ins.c`). `--anim-log`: PCOL lines for hers, BCOL lines for the box's.

### 9.4 The HUD of states 2..8 (`0x48c340` .. `0x48d5d0`)

The use draws the sequence's pictures itself, each tick, in 640 × 480 units. A depth makes some of them quads in the
world, placed in the camera's view. Ported in `src/wandhud.c` (tick side) and `draw_wand_hud` (`src/view.c`, frame
side).

- **The camera cache** `0x48c4a0(fov)`, called at the top of the use with −1 and again by the zooms of states 4 and 6
  with the fov they set: tan(fov / 2) → `0x5cd0a8` (fov across, in degrees; −1 reads the selected holder's), the
  screen's height / width → `0x5cd0bc`, her outfit `+0xba4` + 1 = 0..5 → index 0, 5, 1, 2, 4, 3 → `0x5cd0c4`.
- **Screen to world** `0x48c5a0(x, y, d)`: eye + F·d + R·(tan·d·(1.01 − x·0.00315625)) + U·(tan·asp·d·(1.01 −
  y·0.0042083)). Eye `0x55a118`, the axes R `0x55a0dc`, U `0x55a0e8`, F `0x55a0f4`. R is the *unmirrored* right,
  the view matrix's column 0 negated; without that, the port drew the HUD mirrored. Each quad `0x48c670` goes into
  the renderer's list 4 (`[0x4efea8]+0x474`: 64-byte entries, +0x10 the texture record, +0x34 the vertex count,
  +0x3c 24-byte vertices of FVF 0x142). The instance pass draws them as EFFECT_BLEND, depth-sorted. `0x422e80`
  links an entry into its list only when the next one is taken, so the newest (`[R+0x450]`) is still pending
  when a tick ends.
- **The ring** `0x48c3c0(k, flat, pulse)`: sprite 54 (image 82). Its centre is lerp(her screen point, (320, 240), k),
  where her screen point is `0x48d060`: her feet + (0, 100, 0) through the camera. Size (k·1800 + 200) / 128, plus
  sin(clock·−2π)·0.4 when it pulses; its clock `0x5cd08c` advances by dt and wraps at 1. With flat set it is a 2D
  sprite (`0x457c10`, flag 0x107); otherwise it is a quad 9000 ahead.
- **The spirals** `0x48cfc0(k)`: a0 = the game clock `[0x50d174]+0x20` × 2.512. For i = 0..4:
  - `0x48ca00(i·1.256 + a0, …)` builds a strip of 39 quads 9500 ahead (sprite 61 + idx, colour 0x80808080), with a
    spark at j = 0, 3, …, 39 (sprite 67, scale j/39·4.5 + 0.7, colour 0x40808080);
  - then `0x48d120((i + ½)·1.256 + a0)` adds sparkles at j = 3, 8, …, 38 (sprite 55 + idx, 9800 ahead, scale
    u·4 + 0.7).

  Angles go through the 512-entry tables (`hud_sin_table`).
- **The backdrop** `0x48c340`: sprite 48 + idx at (320, 240), 10000 ahead, scale 640 / (w + 1).
- **The flash** `0x48c960(a)`: sprite 40 (image 0), a 2D additive sprite (flag 0x207) of 1280 × 960, colour
  0xff000000 | aaa with a = fistp(a·128). State 7's last frame gives −1, colour 0xfd7f7f80.
- **The keys** `0x48d250(keys, n)`: the row `0x5cd0a4` slides toward n at 4 per second. Four cases set each key's
  offset, scale and alpha. The asked key blinks every 0.2 s (`0x5cd0c0`, `0x5cd094`) and is drawn through
  `0x45da70` at scale × 0.7. Sprites 81, 79, 78, 80 are keys 0..3.
- **The reset** `0x48d5d0` at state 4's end: the clocks back to 0.

Per state, in the use's order:

| State | Calls |
|---|---|
| 2 | ring(1 − t, flat) |
| 3 | ring(1); t −= dt; flash(t·3.333) while t > 0 |
| 4 | zoom; at the end reset and keys; ring(s), spiral(s), backdrop |
| 5 | keys while n < 4 and t > 0; spiral(0), ring(0, pulse), backdrop |
| 6 | zoom; ring(1 − s), spiral(1 − s), backdrop |
| 7 | ring(1), flash(1 − max(t·3.333, 0)) |
| 8 | ring(t·1.667, flat) while it runs |

The 2D pieces go to the frame's 2D list (`draw_2d`, before the swarm's icon). The 3D quads are drawn farthest first
(10000, 9800, 9500, 9000) as EFFECT_BLEND before the models. The other objects are hidden in states 3..7
(`wand_frozen`).

### 9.5 Type 326, the planters that come back

Type 326 (vtable `0x4bb56c` on the sphere class `0x466260`; Level_01 1, Level_04 8, Level_05 3, Level_06 1: on
Level_04 the planters in front of the doors) overrides slots 1, 6 and 7 only. Its init `0x460640` (slot 1, after the
base's `0x456800`): state `+0x178` 0, `+0x17c` 0, `+0x180` 5, the sphere 200 (`0x466380`), class word 5 | `0x80`, and
the wand's entry `0x455b20(it, 2, none)` kept at `+0x184` with its glow 150 up (`0x48e680`). Its tick `0x4606b0`
(slot 6, from the walk over the frame's list, with the game's dt `[0x55a110]`: the frame before's, [VM.md](VM.md) §5)
steps `+0x17c` down and, when it is out (≤ 0):

| state | when out | next |
|---|---|---|
| 0 | clip 1 at speed 1, looped (`0x435d70(it, 1, 1, 1, 1, 1)`), the FX `0x492670(+0xc, it)` | 1, 2 s |
| 1 | clip 2 then 3 looped (`0x435d70(it, 1, 2, 3, 3, 3)`), the FX `0x492630(+0xc)`, `+8` bit 0x40 off, sound `0x5a` at it | 2, clip 2's pass (`0x435e30`) less 2 |
| 2 | its entry's `+0xd` cleared: the wand can spark it again | 3 |
| 3 | nothing | |
| 4 | before the step the fade (slot 29) 1 − 2 × `+0x17c` at once; when out clip 0 (`0x435d70(it, 1, 0, 0, 0, 0)`) | 5, 0.3 s |
| 5 | before the step the fade `+0x17c` × 3.3333333 (`0x4bd3cc`) at once; when out the fade 0 | 0, `+0x180` less 2 |

The conversion's `0x4608c0` sets state 4 with 0.5 s and `+8` bit 0x40 (no floor, no walls). So a planter is out
the first frame it is listed (clips 1 and 2 with their FX, [PARTICLE.md](PARTICLE.md) §36, and the sound, 2 s apart);
the wand fades it out in 0.5 s, shows it shut (clip 0) fading back in 0.3 s, and 3 s later it opens again and, 2 s
after, can be taken again. Level_04's clip 2 is 4 s.

**The port** (step 176): `t326_tick` and `wh_t326` (`WandHost.t326`) in `src/view.c`, `Obj.t326`; the walk ticks the
listed ones (`class_tick`), as the other slot 6 classes. `--anim-log`: `T326 t slot from>to tm fade gone ax` at each
change of state.

**Checked** with `out/b176/py/str.py Level_04 80 DIR --setpos "65:-1400,100,-3000" --keys "66:NEXT 68:USE"` against
the port on its frames (`--vm-frames`, `--press-vm --press "66:next:0.15,68:use:0.15" --set-pos
"65:-1400,100,-3000"`): the five planters 696..704 out at 65.00 s, open at 67.01, still at 69.04; 700 converted at
68.79 (in its state 2), shut at 69.19, waiting at 69.50, out at 72.50, open at 74.50 and still at 76.51, in the same
frames with the same timers (−0.0267429 and −0.00813636 at the ends of state 2) and fades, and the axis `+0x34` the
FX reads equal to the original's. The FX: PARTICLE.md §36. A free run converts 700 a second time at 78 s.

Not ported: the class words of replacement types not seen on Level_07/08.

### 9.6 Checked

`tools/wandcmp.py LEVEL --keys ... [--set-pos T:X,Y,Z]` breaks just after the use (`0x47de59`) and logs the state,
`+0xcf8`, the keys asked and given, gauge, hold, fov, her target and the entry's object and replacement (cell, `+0x78`,
flight, scale); `--view --anim-log` writes the same WAND lines. Level_07, difficulty 0 (2026-12-07). Its convertible
objects are out of reach on foot (the bush 1105 is only passed in the air over press 12's big jumps), so both games
move her feet (`+0xc`, `+0x240`) beside one at 5 s with `--set-pos` and she falls to the floor there:

- the bush 1105 (replacement 933, a seed: not simple), "3:NEXT 7:USE", `--set-pos 5:3250,-600,-260`: the direct use
  at 7.00 in both, gauge 0.75, the spark at 7.10, flight 0.164 / 0.186 before her blender's layer was ported
  (0.1622 / 0.1596 since), 933 attached 7.28 / 7.29, 1105 fading from 7.89 / 7.90 and detached 8.13 / 8.14, 933 grown 9.28 / 9.30;
  its scale within 0.009, its fade within 0.02;
- object 59 (replacement 1266, type 0: simple), "3:NEXT 7:USE 13:SEQ:5", `--set-pos 5:40300,400,1290`: states 1..8
  at 7.00, 7.81, 8.81 / 8.82, 9.11 / 9.13, 10.11 / 10.14, 13.03, 14.03 / 14.04, 14.33 / 14.35, back to 0 at 14.94 /
  14.96 (the original's states count its frames' dt, a little over 0.01); four keys given at 13.00–13.02, in time;
  1266 attached 14.94 / 14.96, 59 detached 15.19 / 15.21, 1266 grown 15.94 / 15.97; the fov within 1.95 (the drift),
  the scale within 0.025, the fade within 0.03. The keys drawn were 1 0 1 0 / 0 0 1 1 (both set B) until the
  glows' registration rand() was ported; now both draw 1 0 1 0.

**Her layer** (`--tip`): the original logs the wand's position at her slot 4 `0x451a60` (TIP lines) and the layers
`0x4423c0` adds (LAYER lines); wandcmp compares them with the viewer's TOOL lines of controller 1 (the tick before)
and its INFO lines' layer count. The bush run (2026-12-07): the layer from 7.00 to 8.19 in both; the wand within
1.91 (median 0.94) in the layer's first 0.2 s, where her arm swings fastest, and within 1.58 (median 0.08) after;
before and after the layer within 0.02. Without the layer it was 17 off by median and 59 at worst.

**The HUD** (§9.4): `tools/wandhudcmp.py [LEVEL] [--keys ...] [--set-pos ...] [--view-only] [--all-quads] [-v]`. The
defaults are object 59's run above, 16 s.

How the original's side is read:

- `0x457c10` breaks, filtered to the HUD's callers (`0x48c340` .. `0x48d5d0`, `0x45da70` .. `0x45dac0`), give the
  2D sprites.
- At `0x47de59` it reads list 4 (reversed) and the pending entry `[R+0x450]` (kind 0, stride 0x18, images 82 and
  104).
- Each vertex is turned back into 640 × 480 and a depth through `0x55a118`, `0x55a0dc`, `0x5cd0a8` and `0x5cd0bc`.

The viewer writes the same pieces to `--anim-log` (WHG, WH3, WH2 lines). It runs twice: on its own clock, then with
the original's game clock replayed (`--wand-hud-replay`, from the WHG lines' clock=). The original's game clock leads
the VM's time by 0.011–0.108 s (mean 0.021), since it counts frames and the VM counts 100 Hz ticks. The spirals turn
with that clock.

Level_07 (2026-12-07): the HUD on 441 ticks of the original and 714 of the viewer (7.82 .. 14.97 s). On 429 of the
common ticks, both are in the same state with the same pictures (images, colours, counts); 3 have other pictures and
7 are in another state.

With the clock replayed:

- The backdrop matches exactly, and the 3D ring of states 3 and 7 is within 0.01.
- The 2D ring of state 2 is within 0.81 (median 0.27).
- The keys of state 5 have a median of 0, are within 1 for 98 % and within 1.3 at worst.
- The spirals, sparks and sparkles of state 5 have a median of 0 and are within 1 for 99–99.7 %. The worst cases
  (15.4, 9.3, 8.9) are a single step of the 512-entry angle table.
- In states 4 and 6 the medians are 0.8–1.3. The ring is within 19 (state 4) and 53 (state 6), and state 8's 2D ring
  within 5.2. The flashes' colours are a step apart. All of these follow the states' own progress, which the original
  counts in frame dt.

On its own clock, the viewer's spirals are off by a median of 19 (up to 244). The ring's pulse, the keys' slide and
the blink drift for the same reason: the original advances them by the frame's dt and the port by 0.01. With the keys now
drawn the same (above), their pictures match but for 4 colours at 13.00.

The glows, the spark and the bursts are checked by `tools/wandpartcmp.py` (PARTICLE.md §9).

The 3D quads are depth-tested 9000–10000 ahead and drawn before the models, so a model farther away than that could
cover them. This is rare, since the other objects are hidden in states 3..7.

## 10. Tool 4 in use: the butterfly

Ported in `src/tool.c` (`tool_ride`), `src/player.c` (the jumper's flight) and `src/view.c` (the butterfly); checked
with `tools/ridecmp.py` (§10.5). Written 2026-12-07.

### 10.1 The butterfly, message 334

Every story level's script gives her one at its start: **334 [player, obj]** (`0x454369`; Level_01 1119, Level_02 493,
Level_03 42, Level_04 70, Level_05 84, Level_06 184, Level_07 579, Level_08 979). obj becomes `+0xc00`, gets MocapChb
(`App+0x3c`, `0x435900`) and `+8` bit `0x20`, and is detached; its class word (slot 8) gets kind 1 (`(w & ~0x1e) | 1`;
"Butterfly for dream must be Instance_Game" when it has none). The scripts make it a type 0 (Level_07: `1200 [579, 0]`),
so the base tick `0x456920` moves its fade `+0x78`. Its texture entry 0 is put in mode 7 at frame `+0xc0c` (0, from the
ctor) every frame tool 4 is picked (`0x47fe84`).

### 10.2 The use `0x47fd30` and its states `+0xbfc`

With tool 4 picked (`+0x800` taken as 0): on the ground (slot 41, `+0x26c`) she may take off again, `+0xc09` = 1.
Action 4 with the gauge × 6 not above 1: sound `0x65` (no ride running). Action 4 with the gauge × 6 above 1, no ride,
`+0xc09`, no half turn (`+0x780`) and no hold `+0x278` (`+0xd18` taken as 0): **the take-off**: `+0xc09` = 0, request
33, `+0x278` = `+0x280` = `+0xc04` = clip 33's length (1.5 s), `+0xbfc` = 1, the particles `0x49ba20`(her `+0xc`, 100,
250, 1) and sound 2.

| state | each frame | at `+0xc04` ≤ 0 |
|---|---|---|
| 1 the take-off | request 33, `+0xc04` −= dt | no butterfly: "No Butterfly set for the dream...", state 0. Else `+0xc04` = gauge × 6, state 2, `+0xc08` = 0, the jumper reset (`0x44cb40`) and hovering (`0x44d080`, §10.3); the butterfly plays clip 1000 looped at speed 1 (`0x435d70`), request 46, her blend 0.2 s (`0x442390`), the butterfly's fade 0.95 at once, then toward 0.75 at 0.5 per s (slots 29, 28, 29); sound 1 |
| 2 the flight | request 46; lim = clip 34's length × 0.25; `+0xc04` = gauge × 6, or −= dt once `+0xc08`; action 4 above lim: `+0xc04` = lim; the gauge −= dt / 6 unless `[0x5349b4]+8` or the hold; from above lim to lim or below: `+0xc08` = 1 | state 3, the particles (…, 0), request 34, `+0x278` = `+0x280` = `+0xc04` = clip 34's length, the butterfly fades toward 1 at 0.5 per s, sound 1 stopped, sound 3 |
| 3 the landing | request 34, `+0xc04` −= dt | the butterfly detached, `+0x280` = 0, the jumper reset and dropped (`0x44d030(0)`): she falls from where she is; state 0 |

So the flight lasts as long as the gauge (6 s for a full one), and the use or a low gauge leaves a quarter of clip 34
(0.375 s) before the landing. The landing clip plays where she is, in the air; she falls only after it. A frame
in states 2 and 3 makes `0x452ee0(1)` (her second instance) the butterfly, which the frame then poses with her
(`0x4028b0`).

**In her update** (`0x451e10`, at `0x452e13`), in state 2 the butterfly takes her `+0xc` and her axes `+0x34`, `+0x40`,
`+0x4c`, `+0x134` = `0xff808080`, and is attached there (`0x413ab0`). In state 3 it stays where she left it and fades.

**Elsewhere**: the switch `0x47dc90` waits for state 0; message 339 (her hurry) is ignored during a ride (`0x4542a4`);
her start `0x4513c0` sets state 0, `+0x280` = 0 and stops sound 1; `0x480210`, the ride's end when she is hurt
(`0x453c70`), is not ported with the hurt itself.

### 10.3 Her jumper in the flight

The jumper (PLAYER_MOVE.md §8.2) reads `+0xbfc` = 2 through J`+0`:

- `0x44cb90` sets J`+0x44` (the fall's final speed) to 0, and `0x44cf00` uses 0 past the end of the parabola: below
  where a fall started she does not sink, she **hovers**.
- `0x44d080` starts the flight: set 0, state 3, J`+0x50` = 1, t = the rise's span / time / 2 (the parabola's end).
- In state 3 the fall (J`+0x2c`) and J`+0x4e` stay 0, and the jump button **flaps** once t > 0.5 (`0x44d0d0`(0), then
  the state-4 step as well): a new rise of 260 and its fall back to about where it began, where she hovers again.
  Held, the next flap comes at t = 0.5, just before the fall's end (Level_07: 12 higher).
- States 1 and 4 do not land while she flies.
- State 0 (`0x453370`) lets the button count in the flight even when the input does not steer her (unless the hold),
  and runs her always forward (S`+0x12f`, PLAYER_MOVE.md §12). While `+0x280` > 0 (the take-off's and the landing's
  clips) it counts `+0x280` down instead of running the jumper, and her step gets no rise.

### 10.4 Not ported

`+0x800`. The particles of the take-off and the landing (`0x49ba20`) are [PARTICLE.md](PARTICLE.md) §30 (step 153),
the hurt's end of the ride (`0x480210`) and `+0xd18` are §6, and tool 4's controller `+0xc78` is §10.6 (step 129).

### 10.5 Checked

`tools/ridecmp.py LEVEL --keys ...` breaks after the tools (`0x47de67`) and logs the ride, the gauge, the hold, the
jumper's state and t, her feet and the butterfly (fade, cell, position); `--view --anim-log` writes the same RIDE lines.
Level_07, difficulty 0 (2026-12-07):

- "3:NEXT 3.5:NEXT 4:NEXT 5:USE", 17 s: the take-off at 5.00 in both, the flight 6.49 / 6.50, the butterfly attached
  6.50 / 6.51, the countdown 13.70 / 13.71, the landing 14.07 / 14.09, its end and the butterfly detached 15.58 /
  15.60. Her feet within 27 in the flight (median 7.5), the fade within 0.013, the gauge within 0.002 but for a
  pickup she crosses 2 ticks later (+0.26).
- "… 7:SPACE:1.2 9:SPACE:0.3 10.5:USE", 14 s: flaps at 7.01, 7.82 and 9.01 in both, the use's countdown at 10.50 in
  both, the landing 10.87 / 10.88, its end 12.38 / 12.39; her feet within 11, the gauge within 0.0021, `+0xc04`
  within 0.014, the fade within 0.006.

The viewer's other lines are byte-equal to the last build's on Level_01–04, 08, MG_02, Garden and Level_07 (with the
box's, the wand's and the plant's keys).

### 10.6 Tool 4's controller `+0xc78`: the butterflies about her

Her ctor `0x4506d0` makes a 0x100-byte controller (`0x48b1a0`, the player at `+0`) that flies five little butterflies
about her while tool 4 is picked. Ported in `src/flutter.c` (step 129). Each butterfly is 0x30 bytes from `+4`: where
it heads from her `+0xc` (`+0`), its place (`+0xc`), its heading (`+0x18`, y 0), a timer (`+0x24`), its size
(`+0x28`) and its picture (`+0x2c`). `+0xf4` is the state, `+0xf8` the game clock of the last sparkles, `+0xfc` the
fade.

- **The ctor** `0x48b1a0`: size = rand() / 32767 × 30 + 40 and picture 58 + i % 3 of the common bank for each, then
  `0x48b220` about her `+0xc`; state 0, `+0xf8` = −1. The fade is left as operator new gave it (−1.75e‑26 in the
  traced run, at most 0).
- **The reset** `0x48b220` (also `0x48b540` from her start `0x4513c0`, at `0x4515f8`): each one's goal `0x48b130`
  (y = r × 150 + 50, then x and z = r × 400 − 200: 3 rand()), its place her `+0xc` + that, a heading of
  (2r − 1, 0, 2r − 1) normalized (2 rand()) and its timer 0. 25 rand() in all. Her start runs once from her ctor and
  twice more in her begin (`0x450cb0`, `0x450c40`), and again at each start after a loss: with the ctor's 30, every
  level draws 105 before the first frame.
- **The frame** `0x48b450`, the first of her slot 4's controllers (`0x451b41`, before kind 0's, which draws rand()
  too), by the game's dt `[0x55a110]` of the frame before and the game clock `[0x50d174]+0x20`:
  - state 0, tool 4 picked: state 1; with the fade at most 0 the reset about her; the step; the sparkles if the clock
    is 0.3 or more from `+0xf8` (`0x48b550`: `+0xf8` = the clock, `0x48b5a0` at each one's place); the fade 1.
  - state 1: tool 4 put away, the fade −= dt × 4 and, once at most 0, state 0 and nothing drawn; tool 4 picked, the
    fade += dt × 4 up to 1. Then the step.
- **The step and the draw** `0x48b2e0`: the colour `fistp(fade × 255) << 24 + 0x808080`. Each one's timer −= dt;
  out (at most 0), a new goal and timer = (r × 1.5 + timer) + 1. Its target is her `+0xc` + the goal. Its heading
  turns toward the target by dt × 3 of the gap (`0x4474e0`, `0x447450`, `0x447560`; cos and sin of the result), it
  moves dt × 550 along it, and its height closes on the target's by dt × 3 of the difference. `0x48ad70` then adds
  it to camera 0's batches of list 4 (12 vertices, sorted by its place).
- **The wings** `0x48ad70(pos, dir, img, clock × 5, size, colour)`: w = (dir.z, 0, −dir.x) and u = w × dir, both
  normalized. The flap's step is k = `fistp(sin[fistp(clock × 5 × 512) & 511] × 110) & 511` (the 512-step tables
  `0x5cb804`, `0x5cc814`), the same for all five. Each wing is the quad pos, pos − dir × size/2, that + q × size/2,
  pos + q × size/2, with q = cos[k] w + sin[k] u for one and −cos[k] w + sin[k] u for the other (uvs 0.99/0.01).
- **The sparkles** `0x48b5a0(at)`: two particles of list B (life 0.35, image 65, list 5, side 20, grey 0x80, alpha
  0xff, a turn of rand() % 512 each). Their update `0x48b640`: side += dt × 150, grey `fistp((1 − t) × 255)`
  (PARTICLE.md §20). `0x48b5a0` has two other callers, kind 0's controller (`0x48a5b9`) and kind 1's (`0x48ac4d`),
  when their tool is shown (§2.1, step 151).

**Checked** (step 129). `out/b129/btr.py LEVEL S DIR [--keys ..] [--shot T]` traces the original: the controller's
frames (before and after), the ctor, resets and starts with her `+0xc` and the stream's count, the wings' vertices,
the sparkles and their updates, and the rand() values. `out/b129/mk.py` and `out/b129/chk.c` replay them through
`src/flutter.c`. On Level_07 with "3:NEXT 3.5:NEXT 4:NEXT 9:NEXT 10:PREV" (tool 4 at 4 s, put away at 9 s, picked
again at 10 s), 14 s: 719 frames, the last start and 3,590 butterflies' wings are bit-exact (vertex 11's colour is
stored after the traced point), and 623 of 623 sparkle updates. The three resets' places in the viewer equal the
original's, and its stream stands at 55 draws after them as the original's. Tool 4 is picked at 4.00 s in both.
The picture: the butterflies by her as in the original's at 5 s.

### 10.7 Type 302, the butterfly areas

Not a tool, but the same butterflies: type 302 (class `0x466ce0`, vtable `0x4bdd08`, 0x19c bytes, on the sphere base
`0x466260`) flies n of them about random points of its own box. Ported in `src/flutter.c` (`flutter_area_*`) and
`src/view.c` (`area_*`; step 132). The scripts make 4 on the Garden (10 butterflies each), 16 on Level_01 (138 in all)
and 1 on Level_03 (20), each with message 490.

- **The class.** The ctor sets `+0x178` = 1 and the FX `+0x180` (0x14 bytes, ctor `0x496220`: the owner `+0`, the
  butterflies `+4`, their count `+8`, the fade `+0x10`) empty. Slot 1 `0x466e20`: the sphere's radius 100
  (`0x466380`). Slot 2 `0x466e40`: the base reset `0x456840`, `+0x178` = 1, `0x4967d0`. The handler `0x466ea0`:
  490 [obj, n] (SetButterflyArea; its checks print "SetButterflyArea() doit etre uniquement fait dans Init du
  virtual !!!" and "Too much butterflies or negative butterfly number in area!") sets `+0x17c` = n, `0x496730(n,
  this)` and `+0x178` = 1; 491 [obj, on] sets `+0x178` = (on == 1). No script sends 491.
- **The tick** `0x466e60` (slot 6, the frame's listed objects): with `+0x178` = 1, the sphere tick `0x466390` and,
  when seen, `0x4968b0`; otherwise `+0x174` = 0. The game's dt `[0x55a110]` is the frame before's there.
- **The set** `0x496730(n, owner)`: operator new(n × 0x30), each one's size and picture as tool 4's (rand() / 32767
  × 30 + 40, image 58 + i % 3), then `0x4967d0`, the fade 1. Nothing else writes the fade.
- **The reset** `0x4967d0` (also `0x496a50`): each one's goal `0x496610(i)`, its place the owner's `+0xc` + the goal,
  a heading (2r − 1, 0, 2r − 1) normalized and its timer 0. 5 rand() a butterfly.
- **The goal** `0x496610(i)`: with the owner's scale s (`+0x58`..`+0x60`), a = r × (200 s.x − (−200 s.x)) − 200 s.x,
  b = r × 400 s.y − 400 s.y (from −400 s.y to 0), c as a with s.z: 3 rand(). The goal is a × the axis `+0x34` +
  b × the axis `+0x4c` + c × the axis `+0x40`: b, the scale's y, goes along the third axis. The models are z-up, so
  that axis is the world's y and the box stands above the object.
- **The step** `0x4968b0` is tool 4's (§10.6) but for the target, the goal + the owner's `+0xc`, and the timer's
  order: timer = (r × 1.5 + 1) + timer. The wings `0x496250` are `0x48ad70` (the same code, another `fistp` scratch
  word).

**Checked** (step 132). `out/b132/atr.py LEVEL S OUT` traces the original's sets (`0x496730`, `0x4967b5`) and ticks
(`0x4968b0`, `0x496a47`) as raw words, with holdrand, the dt and the clock; `out/b132/mk.py` and `out/b132/chk.c`
replay them through `src/flutter.c`. Level_03, 6 s: the set and 102 ticks of 20 butterflies bit-exact, and the stream
after the set equal to the original's. Level_01, 4 s: 16 sets (boxes turned by 45° and others, scales up to 3.72)
and 81 ticks bit-exact. Under the original's frames (`--vm-frames`) Level_03's area first ticks at 1.27 s, as in the
original. randcount at 30 s: the port gains 1,487 draws on Level_03 (the original's callers: 1,464), 1,263 on
Level_01 (1,256) and 249 on the Garden (240; its areas are never seen in 30 s, in both). shotcmp of Level_03 shows
the little butterflies above the platform, as the original's.

### 10.8 Type 301, the beehives

Not a tool either, but the same family of FX (`0x496e90` .. `0x4975b0`): type 301 (class `0x467fb0`, vtable `0x4bdec4`,
0x430 bytes, on the sphere base `0x466260`) is a beehive whose ten bees fly out of it and back. Ported in
`src/flutter.c` (`hive_*`) and `src/view.c` (`hive_*`; step 133). The scripts make one on the Garden (the stump of
object 619) and three on Level_01 (2281, 2282, 2285), each with 485 [obj, 1] then 487 [obj], and call the bees out
and home with 486 [obj, on] from volumes she walks into (the Garden's 66: out as she enters it, home 2 s after she
leaves it; on Level_01 2282 and 2285 come out at 0.5 s and go home while she is in volumes 734 / 735, and 2281 comes
out in volume 708).

- **The class.** The ctor sets `+0x178` = `+0x424` (the mode) = 1. Slot 1 `0x4680a0`: the sphere's radius 800, `+0x164
  &= ~0x1f`, attached (`0x413a50`); the way `+0x418` = its first bit-1 marker's second point (`0x4372c0(1, out, 0)`)
  less `+0xc`, normalized; the bees `0x496e90(this, +0x424)`; the sound `+0x410` and its volume `+0x414` 0. Slot 2
  `0x468680`: the base reset `0x456840`, `+0x178` = 1. Slot 18 `0x4681a0` (leaving the frame's list): the sound
  stopped (`0x4683d0`).
- **The handler** `0x4682c0`: 485 [obj, on] `+0x424` = (on == 1), with on `+0x178` = 2, then `0x496e90(this,
  +0x424)`; 486 [obj, on] on mode 1: on, `+0x178` = 1 and `0x497540`; off, `+0x178` = 2 and `0x497570`; on mode 0
  `0x497520` / `0x497500`; 487 [obj] `+0x178` = 1 and `0x496e90(this, 1)`; 488 [obj] `+0x178` = 0. 487 and 488 carry
  no argument.
- **The tick** `0x4681b0` (slot 6, the frame's listed objects), with the game's dt `[0x55a110]` of the frame before:
  with `+0x178` 1 or 2, the sphere tick `0x466390` and, when seen, the bees `0x4971d0`; a mode of 2 (never given)
  sets `+0x178` = 0; otherwise `+0x174` = 0. Then the sound, seen or not: while the first bee is out (`0x4975b0`: its
  state not 3, 4 or 5) sound event 0xb loops at the hive (`0x468400`: `0x45efc0(sample, this, range × 100, volume ×
  0.01, 1, −1, 0)`) and its volume rises by dt × 0.5 to 1; otherwise it falls by as much to 0, where the sound stops.
  Each tick sets the voice's volume to volume × the event's × 0.01 (`0x468460`, the manager's slot 0x28).
- **The bees** `+0x17c` (0x294 bytes): the mode `+0`, ten bees of 0x40 bytes from `+4` (pos, heading (y 0), target,
  speed `+0x24`, wait `+0x2c`, fade `+0x30`, rate `+0x34`, a flag `+0x38`, alpha `+0x39`, state `+0x3c`), the
  picture's timer `+0x284`, the owner `+0x288`, the picture `+0x28c` and its toggle `+0x290`.
  - The set `0x496e90(owner, mode)`: the picture's timer 0.1, picture 70; each bee at the owner, a heading (2r − 1, 0,
    2r − 1) normalized and a speed r × 200 + 350 (3 rand()). Mode 0: state 0 and a target (`0x496fb0`), alpha 255.
    Mode 1: state 5 (hidden), fade, alpha and wait 0.
  - The target `0x4970a0(i)`: the owner's `+0xc`, then by state: 2, a wait (r × 0.0300000012 + 0.02) × i (the
    constant `0x4bf0ac` is `0x3cf5c290`, not 0.03f); 3, a wait 1.8; 4, nothing; others, 300 along the way, then
    (r × 400 − 200, r × 100 + 400, r × 400 − 200) about it and a wait r × 0.7 + 0.3. Then the rate: with the flag,
    r × 0.5 + 1.5 and the flag cleared, else 3. Mode 0's `0x496fb0` is the same but for state 0's target (r × 200 −
    100, r × 100, r × 200 − 100), no way, and a rate of 1 with the flag.
  - 486 on mode 1: on (`0x497540`), every bee state 2 and a target (1 rand(): they come out one after another); off
    (`0x497570`), a bee whose fade is below 0.2 fades out at once (wait 0, state 4), the others go home (state 3,
    flag). On mode 0, every bee state 1 (`0x497520`) or 0 (`0x497500`), with the flag.
  - The tick `0x4971d0`: every 0.03 s the picture swaps between 70 and 69. For each bee not hidden, when its wait is
    out: on mode 0 a new target; else by state: 2, while the fade is below 0.2 the alpha fistp(fade × 5 × 255) and the
    fade up by dt, then state 1, alpha 255, the flag, a target and a wait of 1; 3, alpha 255, a target (home), fade
    0.2 and state 4; 4, while the fade is at least 0 the alpha from it and the fade down by dt, then state 5; 1 and 0,
    a target. Then its move: on mode 1 with a rate below 2 it eases onto the target, pos += (target − pos) × dt ×
    rate; otherwise, but in states 2 and 4, it turns toward the target as tool 4's butterflies (`0x4474e0`,
    `0x447450`, `0x447560` with dt × 3), steps dt × speed along its heading and closes on the target's height by
    (target.y − pos.y) × rate × dt. Then its billboard (`0x486d90(s, 0, 0)`, the struct on the stack): list 4, side 30,
    grey 0x80 with its alpha, uv 3 when it heads to +x else 1 (mirrored), and its wait down by dt.

**Checked** (step 133). `out/b133/ktr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` traces the original's sets,
handler, ticks and billboards as raw words; `out/b133/run.sh TRACE` replays them through `src/flutter.c`
(`out/b133/mk.py`, `out/b133/chk.c`). The Garden, dropped through volume 66 at 2 s, 12 s: 3 sets, both 486s and 1,029
ticks with their 3,556 billboards bit-exact. Level_01, set by 2282 at 62 s, 72 s: 6 sets, 2 486s and 204 ticks of
the three hives with 1,660 billboards bit-exact. The sets' and 486's draws step the stream as the original's (30 a
set, 10 a call). Under the original's frames (`--vm-frames`) the Garden's hive ticks from 3.64 s to 12 s in both
(1,029 ticks), and the sound starts at 2.02 s; its first 20 ticks equal, then the rand() stream (other callers not
ported) gives other targets. The original's shot shows the bees about the stump's top. Mode 0 (`0x496fb0`,
`0x497520`, `0x497500`) is ported but no script gives it.

### 10.9 Type 11, the exploding boxes

Not a tool either, but one of the roadmap's rand() users (`0x46f240`): type 11 (vtable `0x4be99c`, ctor `0x46f080`,
0x1d4 bytes, "exploding object") is a box that breaks into its pieces under her. The pieces fly out, spin, bounce on the
ground below and fade, and the box comes back 3 s later. Ported in `src/crate.c` and `src/view.c` (`crate_*`; step
134). Level_02 makes 79, Level_04 7 and Level_05 22, each script with 1200 [obj, 11] and 1180 [obj, 16]: 1180 keeps an
object only when its mask has the difficulty's bit (App+0x3f4), so the boxes stay attached at difficulty 4 alone and
are detached and inert otherwise. Under COL_B3_BIT0, her press on the box's collision, the script sends 345 [obj],
then 340 [obj] 1 s later. Most boxes sit on plain blocks (models 11..14); box 0x285 on Level_02 (55803.7, 2249.0,
12546.2) has nothing under it but the ground 1,300 below.

- **The class.** Slot 1 `0x46f240`: the base init `0x456800`, `+0x164` = (& 0xfffff805) | 5, `+0x174` = 2, `+0x184`
  (the kind) 0, `+0x188` (comes back) 1, `+0x18c` 3, `+0x190` 0; four arrays of one entry per mesh node (S+0x2c):
  `+0x194` offsets, `+0x198` velocities, `+0x19c` turns (quaternions, w 1), `+0x1a0` spins (w 1); six rand01
  (`0x41fff0`): `+0x1a8` r × 400 + 150 (the spread in x and z), `+0x1ac` r × 700 + 300 (up), `+0x1b0` r × 200 + 1400
  (gravity), `+0x1b4` r + 1.5 (spin), `+0x1b8` r × `0x3e4ccccc` + 0.6 (bounce), `+0x1c4` (r + r) + 6 (read by
  nothing ported); `+0x1bc` 1, `+0x1c0` 75, `+0x1c8` −1. Slot 2 `0x46f490`, run right after slot 1: `+0x164` bit
  0x800 set or cleared by the kind, the base reset `0x456840`, the message mask's bit 4 cleared, `+8` &= ~0x60,
  `+0x178` = `+0x174`, `+0x150` = 1 (only the whole box's packs draw), `+0x170` = 0, `+0x180` = −1, slot 29 (0, 1)
  (the fade snapped to 0), re-celled where it is (`0x413ab0(0)`), the arrays cleared, `+0xa0` = 0.
- **The handler** `0x46fff0`: 80 slot 2; 340 the break `0x46f8f0(0)`; 342 [obj, n] `+0x174` = `+0x178` = n; 343 the
  kind (errors "Unknow type for exploding object", "You can't redefine a generic box"); 344 the eight parameters
  (−1 keeps one); 345 the hit `0x46f890`; 346 [obj, var] `+0x1c8` = var & 0xffffff, SetVar(var, 0). The scripts
  send 340 and 345 alone.
- **The hit** `0x46f890`: `+0x150` = 0x100000 (the pieces' packs), the burst `0x492de0` at `+0xc` less 50 in y,
  then sound event 0x6a + rand() % 2 (`0x456200`, 2D). The burst is a timer of list T (life 0.15) whose update
  `0x492e20` counts `+0x1c` down by dt and, when out (at once), adds 0.2 and throws 8 billboards: life 0.8, list 4,
  uv 0, turn rand() % 512, side 130, image 18 (`0x15f0` / 0x138), grey 0x80, alpha 0xff; billboard i's way (`+0x58`)
  is (cos a, 0, sin a) normalized for a = i × 0.785, its start (`+0x64`) the timer's point + 50 × the way + 50 up, its
  `+0x70` the timer's t. Their update `0x492c80`: pos = start + t × 200 × way, y + sin(t × 3.14) × `+0x70` × 60, side
  += dt × 100, alpha fistp((1 − t) × 255) (grey >> 1 on list 5).
- **The break** `0x46f8f0(0)`: sound event 0x6c (`0x46f860`, kind 0), `+0x150` = 0x100000, `+0x64` = 0xfff and slot
  3 (1) (posed now); each mesh node whose N+0x20 has a bit of `+0x150` is a piece, at p = M × N+0x60 in the frame's
  matrices; the centre is the middle of their box in x and z and its bottom in y. The floor `+0x1a4` = the ground
  under `+0xc` + (0, 1, 0) (`0x4816b0`: y − dist, or y on none) + `+0x1c0`. Per piece: v = normalize(p − centre);
  when |v.y| < 0.95 (a double) rand() % 2 picks the axis (0, ±1, 0), the spin's axis is normalize(axis × v) and its
  speed `+0x1b4` ± 20 % (one rand01); all four spin words + 0.577 (`0x3f13b646`); the velocity `+0x1a8` × v.x, `+0x1ac`
  × v.y, `+0x1a8` × v.z, each ± 10 % (3 rand01). Then `+0x164` &= ~0x800, `+8` |= 0x60 (on the dynamic list, skipped
  by the floor and the walls), state 1 with `+0x17c` = 2, slot 28 (0.01), slot 29 (1, 0) and the mask's bit 4.
- **The tick** `0x46f610` (slot 6, the frame's listed objects; nothing while paused), with the game's dt (`+0x28`):
  state 0 SetVar(var, 0) with a var; state 1 var 1, `+0x17c` −= dt, at 0 state 2 and from 1 the fade's rate 1/s;
  state 2 waits for the fade `+0x78` past 0.99 (`0x4bd3c0`), then state 3 with `+0x190` = `+0x18c` (or detached
  without `+0x188`); state 3 counts `+0x190` down, then slot 2, slot 29 (1, 1), slot 28 (1), slot 29 (0, 0): back,
  fading in over 1 s. Then the base fade `0x456920`.
- **The pose** `0x4701e0` (slot 3), in state 1 with bit 1 and `+0x64` not the frame's: the nodes posed by `0x43de80`
  (no clock, no relink), then, not paused, each piece moved by dt: its turn by the half angle −spin.w × dt × 0.5 about
  the spin's axis (fsin and fcos), its offset by velocity × dt, gravity off its velocity's y, and below the floor
  (its point's y + offset) while falling the velocity's y turned up × `+0x1b8` and the spin × `+0x1bc`; then each piece's matrix
  turned about its N+0x60 by its turn and moved by its offset. The cull `0x4701c0` passes it in state 1 (`+0x7c` 0).
- **The model's nodes.** N+0x20 is N+0x10 ORed from the node and its ancestors, 1 when that is 0 (the box: node 1 → 1,
  the pieces 3, 4, 5 → 0x100000); N+0x60 is the float sum of the node's points less its pivot over their count
  (`0x41d3a6` .. `0x41d40d`). `src/level/ins.c` reads both (InsNode.group, .center).

**Checked** (step 134). `out/b134/btr.py LEVEL S DIR [--setpos T:X,Y,Z] [--obj ID] [--diff N]` traces the original's
inits, resets, 345s and 340s (the nodes' N+0x20 and N+0x60), the break's arrays, the ticks and each pose's arrays and
matrices before and after, with the rand() draws; `--diff 4` sets the difficulty at the load. `out/b134/run.sh TRACE`
replays them through `src/crate.c` (`out/b134/mk.py`, `out/b134/chk.c`). Level_02 at difficulty 4, set on box 0x285
at 3 s, 12 s: the 79 inits, the break and its 148 poses bit-exact; the trace's N+0x60 equal the loader's. The port's
run (`--difficulty 4 --set-pos 3:55803,2330,12546`): 345 at 3.26 s, 340 at 4.26 s with the ground 925.176758 (the
original's floor), state 2 at 6.26 s, 3 at 6.27 s and back at 9.28 s, as the original's at 3.36, 4.37, 6.37, 6.38 and
9.38 s (she lands 0.1 s sooner); 201 steps of the pieces in the 2 s. The inits step the load's stream by 474, 42 and
132 draws on Level_02, 04 and 05.

**Not ported.** `+0x164` bit 0x800, which nothing reads (step 164: `0x44e06a` and `0x473fc6`, once taken for her aim,
test a menu item's flags in the item lists `0x44df50` and `0x473610`, MENU.md §5); messages 342, 343, 344 and 346
(no script or code sends them); `0x46f7b0`, the hit and the break from the projectile pool (`0x45b0a0`), which never runs.

### 10.10 Type 303, the fireflies

Not a tool either, but the same family of FX (`0x496a60` .. `0x496c00`): type 303 (class `0x467d30`, vtable
`0x4bde30`, 0x290 bytes, on the sphere base `0x466260`) is four fireflies that fly about random points over the object,
each a billboard over a pulsing glow. Ported in `src/flutter.c` (`firefly_*`) and `src/view.c` (`firefly_*`; step 140).
Only Level_08 has them: the scripts make 25, each with 1200 then 483 [obj, 1].

- **The class.** The ctor sets `+0x178` = 1. Slot 1 `0x467e20`: the sphere's radius 100 (`0x466380`), `+0x164 &=
  ~0x1f`, attached (`0x413a50`); `+0x27c` = its first bit-1 marker's second point (`0x4372c0(1, out, 0)`) less `+0xc`,
  normalized, which nothing reads; then the set `0x496a60(this)`. Slot 2 is type 301's `0x468680` (the base reset
  `0x456840`, `+0x178` = 1).
- **The handler** `0x467f50`: 483 [obj, on] with on = 1 sets `+0x178` = 1 and calls the set again; otherwise `+0x178`
  = 0. Other messages go to the base handler `0x456a40`.
- **The tick** `0x467f10` (slot 6, the frame's listed objects): with `+0x178` = 1, the sphere tick `0x466390` and, when
  seen, `0x496c00` with the game's dt `[0x55a110]` of the frame before and the game clock `[0x50d174]+0x20`;
  otherwise `+0x174` = 0.
- **The FX** `+0x17c` (0x100 bytes): four of 0x3c bytes from `+0` (pos, heading (y 0), target, speed `+0x24`, a byte
  `+0x28` nothing reads, wait `+0x2c`, phase `+0x30`, rate `+0x34`, a flag `+0x38` nothing sets, alpha `+0x39`), the
  picture's timer `+0xf0`, the owner `+0xf4`, the picture `+0xf8` and its toggle `+0xfc`.
  - The set `0x496a60(owner)`: the picture's timer 0.1, picture 115; each one at the owner's `+0xc`, a heading (2r − 1,
    0, 2r − 1) normalized, a speed r × 200 + 50, a target, alpha 255 and a phase r. 8 rand() a firefly, 32 a set.
  - The target `0x496b60(i)`: the owner's `+0xc` + (r × 400 − 200, r × 100, r × 400 − 200), a wait r × 0.7 + 0.3 and a
    rate of 3 (1 with the flag, which it clears). 4 rand().
  - The tick `0x496c00`: every 0.03 s the picture swaps between 115 and 114. For each one: a new target when its wait
    is out; it turns toward the target as the bees do (`0x4474e0`, `0x447450`, `0x447560` with dt × 3), steps dt ×
    speed along its heading and closes on the target's height by (target.y − pos.y) × rate × dt. Then two billboards
    at its pos (`0x486d90(s, 0, 0)`, the struct on the stack): the glow, k = fistp((phase + clock) × 200) % 100, g =
    (k < 50 ? 2k : 2 (100 − k)) / 2, grey g, alpha 255, side g + 80, image 116, list 5 (added); then the firefly,
    grey 0x80, alpha 255, side 45, the picture, list 4, uv 3 when it heads to +x else 1. Then its wait down by dt.

**Checked** (step 140). `out/b140/gtr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` traces the original's sets,
handler, FX ticks and billboards as raw words; `out/b140/run.sh TRACE` replays them through `src/flutter.c`
(`out/b140/mk.py`, `out/b140/chk.c`). Level_08, 8 s: the 50 sets (slot 1 and 483 of the 25) and the 718 ticks of
object 2308 (by her start) with their 5,744 billboards bit-exact. The seed after each set and 483 equals the
original's. Under the original's frames (`--vm-frames`, `out/b140/pair.py`) the first 46 ticks equal the original's
(time and the first one's pos); the 47th's target comes from a rand() stream that other callers not yet ported have
moved (message 1510's `0x49d650`, [VM.md](VM.md) §6). The original's shot at 6 s and the port's at 7 s both show them glowing
by the tree right of her start.

### 10.11 Type 300, the dandelions

Not a tool either, but the same family of FX (`0x4975d0` .. `0x497b00`): type 300 (class `0x4684c0`, vtable
`0x4bdf58`, 0x23c bytes, on the sphere base `0x466260`) is a dandelion: a billboard over the object, the head, that
blows its seeds when she passes and stays bald. Ported in `src/flutter.c` (`dandelion_*`), `src/particle.c`
(`part_dandelion`, [PARTICLE.md](PARTICLE.md) §37) and `src/view.c` (`dandelion_*`; step 177). The scripts make 3 on
the Garden (643..645, in volume 72) and 12 on Level_01 (2214, 2228, 2328, 2329, 2331 .. 2335, 2385, 2387, 2397), each
with 1200 [obj, 300]. The Garden's volume 72 blows 643, 644 and 645 one second apart (475) as she enters it, and
sets them again 20 s later (476); Level_01's volumes only blow theirs, and nothing blows 2332.

- **The class.** The ctor sets `+0x178` = 1. Slot 1 `0x4685b0`: the sphere's radius 100 (`0x466380`), `+0x164 &=
  ~0x1f`, attached (`0x413a50`); the way `+0x228` = its first bit-1 marker's second point (`0x4372c0(1, out, 0)`)
  less `+0xc`, normalized (the squares summed (x² + y²) + z²); then the set `0x497930(+0xc, +0x228)`. Slot 2 is type
  301's `0x468680` (the base reset `0x456840`, `+0x178` = 1); slot 33 `0x466410` the sphere base's.
- **The handler** `0x4686e0`: 475 [obj] the blow `0x497b00`; 476 [obj] `+0x178` = 1 and the set again; 477 [obj]
  `+0x178` = 0 (no script sends it). Other messages go to the base handler `0x456a40`.
- **The tick** `0x4686a0` (slot 6, the frame's listed objects): with `+0x178` = 1, the sphere tick `0x466390` and,
  when seen, `0x4979c0` with the game's dt `[0x55a110]` of the frame before; otherwise `+0x174` = 0.
- **The head** `+0x17c` (0xa8 bytes): a billboard as `0x486d90` takes it (life, age, pos, rgba `+0x1c`, turn `+0x20`,
  side `+0x24`, image `+0x30`, uv `+0x34`, list `+0x38`), the way `+0x94`, a timer `+0xa0` and a flag `+0xa4`.
  - The set `0x497930(pos, way)`: the flag 0, its point pos + 50 up (`0x4bbdac`), the way kept, life 1, age 0, list 4,
    uv 1, side 100, turn 0, image 61 (`+ 0x4a58`), grey 0x80, alpha 0xff. The timer is left as it was.
  - The blow `0x497b00`: the seeds `0x4975d0(+0xc, +0x94)` ([PARTICLE.md](PARTICLE.md) §37: 20, 120 rand()), the
    flag 1, the timer 0.
  - The tick `0x4979c0`: with the flag, by the timer t: up to 1 s (`0x4bb250`) image 61 at alpha fistp((1 − t) ×
    255) drawn at once (`0x486d90(this, 0, 0)`), then image 63 (`+ 0x4cc8`) at alpha fistp(t × 255); from 10 to 11 s
    (`0x4bb238`, `0x4bf0b0`) alpha fistp((1 − (t − 10)) × 255); past 11 s the flag 0. Then the timer += dt. With or
    without the flag, the billboard (`0x486d90(this, 0, 0)`): the head, the bald head crossing over it, or nothing
    once faded (alpha 0).

**Checked** (step 177). `out/b177/py/ptr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` traces the original's
handler, sets, blows, each seed made, the ticks and the seeds' updates as raw words; `out/b177/chk.exe` (`mk.py`,
`cmp.py`, `chk.c`: `src/particle.c` and `src/flutter.c` on the traced inputs) replays them. The Garden, her put into
volume 72 at 5 s, 20 s: the 2,747 ticks of the three heads bit-exact (timer, flag, alpha, image), and their seeds
([PARTICLE.md](PARTICLE.md) §37). On the original's frames (`--vm-frames`, `out/b177/pair.py TRACE LOG`): 2,410 of
the 2,423 (object, VM time) groups tick in the same frames with the same dt (the frame before's); the 13 others are
from 5.38 to 5.46 s, where the camera differs after the set-pos (in the original she stalls 10 VM times after it
and walks on before she falls, so she enters volume 72 at 5.38 s, the port at 5.27). The shots at 6.5 s show the same
picture: 643's head bald with its seeds drifting off to the right, 644's just blown, 645's still whole; the step-176
build drew none of them.

## 11. Open

- The outfits (`+0xba4`) beyond the plant's mask and the wand's key set; outfit 4's ray (§7.3); tool 3's glows
  (§9.5). Tool 3's HUD timed by the frames' dt, as the original's (§9.6).
- The hurt's kind 3: no sender found. Kind 1 is type 70's ([TOWN.md](TOWN.md) §2), kind 4 type 102's
  ([WHIRLWIND.md](WHIRLWIND.md) §4); `0x45b2c0` never runs and the NPCs' `0x463ef0` is no sender ([GASJET.md](GASJET.md) §10).
- Type 325's return checked against the original (§6.4).
- The rest of the dynamic list (§7.4).
- Where her matrix's quaternion comes from (§4), and whether a slope tilts it.
