# Type 240: the pinwheels

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers type 240: the spinning pinwheels that line
Level_07's path, each throwing glitter from the tips of its six arms. The exe gives the class no name. It is ported in
`src/view.c` (the class) and `src/particle.c` (its FX `0x490fc0` and the glitter). Written for ROADMAP Phase 5 (step
128, 2026-12-12). Before this step the port drew the pinwheels but made none of the glitter. The original's
rand() draws for it (1,092 in Level_07's first 10 s, the most of any caller) kept the port's stream off the original's
([WIND.md](WIND.md) §7).

## 1. The class

Type 240 is SetTypeInstance's case `0x405b29`: 0x188 bytes, the ctor `0x468750` on the sphere base `0x466260` (the
classes of [COLLECT.md](COLLECT.md) §1), vtable `0x4bdfec` (36 slots). The scripts make 80: Level_07 75 (model 28,
the whole length of the path from x 1,055 to 123,693) and Level_03 5 (model 35). Both models have six marker nodes
with bit 1 in N+8, one at each arm's tip: their two points give the arm's way out. The model's own animation turns
them. Its own slots:

| slot | function | what |
|---|---|---|
| 1 | `0x468800` | `+0x170` = 120 (`0x466380`), `+0x164` &= ~0x1f, then the FX `0x490fc0` (§2) |
| 2 | `0x468850` | the base reset `0x456840`, then `+0x178` = 0 |
| 6 | `0x468890` | the tick (below) |
| 15 | `0x468910` | the handler: 465 → slot 34, 466 → slot 35, the rest to `0x456a40` |
| 18 | `0x468870` | leaving the frame's list: the base's `0x42de10`, then sound event 0x1c stopped (`0x456240`) |
| 34, 35 | `0x468950`, `0x468960` | `+0x178` = 1 / 0 |

