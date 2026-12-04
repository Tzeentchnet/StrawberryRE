# File format `.gel` (static level geometry, kd-tree, sectors)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). Read by `Strawberry.exe` at `0x413d50` (called from
`LoadLevel` `0x406b20`; the gel object is kept in the global `0x4eb1b8`, which the `.ins` loader also uses for the object
table at `+0x40`). Every read is an `fread` through `0x447160`. Parser: `tools/gelparse.py`. **All 16 files are read
byte-exact to EOF and pass every check WoodyRE runs on Woody's files** (2026-12-03).

The format is Woody Woodpecker's (WoodyRE `docs/FORMAT_GEL.md`, which has the engine side: the kd descent, the
neighbour links, the four collision walks) with three changes: the portal polygons and the per-group portal lists are
gone, the vertex colour is `0x00RRGGBB` and kept as RGB555, and the kd-tree's node count is stored.

```
[1] u32 npoly, u32 nidx, npoly × { u32 n, u32 material, f32 plane[4], u32 idx[n] }
[2] u32 ngroup, ngroup × u32 end
[3] u32 nvert, nvert × { f32 x, y, z, u32 colour }
[4] u32 ncell, ncell × CELL
[5] u32 nnode, nnode × { i32 type, f32 d, i32 child_le, i32 child_gt }
[6] u32 nsect, nsect × CELL
CELL = { u32 np, u32 poly[np], f32 bbox[6], i32 link[6], u32 nn, node[nn] }
```

## 1. Polygons

`gel+0x10` count, `+0x14` pointer array. File record: `u32 n, u32 material, f32 plane[4] (nx, ny, nz, d), n × u32
vertex index`; `nidx` is the sum of `n` and only sizes the allocation. Engine record `0x1c + 4n` bytes: `+0` n, `+4`
frame stamp (set to −1 by `0x4177e0`), `+8` material, `+0xc` plane, `+0x1c` indices.

**All polygons of a level have the same material value** (0 in 6 levels, otherwise one value such as 0x29 or 0x65). In
Woody this field indexed the level's textures. Here the visible geometry, with 13,000 polygons and 40,000 UV triangles
per level, is in the `.ins` models (FORMAT_INS.md §2.4–2.5). So the `.gel` is most likely the collision and
visibility skeleton only. Not yet confirmed from the renderer.

## 2. Groups

`gel+0x30` count, `+0x34` array of 0x1c-byte records. The file holds only each group's exclusive end index into
section 1. The loader sets `+8` = index, `+0xc` = previous end, `+0x10` = end − 1, `+0x18` = a `ngroup`-byte array filled
with 0xFF (the group × group visibility table, which LoadLevel then sets to the identity and the scripts open:
FORMAT_COL_VIS_LIT.md §2.1), and `+0` = −1 (`0x4177d0`). The last end equals `npoly` in every
level, and the ends rise. Woody's per-group portal lists and the portal polygon section do not exist.

## 3. Vertices

`gel+4` count, `+8` positions (12 bytes each), `+0xc` colours as RGB555 u16:
`((c >> 19 & 31) << 10) | ((c >> 11 & 31) << 5) | (c >> 3 & 31)`, so the file colour is `0x00RRGGBB` (Woody's was
R,G,B,0 bytes). 0x7F7F7F (grey) is the most common value, as in Woody. The high byte is **not** 0: it is one value per
level (0x01 in Garden, 0x03 in Level_01, 0x04 in Level_02, 0x00 in Level_03). The loader drops it.

## 4. Leaf cells and 6. sectors — *Woody*

`gel+0x1c` count / `+0x20` pointers (cells), `+0x24` / `+0x28` (sectors). Engine object 0x4c bytes, vtable
`0x4bbe90`, whose first virtual is called after each record. File record: `u32 np, np × u32 polygon` (`+8`/`+0xc`),
`bbox xmin, xmax, ymin, ymax, zmin, zmax` (`+0x28`), `link[6]` for the faces −x, +x, −y, +y, −z, +z (`+0x10`), `u32 nn`,
`nn` 16-byte nodes (`+0x48`, NULL if 0). Link encoding: `INT_MIN` none, `< 0` cell `~link`, `≥ 0` root of a local
subtree whose child indices are relative to the root.

## 5. kd tree

`u32 nnode` (new: Woody did not store the count), then `nnode` 16-byte nodes at `gel+0x18`: `type` (low 16 bits axis,
high 16 bits −1 or the sector index of the subtree rooted here), `d` (test `p[axis] + d <= 0`), the two children
(`≥ 0` node, `< 0` cell `~child`). `nnode = ncell − 1` in every level.

## 7. Checks (`python tools/gelparse.py`, all 16 levels)

- every byte read; vertex and polygon indices in range; group ends rise and the last equals `npoly`;
- kd children in range, `nnode = ncell − 1`, the sector roots are exactly `0..nsect−1`, and the centre of each cell's
  bbox descends into that cell;
- every neighbour link (direct or through a local subtree) leads to a cell or sector whose opposite face touches this
  face, with no cycles and no unused subtree nodes.

Some levels are close copies: `Level_01` and `Level_08` have the same counts (4,926 polygons, 3,944 vertices) but
different contents; `LvlMenu` and `MG_02` have the same polygons; `MG_01` and `MG_06` have the same polygons and
vertices but different cells.

## 8. Open points

1. *Answered:* the world is drawn from the `.sts` ([FORMAT_STS.md](FORMAT_STS.md)), one batch per `.gel` group, and
   the `.std` holds this file's polygons as strips for a debug view that is never loaded. The `.gel` is the collision
   and visibility mesh.
2. The vertex colour's high byte (one value per level).
3. *Answered:* the group × group byte table at group `+0x18` says which groups may be drawn from which floor group;
   the scripts fill it, not the `.vis` (FORMAT_COL_VIS_LIT.md §2.1).
