# What the player picks up: the seeds and the energy pickups

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe lets the player take the seeds
(type 20), which the HUD counts, and the energy pickups (types 21 and 23), which fill her tools' gauge. It is ported in
`src/collect.c` and `src/view.c` (`--view`) and checked against the original on Level_07 (§5). Written for ROADMAP
Phase 5 (2026-12-05).

## 1. The classes

All three types derive from the class `0x4bd9f8` (ctor `0x465160`), itself one of the sphere classes of
[FORMAT_INS.md](FORMAT_INS.md) §9 (base ctor `0x466260`, vtable `0x4bdbdc`):

| type | instances | ctor | vtable | slot 2 (reset) | slot 6 (tick) | slot 34 (take) |
|---|---|---|---|---|---|---|
| 20, the seed | 4,689 | `0x465240` | `0x4bda90` | `0x465350` | `0x465400` | `0x465470` |
| 21 | 307 | `0x465ee0(0)` | `0x4bdb40` | `0x465f40` | `0x465f60` | `0x466070` |
| 23 | 97 | `0x465ee0(1)` | `0x4bdb40` | `0x465f40` | `0x465f60` | `0x466070` |

Their message handler (slot 15, `0x465210`) ignores message 4, calls slot 34 for message **300**, and passes the
rest to the base handler `0x456a40`. Their volume test (slot 20, `0x464f40`) is the base test of FORMAT_INS.md §10,
with a lighter refresh of the pose.

The sphere tick `0x466390` (from slot 6) runs the fade (`0x456920`, [FADE.md](FADE.md)) and sets `+0x174` when the
camera (`[0x4efea8]+0x38`) is within `sqrt(+0x16c)` of the object and its sphere (radius `+0x170`, 40) is in the
view (`0x423610`); `+0x175` keeps the last frame's value. The base ctor sets `+0x16c` from 5000 (`0x466330`): 5000²,
or (5000 × 5)² when the level index (`App+0x3f0`, VM.md §9.1) is 1, 5, 10 or 12, that is MG_01, MG_03, MG_05 and
MG_06.

**Not drawn.** The pickup classes' slot 3 is the stub `0x402ff0` (types 20, 21 and 23..26). The render loop's
call (4) makes no blocks, so their model is never drawn. On Level_01 it is one model for all 709 (model 46, the seed's
material 97). Only their quads are drawn (§3, §4: pictures 47, 48 or 55 and their glow). Until step 136 the port drew
the model too, so every pickup showed a seed over its own picture.

## 2. Who takes them

The scripts. Each pickup has a volume, and its object's code sends **300 [obj]** when she is in it:

```
VOL_FLAG4    26        ; the player entered volume 26
JF           end
PUSH         300
PUSH         0x10001f7 ; this object
SEND         2
```

The 16 scripts hold 5,247 such SENDs. The player's volumes are tested once a frame (FORMAT_INS.md §10), so a pickup
is taken in the frame after she enters it.

## 3. The seed (type 20)

**The ctor** `0x465240` counts one more seed made (`[0x5593dc]`, the debug line "NbBonus Seed : %d/%d"), and resets
the count `[0x5593e0]` = 0, the sound step `[0x5593c8]` = 0 and the pickup time `[0x5593c4]` = −10. It sets the flag
`[0x5593e4]` when the level index is 1, 5, 10 or 12 (the mini-games). Its init (slot 1, `0x4653d0`) keeps the start
position `+0xc` in `+0x198..+0x1a0`.

**The take**, slot 34 `0x465470`, runs when the retake delay `+0x18c` is at most 4.5 (`0x4bd3c4`). The delay is 0
except for a seed she has just dropped (§3.1), which starts at 5. Then:

1. The seed is appended to the list `0x558744` (room for 800) and the count `[0x5593e0]` goes up by one: the HUD's
   "x N" (HUD.md §4).
2. The sound step `[0x5593c8]` goes up, back to 0 at 7, and sound `0x20` + step plays (`0x456200`): each seed in a row
   sounds a step higher. `[0x5593c4]` = the clock (`[0x50d174]+0x20`).
3. `0x456790` puts the seed on the reset list ("Liste des instances de jeu a reseter trop petite").
4. Slot 33 (`0x466410`) clears `+0x174` and detaches it (`0x413b10`).
5. Unless `+0x17c` is set (the throw `0x465630` clears it; nothing seen sets it), the burst `0x4954f0(pos, 0x1000b)` plays and, when it
   has a volume, she leaves its first one at once (`0x44cab0(0)` is the player; `0x449b30`): the detached seed is no
   longer tested, so the leave would not come otherwise. The original's trace shows `pvolleave` right after the 300.

