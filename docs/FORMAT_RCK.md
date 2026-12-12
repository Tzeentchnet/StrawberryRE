# File format `.rck` and `common.<lang>` (resource banks)

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). Woody Woodpecker's RKET resource bank
(WoodyRE `docs/RCK.md`, `docs/HUD_TEXT.md` §1) with the same four item types: sounds, 2D images, strings and the
font. Parser: `tools/rckparse.py`. **All 20 banks (16 level `.rck` + the 4 `common.<lang>`) are read byte-exact to
EOF and rebuilt byte for byte, and every check below passes** (2026-12-03). Addresses are VAs in `Strawberry.exe`.

## 1. Banks and loading

| Bank | Files | Loaded by | Types registered |
|---|---|---|---|
| 0 (common) | `StrawData\common.<lang>` (`.eng`, `.fra`, `.dan`, `.nor`) | `MainInit` `0x403ca0` → `0x403dba` | sound, image `0x428610`, string, font |
| 1 (level) | `StrawData\<LVL>\<LVL>.rck` | `0x406d80` → `0x406e20` | sound, image `0x4286e0`, string |

`RckLoad(path, ext, typemask)` = `0x427e50` (Woody `0x441230`). `MainInit` passes `"\StrawData\Common"` and the
extension at `Main+0x184`, which starts as `".eng"` (docs/SETUP.md §3): every start loads `common.eng` first and the
language choice reloads the common bank with the other extension. After loading, `MainInit` asks for the font
(`0x446ec0(0x30000)`) and exits with *"Pas de font dans votre common.rck !!!"* when there is none (`0x403ddc`).

Registration: `RckRegister(bank, type, load, loadArg, free, freeArg, begin, beginArg, end, endArg)` = `0x4283b0`,
table `0x50af10 + bank·0xb0`, 0x2c bytes per type (`+0` registered flag, `+4` count, `+8` item pointers, `+0xc` load,
`+0x14` free, `+0x1c` begin, `+0x24` end); `0x428130` resets it with the default load `0x428320` (skips an item) and
`0x42de10` (log) for the rest. Bank 1 registers no font, so a font in a level bank would be skipped; none has one.
The sound type is only registered when the game has a sound manager (`Main+0xbc → +0x3e4`). `0x428190` frees a bank,
`0x428280` all of them.

`RckGet(ref)` = `0x4282c0`, `ref = bank<<24 | type<<16 | index` as in Woody: `0x0002xxxx` = common string,
`0x00030000` = the font, `0x0100xxxx` = level sound. `0x446ec0` is a plain wrapper (27 callers);
`0x446840` returns common string 0 (`[0x4cb438]` = `0x20000`, the digits).

## 2. Container

```
0x00  'RKET'
0x04  i32  version            must be 0 (< 0 "trop vielle", > 0 "trop recente"; logged, not fatal)
0x08  u32  stamp              Unix time of the export (2006-07-05 … 2007-08-10)
0x0c  u8   0
0x0d  u8   bank               0 = common, 1 = level; > 16 → "Numero de banque … incorrect", the file is skipped
0x0e  u8   0x14 or 0          not read (0x14 in common.*, Garden, LvlMenu, MG_06)
0x0f  u8   0
0x10  u32  bytes[4]           total size of each type's items, 8-byte item headers included
0x20  u32  count[4]           items per type: 0 sound, 1 image, 2 string, 3 font
0x30  8 × 0xAF                padding
0x38  items, type by type in order 0..3, each:  u32 size, u32 junk, size bytes of payload
```

The loader reads 8 bytes (magic, version) and then the 0x30-byte rest of the header. The begin function of each
type gets a pointer to the whole 0x38-byte header: the string pool allocates `bytes[2] − 8·count[2]` (= the payload
bytes, `0x446800`) and stores the bank byte, and the image begins (`0x428530` bank 0, `0x428450` bank 1) allocate
`count[1]` texture records of 0x138 bytes (`0x50ba1c`/`0x50ba18` bank 0, `0x50ba24`/`0x50ba20` bank 1).
`bytes[]` was undocumented in WoodyRE; it equals the item sizes on all 20 banks.

