# The HUD

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers what Strawberry.exe draws over a level while
it plays: the outfit icon, the collection panel, the tools' gauge and the tool wheel. They are drawn by the HUD object
`[0x54519c]`, which `App+0x98` also holds. The port is in `src/hud.c` (`--view`) and matches the original quad for quad.
It was checked with `tools/textcmp.py` (§10). Written for ROADMAP Phase 5 (2026-12-05). The 2D quads, the font and the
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
| `0x472d80(0)` | always | the dashboard's particles, group 0 (§8) |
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
also adds dt to `[0x5451ac]`; past 0.08 that clock is reset and `0x490ce0` puts a sparkle at the fill's end (§8). Both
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

## 7. The KeyFinder `0x459250`

At difficulty 0 (`App+0x3f4`) the HUD points at the nearest bonus collector of the active lock: three arrows and a dot
around the screen's centre. Ported 2026-12-12.

**The locks.** Type 310 (`0x466f50`, 0x218 bytes, vtable `0x4bdd9c`) is the lock of the bonus collectors (type 22, the
"Collector bonus" list of VM.md §6). Its ctor lists it at `0x5593fc` (count `0x55943c`, at most 16, "Trop d'instance
lock"); its dtor empties the list, its init (slot 1, `0x4670a0`) sets `+0x1e4` = 0, `+0x1e8` = 0, `+0x204` = 0 and
`+0x208` = −1. Its handler (slot 15, `0x4677f0`) takes:

- **405 [lock, placed, collector, a, b, f]** (ADD_LOCK): entry n = `+0x1e4` (at most 5, 0x18 bytes from `+0x16c`):
  `+0x16c` placed, `+0x17c` collector (logged when it is not a bonus collector: kind 4, `0x40`), `+0x170` a and
  `+0x174` b (0 for −1), `+0x178` = f (kept when −1), `+0x180` (done) = 0. The placed object goes to the lock
  instance's (n + 1)-th marker from the end of its list (`0x4372c0(0, out, S+0x4c − n − 1)`, its two points p0, p1
  through the posed node; none: "Pas de vecteur dans l'instance lock pour placer les lock"): `+0xc` = p0, `+0x40` =
  (p0 − p1) normalized (r = 1 / √((x² + y²) + z²), r·x ...), `+0x4c` = (0, 1, 0), `+0x34` = `+0x4c` × `+0x40`
  (componentwise as the cross product's three differences), its scale kept; it is re-celled (`0x413ab0`) and gets
  `+0xac` = 0 and the mesh mask `+0x150` = `0xffefffff`;
- **406 [lock]** (`0x4670c0`): the active lock: every listed lock's `+0x1e8` = 0, this one's 1.

The scripts send 406 and then their 405s from a lock object's handler when a level global says so: Level_03's lock
159 one tick after its 1200 (global 1 = 100), Level_01's 1769 and others later in the story. In Level_08 a lock is
active from the first tick.

When a bonus collector is filled (type 22's tick `0x464d90` → `0x467100`, for each active lock; COLLECT.md §6)
`0x467140(collector)` finds its entry ("Bonus collector %x n'est pas dans l'instance lock active !!" when none), sets
its done byte and the lock's `+0x208` (the entry), and starts the lock's sequence:

- state `+0x204` = 1, its clock `+0x20c` = 1, the view `0x467300` (below);
- the camera: `0x40cfa0(0, 0, 1)` and `0x40d1a0(0, 0, 1)` (the eye's and the look-at's glides in 0 s),
  `0x40cd40(0, +0x1f8, 0)` (holder 1 selected, `0x40bf60`; it looks at `+0x1f8`), `0x40ca00(0, +0x1ec)` (kind 2 at
  `+0x1ec`); both vectors are the lock's own, which `0x467300` updates each tick;
- the placed object: `0x435d70(obj, 3, 1, −1, −1, −1)` (clip 1 at speed 3), `+0x64` = 0, slot 3 (1) (posed now),
  `+0xc4` = 0 (held at its start); the FX `0x494770(obj, pos, axis40 · k, 1)`; 2D sound 0x18.

`0x467300`: the look-at `+0x1f8` = b's `+0xc`, or the placed object's; the eye `+0x1ec` = a's `+0xc`, or the
look-at − the placed object's `+0x40` · 400, + its `+0x34` · 150, + its `+0x4c` · 150 (its matrix's columns, scaled;
componentwise, in that order). On Level_03 a and b are CAMERA points of the `.ins`.

The tick `0x4674a0` (slot 6, the frame's listed objects) runs `0x467300` while a state runs, then counts its clock
down by the game's dt `[0x55a110]`:

| state | each tick | when the clock is out (≤ 0) |
|---|---|---|
| 1 | `[0x5349b4]+8` = 1 (the VM's hold) | the placed object's mask `+0x150` = `0xffffffff`; state 2, clock 0 |
| 2 | | the clip again (speed 3, `+0x64` = 0); state 3, clock 2.5 |
| 3 | crossing 2.2: sound 0x19; crossing 0.5: the FX `0x494770(…, 0.7)` | clock 1, state 4, sound 0x1a |
| 4 | the placed object's `+0x78` = 1 − clock | `+0x78` = 1, the object detached; state 5, clock 1 |
| 5 | | `0x40cd40(0, her slot 16 vector, 0)`, `0x40c900(0, it, 0, 0)` (kind 10 follows it, without its init); state 0, `[0x5349b4]+8` = 0 |

While `[0x5349b4]+8` is set (it is `App+0x94`'s `+8`), Game::Frame's player walk `0x4028b0` skips every player's
update (`0x4028bb`): her update `0x451e10` (the input, her requests, her face, the ride's frame) and `0x455ab0`; her
bodies' clock and her slot 4 still run, and `0x4031aa` casts no shadow from her. So she stands still from state 1 to
the end of state 5. The port kept the flag for the HUD only, and she could walk away while a gate opened (a
playtester's report on 0.6.0); since step 169 `class_tick` skips her update while it is set, and since step 170
`shadow_build` casts no shadow from her then.

The port lists the locks, their entries and the active one, and places the entries' objects (since 2026-12-12, step
117: `--anim-log` `LOCKP t lock n placed pos axes scale`; a tracer after `0x4677f0`'s `0x413ab0` logs the same, and
the 14 placements of Level_03, 05, 06, 07 and 08 are equal to the original's to the printed digits). The fill and
the sequence are ported since step 124 (`klock_fill`, `klock_tick`, `klock_view` in `src/view.c`; the camera's
`cam_snap_glides`, `cam_look_ptr`, `cam_at_ptr`, `cam_follow_ptr`; `--anim-log` `KLOCK t lock state entry eye
look-at` at each state change). Level_03, her feet on collector 164 at 17 s: the eye (−42699.7, −1000, −30991.6)
and the look-at (−42329.7, −1350, −31072.2) equal to the original's to the printed digits, and the states'
lengths equal (1, 0, 2.5, 1, 1 s: the original's at 17.93, 18.92, 18.93, 21.43, 22.44, 23.44 s, the port's 0.05 to
0.09 s earlier, after her take at 17.09 s against 17.17 s). The FX `0x494770` is ported since step 148
([PARTICLE.md](PARTICLE.md) §27).

**The key.** `0x467cc0` returns the first active lock (logging "#%d Lock %d" for each). `0x467ba0(her, 17e6)` walks
its entries: not done, the collector attached (`+0x18` ≠ −1) and its floor group seeing hers (the `.vis` table that
messages 91, 92 and 95 change: byte `[collector's group]+0x18 [her group]` = 1). Of these it keeps the nearest, its
squared distance ((dz·dz + dy·dy) + dx·dx, floats) below both the best so far and 17,000,000 (`0x4b81b320`, 4123²).
None: a state 0 becomes 2.

**The state** `+0x38`: 2 from `0x459230` (with `+0x3c..+0x4c` = 0), 0 while a key is found. State 1 (`+0x40` −= dt,
alpha `+0x40` × 3.3333) is set by nothing.

**State 0**, with dt = `+0x54`:

1. d = |her `+0xc` − the key's `+0xc`| in floats (logged, "KeyFinder KeyDist:%f").
2. The key on camera 0's screen (`0x413790`, 0..1; it does not test the side), minus 0.5 each, normalized into
   `+0x44`, `+0x48`. When the eye to the key against the camera's third row (`0x40c130`) is below 0, both are
   negated. Then `+0x48` is negated.
3. The alpha a by d: from 4000 (`0x4bc064`) 0 and state 2; above 3500 (`0x4bd4e8`) (4000 − d) × 0.002; down to 1500
   (`0x4bb26c`) 1; above 1000 (`0x4bbe20`) (d − 1000) × 0.002; below 1000 0, and the dot is not drawn; at 1000 exactly
   0 and state 2. Clamped to 0..1. A state 2 set here still draws this frame.
4. The angle: `_CIacos(+0x44)` × 1/2π (`0x4bc150`) × 512, `fistp`; 512 − that when `+0x48` < 0 (logged, "KeyFinder
   Pos X=%f Y=%f Angle=%d").
5. The blink: `+0x3c` += dt; with a > 0.001 and `+0x3c` > 0.1, `+0x4c` = `+0x4c` + 1 (0 past 2) and `+0x3c` = 0.

**The draw** (x, y = `+0x44`, `+0x48`; the colours `0xfe000000` | k × `0x010101` with k = `fistp`(64a) dim or
`fistp`(170a) lit; the lit arrow is the third at blink 0, the second at 1, the first at 2):

| | call | at | sprite | colour | flag |
|---|---|---|---|---|---|
| 1 | `0x457d20` | (320 + 220x, 240 − 220y) | 70, turned by the angle, 1 × 1 | dim or lit | `0x207` |
| 2 | `0x457d20` | (320 + 180x, 240 − 180y) | 70 | dim or lit | `0x207` |
| 3 | `0x457d20` | (320 + 140x, 240 − 140y) | 70 | dim or lit | `0x207` |
| 4 | `0x457c10`, not when d < 1000 | (320 + 100x, 240 − 100y) | 71 (common image 126, (0, 0)–(128, 128)), 0.7 × 0.7 | `fistp`(254a) << 24 + `0x808080` | `0x107` |

Entry 70 is the forks' arrow (common image 117, (62, 427)–(1, 511), mirrored).

**The port.** `keyfinder_tick` (`src/view.c`) runs after `hud_tick` while the HUD shows at difficulty 0, and
`hud_keyfinder_draw` (`src/hud.c`) draws after the outfit icon. Her floor group is taken at her position each time,
where the original keeps hers from her last re-cell (one frame late after `--set-pos`). `--anim-log` writes
`KEYF t state d x y angle alpha blink`.

**Checks** (2026-12-12). A tracer of the original (Level_03 with her moved to 1204, 2002, 3701 and 800 from collector
165, and Level_08 from the start) logged each frame's inputs (camera 0's eye and matrix, the key, d) and outputs (x, y,
the draws). The port's formulas on those inputs give the direction within 1.2e-7 and every angle, alpha, colour and
position of the 4 quads, in 215 frames; the first frame after each move has the same d and alpha in both runs (2002.684,
3701.590 / 0.5968, 1204.269 / 0.4085). `tools/textcmp.py --level Level_08 --wait 15`: the 4 KeyFinder quads are the
original's quads 1..4 in order, texture, blend and colour, within 1 px (her position after the intro is 16.4 units off
under the tracer's slower frames).

## 8. The dashboard's particles `[0x559e6c]`

Ported 2026-12-12 (step 118). A pool of 20 slots of 0x34 bytes (count `+0x410`, "Nb PartsTabBord: %d/%d (Grp #%d:%d)").
`0x472d30(group)` takes the first free slot (`+0` ≠ 0 is free; it clears `+0`, sets `+4` = 0 and `+0x10` = the group;
none: 0). `0x472d80(group)` runs a group's slots in slot order: `+4` = dt + `+4` (the frame's dt, `[0x55a110]`); past
`+8` the slot is freed, else its callback `+0xc` runs (it draws, and may take more slots, which this pass reaches when
their index is higher). Group 0 runs in the HUD's frame before the outfit icon (§1), group 1 in the gauge's draw after
the fill (§6.1, step 4). The menus run the pool too (§8.1).

| spawner | slot | callback, life | draw |
|---|---|---|---|
| `0x490ce0(x, y, fell)`, the gauge (§6.1): when the moving fill's clock passes 0.08, x = `fistp`((fill · 105 + X) + 10), y = `fistp`(Y + 30); fell = 1 when the fill went down | group 1; `+0x14` x, `+0x18` y (ints), `+0x1c` = rand 0..511 (`0x41ffd0(0, 0x200)`), `+0x20` fell | `0x490be0`, 0.6 s | u = t / 0.6 (× 1.6666666): fell: scale 1 + 0.6u, grey `fistp`((v − v²) · 512) with v = 1 − u, at (50u + x, y − 40u²); else scale 2 − u, grey (u − u²) · 512, at (50v + x, y − 40v²); sprite 34 (common image 84) turned by `+0x1c`, `0xff000000` + grey × `0x10101`, added |
| `0x4941c0(x, y, dist, tx, ty, d0)` (`0x494190(x, y, dist)` = (…, 70, 150, 0), a seed taken: PARTICLE.md §13) | group 0; `+0x14` x, `+0x18` y, `+0x1c` tx − x, `+0x20` ty − y, `+0x2c` (dist − d0) · 0.0005, `+0x30` 0.02 | `0x494230`, 0.3 s | u = t / 0.3; s = (k < 0 ? 1 − u : u) · k; sprite 36 centred at (u · dx + x, u · dy + y), s × s, `0xff808080`, `0x107`; then sprite 35 there at 2s, added (`0x457c10`) |
| `0x4943a0(x, y, dist)`, an energy pickup | as above with (tx, ty) = (520, 60), `+0x2c` dist · 0.0005 | `0x494410`, 0.3 s | sprite 37 with its corner at `fistp`((dx − 32) u + x), `fistp`((dy − 32) u + y), scale u, `0x107`; sprite 32 at (dx − 128, dy − 128), 2u, added (`0x457b50`) |
| a flight's callback, when its `+0x30` ≤ 0 (then `+0x30` = 0.04; after, `+0x30` −= dt) | group 0; `+0x14` / `+0x18` the flight's point now, `+0x1c` / `+0x20` its dx, dy, `+0x30` its u, `+0x2c` its k, `+0x24` = rand 0..511, `+0x28` = rand 128..511 | `0x4945a0` (seed) or `0x4946a0` (energy), 0.5 s | v = 2t, m = 1 − v, at (v · dx / 3 · (1 − w) + x, v · dy / 3 · (1 − w) + y) (`0x4bf098`), grey `fistp`(255m), turned by a + `fistp`(b · v) (seed) or a − (energy); scale k + (2 − k) w m when k > 0, else k − (k + 2)(1 − w) m (seed), 1.5 m w + 0.5 (energy); sprites 38 and 39, added (`0x457d20`) |

Two more callers launch flights: type 340's tick `0x4643b0` (a gift stand of the Garden, [COLLECT.md](COLLECT.md) §9:
in its state 5, every frame, `0x4941c0(70, 150, 0, x, y, d0)` from the panel to the stand on the screen, d0 its
distance from the eye; ported in step 179), and the gift box's tick `0x46dbe0` (`0x494190(150, 350, 1000)` for each seed it gives,
[COLLECT.md](COLLECT.md) §7; ported in step 145).

The rand() draws make the pool part of the CRT's stream: in Level_07's first 20 s the original draws 9 for the gauge's
sparkles and 20 for one seed's trails (`tools/randcount.py`).

**The port.** `src/hud.c` keeps the pool in the `Hud` (`DashPart`); `dash_run` advances a group in the HUD's tick (the
callbacks' spawning of trails included) and marks the slots that ran, `dash_draw` draws those in the frame. The gauge's
sparkle is spawned by `gauge_tick`, the flights by the particles' launch (`ph_launch`, `src/view.c`). `--anim-log`:
`DASHS t kind slot x y angle` for each new slot.

**Checks** (2026-12-12). `out/b115/py/dshtr.py` logs the original's callbacks (each slot's fields), their sprite calls
and the spawns; `out/b115/py/dshchk.py` runs the port's formulas on those fields. Level_07, 20 s: 225 sprite calls and
spawns (107 sparkle draws, 11 seed flights, 86 trail draws, 10 sparkle spawns) equal: sprite, angle, colour, blend,
and position and scale within 5e-5. The port's own run: the sparkles from tick 16 every 0.09 s at x 483..578 (the
original's from tick 14, its frames 9 or 10 ticks apart at x 484..578); the first seed's flight at tick 118 from
(220.86, 240.00), distance 943.40, the original's (220.8612, 239.9999), 943.3988. `textcmp --level Level_08 --wait
15`: 29 quads in both now (the 4 sparkles in place, their ages and angles differ with the frames and the stream).

### 8.1 The menus' notes `0x49b710(x, y)`

Ported 2026-12-15 (step 165). Ten slots of group 0, i = 0..9, each: callback `0x49b5e0`, life 1000, age i × −0.3
(`0x4bf0fc`), `+0x1c` = `0x41ffd0(-20, 21)` (the turn), `+0x18` y, `+0x14` x, `+0x20` = (rand/32767 + 1) × 0.5 (the
largest scale), `+0x24` = rand/32767 × 100 + 600 (the speed), `+0x28` = `0x41ffd0(0, 2)` ≠ 0 (which note); it stops
at the first slot it cannot take. Each slot draws 3 rand(). The callback: past 3 s the age goes back to 0 (the slot
never ends; the page's clear `0x472e10(-1)` frees it); below 0 nothing. a = t / 3, u = a × speed, y′ =
−(1000 − u) u / 1200 + 20 cos(`fistp`(512 t + 102.4) & 511), scale min(0.002 u + 0.3, `+0x20`); the menu bank's
sprite (texels (0x180, 0x84)..(0x1ff, 0x103), or (0, 0x180)..(0x7f, 0x1ff) for the other note) at (u + x, y′ + y)
turned by `+0x1c`, `0xfe808080`, blend `0x207`.

The users: the music page's confirm (§7.18 of [MENU.md](MENU.md), at (135, 275), the notes rising from the
gramophone) runs and draws them in its draw `0x474150` (`0x474354`, after the two pictures, before image 85); the
credits' enter starts ten at (135, 315) that nothing runs; the tally (0x21) runs its seed burst (`0x4941c0`, §8) in
its draw (`0x477e57`). Game::Frame's HUD (and the pool's group 0 there) runs only with App+0 ≠ 0, which every page
clears, so the menus' slots are not advanced twice; App::StateMachine calls the HUD itself on page 0 only
(`0x408069`).

**Checks.** The original's music page after a confirm (`tools/menucmp.py --page 0x25`): 7 note quads between the
pictures and image 85, in slot order; their uncapped scales equal 0.002 u + 0.3 (0.6241, 0.5071, 0.3926), and the
wobble solved from the youngest note (t = 0.20625, speed 673) predicts the others' y within 0.1. Its credits page has
none. The port's music page (`--press`, `--shot-at`) shows the notes from the horn; the 15 levels' 60 s logs and the
12 saved menu pages' comparisons are unchanged.

## 9. Not ported

- `+0xac` of the locks' placed objects is not kept by the port (the FX `0x494770` of their sequence is ported since
  step 148, [PARTICLE.md](PARTICLE.md) §27).
- MG_02's counts (`0x45f650`, sprites 16 and 17) are ported since step 125: `hud_town_draw` (TOWN.md §3).
- Type 22's flights (§8).
- The mini-games' HUD (`0x4908b0`, `0x458b30`), the bar their player draws (`0x47f9b0`) and the forks' overlay
  (`0x45de60`) are ported since 2026-12-08 (MINIGAME.md). Their ring's centre follows the mini-games' camera
  (CAMERA.md §3.3).
- What changes the outfit and the gauge in play: `+0xba4`, her use of the tools. The viewer keeps −1, and the gauge
  changes only through the tool's change and the energy pickups (COLLECT.md §4). The count follows the seeds she takes
  (COLLECT.md §3) since 2026-12-05.

## 10. The port and its checks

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

## 11. Screens that are not 4:3, and the HUD's size (ours)

The original multiplies x by width / 640 and y by height / 480, so a wide screen stretches its 2D. Since step 194 the
port keeps the shapes. `TextList` (`src/text.c`) holds a map, x mx + ox and y my + oy, that the quads and the text go
through; the callers choose where the 640 x 480 lie:

- **the HUD** (`text_anchor_hud`): the outfit icon and the panel at the top left; the gauge, the wheel, the ride's bar,
  the stand's price and MG_02's counts on the right, MG_04's at the bottom right; the timer at the top. The gauge and the
  wheel go from the right to the middle with the change's slide (§5);
- **a point of the picture** (`text_anchor_point`): the mini-games' ring, the swarm's icon, the wipe's foam and bubbles,
  the menus' sparkles;
- **the flights** (§8): from the one to the other (`flight_map`);
- **the middle** (`text_anchor`): the voice lines, the text box, the KeyFinder, the forks, tool 3's pictures, the menus;
- **the whole screen**: a colour over 640 x 480. A picture of 640 x 480 covers it in shape, cut at the edges
  (`text_quad_cover`). The menus' clouds, castle and bees are at the screen's own edges, the lower left clouds and
  the top ones as much longer as the screen is wider.

**The options** (page 0x2c, [MENU.md](MENU.md) §11; `--hud-layout wide|4:3|stretch`, `--hud-size 75|100|125|150`;
`HudLayout` and `HudSize` in `graphics.ini`): *Wide* as above, *4:3* the HUD at the edges of the 4:3 middle (for very
wide screens), *Stretched* the original's. The size is the HUD's only: the voice lines and the menus already take the
width they have.

**What else a wide screen had wrong**, all from a fov that is across at 4:3 being taken as the window's:

- the points projected for the 2D (`0x413790`: the ring, the flights' start, the KeyFinder's way) were too near the
  middle (`screen_tan`, `box_tan` in `src/view.c`);
- tool 3's quads in the view (§9.4 of [TOOLS.md](TOOLS.md)) were squashed and ended before the screen's side;
- the splashes and blots on the screen are sized in pixels: on a screen of more than 768 lines they are now made for 768
  and scaled (`fx_screen`). At 2160 lines they were a third of their size.

**Checked.** The 2D code of the step before and this one's on the same inputs (every menu page in four languages, the
HUD of the sixteen level indices, tool 3's pictures; 15,071,710 quads a run): every quad equal bit for bit at 640 x 480,
1024 x 768 and 1600 x 1200, and with *Stretched* at 1280 x 720 and 2560 x 1080. 60 s logs of the 15 levels byte-equal.
Shots at 16:9, 21:9 and 5:4. The two options changed in the menu, kept and read back, on D3D11 and Vulkan with the
validation layers on (no message). The flights' ends on five sizes, the three layouts and the four sizes of the HUD: 360,
within 1.6 units of the picture's point and the HUD's. Not tried: the KeyFinder in play on a wide screen, a screen wider
than 21:9.