**The reset**, slot 2 `0x465350`: the base reset, `+0x178` = `+0x18c` = `+0x190` = 0, back at its start position and
re-celled (`0x413ab0`), and taken off the list (the count goes down by one). The reset list is walked by her start
again after a loss ([PLAYER_MOVE.md](PLAYER_MOVE.md) §14); SaveAuto (message 1030) empties it.

**The tick**, slot 6 `0x465400`: the sphere tick; while `+0x174` is set, the sparkle `0x495090(pos, 1 − +0x78)`, and
`0x495270(pos, this)` on the frame it became set. While `+0x178` is set the seed is flying (§3.1): `0x465830`, or
`0x465dd0` on the mini-games (`[0x5593e4]`).

### 3.1 The seeds she drops

Two callers take the last n seeds off the list (n no more than the count) and throw them out again:

- `0x454cc0(n, dy)` (from the player's `0x451e10` and `0x453c70`) → `0x465540(n, her feet + (0, slot 40 × 0.5 +
  dy, 0))`, that is 85 + dy above her feet.
- `0x47e2f0` (`0x47ef44`), the mini-games' crash → `0x465b70(difficulty × 3 + 5, her feet, her axes)` → `0x465bd0`
  per seed; its flight is `0x465dd0` (§3.2).

**The drop** `0x465540(n, pos)`. n is cut to the count. The Way query `0x46ec10(pos, dir, 1, point, 0)`
([PLAYER_MOVE.md](PLAYER_MOVE.md) §2) gives the Way's point nearest pos and its direction there (forward, flat,
normalized); the return is not tested, so with no Way the start and the direction are what the stack held (the port:
pos and no direction). The start is that point at pos's height; the floor query `0x4169e0` there gives the floor's
height. Then seed i (0..n−1) = list[count − 1 − i], the last taken first: `0x465630(start, dir, floor)` and `+0x190`
= i **% 5** (the `idiv`'s remainder). The count drops by n.

**The throw** `0x465630(at, dir, floor)`: `+0xc` = at and re-celled (`0x413ab0(0)`), `+0x17c` = 0, `+0x18c` = 5;
the speed `+0x180` = dir, turned back when `0x41ffc0(2)` > 0, with y = `0x41fff0` × 4 (rand() / 32767 × 4),
normalized (`0x40e8a0`'s code inline) and × 380 (`0x4bdb2c`): forward or back along the Way, up at 0..76°. The
bounce `+0x194`: from y + v t − 450 t² = floor (disc = vy² + 1800 (y − floor), `0x4bdb28`), t = (vy − √disc) / 900,
or (vy + √disc) / 900 when that is below 0, and `+0x194` = 900 t − vy, the speed it reaches the floor with, upward;
left as it was when disc < 0. Then `+8` |= 0x20 (the dynamic list), `+0xac` = −1, `+0x178` = 1, slot 29 (0, 1)
(`0x4568c0`: `+0x158` = `+0x78` = 0, shown at once) and the sparkle `0x495270(pos, this)` (3 particles, `rand() %
0x200` each).

**The flight** `0x465830`, from the tick while `+0x178` is set (`0x465dd0` instead when `[0x5593e4]`):

1. `+0x18c` −= dt. Passing below 1: slot 28 (1) (`0x4065d0`: the fade's rate `+0x15c`) and slot 29 (1, 0): it fades
   out in 1 s. At 0 or below: slot 33 (`0x466410`: `+0x174` = 0, detached) and `+0x178` = 0; the rest still runs.
2. vy −= 900 dt (`0x4bd7c0`); b = pos + v dt; the ray `0x416410(pos, b, −1)` ([RAY.md](RAY.md)). On a hit (type 2 or
   3) the seed stays at pos and v = (w · v) w − (0, vy, 0) with w = (−vx, 0, −vz) normalized: its xz kept, its y
   turned over. Then a wall (|plane y| `0x4ec1e4` < 0.3) turns it back in xz; a floor sets vy = `+0x194`, so it
   bounces as high as it was thrown from, every time. `+0xc` = b (not re-celled).
3. `+0x190` −= 1; at 0 it is back to 5 and the Way query at the new position gives a point and a direction (again
   not tested): the direction, turned to the side v goes (d · v < 0), times v's length in xz is the new vx, vz, and the
   seed's x and z are the point's. So every fifth frame it is put back on the Way and runs along it.

The take (slot 34) needs `+0x18c` ≤ 4.5, so a dropped seed can be taken again from 0.5 s, and is gone after 5 s.
Ported in `src/collect.c` (`seed_throw`, `seed_fly`, with the ray and the Way as the caller's queries) and
`src/view.c` (`seeds_drop`, `seed_tick`): the hurt's drop and a long fall's, 50 higher ([TOOLS.md](TOOLS.md) §6.2);
checked in §5.

### 3.2 The seeds she drops in a mini-game crash

**The drop** `0x465b70(n, feet, axes)`, from the ride's crash (MINIGAME.md §1.2, step 8) with n = difficulty × 3 + 5,
her feet `+0x240` and her axes `+0x34`: n is cut to the count, and seed i (0..n−1) = list[count − 1 − i] is thrown by
`0x465bd0(feet, axes)`. The count drops by n (the caller keeps it at least 0). Her axes are those of this frame
(`0x453670` runs before the wall test): `+0x34` = (fz, 0, −fx), `+0x40` = −f.

**The throw** `0x465bd0(feet, axes)`, with r = `0x41fff0` (rand() / 32767), four of them in this order:

1. k = r × 100 + 500 (`0x4bb258`, `0x4bd4f4`), doubled on MG_05 (level 10).
2. a = r − 0.5 (`0x4bbd50`).
3. b = −0.1 − r × 0.4 (`0x4bc4e8`, `0x4bdb30`), forward along her `+0x40` axis; on MG_05 b = 0.8 + r × 0.2
   (`0x4bd29c`, `0x4bdb34`), backward.
4. v = a × `+0x34` + b × `+0x40`, then vy = r + 1, normalized (when longer than 0) and × k: `+0x180`.

Its position `+0xc` is not set. It is re-celled where it is, which is where she took it (`0x413ab0(0)`). Then
`+0x18c` = 5, `+0xac` = −1, `+0x178` = 1, `+8` |= 0x20, slot 29 (0, 1) (shown at once), and the sparkle
`0x495270(feet, this)` (3 rand()).

**The flight** `0x465dd0`, from the tick while `+0x178` is set and `[0x5593e4]`: A = the `+0xc` of `[0x50d110]`,
the object the base tick `0x434950` (slot 3) last ran on. The trace shows that this is always her (slot 1) when the
seeds tick. Then:

1. `+0x18c` −= dt: passing below 1, slot 28 (1) and slot 29 (1, 0) (it fades out in 1 s); at 0 or below, slot 33
   (detached) and `+0x178` = 0. The rest still runs.
2. vy −= dt × 1000 (`0x4bbe20`).
3. `+0xc` = A + v × (1 − `+0x18c` × 0.2) × 5 (`0x4bdb38`, `0x4bbdd4`).

So the seeds start at her and spread out from her as she rides. No ray, no Way, no bounce: they rise and then fall
far below the track (y about −22,000 after 5 s). The flight is a closed form of the clock and the speed it was
thrown with. A volume of a re-celled seed holds her at once: the script sends 300, which the take refuses (`+0x18c`
> 4.5), and she leaves it about 0.56 s later. So in practice the seeds are lost.

Ported in `src/collect.c` (`seed_mg_throw`, `seed_mg_fly`) and `src/view.c` (`seeds_drop_mg` from the ride host's
crash, `seed_mg_tick` in the class tick, anchored at her feet), checked in §5.

## 4. The energy pickups (types 21 and 23)

The ctor `0x465ee0` takes an argument (0 for type 21, 1 for type 23) that it does not read, and sets `+0x178` = 1
for both.

**The take**, slot 34 `0x466070`, runs when the respawn clock `+0x17c` is not above 0:

1. The burst `0x495cd0(pos)` and sound 5 (`0x456200`).
2. Her gauge `+0xbac` (HUD.md §6) goes up by 1 when `+0x178` is set, else 0.25 (`0x4660ac`; never used, as both
   types set it), at most 1.
3. `+0x17c` = 4 s, `+0x78` = 1 (fully faded: drawn with alpha 0), `+0x174` = 0. It stays attached.

**The tick**, slot 6 `0x465f60`. While `+0x17c` > 0 it goes down by the frame's dt (`[0x55a110]`), and the sphere
tick (with the fade) is skipped. When it reaches 0 or below: if she is within 130 of the pickup (her `+0xc` plus 70
up, against 16,900 = 130², `0x4bdbd4`), `+0x17c` = dt and it waits; otherwise it comes back (slot 2, `0x465f40`: the
base reset `0x456840`, `+0x78` = 0, and `+0x17c` = 0). Otherwise the sphere tick, then while `+0x174` is set
`0x495860(pos, 1 − +0x78, +0x178)` and `0x495bf0` on the frame it became set.

## 5. The port and its checks

`src/collect.c` keeps type 20's globals (`Collect`: the list, the count, the made count, the sound step and the
time) and the energy pickups' clock. `src/view.c` routes message 300 to them (`pickup`): a seed taken is detached and
her leave of its first volume is sent; an energy pickup taken is faded to 1 and its clock started, and the class
tick (`class_tick`) runs the clock and brings it back. The HUD's count is the seeds taken (Garden keeps the save's,
0). `--anim-log` writes `TAKE time slot type count gauge` and `BACK time slot`.

Checked (2026-12-05, ENG, difficulty 0):

- **Level_07**: in the original's trace (`out/trace/live_Level_07.txt`) her run takes seeds 1003 and 1004 (SEND 300
  at 0.88 s and 1.22 s, each followed by her leave of its volume). The viewer takes the same two at 0.79 s and 1.13 s,
  0.09 s ahead, the viewer's usual lead on that level (VOICE.md, NPC.md). `tools/textcmp.py --level Level_07 --wait
  12`: 21 / 21 HUD quads equal to the original's, the count's "x 2" included (HUD.md §10). `movecmp`, `animcmp`,
  `voicecmp`, `npccmp` and `toolcmp` on Level_07 are unchanged.
- **The mini-games**: the original's traces take 91 seeds on MG_01, 90 on MG_03, 125 on MG_05 and 39 on MG_06, all
  type 20. The viewer's player does not move on them (the mini-games' controls are Phase 7), so it takes none.
- **Types 21 and 23**: none is taken in the references. With her feet moved next to energy pickup 1385 on Level_02
  (`tools/pickfxcmp.py`, PARTICLE.md §13.5, 2026-12-09) both take it at 9.23 / 9.24 s and bring it back at 13.23 /
  13.24 s.

The sounds play since 2026-12-06 ([SOUND.md](SOUND.md) §3), the sparkles, glows and the take's burst since
2026-12-09 ([PARTICLE.md](PARTICLE.md) §13). The reset list: PLAYER_MOVE.md §14 (step 120).

**The seeds she drops** (2026-12-07): `tools/seedcmp.py [LEVEL] --set-pos T:X,Y,Z --seeds N` gives both the same N
seeds at T (the viewer's `--give-seeds N`: the first N attached type-20 slots; the original gets those objects
written into the list and the count) and lets the swarm hurt her; it logs `SEEDSDROP time n count`, `SEED time slot
x y z vx vy vz bounce` (at `0x465816`) and `SEEDFLY time slot x y z left` (each frame, at `0x452110`). The viewer runs
once on its own and once with `--seed-replay` (the original's speeds and bounces: their sign and height follow the
CRT rand, which the viewer does not draw in step with the original there). Level_02, her feet in volume 484 at 5 s,
5 seeds (734..738):

- the drop at 8.33 / 8.35 (the hurt's tick); each start within 0.008 of the original's, |v| = 380 and its xz on the
  same line (|cos| 0.9998); the original's bounces equal the formula above for its own speeds;
- with the original's speeds: the tracks within a median of 2.7–4.4 and at most 20 (the original's frame dt; the
  steer every fifth frame), the same distance travelled (1025.9 / 1022.6, 704.5 / 701.8, 486.5 / 487.1, 525.4 /
  525.9), the bounces' heights within 5, the fade from 4.02 / 4.01 s and the end at 5.00 s in both;
- seed 738, thrown low, comes back past her: taken again and dropped by the next hurts at 10.34 / 10.35 and 12.33 /
  12.35 in both.

Both also drop 0 seeds at 8.91 / 8.92: object 1393's contact hurt ([TOOLS.md](TOOLS.md) §6.2), ported since.

**The mini-games' crash** (2026-12-08): `tools/mgseedcmp.py LEVEL [--seconds N]` breaks in the original on
`0x465b70` (`MGDROP t n count feet axes`), on `0x465d93` (`MGSEED t slot x y z vx vy vz`) and at the end of
`0x465dd0` (`MGFLY t slot x y z left anchor ax ay az`, the anchor being `[0x50d110]`'s slot and `+0xc`). The viewer
logs the same lines. It runs once on its own and once with `--seed-replay` (the original's speeds, from its MGSEED
lines).

- MG_06, 25 s: the crash drops 5 of 5 at 18.87 / 18.86 s, the same seeds (591, 590, 589, 578, 510, the last taken
  first), her feet within 0.34 and her axes within 0.0001, |v| 545..600 in both. The directions differ because the
  CRT rand is not in step there. The wake and type 8's motes are ported now, but they spawn by the original's frame
  rate ([PARTICLE.md](PARTICLE.md) §11.4). The anchor is slot 1 (her) on every frame.
  With the original's speeds, both tracks follow the closed form above (the original within 0.28, the viewer within
  0.05: the float rounding of vy over the frames). The gap between them is the frame clock and her own position, a
  median of 22. The end is at 23.87 / 23.85 s, after 5 s in both. Both enter the five seeds' volumes on the crash's
  frame, send them 300 (refused) and leave them at 19.43..19.48 / 19.35..19.47 s.
- MG_05, 30 s: the throws go backward (her `+0x40` axis, z > 0) at 1007..1188 / 1100..1175. The drops differ: the
  viewer's ride crashes at 23.88 s where the original's crash comes at 22.88 s with no seeds, and the counts follow
  from that (MINIGAME.md §7).
- The viewer's logs are byte-equal to the last build's on Level_01–08, MG_02 and Garden (60 s). MG_01, 03, 05 and
  06 change from their first crash: the seeds, their volumes and the rand() drawn after them.

## 6. The bonus collectors (type 22)

Type 22 (73 instances: 30 on Level_01, 8 on Level_03, 5 on Level_05, 10 on Level_06, 6 on Level_07, 14 on Level_08; ctor in the factory at `0x40525d`, 0x194 bytes, vtable
`0x4bbc9c`) is the "Collector bonus": the key that the KeyFinder points at (HUD.md §7) and that fills a lock (type
310). It derives from the class of §1 (`0x465160`): a sphere of radius 40, its message handler `0x464e80`.

- **Init** (slot 1, `0x464cb0`): `[0x5586e4]`++, the class word `+0x164` = (`& 0xfffff844`) | `0x44`, and its FX at
  `+0x17c` (`0x494b90`: the clock +0, the object +4, the turn +8 and +0xc cleared).
- **Reset** (slot 2, `0x464cf0`): the base reset `0x456840`, `+0x178` = 0, the fade snapped to 0 (slot 29 (0, 1)) at
  rate 2 (slot 28).
- **Messages** (`0x464e80`): **480 [obj]** appends obj to the current list `0x5586e8` (count `0x55873c`, at most 20:
  "Too many Collector bonus in current list"); **481 [obj]** empties the list and the collected count `0x558738`;
  **482 [obj, varN, varAll]** (a SENDNOW) answers varN = the collected count, varAll = 1 when it equals the list's
  count and that is not 0 (VM.md §6). The rest go to `0x465210` (300 to slot 34).
- **Take** (slot 34, `0x464d20`, from message 300): unless the object is on the current list ("Bonus collector got
  but not in current list!!!"), nothing. With `+0x178` ≤ 0: 2D sound 4, `+0x178` = 0.75, and the object goes on the
  reset list (`0x456790`).
- **Tick** (slot 6, `0x464d90`, the frame's listed objects): the sphere tick `0x466390` (the fade, `+0x174`). With
  `+0x178` > 0 it goes down by the App's dt (`[0x50d174]+0x28`); crossing 0.5625 (`0x4bd9f0`) the take's FX
  `0x494e70` and the object gone at once (slot 29 (1, 1), slot 28 (2)). At 0 or below, unless her `+0x25c` is 2 (her
  slot 46 `0x453ba0`: the loss), slot 33 `0x466410` (`+0x175` = `+0x174`, `+0x174` = 0, detached), off the reset list
  (`0x4567c0`), the locks' fill `0x467100(self)` (HUD.md §7) and `0x558738`++. Not taken and in view (`+0x174`): its
  sparkles `0x494bb0` (PARTICLE.md §16).

A loss during the 0.75 s brings it back through the reset list (PLAYER_MOVE.md §14): the take starts again on the
next 300.

**The port** (step 124, 2026-12-12): the list and the counts in `World` (`key`, `nkey`, `key_got`), 480 and 481 in
the message switch, 482 in `script_now`, the take in `pickup`, the tick in `key_tick` (from `pick_fx_tick`'s walk
over the frame's list), the reset in `obj_reset`. `--anim-log`: `KEYLIST t slot msg count collected pos`, `KEY t
slot clock collected gone|got`. Checked with `out/b124/ktr.py` (the original's take, its crossing, the fill, the
lock's states, the FX's inputs and sparkles): on Level_03 with her feet set on collector 164 at 17 s, the take at
17.17 / 17.09 s (her fall from the set point differs), the crossing (clock 0.5524 / 0.5600) and the fill 0.74 /
0.75 s after the take; the sparkles bit-exact (PARTICLE.md §16).
