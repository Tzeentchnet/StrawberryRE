# Type 170: the blowers

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers type 170: the wind that blows along a
marker, lifts or pushes the player, and carries a stream of leaves or stars. The class's own string calls it a
"Blowing Instance", and its FX a "WindyLeaf". It is ported in `src/wind.c` (the class) and `src/particle.c` (the
leaves), with the hooks in `src/view.c`. Written for ROADMAP Phase 5 (step 127, 2026-12-12). Before this step the port
made none of the class: the fans drew their model, nothing blew, and the leaves' 1,800 rand() at Level_07's load kept
the port's stream off the original's ([CLOUD.md](CLOUD.md) §7).

## 1. The class

Type 170 is SetTypeInstance's case `0x4057bd`: 0xe8c bytes, the ctor `0x46a080` (on the base ctor `0x466260`, the
sphere classes of [COLLECT.md](COLLECT.md) §1), vtable `0x4be1bc` (34 slots). The scripts make 71: Level_01 3,
Level_03 9, Level_04 17, Level_05 6, Level_06 20, Level_07 6, Level_08 10. Its own slots:

| slot | function | what |
|---|---|---|
| 1 | `0x46a220` | the base init `0x456800`, then the leaves' init (§4) with 1.5 s and the mode |
| 2 | `0x46a250` | the base reset `0x456840`, then the same |
| 6 | `0x46a280` | the tick (§3) |
| 15 | `0x46a370` | the handler: messages 430..432 (§2), the rest to `0x456a40` |

SetTypeInstance runs slots 1 and 2 one after the other, so each blower inits its leaves twice as it is made. Its
class word `+0x164` is `(x & 0xfffff845) | 0x45`, kind 5: EnterLevel's slot-2 pass (`0x44a7e0`, kind 2) skips it.

The ctor lists it: `0x5594b8` holds up to 64 (count `0x5595c8`; "Too many Blowing Instance (max is %d)"), in
creation order; the dtor `0x46a1a0` empties the whole list. Its defaults:

| field | value | what |
|---|---|---|
| `+0x178`, `+0x17c` | 300, 300 | the cone's radius at the source and at its end |
| `+0x198` | 500 | the cone's length |
| `+0x19c`, `+0x1a0` | 100, 100 | the strength and its target |
| `+0x1a8` | 1 | the leaves' mode: 1 billboards, 0 quads turned by their own matrix |
| `+0x1ac` | | the leaves (§4) |

## 2. The handler `0x46a370`

| message | what |
|---|---|
| 430 `[obj, len, r0, r1]` | The object's first marker with bit 1 (`0x4372c0(1, out, 0)`): the source `+0x180` = p0, the way `+0x18c` = (p1 − p0) normalized (the squares summed as (dx² + dy²) + dz², scaled by 1/n only for n > 0). Then `+0x198` = len, `+0x178` = r0, `+0x17c` = r1. The original reads the buffer whether a marker was found or not. |
| 431 `[obj, on, ms, mode]` | target `+0x1a0` = 100 if on is 1, else 0; the rate `+0x1a4` = 100 / (ms × 0.01) a second; `+0x1a8` = (mode ≠ 1). On: the leaves' init with 1.5 s. Off: the leaves stop (`0x499840`) and the sound stops (`0x46a7e0`). |
| 432 `[obj, on, ms, mode]` | `+0x1a8` = (mode ≠ 1); the strength and its target 0 (no wind). On: the leaves' init with ms × 0.01 s. Off: as 431's. |

In the scripts:

- **430.** Every blower: lengths 500 to 3000, radii 10 to 500.
- **431.** Level_01's and Level_08's with the mode argument 1 (quads), the other levels' with 0 (billboards).
  Level_04's 17 fans pulse: on for 3 s, off for 1 s, ramped in 0.5 s (448 messages in 60 s); Level_06's too (293).
- **432.** Level_03 (2) and Level_08 (1).

## 3. The tick, slot 6 `0x46a280`

It runs for the frame's listed objects, with the game's dt `[0x50d174]+0x28`:

