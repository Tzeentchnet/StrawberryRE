# The menus

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers the front end's pages and the in-game pause
and save dialogs: the menu manager `App+0xb4`, its 44 page objects, the shared item list `0x44df50` and the panel
`0x44eba0` that most front-end pages draw behind it. It also covers what `App::StateMachine` draws before a page:
App's four screen fades and the backdrop. Written for ROADMAP Phase 5, "the menus' 2D" (2026-12-05). The font and the
2D quads are in docs/TEXT.md.

**Ported** in `src/menu.c` (`--view LvlMenu --menu-page N`, and on a story level the pause key): the manager, the
base page (its update, input and item list), the panel, the fades and backdrop, the second base with its frame (§7.5),
App::StateMachine's reaction to the actions of the pages ported (§1.2), the level requests and App::Frame's level
change (§1.2.1), the pause in a game (§1.3) with the scripts' screen fades (§1.1), pages 0x00, 0x01, 0x02, 0x1a,
0x1d, 0x1e and 0x24, and the save pages: Continue and its load (§1.2), the message pages 6..0x19 (§7.8), the slot grid
of pages 3 and 4 (§7.9), page 5 (§7.10) and `game.sav` (§10, `src/save.c`), and the end of a level: its function
`0x4079f0` (message 1076 and the key sequence, §7.11), App::NextLevel, the seed tally 0x21 (§7.12), the Garden's
question 0x2b (§7.13) and the character page 0x20 (§7.14), the end of the game, page 0x1f (§7.15), and the bonus
area: page 0x2a (§7.16), the recipes 0x28 and 0x29 (§7.17), the music 0x25 (§7.18) and the level select 0x26 with
`App+0xec` (§7.19). Pages 0x24 (the language page), 0x01
("press a key" and its intro), 0x02 (the main menu), 0x1d and 0x1e (from the main menu and from the pause page), the
pause page 0x1a in a game, at each of its states, Continue's pages 0x03, 0x05, 0x08 and 0x0b, and after a level's
end pages 0x21, 0x2b and 0x20, page 0x1f after Level_08's, and the bonus area's 0x2a, 0x28, 0x29, 0x25 and 0x26 (the
panel's flash too) are checked equal to the original with `tools/menucmp.py` (§8). The last five pages (0x1b, 0x1c,
0x22, 0x23 and 0x27) are never opened on the PC (§7.20); they are ported too, and checked by having the original open
them in place of the main menu (`--force`).

## 1. The manager

