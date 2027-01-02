# File format `Mocap*.ani` (motion-capture clips)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). New in Strawberry: skeletal animation clips shared by all
levels, kept apart from the `.ins` (whose inline keyframes are Woody's). Parser: `tools/aniparse.py`. **All 11 files
are read byte-exact to EOF, and every check below passes** (2026-12-03). The clips were checked visually in Blender
on the skinned `.hsm` models (§6).

## 1. Loading

`LoadMocap` (`0x406ff0`, called from `App::EnterLevel` `0x406760`) builds `\StrawData\<name>` and loads each file
with `0x421130` into a slot of the `App` object (`0x4d554c`). The level index (`[0x534cf0]+0x3f0`, docs/VM.md §9.1)
selects the files through the jump table `0x407600`:

| Levels | `+0x38` | `+0x3c` | `+0x40` | `+0x44` | `+0x48` | `+0x4c` | `+0x50` |
|---|---|---|---|---|---|---|---|
| Level_01…08, MG_02, Garden | MocapCha | MocapChb | Mocapbat | Mocapbir | MocapSbu | | MocapCha |
| MG_01, MG_06 | Mocapdre | | | | | | MocapCha |
| MG_03 | Mocapbut | | | | | | MocapCha |
| MG_04 | MocapCha | MocapChb | | | | Mocaptan | MocapCha |
| MG_05 | Mocapcar | Mocapbat | Mocapbir | MocapSbu | | | MocapCha |
| LvlMenu | — | | | | | | |

A level index above 17 logs "Fichier de mocap no definis pour ce niveau...". `MocapSbu` is loaded whenever
`Mocapbat` or `Mocapbir` is. When `+0x38` is `MocapCha` it is the same object as `+0x50`. The other slots load the
files again on each level (no cache).

**`Mocapint.ani` and `Mocapfin.ani` are loaded by the scripts**, not by `LoadMocap`: the exe has no string for them,
but the code files of Level_01 (`mocapInt.ani`) and Level_08 (`mocapfin.ani`) name them in message 445 to a type-190
object (§8). They have the same 65-track skeleton as `MocapCha` (girls), at 50 fps, 12 clips each (68 s and 87 s): the
level's opening (Level_01) and closing (Level_08) cutscenes.

An instance gets its file through `0x435900(inst, ani)` (stores it at `inst+0x94`, then binds the nodes, §4).
In `SetTypeInstance` (`0x404ea0`): type 1 (the player) → `+0x38`, type 100 → `+0x44` (bird), type 101 → `+0x40`
(bat). The other callers are class methods: `0x454230` (`+0x3c`, and copies another instance's `+0x94`),
`0x457490` (`+0x44`), `0x45c7c0` (`+0x50`), `0x45cfc0` (`+0x40` or `+0x44`), `0x45e3d0` and `0x4626e0` (`+0x48`),
`0x46b060` (`+0x4c`), `0x468c30` (copies).

## 2. Layout

Every chunk is `char tag[4], u32 size, size bytes`, and the five chunks always come in this order. The loader reads
them in sequence with no tag checks (`0x447140`; `CSTM` through `0x4213d0`).

```
'BNAM' size     u32 ntracks                                         -> ani+0x10
                ntracks × { u32 len, len bytes (NUL counted) }      -> ani+0x14[i]; pool = size − 4·ntracks − 4
'ANIH' size     f32 fps                                             -> ani+0x0c (50; MocapCha 30)
                u32 nclips                                          -> ani+0x18
                nclips × { u32 nframes, f32 last, f32 duration }    -> ani+0x1c (12 bytes each)
'ANIM' size     nclips × ntracks × u32 entry                        -> ani+0x20, index clip·ntracks + track
'KEYS' size     key data                                            -> ani+0x24
'CSTM' size     u32 pool                                            sum of the clip block sizes (alloc 2 × pool)
                nclips × { 'CMKL', u32 len, len bytes }             -> ani+0x28[clip]
```

The engine object is 0x30 bytes (ctor `0x421090`, dtor `0x4210c0`); the global `0x4efea4` holds the last one loaded.
`0x4213d0` stops quietly when the 8 bytes after `KEYS` are `67 45 23 01 ef cd ab 89`, which no file has.

Unlike the `.mb2`, name 0 is a real track. The names are bone names of the 3ds Max scene (`Pelvis`, `L_UpperArm`,
`BackHair_03`, …), unique within a file.

### 2.1 `ANIH` clips

`duration = (nframes − 2) / fps + last` in every clip. Frames `0 … nframes − 2` are `1/fps` apart, and the last frame
follows `last` seconds after frame `nframes − 2`. `last` is 0 (to float precision) in many clips, and then the last
frame is never shown (§3.3). `GetAnimDuration` (`0x435920`) returns `duration` for mocap ids.

### 2.2 `ANIM` entries

| Bits | Meaning |
|---|---|
| 0 | position keys present |
| 1 | rotation keys present |
| 2–7 | 0 |
| 8–31 | byte offset into `KEYS` |

In the data the flags are 3 (rotation + position), 2 (rotation only) or 0 (no data: 256 entries, all in `MocapCha`).
Position without rotation never occurs. The tracks with data are packed in clip-major, track order with no gaps. A
track without data holds the running offset.

### 2.3 `KEYS`

Per track with data: `nframes × 8` bytes of rotations, then (flag 0) `nframes × 12` bytes of positions
(`f32 x, y, z`, metres in the file's Y-up space).

Rotation key (`0x4218f0`): two little-endian u32 `a`, `b` hold three signed 21-bit components; `w` is rebuilt.

```
x = sext21(a >> 11)
y = sext21(((a & 0x7ff) << 10) | (b >> 22))
z = sext21(b & 0x1fffff)
x, y, z  ×= 2^-19                       (0x4bb250 / 0x4bbf68 = 1/524288)
w = sqrt(1 − x² − y² − z²)              (no fabs: w ≥ 0; |xyz| ≤ 1 in every key)
```

The `.ins` runtime frames use another packing (`0x43f8e0`: 24-bit magnitudes, sign bits, a time split in 6-bit
pieces), but both samplers return the same `{x, y, z, w}` to the pose code.

### 2.4 `CSTM` events

Each clip block (`CMKL`) is:

```
u32 n
n × { f32 time, u16 offset, u16 type }      sorted by time
records                                      at block + 4 + offset
```

Record sizes by type, from the data: 0 → 24 bytes, 1 → 20, 6 → 4, 7 → 12. 9 of the 11 files have events (243 in
total, 155 of them in `Mocapfin`/`Mocapint`). Common shapes:

- type 1: `{0 or 3, 3, 1.0, 1.0, 500.0}`, in walk/run clips at the footfalls (most likely a footstep sound: volume,
  pitch, distance);
- type 0: `{id, f32, f32, 100.0, f32, 500.0}` (e.g. `MocapSbu` clip 1: id 0x6c four times), a sound with near/far
  distances;
- type 7: `{u32, f32, u32}`, often in pairs `{3,0,0}` / `{4,0,0}` (start/stop?);
- type 6: one u32, 0 or 1 (a foot, [PARTICLE.md](PARTICLE.md) §32).

**Dispatch** (`0x435200`, per frame for ids ≥ 1000; `0x4aa350` does the work): every event with `t0 ≤ time < t1` of the
current clip is sent to slot 0 of the instance's listener interface at `inst+0x30` (virtual base), as
`{clip, time, type, record*}`. When the clip changed, or when a looping clip wrapped, the old clip's window runs up to
t = 1000.0 and the new one from 0. What each type does is up to the receiving class: [FACE.md](FACE.md) §3 (type 7 the
faces, type 1 a footstep's `rand()`; the sounds: [SOUND.md](SOUND.md) §4).

## 3. Sampling

A clip is selected by animation id `1000 + clip` (`0x43de80`: `id ≥ 1000` sets `[0x50d35c] = 1`,
`[0x50d350] = inst+0x94`, `[0x50d354] = id − 1000`). The per-node samplers `0x43f1d0` (rotation) and `0x43ec80`
(position) then call `0x4214c0` / `0x4217d0` with the node's bound track (`node+0x28`) instead of the `.ins` keys.
`0x435e70` accepts ids `1000 … 1000 + nclips − 1`. "ComputeBase" (root motion, `0x4373e0`) and the cinematic camera
(`0x410670`) refuse mocap ids.

### 3.1 Frame and fraction (both samplers)

```
f = floor(t · fps)
r = (t − f / fps) · fps                      f < nframes − 2
r = (t − f / fps) / last                     f = nframes − 2; r = 0 when last < 0.0016 (0x4bbf70)
```

There is no clamping: the caller keeps `t ≤ duration`. A track without the flag returns −1 (no data). The port
clamps f to 0 … nframes − 2 so as not to read past the keys, and leaves r as it comes (since 2026-12-12).

### 3.2 Rotation (`0x4214c0`)

`q0`, `q1` = keys `f`, `f + 1`; `d = q0·q1`:

- `d > 0.999`: `(1 − r)·q0 + r·q1` (not normalised);
- `d < −0.999`: `(1 − r)·q0 − r·q1`;
- else a slerp on the shorter arc: `q1` is negated when `|q0 − q1|² > |q0 + q1|²`, then
  `θ = atan2(√|1 − d²|, d)`, `sin((1 − r)θ)/sinθ · q0 + sin(rθ)/sinθ · q1`.

Unlike Woody's `.ins` slerp (no sign flip, PERSO_MOVE.md §6.6 of WoodyRE), this one takes the short way.

### 3.3 Position (`0x4217d0`)

Keys at `offset + (rotation ? 8·nframes : 0) + 12·f`: `(1 − r)·p0 + r·p1`, **× 100** (`0x4bb258`), metres to the
engine's centimetres. In float it is `(100 − 100r)·p0 + 100r·p1`: r × 100 first (§3.4).

### 3.4 In float (step 109, 2026-12-12)

The x87 runs at 24 bits (control word 0x007f), so every `fadd`, `fmul`, `fdiv` and `fsqrt` rounds to a float; `fpatan`
and `fsin` keep their extended result until the next operation (the port takes them in double). The order of the
operations then decides the last bits. `src/level/ani.c` follows the original's:

- the key quaternion `0x4218f0`: w = √(1 − ((z² + y²) + x²));
- both samplers' frame: `fld t; fmul fps` rounded, `floor` in double; `t − f / fps` rounded; then `· fps` or `/ last`;
- the samplers' slerp (`0x4214c0`, and `0x43f1d0` for `.ins` mocap calls) sums its dot product w, z, x, y, both before
  and after the turn to the short arc; the blender's `0x442410` sums x, z, y, w before and z, y, x, w after. Both sum
  |a − b|² and |a + b|² w, z, y, x. The weights: (1 − r)·θ and θ·r rounded, their `fsin` divided by s and rounded;
  then a·k0 + k1·b;
- the position: r × 100 first, then (100 − r100)·p0 + r100·p1.

The blender (`0x441f70`, [DIALOG.md](DIALOG.md) §3) blends the position as f·old + (1 − f)·new with f = `+0x10` /
`+0xc`, not 1 − (1 − f).

The walk (§4) and the world matrix:

- the rotation (`0x43e9a7`): with (x, y, z) = −(qx, qy, qz), n = ((w² + z²) + y²) + x², s = 2 / n (1 for n = 0);
  then sx = s·x, sy = s·y, sz = s·z, and each product takes one of them: xx = sx·x, yy = sy·y, zz = sz·z,
  xy = sy·x, xz = sz·x, yz = sz·y, wx = w·sx, wy = w·sy, wz = w·sz;
- the offset of a node without a position key: ((oz·P₂ + oy·P₁) + ox·P₀) + P₃ per column of the parent's rows;
- a node with a rotation and neither a position key nor an ancestor gets the translation 0 (`0x43e990`), not its
  parent's;
- the world matrix goes on top after the walk (`0x443d8d`, the clock after `0x43de80`; `'~'` nodes are left out):
  each element of row r of the model matrix times the base sums its products k = 2, 1, 0, but for row 1's columns 1
  and 2 and row 3's column 0, which sum k = 0, 2, 1; row 3 then adds the base's translation.

Checked with `tools/toolcmp.py --frames` (the tool at her hand, at nine digits): the Garden's 8 s run 31 → 2,201 of
2,208 frames equal, with her axes from `0x453670` ([TOOLS.md](TOOLS.md) §4). The 7 left were the frames whose pose ran
in the frame her looping clip 1004 wrapped, and step 113 found why: the original runs her clock once a frame, and a
pass that wraps or moves to the next clip carries its time `+0xd0` on, which (now − `+0xcc`) × speed gives back only
to within some ulps (86 on Level_03: 0.00853832532 against 0.00853824522). The port's clock gave the carried time,
but it ran again in the same frame (the camera target, the tools, the draw) and posed her again with the recomputed
one, into the blender's slot that the next frame's blend starts from. Since then `anim_clock` run again at the same
time with its fields unchanged gives its run's result: the Garden 2,204 of 2,204 frames, Level_03's fresh 6 s run
2,503 of 2,505. Level_03: the blender's slots (rotations and every position the walk reads) equal the original's in
every frame of the blends of a fresh 6 s run, but for those after clip 1005's restart (ROADMAP §7) and one blend
within 7.6e-6. The original leaves stack data in the position of a track with a rotation and no position key (the
port 0); the walk never reads it.

## 4. Binding and pose

**Binding** (`0x43f800`, from `0x435900`): for each node of the model, `node+0x28` = the index of the track whose name
equals the node's `.mb2` name ([FORMAT_MB2.md](FORMAT_MB2.md) §3), else −1. `python tools/aniparse.py --bind` lists the
matches per level:

| File | Tracks | Binds to |
|---|---|---|
| MocapCha | 70 | the six girls (`Charlotte`, `Ginger`, `Orange`, `Lemon`, `Raspberry`, `Angel`): 65 of 70 names. `L_Foot`, `R_Foot`, `L_Hand`, `R_Hand`, `HandBag` have no node; the `DreamTank` models of MG_04 also match 65 |
| MocapChb | 3 | `SmallButterfly`, `CharlotteButterfly`, `Butterfly` (3/3) |
| MocapSbu | 5 | `SmallButterfly`, `Butterfly` (5/5) |
| Mocapbat | 16 | `Bat` (16/16) |
| Mocapbir | 19 | `Bird` (19/19) |
| Mocapbut | 37 | MG_03 `?_Butterfly` (37/37) |
| Mocapcar | 25 | MG_05 `?_Car` (25/25) |
| Mocapdre | 17 | MG_01/MG_06 `Dreamboat` (17/17) |
| Mocaptan | 66 | MG_04 `?_DreamTank` (66/66) |

**Pose** (`0x43e730`, walked from the model's first top node with the identity as parent; the clock puts the
instance's world matrix on top after, §3.4). Mocap tracks hold
**model-space** transforms: the result does not depend on the parent's animated transform, except for the nodes that
have no position key. For each node, through first child / next sibling (`node+0x80/+0x84`, parent `+0x88`):

- a node whose name starts with `~` passes the parent matrix to its children unchanged (it is skipped); a kind 0x80
  node is skipped with its subtree;
- rotation `R` = the track quaternion turned into a row-vector matrix from `(−x, −y, −z, w)` with the y and z axes
  exchanged (`0x43e9a7`, written out in `aniparse.quat_matrix`); no track: the parent's rotation;
- translation `t` = the track position mapped `(x, y, z) → (−x, −z, y)` (file Y-up → model Z-up); no position key:
  `parent.t + (tail − ancestor.tail) · parent.R`, where `ancestor` is the nearest non-`~` parent and `tail` is the
  `.ins` node field `N+0x50..0x58` ([FORMAT_INS.md](FORMAT_INS.md) §2.1); no parent either: 0;
- a node with no track and no parent keeps the parent matrix.

The mapping file → model space is a mirror (det −1), and the rotation is the conjugate of the stored quaternion (the
"conjugated quaternion" of WoodyRE's FORMAT_INS.md). Together they give a proper rotation: every posed matrix has
det +1.

**The bind pose.** This settles the `.ins` node `tail`: it is the node's **joint position in model space in the bind
pose**, and every bind rotation is identity. At frame 0 of MocapCha clip 0 the posed joints of Garden's `Charlotte`
are within 1–8 cm of their `tail` values, except the arms: the bind pose is a T-pose (hands at x = ±57, z = 95) and the
idle clip has them down. So the `.ani` rotations are model-space rotations relative to the bind pose, and the skinning
matrix of a bone is `M_pose · translate(−tail)`, which matches the `.hsm` vertices being in bind-pose model space
([FORMAT_HSM.md](FORMAT_HSM.md) §7, item 5).

## 5. Checks (`python tools/aniparse.py`, all 11 files)

- the chunks are `BNAM ANIH ANIM KEYS CSTM` and end at EOF; each chunk is read exactly;
- the names are NUL-terminated and unique;
- `ANIH` = 8 + 12·nclips, `ANIM` = 4·nclips·ntracks; `duration = (nframes − 2)/fps + last` in every clip;
- flags are 0, 2 or 3; offsets are packed in order and use all of `KEYS`;
- every rotation key has `x² + y² + z² ≤ 1`;
- `CSTM` pool = sum of the clip blocks, every block tagged `CMKL`, events sorted, types in {0, 1, 6, 7}.

`--dump FILE` lists the tracks, clips and events; `--bind` lists the bindings per level.

## 6. glTF export and Blender check

`python tools/export_gltf.py LEVEL --anim` writes `<out>/<LEVEL>/anim/<model>_<ani>.gltf` for every model whose best
`.ani` (by share of matched track names, at least 90 %) is loaded on that level:

- every `.ins` node is a joint, in the `.ins` hierarchy; bind = identity rotation at `tail` (pass-through nodes take
  their parent's), inverse bind = `translate(−tail)`;
- the `.hsm` mesh is skinned with `JOINTS_0` = the pack palette node of each slot and `WEIGHTS_0` from stream 0x20;
- each clip is a glTF animation (`clipNN_anim<1000+NN>`), with keys at the clip's key times, computed with
  `aniparse.pose` (the engine's walk above) and stored as local joint transforms.

`tools/blender_check.py FILE --clips 0,2,15 [--at 0.5]` renders the bind pose and the listed clips. Checked
(2026-12-03): Charlotte (T-pose bind; idle, walk, sit, point), Bat (wing flap), Bird (wings folding), C_DreamTank (the
girl ducks into the tank), Dreamboat (sail and oars). The meshes deform cleanly and left/right bones are on the correct
sides.

## 7. Open points

1. What each `CSTM` event type does: the listener at `inst+0x30` slot 0, per class. *Partly answered (2026-12-04,
   [FACE.md](FACE.md) §3):* the window `0x435200`, the listeners of the player, the characters and type 200; type 7
   sets the faces, type 1 is a footstep whose sound `rand()` picks. *Answered (2026-12-06, [SOUND.md](SOUND.md)
   §4):* type 0 is a sound `{sound, volume, ., ., pitch, min}`, type 1 a footstep `{a, b, volume, pitch, min}` (2D
   for the player, 3D at a character), type 6 is not a sound. *Answered (2026-12-14, [PARTICLE.md](PARTICLE.md) §32):*
   type 6 is a step of her wade, the splash at one foot; only clip 1041 has it.
2. *Answered (2026-12-04, [DIALOG.md](DIALOG.md) §3):* `inst+0x90` is the pose blender. `0x441f70` cross-fades each
   tracked node from the pose at the blend's start to the new clip's, over the time `0x442390` gives. It is ported for
   type 110's cards and for the player's clip changes (DIALOG.md §3.1).
3. *Answered (2026-12-04):* the `.hsm` palette is `M_pose · translate(−tail)`. The palettes the original uploads
   (captured by the d3d9 shim, `tools/skincmp.py`) equal it for the `.ins`-animated props ([FORMAT_INS.md](FORMAT_INS.md)
   §8). The code that fills the per-instance array `0x426650` copies from is still not traced.
4. *Answered (2026-12-04):* `Mocapint` and `Mocapfin` are the cutscene files the scripts load through type 190 (§8).
5. The player's choice of request: *standing, the scripts' walks and the idle fidgets answered (2026-12-04, §9)*. Still
   open: her input, the slide, the vehicles and the tools (the Ways, the bumper, the jumps and falls `+0x5f8` are
   ported, PLAYER_MOVE.md), the flying requests 1 and 2 of types 100/101 (`+0x2f8`; *answered 2026-12-05, [NPC.md](NPC.md) §5: 1, or 2 while waiting, only when flying at height 0*), and the friends' clips (type 110 `+0x9c` =
   `0x4d62ec`, type 200's behaviour object at `+0x16c`, `0x47beb0`/`0x47bf60`).

## 8. Who plays which clip

Ported to C in `src/level/ani.c` (file, binding, samplers, pose) and `src/level/anim.c` (mocap ids in the clock and
in PlayAnim, the request controller); the classes are in `src/view.c` (2026-12-04).

**Pose check.** The shim lists every skinned draw of a shot with its palette (FORMAT_INS.md §8). `python
tools/skincmp.py LEVEL --mocap` fits the draws of each model an `.ani` binds to: one world matrix per instance, solved
from its largest pack, then the clip and time that explain all its packs. The pose is the walk of §4 from the identity,
with the instance's world matrix on top (`0x43de80` passes an identity base to `0x43e730`). The best fits reach the
float noise of the uploads, and the next-best clip is metres away:

| level | instance | file, clip, time | error |
|---|---|---|---|
| Level_07 | the player (12 packs) | MocapCha 31, 1.1444 s | 0.0010 |
| MG_03 | the player, a butterfly (14 packs) | Mocapbut 0, 0.2287 s | 0.0077 |
| Level_01 | Charlotte in the cutscene (36 packs) | Mocapint 0, 5.5042 s | 0.0002 |
| Level_01 | the butterfly in the cutscene | MocapSbu 1, 5.5042 s | 0.0001 |
| Level_03 | Lemon (13 packs) | MocapCha 19, 0.1733 s | 0.0014 |
| MG_05 | the player's car (13 packs) | Mocapcar 6, 0.1012 s | 0.0356 |

On Garden, Level_02, Level_03, Level_06 and Level_08 the player stands in MocapCha clip 0 (clip 20 is a near copy,
within 0.003). `StrawberryRE.exe --view LEVEL --skin-dump FILE` writes the port's palettes with an `ani` line per
mocap instance, and `skincmp.py LEVEL --view FILE` recomputes them: the mocap palettes within 0.0071, all palettes
within 0.0095, on all 15 playable levels.

**The request controller** (vtable `0x4bc2f4`, ctor `0x435980`, 0x5c bytes). A class posts request ids (slot 4,
`0x435bc0`: up to 16 at `+0x04`, count `+0x44`, none while a pause `+0x48` runs). Its tick (slot 5, `0x4359e0`) first
counts the pause down, and when it ends sets the speed `+0x4c`. Otherwise it takes the requests from the last posted to
the first and keeps the first with the highest priority above 0. Nothing changes when that request is the one playing
(`+0x50`), or when the one playing has the higher priority and does not loop: `+0xe4`, which the clock `0x4438a0` sets
to 1 when slot 0 equals slot 1. The winner's descriptor (slot 3: `table + 28·id`) gives the instance its four
animations. An id the instance cannot play (`0x435e70`) becomes 1000 when it has an `.ani`, else 0. Then come the
speed (slot 1, `0x435ba0` → `0x434930`) and, when the descriptor syncs, a clock restart (slot 0, `0x435b80`: `+0xcc` =
now) and the event window (`+0xf0` = the animation, `+0xf4` = 0; without sync `+0xf4` = 1e9).

Descriptor: `{i32 anim[4], i32 priority, f32 speed, u8 sync}`, 28 bytes. Two subclasses exist, with `+0x58` = "refuse
requests" (`0x480a30`):

| subclass | ctor | table | entries | made by |
|---|---|---|---|---|
| `0x4beda0` | `0x47c650` | `0x4d1358` (slot 3 `0x47c6a0`) | 77 | the player, `0x451710` (`+0x7dc`) |
| `0x4bedec` | `0x480a10` | `0x4d1c60` (`0x4809f0`) | 3 | types 100–102, `0x462230` / `0x4631a0` (`+0x32c`) |

The player's table holds clips 1000–1050 of her `+0x38` file. Request 0 is the stand (clip 0, priority 1100); 3–20 are
walks and runs with their starts; 41–45 are idle fidgets (clips 29, 30, 31, 49, 50, priority 1010); 56–76 serve the
mini-game vehicles. Types 100 and 101 (bird, bat) have 0 = perched (clip 0), 1 = clip 2 and 2 = clip 1, all looping at
speed 1 with sync.

**Classes.** `SetTypeInstance` runs a new class object's init (slot 1), then its start (slot 2), then attaches it.

- *Type 1, the player*: the `.ani` of `App+0x38`. Her update picks a request each frame from her state (§9); the viewer
  ports the part for a player nobody steers.
- *Types 100 and 101* (bird `App+0x44`, bat `App+0x40`): the start `0x462360` posts 0. The tick's slot 51 (`0x462940`)
  posts 0 while perched (`+0x2f8` clear), and 1 or 2 while flying, depending on `0x4809b0` of the flight path
  (`+0x2e8`). Then it runs the controller with the tick's dt (`+0x2ac`). Type 102's slot 51 is the empty `0x406450`,
  and its start `0x4632b0` posts nothing.
- *Type 190, the scripts' mocap* (handler `0x468ca0`):
  - 445 [obj, name] loads `StrawData\name` into `+0x16c` (`0x468ac0`). When that file is missing it falls back to the
    developers' `..\..\..\StrawberryData\ObjetCommun\WldExportation\Ani\` path.
  - 446 and 447 [obj, clip, inst, var] give inst that file (`0x468c30` → `0x435900`). They play `1000 + clip` once
    (446, queue −1) or looped (447) at speed 1 from now (`0x435d70`). var gets the pass's length × 100, truncated
    (`0x435e30`).
  - Level_01 opens with this: `mocapInt` clips 0..5 and 6..11 on two girls, `mocapSBu` clip 1 on a butterfly. Level_03
    loops `Mocapbut` clip 0, and Level_08 loads `mocapfin` and loops `Mocapdre` clip 0.
  - The Level_01 cutscene waits between clips with SENDNOW 9 [inst, anim, var] (`0x43aab3`: var = GetAnimDuration ×
    100), so the viewer answers it.
- *Types 110 and 200, the friends*: 372 binds `App+0x50` (MocapCha) to the card object. Type 110 plays clips 19, 20
  and 23 on the card and those 375 queues ([DIALOG.md](DIALOG.md), ported 2026-12-04). Type 200's face is
  [FACE.md](FACE.md).

The scripts send no PlayAnim (1–4) with a mocap id; the handler `0x43a7d0` would accept one for an instance with an
`.ani` (`0x435e70`).

**What still differs at the shots.**
- The player's steered movement: MG_05 Mocapcar clip 6. Level_07's clip 31 is fidget 43 and MG_02's clip 4 the scripts'
  run (request 10), both chosen as the original does since §9; the fidget's pick depends on the `rand()` stream.
- The friends' clips (Lemon on Level_03: clip 19).
- On Level_01, the cutscene's start. The original's script sends the first 446 at VM time 10, after an engine event
  the viewer does not have, so the viewer's clips run 0.126 s ahead (same clips).


## 9. The player's choice (`src/player.c`, 2026-12-04)

Her frame update `0x451e10` (called once per rendered frame for each player by `0x4028b0`, before her objects' slot 3,
whose clock `0x4438a0` sets `+0xe4`) ends in `0x47c6c0`. That posts one request to her controller (`+0x7dc`) and runs
it (slot 5, with the frame's dt `+0x3ec`). It does nothing while the type-120 object `[0x5595e0]` exists and
`0x46be00` says no, and with `+0x25c` = 2 it calls `0x47d3a0` instead (request 47). Otherwise `0x47d320` asks the jump
and fall state `+0x5f8` (`0x44d020`): in state 2 with `+0x6e4` = 0 the ground function `0x47c710` chooses, in the other
states `0x47cf10` (requests 20, 21–23, 25, 26, 11, 12). Only `0x47c710` can say "standing", and then `0x47d080`
chooses.

**In the air** (`0x47cf10`, ported 2026-12-04 with the jump, PLAYER_MOVE.md §8). The state is the jumper's (`+0x60c`),
taken as 3 when `+0x6e4` is set and she is on the ground. `+0x7f4` = −1. States 0 and 1 (rising) post 20. State 3
(falling) posts, the frame she is on the ground with `+0x6e4` = 0 and `+0x28c` (the slide) clear, 23, or 11/12 (by
`+0xd24`) with the sub-state `+0x658` = 2; otherwise 26 with `+0x2a5` (carrying), else 21, or 22 for a fall that began
at a ledge (`+0x645`). State 4 (a fall of more than 1,000) posts 25 on the ground when `+0xd28` and `+0xd2c` are 0
(and sets `+0x2fc`: the next update hurts her, `0x4523c4`, [TOOLS.md](TOOLS.md) §6.2), else 21. State 5 posts nothing. It never says standing, so
the idle count starts over while she is in the air. A scripted walk (331) does not change these: the walk is read only
by the ground function.

**Walks** (`0x47c710`). Message 331 [player, speed] sets `+0x2a0` = speed and `+0x2a4` = 1 for one frame (`0x454621`);
the end of each update clears `+0x2a0`, `+0x2a4`, `+0x29e` and `+0x29d` (`0x452ded`), so the scripts send it every
tick of a DURING (98–1,385 times a level in the references). With `+0x2a4`: request 52 with `+0xd18`, 8 with
`+0xd30` > 0, 6 with `+0x29e` (message 339), else 4 when |speed| / `+0x198` < 0.4 and 10 above. `+0x198` is 400 live
(its writer is not traced), so the scripts' 150 walks and their 400 and 600 run. Without `+0x2a4`, the sub-state
`+0x658` decides; 0 (on the ground, nothing in hand) means standing. It is the input ramp's state S`+0xc`: 2 (moving)
chooses the walk's start (3), walk (4) and run (10, from a pace of 0.6) by the pace `+0x298` and rescales their clips
to it ([PLAYER_MOVE.md](PLAYER_MOVE.md) §12.4). Message 330 [player, speed] sets the speed alone
(on the ground, not carrying); 325 and 339 set `+0x29d` and `+0x29e`; 368 [player, k] selects her tool:
`+0xba8` = k + 1 for k ≤ 3, else 0. `+0x29e` (339 [player], unless she rides) is her balance on narrow ground: half
speed and the clips of requests 1 (stand), 5 (start), 6 (walk) and 18 (half turn). The scripts send it every tick
while she is in certain volumes of Level_01, Level_04, Level_06 and Level_08 (`VOL_HAS` / `VOL_FLAG5`; Level_06's 23, 105 and
278 belong to model 15's instances).
325 and 339 carry one argument, and until step 149 the viewer's dispatcher dropped both (its `m->nargs < 2` test): she
never balanced. On Level_06, set in volume 23 at 40 s, 55 ticks of 339 now reach her.

**Standing** (`0x47d080`). `+0x270` counts the seconds; it is reset (`0x47d310`) whenever she is not standing, by her
start, and by the tools (`0x454150`). The frame that takes it past 3 s draws `rand() % 3` (0 queues voice 0x6f through
`0x456200`) and picks the fidget `+0x7f8` by her tool `+0xba8` with `0x41ffd0` (`rand() % n`):

| tool | draw | fidget (request 41 + it) |
|---|---|---|
| 1 | `rand() % 2` | 0 → 1, 1 → 2 |
| 2 | `rand() % 4` | 1 → 1, 2 → 2, else 3 |
| 3 | `rand() % 4` | 1 → 1, 2 → 2, else 4 |
| 4 | `rand() % 3` | 0, 1, 2 |
| other | none | unchanged (0 from the ctor) |

From then on each frame posts 41 + fidget (clips 29, 30, 31, 49, 50, priority 1010, played once and then the stand,
clip 0), until `+0x270` reaches 3 + twice the fidget's length at its speed (`0x435bf0`); then the count starts over.
Under 3 s, and whenever something holds her, it posts 0 (the stand, priority 1100), or 1 with `+0x29e`, or 48 with
`+0xd18` (through the identity map `0x47d3c0`). What holds her: `[0x5349b4]+8` (messages 1172 and 1173 of the
1000-range handler set and clear it; no level sends them), `+0x29e`, `+0xd18`, `+0xd30` > 0, and the hold `+0x278`.
Her start sets the hold to 0.5 and her update counts it down while the game runs (`0x452019`), so no fidget comes in
the level's first half second. Message 310 [player, n] (`0x4547f2`) sets it to n / 100 s, forced (`0x454b30` →
`0x4541d0`, which otherwise only raises it): the scripts hold her with 10000 or 999999 while they steer her and
release her with −1. The count `+0x270` goes on while she is held, so the 3 s are usually long past at the release:
no pick then, she plays the fidget picked last (41 from the ctor's 0) until the count reaches 3 + twice its length,
which may be at once (a fidget of a few frames, Level_06), and the first pick comes 3 s later. The tool is 1 from the ctor, or 0 when the level index `App+0x3f0` is at most 2 (Level_01, MG_01, Level_02)
and the difficulty `App+0x3f4` is 0 (`0x4509c9`); the viewer derives it the same way since 2026-12-05, and
`--early-save` forces 0 ([TOOLS.md](TOOLS.md) §1).

So the pattern is: the stand for 3 s, a fidget, the stand again for the fidget's length plus 3 s, a new pick. On
Level_07 (tool 1) the picks alternate between clip 30 (2.43 s, a period of 7.87 s) and clip 31 (5.20 s, 13.41 s).

**Message 311** [player, inst, mode] (`0x45464c`) puts her at the instance (mode 0–2; 3 does nothing, others log
"Unknow teleportation mode !"), then she leaves every volume (`0x449730`): the scripts waiting on a leave start her
runs (MG_02). The viewer moves her feet there and calls `eko_actor_leave_all`.

**Checked** with `python tools/animcmp.py LEVEL`. It runs the original with breakpoints on `0x47c6c0` (the request
playing, controller `+0x50`, whenever it changes) and on the pick (`0x47d126`, the `rand()` seed), then `--view LEVEL
--time S --anim-log FILE`, which logs the same from `src/player.c`. Both sides' picks follow the table from their own
seeds. The seeds differ: the engine draws from the same `rand()` between frames (63 callers of `0x41ffc0` alone), so
the original's stream depends on its frame rate. On Level_07 the 15 requests of 60 s come in the same order and within
0.13 s until the first pick that differs. The original's idle count starts on the level's "confirm" screen (her
update runs while the VM is paused; 2.1 s in the run above), which the viewer does not have; there she had a
scripted run before her first fidget anyway. The two timelines are aligned by kind (`difflib`), so a request one side
lacks shifts the rest instead of failing it. With 310 and 311, 60 s of six levels:

| level | same kind, in order | first difference |
|---|---|---|
| Level_07 | 15 of 15 | the picks (rand stream), times within 0.13 s |
| Garden | 12 of 15 | the first frame's request 1; then within 0.36 s until the picks differ |
| Level_06 | 11 of 14 | her landing (request 0 at t = 0); then within 0.30 s until the picks differ |
| Level_02 | 13 of 15 | her steered start along a Way, the bumper (47 in flight, 27 at the landing, PLAYER_MOVE.md §7) within 0.25 s; then the first fidget after the landing comes 2.75 s later in the original |
| MG_02 | 12 of 18 | her runs along the Ways; an object that moves only in the original ends one |
| Level_03 | 19 of 32 | she walks the Way and makes the first three jumps (20, 21, 23 at the landing, 10) within 0.1 s of the original, on the soft presses (SOFT_PRESS.md); the run of the original logged here jumps a fourth time at 2.01 s (its scripts send 338 four times; three in movecmp's run, PLAYER_MOVE.md §8.4); then the bumper within 0.55 s |
| Level_04 (20 s) | 7 of 7 | the bumper within 0.11 s; the first fidget after the landing 6.2 s later in the original |

(Before her movement was ported, [PLAYER_MOVE.md](PLAYER_MOVE.md): Level_02 9 of 15, MG_02 10 of 17, Level_03 1 of
29; before the bumper, Level_02 10 of 15; before the jump, MG_02 11 of 17, Level_03 13 of 30.)

Not ported: her landing at the start (the fall state resets the controller, `0x44ce59`, so the stand restarts at
t = 0.2 s on Level_07); the first frame's request 1 (`+0x29e` is 173 before the first update clears it); everything she
does when steered beyond the walk along the Ways, the bumper and the scripts' jumps (PLAYER_MOVE.md §9): her input,
the slide.
