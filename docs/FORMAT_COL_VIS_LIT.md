# File formats `.col`, `.vis` and `.lit`

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007), compared with Woody Woodpecker (WoodyRE
`docs/FORMAT_TEX_COL_VIS_LIT.md` §2–4; §1 `.tex` is now the `.mat`, [FORMAT_MAT.md](FORMAT_MAT.md)). Parser:
`tools/colvislit.py`. **All 16 levels are read byte-exact to EOF and every check in §4 passes** (2026-12-03).

Summary: `.col` is unchanged. `.vis` has the same records, but one per **sector** instead of one per cell. `.lit` has lost
almost everything: there is one light per level and no face lists, shadow BSPs, probes or per-sector trailer, and the
engine moves that light next to the camera every frame. All values are little-endian `u32`/`f32`. `gel` is the level
geometry object in the global `0x4eb1b8` ([FORMAT_GEL.md](FORMAT_GEL.md)).

## 1. `.col`: object lists per cell (`0x41c560`) — *Woody*

Called by the model loader `0x41e500` after the `.hsm` (`0x41e82e`). It allocates one pool the size of the file
(`[vt+0x18]`, the stream size) at `gel+0x50`, then for each **cell** (`gel+0x1c` count, `gel+0x20` pointers, in file
order):

```
u32 n                → cell+0x40
n × u32 ref          → cell+0x44 (into the pool; NULL when n = 0)
ref = (phase mask << 16) | object index
```

The object index points into the object table `gel+0x40` (§3.3). The high 16 bits are the same **phase mask** as in
Woody: the animation code stores `(1 << round(min(phase, 1) × 15)) << 16` in instance `+0xfc` after each pose
(`0x443cd6`, 15.0 at `0x4bbdf0`), and the collision tests skip a ref when `inst+0xfc & ref & 0xffff0000` is 0
(`0x43858e`, `0x438c3f`, `0x43927d`, `0x4399e2`, `0x43c1f4`, `0x43caf3`). Static props have `0xFFFF`. 747 refs over
the 16 levels have a partial mask (moving objects), most of them in Level_06 (309) and Level_02 (229).

After the file, the same function's caller sets up a 16-entry table at `+8` (all −1) and an array of `gel+0x3c` list
heads at `+0xd8`. This is the dynamic list, filled at run time and not part of the file.

The floor query (`0x4169e0`, [PLAYER_MOVE.md](PLAYER_MOVE.md) §5) reads the refs: each cell it walks down through
asks its objects for their floor (`0x438bd0`), with the ref's phase mask. `col_load` in `src/level/gel.c` reads the
file into `GelCell.ref` (the whole file must be read, to EOF).

| Level | cells | refs | empty cells |
|---|---|---|---|
| Garden | 486 | 1,104 | 161 |
| Level_03 | 5,987 | 24,161 | 1,103 |
| LvlMenu | 81 | 0 | 81 |
| MG_01 / MG_06 | 18 | 532 | 0 |

## 2. `.vis`: visibility per sector (`0x414420`)

Called from `LoadLevel` `0x406b20` with `this = gel`. The record is Woody's, but there is one per **sector**
(`gel+0x24`, Woody: cells). The pointer array goes to `gel+0x2c`, and each record is copied as `{u32 nentry, entries}`
into a block of `8 × (nentry + npair_total) + 4` bytes:

```
gel+0x24 × SECTOR
SECTOR = u32 nentry, u32 npair_total (Σ npair, only used for the allocation),
         nentry × { u32 id, u32 npair, npair × (u32 sector, u32 group) }
```

**Reader `0x4143c0(pos)`** (Woody `0x408210`): `s = 0x414370(pos)` (the kd-tree down to a sector root, FORMAT_GEL.md
§5), `g = 0x416d90(pos, −1)`. `0x416d90` finds the cell of `pos`, then the floor polygon below it (normal `y ≥ 0`, the
point inside the polygon in x/z, walking down through the `−y` links), and returns that polygon's **`.gel` group**
(section 2). It then returns `&npair` of the entry of `s` whose `id == g`, or **NULL** when there is none. Woody fell
back to the first entry here. `g` is also kept at `0x4eb194[slot]`.

