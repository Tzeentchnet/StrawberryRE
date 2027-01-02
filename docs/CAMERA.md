# The game camera

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe places the camera a level is seen
through. It covers camera 0's three holders, their motion manager, the motions the scripts use (at an instance, the
slide and the rail along a trajectory, the circle the mini-games ride in, and the 2DCAMERA that follows the player),
the cinematic holder, the interpolators, the shake, and the scripts' messages 500..564 and 1057, 1058 and 1105. The recomp ports it in `src/camera.c`; `src/view.c` (`--view`) feeds it and draws through it. Written for
ROADMAP Phase 5 (2026-12-06).

## 1. The cameras and their holders

There are four cameras, at `0x4da4f0 + i × 0x41e8`; one player uses camera 0. Each camera has three holders and a
selector at `+0x41e0` (`0x4de6d0` for camera 0):

| Holder | Address (camera 0) | Vtable, update | Used |
|---|---|---|---|
| A, the free one | `0x4da4f0` | `0x4bbd64`, `0x40f910` | selector 0: its motion, then its yaw and pitch (input) |
| B, the scripts' | `0x4dbac0` (`+0x15d0`) | `0x4bbd5c`, `0x40e3e0` | selector 1: its motion and a look-at |
| C, the cinematic one | `0x4dd108` (`+0x2c18`) | `0x4bbd54`, `0x40f7c0` | selector 2: an object's camera node |

The level's load (`0x406a20` → `0x40bed0`) resets every holder and sets the selector to 0. The renderer reads the
selected holder through the getters `0x40bfe0` .. `0x40c1f0`, which take A, C or B for selector 0, 2 or anything
else.

A holder (CCactusCamera):

| Offset | Field |
|---|---|
| +4 | fov, degrees across at 4:3 |
| +8 | fov0, the fov when no glide runs (80 from the init `0x40dc20`; message 501) |
| +0xc, +0x18, +0x24 | right (up × forward), up, forward |
| +0x30 | the eye |
| +0x3c | the motion manager M (CCactusCameraMotionManager) |
| +0x154c | the eye's interpolator (message 503) |
| +0x1580 | the fov's interpolator (message 506) |
| +0x15b4, +0x15b8 | near 6, far 69500 |
| +0x15c0 | the eye mode: 1 while 503's glide runs |

Holder B only:

| Offset | Field |
|---|---|
| +0x15c4 | the look-at's instance vector (message 502). In holder C, the cinematic object (`0x4de6cc`) |
| +0x15c8 | the look-at's target this frame |
| +0x15d4 | the offset (0, h, 0) |
| +0x15e0 | the look-at |
| +0x15ec, +0x1620 | the look-at's interpolator and mode (message 504) |
| +0x1624, +0x1628 | the zoom and its width (message 505) |
| +0x163c | up, (0, 1, 0) |

## 2. A frame

`Game::Frame` (`0x403000`) runs these steps in order:

1. the players (`0x4028b0`): each one's update (`0x451e10`) and `0x455ab0`; then slot 3 (the pose and the draw) of
   each of her instances (`0x452ee0(i)`); then **her slot 4** (`0x451a60`, vtable `+0x10`), which sets her `+0x2d0`
   (§3);
2. `0x4025d0` → `0x44bc40`: the feed, then `0x40c300`, every camera with the frame's dt (`Game+0x68+0x28`);
   then (`0x4030f1`) the frame's object list and its cull, `0x4026a0` → `0x4147b0`, from the camera's new eye
   ([FORMAT_INS.md](FORMAT_INS.md) §9);
3. the objects (`0x402990`: slot 6 of each object of the frame's list, then slot 3 and slot 4 of those that passed
   the cull). With a player in the game, these two loops leave out every object whose class word (slot 8, `+0x164`)
   has kind 1 (`& 0x1f`): her and her instances, which step 1 has done;
4. the VM's tick and the message drain (`0x402600`).

So the camera sees the messages of the previous frame's tick, and the player's `+0x2d0` as her slot 4 set it in the
same frame, after her update. The follow camera adds its lead to that vector in place (§4.3), and it stays so until
her slot 4 of the next frame.

- **`0x40c320`.** It skips a camera whose selected motion kind is 0, unless the selector is 2.
- **The feed (`0x44bc40`, for a player).** It takes the manager M of the holder the selector gives (`0x40bfe0`), so
  the cinematic holder's while that one is selected. Kinds 6 and 9 have their own parts first (§3.4, §3.6); then,
  whatever the kind:
  - **M+0x194, the camera height's factor** (`0x44c5ba`). With a = the follow's distance (`0x40f620`, its `+0xd4`)
    × 0.00125:
    - with the feed's byte `+0x78` set and the second stick's y below −0.2 (action 0x18), it gains −y × dt × 2a,
      up to 2a;
    - else with the byte and y above 0.2 (action 0x19), it loses y × dt × 2a, down to 1;
    - else it drifts back to 1 at a per second.

    The byte is 1 from the level's start (`0x44b7b2` in `0x44b760`, which also runs when she starts again after a
    loss), and message **1105** [0 / 1] of the 1000-range switch (`0x44aaf7`) clears or sets it; the scripts of
    Level_02..06 and Level_08 send it 134 times. Only a pad's second stick gives actions 0x18 and 0x19
    ([INPUT.md](INPUT.md) §3.2), so the keyboard cannot move it.
  - When the player's steering `S+0x134` (the half turn's timer, PLAYER_MOVE.md) is ≤ 0, it sets M+0x180 to
    minus her facing (`S+0x10`, read by `0x44caf0`) and M+0x18c to her `+0x29f` (backwards).

