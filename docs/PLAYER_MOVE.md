# The player's movement: Ways, steering and the floor

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). How Strawberry.exe moves the player (type 1, ctor
`0x4505a0`) when the level's scripts steer her: the "Way" paths she walks along, the steering that turns a script's
walk into a step, and the floor query that puts her feet down. Ported in `src/way.c`, `src/player.c` and
`src/view.c` (`--view`), checked live against the original with `tools/movecmp.py` (§6). Written for ROADMAP Phase 5
(2026-12-04). The bumper flight (message 410) is ported since the same day (§7). The jump and fall states (`+0x5f8`)
and the sweep's walls are not ported yet (§8).

The x87 code runs at 53-bit precision: the port keeps in `double` what stays on the FPU stack and rounds to `float`
where the original stores.

## 1. Her fields

| Field | Meaning |
|---|---|
| `+0xc` | her drawn position, a copy of `+0x240` |
| `+0x184` | 85: the height above her feet that the floor is probed from |
| `+0x240` | her feet, the physics position |
| `+0x250` | this frame's step |
| `+0x25c` | her state (0 = on the ground, walking or standing; 3 = the bumper flight); `0x453c50` sets it and keeps the last in `+0x260` |
| `+0x26c` | on the ground |
| `+0x29c` | she follows the Ways: 1 from the ctor (`0x45094f`), message 316 [player, 0/1] |
| `+0x29d` | message 325 |
| `+0x29f` | she faces backwards along the Way |
| `+0x2a0`, `+0x2a4` | the walk of message 331 [player, speed]: speed, and "walking" (both cleared after each update) |
| `+0x3ec` | the frame's dt |
| `+0x414` | the direction her start's Way snap returned |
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

**The sweep** `0x4b7490` (from her physics `0x478f50`) moves her by the step and puts her on the floor, probing from
85 above her feet (`+0x184`). The port takes the step whole, less its part along the floor's normal: v − n(n·v),
which is what the live data shows on Level_02's slopes. It then puts her feet on the floor found under the new place,
and keeps that floor's plane for the next frame. Downhill on a steep slope the original does something else. On MG_02
at 3.8 s she gains speed down the slope, about 2,700 units/s², which is gravity, while staying in state 0 on the
ground. That is the fall machinery, not ported (§8).

## 4. Her start and the teleport

- **The start** (slot 2: `0x451680` → `0x4513c0`). It calls `0x451690` (pos, `+0x414`): two forward Way queries,
  the second from the first's point, and pos = the second's point. Then it sets the facing from `+0x414`
  (`0x479b70`, `0x451457`) and `+0x29f` = 0 (`0x4514fe`).
- **After the init script.** `0x44b6a0` → `0x44b760`/`0x450cb0` runs the start again, then the reset `0x450c40`:
  pos = the `.ins` position (`+0x3fc`), `0x451690` again, now with every Way, then `0x479910`.
- **The drop** `0x479910`. Her y goes up by `+0x184` (85). The floor query (§5) runs from there and y goes down by
  its dist. With no floor at all, dist is 0 and she stays 85 higher. `+0x26c` = 1.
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
2. **The instances.** For each walked cell's `.col` refs (FORMAT_COL_VIS_LIT.md §1), the instance's vt`[0x2c]` =
   `0x438bd0` runs (§5.1).
3. **The dynamic list** `0x4eb1d4`, built by `0x402780` from the objects with `+8` bit 0x20 in the visible sectors.
   Not modelled.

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
| Level_02 | 417 of 418 ticks of 4.5 s on the path, within 0.53 off it. The start matches exactly (732.7747, 264.8806); the lag is a steady −9 ticks (the original's first frames). The bumper flight (§7) follows the original's curve within 0.3 and lands on the same point (1553.71, −1064.49, 190.73); her facing agrees within 0.3° through it; then the walk along the next Way |
| Level_04 | 547 of 549 ticks of 6 s: the bumper at 2.6 s flies her on the original's path (0.00 off it) and lands her on its point (−35586.67, 0.22, −359.03). The one tick off is the flight's first, logged before the update |
| MG_02 | 1,505 of 1,984 ticks within 1 unit, with the teleport's facing and reverse (§4). Two gaps: the steep slope at 3.8 s (§3, she gains speed in the original) leaves her about 53 off the path until she rejoins it at 9 s; and at 13 s an object (`0x10000a0`) that moves only in the original leaves a volume, which starts a scripted run (331 at 600) |
| Level_03 | the same until t = 0.17 s, when message 338 [player, 1] launches her (the jump, ground = 0) |

The animation requests (tools/animcmp.py, FORMAT_ANI.md §9) gain from her movement: Level_02 13 of 15 with the
bumper (10 with the walk alone, 9 before), Level_04 7 of 7,
MG_02 11 of 17 (10), Level_03 13 of 30 (1).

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
- also: the camera (`0x40bfe0`, `0x40eb10`, `+0xc50`), a blend time of 0.3 (`0x442390`), a sound (`0x456200`, 0x48 +
  `rand() % 6` when `[0x5349b4]+0x10`, else 8). Not ported.

### 7.2 The flight `0x47d500`

Her update calls it in state 3 in place of state 0 (`0x452358`); the physics `0x478f50` still runs after it, and the
positions logged live lie on the curve, so the port leaves the physics out while she flies. Each frame:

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

For two yaws that is the angle turned evenly over the length, which is how the port keeps it (`player_turn`).
`0x479b70` (§3) ends a turn (`0x479c94`). Only the bumper starts one (its two callers are `0x47d8e0` and `0x47d500`).

Live on Level_02, the facing stops at the landing although the last turn's 1 − u (about 0.3 s) is not over. The
landing sets S`+0x1c` = S`+0x10`, and in state 0 the facing follows S`+0x1c`, so the port ends the turn there.

## 8. Not ported

- The jump and fall states (`+0x5f8`, message 338), gravity on steep slopes.
- The full sweep `0x4b7490`: substeps and walls.
- The dynamic floor list.
- Her input and the steering velocity `0x454f00`.
- The branches of `0x47a260` that read the input (S`+0x134`, S`+0x138`, S`+0x110`).
- The objects the scripts move: the friends, the carts.
- The bumper's camera, sounds and blend time (§7.1); the physics `0x478f50` during the flight (§7.2).
- After a bumper's landing the original's first fidget comes later than the viewer's (Level_02 by 2.75 s, Level_04
  by 6.2 s): something holds her idle count longer; not traced.
