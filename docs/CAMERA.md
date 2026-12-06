# The game camera

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe places the camera a level is seen
through. It covers camera 0's three holders, their motion manager, the two motions the levels use (at an instance,
and the 2DCAMERA that follows the player), the cinematic holder, the interpolators, and the scripts' messages
500..564. The recomp ports it in `src/camera.c`; `src/view.c` (`--view`) feeds it and draws through it. Written for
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

1. the player's update (`0x4028b0`);
2. `0x4025d0` → `0x44bc40`: the feed, then `0x40c300`, every camera with the frame's dt (`Game+0x68+0x28`);
3. the objects (`0x402990`: slot 6, slot 3, slot 4);
4. the VM's tick and the message drain (`0x402600`).

So the camera sees the messages of the previous frame's tick and the player's `+0x2d0` as her slot 4 left it in the
previous frame.

- **`0x40c320`.** It skips a camera whose selected motion kind is 0, unless the selector is 2.
- **The feed (`0x44bc40`, for a player).**
  - M+0x194, the camera height's factor, drifts back to 1 at the distance × 0.00125 per second (the stick moves
    it; not ported).
  - When the player's steering `S+0x134` (a turn-about timer, set only by the stick) is ≤ 0, it sets M+0x180 to
    minus her facing (`S+0x10`, read by `0x44caf0`) and M+0x18c to her `+0x29f` (backwards).

**The first tick.** The level's first frame runs the VM's tick with the clock still at 0, and the next tick is +10
(`vmtrace`: `TICK time=0`, then `time=10`). MainLoad has already run one quiet tick at time 0 during the load
(VM.md §5), and the objects' walk comes before the frame's tick (NPC.md §6.1). Level_01 depends on it:

- At time 0, a volume trigger (object 1810, `VOL_ACTOR_F2 547 1`) sends 500 [0, 1] and 521.
- At time 10, the cut-scene's thread (object 1678, behind `DELAY 1`) sends 550, and holder C stays selected.

A first tick at time 1 runs both in one tick. 550 comes first in that tick, and the volume's 500 then takes holder B
back.

## 3. The motions

The motion manager runs its kind's update through `0x40df10` → motion(dt, ctx, M, out). Every setter calls it once
with dt 0. M+0x1504 is the motion's eye.

| Kind | Message | Where | |
|---|---|---|---|
| 1 | — | M+0x19c | not used by the scripts |
| 2 | 521 [cam, inst] | M+0x1a0, `0x410d40` | the eye at the instance's slot-16 vector (M+0x10) |
| 3 | 522 | M+0x1a4 | not ported |
| 4, 5, 6, 7, 9 | 527, 523 / 530, 526, 524, 525 | | not ported |
| 10 | 528 [cam, inst] | M+0x1330, vtable `0x4bbd6c` | the 2DCAMERA, §4 |

An instance argument's slot 16 is `0x40dd20` (`+0xc`) for most objects. The player's is `0x454bd0`, which answers
`+0x2d0`. Her slot 4 (`0x451a60`) sets `+0x2d0` each frame to:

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
common camera message (1,049 sends). The player's slot `0x453890` sends one more (560 [cam, 3, 1, 1, n]); it is not
ported.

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
4. **The axes.** f = normalize(look − eye). If |f · up| < 0.999, r = normalize(up × f) and u = f × r; otherwise u
   is rebuilt from the last r.
5. **The zoom** (505). It sets the fov to 2 × atan(w / 2 / distance).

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
| 522–527, 530 | | kinds 3..9, not ported |
| 550 | [cam, inst] | holder C |
| 560 | [cam, p, v, kind, n] | the 2DCAMERA's parameters |
| 563 | [cam, mask] | the lock |
| 564 | [cam] | the unlock |

Other than 501, the setters take holder A when the selector is 0 and holder B otherwise. 502 and 504 always take
holder B.

## 7. The recomp

- **`src/camera.c`** has the holders, the interpolator, kinds 2 and 10, holder C and the messages, for camera 0.
  - `cam_msg` handles the messages, `cam_feed` the feed and `cam_tick` the frame (`0x40c320`).
  - `cam_cur` is `0x40bfe0`'s holder.
  - `cam_log` writes `tools/camcmp.py`'s lines.
- **`src/level/ins.c`** keeps the CAMERA points (`Ins.camera`).
- **`src/view.c`** is the host.
  - An instance's vector is the player's `+0x2d0` (`cam_target`, set by her slot 4 in `tool_tick_all`), a CAMERA
    point's position, or the object's matrix position.
  - The camera node is read from `obj_pose`.
  - Each tick runs the VM, the drain, the classes, the feed and the camera, then her slot 4. A first VM tick at time
    0 runs before the clock moves (§2).
  - The window draws through the selected holder once a script has given it a motion or selected holder C, unless
    `--cam` is given. Its eye, yaw, pitch and fov (across at 4:3, as the vertical fov 2 × atan(tan(fov / 2) × 3/4))
    then drive the view, the culling, the listener and the lights. **G** switches to the free camera and back.
- **`tools/camcmp.py LEVEL`** runs the original under `vmtrace` with a breakpoint after the cameras' update
  (`0x44c833`) and logs the selected holder each frame. It compares the viewer at the same VM time.

## 8. Checked

These are `tools/camcmp.py --shift 0.1` results. The original's first frame takes 0.10 s of VM time, and voicecmp,
facecmp and blendcmp show the same −0.10 s. Each level's largest gap is in its first frame, before the original's
first long tick (Level_02 191.8 units, Level_07 115.3).

| Level | What | Result |
|---|---|---|
| Garden | kind 10, then kind 2 at CAMERA point 625 and a look-at glide, then kind 10 with a 503 glide | kind 2 exact; the follow within 2–4 units (her walk-in ends 3.85 units apart) |
| Level_01 | holder C over the cut-scene's camera node | 1,400 frames: eye median 1.9, max 17.4 (the first frame); forward within 0.31° |
| Level_02 | kind 10 with 560's glides (700 / 600, then 1000 / 300) | 1,685 frames: eye median 5.4, forward median 0.17°; d settles a little slower than the original's (below) |
| Level_07 | kind 10 | 1,360 frames: eye median 2.4, forward median 0.02° |

The follow turns once per frame, so its speed depends on the frame rate. The viewer turns 100 times a second. The
original under the debugger ran about 168 frames a second, and at 60 Hz it turns slower. The difference is the few
units by which d lags as it settles.

These comparisons are unchanged or better: soundcmp Level_01 and Level_07, npccmp Level_07, voicecmp Level_01 and
Level_02, facecmp Level_02, movecmp Level_01. The first tick at time 0 improved some of them: blendcmp Level_02 7 of
8 (6 before), animcmp Level_02 14 of 15 (13 before), and toolcmp Level_02's worst axis error from 157.6° to 153.9°.
movecmp Level_02 has one tick fewer within 1 unit (953 of 973, 954 before), and its largest off-path gap fell from
0.31 to 0.25.

## 9. Not ported

- Kinds 1, 3–7 and 9 (messages 522–527, 530): the selected holder keeps its last picture.
- Cameras 1..3.
- The stick: M+0x194's input, the turn-about `S+0x134`, and the player's 560 from `0x453890`.
- The shake (`0x40e760`) and the vehicle target `+0xa78`.
- RouteMessage's 525 → 526 and 542.
- Holder A's yaw and pitch.
- The follow writes its lead into the target vector. For objects other than the player, the viewer refreshes that
  vector every tick, so the write does not last.
