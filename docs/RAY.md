# The ray 0x416410

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe finds the first polygon of the
world or of an object on a segment from a to b: the camera's checks, her ground test and head check, her slot 4, the
box of tool 2 and ten other callers use it. It is ported in `src/level/gel.c` (`gel_ray_world`) and `src/view.c`
(`inst_ray`, `ray_test`), and checked against the original with `tools/raycmp.py` (§5). Written for ROADMAP Phase 5
(2026-12-06).

## 1. The call

`0x416410(a, b, cell)` (cell −1: the cell of a, `0x414330`) runs the world's half `0x4164f0`, then slot `0x24` of every
object named by the `.col` refs of the cells the world's half walked, then of every object of the frame's dynamic list
`0x4eb1d4` (TOOLS.md §7.4) with the ref `+4 | 0xffff0000` (every phase). The objects share one stamp, `0x4eb190`,
which is incremented once per call. It leaves its result in the same globals as the floor query (PLAYER_MOVE.md §4):

| global | what |
|---|---|
| `0x4ec1f0` | 0 nothing before b, 1 a = b (no face to leave the first cell by), 2 a world polygon, 3 an object |
| `0x4ec1f4` | the hit's fraction along a → b (an object that holds a: 0) |
| `0x4ec1e0` | the plane of the polygon hit, in world space |
| `0x4ec1fc` | the world polygon; for an object the polygon's index in its press node (0 when it holds a) |
| `0x4c6140` | the cell of a world hit (−1 out of the world) |
| `0x4ec204`, `0x4ec208` | for an object: its slot (ref & 0xffff) and the press node's index in the model's list |
| `0x4ec20c`, `0x4ec210` | the cells walked |
| `0x4eb1bc`, `0x4eb1c8` | a and b − a (world hits only) |

## 2. The world's half `0x4164f0`

With d = b − a, a cell is left by the face whose plane the ray meets first. Face k (0..5: −x, +x, −y, +y, −z, +z) is
a candidate when the ray heads out of it (d along its axis negative for the − faces, positive for the + faces) and a
is not beyond it; its exit is the fraction num / den with num = bbox[k] − a (− faces) or a − bbox[k] (+ faces) and
den = ±d, both ≤ 0, compared by cross products. The candidate faces are found once in the first cell and kept for
every cell after. When num < den (the fraction is above 1) b is in this cell.

In each cell, each polygon not yet stamped in this call (poly `+4`, the stamp `0x4ec268`) is stamped, then skipped
when a is behind it (s = −(n·a + d) > 0), the ray heads away from it (e = n·d > 0), or b is in front of it too (s ≤ e).
A polygon whose plane the ray meets past the cell's way out (den s > num e + 0.1) is unstamped, so that a later cell
tests it again. Otherwise the point is tested against its edges (`0x4177f0`: for each edge from the last vertex round,
((v[k−1] − a) × (v[k] − a)) · d must not be positive), and a hit becomes the new limit (num = s, den = e) and the
result 2.

When a cell ends with no hit and b beyond it, the ray goes through the face's link (`+0x10` + 4k): a cell ~link, a
subtree of the cell's nodes (`0x419bd0` at the point where the ray leaves), or none (`0x80000000`: out of the world,
type 0). The exits are found again in the new cell, over the same faces.

## 3. An object's half, slot `0x24` (`0x439210`)

An object is skipped when it is detached (`+0x1c` = −1), already tested in this call (`+0x20`), faded out (`+8` bit
0x40), has no press nodes, or its pose's phase bit (`+0xfc`) is not in the ref's mask (as the floor's `0x438bd0`). It is
posed first if its pose is stale (`+0x64`). Then for each press node whose `N+4` lacks bit 8, and whose mesh mask
`N+0x20` meets the object's `+0x150` (or with `+0x110` set; not modelled by the port, as for the floor):

- with a uniform scale (`+0x58` = `+0x5c` = `+0x60`), the node is out of reach when the ray's line misses the sphere of
  radius `N+0x5c` × scale about the node's origin, or meets it only before a or only past b;
- a and b go into the node's frame (`0x4a9e60`: the transposed rotation over the scale squared for a uniform scale,
  the full inverse otherwise);
