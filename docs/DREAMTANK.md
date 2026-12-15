# Type 120: MG_04's dream tank

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe runs type 120, MG_04's game. She
rides a tank along the floor while two to four conveyor belts carry good and bad dreams past it. The tank catches
the dreams that come near. A good one counts one, a bad one takes the difficulty's penalty off the count, and the
game is won at the target. Ported in `src/dreamtank.c` (the class) and `src/particle.c` (the dreams' trails and
bursts, [PARTICLE.md](PARTICLE.md) §34). The messages, the tick, the tank and the HUD are wired in `src/view.c` and
`src/hud.c`. Checked against the original with `out/b158/ttr.py` (§8). Written for ROADMAP Phase 5, step 158
(2026-12-15).

## 1. The class

| | address | notes |
|---|---|---|
| vtable | `0x4be2f0` | 0xd60 bytes; the ctor `0x46aa70` sets the singleton `[0x5595e0]` |
| slot 1, init | `0x46ab60` | below |
| handler | `0x46b060` | messages 380..387, then the base handler |
| slot 6, tick | `0x46aca0` | from the walk `0x402990` (the frame's list), with the game's dt `[0x55a110]` |
| `0x46be00` | | returns `+0xd50`: 0 while she is in the tank |
| `0x46be10` | | her outfit's tank (§5), from the end of her update `0x451ce0` |
| `0x46bbf0` | | a debug print of message 385's objects through `0x42de10`, which prints nothing |

MG_04's script makes one, object 24 (`0x1000018`).

**The init** `0x46ab60` clears the item count and both pools (`rep stosd`, 30 slots each), then sets the period 0,
p_good 30.0, target 10, speed 1, ntank −1, the start's camera (eye (−774, 1315, 80), look-at (−158, 887, 81)) and
`+0xd50` = 1. It also sets up the sprite module ([TOWN.md](TOWN.md) §4): picture turn 0 (`0x491bf0`), defaults
(`0x491a20`), grey 0x80 with alpha 0xff (`0x491ad0`), side 200 pulsing (`0x491b80(200, 1)`).

## 2. The fields

| Offset | Meaning |
|---|---|
| `+0x16c` .. `+0x17c` | the lanes (message 380, 4 at most) and their count |
| `+0x180` .. `+0x1f8` | the good dreams' pool (message 381, 30 slots) and its count |
| `+0x1fc` .. `+0x274` | the bad dreams' pool (message 382) and its count |
| `+0x278` | the items on the lanes, 0x2c bytes each: the dream, the dream again (`0x499cc0`'s emitter), the trail's clock, a sprite mark (6 words, `0x491de0`), life (one pass of its clip 1, `0x435e30`), good |
| `+0xcc8` | the item count |
| `+0xccc` .. `+0xcdc` | message 385's objects and their count (only the debug print reads them) |
| `+0xce0` | the first 385 object's floor (`0x4169e0`) + 10, read by the debug print only |
| `+0xce4` | the tank |
| `+0xce8` .. `+0xcfc` | the friends' tanks (outfits 0..4), and the first tank (her own) |
| `+0xd00` | the number of tanks − 1 (−1 at the start) |
| `+0xd04` | the lanes that run |
| `+0xd08` | p_good, the chance of a good dream |
| `+0xd0c` | the target |
| `+0xd10` | the dreams' clip speed |
| `+0xd14` | the time between two dreams |
| `+0xd18` | the penalty of a bad dream |
| `+0xd1c` | the count |
| `+0xd20` | the clock to the next dream |
| `+0xd24` | the HUD's fade, in (state 1) and out (state 2) |
| `+0xd28` | the count's pulse after a catch |
| `+0xd2c` | the last catch was good |
| `+0xd30`, `+0xd3c` | the start's eye and look-at |
| `+0xd48` | state: 0 idle, 1 the game, 2 won |
| `+0xd4c` | the tank's clip: 1 still, 2 right, 3 left |
| `+0xd50` | 1: she is herself; 0: she is in the tank |
| `+0xd54` | message 384's variable |

## 3. The messages and the script

| Message | Arguments | What it does |
|---|---|---|
| 380 | [game, lane] | a lane |
| 381 / 382 | [game, mesh] | a good / bad dream into its pool; `+8` \|= 0x60 and detached |
| 383 | [game, p_good, target, lanes, speed, period, penalty] | the settings; p_good, speed and period × 0.01 (`0x4bb28c`) |
| 384 | [game, var] | the variable set to 1 when the game is won, then the start (below) |
| 385 | [game, obj] | kept for the debug print |
| 386 | [game, tank] | a tank (below) |
| 387 | [game, on] | `+0xd50` = (on == 1); at 0 the tank is attached where it is (`0x413a50`) |

**Message 386** (`0x46b266`): the object becomes `+0xce4` and gets the App's `+0x4c` mocap (`0x435900`, Mocaptan).
It also gets `+8` \|= 0x20, `+0x128` \|= 0x61 (one shadow: `+0x13c` = 1, `+0x140` = 0, `+0x144` = 1) and its
blender (`0x4348d0`). Then it is detached (`0x413b10`), and clip 1000 at 2.5 is queued four times (`0x435d70`). The
first tank goes to `+0xcfc`, the others to `+0xce8`[`+0xd00`].

**The start** `0x46b620`: every item goes back to its pool (`0x46b760`), the clock and count are cleared, and the
state becomes 1. The camera goes to the class's own eye and look-at with a view angle of 85 (`0x40cd40`, `0x40ca00`,
`0x40bf80`). The lanes that run get messages 4 [lane, 0, 1, fistp(300 / speed)] (clip 0 looped) and 23 [lane, 1,
fistp(50 / speed)] (the belt's texture looped), sent straight to their handler. The others get 5 and 24. The fade
starts at 0.

MG_04's script sends 380 for 16, 17, 18 and 15, 381 and 382 for eight dreams each, 385 for 56, 57, 58 and 55, and
386 for 59, 64, 63, 65, 61 and 62 at 0.10 s. The models of these six are `C_DreamTank` (59, Charlotte, her own),
`L_`, `G_`, `O_`, `R_` and `A_DreamTank`. After the confirm page it sends 383 with the settings of the difficulty
(global 1), 384 [24, var 1] and 387 [24, 0], and at the end 387 [24, 1]:

| Difficulty | p_good | target | lanes | speed | period | penalty |
|---|---|---|---|---|---|---|
| 0 | 0.60 | 20 | 2 | 0.90 | 2.50 | 1 |
| 1 | 0.40 | 20 | 2 | 1.00 | 2.00 | 2 |
| 2 | 0.40 | 20 | 3 | 1.30 | 1.50 | 3 |
| 3 | 0.30 | 20 | 4 | 1.30 | 1.20 | 4 |

When the page times out instead (28.8 s in an idle run), the script sends 383, 384 and 387 once a tick for about
0.1 s. The original and the port do the same.

## 4. The tick

State 0 detaches the tank. State 1:

1. The sprite module's icon is set to picture 8 (`0x491c00(8)`).
2. Each item, in order:
   - a bad dream: its mark flashes (`0x491e60`) 200 from its marker towards the eye (the marker is `0x4372c0(1,
     out, 0)`: the first marker node with bit 1, its first point);
   - a good dream: its trail `0x499cd0` (PARTICLE.md §34).

   Then life −= dt. At 0 or below, the dream goes back to its pool, detached (`0x46b590`), and the last item moves
   into its place.
3. clock −= dt. At 0 or below, a new dream: good when rand01 < p_good, on lane rand() % lanes; then clock += period.
   **The spawn** `0x46b3f0(lane, good)` takes the pool's entry rand() % n and moves the last entry into its place.
   With an empty pool it prints "No Mesh to start bonus GOOD" (or BAD). The dream gets the lane's `+0xc` and axes and
   is re-celled (`0x413ab0(0)`). It plays clip 1 at the speed (`0x435d70(speed, 1, −1, −1, −1)`), and its life is
   one pass of that clip.
4. **The catches** `0x46b7b0`. Her point is (x, y + 30, z). A good dream is caught when its marker is within 154
   (d² < 23716) of (x, y + 30, z − 50), a bad one within 110 (d² < 12100) of (x, y + 30, z). Each d² is ((dz dz +
   dy dy) + dx dx) in floats. A good catch counts one and makes a burst (`0x499ef0`), with sound 0x4f. A bad catch
   takes the penalty off (not under 0) and makes a burst (`0x49a1a0`), with sound 0x4e. Both sounds are 2D
   (`0x456200(id, 0)`). Then the dream goes back to its pool and the item is removed. The tank plays 1005 at 1.0,
   then 1000 with a blend of 0.3. She is held for one pass of 1005 (`0x454b30`). The tank's clip becomes 1, and the
   pulse 1.
5. The fade += dt, up to 1. Then the HUD (§6).
6. At the target: state 2 and fade 1. Each item left bursts from its marker (good or bad as it is) and is detached
   but stays counted. The tank plays 1006 at 1.0, and she is held for 1e9.

State 2: fade −= dt. At 0 or below, state 0 and the variable 1 (`0x4493e0`). Otherwise the HUD.

Last, while she is in the tank (`+0xd50` = 0), **the tank follows her** (`0x46bc50`). It goes to her `+0xc`, is
detached and attached again by the point 100 above. Unless she is held (her `+0x278` above 0), its clip follows the
keys (`0x4841d0`): right plays 1001 then 1002, left 1003 then 1004, neither 1000. Each is at 2.5 with the blend, and
only when the clip changes.

## 5. Her and the tank

While `+0xd50` is 0, her request and controller (`0x47c6c0`) do nothing, and `0x452ee0` gives the frame no body for
her: no clock and no draw. Her update `0x451e10` still runs and moves her by the keys. The tank is what is seen.

**Her outfit's tank** `0x46be10(+0xba4)`. Her update calls `0x451ce0` at its end each frame (`0x452e0e`, or
`0x451e79` on a ride). With `[0x5595e0]` set and a tank, `0x46be10` detaches the tank. It takes the first tank (her
own, `C_DreamTank`) for outfit −1, or `+0xce8`[outfit] for a friend's. The new tank gets the old one's `+0xc`, is
attached there (`0x413a50`), and when it is another one it plays 1000 at 2.5 (`0x435d70`). So the last tank of
message 386 (`A_DreamTank`) is replaced by hers in the frame after the messages. Her update comes before the type
120 tick in the walk, so in state 0 the tick detaches the tank again each frame.

## 6. The HUD

`0x46ba40(a)` draws in the frame's 2D:

- sprite 18 (image 36, its corner 0..127) at (512, 320), scale 0.9, colour (fistp(a × 254) << 24) + 0x808080, flag
  0x107 (`0x457b50`);
- the count left (target − count) in font 0x30000 (`0x446bb0`), size 50. While it pulses (pulse −= dt, above 0), the
  size is sin((1 − pulse) × 3.14) × 20 + 50 (fsin in the x87's precision) and the colour 0xff437532 (good) or
  0xff802d2d (bad); otherwise 0xfe80487a. The text is centred at X = 552 − (width × 0.5 − 1), Y = 384 − (size × 0.5 −
  1), with a shadow at + size × 0.05 whose alpha is + 0x330033.

## 7. The port

- `src/dreamtank.c`: `dtank_init` (the ctor and init), `dtank_msg` (the handler), `dtank_tick` (slot 6),
  `dtank_outfit` (`0x46be10`), `dtank_free` (`0x46be00`). The game reaches it through `TankHost`.
- `src/particle.c`: `part_tank_trail`, `part_tank_burst`, and the updates `tank_trail` and `tank_burst`
  (PARTICLE.md §34).
- `src/hud.c`: `hud_tank_layout` and `hud_tank_draw`, and sprite 18.
- `src/view.c`:
  - the `tk_*` host;
  - `dtank_frame` (the walk's tick, before the MG_02 block) and `dtank_her` (the end of her update);
  - message 1200 of type 120 makes the class, and messages 380..387 go to it;
  - with `!dtank_free`: her `player_update` cleared, her controller's tick skipped, her draw off;
  - `hud_tank_draw` in `draw_2d`.
- `--anim-log`:
  - `DT t in|out|msg seed=S c=<the fields as the original's words> it=[...] tk=<the tank> tank=x,y,z`;
  - `DTMSG`, `DTAP` (clips), `DTHB` (her hold), `DTSND`, `DTFL` (flashes), `DTHUD`, `DTSAY`.
- Test options:
  - `--tank-seeds FILE` reseeds rand() at each type-120 tick from the original's traced TK lines (see §8);
  - `--tank-target N` replaces 383's target.

## 8. Checks

`python out/b158/ttr.py LEVEL SECONDS DIR [--keys ...] [--target N] [--shot T]` traces the original raw:

- the init, the messages, the tick in and out (every field, the items, the tank's place and axes);
- the spawn, the catches, the follow, the flashes, the sounds, the clips, the holds, SetVar and the cameras;
- each trail and burst particle with its marker and the eye, and each update in and out (37 words);
- the HUD's sprite and text;
- the tank swap (`SW`), and the object table at message 386 (`OBJ`).

`out/b158/cmp.py ORIG VIEW` pairs the tick's out-words (with the tank's id) from the first tick of state 1.
`out/b158/cmp2.py` compares the side effects in order. `sh out/b158/run.sh TRACE` replays the particles through
`src/particle.c` (`out/b158/chk.c`; a reused slot keeps the grey and way its last particle left, which the replay
cannot know, so those are not compared).

The confirm page's frames are machine-timed, and its panel's sparkles (`0x44eba0`) draw rand() a run-dependent number
of times. So after the page neither run's stream can match the other's. The port's run therefore takes the
original's frames (`--vm-frames`) and seeds (`--tank-seeds`). The original's SPACE at T pairs with the port's enter
at T + 0.01. The port drains a tick's messages under that tick's label, and the original's VM time is already the
next tick then: the port's "DTMSG 390" is the original's "MSG 391".

- MG_04, SPACE at 3, 6 and 9 s, 45 s: 2,367 of 2,367 ticks equal.
- The same with LEFT and RIGHT held for 2, 3, 1.5, 1, 2 and 2.5 s from 12 s, target 4, 50 s:
  - 2,752 of 2,752 ticks equal;
  - the 4 sounds, 37 clips, 4 holds, 5,616 flashes and 2,752 HUDs equal in order;
  - the particles bit-exact: 4,230 emitter calls (1,750 trails), 4 bursts (80 particles), 42,626 trail and 2,411 burst updates.
- The same keys with target 1 (won at 17.87 s, the variable at 18.89 s, 387 [24, 1] at 19.90 s), 25 s:
  - 1,435 of 1,435 ticks equal, the tank object 59 in each;
  - 1 sound, 12 clips, 2 holds, 1,311 flashes and 947 HUDs equal in order;
  - the particles bit-exact: 1,323 emitter calls (435 trails), 4 bursts (80 particles), 13,224 and 1,424 updates.
- Idle (the page times out at 28.8 s), 40 s:
  - 757 of 757 ticks equal;
  - the particles bit-exact: 965 emitter calls (366 trails), 1 burst (20 particles), 9,363 and 360 updates.

Shots at 14 s (the port free-running) are alike: Strawberry in her tank, the dreams with their trails and flashes,
and the count at 20. Before the tank swap was ported, the port's tank was `A_DreamTank` (Angel Cake). The 60 s logs
of the other 14 levels are byte-equal to step 157's. MG_04's now runs the game from 28.8 s (the timed-out page),
where step 157 had her walk.
