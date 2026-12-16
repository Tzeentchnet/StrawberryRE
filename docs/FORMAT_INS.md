# File format `.ins` (level models and instances)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). Read by `Strawberry.exe` at `0x41c700`
(`LoadIns(stream, hsmPath)`), called from the level geometry constructor `0x41e500`, which opens `<lvl>.mb2`,
`<lvl>.ins`, `<lvl>.hsm` and `<lvl>.col` in that order. Parser: `tools/insparse.py`. **All 16 level files are read
byte-exact to EOF** (2026-12-03).

The format is Woody Woodpecker's (WoodyRE `docs/FORMAT_INS.md`) with three changes: the node record has three more
fields, the 16-byte triangle list is replaced by groups of UV triangles, and the top 4 bits of an instance id are split
off. This document gives the whole layout. Sections marked *Woody* are unchanged from WoodyRE, which has more on the
engine side (pose evaluation, rotation convention, volume tests).

Conventions: little-endian, all counts `u32`, `f32` = IEEE single, `vec3` = 3 × f32. Node indices are 1-based: node 0
is the model's root (not stored), node `k` is element `k−1` of the node array, −1 = none.

## 1. File

```
u32  nslots          object table size, == nobj in the code header (passed to 0x414a70)
u32  nmodels
nmodels × MODEL      §2
u32  ncameras
ncameras × CAMERA    §5
u32  trailer         always 0; read, unused
```

After the `.ins`, when the `.hsm` option is on (`[0x4ec378]+0x494` and `+0x29`) and `<lvl>.hsm` exists, the `.hsm`
is read per model by `0x41eae0`/`0x41eea0` ("%s file corrupted"): see [FORMAT_HSM.md](FORMAT_HSM.md).

## 2. MODEL (engine object 0x2474 bytes, ctor `0x43f600`) — *Woody*

| Field | Engine | Meaning |
|---|---|---|
| u32 `B` | `S+0x60 = B−1`, `S+0x64` = node array (0x90 bytes/node) | nodes including the root |
| u32 `A` | `S+8` | animations |
| u32 | `S+0x10` | polygons (== §2.4 total) |
| u32 | `S+0x18` | points (== §2.3 count); the level's largest is kept in `0x4efd84` |
| A × {u32 nframes, u32 duration} | `S+0xc` | duration in 1/4096 s |
| u32 | `S+0x68` | first top-level node |
| u32 | `S+0x20` | bounding-box node (`B` when there is none) |
| u32 n, n × u32 | `S+0x4c/0x50` | marker nodes (kind 0x20) |
| u32 n, n × u32 | `S+0x24/0x28` | light nodes (kind 0x40) |
| u32 n, n × u32 | `S+0x44/0x48` | volume nodes (kind 0x08) |
| u32 n, n × u32 | `S+0x34/0x38` | hull nodes (kind 0x04) |
| u32 n, n × u32 | `S+0x3c/0x40` | helper nodes (kind 0x10) |
| u32 `npress` | `S+0x54` | press (collision) nodes (kind 0x01) |
| u32 `ncol` | `S+0x5c` | collision ids per instance |
| npress × u32 | `S+0x58` | press node list |
| u32 n, n × u32 | `S+0x2c/0x30` | mesh nodes (kind 0x00) |
| (B−1) × NODE | | §2.1 |
| EXTRA LISTS | | §2.2 |
| POINTS | | §2.3 |
| POLYGONS | | §2.4 |
| UV TRIANGLES | | §2.5 (new) |
| INSTANCES | | §3 |

Node kinds in the data, all 16 levels: mesh 12,002, hull 2,689, bbox 731, press 525, marker 1,007, volume 64. No light
or helper node occurs, though the loader still reads them.

### 2.1 NODE (engine 0x90 bytes)

| Field | Engine | Meaning |
|---|---|---|
| u32 `id` | `N+0x24` | **new.** Usually the node's index; consecutive nodes can share it (1,026 times), e.g. 2–4 copies of the same mesh under one parent |
| u32 `flags` | `N+0` | bits 0–7 kind, 8–15 type code, 16–31 sub-index (*Woody*) |
| 4 × u32 `head` | `N+4..0x10` | **new.** Nearly always `{1, 1, mask, 0}`; `mask` always has exactly one bit set (1, 2, 4, … 0x80000000). `N+0x14..0x20` are zeroed by the loader; at run time `N+0x1c` holds the node's `N+0xc` ORed with those of all its ancestors (read in the original; its setter was not found), whose bits the pose blender's layers test ([DIALOG.md](DIALOG.md) §3.2). `0x4372c0` (mask, out, index) picks the index-th marker node whose `N+8` holds the mask and returns its points in the world; the teleport 311 takes her facing from the first with mask 1 ([PLAYER_MOVE.md](PLAYER_MOVE.md) §4) |
| var | | light (kind 0x40): f32 intensity (× const `0x4bb288`), u32 `0x00RRGGBB` (to a temporary list, copied per instance as 16 bytes at `inst+0x88`), u32 extra |
| | | helper (0x10): f32 → `N+0x3c`, f32 → `N+0x38` (both stored as 1/x), u32 mode → `N+0x34` |
| | | anything else (marker included): u32 `npolys` → `N+0x34` |
| u32 `npoints` | `N+0x44` | points of this node (contiguous in the model's point list, from `N+0x48`, the sum of the counts before it) |
| vec3 `pivot` | (stack) | subtracted from the node's points at load |
| 3 × u32 `tail` | `N+0x50..0x58` | **new.** Floats: the node's joint position in model space in the bind pose (bind rotations are identity), used by the mocap pose for nodes without position keys ([FORMAT_ANI.md](FORMAT_ANI.md) §4). Equal to `pivot` on 15 % of the nodes |
| u32 a, b, c | | track pool: `a` dwords of position frames, `b` dwords of rotation frames, `c` bytes of events |
| pool | `N+0x7c` | only if a+b+c ≠ 0: `(a + b + c/4)` dwords |
| A × {off, cnt} | `N+0x70` | only if a ≠ 0: position frames {t, x, y, z} |
| A × {off, cnt} | `N+0x74` | only if b ≠ 0: rotation frames {t, qx, qy, qz, qw}; offsets relative to the rotation section |
| A × {off, cnt} | `N+0x78` | only if c ≠ 0: events |
| i32 | `N+0x80` | first child |
| i32 | `N+0x84` | next sibling |

The pool is the same as Woody's on disk, but the loader rewrites rotations: each 20-byte frame becomes a 12-byte
runtime frame (`0x43f8e0`), so the pool is allocated as `a + 3·(b/5) + c/4` dwords and the rotation offsets become
`off/5·3 + a`. Woody's 3-dword dummy-node rotation frames do not exist here: every rotation frame is 5 dwords, and `b` is
a multiple of 5 in all files. No node has events (`c = 0` everywhere). `N+0x88 = −1`, `N+0x8c = 0`.

### 2.2 EXTRA LISTS — *Woody*

Count = hull nodes + 1 if the model has mesh, hull or press nodes. Each: `u32 node, u32 n, n × u32`. The loader's
error for a bad entry names them: "Error while loading optimisation/shadow mesh of master mesh %d". Stored at the
node's `+0x8c` (the node is 1-based). *2026-12-12:* a hull node's list has one entry per edge of its polygons in
order (edge e of a polygon from its vertex e to e + 1): the polygon on the other side of that edge, which the shadow
volumes read to find the outline (`0x428e90`, [RENDER_STATES.md](RENDER_STATES.md) §4.1). `src/level/ins.c` keeps
the lists (`InsNode.adj`) and the hull nodes' polygons (as the press nodes', `InsNode.poly`).

