# The NPCs: birds and bats along their NpcPaths

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe moves the NPCs of types 100 and
101 (the birds and bats; 174 and 94 objects over the 15 levels) along an NpcPath (type 50, 277 objects), as the scripts'
message 302 sets them up. Ported in `src/npc.c`, with the messages and the tick in `src/view.c` (`--view`). Checked
against the original with `tools/npccmp.py` (§7). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The classes

| | vtable | ctor | size | notes |
|---|---|---|---|---|
| types 100, 101 | `0x4bd7dc` (65 slots, base `0x4bd8e0`, the characters' `0x44a…` class) | `0x462100` | 0x404 | the tick `0x463a90` (slot 6), the step `0x462470` (slot 30), the handler `0x4626e0` (slot 15) |
| type 102 | `0x4bb830` (64 slots) | `0x462100` | 0x438 | its own init `0x4631a0`, reset `0x4632b0`, step `0x4634c0` and handler `0x463600`: the whirlwind, ported in step 159 ([WHIRLWIND.md](WHIRLWIND.md)) |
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
| `+0x2fa` | the butterfly mode (slot 63 `0x462c80`, from the wand's conversion `0x455de0`; §5.5) |
| `+0x2fc` | it enters the volumes (sub-id 48; `0x43ced0` at 71 above it, §5.3) |
| `+0x2fd` | it keeps the init's facing (sub-id 49) |
| `+0x300`, `+0x304`, `+0x310` | the butterfly mesh (sub-id 44), its `+0xc` then, and a spread (the init's 100): the butterfly mode's point (§5.5) |
| `+0x368` | the butterfly mode's three butterflies (0x30 bytes each, §5.5) |
| `+0x330`, `+0x344`, `+0x348` | a list of objects (sub-id 50, room for 5), its count and the current one, which the path's kinds 7 and 8 pick up and drop (§5.4) |

## 3. The messages

**302 [npc, sub, a, n]** (`0x4626e0`, jump table `0x462908`, sub-ids 40..50):

| sub | effect |
|---|---|
| 40 [path] | the follower's slot 4 (`0x480570` → `0x481320`) with the path object, then slot 54: the NPC walks it (§4) |
| 41 [n] | height `+0x1d8` = n |
| 42 [n] | speed `+0x1c8` = n |
| 43 [n] | flying = (n == 1) |
| 44 [obj, n] | its butterfly mesh obj (`+0x300`, MocapSbu via `0x435900`), detached, its `+0x128` bits 0x20 and 0x40; `+0x304` = obj's `+0xc`, `+0x310` = n (§5.5) |
| 45 | the path again from its start |
| 46 | the same, when hidden |
| 47, 48, 49 [n] | `+0x2f9`, `+0x2fc`, `+0x2fd` = (n == 1) |
| 50 [obj] | obj (the table's entry as it is then) joins the list `+0x330` (§5.4) |

Other sub-ids go to `0x462900`, which returns: the base class's 302 sub-ids 4..30 in `0x463ef0` (vtable `0x4bd8e0`)
never run, and no script sends them ([GASJET.md](GASJET.md) §10).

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
7. The camera's test (`0x46257e`): the sphere at its position, of twice its radius `+0x1b0`, in the view of the
   camera `[0x4efea8]` (`0x423610`); in view, slot 62, the contact with the players (§5.2); else `+8` &= 0x7f.
8. With `+0x2fc`, the volumes (`0x4625b7`, §5.3). A hide (steps 4, 6) jumps past steps 7 and 8 (`0x462565`). Not
   ported: the shadow (`0x463c40`).

The matrix's second axis is minus the direction of b: a model faces −Y. An NPC with no path and no `+0x2fd` ends
up turned half round from its `.ins` placement after its first step, as the reset turned b to face0's heading. With
`+0x2fd`, b turns half round instead and the axis stays face0. Both are seen on Level_01 (§6.1): after their first
step 1824, 1827 and 1958 have `+0x40` = −face0, and 1937 and 1949 (sub-id 49) have b + π and `+0x40` = face0.

### 5.2 The contact with the player (slot 62, `0x4629f0`)

For each player (the list `[0x5349b4]`, `0x44cab0`), the cylinders' test `0x43c0e0`(a, ra, ha, b, rb, hb, out): a is
the NPC's `+0xc` with its radius (slot 39, `+0x1b0`) and height (slot 40, `+0x1a8`), 25 and 25 on Level_03's five
NPCs; b is her `+0xc` with her radius (her slot 39, `+0x188`, 50) and height (slot 40, `0x478f20`: `+0x190` × `+0x60`,
170), both × 0.8 (`0x4bd29c`). They touch when (a − b)'s xz length is under ra + rb, ha + a.y > b.y and hb + b.y >
a.y (`out`, the xz push of a soft contact, is not read here). Then her slot 36, the hurt, with the hit {the NPC, 0,
her `+0xc` − its `+0xc` normalized (unless under 0), …, kind 0, −1}: kind 0 pushes her back from her facing
([TOOLS.md](TOOLS.md) §6.2), so the direction is not read. The test runs every step of the contact, and the hurt
refuses it while the push or the lock runs. Ported in `src/view.c` `npc_contact`, after the step of an NPC that is not
hidden, behind `cam_sees` (camera 0's holder, as `sphere_seen` without its distance).

`tools/npchurtcmp.py [LEVEL] --set-pos T:X,Y,Z --track` breaks on slot 62, the hurt and after her catch: NPCT lines
(each NPC's radius and height), HURT lines for the hurts that land (kind, object, the hit's direction), and with
`--track` NT lines (each test: the NPC's `+0xc` and hers) and HURTR (the refused calls), on which it runs the port's
test. Level_03, her feet set at (−11195, −1250, −28540) on NPC 408's loop at 17 s, 30 s (2026-12-07): the five
NPCs tested from 17.00 (r = h = 25), 408 hurts her with kind 0 at 18.09 (64.2 apart in xz; 67.9 the tick before)
and its calls go on, refused, to 18.21; the port's test agrees with the original's calls on all 4775 of its tests.
The viewer's 408 hurts her at 20.82 with the push 0.4667 and the lock 0.5667 of the original: its NPCs are out of
phase with the original's, which steps an NPC only while it is listed (§7), so the end-to-end time differs.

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

The chatter's timer drops by `[0x55a110]` (`0x4630b6`), which the walk reads before `0x487a70` stores it: the frame
before's dt (`vip_dt`), as the swarm's and the splat bird's calls; the port gave it the frame's own until step 187.
In the port, `npc_loop_start` and `npc_chatter` (src/npc.c) run at the end of `npc_tick` (src/view.c), and
`npc_unlisted` plays the part of slot 18 after each `obj_list`. The viewer steps only the NPCs of its last list, as
the original does, so only those make sounds. `--time`'s ticks build a list each from the game camera (`tick_list`),
and one before the walk at time 0 (§6.1). Until the camera has a motion (Level_04 and Level_05 until the walk after the
VM's tick at 10) the list is built from (0, 0, 0), camera 0's eye then (step 170): Level_04's has 89 objects and 3
NPCs (358, 364, 366), Level_05's none, since (0, 0, 0) has no `.vis` entry there and `0x4147b0` lists nothing for a
null entry. Slot 18 stops the loop of every NPC that is out of the list with its loop on.

### 5.3 The volumes (`+0x2fc`, `0x43ced0`)

With sub-id 48 [1], the step calls `0x43ced0`(its `+0xc` + (0, 71, 0), −1, itself) (`0x4625b7`; 71 is `0x4bb270`).
It takes the `.gel` cell under the point (`0x414330`). For each of the cell's `.col` refs (`+0x40/+0x44`, `& 0xffff`,
no phase mask) whose object is of kind 1 (`+8 & 0x1f`) and has volume nodes (S`+0x44`), it calls slot 19 `0x437df0`
(point, the NPC). There is no stamp and no dynamic list, unlike the player's `0x43cf50` (FORMAT_INS.md §10). Its one other caller is her
StrawberryBox's tick, at the box's own position ([TOOLS.md](TOOLS.md) §8.4).

Slot 19 is the base class's for every class. It skips a detached owner (`+0x1c` = −1) and refreshes a stale pose
(`+0x64`) through the owner's slot 3. It then takes the test of FORMAT_INS.md §10, and calls `0x449570`(volume, the
NPC's id) and `0x449840`(event, owner's id, volume, NPC's id, 0) at once:

| listed | inside | event |
|---|---|---|
| no | yes | 0x65, the volume enter `0x449950` (callback 101) |
| yes | yes | 0x67, in `0x4499c0` (103) |
| yes | no | 0x66, leave `0x449a20` (102) |

These are `tools/vmtrace.py`'s `volenter` / `volin` / `volleave` (the player's are `pvol…`).

**The pickups' stale matrices.** The pickup classes (types 20, 21, 23, 24, 25, 26) have a stub for slot 3
(`0x402ff0`, `ret 4`). So slot 19 does not pose them: it reads the frame's matrix pool
(`[0x50d174]+0x2c`) at `+0x68` + node − 1 as it finds it. That is the pickup's own pose only when something posed it
earlier in the same frame. Before the NPCs' walk, the only thing that does is the player's volume query (their slot
20 `0x464f40` poses them through the clock `0x4438a0`), which reaches the pickups her own cell lists. Otherwise the
test reads another object's matrices, or the pool's first when `+0x68` is still −1 (never posed). Logged on MG_05
(`tools/mghitcmp.py --npc-vol`): at 0.10 s, seeds 422..430 have `+0x64` = `+0x68` = −1, and slot 19 reads matrix 0,
a scaled matrix at (−13955, 751, −24020). At 15.0 s she has seeds 1475 and 1476 in her cell, they are posed in that
frame, and NPC 431 enters their volumes.

**The port** (`npc_volumes`, `obj_volume`, `player_volumes` in `src/view.c`) walks the same cell's refs. A pickup
that the player's last query did not ask (`Obj.vstamp`, which now follows her cell's refs and the dynamic list as
`0x43cf50` does) counts as outside. NVOL lines in `--anim-log`: `NVOL t enter|leave volume actor`.

**MG_05.** Its slot 431 (type 101, path 432, speed 2000, sub-id 48 [1]) runs ahead of her and opens the obstacles
with its volumes. At 16.14 s (16.13 in the viewer) it enters 0x3000196 (slot 1014's), and the script sends 3 [1013,
0, 1, 150]: slot 1013 (model 37) plays its one animation over 1.5 s and ends with two press nodes on her line. That
is the obstacle she crashes into at 22.88 s (MINIGAME.md §7). Its slot 1022 does the same from 30.69 s.

**Checked** (2026-12-09) against the original's `volenter` / `volleave` lines, one for one by owner, volume and actor:

| level | events | timing |
|---|---|---|
| MG_05, 40 s (431, 1022) | 31 of 31 | −1..+2 ticks |
| Level_07, 60 s (605, 611, 613, 1108, 1110, 1113) | 150 of 150 | 147 within 2 ticks; 1110's three 6..8 early: the original starts it late, after the music's stall (§7) |
| MG_02, 60 s (160, 199) | 11 of 11 | 0..−4 ticks; 160 ahead in that run (§7) |
| Level_01, Level_08 (time 0) | 4 of 4, 1 of 1 | the same ticks |

**The order within a tick** is the order of the NPCs' steps, the walk's over the frame's list
([FORMAT_INS.md](FORMAT_INS.md) §9). Traced on Level_07 (`0x413ab0`, the walk's slot 6 `0x4029b6`): each step
re-cells its NPC (`0x4624eb`), in the list's order, which keeps that order. In the frame that ends with the tick at 10,
the drain re-cells the six through `0x481411` from 1113 down to 605. The next frame's list (built after that, before
its walk) has them the other way round, and they step 613, 611, 605, 1113, 1110, 1108 from then on. The viewer walks
in the list's order since 2026-12-09 (it stepped NPCs in slot order before), and builds the list between her update
and the walk. Its events at 0.10 and 3.38 s now come in the original's order.

Without them the last build had none of these events. Level_07's 1108 and 1110 and MG_02's 160, 198, 199 and 205 now
leave the frame's list after their scripts' volumes (the last build stepped them for the whole 60 s). The original
stops stepping them there too: Level_07's samples end at 4.50 and 3.50 s (`tools/npccmp.py --view-only`: 6 of 6
within 1 unit), and MG_02's mask events at 7.70 and 22.55 s (the viewer's last steps are at 7.69 and 22.53 s). MG_02's
player volume events now match the original's: the leave at 13.10 s, the enter at 17.20 s and the leave at 25.25 s
(viewer: 13.03, 17.19 and 25.10 s), which the last build did not have.

### 5.4 What they carry: type 270 (sub-id 50, the path's kinds 7 and 8)

Type 270 (vtable `0x4bb710` on the base `0x4bbc0c`, 0x188 bytes, SetTypeInstance's `0x405b62`) is an object an NPC
picks up at one point of its path and lets fall at another: 36 of them, carried by 22 type-100 NPCs on Level_01 (at
difficulties 1..4 only: their 1180 mask is 30), 04, 05, 06 and 08. Their fields:

| Offset | Meaning |
|---|---|
| `+0x16c` | the NPC that picked it up |
| `+0x170` | the state: 0 put away, 1 carried, 2 falling, 3 fading out |
| `+0x174` | set by the drop: the fall ends on the floor |
| `+0x178` | a clock |
| `+0x17c` | the fall's speed |

**The list.** Message 302 sub-id 50 [obj] (`0x462888`) stores the table's entry for obj (`[0x4eb1b8]+0x40`, the object
as it is at that moment) at `+0x330` + 4 × `+0x344` and counts it; nothing checks the 5 entries' room (the scripts
give an NPC 3 at most). The init `0x462230` zeroes the count and `+0x348`. Since a 1200 replaces an object by a new
one (SetTypeInstance deletes the old), a list entry sent before its object's 1200 would hold a deleted object; the
scripts send every 1200 at time 0 and the NPCs' 302 sub-id 50 at 0.11 s (traced on Level_08), so the entries are the
type 270 objects.

**The path's kinds 7 and 8** (the follower's table `0x480988`, as it passes the point, §4): kind 7 calls the NPC's
slot 61 `0x463030`, which gives the current entry (`+0x348`) to `0x461d10(npc)`; kind 8 calls slot 60 `0x462ff0`,
which gives it to `0x461d80` and moves `+0x348` on (back to 0 at the count). An empty entry does neither. The
butterfly mode (`0x462c80`, §5.5) also calls slot 60.