The `junk` word is not read (old pointers or the first codes of a string, as in Woody).

Note: the bank check at `0x427f5f` reads byte `0x0d` from the stack buffer **before** the header has been read into it
(it tests whatever is there from the previous call); the value used afterwards (`0x427f82`) is read correctly.

## 3. Payloads

| Type | Loader | Layout |
|---|---|---|
| 0 sound | `0x42cf50` → `0x42d060` | `u32 nbytes, u32 rate, u32 bits, u32 channels`, then `nbytes` of PCM. All 16-bit mono; 11025, 22050 or 44100 Hz (only common sound 96) |
| 1 image | `0x428610` / `0x4286e0` → `0x4323b0` | `i16 w, i16 h, u16 bpp, u16 alpha`, then `w·h` × u32 D3DCOLOR (bytes B, G, R, A), **bottom row first** |
| 2 string | `0x446890` → `0x446760` | u16 glyph codes, 0-terminated (the 0 is in the payload); copied verbatim into the pool |
| 3 font | `0x447030` → `0x446d00` | Woody's font: 0x1c-byte header, `n` glyph records of 20 bytes, `pages` pages of `size²` × u32 D3DCOLOR, top row first |

**Images.** `0x4323b0` (also used by the `.mat` textures, FORMAT_MAT.md) creates a `size`-matching A8R8G8B8
texture and copies the pixels in file order. `bpp` (24/32) is informational: the pixels are always 4 bytes. When
`alpha == 0` the engine ORs `0xFF000000` into each pixel (the stored alpha byte is junk). The rows are stored bottom
row first, as in Woody (`v = 1 − y/H` in the blit): exported unflipped, all text in the images reads upside down.
All sizes are powers of two (64 to 512).

**Font.** Same layout as Woody (HUD_TEXT.md §1.1):

| Offset | Type | `common.eng` | Meaning |
|---|---|---|---|
| 0x00 | u32 | 94 | `n` glyphs (fra 103, dan 101, nor 99) |
| 0x04 | u32 | 3 | pages |
| 0x08 | u32 | 256 | page size |
| 0x0c | f32 | 54 | `H` line height (Woody 56) |
| 0x10 | f32 | 0 | unused |
| 0x14 | f32 | 14 | `B`; `H − B` = 40 = nominal size, as in Woody |
| 0x18 | f32 | −3 | `M` margin |
| 0x1c | 20·n | | glyphs: `f32 w, f32 adv, u16 x, u16 y, u16 w, u16 h, u16 page, u16 junk` (h = 60, `adv = w − 6` on all but 6 English glyphs (`y`, `Y`, `f`, `j`, `J`, `q`: overhanging letters), junk = 193) |

The page RGB is white; the shape is the alpha byte. `0x446d00` calls vtable[1] with 3 and `0x428b40(30.0)` after loading:
Woody's `SetMode(3)` (640×480 virtual screen) and `SetSize(30)`.

## 4. Strings and the four fonts

