# File formats `.sts` and `.std` (static world render meshes)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). New in Strawberry. Woody drew the world straight from the `.gel`
polygons. Here the `.gel` is the collision and visibility mesh, and the world is drawn from the `.sts`: textured,
vertex-coloured triangle strips, one batch per `.gel` group. The `.std` has the same format and holds the `.gel` mesh
itself. The game never loads it. Parser: `tools/stsparse.py`. **All 32 files (16 `.sts` + 16 `.std`) are read
byte-exact to EOF, and every check in §4 passes** (2026-12-03).

## 1. Loader `0x4200c0(this, path, use_std)`

Called once, from `LoadLevel` (`0x406c95`), with `use_std = 0`. So only the `.sts` is read. The 0x18-byte object is kept
in the global `0x4efe8c` and in `App+0x74/+0x7c`. `App+0x80` is a second slot that is always 0 (§3). Object fields:
`+4` use_std, `+8` nbatch, `+0xc` batch records (0x18 bytes), `+0x10` = 0, and `+0x14` = 0.1 (the fade, §3).

```
u32 nbatch
u32 size                                   the file size; read, not checked
nbatch × { u32 nsub, u32 nstrip, u32 nidx, u32 offset }
                                           nsub → batch+0x10; the other three are read and dropped:
                                           Σ strips, Σ strip indices, the batch's file offset
nbatch × nsub × SUB                        batch after batch
SUB = u32 nstrip
      u32 material                         → sub+0, an index into the .mat table (0x50c584)
      u32 nidx                             Σ strip lengths (size of a temporary buffer)
      u32 nvert                            → sub+4
      nvert × f32[3] position
      nvert × f32[2] uv
      nvert × u32   colour
      nstrip × { u32 n, n × u32 index }    indices local to the sub
```

Per batch the loader builds one vertex buffer (FVF `0x142` = XYZ | DIFFUSE | TEX1, 24 bytes: position, colour, uv,
managed) and one 16-bit index buffer (`D3DFMT_INDEX16`). The batch record holds `+0` VB, `+4` IB, `+8` the triangle
count and `+0xc` the vertex count. Each strip of `n` indices becomes `n − 2` triangles with alternating winding
(`0x4205d6`): `(s[k], s[k+1], s[k+2])` for even `k` and `(s[k+2], s[k+1], s[k])` for odd `k`. The sub record (0x24
bytes) gets `+8` = its triangle count. `+0xc` is always 0.

**Colour.** The file word `c` becomes the D3DCOLOR `((c + 0xff) << 24) | (c >> 8)`. So the file holds R, G, B in its
three high bytes, and its low byte is alpha − 1. All the data has 0 there, which gives alpha 0xFF. These are baked
vertex lights, e.g. Garden `0x40586600` = RGB (0x40, 0x58, 0x66).

**`use_std` ≠ 0** (never in the shipped game): the `.std` is loaded instead, and every vertex colour is replaced by a
colour made from the position: `0xFF000000 | ((x·¼) mod 200 + 55) << 16 | ((y·½) mod 200 + 55) << 8 | ((z·¼) mod 200 + 55)`.
The draw pass (§3) binds no texture. This is a debug view of the collision mesh.

## 2. The data

| Level | batches = `.gel` groups | `.sts` subs | `.sts` vertices | `.sts` triangles | `.std` triangles = `.gel` polygons |
|---|---|---|---|---|---|
| Garden | 22 | 240 | 24,963 | 28,718 | 2,230 |
| Level_03 | 14 | 154 | 198,486 | 139,506 | 28,399 |
| Level_06 | 11 | 425 | 228,796 | 161,139 | 9,451 |
| MG_05 | 28 | 641 | 174,703 | 123,793 | 572 |
| MG_01 / MG_06 | 13 | 13 | 229 | 120 | 120 |

- **The `.std` is the `.gel`**: one sub per batch, and each batch has exactly the triangle count of that `.gel`
  group's polygons, on all 16 levels. Its single material is the one value every `.gel` polygon of the level shares
  (FORMAT_GEL.md).
- In the `.sts`, the subs of a batch are sorted by material with one sub per material. The material ids are low
  (≤ 101): the world materials come first in the `.mat`.
- In MG_01 and MG_06 the two files are identical: these two mini-games have no separate render mesh.

## 3. Drawing (`0x4208b0(count, batch list, opaque, blended)`)

Callers: `0x40b25d`/`0x40b27d` (with `App+0x7c` and `App+0x80`, skipped when `App+0x190 & 0x40`) and `0x424166`. The
batch list is the `.gel` groups to draw: the ones the `.vis` entry of the camera's sector and floor group names and
the scripts' group table lets through, in the order of the list at `gel+0x38`
([FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §2.1). Per batch it sets the VB, then for each sub with triangles:

- material `m = 0x50c584[sub.material]`. It skips blend modes 1 and 2 and the backdrop (`mode & 0x100`), and turns
  `D3DRS_ALPHATESTENABLE` on only for mode 3 ([FORMAT_MAT.md](FORMAT_MAT.md)). The texture is the material's current
  frame (`0x431a80`), or none when `use_std`;
- `DrawIndexedPrimitive(TRIANGLELIST, BaseVertexIndex = the vertices of the batch's earlier subs, 0, sub.nvert,
  startIndex = the indices of the earlier subs, sub.ntri)`. So indices stay local to their sub.

The blended subs (modes 1/2) are drawn after that by `0x420c20` when `blended` is set. When the object's `+0x10` is
non-zero, the whole pass becomes a fade: alpha blend `BLENDFACTOR/ONE` with the factor `+0x14 × 255` as grey, no
culling and no z-write. Nothing has been seen setting it yet.

Render states set at the start: `ZWRITEENABLE` 1, sampler 0 `ADDRESSU/V = WRAP`, `DEPTHBIAS` and
`SLOPESCALEDEPTHBIAS` 0. At the end,
when there was at least one batch: alpha test and blending off, `CULLMODE` CCW, `ZWRITE` on.

## 4. Checks (`python tools/stsparse.py`, all 32 files)

- every byte read; the size field = the file size; each header `offset` = where its batch starts;
- header `nstrip` and `nidx` = the totals of the batch's subs; `nidx` of each sub = Σ strip lengths;
- every strip has ≥ 3 indices, all `< nvert`;
- the sub materials of a batch are unique and ascending, and `< nmat` of the level's `.mat`;
- the batch count = the `.gel` group count; for the `.std`, one sub per batch with the `.gel` group's triangle count.

`--dump FILE` prints one line per batch and sub.

## 5. Open points

1. What sets the fade (`+0x10`).
2. Whether the `.std` mode is reachable at all (a cheat or debug key that reloads with `use_std = 1`). The `App+0x80`
   slot suggests that both meshes could once be drawn together.
3. Whether the UVs need the material's frame or layer transform (FORMAT_MAT.md `a`/`b`/`c`) or are used as stored.
   A Blender import (Phase 4, `export_gltf.py`) will show it.
