# Type 321: the splat bird

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe runs type 321: a bird that flies
up to the camera, drops its load on the screen, and leaves blots the player wipes off by pressing up quickly
("Press the button quickly to clean the screen."). Ported in `src/splatbird.c` (the class) and `src/particle.c` (the
blots, [PARTICLE.md](PARTICLE.md) §33), with the messages, the tick and the draw in `src/view.c`. Checked against the
original with `out/b157/str.py` (§7). Written for ROADMAP Phase 5, step 157 (2026-12-14).

## 1. The class

| | address | notes |
|---|---|---|
| vtable | `0x4bd3e4` | 0x1e4 bytes; the ctor `0x456d20` makes the bird's calls (`0x463070` at `+0x1c8`) and sets the singleton `[0x545184]` (its dtor clears it) |
| slot 1, init | `0x456e40` | `+0x178` = `+0x17c` = `+0x180` = 0, state `+0x1d8` = 0, `+0x1c0` = 0 |
| slot 2, stop | `0x456e70` | below; also called by the respawn `0x44b88d` (after the swarm's) |
| handler | `0x456ef0` | messages 425 and 426, then the base handler |
| tick | `0x456fa0` | from Game::Frame `0x403133`, after type 111's `0x45e450` and the holder's `0x45cc10`, before the walk `0x402990` |
| draw | `0x457a40` | from `0x402d84`, the end of `0x402d10`, after `0x44cac0`: the prompt |

The scripts make two: Level_02's 1160 and Level_08's 1939. Level_02's bird is model 49 (35 nodes), its load model 53.

| Message | Arguments | What it does |
|---|---|---|
| 425 | [bird, load] (the object itself first) | `0x457490`: the start (§3) |
| 426 | [obj] | stores obj at `+0x180` (`+8` bit 0x20, detached; [FORMAT_INS.md](FORMAT_INS.md)) |

Level_02 sends 425 [1160, 1157, 1161] when she enters volume 339 (by instance 1160, at (63290.6, 2085.6, 12708.4))
and 425 [1160, 1158, 1424] from 1423 on volume 505; 426 [1160, 1156]. Level_08 sends 425 [.., 1940, 1941] and 426
1916.

## 2. The fields

| Offset | Meaning |
|---|---|
| `+0x16c` | a vector, zeroed by the start (`0x490880`) |
| `+0x178`, `+0x17c` | the bird and its load |
| `+0x180` | message 426's object |
| `+0x184`, `+0x190`, `+0x19c` | p0, mid and end: the flight's points |
| `+0x1a8` | t, the state's clock |
| `+0x1ac`, `+0x1b0` | the presses counted in state 4, the frame clock of the last (never set before the first state 4) |
| `+0x1b4`, `+0x1b8` | lvl, how clean the screen is (1 = clean), and its speed vel |
| `+0x1bc` | −1 from the start; nothing reads it |
| `+0x1c0`, `+0x1c4` | the prompt's blink clock and its "off" byte |
| `+0x1c8` | the bird's calls: count, clock, object, kind (`0x4630b0`, as the swarm's: [SOUND.md](SOUND.md)) |
| `+0x1d8` | the state, 0..6 |

## 3. The start `0x457490(bird, load)`

Slot 2 first (§5), the sound 0x34 on the old bird stopped; the new bird and load stored (a −1 keeps the old one);
state 1. From the camera (`[0x55a118]` the eye, `0x55a0f4` forward f, `0x55a0e8` up u: holder 0's, copied by
`0x4864e0`): f's x and z normalized by sqrt(z z + x x), y 0; p0 = that × 1200 + eye (`0x4bd47c`), then p0.y += 400
(`0x4bd478`). t = 1.5. The bird and the load start to fly: moves on, the bird's mocap (the App's `+0x44`, `0x435900`)
with clip 1000 at speed 2, fade 1 for the bird and its fade for the load; `+0x16c` = 0; the sound 0x34 on the bird; the
calls `0x463090(bird, 1)` (count and clock 0); lvl = vel = 0, `+0x1bc` = −1.

## 4. The tick `0x456fa0`

It steps by the game's dt `[0x55a110]`, at this point the frame before's.

- **The flight's points** (states 1 and 2, every tick, `0x457690`): end = f × 100 + eye (`0x4bb258`), then end +=
  u × 50 (`0x4bbdac`); mid = (p0 + end) × 0.5 (`0x4bbd50`, each a product of the sum); mid.y = end.y − 100.
- **The placement** `0x4577a0(P0, P1, P2, P3, s)`: the point of the Catmull-Rom curve `0x4aa2a0` at s (the Ways'
  `way_curve_point`); d = (eye − it) in x and z, y 0, normalized (`0x40e8a0`, ((x x + y y) + z z)); A = (−d.x, d.y,
  −d.z); axis 0 = A × (0, 1, 0) (`0x4103d0`), axis 1 = A, axis 2 = (0, 1, 0). The bird goes there (re-celled,
  `0x413ab0`); its load goes to the first point of the bird's marker 1 (`0x4372c0(1, out, 0)`) with the same axes.