A string is a row of glyph codes: code `c` = glyph `c − 1` of the **common** font (code 4000 = new line, as in
Woody; it does not occur). Each language has its own font **with its own glyph order** (the order of first use in
that language's text), so the same code is a different letter in each `common.<lang>`. `tools/rckparse.py`
`FONT_CHARS` holds the four tables. The English one was read from the glyph chart (`--chart`); the other three by
matching each glyph's alpha plane pixel for pixel against the English glyphs, which settles all but 25 glyphs, and
those 25 (the accented letters) were read from their charts:

- French adds `û ê à è â î ç Ê À È œ`; Danish `æ Æ å Ø ø Å ê Ê`; Norwegian `å æ ø Å Ø Æ` and a second blank glyph
  (code 89, used once after a `;`, decoded as a no-break space).
- Codes 1–32 are the same in all four: `0123456789@XOCT°]`|[I%=/:+'".-a` and space (32).
- All 901 strings of each language decode to readable text with no code past the font.

The common bank holds 901 strings in all four languages, at the same indices: 0 = the digits (`"0123456789"`, used
for numbers as in Woody), 2–14 = `@` + one character (`@X`, `@O`, `@C`, `@T`, `@°`, `@]`, `@1`, `@2`, …),
15–24 = single symbols, then the menus (26 `Quit`, 27 `Are you sure?`, …), level names, character names, the dialogue
lines and the recipes. Many strings are left over from the PlayStation 2 version ("memory card (8MB) (for
PlayStation®2)", "DUALSHOCK®2"). In the dialogue, `@1…@1` and `@2…@2` wrap highlighted words (`put some
@1fences@1 in the way`, `press the @2JUMP@2 key (SPACE)`). Strings 2–14 are the markup table: the text box reads their first two codes
(`0x471fc0`) and draws `@X`…`@[` as button icons, `@@` as `@`, and `@1` / `@2` as red / green highlights
(docs/TEXT.md §3).

**Level-bank strings are leftovers.** Nine level banks hold 1 string, MG_01/MG_04/MG_06 hold 18 and four none. The single
strings are a placeholder (`"Text Lvl"` in the English font order, garbled in others); the 18 of MG_01 are an English
Dreamboat text table (`"Look! The way to DreamLand"`, … `"Be carefull!"`) that decodes with today's English font, and
those of MG_04/MG_06 are the same table in older glyph orders (they decode only partly). Since the level banks are
the same for every language, these strings could only be right in one. No `0x0102xxxx` reference was found in the
exe's data or in the level scripts, and the common bank has its own Dreamboat lines (233 `Oooh, the way to the Land
of Dreams`, 234 `is full of obstacles!`).

## 5. Contents

| Bank | Sounds | Images | Strings | Font |
|---|---|---|---|---|
| `common.<lang>` | 120 (143 s) | 130 (64–256 px: particles, gems, stars, PS2 pad buttons, logos) | 901 | 1 |
| `LvlMenu` | 0 | 47 (title logos, the language flag sheet, level pictures at 512 px and round ones at 128 px) | 0 | 0 |
| `Level_02` | 12 | 39 (128 px) | 1 | 0 |
| `MG_01`, `MG_05`, `MG_06` | 10 / 15 / 10 | 1 | 18 / 1 / 18 | 0 |
| the other 12 levels | 6–15 | 0 | 0–18 | 0 |

The four `common.<lang>` differ only in the font, the strings, five sounds (114–118) and image 125 (the
`LOADING` caption, `CHARGEMENT` in French). `Level_03`/`Level_07` and `MG_01`/`MG_06` have the same sounds and
images. The
language sheet (LvlMenu image 4) lists Dansk, Deutsch, English, Español, Français and Norsk; this disc has the four
languages above.

## 6. Tool

```
python tools/rckparse.py                    every game/StrawData bank: parse, rebuild, check
python tools/rckparse.py --dump FILE        one line per item, strings decoded
python tools/rckparse.py --export FILE [DIR]   WAV, PNG (images upright), font pages, glyph chart, strings.txt
                                            (default $STRAWBERRYRE_EXPORT/rck/<name>, or
                                            ~/StrawberryRE-export/rck/<name>; never the repo)
python tools/rckparse.py --chart FILE OUT.png  the font's glyphs in code order, labelled
```

## 7. Open

- The `@` markup: what strings 2–14 select (colours or button pictures) and who reads `@1`/`@2`.
- Which common images and sounds each screen uses (Phase 7, with the menus and the HUD).
- Header byte `0x0e` (0x14 or 0) has no reader.
