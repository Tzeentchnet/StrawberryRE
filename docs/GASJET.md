# Type 280: the gas jets

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers type 280: what it is in Strawberry.exe,
how its puffs move and are drawn, and how it hurts the player. The class's own string calls it a "Jet de gaz".
It is ported in `src/gasjet.c`, with the hooks in `src/view.c` and `src/particle.c`. Written for ROADMAP Phase 5
(step 123, 2026-12-12). A playtester reported that damaging terrain did not hurt her: before this step the port
ran none of the class.

## 1. The class

Type 280 is SetTypeInstance's case `0x405be5`: 0x228 bytes, the base ctor `0x4345b0`, vtable `0x4bb67c` (34 slots;
the rest are the instance's). The scripts make 89 of them: Level_01 2, Level_02 9, Level_04 17, Level_05 26,
Level_06 24, Level_08 2, MG_05 9. Each is a model with a marker node, and the jet blows along that marker. Its own
slots:

| slot | function | what |
|---|---|---|
| 1 | `0x4608f0` | the init (§2) |
| 6 | `0x460b10` | the tick (§4) |
| 15 | `0x460d70` | the handler: message 470 (§3), the rest to `0x456a40` |
| 17, 18 | `0x460ee0`, `0x460ef0` | `+0x1bc` = 0 / 1: the puffs stand still (§5) |

The init appends the jet to a list: `[0x5586dc]` is the head, and `+0x17c` links to the next one. `0x4608e0` empties
the list. The pool's frame walks it (§6).

## 2. The init `0x4608f0`

The init first runs the base init `0x456800`, then sets these defaults:

| field | value | what |
|---|---|---|
| `+0x16c` | itself | the object the marker is read from |
| `+0x170` | 0.05 | the period: one puff every 0.05 s |
| `+0x174` | 200 | the puffs' speed at the start |
| `+0x178` | 30 | the puffs' side at the start; also the cone's radius at the source |
| `+0x180` | 0 | the clock until the next puff |
| `+0x19c` | `[0x50ba1c]` + 0x1110 | the texture: record 14 of the common bank |
| `+0x1a4` | 1 | the cone hurts |
| `+0x1a6`, `+0x1a7` | 0 | the cone's length and radii are not given |
| `+0x1b8` | 0 | the live puffs |
| `+0x1c0`, `+0x1c4` | 50, 70 | each second the side grows by 50, and the speed across y drops by 70 |
| `+0x1c8`, `+0x1cc` | 100, 150 | the lift (§5) |
| `+0x1d0` | 0 | the turn each second |
| `+0x1dc`, `+0x1e0` | 250, 150 | the fade's end and start, as sides |
| `+0x1e4..+0x1e7` | `5a 5a 5a 80` | the colour |
| `+0x1e8` | 4 | the renderer's list (blended) |

It then attaches the object (`0x413a50(0)`) and reads the first marker with bit 1 (`0x4372c0(1, out, 0)`). The
marker's two points p0 and p1 give the source `+0x184` = p0 and the way `+0x190` = (p1 − p0) normalized. Here the
sum of squares is taken as (dz² + dy²) + dx² in floats, and the way is scaled by 1/n only when n > 0. Without the
marker the init logs "pas de vecteur dans la source du Jet de gaz".

## 3. Message 470 `[obj, sub, a, b, c, d, e]`

