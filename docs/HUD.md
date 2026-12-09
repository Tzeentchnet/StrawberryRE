# The HUD

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers what Strawberry.exe draws over a level while
it plays: the outfit icon, the collection panel, the tools' gauge and the tool wheel. They are drawn by the HUD object
`[0x54519c]`, which `App+0x98` also holds. The port is in `src/hud.c` (`--view`) and matches the original quad for quad.
It was checked with `tools/textcmp.py` (§8). Written for ROADMAP Phase 5 (2026-12-05). The 2D quads, the font and the
text box are in docs/TEXT.md.

## 1. When it is drawn

`0x402d10`, near the end of Game::Frame, calls `0x458da0(player, 1)` on the HUD object, then `0x44cac0` (the voice lines
and the text box, TEXT.md §3.2). So the HUD's quads come first in the frame's 2D list. The call is skipped when:

- capture mode is on (`[App+0xb8]+4`, ANALYSE.md), or no level runs (`[App]` is 0);
- the VM's byte `+0x10` is set. Message **1150** sets it and **1151** clears it (the 1000-range switch `0x44aab0`:
  `0x44aaea`, `0x44aadd`). Every level but Level_07 sends 1150 in its first tick and 1151 when the intro is over. In the
  tracer's runs that is at 9.19 s (Level_02), 13.05 s (Garden) and 43.40 s (Level_01);
- the VM's byte `+8` is set. Message **1172** sets it and **1173** clears it (`0x44adf3`, `0x44ae00`). The scripts push
  1172 once and 1173 twice;
- `0x44b760` (two callers, not followed) clears both, among other resets.

The front end's state machine `0x408000` also calls `0x458da0`, for the menu levels 15..17.

`0x458da0` stores the player at `+0x18` and the frame's dt (`[0x50d174]+0x28`) at `+0x54`. It then works by the level
index `i` (`App+0x3f0`, docs/VM.md §9.1):

| step | when | what |
|---|---|---|
| `0x4908b0` | i = 1, 5, 10, 12 (MG_01, MG_03, MG_05, MG_06) | the mini-games' ring about her (MINIGAME.md §2) |
| `0x472d80(0)` | always | the dashboard's particles, group 0 (§7) |
| `0x457f70` | not MG_04 | the outfit icon (§3) |
| `0x459250` | difficulty `App+0x3f4` = 0 | the KeyFinder (§7) |
| (return) | i = 15, 16, 17 | the menu |
| `0x458000` | not MG_04 nor MG_02 | the collection panel (§4) |
| `0x4590f0`, `0x458540`, `0x458290` | the story levels: not Garden (14) nor a mini-game (1, 3, 5, 8, 10, 12) | the tool's change (§5), the gauge (§6.1), the wheel (§6.2) |
| `0x458b30` | MG_01, MG_03, MG_05, MG_06 | the mini-games' timer (MINIGAME.md §2) |

## 2. The sprites

The HUD's pictures are rectangles of common images (the bank `StrawData\common.<lang>`, FORMAT_RCK.md), listed in the
table `0x4cdc98`. Each entry is 20 bytes: the image's reference `0x0001xxxx`, then x0, y0, x1, y1 in texels. An entry
with x1 < x0 or y1 < y0 is mirrored. Three helpers draw them:

- `0x457b50(x, y, e, sx, sy, colour, flag)` puts the sprite's top left corner at the integer point (x, y). Its size is
  (x1 − x0) · sx and (y1 − y0) · sy, rounded (`fistp`) and made positive. It draws through `0x421a20`, the integer quad,
  which takes uv = (s + 0.5) / W and 1 − (t + 0.5) / H and clips to the screen as `0x421ed0` does.
