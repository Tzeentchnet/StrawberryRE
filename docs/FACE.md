# The faces: eyes, mouths and the instances' texture lists

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe makes the player and her friends
blink, pull faces and talk, and how an instance shows a frame of a multi-frame texture. Ported in `src/face.c` and
`src/view.c` (`--view`), checked live against the original with `tools/facecmp.py` (§6). Written for ROADMAP Phase 5
(2026-12-04).

## 1. The texture list of an instance (`inst+0x120`, `+0x124`)

The `.ins` loader keeps, for each instance, the materials of its model's UV groups that have more than one frame:
more than one in the first layer (`frame+0xc`) or more than one layer (`frame+8`). Each is kept once, in the order it
first appears (the stamp `material+0x134` against `0x50c56c`). The three branches of the loader (`0x41d915`,
`0x41db3a`, `0x41dd10`: the `.hsm` option off, on, on with no kept group) all read every group's header, so the list
does not depend on which groups are loaded. Group materials with bit 31 set have no entry. Polygons do not count.

Each entry is 16 bytes, made at load (`0x41df10`) with mode 0:

| Offset | Meaning |
|---|---|
| `+0x00` | the material's first frame object |
| `+0x04` | mode: 0 frame 0; 1..6 the clock modes of [FORMAT_MAT.md](FORMAT_MAT.md) §5; 7 a fixed frame |
| `+0x08` | modes 1..6: the start time (clock `+0x20`); mode 7: the frame, a `u32` counted from the first frame |
| `+0x0c` | modes 1..6: the duration in seconds |

**Drawing.** The `.ins` path `0x442790` builds an instance's packets. For a material with more than one frame, when
the instance has a list, it asks `0x4a9bc0` for the frame. `0x4a9bc0` finds the material's entry and picks:

- mode 0: frame 0;
- mode 7: first frame + `+0x08` (it can run on into the next layer);
- modes 1..6: as `0x431a80` does for the world, with the entry's start and duration and the first layer's frame count.

So an instance never shows a clock-animated material (`flags & 0x100`) on its own: it shows frame 0 until a message
starts it. Few models use one: 4 instances on Level_04, 7 on Level_05, 4 on MG_04 and 11 on MG_05. The world's `.sts` passes (`0x4208b0`, `0x420c20`) use the material's own clock slot (`0x431a80`) instead.

**Messages** (base instance handler `0x43a7d0`; the byte `dir` is 1 forward, 0 backward, 2 ping-pong):

| id | args | case | effect on every entry |
|---|---|---|---|
| 21 | inst, dir, t | 16 | mode 1, 2 or 3 (once), start = now, duration = t / 100 s |
| 23 | inst, dir, t | 17 | mode 4, 5 or 6 (looped), the same |
| 24 | inst | 18 | mode 0 |
| 25 | inst, k | 19 | mode 7, frame k |

Another `dir` leaves the mode as it was but still sets the start and duration. In the live traces the scripts send
23 [inst, 1, 50] eighteen times (Level_05, Level_06, MG_04, MG_05: the 0.5 s loops of FORMAT_MAT.md §5) and 25 once.

## 2. The face controller (`0x47beb0` .. `0x47c640`)

The player (`+0xc58`, made by her ctor `0x4505a0`, reset by her start `0x4513c0`) and type 200 (`+0x16c`, made by its
init `0x462040`) own one. It works on the owner's texture list. Its fields:

| Offset | Meaning |
|---|---|
| `+0x00` | the owner instance |
| `+0x0c` | state: 0 blinking, 2 an expression for a time, 3 talking (1 is handled but never set) |
| `+0x10` | the eyes are shut |
| `+0x14` | blinks left in this run |
| `+0x18` | the timer |
| `+0x20`, `+0x24` | the talking mouth's step and timer |
| `+0x28`, `+0x2c`, `+0x30` | the entries of the materials tagged 3001 (eye A), 3002 (eye B) and 3000 (the mouth); 2, 1 and 0 when not found |
| `+0x34` | 5 × {`f32` timer, `i32` animation}: frames that events hold (§3) |

**Init** `0x47beb0`: the three indices (`0x47c410`: the last entry with each tag), +0x14 = 1, the holds cleared
(timer −1, animation −1). Then `0x47bef0`. Its state field is not initialised, and the original's runs show the
reset happening for every new face (§6), so the port treats it as not 0.

