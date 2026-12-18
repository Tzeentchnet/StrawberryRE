# The dialogue cards: type 110 and the pose blender

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). When a friend speaks, Strawberry.exe shows her as a "card":
her type-200 model, taken out of the world and placed in front of the camera at the lower left. It plays an intro,
talks and leaves with an outro, and each clip change is cross-faded by the pose blender at `inst+0x90`. Ported in
`src/dialog.c` (the holder), `src/level/ani.c` and `src/level/anim.c` (the blender, `anim_play`), and `src/view.c`
(`--view`). Checked live against the original with `tools/dialcmp.py` (§6) and `tools/shotcmp.py`. Written for ROADMAP
Phase 5 (2026-12-04).

## 1. The holder (type 110, vtable `0x4bd5c4`)

SetTypeInstance makes it with ctor `0x45c4a0` (size `0x2a4`). The ctor stores it in `[0x558638]`: one holder per
level, and the last one made wins. The dtor `0x45c550` clears the global. The reset (slot 1, `0x45c590`) zeroes the
six cards and `+0x288`/`+0x28c`, and sets `+0x298` = 35.0, which nothing in the class reads.

| Offset | Meaning |
|---|---|
| `+0x16c` | the cards: 6 objects (message 372) |
| `+0x184 + 8k` | the queue: clip id, then seconds into the talk (message 375); `k < +0x284` |
| `+0x284` | queue length; 373 empties it. Nothing bounds it, so a 33rd entry would overwrite it (the port stops at 32) |
| `+0x288` | the card on show |
| `+0x28c` | state: 0 none, 1 intro, 2 talk, 3 outro |
| `+0x290` | the intro's time left |
| `+0x294` | the talk's time left (373's hold), then the outro's |

