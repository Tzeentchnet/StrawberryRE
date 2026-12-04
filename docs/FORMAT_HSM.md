# File format `.hsm` (hardware-skinned meshes, one per `.ins` model)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). New in this game: Woody Woodpecker has no `.hsm`. The name is
"msh" backwards, and the chunk tags are FourCCs compared as little-endian u32s, so they read backwards on disk (`MSH1`
is the bytes `31 4d 53 48`, "1MSH"). Read by `Strawberry.exe` at `0x41eae0` (file header) and `0x41eea0` (one object per model), called
from the level geometry constructor `0x41e500` right after the `.ins` (FORMAT_INS.md §1). Parser: `tools/hsmparse.py`.
**All 16 files are read byte-exact to EOF, and every check in §6 passes** (2026-12-03).

The `.hsm` holds the same models as the `.ins`, already converted for the GPU: D3D9 vertex and index buffers, cut into
batches of at most 16 bones for vertex-shader skinning. The `.ins` keeps the CPU (software) path.

## 1. When it is read

`Renderer+0x494` ("use `.hsm`") is set to 1 by `Renderer::Renderer` (`0x419f20`). `Renderer::Init` (`0x419ff0`) sets
`Renderer+0x29` when `D3DCAPS9.VertexShaderVersion >= vs_1_1` (`0xfffe0101`). When the level loads (`0x41e416`, and
the same test at `0x41d84f`):

- `+0x494` set, `+0x29` clear: `0x419f90` clears `+0x494` for good, so the software path is used;
- both set and `<lvl>.hsm` exists (`0x447260`): the `.ins` keeps only its UV groups with `keep ≠ 0`
  (FORMAT_INS.md §2.5), and the `.hsm` is read for each model `i` with `0x41eea0(model[i], stream, i)`.

A return of −1 (end tag) stops the loop quietly; any other non-zero return logs `"%s file corrupted"` and stops it.

## 2. Layout

```
'BML1' 8, u32 nobjects, u32 version
nobjects × OBJECT                         in model order
'EML1' u32                                the end tag is the last read; its size is 0x0040ebbd in every file
OBJECT = 'SKIP' 0, u32 id
       | 'MSH1' 28, u32 id, nvert, nvstream, ntri, nistream, npack, max_palette,
                (nvstream + nistream) × STREAM,
                npack × PACK
STREAM = 'STR1' 16 + n, u32 type, u32 not_native, u32 format, u32 components, n bytes
PACK   = 'PCK1' 28 + 4k, u32 field4, material, first_vertex, nvertex, first_tri, ntri, k, k × u32 node
```

Every chunk is `u32 tag, u32 size`. For `STR1` the size counts the four u32s after it. Unknown chunks after the packs
are skipped (`size − 16` bytes, `0x41f480`) until the next `MSH1`/`SKIP`/`EML1`. None are in the data.

- `nobjects` equals the `.ins` model count in all 16 levels. The loader only checks that it is non-zero. `version` is
  0x8f (Garden, LvlMenu, MG_01, MG_06) or 0x99 (the others). It is read and not used.
- Object `id` = model index. `0x41eea0` logs `"Object ID is bad : %d != %d"` otherwise. It reads the **next** object's
  header and id at the end of each call, so each call starts with the header already read (`0x4efd88` id,
  `0x4efd8c` tag, `0x4efd90` size).
- `SKIP`: the model has no `.hsm` mesh. There are 64 over the 16 levels (22 of them in MG_02): 44 models with no UV
  groups at all (volume, marker and collision-only models) and 20 one-group models whose only group has material
  `0xFFFFFFFF`, "no material" (FORMAT_MAT.md §4): invisible meshes.

## 3. Mesh object (`model+0x6c`, the 0xa4-byte object of ctor `0x41eab0`)

| Header field | Engine | Meaning |
|---|---|---|
| `nvert` | `+0xc` | vertices of every vertex stream |
| `nvstream` | | vertex streams (6 in every mesh) |
| `ntri` | `+0x60` | triangles of the index stream |
| `nistream` | | index streams (1 in every mesh) |
| `npack` | `+0x7c` | batches |
| `max_palette` | | bones per batch at most: 16 in every mesh; sizes the palette pool `+0xa0` (`npack × 16 × 4` bytes) |

`+8` is set to 1 once the object is loaded.

## 4. Streams

Per stream type the PC build expects one format (`0x41edc0`). If `not_native ≠ 0` or the format differs, the stream is
skipped and `"Stream %x not in native platform format : %x instead of %x (Rebuild Instances with NotA…"` is logged.
Format codes (element size from `0x41ee50`): 1 = f32, 3 = u32, 4 = u16, 5 = u8. Size = element size × `components` ×
`nvert` (types below 0x1000) or × `ntri` (0x1000–0x1fff). The buffer kind comes from `0x41ec90`:

| Type | Name | Format × comp. | Buffer | Slot (ptr / stride) |
|---|---|---|---|---|
| 0x0001 | position | f32 × 3 | VB | `+0x10` / `+0x14` |
| 0x0004 | normal | f32 × 3 | VB | `+0x18` / `+0x1c` |
| 0x0010 | colour | u8 × 4 (D3DCOLOR; alpha is the same in a whole mesh) | VB | `+0x30` / `+0x34` |
| 0x0012 | uv | f32 × 2 | VB | `+0x44` / `+0x48` |
| 0x0020 | bone weights | f32 × 4 (sum 1; at most 2 non-zero) | VB | `+0x50` / `+0x54` |
| 0x0021 | bone slots | u8 × 4, D3DCOLOR order: bone *k* is byte `(2,1,0,3)[k]` | VB | `+0x58` / `+0x5c` |
| 0x1000 | triangles | u16 × 3 | IB, `D3DFMT_INDEX16` | `+0x64` / `+0x68` |

