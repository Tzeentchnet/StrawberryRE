# The text box and the subtitles

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers how Strawberry.exe draws text on screen:
the font of the common bank (docs/FORMAT_RCK.md), the text box `App+0x8c` that the voice lines fill (docs/VOICE.md),
and the cloud box under it. The port is in `src/text.c` (`--view`) and matches the original quad for quad. Checked with
`tools/textcmp.py` (§7). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The font object (vtable `0x4bc3c8`)

This is Woody's font (WoodyRE `docs/HUD_TEXT.md` §1) with the colour moved from `+0x60` to `+0x70`. The base
constructor is `0x428c60` and the derived one `0x446960`, which sets the colour to `0xfeffffff`. `0x446d00` loads it from
the bank (`0x30000`), then calls SetMode(3) and SetSize(30).

| Offset | Meaning |
|---|---|
| `+0x04` .. `+0x1c` | the file's 0x1c-byte header: n, pages, page size, `H` 54, unused, `B` 14, `M` −3 (English) |
| `+0x20` | the glyph records |
| `+0x28` | extra line spacing, 0 |
| `+0x2c` / `+0x30` | the virtual screen: 640 × 480 in mode 3 (`0x446a20`) |
| `+0x34` / `+0x38` | the output size: the screen (`[0x4ec378]+4/+8`) |
| `+0x4c` | the size `S` (SetSize `0x428b40`) |
| `+0x50` / `+0x54` / `+0x58` | `sx = out.w / 640`, `sy = out.h / 480`, `k = S / (H − B)` (`0x446b70`) |
| `+0x5c` | the page textures |
| `+0x70` | the colour |

The functions:

- `0x428a70` (advance): codes 3001..4000 have no glyph. Code 4000 is a new line: y += (extra + H)·k and x = 0. A glyph
  (code − 1, below n; `0x428980`) adds its advance × k to x and **sets** y to the line height. Unlike Woody, it does
  not add to y.
- `0x428c10` (measure) runs it over a string from 0, 0.
- `0x446bb0` (draw `(&x, &y, str)`): each glyph is drawn at the pen's x before its advance and at the starting y. The
  quad is glyph width × k by the cell height (2|M| + extra + H)·k (`0x428a50`), scaled to pixels by `0x4289d0`. It is
  drawn by `0x422630` from the page's rectangle (x, page − y, w, −h), so that file row y is at the top. At the end y is
  put back.

## 2. The 2D quads

All 2D goes into a list that `0x423d00` flushes after the 3D (RENDER_STATES.md: the `SPRITE*` pipelines). A quad's
flag `0x107` means blend mode 1, which is SRCALPHA / INVSRCALPHA: `SPRITE`. Each glyph and each cloud quad is a
`DrawPrimitiveUP` of two triangles (FVF `0x144`, z 0, rhw 1). The vertices go top left, bottom left, bottom right, top
left, bottom right, top right, with colours c0..c3 at top left, bottom left, bottom right and top right.

- `0x421ed0(x, y, w, h, u, v, du, dv, c0..c3, tex, flag)` takes floats in 640 × 480 units. It multiplies by
  `screen / 640` and `screen / 480`. The uvs are `u / W` and `1 − v / H`, so an image stored bottom row first (the bank's
  images) is addressed upright. Nothing is drawn when all four alphas are below 2.
- `0x422630(x, y, w, h, sx, sy, sw, sh, c, c, tex, flag)` works the same in pixels. Nothing is drawn when its colour's
  alpha is below 2.
- Both clip to the screen. A quad wholly outside is dropped. An edge past the screen is moved onto it and its uv is
  moved in proportion, while the colours are kept.
- `0x421a20` is the integer version, used for the button icons (§4).

## 3. The text box `App+0x8c`

| Offset | Meaning |
|---|---|
| `+0x00` | 13 pairs of codes: the first two codes of common strings 2..14 (`@X @O @C @T @° @] @`` @| @[ @@ @I @1 @2`), read at every set |
| `+0x34` | the font |
| `+0x38` | the state: 0 off, 1 fading in, 2 shown, 3 fading out |
| `+0x3c` | up to three lines, 12 bytes each: the string id, x, y |
| `+0x60` | the number of lines |
| `+0x64` | the VM variable that hides the box when it is not 0; −1 = none |
| `+0x68` | the state's clock |
| `+0x6c` | the font size |
| `+0x70` .. `+0x7c` | a rectangle around the lines (left, top, right, bottom; rounded), not drawn |
| `+0x80` / `+0x84` | the first letter's colour, the text's colour |
| `+0x88` / `+0x8c` | the highlights: red `0xffff0000`, green `0xff00ff00` (`0x471f40`) |
| `+0x90` | the first letter is drawn in `+0x80` |
| `+0x94` / `+0x98` | the place (`0x472ab0`) |
| `+0x9c` | the drop shadow, 1 from `0x471f40` and after every fade-out |
| `+0x9d` .. `+0x9f` | the toggles of `@I`, `@1`, `@2`, cleared every frame |