`0x4145f0(p0, p1, p2, p3)` (called from `0x402722`) runs this for up to four positions and keeps the lists at
`0x4eb1a4[0..3]`, with the count at `0x4eb1b4`. It also bumps the frame stamps `0x4ec250`, `0x4eb190` and `0x4ec21c`.
So an entry is "what can be seen from this sector while standing on this floor group", and a pair is "draw the polygons
of `group` in `sector`".

The data fits that reading:

- entry ids are `.gel` group indices (all `< ngroup`) and unique within a sector;
- 1–4 entries per sector (Garden: 2 or 4; Level_03: 1 to 4);
- every sector lists itself; in 888 of 923 entries the pair `(own sector, entry id)` is there (the floor group the
  viewer stands on);
- the pair counts per sector go from 1 (MG_04) to 509 (Level_03).

| Level | sectors | entries | pairs | `.gel` groups |
|---|---|---|---|---|
| Garden | 16 | 48 | 2,304 | 22 |
| Level_03 | 181 | 292 | 36,439 | 14 |
| Level_07 | 94 | 111 | 12,321 | 11 |
| MG_04 | 1 | 1 | 1 | 1 |

### 2.1 How the world pass uses it (Phase 5, 2026-12-04)

Ported to C in `src/level/gel.c` and used by `StrawberryRE.exe --view`. `tools/shotcmp.py` checks it against the
original live (§2.2).

**The positions.** Each frame `0x402640` hands `0x4145f0` one position per active viewport (`0x419f10(i)`). The
position is the `+0x30..+0x38` of a camera object: `0x4d6300` when `[0x4da4e8] == i` (`0x40c280`), otherwise
`0x40c070(i)`. That one picks inside the viewport's block `0x4da4f0 + 0x41e8 × i` by the mode at `+0x41e0`: 0 = the
block itself, 2 = `+0x2c18`, else `+0x15d0`. In the shots taken so far this position **is the eye** of the frame's view
matrix.

**`0x416d90(p, −1)`, exactly.** It starts in the kd-tree cell of `p` (`0x414330`). A polygon of the cell's list
qualifies when its `ny ≥ 0`, `dist = n·p + d > 0`, `dist ≤ ny × (p.y − cell ymin) + 0.001`, and `p` lies inside it in
x/z. "Inside" means that for every edge `a → b` (starting with the last vertex → the first),
`(b.x − p.x)(a.z − p.z) − (a.x − p.x)(b.z − p.z) ≥ 0`; every upward polygon of the 16 levels is wound that way. The
**last** qualifying polygon in the list wins. With none, the search goes on in the cell below (link `−y`: a cell, or a
local subtree walked with `0x419bd0`), and `INT_MIN` there gives −1. The polygon's group is the first one whose
`end − 1 ≥ polygon`.

**`0x4147b0` (the visible groups).** Viewport `i` has bit `1 << i`. For each pair of the viewport's entry, the group
`G = pair.group` is kept when **`table_G[floor] != 0`**: `table_G` is the byte array at group `+0x18`, and `floor` is
the viewport's floor group (`0x4eb194[i]`). A kept group not yet stamped this frame is put at the **head** of the list at
`gel+0x38` (link `+0x14`, bits `+4`). One already in the list just gets the bit. The pair's **sector is not used
here**: it only matters in the second half of `0x4147b0`, which collects the dynamic objects of those sectors
(`sector+0x44`) whose own floor group was stamped this frame into the list at `+0x44`. The world pass (`0x40b1ee`,
`0x40b3c6`) then walks `gel+0x38` and takes `group+8` (its index = the `.sts` batch) of every group with the viewport's bit
(`0x4efec4`). That order is the order of `0x4208b0` (FORMAT_STS.md §3). When the entry is NULL, the viewport draws **no
world batch at all**. There is no frustum test on the groups.