**The first tick.** The level's first frame runs the VM's tick with the clock still at 0, and the next tick is +10
(`vmtrace`: `TICK time=0`, then `time=10`). MainLoad has already run one quiet tick at time 0 during the load
(VM.md §5), and the objects' walk comes before the frame's tick (NPC.md §6.1). Level_01 depends on it:

- At time 0, a volume trigger (object 1810, `VOL_ACTOR_F2 547 1`) sends 500 [0, 1] and 521.
- At time 10, the cut-scene's thread (object 1678, behind `DELAY 1`) sends 550, and holder C stays selected.

A first tick at time 1 runs both in one tick. 550 comes first in that tick, and the volume's 500 then takes holder B
back.

The first frame is 0.1 s long and walks before the tick at 0 (VM.md §5): the cameras run once in it, and what that
tick sends (521, 528, 560) takes effect at 0.1 s of the clock. On Level_08 the kind-2 eye then glides from the
instance's posed vector, not from (0, 0, 0) (§8).

## 3. The motions

The motion manager runs its kind's update through `0x40df10` → motion(dt, ctx, M, out). Every setter calls it once
with dt 0. M+0x1504 is the motion's eye.

| Kind | Message | Object, vtable, update | |
|---|---|---|---|
| 1 | 520 [cam, inst] | M+0x19c, `0x4bbd88`, `0x40e0d0` | a fly camera (§9.1); never seen |
| 2 | 521 [cam, inst] | M+0x1a0, `0x4bbd84`, `0x410d40` | the eye at the instance's slot-16 vector (M+0x10) |
| 3 | 522 [cam, inst, path, speed] | M+0x1a4, `0x4bbd80`, `0x410c70` | the slide, §3.2 |
| 4 | 527 [cam, inst, path] | M+0x1a8 | "SET_CAMERA_MOTION_RACE" (`0x40c600`); no script sends it |
| 5 | 523 [cam, inst, path, a, b], 530 [.., c] | M+0x20c, `0x4bbd7c`, `0x4108a0` | the rail, §3.3 |
| 6 | 526 [cam, inst] | M+0x210, `0x4bbd78`, `0x40fd00` | the circle, §3.4 |
| 7 | 524 | M+0x21c, `0x4bbd74`, `0x410670` | not ported; no script sends it |
| 8 | — | M+0x220, `0x4bbd70`, `0x410440` | nothing sets it (§9.1) |
| 9 | 525 (→ 526) | M+0x230 | a camera behind her that the second stick turns, §3.6; nothing sets it; not ported |
| 10 | 528 [cam, inst] | M+0x1330, `0x4bbd6c`, `0x40ed60` | the 2DCAMERA, §4 |

The objects are the manager's members; each update is called as (dt, ctx, M, out) and reads its fields in M itself.
The setters take the holder `0x40c2c0` and the selector give, set the kind (`0x40df00`), fill the fields and run the
update once with dt 0 (`0x40df10`).

Of these the scripts send 522 (Level_04, Level_06, Level_08, MG_01, MG_03, MG_05, MG_06), 523 (Level_05, MG_02) and
526 (MG_01, MG_02, MG_03, MG_05, MG_06).

An instance argument's slot 16 is `0x40dd20` (`+0xc`) for most objects. The player's is `0x454bd0`, which answers
`+0x2d0`. Her slot 4 (`0x451a60`) sets `+0x2d0` each frame, before the feed and the cameras (§2), to:

- the world position of her first mesh node with the node flag 2 (`0x435360(2, m, 1)`);
- else her feet (`+0x240`);
- `+0xa78`, a vehicle, is not ported.

The scripts also name the `.ins` file's CAMERA points ([FORMAT_INS.md](FORMAT_INS.md) §5): objects with a
position and a slot, and no model. Garden's 521 [0, 625] is one.

### 3.1 The interpolator (CCactusInterpolator, 0x34 bytes)

- `0x4134e0` starts it over a length, and `0x413540` at a speed (length per second).
- `0x413620` steps it with the functions of `0x413580`:
  - 0, linear;
  - 1, (e^u − 1) / (e − 1);
  - 2, log10(9u + 1).
- The state is 0 idle, 1 running or 2 arrived. A step in state 2 copies the target, sets the state to 0 and answers
  0.
- The target is a pointer, read again at every step. A length below 1e−4 starts it in state 2.
- Messages 503, 504, 506 and 560 take [kind, n]:
  - kind 0 is n per second;
  - kinds 1, 2 and 3 run over n / 100 s with the functions 0, 1 and 2.

### 3.2 The slide (kind 3, `0x410c70`)

522's path is an instance with a trajectory (`+0x8c`, FORMAT_INS.md §4; "SET_CAMERA_MOTION ... n'a pas de polyline"
without one). `0x40c510` keeps the path in M+0x14, the vector in M+0x18, the speed in M+0x34 and the state M+0x38 = 0.
The nearest point is `0x4402d0(v, out, 0, −1, 1)` (PLAYER_MOVE.md §2.2).

- State 0: M+0x28 (the last eye) and M+0x1c are the point nearest the vector; then state 1.
- State 1: M+0x1c = the nearest point again, and the interpolator M+0x3c starts at the speed (`0x413540`, linear) from
  M+0x28 to M+0x1c and steps. Running (1) gives state 2.
- State 2: it steps on, toward the M+0x1c it had; arrived (2) gives state 1.
- Then M+0x28 = the eye.

So the eye moves in a straight line toward the path's point nearest the instance, at the speed, and aims again only
when it gets there.

### 3.3 The rail (kind 5, `0x4108a0`)

`0x40c6e0` keeps the path in M+0xe0, the vector in M+0xe4, b in M+0x100, a in M+0x104, c in M+0x144 (523: 0.5; 530:
its last argument) and the state M+0x108 = 0.

