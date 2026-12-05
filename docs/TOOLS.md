# The tools the player holds, her matrix, and type 320's swarm

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe keeps the player's tools at her
hand, how it turns her model with her facing, and what type 320 does with the objects messages 415 and 416 give it.
The tools and her matrix are ported in `src/tool.c` and `src/view.c` (`--view`), and checked against the original
with `tools/toolcmp.py` (§5). Type 320 is documented only (§6). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The four tools

Every level script hands her four objects at its start with message **495 [player, kind, obj]** (the player's handler
`0x454230`, case 21 at `0x454904`; Garden only kinds 0 and 1). Each object gets `+8` bit `0x20` and is detached, and
goes to one of her controllers:

| kind | controller | registration | its frame | shown for tool | notes |
|---|---|---|---|---|---|
| 0 | `+0xc98` (0x20 bytes) | `0x48a2c0`: `+0xc` player, `+8` obj, the rest 0 | `0x48a2f0` | 1 | the particles of its use (`0x48ddc0`, the nozzle marker `0x4372c0(1)`) |
| 1 | `+0xc7c` (0x1c bytes) | `0x48aa40`: `+8` player, `+4` obj | `0x48aa70` | 3 | |
| 2 | `+0xcb8` (0x34 bytes) | `0x489840`: `+8` player, `+0` obj | `0x489880` | 2 | runs only once kind 3 is given too; the seed bag ("pas de vecteur dans le sac de graine") |
| 3 | `+0xcb8` + 4 | `0x489860` | (with kind 2) | | the seeds, put at node `0x8000000` while the throw (`+0x28`) runs |

Tool 4 has its own controller `+0xc78` (`0x48b1a0`, `0x48b450`), with no object; it starts when tool 4 is picked.

The **tool index** `+0xba8` picks which one she holds. The ctor `0x4506d0` sets 1, then 0 when the difficulty
`App+0x3f4` is 0 and the level index `App+0x3f0` is at most 2 (Level_01, MG_01, Level_02: VM.md §9.1; `0x4509c9`).
Message **368 [player, 0, k]** (case 18, `0x454999`) sets it to k + 1. The viewer derives the start value the same way
(`--early-save` still forces 0; FORMAT_ANI.md §9 called the level index the save's progress).

## 2. The frame

The objects' walk `0x402990` runs slot 6 of every object, then slot 3 (the pose and the draw) of each listed one, then
**slot 4** of each listed one. The player's slot 4 is `0x451a60`: after her decal target it runs the four controllers
(`0x48b450`, `0x48aa70`, `0x48a2f0`, `0x489880`), on the pose slot 3 has just made.

Each of kinds 0, 1 and 2 has a shown flag (`+0x1c`, `+0xc`, `+0x24`) and uses its object's fade `+0x78`:

- **Hidden.** While `+0x78` < 1 it climbs by dt × 5; past 0.95 it is set to 1 and the object detached (`0x413b10`).
  Below that the tool is still put at her hand (it fades out there).
- **Shown** when the tool index is the controller's and her animation (`+0xd4`) is not 1029 nor 1035..1039
  (`0x454eb0`): `+0x78` = 0.95 and the flag set. While shown `+0x78` drops by dt × 3 to 0, and the tool is put at her
  hand every frame. It goes back to hidden as soon as either condition fails.
- Kind 2 is put at her hand every frame, hidden or not: its object stays attached at `+0x78` = 1 (invisible).

Plain `.ins` instances (vtable `0x4bc270`) have `0x4358f0` in slot 6, not the base tick `0x456920`, so nothing else
moves their `+0x78`; their handler `0x43a7d0` does not take messages 320/321 either (FADE.md). The viewer's fade tick
now leaves them alone.

**At her hand.** `0x452ee0(0)` picks her instance (her own while `+0xba4` = −1, the outfit), and `0x435360(0x10000000,
m, 2)` the world matrix of the first of her mesh nodes (S`+0x30`, S`+0x2c` of them) whose N`+0xc` holds `0x10000000`
(`0x435510`; it needs a node matrix, N`+0x88` ≠ −1, and her pose of this frame, `+0x64`). Each of her six models has
one such node (node 80, 82, 97 or 86) and one with `0x8000000` (the seeds). The tool's axes `+0x34`, `+0x40`, `+0x4c`
and position `+0xc` become that matrix's; it is detached and attached there (`0x413ab0`'s pair, `0x489f86`,
`0x48a4b5`), `+0xac` = 0, and posed (slot 3 with 1). Kinds 0 and 2 then set their first texture entry to mode 7 with
frame `+0xba4` + 1 (0 for −1).

What a tool does in use is not ported: kind 0's timer (`+0`, a table of 4 waits at `0x4d21d4`, or 0.05 s while
`0x483f50`) and its particles, kind 2's throw `+0x28`..`+0x30`, the sound `0x48b5a0` when one is shown.

## 3. The objects 415 and 416 give type 320

Type 320's handler `0x45d0f0` lists the object of **415 [owner, obj]** and **416 [owner, obj]** (`0x45cfc0`): `+8` bit
`0x20`, `+0xac` = 0, the mocap of `App+0x44` (415, the birds') or `App+0x40` (416, the bats') when it has no
animation yet (`+0x94`), `+0x128` bits `0x20` and `0x40`, detached. The viewer did this already (src/view.c, the
look). Level_02 lists five (1387..1391), Level_05 and Level_06 three each, all at the level's start.

## 4. Her matrix

