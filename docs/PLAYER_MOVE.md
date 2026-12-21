# The player's movement: Ways, steering and the floor

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). How Strawberry.exe moves the player (type 1, ctor
`0x4505a0`) when the level's scripts steer her: the "Way" paths she walks along, the steering that turns a script's
walk into a step, and the floor query that puts her feet down. Ported in `src/way.c`, `src/player.c` and
`src/view.c` (`--view`), checked live against the original with `tools/movecmp.py` (§6). Written for ROADMAP Phase 5
(2026-12-04). The bumper flight (message 410) is ported since the same day (§7), and so are the jumper `+0x5f8` (the
scripts' jumps, message 338, and her falls) and the vertical half of the sweep with the ground test (§8). So are the
soft presses that sink under her, such as Level_03's mushrooms ([SOFT_PRESS.md](SOFT_PRESS.md)), the sweep's
walls (§9) and the slide down slopes that are too steep (§10). Her input since 2026-12-06 (§12): the walk and the half
turn from the arrows, the jump button, and the clip choice's walk and run. What is left is in §11.

The x87 runs at 24-bit precision: Direct3D sets it so when the device is created without `D3DCREATE_FPU_PRESERVE`,
and movecmp reads the control word 0x007f in her update (its FPU line, 2026-12-11). So every operation rounds to a
float. The port keeps in `double` what stays on the FPU stack and rounds to `float` where the original stores: an
approximation, off by a rounding at most per operation (ROADMAP §7). The newer code (the platform motion, the
instances' rotation) is in floats.

## 1. Her fields

| Field | Meaning |
|---|---|
| `+0xc` | her drawn position, a copy of `+0x240` |
| `+0x184` | 43: the height above her feet that the drop and the ground test probe from (column 0 of the physics table `0x4d11d4`, §8.2) |
| `+0x190` | 170, her height (× her scale `+0x60`, 1): the sweep's centre is half of it, 85, above her feet (`0x478f20`) |
| `+0x240` | her feet, the physics position |
| `+0x250` | this frame's step |
| `+0x25c` | her state (0 = on the ground, walking or standing; 3 = the bumper flight); `0x453c50` sets it and keeps the last in `+0x260` |
| `+0x264`, `+0x268` | the floor's height under her, and her feet above it (§8.3) |
| `+0x26c` | on the ground: the ground test `0x4b7210` found a floor (§8.3) |
| `+0x314` | what she stands on: 0 the world, 2 an object (`+0x318`); its normal is the ray's direction next frame |
| `+0x32c` | the contact point: her feet on the ground (`0x479578`) |
| `+0x350`, `+0x35c` | her facing negated, laid on the contact's plane, in the press node's frame and in the world (`0x4b6b30`, [TOOLS.md](TOOLS.md) §4) |
| `+0x2a8` | the smoothing's frame (3 × 3), `+0x2cc` set once it was taken ([TOOLS.md](TOOLS.md) §4) |
| `+0x3d4` | the last object with a behaviour she pressed ([SOFT_PRESS.md](SOFT_PRESS.md) §5) |
| `+0x29c` | she follows the Ways: 1 from the ctor (`0x45094f`), message 316 [player, 0/1] |
| `+0x29d` | message 325 |
| `+0x29f` | she faces backwards along the Way |
| `+0x2a0`, `+0x2a4` | the walk of message 331 [player, speed]: speed, and "walking" (both cleared after each update) |
| `+0x3ec` | the frame's dt |
| `+0x414` | the direction her start's Way snap returned |
| `+0x5f8` | the jumper J (§8.2): J`+0xc` this frame's rise, J`+0x14` its state |
| `+0x64c` | the steering object S (`0x47b9a0`); its `+4` points back at her |
| S`+0x10`, S`+0x1c` (`+0x65c`, `+0x668`) | her facing, flat and normalized |
| S`+0x28` (`+0x674`) | the walk direction: the Way's tangent at her, negated when `+0x29f` |
| S`+0x130` (`+0x77c`) | the Way query found a Way this frame |
| S`+0x140`, S`+0x144` (`+0x78c`, `+0x790`) | the facing turn of `0x47ba50`: the time left and its length (§7.3) |
| `+0xc14` | the bumper flight runs (§7) |
| `+0xc18`, `+0xc24`, `+0xc30` | the flight's start (her drawn position), middle and target (y on the floor) |
| `+0xc3c` | the target's marker direction, flat and normalized |
| `+0xc48`, `+0xc4c` | the seconds into the leg, and the whole flight's length |
| `+0xc54` | the first leg (start → middle) is running |

## 2. The Ways (`WAY_2D`, type 5)

A Way is an instance of class type 5 (ctor `0x46e9f0`) whose `.ins` trajectory (FORMAT_INS.md §4) is the path. The
ctor adds it to a table of 32 at `0x559ad0` (count `0x559b50`). A 33rd logs "Trop d'instance WAY_2D" and is not
added. The entry is {points, count (u16), priority `+0x16c` = 0}. Message 315 [way, prio] (`0x46f000`) sets the
priority. The dtor `0x46eb70` empties the table. Ways are made by the init script's message 1200, so her start
(slot 2, which comes during the init) sees only the Ways made before her (§4).

### 2.1 The query `0x46ec10` (pos, dir, fwd, point, tangent)

1. **The Way.** Each Way's nearest segment to pos in 3D is found with `0x4402d0` (§2.2), searching segments 3 to
   n − 4. The distance d = √(ez² + ey² + ex²) is summed in that order. A Way replaces the best so far (`1e11` at
   first, `maxprio` = −10⁷) when
   - d ≤ best and either its priority > `maxprio` or the two differ by more than 300, or
   - d > best, its priority > `maxprio` and the two differ by less than 300.

   It must also have a segment k with 2 < k < n − 4. So a higher priority wins within 300 units, and the nearer Way
   wins beyond that.
2. **The samples.** The three Catmull-Rom spans around k (control points k − 2 … k + 3) are sampled 16 times each
   (`0x4aa0d0` + `0x4aa1d0`). That gives 46 points, the spans sharing their ends. The coefficients
   0.5·(c3 t³ + c2 t² + c1 t + c0) are stored as floats, and t is summed on the FPU stack.
3. **The point.** The nearest of the 46 in xz (`0x440550`, §2.2) is the point. pos[1] is set to the point's y, so
   the query moves the caller's position onto the Way's height.
4. **The directions.** With k2 the nearest sample segment, a = k2 + 2 and b = k2 + 1 ahead (fwd), or k2 − 2 and
   k2 − 1 behind:
   - dir = s[a] − pos
   - tangent = s[a] − s[b]

   Both are flattened (y = 0) and normalized. The original reads past the 46 samples at the ends; the port clamps
   the index to 0…45.

### 2.2 The nearest point on a polyline

- `0x4402d0` (3D). Each segment's direction is normalized with its length kept as a float. The candidate point is
  - the segment's first point before its start,
  - its last point past its end,
  - else the projection.

  An end point counts only when the neighbouring segment ended (or began) beyond it, so the corner of a convex bend
  is seen once. The nearest candidate (squared distance ≤ best, `1e16` at first) wins.
- `0x440550` (xz). The same without the end-point rule. A projection takes the segment's first point's height.

## 3. The steering and the walk

Her frame update `0x451e10` calls the steering `0x47b9a0` → `0x47a260`. When `+0x29c` is set, it asks the Way at
her drawn position (`+0xc`), ahead unless `+0x29f`, for a tangent:

- S`+0x28` = the tangent, negated when `+0x29f` (`0x47a4fb`, `0x47a50f`).
- S`+0x130` = 1 (`0x47a7d3`).
- When she walks (`+0x2a4`), her facing S`+0x1c` becomes the tangent, turned by the signs of speed and reverse
  (`0x47a73a`): negated when speed > 0 and `+0x29f`, or speed < 0 and not. So she faces the way she goes, and with
  speed 0 she faces along the raw tangent.

State 0 (`0x453370`) then adds dt · speed · S`+0x28` to the step `+0x250`. A negative speed (MG_02's −400) walks her
back along the Way without turning her round.

`0x479b70` (S, dir) sets her facing:

- dir flattened (y = 0) and normalized;
- (0, 0, 1) when dir is NULL;
- (1, 0, 0) when the result is shorter than 0.01 (`0x4bb28c`).

S`+0x10` and S`+0x1c` get the result.

**The sweep** `0x4b7490` (from her physics `0x478f50`) moves her by the step, and the ground test `0x4b7210` puts her
on the floor (§8.3). On a slope the two give: uphill, the ray along the floor's normal brings her back onto the plane,
which is the step less its part along the normal, v − n(n·v), as the live data shows on Level_02; downhill, the sweep
lets her down vertically by up to 32 and the step's xz stays whole. On MG_02 at 3.8 s the slope is 45° (n.y = 0.706,
under `+0x204` = 0.71), and she slides down it (§10).

## 4. Her start and the teleport

- **The start** (slot 2: `0x451680` → `0x4513c0`). It calls `0x451690` (pos, `+0x414`): two forward Way queries,
  the second from the first's point, and pos = the second's point. Then it sets the facing from `+0x414`
  (`0x479b70`, `0x451457`) and `+0x29f` = 0 (`0x4514fe`). It also resets her animation controller (`+0x7dc`'s slot 6
  `0x4359d0` at `0x45146f`: no pending request, no pause, none playing) and sets the camera vector `+0x2d0` = `+0x240`
  (`0x4514f8`).
- **Before it**, the ctor's `0x4506d0` sets `+0x240` and the camera vector `+0x2d0` to the instance's `+0xc`, the
  `.ins` position (`0x450725`, `0x450854`). That is what an init script's message 526 reads (MG_05: CAMERA.md §3.4).
- **After the init script.** `0x44b6a0` → `0x44b760`/`0x450cb0` runs the start again, then the reset `0x450c40`
  (whose slot 2 `0x451680` is the start once more): pos = the `.ins` position (`+0x3fc`), `0x451690` again, now with
  every Way, then `0x479910`. So the requests posted before (the creation's 0, MG_05's ride start 0x44) are dropped,
  and her first request is the first frame's (2026-12-09; the viewer's `player_begin`).

  In detail (traced 2026-12-10, step 107):
  - The creation's start snaps her against the Ways made so far: the Garden's exist, Level_02's do not. The facing it
    leaves is what `0x450cb0` hands the camera.
  - `0x450cb0` starts her from `+0x408`, then re-inits the follow camera (`0x40e930`) along her `+0x40`, the negated
    facing from before this start, unless the saved state `+0x420` is set. Then it drops her (`0x479910`).
  - The reset `0x450c40` starts her from the dropped feet: feet = `+0x3fc`, the snap, then the drop. On the way
    `0x451578` resets her contact record (`0x4b6aa0`: type 0, normal `+0x30` = (0, 1, 0)).
  - The facing setter `0x479b70` normalizes in float (`0x479bba`), and so does `player_face`.
- **The drop** `0x479910`. Her y goes up by `+0x184` (43; the port used 85 until the jump was ported, which gave the
  same floors on the levels compared). The floor query (§5) runs from there and y goes down by its dist. With no floor
  at all, dist is 0 and she stays 43 higher. `+0x26c` = 1, `+0x264` = her feet, and the jumper is reset (`0x44cb40`:
  on the ground, ready).
- **The teleport**, message 311 [player, inst, mode 0–2] (`0x45464c`). It reads the target object's position
  (`+0xc`) and asks `0x4372c0` (mask 1, index 0) for the target's first marker node whose N`+8` holds the mask.

  `0x4372c0` walks the model's marker list (S`+0x4c`/S`+0x50`, FORMAT_INS.md §2) and transforms the node's points
  (from N`+0x48`, N`+0x44` of them, relative to the node's pivot) by the node's world matrix. With such a marker,
  dir = second point − first, and her facing = `0x479b70`(dir) (`0x4546f9`). On a vehicle (`+0x314` = 2) the
  negated direction also goes to `+0x350`. She leaves every volume (`0x449730`), then `0x450b40`:
  - `+0x240` = the target;
  - `+0x29f` = 0;
  - a forward Way query (which sets y);
  - `+0x29f` = 1 when its dir · S`+0x10` < 0, so she walks the Way backwards when it runs against her new facing;
  - the drop `0x479910` unless mode 2 (which calls `0x453650` instead).

  Then `0x47f950` puts the ride's point `+0xa80` at the target, ride or not (MINIGAME.md §1), and the box she carries
  (`+0xc10`, TOOLS.md §8.1) is reset through its slot 2 (`0x45f930`).

  On MG_02 the target's marker turns her to (−0.927, 0, −0.375). The Way there runs the other way, so she walks it in
  reverse at speed −400.

The viewer runs the reset once, after the init script (`player_begin`), before the first tick's messages. On MG_02
the script's 311 at the first tick would otherwise be overwritten.

## 5. The floor query `0x4169e0`

It returns the distance down from a point to the nearest floor below it, and the floor's plane (`0x4ec1e0`).

1. **The world** `0x416ad0` (`gel_floor_world` in `src/level/gel.c`). It walks the `.gel` cells down from the
   point and tests their polygons, each once per query (a per-polygon stamp).
   - dist starts at 0, so an instance (step 2) can be found only when a world floor is below it.
   - A later hit within 0.1 replaces the earlier one.
   - A polygon with no vertices counts as a hit.
   - The walk stops at the first cell with a hit.
   - In floats (step 105): t = p.y − the cell's ymin, dist = ((n.z p.z + n.y p.y) + n.x p.x) + d, the test
     n.y t + 0.1 < dist, the edges' bx az − ax bz, and t = dist / n.y, each rounded as the x87 at 24 bits does.
2. **The instances.** For each walked cell's `.col` refs (FORMAT_COL_VIS_LIT.md §1), the instance's vt`[0x2c]` =
   `0x438bd0` runs (§5.1).
3. **The dynamic list** `0x4eb1d4`, built each frame by `0x402780` (from `0x403000`) from the sectors seen from the
   camera (`0x4143c0`): every attached object, once a frame (`+0x20`), with `+8` bit 0x20, kind 1 (`+8 & 0x1f`) and
   press or volume nodes (S`+0x54`, S`+0x44`), at most 1,023. Each is tested with the ref `+4 | 0xffff0000` (every
   phase). Bit 0x20 marks the objects that move: those posed along their trajectory (`0x43fe40`) and those the classes
   carry (333, 334, 426, …). The port builds the list (`dyn_list`, 2026-12-06) but sets the bit only for the dream
   plant (TOOLS.md §7.4).

The height is p.y − dist.

### 5.1 An instance's floor `0x438bd0`

It is skipped when the instance is detached or already stamped in this query, has flag 0x40, or has no press nodes.
It is also skipped when its phase mask (`inst+0xfc & ref & 0xffff0000`) is 0. Live values (N`+0x20` = 1,
`inst+0x150` = `0xffffffff`, `inst+0x110` = 1) let the remaining mask test pass, so the port leaves it out.

Each press node (S`+0x58`), unless its head N`+4` has bit 8:

1. **The cull**, only when the instance's scale is uniform. The radius is N`+0x5c` (the largest |point − pivot|)
   × scale. It skips the node when the point is farther than the radius in xz, or the node is more than the radius
   above it.
2. **The local probe.** The point p and q = p − (0, 1, 0) go through the inverse of the node's world matrix.
3. **Each polygon** of the node that faces the point (plane distance ≥ 0):
   - **edge test:** dot(dir, a × b) > 0 for each edge, a and b being the edge's ends minus lp;
   - **ray:** |den| > 1e-5, accepted when t < dist.

   A hit's plane is its normal through the matrix, normalized.

## 6. Check: `tools/movecmp.py`

`python tools/movecmp.py LEVEL [--seconds N] [--view-only] [--every T]` runs the original under `tools/vmtrace.py`
with a breakpoint on `0x451e10`. Each frame it logs the VM time, `+0x240`, the walk, the state, `+0x26c`, `+0x314`,
S`+0x130`, S`+0x28` and dt, plus the facing fields. Then `--view LEVEL --time S --anim-log FILE` logs a POS line per
tick from the port.

The two do not step alike. The original updates her once a rendered frame, and a frame that catches up several VM
ticks moves her by that one frame's dt. The viewer updates once a tick. So both walk the same path with a lag. The
tool measures each original position against the viewer's polyline: the distance off it in xz, the height there, and
the lag in ticks.

| Level | Result |
|---|---|
| Level_02 | 417 of 418 ticks of 4.5 s on the path, within 0.53 off it. The start matches exactly (732.7747, 264.8806); the lag was a steady −9 ticks (the original's first frame, VM.md §5); since the viewer ports that frame (2026-12-09) it is +0.5 to +1.4 ticks, and on Level_07 −0.7 to −1 (−10 before), within 4 of the original at 1 s (58 before). The bumper flight (§7) follows the original's curve within 0.3 and lands on the same point (1553.71, −1064.49, 190.73); her facing agrees within 0.3° through it; then the walk along the next Way |
| Level_04 | 547 of 549 ticks of 6 s: the bumper at 2.6 s flies her on the original's path (0.00 off it) and lands her on its point (−35586.67, 0.22, −359.03). The one tick off is the flight's first, logged before the update |
| MG_02 | 1,946 of 1,949 ticks of 20 s within 1 unit since the slide (§10; 1,534 before it against the same run, 1,505 before the sweep of §8.3), with the teleport's facing and reverse (§4). The 3 off are the teleport's first frames. Before the slide, the 45° slope at 3.8 s left her about 12 off the path until 8 s, and from 13 s a volume she reached at another time started a scripted run (331 at 600) late |
| Level_03 | 4 s: the path within 0.73 through three jumps, a bumper and the walk after it; the jumps start and land at the original's heights, on the soft presses (§8.4) |

`--frames` (2026-12-11, [VM.md](VM.md) §5) makes the viewer run the original's frames, each with its own dt, so the
two step alike. Same-label positions then match: Level_01, 02, 04, 06, 07 and 08 are within 0.02 of the original's
path. Level_07 has 925 of 925 ticks on it (123 without the flag), MG_02 1,968 of 1,968, and the Garden 770 of 1,971
(the waypoint turn at 1.52 s). On Level_03, since 2026-12-11, her path is within 0.08 of the original's at every tick (580 of 580; 415 before, and
575 to 576 of 576 on two fresh runs). Her three jumps start and land at the original's heights, and the bumper at
2.22 s flies her on its curve. Five fixes did it: the soft presses' first tick, the scripted jump's first step, the
platform motion, her physics in the flight, and the presses' cull ([SOFT_PRESS.md](SOFT_PRESS.md) §6). Level_02
and Level_04 come to 100 % as well (largest height gap 1.50 → 0.55 and 0.09).

The animation requests (tools/animcmp.py, FORMAT_ANI.md §9) gain from her movement: Level_02 13 of 15 with the
bumper (10 with the walk alone, 9 before), Level_04 7 of 7,
MG_02 13 of 17 (12 of 18 before the slide, 11 before the jump and the sweep, 10 before the Ways), Level_03 19 of 32 against a later run of the
original (22 of 35 against the earlier one; 13 before the jump, 1 before the Ways).

## 7. The bumper (message 410, state 3)

The scripts send 410 [player, target, middle, cs] when she enters a bumper's volume. Level_02 and Level_04 do it in
their first seconds.

### 7.1 The start `0x47d8e0`

The handler (`0x45481b`) asks the target object for its first marker node (`0x4372c0`, mask 1, as the teleport does,
§4). Without one it logs "pas de vecteur dans l'objet destination de DIRECTION BUMPER" and nothing happens. The
marker's direction, second point minus first, flattened and normalized, is the direction she will walk on.
`0x47d8e0`(target `+0xc`, middle `+0xc`, that direction, args[3] · 0.01) then:

- sets state 3 (`0x453c50`) and `+0xc14` = 1;
- keeps her drawn position as the start (`+0xc18`), the middle (`+0xc24`) and the target (`+0xc30`), whose y becomes
  the floor's height under it (`0x4169e0` from the target itself, so a target with no floor below keeps its y);
- `+0xc54` = 1, `+0xc48` = 0, `+0xc4c` = the length, `+0xc3c` = the direction;
- turns her to the target, flat and normalized when longer than 0, in 0.2 s (`0x47ba50`, §7.3);
- `+0x29c` = 0: no Way while she flies;
- also: the camera (`0x40bfe0`, `0x40eb10`, `+0xc50`), a blend time of 0.3 (`0x442390`, ported), and last a sound
  (`0x47da7d`: `0x456200(id, 0)`, 2D) with id = 0x48 + `rand() % 6` while the VM's `+0x10` is set (message 1150, the
  intro: HUD.md §1), else 8. The sound and its `rand()` are ported since step 187 (Level_02's bumper at 1.47 s draws
  it in the intro); the camera's part is not.

Neither the start nor the landing (§7.2) writes her ground flag `+0x26c`: only the ground test does (`0x4795a2`,
`0x4795b2`), and `0x451472` and `0x479953`. So in the flight's first frame the flag is still the walk's, and the
floor's normal (§10.2) keeps the plane under her for that frame. The port cleared the flag at the start and set it at
the landing until step 105.

### 7.2 The flight `0x47d500`

Her update calls it in state 3 in place of state 0 (`0x452358`), and the physics `0x478f50` still runs after it. The
step `+0x250` is 0 from the flight's first frame (movecmp), so the physics sweeps her in place. It runs the ground
test, which finds her in the air once the curve lifts her, clears her contact and lifts her weight off the soft press
she left. It also sets her pace `+0x298` to 0, the distance it moved her. The positions logged live lie on the curve.
The port runs it too (2026-12-11). Without it, Level_03's 1165 kept her weight after the bumper at 2.22 s and sank
up to 20 units deeper than the original's. Each frame:

1. Request 47 (clip 1028, priority 2000) is posted.
2. tn = `+0xc48` + dt, u = 2 tn / `+0xc4c` (a float): each leg takes half the length.
3. u < 1: her feet `+0x240` = the point at u (`0x4aa2a0`) of the Catmull-Rom span between P1 and P2 of
   - the first leg: start, start, middle, target;
   - the second: start, middle, target, target.

   `0x4aa2a0` is `0x4aa1d0`'s formula (§2.1) with t² and t³ stored as floats.
4. u ≥ 1 at the end of the first leg: her feet at the middle, `+0xc54` = 0, `+0xc48` = 0 (the rest of the frame's
   time is lost), sound 0x71.
5. u ≥ 1 at the end of the second: the landing. `+0xc14` = 0; `+0xc` = `+0x240` = the target; state 0; `+0x29c` = 1;
   S`+0x1c` = S`+0x10`; the camera again; the controller is reset (slot 6, `0x4359d0`: no pending request, no pause,
   none playing) and request 27 (clip 1013, priority 1900, speed 1.4) is posted. The steering is not called that
   frame.
6. Otherwise the steering `0x47b9a0`(S, 0, 0, 0, 0) runs, which turns her (§7.3).

**The turn onto the Way.** In the second leg, the frame where half the length minus tn comes to 0.15 or less (it was
more the frame before), i.e. 0.15 s before the landing:

- `+0x29f` flips;
- the Way query at her drawn position runs, ahead unless `+0x29f`;
- when its tangent · `+0xc3c` < 0, the tangent is negated and `+0x29f` flips back;
- she turns to the tangent in 1 − u (`0x47ba50`).

So she lands facing the way the target's marker points, and walks the Way that way.

### 7.3 The turn `0x47ba50` / `0x47acf0`

`0x47ba50`(S, dir, len) builds a frame from dir and up = (0, 1, 0) (`0x4475f0`, `0x4103d0`) and keeps its quaternion
(S`+0x148`), that of her facing S`+0x10` (S`+0x158`), the time S`+0x140` and the length S`+0x144`. Each frame the
steering calls `0x47acf0`:

- S`+0x140` -= dt, not below 0; s = S`+0x140` / S`+0x144`;
- the two quaternions are slerped on the shorter arc, with weights sin((1 − s)θ) / sin θ for the target and
  sin(sθ) / sin θ for the start;
- S`+0x10` = the result applied to the forward axis.

Since step 112 the port does it as the original, in floats (`player_turn`, `player_turn_tick`; before, it turned
the yaw angle in doubles, about 1e-7 off from the second frame):

- The frame of v (dir with its y set to 0, or the facing): rows up × v, up, v (the cross product `0x4103d0` with
  up = (0, 1, 0): (vz, 0, −vx)), v's y taken as 0 in the third row. To a quaternion by the inline code of the
  smoothing ([TOOLS.md](TOOLS.md) §4): the trace (M8 + M4) + M0; above 0 s = √(trace + 1), w = s · 0.5, s = 0.5 / s,
  x = −M5 s, y = (M2 − M6) s, z = (M3 − M1) s; else from the largest diagonal entry.
- The tick: left −= dt (0 below 0), f = left / length; d = ((tw fw + fz tz) + fy ty) + tx fx (t the target, f the
  start); below 0 the start is negated and d with it. With 1 − d > 0, θ = `_CIacos`(d) stored as a float, sin θ from
  the unrounded θ, then the weights sin((1 − f) θ) / sin θ for the target and sin(f θ) / sin θ for the start (the
  products in floats); else 1 − f and f. The result r: with (X, Y, Z) = −(rx, ry, rz), n = ((w² + Z²) + Y²) + X²,
  s = 2 / n (1 for n = 0); the facing = (s Z · X + w · s Y, 0, 1 − (X · s X + s Y · Y)), the third row of the
  conjugate's matrix, and the move ramp S`+0x58` is reset (`0x482fa0`).
- `_CIacos` (`0x49f0f0`) keeps the game's precision bits (`0x4a57a5`: (cw & 0x300) | 0x7f), so (1 + x)(1 − x) and
  its root round to floats; only `fpatan` is wide (`x87_acos`, also the smoothing's).
- The bumper's direction (`0x47d97e`): the target less her `+0xc`, flat, times 1 / √(z² + x²), in floats.

`0x479b70` (§3) ends a turn (`0x479c94`). Only the bumper starts one (its two callers are `0x47d8e0` and `0x47d500`).

Live on Level_02, the facing stops at the landing although the last turn's 1 − u (about 0.3 s) is not over. The
landing sets S`+0x1c` = S`+0x10`, and in state 0 the facing follows S`+0x1c`, so the port ends the turn there.

## 8. The jump and the fall (`+0x5f8`, message 338)

Level_03's paths cross springy mushrooms: entering one's volume, the scripts send 338 [player, 1] and she jumps to the
next while she walks on. Ported 2026-12-04 in `src/player.c` (the jumper, the choice of request) and `src/view.c` (the
sweep, the ground test).

### 8.1 Message 338 (`0x4542c0`, START_JUMPER)

It resets her controller (slot 6) and clears `+0x2fc`. Kind 0: the hold `+0x278` = 0 (forced, `0x4541d0`), the big jump
(set 1), sound 7. Kind 1: the jump (set 0). Any other kind logs "START_JUMPER : Type de saut inconnu !!!". Both go
through `0x44d150`: J`+0x2c` = 0, J`+0x4e` = 0, then `0x44d0d0` (the set; state 0; the rise from its start; **one step
of the last frame's dt at once**, her `+0x3ec` as her update in the frame that this tick ends left it (the
viewer's frame dt in the drain; it had 0.01 s); J`+0x4c` = 0; a voice 0x48 + `rand() % 6`, and 0x64 when `+0xd28` > 0) and J`+0x34`
= 1: a scripted jump cannot be cut short. Live on Level_03 the first update after it shows t = −0.29912 =
−0.30937 + one dt.

The scripts' jump pads send kind 0 from their volumes: 201 sends on the Garden and Levels 01..08. Kind 1 has 8:
Level_03's three mushroom volumes, one of Level_01's and four of MG_02's. So a pad plays her voice (`0x44d0d0`, events
0x48..0x4d: level-independent common samples 0x44..0x49) and then sound 7 (common sample 0x0a, `0x454325`); a
mushroom plays the voice alone. Every jump start draws that `rand()`, her own jumps and flaps too. Since step 149 the
port queues them (`Player.snd`, played by `her_sounds` in `src/view.c`).

### 8.2 The jumper J = `+0x5f8` (`0x44cb40` … `0x44d170`)

J`+0` = the player, J`+4` = her physics table `+0x184`: 32 floats copied by `0x47be80` from column 0 of `0x4d11d4` (her
start, `0x4513c0`), then fixed values from `0x47bdf0` (`+0x208` = 1000, `+0x210` = 100, …). Live on Level_03: 43 50 30
170 170 400 800 550 300 … (the 47 floats from `+0x184` are logged as PAR by `tools/movecmp.py`).

| Field | Meaning |
|---|---|
| J`+8` | the vector the jump adds to her step; only its y, J`+0xc`, is written: this frame's rise |
| J`+0x14` | state: 0 started, 1 rising, 2 on the ground, 3 falling, 4 a long fall, 5 landed |
| J`+0x18` | the set (`0x44cb90`): J`+0x3c` = `+0x1e8` (400); set 0: J`+0x38` = `+0x1f4` (330), J`+0x40` = `+0x1ec` (260); set 1: `+0x1f8` (800), `+0x1f0` (900). J`+0x44` = `+0x200` (2000; 0 with `+0xbfc` = 2) |
| J`+0x1c` | span: 0.75 × J`+0x38` rising (`0x44cbf0`), 1.25 × falling (`0x44cc20`) |
| J`+0x20`, J`+0x24` | the time on the parabola and the height there |
| J`+0x28` | the speed down, −rise / dt |
| J`+0x2c`, J`+0x30` | summed by her update after the physics (`0x45245a`): the drop in y, and the net rise |
| J`+0x34` | a scripted jump |
| J`+0x48`, J`+0x4f` | the coyote time: walked off a ledge while J`+0x4c`, a jump may start for 0.15 s |
| J`+0x4c` | ready: the button may start a jump (set again on the ground within 100 of the floor, `+0x268` ≤ `+0x210`) |
| J`+0x4d` | the fall began at a ledge (`0x44cc20`(1)), not at the top |
| J`+0x4e` | the fall passed `+0x208` (1000) |
| J`+0x50` | past the end of the parabola |

**The step** `0x44cf00`(dt). t += dt; h = span / J`+0x3c` / 2; x = t / h (kept as a float); y = J`+0x40` (1 − x²). The
rise starts at t = −h (`0x44cbf0`), so y goes from 0 to the top J`+0x40` at t = 0. When t ≥ 0 in state 1 she turns to
falling: state 3, `0x44cc20`(0) (span 1.25 × J`+0x38`, t = 0, y = the top; the rest of the step is lost). For x < 1 the
rise is y − J`+0x24`; past it (x ≥ 1, below the height she started from) the speed down blends from J`+0x28` to J`+0x44`
over the next half of x: −dt (J`+0x28` + (J`+0x44` − J`+0x28`) · 2 min(x − 1, 0.5)). Then J`+0x28` = −rise / dt and
J`+0x24` = y. Set 0 rises 260 in 0.309 s and falls back in 0.516 s.

**The frame** `0x44cc50`(pressed, allowed), from state 0 (`0x45354c`, unless `+0x280` > 0, which counts down instead).
Without input both are 0 in the port. In state 2 it clears J`+8`, J`+0x2c`, J`+0x4e`, J`+0x30` first.

| State | |
|---|---|
| 2 | pressed, on the ground and ready: a jump (`0x44d0d0`(0)). Not on the ground: she walked off a ledge: set 0, the coyote time when ready, state 3, `0x44cc20`(1), a step, J`+0x4c` = 0 |
| 0 → 1 | not pressed, not scripted and t < −0.1: the rise is cut at t = −0.1. A step; on the ground with t > −0.1 (and `+0xbfc` ≠ 2): state 5 |
| 3 | J`+0x34` = 0. In tool 4's flight (`+0xbfc` = 2): J`+0x2c` = J`+0x4e` = 0, and pressed with t > 0.5 a flap (`0x44d0d0`(0)). Past 1000 of fall: state 4. Pressed in the coyote time: a late jump (`0x44ce4c`). Then as 4 |
| 4 | a step; on the ground (and `+0xbfc` ≠ 2): state 5, J`+8` = 0, J`+0x2c` = J`+0x4e` = J`+0x30` = 0 |
| 5 | state 2, set 0 |

On the ground is `+0x26c`, from the last physics. State 0 (`0x453370`) then makes her step: J`+8` + the steering
velocity (`0x454f00`, none without input) + dt · speed · S`+0x28` along the Way, and y + dt · `+0x284` (0). While
`+0x280` > 0 (tool 4's take-off and landing clips) the jumper does not run and adds nothing. With `+0xbfc` = 2 the
step `0x44cf00` uses 0 for the speed down past the parabola: she hovers ([TOOLS.md](TOOLS.md) §10.3).

### 8.3 The sweep and the ground test

Her physics `0x478f50` asks the sweep `0x4b7490`(feet `+0x240`, start `+0x308`, target = feet + platform motion
(`0x4b6ac0`: her contact object's motion since the last ground test, [SOFT_PRESS.md](SOFT_PRESS.md) §5) + step, radius `+0x188` (50), height 170, 32, 20, —, frame `+0x2a8`). Its centre S is half the
height (85) above her feet.

1. **The mode.** The target more than 0.1 above the start: rising (3); more than 0.1 below: falling (2); else 0. The
   floor under S at the start: her feet less 1 below it makes mode 0 level (1), and the step-up 34 (32 + 2, used by the
   walls; 2 otherwise).
2. **The substeps.** S goes to the target in ⌊len / 20⌋ + 1 equal steps. After each, the walls (`0x414e10`, §9),
   then the floor under S (`0x4169e0`; type 1, no floor, counts as S's own height): falling, her feet are not
   let below it; level, she follows it down when it is less than 32 below her feet. Then the head check (two rays
   `0x416410` up to 11 above her head when the frame's `+0x10` > 0.99; ported in step 189): inside a collision box the
   ground ray lifts her every frame, and this check puts her back under what is over her head.
3. Her feet = S − 85.

The ground test `0x4b7210`(−1, feet + 43 n, 43, her object, n) follows, n being her contact's normal (`0x4b6d40`): the
floor's she stood on, or (0, 1, 0), which `0x4b6aa0` puts there whenever she is not on the ground. It is the contact
record's `+0x30` (`0x4b6ef0` stores it at `0x4b6f23`), so her first ground ray after her start runs along (0, 1, 0)
whatever the floor's slope (the Garden's feet were 64 ulps off before the viewer kept it). On an object it is
not the stored plane: `0x4b6ef0` keeps the contact point and the point + normal in the press node's frame, and
`0x4b6d40` carries both through the node's pose now (`0x438490`) and takes their difference, so the normal turns with
a soft press. It casts a ray
`0x416410` from 43 along n to 2.2 past her feet (to feet + 43 n − 45.2 n). A world or object polygon there puts her
feet on the hit, and the contact `+0x314` keeps its plane (`0x4b6ef0`; for an object also the object, and her
physics then tells the object's behaviour `+0x98` where she stands, `0x4795db`). Without a hit, the floor under the ray's start: if it is within 43.2 below it,
she is on the ground there, flat (with no floor at all too). Else she is in the air. Then: on the ground (`0x479578`),
`+0x240` = the contact, `+0x264` = its height, `+0x26c` = 1; else `+0x26c` = 0. `+0x268` = her feet above `+0x264`.
So she lands as soon as her feet come within 2.2 of a floor: on Level_03 at 5.75 above it with −4.08 to go.
Last, on an object's press node with a collision id, the VM's press / in / unpress events (`0x449b70`, `0x449bb0`,
`0x449bf0`; her `+0x54`), which the scripts' collision tests wait on ([TOOLS.md](TOOLS.md) §9.3).

The port casts the same ray (`ray_test`, [RAY.md](RAY.md)) since step 104. Before, it stood in for the ray with the
floor query's planes, which cannot round the same way.

### 8.4 Check

`tools/movecmp.py` also logs, per frame, the jumper (JUMP: J`+0x14`, `+0x18`, `+0x1c`, `+0x20`, `+0x24`, `+0x28`,
`+0xc`, `+0x2c`, the flags; `+0x264`, `+0x268`, the step, `+0x26c`), her contact (ON: `+0x314`, the object's id) and,
once, the physics table and her scale. The viewer's `--anim-log` writes the same JUMP line.

Level_03, 4 s: the viewer starts its three jumps 9, 8 and 8 ticks earlier than the original (18, 84, 151), the lag of
her whole path (§6): she reaches each mushroom's volume earlier. Aligned by their starts:

- the first jump follows the original within 2.4 in y for 54 ticks, rise, top (260 above the start) and fall;
- she lands on the mushroom (instance 1163, an object: contact type 2) at −115.53 in the original and −116.70 in the
  viewer, and it sinks under her as she stands. The mushrooms are **soft presses** (message 122 [inst, 3],
  [SOFT_PRESS.md](SOFT_PRESS.md)): before they were ported, the static mushroom left her 8–11 lower, and the later
  jumps started 7–25 lower. Now the second jump starts at −116.96 and −119.65, the third at 12.12 and 11.28, and both
  land on 1165 at 185.27.

The original does not jump the same way every run: in the run animcmp logged, its scripts send 338 four times in the
first 3 s against three in movecmp's run, and the viewer makes three jumps.

The path in xz holds within 0.79 through the three jumps, the bumper at 2.2 s and the walk after it.

### 8.5 In float

The x87 runs at 24 bits, so each operation rounds to a float. Her step along the Way, the jumper, the sweep, the
ground test, the floor and ray queries (the world's and the objects'), the inverse `0x4a9e60` and the Way query are
written in `float` in the original's order of operations (step 104). Two details that the doubles hid:

- `0x4a9e60` inverts a node with a uniform scale (`+0x58` = `+0x5c` = `+0x60`) as its transpose times 1 / s²; only an
  object with unequal scales takes the cofactors;
- the ray's object half sums the world plane's rows in another order than the floor's (`0x4397a8`, `0x4390b7`).

`tools/movecmp.py --soft` writes POSX lines (her feet, step, `+0x264`, `+0x268`, the contact point, the slope, the
walk direction, `+0x3ec`) at full precision; the viewer's `--soft-log` writes the same and its contact record (ONX
against the original's ON). On a fresh Level_03 run under `--frames` they are equal in every frame up to tick 150,
where she lands on press 1164, which was itself one ulp off ([SOFT_PRESS.md](SOFT_PRESS.md) §6). Her path then stayed
within 0.0005. The Garden's path under `--frames` went from 770 to all 1971 ticks.

Since step 105 all 832 frames of that run are equal, every logged field. It took the press's gravity constant
([SOFT_PRESS.md](SOFT_PRESS.md) §6), the world's floor query in float (§5: `+0x264` and `+0x268` were up to 0.00018
off in 33 frames of the bumper's flight), the ground flag left alone by the bumper (§7.1: the slope `+0x740` in the
flight's first frame), and the viewer's log taking the contact point `+0x32c` on the world's floor too.

The walls (§9) are in float and in her frame since step 114, the head check since step 189.

## 9. The walls (`0x414e10`)

Ported 2026-12-04: the flood and the polygon test in `src/level/gel.c` (`gel_walk_cyl`, `gel_cyl_poly`), the
query, the objects' share and the sweep's loop in `src/view.c` (`wall_test`, `inst_wall`, `player_sweep`). The engine
is Woody's (WoodyRE PERSO_MOVE.md §6.5) with a different body and push (§9.2).

### 9.1 In the sweep

After each substep's move (§8.3), with her feet f = S.y − 85 at that point:

- the band runs from f + the step-up (2 in the air, 34 when the sweep started on the ground) up to f + 170: the query
  is `0x414e10`(S, 50, up = f + 170 − S.y, down = S.y − f − step-up, 0, frame `+0x2a8`);
- when it hits (type 0x4ec1f0 ≠ 0), S.x and S.z move by 0.9 (`0x4bbd40`) of the push; S.y only by the push's y times
  √(m1² + m7²) of the frame, which is 0 for her;
- again while the push is longer than 5 in xz (25 = `0x4bead8`), at most 5 times (`0x4b7a00`);
- then the floor clamps of §8.3.

**The frame.** Her physics passes the sweep a copy of her frame `+0x2a8` ([TOOLS.md](TOOLS.md) §4) with its rows 1,
2, 0 as the turned x, y, z (`0x479202`: F0..F8, the turned x = F0 x + F3 y + F6 z); upright it is her facing's yaw
(live on Level_03: (−0.9745, 0, −0.2242)). Before each query the sweep sets its translation so that it turns about
the vertical through her feet f = (S.x, S.y − 85, S.z) (`0x4b76c1`: T0 = ((S.x − S.x F0) − f.y F3) − S.z F6, and
likewise). The query takes each `.gel` polygon's vertices through it, in place in the vertex array and put back after
(`0x414f2f`), but keeps the polygon's plane; an object turns its node's origin and points through it after the node's
matrix, and builds the planes from the points in world space (§9.3). The tests read only n·S + d and n.y, which a turn
about S's vertical keeps. The push comes back through the inverse of F's 3 × 3 by cofactors over the determinant (0
for a zero one, `0x4b7767`), and S.y moves by its y times √(F1² + F7²), 0 upright. Her start (`0x4513c0`) builds her
axes from the facing she has before its turn and copies them to the frame, so it is set before her first update.
Ported in step 114 (`player_sweep`, `sweep_unturn`, `wall_point`, `gel_frame_point`); before, the port tested the
walls in world space, which differs by ulps: on Level_03 her position drifted from the first push on mushroom 1163.

### 9.2 The query: cells, polygons, the body

1. **The cells** (`0x417700`). From S's cell (`0x414330`, listed whatever the test says), a flood over the six links:
   a local subtree is walked whole, the ≤ child first (`0x417600`); a cell is stamped (`+4`, `0x4ec21c`) and, when
   `0x417470` says the band touches its bbox, listed (`0x4ec210`, count `0x4ec20c`) and its links walked.
   `0x417470`: out when S.y + up < ymin or S.y − down > ymax; then by S's region in xz (x > xmax 8, x < xmin 4,
   z > zmax 2, z < zmin 1): inside, within r of the face beyond, or within r of the corner. Woody's `0x40aa30`.
2. **The polygons.** Each listed cell's `.gel` polygons, once a query (the stamp `+4`, `0x4ec268`, which the floor
   query shares), go to `0x4179c0`(S, r, up, down, &max, &min). A contact makes the type 2.
3. **The objects.** Then each listed cell's `.col` refs through the object's slot `0x30` (§9.3). Then the dynamic
   list `0x4eb1d4` (as for the floor, §5; the dream plant alone in the port).
4. **The push** (`0x415327`): per axis the largest positive plus the most negative of every contact's, into
   `0x4ec1d4`.

**`0x4179c0`** (and `0x43d010`, the same code over a vertex array, §9.3), in float in each copy's order since step
114 (`gel_cyl_poly`; the copies were compiled apart, `0x4179c0` keeps its vectors in globals `0x4ec270`..`0x4ec2c8`):

- c behind the polygon (n·S + d < 0): nothing. The band's two ends, n·S + d − down n.y and + up n.y, both at or
  beyond −r or both at or beyond r: nothing.
- **Two lists.** Relative to S, the polygon is clipped into U, the part in [0, up], and B, the part in [−down, 0]
  (switch `0x418fac` on code(prev) + 4 code(cur) − 1, code(y) = (y < up) + (y < 0) + (y < −down)). Each edge keeps
  its start in the list of its band, and its crossings of y = up (U), y = 0 (both) and y = −down (B) in the order it
  meets them. Woody kept one list of the whole band and a second of the y = 0 chord. A crossing is (C − P) t + P;
  with p, c the two ends' y, an edge with one crossing divides (t = (p − up) / (p − c), (up − p) / (c − p), p / (p −
  c), −(p / (c − p)) or (p + down) / (p − c), by the case), one with more takes the reciprocal of p − c (from above)
  or c − p (from below) once and multiplies: (p − up) k, k p, (p + down) k, or (up − p) k, −(k p), (−down − p) k. The
  edge from below −down into B takes the reciprocal too, though it crosses once.
- **The body.** Above the centre a cylinder of radius r; below it a frustum whose radius falls from r at the centre to
  13.75 (`0x4bbea0`) at −down: r(y) = (K + down + y) r / (K + down), K = 13.75 down / (r − 13.75). Woody's cone came
  to a point. At an edge's end Q the sum is (K + down) + Q.y in `0x4179c0`, (K + Q.y) + down in `0x43d010`; at P both
  sum (K + down) + P.y.
- **The edges.** U's edges as a ring; then B's from its closing edge on, one short of the ring (`0x418e4a` switches
  lists after U's last edge with its counter at 0, and the loop's test then ends one edge early); when U is empty, B
  as a whole ring. Per edge P → Q: r0 and dr as Woody (the frustum when either end is below −0.01), a = |Q − P|²xz −
  dr², skipped unless a > 0.01; b, c and the two roots; no contact when t1 > 1 or t2 < 0. The contact is at tm =
  (t1 + t2) / 2 clamped to [0, 1]; its depth is r(y) − its distance from the axis below the centre (0 when r(y) ≤ 0.01),
  r − √(a tm² + b tm + r² + c) above.
- **The push** (`0x418d39`): depth times the contact's direction from the axis in xz, normalized, negated: away from
  the contact, not along the polygon's normal as in Woody. Its y is 0 · depth, never kept. Each axis's value goes to
  max when positive and above it, to min when negative and below it; the first contact of the call clears both.
- **No edge touched**: when S's axis is inside U's outline in xz (every cross product of a ring edge's ends ≤ 0, or
  every one ≥ 0), or else inside B's, it is a contact with no push.

### 9.3 An object's share: slot `0x30` = `0x439950`

Skipped, as the floor's `0x438bd0` (§5.1): detached, already tested in this query (`+0x20` against `0x4eb190`, which
both queries bump), flag `0x40`, no press nodes, or the phase mask. Per press node (the mask N`+0x20` / `+0x110`
passes, as for the floor):

1. **The cull.** Its origin (the node matrix's translation) farther than its radius N`+0x5c` × scale + r from S in
   xz, more than that radius + up above S, or more than the radius + down below: skipped. The scale is the instance's
   own when uniform (`+0x58` = `+0x5c` = `+0x60`), else the largest of the three in size (`0x43a0ca`).
2. **The polygons** in world space: the node's points through the node's matrix, then through the frame (§9.1); the
   plane n' = M n, times 1 / scale when uniform, else divided by its length (`0x43a4b7`); d = −n'·v0 with v0 the
   first vertex in world space (with a frame the point goes through the matrix again, `0x439e0d`). The two copies,
   uniform (`0x439a5c`) and general (`0x43a139`), sum their products in different orders (the uniform copy's z:
   ((p.z m22 + m20 p.x) + p.y m21) + m23).
3. A polygon S is not more than 0.001 in front of (`0x4bbe94`) counts as behind. The others go to `0x43d010`. A
   contact makes the type 3, with `0x4ec204` = the object's slot and `0x4ec208` = the node (and `0x4a9b80` registers
   it once a node), and unless the node's head N`+4` has bit 8, its max and min join the object's.
4. A node whose every polygon is behind S (S inside it) is a contact of type 3 with no push.

The return is 1 when a polygon pushed; `0x414e10` then merges the object's max and min.

### 9.4 Check

`tools/movecmp.py` logs every wall contact of the original's sweep (breakpoints `0x4b774f` after the query, for its
arguments and type, and `0x4b79b0`, for the push back in world space): WALL with the tick, the type, S, r, up, down,
the push and the object. From then on it also logs the object's matrix (SOFT), as for those she stands on.
`--view LEVEL --anim-log FILE --wall-replay ORIGLOG` asks the port's query the same questions at the same ticks and
writes WALLREP lines with both answers; the soft presses the original logged are put where the original had them for
each query (their springs do not swing in step: on Level_03 at 0.39 s mushroom 1163 stood 5 units higher in the
original).

- Level_03, in the runs where a long frame at the first jump's start (69 ms) makes the jump lower: she flies into
  the side of mushroom 1163 for 0.4 s, 47 contacts, all of type 3. All but the first agree with the port within
  0.0015 in the push (the first is the tick before the original's log has the mushroom's matrix). In the other runs
  she clears it, and no wall touches her in 6 s; neither does any in the viewer's own run, which jumps clear too.
- MG_02: no contact in 15 s on either side; its slope is the slide (§10).
- Garden, Level_01, 02, 04, 05, 06, 07, 08, MG_03 and MG_05: no contact in the original's first 10 s (2,500–2,900
  queries each), and none in the viewer. While the scripts steer her she keeps off the walls, so the `.gel` half
  (type 2) has not met a live contact yet; it is the same code as the objects' half after the gathering.

Step 114 (the float port and the frame) was checked against the original's own calls: a toolcmp run of the original
with breakpoints on `0x4179c0`, `0x43d010` and their returns logged every call's inputs and outputs as raw floats,
and a harness ran `gel_cyl_poly` and `gel_frame_point` on them. Level_03 (runs of 2 and 6 s) and Level_02 (8 s,
with seedcmp's `--set-pos` 5:149240,2950,62197, which puts her against a `.gel` wall at 5.78 s): 27,603 `.gel`
polygon tests (4 contacts) and 1,543 object polygon tests (65 contacts), every output equal to the bit, and 82,809
vertices turned by the frame equal. The sweep's passes (S, the frame, the push before and after `0x4b7767`) equal in
all 39 of Level_03's 6 s run and both of Level_02's, and her POSX lines in 386 of 387 and 604 of 614 frames (none of
the others at a wall, ROADMAP §7).

## 10. The slide (`0x4798a0`, `0x47b140`)

On a floor steeper than her table's `+0x204` (0.71: n.y below it, 45° on MG_02 at 3.8 s) the steering S gives her a
velocity down the slope. It is one of three speed ramps that S sums into its velocity; with no input the other two
(the input's S`+0x58` and the push S`+0xc0`) are 0.

### 10.1 The speed ramp (`0x482fa0` … `0x483160`)

| Field | Meaning |
|---|---|
| R`+0` | the direction |
| R`+0xc` | the speed now |
| R`+0x10` | the target speed, which modes 0 and 2 hold |
| R`+0x14` | the full speed |
| R`+0x1c`, R`+0x20` | the seconds to rise and to fall |
| R`+0x24`, R`+0x28` | the seconds into the rise and into the fall |
| R`+0x2c` | the mode: 0 held, 1 rising, 2 at the target, 3 falling |
| R`+0x30` | dt counts twice (start and stop clear it) |

- `0x482fa0` resets it: the direction, speed, target, times and mode to 0.
- `0x482fc0`, the start: speed / full (not below 0) is the curve's height. Mode 1, and the rise's time =
  √height · R`+0x1c`, so the rise goes on from the speed it has.
- `0x483010`, the stop: (full − speed) / full, mode 3, and the fall's time = √that · R`+0x20`.
- `0x483060`(dt, from full), the step:
  - A negative target is taken at once.
  - Rising: t += dt. The speed is (t / R`+0x1c`)² · target, and the target once t reaches R`+0x1c` (mode 2).
  - Falling: f = t / R`+0x20`, 1 at its end (mode 0). The speed is full − f² · full (target − f² · target when not from full).
  - Modes 0 and 2: the speed is the target.

The slide's ramp is S`+0x8c` (`+0x6d8`; its speed S`+0x98` is `+0x6e4`). `0x47b8c0` copies its parameters from her
physics table: the full speed `+0x1c4` = 800, the rise `+0x1c8` = 0.25 s, the fall `+0x1cc` = 0.25 s.

### 10.2 The floor's normal (`0x4798a0`)

Her physics (`0x478f50`) calls it right after the ground test, before it sets `+0x26c`. So the ground flag it reads
is the last frame's. When she was on the ground and the plane of the last floor query (`0x4ec1e0`: the ray's polygon,
or the floor under the ray's start) has n.y ≥ 0, that normal goes to S`+0xf4` (`+0x740`). Otherwise S`+0xf4` is
(0, 1, 0). n.y < `+0x204` sets `+0x28c`.

### 10.3 The slide in the steering (`0x47b140`, from `0x47b9a0`)

S`+0xf4` is normalized first. S`+0x128` is her ground flag at the steering, again from the last physics.

- n.y < `+0x204` and on the ground: if no slide runs (S`+0x100` = 0), one starts. S`+0x100` = 1, the target is the
  full speed, then the start. The direction is n × (n × (0, 1, 0)) (`0x4103d0` twice) with y = 0, which is n's xz times
  n.y, the way down the slope. It stays the same for the whole slide: on MG_02 (−0.9959, 0, −0.0908).
- Else, when a slide runs, it ends (S`+0x100` = 0):
  - On the ground the target becomes 0 and the ramp stops. The input's ramp S`+0x58` is reset along her facing.
  - In the air the ramp is left as it is, and S`+0x124` = 10.
- Then the ramp's step (dt, from full) and its direction normalized.

### 10.4 The velocity (`0x47b5c0`, `0x454f00`)

V = the input's ramp + the slide's + the push's, each its direction times its speed.

- The input's part is kept only while S`+0x129` is set, S`+0x180` > 0, S`+0x140` > 0 (the facing turn, §7.3) or
  S`+0x188` is set. Otherwise it counts as 0.
- The push's part (S`+0xc0`, started by `0x479d10` for S`+0x110` seconds) follows the Way's tangent while she is on a
  Way, and then the input's part counts as 0.
- While S`+0x124` > 0 and the slide's part is longer than 0.01, V is the input's part scaled by its cosine with the
  slide's (0 when there is no input). S`+0x124` counts down, and at 0 the slide's ramp is reset (`0x482fa0`).

S`+0x40` = V normalized and S`+0x108` = |V| · dt. `0x454f00` gives state 0 their product, which it adds to the step
with the jumper's vector (§8.2).

`0x479b70` (§3) resets all three ramps, S`+0x100`, S`+0x124` and S`+0xf4` = (0, 1, 0).

### 10.5 Her clip

`0x47d320` asks the ground choice `0x47c710` only while the jumper is on the ground and the slide's speed is 0.
Otherwise it asks the air choice `0x47cf10`, which takes a sliding speed on the ground for state 3 (falling).
There:

- Request 23 (the landing) only when she is on the ground, the slide's speed is 0 and `+0x28c` is clear.
- Otherwise 21, or 22 from a ledge.

`0x47cf10` clears `+0x28c` on every path, so the flag lasts a frame. On MG_02 she plays 21 from 3.93 s, as in the
original.

### 10.6 Check

`tools/movecmp.py` logs the ramp, S`+0xf4`, S`+0x100`, `+0x28c` and S`+0x124` (SLIDE), in the original and in the
viewer. On MG_02 they agree:

- The original starts the slide the frame after the slope's normal (−0.7056, 0.7056, −0.0643) appears, with the
  same direction.
- The speed rises on the same curve: 251.26 when she reaches the flat floor at the slope's foot, 250.88 in the
  viewer (dt 0.0078–0.0095 against 0.01).
- The ramp then falls to 0 within 0.05 s: from 251 the fall starts 0.207 s into its 0.25 s.

The port's ray (§8.3) also had to change for this. Her contact normal tilted 45° starts the ray 30 units down the
slope, past its foot. The floor under that point is the flat floor, which the ray meets only past its end, so she was
in the air for 4 frames. That ended the slide (S`+0x124`), and the original never leaves the ground there. Now,
when the first answer lies past the ray's end, the port also tries the polygon under her feet. It takes that polygon
when the ray meets its plane within its length and the floor at the meeting point is that same polygon.

The other levels' paths and clips are unchanged (Garden, Level_01–08, MG_03, MG_05).

## 11. Not ported

- In her physics, `+0x50` < 0.9 after the ground
  test (`0x4794e2`), which takes her off the ground;
  the walls' dynamic list but for the dream plant (§9). Two places where the walls differ
  showed up with her input (§12.6): an object's walls (Level_07's instance 12) at the foot of a fall, and her landing
  at the foot of the wall she ran against.
- The behaviours of message 122 other than the soft press (kinds 1 and other, [SOFT_PRESS.md](SOFT_PRESS.md) §1), and
  the soft press's world collision and sounds (§7 there).
- The dynamic floor list, but for the dream plant (TOOLS.md §7.4).
- The push S`+0xc0` (`0x479d10`, `0x47b350`, the timer S`+0x110`) in the steering velocity and in `0x47a260`.
- The input's other modes (§12.5): S`+0x12d` (`0x479e40`), S`+0x12f` (`+0xd24` and `+0xbfc` = 2 are ported), S`+0x13c`, the
  states 4..6 of `0x47b460` (S`+0x12c`), S`+0x180`/S`+0x188` (`0x47acf0`'s second half), `+0x3c4` in `0x47b590` (the clip choice's
  requests of `+0xd18`, the wade `+0xd30` and the shoe `+0xd24` are ported: [TOOLS.md](TOOLS.md) §6.1, §6.4,
  [COLLECT.md](COLLECT.md) §8).
- The objects the scripts move: the friends, the carts.
- The bumper's camera, sounds and blend time (§7.1); the physics `0x478f50` during the flight (§7.2), where the
  original runs the whole steering `0x47b9a0`(0, 0, 0, 0) and the port only its facing turn.
- After a bumper's landing the original's first fidget comes later than the viewer's (Level_02 by 2.75 s, Level_04
  by 6.2 s): something holds her idle count longer; not traced.

## 12. Her input (`0x453370`, `0x47b9a0`, `0x47a260`)

### 12.1 The gate and the button (`0x453370`)

State 0 lets the input steer her (S`+0x129`, the first argument of `0x47b9a0`) unless the push S`+0x110` runs, the
hold `+0x278` (message 310, and 0.5 s at her start) is above 0 or a scripted walk (`+0x2a4`) runs; `+0xd18` with
`+0xd1c` > 0 also stops it. The jump's gate also needs `+0xd18` clear, the wade `+0xd30` and `+0x27c` at 0 or below
(`0x4533e2`). Off, `0x479e20` clears S`+0x12a`..S`+0x12c` and (with
S`+0x180` ≤ 0) the state S`+0xc` = 0. The jumper `0x44cc50` (§8.2) gets pressed = `0x4841d0(6)` on her table `+0x3e4`
(App's table 0), but never on the levels of index 3 or 8 (MG_02 and MG_04), and allowed = the same gate, or in tool
4's flight (`+0xbfc` = 2, `+0xd18` clear) the hold `+0x278` at 0 (`0x45350f`). Its second argument S`+0x12f` is
`+0xbfc` = 2 or `+0xd24` > 0: always forward (the flight and the shoe `+0xd24` are ported, [COLLECT.md](COLLECT.md) §8).

The steering reads its parameters each frame (`0x47b8c0`, from her table `+0x184`): the input ramp S`+0x58`'s full
speed S`+0x6c` = `+0x198` (400; × 1.5 with `+0xd24` > 0, × 0.5 with `+0xd18`, `+0xd30` > 0 or `+0x29e`), its rise
S`+0x74` = `+0x1a8` (0.25 s) and fall S`+0x78` = `+0x1ac` (0.1 s).

### 12.2 The stick (`0x47a260`)

x is the value of action 0 (left, −1) if it is down, else of 1 (right, +1); y of 2 (up, −1), else 3 (down, +1). Both
are 0 with the gate off.

- **The half turn.** S`+0x138` counts down. While S`+0x134` > 0 it counts down too, and her facing S`+0x1c` = S`+0x10`
  = S`+0x34` turned about y by (1 − t / L) π, L = the length of request 16 (clip 1012 at 1.5, 0.187 s); the rest of the
  function is skipped. At its end the turn is π (the quaternion (0, sin 1.5708, 0, cos 1.5708)), `+0x29f` flips,
  S`+0x34` = the facing, the controller is reset unless her animation is 1015, and S`+0x138` = 1.25 L.
- **On a Way** (the query of §3 at her feet, ahead unless `+0x29f`): S`+0x28` and S`+0x34` = its tangent, y = 0. x
  > 0.1 is forward along the Way: when she faces back (`+0x29f`) it starts the half turn (S`+0x134` = L), or with
  S`+0x138` > 0 stops her. x < −0.1 likewise when she faces ahead. |x| ≤ 0.1 stops her: x = 0 and S`+0x10` = 0. A move
  that is not turning sets S`+0x1c` = the tangent. S`+0x130` = 1.
- **No input** (x = y = 0): the ramp's target S`+0x68` = 0 and S`+0x12b` = 1 (with S`+0x12f`: full and S`+0x12a`).
- **A move.** The angle a = 3.14116 − atan2(x, y). Off a Way her facing S`+0x10` is the camera's look turned by a
  about y: S`+0x118` = holder B's look-at minus the selected camera's eye, flat and normalized (kept while S`+0x13c`).
  On a Way it is the query's direction to the point ahead (§2.1), or S`+0x1c` during the half turn. S`+0x114` =
  min(1, √(x² + y²)). The target S`+0x68` = full × S`+0x114` × (1 + cos)/2, the cosine between the new S`+0x10` and the
  last; full with S`+0x12f`, 0 when the first argument is set. Off a Way the facing then turns from the last toward
  the new by `0x47a020`: within 0.9999 of it, the lerp by S`+0x114`; else about new × old (unnormalized; (0, 1, 0)
  when they are opposite) by min(angle, angle × dt × S`+0x114` × 15). y = 0, normalized, S`+0x12a` = 1.

The quaternions go through `0x40f660`, which builds the matrix of the conjugate with k = 2 / |q|²; vectors are rows
times it.

### 12.3 The ramp (`0x47b070`, `0x47b460`, `0x47b590`, `0x47b5c0`)

- `0x47b070`: on a Way the ramp is reset during the half turn, else its direction = S`+0x10` and S`+0x10` = S`+0x1c`
  (so her facing follows S`+0x1c` on a Way). Off a Way, with no facing turn (S`+0x140`, S`+0x180`, S`+0x188`), the
  direction = S`+0x10`. The facing turn `0x47acf0` resets the ramp while it runs.
- `0x47b460`, the state S`+0xc` (`+0x658`): 0 → 1 with S`+0x12a` (the ramp starts); 1 → 2 with it, else 3 (it
  stops); 2 → 3 without it; 3 → 2 with it (it starts), else 0. States 4..6 need S`+0x12c`.
- `0x47b590`: the ramp's step (dt, from full). After the half turn the ramp is in mode 0, so the speed is the target
  at once.
- `0x47b5c0` (§10.4): the input's part counts while S`+0x129` (or S`+0x140`, S`+0x180` > 0, S`+0x188`).
- The slide's end on the ground (§10.3) resets the ramp along S`+0x10`.

### 12.4 The clip choice (`0x47c710`, `0x47d320`)

Without a scripted walk the state S`+0xc` chooses: 0 standing (`+0x7f4` = −1); 1 and 3 post nothing (−1); 4..6
nothing. In state 2 the pace p is `+0x298` (her physics' distance this frame / dt / 400, `0x4796df`), or S`+0x114`
when `+0x2a0` is set, clamped to 0.1..1; the threshold is 0.6 (2 hurried).

- During the half turn: from −1 request 15, then 15 (18 hurried) from −1 or 4; 16 from 10.
- `+0x7f4` = −1: 3 (5 hurried) and 4, or 9 and 10 when p reaches the threshold.
- 4 (walking): above the threshold, once her clip is not 1001 (the walk's start), the controller is reset and 10
  posted. Else 4 (6) at the speed of p + 0.5 (at most 1) through `0x435c50` (the clip's speed = its length / (the
  request's length / p), keeping its phase); clips 1011, 1024, 1039, 1041 and 1002 hurried reset the controller first.
- 10 (running): below 0.4 (once her clip is not 1003) or hurried, back to 4 (6) with a reset; else 10 at the speed of p.

The air choice `0x47cf10` sets `+0x7f4` = −1. After the choice, any of actions 0..3, 6, 4 down (`0x454150`) restarts
the idle count.

### 12.5 The port

`player_steer` (src/player.c) takes a `PlayerIn` with x, y, the button, L, the camera's look-at and eye, the controller
and her animation; `src/view.c` fills it from App's table each tick and measures `+0x298` after `player_move`. The
modes not ported are in §11. `--view`'s `--press S:KEY:D` holds a key D seconds, `--press-vm` counts S in the level's
VM time (the update of tick t sees a key from t), and the headless `--time` runs an input frame before each tick.

### 12.6 Check

`python tools/movecmp.py LEVEL --keys "T:KEY[:D] ..." --tag NAME` holds the same keys in both games
(`tools/vmtrace.py --keys-vm`, from the level's VM time; `--press-vm` in the viewer) and logs an INPUT line per update:
the ramp, S`+0xc`, S`+0x12a`/S`+0x12b`, S`+0x134`, S`+0x138`, S`+0x114`, `+0x298`, `+0x7f4` and her animation.

Level_07 (she is free from 1.42 s), right 3–6 s, left 7–9 s, Space at 10 s, 13 s: 1,025 of 1,251 ticks on the path
(622 before the keys' values and timing were right); 1,031 of 1,236 since vmtrace keeps the keyboard buffer once a key
was given (2026-12-07: without it the original kept the last keys down after their release, as its `GetDeviceState`
fails without the focus and `0x4847e0` then only re-acquires) and her press-collision events are sent.

- The ramp's states, speed and target agree tick for tick (target 399.55 against 399.66, the direction within 0.004;
  the original's frame dt of 0.0093..0.0117 against 0.01). The start (3 → clip 1001, gait 4), the run (10, clip 1004
  at 3.30 s), the stop (state 3, then 0 the next frame, the ramp falling for 0.1 s) are the original's.
- The half turn starts at the same tick with S`+0x134` = 0.1778, plays clip 1012, ends with `+0x29f` set and S`+0x138`
  = 0.2222, and she runs back to the same wall (x 1893.9).
- The jump at 10 s rises and lands within 1.4 of the original's heights.
- What differs comes from the walls (§11): at the foot of her fall at 6.4 s the original's sweep meets instance 12's
  walls (type 3) and ends 4.9 further in z; at the jump's landing against the wall the viewer's sweep pushes her 3.2
  out, the original's not.

Without keys nothing changes: movecmp Level_01, Level_02 and Garden give the same POS lines, MG_02 the same except the
teleport's S`+0x130` (`0x479b70` clears it); animcmp Level_02 14 of 15 and blendcmp Level_02 7 of 8 as before.

## 13. The push (S`+0xc0`, `0x479d10`, `0x47b350`)

The hurt (`0x453c70`, [TOOLS.md](TOOLS.md) §6.2) pushes her back with a third ramp, S`+0xc0` (the input's is S`+0x0`,
the slide's S`+0x60`), its parameters from the physics table's column 0 (`0x4d11d4`: P`+0x4c` full 1000, P`+0x50`
up 0.1 s, P`+0x54` down 0.5 s), set every frame by `0x47b8c0`.

- **The start** `0x479d10(dir, t)`: S`+0xd0` = S`+0xd4` (the target to the full speed), `ramp_start` on S`+0xc0`, its
  direction dir normalized ((0, −1, 0) if its length is under 0.01), S`+0x110` = t (clip 28's length for kind 0).
- **Its update** `0x47b350` (from `0x47b9a0`, after the slide `0x47b140`, before the move states): S`+0x110` −= dt;
  its direction is her facing negated, or on a Way the Way's walk direction negated (not negated with `+0x29f`); in
  mode 2 (falling) the target is 0 and the ramp stopped; then `ramp_update(dt, 1)`.
- **Her facing** on a Way: the steering (`0x47a6df`..`0x47a716`) sets S`+0x1c` to the Way's tangent with the stick
  outside the half turn, and also while S`+0x110` > 0 (`0x47a703`), so a push turns her to the Way and the
  push's own direction then follows it (the port missed the second case until 2026-12-07: her facing stayed as
  the set position left it).
- **The velocity** `0x47b5c0`: while S`+0x110` > 0 the input's part is 0, and on a Way the push is projected onto
  it (its length sqrt(z² + x²), negated unless reversed, times the walk direction); V = (push + slide) + input, each
  sum stored as a float.
- **Her gate** `0x453370`: her input is off while S`+0x110` > 0 (and while `+0x278` runs, a scripted walk, or the
  catch's clip `+0xd1c` in the catch mode, TOOLS.md §6.1); the jump also waits for `+0xd18` and `+0x27c`.

Her update also counts down the hurt's lock `+0x2f8` (`0x451820`, called at `0x45208f`) and the catch mode's lock
`+0x27c` (`0x45204e`), both before the tools. Ported in `src/player.c` (`player_push`, `push_steer`,
`player_timers`). Checked with `tools/swarmcmp.py` (TOOLS.md §6.3): the push's clock and the lock agree to the tick,
the directions of the five pushes on Level_02 agree (to 4 decimals where she stands at the same place), her feet at
rest after each within 1.4–6.4.

## 14. Her loss and her start again (`0x453890`, `0x44baf0`, `0x44b760`)

**SaveAuto**, message 1030 [inst] (`0x44b0c0`, one player): `0x451120(inst)`, then the reset list is emptied
(`0x456730`). Every 1030 of the scripts names an instance (130 sends; Level_03's first, at the start, names slot 0,
her own object). Unless she is in state 2 (her `+0xb8`, `0x453ba0`: `+0x25c` = 2), `0x451120` sets:

- `+0x408` = the instance's `+0xc`;
- `+0x414` = its marker 0's second point minus its first, y = 0 (`0x4372c0(1, buf, 0)`), or with no marker her
  facing (`0x44caf0`); then 1 / its length times it, in floats;
- `+0x420` = 1;
- the snap `0x451690(+0x408, +0x414)`, which moves both onto the Way (two forward queries);
- `+0x424`.. = the 2DCAMERA's fields from `+4` (camera 0's selected holder, `0x40bfe0(0)` → `0x40ddd0`, `M+0x1330`).

**The loss**, her vtable `+0xc8` = `0x453890(kind)`. Message 1020 [x] (`0x44b13d`, 170 sends from the pits'
volumes) calls it with kind 1 when `+0x25c` is not 2. Her update calls it with kind 2 when `+0x290` is 0 or below and
she is on the ground (`0x4524d5`); a hurt of kind 4 with kind 4 (`0x4540dd`, after `+0x290` = 0); type 102's
`0x463ae0` too. `+0x290` is `+0x214` from her start (`0x453be0`) and 0 only from a loss or that hurt, so in the port
only kinds 1 and 4 (type 102's, [WHIRLWIND.md](WHIRLWIND.md) §5, since step 159) are reached. Nothing happens while the front end is up (`0x407e50`) or while a loss runs (`+0x2e8`). Then:

- `+0x300` (the seconds to her start) = 3; kind 1: 0.5, the jumper's drop `0x44d030(0)` (nothing while she falls) and
  the contact's reset `0x4b6aa0`; kinds 2 and 3 return unless `+0x2ec` is 0 or below, and set 1 (kind 2 also a push
  `+0x65c`.. away from the hitter); kind 4: 3, and the camera's 560 [cam, 3, 1, 1, 0];
- `+0x290` = `+0x2f0` = 0, `+0x2e8` = kind, her controller's slot 6 (none playing), sounds 0x17 and 0x6e
  (`0x456200`), and state 2 (`0x453c50`, the last kept in `+0x260`).

In state 2 she still falls; her clip requests stop (`0x47d3a0` posts 47 for kind 4 only).

**The controller** `[0x5349b4]`, `0x44baf0` from Game::Frame (`0x4032c6`) with the frame's dt, before the
VarInterpolators' step, per player: `+0x7c` the state, `+0x14` the clock.

| state | each frame |
|---|---|
| 0 | clock −= dt; at 0 or below, state 1 |
| 1 | when her `+0xb8` says state 2: state 2, clock = her `+0x300`; not above 0.5: the fade at once |
| 2 | clock −= dt; passing 0.5, the fade; at 0 or below, the respawn |

The fade is `[0x558618]`'s `0x45bd50(2.0)`, type 210 (§14.1).
**The respawn**: `0x453bb0` (she leaves every volume `0x449730`, the message mask's bit 1 is set, `+0x2f4` = 2);
the reset list's walk `0x456740` (each object's slot 2, then `0x449e40` on it; the count back to 0); `0x459fe0` (the
active entries of a 200-entry pool at `0x5451b8` whose manager, vtable `0x4bea3c`, is not ported); the NPCs' reset
`0x44a7e0`; and her start `0x44b760(i)`, as at the level's start: clock 1, state 0, `0x450cb0(0)`, the HUD's
`0x457b30` (the KeyFinder's state 2), `0x487a50` (not a clear: the particles live on, PARTICLE.md §1; it stops sound
event 0x61), the camera feed's reset `0x44b8b0`, the
stick switch `+0x78` = 1, the voice controller's reset `0x471880`, the stream stopped with `+0x11`, and the swarm's
slot 2 (`[0x558654]`).

`0x450cb0(0)`: `+0x240` = `+0x408`, her start (slot 2, `0x4513c0`: the snap along `+0x414`, `+0x2e8` = 0, `+0x2ec`
= 1, `+0x290` = `+0x214`, state 0, the rest of §4), then with `+0x420` set the 2DCAMERA's fields back from `+0x424`
(else `0x40e930` from her `+0x40`), and the drop `0x479910`. Her update counts `+0x2f4` down (`0x451fbf`); at 0 the
mask's bit 1 is cleared, so the scripts see it for two of her updates. `+0x2ec` is counted down with `+0x2f8`
(`0x451820`).

**The reset list** (`0x54415c`, 1024 entries, count `[0x545164]`). `0x456790` appends, `0x4567c0` removes (moves
the last into the hole). The appenders: type 20's take (COLLECT.md §3), type 320's slot 1 (its init, so the swarm
is on it until the first SaveAuto), type 22's slot 34, and message 306 of the base handler `0x456a40` (no script
sends it; 80 runs slot 2 at once). Type 22's slot 6 removes its object. The slot 2s: type 20's `0x465350`
(COLLECT.md §3), type 320's `0x45cf70` (the swarm's stop).

**The port** (`src/view.c`: `player_save`, `player_loss`, `lose_tick`, `player_respawn`, `player_restart`,
`reset_add`, `obj_reset`; `src/player.c`: `player_set_state`, the start's fields, `+0x2ec` in `player_timers`;
`src/camera.c`: `cam_follow`). `--anim-log`: SAVE, LOSS, LOSE (the controller's changes), LFADE, RESPAWN, RESET.
Until step 121 the port emptied the particle pool at the respawn (`part_clear`).

**Checks** (`out/` tracer of `0x44baf0`, `0x453890`, `0x45bd50`, `0x451120`, `0x456730`..`0x456790`, with her feet
moved into Level_03's pit volume 692 at 4 s):

- **The sequence.** The original and the port go the same way. The loss comes in the tick of the volume's 1020,
  the fade at once, and the controller is in state 2 the next frame with clock 0.5. The respawn comes in the frame
  where the clock reaches 0 or below, and the controller is back in state 0 with 1 s. `+0x2f4` goes 2, 1, 0, −1 over
  her updates.
- **The save.** `+0x408` y = 240.485 and `+0x414` = (0.9745, 0, −0.2242) in both. x and z differ by 15.08 along
  `+0x414`, because the save point is where she stands at the save's tick (tick 14 in the tracer's frames, 10 in
  the port's).
- **Not compared: the jump after the respawn.** Volume 600's message 338 makes her jump. The traced original's jump
  is lower than the port's, but the traced original's jump at the level's start differs from the port's in the same
  way. The tracer's frames are 0.046 s, so that is the frame rate, not the respawn.
- **The reset list.** On Level_07 (no SaveAuto in 60 s) she takes seeds 1003 and 1004, and the pit's loss resets
  both (the count goes back to 0) and starts her at her `.ins` place.
- **The 60 s logs** of all 15 levels are equal to step 119's but for the new lines.

### 14.1 The fade (type 210, `0x45bbe0` .. `0x45c45c`)

Levels 1 to 8 each make one type-210 object in their init (message 1200), which the ctor `0x45bbe0` stores in
`[0x558618]` (vtable `0x4bd510`, size `0x19c`; its init, slot 1 `0x45bcd0`, clears it), and send it three 455s. Its
three objects are ice-cream cones with a mint scoop (Level_03's model 45, scale 0.42; Level_04's and Level_07's model
44) parked out of sight in the level. When her loss's controller starts the fade, they swing in front of the camera,
cover the screen and swing out again over 2 s, the respawn halfway (0.5 s in, for a pit's loss).

**Messages** (the handler, slot 15 `0x45bda0`; then the base handler `0x456a40`):

| id | args | does |
|---|---|---|
| 455 | fade, obj | obj's listener `+0x9c` = `0x4d62ec`, `+0x128` and `+8` bit `0x20`; then `+0x16c`[`+0x188`++] = obj. It is not detached |
| 456 | fade, n | `0x45bd50`(n × 0.01, not below 0). No script sends it |
| 457 | fade | when `+0x17c` is set: the three objects out of their sectors (`0x413b10`), `+0x17c` = 0. No script sends it |

**`0x45bd50(len)`**: when a fade runs (`+0x17c`), its three objects leave their sectors; then `+0x17c` = 1, `+0x180`
= `+0x184` = len.

**The tick** `0x45bd10`, from Game::Frame at `0x40317c` just after the dialogue's: `+0x180` −= the game's dt
(`[0x55a110]`, the frame before's). At 0 or below `+0x17c` = `+0x18c` = 0 and the objects stay where they were last
put, but are no longer drawn: each placement draws them at `+0x78` = 0 and then sets 10, which the render loop's
slot 3 skips (FADE.md §2, §4). Until the fix of 2026-12-18 the port drew them there for good, so they could show up
where the respawn left them. Else `0x45bea0`:

- the camera object as the dialogue reads it (DIALOG.md §2): the fov, the eye and the rows c0 (up × forward), c1
  (up), c2 (forward);
- u = `+0x180` / `+0x184`, 1 down to 0; cos and sin of u π, stored as floats;
- for each object k: the axes `+0x34` = −c0, `+0x40` = c2, `+0x4c` = c1, then turned by u π in the `+0x34`/`+0x40`
  plane (X′ = cos X − sin Y, Y′ = sin X + cos Y); object 1 also by π in the `+0x40`/`+0x4c` plane (upside down);
- a, b, d: object 1 a = 0, b = (1 − u) × 310 − 85, d = 100; objects 0 and 2 a = 28 and −28, b = 85 − (1 − u) × 320,
  d = 115. So objects 0 and 2 come down from above and object 1 up from below, side by side;
- `+0xc` = the eye, the re-cell `0x413ab0(0)` (the camera's sector, as the cards), then `+0xc` += s a c0 + s b c1 +
  d c2 (`0x45c470` for the last), s = tan(fov / 2) / tan(17.5 degrees); the scale `+0x58` = `+0x5c` = `+0x60` = 0.09 s;
- `+0x64` = `+0x78` = 0, `+0x24` = −1, `+0xc4` = −1, the pose (slot 3 with −1), `+0x78` = 10, as type 110's cards;
- while `+0x180` > `+0x184` × 0.5 and `+0x18c` is clear, the particles `0x490d40` (PARTICLE.md §14); `+0x18c` is set
  after object 2, so only the first frame starts them.

**Precision.** The x87 runs at 24 bits, but its precision control rounds only `fadd`, `fsub`, `fmul`, `fdiv` and
`fsqrt`: `fsin` and `fcos` give extended results. The two tangents (`fsin`, `fcos`, `fdivp`) are the quotient of the
extended sine and cosine, rounded to a float once; the turn's cos and sin are stored as floats before use, and object
1's cos π stays on the stack (−(1 − 4·10⁻¹⁵): the same float products as −1). Rounding the sine and cosine to floats
first puts the scale 1 ulp off in about two thirds of the frames whose fov is not 70.

**The port**: `src/lossfade.c` (`lossfade_place`, the matrix of `0x45bea0`); `src/view.c` (`World.lf`, messages
455–457, `lf_start` from `lose_tick`, `lf_tick` after `dialog_tick` with the frame before's dt, `lf_place`: the camera
object from camera 0's holder when the game camera runs, else `World.cam`, the objects placed and posed as type 110's
cards by `dial_place`). `--anim-log`: LFADE t len, LFCAM t `+0x180` fov eye axes, LFOBJ t k slot u position axes
(scaled), LFEND t.

**Checked** (`out/b121/lftr.py`: her moved into Level_03's pit at 4 s, as in §14; at the end of `0x45bea0`, `0x45c452`,
the camera locals, `+0x180`, `+0x184` and each object's `+0xc`, axes and scale):

- A harness that runs `lossfade_place` on the original's camera and `+0x180` of each frame gives its position, axes
  and scale bit for bit in all 522 (174 frames × 3). The fov goes from 68.24 back to 70 after the respawn.
- The port's fade comes one frame earlier on the same frames (`--vm-frames`): its loss is at VM time 427, the
  original's fade starts at 429. That is her fall into the volume after the `--set-pos`, not the fade. Both run 181
  frames of the fade.
- Shots of the pit test (`--time 4.36`, `4.6`, `5.2 --set-pos 4:49,-1634,-1372`): the cones come in from above and
  below, cover the screen with their scoops at 4.6 s, and the star billboards fill it at 5.2 s. Not compared with the
  original's picture.
- Shots of Level_01, 03, 07 and 08 at 15 s are byte-equal to step 120's (the 455s' `+0x128` and `+8` bits); the 15
  levels' 60 s logs are byte-equal (no loss in them).