**The group × group table.** `0x413d50` fills every byte with 0xFF, and LoadLevel then sets it to the **identity**
(`0x406d13`: a group is seen from itself only). The level scripts open it in their first tick with instance messages
(`0x43a7d0`, the vtable slot-15 handler). Each message goes to instance A with instance B as its argument, and each
instance stands for its `+0x18`, the floor group under its `.ins` position:

| message | function | effect |
|---|---|---|
| 91 | `0x414710(a, b)` | `table_a[b] = table_b[a] = 0` |
| 92 | `0x414750(a, b)` | `table_a[b] = table_b[a] = 1` |
| 95 | `0x414790(a, b)` | `table_b[a] = 1` (group b seen from floor a) |

A message whose instance has no floor group (`+0x18 == −1`) is ignored. The C VM sends all of them in the init and the
first three ticks, with no engine event, as many as the original sends live. Message 91 is never sent:

| | Garden | L01 | L02 | L03 | L04 | L05 | L06 | L07 | L08 | MG_01 | MG_02 | MG_03 | MG_04 | MG_05 | MG_06 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 92 | 101 | 14 | 13 | 11 | 8 | 0 | 0 | 10 | 20 | 1 | 0 | 0 | 0 | 1 | 0 |
| 95 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 11 | 0 | 13 | 0 | 26 | 12 |

On Garden this model (identity, plus the 101 pairs at the instances' floor groups) equals the original's whole 22 × 22
table read live after the first frame. Level_05, Level_06, MG_02 and MG_04 open nothing, so there each floor group draws
only its own group.

**Message 90 [zone, x, kind]** (`0x43b19b`; ported in step 202: `zones_at`, `cull_world` and `zones_list` in `src/view.c`): a
camera zone. Each send puts a record {kind, target, next} at the head of the zone object's list (`[0x4efd80]+0xd8` + 4 × its
slot). Each frame `0x41c150` takes the zones among the `.col` refs of the eye's cell (`0x41c090`: a record, kind 1, volume
nodes; each once), poses each through its slot 3, and those with the eye inside one of their volumes (`0x437cb0`) make their
records count for that frame. Each counting record goes to the head of the list `0x4efc68`:

| kind | target | effect |
|---|---|---|
| 0 | x | listed, when it has a floor group (`0x41c4ea`) |
| 1 | x's floor group | drawn |
| 2 | x's floor group | drawn, with every object standing on it |
| 3 | x | hidden: stamped as listed before the lists are made (`0x41c2a0`) |
| 4 | x's floor group | hidden, the same way |

The target of kinds 1, 2 and 4 is x's floor group when the message comes; without one the message does nothing. Kinds 3 and 4
run before `0x4147b0` (`0x41c2a0`), 0 to 2 after it (`0x41c300`): a shown group goes to the head of `gel+0x38`, a shown object to
the head of `gel+0x44` and through its cull. A group hidden by kind 4 keeps its viewport bit, so its sectors are still walked for
the objects that stand on other groups.

**A listed object is not yet drawn.** Both culls (`0x4357d3`, `0x466494`) drop it unless the group of its `+0x18` has the
viewport's bit, or that of `+0x80` (message 93) is in the frame's list with it. For the objects of `0x4147b0` that always holds;
for kind 0 it is what decides (`Obj.dark`). So MG_05's zone 409 lists 120 to 123, and the two with a message 93 (122, 123) show
from more floor groups. A model with neither mesh nor hull nodes passes without the test (MG_01's and MG_06's 2 to 7).

The scripts send 39: Level_01 3, Level_04 6, MG_01 6, MG_03 5, MG_05 13, MG_06 6. On MG_05 zones 408 and 412 show the room behind
the corridor's door; without them the corridor ended in a hole.