**Frames** `0x47c090(k)` (nothing when the list is empty): 0 both eyes open, 1 both shut, 2 eye A shut, 3 eye B
shut, 4..8 the mouth's frames 0..4. Each sets the entry to mode 7 with that frame.

**Reset** `0x47bef0` (only when the list has an entry and the state is not 0): `0x47c2e0` (state 0, frames 0 and 4,
timer 2.0), then timer 0, eyes open, the talking step and timer 0.

**Tick** `0x47bf60` (the player: first in her frame update `0x451e10`; type 200: its tick `0x462080` after the
base's `0x456920`), dt = the game's (`0x55a110`, 0 when paused), which Game::Frame sets to the clock's `+0x28` only
after her update and the walk (`0x4032ef`): the frame before's, 0 in the load's frame and its 0.1 in the frame after it
([VM.md](VM.md) §5; out/b175/py/ftr.py traces it):

1. The holds: each with a timer above 0 counts down. When it runs out, or the owner's animation (`+0xd4`) is no longer
   the one it was set in, it ends and its entry shows frame 0. While any hold runs, nothing else happens.
2. The timer goes down by dt.
3. State 0: blink. States 1 and 2: back to rest when the timer is out (`0x47c2e0`). State 3: blink, then the mouth
   steps every 0.1 s through frames 8, 7, 8, 4, 7, 8, 7, 8, 4 (mouth frames 4, 3, 4, 0, 3, 4, 3, 4, 0), from the second.
   The mouth's timer `+0x24` goes down by the frame's own dt, the clock's `+0x28` (`0x47bff0`), not the game's dt
   the holds and the timer take: under the original's frames the two differ (since 2026-12-17, step 184).

**Blink** `0x47c310`. With the eyes open and the timer out: shut them (1) for 0.2 s. When no blinks are left, a new
run starts: 1, and `rand() % 8` (`0x41ffc0`) gives 3 blinks for 0, 2 for 1..2. With the eyes shut and the timer out:
open them (0), then draw `rand() / 32767` (`0x41fff0`) and wait (that + 1) × 2 s, or 0.1 s while the run goes on.
Both draws come from the CRT `rand()` the VM and the player's fidgets use.

**Expressions** `0x47bf20(e, t)`: e = 9 talks (rest, state 3, the step and its timer 0); any other e sets frame e,
state 2 and the timer t.

**Messages** (`0x47c3d0`; type 200's handler `0x4620a0` and the player's `0x454230`, case 20):

| id | args | |
|---|---|---|
| 450 | obj, e, t | `0x47bf20(e, t / 100)` |
| 451 | obj | the reset `0x47bef0` |
| 452 | obj | talk: `0x47bf20(9, 0)` |

The live traces have 450 [obj, 1, 400] (eyes shut for 4 s) on Level_04, Level_05, Level_06, Level_08, MG_04 and
MG_05, and on Level_06 450 [player, 7, 400] then 450 [player, 1, 400] at 12.18 s.

Type 110 (the dialogues, `+0x288` the friend who speaks) and the code at `0x471xxx` also drive a type-200 face:
`0x45cdb0` makes it talk and `0x45cd60` resets it, when the speaker's kind (slot 8) is 1 or 2 with sub-kind `0x40`.
Type 110 is ported ([DIALOG.md](DIALOG.md)); the voice controller `0x4718b0` is not (DIALOG.md §5).

## 3. The CSTM events (`0x435200`, `0x4aa350`)

[FORMAT_ANI.md](FORMAT_ANI.md) §2.4 lists the events of the mocap clips. The event window `0x435200` is slot 5 of the
class objects (`0x456c10`), of the characters (`0x44a730`, after the `.ins` node events `0x434f90`, which the data
never has) and of the player (`0x451b70`). Plain instances have an empty slot 5, so the Level_01 cutscene girls, which
play `Mocapint` without a class, send nothing.

It runs only for an instance posed this frame (`+0x64` = the clock's frame count) whose animation (`+0xd4`) is a mocap
id. When it also ran in the frame before (`+0xec`):

- same clip as last time (`+0xf0`) and no wrap: the events with last position (`+0xf4`) ≤ time < this position (`+0xd0`);
- else (another clip, or a loop that wrapped: `+0xc0` with `+0xe4` = 1 and a speed not 0): the old clip's from the
  last position up to 1000, then, unless the last position was 1e9 or more, the new clip's from 0.

Then `+0xec`, `+0xf0`, `+0xf4` take this frame's values. The request controller (`0x4359e0`) starts the window over
for a new request: with sync, `+0xf0` = its first animation (0 when the instance cannot play it) and `+0xf4` = 0;
without, `+0xf4` = 1e9, so the new clip's first events are skipped.

`0x4aa350(ani, clip, t0, t1)` sends `{clip, time, type, record}` for each event of the clip, in order, while
time < t1, when time ≥ t0, to slot 0 of the listener at `inst+0x30`:

| listener | type 0 | type 1 | type 5 | type 6 | type 7 | others |
|---|---|---|---|---|---|---|
| the player `0x454be0` | a sound (`0x45ef00`) | a footstep: unless a type-310 lock is active (`0x467c80`), `rand() % (b − a + 1)` picks its sound | `0x44a9b0` | a sound | her face | `0x44a9b0` |
| the characters `0x44a9b0` (types 100..102) | a sound | a footstep, `rand()` always | a random frame for the texture list | `0x402ff0` | `0x402ff0` | `0x402ff0` |
| type 200 `0x4620d0` | the player's | the player's | the player's | the player's | its face | the player's |
| the other classes `0x456be0` | the player's listener (`0x44cab0(0)`) for every type |||||

A lock (type 310, `0x466f50`) becomes active only when a bonus is collected into it (`0x467140`).

**Type 7** `{u32 k, f32 t, u32 frame}` (`0x47c5b0`): k 3 talks (`0x47bf20(9, 1.0)`), k 4 resets; k 0 holds the mouth,
k 1 eye B and k 2 eye A on frame for t seconds, or until the owner's animation changes. `MocapCha` has 29 such
events (clip 14: the eyes shut for 0.4 s and mouth frames), `Mocapint` 38 and `Mocapfin` 30 (talking spans).

## 4. The port

- `src/level/ins.c` keeps each model's UV-group materials (`InsModel.matref`); `src/view.c` (`obj_tex`) makes every
  object's list from those with more than one frame.
- `src/face.c`: the list's messages (`tex_msg`), the frame pick (`tex_frame`), the face controller.
- `src/level/ani.c` keeps the `CSTM` blocks (`ani_events` = `0x4aa350`); `src/level/anim.c` has the window
  (`anim_events` = `0x435200`) and the controller's restart of it.
- `src/view.c`: the faces of types 1 and 200 at their class start, messages 21..25 and 450..452, the player's face tick
  first in her update and type 200's in its tick, the listeners (faces, and the footsteps' `rand()`), and the pack's
  frame in the instance pass (`obj_frame`).

Differences:

- The viewer has no game camera. It ticks and runs the event window for every attached object, where the original
  does it for the frame's listed (`0x402990`) and posed (`+0x64`) ones. Type 200's tick (its face) runs for the
  listed ones only since step 187 (its lists are the original's since steps 171..174): Level_02's 1166 takes its
  first face step at 3.12 s, when it comes into the list, and Level_08's 1114..1922 none in 20 s, as the original's;
  before, every attached one stepped once in the frame after the tick at 0, a blink ahead.
- Frames the original would read past a material's end (mode 5 at the loop's start, a too large mode-7 frame) are
  clamped; a face whose model lacks a tag writes to entries 0..2 as the original does, and to nothing past the list.
- The type-310 locks are taken as inactive.

## 5. Where the faces are

The type-200 objects are the friends: 1 on Garden, 2 or 3 on MG_01, MG_04 and MG_06, 5 or 6 elsewhere. In every live
trace each of them becomes one of type 110's dialogue cards (message 372 [owner, i, obj] detaches it; 373 shows card i
in front of the camera). So they are not in the world, and until a dialogue shows one, only the init's reset touches
their faces, in the original as in the viewer. The cards are ported since 2026-12-04 ([DIALOG.md](DIALOG.md)).