### 2.3 POINTS — *Woody*

```
u32 n
n × vec3 position     made relative to the node's pivot
n × vec3 normal       normalised at load
n × vec3 colour       0..255
```

Engine points are 0x24 bytes (`S+0x1c`). A press node with 64 or more points logs "Too many vertex in a collision mesh
(n°%d): max is 63."

### 2.4 POLYGONS — *Woody*

```
u32 npolys_total, u32 nindices_total
for each node with (flags & 0x70) == 0, in node order, npolys ×:
    u32 material, u32 flags, u32 nverts, nverts × u32 index (into the model's point list)
```

A press-node face with more than 16 vertices logs an error. Strawberry's materials come from the `.mat` file, not a
`.tex` (open, with `.mat`).

### 2.5 UV TRIANGLES (new; replaces Woody's 16-byte triangle list)

```
u32 ngroups, u32 ntris          ntris = sum of the groups' counts
u32 nkept_groups, u32 nkept_tris   the same, over the groups with keep ≠ 0
ngroups × {
    u32 material                bit 31 set: no material entry (checked against the level material table 0x50c584)
    u32 field4                  1 in most groups, else a power of two or 0xFFFFFFFF
    u32 keep
    u32 n
    n × { u32 i0, i1, i2; 6 × f32 uv }     36 bytes
}
```

Engine side: a 0xa4-byte object at `S+0x6c` (ctor `0x41eab0`) with the group count, 20-byte group headers and 32-byte
triangles (3 × u16 index, pad, 24 bytes of UVs). Which groups it keeps depends on the `.hsm` option:

- option off, or no `.hsm`: every group;
- option on and the `.hsm` exists: only groups with `keep ≠ 0` (the others are skipped, 36 bytes each), or none at all
  when `nkept_groups = 0`.