| sub | what | in the scripts |
|---|---|---|
| 0 | period = 1 / a (`fild`, `fdivr`), `+0x178` = b, `+0x174` = c | everywhere; a = 0 (Level_05) makes the period infinite, so the jet never throws again |
| 1 | `+0x1c0` = a, `+0x1c4` = b, `+0x1c8` = c, `+0x1cc` = d, `+0x1d0` = e | Level_06, one jet: 50, 70, 200, 250, 0 |
| 2 | `+0x19c` = `0x4282c0(a)`, a texture | every jet: `0x01010026`, image 38 of the level's bank |
| 3 | the colour bytes a, b, c, d | 255 255 255 60 (Level_02: alpha 255; some 128 grey) |
| 4 | `+0x1e0` = a, `+0x1dc` = b | 150, 200 or 150, 210 |
| 5 | `+0x1e8` = a ? 5 : 4 | none |
| 6 | `+0x1a4` = a ≠ 0, the hurt | the scripts switch it on and off: on Level_02 the strong jets alternate 50 puffs/s at 1000 with the hurt on and 10/s at 200 with it off |
| 7 | `+0x1a6` = 1, `+0x1a8` = a, the cone's length | Level_02: 800, 1000, 1500 |
| 8 | `+0x1a7` = 1, `+0x1ac` = a, `+0x1b0` = b, the cone's radii | Level_02: 50 / 100, 150 / 300 |

## 4. The tick `0x460b10`

The tick is slot 6, so it runs for the objects of the frame's list (`0x402990`). With dt the clock's own
(`[0x50d174]+0x28`, not the game's `[0x55a110]`):

1. `+0x1b4` is never set, so `+0x1a5` = 1. `+0x1d8` = 0.
2. clock −= dt. While clock ≤ 0:
   - the marker again (none: the log line, and the tick ends here, without the test or step 4);
   - v = p1 − p0, normalized by `0x40e8a0` ((x² + y²) + z²);
   - a puff from list T (`0x48dd80`). If the list is full, nothing happens. Otherwise:
     - `+0xc` = p0 and the velocity `+0x1c` = v;
     - five `rand()` (`0x41fff0`, r / 32767): vx = (0.6 r + vx) − 0.3, vy = (0.3 r + vy) − 0.1,
       vz = (0.6 r + vz) − 0.3;
     - the velocity is normalized as (vz² + vy²) + vx² and then scaled by (0.4 r + 0.8) × speed;
     - the side `+0x28` = `+0x178`, the turn `+0x2c` = 6.28 r;
     - the life `+0` = 999999 (`0x497423f0`), the age `+4` = 0, the update `+0x4c` = `0x460f00`, the jet `+0x30`,
       `+0x34` = 0;
     - `+0x1d4` = −clock (the time since its birth), its update (§5) runs once, and `+0x1b8` + 1;
   - clock = period + clock.
3. The cone's test `0x461450` (§7).
4. `+0x1d4` = dt.

It does not test `[0x545160]`, so under page 0x20 the jets tick in the load's frame (dt 0.1) and in each of the
page's frames, whose clock dt is the machine's (out/b188/py/ftr8.py on Level_08: 1914 and 1915 puff at 0, then every
0.2 s of the page), and in the frame that closes it. The pool's walk in those frames (`0x487a70(1)`, the game's dt
0) still moves each puff by its jet's `+0x1d4` (§5). The port runs them since step 188 (`page_frames`, VM.md §5):
tick 1 is the load's frame, and with `--vm-frames` the file's P lines give the page's frames.

## 5. A puff's update `0x460f00`

The pool's walk calls this for each puff (`0x48d700`), and so does the tick for a new one. When the jet's `+0x1bc`
is set, the update does nothing. Otherwise, with e = the jet's `+0x1d4`, all in floats:

- h = √(vx² + vz²). If e × `+0x1c4` < h, (vx, vz) are first scaled by 1/h (if h > 0) and then by h − e ×
  `+0x1c4`. Otherwise both are 0;
- if h < `+0x1c8`: vy += (1 − h / `+0x1c8`) × `+0x1cc` × e;
- pos += e × v; side += e × `+0x1c0`; turn += e × `+0x1d0`.

It then builds the quad (`0x42e000`). For list 4, a is the colour's alpha byte:

- while the age is below 0.2, a = `fistp`(a × age × 5);
- past `+0x1e0`, a = `fistp`((1 − (side − `+0x1e0`) / (`+0x1dc` − `+0x1e0`)) × a);
- past `+0x1dc`, the puff ends: `+0x1b8` − 1, a = 0, life 0. The walk takes it out next time.