- `0x457c10(x, y, e, sx, sy, colour, flag, tex)` centres the sprite on (x, y) and draws through `0x421ed0` (uv = s / W).
- `0x457d20(x, y, e, angle, sx, sy, colour, flag, tex)` centres the sprite on (x, y) and turns it. The angle counts 512
  to a turn, through the tables `0x5cc814` (cos) and `0x5cb804` (sin) that `0x4895f0` fills with steps of
  `0x4bef94` = 2π/512. With hw, hh the half sizes, a = angle & 511 and q = (angle − 128) & 511:

  | corner | position | uv (texels) |
  |---|---|---|
  | v0 | x − cos a·hw − cos q·hh, y + sin a·hw + sin q·hh | x0, y0 |
  | v1 | x − cos a·hw + cos q·hh, y + sin a·hw − sin q·hh | x0, y1 |
  | v2 | x + cos a·hw + cos q·hh, y − sin a·hw − sin q·hh | x1, y1 |
  | v3 | x + cos a·hw − cos q·hh, y − sin a·hw + sin q·hh | x1, y0 |

  `0x422330` scales the corners to the screen, takes uv = (s + 0.5) / W and 1 − (t + 0.5) / H, and draws the triangles
  (v0, v1, v3) and (v1, v2, v3). It does not clip.

The flag's high byte is the blend: `0x107` is SRCALPHA / INVSRCALPHA (`SPRITE`), and `0x207` is ONE / ONE (`SPRITE_ADD`).

The entries used here:

| entry | image | rectangle | use |
|---|---|---|---|
| 21..26 | 78, 85, 78, 78, 85, 78 | 128 × 128 quarters | the outfit icons |
| 27 | 123 | 0, 0, 127, 127 | the outfit icon past 4 |
| 28..31 | 80 | (0, 0, 111, 55), (0, 56, 111, 129), (112, 0, 187, 71), (188, 0, 255, 71) | the four tools |
| 32 | 49 | 0, 0, 127, 127 | the gauge's glow |
| 33 | 79 | 15, 96, 117, 151 | the gauge |
| 35 | 9 | 0, 0, 127, 127 | the panel's frame |
| 36 | 47 | 63, 63, 0, 0 | the panel's basket |
| 38 | 11 | 0, 0, 63, 63 | the panel's turning sprite |
| 39 | 81 | 0, 0, 63, 63 | the gauge's turning sprite |

## 3. The outfit icon `0x457f70`

Entry 21 + (player `+0xba4` + 1) for an outfit of −1..4, else 27, at (15, 5), scale 1, colour `0xff808080`, flag
`0x107`. `+0xba4` is −1 (her own clothes) in every level the scripts start, so the icon is entry 21.

## 4. The collection panel `0x458000`

1. Entry 35 at (−2, 83), scale 1, `0xffaaaaaa`, added.
2. Entry 36 at (40, 125), scale 0.7, `0xff808080`, `0x107`.
3. Three turning sprites (entry 38, scale 0.7, `0xfe909090`, added). With t the clock `[0x5451a4]` and r =
   round(t · 0.5 · −512), sprite k (k = 0, 1, 2) is centred at (60 + 23 cos[(170k + r) & 511], 145 + 23 sin[...]) and
   turned by 30k + r. Then t is set to 0 if it is past 2, and dt is added. So the sprites go round once in 2 s.
4. The count: string `0x20319` ("x"), the second code of string `0x20018` (a space), then the number `[0x5593e0]` in
   decimal (`0x4288f0`: the digits are the codes of the font's string `0x20000`, "0123456789"; a negative number
   counts as 0). On Garden the number is `App+0xc0`'s `+4` (`0x45eb80`), the save's. It is drawn in the common font
   (`0x446ec0(0x30000)`, `[0x5451a0]`, the one the text box uses) at size 25: first at (82, 137) in `0xc8330033`, then
   at (80, 135) in `0xaaff66cc`.

`[0x5593e0]` is the number of collectibles taken in the level. Type 20 (4,689 instances, vtable `0x4bda90`) adds one to
its list `0x558744` when it is taken (`0x465470`) and removes it at a reset (`0x465350`). Its ctor `0x465240` sets the
count to 0. The seeds and their pickup are in [COLLECT.md](COLLECT.md).

## 5. The tool's change `0x4590f0`

Message 368 [player, k] gives her tool k + 1 (`0x454999`). It sets `+0xba8`, marks `+0xbdc` + tool, and calls
`0x459070`, which starts the change: state `+0x1c` = 1, clock `+0x20` = 0.5, the wheel's slot `+0x24` from the tool (tool
1, 2, 3, 4 → slot 0, 2, 1, 3) and `+0x28` = 10, so the wheel does not turn (§6.2).

Every frame `0x4590f0` sets the slide `+0x2c` = 0, alpha `+0x30` = 1 and scale `+0x34` = 1, then by state:

