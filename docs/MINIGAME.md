# The mini-games' ride

MG_01, MG_03, MG_05 and MG_06 (level indices 1, 5, 10 and 12, docs/VM.md §9.1) put the player on a trajectory. She
follows its curve at the speed the script gives her. The arrows move her across the curve and up and down, the jump
button speeds her up, and she crashes into the walls. MG_01 and MG_06 have forks (type 330) that slow her down to a
choice of two branches. The HUD adds a ring about her, a timer and a progress bar.

The port: `src/ride.c` (the ride and the forks), `src/hud.c` (the ring, the timer, the bar, the forks' overlay) and
`src/view.c` (the messages, the hosts, the VarInterpolators of §5). `tools/mgcmp.py` compares it with the original
(§7).

## 1. Her ride mode

Message 335 [player, inst] (`0x4545a9`) stores the instance's trajectory (`inst+0x8c`, FORMAT_INS.md §4) in her
`+0xa78` and calls `0x47dea0`. From then on her update `0x451e10` sets the HUD's `+0x58` to 1, runs `0x47e2f0` (unless
`+0x800` is set) and `0x451ce0`, and returns: nothing else of her frame runs.

Her other messages in the ride:

| id | args | handler | what |
|---|---|---|---|
| 336 | [player, n] | `0x4545d7` | the speed `+0xa90` = n; the scripts send it every tick, often from a VarInterpolator (§5) |
| 337 | [player] | `0x45480d` → `0x47f750` | the hop (§1.3) |
| 349 | [player, n] | `0x454599` | the time `+0xb84` = n seconds |
| 348 | [player, var] | `0x45457a` | SENDNOW: var = `_ftol(+0xb84)` (`VM::SetVar` `0x4493e0`); see §1.6 |
| 310 | [player, n] | `0x4547f2` | the hold `+0x278` = n / 100 s, forced (the scripts start with 0x3b9ac9ff) |
| 311 | [player, inst, mode] | `0x45464c` | the teleport (PLAYER_MOVE.md §4), which ends with `0x47f950`: her point `+0xa80` = the instance's place. The next frame snaps it to the trajectory. MG_05's restart at 20.70 s (311 [1, 1417, 1]) puts her back 353 units this way |

### 1.1 The start `0x47dea0`

- Her point `+0xa80` = trajectory point 3 + 200 × the unit vector from point 3 to point 4. Her feet go there, and
  `0x479b70` faces her along that vector. That function is the steering's facing setter: it keeps only x and z,
  normalised, and (1, 0, 0) if they are shorter than 0.01. So her facing `S+0x10` is always flat, also in the frame.
- The speed is 1800 (0x44e10000), the side's limit `+0xb24` −200, the ramps `+0xb50` and `+0xb60` 0.2, the boost `+0xa94` 1.
- Per level:

| level | side speed `+0xb4c` | height speed `+0xb5c` | height `+0xb20` .. `+0xb1c` | wall test radius / up `+0xb34`, `+0xb38` | probe `+0xb28` | request | scale `+0x58` |
|---|---|---|---|---|---|---|---|
| MG_03 | 500 | 500 | −125 .. 100 | 80 / 50 | (0, −20, 0) | 0x38 | 0.2 |
| MG_05 | 1000 | 0 | −400 (side limit −400 too) | 50 / 125 | 0 | 0x44 | 1 |
| MG_01, MG_06 | 500 | 500 | −240 .. 50 | 50 / 125 | 0 | 0x3e | 0.1 |

- The height `+0xadc` starts at its minimum. The length `+0xb88` is the sum of the lengths of segments 0 .. n − 2. The
  time `+0xb84` = length / 1800 (the script's 349 replaces it).
- The engine's loop: `0x45ef40(sample, volume × 0.01, pitch, −1)` (2D, group 0, looping) on the sample and volume
  that the queue's table gives for event 0x67 (MG_03, pitch 0.4), 0x50 (MG_05, pitch 1) or 0x56 (MG_01, MG_06, pitch
  0.8). The table is `[0x54515c]` vtable +0, and the volume is scaled by `0x4bb28c`. Its voice goes to `+0xb68`. Nothing
  stops it but the level's end. The frame sets its pitch (§1.2).