**Messages** (handler `0x45c7c0`, slot 15; the record's `+8` is the holder, then the arguments):

| Id | Arguments | Code | Effect |
|---|---|---|---|
| 372 | holder, i, obj | `0x45c7df` | obj gets MocapCha (`App+0x50`, `0x435900`), `+0x9c` = `0x4d62ec`, `+8` and `+0x128` bit `0x20`, and a blender when it has none (`0x4348d0`); it becomes card i and is detached (`0x413b10`) |
| 373 | holder, i, t | `0x45c853` → `0x45c6c0` | show card i; the talk is held t × 0.01 − 1 s (at least 0) after the intro |
| 374 | holder | `0x45cc30` | stop: when a card is on show, detach it; state 0 |
| 375 | holder, clip, t | `0x45c8a2` | queue clip at t × 0.01 s into the talk |
| 376 | holder | `0x45c8dc` | in state 2, the talk ends now (`+0x294` = 0) |

The scripts send 372 for every friend of the level in their first ticks (Garden 1, Level_03 and Level_06 six). Then
373 [holder, i, 60000] (Garden, Level_03), [.., 0x3b9ac9ff] (Level_02) or [.., 700] (Level_06), and 376 when the
voice line is over. Level_06 also queues 375 [holder, 1022, 200].

**Start** `0x45c6c0(i, t)`. A card already on show is detached. State 1; `+0x288` = card i. It plays 1019 (MocapCha
clip 19) at speed 1, with 1020 queued three times (`0x435d70`). `+0x290` = one pass of 1019 (`0x435e30`: the length
over the speed, −1 when the card cannot play it), `+0x294` = t, and the queue is emptied.

**Tick** `0x45c5c0`. Game::Frame calls it at `0x40316d`, after the objects' ticks (`0x402990`) and the camera. Here dt
is the game's (`0x55a110`), which Game::Frame sets only later (`0x4032ef`): the frame before's ([VM.md](VM.md) §5):

- *state 1*: `+0x290` −= dt. When it goes from above 0.25 to 0.25 or less (`0x4bbf5c`), the card's face talks
  (`0x45cdb0`). At 0 or less, state 2. Then the card is placed.
- *state 2*: the queue (`0x45cb80`): each entry whose time is above 0 counts down. When it reaches 0 or less, the
  card plays its clip with 1020 queued and blends for 0.3 s. Then `+0x294` −= dt; at 0 or less comes the outro
  (`0x45c750`). The card is placed in both cases.
- *state 3*: `+0x294` −= dt. At 0 or less the card is detached and the state goes to 0, with no placing. Otherwise the
  card is placed.

**Outro** `0x45c750`: play 1023 once (queue −1), blend 0.3 s when there is a blender, `+0x294` = one pass of 1023,
state 3, reset the face (`0x45cd60`).

Earlier in the same frame `0x403124` calls `0x45cc10`, which detaches the card while a state is set. The objects'
tick list was built at the last render, so the card still ticks there. The tick then re-cells it. The port leaves
the early detach out: the card is attached at the same place by render time either way.

**Faces.** `0x45cdb0` makes the speaker talk (`0x47bf20(9, 0)`, [FACE.md](FACE.md) §2) and `0x45cd60` resets it
(`0x47bef0`). Each checks the card's class word first (slot 8 returns `&obj+0x164`): kind 1 or 2 (`& 0x1f`) and
sub-kind `0x40` (`& 0x7e0`). Type 200, the friends, passes.

**Other callers.** The voice/subtitle controller `0x4718b0` .. `0x471ec0` (§5) talks and resets through the holder
(`[0x558638]`). Types 321 (`0x456fa0`), 111 (`0x45e450`, which picks a friend with `0x45cc60`: the five indices
shuffled once, then one in turn, skipping the player's character `+0xba4`) and the slots `0x4643b0`/`0x4649e0` start
and stop cards directly. Type 111's, the gift's butterfly, is ported since step 145 ([COLLECT.md](COLLECT.md) §7:
`0x45c6c0(friend, the line's length + 0.5 s)`, `dialog_start`), type 321's since step 157, and the slots
`0x4643b0` / `0x4649e0` (type 340, the Garden's gift stands: `0x45c6c0(0, 1e10)`, then `0x45c750`, [COLLECT.md](COLLECT.md)
§9) since step 179.

## 2. Where the card goes (`0x45c920`)

The camera object is `0x4d6300` when viewport 0 is the render camera's (`0x40c280`), else the viewport's own
(`0x40c070`, `0x40c190`, `0x40c130`). It holds: `+0x04` the fov in degrees (70: across, at the game's 4:3), `+0x0c` three
rows c0, c1, c2, and `+0x30` the position. Live on Garden, c1 was up, c2 forward, and c0 = −right, where right is the
viewer's forward × up (`camera_axes`); the parallax reads the same object.

The card's `+0xc` and rows `+0x34`, `+0x40`, `+0x4c` become the eye and −c0, c2, c1. `0x413ab0` re-cells the card
there, so the card is filed in the sector of the camera, not its own. Then:

- s = tan(fov / 2) / tan(17.5°) (`0x4bd59c` = π/360; `0x4bd5b8` = 0.3054 rad), so 2.2208 at 70°. In the x87 at 24
  bits: fov × π/360 is a float; each tangent is `fsin` and `fcos` (not rounded by the precision control) divided by
  `fdivp`, which rounds once; then their float quotient. Type 210's fade computes s the same way (PLAYER_MOVE.md
  §14.1);
- scales `+0x58`, `+0x5c`, `+0x60` = s, 1, s;
- position = eye + 100 s · c0 − 190 s · c1 + 540 · c2 (`0x4ce388`, `0x4ce38c`, `0x4ce390`): 540 in front, below and
  to the left of the centre;
- `+0x64` = 0 and `+0x78` = 0, the pose (slot 3), then `+0x78` = 10.

372 sets `+8` bit `0x20` (drawn without the cull test) and `+0x128` bit `0x20` (SkinnedCartoon, FORMAT_VSH.md
§4.4), and its listener `+0x9c` = `0x4d62ec`: its render blocks go into that list, which the frame draws last, after
clearing the depth ([RENDER_STATES.md](RENDER_STATES.md) §2.1). So the world never hides the card: on MG_05 the port
drew it behind the floor's fog, cut at its hat, until step 168.

## 3. The pose blender (`inst+0x90`, `0x441dc0` .. `0x442410`)

`0x4348d0` makes it (`0x1b0` bytes, ctor `0x441dc0`): for the player (`0x4506d0`), the cards (372), and two more callers
(`0x454230`, `0x46b060`). Its fields:

| Offset | Meaning |
|---|---|
| `+0x00` | the instance |
| `+0x04` | the animation at the last count, −1 at the start (`0x441e50`) |
| `+0x08` | the clock's phase at the last count, 0..1 (`0x443d23`) |
| `+0x0c`, `+0x10` | the blend's length and its time left; −1 and 0 when idle (`0x441e50`) |
| `+0x14`, `+0x18` | two slot sets, 32 bytes per node: the track's quaternion, then its position |
| `+0x1c`, `+0x20` | the set each pose writes, the set it blends from (0 and 1 at the start) |
| `+0x24`, `+0x28` | the automatic blends: a table of 16-byte entries and their count (`0x441e70`, the player's; §3.1) |
| `+0x2c`..., `+0x1ac` | up to 16 layers of 24 bytes and their count (`0x4423c0`, `0x442400`; §3.2) |

- **Start** `0x442390(t)`: unless `+0xc` == `+0x10` (a blend started this frame and not counted yet), `+0xc` = `+0x10`
  = t and the two sets swap. The set the last frame wrote becomes the one to blend from.
- **Count** `0x441e90(dt)`: the clock `0x4438a0` calls it once per frame the instance is posed (`+0x64`), with the
  frame's dt (`0x443d14`), after the clip and its phase are known and before the pose. First the automatic blends
  (§3.1). Then, when `+0x10` > 0, it goes down by dt; otherwise `+0xc` = −1 and `+0x10` = 0. So the frame that starts a
  blend already poses at dt / `+0xc`. Last, `+0x04` = the animation `inst+0xd4`, and after the call the clock sets
  `+0x08` = the phase.
- **Pose** `0x441f70`: both walks call it, the mocap one `0x43e730` and the `.ins` one `0x43e1c0`. The mocap walk
  calls it for every node with a track and skips the others (`node+0x28` = −1). It samples the rotation (`0x43f1d0`) and the
  position (`0x43ec80`). With no rotation, the result is the identity and a zero position (`0x4cb428`, `0x50d38c`); no
  `.ani` track has a position without a rotation. While `+0x10` > 0, with r = `+0x10` / `+0xc`: rotation =
  slerp(from, new, 1 − r) (`0x442410`, the samplers' short-arc slerp with the lerp past |dot| 0.999), position =
  r · from + (1 − r) · new. The result goes into the write set. The walk then turns it into the node's matrix
  (FORMAT_ANI.md §4).

**Who starts one.** Type 110 (0.3 s, §1), type 190's mocap messages (`0x468c30`), the count's table (§3.1), and the
player's own calls, on the instance `0x452ee0` returns (her own, or the one she was moved to):

| Caller | Length | When |
|---|---|---|
| `0x47d8e0` | 0.3 s | the bumper's start (message 410, PLAYER_MOVE.md §7) |
| `0x47d500` | 0.3 s | the bumper's landing (state 3 → 0) |
| `0x451e10` (`0x452301`) | 0.2 s | the end of state 1 (`0x479a90`), after `0x479b70` and the jumper's reset `0x44cb40`; not ported |
| `0x454fb0` (`0x4552b6`) | 0.2 s | the end of tool 3's direct use, whose clip ran as a layer (§3.2); ported (TOOLS.md §9.2) |
| `0x47f750` | 0.2 s | from 0x454230's message handler, with `+0xb7c` = 1; not ported |
| `0x480020` | 0.2 s | the flight's start, tool 4 ("No Butterfly set for the dream..."): the butterfly's clip 1000 at speed 1, request 46; ported (TOOLS.md §10) |

### 3.1 The automatic blends (`0x441e70`, `0x441e90`)

The player's ctor (`0x4506d0`) gives her blender a table, and `0x454230` gives the same to an instance she is moved
to. The table depends on the level index (`[0x534cf0]+0x3f0`, VM.md §9.1):

| Level index | Levels | Table | Entries |
|---|---|---|---|
| 5 | MG_03 | `0x4cd568` | 21 |
| 1, 12 | MG_01, MG_06 | `0x4cd6b8` | 21 (the same as MG_03's) |
| 10 | MG_05 | `0x4cd808` | 12 |
| the rest | Garden, Level_01–08, MG_02, MG_04 | `0x4ccec8` | 106 |

An entry is {from, to, t, keep} (16 bytes, the flag a byte at `+0xc`); −1 matches any animation. When the
animation `inst+0xd4` differs from `+0x04` and `+0x04` ≥ 0, the count takes the first entry with from = `+0x04` or −1
and to = `+0xd4` or −1. It starts a blend of t (`0x442390`, which does nothing when a blend started this frame), and
with keep = 0 calls `0x435ce0(inst, +0x08)`: `+0xcc` = now − length / `+0xc4` × `+0x08`, so the new clip goes on at
the phase the old one had. The clock has already computed this frame's phase, so that shows from the next frame.

In the 106 entries: 0.25 s from the stands (1000, 1025) to 1007–1009, 1004, 1012 and the fidgets (1029–1031,
1049, 1050), and back; 0.2 s from a fidget to a walk's start (1001, 1003) and between the clips of 1002, 1004, 1024,
1041, 1007–1009, 1011 and 1013; 0.15 s from a walk or run (1002, 1004, 1024, 1041) to a stand. Only the ten entries
among 1002, 1004, 1024 and 1041 have keep = 0: a change of pace keeps her step. Seven entries have −1: into 1028,
1032 and 1035–1039 from anything (0.1–0.3 s), out of 1028 and 1035 to anything. The mini-games' tables blend 0.25 s
among 1000–1005 (and 1009 on MG_05).

**The port.** `AniBlend` (`src/level/level.h`) on `InsAnimState.blend`; `ani_pose_blend` (`src/level/ani.c`) is the
mocap walk with `blend_node` = `0x441f70` without layers. The port counts `+0x10` (`AniBlend.left`) down as the
original does, at the first clock of each frame (`blend_count`) by the clock's dt, and poses at 1 − `+0x10` / `+0xc`.
Until 2026-12-12 (step 108) it counted from the start time with the viewer's 0.01 s ticks as its frames, which put
her pose (and the tool at her hand) up to 11 units off under `--vm-frames`. The cards and the
player have a blender (`src/view.c`: the class start of type 1 gives it her level's table, `player_autos`). The count's
first half is `blend_count` in `anim_clock` (`src/level/anim.c`). As the port clocks an instance more than once a frame,
`0x435ce0`'s new start is kept and set at the next frame's first clock, unless something set `+0xcc` in between (as the
original's later write would win). Of the player's own calls the bumper's two and the wand's are ported. Type 190's
blends are not ported; the layers are (§3.2). The port starts the slot sets at the identity; the original leaves them as `operator new`
returns them, and poses the card before any blend can read them.

### 3.2 The layers (`0x4423c0`, `0x442400`)

A layer is 24 bytes: {f32 w, f32 t0, f32 t1, i32 a0, i32 a1, i32 bit}. `0x4423c0(&layer)` copies one to `+0x2c` +
24·`+0x1ac` and counts it, unless 16 are there; `0x442400` sets `+0x1ac` = 0. Its only callers: her `0x47dc90`
clears them each frame before the tools' uses (`0x47de46`, on the instance `0x452ee0(0)`), and tool 3's direct use
adds {1, 0, the length of request 31 − `+0xcf8`, her `+0xd4`, 1016, 29} while its clip runs (`0x455235`,
[TOOLS.md](TOOLS.md) §9.2). The frame poses her after the tools, so the layer of the frame is the one drawn.

**In the pose** `0x441f70`, for a node with a track: each layer with bit ≠ −1 whose bit is set in the node's `N+0x1c`
samples a0 at t0 (rotation into the result, position into its position) and a1 at t1, a failed sample giving the
identity or 0, then rotation = `0x442410`(a1's, a0's, 1 − w) into `0x5d2b30` and position = (1 − w)·a0's + w·a1's.
The last such layer wins. With any such layer the node's own sample is skipped, its rotation counts as found (`arg6`
= 1) and its position as not found (`arg7` stays 0: the walk takes the node's offset from its parent, FORMAT_ANI.md
§4), though the layer's position goes to the slot set. The blend (§3) then runs on that result as usual.

**`N+0x1c`** ([FORMAT_INS.md](FORMAT_INS.md) §2.1) is the node's `N+0xc` ORed with those of all its ancestors. On
Charlotte's 65 tracked nodes (Level_07) bit 0 is everywhere; Spine01 brings 0x40000000 and Spine02 0x80000000 (the
upper body, head and hair), R_Shoulder 0x20000000 (bit 29: the right arm and hand), R_Wrist 0x10000000 (her hand,
where the tools go), L_Wrist 0x08000000, R_Ankle 0x04000000 and L_Ankle 0x02000000.

**The port.** `AniBlend.layer` / `nlayer` (`src/level/level.h`), `ani_blend_layer`, `ani_blend_layers_clear` and
`layer_node` in the mocap walk (`src/level/ani.c`), `InsNode.mask` from the loader (`src/level/ins.c`); `src/view.c`
clears her layers before the tools' uses and `wh_layer` adds the wand's.

## 4. The port (`--view`)

- `src/dialog.c`: the holder (`dialog_msg` = `0x45c7c0`, `dialog_tick` = `0x45c5c0`, `dialog_place` = `0x45c920`'s
  matrix). It reaches the cards through a host (`DialogHost`) that `src/view.c` fills in.
- `src/view.c`: type 110 at its class start makes `World.dial`. Messages 372..376 go to it; 372 also gives the card
  MocapCha, its blender and bit `0x20`. The tick runs after the classes' (`class_tick`). `dial_place` writes the
  card's matrix into `Obj.rows` (`Obj.placed`, read by `obj_base`), re-cells it at the eye and poses it at once.
- The camera object (`cam_obj`, also the fade's) is camera 0's holder once the game camera runs: its rows r (up ×
  forward), u, f, its eye and its fov across, as `src/camera.c` keeps them, in `--time` runs too. With the free camera
  (`--cam`, the window's G, `--vis-pos`) it is `World.cam` (`cam_object`): rows −right, up, forward of the viewer's
  camera, and the fov across at 4:3 from `--fov` (55.41 gives the game's 70).
- `dialog_scale` is s as the x87 computes it (§2), shared with the fade's `lossfade_place`.
- `anim_play` = `0x435d70` and `anim_pass_len` = `0x435e30` (`src/level/anim.c`); type 190's messages use them too.

Differences:

- The original's VM clock starts with two long frames after the load (0 → 0.10 → 0.19 s). The viewer's ticks are
  0.01 s, so everything the scripts start at a given tick comes about 0.2 s earlier in VM time (§6).

## 5. The voice and subtitle controller (`0x4718b0`)

The function writes "m_fTimeSynchroStream". It runs every frame (`0x44cac0`) and has 6 states (`+0`). It plays a
voice line from the table `0x4cfed8` (32 bytes per line, one length per language at `0x4cfee0`, the language
`App+0x18c`) on the stream `[0x50ba54]`, and draws its subtitle box (`0x471fc0`, colours `0xffff0000` and
`0xffff66cc`). When a line starts it makes the speaker talk (`0x471de0` → `0x45cdb0`). When the line ends it resets
the face (`0x471e60`). While no line is starting or playing (`+0xc` and `+0xd` clear) it resets the speaker's face
every frame. `0x471c80` starts a line; its callers are `0x44aab0` (the App), types 321 and 111, and type 340's `0x4643b0`/`0x4649e0`.

So in the original a friend talks for as long as her voice lines last: twice on Garden (1.29 s from the holder, 1.26 s
from the voice), on Level_03 through several lines. Since 2026-12-05 the controller's timing and talking are
ported ([VOICE.md](VOICE.md), `src/voice.c`); the sound and the box are not.

## 6. Checks

**Events** (`python tools/dialcmp.py LEVEL`). The original runs under `tools/vmtrace.py`, with breakpoints on the
start, the talk and reset (told apart by return address from the voice controller's, which are logged as VTALK and
VRESET), the queue, the outro, the end, the blends of the cards and the placing (the camera read and the matrix
written, once a second). `StrawberryRE.exe --view LEVEL --time S --anim-log FILE` writes the same lines.

Results (2026-12-04):

| level | events orig / viewer / same | viewer vs original | card matrix from camera, orig / viewer |
|---|---|---|---|
| Garden (25 s) | 6 / 6 / 6 | −0.18 .. −0.24 s | 0.041 / 0.0001 |
| Level_06 (22 s) | 8 / 8 / 8 | −0.19 .. −0.25 s | 0.030 / 0.016 |

- In both runs the intro lasts 1.06–1.08 s up to the talk (MocapCha clip 19 less 0.25 s). On Garden the talk is held
  for the 12 s between 373 and 376; on Level_06 it lasts 6 s and the queued 1022 starts 2 s into it. The outro
  (clip 23) takes 1.17–1.21 s, measured in frames.
- The offset is the start of §4. The original's events come at its frame times (0.04–0.05 s apart).
- The original's matrices fit the formula of §2 within 0.04 (its camera is read at the call, and both are printed with
  4 decimals at coordinates in the thousands).

**Picture** (`python tools/shotcmp.py --level Garden --wait 6`): the original at 6.1 s of Garden, in the middle of the
talk, and `--view` with its camera. The card stands at the lower left in both, at the same size and pose, mouth open.
The class-object cull agrees on all 12 listed objects, the card included. Not drawn in the viewer: the subtitle box
(§5). The viewer's blend from talk to outro (`--time 11.9, 12.15, 12.5`) turns the card without a jump.

**The camera object** (2026-12-12, step 122): with camera 0's holder, the viewer's `--time` runs read the original's
camera. dialcmp `--view-only`: Garden's first DCAM and DCARD lines are the original's in every printed digit (eye
−2634.6335, 455.3864, 1148.8685, fov 70, the card at −3006.0056, −30.1749, 767.7244, scale 2.2208); before, the card
stood in front of the free camera's corner (−10085.8, 4183.0, −12240.2). On Level_06 the camera's pitch is 0.003 off
the original's and its fov ramp runs 0.1 s early (the VM clock), and the card follows it. The formula's fit is 0.04 in
both, the 4-decimal print's limit.

**Frame by frame** (2026-12-17, step 185; `--frames`). Both sides also write a DX line at each placement once the
card is posed (`0x45cb6d`): the holder's state `+0x28c`, the intro's timer `+0x290` and the hold `+0x294`, the game's
dt `[0x55a110]`, the camera `0x45c920` read (fov, eye, c0..c2; the original's from `0x45ca54`) and the card's `+0xc`,
axes `+0x34`, `+0x40`, `+0x4c` and scales `+0x58..`, the floats as raw words (the viewer with `--dial-log`, through
the host's `trace` and `dialog_place_parts`). With `--frames` the viewer runs the original's frames (a fresh run's
`trace_dial_LEVEL.txt` has them) and the DX lines are paired by (card, VM time, nth placement) after 10, every field
exact. Fresh runs, each card's every placement equal to the original's:

| level (s) | events orig / viewer / same | DX placements equal |
|---|---|---|
| Garden (25) | 6 / 6 / 6 | 1,888 of 1,888 |
| Level_02 (10) | 6 / 6 / 6 | 759 of 759 |
| Level_03 (17) | 6 / 6 / 6 | 1,414 of 1,414 |
| Level_06 (22) | 8 / 8 / 8 | 1,212 of 1,212 |
| MG_01 (40) | 18 / 18 / 18 | 3,778 of 3,778 |
| MG_04 (29) | 16 / 16 / 16 | 2,440 of 2,440 |
| MG_05 (18) | 6 / 6 / 6 | 1,630 of 1,630 |

All events come at the original's labels. MG_04's second card (373 with t = 99999999) was held 999999 s in the port
and 999998.9375 in the original: `0x45c853` loads t with `fild` (exact) and multiplies by 0.01f with one rounding to 24
bits, where the port's `(float)t * 0.01f` rounded t to 1e8 first. The handlers that scale a message's int this way
(373, 375, NpcPath's 304, the dream tank's, the music's and the ambience's) use `eko_arg_k` now (`src/ekovm.h`), the
same as before for |t| up to 2^24.

**Faces** (`tools/facecmp.py --view-only`): Garden's friend now changes face 132 times in the viewer and 125 in the
original (20 before the port). Level_06's speaker: 77 and 76. Level_03's: 26 and 92, because there the voice lines make
her talk again (§5).

**Unchanged:** `tools/movecmp.py` on Garden, Level_03, Level_07 and MG_02 and `tools/animcmp.py` on Level_03,
Level_07 and MG_02 give the same results as before. On Garden, animcmp aligns 12 of 15 requests (12 of 13 before)
with 5 fidget picks in the viewer (4 before). The talking face draws more `rand()` numbers, so the shared stream moves
(FACE.md §6), and every pick still follows its formula.

**The player's blends** (`python tools/blendcmp.py LEVEL`, 15 s; 2026-12-05). The original breaks on `0x442390` for
her blender (logging the caller) and on `0x435ce0`; the viewer logs the same from her clock (`--anim-log`). The
alignment is `difflib`'s on (length, from, and to for the table's blends):

| level | original / viewer / same | what differs |
|---|---|---|
| Garden | 4 / 3 / 3 | the original's first frames play 1025 before the stand (request 1) |
| Level_02 | 8 / 6 / 4 | that start; the fidgets come at other times (the `rand()` stream) |
| Level_03 | 12 / 13 / 9 | that start; the viewer jumps (1004 → 1007) 0.05 s before the bumper |
| Level_04 | 4 / 4 / 3 | that start; the fidget's time |
| Level_07 | 5 / 5 / 3 | that start; the fidgets |
| MG_02 | 7 / 3 / 3 | that start; at 13 s the original walks again for 0.1 s |
| MG_03 | 0 / 0 / 0 | |

Every blend on both sides comes 0.07–0.11 s early, the offset of the original's two long first frames (§4).
This covers the table's walk/stand, jump/fall/landing (1004 → 1007 → 1009 → 1004) and fidget entries, and the
bumper's own 0.3 s starts at the flight and the landing. The differences are all in the requests, the same before
the port (`tools/animcmp.py` on Garden, Level_03, Level_07 and MG_02 gives the same results with and without it). No
run changed pace between 1002, 1004, 1024 and 1041, so the phase sync (keep = 0) has not been seen live on either side.
`movecmp` on Garden, Level_03 and MG_02 and `dialcmp` on Garden and Level_06 are unchanged.