- **State 1**, 1.5 s from p0 toward mid: the bird's fade, while above 0, −= dt × 3 (`0x4bb288`; the load takes it
  too); the points; the placement on (p0, p0, mid, end) at 1 − t × 0.6666667 (`0x4bd474`); t −= dt, at 0 or less
  state 2 with t = 1.5; the calls (`0x4630b0`).
- **State 2**, 1.5 s on to the end: the points; the placement on (p0, mid, end, end + (end − mid)) at 1 − t ×
  0.6666667; t −= dt; at 0 or less state 3: the sound 0x34 stopped, 0xa played (2D), the bird and the load detached,
  the splash `0x490350(the load's +0xc, 1, 0)` ([PARTICLE.md](PARTICLE.md) §31), t = 0.15; the calls.
- **State 3**: t −= dt; at 0 or less state 4: the blots `0x48f790(70)`, t = 0, the holder's card 5 for 1e8 s
  (`0x45c6c0`, [DIALOG.md](DIALOG.md)), the voice line `0x471c80(0x20184, 0x20185, 0x20186)` ([VOICE.md](VOICE.md)),
  `+0x1c0` = 0, presses = 0, `+0x1b0` = −1, the wipe `0x48f8b0`.
- **State 4**, up to 30 s: t += dt; crossing 6 s, the line ends (`0x471e60`) and the card goes (`0x45c750`). When
  `0x484210(2)` (action 2, up: [INPUT.md](INPUT.md)) was pressed: presses + 1, vel += 0.05 (`0x4bbd98`), `+0x1b0` =
  the frame clock. vel −= dt × 0.3 (`0x4bc314`), not under 0; lvl += vel × 0.3 (per tick, not per second). With lvl
  at 1 or more, or no blot left (`[0x5cdab4]`): the line and card end if t is under 6, then state 5 with t = 1.5. At
  t ≥ 30 (`0x4bd470`): card 5 again, the line `0x20187, 0x20188, 0x20189`, state 6 with t = 3.
- **State 5** (wiped): t −= dt; at 0 or less state 0 and the card stops (`0x45cc30`).
- **State 6** (given up): t −= dt; at 0 or less the blots slide off (`0x490310`), state 0, the line and card end.

The wipe follows lvl: its head crosses the screen as lvl goes to 1 (§33 of PARTICLE.md), so the player's presses
push it, and it slows when they stop.

## 5. Slot 2, the stop `0x456e70`

In state 4 with t under 6 (`0x4bb278`) the card stops and the voices are reset (`0x471880`); state 0; the bird
detached and its sound 0x34 stopped; the load detached. The respawn also calls `0x4902e0` (the blots off, the sound
0x61 stopped) and `0x471880`.

## 6. The prompt `0x457a40`

In state 4 only: `+0x1c0` −= the frame's dt; at 0 or less += 0.2 (`0x4bbde4`) and `+0x1c4` flips. While it is 0,
`0x45da70` draws sprite 80 (image 129's left half) at (320, 240) scaled 2.5 × 0.7, colour 0xfe808080, flag 0x107:
the key blinks 0.2 s on, 0.2 s off.

## 7. The port and the check

`src/splatbird.c` (`sbird_init`, `sbird_start`, `sbird_stop`, `sbird_tick`, `sbird_prompt`, `sbird_points`,
`sbird_pose`) runs on a `SplatHost`; `src/view.c` gives it the camera (the holder's eye, f, u), the objects, the
splash, the blots, the card and the voice, and calls it from `game_frame` after the gift's butterfly with the frame
before's dt; the prompt after the textbox in `draw_2d`; the 1200's init, messages 425 and 426, the respawn's stop.
`--anim-log`: `SB t in|out state= seed= w=<21 fields as hex words> a=<bird> b=<load>`, `SBCAM t eye f u` in states
1 and 2, `SBSTART`, `SBSPLASH`, `BLOTSND`.

`python out/b157/str.py LEVEL S DIR [--keys ...] [--setpos T:X,Y,Z] [--shot T]` traces the original raw (the tick's
entry and exits, the start, the placement, the presses, the blots' entry and exits with list 7's vertices, the
foam, bubbles and glints, the sprites, sounds, voices and cards); `python out/b157/cmp.py ORIG VIEW` pairs the ticks
with the port's on `--vm-frames`; `sh out/b157/run.sh TRACE` replays the blots through `out/b157/chk.c`.

Level_02, her set at volume 339 at 5 s, up pressed for 0.08 s every 0.2 s from 9 s, 20 s: the start, the splash at
8.39 s, the blots at 8.55 s, the line's end at 14.56 s, the screen clean at 16.26 s (state 5) and state 0 at 17.76
s in both; the 259 placements' points bit-exact from the original's camera words, and all ticks' words bit-exact but
in the 12 where the port's camera is an ulp off (its eye, f, u); the blots' 1,680 ticks (statics, 70 items, 15
sounds and 1,680 vertex lists), their 1,010 timers and 14,011 sprites, bit-exact. The blots' places are rand()'s:
with the original's seed at their start (a test hook) the free run's blots go as the original's, else they end at
other times.
