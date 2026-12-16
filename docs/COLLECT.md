# What the player picks up: the seeds and the energy pickups

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe lets the player take the seeds
(type 20), which the HUD counts, and the energy pickups (types 21 and 23), which fill her tools' gauge; also the
bonus collectors (type 22, §6), the gift boxes with their butterfly (types 27 and 111, §7), the power-ups (types
24..26, §8) and the Garden's gift stands, where the seeds buy the bonuses (type 340, §9). It is ported in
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
   Clearing `+0x174` turns its sparkles (PARTICLE.md §13.1) to their fade; the port only detached it until step 169
   (`seed_end`), so a dropped seed's three sparkles orbited its last spot for good.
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

## 7. The gift boxes (type 27) and the gift's butterfly (type 111)

Type 27 (38 instances: 9 on Level_01, 2 on Level_02, 4 on Level_03, 5 on Level_04, 4 on Level_05, 8 on Level_06,
6 on Level_08; ctor `0x46db30`, 0x1b8 bytes, vtable `0x4be5f8`) is the **GiftBonus** model (nodes `GiftBonus`,
`PivotBody`, `PivotTop`, two clips): a box holding 10 seeds. It derives from the class of §1 (`0x465160`), a sphere
of radius 40 whose model, unlike the pickups', is drawn (slot 3 is the base `0x434950`). Each script makes one with
1200 [box, 27], then 1180 [box, mask] (Level_01's: 30, so the boxes exist at difficulties 1 to 4 and not at the
default 0) and, a tick later, ten 473 [box, seed]. Her entering its volume sends 300.

- **Init** (slot 1, `0x46dde0`): `+0x178` (the state) = `+0x1ac` (the seed count) = 0. The reset (slot 2) is the
  base reset `0x456840`: a loss does not shut an opened box, and the box is not on the reset list.
- **Messages** (`0x46dd70`): **473 [box, seed]** puts seed at `+0x184 + 4 × +0x1ac` (no bound) and counts it, runs
  the seed's slot 33 (`0x466410`: `+0x174` = 0, detached) and sets the seed's `+0x17c` = 1. Others go to `0x465210`
  (300 to slot 34).
- **Take** (slot 34, `0x46db80`), shut boxes only (state 0): clip 1 at speed 1.8 (`0x435d70(this, 1.8, 1, −1, −1,
  −1)`: the lid opens), state 1 with `+0x17c` = one pass of clip 1 (`0x435e30`, the length over the speed) − 0.5 s,
  the box's sparkles `0x4916b0(this)` ([PARTICLE.md](PARTICLE.md) §25) and sound 0x12 (2D).
