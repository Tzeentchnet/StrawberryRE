# File format `.mat` (materials and textures)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). It replaces Woody Woodpecker's `.tex` (WoodyRE
`docs/FORMAT_TEX_COL_VIS_LIT.md` §1). The file is now made of chunks, the textures are 8-bit palettized instead of
RGB565, and a material says how it is drawn instead of mapping UVs (the UVs are now in the `.ins` and `.hsm`). Read by
`Strawberry.exe` at `0x431e00`. `LoadLevel` (`0x406b20`) calls it after the `.gel` and before the level geometry
(`0x41e500`: `.mb2`, `.ins`, `.hsm`, `.col`). The `.ins` and `.hsm` material ids index its table. Parser:
`tools/matparse.py`. **All 16 files are read byte-exact to EOF, and every check in §6 passes** (2026-12-03).

## 1. Layout

```
'MATF' 8, u32 nmat, u32 ntex
nmat × MATERIAL
MATERIAL = 'MAT ' size, u32 zero, u32 nlayers, nlayers × u32 nframes,
           u32 mode, u32 flags, u32 tag, u32[4] a, u32[4] b, u32[4] c,
           Σnframes × FRAME                     layer after layer
FRAME    = 'TEX ' size, u32 width, u32 height, u32 format, pixels
```

The tags are ASCII on disk (`MATF`, `MAT `, `TEX `). The size does not count the 8-byte header. The loader reads the
headers but never checks the tag or the size (no `"corrupted"` message), so the parser checks them.
`ntex` = the total number of frames. The loader allocates `ntex + 3` frame objects (§4).

- `zero` is 0 in all 2086 materials. The loader reads it and ignores it.
- `nlayers` is 1, or 2 in 11 materials. Each layer has `nframes` frames (1 in 1789 materials, up to 32).
- Every frame of a material has the same size and format.

## 2. Pixels (`0x4323b0`)

| `format` | Data | Texture |
|---|---|---|
| 5 | 256 × u32 palette (bytes B, G, R, A = `D3DCOLOR`), then `width × height` u8 indices | each index → its palette entry |
| 4 | `width × height` × u32 `D3DCOLOR` | as stored. With `mode` 3, a pixel whose RGB equals `a[0]` becomes `a[1] & 0xFFFFFF` (alpha 0) |
| other | 2 bytes a pixel | read and dropped (the texture stays empty) |

Every frame in the data is format 5, square, and 32 to 512 pixels wide. Sizes: 2028 × 128², 815 × 64², 126 × 256²,
45 × 32² and 6 × 512². A side that is not a power of two from 2 to 4096, or a non-square frame, logs `"Problem with
texture size : xsize = %d, ysize = %d"`, and the frame is loaded anyway. Rows run top to bottom with no padding. The
palette alpha is the real alpha: cut-out and blended materials store it there.

The texture is `CreateTexture(w, h, levels, usage, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED)`. When `flags & 0x10` is clear
(every material), `levels` = 1 and there are no mipmaps. When it is set, the texture uses `D3DUSAGE_AUTOGENMIPMAP` with
a full chain. The file then holds the smaller levels after the pixels, down to 8×8 (they are read while the previous
width is above 8). The loader reads those levels and drops them, then calls `GenerateMipSubLevels`.

## 3. Material record (0x40 bytes, `new`'d per material, pointer in each of its frames at `+0x10`)

The fields are read in file order into these offsets:

| File | Engine | Meaning |
|---|---|---|
| `nlayers` | `+0x00` | also in the first frame at `+0x08` |
| `mode` | `+0x04` | how the mesh passes draw it (below) |
| `flags` | `+0x2c` | bits below |
| `tag` | `+0x18` | role tag looked up by code (below) |
| `a[4]` | `+0x08` | `a[0]` = sort layer of a blended material (0–99, clamped), `a[1]` ≠ 0 = no z-write; per layer for the backdrop |
| `b[4]` | `+0x30` | animation: `b[0]` clock slot, `b[1]` mode, `b[2]` duration (f32 s); per-layer floats for the backdrop |
| `c[4]` | `+0x1c` | per-layer floats for the backdrop; 0 everywhere else |

**`mode`.** The `.hsm` passes (`0x4209a0` opaque, `0x420c20` blended) use `mode & 0xF`. The `.ins` CPU path
(`0x442790`) uses `mode & 0x3F`.