## 6. Checks (`python tools/facecmp.py LEVEL`)

The original runs under `tools/vmtrace.py` with breakpoints on `0x47c090` (FACE: time, owner, k), before the two
`rand()` of a blink (`0x47c35b`, `0x47c39b`: FRAND with the seed), on `0x435200` (whose window) and `0x4aa3cc` (EV:
clip, time, type). `StrawberryRE.exe --view LEVEL --time S --anim-log FILE` writes the same lines. The two `rand()`
streams differ, so each side's blinks are checked against the formula of §2 from its own seeds; the events are
compared in order and time.

**Frame by frame** (2026-12-17, step 184; `--frames`). Both sides also write an FT line at each step `0x47bf60` past
its texture check (`0x47bf75`): state, shut eyes, blinks left, timer, the mouth's step and timer, the five holds'
timers, the game's dt and the frame's own, the floats as raw words (the viewer with `--face-log`). With `--frames` the
viewer runs the original's frames (a fresh run's `trace_face_LEVEL.txt` has them) and the FT lines are paired by
(slot, VM time, nth step) after 10, every field exact; the blinks' seeds are counted, since a seed that differs
makes every wait after it differ. On a fresh 20 s Garden run all 1,293 steps (her face and the friend's) and all 24
seeds equal the original's. On the page levels (Level_02, Level_03, Level_06) the steps equal the original's up to
the first blink draw after the page, whose seed differs: page 0x20's frames at time 0 draw a machine-timed number of
`rand()` ([VM.md](VM.md) §5); the talk's fields equal throughout (Level_03: 1,820 of 1,820). MG_01's friend: equal up
to its first draw at 6.88 s, whose seed differs.

Results (2026-12-04; Level_07 and MG_02 20–30 s, the others 10–30 s):

| level | blink steps, original (off) | viewer (off) | CSTM events orig / viewer / same | viewer vs original |
|---|---|---|---|---|
| Garden | 43 (0) | 20 (0) | 15 / 15 / 15 | +0.01 .. +0.10 s |
| Level_02 | 31 (1) | 22 (0) | 8 / 8 / 8 | −0.10 .. +0.02 s |
| Level_03 | 31 (1) | 17 (0) | 4 / 4 / 4 | −0.58 .. −0.57 s |
| Level_04 | 23 (1) | 13 (0) | 2 / 2 / 2 | −0.09 .. −0.08 s |
| Level_06 | 20 (2) | 17 (1) | 6 / 6 / 6 | +0.02 s |
| Level_07 | 24 (1) | 27 (0) | 3 / 3 / 3 | +0.02 .. +0.03 s |
| Level_08 | 17 (1) | 16 (0) | 6 / 6 / 6 | +0.02 .. +0.04 s |
| MG_02 | 17 (1) | 17 (0) | 29 / 29 / 28 | −0.10 .. +0.02 s |

- The original's one miss on each level is its first blink, held 0.29 s by the long first frames. The other misses
  are Level_06's message 450 [player, 1, 400], which shuts her eyes outside the blink (12.19 s in the original, 12.02 s
  in the viewer).
- Every new face gets the reset (frames 0 and 4) at the start on both sides, the friends' included.
- MG_02's one different event is a footstep at 17 s, where her clip differs. Level_03's events come 0.57 s early
  because her path there does (PLAYER_MOVE.md).
- In the original one friend per level talks for seconds (Garden 125 frames, Level_06 76, Level_03 92): a type-110
  dialogue (§2), ported since 2026-12-04: 132, 77 and 26 in the viewer, the voice lines that make her talk again not
  being ported ([DIALOG.md](DIALOG.md) §5, §6). On Level_08 the viewer also blinks the friends of the second set, which the original
  does not tick there (they are not in its frame list).
- The CRT `rand()` streams cannot meet yet: at Level_07's first fidget the original has drawn 3,223 numbers since
  `srand(1)`, the viewer 7 (the faces and footsteps add a few; most of the original's come from systems not ported).
  `tools/animcmp.py Level_07` gives 13 of 15 (15 of 15 before), as other fidget picks change the timeline; every pick
  still follows its formula.
- Seen in the viewer: Level_07 with `--cam 458.7,120,310.5,-62,-10`, her eyes are shut at `--time 0.1` and open at 0.3.