**Its init** (slot 1, `0x461cd0`): the base init `0x456800`, `+0x16c` = `+0x170` = 0, detached, `+8` |= 0x20, its
behaviour `+0x98`'s `+4` = 0 (none: the scripts send these no message 122). SetTypeInstance attaches it again after
slot 2 (§1), so it stays where the `.ins` puts it until it is first listed: its tick's state 0 detaches it then.

**The pick-up** `0x461d10(npc)`: `+0x16c` = npc, state 1, then `0x461f90`: the NPC's first marker node with bit 1
(`0x4372c0(1, out, 0)`, the NPC posed again; "pas de tag dans le NPC pour porter un objet : instance %x" without one)
gives its first point as `+0xc`, and the NPC's axes `+0x34..+0x54` become its own (its scale `+0x58` stays); then it
is re-celled there (`0x413ab0(0)`). Then the fade (slot 28 (2), slot 29 (0.95, 1), slot 29 (0, 0)): from 0.95 at once
to 0 at 2 a second. Then its clip 0 looped from now (`0x435d70(this, 1, 0, 0, 0, 0)`), and the behaviour's `+4` = 0.

**The drop** `0x461d80`: state 2, the behaviour's `+4` = 1 and `0x4ae8a0((0, 1, 0))` (none here), `+0x178` = 0.5,
`+0x174` = 1, `+0x17c` = −300 (`0xc3960000`). It falls from where it was last put.