| `mode` | Count | Drawn |
|---|---|---|
| 0 | 1876 | opaque pass |
| 3 | 103 | opaque pass with `D3DRS_ALPHATESTENABLE` (cut-outs) |
| 1 | 11 | blended pass, `ONE/ONE` (additive). CPU path: render mode 5 |
| 2 | 68 | blended pass, `SRCALPHA/INVSRCALPHA`. CPU path: render mode 4, or 1 when `a[0]` ≠ 0 |
| 0x100 | 16 | the **backdrop**, one per level: skipped by both mesh passes (bit 8 is tested first) and drawn by `0x40a5c0` (`tag` below) |
| 0x200 | 12 | one per level, in 12 of the 16 levels; its reader has not been found (open point 2) |

The CPU path also knows mode 4 (it sets `0x20000000` in `0x50d3e8`) and `mode & 0x40`. Neither is in the data.

The blended pass collects the packs of modes 1 and 2 into 2 × 100 buckets indexed by mode and `a[0]`. It then draws
them layer by layer, from 0 to 99, and the additive bucket before the alpha bucket within each layer. It draws with
alpha blending on, alpha test off and depth bias 0, and with z-write off when `a[1]` ≠ 0. In the data, `a[1]` = 1 in
27 materials, all of them mode 2. `a[0]` is 0 except in 4 mode-2 materials, which have layer 70. The layered backdrops
have `a = (0, 2, 0, 0)`, which is per layer there (below).

**`flags`.** Bit 0x80 is set in every material. The others:

| Bit | Count | Meaning |
|---|---|---|
| 0x08 | 64 | **two-sided**. The exporter put every face of these materials into the `.hsm` twice, once as a back face, and no other material is doubled (the 89 doubled `.hsm` groups, FORMAT_HSM.md §5). The exe never reads the bit: culling stays on, and the doubled faces do the work |
| 0x10 | 0 | stored mip levels follow each frame (§2) |
| 0x100 | 12 | **animated**: the frames play on clock slot `b[0]` (0–19) in mode `b[1]` for `b[2]` seconds (§5) |
| 0x200 | 55 | not traced. All 55 are 256² or 512² materials (10 of them the layered backdrops) |
| 0x400 | 10 | only on the backdrop material |

**`tag`.** Code finds some materials by their tag:

| `tag` | Count | Meaning |
|---|---|---|
| 0x400 | 10 | the **layered backdrop**: `mode` 0x100, 2 layers × 4 frames of 256² (MG_06 has 1 layer). Each frame `0x403000` calls `0x433430`, and `0x433390` runs when the tag is 0x400. It sets up one draw per layer from `a[i]` (layer blend: 0 = opaque, 2 = blended), `b[i]` and `c[i]` (floats, e.g. 1.0 / 1.5). Layer 0 is the sky with distant scenery, and layer 1 is a scenery strip with transparent sky |
| 3000 | 78 | a character's **mouth**: 5 frames of 64² (closed to wide open) |
| 3001, 3002 | 78 each | a character's two **eyes**: 2 frames (open, closed) |

`0x431e00` keeps the last material with `mode & 0x100` and more than one frame in its first layer in `0x50c574`, and
`0x40a5c0` draws that material with `DrawPrimitiveUP`. That is the layered backdrop in 10 levels and a 6- or 7-frame
single-layer one (tag 0) in Level_05, Level_06, LvlMenu, MG_01 and MG_04. Level_04's 0x100 material has one frame of
64², so it is not kept, and that level draws no backdrop this way.

The face tags come in sets of three, one set per talking character. The face controller (`0x47beb0`) searches the
instance's texture list (`inst+0x120` count, `+0x124` 16-byte entries) with `0x47c410`. It keeps the mouth's index at
`+0x30` and the eyes' at `+0x28` and `+0x2c`, then picks their frames to blink and talk ([FACE.md](FACE.md)).

## 4. Engine objects

The library object is 0x114 bytes (vtable `0x4bc068`, global `0x50c584`):

| Offset | Meaning |
|---|---|
| `+0x04` | `nmat`. A larger `.ins` material id logs `"Material ID of the object superior of the number of material in the level : please rebuild material under the data build"` (`0x41d948`) |
| `+0x08` | `nmat` pointers to each material's first frame |
| `+0x0c` | `ntex + 3` |
| `+0x10` | the frame objects, 0x138 bytes each (ctor `0x431a10`, dtor `0x431a70`), in file order |
| `+0x14` | the file path |

Frame object: `+0x00/+0x04` width/height, `+0x08` nlayers (first frame of a material), `+0x0c` frames in this layer
(first frame of each layer), `+0x10` material record, `+0x14` format, `+0x18` texture wrapper (D3D texture at its
`+0`), `+0x130` clock slot, and `+0x134` frame stamp. The stamp makes the update list (`0x41d93d` and others) hold
each animated material only once.

