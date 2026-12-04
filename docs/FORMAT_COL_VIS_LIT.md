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

1. `[0x534cf0]+0x3f0 == 3`: the state in which the key light is not moved (a cutscene or menu mode?).
2. The axes of the view object `0x4efea8` (`+8..+0x28`). Whether the light sits behind the camera, above it and to the
   side depends on whether these are rows or columns. Confirm in Phase 5 with a live dump.
3. Light `kind` (overwritten with 3) and `+0x40` (scaled by 1/128 at `0x42680e`, not in the file): who sets `+0x40`.
4. What the renderer does when `0x4143c0` returns NULL (a viewer over a floor group that has no entry): probably
   frustum culling only, as in Woody's port. To check at the callers of `0x4eb1a4`.