**Its tick** (slot 6, `0x461df0`, the frame's listed objects): the base tick `0x456920` (the fade, with the frame's
own dt `[0x50d174]+0x28`), then by state, with the game's dt `[0x55a110]` (the frame before's here):

- 0: detached (`0x413b10`);
- 1: `0x461f90` again (it follows the NPC's marker);
- 2: `+0x17c` −= dt × 2000 (`0x4bb268`), y += `+0x17c` × dt. With `+0x174`: its `+8` bit 0x40 set for the floor
  query `0x4169e0(+0xc, −1)` (so the query skips it) and put back after; once y − `[0x4ec1f8]` < 100 (`0x4bb258`), the
  splash `0x490350((x, [0x4ec1f8] + 35, z), 1, 0)` (`0x4bd4a8`; [PARTICLE.md](PARTICLE.md) §31: 20 drops and a flash
  of 74, 75, 76, 121 rand()), sound 0x1b 3D at its `+0xc` (`0x45ef80(0x1b, this, 600, 0x3f4ccccc, 1, +0xc)`), state
  0 and detached. Without `+0x174` (never: the drop sets it), `+0x178` −= dt, and at 0 state 3, `+0x178` = 0.5 and the
  fade out at 2 (slots 28 (2), 29 (1, 0));
- 3: `+0x178` −= dt; at 0 state 0 and detached.

So the NPC flies its loop, picks the object up at one point and lets it fall at another, where it lands with a
splash and sound 0x1b and is put away until the next pick-up point.

**The NPC's clock.** The place the object takes is the NPC's mocap at that moment, so it depends on the clock of an NPC
that was out of the list for a while. The original runs an object's clock (slot 3, `0x4438a0`) from the walk `0x402990`,
so only for listed objects, and the NPC's controller from its step: an NPC off the list keeps its clock where it was
(`+0x64` = −1 before its first run). Its first run after the gap carries the time since by one pass: on Level_08, NPC
2041's first clock at 12.44 s takes its clip 1000's start from 11.597 to 12.197 s (a carried pass, FORMAT_ANI.md §3.4).
Since step 156 the port skips an unlisted NPC's request, controller, clock and events (`class_tick`); before, it ran
them every tick and its clip's start was 12.6 s against the original's 12.725.

**The port** (step 156): `npc_list_add`, the follower's `NpcCarry` (`src/npc.c`); `carry_init`, `carry_place`,
`carry_pick`, `carry_drop`, `npc_carry`, `carry_tick` and `clear_step` (`src/view.c`, `Obj.cr`), the splash through
`part_splash`. `--anim-log`: `CARRY t slot pick npc=N` / `drop`, `CARRYF t slot pick|tick|fall state= p= vy= clock=
clear= ax=` (raw words) and `CARRYSPLASH t slot fy= at= seed=before,after`.

**Checked** with `out/b156/ctr.py LEVEL S DIR [--setpos T:X,Y,Z] [--shot T]` (the list's stores, SetTypeInstance's
replacements, the follower's kinds 7 and 8, the pick-up and drop, `0x461f90`'s marker and the NPC's axes and clock, the
tick's words in and out, the floor, the sound, and step 154's splash lines) and `out/b156/cmp.py ORIG VIEW` on the
port's `--vm-frames` run. Level_08, her set at (−9324, 1000, 16482) at 2 s, 30 s: NPCs 2037 and 2041 drop, pick up and
splash at the original's ticks (15 pick-ups, 17 drops, 13 splashes); all 1,215 ticks of their objects (position, axes,
fall, clock, fade) and the 13 splash points bit-exact, and the splashes' 273 billboards, 9,524 drop and 113 flash
updates through step 154's check. A second fresh run (15 s): 205 of 205. Without the clock's fix the points were up to
10 units off (the NPC's pose).

### 5.5 The butterfly mode (`+0x2fa`)

Every NPC is in the wand's table from its init (`0x462230` → `0x455b20(self, 0, 0)`, [TOOLS.md](TOOLS.md) §9.1), with
no replacement, so tool 3 converts one by the direct use: the spark flies and its end calls `0x455de0`, which gives a
type 100 or 101 (class word 2 | 0x60) slot 63 and sound `0x58`. Each of the 8 story levels gives its NPCs a butterfly
mesh by message 302 sub-id 44 (14 to 51 sends a level; n is 200 in 195 of the 242, else 100 to 500).

**Slot 63** `0x462c80`: "pas de mesh de papillon associé %x" without a mesh (`+0x300` = 0); the fade snapped to 1
(slot 29 (1, 1)), the controller `+0x32c`'s slot 6, `+0x2fa` = 1, its clip's speed 0 (`0x434930(0)`: `+0xc4` = `+0xc8`
= 0), `+0xd4` = 0 and `+0xd8`..`+0xe0` = −1. Then three butterflies at `+0x368` (FlutterBug's layout, as tool 4's and
type 302's, [TOOLS.md](TOOLS.md) §10.6): a heading (rand() × 2 − 1 in x, then z, normalized), timer 0, size rand() × 30
+ 40, picture 73 (`[0x50ba1c]` + 0x58f8), and at the NPC's `+0xc` + rand() × 100 − 50 on each axis: 6 rand() each.
Last slot 60 (`0x462ff0`): the list's current object is let go (§5.4) and the next one is current.

**The step** `0x462470` in the mode calls `0x462e10` instead of the follower, the turn, the cell, the contact and the
volumes: the fade snapped to 1 again, then for each butterfly, with the game's dt of the frame before (`[0x55a110]`):
timer − dt; at or below 0 a new target `+0x304` ± `+0x310` on each axis (`((n + n) × rand() + c) − n`) and timer =
(rand() × 1.5 + timer) + 1; the heading turned toward the target by 2 dt (`0x447560`), 300 a second along it, the height
closing on the target's by dt; then its wings `0x48ad70` (list 4, grey `0xff808080`, the game clock × 5). At the step's
end (`0x4625fb`) a loop still on stops (`0x456240(0x34)`) and the chatter `0x4630b0` does not run; the request
`0x462940` returns at once. The NPC stays attached: it is in the frame's list, posed, and drawn at alpha 0.

**The reset** `0x462360` (the level's start and her start again, §6) ends the mode: `+0x2fa` = 0, and its wand entry's
`+0xd` = 0, so the wand finds it again once it is shown.

**The draw.** The NPCs are cartoon objects (`+0x128` bit 0x20). The port drew a faded cartoon object whole (CARTOON_A,
[FADE.md](FADE.md) §4); at alpha 0 the original shows nothing, so the port draws no pack of a cartoon object at alpha 0.
Its pose and shadow are left as they were.

**The port** (step 167): `flutter_npc_start`, `flutter_npc_fly` (`src/flutter.c`); `Npc.bfly`, `mesh`, `mesh_pos`,
`spread`, `bug` (`src/npc.h`); `wh_npc_convert`, the mode's branch of `npc_tick`, the reset's entry flag in
`npc_reset_all` and the wings into `g_areaq` (`src/view.c`). `--anim-log`: `NPCBFLY t slot seed= mesh= spread= at=`
at the conversion, `NPCBF t slot seed= pos off timer` (the first butterfly) at each step.

**Checked** with `out/b167/btr.py LEVEL S DIR --keys "..." --setpos T:X,Y,Z [--shot T]` (slot 63 in and out, `0x462e10`
in and out as raw words, the wings' arguments, the conversion, the resets, slot 60, the sounds) and `out/b167/mk.py
TRACE > in.txt; out/b167/chk.exe < in.txt` (the port's functions with MSVC's rand() seeded from the trace). Level_07,
"3:NEXT 7:USE 9:USE", her set at (11800, −150, 200) at 5 s: the first use converts object 1305 (7.26 s), the second NPC
611 at 9.32 s (the port 9.34): mesh 610, its point (11584.3, −60.1, −215.3), spread 500, picture 73, sound `0x58`, the
loop stopped at its next step. Slot 63 (1 of 1) and all 412 steps bit-exact, seeds included. The shot at 10.5 s (the
original's camera): neither shows the NPC; before the draw's change the port showed it whole where it stopped.

## 6. Init and reset

The init (slot 1, `0x462230`) runs `0x463690`: the parameters' defaults (`0x480e50`), slot 49 (§5: every NPC is put
70 above the world's floor, flying or not), the position kept in `+0x2b8` and the `+0x40` axis in `+0x2c4`, and two
`rand()`s (`0x420010` for `+0x2b4`, `0x41fff0` for `+0x364`). The reset (slot 2, `0x462360`, `0x463730`) puts it back
at `+0x2b8`, snaps the turn controller to face0's heading (`0x480a50`), runs slot 49 again and shows it; it also
ends the butterfly mode (§5.5).

### 6.1 The level's start

`App::EnterLevel` (`0x406760`) loads the level in this order (traced on Level_01 with `0x447880`, `0x44a7fe`,
`0x462470`, `0x4638f0` and `0x463910` logged):

1. `MainLoad` (`0x406e30`): the init rounds, where message 1200 runs each NPC's init and reset (SetTypeInstance
   `0x404ea0` detaches the object at `0x4061c9`, then slot 1 and slot 2 attach and show it), and then one
   `Game::VMFrame` (`0x406ecf` → `0x402600`): a tick at time 0, which sends nothing on Level_01.
2. The player's init (`0x406f40` → `0x44b6a0`).
3. **The reset-all** `0x44a7e0`: slot 2 of every object in the VM's table (`0x533b88`, count `[0x53498c]`) whose
   class kind (slot 8, `& 0x1f`) is 2. On Level_01 and Level_07 those are the NPCs (vtable `0x4bd7dc`, `0x462360`)
   and type 102 (`0x4632b0`). The reset takes the height that the init's messages have set by then, so an NPC
   flying at height 0 comes down to the floor (Level_01's 1958 at 7.5, not 77.5). It also attaches and shows every
   NPC, including the ones that the init's messages hid (`0x46379a`, `0x463910`).
4. The level's "confirm" screen. Its frames run the walk `0x402990` and the list build `0x4026a0`, but they step
   no NPC and do not tick the VM (why they step none is not traced).
5. The first frame after it: the objects' walk (`0x402990`) at time 0 steps the listed NPCs, then the VM ticks at
   time 0 again. This is the tick where the volumes fire (CAMERA.md §2).
6. The next frame is long. The walk at time 0.10 steps them again, and the VM's tick at 10 runs the threads behind
   `DELAY 1`. On Level_01 those threads give 1937, 1949 and 1958 their paths and then detach them (1180 [obj, 30],
   the difficulty's mask), and hide 1822, 1824 and 1827 (30 [obj, 0]).

Under page 0x20 (every story level and MG_02..MG_05) the "confirm" screen's frames are the page's, and step 5 is the
frame that closes it: the load's frame and the page's frames call the NPCs' slot 6 but step none (`[0x545160]`), the
closing frame's walk steps them first (their chatter, §5.1), then its VMFrame ticks at 0 (out/b188/py/ftr.py:
Level_04's 358, 364, 366 and Level_07's six step twice before the tick at 10). Since step 188 the viewer's walk at
time 0 before its first tick is for the levels without the page; under it the first step is tick 9's, the closing
frame (with `--vm-frames` `frame_x`'s, VM.md §5).

The viewer does the same: `npc_reset_all` (src/view.c) after `player_begin`, and an NPC walk at time 0 before its
first tick (`script_run`, `class_tick(w, 0, 1)`). Each later viewer tick runs the VM at t, then the walk at t, which
pairs them as the original's frames do (the walk, then the tick that sets the time to the next value). The viewer has
no second walk before the tick at 10, since its ticks are 1/100 s apart. It also leaves out MainLoad's own tick
(step 1).

**The tracer's heap.** The step hides an NPC with `+0x2f9` once its follower's `+0x19` is set (§5, item 4). Neither
the follower's ctor (`0x4803e0`, `0x481300`, `0x481070`) nor anything else before a path sets `+0x19`. Started under
a debugger, Windows' heap fills new blocks with `0xbaadf00d`, so `+0x19` is `0xf0` and 1822, 1824 and 1827 hid
themselves at their first step. Run normally (`_NO_DEBUG_HEAP=1`), the bytes were 0 for those three (and 0xff for
1958), and the threads in step 6 hid them. `tools/vmtrace.py` now starts the game with `_NO_DEBUG_HEAP=1`
(`--debug-heap` keeps the old behaviour). The viewer reads that byte as 0: `npc_step` hides an NPC only once its path
has gone round.

## 7. Checked

`tools/npccmp.py LEVEL` breaks on the original's step `0x462470` and logs each NPC's position, heading, follower
state and `+0x40` axis twice a second; `--view --anim-log` writes the same before each viewer step, and an NPCINIT line
after each init. Since the walks start at different times (the original's first frames are long) and the original's
frames are several ticks long, it compares paths: how far each original sample is from the viewer's track, and how
far ahead the viewer is there.

The original ticks only the objects of the frame's list (`0x402990`), so only NPCs on screen move. Over the first
25 s from the warp: Garden, Level_03, Level_05 and Level_06 step none; Level_01 steps one 9 times; Level_02's 15
NPCs never step; on Level_04 two bats step every frame, standing on their paths at speed 0; on Level_07 and Level_08
six and five walk from 0.14 s. The viewer steps only the NPCs of its list, from the game camera (in `--time`'s ticks
too, 2026-12-09). Over 60 s it steps none on Garden, Level_02, Level_03 and Level_06, Level_01's six only at time 0,
Level_04's two bats (157, 167) every tick, Level_07's six (605, 611, 613, 1108, 1110, 1113) and Level_08's five (993,
1004, 1006, 1937, 1946) every tick. Before Level_04's camera has a motion it steps 358, 364 and 366 at time 0 and at
the first walk at 0.10, as the original (`out/b170/py/ltr.py`; until step 170 it stepped all 31 there).

- **Level_07**, 10 s: all 6 within 0.04 of the viewer's track (two at speed 1500 restarted by sub-id 45, four at
  400 round their closed paths), the viewer a constant 0.13–0.22 s ahead, the heading within 0.004 (0.15 in the
  sharp turns at 1500).
- **Level_07, every step** (2026-12-09, `--every 0.01`, 5 s; since the first frame of step 92): 605, 611, 613,
  1108 and 1113 within 0.00..+0.01 s. 1110 (restarted at speed 2000 by 302 sub-ids 42 and 45, which its thread
  sends at 60) stands at its path's start with speed 0 until then. The original's thread sent them at the tick at
  66: the frame after the tick at 59 lasted 0.065 s, the start of the level's music (SOUND.md §5), so the VM's next
  tick came at 66. Its walk is then the viewer's, step for step (+0.06..+0.08 s from 66 − 60; within 0.05 of the
  track). All ten saved Level_07 traces have that long frame after 58 or 59 (0.065 to 0.11 s), so 1110's lead of
  0.06 to 0.10 s is the original's stall, which the viewer does not have. The walk `0x4805a0` was checked against
  `follow` (src/npc.c) instruction by instruction: the slow-down, the 700/s ramp, the samples and the carry match.
  With `--stalls` (the run's gaps replayed, VM.md §5; 2026-12-09) a fresh 4 s run puts 1110 at +0.00..+0.01 s (+0.05
  ..+0.06 without), and the saved run's at +0.01 s (+0.09..+0.10); the others' largest gaps grow at the long frames
  (0.10 → 0.37 off the track at 0.15 and 0.59 s, the heading's turn over one long step).
- **MG_02**, 30 s, every step: 160, 198 and 205 within 0.00..+0.01 s, 199 −0.02..−0.01 s. The 0.04 s lead of 160
  in an earlier run was a stall of that run.
- **Level_08**, 10 s: all 5 within 0.85. The largest gaps are at the stops: arriving at a point with a wait, the
  leftover of the step carries the NPC on along the next span (the original's frames leave about 0.9 there, the
  viewer's ticks 0.06), and the slow-down within 30 of a stop follows the frame lengths, so the lead there varies
  (0.08–0.52 s).
- **Level_04** with `--speed 200` (both sides set `+0x1c8` before each step): both bats walk their whole path to its
  last point within 0.18 of the viewer's track.
- **The init**: on Level_04, 07 and 08, of the 15 NPCs the original steps before they have a path, 14 are where the
  viewer's init leaves them, position and heading exact (Level_07's slot 1108 lifted from 313.7 to 70 above a floor
  4,300 below it). The 15th, Level_08's slot 1838, flies at height 0. The reset-all (§6.1) puts it on the floor, and
  since then the six NPCs that Level_01, Level_07 and Level_08 each step before a path are all exact (2026-12-06).
- **The matrix**: on 227 samples the original's `+0x40` is −(cos b, 0, sin b) within 0.0001.
- **Every step in float** (2026-12-12, step 108). npccmp writes an NPCX line at every step on both sides (the viewer
  with `--npc-log`): the position, the follower's point, sample, speed, wait and `+0x19`, the turn controller's two
  angles, targets and velocities, and the frame's dt `+0x2ac`, at nine digits. With `--frames` it pairs them by NPC,
  VM time and step. The step's arithmetic is the x87's at 24 bits: `src/npc.c` computes in float in the original's
  order (the heading's differences before `fpatan`, the turn's distance and sign, the slow-down, the 700/s cap, the
  samples, the look point 100 ahead, the lift, the chatter's draw), with `fpatan`, `fsin` and `fcos` in double until
  the next operation. On fresh runs every field of every step equals the original's: Level_07 4,781 of 4,781 steps
  (six NPCs), Level_08 6,305 of 6,305 (five), Level_04 2,924 of 2,924 (the two bats), MG_02 1,309 of 1,309 (four),
  MG_05 3,374 of 3,374 (two). With the doubles before, 0 to 62 % of the steps were equal, the headings up to 1.5e-4
  off. A snapped turn (`0x480b80`) does not write `+0x294`, so the original keeps what was there; npccmp compares it
  only while either side turns.
- The player's paths (`tools/movecmp.py --view-only`: Garden, Level_01, 02, 04, 06, 08) and the blend comparisons
  (`tools/blendcmp.py --view-only`: Level_02–04, 07, MG_02) are the same as before; the two init `rand()`s per NPC
  change neither.

**The sounds** (`tools/soundcmp.py LEVEL --objects`: each object's events and the gaps between them, 30 s):

- **Level_07.** The original lists six birds at its first frame (605, 611, 613, 1108, 1110, 1113). Each queues 52
  and one chatter there. After that its bursts are 0.50 or 0.51 s apart, 2.0 to 3.9 s between bursts, from 53..56.
  The viewer's NPCs have the same shape: 52 once, then 0.51 s (its 1/100 s ticks) and 2.0 to 4.0 s. Windowed, the
  same six chatter. The ten others queued their first pair in the ticks before the first list and were stopped at
  that list (SSTOP 52, 0.03 s); since the run ahead builds its lists (2026-12-09) they make no sound.
- **Level_01.** The original's first frame lists six NPCs (1822, 1824, 1827, 1937, 1949, 1958). Five queue 52 and a
  chatter, and 1958 only a chatter: it flies at height 0. The original stops all five loops at 0.10 to 0.11 s
  (`0x456240(0x34)` from slot 18), when the NPCs leave its list. Since its walk at time 0 (§6.1), the viewer steps
  all six there too, and their sounds and `rand()`s come at the level's start as in the original. soundcmp Level_01
  gives 71 of 90 lines the same (66 before), Level_07 168 of 197 (165).
- The `rand()` stream is shared, so which ids come out depends on how many NPCs each side steps, and on the
  original's frame lengths. Two runs of the original on Level_07 drew different ids. The viewer steps the NPCs of
  its list (in the run ahead too, since 2026-12-09).
- Unchanged: `tools/npccmp.py --view-only` Level_07 (all 6 within 0.04 of the track), `tools/blendcmp.py` Level_02
  (6 of 8), `tools/movecmp.py` Level_02 (954 of 973), facecmp and voicecmp Level_02.

## 8. Open

1. ~~Type 102 (`0x4631a0`, `0x4634c0`, `0x463600`: message 302 sub-id 100 and message 436).~~ Ported 2026-12-15
   ([WHIRLWIND.md](WHIRLWIND.md)). ~~Before the port's first list the viewer stepped every attached NPC~~ (step
   170: the list from camera 0's eye (0, 0, 0) until its first motion, §5.2). ~~Left: Level_04's object 896~~: an `.ins`
   camera, which the port keeps out of its lists (step 171, [FORMAT_INS.md](FORMAT_INS.md) §9.1).
2. ~~The butterfly mode (`+0x2fa`, `0x462c80`, `0x462e10`).~~ Ported 2026-12-15 (§5.5).
3. ~~The list (sub-id 50) and the path kinds 7 and 8~~ (ported 2026-12-14, §5.4); kind 2's object; the second
   table (kinds 5 and 6).
4. ~~The volumes (`+0x2fc`).~~ Ported 2026-12-09 (§5.3).
5. Why the "confirm" screen's walks step no NPC (§6.1, step 4); MainLoad's own tick at time 0, quiet on Level_01,
   is not run by the viewer.
6. The follower's `+0x19` before a path is whatever the heap left (§6.1): an NPC with sub-id 47 and no path hides at
   its first step when that byte is not 0. The viewer takes it as 0.