- a polygon (`N+0x40`, `N+0x34` of them: `+4` vertices, `+8` plane, `+0x18` the point indices) that a is behind counts
  toward "a inside"; one that b is in front of is skipped; the others are hit when every edge, from vertex 0 round,
  sees b − a on the positive side (((v[k] − a) × (v[k+1] − a)) · (b − a) > 0, in the node's frame) at the fraction
  −(n·a + d) / (n·(b − a)). It is kept when no hit of type 2 or 3 came before or when it is nearer. Its plane is taken
  to world space: the normal through the node's matrix, normalized, d from vertex 0;
- a node with a behind every one of its polygons holds a: type 3, fraction 0, polygon 0 (`0x4398e1`). It does not
  write the plane `0x4ec1e0`, which keeps the plane of the last hit any query wrote: the world's halves of the ray
  and of the floor query write it only on a hit (`0x41695c`, `0x416cf9`), and `0x414b10` sets (0, 1, 0, 0) at the
  load. The ground test reads it as the floor's normal, so a ray that starts inside a cloud's box keeps her contact's
  normal and puts her feet at the ray's start, 43 higher each frame until she is out (step 182). The port keeps it
  in `World.qplane` (`ray_test`, `floor_query`).

## 4. Callers seen

| caller | function | ray |
|---|---|---|
| `0x44c9bf` | the frame's camera feed `0x44bc40` | every frame: from the eye pushed back 50 to 100 above her feet; it holds the object hit (FADE.md §2). Ported in step 172 |
| `0x4519ff` | her slot 4 `0x451870` | twice a frame (her decal target) |
| `0x4b725a` | the ground test `0x4b7210` (PLAYER_MOVE.md §8) | from 43 along her floor's normal to 2.2 below her feet |
| `0x4b7b5f` | the sweep `0x4b7490` (PLAYER_MOVE.md §8) | the head check |
| `0x483180` | tool 2's use (TOOLS.md §8) | from 25 above her feet to 100 ahead |
| `0x45f990` | the box's fall, via `0x4b7210` with n = (0, −1, 0) | from its centre to 52.2 above it |

The others (`0x40fd00`, `0x411570`, `0x412270`, `0x4122e0`, `0x4130b0`, `0x45ad70`, `0x45b690`, `0x45fdf0`,
`0x465830`, `0x46ca10`, `0x4b04c0`) were not seen in these runs. `0x415f20(a, dir, cell)` is the same walk along a
half line (`0x416000`, the objects' slot `0x28`); the port stands in for it with the ray to a + 100000 dir.

## 5. Checked

`tools/raycmp.py LEVEL` breaks on the ray's entry (a, b, the return address) and on its exit `0x4164e9` (the globals),
then `--view LEVEL --ray-replay ORIG --anim-log FILE` casts each of those rays again at the tick of its VM time and
writes both results. 8 s each (2026-12-06):

| level | rays | the same type (and object) | fraction / normal of the same hits |
|---|---|---|---|
| Level_01 | 5415 | 5415 (0: 1212, 3: 4203) | within 0.00001 / 0.0000 |
| Level_03 | 4972 | 4970 (0: 2797, 2: 1587, 3: 588) | within 0.049 / 0.006 |
| Level_07 | 5157 | 5156 (0: 2064, 2: 3093) | within 0.00001 / 0.0000 |
| Garden | 5197 | 5197 (0: 2082, 2: 3115) | within 0.00002 / 0.0000 |

The three that differ, and Level_03's larger gaps, are where the objects stand, not the ray: Level_03's instance 1165
moves (the original hit it at 2.65 s, the viewer's had moved off), and Level_07's first ray comes before the viewer's
first frame. Her ground test casts the ray since step 104 (PLAYER_MOVE.md §8.3), and both halves are in `float` in
the original's order (PLAYER_MOVE.md §8.5). The head check is ported in `player_sweep`
(step 189); the camera's rays are not.