`0x471f40` (from its constructor `0x471f30`, the voice controller's reset `0x471880`, which also points the
controller's `+4` at this box, and message 1062's `0x471ec0`) sets the state to 0, the variable
to −1, the place to 0, the shadow to 1 and the two highlights.

### 3.1 The layout `0x471fc0(h, v, id1, id2, id3, first, c80, c84, var)`

```c
avail = 640 - x - 57;                       // +0x94; 0x4beb08
size = 26;                                  // 0x41d00000; not reset between lines
for each line (its string not empty):
    for (;;) { SetSize(size); if (avail > marked_width(line)) break; size -= 1; if (size < 18) break; }
size -= 1;                                  // the font stays at the last size measured
y = v == 0 ? 240 - tot/2 : v == 3 ? 16 : v == 4 ? 480 - tot - 16 : 0;   y += +0x98
for each line:
    w = plain_width(line);                  // 0x428c10: the markup's codes count as letters
    x = h == 0 ? avail/2 - w/2 : h == 1 ? (size <= 18 ? -32 : 0) : h == 2 ? avail - w - 16 : 0;   x += +0x94
    line.x = x; line.y = y; y += 28;        // 0x4bd5a0: a fixed spacing
state = 1; clock = 0;
```

`marked_width` (`0x472b10`) gives the `@I`, `@1` and `@2` pairs no room and the icons and `@@` 32 each. `tot` is the
lines' cell heights at the last size measured.

### 3.2 Every frame `0x4724f0(dt)`

This is called from `0x44cac0` right after the voice controller, at the end of Game::Frame. It returns at state 0.
Otherwise it runs the clock and sets the colour the frame starts with:

| State | Colour |
|---|---|
| 1 | alpha `(char)_ftol(2t · 254)`, white; at t ≥ 0.5 state 2 |
| 2 | `0xfeffffff`; when the variable `+0x64` is set, `0x4723d0`: state 3, clock 0 |
| 3 | alpha `(1 − 2t) · 254`; at t ≥ 0.5 state 0, colour 0, place 0, shadow 1 |

Then it draws at SetSize(`+0x6c`). The highlights take the text colour's alpha byte. For each line it walks the codes
with the pair at hand (code, next code):

- a pair of the table at 0..8 is a button icon, `0x4723e0(k, x, y, 32)` at the pen truncated (`_ftol`). It is drawn
  from common image 26 (PS2 buttons, 31 × 31 cells) by `0x421a20`, 32 × 32, the font colour `(+0x70 & 0xff808080) |
  0x808080`, from the cell (u, v) = k 0 (0, 0), 1 (64, 32), 2 (64, 0), 3 (0, 32), 4 (0, 64), 5 (0, 96), 6 (64, 64),
  7 (64, 96), 8 (32, 64), and both pens move 32;
- `@I` turns its toggle on with nothing drawn; turning it off moves both pens by the advance of `@`;
- `@1` / `@2` switch the colour to the red / green highlight and back to `+0x84`;
- `@@` draws one `@`;
- any other code is drawn as one letter. If the shadow is on, the font colour becomes `(colour & 0xff330033) |
  0x330033` and the letter is drawn at the shadow pen (x + 1.8, y + 1.8). Then the colour becomes `(colour &
  0xff000000) | current`, and the letter is drawn at the pen.

So the first shadow of a frame has the state's alpha, and each later one has the alpha of the letter before it. The
voice controller sets the alpha byte of `+0x80` / `+0x84` to 1 every frame (`0x472ad0(1.0)`), so the letters get the
state's alpha | 1: `0xfe` becomes `0xff`.

With `+0x90` set, the first line is drawn as its first letter in `+0x80` (always with a shadow) and the rest in
`+0x84`, without markup. No caller in play sets it.

## 4. The callers

- **The voice lines** (docs/VOICE.md): the text `0x471de0` calls `0x472ab0(222, 345)`, then `0x471fc0(1, 3, the line's
  three ids, 0, red 0xffff0000, pink 0xffff66cc, −1)`. So the box is left aligned at x = 222, its first line at y =
  345 + 16, in pink with red and green highlights. The end and a new line hide it (`0x4723d0`). Every tick from state 1
  on, the controller places it at (190 + 32, y + 35) for its cloud box's height y.
- **Message 1060** [?, h, v, var, id1, id2, id3, first, c80, c84] (`0x44b0ab` → `0x471f80`): sends the same
  arguments. No level script sends it.
- `0x44bc40` → `0x44ca87`: a box of three strings from `0x2032e` (white, h 1, v 0) on a condition of Game::Frame. Not
  followed.