1. `+0xc4` = −1 (the clock's speed; `+0xc8` is kept). Its animation then runs backwards, so the clock never takes a
   cached pose for it ([FORMAT_INS.md](FORMAT_INS.md) §9.1), and the sphere cull's end (`0x4665d3`) poses and relinks it
   in every frame it is in view. The walk runs it under page 0x20 too: `+0xc4` is −1 from the second frame at time 0
   (step 174, `out/b174/py/ctr.py`). Ported (`class_tick`): the port writes it for every listed blower, the frames
   under page 0x20 included, where it skips the rest of the tick.
2. When the strength `+0x19c` is not its target: toward a target under 5 it falls by dt × rate and stops at 0;
   otherwise it rises by dt × rate and stops at 100.
3. `0x466380(+0x198)`: the sphere's radius `+0x170` becomes the length.
4. The sphere tick `0x466390`: `+0x175` = the last `+0x174`; `+0x174` = camera 0 within sqrt(`+0x16c`) and the sphere
   in its view ([COLLECT.md](COLLECT.md) §1).
5. In view: when it was not before, sound event 0xc (billboards) or 0xd (quads) starts on the object (`0x46a7b0`);
   then the leaves step (`0x499180(-1)`, §4). Out of view: that sound stops (`0x46a7e0`), every tick.

A blower never listed is never ticked: its strength stays where the messages left its target only through later
ticks. So a fan switched off while out of view still blows at 100 until it is first seen.

## 4. The leaves, the FX "WindyLeaf"

`+0x1ac` holds the owner (`+0`), 20 records of 0xa4 bytes from `+4` (the ctor `0x498e40`; `0x42e000` does nothing,
the object's memory is zeroed) and the mode `+0xcd4`. A record:

| field | what |
|---|---|
| `+0`, `+4` | life, age; a flight lasts life − 1 s, and age < 0 waits |
| `+0xc` | the place |
| `+0x1c..+0x1f` | the colour |
| `+0x20` | the billboard's turn (512 steps) |
| `+0x24`, `+0x30`, `+0x34`, `+0x3c` | side, texture record, corners' uvs (0), the renderer's list (4) |
| `+0x40` | the quad's matrix (mode 0) |
| `+0x68`, `+0x6c`, `+0x70` | the owner's r0, r1, length at the flight's start |
| `+0x84`, `+0x88` | its turn about the axis at the start, its half-turns in a flight |
| `+0x8c`, `+0x8d` | shown from its next step; ends after its flight |

### 4.1 The init `0x498e80(owner, t, mode)`

With s = t × 0.05, a = s − 0.02 and c = s − a (all in floats), life = t + 1, and for leaf i (0..19):

- age = −((r × c + a) × i), r = rand() / 32767: the leaves start one after the other, about 0.05 t apart;
- the turn = r × 2π, the half-turns = r × (len × 0.005 − len / 300) + len / 300;
- mode 0: three angles r × π, the matrix Rz · Rx · Ry (`0x40fb40` twice, rows), side 100, texture record 13 or 124
  of the common bank by rand() % len < 500;
- mode 1: side 60 and record 54, or side 180 and record 4, by rand() % len < 500; the turn rand() % 512;
- not stopped, shown from its next step, colour 0.

That is 7 rand() a leaf in mode 0 and 5 in mode 1: 140 or 100 an init. len is fistp'd (rounded) before the `%`.

### 4.2 The step `0x499180(speed)` ("ProcessFxWindyLeaf Speed : %f")

The tick passes −1. For each leaf, with lim = life − 1 and the game's dt `[0x55a110]`:

1. Past its flight (age > lim): a stopped leaf gets life 0, which ends it for good (lim −1 from then on), and is not
   drawn. Otherwise, a new flight: with speed ≥ 0 life = speed + 1; a new picture (rand() % len, as the init's);
   age −= lim; shown from now, colour 0; the owner's r0, r1 and length now; new half-turns (one rand()).
2. Flying (age ≥ 0): on its first step the colour is 0x80 grey, alpha 0xff. With u = age / lim:
   - in its last 0.3 s, g = 1 − (age − (lim − 0.3)) × 3.3333 and the alpha is `_ftol(g × 255)` (list 4; another list
     would take the grey `_ftol(g × 128)`);
   - its place: radius rad = (r1 − r0) u + r0 and along = u len; the turn ph = u × half-turns × π + its turn; the
     point (0, rad, along) turned by −ph about z (the quaternion (0, 0, sin(−ph/2), cos(−ph/2)), `0x40f660`), into
     the frame `0x489640` builds from the owner's way (row 2 the way), plus the source;
   - mode 0: its matrix turns each step, cumulatively: rows 1 and 2 by u / 6 about row 0, then every row's (x, z) by
     cos(ph / π × 512 steps) / 2 + (half-turns π + turn) / (lim / dt). The sines stay at the x87's width. Then
     `0x485d50` builds the quad from the record into `0x55a120` and `0x486320(0)` adds it to camera 0's list;
   - mode 1: its turn += fistp(dt × 400) steps, and a billboard copy goes to `0x486d90(copy, 0, 0)`.

   Both refuse in tool 3's sequence (App+0x190 bit 0x40).
3. age += dt.

`0x499840` sets every leaf's stop flag: each ends after the flight it is in.

## 5. Her push, in her physics `0x478f50`

Before the sweep (`0x478fd1..0x479148`), `0x46a560(out, her feet +0x240, entering)`, entering = her `+0x3d8` clear,
walks the list:

- a blower with a strength under 50, or detached (`+0x1c` = −1), is skipped;
- d = her feet − the source; dist = |d| ((dz² + dy²) + dx²); d normalized when dist > 0;
- proj = d · way; behind the source (proj < 0) it is skipped;
- the foot on the axis f = source + proj dist × way; the length L, less 300 and at least 100 when entering (so she
  must come 300 deeper in to enter than to stay);
- |f − source|² > L² (past the cone's end) is skipped;
- the radius there r0 + (r1 − r0) |f − source| / len; her feet farther from the axis are skipped;
- of the rest, the nearest source (dist < best, from 9999999) gives out its way, and the result is 1.

In one: the way is normalized again and her step `+0x250` += way × her dt `+0x3ec` × 400; her controller is posted
request 47 (slot 4, the flight's pose) and the jumper reset (`0x44cb40`). Entering, sound events 0x15 and 0x68 +
rand() % 2; then `+0x3d8` = 1. Out of all: leaving (`+0x3d8` set), sound 0x16 and, when rand() % 3 is 0, 0x71; then
`+0x3d8` = 0.

So an upward fan lifts her at 400 a second to the cone's top, where she drops out, falls 300 and is caught again: she
hovers in its last 300. Level_04's pulsing fans let her fall when they stop.

## 6. The port

- `src/wind.c`: the class (ctor, slots 1 and 2, the handler, the tick, the cone test), `src/particle.c`: the leaves
  (`part_wind_init`, `part_wind_tick`, `part_wind_stop`), all in floats in the original's order.
- `src/view.c`:
  - `World.wind` (the list, heap: 64 × 20 leaves), `wind_make` at message 1200 (the ctor, slots 1 and 2);
  - 430..432 to `wind_msg` (the marker by `obj_marker1_pts`), the sound's stop;
  - `wind_tick_obj` for the frame's listed blowers, as the gas jets (not before the first list, nor in the first
    frame under page 0x20); the leaves go to the frame's quads (`g_spr`: billboards and turned quads), drawn with
    the particles, not in tool 3's sequence;
  - `wind_push` in `player_move` after the platform's forward (`0x478fc1`), `World.in_wind` her `+0x3d8`;
  - the cull's sphere (`obj_cull`) takes the blower's `+0x170`.
- `--anim-log` writes `WINDINIT t slot n seed`, `WINDMSG t slot id a b c have pos dir seed`, `WIND t slot power
  seen` (when it comes into or out of view or its strength moves) and `WINDIN t 1|0 ...` (she enters or leaves).

## 7. Checked (2026-12-12)

- **The rand() stream.** `tools/randcount.py`, the original's draws in `0x498e80` in the first 3 s:
  - Level_07: 360 leaves × 5 = 1,800 (6 blowers, three billboard inits each: slots 1 and 2, then 431);
  - Level_01: 120 billboard leaves (slots 1 and 2) and 60 quad leaves (431, mode 1) = 1,020.

  The port draws the same, in the same places.
- **Her push, frame for frame.** `out/b127/wtr.py LEVEL S DIR T X,Y,Z` traces the original with her feet set at T:
  each cone test (`0x47901a`: the result, the way, her feet, `+0x3d8`, her dt, her step), her step after the push
  (`0x479148`), the blowers' ticks, the leaves before and after each step, the inits and their rand() values. The
  port ran on the original's frames (`--vm-frames`, its set-pos one frame later: the original's lands after that
  frame's physics), with a temporary log:
  - Level_04, her feet on fan 195 at 60.5 s (up to 63 s): her step after the push equal in 111 of 111 frames, her
    feet in every frame. She rises at 400 a second, leaves the cone at its top (y 1011) at 62.50 s in both;
  - Level_08, on the slanted blower 1802 (way (0, 0.866, −0.5)) at 60.5 s (up to 66 s): 198 of 198 frames equal;
    she is carried up and back, drops out at 63.03 s, is caught by the next blower at 63.63 s and leaves it at
    64.61 s in both;
  - Level_04 to 66 s: the same enter and leave times through two of the fans' off and on cycles (62.82, 63.38,
    63.85, 64.94 s).

  Out of every cone the original's way is the stack's leftovers, the port's 0.
- **The leaves, bit for bit.** `out/b127/mk.py` turns a trace into cases and `out/b127/chk.c` (`#include`s
  `src/particle.c`, rand() fed from the trace) replays them:
  - Level_08 (quads) to 66 s: 44 inits and 1,074 steps (87 with new flights), 22,360 leaves, all equal;
  - Level_04 (billboards) to 66 s: 291 inits and 691 steps (115 with new flights), 19,640 leaves, all equal.
- **The 60 s logs** against step 126: the 8 levels without blowers byte-equal. The 7 with blowers gain the WIND
  lines, and their rand() stream moves. Type 240's FX (`0x490fc0`, 300 draws in Level_07's first 3 s) and others
  still keep it off the original's, so the A/B tools' random picks move both ways (Level_06's animation score 35.2
  to 18.4, Level_07's 16.8 to 33.6; sound on Level_01 96.9 to 152.4, Level_07 642 to 754).
- **The picture.** Level_04 at 61.5 s: the stars rising in the vents' columns; Level_07: she floats above the red
  fan among its stars.

Not traced: the camera's view of the leaves against the original's (the shots at the level's start show no
blower).

## 8. Not ported

- The other bits of the class word `+0x164`.