Its fields: `+0x174` seen and `+0x175` seen the tick before (the base's sphere tick `0x466390`), `+0x178` on, and
`+0x17c` its distance to the eye, squared, which only its FX writes and reads. The ctor sets `+0x178` = 0, and the
base clears `+0x174`, `+0x175`. SetTypeInstance runs slots 1 and 2, so each pinwheel starts its FX once at its
creation. Its timer ends at its first update, since `+0x174` is still clear. `+0x17c` is left as `operator new` gave
it.

**Messages.** 465 `[obj]` turns it on and 466 `[obj]` off. Each carries the object alone. The scripts send 465 to
every pinwheel at 0.11 s, and none sends 466.

**The tick** `0x468890` (the frame's listed objects):

1. On (`+0x178` = 1): the sphere tick `0x466390` (the fade, then `+0x175` = `+0x174`, and `+0x174` set when the
   camera's eye is within √`+0x16c` (5,000) and the sphere of radius 120 is in its view). Then, when `+0x175` is
   clear, the FX again (`0x4688c6`). So **every unseen pinwheel starts a new timer each tick**, and each one ends at
   its first update.
2. Off: `+0x174` = 0 alone, and `+0x175` keeps its value.
3. `+0x174` set and `+0x175` clear: sound event 0x1c starts (`0x456200`). `+0x174` clear and `+0x175` set: it stops.

## 2. The glitter, the FX `0x490fc0`

`0x490fc0(obj, &obj+0x174, period, life, spread, dist, n)`. Type 240 passes (0.05, 0.3, 0, 100, 1). It makes n
timers of list T ([PARTICLE.md](PARTICLE.md) §1), each with life 1, age 0, the update `0x491060`, and these fields:

| field | value |
|---|---|
| `+0x1c` | the object |
| `+0x28`, `+0x2c` | the period, the clock (0) |
| `+0x30` | the billboards' life |
| `+0x34` | i × spread / (n − 1) − spread / 2 (n > 1), else the spread. It goes to the billboards' `+0x74`, which nothing reads |
| `+0x38` | dist |
| `+0x3c` | the flag: the object's `+0x174` |
| `+0x40` | far (0) |

`0x48dd80`'s NULL with 1,000 timers live is not tested. Nor is `0x48ddc0`'s with 1,000 billboards.

**The update `0x491060`** (each walk of list T):

1. The flag clear: life = 0 (taken out at the next walk), nothing else.
2. Age = 0, so it lives as long as the flag. The object's `+0x17c` = (dz² + dy²) + dx², with d = its `+0xc` − the
   eye `[0x55a118]`.
3. The clock −= dt. Still above 0: done.
4. The clock = the period. With d² ≤ 6,000,000 (2,449.5 away) far = 0. With far set: done. With d² ≥ 6,000,000
   far = 1. So near it throws a round every period. Far it throws one round, which lasts.
5. The round: for i = 0, 1, … while `0x4372c0(1, buf, i)` finds the i-th marker with bit 1 (its pose asked again:
   slot 3 with 1), one billboard of list B: life `+0x30`, kind 5 (added), uv 0, turn `0x41ffd0(0, 512)` (one
   rand()), white with alpha 255. Its way `+0x5c` is the marker's second point minus its first, normalized when
   it has a length (√((z² + y²) + x²); 1 / l; each × that). `+0x68` is the first point, `+0x7c` = i and
   `+0x58` the object. Far: `+0x80` = the flag, image 57 (the common bank's `+0x4578`), side 160, the update
   `0x4912a0`. Near: `+0x78` = dist, image 51 (`+0x3e28`), the update `0x491400`.

New billboards are taken during list T's walk, so list B's walk updates and draws them the same frame.

**Near, `0x491400`.** t = age / life; grey = alpha = `fistp`((1 − t) × 255); side = t × 70 + 50; at `+0x68` +
(t × dist) × the way. It ends (life = 0) once the object's `+0x17c` is at least 6,000,000.

**Far, `0x4912a0`.** The flag clear: life = 0. Else the marker again (`0x4372c0(1, buf, +0x7c)`, its result not
tested). The way as above; at the first point + 40 × the way. The turn = `fistp`(atan(y / x) × (1/π) × −256
(+ 256 when x < 0) + 128), with x within ±0.001 taken as 0.001 (the slope of the way in world x, y). Then: the
object's `+0x17c` below 6,000,000 ends it, else age = 0, so it holds while the object is far and seen.

The picture: from the start of Level_07 the first pinwheel (x 1,055) sprays six streams of glitter that fade and
grow from 50 to 120 over 100 units and 0.3 s, turning with the arms. From farther than 2,450 each arm wears one
fixed star of side 160 instead.

## 3. The port

- `src/particle.c`: `part_spin` (`0x490fc0`), `spin_t` (`0x491060`, `PART_T_SPIN`), `spin_near` (`0x491400`,
  `PART_SPIN_NEAR`), `spin_far` (`0x4912a0`, `PART_SPIN_FAR`). The pool's host gains `obj_d2` (the object's
  `+0x17c`) and `marker1` (`0x4372c0(1, out, idx)`). The flag is the existing `obj_seen` (the object's `+0x174`).
- `src/view.c`: `spin_make` (the ctor and slots 1, 2), the handler's 465 / 466 (which carry one argument, so they
  are listed among the dispatcher's one-argument messages), `spin_tick_obj` (slot 6, for the frame's listed
  objects as the jets and blowers), `spin_unlisted` (slot 18), and `obj_marker_mask_pts`: the idx-th marker of a
  mask, its points in the x87's float steps ((z m2 + x m0) + m1 y) + m3. Obj gains `pw_on`, `pw_was`,
  `pw_listed` and `pw_d2`, and its `seen` is `+0x174`.
- `--anim-log`: `SPINMSG t slot id`, `SPIN t slot seen was d2 seed` (when seen or was changes), and the sparks in
  the PART lines (fn 17 near, 18 far, with owner, idx and life). The timers are left out of PARTT, as the jets'
  puffs are.

## 4. Checked (2026-12-12)

- **Bit for bit.** `out/b128/ftr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` traces the original. It logs the
  tick (on, seen, was, d2), each FX start and its caller, each timer update (its fields, dt, the eye, the object),
  the markers it reads (after `0x4372c0`), the rand() values, and each billboard update's input and output. With
  `--shot` it also takes the shim's picture. `out/b128/mk.py` turns a trace into cases, and `out/b128/chk.c`
  (`#include`s `src/particle.c`, with the host and rand() fed from the trace) replays them:
  - Level_07 from its start to 4 s: 3,414 near updates and 121 timer updates with 360 billboards made, all equal;
  - Level_07 with her feet set at (1000, 260, 2400) at 1 s, so the first pinwheel is 2,450..5,000 from the eye
    from 1.08 to 2.37 s: 1,836 near updates, 366 far updates, and 132 timer updates with 228 billboards made, all
    equal.

  A tracer note: a near billboard's `+0x80` is the slot's last user's. Reading through it in a hook can fail, and
  the hook then drops its line. ftr.py reads it under a guard.
- **The picture.** Level_07 at 3 s, the camera of the original's shot: the glitter about the first pinwheel as in
  the original's, where the port drew none before.
- **The rand() stream.** The original's `0x491060` draws 1,092 times in Level_07's first 10 s
  (`tools/randcount.py`), and the port 1,188 times (120 a second from 0.11 s). The round is the same; the count
  is not. Its clock is set back to the period, not carried over, so at the original's frames (0.035..0.07 s) a
  round comes every second or third frame, and at the viewer's 0.01 s every 0.05 s (ROADMAP Next steps 5).
- **The 60 s logs** against step 127: the 13 levels without pinwheels are byte-equal. Level_03 gains its five
  init timers and SPINMSG lines; none of its pinwheels comes into the port's view in 60 s. Level_07 gains the sparks, sound
  0x1c's queue, and a moved rand() stream (the faces' blinks, her fidgets, the dashboard's sparkles). Of the
  original's Level_07 rand() callers in its first 10 s, only tool 4's controller `0x48b1a0` (5 draws) is not
  ported now.

Not checked: the far stars' picture against the original's. The port's `--set-pos` run of that moment shows another
scene, the same with the step-127 build.

## 5. Not ported

- `+0x164` &= ~0x1f in slot 1: the other bits of the class word.
- Slot 33 (`0x466410`: `+0x175` = `+0x174`, `+0x174` = 0, detach): nothing sends it to a pinwheel.
- The writes through NULL with a full list T or B. The port skips that billboard and its rand().
