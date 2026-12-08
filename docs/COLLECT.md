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
5. Unless `+0x17c` is set (the dropped seeds' flight sets it), the burst `0x4954f0(pos, 0x1000b)` plays and, when it
   has a volume, she leaves its first one at once (`0x44cab0(0)` is the player; `0x449b30`): the detached seed is no
   longer tested, so the leave would not come otherwise. The original's trace shows `pvolleave` right after the 300.

**The reset**, slot 2 `0x465350`: the base reset, `+0x178` = `+0x18c` = `+0x190` = 0, back at its start position and
re-celled (`0x413ab0`), and taken off the list (the count goes down by one). Who walks the reset list, and when, is
not traced yet.

**The tick**, slot 6 `0x465400`: the sphere tick; while `+0x174` is set, the sparkle `0x495090(pos, 1 − +0x78)`, and
`0x495270(pos, this)` on the frame it became set. While `+0x178` is set the seed is flying (§3.1): `0x465830`, or
`0x465dd0` on the mini-games (`[0x5593e4]`).

### 3.1 The seeds she drops

Two callers take the last n seeds off the list (n no more than the count) and throw them out again:

- `0x454cc0` (from the player's `0x451e10` and `0x453c70`) → `0x465540(n, position)`. Each seed is put at the
  position (`0x465630`): `+0x18c` = 5, a random direction (`0x41ffc0`, `0x41fff0`) scaled to 380, an upward speed
  from the height of the floor under it (`0x46ec10`, −1800, 900), `+0x190` = its index / 5, `+0xac` = −1, `+0x178`
  = 1, and it is attached again. Its flight is `0x465830`.
- `0x47e2f0` (`0x47ef44`) → `0x465b70(difficulty × 3 + 5, ..., position)` → `0x465bd0` per seed; its flight is
  `0x465dd0` (the mini-games).

The flight counts `+0x18c` down until the seed can be taken again. Documented in outline, not ported.

The hurt's drop (`0x453c70` → `0x454cc0(5, 0)`, at her feet + (0, 85, 0)) is ported to the count only
(`src/view.c` `seeds_drop`, [TOOLS.md](TOOLS.md) §6.2): the count drops by 5 (at most to 0); the seeds are not put
back out.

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
  12`: 21 / 21 HUD quads equal to the original's, the count's "x 2" included (HUD.md §8). `movecmp`, `animcmp`,
  `voicecmp`, `npccmp` and `toolcmp` on Level_07 are unchanged.
- **The mini-games**: the original's traces take 91 seeds on MG_01, 90 on MG_03, 125 on MG_05 and 39 on MG_06, all
  type 20. The viewer's player does not move on them (the mini-games' controls are Phase 7), so it takes none.
- **Types 21 and 23**: none is taken in the references; ported from the code, not checked against the original.

The sounds play since 2026-12-06 ([SOUND.md](SOUND.md) §3). Not ported: the sparkles and bursts; the seeds she drops
when hurt and their flight (§3.1); the reset list.