- **Tick** (slot 6, `0x46dbe0`, the frame's listed objects), with the game's dt `[0x55a110]`:
  - state 1: `+0x17c` −= dt; at 0 or below, state 2 and the butterfly is called to 30 above the box
    (`0x45e7a0(&(+0xc + (0, 30, 0)), this)` on `[0x558698]`; none: "Pas de ButterflyGift dans le niveau, veuillez en
    inserer 1 (et 1 seul)");
  - state 2: nothing (the butterfly flies);
  - state 3 (`0x46dd50`: `+0x17c` = 1, `+0x180` = 0): `+0x17c` −= dt; at 0 or below, seed `+0x180` is taken (its
    slot 34 `0x465470`: counted, sound `0x20` + step, the reset list; with `+0x17c` set, no burst and no leave) and
    a seed flies to the HUD's count (`0x494190(150, 350, 1000)`, [HUD.md](HUD.md) §8); `+0x17c` += 0.2, the next
    seed; after the last, state 4;
  - then, but in state 4, the sphere tick `0x466390` (`+0x174`) and, on the frame the box comes into view, the three
    sparkles `0x495bf0` 30 above it (§4's, [PARTICLE.md](PARTICLE.md) §13.1); in state 4 `+0x174` = `+0x175` = 0.

**The butterfly** (type 111, ctor `0x45e2f0`, 0x198 bytes, vtable `0x4bd6f8`, one a story level). Its ctor makes it
`[0x558698]` (the last made wins; the dtor `0x45e410` clears it), `+0x18c` = 0 and the trail's clock `+0x188` = 0
(`0x4914a0`). Its init (slot 1, `0x45e3d0`): the base init, `+8` |= 0x20, `+0x128` |= 0x60, App+0x48's file
(MocapSbu, `0x435900`), `+0x16c` = `+0x184` = 0. Its other slots are the base's. Game::Frame runs its update
`0x45e450` at `0x403115`, after the frame's list and before the objects' walk.

- **The call** `0x45e7a0(at, box)`: with a flight on, "attention, prise de gift bonus alors que fx de git bonus
  d'avant pas finie" and the last box gives its seeds at once (`0x46dd50`). `+0xc` = at, re-celled (`0x413ab0(0)`),
  MocapSbu's clip 1000 looped at speed 2 (`0x435d70(this, 2, 1000, 1000, 1000, 1000)`); its target T is the eye
  (`0x40c070(0)`) 150 up (`0x45ea70`); it faces away from T (`0x45e8d0(T − +0xc)`: `+0x40` = −d normalized, `+0x4c` =
  (0, 1, 0), `+0x34` = `+0x40` × `+0x4c` normalized, `+0x4c` = `+0x34` × `+0x40` normalized; the lengths sum their
  squares as (y² + z²) + x² for `+0x40` and (x² + y²) + z² for the other two). State 1, `+0x170` and `+0x174` = 0 or
  0.5 (rand() % 2 each), `+0x178` = T, `+0x18c` = box, `+0x184` = 0.
- **The update**, state 1, with the game's dt: its trail `0x4914b0(&+0x188, +0xc)` (PARTICLE.md §25); T again; d =
  T − `+0xc` and its length (summed (z² + x²) + y²) normalized; `+0xc` += (T − `+0x178`) × 0.5 (half the camera's
  move), `+0x178` = T, `+0xc` += dt × 400 × d; `+0x170` += dt × 0.7 (less 1 past 1) and `+0xc`.y += sin(6.28
  `+0x170`) × dt × 70; `+0x174` += dt × 0.5 (less 1 past 1) and `+0xc` += sin(6.28 `+0x174`) × dt × 200 × `+0x34`;
  it faces away from (d.x, d.y − 0.4 sin(6.28 `+0x174`), d.z); `+0x184` += dt. When the distance (before the step)
  is below 50 or `+0x184` is 2.5 or more, it arrives:
  1. state 0, detached (`0x413b10`);
  2. a friend f = `0x45cc60()`: five indices shuffled (rand() % 5 each, swapped in place) when its count `[0x4ce384]`
     runs out, then taken from the last; the friends are (her outfit `+0xba4` → friend) (−1, 0) (0, 1) (1, 5) (2,
     2) (3, 3) (4, 4) less her own outfit's. The order `[0x558624]` and the count are the exe's statics: never
     reset, across the levels too;
  3. her line L = (0x2018a, 0x20190, 0x20193, 0x20196, 0x20199, 0x2018d)[f] plays with its two text lines
     (`0x471c80(L, L + 1, L + 2, −1)`, [VOICE.md](VOICE.md)), state 2 with `+0x174` = its length + 1.5 s
     (`0x471bc0(L, −1)`), and her card is shown for that − 1 s (`0x45c6c0(f, len − 1)`, [DIALOG.md](DIALOG.md) §1);
  4. the box gives its seeds (`0x46dd50`: state 3).
  
  State 2: `+0x174` −= dt; at 0 or below, state 0 and the line ends (`0x471e60`).

So the lid opens, the butterfly rises from the box and flies at the camera for 2.5 s at most, a friend thanks her
("This is wonderful! Thank you! I have something for you, too!"), and a second after she starts the ten seeds go
into her count one every 0.2 s.

**The port** (step 145, 2026-12-14; a playtester's report: collecting gift boxes did nothing): the box's fields in
`Obj.gift`, the seeds' `+0x17c` in `Obj.in_gift`; 473 and 1200's init in the message switch, the take in `pickup`
(`gift_take`), the tick in `gift_tick` (from `pick_fx_tick`'s walk over the frame's list, with the frame before's dt
as the game's), a seed's take in `seed_take` (shared with message 300's). The butterfly's flight and the friend's
pick are `src/collect.c`'s (`GiftFly`, `gift_fly_start`, `gift_fly_step`, `gift_axes`, `gift_friend`), its call and
update `src/view.c`'s (`gbf_call`, `gbf_tick`, before the walk), the card's start `dialog_start` in `src/dialog.c`.
`--anim-log`: `GIFT t slot open|state=`, `GBF t slot ...` (each step), `GBFLINE t slot friend line len`, and a TAKE
line for each seed given.

**Checked** with `out/b145/gtr.py LEVEL S DIR [--setpos T:X,Y,Z] [--diff N]` (the original's take, box ticks, call,
each update's inputs and outputs, the friend, line, card and seeds, the trail's and the box's sparkles, as raw hex)
and `sh out/b145/run.sh TRACE` (`mk.py`, `chk.c`: the port's `src/collect.c` and `src/particle.c` on those inputs).
Level_01 at difficulty 1 with her set beside box 0x946 at 70 s (`12624,860,640`), 90 s:

- the start, the 130 steps of the flight, the friend's pick (from the seed and order before it), the trail's 84 and
  the box's 41 sparkles bit-exact. The first replay found the order of the up axis's squares;
- the take at 70.12 s in the original, 70.01 in the port (her fall from the set point); the clock 1.4999187 in both;
  the call 1.50 s of game time later; the arrival 2.51 / 2.51 s after the call (the 2.5 s limit, the camera too far
  for 50); seeds 0x9b2..0x9bb taken from 1.00 s after it at 0.2 s apart in both, the HUD flights (150, 350, 1000);
  the line's end its length + 1.5 s after the arrival in both. The friends differ (2 and 4) with the rand() stream,
  which is not in step at 70 s;
- before the set no box's sparkles in either (energy pickup 1583's at 0.10 / 0.11 and 12.13 / 12.14 s);
- shots: the butterfly and its trail rising from the open box, then her friend's card with the line and the count
  going up.

## 8. The power-ups (types 24, 25 and 26)

Three more classes of the pickups' base `0x4bd9f8`, with the Seed model (not drawn, §1) and their own quads. The
scripts make 40 (21 of type 24, 2 of 25, 17 of 26; `out/b146/pw.py` lists them with their places and 305s). Each
gives her a clock for `+0x17c` seconds: 10 from the ctor, or message **305** [obj, n] (the handler `0x46e3f0`: n ×
0.01, `0x4bb248`; Level_01's are 3 to 8 s).

| type | ctor | vtable | slot 6 | slot 34 | her field | setter | picture | take's FX ([PARTICLE.md](PARTICLE.md) §26) |
|---|---|---|---|---|---|---|---|---|
| 24, the shoe | `0x46de00` | `0x4be690` | `0x46de60` | `0x46df80` | `+0xd24` | `0x454e40` | `0x10069` | `0x49b370` |
| 25 | `0x46dff0` | `0x4be728` | `0x46e050` | `0x46e170` | `+0xd2c` | `0x454e60` | `0x1006a` | `0x49b000` |
| 26 | `0x46e1e0` | `0x4be7c0` | `0x46e260` | `0x46e380` | `+0xd28` | `0x454e80` | `0x1006b` | `0x49b200` |

- **Take** (slot 34, message 300), while the respawn clock `+0x178` is not above 0: the take's FX (timers of list T
  that last `+0x17c` s or until her clock runs out), sound 6 (`0x456200(6, 0)`), her field = `+0x17c` through the setter, which first asks App's music
  director for mode 2, Bonus.wav ([SOUND.md](SOUND.md) §5); then `+0x178` = 4, `+0x78` = 1 (hidden), `+0x174` = 0.
- **Tick** (slot 6): as the energy pickups' (§4). While `+0x178` runs it counts down by the game's dt; at 0 the
  object comes back (slot 2 `0x46e240`) once her feet + 70 up are 130 away, else it waits a frame. Otherwise the
  sphere tick, and while `+0x174` is set the two quads of `0x49a600(+0xc, picture, 0x10031, 1 − +0x78)`: the glow
  as the energy pickups' (image 49, list 5, side 230, grey fistp(a × 255), sorted 200 farther from the eye) and the
  picture (image 105, 106 or 107, list 4, side 110, uv 3, grey 0x80, alpha fistp(a × 255)), neither turned. On the
  frame `+0x174` became set, three sparkles `0x49a960(+0xc, obj, 0x10051)`: image 81, one rand() % 512 each, 60
  out, turning about the object's `+0xc` of the frame at 400 steps a second (`0x49a7f0`, which leaves their grey
  at 0x80 in tool 3's sequence), and once `+0x174` is clear the 0.3 s fade `0x49a8a0`, as the others'.
- **Her clocks.** Her update (`0x45211e`, after her catch `0x454d40` and before the wade's `0x4521e9`, unless
  `+0x800`) counts each of the three down by her dt; one that runs out asks the director for mode 1, the level's
  music. Her start `0x4513c0` clears them (`0x451634`).
- **The shoe, `+0xd24`.** The steering's full speed S`+0x6c` = 400 × 1.5 (`0x47b8d9`, `0x4bbdec`), before the
  halving of the catch mode, the wade and 339; S`+0x12f` is set (`0x453436`): she always runs forward, the way
  she faces when the stick is in its dead zone. The ground's clip choice `0x47c710` takes the pace as 1
  (`0x47c883`) and posts 13 for the start (`0x47cdfb`, 9 without), 14 for the run (`0x47caf5`, `0x47c9d8`: not
  rescaled) and 17 in the run's half turn (`0x47c8d4`, 16 without). The air's `0x47cf10` posts 12 for a landing
  while she steers (`+0x658` = 2; 11 without the shoe, 23 when she does not steer). Its FX `0x49b240`: four bands of speed lines
  across the screen (common image 113, added).
- **Type 26, `+0xd28`.** Each update of state 0 with the jumper free (`+0x280`) and her on the ground (vtable
  `+0xa4`) starts a big jump (`0x4534dd` → `0x44d150(1)`: set 1, forced); its start `0x44d0d0` plays sound 0x64 as
  well as her voice. No long fall's hurt (the air's state 4, `0x47d014`). Its FX `0x49b060`: a trail of bubbles (image 111) behind her.
- **Type 25, `+0xd2c`.** Her hurt (slot 36, `0x453cf3`): with an object whose entry the wand's table has
  (`0x4560c0`), that object is converted (`0x455de0`, [TOOLS.md](TOOLS.md) §9) and she is not hurt. No long fall's
  hurt either. Its FX `0x49aa50`: two glows (image 110) turning about her middle.

**Port.** `Obj.pow_len`, the take in `pickup`, message 305, the tick in `pick_fx_tick` (quads `part_power_glow`,
sparkles `part_orbit(…, 2)`) and the respawn with the energy pickups' (`energy_tick`) in `src/view.c`; her fields
`Player.boost`, `bounce`, `shield` in `src/player.h`, their effects in `src/player.c` (`player_params`,
`player_steer`, `player_ground`, `player_air`) and `player_hurt`; the clocks and the music in her update.
`--anim-log`: `POWER t slot type= len=` for a take, `POWEREND t k` (0 the shoe, 1 type 26, 2 type 25), `SHIELD t
obj= entry=` for a conversion. The takes' FX (step 147): `part_power_fx` in `src/particle.c`, checked bit for bit against the
original's ([PARTICLE.md](PARTICLE.md) §26).

**Checked** (2026-12-14) with `out/b130/wc.py Level_08 --seconds 24 --keys "199:USE" --set-pos 13:8989,1100,1832`
(her feet each tick in the original) against the port's INFO lines: the shoe 0x78f (slot 1935, 305 [.., 700]) taken
at 13.01 s; with no input she runs on along +x at 600 a second in both (16.00 s: x 10684.3 in the original, 10688.0 in
the port), meets the hazard 1946 at 16.4 s and is pushed back four times in both, and stops when the 7 s end
(resting at x 10760.1 / 10752.0). Level_03's type 26 0x224 (305 [.., 1000]): she bounces about 830 high every 2 s
for 10 s. The 60 s logs: byte-equal on 14 levels; Level_08's power-up 1935 comes into view at 11.50 s and throws its
three sparkles, 3 rand() draws the original's census also has (`0x49a9df`, `out/b129/rc/Level_08.txt`).

## 9. The gift stands of the Garden (type 340)

The seeds a game keeps (the progress `App+0xc0`, `+4`; [MENU.md](MENU.md) §10) buy its sixteen bonus bytes (`+0xc`)
at twelve stands in the Garden. Type 340 (vtable `0x4bb4dc` on the base `0x4345b0`, size 0x1a8; slots 1 `0x464310`,
6 `0x4643b0`, 15 `0x4649e0`) is the stand, model 16 of the Garden (a flower plant with a bud on top, 9 clips). The
Garden's scripts make each with 1200 `[obj, 340]` and 0.1 s later send it 351 `[obj, i]`, 354 `[obj, gift]` and 353
`[obj, 209]` (209 is the level's dialogue holder, type 110, [DIALOG.md](DIALOG.md)); two scripts per stand send 352
`[obj]` every tick she is in its first volume (`VOL_FLAG5`: Garden volumes 5, 9, 13, ..) and 355 `[obj]` when she
enters its second (`VOL_FLAG4`: 7, 10, ..), which sits on top of the gift. The stands, their bonus and price:

| bonus i (351) | stands | price (`0x45eaf0`) | line (`+0x188`) | sign |
|---|---|---|---|---|
| 0..4, the friends (Lemon Meringue, Ginger Snap, Raspberry Torte, Angel Cake, Orange Blossom) | 188, 222, 218, 213, 226 | 300 | `0x202be`, `0x202c1`, `0x202b8`, `0x202b5`, `0x202bb` "Here you can unlock X to use in the game." | 2 |
| 5, a video | 570 | 400 | `0x202c7` | 0 |
| 6..9, the recipes (page 0x28) | 230, 547, 551, 555 | 200 | `0x202e5` "Here you can unlock a recipe." | 1 |
| 10, 11, the songs | 560, 565 | 150 | `0x202c4` "Here you can unlock a song." | 3 |

- **Init** (slot 1 `0x464310`): `+0x170` = the progress, `+0x18c` (owned) = `+0x18d` (she in) = 0, `+0x190` (the
  pulse) = `+0x198` (the state) = `+0x174` = `+0x184` = `+0x194` = 0. `+0x19c` (the timer) keeps what was there.
- **The handler** `0x4649e0`, messages 351..355 (anything else to the base `0x456a40`): 351 `0x464840(i)` (i above
  15: 3): `+0x16c` = i, owned = the progress's byte i (`0x45eb90`); owned: clips 8, 8, 8, 8 at speed 3
  (`0x435d70`), else clips 0 and the scale `+0x58..+0x60` = 0.01 (`0x3c23d70a`): the plant is not there until it is
  bought. `+0x184` = 0, its line `+0x188` by the table `0x4649d0` / `0x4649b0`, and when it has a texture list
  (`+0x124`) its first three entries show the sign of the bonus's kind (mode 7, the frame in the table's last column).
  `+0x17c` = the voice controller `App+0x132c`, `+0x180` = player 0's input table (`+0x3e4`). 352 sets `+0x18d`. 353
  `[obj, holder]` keeps the holder at `+0x174`; 354 `[obj, gift]` the gift at `+0x178` and calls its slot 29 (1, 0)
  (`0x4568c0`: `+0x158` = 1, fade toward gone, `+0x160` = `+0x161` = 0). 355, in state 6 only: the gift's clips 1,
  −1, −1, −1 at speed 3, state 7, the line `0x202a9` "Great! You have unlocked a new gift!" (`0x471c80`), the
  holder's card 0 again (`0x45c6c0(0, 1e10)`), owned = 1, the timer 4 (`0x40800000`) and the music director's mode 3
  (`0x456ce0(3)`, a jingle).
- **The tick**, slot 6 `0x4643b0`, from the walk 0x402990 (the frame's listed objects; it is listed from the start,
  scale 0.01 or not), by the game's dt `[0x55a110]` (there the frame before's, [VM.md](VM.md) §5):
  - 0: the pulse = 0; she out: return (nothing after). She in: state 2; the timer = the holder's 0x45c6c0(0, 1e10)
    (card 0, held for good, returns its intro's length: 1.33 s); her line: owned, `0x202ca` "You have already
    unlocked this gift!", else `+0x188`, `+0x188` + 1, + 2;
  - 2: not owned, the price `0x459750(0x45eaf0(i), pulse)`; the timer −= dt; at 0 or below: 3;
  - 3: not owned, the pulse −= dt while above 0 (else 0) and the price; she out: the holder's outro `0x45c750` (its
    length to the timer), the line's end `0x471e60`, state 4;
  - 4: the timer −= dt; at 0 or below: 0;
  - 5 (bought): a seed flies from the panel (70, 150) to it: its `+0xc` on camera 0's screen (`0x40c270`,
    `0x413790`) × (640, 480), its distance from the eye `[0x55a118]` (summed (z² + y²) + x²) as d0 of `0x4941c0(70,
    150, 0, x, y, d0)`, so its size (0 − d0) × 0.0005 is negative: it shrinks on the way ([HUD.md](HUD.md) §8). The
    timer −= dt, u = timer × 0.6666667 (`0x4bd474`), and the scale (all three) = cos(u × 1.5708) + 0.15 sin((1 − u)
    u × 31.415998) (`0x4bd9e8`, `0x4bd9ec` = `0x41fb53f7`, not 31.416f; `0x4bb284`), at least 0.01: it grows from
    the ground in 1.5 s with a wobble. At 0 or below: state 6, the scale 1, clips 1, 2, 2, 2 at speed 3, and the
    gift's slot 29 (0, 0): it fades back in;
  - 6: nothing (355 moves it on); 7: the timer −= dt; at 0 or below: state 1, the outro, the line's end and the level's
    music (`0x456ce0(1)`); 1: nothing, for good.
  
  Then (`0x4646fb`) the timer `+0x194` −= dt while above 0, and when she is in, the use pressed
  (`0x484210(4)`), not owned and not in state 5 or 6: with her seeds (`0x45eb80`) at least the price, the buy
  `0x464350`, `+0x18d` = 0 and return; else, when `+0x194` is out, `+0x194` = `0x471bc0(0x202af)` (the line's length
  + 1.5 s), the pulse 1, sound event `0x72` (`0x456200(0x72, 0)`) and the line `0x202af` "I'm sorry! You don't have
  enough seeds to unlock this gift!". Last, `+0x18d` = 0.
- **The buy** `0x464350`: state 5, the timer 1.5, the sparkle `0x493ce0(+0xc)` ([PARTICLE.md](PARTICLE.md) §39), the
  outro (its length dropped) and the line's end, `0x45eb50(i, 0)` (the byte set, the price taken off the seeds) and
  sound event `0x2a`.
- **The price** `0x459750(price, pulse)`: "Seeds needed:" (string `0x20300`) and the second code of string `0x20018`
  (a space) in the common font `[0x5451a0]` at size 30, its right end at x 500 (`0x4bd4f4`): at (x + 2, 32) in
  `0xc8330033`, then at (x, 30) in `0xaaff66cc`; after it the digits (`0x4288f0`) at size 30 + 30 pulse, shadowed
  the same, then in `0xaaff66cc` less `fistp`(102 pulse) × 256 and `fistp`(204 pulse) (`0x4bd4f0`, `0x4bd4ec`): asked
  without the seeds, the price grows to twice its size and reddens, and shrinks back in 1 s.

So she walks up to a stand: its friend's card and the line; with the price shown, the use buys it: the seeds fly
from the count to the spot, a plant grows there with a burst of sparkles and opens its bud; the gift on top fades in,
and when she climbs onto it the card says "Great!" over a jingle. Without the seeds, "I'm sorry!" and the price
pulses. A bonus bought before shows its plant (clip 8) from the start, its gift faded out for good (354), and the
card says so.

**The port** (step 179): `src/view.c` `t340_tick` (from `class_tick` for the listed ones, by `vip_dt`), `t340_msg`
(messages 351..355; 352 and 355 carry one argument, so the drain lets them through), `t340_set`, `t340_buy`,
`gift_price`; `Obj.t340`; the holder is `World.dial` (`dialog_start`'s intro, `dialog_outro`'s hold), the voice
`voice_start` / `voice_len` / `voice_end`, the flight `hud_dash_seed`, the scale through the rows (`wh_scale`). The
price is queued by the walk (`World.price`, cleared at each walk's start) and drawn by `hud_price_draw`
(`src/hud.c`) after MG_04's count. `--seeds N` (a test) sets the progress's seeds for a `--view` run.
`--anim-log`: `T340MSG t slot id a item owned state`, `T340 t slot state>state tm pulse cool sc seeds` (each change
and each tick of state 5), `T340FL t slot x y dist` (the flights), `T340ASK t slot cool seeds`.

**Checked** with `python -I out/b179/py/gtr.py Garden 18 DIR --setpos "5:-1681,900,-143;11:-3057,10,957;12:-1523,
1000,-233" --seeds 5:1000 --keys "9:USE"` (her into stand 188's volumes, 1000 seeds, the use at 9 s; away at 11 s and
dropped onto the gift at 12 s; raw words of the tick, the messages, the card, voice, price, flight and sparkle calls),
then the port on the run's frames (`--vm-frames`, `--set-pos` each 0.01 s later, `--seeds 1000 --press-vm --press
"9:use:0.15"`) and `python out/b179/py/pair.py TRACE PORTLOG`: the state changes and every tick of state 5 (timer and
scale) equal the original's bit for bit, 185 of 186 (the last is the log's: the port prints the wobble's value before
the scale is set to 1); the card at 5.33 s, the buy at 9.00 s (seeds 1000 → 700), the gift's 355 at 12.48 s and the
end at 16.48 s in the same frames. The 183 flights: the same distances, their screen points 1 ulp off in x (the
port's projection, as for the pickups' flights). Pictures at the original's camera (`--size 1024x768 --fov 55.4129
--cam ...` from the shot's `.png.txt`): at 7 s the price, the card and the line as the original's; at 9.6 s the plant
growing with the sparkle. The 60 s logs: byte-equal on 14 levels, the Garden's but for its 36 `T340MSG` lines (she
reaches no stand in 60 s).