The file size does not depend on the branch. In the data, `keep` is 0 or 2, and only 7 of 2,208 groups have it set.
Each is a 2-triangle quad: the Garden's models 7 and 8, Level_01's 14, 31, 32 and 45, Level_08's 8. Type 220's
class reads those of Level_01's model 14 and Level_08's model 8 on the CPU ([SWAY.md](SWAY.md) §3; on the Garden
type 220 is the base object, and Level_01's 31, 32 and 45 are not type 220). `src/level/ins.c` keeps the kept
groups (`InsModel.group`) with their model's points and colours (`InsModel.vpt`).

Each material used by a group whose texture has more than one frame is added once to a per-instance list of
animated materials (`inst+0x120/0x124`, 16 bytes each; the stamp at `material+0x134` against `0x50c56c`). Polygons do
not add any. What the entries hold and who sets them: [FACE.md](FACE.md) §1.

## 3. INSTANCES (engine object 0x160 bytes, ctor `0x4345b0`)

```
u32 ninstances                  -> S+0; up to 0x7ff are created before the loop, more one at a time
per instance:
    u32   unk0                  read, unused (0 in all files)
    TRAJ  trajectory            §4 -> inst+0x8c
    vec3  position              -> inst+0xc
    4×f32 quaternion x,y,z,w    negated x,y,z, normalised, -> 3×3 matrix at inst+0x34..0x54
    3×f32 scale                 -> inst+0x58..0x60 (1.0 on most instances; 1,700 are not uniform)
    u32   id                    bits 0–27 -> inst+4; bits 28–31 -> inst+0xe8 (0 in all files)
                                level object table [0x4eb1b8]+0x40 [id & 0xffffff] = inst
    (nvol + ncol) × u32         -> inst+0x84: 0x03000000 | volume, then 0x07000000 | collision
```

The loader then sets `inst+0x14c = S`, `inst+8 = (flags & 0xc1) | 1`, looks up the world cell (`0x413a50`, "An object
outside the world").

**The rotation** (`0x41e04a`). The file's x, y, z are stored negated, then negated back: R is built from the file's
own (x, y, z, w). With s = 2 / (((w² + z²) + y²) + x²), or 1 for 0, the products are wx = w·(s x), wy = w·(s y),
wz = w·(s z), xx = (s x)·x, xy = (s y)·x, xz = (s z)·x, yy = (s y)·y, yz = (s z)·y and zz = (s z)·z. The
columns at `+0x34`, `+0x40` and `+0x4c` are then (1 − (zz + yy), xy + wz, xz − wy), (xy − wz, 1 − (zz + xx), yz + wx)
and (xz + wy, yz − wx, 1 − (yy + xx)). The quaternions need not be unit length: Level_01's 2458 is (1.4142135, 0, 0,
−1.4142135). The x87 runs at 24-bit precision there, as Direct3D leaves it, so every operation rounds to a float,
and a right angle comes out exact: 2458's columns are (1, 0, 0), (0, 0, −1) and (0, 1, 0) in the original
(movecmp's ONM line). At 53 bits that would give 5.96e-8 and −0.99999994. The viewer's `instance_rows` follows this
in floats (2026-12-11).

## 4. Trajectory (`0x41c610`, 0x18 bytes) — *Woody*

```
u32 n                 0 -> no trajectory
n × { u32 unk, f32 x, y, z }   -> T+0x14
u32 closed            -> bit 16 of T+0
```

The `WAY_2D` objects (type 5) use their instance's trajectory as the path the player walks along: a Catmull-Rom
curve through the points, in world coordinates as stored ([PLAYER_MOVE.md](PLAYER_MOVE.md) §2). MG_02 has 9
trajectories, 2 to 29 points; a Way needs at least 8 for the query to find a segment. `src/level/ins.c` keeps them
(`InsInstance.traj`), along with the press nodes' polygons and points (the floor, PLAYER_MOVE.md §5.1) and the marker
list.

### 4.1 The path follower `0x43fe40`

Any other instance with a trajectory can move along it: the moving platforms, such as Level_01's cloud lift before
the first gate. The scripts start them (Level_01 30 messages, Level_03 14, Level_04 8, Level_05 8, Level_07 2,
Level_08 57). The trajectory's runtime record (0x18 bytes, at `+0x8c`):

| field | what |
|---|---|
| T+0 | low 16 bits the point count; 0x10000 closed (not read here); 0x20000 running, 0x40000 paused, 0x80000 from the last point, 0x100000 looping, 0x200000 there and back, 0x400000 / 0x800000 facing (message 13) |
| T+4 | the game clock `[0x50d174]+0x20` at the start |
| T+8 | the time to run the path once |
| T+0xc | the time run at a pause |
| T+0x10 | the length: the segments' sum, in order (`0x43fcf0`, at the load, which also clears bits 17, 18 and 21..23) |
| T+0x14 | the points, 16 bytes each (unk, x, y, z) |

**The messages**, in the base handler `0x43a7d0` (only for an instance with a trajectory):

| message | function | what |
|---|---|---|
| 10 [obj, dir, time] | `0x43fd60` | runs it once: 0x80000 = dir ≠ 1, bits 0x80000..0x200000 cleared first; T+8 = time × 0.01 (`0x4bb248`), T+4 = now |
| 11 [obj, dir, time, pp] | `0x43fda0` | the same, looping, there and back when pp = 1; T+0xc = now too |
| 12 [obj] | `0x43fdf0` | a running path pauses: 0x40000, T+0xc = now − T+4 |
| 13 [obj, a, b] | `0x4402a0` | the facing bits (no script sends it) |
| 17 [obj] | `0x43fe20` | a paused one runs on: T+4 = now − T+0xc |

After 10 and 11 the handler puts `+0xc` at the path's first point, or its last when reversed, and re-cells the
object there (`0x413ab0(0)`).

**The follower** `0x43fe40` runs from the clock `0x4438a0` (`0x4438d8`) whenever it poses an instance with a
trajectory. It sets `+8` bit 0x20, so the object is on the dynamic list and the clock no longer relinks it. While the
path runs:

1. t = now − T+4. Not looping and t ≥ T+8: the path stops (0x20000 cleared) and frac = 1. Otherwise q = t / T+8,
   frac = q − floor(q) (below 0: 1 − frac, the floor + 1); with 0x200000 an odd floor turns the way round.
2. d = frac × T+0x10. From the first point (from the last when reversed) it sums the segments' lengths until d is not
   beyond the sum; there `+0xc` = the segment's start + its unit vector × (d less the segments before). All in floats
   (x87 at 24 bits). A d past the sum leaves `+0xc` as it was.
3. With 0x400000 it turns the object to face along the segment (not ported).

The floor, walls and ray queries call slot 3 when `+0x64` is not this frame's, so a platform is moved before she
tests it. So does the platform motion `0x4b6ac0` (her contact carried by its press node's pose, through `0x438490`):
she rides a platform that moves along its path sideways as well as up and down.

**A soft press with a path** (message 122 [inst, 3] too: Level_01's leaf 0x48, which volume 426 starts when she
lands on it, Level_03's 0x19, 0x9a, 0x188, 0x189). `+0xc` is one field that both write: the soft tick
([SOFT_PRESS.md](SOFT_PRESS.md) §4, `0x4b32b6`) from its body, and the follower before each pose. The follower's
comes last before every pose, so the object is posed, drawn, carried and tested at the path's point with the body's
matrix; the body itself never reads `+0xc` (its step reads only the trajectory test `0x4b4ba5`) and stays at its
home, so its sinking is lost from the translation and only its tilt shows. Once the path has stopped, the next soft
tick puts the body's position back.

**The port** (`src/view.c`): `traj_msg` (10, 11, 12, 17) and `traj_step` in `obj_clock`. `traj_fresh` runs the clock
for a stale instance with a path in `inst_floor`, `inst_wall`, `inst_ray` and the platform motion (`plat_store`,
`plat_motion`, `plat_normal`; since step 142). A soft press's follower position is `Obj.tj_own`: `obj_base` takes the
body's matrix with the path's translation until a soft tick after the path stopped. `--anim-log` gains TRAJ (each message)
and TRAJF (each pose of a running path) lines. Checked (step 136): `out/b135/ttr.py` traces the original's follower.
Under its frames (`out/b135/tpair.py`) Level_01's lift 0x6e6 is bit-exact in 1,661 of 1,662 poses over 20 s; the one
left is the first frame's quarter tick. On Level_05 the message starts (dir, time) equal the original's.

## 5. CAMERA (engine object 0x30 bytes, vtable `0x4bbeb8`)

```
vec3 position         -> cam+0xc
u32  id               slot in the same object table as the instances
TRAJ trajectory       read, then freed with "Polyligne non utilisee sur Camera (instance 0x%x)"
```

Cameras never keep a path in Strawberry (Woody switched to a path camera class). The scripts name these points as
instances: Garden's message 521 [0, 625] puts the camera at one ([CAMERA.md](CAMERA.md) §3). `src/level/ins.c` keeps
their positions and ids (`Ins.camera`).

## 6. Cross-check with the `code` files

`python tools/insparse.py` plus the code header (docs/VM.md §1), all 16 levels:

- `nslots == nobj` everywhere. The instances and cameras fill every slot but one without duplicates; that slot is the
  level's `.lit` light, so on all 16 levels the three together use slots `0..nobj−1` exactly once
  ([FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §3.3). LvlMenu and MG_04 have no light and no free slot. *(Corrected
  2026-12-03: an earlier version said slots 1..nobj−1, with slot 0 used only in LvlMenu and MG_04.)*
- Volume ids are `0..n−1` with no gaps, and so are collision ids. They match the code header's `nvol` and `ncol` on 11
  levels. In 5 levels the code has more volumes than the `.ins` (Level_04 598/583, Level_05 455/431, Level_06 812/789,
  Level_08 1012/1011, MG_02 28/27), and Level_06 has 48 collisions against 45. WoodyRE found the same in 6 Woody
  levels. Those volumes may be defined elsewhere (`.col`?) or nowhere.

## 7. Open points

1. *Partly answered:* node `id` (`N+0x24`) is the index of the node's name in the `.mb2` ([FORMAT_MB2.md](FORMAT_MB2.md)).
   The ids are exactly `1 … count − 1` on all 16 levels. The duplicate ids are several collision hulls of one bone
   (`@R_Ankle` × 4), not alternative meshes. `tail` (`N+0x50..0x58`) is the bind-pose joint position ([FORMAT_ANI.md](FORMAT_ANI.md) §4). Still open: `head`
   (`N+4..0x10`, the one-bit mask).
2. UV group `field4` and `keep`. The group material indexes the `.mat` table ([FORMAT_MAT.md](FORMAT_MAT.md));
   `0xFFFFFFFF` = no material. The `.hsm` (FORMAT_HSM.md §5) holds every group, `keep` ones included, as GPU
   batches with the same `field4` and material, some of them doubled with back faces.
3. The extra volumes and collisions in the code headers (§6).
4. Light and helper nodes do not occur; their fields are taken from the loader only.

## 8. Node animation and the skin palette

Ported to C in `src/level/anim.c` (2026-12-04); `tools/skincmp.py` checks it against the original. The base
instance class is Woody's (WoodyRE `docs/INSTANCE.md` §1); this section gives what Strawberry changes and what
the skinned draw needs.

**Clock** (`0x443xxx`, called with the model's node array, its first top node `S+0x68`, the instance's world matrix,
the frame and the animation id). Fields of the instance (ctor `0x4345b0`): `+0xc4` speed, `+0xc8` base speed, `+0xcc`
start time, `+0xd0` position in seconds, `+0xd4..+0xe0` the animation and its queue (−1 = empty), `+0xc0` "a pass
ended". The length of animation `a` is `duration / 4096` s (`GetAnimDuration` `0x435920`; mocap ids ≥ 1000 take the
`.ani` clip's). Phase, wrap and queue are Woody's. The frame handed to the pose is `nframes × phase` for `.ins`
animations, and the time in seconds for mocap ids (`0x43de80` → `0x43e730`, [FORMAT_ANI.md](FORMAT_ANI.md) §4).
Before the phase, a running clip (speed not 0) whose start is later than the clock (`[0x50d174]+0x20`) starts a
frame's dt (`+0x28`) before it (`0x443986`). The wrap that follows adds the whole passes to the start for a phase
below 0 as for one above 1, which is right for a backward clip only; without that guard a forward clip with a start
ahead of the clock moves it further ahead on each frame until it overflows (the port lacked it until 2026-12-10:
MG_01's and MG_06's ride clip, started at 0.01 and clocked at 0, had an infinite start from 0.42 s and her markers
gave the wake NaN).

**PlayAnim messages** (instance handler `0x43a7d0`, vtable `0x4bc270` slot 15; arg 0 is the instance): the ids are
Woody's 1–5, with 7 and 8 in place of Woody's 12 and 13 (wait for `+0xc0`, then as 3 and 4). One change: message 1
(a still frame at `flag/1000`) takes the length of the **new** animation, where Woody took the old one's. Message 1 then
runs the root-motion "ComputeBase" `0x4373e0` for instances without `+8` bit 0x20 (not ported). Ids outside
`0 … nanim − 1` (or past the `.ani` clips for ids ≥ 1000) log "L'anim %d n'existe pas dans cet objet...".

**Pose walk** (`0x43e1c0`, for ids below 1000). It is Woody's parent-relative walk (`local × parent` in the engine's
row-vector terms) with these differences:

- a node whose `.mb2` name starts with `~` writes no matrix and passes its parent's on to its children; a kind 0x80
  node is skipped with its subtree;
- the key samplers `0x43ec80` (position, a lerp) and `0x43f1d0` (rotation) pick the first key at or after the frame and
  the one before it; outside the keys they hold the end key. The rotation is interpolated like the mocap's (a lerp
  above |dot| 0.999, else a slerp on the shorter arc; FORMAT_ANI.md §3.2), not like Woody's long-way slerp. The local
  rotation is built from the key with x, y, z negated (`0x43e3fb`);
- a node with no position key takes `tail − tail(ancestor)` as its translation, where `ancestor` is the nearest parent
  not named `~`. Nodes named with a leading 0xa4 (the "¤OptiObjet" helpers) and nodes without such an ancestor don't
  get this. With neither key nor that offset the node keeps its parent's matrix;
- with `N+4` bit 0x800 the frame snaps to the later key when the two keys around it are under 25 frames apart and
  more than 200 units apart (`0x43edb0`, a camera cut);
- `0x43efd0` (event tracks) can mark a node: it keeps its local matrix without the parent's (the identity when it
  has no key) and its children are not walked. No node has events.

**Skin palette.** Each `.hsm` pack is drawn with bone `k` = `pose(node[k]) · translate(−tail(node[k]))`, with the
instance's world matrix in the pose. That is how the mocap clips skin in Blender (FORMAT_ANI.md §4), and the original's
uploads confirm it. The shim lists the c17.. constants of every skinned draw of a shot frame. On every prop drawn in
the shots of Garden (54 pack × instance pairs), Level_02 (Strawberry's ship, 6 packs of up to 16 bones) and Level_07
(a rotating planet at frame 821 of its loop), this formula equals the original's palette within 0.001 at the best
fitting frame. Without the `translate(−tail)` the ship's bones are 555–1944 units off. The player is left out here:
the game moves her and she plays mocap clips ([FORMAT_ANI.md](FORMAT_ANI.md) §8).

`StrawberryRE.exe --view` runs the level's code in the C VM for as long as it is open (`--time S` first runs S
seconds of it) and plays the animations its messages start. `--skin-dump FILE` writes each instance's animation,
frame and palette, and `tools/skincmp.py LEVEL --view FILE` recomputes them: within 0.08 units (float rounding) on
Garden, Level_02, Level_06, Level_07, MG_01 and MG_03.

## 9. Objects in the world: attach, list, cull

Ported to C in `src/view.c` (2026-12-04); `tools/shotcmp.py` compares it with the original at its shot frame. Every
`.ins` slot has an object in `[0x4eb1b8]+0x40` (the instance, or the class object SetTypeInstance made of it,
[VM.md](VM.md) §8). Which of them can draw in a frame is decided in three steps.

**Attach.** Each sector of the `.gel` keeps a list of objects at `sector+0x44`, linked through `+0x28`, with new
objects pushed at the head. Attach `0x413a50(p)` acts only on a detached object (`+0x1c == -1`). It sets `+0x1c` to
the sector under p (`0x414370`, p NULL = the position `+0xc`) and `+0x18` to the floor group there (`0x416d90(p, -1)`).
A position outside every sector leaves it detached ("An object outside the world"). Detach `0x413b10` unlinks it and
sets `+0x1c = +0x18 = -1`; re-cell `0x413ab0` is a detach and then an attach. The loader attaches every instance in
file order (`0x41e27e`). SetTypeInstance's common tail (`0x4061c4`, `0x40621d`) detaches the instance and attaches the
new object, so a typed object moves to the head of its list.

Objects then leave the world (or come back) through messages:

| id | args | handler | effect |
|---|---|---|---|
| 30 | inst, on | `0x43af26` | attach (on ≠ 0) or detach; Woody's 6 |
| 1180 | inst, mask | `0x44ad62` | detach unless `mask & (1 << difficulty)`; the difficulty is `[[0x534cf0]+0x3f4]`, 0..4. SENDNOW 1181 [var] reads it |
| 1111 | inst, a, other | `0x44acad` → `0x455b20` | other becomes inst's replacement (table `0x534d48`) and is detached; 1110 [inst, a] detaches nothing |
| 332 | player, obj | `0x4543e1` | one of the player's 5 friends (`+0xb8c`); `0x451ba0` detaches them all when her character is chosen |
| 333, 334 | player, obj | `0x454333`, `0x454369` | she carries obj (`+0xc10`, `+0xc00`), detached, `+8` bit 0x20 |
| 495 | player, kind 0..3, obj | `0x454904` | one of her four tools, detached by `0x48a2c0`/`0x48aa40`/`0x489840`/`0x489860`; she re-cells it at her hand every tick |
| 302 | types 100–102, 44, obj, n | `0x4626e0` (`0x4627ca`) | the owner carries obj (`+0x300`), detached; sub-ids 40..50 set other state |
| 372 | type 110, i, obj | `0x45c7c0` (`0x45c846`) | obj becomes card i (`+0x16c`), detached; 373 [owner, i, t] shows card i in front of the camera |
| 425 | type 321, bird, load | `0x456ef0` → `0x457490` | bird and load come back, re-celled (`0x413ab0`) along their flight at the camera each tick, and are detached when the load splashes ([SPLATBIRD.md](SPLATBIRD.md)) |
| 426 | type 321, obj | `0x456ef0` (`0x456f39`) | obj goes to `+0x180` with `+8` bit 0x20, detached |
| 473 | type 27, obj | `0x46dd70` | obj joins the owner's list (`+0x184`); its slot 33 runs, which for the classes of `0x466430` is the detach `0x466410` |
| 1200 | inst, type | `0x404ea0` | the new object is detached and attached afresh |

The handlers of 332..495 belong to the player class (`0x454230`), and those of 302, 372, 426 and 473 to their owner's
class. The viewer applies a message only when the receiver has that type.

**List.** The second half of `0x4147b0` builds the frame's object list (`gel+0x44`, linked through `+0x2c`). For each
pair of the camera's `.vis` entry whose group is kept from the floor group (`table[G][floor]`), the pair's sector is
walked once per frame (stamp `sector+4` against `[0x4ec21c]`). Its objects are taken in list order when `+0x18 != -1`
and the group of `+0x18` is in the frame's group list, and `+0x20` gets the frame stamp `[0x4eb190]`. Each one is
put at the **head** of the list (`0x41494c`), so the list runs backwards: the last pair's sector first, and each
sector's objects in the reverse of its own list. Then `+0x24` is set to −1 and `+8` bit 0x80 is cleared. The bit is
set again at once if `+8 & 0x20` (`0x414963`: no cull, no pose), else if vtable slot 7, the cull, returns nonzero. The
walk reads an object's next (`+0x28`) before its cull. `Game::Frame` (`0x403000`) builds the list (`0x4030f1` →
`0x4026a0`) after the players' update (`0x4028b0`, her volume query included) and the cameras (`0x4025d0`), and before
the walk `0x402990` that ticks it, so the walk ticks the list of its own frame.

**The cameras in the lists** (step 166). The loader makes an object of each `.ins` camera too (`0x41e36f`: 0x30
bytes, vtable `0x4bbeb8`; `+8` = (`+8` & 0xe3) | 3, its other bits left as the heap had them; `+4` the id, `+0xc` the
position), puts it in the table (`0x41e3cd`) and attaches it (`0x413a50`; "A camera outside the world" when no
sector holds it). So the cameras sit in the sector lists and the frame's list like the instances: Level_01's list at 5
and 46 s holds five (slots 1811, 2286, 2287, 2293, 2294) that the viewer's lacks. They do nothing there. Their slots
are stubs: slot 3 (the tick) `0x402ff0`, 4 and 5 `0x406450`, 6 and 17, 18 `0x42de10` (the empty DebugPrint), 7
(the cull) and 8 `0x472f20` (return 0), 9 and 10 `0x4b7480`, 11 `0x484ec0`, 12 `0x413b60` and 13, 14 `0x413b70`
(return 0), 15 (the messages) `0x4066d0` (returns false); only slot 16 `0x40dd20` gives the position, which message
521 reads ([CAMERA.md](CAMERA.md) §3). Every walk of the frame's list (`0x402990`, `0x402df0`, Game::Frame's slot-5
pass at `0x403207`, the builder `0x41c300`) either calls those stubs or skips the object, its bit 0x80 clear (the cull
returns 0; with the heap's bit 0x20 set the bit is set and the walk calls stubs only); the passes for kind 1 (the
player) skip kind 3; `0x456090`, under App+0x190 bit 0x40, compares pointers. The list's order of the other objects
does not change (each is put at the head). Nothing else adds to the table at run time: its writers are the loader
(instances `0x41e20f`, cameras `0x41e3cd`), the light's loader `0x41fa19` and SetTypeInstance (`0x4061ef`, in
place). The port keeps the cameras out of its lists.