**Checked** (2026-12-21, `out/b202`): the original's eye point was overwritten at `0x402722` with 240 points in and around the 16
zones, one a frame, and the groups, records and list read at `0x402768`; the port looked from the same points at the same VM times.
116 of them are in a zone. The floor group and the entry agree at all 240 and the batches, in order, at the 203 with an entry; the
objects listed at 235. The other 5 come from the original's earlier points (each poses and relinks what it lists): with the
original held at one point from the level's start, 4 points tried, 3 of the 5 among them, gave the port's list. At one of the
points, on a zone's top face, the last bit decides, so the volume test now computes as the exe does, for her volumes too.
In the picture, MG_05 at 35.5 s inside zone 408 has the original's batches, and one NPC less in its list (her place on the track
differs).

Not as the original: at an eye with no `.vis` entry it draws only the groups a zone shows; the viewer draws every batch.

### 2.2 Check

`tools/shotcmp.py --level L` reads the original's state at its screenshot: the position, floor group and entry of the
first active viewport, and the batch list of `gel+0x38` (`orig_L.png.vis`). It then runs `--view --vis-pos` at the same
position (`view_L.png.vis`) and compares floor group, entry and the batch list in order.

2026-12-04, all 15 playable levels at the shot of their start position: **the same floor group, entry and batch list,
in order, on every level**. Most start positions see only 1–3 batches. Garden is the strongest case: 12 of 22 batches,
which the identity table alone would cut to 1 and a table that is all on would raise to 22.

## 3. `.lit`: the light (`0x41f880`)

The light system ctor `0x41f880(this, path, 0x10, 0x400)`, called from `LoadLevel` (`0x406cdb`), with the object in the
global `0x4efda8` (set before the file is opened). Layout:

```
u32 magic             0x20031126 (26-11-2003; Woody 0x20010822). Read into a local, never checked
u32 nlight            → +4
nlight × LIGHT        → +8, records of 0x48 bytes (vector ctor 0x41fc10)
u32 0                 never read (Woody's probe count is at this place)
LIGHT = u32 id        → +0x04   (id & 0xFFFFFF) = object table slot: gel+0x40[slot] = &light (0x41fa19)
        u32 kind      → +0x30   then overwritten with 3 (0x41fa3b)
        f32 pos[3]    → +0x0c
        f32 rgb[3]    → +0x38   0..255
        f32 range     → +0x34   below 1.0 it becomes 10000.0 (0x41fa9f)
```

The loader also sets `+0x18 = 0x416d90(pos, −1)` (the floor group at the position), `+0x1c = −1`, `+0x28 = 0`, `+0x44 = 0`
and `+8 = (0 & ~0x1d) | 2`. A missing file leaves `nlight = 0` and the level still loads. The message
`"Can't load lightsystem : please rebuild lights !!!"` (`0x406cf1`) is only shown when `operator new` fails. After the
file, `+0x18/+0x1c` = `0x10` records of 0x2c bytes, `+0x20/+0x28` = `0x400` pointers, and `+0x2c` = one pointer per
`.gel` polygon. These are run-time tables.

### 3.1 The data

There is no light in LvlMenu or MG_04 (12-byte files). Every other level has **exactly one** light: type byte 1, `kind`
0, white (255, 255, 255), range 0. The position looks like a sun position placed in the editor (e.g. Garden
(−486, 4796, 512)).

### 3.2 What the engine does with it

- At load (`0x406ef0`, right after the ctor) every light's position is set to (100000, 100000, 100000). The range of
  light 0 becomes `√6.75e10` ≈ 259,808 (√3 × 150,000), and every other light's range becomes 0. **So the position and
  range in the file are never used.**
- Every frame (`0x402df0`, from `0x40314a`; skipped when `[0x534cf0]+0x3f0 == 3`) light 0 is placed relative to the
  view object `0x4efea8`. Its position is the view's `+0x38..+0x40` minus 1500 × the axis at `+8/+0x14/+0x20`, plus
  1250 × the axis at `+0xc/+0x18/+0x24`, plus 2000 × the axis at `+0x10/+0x1c/+0x28`. Its range = the distance to the
  player (`this+0x9c`, position at `+0xc`) + 800. This is a key light that follows the camera, so the characters are
  always lit from the same side of the screen.
