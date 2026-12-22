# Texture packs

Ours, not the original's: the new engine (`--view`) can draw any of the game's textures from a PNG of your own, of any
size. After WoodyRE's texture packs ([WOODYRE.md](WOODYRE.md)). Code: `src/texpack.c`, the PNG reader `src/pngread.c`.
The original `Strawberry.exe` does not see them.

## 1. Making a pack

1. `StrawberryRE.exe --dump-textures [DIR]` writes every texture of the installed game, once, into `DIR\mods\dump`
   (DIR: the game's folder, found as for `--view` when left out). It takes a second and about 42 MB: 928 PNGs with one
   language installed. A file that is already there is left as it is.
2. Paint or enlarge the ones you want and put them in `DIR\mods\textures`, in any folders (8 deep).
3. Start `--view`. It says `texture pack: N textures in ...`. `--no-mods` leaves the pack out for one run.

A pack made of the game's own pictures, enlarged or not, is still the publisher's artwork: do not put one on the web.

**Names.** `Level_01\mat012_3_1a2b3c4d5e6f7a8b.png` is material 12, frame 3 of `Level_01.mat`; `img005_...` is a picture
of the level's bank (`.rck`) or, under `Common`, of the common bank (`common.<lang>`: the HUD, the particles);
`font0_...` a page of the font. Only the 16 hexadecimal digits at the end count: a file may be called
`grass_1a2b3c4d5e6f7a8b.png`, or the digits alone. A texture that several levels use has one file, in the first of them,
and replacing it changes all of them; `mods\dump\textures.txt` lists every place. When two files have the same digits, the first
one found is used, and `--view` names the other.

**What a replacement keeps.**

- The place and the size on the screen are the original's, so keep the picture's proportions; a font page or a sheet of
  several pictures must keep its layout.
- Alpha: a texture whose alpha is the same everywhere (all the opaque ones, and the evenly see-through ones) keeps that value,
  whatever the PNG says; it is dumped without alpha. The others use the PNG's alpha as it is. Cut-out materials (mode 3,
  [FORMAT_MAT.md](FORMAT_MAT.md) §3) show a pixel from alpha 128 up. Keep a fitting colour under the transparent pixels next to
  the picture: the filter mixes it in at the edge.
- Every frame of an animated texture, and every mouth and eye of a face, is a texture of its own.

**What cannot be replaced:** the videos, the toon shading's ramp and the plain white texture (made by code), and the
shadows.

**The PNGs.** Every colour type, bit depth and interlacing; 16-bit samples are cut to 8, colour profiles and gamma are
ignored; at most 8192 a side. A file that cannot be read is named in the console, and the game's own texture is drawn.

## 2. How it works

- **The number** is a 64-bit FNV-1a hash of the width and the height (32 bits each, little endian), then the pixels' bytes
  (B, G, R, A) as the engine gives them to the renderer: a material's frame through its palette, a bank's picture in the
  file's row order (bottom row first; the PNG is turned upright) with alpha 255 where its header has none. So it is the same
  in every level, and does not depend on the renderer. WoodyRE hashes other data, so the two games' packs never mix.
- **Where**: `texpack_texture` stands for `rhi_texture_create` at the four places that upload a game texture
  (`upload_material` and `text_texture`, src/view.c). Without a pack it does nothing but pass the pixels on.
- **Smaller levels.** The game has no mipmaps (FORMAT_MAT.md §2). A replacement gets 2 × 2 box levels only down to the
  original's size, and none below it: far away it looks as sharp and as grainy as the original, and the pictures of a sheet do
  not run into each other. An unchanged copy of a texture therefore draws exactly the original's picture.
- `--anim-log` runs draw nothing and do not look for a pack.

## 3. Checked (step 195)

- The dump against `tools/matparse.py` and `tools/rckparse.py`: 928 textures in 3,242 places in both, every pixel, alpha and
  hash equal.
- The whole dump, unchanged, as a pack: on the 16 levels, through D3D11 and Vulkan, a picture equal in every pixel to one
  of the previous exe's (a `--shot` comes in a few states, by how long the first frames took: runs were repeated until one
  matched).
- All of it enlarged 4 times and marked: Garden, Level_02, Level_07, MG_04 and the main menu upright and in place through both
  renderers, 0 messages from their validation layers. A level loads about 0.8 s slower with it.
- Cut-off, empty, 1 × 1, 301 × 77, twice-present and non-PNG files.
- The reader: 211 PNGs of every kind, equal pixel for pixel; 19 million damaged ones without a crash or a report of the
  undefined-behaviour checker.

Not tried: a pack through a whole game, a texture above 2048 a side in a level, the other languages' banks.