### 4.1 The keys the hints name (ours)

Thirteen strings of each bank, all voice lines' texts, name a key in brackets: Setup's defaults, as (SPACE), (ALT),
(TAB) and (SHIFT) in English. The original shows those words whatever `general.cfg` says. Step 193 (`gametext_hints`)
puts the player's own key there, or the controller's button when the last input came from the controller ("(A)").

- The strings are found by their word, not by number. The word is the bank's own as long as the key is Setup's default;
  another key has its Windows name in capitals, as the Controls page shows it ([MENU.md](MENU.md) §11).
- The names are set before the voice lines' step and not under a box that is up, so a line keeps the names it came with.
- `0x471fc0` stops shrinking at 18 (drawn at 17). A changed line that would pass the screen's edge goes on, down to 12.
- The voices still say what they say.

**Checked.** The seven hints in the four languages, set by `--send 3:1061,ID,ID+1,ID+2,-1` on Level_04: with the default
keys all 28 give the previous exe's quads, byte for byte; with long names (RIGHT CTRL, PAGE DOWN, BACKSPACE, RIGHT SHIFT) every
line is on the screen; the controller's names with `--pad-press`, and the keyboard's again after a key in the window.

## 5. The cloud box `0x49b430`

The voice controller calls it every tick from state 1 on, with (190, y, 0), and draws three quads of common image 83
(a 128 × 128 cloud texture) with `0x421ed0`, each 170 × 170 at height y:

| x | source (u, v, du, dv) | colours |
|---|---|---|
| 150 | 0.5, 0.5, 127.5, 127.5 | the left edge transparent (`0x00808080`), the right `0xff808080` |
| 320 | the same | `0xff808080` |
| 490 | 127.5, 0.5, −127.5, 127.5 (mirrored) | `0xff808080`; past the screen's right edge, clipped |

y runs from 490 (down) to 310 (up). Then, for `+0x28` in 0..5 (message 1063 `0x471f20` sets it, each line's start
`0x471ca2` sets −1; no script sends 1063), a portrait from the table `0x4cde50` (HUD sprite 22 + −1, 0, 2, 3, 4, 1:
sprites 21, 22, 24, 25, 26, 23, the outfit icons) is drawn by `0x457b50(35, y + 15 rounded, sprite, 1, 1, 0xff808080,
0x107)`.

## 6. The port

`src/text.c` loads `StrawData\common.<lang>` (`--lang`; when it is absent, `common.eng`). It keeps the images, strings and
font, and implements §1–§5 as the original does. The font, the text box and the clouds queue their quads in draw order.
`src/view.c` draws them after the 3D with `SPRITE`: the HUD first (docs/HUD.md, whose added quads use `SPRITE_ADD`),
then the clouds (the voice tick queues them), then the text. The
textures are the bank's pixels in file order, so the original's uvs apply unchanged. The clock and the fade
(`textbox_tick`) run in the 100 Hz tick right after `voice_tick`. The draw (`textbox_draw`) runs every rendered frame.

The button icons and the portrait are drawn as the original's (`button_icon`, `voice_portrait`), though no subtitle
uses an icon and no script sends 1063. Not ported: `0x44bc40`'s box. Message 1062's reset is
`textbox_reset` (step 201).

## 7. Checks

`src/shim/shot.c` writes every `DrawPrimitiveUP` of FVF `0x144` in the shot frame as a `q2d` line: the primitive, the
texture's size and index (its level 0 is dumped once), the blend, and each vertex. `StrawberryRE.exe --view LEVEL
--q2d-dump FILE` writes the viewer's in the same form. `python tools/textcmp.py --level LEVEL --wait S` takes the
original's shot (tools/shotcmp.py), runs the viewer at its camera and time, and compares the textured quads in order.

Results (2026-12-05, ENG, 1024 × 768):

| level | wait | the box shows | quads | difference |
|---|---|---|---|---|
| Garden | 6 s | string 672..674, size 25 | 173 / 173 | none: positions, uvs and colours exact |
| Level_05 | 12 s | 212..214, `@2keys@2` in green | 165 / 165 | none |
| Level_03 | 11 s | 451..453, long lines: size 23 | 223 / 223 | none |

Each frame of the original also has two untextured full-screen draws, `0x3e000000`..`0x42000000` and `0x00000000`. Those
are the shadow pass's fill and the alpha mask (RENDER_STATES.md: `SHADOW_FILL`, `SPRITE_ALPHA_MASK`), not text. A fade
frame (Garden at 1.20 s) gives alpha `0x60` for the first shadow and `0x61` for the rest, as §3.2 says. The fade frames
are not compared with the original, because the viewer runs about 0.1 s ahead (docs/VOICE.md §5). Level_03 at 9 s showed
the original still raising its box while the viewer's text was up, which is the 0.5 s lead VOICE.md describes.