**The sector lists' order.** The loader attaches every instance in file order (`0x41e27e` → `0x413a50`, each at its
sector's head), and SetTypeInstance (message 1200) attaches its object afresh. After that the order changes through
the clock `0x4438a0`:

- **When it runs.** Slot 3 (`0x434950`) and the pickups' slot 20 (`0x464f40`) call it. Both return at once for a
  detached object (`+0x1c` = −1). The clock itself returns when `+0x64` equals the frame count `[[0x50d174]]`, which
  `App::UpdateTime` (`0x402470`) bumps once a frame, so it poses an object at most once a frame.
- **The relink.** When it poses, it ends (`0x44449f`) with `0x413ab0(+0x6c)` unless `+8 & 0x20`. `+0x6c` is the
  translation of the posed matrix of the model's first top-level node (`S+0x68`), or of the first next sibling not of
  kind 0x80. `0x413ab0` detaches the object and attaches it at the head of the sector under that point, with the floor
  group there. So it can also change the object's sector (Level_01's 1117: sector 30 in the original, 26 in the
  viewer before the port), and a point outside every sector leaves it detached.
- **Who poses** (slot 3: `0x434950`, or a class's own that calls it: types 70, 130, 140, 230–232; type 11's
  `0x4701e0` poses without the clock; types 20, 21, 23–26 have the stub `0x402ff0`):
  - her volume query (`0x43cf50`): slot 20 of each object of her cell's refs, then of the dynamic list. The base
    `0x437fd0` calls slot 3 when the pose is stale, and the pickups' `0x464f40` calls the clock itself;
  - an NPC's volume test (slot 19 `0x437df0`): slot 3 of each object of its cell's refs;
  - the list's cull. The base cull `0x435590` poses a model with neither mesh nor hull nodes when stale and passes
    it; the others it poses (`0x435897`) only when the frustum and distance tests pass, and an object whose sphere is
    kept (`+0xac` = 1, §9.1) is not posed for its sphere either. The sphere
    cull `0x466430` calls slot 3 (`0x4664dd`) when the sphere is in view and the model has mesh or hull nodes, and
    again at its end (`0x4665d3`, as `0x435897`) when the frustum and distance tests passed and the object was not
    posed in this frame: so the blowers (type 170, a model with no mesh) are posed and relinked while in view
    (step 174; the port posed them never);
  - the walk's second loop: slot 3 of each listed object whose cull passed (`+8 & 0x80`), in the list's order.