Every mesh has exactly these seven, in this order. The code also knows types 2, 3, 5, 6, 0x11, 0x0f00, 0x1001 and
0x1f00, which are not in the data. Vertex buffers: `CreateVertexBuffer(size, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED)`.
Index buffers: `CreateIndexBuffer(size, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED)`. The loader then
`Lock`s the buffer, reads the bytes straight into it and `Unlock`s it. Kind 2 (0x0f00, 0x1f00) is plain `new` memory.
The stride written is element size × components.

Each vertex is weighted to at most two bones: 532,418 vertices have one and 73,439 have two. A bone's weight is 0
exactly where its slot is 0.

## 5. Packs (draw batches)

Engine arrays `+0x80 … +0x98`, one u32 per pack for each of the 7 header fields. `+0x9c` points to each pack's
palette in the pool at `+0xa0`.

| Field | Meaning |
|---|---|
| `field4` | the `.ins` UV group's `field4` (1, 0xFFFFFFFF, or a power of two up to 0x100000) |
| `material` | the `.ins` UV group's material (the level material table `0x50c584`, [FORMAT_MAT.md](FORMAT_MAT.md)) |
| `first_vertex`, `nvertex` | the vertex range the pack's indices use (indices are absolute, not relative to the pack) |
| `first_tri`, `ntri` | the triangle range in the index stream |
| `k`, `node[k]` | bone palette: the slot in stream 0x21 picks `node[slot]`, a `.ins` node index (0 = root) |

The packs follow each other with no gaps and together cover all `nvert` vertices and `ntri` triangles, so each one is
a single `DrawIndexedPrimitive(TRIANGLELIST, 0, first_vertex, nvertex, 3 × first_tri, ntri)` with its 16-bone palette
in the vertex-shader constants.

**Packs and `.ins` UV groups.** Join consecutive packs with the same `(field4, material)`. The runs you get are then
exactly the model's UV groups in order, the `keep` groups included. A group is cut into several packs when it needs
more than 16 bones. Strawberry herself (model 0 in most levels, 145 nodes) has 12 packs for 8 groups. A run has either
the group's triangle count or twice that. When doubled, every triangle is also there as its back face: the same three
vertices with the opposite winding. The exporter reorders the triangles, so the back face is not always next to its
front. There are 89 doubled groups over the 16 levels: exactly the groups whose material has the two-sided flag
(`.mat` flags 0x08, FORMAT_MAT.md §3). The
vertices are split per UV/normal/palette, so `nvert` does not match the `.ins` point count (it is higher in 544 meshes).

## 6. Checks (`python tools/hsmparse.py`, all 16 levels)

- every byte read up to `EML1` at EOF; object ids are `0..n−1`; `nobjects` = `.ins` model count;
- every stream is in the native format, with size = element size × components × count, and has the seven types of §4;
- packs are contiguous and cover every vertex and triangle; the palette has 1 to `max_palette` (16) entries; every
  palette node is in range for its `.ins` model;
- every index lies in its pack's vertex range; the weights of each vertex sum to 1; every bone slot is below the palette
  size and is 0 where its weight is 0;
- the joined pack runs equal the `.ins` UV groups (`field4`, material, triangle count or exactly twice it), and every
  doubled run is made of front/back pairs.

`python tools/hsmparse.py --dump FILE [MODEL]` lists the packs (and, with a model, its streams).

## 7. Open points

1. *Answered:* the doubled groups are the two-sided materials (`.mat` flags 0x08). The exe never reads that flag.
2. *Answered:* the 20 one-group `SKIP` models have no material (`0xFFFFFFFF`), so there is nothing to draw.
3. What `keep ≠ 0` groups are for. They are in both files, so the CPU copy is probably kept for some effect
   (reflection, shadow or a dynamic UV), not instead of the GPU one.
4. The vertex shader side: how the 9 `.vsh` (Phase 4, shaders) read the palette (`3 × slot` constant rows from the
   D3DCOLOR stream is the usual vs_1_1 trick), the normal and the colour stream.
5. *Seen in Blender (2026-12-03, `tools/export_gltf.py`):* the positions are the bind pose in model space, not
   bone-local: the meshes come out whole without skinning. Models are Z-up (3ds Max; Charlotte is 171 units tall
   along z), and the `.ins` instance rotation stands them up in the Y-up world. The bind pose has identity rotations
   with the joints at the `.ins` node `tail` positions, so a bone's skin matrix is `M_pose · translate(−tail)`;
   skinned with the `.ani` clips in Blender ([FORMAT_ANI.md](FORMAT_ANI.md) §6). The original's own palettes confirm it
   ([FORMAT_INS.md](FORMAT_INS.md) §8).
6. *Seen in `--view` (2026-12-03):* the C loader `src/level/hsm.c` (with `src/level/ins.c` for the instances) reads all
   16 files with the counts of `tools/hsmparse.py`. Drawn with every palette bone set to the instance's world matrix
   (rotation from the file quaternion as is, times the scale, plus the position), the models lay over the
   original's screenshot of Garden. Since 2026-12-04 they are posed by their `.ins` node animation
   ([FORMAT_INS.md](FORMAT_INS.md) §8).