**The point `0x410a90`.** q is the path's point nearest the vector (`0x4402d0`), d the vector − q and L = |d|. P is q
moved by d × min(1, a / L) in x and z. The segment is the first i whose direction e (normalized in 3D) has
e · normalize(q − pᵢ) > 0.999 (`0x4bbda8`). The point is (P.x − b eₓ, q.y, P.z − b e_z) and the answer i + 1, or 0
(nothing written) when no segment has q.

- State 0: M+0xf4 and M+0xe8 = the nearest point, then M+0xe8 = the point and M+0x140 its segment; state 1.
- State 1: a point and segment s (0: the motion stops, the eye stays). If s differs from M+0x140, M+0xe8 = the point
  and the interpolator M+0x10c starts over c s (`0x4134e0`, linear) from M+0xf4; running, it is state 2, else
  M+0xf4 = the eye. If s is the same, the eye and M+0xf4 = the point. M+0x140 = s.
- State 2: M+0xe8 = the point (so the glide's target moves), a step; arrived, M+0xf4 = the eye and state 1.

The eye is set back b along the path from the point nearest the instance, pulled toward the instance by at most a,
at the path's height, and glides over c s when the segment changes. MG_02 sends a = 20000 with b = 300, 400 or 1200; Level_05 a = 100, b = 800.

### 3.4 The circle (kind 6, `0x40fd00`)

**The setter** `0x40c800(cam, v, dir, init)` keeps the vector in M+0x148 and, with init, runs `0x40fc70`. Message 526
[cam, inst] gives dir = the selected holder's eye (`0x40c070`) − the instance's vector, normalized.

MG_05 sends 526 [0, player] in its init code (traced 2026-12-09, a breakpoint at `0x40d5fb`). The load has reset
every holder (`0x40bed0`: kind 0, eye (0, 0, 0)), and her vector `+0x2d0` is still the ctor's, her `.ins` position
(−46.29, 411.0, −26.33; PLAYER_MOVE.md §4), since her start runs after the init script. So dir = −that, the angle
0.51719, and the first eye (−4617.07, 498.89, 2825.44) once her ride's frame has put the vector on the rail. The
viewer had her vector at (0, 0, 0) there, so dir was 0 and the angle π/2: the eye 300 off for the first 0.5 s
(camcmp's median over 0..0.49 s 301.7, now 0.000, max 17.1 between the two sides' frames).

**The init `0x40fc70`** (on M+0x148): M+0x14c = 0, the height M+0x160 = 0, the radius M+0x164 and the object's `+4`
= 300 (`0x4c5fe8`), the tilt M+0x168 = 0, the free turn M+0x16c = π/2, the turn M+0x170 = 4π, the bytes M+0x15c =
M+0x15e = 0 and M+0x15f = 1 (the ray), M+0x174 = 0, and the angle `+8` = the yaw of dir (`0x4474e0`, (cos a, 0, sin a)
along dir).

**The update** (dt, M, out):

1. With neither M+0x15c nor M+0x15d, a += M+0x16c × M+0x14c × dt (nothing sets M+0x14c).
2. Else, with t the yaw of M+0x150 and s the way of the shorter turn (`0x4473c0`): g = the angle between them
   (`0x447400`) / π, kept in 0.2 .. 1; a += g × M+0x170 × s × dt, wrapped into [0, 2π). If the way to t changed, a =
   t. With M+0x15e, a = t; else a = t when it has reached t (a ≥ t turning up, a ≤ t turning down, less than π
   apart). Either way M+0x15c and M+0x15d are cleared.
3. a is wrapped again; v = (cos a, 0, sin a) is turned up by M+0x168 about v × (0, −1, 0) (`0x4103d0`, `0x40f660`).
4. The radius `+4` goes toward M+0x164 at 450 per second (`0x4bbdd8`), up or down.
5. The eye is the vector + (0, M+0x160, 0) + radius × v.
6. With M+0x15f, the ray `0x416410` from the raised vector to the eye. A world polygon, or an object unless its `+8`
   has 0x100 (`0x40fcd0`; such an object gets `+8 |= 0x40` and the ray is cast again), cuts it: the eye goes out to
   M+0x164 along the same way and is cast again, the offset is scaled by the fraction (the second's, if that hits),
   and the radius is its length. With M+0x174, the eye's y is kept at or below M+0x178. A hit then moves it 5 along
   the polygon's normal, and `0x415360(eye, 10)` pushes it out of the world (the push in `0x4ec1d4`).

**The feed** (`0x44c202`) sets, before the cameras each frame: M+0x170 = π, M+0x15d = 1, M+0x150 = the player's
`+0x40` axis (minus her facing, read in the original on MG_01), M+0x15e = M+0x15f = 0. So the ray runs only in the
setter's own pass. Then by the level index (VM.md §9.1):

| Index | Level | |
|---|---|---|
| 5 | MG_03 | M+0x164 = 250 |
| 10 | MG_05 | M+0x160 = 200, M+0x164 = 810 |
| 3 | MG_02 | the second stick (below) |
| other | MG_01, MG_06 | M+0x164 = 300 |

MG_02: the second stick's y (actions 0x18 below −0.2, 0x19 above 0.2) moves the tilt M+0x168 by its value × dt, kept
in 0.2 .. 0.7 (`0x4bc318`); its x (0x16, 0x17) moves `0x5349b8` by its value × dt, within ±1.5. M+0x150 = minus the
first row of the turn by `0x5349b8` about y, holder B's offset (`0x40e380`, `+0x15d4`) = (0, (1 − tilt) × 350, 0),
M+0x15c = 1, M+0x160 = tilt × 1000, M+0x164 = 800 and M+0x15e = 1. Without a stick that is the tilt 0.2, the height
200, the angle π and the look-at 280 above her.

**The vector.** The player's slot 16 is `+0x2d0`, and on a ride her slot 4 (`0x451a66`) sets it to her point on the
trajectory `+0xa80` (MINIGAME.md §1), on MG_05 plus "decal Y target" (the tweak `0x4cd8c8`, −100, registered by
`0x41b850` with the step 20) to y.

### 3.5 The forks' snaps

A fork (type 330, MINIGAME.md §3) moves the player's camera twice:

- 396 (`0x45e0c0`, state 1 → 2): `0x40ca00(cam, fork+0x170)`, kind 2 at the fork's `+0x170`, which then gets the eye
  `0x55a118`. State 2 raises it by `+0x17c` × dt, and `+0x17c` = 0, so the camera stays where it was and looks on.
- The end of state 2 (`0x45dcc4`): `0x40c800(cam, her slot 16 vector, minus her facing, 1)`, the circle again behind
  her.

### 3.6 Kind 9 and messages 540..542

Kind 9's object is the manager's M+0x230. RouteMessage renames its setter 525 to 526, so nothing selects it. What
was read of it:

- **Its parameters.** `0x413300(a, b, c)` sets `+0xef0`, `+0xef4` and `+0x14` to a, `+0xee8` to b and `+0xeec` to c.
  The feed's reset (`0x44b8b0` → `0x413330`) gives 400, 100 and 150. `0x413280` keeps the five values in `+0x10ec`..,
  and `0x4132c0` puts them back.
- **Messages 540 [cam, a, b, c], 541 [cam] and 542 [cam]** (`0x40d857`, `0x40d8c3`, `0x40d91a`) call those three on
  the selected holder's manager. No script sends them.
- **The feed's part** (`0x44bd4a`): M+0xd8 = 2, 1 or 0 by her state; a direction M+0xc8 from her facing, or turned
  about y by the second stick's x (actions 0x16 / 0x17, or the keys' 0x10 / 0xf as ±1).

These are not the shake, which is the scripts' holder's own (§4.4).

## 4. The 2DCAMERA (kind 10)

The init `0x40e930` (from 528, with the instance's `+0x40` axis) sets the following:

- **Unlocked.** M+0x190 and M+0x194 are 1, and the coefficient is 0.5.
- **The direction.** d is the axis, and side0 is the axis turned −45° about Y.
- **Each parameter.** Each parameter's interpolator starts at its default (§4.1).

### 4.1 The parameters (message 560 [cam, p, v, kind, n], `0x40eb10`)

| p | Name (the scripts' constants) | Default | |
|---|---|---|---|
| 0 | DIST_CAMERA_TARGET | 800 | the side distance |
| 1 | HEIGHT_TARGET | 200 | added to the target |
| 2 | HEIGHT_CAMERA | 200 | added to the eye |
| 3 | COEFF_INTERPOLATION | 0.5 | n × 0.01, at once; ≤ 0.02 gives 0 |
| 4 | DIST_FRONT | 200 | the lead when she goes forward |
| 5 | DIST_REAR | 0 | the lead when she goes backward |

v = −1 is the default. Each value glides from where its interpolator is now. Message 560 is the scripts' most
common camera message (1,049 sends). Her loss handler `0x453890` sends one more for its kind 4, 560 [cam, 3, 1, 1,
0], which stops the follow's turn; the handler is not ported.

### 4.2 The update (`0x40ed60`)

1. If the backwards byte M+0x18c differs from the one D keeps (`+4`), d flips.
2. **The turn.** The loop is `acc += dt; while (acc > 0) { w = turn_toward(d, w, coef); d = w; acc -= 0.002 }`,
   where w is M+0x180 (minus her facing). After the first pass w is d, so it turns **once per frame**, whatever the
   frame's length.
   - `turn_toward` (`0x40f300`) turns d toward w by min(θ × coef × 0.075, θ) about the axis b × a (not normalized).
     The quaternion is conjugated, and its matrix (`0x40f660`) is built with the factor 2 / |q|².
3. side = w turned by (0, sgn × sin 45°, 0, cos 45°), with sgn = 1 when backwards and −1 otherwise.
4. eye = target + HEIGHT_CAMERA × M+0x194 + side × (M+0x190 × DIST_CAMERA_TARGET).
5. **The target moves in place.** It gains (0, HEIGHT_TARGET, 0) plus the lead, and so does the eye. The lead is
   w × −blend, negated when backwards. The blend glides over 2 s (function 2) between DIST_FRONT and DIST_REAR when
   the backwards state changes.
6. **The lock.** Message 563 [cam, mask] locks the eye: mask 1 keeps its height and mask 2 keeps x and z. Message
   564 glides the eye back over 1 s (function 2) and unlocks.

### 4.3 The scripts' holder (`0x40e3e0`)

1. **The fov.** It is the fov glide's value, or fov0.
2. **The eye.**
   - In eye mode 0, the eye is the motion's eye.
   - In mode 1 (503), the eye glides from where it was toward the motion's eye, which goes on moving. When the
     glide arrives, the mode goes back to 0.
3. **The look-at.** It is the instance's vector (502) plus the offset; while 504's glide runs, it glides toward
   that.
4. **The axes.** f = normalize(look + the shake − eye) (§4.4). If |f · up| < 0.999, r = normalize(up × f) and
   u = f × r; otherwise u is rebuilt from the last r.
5. **The zoom** (505). It sets the fov to 2 × atan(w / 2 / distance), with the distance to the look-at itself.

### 4.4 The shake (`0x40e760`)

The scripts' holder has four more fields:

| Offset | Field |
|---|---|
| +0x162c | the length T, seconds |
| +0x1630 | the clock t |
| +0x1634 | the step waiting to be taken (0 from the init `0x40e2d0`) |
| +0x1638 | the size A |

- **The start.** `0x40e720(T, A)` sets T and A and clears the clock. Its callers:
  - `0x489570(cam, T, amp)`, with A = amp × 0.01 × 0.05. Message **1058** [cam, n, amp] of the 1000-range switch
    (`0x44b2f1`) calls it with T = n / 100; so does MG_05's crash (`0x47effe`), with (0, 0.5, 30).
  - `0x489530(cam, T, amp)` → `0x40dbb0`, with A = amp × 0.05. Message **1057** [cam, n, amp] (`0x44b2cb`) calls it.
    No script sends 1057.
- **The timer.** Both first take an entry of the particle pool's list T ([PARTICLE.md](PARTICLE.md) §1) with the
  life T, the camera in `+0x1c` and the update `0x4895d0`. With the list full they do nothing at all. Each frame
  the entry lives, the update gives the pool's dt to the holder's `+0x1634` (`0x40dbf0` → `0x40e750`). The pool's dt
  is 0 in the pause, so the shake stands still there.
- **The frame.** With a step waiting, t takes it and the step is cleared. While t is not past T, with d the distance
  from the eye to the look-at and k = 1 / (T + 1), the holder adds (0, y, 0) to the point its axes look at:

  y = sin(50 t) × d × (1 / (t + 1) − k) × A / (1 − k)

  The look-at `+0x15e0` itself is not changed. So the picture nods at 50 rad/s (about 8 Hz) by at most A radians,
  dying out at T. The pool's walk comes after the cameras in a frame, so the first step is taken a frame after
  the start.
- **Only the scripts' holder.** The free and the cinematic holders have no shake, and a shake started while one of
  them is selected runs out unseen.

The scripts send 1058 64 times: Level_02 (1), Level_04 (3), Level_05 (4), Level_06 (10), Level_07 (3), MG_02 (2)
and MG_05 (41), always for camera 0, with n from 25 to 400 and amp from 5 to 30 (A 0.0025 .. 0.015).

## 5. The cinematic holder (C)

- **Message 550 [cam, inst]** (`0x40cad0`). It sets the selector to 2 and keeps the object in `0x4de6cc`.
- **501.** It is the only setter that reaches holder C (`0x40bf80`).
- **The update `0x40f7c0`.**
  1. The fov.
  2. If the object's pose is older than this frame (`+0x64`), its slot 3 with 1 poses it.
  3. It finds the object's first mesh node with the node flag 0x800 (`N+4`, the camera-cut flag).
  4. It reads the node's world matrix from `[0x50d174]+0x2c`: x is the right, z the up, −y the forward
     (`[0x4bbd94]` = −1), and the position the eye.
- **No look-at.** Holder C has none: its `+0x15e0` stays 0.

## 6. The messages (`0x40d260`, args[0] the camera)

Game::RouteMessage (`0x401c40`) sends 500..999 here. It renames 525 to 526 and adds a 502 to 542; the scripts send
neither. The scripts send 500–504, 506, 521–523, 526, 528, 550, 560, 563 and 564 ([VM.md](VM.md) §6).

| Id | Arguments | |
|---|---|---|
| 500 | [cam, 0/1] | the selector |
| 501 | [cam, fov] | fov0 (70 if > 180 or < 0) of the selected holder |
| 502 | [cam, inst, h] | holder B looks at the instance's vector + (0, h, 0) |
| 503 | [cam, kind, n] | the eye glides to the motion's (`0x40cfa0`) |
| 504 | [cam, kind, n] | holder B's look-at glides (`0x40d1a0`) |
| 505 | [cam, on, w] | holder B's zoom |
| 506 | [cam, kind, n] | the fov glides to fov0 (`0x40d0b0`) |
| 521 | [cam, inst] | kind 2 |
| 528 | [cam, inst] | kind 10 |
| 522 | [cam, inst, path, speed] | kind 3 (`0x40c510`) |
| 523, 530 | [cam, inst, path, a, b(, c)] | kind 5 (`0x40c6e0`, c 0.5 for 523) |
| 526 | [cam, inst] | kind 6 (`0x40c800`) |
| 520, 524, 525, 527 | | kinds 1, 7, 9 (→ 526 by RouteMessage), 4: never sent (§9.1), not ported |
| 540, 541, 542 | [cam, a, b, c], [cam], [cam] | kind 9's parameters, kept and put back (§3.6); not ported |
| 550 | [cam, inst] | holder C |
| 560 | [cam, p, v, kind, n] | the 2DCAMERA's parameters |
| 563 | [cam, mask] | the lock |
| 564 | [cam] | the unlock |

Other than 501, the setters take holder A when the selector is 0 and holder B otherwise. 502 and 504 always take
holder B.

## 7. The recomp

- **`src/camera.c`** has the holders, the interpolator, kinds 2, 3, 5, 6 and 10, holder C and the messages, for
  camera 0.
  - `cam_msg` handles the messages, `cam_feed` the feed (with kind 6's part, MG_02's stick and M+0x194's) and
    `cam_tick` the frame (`0x40c320`).
  - `cam_shake` is `0x40e720` and `cam_shake_step` `0x40e750`; the scripts' holder's frame adds the shake
    (`shake_step`).
  - `cam_hold` and `cam_circle` are the forks' snaps (`src/ride.c` sets `Forks.cam_hold` / `cam_circle`, the viewer
    runs them).
  - `cam_cur` is `0x40bfe0`'s holder.
  - `cam_log` writes `tools/camcmp.py`'s lines, and `cam_logx` its CAMX lines (the selected holder's eye, look-at
    and axes at nine digits).
  - Since step 107 it computes in float, in the original's order (the x87 runs at 24 bits): the quaternion's matrix,
    the normalize, the turn toward, the yaw, the circle, the rail, the follow, the shake and the scripts' holder.
  - `cam_restart` is `0x450cb0`'s re-init of the follow (`0x40e930` along her `+0x40` from before that start,
    PLAYER_MOVE.md §4); `player_begin` calls it.
- **`src/particle.c`** has the shake's timer: `part_shake` takes the entry of list T, and its update calls the
  host's `shake` with the pool's dt.
- **`src/level/ins.c`** keeps the CAMERA points (`Ins.camera`).
- **`src/view.c`** is the host.
  - An instance's vector is the player's `+0x2d0` (`cam_target`, set by `player_cam_target` before the feed, as
    her slot 4 does; on a ride her point), a CAMERA point's position, or the object's matrix position.
  - The host also gives the ray (`ray_test`) and an instance's trajectory.
  - The camera node is read from `obj_pose`.
  - Each tick runs the VM, the drain, the classes, her camera target, the feed and the camera, then the tools'
    part of her slot 4 (`tool_tick_all`, on the pose the tick's draw makes). A first VM tick at time 0 runs before
    the clock moves (§2).
  - Messages 1057 and 1058 and the ride's crash start a shake (`shake_start`: the timer, then `cam_shake`), and
    message 1105 sets `cam_stick`, which the feed gets. `--press` takes `camup` and `camdown`, the second stick
    pushed all the way (actions 0x18 with −1 and 0x19 with 1).
  - The window draws through the selected holder once a script has given it a motion or selected holder C, unless
    `--cam` is given. Its eye, yaw, pitch and fov (across at 4:3, as the vertical fov 2 × atan(tan(fov / 2) × 3/4))
    then drive the view, the culling, the listener and the lights. With `--cam`, `--debug` or `--dev-keys`, **G**
    switches to the free camera and back.
- **`tools/camcmp.py LEVEL`** runs the original under `vmtrace` with a breakpoint after the cameras' update
  (`0x44c833`) and logs the selected holder each frame. It compares the viewer at the same VM time. Its CIR lines log
  kind 6: the angle, radius, M+0x150, the bytes M+0x15c..f, M+0x160..0x170, the vector, and (the original's only) the
  player's `+0x40` and facing.
  - SHAKE lines log each shake's start (a breakpoint on `0x40e720`), and SHK lines each frame its clock moved in.
    Each side's forward axis is compared with the closed form of §4.4.
  - STICK lines log the feed's `+0x78` when it changes.
  - `--stick "T:Y:D"` holds the second stick's y at Y for D seconds from VM second T in both runs. No key gives
    those actions, so in the original it writes action 0x18 or 0x19 into player 0's table (`[0x559f98]`) at the
    feed's entry. The FOL lines' M+0x194 are then compared.
  - `--keys` holds keys in both runs, as `tools/movecmp.py` does.
  - With `--frames`, both sides log a CAMX line each frame (the original after `0x44c833`, the viewer with
    `--cam-log`), and camcmp counts the frames whose fields all equal the original's.

## 8. Checked

**In float, under `--frames`** (step 107, fresh runs of the original with `# F` lines). The CAMX lines equal the
original's in every frame: Garden 249 of 249, MG_01 248 of 248, MG_05 244 of 244. On Level_01 (holder C) the eye
equals the original's in all 250 frames, and the axes are within 1.5e-7 (the cinematic node's pose, §9). Before
`cam_restart` the Garden's eye was 1,560 units off: the follow kept the init script's place.

Without the flag, camcmp Level_02's eye median went from 5.659 to 5.607 (`--stalls` 5.477 → 5.312) and Level_07's
from 2.402 to 2.403 (2.106 → 2.107). The rest are unchanged.

These are `tools/camcmp.py --shift 0.1` results. The original's first frame takes 0.10 s of VM time, and voicecmp,
facecmp and blendcmp show the same −0.10 s. Each level's largest gap is in its first frame, before the original's
first long tick (Level_02 191.8 units, Level_07 115.3). Since the first frame is ported (VM.md §5, 2026-12-09) the
comparisons run without `--shift`; see the table after this one.

| Level | What | Result |
|---|---|---|
| Garden | kind 10, then kind 2 at CAMERA point 625 and a look-at glide, then kind 10 with a 503 glide | kind 2 exact; the follow within 2–4 units (her walk-in ends 3.85 units apart) |
| Level_01 | holder C over the cut-scene's camera node | 1,400 frames: eye median 1.9, max 17.4 (the first frame); forward within 0.31° |
| Level_01, 48 s | the scripts' holder back at 43.41 s in both, kind 10 with 503's and 504's glides | 529 frames after the cut-scene: eye within 0.62 (median 0.00), look-at within 0.001 |
| Level_02 | kind 10 with 560's glides (700 / 600, then 1000 / 300) | 1,778 frames: eye median 6.1, look-at median 2.4, forward median 0.26°; d settles a little slower than the original's (below) |
| Level_07 | kind 10 | 1,346 frames: eye median 2.4, look-at median 1.9, forward median 0.02° |

The mini-games (2026-12-08, without `--shift`: the rides were compared unshifted in MINIGAME.md §7):

| Level | What | Result |
|---|---|---|
| MG_01, 40 s | kind 2, then kind 6 from 24.5 s | the circle's angle from 1.2015 / 1.2081 to 1.57109 in both, radius 300, the same bytes; eye within 6–30 through the ride (median 6.2), the look-at the same (her point's lead, MINIGAME.md §7); forward median 0.027° |
| MG_06, 60 s | kind 6, the first fork's hold at 47.8 s, kind 6 again at 49.8 s | the hold's eye within 3.4; kind 6 within 18–35 (median 25.3), 43–60 after the fork (the look-at the same: her point's lead); 8,315 frames, forward median 0.000° |
| MG_03, 40 s | kind 3 at 6.1 and 14.1 s, kind 6 from 18.5 s | 5,968 frames: eye median 6.3, max 100.2 at speed 2000 (her point); kind 3 within 8.5 and 10.4 |
| MG_05, 40 s, `--shift 0.09` | kind 6, kind 2, kind 3 from 4.8 s, kind 6 from 16.5 s | kind 3 median 8.2; kind 6 with the target's y 298.885 in both, then her point's lead (about 390 at 2000 a second, the script's 10 ticks, MINIGAME.md §7). The first 0.5 s differed: 526 is in MG_05's init code (fixed 2026-12-09, §3.4) |
| MG_02, 60 s | kind 5 at 4.1 and 31 s, kind 6 from 46 s | kind 5 within 30–35 at 4–8 s (6–10 with `--shift 0.1`; the look-at the same), exact from 31 s; kind 6 exact after its first 0.4 s (angle π, radius 800, tilt 0.2, height 200, look-at +280); 7,592 frames, eye median 0.000 |

**The first frame (2026-12-09).** The viewer's VM ticks at 0 after a 0.1 s walk, then at 10 (VM.md §5). The same
original traces, the last build with `--shift 0.1` against this one without:

| Level | Before (`--shift 0.1`) | After (no shift) |
|---|---|---|
| Level_02, 10 s | eye median 6.09, look-at 2.40; the shake at 2.40 s, the stick at 3.61 (original 2.48, 3.69) | 6.04, 1.73; the shake at 2.49, the stick at 3.70 |
| Level_04, 10 s | 795 frames with the same holder and kind, eye max 1,484; the shake at 1.01 (1.10) | 1,089 frames, 948; the shake at 1.10 |
| Level_06, 20 s | 2,503 frames with the same holder and kind | 2,767 |
| Level_07, 10 s | eye median 2.37 | 2.58 (unshifted, the last build: 13.35) |
| Level_08, 6 s (a new trace) | — (the last build's kind-2 eye glides from (0, 0, 0)) | 932 frames: eye median 0.11, max 5.4 |
| MG_03, 40 s | eye median 18.0, max 2,366; kind 3 at 6.20 (6.10) | 1.88, 532; kind 3 at 6.10 |
| MG_05, 40 s | eye median 11.2, max 5,636; kinds 2 and 3 at 0.51, 4.82 (0.50, 4.81) | 10.1, 393; at 0.50, 4.81 |
| Garden, 8 s | eye median 3.854 | 3.854 |

On Level_07 the first frame's one turn matters: with nine (one a tick) d crosses the 0.81° of `turn_toward`'s
blend at 1.39 s instead of 6.54 s, and the eye ends 29 units off.

**Her vector's frame (2026-12-08).** Until then the viewer set `cam_target` after the cameras, one tick late (§2
has the original's order). The same traces with the build before and after:

| Level | Before | After |
|---|---|---|
| Level_01, the 529 frames after the cut-scene | the eye and look-at glide in over 2.6 s from up to 1,967 away | eye within 0.62, look-at within 0.001 |
| Level_02, 10 s | eye median 6.5, look-at 3.7 | 6.1, 2.4 |
| Level_07, 10 s | eye median 2.385, look-at max 50.1 | 2.369, 44.2 |
| Garden, 8 s | eye median 3.853 | 3.854 |
| MG_03, 40 s | eye median 10.3, max 119.6 | 6.3, 100.2 |
| MG_01, 40 s | look-at median 10.4 | 22.5 |
| MG_06, 60 s | eye median 10.2, max 45.6 | 25.2, 63.6 |
| MG_05, 40 s | eye max 435.7 | 453.8 |
| MG_02, 60 s | eye median 0.000 | 0.000 |
| mgcmp, the ring's centre on the screen (40 s) | MG_01 17.3, MG_06 17.3, MG_03 14.1 pixels | 5.0, 5.0, 5.0 |

On Level_01 the cut-scene's end puts her somewhere else (311) in the tick that sends 528, and 503 [1, 200] and 504
[1, 200] come in the next. With the vector a tick late, the setter's pass and so the glides started from the eye of
where she had been. MG_01, MG_06 and MG_05 move away by one tick of her way (12 to 18 units): her point leads the
original's there
(MINIGAME.md §7), and the late vector had hidden a tick of that lead. The ring, which the HUD projects from her feet
through the camera, shows the camera itself is now where the original's is about her.

The shake and the stick (2026-12-08; the times are the original's / the viewer's, which differ by the levels' known
0.08–0.17 s):

| Level | What | Result |
|---|---|---|
| Level_02, 9 s | 1058 [0, 25, 10]; 1105 [0] at the start and [1]; `--stick "1:-1:5"` | the shake at 2.48 / 2.40 s, 0.25 s, A 0.005 in both; the switch off from 0.10 / 0.01 s to 3.69 / 3.61 s; M+0x194 stays 1 until then, rises to 2.5 in both and is back at 1 at 7.18 s in both |
| Level_04, 6 s | 1058 [0, 100, 15] | 1.10 / 1.01 s, 1 s, A 0.0075 in both; the axis turns by up to 0.333° / 0.332° |
| Level_06, 18 s | 1058 [0, 200, 10] twice | 12.18 / 12.02 and 15.19 / 15.02 s, 2 s, A 0.005 in both |
| MG_05, 40 s | 1058 [0, 400, 5], the crashes' (0.5, 30) | the script's at 3.41 / 3.31 s, 4 s, A 0.0025; crashes at 22.88 / 23.88 and 26.89 / 26.60 s, 0.5 s, A 0.015. The original has one more crash (35.01 s) and one more script shake (33.62 s): the ride's known lead (MINIGAME.md §7) |
| Level_07, 12 s | `--stick "3:-1:2 8:-1:0.3 8.6:1:1"` | M+0x194 off 1 over 3.00..6.48 s in both and 8.00..8.74 / 8.73 s, up to 4.0 in both (the distance 1600), within 0.05 of each other (the original's uneven frames) |

In every frame a shake moved in, both sides' forward axes are within 0.002° of the closed form (the logs' digits).
The shake's phase is not compared between the two: at 50 rad/s the original's frames, which fall between the
viewer's ticks, are half a radian apart.

The viewer's logs are byte-equal to the last build's on Garden, Level_03, 05, 07, 08, MG_01–04 and MG_06 (60 s)
apart from the new STICK line. Level_02, 04 and 06 change in the CAM lines of their shakes and the timers' PARTT
lines; MG_05 also in the ring's projected y on its MG lines. Level_01 changes in 200 CAM lines after its cut-scene
(43.3 s), where the feed now goes to the cinematic holder while it is selected.

With her vector set before the cameras, the logs (60 s) change only in what the camera gives: the CAM lines of
every level but MG_04 (Level_03 2, Level_06 1, Level_08 1; Garden, Level_01, 02, 04, 05, 07 and MG_02 101 to
1,620; the rides 3,477 to 5,839), and on the rides the CIR lines, the ring's centre on the MG lines and MG_05's
SHK lines. MG_04's log is byte-equal.

The follow turns once per frame, so its speed depends on the frame rate. The viewer turns 100 times a second. The
original under the debugger ran about 168 frames a second, and at 60 Hz it turns slower. The difference is the few
units by which d lags as it settles.

**The window's frame** (step 146, a playtester's report: her movement jittered). The viewer's window runs the
game's ticks of 0.01 s up to the wall clock, then draws. Until step 146 it took camera 0's eye before those ticks
and drew the objects after them, so she was drawn a tick or two ahead of the camera that follows her; at 60 Hz the
frames alternate 1 and 2 ticks, so her offset from the camera changed every frame and she shook on screen. Now the
ticks run first and the eye is the one they left, as the original's Game::Frame updates the cameras and objects and
then draws. The ticks still read the camera object (`cam_object`) as the last frame left it, so `--time` runs and the
logs do not change. Measured with a temporary log of her head projected each frame (Level_08, a right key held for
16 s, about 7,000 frames a second): with the eye taken before the ticks her screen x reversed 919 times over 1,037
ticks, with steps up to 10 px; with the eye after them, once, and at most 0.41 px. The uneven 1 and 2 ticks of a
60 Hz frame still moved the whole picture unevenly; since step 198 the draw goes between the last two ticks
([FRAME_RATE.md](FRAME_RATE.md)).

These comparisons are unchanged or better: soundcmp Level_01 and Level_07, npccmp Level_07, voicecmp Level_01 and
Level_02, facecmp Level_02, movecmp Level_01. The first tick at time 0 improved some of them: blendcmp Level_02 7 of
8 (6 before), animcmp Level_02 14 of 15 (13 before), and toolcmp Level_02's worst axis error from 157.6° to 153.9°.
movecmp Level_02 has one tick fewer within 1 unit (953 of 973, 954 before), and its largest off-path gap fell from
0.31 to 0.25.

## 9. Not ported

- Kinds 1, 4, 7, 8 and 9: never seen in the game (§9.1), so not ported.
- Kind 6's ray passes no object by its `+8` 0x100 (`0x40fcd0`), and the push `0x415360` after a hit is not ported
  (the ray runs only in the setter's pass, whose eye the next frame replaces).
- The second stick's x outside MG_02's kind 6 (kind 9 alone reads it), and messages 540..542 (§3.6).
- Cameras 1..3, and so a shake of another camera than 0 (its timer runs, nothing shakes).
- ~~Her loss handler `0x453890` and its 560~~ (ported with kind 4 in step 159, [WHIRLWIND.md](WHIRLWIND.md) §5); the feed's reset `0x44b760` when she starts again (the stick's switch
  back to 1). `0x450cb0`'s camera re-init is ported (`cam_restart`), but not its branch on the saved state `+0x420`.
- The cinematic node's pose is not in float: under `--frames` Level_01's holder C axes are up to 1.5e-7 off.
- RouteMessage's 525 → 526 and 542.
- Holder A's yaw and pitch.
- The follow writes its lead into the target vector. For objects other than the player, the viewer refreshes that
  vector every tick, so the write does not last.

### 9.1 Why kinds 1, 4, 7, 8 and 9 never show (step 163, 2026-12-15)

The kind is M+0x198, written only by `0x40df00`. Its callers: the setters of kinds 2, 3, 5, 6 and 10, the ctor
`0x40dc20` (kind 0), and

- kind 1: `0x40c410`, message 520 [cam, inst] (`0x40d260`'s case 7, byte table `0x40db04`), and `0x40bed0` at the
  level's load (`0x406a99`), on the render camera `0x4d6300`. Its update `0x40e0d0` is a fly camera: six inputs
  (`+0`..`+0x14`: forward, back, and the other two axes both ways) × the camera's axes × 500 × 0.1. The render camera
  is used only when `[0x4da4e8]` names the viewport (`0x40c280`, `0x40c339`, `0x4360e3`), and `0x40bed0` sets it to
  −1, its only writer;
- kinds 4, 7 and 9: `0x40c600`, `0x40cb00`, `0x40cc10`, from messages 527, 524 and 525 only (525 is also routed to
  526 first);
- kind 8: nothing.

No level's script sends 520, 524, 525 or 527 (`out/b142/msgid.py` on all 16), and no code stores those ids in a
message (only 560, her loss's). So a holder the player sees is never in kinds 1, 4, 7, 8 or 9.