In the original, her start `0x4513c0` runs after the init script's messages. So right after 335 she is faced again
along her `+0x414`. With no Way to snap to, that is the constructor's value: minus her `+0x40` axis (`0x4507c5`), which
is (0, 0, −1) on MG_01 and MG_05 and (0, 0, 1) on MG_03 and MG_06. From there, the ride's turn (§1.2, step 5) brings her onto the curve in about 0.1 s. Her
start also sets the hold to 0.5 s and her scale to 1, which the ride's first frame replaces.

### 1.2 The frame `0x47e2f0`

In order:

1. Her scale `+0x58..+0x60` (0.1, 0.2 or 1, above), then the hop's step `0x47f7b0`.
2. s = 1 while held (`+0x278` > 0), else the boost. A fork in state 1 or 2 forces her speed (§3): f.
3. Unless held with no fork forcing her, the HUD's ring: the fov is 80 × max(s, 1) (`0x40bf80`), her feet through
   `0x413790` onto the screen, the ring's centre `[0x54519c]+0x10/+0x14` = (x × 640, y × 480 − 50), its alpha `+0` =
   (s − 1) × 4. While held it is 0.
4. s ×= the speed, the crash's wait `+0xb40` −= dt, each fork's `+0x194` = s (`0x45e1b0`), s = f if forced. The
   engine's pitch follows s (`0x47e489`, below). Her point moves by her facing × s × dt.
5. The point snaps to the trajectory (`poly_nearest`). Three Catmull-Rom spans of 16 points, about the segment it is on
   (the indices clamped to the ends), make the 46-point curve `+0xa7c`, and the point is snapped to it in xz. Her
   facing turns toward the curve's direction there (30 points ahead on MG_05) by one step of 0.09 (`0x47f430`, a
   quaternion turn of min(1.5 × t, 1) of the angle). The turn clock `+0xa8c` counts in steps of 0.002 s, but the loop
   writes its target, so only its first step turns.
6. The hold counts down. While it is not above 0 the time counts down (not below 0), and:
   - left and right (actions 0, 1) move the side `+0xa98` by value × side speed × dt within ± the limit, MG_05 scaling
     the value by its ramp time `+0xb44`/`+0xb48` over 0.2; the ramp times decay at 2/s;
   - up and down (2, 3) move the height the same way, within its range (not on MG_05);
   - the jump button (6) raises the boost by 0.2/s up to 1.25 (unless a fork forces her speed), else it falls by 0.15/s,
     or 0.5/s with action 5 held, down to 1. On MG_01 and MG_06 sounds 0x53 and 0x54 mark the change, at most every
     1.5 s by the game clock.