- **What it does to the order.** Objects posed in the cull's walk go to their sector's head in the sector's order, so
  they reverse it every frame; their order on the list depends on how many frames the original has drawn. Objects
  posed in the list's order (the walk) keep it. The objects her query poses come out in the reverse of her cell's
  ref order whatever the order before.
- **Bit 0x20.** The original's object tables at the shots have it on every attached object of types 1, 100–102, 111,
  130 and 270, on the instances with a trajectory (`0x43fe40`, from the clock), on what the classes carry and on her
  tools (re-celled at her hand). Those are neither culled nor relinked.
- **Her own draw.** Her bit 0x20 skips the clock's relink, but her update re-cells her once a frame (`0x4537c0`,
  from `0x451e10` at `0x452326` or `0x45366a`, and from the ride's frame at `0x47ee45`): `+0xc` gets her feet and
  `0x413ab0` relinks her at (x, 43 + y, z), before her tools' controllers. The list holds her only while that sector
  is in view (the port before step 171 re-celled her never). The list does not draw her: Game::Frame's `0x402d90`
  (`0x403106`) calls slot 3 with 4 for each player's bodies (`0x452ee0`) every frame, and the render loop `0x402df0`
  skips the listed objects whose slot 8 has kind 1. Slot 3 `0x434950` draws nothing for a detached object (`+0x1c` =
  −1). The port drew her only when listed, so she vanished away from her start (a playtester's report on 0.3.1, step
  138); `draw_models` now adds her whenever she is attached.