| state | slide | alpha | scale | clock runs out after | then |
|---|---|---|---|---|---|
| 1 | 1 − 2t | 0 | 1 | 0.5 s | state 2, t = 2 |
| 2 | 1 | u = 1 − t/2 | sin(12.56u) · 0.2 + u | 2 s | state 3, t = 4; the player's gauge `+0xbac` += 1, at most 1 |
| 3 | 1 | 1 | 1 | 4 s | state 4, t = 0.5 |
| 4 | 2t | 1 | 1 | 0.5 s | state 0 |

The values are taken before the clock goes down by dt. The gauge and the wheel move left by 202 × slide and down by
150 × slide. With the slide at 1 they sit near the middle of the screen, with the new tool on show.

## 6. The tools

`0x47de80` counts the tools she has, the bytes `+0xbdd..+0xbe0` (tools 1..4). The player's ctor (`0x450987`) clears
them and sets `+0xbe1` = 1. At a difficulty above 0 it gives her all of them. At difficulty 0 it gives her tool 1 past
level index 2, tool 3 past 4, tool 4 past 6 and tool 2 past 7. At level index 2 or less her tool `+0xba8` is 0. Her
start `0x4513c0` sets the gauge `+0xbac` to 1. The gauge and the wheel are drawn only when she has at least one tool. So
on Level_01 and Level_02 at difficulty 0 there is neither.

### 6.1 The gauge `0x458540`

k = alpha (`+0x30`) when she has one tool, else 1. X = 464 − 202 · slide and Y = 30 + 150 · slide.

The fill `[0x5451a8]` follows her gauge g = `+0xbac` (0 if negative). With tool 4 and g below the fill, the fill drops
to g at once. Otherwise it moves toward g by dt, or takes g when it is closer than dt. It stays within 0..1. Each move
also adds dt to `[0x5451ac]`; past 0.08 that clock is reset and `0x490ce0` puts a sparkle at the fill's end (§7). Both
are statics, kept from level to level. The fill starts at 0 when the game starts and rises to 1 in the first second the
HUD shows.

Then it draws, through `0x421ed0`, with u = x0 + 0.5, v = y0 + 0.5, du = (x1 − x0) + 0.5, dv = (y1 − y0) + 0.5:

1. entry 32 at (X − 118, Y − 64), 346.5 × 185.6, white with its RGB × k, added;
2. entry 33 at (X, Y), 105 × 58, in `(round(126f) << 24 | round(80f) × 0x10101) + 0x80303030` with its alpha × k
   (f the fill: `0xfe808080` when full), `0x107`;
3. entry 33 at (X, Y), 105f × 58, du = (x1 − x0) · f + 0.5, in `0xff909090` with its alpha × k, `0x107`;
4. `0x472d80(1)`, the particles of group 1;
5. three turning sprites (entry 39, scale 0.7, `0xfeeeeeee` with its RGB × k, added). With t2 the clock `[0x5451b0]`,
   a = t2 · 0.5 and r = round(−512a), sprite k is centred at (X + 55 + 78 cos[(170k + r) & 511], Y + 35 + 50 sin[...])
   and turned by round(170k − 512a). Then t2 is reset past 2 and dt is added, as in the panel.

### 6.2 The wheel `0x458290` → `0x458e90`

The slot s of her tool (tool 1, 2, 3, 4 → 0, 2, 1, 3). When it differs from `+0x24`, the wheel turns: `+0x24` = s,
`+0x28` = 0, and the way `[0x4ce300]` is set. With more than two tools it is 0 from slot 3 to 0, else 1 when the old
slot is at least the new one or the old is 0 and the new 3, else 0. With two tools or fewer it is the player's `+0xbe1`.
The byte starts at 1.

The icons (e0, e1, e2, e3) by the number of tools n, with T = {30, 28, 31, 29} (`0x4ce304`):

| n | e0, e1, e2, e3 |
|---|---|
| 1 | −1, −1, 30, −1 |
| 2 | tool 1: 30, 28, 30, 28; else 28, 30, 28, 30 |
| 3 | tool 1: 28, 29, 30, 28; tool 3: 29, 30, 28, 29; tool 4: 30, 28, 29, 30; else 30, 28, 31, 29 |
| 4 | T[(s + 2) & 3], T[(s + 3) & 3], T[s], T[(s + 1) & 3] |

