# The NPCs: birds and bats along their NpcPaths

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe moves the NPCs of types 100 and
101 (the birds and bats; 174 and 94 objects over the 15 levels) along an NpcPath (type 50, 277 objects), as the scripts'
message 302 sets them up. Ported in `src/npc.c`, with the messages and the tick in `src/view.c` (`--view`). Checked
against the original with `tools/npccmp.py` (§7). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The classes

| | vtable | ctor | size | notes |
|---|---|---|---|---|
| types 100, 101 | `0x4bd7dc` (65 slots, base `0x4bd8e0`, the characters' `0x44a…` class) | `0x462100` | 0x404 | the tick `0x463a90` (slot 6), the step `0x462470` (slot 30), the handler `0x4626e0` (slot 15) |
| type 102 | `0x4bb830` (64 slots) | `0x462100` | 0x438 | its own init `0x4631a0`, step `0x4634c0` and handler `0x463600`: not ported |
| type 50, NpcPath | `0x4be568` (base `0x4bc270`) | `0x46d740` | 0x174 | listed in a table of 128 (`0x5598a0`, "Too many NpcPath in this level"); init `0x46d8e0`, handler `0x46d9a0` |
| the follower | `0x4bedd4` (base `0x4bee1c`) | `0x4803e0` | 0x28 | at NPC `+0x2e8`; slot 1 `0x4805a0` its step, slot 4 `0x480570` the path |

The ctor also makes the animation controller `+0x32c` (`0x480a10`, descriptors `0x4d1c60`; FORMAT_ANI.md §8).
SetTypeInstance runs slot 1 (the init), then slot 2 (the reset), then attaches the object at `+0xc` (`0x4061f8`,
`0x406217`, `0x40621d`).

## 2. The fields

| Offset | Meaning |
|---|---|
| `+0xc` | the position |
| `+0x34`, `+0x40`, `+0x4c` | the matrix's axes, made from the heading every step (§5) |
| `+0x1a8` | 25: the probes start half of it (12.5) above the position |
| `+0x1c8` | the speed (sub-id 42; 180 by default, `0x480e50`) |
| `+0x1d0` | the turn rate, 6.28 per second |
| `+0x1d8` | the height above the floor when flying (sub-id 41; 70 by default) |
| `+0x280` | the turn controller (§4) |
| `+0x2b8` | the position the init leaves (`0x463690`), which the reset puts back (`0x463730`) |
| `+0x2c4` | the init's `+0x40` axis (face0) |
| `+0x2d4` | the active controller: the follower once sub-id 40 has given a path (`0x463960`, slot 54) |
| `+0x2e3` | hidden (`0x4638f0`: detached, the fade snapped to 1) or shown (`0x463910`: attached, snapped to 0) |
| `+0x2f8` | flying (sub-id 43) |
| `+0x2f9` | hidden once the path has gone round (sub-id 47) |
| `+0x2fa` | the butterfly mode (slot 63 `0x462c80`, from the player's code `0x455de0`): not ported |
| `+0x2fc` | it enters the volumes (sub-id 48; `0x43ced0` at 71 above it): not ported |
| `+0x2fd` | it keeps the init's facing (sub-id 49) |
| `+0x300`, `+0x310` | the object it carries and a spread (sub-id 44): the butterfly mode's mesh |
| `+0x330`, `+0x344` | a list of objects (sub-id 50), which the path's kinds 7 and 8 call on (`0x461d10`, `0x461d80`): not ported |

## 3. The messages

**302 [npc, sub, a, n]** (`0x4626e0`, jump table `0x462908`, sub-ids 40..50):

| sub | effect |
|---|---|
| 40 [path] | the follower's slot 4 (`0x480570` → `0x481320`) with the path object, then slot 54: the NPC walks it (§4) |
| 41 [n] | height `+0x1d8` = n |
| 42 [n] | speed `+0x1c8` = n |
| 43 [n] | flying = (n == 1) |
| 44 [obj, n] | carries obj (`+0x300`, MocapSbu via `0x435900`), detached, its `+0x128` bits 0x20 and 0x40; `+0x310` = n |
| 45 | the path again from its start |
| 46 | the same, when hidden |
| 47, 48, 49 [n] | `+0x2f9`, `+0x2fc`, `+0x2fd` = (n == 1) |
| 50 [obj] | obj joins the list `+0x330` |

**30 [npc, on]**: on = 1 shows it (`0x463910`), anything else hides it (`0x4638f0`).

**304 [path, point, kind, n, obj]** (NpcPath's `0x46d9a0`, jump table `0x46daf0`): the point's record (`+0x16c`, 12
bytes a point, zeroed by the init): kind 0 nothing; 1..4 the NPC waits n / 100 s when it gets there (kind 2 also keeps
obj at `+8`); 7, 8 the NPC's slots 61 / 60 (§2, the list). Kinds 5 and 6 go to a second table `+0x170` (4 bytes a
point, 5 by default) that the follower does not read.

Over 30 s of every level's script (the C VM), 40 and 42 come for almost every NPC (276 paths), 43 [0] on 7 levels,
44 on 9, 47 and 48 on several, 49 and 50 a few times, 41 a dozen times.

## 4. The follower (`0x4805a0`)

The path is the NpcPath instance's trajectory (FORMAT_INS.md §4), always taken as closed. **The start** (`0x481320`):
the NPC is put at point 0, re-celled 12.5 above it, faces point 1 at once (`0x480bd0`, snapped), aims at point i = 1,
sample j = 1, with no wait and at its full speed at once (`0x480570`).

**Each step** (dt = the frame's):

1. While waiting (`+0x1c` > 0), the wait goes down by dt and nothing else happens.
2. The speed s = `+0x1c8`. When point i's record has kind 1..4 and the NPC is within 30 of the point (in xz only when
   flying), s = d × s / 30, at least 20.
3. s is at most the last step's speed + 700 dt. The distance to go is s × dt.
4. The span from point i − 1 to i is ten Catmull-Rom samples (`0x480450` → `0x4aa1d0`, t from 0 to 1; P0 = point
   i − 2, P3 = point i + 1, wrapping). The NPC goes from sample to sample (j = 1..9; y ignored when flying): reaching
   one costs its distance; past sample 9, point i's record may start a wait, j = 1 and i moves on (back to 0 past the
   last point, with `+0x19` set: "gone round"), and what is left of the distance carries on along the next span.
   Short of the next sample, it moves the rest of the way toward it.
5. It turns toward a point 100 ahead in the direction it last moved (`0x4810a0`): both angles of the turn controller
   aim there, turning at ±6.28 per second the shorter way (`0x4473c0`), and stop on it (`0x480c00`).

**The turn controller** `+0x280`: angles a (`+0`) and b (`+0x10`) in [0, 2π), their targets (`+4`, `+0x14`) and speeds
(`+0xc`, `+0x18`), the rate `+8`. A heading from p to q is 2π − (atan2(q.x − p.x, q.z − p.z) + 3π/2), wrapped
(`0x447450`, `0x4474e0` for a vector).

## 5. The step (`0x462470`) and the matrix (`0x463b80`)

For a listed (shown) NPC the tick `0x463a90` runs the step:

1. `0x463ae0`, unless hidden: the follower, then the matrix from angle b: `+0x40` = (−cos b, 0, −sin b), `+0x4c` =
   (0, 1, 0) and `+0x34` = `+0x40` × `+0x4c` = (sin b, 0, −cos b); then the request (slot 51 `0x462940`): 0, or when
   flying with height 0, 1 (2 while waiting); then the controller's step.
2. Re-celled 20 above its position (`0x413ab0`: always out of its sector's list and in again at the head).
3. With `+0x2fd`, faces away from face0 at once (so `+0x40` = face0 again) and the matrix again.
4. With `+0x2f9`, once gone round: hidden.
5. Flying: slot 49 `0x462ba0`, the height. From 12.5 above the NPC the floor query (`0x4169e0`) runs until it finds the
   world's floor (type 2): after an instance's floor it goes on from 1 below it. y = that floor + `+0x1d8`; re-celled
   12.5 above.
6. The sounds (§5.1), also after a hide.
7. Not ported: the frustum test and the push of the player (`0x4629f0`), the volumes, the shadow (`0x463c40`).

The matrix's second axis is minus the direction of b: a model faces −Y. An NPC with no path and no `+0x2fd` should
end up turned half round from its `.ins` placement after its first step, as the reset turned b to face0's heading
(§8).

### 5.1 The sounds

The end of the step (`0x4625fb`) runs for an NPC that is not in the butterfly mode (`+0x2fa`; in that mode it stops
the loop instead). Both parts also check the class word `+0x164` (slot 8): nothing plays when its sub-kind
(`& 0x7e0`) is 0x80. Types 100 and 101 keep the 0 that the characters' ctor `0x44a4f0` gives them, so they always
pass.

- **The loop.** `+0x35c` says the loop has been asked for. When it is clear and the NPC is not flying at height 0
  (`+0x2f8` with `+0x1d8` = 0), the step sets it and queues event 0x34 (`0x456200(0x34, self)`: sample 0x1c, a
  loop, 3D at the NPC, range 6). It is asked for only once. Slot 18 (`0x4626b0`) clears the flag and stops the event
  (`0x456240(0x34, self)`). `0x4149d0` calls slot 18 from the frame's list build (`0x4026a0`) for each object that
  was in the last list and is not in this one; it calls slot 17 for each one that comes in. The init (`0x462319`)
  clears the flag too.
- **The chatter** `0x4630b0` on `+0x34c`: a count `+0`, a timer `+4`, the object `+8` and the kind `+0xc`. The ctor
  sets it to (0, 0, 0, 1) (`0x463070`). The init calls `0x463090(self, +0x2fb)`, which sets the object and kind and
  zeroes the count and timer. `+0x2fb` is 1 from the ctor (`0x4621f9`). SetTypeInstance gives type 101 `0x463050(0)`,
  so 0 (`0x405546`). Each step:
  - The timer drops by the frame's dt `[0x55a110]`. While it is above 0, nothing happens.
  - At or below 0 with no count left: timer = (rand() / 32767 + 1) × 2, so 2 to 4 s (`0x41fff0`). Count =
    rand() % 3 (`0x41ffc0`).
  - At or below 0 with count left: timer = 0.5 s, and the count goes down by one.
  - Either way it then queues one event at the NPC: 0x35 + rand() % 4 for kind 1, the birds (events 53..56:
    samples 0x17..0x1a), or 0x39 + rand() % 3 for kind 0, the bats (57..59: 0x24..0x26).

  An NPC therefore speaks at its first step. After that come bursts of one to three sounds 0.5 s apart, with 2 to 4 s
  between bursts. The first burst draws three `rand()`s and each sound after it draws one.
- The init's second `rand()`, `+0x364` (`0x462340`), is never read.

In the port, `npc_loop_start` and `npc_chatter` (src/npc.c) run at the end of `npc_tick` (src/view.c), and
`npc_unlisted` plays the part of slot 18 after each `obj_list`. The original steps only listed NPCs, so the viewer
makes their sounds only for NPCs in its last list. Before the first list it makes them for every attached NPC (the
`--time` run ahead has no list). Slot 18 stops the loop of every NPC that is out of the list with its loop on, which
covers the ones started before the first list.

## 6. Init and reset

The init (slot 1, `0x462230`) runs `0x463690`: the parameters' defaults (`0x480e50`), slot 49 (§5: every NPC is put
70 above the world's floor, flying or not), the position kept in `+0x2b8` and the `+0x40` axis in `+0x2c4`, and two
`rand()`s (`0x420010` for `+0x2b4`, `0x41fff0` for `+0x364`). The reset (slot 2, `0x462360`, `0x463730`) puts it back
at `+0x2b8`, snaps the turn controller to face0's heading (`0x480a50`), runs slot 49 again and shows it.

## 7. Checked

`tools/npccmp.py LEVEL` breaks on the original's step `0x462470` and logs each NPC's position, heading, follower
state and `+0x40` axis twice a second; `--view --anim-log` writes the same before each viewer step, and an NPCINIT line
after each init. Since the walks start at different times (the original's first frames are long) and the original's
frames are several ticks long, it compares paths: how far each original sample is from the viewer's track, and how
far ahead the viewer is there.

The original ticks only the objects of the frame's list (`0x402990`), so only NPCs on screen move. Over the first
25 s from the warp: Garden, Level_03, Level_05 and Level_06 step none; Level_01 steps one 9 times; Level_02's 15
NPCs never step; on Level_04 two bats step every frame, standing on their paths at speed 0; on Level_07 and Level_08
six and five walk from 0.14 s. The viewer has no game camera and steps every attached NPC.

- **Level_07**, 10 s: all 6 within 0.04 of the viewer's track (two at speed 1500 restarted by sub-id 45, four at
  400 round their closed paths), the viewer a constant 0.13–0.22 s ahead, the heading within 0.004 (0.15 in the
  sharp turns at 1500).
- **Level_08**, 10 s: all 5 within 0.85. The largest gaps are at the stops: arriving at a point with a wait, the
  leftover of the step carries the NPC on along the next span (the original's frames leave about 0.9 there, the
  viewer's ticks 0.06), and the slow-down within 30 of a stop follows the frame lengths, so the lead there varies
  (0.08–0.52 s).
- **Level_04** with `--speed 200` (both sides set `+0x1c8` before each step): both bats walk their whole path to its
  last point within 0.18 of the viewer's track.
- **The init**: on Level_04, 07 and 08, of the 15 NPCs the original steps before they have a path, 14 are where the
  viewer's init leaves them, position and heading exact (Level_07's slot 1108 lifted from 313.7 to 70 above a floor
  4,300 below it); Level_08's slot 1838 is the exception (§8).
- **The matrix**: on 227 samples the original's `+0x40` is −(cos b, 0, sin b) within 0.0001.
- The player's paths (`tools/movecmp.py --view-only`: Garden, Level_01, 02, 04, 06, 08) and the blend comparisons
  (`tools/blendcmp.py --view-only`: Level_02–04, 07, MG_02) are the same as before; the two init `rand()`s per NPC
  change neither.

**The sounds** (`tools/soundcmp.py LEVEL --objects`: each object's events and the gaps between them, 30 s):

- **Level_07.** The original lists six birds at its first frame (605, 611, 613, 1108, 1110, 1113). Each queues 52
  and one chatter there. After that its bursts are 0.50 or 0.51 s apart, 2.0 to 3.9 s between bursts, from 53..56.
  The viewer's NPCs have the same shape: 52 once, then 0.51 s (its 1/100 s ticks) and 2.0 to 4.0 s. Windowed, the
  same six chatter. The ten others queue their first pair in the ticks before the first list and are stopped at that
  list (SSTOP 52, 0.03 s).
- **Level_01.** The original's first frame lists six NPCs (1822, 1824, 1827, 1937, 1949, 1958). Five queue 52 and a
  chatter, and 1958 only a chatter: it flies at height 0. The original stops all five loops at 0.10 to 0.11 s
  (`0x456240(0x34)` from slot 18), when the NPCs leave its list. The viewer inits all six but they are detached
  before its first tick, so it never steps them (§8).
- The `rand()` stream is shared, so which ids come out depends on how many NPCs each side steps, and on the
  original's frame lengths. Two runs of the original on Level_07 drew different ids. The viewer still steps every
  attached NPC whenever its camera lists it (it has no game camera), and in the run ahead it steps all of them.
- Unchanged: `tools/npccmp.py --view-only` Level_07 (all 6 within 0.04 of the track), `tools/blendcmp.py` Level_02
  (6 of 8), `tools/movecmp.py` Level_02 (954 of 973), facecmp and voicecmp Level_02.

## 8. Open

1. Type 102 (`0x4631a0`, `0x4634c0`, `0x463600`: message 302 sub-id 100 and message 436).
2. The butterfly mode (`+0x2fa`, `0x462c80`, `0x462e10`), which the player's code starts.
3. The list (sub-id 50) and the path kinds 7 and 8; kind 2's object; the second table (kinds 5 and 6).
4. The volumes (`+0x2fc`) and the player's push.
5. Level_08's slot 1838 (flying at height 0 from the messages right after its init) is already on the floor at its
   first step in the original, 70 below the viewer's init; the viewer lifts it at its first step.
6. Level_01's first-frame NPCs (1822 .. 1958): the original steps them once at t = 0, before they leave its list at
   0.10 s. The viewer has them detached before its first tick. Which message detaches them, and when the original
   handles it, is not traced; it is 18 `rand()`s at the level's start.
7. A standing NPC without a path is turned half round from its `.ins` placement after its first step (§5): derived
   from the code, not seen, as the original stepped no such NPC in the captures.