Her `+0x34`, `+0x40`, `+0x4c` follow her facing f = S`+0x1c` (`+0x668`, flat and normalized, PLAYER_MOVE.md §2):
`+0x34` = (fz, 0, −fx), `+0x40` = −f, `+0x4c` = (0, 1, 0), at scale 1 (read from the original on Garden at every
frame of 3 s of her walk; which function writes it is not traced). The viewer drew her with her `.ins` rotation until
now; it now builds her matrix this way once her start has given her a facing (`obj_base`), so she turns as she walks,
and the tools at her hand with her.

## 5. Checked

`tools/toolcmp.py LEVEL` breaks on `0x451a60` and logs, before the controllers run, each controller's tool: its slot,
the shown flag, `+0x78`, `+0x1c` (attached or not), position and `+0x34` axis, and the player's tool index, animation,
blender layer count and feet. `--view LEVEL --anim-log` writes the same lines after each tick. It compares when each
tool was shown, detached and at 0, the state at the end, and where it was put: as the offset from her feet, the
viewer's ticks shifted by the whole number that fits best.

On 7 levels, 6 s each (2026-12-05):

| level | tool index | the fades | at her hand: offset from her feet (median, max); `+0x34` axis median |
|---|---|---|---|
| Garden | 1 | tool 0 shown, at 0 after 0.33 s (viewer 0.32); tool 1 detached at +0.14 s (0.18) | 4.7, 53; 4.3° |
| Level_02 | 0 | tools 0 and 1 detached at +0.20 s (0.18); tool 2 kept at 1 | tool 2: 2.5, 41; 1.0° |
| Level_03 | 1 | as Garden (0.32 / 0.32; 0.19 / 0.18) | 12.1, 66; 17.5° |
| Level_05 | 1 | as Garden (0.33 / 0.32; 0.20 / 0.18) | 0.008, 0.047; 0.03° |
| Level_07 | 1 | as Garden (0.34 / 0.32; 0.20 / 0.18) | 0.026, 62; 0.11° |
| Level_08 | 1 | as Garden (0.33 / 0.32; 0.19 / 0.18) | 0.17, 13.5; 0.48° |
| MG_02 | 3 | no tools given | |

Every shown flag, detach and end state is the original's; the original starts 0.05–0.10 s later (its long first
frames), and its uneven first frames end its hidden fades after 0.14–0.20 s against the viewer's 0.18 s. The largest
hand gaps are her first frames (the original poses her before her start) and Level_03, where she bounces on soft
presses and takes a bumper: her matrix there still follows §4 (808 frames, within 0.011), so the gap is her pose. The
original's blender has no layers (`+0x1ac` = 0) on any of these runs.

Her matrix (§4) moved no path: `tools/movecmp.py --view-only` on Level_02, Level_07 and MG_02 and `tools/npccmp.py
--view-only` on Level_07 and Level_08 give the same numbers as before.

## 6. Type 320: the swarm (not ported)

Type 320 (ctor `0x45ce10`, vtable `0x4bd654`, 0x3c8 bytes, one at most: `[0x558654]`) keeps up to 10 entries of 0x38
bytes from `+0x16c` (count `+0x39c`): the object, an offset, a direction, a retarget timer, a turn controller
(`0x463070`) and a sound timer. Its handler `0x45d0f0` takes messages 415..419:

| message | what |
|---|---|
| 415, 416 [owner, obj] | list obj (§3) |
| 417 [owner, n] | `0x45d430`: each listed object is put at her feet + (rand × 2000 − 1000, rand × 300 + 700, rand × 2000 − 1000) with a random direction, plays `0x435d70(obj, 2.0, 1000, 1000, 1000, 1000)`, is attached and its turn controller set; state 1, `+0x3a0` = n, `+0x3a8` = 1, `+0x3ac` = 2 s, `+0x3b8` = 0.2 s, `+0x3b0` = `+0x3b4` = the clock |
| 418 [owner] | `0x45d960`: from state 2, state 3: each object a new offset as 417's, 7 s each, `+0x3ac` = 3 s |
| 419 [owner] | the count `+0x39c` = 0 |

Its tick `0x45d190` (from the game frame `0x403000`) steers every object (`0x45d610`) in states 1..3: a new offset
(rand × 400 − 200, rand × 195 + 5, rand × 400 − 200) from her feet when its timer runs out (then 0.3 + rand × 0.7 s)
or when within 60 of the target; the yaw turns toward the target at 4 per second (`0x447560`); the object moves
800 per second along it and its height follows the target's (y += (ty − y) dt); the matrix from the yaw (`0x4475f0`,
`0x4103d0`). State 1 lasts 2 s, then state 2 and her `0x454d10(0, 1)`. In state 2 a counter is drawn at her head
(`0x45da10`, blinking every 0.2 s). Her update `0x454d40` counts one off (`0x45d910`) when she catches one; at 0 she
gets `0x454d10(0, 0)` and 418's dismissal follows. State 3 ends after 3 s with slot 2 (`0x45cf70`): every object
detached, a sound stopped (`0x456240(0x34)`), state 0.

Only volumes send 417, once each (Level_02: volume 484, n = 2 × var0 + 2; Level_05: volumes 203 and 204; Level_06:
volume 662), and only her catch
counts down: none of it runs without the player's input, so the viewer cannot reach or check it.

## 7. Open

- The tools in use (§2), tool 4, the seeds, the outfits (`+0xba4`, `+0xbfc`).
- Type 320's swarm (§6), with the player's catch.
- Which function writes her matrix (§4), and whether a slope or a vehicle tilts it.