The quad uses the colour's RGB and a, the angle `fistp`(turn × 81.5286) (512 / 6.28), uv set 0, and the side. It is
written by `0x4875e0`, which is `0x486c40`'s camera-facing quad (camera 0's 0x55a0dc axes, the same sums), into the
jet's batch for each camera that has one (`+0x1ec..`, the write pointers `+0x1f8..`). A new puff's update has no
batch, because `0x461a50` cleared it after the last walk.

List 5 (`+0x1e8` = 5; no script asks for it) takes another path. Past 0.65 × `+0x1e0` the puff throws a second
puff once (`0x461ab0`, the batch `+0x208`, the debug value "color factor"). That path is not ported.

## 6. The batch `0x461740`

The pool's frame (`0x487a70`) runs this before its walk, for each jet of the list. A jet that is not paused and has
puffs gets a batch in the renderer's list `+0x1e8` (`[0x4efea8]+0x450`): the texture `+0x19c`, 6 × `+0x1b8`
vertices of 0x18 bytes, sorted by the source `+0x184`. The batch is only made when the jet's `+0x24` bit 1 is set
or camera 0 sees its `+0xc` within 2000 (`0x423610`); otherwise `+0x1ec` = 0. After the walk, `0x461a50` clears
every jet's batches.

## 7. The cone's test `0x461450`

The test runs only while `+0x1a4` (the hurt) is on. It uses these values:

- the length L = `+0x1a8` if given, else speed² / (`+0x1c4` + `+0x1c4`) + 125 (`0x4bd7d4`). That is how far a puff
  travels before it stops, plus 125;
- the radii ra, rb = `+0x1ac`, `+0x1b0` if given, else `+0x178` and 250.

For each player (`[0x5349b4]+4`, `0x44cab0`), in floats:

1. h = her `+0xc` with y + slot 40 × 0.5 (her middle; 85).
2. d = h − source, n = |d| ((dz² + dy²) + dx²), and d is scaled by 1/n if n > 0.
3. dot = (dz·wz + dy·wy) + dx·wx with the way w. If dot < 0, she is behind the source.
4. q = (dot × n) w + source: her point projected onto the axis. t = |q − source| (squared, then checked against L²).
   If t² > L², she is past the end.
5. e² = |q − h|² − 50 (`0x4bbdac`), r = (rb − ra) t / L + ra. If e² < r², she is inside: her slot 36, the hurt, with
   hit {0, 0, (0, 0, 0), the jet's `+0xc`, 0, kind 0, −1} (TOOLS.md §6.2). Kind 0 pushes her back from her facing,
   and the hit's point is not read.

The hurt refuses while its push or lock runs (0.4667 s, 0.5667 s). A jet that stays on her keeps calling it every
frame, so after each lock she is hurt again.

## 8. The port

- `src/gasjet.c`: `gasjet_init`, `gasjet_msg`, `gasjet_tick` (emission and test), `gasjet_puff` (the update),
  `gasjet_in_cone`, `gasjet_batch`. Every operation is a float operation in the original's order (the x87 at 24
  bits).
- `src/particle.c`: list T's `PART_T_JET` entries call `gasjet_puff` through the host's `jet`. `PartTimer.jet`
  holds the velocity, side, turn and the quad's colour.
- `src/view.c`: `World.jet` (the list, in init order); `jet_make` at message 1200 (the marker with bit 1,
  `obj_marker1_pts`); message 470 (sub 2's texture: bank 0 type 1 → common image n, bank 1 → the level's);
  `jet_tick` for the frame's listed jets; `jets_batch` before the pool's walk; `draw_particles` draws each drawn
  jet's puffs in the list's order, sorted by the source.
  - The jets are not ticked before the port's first frame list (stamp 0: under `--time` the game camera is not live
    before the tick at 10).
  - The jets are not ticked in the first frame under page 0x20, whose list in the original is the "confirm"
    screen's last (NPC.md §5, type 200 in `class_tick`).