While `+0x28` < 0.2 the wheel turns: f = 5 · `+0x28`, and `+0x28` += dt. Way 0 draws (e0, e1, e2, e3) at f' = 1 − f.
Way 1 draws (e1, e2, e3, e1 when n = 3 else e0) at f. Otherwise f = 0 and the icons are (none, e1, e2, e3).

`0x458e90(f, icons, X, Y, alpha, scale)` with X = 422 − 202 · slide and Y = 90 + 150 · slide draws each icon i that is
not −1 with `0x457c10`, flag `0x107`:

| i | centre | scale | colour |
|---|---|---|---|
| 0 | X + 30 − 10f, Y − 15 + 15f | 0.7f | `0x00808080` + (round(127f) << 24) |
| 1 | X + 20 + 75f, Y + 15f | 0.7 + 0.3f | `0x80808080` + (round(127f) << 24) |
| 2 | X + 95 + 75f, Y + 15 − 15f | (1 − 0.3f) · scale | `0xff808080` − (round(127f) << 24), its alpha × alpha |
| 3 | X + 170, Y − 15f | 0.7 − 0.7f | `0x80808080` − (round(127f) << 24) |

So the held tool is the big one in the middle (i = 2), with the one before it on the left and the next one on the right.

## 7. Not ported

- The dashboard's particles (`0x472d80`, 20 slots of 0x34 bytes, "Nb PartsTabBord"), group 0 every frame and group 1
  from the gauge, and the sparkle at the fill's end (`0x490ce0`). They are the glow trails by the panel in the
  original's pictures and are not FVF `0x144` quads.
- The KeyFinder `0x459250` (difficulty 0): an arrow (entries 70, 71) to the key object `0x467cc0` finds, with its
  distance in the debug log ("KeyFinder KeyDist:%f"). While there is no key object it is in state 2 and draws nothing.
- The mini-games' HUD (`0x4908b0`, `0x458b30`), the bar their player draws (`0x47f9b0`) and the forks' overlay
  (`0x45de60`) are ported since 2026-12-08 (MINIGAME.md). Their ring's centre follows the mini-games' camera
  (CAMERA.md §3.3).
- What changes the outfit and the gauge in play: `+0xba4`, her use of the tools. The viewer keeps −1, and the gauge
  changes only through the tool's change and the energy pickups (COLLECT.md §4). The count follows the seeds she takes
  (COLLECT.md §3) since 2026-12-05.

## 8. The port and its checks

`src/hud.c` keeps the HUD's state (the clocks, the fill, the change, the wheel) and its draws. Its tick runs in the
100 Hz loop between the objects and the voice lines (`hud_tick`), with dt 0.01. The draw (`hud_draw`) runs every
rendered frame before the clouds and the text box, with the values the tick used. The VM's messages 1150, 1151, 1172 and
1173 set and clear its two flags. The player keeps the tools she has (`+0xbdc..`, `+0xbe1`, `player_owned_init`) and the
gauge, and message 368 starts the change. The 2D list carries each quad's blend, and the viewer switches between `SPRITE`
and `SPRITE_ADD`.

`src/shim/shot.c` writes a `hud` line with the shot: the clocks `[0x5451a4]` and `[0x5451b0]`, the fill, the frame's dt
and the count, read at the frame's first 2D draw. `tools/textcmp.py` passes the clocks less dt (their values at the
HUD's draw) to `--view --hud-clock S,G`, and now also compares each quad's blend.

Results (2026-12-05, ENG, 1024 × 768, difficulty 0):

| level | wait | code | HUD quads | difference |
|---|---|---|---|---|
| Level_02 | 22 s | 9.7 s | 12 / 12 (icon, panel, count "x 0"; no tools) | none |
| Garden | 26 s | — | 12 / 12 | none |
| Level_07 | 12 s | — | 21 / 21 (with the gauge full and four tools, tool 1 held) | none since the seeds' pickup (COLLECT.md §5): "x 2" in both; before it the count's digit differed |

The subtitle checks of TEXT.md §7 (Garden 6 s, Level_05 12 s, Level_03 11 s) fall while 1150 hides the HUD, and are
unchanged.