Traced (`0x413ab0`, `0x4438a0` and the walk's slot 6 call `0x4029b6` with the callers, Level_01 at 46 s with her feet
moved onto seed 2181): in the frame of the move her query poses seeds 2182, 2181, 1129 and 1095 through `0x464f80`,
each relinked from `0x444509`, and the same frame's walk ticks them in that order and throws their sparkles 2182
first. Between 20 and 22 s, with her elsewhere, nothing poses or relinks them. `tools/pickfxcmp.py --list-at` logs
the whole list on both sides (OLIST).

**In the viewer** (2026-12-09, `obj_clock` in `src/view.c`). `World.pose_gen` is the frame count and `Obj.pgen` the
object's `+0x64`. `obj_clock` poses and relinks as above, called from the list's cull (`obj_list`; `--time` ticks now
run it with camera 0's view at 640 × 480), the walk's second loop (`walk_pose`), her query and the NPCs' slot 19. The
objects the viewer's classes clock themselves (her, the NPCs) count as posed in their frame; an object already posed
is drawn from its clock's last state (`anim_held`). A tick runs in `Game::Frame`'s order (VM.md §5), so the walk
ticks, in the list's order, the list built after her query in the same tick. Checked against the original:

- Level_01, her feet moved onto seed 2181 at 46 s: the four throws come in the original's order (2182, 2181, 1129,
  1095; before 2181, 2182, 1095, 1129);
- Level_07: the NPCs' volume events at 0.10 and 3.38 s come in the original's order (NPC.md §5.3);
- MG_03's first frame: seeds 834, 835, 833, 832, 831, 830 in the original's order (before 830 up to 835);
- `tools/shotcmp.py --view-only` on the 10 saved shots: the objects whose sector or floor group differs from the
  original's go from 49 to 38 (Garden's 158, Level_01's 1117, Level_02's 1596 and 1597, Level_03's 1172 and 1178,
  Level_07's 942, 963, 967 and 1227, MG_05's 30 now agree; Level_01's 1494 now differs). The cull's agreement is
  unchanged.

Not done: bit 0x20 is approximated by type (above), and the order of the objects posed in the cull's walk, which
flips every frame, depends on how many frames the original draws.

**Cull** (slot 7, per viewport):

- *Base class* `0x435590` (instances and most classes). A model with neither mesh nodes (`S+0x2c`) nor hull nodes
  (`S+0x34`) passes. Otherwise the object is posed (slot 3) and the 8 points of the bbox node (`S+0x20`, relative to its
  pivot) go through the posed matrix. The centre is their mean and the radius the distance from it to the last point
  (`+0xb0..+0xbc`).
- *Sphere classes* `0x466430` (types 20–27, 160, 170, 240, 300–303, 325, 326, 360) use the position `+0xc` and the
  radius `+0x170`. The constructor `0x466260` sets 40; the init slots set 120 (240), 100 (300, 302, 303, 360), 800
  (301), 150 (325) and 200 (326); type 170 uses `+0x198`. Type 11 (`0x4701c0`) and type 290 (`0x466700`) have culls
  of their own, not ported.
- *Frustum* `0x423610` → `0x4234e0`. With the centre in view space (x′, y′, z′), the object is out when
  |x′| > z′ + 1.4142·r·sx or |y′| > z′ + 1.4142·r·sy. Here s = renderer `+0x1ac` = (P00, P11, 1). The result is and-ed
  with the viewport bits of the floor groups `+0x18` and `+0x80` (93 [inst, other] sets `+0x80` to other's floor
  group).
- *Distance cut*, when `+0x118` is set (94 [inst, on]): lim = cut0 + cut1·r·0.01, with `[0x4efd80]+0xc8..+0xd0` =
  (cut0, cut1, cut2), 4000, 1200 and 400 by default. The object is out when d > lim, and fades from lim − cut2 to lim
  (`+0x7c`; drawn as [FADE.md](FADE.md) §4 says).