- *Checked 2026-12-04 against the `c8` of every lit draw in 10 shots:* in the shim's camera axes (right = forward × up,
  the mirrored right of RENDER_STATES.md §7), light 0 = eye + 1500 · right + 1250 · up + 2000 · forward, exactly. So
  the key light sits up, to the right and in front of the camera. On MG_02 it stays at (100000, 100000, 100000) with the
  range of the load, because MG_02 is level index 3 (VM.md §9.1). `--view` places it the same way (`light_place`).
- **Who gets it.** The base tick `0x434950` (vtable slot 3 of every class) runs a query once a frame for objects
  whose `+0x128` has `0x41` (FORMAT_VSH.md §4.4). It takes a record of the ring at `+0x30/+0x34/+0x38` (`0x41f850`:
  16 records of 0x2c bytes, reset by `0x41fe50`) into the object's `+0x130`, with the owner at `+0`, and calls vtable
  slot 0 `0x41fc20(record, pos, radius, max = 4, mask = 3)`. `0x41fc90` fills two lists, for the lights whose
  `kind` has bit 0x1 (`+4..`, count `+0x24`) and bit 0x2 (`+0x14..`, count `+0x28`). A light counts when
  dist(light, pos) < radius + range. The lights are ranked by 1 / (1 + 5 · d² / range²), the largest first, up to 4.
  Light 0's range follows the player, so every mode-5 object within that range plus its own radius gets it. The other
  lights have range 0 and are found only inside an object's own sphere, which never happens at (100000, 100000,
  100000).
- Readers through `0x41fdc0(i)` (light `i`): `0x424ec0`, `0x4252fa` (stores the position and `1/range`), `0x4267ea`
  (position, `+0x40 × 1/128`), `0x4296d3`, `0x429768`, `0x446002`. These are the vertex-shader constant paths
  ([FORMAT_VSH.md](FORMAT_VSH.md) §4, §5) and the CPU lighting paths (Phase 5). `0x41fdd0(id)` finds a light by object id. Its only
  caller, `0x4358d6`, stores the result at instance `+0x12c`.

### 3.3 The object table

The object table `gel+0x40` has `nslots` entries (the first `u32` of the `.ins`). It is filled by the `.ins` instances,
the `.ins` cameras and the `.lit` lights. **On all 16 levels these use every slot exactly once.** The light takes the one
slot the `.ins` leaves out (Garden 58 of 665, Level_08 1 of 2349).

## 4. Checks (`python tools/colvislit.py`, all 16 levels)

- every byte of each file read (`.col` with the `.gel` cell count, `.vis` with the `.gel` sector count, `.lit` including
  the trailing `u32` 0);
- `.col`: every object index `< nslots`, no mask is 0, and no ref appears twice in a cell;
- `.vis`: `npair_total = Σ npair`, sector and group indices in range, entry ids are `.gel` groups and unique per sector;
- `.lit`: the magic is `0x20031126`, the trailer is a single 0, and the light slots are in range;
- the object-table partition of §3.3.

`--dump LEVEL` prints the light, the `.vis` entry/group statistics and the `.col` mask statistics.

## 5. Open points

1. *Answered (§3.2):* `[0x534cf0]+0x3f0` is the level index, and 3 is MG_02, whose key light stays put.
2. *Answered (§3.2):* light 0 = eye + 1500 right + 1250 up + 2000 forward in the camera's axes, checked against the
   shots.
3. Light `kind` (overwritten with 3) and `+0x40` (scaled by 1/128 at `0x42680e`, not in the file): who sets `+0x40`.
4. *Answered (§2.1):* when `0x4143c0` returns NULL the viewport draws no world batch at all, and there is no frustum
   culling of the groups. `--view` draws every batch in that case, so that a free camera off the floor still sees the
   level.
5. Whether a level changes the table later on: no 91/92/95 comes after the first ticks in Garden's live stream or in
   300 ticks of any level's code in the C VM, but those runs have a standing player. The viewer applies only the first
   ticks' messages.