A material's frames are consecutive objects. Frame *k* of layer *l* is `first + Σ_{i<l} nframes[i] + k`. The 3 extra
objects after the file's frames are made by code: a 32×32 one (`0x431d50`, global `0x50c570`, also `0x50c578`) and two
made with a size argument of 64 (`0x432a50` → `0x50c57c`, `0x432ce0` → `0x50c580`). `0x432ce0` ignores it and makes
the 256×256 two-band **toon ramp** of `SkinnedCartoon` ([FORMAT_VSH.md](FORMAT_VSH.md) §7). `0x432a50` also passes
256 to `CreateTexture`; it and the 32×32 one are most likely shadow/effect textures (not traced).

Material ids in the `.ins` and `.hsm` with bit 31 set mean **no material**. They are skipped (`0x41d935`). The data
has 20 such ids, all `0xFFFFFFFF` (19 in MG_02, 1 in MG_04). Each is the only UV group of its model, and those 20
models are exactly the `.hsm`'s one-group `SKIP` objects (FORMAT_HSM.md §2). They are invisible meshes.

## 5. Frame animation (`0x4322b0`, `0x431a80`)

There are 21 clock slots of 16 bytes at `0x50c418`, for indices −1..19 (`0x432350(i)` = `0x50c418 + 16·(i+1)`). Every
frame points at slot −1, whose mode is 0, so it always shows frame 0. For a material with `flags & 0x100`, the
post-pass points the material's first frame at slot `b[0]` and sets slot `+4` = `b[1]` (mode) and `+0xc` = `b[2]`
(duration). Slot `+8` is the start time, and something else sets it (not traced). `0x431a80` picks the frame from
`t` = clock (`[0x50d174]+0x20`) − start, the duration `d` and the frame count `n`:

| Mode | Frame |
|---|---|
| 1 once | `⌊t/d·n⌋`, the last frame once `t ≥ d` |
| 2 once reversed | `⌊(1 − t/d)·n⌋`, frame 0 once `t ≥ d` |
| 3 once ping-pong | `k = ⌊t/d·(2n−1)⌋`, then `k < n ? k : 2n−1−k`, frame 0 once `t ≥ d` |
| 4 loop | `⌊frac(t/d)·n⌋` |
| 5 loop reversed | `⌊(1 − frac(t/d))·n⌋` |
| 6 loop ping-pong | as 3 with `frac(t/d)` |

All 12 animated materials loop (mode 4) over 0.45 or 0.5 s: 11 have 16 or 32 frames and one has 6. The other
multi-frame materials (the face sets, the backdrops and some 2–7-frame ones) are not animated by the clock: code picks
their frames. On an instance, the instance's own texture list decides instead, with the same modes plus mode 7 (a
fixed frame), set by messages 21..25 and the faces ([FACE.md](FACE.md) §1).

## 6. Checks (`python tools/matparse.py`, all 16 levels)

- every byte read to EOF; `MATF` size 8; every `MAT ` and `TEX ` size equals the bytes read;
- the frames add up to `ntex`; `zero` = 0; 1–4 layers, none empty;
- every frame is square, a power of two, format 4 or 5, and the same as the material's other frames;
- an animated material has a slot below 20 and a known mode;
- every `.ins` UV group and `.hsm` pack material id is below `nmat`, or has bit 31 set. The bit-31 ids are only the
  single group of a model that the `.hsm` leaves out (`SKIP`);
- a joined `.hsm` pack run is doubled (FORMAT_HSM.md §5) exactly when its material has flag 0x08.

`python tools/matparse.py --dump FILE` lists the materials. `--png FILE MAT [FRAME] OUT.png` writes one frame as an
RGBA PNG.

## 7. Open points

1. The material record's `+0x18` tag is only compared with 0x400 and 3000–3002. Values other than these are 0.
2. `mode` 0x200 (one material per level, 128²) and `flags` 0x200: no reader found yet.
3. *Partly answered (RENDER_STATES.md §9):* `0x40a5c0` puts frame k of each layer on box face k (sides +z, +x, −z,
   −x, then the top), at most 5 a layer. The 4 frames of a layered backdrop are 2 × 2 tiles of a 512² panorama, and
   the player sees them through the parallax layer `0x433390` builds. `b[i]`/`c[i]` feed that builder (scroll and
   height); their exact roles come with its port.
4. The three generated frames (§4), and who starts a clock slot (slot `+8`).