7. Her feet = the point + (−dir.z, 0, dir.x) normalised × (side + a fork's side, §3) + (0, height + hop, 0).
8. The wall test `0x414e10` at her feet + the probe, with her radius and up. A hit, with no wait, s > 10 and no hop, is
   a crash: `0x401e20(0.5, 0x80ffffff)` (a white flash), the seeds she drops (`0x465b70`, COLLECT.md §3.2), boost 1, wait 1,
   then:
   - MG_03: request 0x3d and sound 0x42 + rand() % 6;
   - MG_01, MG_06: request 0x43 and sound 0x55;
   - MG_05: the camera's shake `0x489570(0, 0.5, 30)` ([CAMERA.md](CAMERA.md) §4.4), her controller reset, request 0x47, then the sounds of
     what she hit (§1.5).
9. Otherwise her animation request: 0x3a/0x39 (MG_05: 0x46/0x45, while the side sound's wait is out) when left/right is
   pressed, 0x3b/0x3c while up/down is held, 0x4c on MG_05 under speed 10, else 0x38. None while hopping or held.
10. At `0x47f29b` her new facing and her point go to `[0x559aa0]` and `[0x559ac0]`, which type 8's motes read. On MG_01
    and MG_06 the wake follows (`0x49b930(her, facing × speed)`): a billboard every 0.5 s from her boat's marker 0 or
    1, in turn. Both are in [PARTICLE.md](PARTICLE.md) §11.
11. On a fresh left or right press, with no hop and no hold, a side sound once the wait `+0xb74` is out: MG_05 sample
    rand() % 4 + 11 and 0.1 s (and the frame ends there), MG_01 and MG_06 rand() % 4 + 15 and 1.5 s (§1.5).

**In floats (2026-12-10).** The x87 runs at 24 bits (PLAYER_MOVE.md §8.5), so `src/ride.c` computes in float, in the
original's order:

- Lengths are √((z² + y²) + x²) for a segment (`0x440910`) and her side vector, and √((x² + y²) + z²) for her facing.
- The turn `0x47f430`: d = (a.x b.x + b.z a.z) + b.y a.y. Above 0.9999 it is the normalised blend (1 − t) a + t b.
  Else the axis is b × a, not normalised ((0, 1, 0) under −0.9999), and the angle is fpatan(√|1 − d²|, d). The turn is
  min((angle × t) × 1.5, angle), with angle × t taken before the angle is stored as a float. The quaternion is
  (−sin(turn / 2) × axis, cos(turn / 2)), where the axis' x takes the sine before it is rounded. Its matrix is scaled
  by 2 / |q|², so the axis' length does not matter. Each row sums as (m0 a.x + m2 a.z) + m1 a.y.
- Her feet: x and z are 0 + the point's, y is (height + hop) + the point's (step 7).
- The key ramps decay by dt + dt (step 6).

The start's speed `+0xa90` is 1800 (`0x44e10000`, §1.1), which the script's first 336 replaces. On fresh runs under
`--frames` every ride field then equals the original's in every frame (§7).

**The engine's pitch** (step 4) is set when the manager `[0x50bb88]` and the loop `+0xb68` are both set. With
q = s / speed (s as forced in step 4; q = 1 when the speed is not above 0), the pitch is a + (q − 1) × b, with
(a, b) = (0.4, 0.6) on MG_03, (0.8, 1.6) on MG_01 and MG_06, and (1, 1.5) on MG_05. It goes to the manager's slot 0x2c
`0x42e8c0(voice, pitch, 0xff)`, which is `0x42e090`: `+0x50` = the pitch, `+0x5c` = `fistp(rate × pitch)`, `+0x34` =
the length / pitch. On the next frame, `0x42ba60` → `0x42ef10` sets the channel's frequency, or the rate when that is
0 or above 8 × the rate (SOUND.md §1.1). With the boost at 1.25 the pitch is 0.55, 1.2 or 1.375.

### 1.3 The hop `0x47f750`, `0x47f7b0`

Message 337 starts it: state 1, her blender's fade 0.2 (`0x442390`), her controller reset, request 0x48, sound 0x51.
With T = 1000 / speed: state 1 rises over T to 300 (1 − (1 − t/T)² × 300); state 2 stays at 300 for 600 of the way,
then request 0x4a; state 3 comes down over T, then request 0x4b and sound 0x52.

### 1.4 The bar `0x47f9b0`

Her frame also draws the progress bar at x 606: sprite 76 at y 46, four 77 below it, 75 at the bottom. The marker (72;
73 on MG_03, 74 on MG_05) sits at the distance along the trajectory over its length, scaled by 1.6393442 and moved 10
left on MG_01 and MG_06, or by 1.0362694 with no shadow on MG_03, clamped to the bar. The distance is the sum of the
segments before hers and her share of hers. At time 0, `0x4598f0` draws string 0x2001c at size 22 by common image
26 (the clock, 31 × 31 at (576, 16)).

### 1.5 The samples

The ride plays the samples of the table message 1130 [sample, k] fills ([SOUND.md](SOUND.md) §7): `0x4711e0(k)`
reads entry k (−1 when unset), and `0x45ef00(s, volume, pitch)` plays it in 2D in group 0.

- **The side sounds** (§1.2, step 11): MG_05 plays entry rand() % 4 + 11 whatever it holds, MG_01 and MG_06 entry
  rand() % 4 + 15 only when it is set, at volume 1 and pitch 1.
- **MG_05's crash** (`0x47f01e`). The object is the one `[0x4ec204]` names in the level's table (`[0x4eb1b8]+0x40`,
  ref & 0xffffff): the walls' last object hit. `0x414e10` does not clear it, so a crash into the .gel's polygons
  alone reads the object an older query left there. Then `0x4353f0(out, mask, 2)` is asked for masks 2, 4 and 8 in
  turn. It looks through the object's mesh nodes (S+0x2c/0x30), then its marker nodes (S+0x4c/0x50), for the first
  whose head word N+4 + 4 × 2 = N+0xc holds every bit of the mask. If one does, it answers 0 and gives that node's
  point, from the frame's matrices (`[0x50d174]+0x2c`, posed first through slot 3 when `+0x64` is not this frame's);
  if none does, it answers −1. The ride does not read the point. The first mask found picks the sounds:

  | flag | sounds |
  |---|---|
  | 2 | event 0x42 + rand() % 6 (`0x456200`), then entry 2 |
  | 4 | event 0x42 + rand() % 6, then entry rand() % 2 + 3 |
  | 8 | event 0x42 + rand() % 6, then entry 2 at volume 0.6 |
  | none | entry 10 |

  Of MG_05's 1,470 instances, 18 have flag 2 first, 60 flag 4, 19 flag 8 (model 37), and 1,373 none.

The Level_02 object type of `0x466130` / `0x4661a0` (type 370, the sound emitters: [SOUND.md](SOUND.md) §12) reads
entries 5..9; its slot 4 asks `0x4353f0` with the same test (w = 1, mask 2).

### 1.6 The time running out

The time is the scripts' to end. At the start, after 349, each mini-game's script stores the time in var 5 (MG_01's
140, 130, 118 or 110 s by the difficulty 1..4). Its object 1 (MG_03: the player is instance 0, so `0x1000000`) then
sends SENDNOW 348 [player, var 5] every tick while its vars 6 and 10 are 0, and once var 5 is 0, that is once the
time is below 1 s (`_ftol`, so the timer reads 0:00):

- 310 [player, 9999999] holds her, and a VarInterpolator (1100) takes the speed (var 1) to 0 over 1 s;
- var 6 = 1 (no more polls) and global 1 = 2, and the dialogue routine at the end of the script (MG_01's word 16872)
  plays the time-up line (1061, 373, 1064);
- 2 s later var 8 = 1: the button (SENDNOW 1175 into var 7) sends 1076 [0], the level's end `0x4079f0`, which plays
  the mini-game again since the time is at most 0 (MENU.md §7.11).

The bar's `0x47f9b0` (§1.4) also draws string 0x2001c once the time is 0. The port had no 348 until 2026-12-16
(the playtest report: the rides never failed): var 5 kept its start value and none of this ran.

## 2. The HUD `0x4908b0`, `0x458b30`

- **The ring `0x4908b0`.** Eight sprites 44 (common image 103) about the centre, added (flag 0x207). They turn once in
  5 s (`0x490890`; the HUD's clock `+0xc`). Their radius is (1 − a) × 3 + 2.5 times 110, and their size is (1 − a) × 3 +
  2.5. The colour comes from a: red (a − 0.5) × 510 and blue (2 − 2a) × 55 + 200 above 0.5; below it red 0 and blue
  a × 510; green a × 102. With the boost at 1 the alpha is 0 and the ring draws nothing.
- **The timer `0x458b30`.** The time `+0xb84` as minutes:seconds at the top centre in the common font, size 40, colour
  0xaaff66cc with a shadow 0xc8330033 2 down and right. Under 15 s it pulses: the game clock × 100 % 60 picks the size
  (1 .. 1.3 × 40) and, between 15 and 45, red 0xffff3333.

The HUD's other steps run as on the story levels (HUD.md §1). `0x458b30` takes the place of the tools' steps.

## 3. The forks (type 330)

Vtable `0x4bb44c`. Init `0x45dad0` lists the fork in `0x55866c` (count `0x558694`), right `+0x190` = 1. The tick
`0x45db10` runs from Game::Frame (`0x45e2c0`). The handler `0x45ddb0` takes:

- 395 [fork]: state `+0x16c` 1, its clock `+0x18c` and the blink `+0x198`, `+0x191` 0.
- 396 [fork, a, b]: the branches `+0x180`, `+0x184`, then `0x45e0c0`. From state 1 it goes to state 2 with clock 0,
  holds the camera where the eye is (`0x40ca00`, CAMERA.md §3.5) and holds her for 3 s, forced (`0x454b30` → `0x4541d0(3, 1)`): her time
  stops.
- 397 [fork, img]: the picture `+0x188` (from the level's bank).

The states:

1. The choice. The clock runs, right = her side > 0 (`0x47f930`), and the blink toggles every 0.2 s. Her speed goes
   from her own (`+0x194`) to 400 over 1 s (`0x45e1e0`). The overlay `0x45de60` comes down from y −200 to 150 in
   0.5 s: the picture at x 320; arrows 69 (left, x 220) and 70 (right, x 420) at 1.2, the chosen one drawn twice
   while blinking; strings 0x200fb..0x200fd at size 30 from y + 70.
2. The way. Her speed is 400, her side ± clock × 400 toward the choice (`0x45e150`). The overlay goes back up in
   0.5 s, and from 1 s the screen goes black (`0x45e260`, alpha (clock − 1) × 255). Past 2 s her point moves to the
   chosen branch's object (`0x47f950`), her side, height and boost reset (`0x47f980`), the camera goes back behind
   her (`0x40c800`, CAMERA.md §3.5), and state 3 starts.
3. The black fades out over 1 s, then state 4 (done).

## 4. The animations

The requests go to her controller's slot 4 (FORMAT_ANI.md). In the comparisons below, clips 1000 (0x38), 1001/1002
(0x39/0x3a), 1003/1004 (0x3b/0x3c), 1005 (the hop's 0x48) and 1009 (MG_05's 0x47 and 0x4c) are chosen on the same
ticks as in the original.

## 5. The VarInterpolators (message 1100)

The scripts ramp the speed with message 1100 [var, from, to, kind, n], sent or sent now (SENDNOW): `0x44aab0`'s case
1100 (`0x44adcb`) calls `0x472ba0` on `[0x5349b4]+0x12c`. That is a pool of 64 entries of 0x48 bytes: on +0, the target
+4, var +0x10 and a CCactusInterpolator +0x14 (CAMERA.md §3.1). An entry is taken ("Error : No more VarInterpolator !!!"
when none is free) and var is set to from at once. Kind 0 runs at n a second; kinds 1..3 run over n / 100 s with the
function kind − 1. Each frame `0x472ca0` (from `0x44baf0`, Game::Frame `0x4032c6`, with the clock's dt `+0x28`) steps
every entry and sets var to the value truncated. The entry is freed when the step answers 0. The call comes after the
frame's VM tick (VMFrame at `0x403223`) and before her next update. So an entry made in a tick takes its first step in
the same frame, with that frame's dt, and the tick after reads the stepped value. The viewer stepped them before the
tick, one frame behind (2026-12-10: under `--frames` the speed was up to 53 off on MG_05's ramp, 42 on MG_06's). MG_01's script, for example,
takes the speed from 1000 to 0 over 3.5 s, and MG_05's from 2000 to 0 over 2 s.

**MG_05's stop** (2026-12-10). The ramp starts when her volume query finds her in volume 609 (`VOL_ACTOR_F2 609 1`):
SENDNOW 1100 [61, 2000, 0, 1, 200], then 336 [1, var 61] every tick for 2 s (`DURING 200`). So the place she stops at
depends on the frames' length three times: the frame that first finds her in 609 (she moves 2000 × dt a frame), the
frame after the tick that sends 1100 (the ramp's first step), and the frame after the next tick (whose ride takes the
336). The original's frames last 0.006 to 0.008 s (its MG lines' dt), the viewer's 0.01 s. In the saved run
(`mg_orig_MG_05.txt`) the original found her in 609 in a frame that ended 16003.7 units along her way, the viewer one
frame later at 16021.7; the ramp's first step reached the ride at 5.602 s of the clock against 5.617 s, and she stops
at z −5352.57 against −5373.45. In the camera run (`cam_orig_MG_05.txt`, another run of the original) she stops at
−5359.88, 7.3 from the first: the frame rate's share differs from run to run. The slide's eye stops at her point on
its path (CAMERA.md §3.2), so camcmp's eye gap from 10 s is this 13.1 (9.6 without `--stalls`). Expected from the
frames' length alone: about 15 units (part of a frame at the crossing and the two frames of the chain, 0.01 against
0.007 s, at 2000 a second). The viewer's default 0.01 s frames keep this gap. With the original's frames
(`--frames`, [VM.md](VM.md) §5, 2026-12-11), it stops her on the original's point: over 40 s of the saved run,
mgcmp's largest point gap goes from 382 to 1.35 (MG_01 54 → 1.3, MG_03 68 → 0.7, MG_06 572 → 1.5). Over 20 s of a
live camcmp run, the eye median goes from 4.10 to 2.48.

## 6. Not ported

- `0x451ce0`'s outfit sync.

## 7. The checks

`tools/mgcmp.py LEVEL [--keys ...]` breaks on `0x47e2f0` in the original (under `tools/vmtrace.py`'s level warp). It
logs the ride's fields, her feet and facing, her animation, the HUD's ring and the forks, and compares them with the
viewer's MG and FORK lines tick by tick (2026-12-08, ENG, difficulty 0):

| run | ticks | result |
|---|---|---|
| MG_01, 30 s | 2942 | speeds from the script's ramps within one tick; her point 33 ahead from the start (the original's first frames after the load, dt 0.1 and 0.056, run the VM ahead of the ride), unchanged through the stop and the restart; time within 0.005 after the hold |
| MG_01, keys from 25 s (left, right, jump, up, down) | 3064 | side within 2.3, height within 3, boost within 0.0013, the same animations on the same ticks |
| MG_06, 60 s | 5963 | the first fork's states at 4205/4204 (1), 4781/4778 (2), 4982/4979 (3), 5082/5080 (4); the time 161.892 / 161.941 at 50 s, with the 3 s hold |
| MG_03, 40 s | 3974 | the falling, curving path within 7 through the first stop and the restart's first 2.5 s; later at most 68 on the curves at speed 2000 (0.034 s of the way); her facing flat in both |
| MG_05, 40 s | 3970 | the stop at −5352 / −5368, the restart, the turns; the script runs about 10 ticks earlier in the viewer (the original's first frame jumps the VM from 0 to 10), so her point leads by up to 0.3 s of the way |

**Frame by frame (2026-12-10).** Both sides also write an MGX line each ride frame (the viewer with `--ride-log`): the
path point, speed, boost, side, height, hop, time, wait, hold, her feet, her facing, the four key ramps and the
frame's dt, at nine digits. Under `--frames` the viewer runs the original's frames, and mgcmp counts the frames after
the VM's time 10 whose 22 fields all equal the original's. Fresh runs of the original (their `# F` lines carry the dt at
full precision):

| run | frames equal | the last build's largest gaps (its MG lines, per tick) |
|---|---|---|
| MG_01, 12 s | 1677 of 1677 | the point 0.10, the speed 1 |
| MG_03, 14 s | 291 of 291 | 0.71, 15 |
| MG_05, 14 s | 289 of 289 | 22.8, 53 |
| MG_06, 14 s | 289 of 289 | 2.03, 42 |
| MG_01, 34 s, keys from 25 s (left, right, jump, up, down) | 710 of 710 | not run |

The keyed run reaches side ±200, height 50 and boost 1.19. The hop (message 337) is not in these runs. What is left of
mgcmp's gaps there is the HUD's ring, up to 5 pixels (its projection, not the ride). On the saved runs, whose dt has
five digits, `--frames` gives: MG_01 the point within 0.095 (1.32 before), the speed within 1 (51), the time within
0.0002 (305); MG_03 0.63 (0.67), 1 (4), 0.0005 (237); MG_05 0.34 (1.36), 1 (93), 0.0007 (270); MG_06 0.81 (1.5),
1 (11), 0.0004 (305).

`tools/mghitcmp.py LEVEL [--keys ...]` logs the crash's test (MGHIT: the hit type, the object, the flag found) and
the ride's `0x45ef00` (MGSMP: sample, volume, pitch) in both (2026-12-08):

| run | result |
|---|---|
| MG_05, 40 s | the original crashes at 22.88 (slot 1013, flag 8: entry 2 at 0.6), 26.88 (slot 235, flag 4: entry 3) and 35.01 (slot 1017, flag 8), all into objects (type 3). The viewer crashes at 23.88 (slot 30, flag 2: entry 2) and 26.60 (slot 235, flag 4: entry 3), as its ride runs ahead (above). Each slot's flag matches the .ins data |
| MG_01, keys at 25, 27, 29, 31 s | the side samples on the same ticks; entries 9, 7 and 6 alike, the fourth by rand(), which is not in step there |
| MG_06, keys at 12, 14, 16 s | the same ticks; the entries by rand() |

It also logs the engine's loop (MGLOOP: `0x45ef40` from the start) and its pitch on each frame (MGPITCH: the call at
`0x47e522`), comparing the pitch on the ticks both runs have (2026-12-09, 30 s, the jump button held from 20 s):

| run | result |
|---|---|
| MG_01 | the loop: sample 88, volume 0.70, pitch 0.8 in both. The pitch is the same on 2,932 of 2,933 ticks: the boost's ramp from 0.8 to 1.2 runs over 20.39..21.66 / 20.40..21.68 s. Both have a one-frame dip to 0.8 at 22.40 / 22.41 s |
| MG_06 | the same loop; the pitch 0.8..1.2 in both, one tick apart at one frame |
| MG_03 | sample 108, 0.70, 0.4; the pitch within 0.0009 on all 2,967 ticks, 0.4..0.55 |
| MG_05 | sample 82, 0.50, 1; 1..1.375 in both. The boost starts about 8 ticks earlier in the viewer, and the crash that resets it comes at 23.47 s instead of 22.67 s, from the ride's lead above |

**The first frames (2026-12-09).** The original's first frame after the load is 0.1 s long and walks before the
VM's tick at 0. Its ride frame runs with the start's hold (0.5 → 0.4) and time (length / 1800), and the VM then jumps
from 0 to 10 (VM.md §5). The viewer now does the same, and its 311 moves her point (§1). The same original logs
(`tools/mgcmp.py --view-only`), her point's gap, the last build against this one:

| run | before | after |
|---|---|---|
| MG_05, 40 s | median 192; 15.5 from 10 s (the stop at −5368 / −5352); 450..630 after the restart | median 9.4; 0.0 from 10 to 20.7 s (the stop at −5352.6 in both); 2 to 15 through 24 s, then 13..80 |
| MG_01, 30 s; MG_06, 60 s | median 33.1; 27.0 | the same |
| MG_03, 40 s | median 5.6 | the same |

The original's ride frames at the start, from its MGX lines (§7, 2026-12-10): one frame of 0.1 s before the VM's
time is 10, on every mini-game. It takes the hold from 0.5 to 0.4 and the wait to −0.1, and turns her facing once.
Under page 0x20 (MG_03, MG_05) the page's frames and the frame that closes it have no ride frame, and the next is the
first after the page. The viewer ran its ticks 1 to 9 as nine ride frames of 0.01 s (nine turns, and 0.09999999 for
the 0.1 at `0x4bb240`). It now runs the one frame.

MG_01's and MG_06's lead is the original's second frame, between the ticks at 0 and 10: 0.056 or 0.046 s on MG_01 and
0.037 s on MG_06 under the debugger, against 0.007 s on MG_03 and MG_05. 336 [1, 700] comes at 10 in both, so the
original moves 700 × that dt less. It is the machine's, not the game's, so it is not ported.

**The moving obstacles (2026-12-09).** On MG_05 the original crashes at 22.67 or 22.88 s (two runs) into slot 1013:
model 37, flag 8, placed 350 units off her line, with one animation of 7.5 s. `tools/mghitcmp.py --obj 1013` logs
its clock and press nodes in the original. From 22 s it holds anim 0 at its end (+0xd0 = 7.5, speed 0, started at
clock 16.15 s), and press nodes 21 and 33 sit at x = 33 on her line (z −8143 and −7733). Her own volumes do not
start it. The script starts it on a volume event from slot 431, a type-101 NPC with sub-id 48 [1]. That NPC runs
ahead of her along its path and enters volumes as she does: 3 [1013, 0, 1, 150] at 16.14 s, after it enters
0x3000196.
The viewer did not port the NPCs' volumes ([NPC.md](NPC.md) §5.3), so it never started the animation and posed the
obstacle as placed. With them (`tools/mghitcmp.py`, 40 s, the same run of the original):

| | original | viewer |
|---|---|---|
| crashes | 22.88 s slot 1013 flag 8; 26.89 s 235 flag 4; 35.01 s 1017 flag 8 | 22.88 s 1013 flag 8; 26.88 s 235 flag 4; 35.00 s 1017 flag 8 (the last build: none by 23 s) |
| sounds | entry 2 at 0.6; entry 3; entry 2 at 0.6 | the same but entry 4 at 26.88 s (rand() % 2 + 3, not in step) |
| shakes (`tools/camcmp.py`) | 3.40, 22.88, 26.89, 33.62, 35.01 s | 3.40, 22.88, 26.88, 33.62, 35.00 s; the forward axes within 0.0019 / 0.0005 deg of the closed form |
| seeds dropped (`tools/mgseedcmp.py`) | none at 22.89 (none taken yet), 426..430 at 26.89, 538, 539, 541..543 at 35.02 s | the same slots at 22.88, 26.88, 35.00 s; feet within 3.5 |

Her point is the same as in the last build (a crash resets the boost, which is at 1 here).

The ring's alpha matches (0 with the boost at 1). Its centre follows the camera: with the mini-games' camera ported
(CAMERA.md §3.3, 2026-12-08) the largest gap on MG_01's 30 s fell from 305.3 to 17.3 pixels. The viewer's logs are
byte-equal to the last build's on Level_01–08, MG_02 and Garden. With her camera vector set before the cameras, as
her slot 4 does (CAMERA.md §2, §8), the largest gap over 40 s is 5.0 pixels on MG_01, MG_06 (17.3 before) and MG_03
(14.1 before); MG_05's is its ride's lead (1,136 in both).