**Checked.** `tools/shotcmp.py` reads the original's object table, its list and each listed object's flags and
sphere at the shot (`.insts`), and `--view --obj-dump` writes the same from the port. On the 10 levels captured
(Garden, Level_01/02/03/05/07/08, MG_02/03/05), the base-class cull agrees on 1,063 of 1,067 listed objects. The
other 4 are on MG_02 and MG_05, whose cameras are moving: the table is read on the tick after the screenshot, and the
camera object has moved 26 and 45 units by then. Spheres agree within 0.001, apart from animated objects
(an animation phase apart at the shot). MG_03 attaches exactly the same objects; the other levels differ by 1 to 13.
The differences come from code the viewer does not run:

- objects the classes move: the player and the tools she holds (re-celled at her hand every tick, `0x489f86`,
  `0x48a4b5`; ported since 2026-12-05: [TOOLS.md](TOOLS.md)), types 100 and 101 (along their NpcPaths, ported since 2026-12-05: [NPC.md](NPC.md)) and 200, and type 110's card that 373 shows in front of the camera (`0x45c920`; ported since
  2026-12-04, [DIALOG.md](DIALOG.md): Garden's card is listed and culled as the original's);
- type-20 pickups the player takes when she starts next to them (`0x465470`: it counts the pickup and runs slot 33),
  type 60's reset (slot 2, `0x46c700`) when it runs again after SetTypeInstance (Level_05), and the detaches of
  `0x45cf70` and `0x45cfc0`;
- objects drawn without the cull test: `0x4438a0` poses an object with `+0x8c` set through `0x43fe40`, which sets
  `+8` bit 0x20. All objects of types 1, 5, 50, 100 and 130 have the bit at the shot, and type 232 on Level_08 (7 of 8);
- Level_02 slot 226: the C VM shows it (30 [226, 1]) at t = 4.91 s, which the original has not done by its shot at
  5.72 s (a script path that needs engine events);
- Garden slot 158: floor group 11 in the original, 10 here, with the same position `+0xc`.

One class start is modelled: type 70 is hidden from its first tick (init `0x46c370` sets `+0x180`, tick `0x46c040`
detaches it while it is set) until another class calls `0x46c550(0)` (`0x45f1d0`, `0x45f320`). That accounts for the
91 type-70 objects of MG_02.

### 9.1 The pose cache and the kept sphere

Ported to C in `src/view.c` (step 171, `pc_test`, `pc_keep`). The clock `0x4438a0` can take a pose from a cache
(`0x50cce8`) instead of computing it, and when it does it neither poses nor relinks:

- **Hit** `0x434d70`. Slot 3 (`0x434950`) tests it only when the fade `+0x78` < 0.01; the pickups' slot 20
  (`0x464f40`) whatever the fade. A hit needs the speed `+0xc4` = 0, an entry `+0xa0`, and the entry's position,
  frame and animation equal to `+0xc`, `+0xd0` and `+0xd4`. A hit makes the entry the bucket's newest (`0x4447c0`).
  The clock's short path (`0x4439e5`): with no path (`+0x8c`) and a hit it copies the pose and returns without the
  relink.
- **Keep** `0x434e10` → `0x434e50`, after a pose: when the speed is 0 and `+0xa8` ≠ 0. The size is (3·nnode +
  nmesh)·16 + 4 and must be below a bucket's size − 0x40. The buckets (count, size): (256, 0x100), (32, 0x400),
  (16, 0x1000), (8, 0x1400), (8, 0x1800), (4, 0x2000). The allocator `0x444820` takes the bucket's least recently
  used entry unless it was stamped in this frame, else the next bucket; with none `+0xa8` = 0 for good. Stamps start
  at 0xffffffff; the ctor sets `+0xa8` = −1.
- **The kept sphere** `+0xac`. The cull sets it to 1 (`0x435773`) when it is 0, the speed is 0, `+8` has no bit 0x20,
  `+0xa8` ≠ 0 and `+0x128` has no bit 1; from then on it keeps the sphere and does not pose the object for it. The
  full clock clears it (`0x443977`) unless it is 2, which the loader sets for the models with light nodes (`S+0x24`,
  `0x41df73`); messages 3 and 4 clear it too (`0x43abb8`, `0x43ae9b`).
- **The soft presses.** Message 122 kind 3's reset `0x4b25b0` clears `+0xa0` and `+0xa8`, sets `+0x64` = −1 and
  calls slot 3, so a press is posed and relinked at time 0; its tick `0x4b3210` (behaviour `+0x98` slot 1, from the
  walk `0x402ac0`) clears them again with `+0xac` = −1 and does not pose.

So a still object leaves its sector's head after the frame it is first kept, and the cull's walk no longer flips the
order of the still objects every frame. Other posers that call slot 3 when stale: the queries (floor `0x438bd0`,
walls, the ray `0x439210`, the volumes `0x437fd0`), the markers `0x4372c0` (`0x43732e`), and the camera feed's ray
(`0x44bc40` at `0x44c9bf`, `0x416410`: from the eye to 100 units above her, every frame, after her tools; ported in
step 172, [FADE.md](FADE.md) §2). The port's queries clock a stale object through `traj_fresh` (step 172: every
class but those with the stub slot 3; before, only the instances with a path), so the ray relinks Level_04's 261
after her tools as the original does.