`0x407f40` (from App's init) allocates 0xbc bytes, builds them with `0x44d2e0` and stores the pointer at `App+0xb4`.
`0x44d2e0` also keeps it in `[0x5349d4]` and calls `0x44d2c0`: `[0x5349bc]` = half the pulse's period `[0x4cb998]`
(0.5 s), so 0.25. The object is an array of **44 page pointers** (`+0x00 .. +0xac`; page id n is at `+4n`), then:

| Offset | Meaning |
|---|---|
| `+0xb0` | the current page (0 until the first `GoToPage`; `0x44dc50` and App's `0x401d60(1)` clear it) |
| `+0xb8` | the previous page's id (−1 when none) |

| Function | What |
|---|---|
| `0x44dca0(id)` Menu::GoToPage | `0x44dcb0(page[id])`: `+0xb8` = the current page's id (or −1), `+0xb0` = the page, then the page's **enter** (vtable `+0x50`) |
| `0x44dc60` Menu::CurrentPage | the current page's id (vtable `+0x18`), −1 when none |
| `0x44dc80(dt)` | the current page's **update** (vtable `+0x08`) with the frame's dt (`[App+0x68]+0x28`); returns the item's action (§4) |
| `0x44dc20` | deletes the 44 pages (each one's vtable `+0x04` with 1), clears `[0x5349d4]` |

**The first page.** After the logo videos `0x402129` loads level 15 (LvlMenu) and opens **page 0x24**, the language
page. Its confirm makes `App::StateMachine` (`0x408f71`) call RequestLevel(16, 0, page 1): LvlMenu is loaded again,
as level 16, and opens page 1 ("press a key"), whose confirm opens page 2, the main menu. Other entry points:
`0x407fa0` (page 0x1a, the pause page), `0x407fc0` (page 1), `0x407fe0` (page 0x1e), App::Frame's level change
(`0x402449`: page `App+0x164`, or `0x407fc0` when it is 1), `0x403871` (0x20), `0x4040bc` (0x1b), `0x407bec` (6).

### 1.1 What App::StateMachine draws before the page

`App::StateMachine` (`0x408000`) runs every frame while a menu level (15..17) runs. By the current page, through the
byte table `0x409158` and the jump table `0x40913c`, it sets or clears `App+0x190` bit 8, runs the world's frame
`0x402fd0`, and then:

| Pages | `App+0x190` bit 8 | Then |
|---|---|---|
| 0x00 | cleared | the HUD `0x458da0(…, 2)` (HUD.md §1), the fades |
| 0x01, 0x02, 0x05, 0x21, 0x25, 0x26, 0x27 | cleared | the fades, the backdrop |
| 0x03, 0x04, 0x06..0x16, 0x18, 0x1b, 0x1c, 0x1e, 0x20, 0x22, 0x28..0x2b | set | the fades, the backdrop |
| 0x17, 0x19, 0x1d | set | the fades, the backdrop |
| 0x1a (pause) | set | the fades |
| 0x1f, 0x23 | cleared | the fades |
| 0x24 | set | the fades |
| past 0x2b | — | the HUD `0x458da0(…, 2)`, the fades |

**The fades.** `App+0x100` holds four screen fades of 0x14 bytes: `+0` the time left, `+4` the length, `+8` the
colour's RGB, `+0xc` its alpha, `+0x10` the direction. `0x44d170` clears one; `0x44d180(length, dir, colour)` starts
one (the time = the length; an alpha of 0 or 0xff becomes 0xfe). `0x44d1c0(dt)` draws one when its time is above 0,
or at most 0 with direction 1, and above −0.2 (`0x4bc4e0`): k = time / length clamped to 0..1,
a = `_ftol`(alpha · k) (direction 1: alpha − a), a 640 × 480 quad (`0x421a20`, uv 0) of the white 32 × 32 texture
`[0x50c570]` (`0x4329e0` fills it with `0xffffffff`) in a << 24 | RGB, flag `0x107`; then time −= dt.
`0x401e20(length, colour)` starts the first free fade fading in (direction 0), and `0x401e70` fading out (1).
App::Frame `0x40226a` draws the four with the frame's dt, but **the state machine draws them with dt 0**
(`0x408079`), so a fade stands still while a menu runs. LoadLevel (`0x4068d6`) clears all four, then, unless
`App+0xe4` is 16, calls `0x401e20(1, colour)`. So the boot's LvlMenu (level 15) keeps a black quad at alpha 0xfe
behind the language page, and level 16 (from page 1 on) has none.

**In a game** App::Frame (`0x402256`, state 1) draws the four fades after Game::Frame with the frame's dt. Besides
LoadLevel's fade from black, the scripts start them through the VM's 1000-range switch `0x44aab0`:

| Message | Handler | What |
|---|---|---|
| 1080 [n] / 1083 [n] | `0x44ae33` / `0x44ae8d` | `0x401e20(n × 0.01, colour)`: the first fade not running (`0x44d290`: time > 0) fades in from black / white |
| 1081 [n] / 1084 [n] | `0x44ae56` / `0x44ae94` | `0x401e70(n × 0.01, colour)`: the same, fading out to black / white |
| 1082 / 1085 | `0x44ae79` / `0x44ae9b` | `0x401ec0` / `0x401ed0` → `0x401ee0(colour)`: one 640 × 480 quad of `[0x50c570]` in colour \| `0xfe000000`, flag `0x107`, this frame |

When all four fades run, 0x401e20 and 0x401e70 do nothing. A fade out (direction 1) keeps drawing at its full alpha
for 0.2 s after its time reaches 0. Level_02 sends 1080 [200] at 5.98 s of its code, then 1081 [100] at 8.29 s and
1080 [100] at 9.19 s (its intro's end, with 1151). `0x401ee0` is also App::Frame's black screen while a level change is pending. Other callers of 0x401e20/0x401e70:
`0x45f36f`, `0x45f547` (a class's own fade) and `0x47ef1e` (white at alpha 0x80 over 0.5 s, the player), not ported.

**The backdrop** (`0x4080d8`): a 640 × 480 quad of common image 118 (`[0x50ba1c]+0x8fd0`), texels (0, 511) to
(512, 128), the picture turned upside down, colour `0xfe808080`, flag `0x107`.

### 1.2 What App::StateMachine does with an action

After the page's update (`0x44dc80`), unless a level change is pending (`App+0x150`), `0x40816b` switches on the
current page through the jump table `0x409184` (44 entries, one a page) with the action the update returned. For the
pages ported:

| Page | Action | Then |
|---|---|---|
| 0x24 | 0x14..0x17 | `App+0x18c` = 1, 0, 2, 3 (English, French, Danish, Norwegian; the jump table `0x409448`), `App+0x184` = ".eng", ".fra", ".dan", ".nor", `App+0x179` = `App+0x17a` = 1, then RequestLevel(0.1, 16, 0, 1) (`0x408f6c`) |
| 0x01 | 3 | page 2 (`0x408422`) |
| 0x02 | 1 | a new game: `0x45ead0` on `App+0xc0`, then RequestLevel(0.5, 0, 1, 1) (`0x4082e3`) |
| 0x02 | 2 | Continue: by the save object `App+0xc4`'s vtable `+0xc` (3..8), pages 0x10, 0x11, 0x12, 8 or 0xc (`0x408318`); on the PC `0x45ebf0` answers 0 when `game.sav` opens (page 0xc, `App+0xd4` = 0) and 7 when not (asked again, page 8) |
| 0x02 | 4 | `App+0xe0` = 2, page 0x1d (`0x4083d6`) |
| 0x02 | 5 | page 0x1e (`0x408dd3`); 0x2e: page 0x26 (`0x409129`). The byte table `0x40924c` maps the rest to nothing |
| 0x03 | 0x10..0x13 | slot i: the progress `App+0xc0` = slot i (`0x4717d0`), the difficulty `[0x534cf0]+0x3f4` = its `+8`, the music `[0x4d546c]` = `+0x88[i]` (0 becomes 1), the sound effects `[0x4d5468]` = `+0x98[i]`, the stream's volumes, the pad's `+4` = `+0xa8[i]`, page 5 (`0x408486`); 0x1c: page 2 |
| 0x04 | 0x10..0x13 | `App+0xd8` = i; a slot that holds a game opens page 0x18, a free one is written: the volumes, the pad's value and the progress into slot i (`0x471810`, `0x471860`, `0x4717b0`), page 0xd, `App+0xd4` = 0 (`0x408971`); 0x1c: page 6 |
| 0x05 | 44 / 45 / 46 / 4 / 0x1c | the progress's level with mode 0 and page 0x20, or (1, 1) for MG_01 and MG_06, the difficulty from the progress (`0x408594`) / the Garden, RequestLevel(0.5, 14, 1, 1) (`0x40905d`) / page 0x2a (`0x408743`) / `App+0xe0` = 5, page 0x1d / page 2 |
| 0x2a | 6 / 7 / 8 / 9 / 0x1c | (`0x408602`, the byte table `0x409348`) page 0x28 / the trailer: `App+0xf0` = 0, `+0xf4` = 10 (20 in French, `App+0x18c` 0), `+0xf8` = 0, `0x401d60(2)`, the music stopped (`0x42d420(0)`, `0x408641`): App's state 2 plays `Videos\N.avi` ([VIDEO.md](VIDEO.md) §3); its end (`0x401f20`) calls page 0x2a's enter again (`0x402150`, the page unchanged) and the menu's music 0 / page 0x25 / page 0x26 / page 5 |
| 0x28 | 0xa..0xd / 0x1c | page 0x29, then its vtable `+0x54` (`0x44fbe0`) with the recipe 0..3 (`0x408687`) / page 0x2a |
| 0x29 | 0x1c / 0x28 | page 0x28 / page 0x2a (`0x408735`) |
| 0x25 | 0x1c | the page before (`+0xb8`, `0x408f76`) |
| 0x26 | 0x1d..0x2b / 3 / 0x1c / else | (the byte tables `0x4094a4`, `0x409458`) the level {0, 2, 4, 6, 7, 9, 11, 13, 14, 1, 3, 5, 8, 10, 12}[action − 0x1d]: RequestLevel(0.5, level, 0, 0x20), but (1, 1) for the Garden, MG_01 and MG_06 (§7.19) / page 2 / page 0x2a / page 1 |
| 0x27 | 3 | page 0x26 (`0x409124`) |
| 0x00 | every frame | `0x4081cb`: while the input recorder `[App+0xb8]` replays and its frame `+0xc` + 60 is at most its count `+8`, the key `0x484260(0xb)` first; then `[App+0xbc]+0x3d8` = 0 and RequestLevel(0.5, 16, 0, 1). Outside a replay both are 0: at once (§7.20) |
| 0x1b | every frame | `0x408e01`: `Input::Pressed(0xb)` and the pad back (`[App+0x14]` vtable `+0x20`): page `App+0xdc`, or −1: `0x401d60(1)`, the game |
| 0x1c | every frame | `0x408e43`: `Input::Pressed(0xb)`: page 0x24, `0x401d60(0)` (`0x4081a6`) |
| 0x22 | 3 or 0x1c | page 0x1d (`0x408cd5`) |
| 0x23 | 3 | a new game's progress (`0x45ead0` on `App+0xc0`), RequestLevel(0.5, 16, 0, 1) (`0x408cf5`) |
| 0x06 | 14 / 15 | Yes: the slot `+0x1c` (`0x47c2d0`, nothing on the PC), then by `+0xc`: page 0xf (`App+0xd4` = 0) when `game.sav` opens, else the four slots cleared (`0x4717f0`) and page 4 (`0x408785`) / No: page 7 |
| 0x07 | 14 / 15 | "Cancel save?" Yes: as page 9's Continue (`0x4087fd`) / No: page 6 |
| 0x08, 0x0b | 3 | page 2 (`0x408422`) |
| 0x09 | 3 | after the Garden (`App+0xe4` 14): `App+0xe4` = `App+0xe8`, then RequestLevel(0.5, 16, 0, 5) when that is 16, else App::NextLevel; else page 0x2b (`0x408c4b`) |
| 0x0a | 3 | page 6 (`0x408c30`) |
| 0x0c | every frame | `App+0xd4` > 0: it counts down; else the slot `+0x14` (`0x45ed70`, `game.sav` read): page 3, or 0xb when it fails (`0x40843d`) |
| 0x0d | every frame | the same count, then `+0x10` (`0x45eca0`, `game.sav` written): page 9, or 0xa; the stream's `0x42d570(0.5)` (`0x408bc1`) |
| 0x0f | every frame | the same count, then `+0x14`: page 4, or page 6 when it fails (`0x40893e`); the recomp goes to page 4 with a damaged file too (§10) |
| 0x18 | 14 / 15, 0x1c | write slot `App+0xd8` as page 4 does (`0x408b29`) / page 6 |
| 0x1f | 3 | page 1, `0x401d60(0)` (the end of the game, §7.15) |
| 0x20 | 3 | `0x401d60(1)`, `App+4` = 0 (`0x401e10`), `App+0x17c` = 5: five game frames later App::Frame (`0x403228`) calls `0x451ba0` on the player with the page's character (§7.14) |
| 0x21 | 3 | page 6, `0x401d60(0)` (§7.12) |
| 0x2b | 14 / 15 | the Garden, RequestLevel(0.5, 14, 1, 1) / App::NextLevel (§7.13) |
| 0x1a | 3 / 4 / 5 | `0x401d60(1)`, back to the game / `App+0xe0` = 0x1a, page 0x1d / page 0x1e (`0x408dc4`) |
| 0x1d | 3 or 0x1c | page `App+0xe0` (`0x408c9a`); 0x1b: page 0x22 |
| 0x1e | 14 (Yes) | on level 16 `0x407dd0(0.5)` (the game ends: `App+0x151`); on Garden (14) page 6; else RequestLevel(0.5, 16, 0, 1) and `[0x4c5854]` = 0 (`0x408d74`) |
| 0x1e | 15 (No) or 0x1c | on level 16 page 2; else, when a page came before, `0x407fa0` (the pause page); else `0x401d60(1)` (`0x408d30`) |

Page 0x1e also comes from the game: message **1078** (`0x44b097` → `0x407fe0`), which only the Garden sends, when she walks into
volume 78, its way out, once its opening is over. No page comes before it then, so No goes back to the game (step 201).

The pause page comes from the game: App::Frame's `0x403ff8` calls `0x407fa0` when the pause key
(`Input::Pressed(0xb)`) goes down while the state is 1 and `0x44bad0` allows it (§1.3).

### 1.2.1 A level request and the level change

**RequestLevel** (`0x407910`, VM.md §9.1) `(fade, level, mode, page)`: `App+0x150` and `+0x158` = 1 (pending),
`+0x154` = fade, `0x401e70(fade, 0)` (the first free fade fades out to black over the request's time), the stream's
fade-out (`0x42d420(fade × 0.9)`, `0x42da50`, `0x42da00`: the sound), `+0x15c` = level, `+0x160` = mode, `+0x164` =
page, `[0x4c5854]` = 1, and `+0xec` = 1 only for a playable level asked from page 0x26 in the front end. While
`+0x150` is set App::StateMachine still runs the page's update (it draws), but skips the switch on its action
(`0x408151`), so a page that keeps returning its action (the second base, §7.5) asks only once.

**App::Frame** (`0x4022f7`), after the state's frame and the four fades: while `+0x150` is set, `+0x154` −= the
timer's dt (`[App+0x68]+0x28`: it moves while paused too), and when it is at most 0.08 (`[0x4bb24c]`) the black
screen `0x401ec0` (→ `0x401ee0(0)`, a 640 × 480 quad over everything). Then the present (`0x41a440`), and when
`+0x154` is at most 0 (`[0x4bb23c]`): the stream stops, `0x407650`, on level 15 the language's common bank again
(`0x403ca0`, when `App+0x179` is set) and the save object's checks (`App+0x17a`: page 0x17 when its slot `+4`
returns 2, 0x19 when `+0xc` returns 3; on the PC never, as `+4` is `0x472f20`, 0, and `+0xc` is `0x45ebf0`, 0 when
`game.sav` opens and 7 when not), then App::ChangeLevel(level) (`0x4066e0`; LoadLevel `0x406760` clears the manager's
current page, so the page it opens next has none before it, `+0xb8` = −1, and App's fades, then starts the fade from
black but on level 16), `+0x158` = 0, `0x401d60(mode)` (1 a game, App+0 = 1; 0 the front end) and, in the front end,
the page (`0x402449`; for page 1 `0x407fc0`: page 1 and `0x401d60(0)`).

So in the menus, where App::StateMachine draws the fades with dt 0, the request's fade-out stands at its start and
draws an alpha-0 quad: the page stays on screen as it was for the request's time, black over its last 0.08 s. In a
game (message 1075, RequestLevel(1.5, level, 1, 1), and App::NextLevel's requests) App::Frame draws it with the
frame's dt and the screen fades out. **App::NextLevel** (`0x407c70`), by `App+0xe4`: Level_01 (0) RequestLevel(0.5, 1,
1, 1), MG_01 at once; Level_07 (11) (0.5, 12, 1, 1), MG_06 at once; Level_08 (13) (0.5, 16, 0, 0x1f), the end of the
game; LvlMenu 16 (0.5, 0, 0, 0x20); the Garden and 15 nothing; any other (0.5, lv + 1, 0, 0x20): the next level with
page 0x20 over it (§7.14). The recomp's level change opens a ported page given with mode 0 the same way.

Traced (2026-12-05, `vmtrace.py --level Level_02`, breakpoints on `0x407910`, `0x402190`, `0x401ee0`, `0x44d256` and
`0x4066e0`): the language page's request (0.1 s) has 13 frames, the black screen on the last 12, ChangeLevel(16) on
the frame whose countdown goes below 0; New Adventure's (0.5 s) 71 frames, black on the last 11; the pause page's
Quit → Yes, 74 frames after the confirm (the frame closing, §7.5), RequestLevel(0.5, 16, 0, 1), then 71 frames with
the new fade-out at alpha 0 and the script's fade from black standing at alpha 0x89, black on the last 12, and
ChangeLevel(16) with page 1.

### 1.3 The pause in a game

**The key.** App::Frame's `0x403e90` reads the input first; at `0x403fd1`, when `Input::Pressed(0xb)` and App+0 is 1
(a game) and `0x44bad0` on the VM object `App+0x94` allows it, `0x407fa0` opens page 0x1a and calls `0x401d60(0)`
(App+0 = 0). `0x44bad0` refuses while the VM's byte `+0x11` is set (message 1195 sets it and plays a music of its
own, `0x44ab0a`; 1196 and 1197 clear it) or while the voice controller (`App+0x94` → `+0x132c`, VOICE.md) has a
line starting (`+0xc`). The same frame App+0 is 0, so App::StateMachine runs page 0x1a at once; its update ignores
the key in its state 0, so the press does not close it.

**What stops.** For page 0x1a (and the in-game 0x1d, 0x1e) App::StateMachine sets App+0x190 bit 8 and still runs the
world's frame `0x402fd0`. With the bit:

- App::UpdateTime (`0x40253a`) does not add dt to the game clock (`+0x10`), only to the real one (`+0x18`); the
  shaders' time `[0x4efea8]+4` stands;
- Game::Frame copies the bit to `[0x545160]` (the fade tick `0x456920` and others skip their work), passes "not
  paused" = 0 to each player's update `0x451e10`, skips the VM's frame `0x402600` (no tick, no messages), `0x45a010`
  and `0x44baf0`, runs `0x4025d0`'s `0x44bc40` and `0x402d10`'s `0x44cac0` (the voice lines and the text box, drawn)
  with dt 0, and `0x487a70` makes the frame's dt `[0x55a110]` 0;
- `0x402d10` draws the HUD only while App+0 is not 0, so it is gone while a page is up.

App::StateMachine then draws the fades with dt 0 (a script's fade stands half way, as in §8's check), the backdrop for
0x1d and 0x1e (page 0x1a draws its own, §7.7), and runs the page. `0x401d60(0)` also sets the stream `[0x50ba54]+8`
= 1, `[0x559f98]+0x210` = 0.8 and starts `App+0x54`'s volume ramp (the sound: [SOUND.md](SOUND.md) §1.2).

**Back.** Continue (action 3, §1.2) calls `0x401d60(1)`: App+0 = 1, `[0x50ba54]+8` = 0, `[0x559f98]+0x210` = 0, the
player's `+0x5f8` reset (`0x44d0c0`), the manager's current page cleared (so the next pause comes "from the game"
again), `App+0x54`'s byte `+4` = 1. Options goes to 0x1d with `App+0xe0` = 0x1a, whose Continue returns to 0x1a (its
state 1, without the flash); Quit goes to 0x1e ("Are you sure?"), whose No returns to 0x1a and whose Yes requests
LvlMenu (RequestLevel(0.5, 16, 0, 1)), or page 6 on the Garden.

**In `--view`** (any level but LvlMenu): P is the pause key, refused under the same two conditions. While paused the
viewer's game clock stands (the scripts, the classes, the animations and the materials), the HUD is not drawn, the
text box and the subtitle box stay, and the original's keys drive the pages through the action table
([INPUT.md](INPUT.md)): the arrows, Space (confirm, or Return when it is let go), Z (back). Continue goes back to the
game; Quit's Yes requests LvlMenu (§1.2.1); the Garden's page 6 is printed and the game goes on. `--menu-page 0x1a`
(or 0x1d, 0x1e with `--menu-from`) starts paused. The scripts' 1080..1085 and LoadLevel's fade are drawn, moved by
the frame's dt (by 0.01 s a tick during `--time`'s run before the first frame; not on LvlMenu, whose fades stand).

`--view` follows the level requests as §1.2.1 does: the language page's (level 16, with the language's common bank),
New Adventure's (Level_01, a game), Quit's Yes in a game (level 16, page 1) and the scripts' 1075. The page stays up
for the request's time, the black screen covers its last 0.08 s, then the level is freed and the next one loaded in
the same window (its common bank, its own bank, the volumes kept), with LoadLevel's fade and the request's page. A
page that is not ported becomes page 2 (on LvlMenu), or the game starts (a story level asked with mode 0). The save
object (Continue), back to the game on LvlMenu and the end of the game are printed, not followed. `--press
S:KEY,..` presses the menu keys at seconds of the run, for tests (e.g. `--view Level_02 --press
12:p,15:down,15.5:down,16:enter,18:up,18.5:enter`: pause, Quit, Yes).

## 2. The page classes

Every page derives from the base `0x44dce0` (vtable `0x4bd240`); the constructor also clears `[0x5349e8]`, the
menu's font pointer, which `0x44dd00` sets to the common font (`0x446ec0(0x30000)`, TEXT.md §1). Some pages go
through a second base, `0x473300` (vtable `0x4beb14`: update `0x4733f0`, draw `0x473610`; §7.5). The vtable (21 slots,
27 for the second base):

| Slot | Base | Meaning |
|---|---|---|
| `+0x00` | `0x44f6a0`: `[0x4cb99c]` = 28 | the font size of the items |
| `+0x04` | `0x44f6c0` | destructor |
| `+0x08` | `0x44ddc0` | **update**: the input, then the draw (§4) |
| `+0x0c` | `0x44df50` | **draw**: the item list (§5) |
| `+0x10` | pure | the item table |
| `+0x14` | pure | the item count |
| `+0x18` | pure | the page id |
| `+0x1c` | `0x44ea90(i)` | item i's string: `0x446ec0(table[i].string)` |
| `+0x20` | `0x44f660`: `0xfe80487a` | the text colour |
| `+0x24` | `0x44f670`: `0xfe7f747e` | the selected item's colour |
| `+0x28` | `0x44f680`: `0xfe4b1828` | the shadow colour |
| `+0x2c` | `0x406460`: 0 | flags (bit 2: back plays sound 0x40); 1 or 3 on many pages |
| `+0x30` | `0x44f690`: 0.1 | the list's top, as a fraction of the font's virtual height (`0x428ba0`, 480); 0.7 on page 0 (`0x44f7f0`), 0.6 on pages 2 and 0x24 (`0x44fc20`) |
| `+0x34` | `0x44f6b0`: `0x428b30` | the gap between items (the font's k × extra = 0) |
| `+0x38` | `0x44eab0` | confirm: 0 for an item that is not selectable or a 0x400 item whose value is 1 (sound 0x43), else its action `+8` (sound 0x3f) |
| `+0x3c` | `0x44e860` | down: the next item that is not a label, wrapping (sound 0x41); the pulse = 0, or 0.25 when it stayed |
| `+0x40` | `0x44e7f0` | up: the previous one (sound 0x41); the pulse = 0 |
| `+0x44` | `0x44e8f0` | right: a 0x10 item's value +5 (at most 100; when it moved, `+0x10` = 0 and `+0x14` = 0); a 0x100/0x200 item toggles (`+0x10` = 0, `+0x14` = 0); the pulse = 0.25; sound 0x42 |
| `+0x48` | `0x44e9b0` | left: value −5 (at least 0), or toggle, `+0x14` = 1 |
| `+0x4c` | `0x44ea60` | back: action 0x1c |
| `+0x50` | `0x44dd20` | enter: the cursor `+4` = 0, or the first item after it that is not a label (the pulse then 0, or 0.25 when there is none); input on; `+0x10` = 0, `+0x14` = 1 |
| `+0x54` .. `+0x68` | `0x44f6e0`: 0.25 | the second base's six times: the frame's fade in, its opening, the items' fade in, the wait after an action, the closing, the fade out |

Page 1's colours are its own: the text `0xfeff66cc` (`0x44f7b0`) and the shadow `0xfe7f0000` (`0x44f7c0`). The items'
size `+0x00` is 40 on page 1 (`0x44f7d0`) and 22 on page 0x26 (`0x44fb40`); the gap `+0x34` is −10 on page 0x1d
(`0x478f00`).

Page fields: `+4` the cursor, `+8` input on (byte), `+0xc` the action of this frame, `+0x10` how long the pressed
arrow of a slider or toggle has been lit, `+0x14` (byte) which arrow: 1 the left one, 0 the right one.

## 3. The pages

The id is what vtable `+0x18` returns and the slot it sits in. Items: the table (`+0x10`) and the count (`+0x14`).
Found by the vtables whose slot `+0x1c` is `0x44ea90`. English strings from `common.eng`.

| Id | Vtable | Items | Update / draw | What |
|---|---|---|---|---|
| 0x00 | `0x4bd1ec` | `0x4d0e98` × 1 | base / base | "Press a key" (0x801, action 3); **ported** |
| 0x01 | `0x4bcf70` | `0x4d0e88` × 1 | `0x4753a0` / `0x4753f0` | "Press a key" at size 40 (`0x44f7d0`) after an intro animation (`+0x18`); confirm `0x475f70`; **ported** (§7.4) |
| 0x02 | `0x4becbc` | `0x4d1140` × 4 | `0x478ad0` / `0x478b00` | **the main menu**: New Adventure (1), Continue Adventure (2), Options (4), Quit (5); **ported** (§7.2) |
| 0x03 | `0x4bec04` | `0x4d10e0` × 1 | `0x478990` / `0x4789a0` | "Select a game": the slot grid of the games saved (§7.9); **ported** |
| 0x04 | `0x4bec60` | `0x4d10f0` × 5 | `0x478990` / `0x4789a0` | "Create a save game": the slot grid, all four (§7.9); **ported**, not checked |
| 0x05 | `0x4bcf04` | `0x4d1038` × 4 | `0x476dd0` / `0x476ed0` | a saved game's menu: Continue Adventure (44) / Fantasy Garden (45) / Bonus Area (46) / Options (4) (second base, §7.10); **ported** |
| 0x06 .. 0x19 | `0x4bce5c` .. `0x4bc8c8` | `0x4d0770` .. `0x4d0c40` | `0x472f50` / `0x473050` | the save and load messages (§7.8; most strings are the PS2 memory card's, left in); **ported** |
| 0x1a | `0x4bd06c` | `0x4d0f38` × 3 | `0x4775d0` / `0x477630` | **pause**: Continue (3), Options (4), Quit (5); its own fade at `+0x38`; **ported**, not checked (§7.7) |
| 0x1b, 0x1c | `0x4bd018`, `0x4bcfc4` | `0x4d0f68`, `0x4d0f98` × 3 | base / base | "controller not detected" (PS2 strings 65..67); top 0.4 (`0x44fca0`), count `0x478bf0`; **ported**, never opened on the PC (§7.20) |
| 0x1d | `0x4bed10` | `0x4d1180` × 3 | `0x478ba0` / `0x478e80` | **the options**: Sound effects volume, Music volume (sliders), Continue (3); **ported** (§7.6) |
| 0x1e | `0x4bd180` | `0x4d0d10` × 3 or 4 | `0x4733f0` / `0x473270` | "Are you sure?" Yes (14) / No (15); **ported** (§7.7) |
| 0x1f | `0x4bebac` | `0x4d10b8` × 1 | `0x478610` / base | the end of the game: the slideshow and the credits; **ported** (§7.15) |
| 0x20 | `0x4bc5f0` | `0x4d0ea8` × 1 | `0x476160` / `0x476200` | the character, ported (§7.14) |
| 0x21 | `0x4bc59c` | `0x4d0fe0` × 1 | `0x477c40` / `0x477d30` | the level's seeds, ported (§7.12) |
| 0x22 | `0x4bd0d8` | `0x4d0fd0` × 1 | `0x477850` / `0x477880` | the screen to adjust a TV's picture: a red frame and string 0x35; **ported**, never opened on the PC (§7.20) |
| 0x23 | `0x4bd12c` | `0x4d0f28` × 1 | base / `0x477510` | 5 s of black, then a new game's LvlMenu; **ported**, never opened on the PC (§7.20) |
| 0x24 | `0x4bc820` | `0x4d0ec8` × 1 | base / `0x476ba0` | **the language page**; **ported** (§7.1) |
| 0x25 | `0x4bc548` | `0x4d0d50` × 2 | `0x4740e0` / `0x474150` | the music: Sweet Dreams / Sweet Dreams Finale; **ported** (§7.18) |
| 0x26 | `0x4bc7cc` | `0x4d0d70` × 14 | `0x474970` / `0x4749d0` | the level select: Strawberryland .. Welcome home (actions 29..43); size 22 (`0x44fb40`); **ported** (§7.19) |
| 0x27 | `0x4bc778` | `0x4d06e0` × 1 | base / `0x472e40` | a picture for 3 s, then the level select; **ported**, never opened on the PC (§7.20) |
| 0x28 | `0x4bc70c` | `0x4d0ed8` × 5 | `0x476dd0` / `0x476ed0` | "Choose a recipe" + four recipes (flags 0x401); **ported** (§7.17) |
| 0x29 | `0x4bc6b4` | none | `0x4773c0` / `0x476f60` | a recipe's pages; **ported** (§7.17) |
| 0x2a | `0x4bc648` | `0x4d0ff8` × 4 | `0x476dd0` / `0x4782c0` | the bonus area: Recipes, Trailer, Music (0x401), Play a level; **ported** (§7.16) |
| 0x2b | `0x4bc4f4` | `0x4d1078` × 4 | `0x478440` / base | "Do you want to go to the Fantasy Garden?" Yes / No, ported (§7.13) |

The panel's arguments by caller (logo, pictures, panel, keep; §6): (1, 1, 1, 0) the main menu `0x478b00` and `0x478e80` (level 16, `+0x3c` = 2);
(0, 1, 1, 1) `0x4782c0`; (0, 1, 1, 0) `0x476ed0` and `0x478e80` (level 16); (0, 0, 1, 0) `0x472f50`, `0x473270`, `0x474150`,
`0x4749d0`, `0x476200`, `0x477880`, `0x477c40`, `0x478440`, `0x478e80`; (0, 0, 0, 0) `0x476f60`, `0x4789a0`;
`0x4753f0` and `0x477630` pass values of their own.

## 4. An item and the update

An item is 16 bytes:

| Offset | Meaning |
|---|---|
| `+0` | the string, `0x0002nnnn` (common bank string n) |
| `+4` | flags (below) |
| `+8` | the action confirm returns (a page id, 14 yes, 15 no, 3 continue, 4 options, 5 quit, …) |
| `+0xc` | the value: 0..100 for 0x10 items, 0/1 for 0x100/0x200/0x400 items |

| Flag | Meaning |
|---|---|
| `0x001` | selectable |
| `0x002` | a label: skipped by up/down |
| `0x004` / `0x008` / `0x040` / `0x080` | the alignment (§5) |
| `0x010` | a slider: "   value" and string 0xf after the text, with two arrows |
| `0x020` | drawn at 0.8 × the size |
| `0x100` / `0x200` | a toggle: strings 0x1d/0x1e (0x100) or 0x32/0x33 (0x200) after the text, with two arrows |
| `0x400` | an item whose value 1 means "locked" (confirm refuses); selected, it takes the selected colour only when locked |
| `0x800` | no pulse; the text blinks while selected (hidden in the pulse's first 0.25 s) |

**Update** `0x44ddc0(dt)`: clears `+0xc`, stores dt in `[0x4cb994]`, adds dt to the pulse `[0x5349d8]` and sets it to
0 once above 0.5, sets the font size to 28 and its colour to −1, calls the **draw** (`+0x0c`) and the logger, then,
when input is on (`+8`), reads `Input::Pressed` (`0x484210`, docs/VM.md §9): 2 → `+0x40`, 3 → `+0x3c`, 1 → `+0x44`,
0 → `+0x48`. Page 1 ("Press a key") confirms on 0xb or 6, or on any key unless the input object `[0x559fbc]`'s
`+0x24` says 0x90; the others confirm on 6 while `+0xc` is 0. 7 or the input object's back → `+0x4c`. It returns
`+0xc`.

## 5. The item list `0x44df50`

Nothing is drawn when `[0x5349e8]` (the font) is 0. With `W`, `H` the font's virtual size (`0x428b90`, `0x428ba0`:
640, 480):

1. **The size.** S = vtable `+0x00` (28). For each item, `0x44f5e0(s, W − 16, S, 15)` sets the size S, measures s
   (`0x428c10`) and, unless W − 16 > its width, scales the size by (W − 16) / width; it returns the larger of that
   and 15, **minus 1**. S becomes the smallest result: 27 when everything fits.
2. `y` = `+0x30` × H.
3. For each item i: the size s_i = S (0.8 S with flag 0x20), set; the string (`+0x1c`) measured, h0 its height. When
   i is the cursor and the item has no 0x800, the size becomes s_i + 3 for a slider or a toggle, else
   s_i + 3 cos(4π · pulse) (x87: `fcos` of pulse × 12.566371), and the string is measured again: w, h.
   off = (h0 − h) / 4 keeps the pulsing text on its line. x: flag 4 → (W − w) − 0.01 W; flag 8 → 0.01 W;
   flag 0x80 → W/4 − w/2; flag 0x40 → W; none → W/2 − w/2.
4. **A slider** (0x10): the text + three spaces (the second code of string 0x18) is measured (w3), then the value's
   digits (`0x4288f0`, string 0x20000's glyphs) and string 0xf are appended; measured (w, h) and centred at
   W/2 − w/2. **A toggle** (0x100/0x200): the text + a space + the first code of string 0x12 + three spaces is
   measured (w3), then string 0x1e (value 0) or 0x1d (0x100), 0x33 or 0x32 (0x200) is appended; measured and centred.
5. **The arrows** of a slider or toggle, unless it is the cursor and the pulse is below 0.25: two `0x421ed0` quads of
   common image 117 (`[0x50ba1c]+0x8e98`), flag `0x207` (additive), each 0.75 z wide and z high (z the size as set
   now), at y + 0.18 h: the left one at x + w3 − 0.6 z, texels (0.5, 430.5) + (60, 80); the right one at x + w,
   texels (60.5, 430.5) + (−60, 80), mirrored. Colour `0xfe404040`; the arrow `+0x14` names (1 left, 0 right) is
   `0xfe808080` while `+0x10` < 0.1 on the cursor's item, and its draw adds dt to `+0x10`.
6. **The text** (`0x446bb0`), unless the item has 0x800, is the cursor and the pulse is below 0.25 (the blink): the
   shadow `+0x28` at (x + 2, y + off + 2), then at (x, y + off) the selected colour `+0x24` for the cursor's item
   without 0x800 (and, with 0x400, only when its value is 1), else `+0x20`.
7. The cursor's item gets s_i back; `y` += `+0x34` + the cell height (`0x428a50`).

## 6. The panel `0x44eba0(logo, pictures, panel, keep)` and its clocks

**The clocks** `0x44eb20(n)`: `[0x5349dc]` (A) and `[0x5349e0]` (B) += `[0x4cb994]`, the dt the last update stored
(so the previous frame's). Then, for n = 5, nothing more. n = 3 or 4 starts the panel sliding in or out (B = 0, or
1 − B when it turns back), other n set the state `[0x5349e4]` = n with B = 0. Every caller passes 5; the state is
written directly instead: 0 (`0x4740b6`), 3 by page 0x21's enter (B = 0) and 4 by page 0x2b's confirm (B = 0, or 1 − B
when it was moving). In state 0 the panel is all the way in (k = 1, k' = 1 − k = 0 below). **State 3** slides it in:
k = B while B < 1, then state 0. **State 4** slides it out: k = 1 − B while B < 1, then the panel is not drawn. Both
skip the pictures' cosines (step 3). **State 1**, a flash, is set (B = 0) by the confirm of pages 0x2a (actions 8
and 9, `0x4782e0`) and 0x28 (any action but 0 and 0x1c, `0x476ef0`): while B < 0.5, g = ftol(2B × 255), and past 127
g = 255 − g with c0 = c1 = 10000 (the pictures out of sight); the flash's colour `0xfe000000 | g · 0x10101`. At B ≥ 0.5
state 2 and A = 0. **State 2**: A = 0, no pictures, and the panel is drawn only with keep (page 0x2a's draw keeps it).
The page itself changes when the action is read, so the flash shows on the page that opens.

**The draw**, in this order:

1. **The sparkles**, always: twenty counters `[0x4cba40]` (their first values in the file: −5, −16, … −296), at the
   points of the tables x `0x4cb9a0`, y `0x4cb9f0`. Each frame a counter goes up by one; past 40 it gets
   `0x41ffd0(−300, −5)` = −300 + rand() % 295 (the CRT stream, crtrand.h). At 1..40 a `0x421a20` quad of common
   image 102 (`+0x7c50`) at (x − 30, y − 30), 60 × 60, texels (0, 0) + (64, 64), flag `0x207`, grey
   v = 8n (n < 20) or 8 (40 − n), colour `0xfe000000 | v · 0x10101`. Page 0x20's frames before a level are
   machine-timed, so these draws are too (23 to 31 on Level_02 and Level_07 runs): `tools/vmtrace.py` counts them in
   its `# F` lines and the viewer's `--vm-frames` makes as many (VM.md §5, step 187); since step 188 its `# U` lines
   count them frame by frame, and the viewer makes each frame's after that frame's gas jets.
2. With **panel**: the panel (`0x422330`, common image 117, colour `0xaa808080`, flag `0x107`) with corners
   (640 + 329 k', 301.9), (212.3 + 427.7 k', 301.9), (212.3 + 427.7 k', 480), (640 + 329 k', 480) and texels (375, 184),
   (375, 511), (511, 511), (511, 184) (drawn unless state 2 without **keep**); a `0x421a20` quad at
   (−ftol(379.6 k'), 330), 380 × 150, texels (220, 67) + (292, 115), `0xfe808080`; the top banner at
   (0, −ftol(124 k')), 640 × 124, texels (0, 182) + (−512, −116), `0x80808080`. In state 1 each is drawn again
   additively (flag `0x207`) with the level bank's image 2 in the flash's grey; the pictures (steps 3 and 5) again
   with the level image 1.
3. With **pictures**: c0 = cos[ftol(716.8 A) & 511], c1 = cos[ftol(716.8 (A + 0.5)) & 511] (the 512-step table
   `0x5cc814`; one bob in 0.714 s). The level bank's image 0 (`[0x50ba24]`), `0xfe808080`, flag `0x107`: at
   (−20, ftol(20 c0) + 130), 256 × 157, texels (298, 0) + (213, 131).
4. With **logo**, the logo by the language `App+0x18c` at (164, 60), 313 × 175: French (0) the level image 6, Danish
   (2) 10, Norwegian (3) 9, texels (0, 0) + (255, 255); English the level image 0, texels (0, 0) + (261, 146).
5. With **pictures**: the level image 0 at (390, ftol(20 (1 − c1)) + 15), 383 × 239, texels (0, 147) + (319, 199).
6. With **logo**: string 0x5e ("The Sweet Dreams Game") at size 30, centred (W/2 − w/2): the shadow `0xfe432449` at
   (x + 2, 242), the text `0xfe7f747e` at (x, 240).

ftol is `fistp`, rounding to nearest. The level bank is LvlMenu.rck (47 images): `[0x50ba24]` + 0x138 n is image n.

## 7. The pages ported

### 7.1 Page 0x24, the language page

Base update. Enter `0x476b80`: the base enter, then `+0x18` = 1 (English) and `+0x1c` = 0. Its draw `0x476ba0`, unless
`+0x1c` is 1: the level image 5 over the screen (`0x421a20`, texels (0, 511) + (512, −383), `0xfe808080`), then for
i = 0..3 (Danish, English, French, Norwegian) two `0x421ed0` quads of the level image 4 at y = 148 + 60.4 i
(`0x4beb94`), 50.4 high: the flag at x 220, 69.6 wide, texels (38.5, v) + (57, 41), and the name at x 309.6, 187.2
wide, texels (100.5, v) + (155, 41), with v = 2.5, 86.5, 170.5, 212.5 (the switch `0x476d00`). The chosen one
(`+0x18`) is `0xfe808080`, the others `0x80808080`. Down and right (`0x476d10`) and up and left (`0x476d40`) move
`+0x18` round 0..3 and set the pulse to 0; confirm `0x476d80` returns 0x16, 0x14, 0x15, 0x17 for 0..3; back does
nothing. Before it, the state machine draws the fades: LoadLevel's black fade, frozen at alpha 0xfe (§1.1).

### 7.2 Page 0x02, the main menu

Enter `0x478ac0`: `+0x18` = 0, `+0x1c` = 0, the base enter. Update `0x478ad0`: `+0x18` += dt, `0x44eb20(5)`, then the
base update. Draw `0x478b00`: the panel (1, 1, 1, 0), then the list (top 0.6, size 27 here). Confirm `0x478b20`
answers once (`+0x1c`). Before it: the fades (none on level 16) and the backdrop.

### 7.3 Page 0x00

The base page: the list only, at 0.7 H, "Press a key" blinking. Before it, the state machine draws the HUD
`0x458da0(…, 2)`. Not checked against the original: the steering of §8 does not reach it.

### 7.4 Page 0x01, "press a key" and its intro

Enter `0x475370`: `+0x1c` (the clock) = 0, `+0x20` (confirmed) = 0, `+0x18` (the state) = 0 when no page came before
(after a LoadLevel, the usual way in), else 1; then the base enter. Update `0x4753a0`: in states 0 and 1 it only
stores dt in `[0x4cb994]` and draws (no input, no pulse); from state 2 the clocks `0x44eb20(5)`, the base update and
then the item list (size 40, top 0.6, page 1's own colours), "Press a key" blinking. Confirm `0x475f70` answers once.

The draw `0x4753f0` (k the panel's slide, m the pictures', the logo's colour c; k = m = 1, c = `0xfe808080`):

| State | Clock | What |
|---|---|---|
| 0 | t < 1 | k = t, m = 0, c = 0 (the logo and the text hidden) |
| 0 | 1 ≤ t < 1.5 | a = fistp(510 (t − 1)); c = a << 25 \| a · `0x10101` while a < 127, then `0xfe808080`; m = 0 |
| 0 | 1.5 ≤ t < 2 | m = 2 (t − 1.5) |
| 0 | t ≥ 2 | state 1, t = 0 |
| 1 | t < 0.5 | a flash f = `0xfe000000` \| a · `0x10101`, a = fistp(510 t), 255 − a past 127 |
| 1 | t ≥ 0.5 | state 2, t = 0, the panel's clock A = 0 |
| 2 | | the pictures bob: c0, c1 from A as in §6 (before: c0 = 1, c1 = cos[358] = −0.3137) |

States 3 and 4 are never set. Then, with k' = 1 − k: the sparkles (`0x44eba0(0, 0, 0, 0)`); the panel of §6 with
its x + 329 k' and 427.7 k', the bottom corner at x = −fistp(379.6 k'), the banner at y = −fistp(124 k'); the first
picture at x = −20 − fistp(250 (1 − m)), the logo in c, the second picture at x = 390 + fistp(250 (1 − m)); the
title at size 30 in c's alpha (`0x432449` shadow, `0x7f747e` text). While the flash is on each of the panel, the
corner, the banner and the first picture is drawn again additively (`0x207`) in f with the level image 2 (the
panel's three) or 1 (the pictures and the logo, texels (0, 0) + (261, 146)). Last `0x475e70(c)`: strings
0x382..0x384 at size 16, centred, from y = 360, each shadow at (x + 2, y + 2), then y += h + 2.

### 7.5 The second base and its frame

`0x473300` builds the second base's pages on the base, and its frame, a global at `0x559e98` that they all share:
`0x481730` (style 1, width kind 1, colour `0x80000000`, anchor −1), then `0x481cc0(320, 300)`. The frame's fields:

| Offset | Meaning |
|---|---|
| `+0x00`, `+0x04` | its x, y; `+0x08..+0x14` a move's target and start (`0x481ce0`, not used by these pages) |
| `+0x18` | the width: `0x481e20` 0 → 172, 1 → 300, 2 → 600; its left is x − width / 2 (`0x481dc0`) |
| `+0x1c`, `+0x20` | the style (1: the two ends only; 2, 3 a middle in the colour, not used by `0x559e98`) |
| `+0x38` .. `+0x4c` | the height: state (0 closed, 1 opening, 2 open, 3 closing), anchor (y is the top 0, bottom 1, middle 2; `0x481de0` gives the top), target, height, clock, length |
| `+0x5c` .. `+0x68` | the fade: state (0 hidden, 1 in, 2 shown, 3 out), its argument, clock, length |

A frame of style 2 (the slots of §7.9; `0x482020(style, colour)`) first draws a middle of common image 117 (flag
`0x107`): at (left + 14, top − 26), (width − 27) × (h + 26), texels (63, v) + (312, dv) with dv = `_ftol`(h / target ×
232) and v = (232 − dv) / 2 + 237, in the colour `+0x20` with each channel times the fade's alpha (`_ftol`). A frame
never opened divides 0 by 0, and `_ftol`'s 64-bit `fistp` turns the NaN into `0x8000000000000000`, whose low half 0 is
dv. `0x481cc0(x, y)` places a frame; `0x481ce0(x, y, speed)` moves it from where it is over the distance / speed
(`+0x58`), `0x481780` stepping x and y as `_ftol`((target − start) × k) from the start.

`0x481e80(anchor, length, height)` opens it (only from states 0 and 3, turning a closing round), `0x481ef0(length)`
closes it, `0x481f50` and `0x481fb0` fade it in and out the same way. `0x481780(dt)`, after each update, moves the
clocks (each held at its length): the fade ends in state 2 or 0; the height is `_ftol`(target × k) opening and
`_ftol`((1 − k) × target) closing (towards 0), the target or 0 at the end. `0x4818e0` draws, unless hidden, its two
ends of common image 117 (flag `0x107`) in grey g and alpha a: shown a = 1, g = 0.5; fading in, with u = 2k, a = u
and g = 1 over the first half, then a = 1 and g = (3 − u) / 2 (fading out the same with u = 2 (1 − k)); colour
`_ftol`(254 a) << 24 \| `_ftol`(254 g) · `0x10101`. The top end at (left, y + o − 41), width × 41, texels
(150 − width / 2, 0) + (width, 41), with o = 0, −h, −h/2 by the anchor; the bottom end at (left, y + o' − 5),
width × 19, texels (150 − width / 2, 44) + (width, 19), with o' = h, 0, h/2.

**Enter** `0x473390`: the base enter, then the font at the page's size, `+0x28` = a line's height (`0x428a50` +
`0x428b30`), `+0x20` (the state) = 1, `+0x24` = 1, `+0x25` = 0, `+0x1c` = 0. **Update** `0x4733f0(dt)`: input off,
then by the state:

| State | What |
|---|---|
| 0 | state 1 |
| 1 | the frame fades in over 0.25 s; state 2 once it is shown |
| 2 | the frame opens over 0.25 s to count × `_ftol`(`+0x28`), anchored in the middle; state 3 once open, `+0x18` = 0 |
| 3 | `+0x18` += dt; state 4 past 0.25 |
| 4 | input on |
| 5 | `+0x18` += dt; past 0.25 state 6 (`+0x24` is always set), or the action is returned |
| 6 | the frame closes over 0.25 s; once closed state 7 when `+0x25`, else the action is returned |
| 7 | the frame fades out over 0.25 s; once hidden the action is returned |

Then the base update (§4; it draws), and when it returned an action (the byte table `0x4735f0`): 1 and 2 set `+0x25`,
3 too on page 0x1a, 0x1c only goes on when the flags `+0x2c` have bit 1; then state 5, `+0x18` = 0, `+0x1c` = the
action. Last the frame's `0x481780(dt)`. So an action comes back 0.5 s (or 0.75 s) after the press, the frame shut.

**The list** `0x473610`: the frame's draw, then, in states 3..5 only, the items. Their size is `+0x00` without the
base's fitting; y starts at the frame's top. For each item: the size (0.8 S with 0x20), the string measured, the
cursor's item at s + 3 (sliders, toggles) or s + 3 cos(4π pulse), measured again, off = (h0 − h) / 4, x by the
alignment, sliders and toggles and their arrows as in §5 (steps 4 and 5). Then d = `+0x28` / 2 − the cell height / 2,
y += d; a label (flag 2) is drawn first in black (the text colour's alpha) at (x + 1, y + off + 1); the text at
(x, y + off) in `+0x20`, the cursor's item (without 0x800, and with 0x400 only when its value is 0) in `+0x24`, a
0x400 item of value 1 in `0xffff3030` (`0xffff5050` selected); then y += `+0x28` − d. The alpha it computes first for
the font (by the state) is overwritten by `+0x20` before any draw, so the items do not fade. A 0x400 item (pages 0x28
and 0x2a) has two padlocks, z × z with z its size, at (x − 0.8 z, y + d + 6) and (x + w, y + d + 6): the panel's
texels (u, 184) + (53, 53), u 1 locked or 56 open (the tick), `0xfe7f7f7f`, flag `0x107`.

### 7.6 Page 0x1d, the options

The ctor `0x478b60`: the sliders' values from the volumes `[0x4d5468]` (the sound effects) and `[0x4d546c]` (the
music; 1 shows as 0), `+0x2c` = 1. Enter `0x478c00`: `+0x3c` = the page before when it is 2, 5 or 0x1a; the base
enter when `+0x3c` is 2, else the second base's; when `+0x2c` is set it keeps the volumes in `+0x30`/`+0x34` and
shows them again. Update `0x478ba0`: the base's or the second base's update by `+0x3c`, then the clocks, so the
panel's clock moves after its draw. Draw `0x478e80`: in a game the panel (0, 0, 1) and the second base's list; on
level 16 from the main menu the panel (1, 1, 1) and the base list (top 0.6, gap −10), from elsewhere the panel
(0, 1, 1) and the second base's list. Right and left (`0x478d20`, `0x478dc0`): the base's, then the slider's value
becomes the volume (the music's 0 becomes 1) and the stream's volume is set. Back `0x478ca0`: action 0x1c, the
volumes put back from `+0x30`/`+0x34`, `+0x2c` = 1. Confirm `0x478e60`: the base's; `+0x2c` = 0 for action 0x1b.
The flags are 3. The recomp's page has two items more (§11).

### 7.7 Pages 0x1e and 0x1a

**0x1e**, "Are you sure?". Its table `0x4d0d10` holds the label, Yes, No and a blank. Enter `0x4730e0`: after a page,
the label is string 0x1b ("Are you sure?"), the blank goes last (the table is turned round when it is second), 3
items, the cursor on No (2); with no page before, the label is "Quit", the blank second, 4 items, the cursor on No
(3). The second base's update. Draw `0x473270`: after a page the clocks, the panel (0, 0, 1) and the second base's
list; else the panel and the base list (top 0.4). Back only after a page (`0x4732c0`), and the flags (`0x44f710`)
then let it through.

**0x1a**, the pause page (checked in a game at each state, §8). Enter `0x477580`: its clock `+0x30` = 0, its flash flag `+0x34` = 0, `+0x4c` = 0, its fade
`+0x38` cleared, its state `+0x2c` = 0 when it comes from the game (no page before), else 1; the second base's enter.
Update `0x4775d0`: in state 1 the pause key (0xb) confirms (Continue: state 2); `+0x4c` = (the second base's state is
7), and then it returns 3 without an update; else the second base's update. Draw `0x477630`:

| State | What |
|---|---|
| 0 | t += dt; before 0.6 s only its white fade (0.4 s in, started once) and the second base's state held at 0; from 0.6 s the fade out (0.4 s) and the page; state 1 at 1 s |
| 1 | state 2 when the second base waits on an action (5) with the cursor on Continue |
| 2 | t += dt; past 0.4 s the white fade in, at 1 s the fade out and state 3; meanwhile the second base's state held at 0 |
| 3 | t += dt; past 1.55 s the second base's state 7 and the frame's fade out over 0.001 s; only the white fade drawn |

The page: the backdrop (as App::StateMachine's, §1.1), the panel (0, 0, 1), the second base's list, its fade with dt.

### 7.8 The message pages 6 .. 0x19

One class (vtables `0x4bce5c` .. `0x4bc8c8`): the update `0x472f50` runs the clocks (`0x44eb20(5)`), the panel
(0, 0, 1) and the base update, whose draw `0x473050` lays a 640 × 480 quad of the white texture in alpha `_ftol`(
`[0x5349ec]` × 51) (only ever 0: the constructor `0x44dd00` clears it, nothing sets it) under the base list. The enter
is the base's, then the cursor: on No (3) for pages 6, 7 and 0x18 (`0x473030`), 6 for 0x13 (`0x472fa0`), 9 for 0x17
(`0x473010`), 8 for 0x19 (`0x472fe0`). The list's top is 0.4 H (`0x44fca0`) but 0.3 for 0xe, 0x12..0x14, 0.05 for
0x16, 0x17 and 0.2 for 0x19; the flags are 1 (`0x44f750`), 3 for 0x18, 0 for 0xc, 0xd, 0xe, 0xf and 0x19. The PC opens:

| Page | Says | Opened by |
|---|---|---|
| 6 | "Do you want to save?" Yes / No | the end of a level (`0x407be4`), the Garden's Quit, 0x18's and 0xa's way back |
| 7 | "Cancel save?" Yes / No | 6's No |
| 8 | "No saved game on hard disk, select New Adventure." Continue | Continue without `game.sav` |
| 9 | "Game saved" Continue | 0xd |
| 0xa | "Save failed." Continue | 0xd |
| 0xb | "Load failed." Continue | 0xc (an obsolete `game.sav`: the log line "Save file %s is obsolete...") |
| 0xc, 0xd, 0xf | a blank label and a blank item | Continue, page 4 and 0x18, page 6: each shows for one frame while the file is read or written (§1.2) |
| 0x18 | "Are you sure you want to overwrite your saved game?" Yes / No | page 4 on a slot that holds a game |

Pages 0xe and 0x10 .. 0x17, 0x19 are the PS2's memory card messages; the PC's save object never leads to them.

### 7.9 Pages 3 and 4, the slot grid

The ctors (`0x478900`, `0x478a00`) give the page four slots of 0x70 bytes from `+0x18`: a byte "free" and a frame
(§7.5) of style 2. `+0x1d8` is the grid's state, `+0x1dc` its clock, `+0x1e0` the action it waits to return. Vtable
`+0x54(i)` says whether slot i is shown: page 3 the slots that hold a game (`0x4789c0`), page 4 all (`0x478a70`);
`+0x58` the heading, string 0x2c "Select a game" or 0x2b "Create a save game".

**Enter** `0x478960` → `0x482040`: the base enter, then each slot's frame cleared (`0x481730`), 300 wide, style 2 in
`0x40808080`, fading in over 0.1 s, and its byte set when the save object's slot has level 0 and difficulty 0. The
four are placed outside the screen, (−150, 152), (790, 152), (−150, 392), (790, 392), and move to (160, 152),
(480, 152), (160, 392), (480, 392) at 600 a second; state 0. Then the cursor goes to the first slot that holds a game
(0 when none does).

**Update** `0x478990` → `0x4821c0(dt)`: input off, then by the state:

| State | What |
|---|---|
| 0 | t += dt; from 0.56 s each slot shown opens to 128, anchored in the middle, over 0.25 s; state 1 |
| 1, 2 | t += dt; at 0.25 s the next state (2: the text fades in) |
| 3 | input on |
| 4 | after an action: t += dt; at 0.25 s the four close over 0.25 s, state 5 |
| 5 | at 0.25 s the four move back out of the screen at 600 a second, state 6 |
| 6 | past 0.56 s the action is returned |

Then each slot's frame takes style 2 in `0xfe808080` for the cursor's, `0x40808080` for the others, and its update
(`0x481780`); the base update (it draws); an action sets state 4; last the clocks. The input is the grid's own:
up and down (`0x482de0`, `+0x40` jumps to it) go to the other row's slot of the same column when shown, else the
other one of that row; left and right (`0x482ef0`) to the other slot of the row; confirm (`0x482d80`) answers 0x10 +
the cursor. Back is the base's 0x1c.

**Draw** `0x4789a0`: the panel's sparkles alone (0, 0, 0), then `0x4824b0`: the four frames, the slots' text
`0x482620`, and the heading at size `0x44f5e0`(s, 640, 30, 10), centred at x, y = H/2 − cell/2 + 16, its shadow
(`+0x28`) at (+2, +2) and its text in `+0x24`, both in the alpha the slots' text left in the font. `0x482620` draws
only in states 2 (k = 4t), 3 (k = 1) and 4 (k = 1 − 4t), else the font's colour becomes 0. For each slot shown, its
alpha A = `fistp`(k × 254) and colours `0x7f747e` / shadow `0x241135` when it is the cursor's, else `fistp`(k × 177.8)
with `0x7f676f` / `0x4b1828`; x = left + 20, y = top, each line's shadow 1 off first:

- **Free**: string 0x44 ("Free") at `0x44f5e0`(s, 284, 25, 10).
- **A game**: the level's name, strings 0x2f2 .. 0x2ff by its index (0x2f2 past 13), at S = `0x44f5e0`(s, 284, 20,
  10); string 0x54 ("Difficulty") at S, at top + 40; five quads of common image 112 (`0x421ed0`), 32 × 32, texels
  (0, 0) + (64, 64), at (left + width − 180 + 32 j, top + 40), `0xfe808080` for j up to the difficulty, else
  `0xbe101010`; common image 9 additive (`0x207`, `0xfebbbbbb`) at (left + 6, top + 46), 100 × 100, texels + (128, 128);
  common image 47 at (left + 40, top + 80), 32 × 32; the seeds (`0x4288f0`) at size S + 20 at (left + 90, top + 70),
  in `0x7f676f` with the shadow `0x8b1828` when it is the cursor's; then the font's colour A << 24.

### 7.10 Page 5, a saved game's menu

Second base (§7.5), enter `0x473390`; update `0x476dd0`: the clocks, then the second base's update; draw `0x476ed0`:
the panel (0, 1, 1) and the second base's list; flags 3, so back closes the frame and returns 0x1c. None of its
actions (44, 45, 46, 4) fades the frame out (§7.5's table `0x4735f0`).

### 7.11 The end of a level

`0x4079f0(fade)` on the App, called by the VM's message 1076 (`0x44aab0`) and by the key sequence below. Nothing while
a request is pending (`App+0x158`). A level started from the level select (`App+0xec`, §7.19): RequestLevel(0.5, 16,
0, 0x26) and `App+0x190` |= 0x20.
Else, by the level `App+0xe4`:

- MG_01, MG_03, MG_05 and MG_06 (1, 5, 10, 12): when `_ftol` of the player's `+0xb84` (`[App+0x9c]+0xb84`, the
  mini-game's time, set by message 349 and read by 348) is at most 0 the mini-game is played again,
  RequestLevel(0.5, lv, 1, 1), and nothing more.
- Level_08 (13): the difficulty `[0x534cf0]+0x3f4` goes up by one; at 4 it stays 4 and the progress's `+0x1c` = 1; the
  progress's level is 0.
- The Garden and 15: the progress's level unchanged. LvlMenu 16: App::NextLevel instead, nothing more.
- Any other: the progress's level is lv + 1 (`0x479cd0`).

Then the progress's `+8` = the difficulty, page 6 after MG_02 and MG_04 (3, 8) or page 0x21 after the others,
`0x401d60(0)` (the front end over the level: the world stands) and `App+0x190` |= 0x20 (read only by `0x407e50`, the
player's hurt handler `0x453890`: not ported). After page 0x21 come page 6 (save?), 7 or the save, 9 and page 0x2b
(§1.2), then App::NextLevel.

**The key sequence** `0x404120` (App::Frame, the table `0x4c57a0`, codes 0 left, 1 right, 2 up, 3 down): any other
code pressed or held starts a sequence again. Left, left, up, up, right, right, down, down: the level ends,
`0x4079f0(0.5)`, but not on levels 15 or 16. Down, down, right, right, up, up, left, left on page 5 of level 16: all
16 bytes of the progress's `+0xc` set at no cost, sound 0x6e. The recomp has both (`src/view.c`, `cheats`).

### 7.12 Page 0x21, the level's seeds

Enter `0x477ae0`: the panel's B = 0 and state 3 (it slides in), `+0x18` (the clock) = 0, `+0x1c` = 1000, `+0x20` =
`[0x5593e0]` (the seeds taken in the level), `+0x24` = the progress's seeds, which go up by `+0x20` at once, `+0x30`
(the scale) = 1, `+0x34` = −10, `+0x28` the level's name (string 0x2f2 + level for 1..13, else 0x2f2). Update
`0x477c40`: its clocks += dt; the panel's clocks (`0x44eb20(5)`, with the dt `[0x4cb994]` the last page stored), the
panel (0, 0, 1, 0), the draw; the scale: from 0.2 s to 0.3 s after a pulse began it grows to 1.5, then falls back at 10
a second. While seeds are left, confirm held (`0x4841d0`) sets `+0x3c` (fast) and the update returns 0; otherwise
confirm pressed (`0x484210`) returns 3.

Draw `0x477d30`: every 0.01 s while seeds are left one moves from `+0x20` to the count `+0x24`'s display; a tick
counter resets every 7 (4 when fast) and a pulse starts on tick 1. The quads: common image 9 (the glow, additive) at
(212, 142), 128 × 128; image 47 (the seed) at (260, 190), 32 × 32, texels (0, 63) + (64, −64); the same glow and seed
scaled by `+0x30` about (232, 342). The text: "x" (0x319), string 0x18's second code and the seeds left at size 30
(shadow at (302, 187), the text at (300, 185)); the total at size 60 (shadow `0xff8b1828` at (282, 302), text
`0xff7f676f` at (280, 300)); the level's name between two 0x15 codes, fit to 500 × 50 at size 10 and up, at
y = 140 − h. The burst's sound plays ([SOUND.md](SOUND.md) §6) after the burst `0x4941c0(280, 190, 2000, 230, 350, 0)` (tick 1),
which the page's draw runs with the pool's group 0 (`0x472d80(0)`, `0x477e57`) after the count, before the glows; the
enter and the confirm clear the pool (`0x472e10(-1)`). Ported in step 165 ([HUD.md](HUD.md) §8.1).

### 7.13 Page 0x2b, the Garden's question

Items: 0x73 (the question), 0x01 (blank), Yes (14), No (15); the top 0.4. Enter `0x4783c0`: when the progress's
`+0xc` bytes 0..11 are all set the answer `+0x18` = 15 at once and the panel goes to state 4. Confirm `0x4784f0`, only
while there is no answer: B = 0 (or 1 − B when the panel was moving), state 4, the answer = the base's confirm; up and
down are refused once answered. Update `0x478440`: the clocks; while there is no answer,
common image 128 (the Garden) at (100, 100), 220 × 220, texels (0, 0) + (127, 127), then the base update; once
answered and B past 1.5, state 0 and the answer is returned; else the panel (0, 0, 1, 0).

### 7.14 Page 0x20, the character

Enter `0x475f90`: `+0x70` the level's name (as page 0x21's); six entries of 12 bytes from `+0x18`, {string, HUD sprite,
open}: Strawberry (0x60, sprite 0x15, always), Lemon Meringue (0x64, 0x16, the progress's `+0xc` byte 0), Ginger Snap
(0x65, 0x17, byte 1), Orange Blossom (0x63, 0x18, byte 4), Raspberry Torte (0x62, 0x19, byte 2), Angel Cake (0x61,
0x1a, byte 3); `+0x60` (the slide), `+0x64` (the character), `+0x68`, `+0x6c` (the offset) = 0. Update `0x476160`: the
base update, then step = fistp(dt × 500); slide 1: offset += step, at 100 the character goes down by one (5 after 0);
slide 2: offset −= step, at −100 up by one (0 after 5); then offset and slide 0. (The port carries on what the
rounding loses, [FRAME_RATE.md](FRAME_RATE.md) §4.) Right (`0x476af0`) sets slide 2 unless
it is 1, left (`0x476b20`) slide 1 unless it is 2; confirm (`0x476b50`) returns 3 when the character shown is open, else
sound 0x43 and 0; up and down nothing.

Draw `0x476200`: the panel (0, 0, 1, 0); string 0x5f at size 50, y 110 (shadow `0xff241135`, text `0xff7f747e`); the
carousel through the HUD's `0x457c10` at y 250 (a locked character's sprite 27), with the pressed arrow (66 × 88) while
sliding; the two arrows (60 × 80, common image 117, `0xfe404040`); the name at size 30, y 330 (shadow `0xff4b1828`,
text `0xff7f676f`, or `0xffff3030` locked); two padlocks 30 × 30 at (pen − w − 26) and at the pen, y + 6, texels (56 open
or 1, 184) + (53, 53), `0xfe7f7f7f`; the level's name as page 0x21's at y = 110 − h.

Its action 3 sets `App+0x17c` = 5. `0x44fc30` (vtable `+0x54`) maps `+0x64` 0..5 to −1, 0, 1, 3, 2, 4, and `0x451ba0`
puts that in the player's `+0xba4` (the friend she plays) and swaps among the friends at `+0xb8c`. Its end
(`0x451cae`) points her controller's `+0x54` and her face (`+0xc58`, `0x47c640`, which rescans the face's tags) at the
one worn, then drops the controller's request (slot 6, `0x4359d0`): what her next update posts starts again, a sync
clip from 0. The count runs in Game::Frame after its VM tick, so on a level started under the page (Level_03) the fifth
frame after the one that closes the page puts it on: her rise 20 (clip 1005), posted by the script's jump at 0.17 s,
restarts at 0.18 s. The recomp draws the HUD's icon by it (`src/view.c`, `w->outfit`) and drops the request
(`char_tick`, step 110).

**The model swap** (step 169). The friends are the objects of **332 [player, obj]** (`0x4543e1`; every story level
sends five from its init, Level_03's 658..662): each is posed and goes to `+0xb8c + (b − 1) × 4` for the first bit
`1 << b`, b = 1..6, that a mesh node's tag holds (`0x435360(1 << b, m, 2)`), gets her mocap set (`0x435900(her
+0x94)`), `+8` bit 0x20, `+0x128` | 0x61, a shadow, a blender with her automatic blends and kind 1 in its class word,
which keeps it out of the render loop. `0x451ba0` detaches them all (`0x413b10`); the one worn takes her clock's
fields `+0xc0..+0xcc`, `+0xd4..+0xfc`, and becomes her controller's `+0x54`, her face's object and her body
(`0x452ee0(0)`: the frame poses and draws it, `0x402d90`); each update's end (`0x451ce0`) copies her `+0xc`, rows and
`+0x134` into it and re-cells it. Her own model is then never drawn. The port (`friend_add`, `friend_wear`) draws her
slot with the friend's model and instance, keeps her own scale and keeps the friends detached from 332 on. Level_03's
friends 0..4 are slots 660, 659, 661, 662, 658; with `--character 1`, 2 and 3 she is drawn as the friend the HUD's
icon shows. `--character N` (0..5, page 0x20's carousel) picks one for a `--view` run.

### 7.15 Page 0x1f, the end of the game

App::NextLevel after Level_08: RequestLevel(0.5, 16, 0, 0x1f), so it shows on LvlMenu, with App::StateMachine's
fades only (no backdrop) and the world running (§1.1). Its one item (`0x4d10b8`: string 1, a label) is never drawn:
the update `0x478610` does not call the base update, so there is no input but its own confirm.

Enter `0x4785b0`: `+0x1c` (hold) = 1; `0x471230(0)`: the credits' object `[0x559e48]` = `0x559e44`, done
`[0x559e50]` = 0, the scroll `[0x559e4c]` = 0; `+0x20`, `+0x24`, `+0x30` = 0, `+0x2c` = 1, `+0x38` (the picture
shown) = `0x0101000b`, `+0x34` (the next) = `0x0101000c`; the base enter; `+0x28` = 0; the HUD particles cleared
(`0x472e10(-1)`) and ten started at (135, 315) (`0x49b710`). Nothing runs or draws them on this page (`0x472d80`'s
callers are the HUD's two, the music page's `0x474354` and the tally's `0x477e57`), so they wait until the confirm
below clears them; the port does the same (step 165).

Update `0x478610(dt)`: `+0x20` and `+0x24` += dt. Holding (`+0x1c` 1), past 5 s: hold 0 and `+0x24` = 0.
Cross-fading (0): from 0.7 s, hold 1, the shown picture = the next, `+0x30` = 0, `+0x24` = 0 and the next goes up by
one (after `0x01010020`, `0x0101000b`); before, the alpha `+0x30` = fistp(t × 1.4285714 × 254). The pictures are the
level bank's (LvlMenu.rck) images by the low 16 bits, 0x0b..0x20: the shown one 640 × 480 at (0, 0), texels (0, 0) +
(512, 383), `0xfe808080`, flag `0x107` (`0x421a20`); while the alpha is above 0 the next over it in alpha << 24 |
`0x808080`. Then the flying picture: image 0's (0, 147) + (378, 199) at 302 × 159, x = 1200 − fistp(`+0x20` × 0.1 ×
1500), y = 120 + fistp((1 − cos[fistp((`+0x20` + 0.5) × 256) & 511]) × 30) (the table `0x5cc814`); `+0x20` is set
back to 0 past 20 s, after these are taken. Then the credits `0x471260`; confirm (`0x484210(6)`) clears the
particles and returns 3. Else `+0x28` += dt, and once the credits are done `+0x28` = 0, hold 1, `+0x24` = 0; the debug
line "Sec %f, Sprite #%d" (`0x42de10`).

**The credits** `0x471260`: the object `0x559e44` (vtable `0x4beac8`: `0x471710` the table `0x4cf770`, `0x471210`
the count 79) holds entries of 0x18 bytes {string or picture, scale, colour, w, h, flags}. All 79 are text (flags 9:
text, right-aligned), scale 0.8, `0xfeffffff`: strings 0x32f..0x365 and 0x367..0x37e. The code also draws pictures
(flags 2: the level bank's image, w × h by the scale) and aligns at x 32 (4), centred (0x10), or about a quarter or
three quarters of the width (0x20, 0x40), but no entry uses them; not ported. The scroll += the frame's dt
(`[0x50d174]+0x28`) × 25; the font's colour `0xfeffffff`; y = 480 − scroll. For each line: shown unless −(a line's
height at size 39) > y (any line shown is noted); past y 512 the loop stops. A string that starts with string 0xb's
code takes its size from the next code: string 2's 1.5, 3's 1.1, 4's, 5's and 8's 1.3, 9's 0.7, others 0.8 (the two
codes skipped); else 0.8; the size is that × 26. The shadow `0xff000000` at (x + 1, y + 1), the text in the entry's
colour at x = 640 − w − 32, y; then y += a line's height + the gap. When no line was shown, the scroll = 0 and done =
1 (the page then holds its picture from 0 s), else done = 0. The recomp uses the update's dt for the scroll.

### 7.16 Page 0x2a, the bonus area

The second base (§7.5) with the items of `0x4d0ff8`: Recipes (0x28, flags 0x401, action 6), Trailer (0x29, 7), Music
(0x66, 8) and Play a level (0x2a, flag 1, 9). The enter `0x478310` sets the locks (value 1 locked): Recipes unless one
of the progress's bonus bytes 6..9, Trailer unless byte 5, Music unless byte 10 or 11; then the second base's enter. The
update is page 5's `0x476dd0` (the clocks, the second base); the draw `0x4782c0` the panel (0, 1, 1, keep 1) and the
list. Its confirm `0x4782e0` starts the panel's flash (§6) for Music and Play a level. Flags 3. The trailer (action 7)
is App's video state (§1.2, [VIDEO.md](VIDEO.md) §3): the music stopped, `Videos\10.avi` (20 in French) played, then
the page's enter again and the title music.

### 7.17 Pages 0x28 and 0x29, the recipes

**0x28**: the second base with "Choose a recipe" (0x1e4, a label) and four recipes 0x1e5..0x1e8 (0x401, actions
0xa..0xd); the enter `0x476df0` locks recipe i unless the progress's byte 6 + i. Update `0x476dd0`, draw `0x476ed0`
(panel (0, 1, 1, 0)); the confirm `0x476ef0` flashes on any action but 0 and 0x1c, so page 0x29 opens in state 1.

**0x29** has no items. The enter `0x476f20`: the panel's state 0 and B 0, the page, recipe, state 0 (the warning),
the last page 1 and the clock 0.1. Vtable `+0x54` (`0x44fbe0`) sets the recipe; recipe 0 has three pages. The update
`0x4773c0` runs no base update (so `[0x4cb994]` keeps the last page's dt) and reads its own input: on the warning,
confirm after 4 s gives the recipe (state 1, clock 0.1); then right and left turn the pages (the clock 0 when one
turns, the arrow's side kept), back returns 0x1c. The draw `0x476f60`: the panel (0, 0, 0, 0); B += dt; the level
image 3 at (300, 170), 255 × 255, its alpha B × 3.33 × 170 to 0xaa at 0.3 s. The warning: strings 0x2ec..0x2f1 at
size 30, centred from y 100, the shadow `0xfe4b1828` at +1, the text `0xfe7f676f`, a line 0.8 cell down. A page:
fifteen lines, strings 0x1e9 + 45 recipe + 15 page, size 20 at (80, 50) (shadow at (81, y + 1)); the arrows (the
panel's texels (0, 430) + (±60, 80), flag `0x207`) centred at (50, 240) and (590, 240), scaled 1.3, the one pressed
1.4 and `0xfe808080` for 0.1 s, the left one `0xfe101010` on the first page, the right one on the last, else
`0xfe404040`.

### 7.18 Page 0x25, the music

Items `0x4d0d50`: Sweet Dreams (0x2e8), Sweet Dreams Finale (0x2e9). The enter `0x4740b0`: the panel's state 0 and B
0, its clocks 0, open 1. The update `0x4740e0`: the one shown is open by the progress's byte 10 + the cursor; its
clocks (the arrows' +0x18, the pictures' +0x1c, +0x20) += dt; the panel's clocks; the base update. Up (`0x4748f0`)
moves up and lights the upper arrow, down (`0x4748e0`) the lower; confirm (`0x474810`) on an open one plays the
music (0x12 / 0x13, `0x42d300`) and, after `0x472e10(-1)`, the particles `0x49b710` at (135, 275) (the notes,
[HUD.md](HUD.md) §8.1), returning 0; back (`0x4748b0`) the menu's
music again and 0x1c. The draw `0x474150`: the panel (0, 0, 1, 0); t = +0x1c × 0.1 (back to 0 past 10 s): the level
image 0's picture (298, 0) + (213, 131) at (1000 − ftol(2000 t), ftol(20 c0) + 160), 170 × 105, `0xfe606060`, and
(0, 147) + (378, 199) at (1200 − ftol(1500 t), ftol(20 (1 − c1)) + 30), 302 × 159, `0xfe808080` (c0, c1 as the
panel's); common image 85 at (40, 251), 164 × 229, texels (130, 80) + (126, 176); the up and down arrows (the panel's
arrow turned, free quads at x 280..360, y 210 and 290, flag `0x207`, lit `0xfe808080` for 0.1 s, else `0xfe404040`);
the name at size 30 centred at y 255 (shadow `0xff4b1828` at +2, the text `0xff7f676f`, or `0xffff3030` locked) with
a padlock 30 × 30 each side (y + 6, u 1 locked, 56 open); "Music" (0x66) at size 50, y 140.

### 7.19 Page 0x26, the level select, and `App+0xec`

Items `0x4d0d70`: the fourteen levels' names 0x2f2..0x2ff in the order played, actions {0x1d, 0x26, 0x1e, 0x27, 0x1f,
0x28, 0x20, 0x21, 0x29, 0x22, 0x2a, 0x23, 0x2b, 0x24}; size 22. Opened by page 0x2a's Play a level. The enter
`0x474910`: the panel's state 0 and B 0, the clocks 100, the progress's difficulty and level, the difficulty chosen =
the progress's. The update `0x474970`: the highest difficulty allowed is the progress's, one less from the progress's
level on unless the game is done (`+0x1c`) or the difficulty is 0; the chosen one kept below it; the base update.
Up and down (`0x4752b0`, `0x4752a0`) move the cursor, right and left (`0x4752c0`, `0x4752f0`) the difficulty. Confirm
`0x475320` refuses a level past the progress's at difficulty 0 (sound 0x43), else sets the difficulty
(`[0x534cf0]+0x3f4`) and returns the item's action. The draw `0x4749d0`: the panel (0, 0, 1, 0); the level's picture
(LvlMenu.rck {33, 41, 34, 42, 35, 43, 36, 37, 44, 38, 45, 39, 46, 40}) at (60, 120), 160 × 160, texels (0, 0) +
(127, 127); the up and down arrows at y 110 and 190; the name as page 0x25's at y 155 (red, padlocked: past the
progress's level at difficulty 0); the left and right arrows at (130, 320) and (450, 320), 59.5 × 79.5; five
difficulty marks (the level image, (195 + 50 j, 333), 50 × 50, `0xfe808080` up to the chosen, else `0xbe101010`),
a padlock on each past the highest allowed; "Difficulty" (0x54) at size 40, y 260, and string 0x45 at size 50, y 60.

RequestLevel (`0x4079a8`) sets `App+0xec` = 1 when the level asked is not 15 or 16, `App+0` is 0 and the current page
is 0x26; else 0. With it set, a level's end (`0x4079f0`, §7.11) goes back to the level select: RequestLevel(0.5, 16,
0, 0x26).

### 7.20 The pages the PC never opens: 0x1b, 0x1c, 0x22, 0x23, 0x27, and page 0's action

No `GoToPage` (`0x44dca0`) with a constant and no RequestLevel page (`App+0x164`, only ever 0x17, 0x19 or a request's)
names 0x1c, 0x23 or 0x27. The other two are named, but their conditions never hold on the PC:

- **0x1b**: App::Frame (`0x403ffd`), after the pause key's test: when pad 0 (`[App+0x14]`, the object `0x4844a0`
  makes, vtable `0x4bee94`) is there and its `+0x20` answers false, after frame 70 (`App+0xc8`), `App+0xdc` = the
  current page (−1 without one; on pages 0x1b, 0x24, 0x17 and 0x19 nothing happens), then with App's state 1 and
  `0x44bad0` allowing it, `0x401d60(0)` and page 0x1b. The PC's `+0x20` is `0x406600`, which always answers 1. The PS2's
  "the controller was taken out" page.
- **0x22**: the options' action 0x1b (`0x408cac`), which none of their three items (`0x4d1180`: two sliders with
  action 0 and Continue's 3) gives.

They are ported anyway, and compared by making the original's GoToPage(2) open them (`tools/menucmp.py --force`, §8).

**0x1b and 0x1c** are base pages (update `0x44ddc0`, draw `0x44df50`, enter `0x44dd20`, flags 0) with three items:
strings 0x41, 0x42 (labels) and 0x43 (flags 1, action 0), at the top 0.4 (`0x44fca0`). They only differ by App::
StateMachine: on 0x1b the pause key goes back (page `App+0xdc`, or the game), on 0x1c it goes to the language page.

**0x22** (enter `0x477840`: the base's; flags 3 `0x478ef0`): update `0x477850`: the action 0, the base update, then
`0x44eb20(5)`. The draw `0x477880`: the panel (0, 0, 1, 0); `[0x50c570]` (the white texture, uv 0, flag `0x107`) over
the screen in `0x80000000`, then in `0xff800000` the frame (16, 16) 608 × 8, (16, 16) 8 × 448, (16, 456) 608 × 8 and
(616, 16) 8 × 448; the action 0; string 0x35 (`0x446ec0(0x20035)`): from size 30 the font's size is set, the string
measured (`0x428c10`) and the size made one smaller (`0x4bb250`) while the width is above 560 (`0x4beb9c`); it is drawn
at the last size set, at (W / 2 − w / 2, H / 2 − h / 2), colour `0xfeffffff`. The arrows do nothing (`0x406480`);
confirm `0x477aa0` returns 3 with sound 0x3f, back `0x477ac0` 0x1c with sound 0x40.

**0x23** (enter `0x4774f0`: the base's, `+0x18` = 5): the draw `0x477510`: `[0x50c570]` over the screen in
`0xfe000000`; `+0x18` −= `[0x4cb994]` (the update's dt); the action 3 once it is at most 0 (`0x4bb23c`), else 0. Its
one item is a label. App::StateMachine draws only the fades before it (§1.1).

**0x27** (enter `0x472f00`: the base's, `+0x18` = 0; confirm `0x472f20` returns 0): the draw `0x472e40`: input off
(`+8` = 0); `+0x18` += the frame's dt (`[0x50d174]+0x28`); the action 3 once it is above 3 (`0x4bb288`), else 0; then
the HUD's sprite 20 (`0x4cde28`: common image 0x38, texels (0, 255) to (255, 131), upside down) through `0x457b50` at
(320 − `fistp`(255 × 0.7), 240 + `fistp`(−124 × 0.7)) = (142, 153), scale 1.4 both ways, `0xff808080`, flag `0x107`:
centred, 357 × 174.

**Page 0's action** (`0x4081cb`) runs every frame (§1.2): the object at `App+0xb8` is an input recorder (`+4` its
mode: 1 replaying, 2 recording, `0x409ed0`; `+8` the frames recorded, `+0xc` the frame played, `0x40a0a0`). Outside a
replay `+8` and `+0xc` are 0, so page 0 asks for LvlMenu's page 1 at once. The recomp has no recorder and does that.

## 8. How it is checked

`tools/menucmp.py --page N` runs the original under `tools/vmtrace.py`. It logs each page `GoToPage` (`0x44dcb0`)
opens and answers "confirm" (`Input::Pressed` 6 or 0xb from `0x408000` or `0x44ddc0`) once a second until page N
opens. Once page N has shown for `--wait` seconds, it asks the shim for a shot (`STRAWBERRYRE_SHOT`, `.req`). The
shim's "menu" line gives the page, the cursor (page 0x24: `+0x18`), A, the pulse and the twenty sparkles' counters,
read at the frame's first 2D draw. The 2D is flushed after the menu's update, so these are the values drawn with.
`StrawberryRE.exe --view LvlMenu --menu-page N --menu-sync` applies them at its shot frame, at the original's
backbuffer size, and `tools/textcmp.py` compares the q2d lines in order. The script also logs which of App's fades
and black screens draw on the page.

`--keys P:A,A,..` answers other actions on page P (one a second) instead of confirm, so `--page 0x1d --keys 2:3,3,6`
reaches the options and `--page 0x1e --keys 2:3,3,3,6` the quit page; the page before is passed as `--menu-from`.
The shim's line also gives the update's dt `[0x4cb994]` (page 0x1d moves its clock after the draw), the volumes, the
second base's state and page 1's state and clock; with `--menu-sync`, `--view` first runs the page for 5 s (its
intro, the frame) and draws the shot frame with the original's dt.

Results (2026-12-05, 1024 × 768): page 0x24, 10 / 10 textured quads equal (the fade, the backdrop, eight flag and
name quads); page 0x02, 134 / 134 equal (the backdrop, the sparkles, the panel, the pictures, the logo, the title,
and the four items with the pulse). Page 0x01 equal at every step of its intro: 8 / 8 at 0.6 s (the panel sliding),
340 / 340 at 1.4 s (the logo fading in), 341 / 341 at 1.8 s (the pictures sliding), 343 / 343 at 2.3 s (the flash),
339 / 339 settled. Page 0x1d from the main menu 158 / 158 (the volumes 30 and 80, the sliders' arrows), page 0x1e
from the main menu 42 / 42 (the frame open, the label, Yes, No).

**In a game** (`--level NAME`): the original is warped into the level (`vmtrace.py --level`) and the pause key is
answered in App::Frame's own test (the call at `0x403fd9`, returning to `0x403fde`) once a second from
`--pause-after` seconds (12) after the level's code is loaded, until page 0x1a opens; `--keys 0x1a:..` steers from
there. At every page update (`0x44dc80`) the script reads, before the update runs, the current page's object (0x50
bytes), the frame `0x559e98` (0x6c), the pulse, the panel's clocks and state, `[0x4cb994]`, the sparkles, the volumes,
App's four fades (`App+0x100`) and the update's dt, keyed by App::Frame's counter `App+0xc8`. The shim's "menu" line
gives that counter for the shot frame, and its snapshot goes to `--view LEVEL --menu-page N --menu-raw` with the
camera and the level's code time; `--view` puts it in place at its shot frame (`menu_set_raw`) and runs that frame's
update with the same dt. So a page is compared mid-way as well as settled.

`--save FILE` (a `game.sav` made by `tools/savegame.py`) is copied to the original's folder as `game.sav` for the
run (and taken away after) and given to `--view` as `--save`. Results (2026-12-05, 1024 × 768, a save with slot 0
Level_03 at difficulty 2 with 123 seeds and slot 2 Level_07 with 57): page 3 from Continue (`--keys 2:3,6`), 189 /
189 (the four frames, the two games' text and marks, the free slots' flat middles, the heading); page 5 from slot 0
(`2:3,6;3:6`), 63 / 63; page 8 without a save, 121 / 121; page 0xb with the save's version changed, 46 / 46. The traces
show the same pages in turn: 0x02, 0x0c, 0x03 (or 0x0b after the "obsolete" line).

Results in a game (2026-12-05, Level_02, 1024 × 768, paused about 9.6 s into the level's code): page 0x1a 2 / 2 in its
flash (state 0, 0.3 s), 10 / 10 with the frame opening (state 0, 0.8 s), 29 / 29 settled (state 1: the fade from
black of 9.19 s standing at alpha 0x8f, the backdrop, the sparkles, the panel, the frame and the three items), 11 / 11 after Continue
(state 2, its flash) and 1 / 1 as it closes (state 3); page 0x1d from the pause page 66 / 66 (the volumes 30 and 80);
page 0x1e from the pause page 40 / 40.

**After a level's end** (`--end-after S` with `--level`): in place of the pause key the script calls the level's end
in App::Frame's test (the call at `0x403fd9`: return address `0x403ffd`, the argument 0.5, `ecx` the App, `eip`
`0x4079f0`) S seconds after the level's code is loaded, as message 1076 or the key sequence does; `--keys` steers on
from page 0x21. `--view-level NAME` gives `--view` another level than `--level` (page 0x20 shows over the next level).
`tools/textcmp.py` now also requires the positions within 0.5 px and the texels within 0.001. Results (2026-12-05,
Level_02, 1024 × 768): page 0x21 61 / 61 (`--end-after 12`, the panel sliding in, the count done); page 0x2b settled
103 / 103 and sliding out after No (state 4, B 0.58) 8 / 8; page 0x20 over MG_02 settled 139 / 139 (0.000 px), after a
slide to a locked character 126 / 126, mid-slide (offsets 29 and 44) 126 / 126. The other pages' results above are
unchanged.

**The end of the game**: the snapshot also gives the credits' scroll `[0x559e4c]` and done `[0x559e50]` ("scroll"),
which `--menu-raw` applies. `--level Level_08 --end-after 12 --keys "0x21:6;6:6;7:2,6;0x2b:3,6" --view-level LvlMenu`
reaches page 0x1f (0x21, "Do you want to save?" No, "Cancel save?" Yes, 0x2b No, App::NextLevel). Results
(2026-12-05, 1024 × 768): 8.1 s on the page (holding picture 0x0c, scroll 203, the first heading and two lines)
116 / 116 (0.000 px); 5.4 s (cross-fading to 0x0c at alpha 139) 87 / 87; 45 s (four headings in their larger size, six
names, a cross-fade) 347 / 347. Unchanged: 0x24 10, 0x01 339, 0x02 136, 0x1d 160, 0x1e 42, page 3 with a save 189, page 5
63; in a game 0x1a, 0x1e, 0x21, 0x2b (both), 0x20 (both).

**The bonus area** (`--slot I` gives `--view` the save's slot I as its progress; `tools/savegame.py --owned` sets a
slot's bonus bytes): with a save whose slot 0 has bytes 5, 6, 8 and 10, `--keys "2:3,6;3:6;5:3,3,6"` reaches page
0x2a; keys given for the target page are answered too (the wait starts after the last). `--raw` takes the snapshot of
§8's game path on the front end as well, so a page is caught mid-way. Results (2026-12-05, 1024 × 768, all 0.000 px):
page 0x2a 51 / 51; 0x28 125 / 125; 0x26 112 / 112, and from slot 2 (Level_07, difficulty 0) at the last level, red and
padlocked, 114 / 114; 0x25 48 / 48; 0x29 the warning 177 / 177 and recipe 0's third page 1330 / 1330; with `--raw`
page 0x28 0.15 s after a recipe is chosen (the flash, state 1) 132 / 132, and page 0x2a 0.3 s after Music (state 2,
the panel kept) 11 / 11. Unchanged: 0x24 10, 0x01 348, 0x02 134, 0x1d 158, 0x1e 41, page 3 186 and page 5 60 with the
bonus save; in a game 0x1a 28.

**The pages the PC never opens** (§7.20): `--force P:Q` turns the original's first GoToPage(P) into GoToPage(Q) (the
manager's page pointer Q written over the argument before the call runs), so `--force 2:Q` opens page Q from page 1
in place of the main menu. Results (2026-12-06, 1024 × 768, all 0.000 px): page 0x1b 317 / 317 (the backdrop, the
panel's sparkles, the three lines), 0x1c 317 / 317, 0x22 53 / 53 (the panel, the darkened screen, the red frame, string
0x35); with `--raw` (the page's clock `+0x18` from the original) 0x27 after 1 s 2 / 2 (the backdrop, the picture) and
0x23 after 2 s 1 / 1 (the black screen). In a game, `--level Level_02 --page 0x1b --force 0x1a:0x1b` (the pause key's
page 0x1a made 0x1b) 319 / 319. The original goes from 0x27 to 0x26 by itself (`--page 0x26 --force 2:0x27`, 117 / 117),
as `--view` does after 3 s, and from 0x23 to RequestLevel(0.5, 16, 0, 1) after 5 s. Unchanged: 0x24 10, 0x02 134,
0x1d 161; in a game 0x1a 28.

## 9. Not ported

- Page 4 after a level and page 0x21 while it counts are not checked against the original, nor is the end of the game
  (`0x407dd0`: a level request without a level, after which the run ends). The input recorder `[App+0xb8]` that page 0 waits on (§7.20) and its capture mode. The
  credits' picture entries and other alignments (in no entry).
- The mini-game's countdown of `+0xb84` (`0x47e813`); `App+0x190` bit 0x20's reader.
- The pad's value in the slots (`[0x559fd8]+4`): the recomp keeps what the file had.
- The other fade starters (`0x45f36f`, `0x45f547`, `0x47ef1e`).

## 10. The progress and `game.sav`

**The progress** `App+0xc0` (0x20 bytes, also `[0x55869c]`; `0x45ead0` clears it): `+0` the level index to play
next, `+4` the seeds (`0x45eb80`), `+8` the difficulty, `+0xc` 16 bytes the bonus pages read (`0x45eb90`; 6..9 the
recipes of page 0x28; `0x45eb50(i)` sets one and takes off its cost, `0x45eaf0`: 300, 400, 200, 150), `+0x1c` set
when Level_08 ends at difficulty 4. A new game clears it; the end of a level (`0x4079f0`, message 1076) stores the
next level's index and the difficulty (Level_08 raises the difficulty, at most 4, and starts again at Level_01).

**The save object** `App+0xc4` (`operator new(0xd8)` at `0x4037eb`, ctor `0x45eba0` on the base `0x471720`, also
`[0x559e54]`): `+4` the version `0x60703`, `+8` four progress slots (`0x4717a0(i)`: copy in `0x4717b0`, out
`0x4717d0`, all four cleared `0x4717f0`), `+0x88` four music volumes, `+0x98` four sound-effect volumes (`0x471810`,
`0x471830`, `0x471840`), `+0xa8` four floats, the first pad's `[0x559fd8]+4` (`0x471850`, `0x471860`), and 0x20 bytes
nothing reads. Its vtable `0x4bd78c` on the PC:

| Slot | Function | What |
|---|---|---|
| `+0x04`, `+0x08`, `+0x18` | `0x472f20` | 0 (the PS2's memory card states) |
| `+0x0c` | `0x45ebf0` | `game.sav` opened for reading (`0x4470b0`, flags 5): 0, else 7 |
| `+0x10` | `0x45eca0` | `game.sav` opened for writing (flags 6), `+4` = `0x60703`, the 0xd4 bytes from `+4` written (`0x4471a0`): 1, else 0 |
| `+0x14` | `0x45ed70` | `game.sav` opened, 0xd4 bytes read over `+4` (`0x447160`, the count not checked); 1 when `+4` is `0x60703`, else the log line "Save file %s is obsolete..." and 0 |
| `+0x1c` | `0x47c2d0` | false |

So **`game.sav` is 0xd4 bytes**, the object from `+4`, in the original's working folder. The recomp reads and writes
the same bytes (`src/save.c`), by default in `saves\game.sav` of the game folder (`--save` another), so a copy of the
original's file works there and back. `tools/savegame.py FILE [--set I:LEVEL,SEEDS,DIFF[,MUSIC,SFX]]` prints or writes
one.

Ours, where the original would lose progress or stop:

- **Writing** goes to `game.sav.partial`, which then takes the file's place, so a save cut off leaves the old one whole.
- **Reading** takes only a whole file (0xd4 bytes) of the right version; Continue says "Load failed." for any other.
- **A file that cannot be used** no longer stops a save. In the original, Yes on page 6 comes back to page 6 for ever;
  here page 4 opens with its four slots free, and the save keeps the old file as `game.sav.bak`.
- **The original's progress**: when `saves\game.sav` is missing and the game folder has the original's `game.sav`, the
  start offers to copy it. The original's file is only read.

## 11. The settings pages 0x2c and 0x2d (ours)

The original's options have the two volumes; its resolution and keys were Detect.exe's. Step 192 adds two pages after
the original's 44, in the second base's look (§7.5): `menu_settings` puts **Graphics** and **Controls** before
Continue on page 0x1d, on the front end and in the pause menu. With `--menu-sync` or `--menu-raw` (a comparison with the
original) page 0x1d keeps its three items.

- **Page 0x2c, the graphics:** the resolution, full screen, vertical sync, antialiasing (none, 2x, 4x, 8x), the HUD's
  layout and size (step 194, [HUD.md](HUD.md) §11), Continue.
  Left, right and confirm turn a value over, and it applies at once: `rhi_set_options` makes the main target again
  between two frames (and the pipelines when the samples change). The resolution is the render size; the sizes are
  the display's modes from 640 x 480 up, and the one in use. A window takes the size too; full screen (the borderless
  window F11 gives, or the exclusive one after `--fullscreen`) scales the picture. A sample count the
  device lacks is dropped from the list. Flag 0x1000 of an item is ours: one of several values.
- **Page 0x2d, the controls:** `src/controls.c`'s ten actions (INPUT.md §10) with their key and their controller button,
  Defaults (both columns), Continue. Confirm on a key or a button waits for the new one ("Press a key"): Esc, or the
  other device, leaves it as it was; a refused key plays sound 0x43. The key or button taken does nothing else until it
  is let go. Its frame is centred at y 240, as thirteen lines need the whole height.
- **The text** is ours in the game's font (`src/gametext.c`): each bank's font has its own letters in its own order, and
  the language is told by the number of glyphs (fra 103, eng 94, dan 101, nor 99). Most of the action names are
  Detect.exe's translations; the other words are ours and no native speaker has read them.
- **What is kept:** the graphics in `graphics.ini` in the game folder (`--size`, `--msaa` and `--no-vsync` come before
  it for a run; its `Smooth` and `Renderer` are on no page), the keys, buttons and volumes in `general.cfg`, the volumes on the options' Continue as the original
  does (`0x408511`). A run with `--shot` or `--anim-log` neither reads `graphics.ini` nor writes either file. Back on
  page 0x1d still puts the volumes back after a visit to the new pages.

**Checked.** Page 0x1d under `tools/menucmp.py`, 161 / 161 quads equal from the main menu and 63 / 63 in Level_02. Both
pages in the four languages. A window driven by posted key messages on D3D11 and Vulkan with the validation layers on
(no message): the size, full screen and back, vsync, each sample count, a key taken, refused and cancelled; the files
written and read at the next start. A button taken in the pause menu with `--pad-press`. A new size kept through a
level change. Not tried: a real controller's button, a device without 8 samples, the exclusive full screen.