- `--anim-log` writes:
  - `JETINIT t slot have src dir`;
  - `JETMSG t slot sub a`;
  - `JETIMG t slot ref img`;
  - `JETHIT t slot feet` (each test that finds her inside, refused hurts included);
  - the `HURT` line of the hurt itself.
  The puffs are left out of the `PARTT` lines.

## 9. Checks (2026-12-12)

- **Bit for bit.** `out/b123/jttr.py LEVEL S DIR T X,Y,Z` traces the original. It records the cone's inputs, her
  raised point and the hits; each emission (marker, the five `rand()` values, the new puff); and each puff update
  (before and after). `out/b123/mk.py` turns the trace into input for `out/b123/chk.c`, which `#include`s
  `src/gasjet.c` with `rand()` fed from the trace. On Level_02, with her feet set at (132656, 1400, 62097) at 4 s
  (in front of jet 756) and 7.5 s in all:
  - 50 of 50 cone tests equal (3 hits);
  - 514 of 514 emissions equal;
  - 7,591 of 7,591 puff updates equal (261 ends, the fade-in included).

  A 4.6 s run gives 45, 170 and 910, all equal.
- **The hurt in play.** `tools/wadecmp.py Level_02 --set-pos 4:132656,1400,62097`: the hurt (kind 0, no object) at
  4.00 s in both. The original's later calls fall on its own traced frames (4.07..4.17), the port's on every tick
  until 4.20. With the feet set there at 5.00 the original hurts her at 5.00 and the port does not: the script
  switches 756's hurt off in the tick at 5.00 (470 [6, 0]), and the tracer's frame was probably labelled 5.00 before
  that tick had run.
- **The rand() stream.** `tools/randcount.py`, the original's draws from the tick:
  - Level_05 in 20 s: 400 puffs, the same as the port;
  - Level_08: 202 against the port's 200;
  - Level_04 in 10 s: none. The port drew one per jet at tick 10 before the stamp condition, since it had no list
    yet.
- **The 60 s logs.**
  - Garden, Level_03, Level_07 and the mini-games but MG_05: byte-equal to step 122's.
  - Level_01, 02, 04, 06: only the new JET lines differ.
  - Level_05, 08 (from tick 28) and MG_05 (from 39.6 s): the rand() stream moves with the puffs, as in the
    original.
- **The picture.** A window shot of Level_05 at 4 s shows the steam rising from the machine.

## 10. Not ported

- List 5's second puffs (`0x461ab0`, `+0x204`, `+0x208`): no script sets sub 5.
- The jet's `+0x24` bit 1 in the batch's test (the port asks the camera only).
- The other callers of her slot 36:
  - `0x45ad70` → `0x45b2c0`, from Game::Frame `0x403000` → `0x45a010`: a pool of 200 projectiles (`0x5451b8`, 0x184
    bytes each) that only type 10 fills (vtable `0x4bea3c`, ctor `0x470970`, `0x47106c`). No script makes a type 10,
    so this code never runs;
  - ~~type 102's slot 62 (`0x463310`)~~: ported in step 159 ([WHIRLWIND.md](WHIRLWIND.md) §4);
  - ~~the NPCs' handler `0x4626e0` → `0x463ef0` (a message)~~: not a caller of hers (step 160). `0x463ef0` is the
    handler of the NPCs' base class (vtable `0x4bd8e0`, slot 15). Its 302 sub-id 25 builds a hurt record
    (`0x479a80`) and calls slot 36 of the NPC itself (`[esi]+0x90`), which is `0x406610` (`xor eax, eax; ret 4`) in
    every NPC vtable. It never runs either: types 100 and 101 (`0x4626e0`) and 102 (`0x463600`) hand it every
    message but 30 and 302, and take 302's sub-ids outside 40..50 to `0x462900`, which returns. Its other 302
    sub-ids (4..30: `+0x2dc`..`+0x2e1`, `+0x21c`..`+0x268`) are dead too, and no script sends them (all 1,456 sends
    of 302 in the 16 levels' code use 40..50 or 100);
  - type 70's slot 33 (`0x46c210`, MG_02's 91 objects): ported in step 125 ([TOWN.md](TOWN.md) §2).