**Checked** against the original's lists (`tools/pickfxcmp.py --list-at`, and `out/b170/py/ltr.py` on Level_04).
Level_04 from 0 to 0.30 s: the same set at every walk (before, tools 44, 50 and 51 were missing at 0.10: her tools'
tick now runs before the list, in the controllers' order +0xc7c, +0xc98, +0xcb8), the order equal up to object 261.
Level_03 at 0.5, 1, 2 and 3 s: the same sets; the longest common order 122, 119, 120 and 122 of 171 (81, 92, 88 and 83
before). The `.ins` cameras are
left out of the port's lists (§9): Level_04's 896 is one. With the camera feed's ray (step 172) Level_04's lists equal
the original's, order included, at 0.10, 0.20, 0.22, 0.29 and 0.30 s (0.17: two objects of sector 29 swapped; 0: the
confirm page's walks, machine-timed), and Level_03's longest common order is 126, 125, 129 and 125 of 171.

**Every frame flips what it poses.** The cull's walk reads each sector's next object before the clock moves the
current one to the head, so the objects posed in a frame come back in the reverse order the frame after. Level_03's
presses 93..97 and 124..128 and the box 1401 are posed in every frame by the cull and the camera feed's ray (the
reset leaves `+0xa8` = 0 and the press's tick sets `+0xac` = −1: never cached, never a kept sphere), so their order
in sector 32 flips at every walk, also through the page 0x20 frames at time 0 (`out/b171/py/rtr.py`: 0A 0D 0A .. 0D,
then 10A, 12D, 22A). How many such frames there are is the machine's: 28, 29, 30 and 35 in four traced runs, and two
fresh runs had the presses in opposite orders at 0.51 s. The trace's `# F` lines do not count them (five at time 0),
so `--frames` cannot replay that parity. The port's tick 9 under page 0x20 is a frame of its own (the one that
closes the page, or with `--vm-frames` one more of the page's) and now counts as one (`game_frame`'s `pose_gen`; it
shared tick 1's before, so its cull posed nothing and the flips lost a step).

**Which frame's list.** Until step 174 `tools/pickfxcmp.py` read the original's list in `0x487a70` (`0x4032ef`), which
runs after the frame's VMFrame (`0x403223`) has set the time for the next tick: its "OLIST t" was the list of the
frame before the first frame at t, and the port's the list of that first frame (twice when two frames share the
time). For the objects posed in every frame that is one flip, so step 173's reading of the saved run (the presses
in the original's order) compared two frames. pickfxcmp now reads it at the walk `0x402990`, as `out/b170/py/ltr.py`
does, and the port writes it once. Read so, the saved run and a fresh one (out/b174/F2) hold the groups posed every
frame (sectors 32, 34, 44, 45, 46) at the other parity than the port's, and two fresh runs (F1, F3) at the port's:
the machine's count of page 0x20's frames, as above.

**The blowers** (type 170, 1052 in sector 45 and 888 in sector 26; step 174). Their model has no mesh, so the sphere
cull's first pose (`0x4664dd`) skips them, but its end (`0x4665d3`) poses them when they pass, and their tick writes
the speed `+0xc4` = −1 (`0x46a28f`), so the clock never takes a cached pose for them: from the second frame at time 0
they are posed and relinked in every frame they are in view and join the flips of their sectors (1052 among 1161 ..
1167). The port posed them never. With both ported, a fresh Level_03 run (`tools/pickfxcmp.py Level_03 --frames
--list-at 0.49,0.5,0.51,0.52,0.53,1,2,3`, out/b174/F3) lists every object in the original's order at all eight
times (171 of 171; the previous build 169 or 170 of 171, 1052 and 888 out of place), and the saved run and F1, F2
differ from the port only by the flips' parity (`out/b174/flipcmp.py ORIG VIEW LEVEL`: per sector equal, flipped, or
other; none other). 1402 (model 38, its animation started by message 3 at 0.5 s) joins the presses' flips from the
frame after; whether it then sits next to 1401 or at the other end follows the same parity.


## 10. Volumes: the player's volume test

**Faces.** The loader (`0x41d553`) gives every polygon of a node a plane at `+0x08..+0x14` of its engine record
(`{u32 material?, u32 n, f32 nx, ny, nz, d, n × u16 index}`, padded to 4 bytes). Over the vertex triples
(v[j−1], v[j], v[j+1]), j = 1..n with wrap, the cross product (C − B) × (C − A) with the largest length above 0.01
(`0x4bb28c`) is normalised, and d = −n·C. The points are those of §2.3 minus their node's pivot. A face with no such
triple gets (1, 0, 0, 0). On a volume node (kind 8) the normals point out.

**The test** (base vtable slot 20, `0x437fd0`). For each volume node k of the model (`S+0x44/0x48`) it inverts the
node's posed world matrix (`0x4a9e60`: the transpose over s² when the instance scale `+0x58..+0x60` is uniform), moves
the point into that frame and walks the faces until one has the point in front (distance > 0). Past all of them is
inside. The VM volume is the instance's id k (`inst+0x84`, `0x03000000 | volume`), the actor the caller's id (`+4`).
Inside and not listed in the volume (`0x449570`): enter (`0x449ab0`); inside and listed: in (`0x449af0`); outside and
listed: leave (`0x449b30`). A detached owner (`+0x1c` = −1) is skipped, and the pose is refreshed first when it is
stale (`+0x64` against `[[0x50d174]]`).

**Who asks.** The player's update calls `0x479700(71)` (`0x452332`, `0x479640`, `0x47ee51`): the point is her feet
`+0x240` plus 71 up, sent to `0x43cf50`. That looks up the `.gel` cell under the point (`0x414330`; `gel+0x20`) and
calls slot 20 on each object of the cell's `.col` refs (`+0x40/+0x44`, FORMAT_COL_VIS_LIT.md §1, `& 0xffff`, no phase
mask) whose `+8 & 0x1f` is 1, then on the objects of the dynamic list `0x4eb1d4` (count `0x4ec214`). A stamp `+0x20`
(bumped in `0x4eb190`) keeps each to one call a query. So the engine reports her volumes once a frame (the
`pvolenter`/`pvolin`/`pvolleave` events of `tools/vmtrace.py`). The pickup classes (types 20, 21, 23..26) have their
own slot 20 `0x464f40`, which poses them through the clock `0x4438a0` when stale. That is the only pose they get
before the NPCs' walk (their slot 3 is a stub), so an NPC's volume test (slot 19, [NPC.md](NPC.md) §5.3) reads the
right matrices only for the pickups her cell lists.

**In the viewer** (`player_volumes` in `src/view.c`) the objects of the cell under her point and of the dynamic list
are tested, each once (`Obj.vstamp`; every attached instance with volume nodes until 2026-12-09). Against the last
build, over 60 s, the change gives the same events on all 15 levels, apart from two kinds of difference. Some
events come in another order within a tick (the cell's ref order, as in the original). On MG_03 (13 entries
at four ticks) and MG_06 (3 at one tick), entries into large volumes come one tick later: the owner is not in her cell's list until she crosses into the next
cell. On MG_03 the original enters 0x3000015 at its second frame of tick 2766, at x = 3664.7 (the viewer: 2767, at x
3663.9; the last build: 2766, at x 3677). The tests run after init (her first frame is on the "confirm" screen,
before the VM's first tick) and after each tick. She
stands where the `.ins` puts her, dropped onto the `.gel` floor below (`gel_floor_group`): the original also snaps her
start to the nearest "Way" path (`0x451690` → `0x46ec10`), 15 units away on Level_07, and the viewer does not move
her. On Level_07 that gives the opening's volume 297, whose script then makes her run (331) as in the original; it also
reports volume 530 at once, which the original enters 0.55 s into her run.
