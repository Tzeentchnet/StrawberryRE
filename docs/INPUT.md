# The input: the action tables, the keyboard and its keys

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe turns the keyboard and the pads into
the 26 "actions" that the menus, the scripts and the player read, and which keys it binds to them. Ported in
`src/input.c` and used by `src/view.c` (`--view`). Written for ROADMAP Phase 5/7 (2026-12-06), as the first part of
her input: what reads the actions in the game (her walk, her jump, the tools) comes next (§6).

## 1. The objects

App's ctor (`0x403660`) makes, four times, a pad (`0x4844a0`, 0x80 bytes, at App`+0x14` + 4 i) and an **action
table** (`0x483fc0`, 0x218 bytes, at App`+0x24` + 4 i). Each table is listed at `[0x559f98]` + 4 i (count
`[0x559fb8]`), so `[0x559f98]` is App`+0x24`'s. Then a device at App`+0x10` (`0x484570`, 0x28 bytes, not
identified) and the keyboard (`0x484430`, App`+0xc`, also `[0x559fbc]`; vtable `0x4bee6c`, a DirectInput device of
`IDirectInput8A` `[0x55a024]`, its data format `0x4bfa24`, cooperative level 0x16: `DISCL_NONEXCLUSIVE |
DISCL_FOREGROUND | DISCL_NOWINKEY`).

The player's ctor (`0x45075d`) gives her `+0x3e4` = `[0x559f98 + 4 × +0x180]` (`0x451800`, which also hands it to her
steering S, `0x479cd0`): table 0 for player 0.

## 2. The action table (`0x483fc0`)

26 entries of 0x14 bytes from `+0`, then:

| Field | Meaning |
|---|---|
| E`+0` | the value the device gave this frame (±1 for a key or button, the axis for a stick) |
| E`+4` | the seconds it has been held (dt added at each set) |
| E`+8` | a wait: while > 0 the readers answer no. Nothing sets it: 0 at the reset, then −dt each frame |
| E`+0xc` | the state: bits 0..30 are 0 (up), 1 (went down this frame) or 2 (held); bit 31: let go this frame |
| E`+0x10` | the last frame's state (bits 0..30) |
| `+0x208` | the frame's dt (`0x484090`) |
| `+0x20c` | a wait for the whole table, like E`+8`: nothing sets it |
| `+0x210` | the dead zone, 0 (`0x483fc0`) |

- **The reset** `0x484060`: E`+4`, E`+8`, E`+0xc`, E`+0x10` and `+0x20c` to 0 (not the values). App::EnterLevel
  (`0x4069f5`) resets all four tables.
- **The frame's start** `0x484090`(dt): `+0x208` = dt, and each state keeps only its bit 31.
- **A device's value** `0x484130`(a, v). Nothing happens when v > 0 and not past the dead zone, or v < 0 and not past
  minus it (0 itself passes). Otherwise the state becomes 2 when E`+4` > 0 and the last state ≥ 1, else 1, keeping
  bit 31 and the other low bit (`and 0x80000002` / `0x80000001`, then `or`). Then E`+4` += dt and E`+0` = v. A second
  call in the same frame adds dt again.
- **The frame's end** `0x4840c0`: for each entry E`+8` −= dt and bit 31 is cleared; when the state is then 0 and E`+4`
  > 0, E`+4` = 0 and bit 31 is set (let go). E`+0x10` = the state's low bits. Then `+0x20c` −= dt.
- **The readers**, all "no" (0) while `+0x20c` > 0 or E`+8` > 0:
  - `0x484210` Input::Pressed: the low bits are 1;
  - `0x4841d0`: the low bits are not 0 (down: pressed or held);
  - `0x484260`: bit 31 (let go);
  - `0x4842a0`: the value E`+0` (0.0 when waiting).

The states stay in the table after its end, so what runs after App's input frame (the menus, the game, the scripts)
sees this frame's presses, and a key let go is seen in the frame nothing set it.

## 3. App's input frame (`0x403e90`)

Every frame, first in App::Frame:

1. `0x41b590` on `[0x4ec378]`; the keyboard's update (vtable `+0x14`, `0x484310`: the last keys kept, the device
   polled, `+0x204` + k = the keys let go); App`+0x10`'s (`+4`); the four pads' (`+4`).
2. `0x42de10`, then `0x404ba0` (the developer's free camera keys).
3. In the capture mode (`[App+0xb8]+4` = 1, ANALYSE.md) the frame dumper's path. Otherwise:
   - each table's start `0x484090`(dt = `[App+0x68]+0x28`);
   - `0x404b30`: for each pad i present, `0x4043a0`(pad, table i, set) for sets 0 and 1; then for the keyboard,
     `0x404850`(keyboard, table 0, set) for sets 0 and 1.
4. `0x403fd1`: Input::Pressed(0xb) on table 0, in a game (App`+0` = 1) and allowed by `0x44bad0`: the pause
   (`0x407fa0`, MENU.md).
5. `0x403ffd`: pad 0 unplugged (its vtable `+0x20`, `0x406600`, always 1 on the PC: never).
6. `0x4040c1`: the keyboard's Return (DIK 0x1c) let go while App`+0` = 0 (the menus) sets action 6 on table 0 with 1.
7. `0x404120`: the key sequences (§5).
8. Each table's end `0x4840c0`.

### 3.1 The keyboard (`0x404850`)

For set s, the actions 1, 0, 3, 2, then 4 to 16 in turn: when the key of (action, s) (`0x4501c0`) is down (vtable
`+0x18`, `0x484360`), `0x484130`(action, v) with v = −1 for actions 0 and 2, else 1. **Action 17 is never set**: the
loop stops at 16. Both sets go to table 0, so a key bound in both (the arrows: Configuration 2's direction slots hold
the arrow codes, §4) is set twice a frame, and its held time grows by 2 dt (seen live: Left's first frame has
E`+4` = 0.014 at dt 0.0069).

The device keeps its keys under its own codes: the poll stores DirectInput key k at `+4 + [0x4d1d68 + 4k]`, a table
that is k − 1 (0x90 for k = 0), and the settings' keys pass through the same table (`0x450190` → vtable `+8`,
`0x484860`), so a binding is a DirectInput code. A code above 0x100 maps to 0x90, which no key reaches (but k = 0x91).

### 3.2 The pads (`0x4043a0`)

For pad p into table i, set s: axis x (vtable `+0xc`) > 0 → action 1 with x, < 0 → action 0 with x; y (`+0x10`) > 0 →
3, < 0 → 2; the second pair (`+0x14`) → 0x17 / 0x16, (`+0x18`) → 0x19 / 0x18. Then for the actions 0, 1, 3, 2, 4 ..
16, when the button of (action, s) (`0x4501e0`, the code less 0x200) reads non-zero (vtable `+0x1c`), the action with
−1 for 0 and 2, else 1. Ported in `src/pad.c` (§9).

**The pad object** (`0x484a70`, vtable `0x4bee94`, 0x80 bytes) is a DirectInput game controller (`EnumDevices` of class
4, format `0x4bfc2c` = DIJOYSTATE2, cooperative level 9: exclusive, background):

- P`+0xc` is the frame's DIJOYSTATE2 (`0x484c70`: Poll, then GetDeviceState). P`+0x60` holds eight axis slots, filled
  (`0x4848c0`) with the axes the device has, in the order X, Y, Z, Rx, Ry, Rz, two sliders, each set to the range
  ±4096 (`[0x4d2168]`). P`+0x5c` is 1 when slots 2 and 3 are filled.
- **An axis** (`0x484d00`, `0x484cb0`): d = (int)(4096 × 0.3) = 1228 comes off either side and the rest is divided by
  4096 − d, so −1..1 past a dead zone of 0.3. Vtable `+0xc` / `+0x10` read slots 0 / 1, `+0x14` / `+0x18` slots 2 / 3
  (0 without P`+0x5c`). The second stick is thus the device's *third and fourth* axes: an Xbox controller under
  DirectInput has its triggers there, not its right stick.
- **A button** (`0x484e40`, the code less 0x200): 0..0x1f a button; 0x80..0x83 the hat's left, right, up, down
  (`0x484ed0`, each held on its two diagonals too); 0x100..0x107 an axis's positive half and 0x108..0x10f its negative
  half (`0x484fd0`); anything else 0.
- The vibration (vtable `+8`, called from `0x454b80`) is an empty function on the PC.
- **The controller mode does not switch the pads off.** Settings `+0x104` is only read in the capture mode
  (`0x403f15`); step 3's `0x404b30` reads every pad found in every frame. (Read in the code; not tried with a
  controller on the original.)

## 4. The keys (Settings::Load `0x44fdf0`)

The settings object (App`+0xbc`) has the keys at `+0x108` + 8 a + 4 s: action a, set s. Settings::Load reads them
from general.cfg's two tables (read at `0x4d53e8` after the file's 4-byte version: `+0xac`.. and `+0xf4`.. in
SETUP.md's numbering, the file's `+0xb0` and `+0xf8`), slot by slot in Detect.exe's order, only when the keyboard
device exists (`[0x559fbc]`; else all 0):

| action | slot (SETUP.md §1.1) | Configuration 1 (set 0) | Configuration 2 (set 1) | used for |
|---|---|---|---|---|
| 0 | 2 left | ← | ← (the stick) | left; the menus' left |
| 1 | 3 right | → | → | right |
| 2 | 0 up | ↑ | ↑ | up |
| 3 | 1 down | ↓ | ↓ | down |
| 4 | 4 use dream | Left Alt | button 0 | the tool in use (`0x483a50`: Pressed(4)) |
| 5 | 5 | none | none | |
| 6 | 6 jump | Space | button 2 | the jump; the menus' confirm; message 1175 |
| 7 | 7 | Z | button 3 | the menus' back |
| 8 | 8 | X | button 8 | |
| 9, 10 | 9, 10 next / previous dream | Tab, Left Shift | buttons 5, 4 | |
| 11 | 11 pause | P | button 9 | §3 step 4 |
| 12 | 12 centre camera | Numpad 0 | button 11 | |
| 13 | 13 | none | none | |
| 14..17 | 14..17 pan camera | Numpad 4, 6, 8, 2 | none | (17 never set, §3.1) |

`+0x104` is the controller mode: 0 when the file's keyboard-only flag (struct `+0x144`) is 1, else 2 for analog
(`+0x140` = 0) or 1 for digital.

## 5. The key sequences (`0x404120`)

The table `0x4c57a0` (count `[0x4c57f0]` = 2) has entries of 0x28 bytes: the position, eight codes (−1 would end a
sequence early), and a flag pointer (0 for both). Each frame, for each sequence: if its next code was let go
(`0x484260`) on table 0, the position moves on, and at the eighth (or a −1) the sequence completes (position 0; with
a flag, the flag toggles). Otherwise, if any other of the 26 codes was let go or is down (`0x4841d0`), the position
goes back to 0.

- Sequence 0, left left up up right right down down: `0x4079f0(0.5)`, the level's end, unless App`+0xe4` is 15 or 16
  (LvlMenu).
- Sequence 1, down down right right up up left left: on LvlMenu (App`+0xe4` = 16) with page 5 open, sound 0x6e
  (`0x45eec0`) and the sixteen bonuses of the progress opened (`0x45eb50(i, 1)`).

Until step 64 (workdone.md §7) the viewer moved them on presses; they now move on releases, as above.

## 6. Who reads the actions

On table 0 unless said otherwise:

| reader | what |
|---|---|
| `0x403fd9` App::Frame | Pressed(0xb): the pause (§3) |
| `0x40827c`, `0x408e06`, `0x408e48`, `0x44de41`.. `0x44df04`, `0x4773f3`, `0x477427` | the menus' Pressed (MENU.md) |
| `0x401f71` App::BootStep | 0x4841d0(0xb) |
| `0x44ad01` message 1175 | 0x4841d0(6) on `[0x559f98]`: the action button down, 1 or 0 |
| `0x44bc40` the camera feed | the second stick 0x16..0x19 (values: MG_02's circle, and 0x18 / 0x19 the follow camera's height), 0xf and 0x10 (kind 9); [CAMERA.md](CAMERA.md) §2, §3.4, §3.6 |
| `0x47a260` her steering | 0x4841d0 and the values of 2, 3 (y) then 0, 1 (x), while S`+0x129` (PLAYER_MOVE.md §3) |
| `0x453370` her state 0 | 0x4841d0(6): the jump button into the jumper's frame `0x44cc50` (PLAYER_MOVE.md §8.2) |
| `0x454150` | 0x4841d0 of 0, 3, 2, 1, 6, 4: any of her keys down |
| `0x454fb0`, `0x454bc5`, `0x454d59`, `0x455034`, `0x455088` | her update's other tests |
| `0x47dc90` the tool switch | Pressed(10), else Pressed(9) on her `+0x3e4` (TOOLS.md §7.1) |
| `0x483a50` tool 1's use | Pressed(4) on her `+0x3e4` (TOOLS.md §7.2) |
| `0x46bc50`, `0x477c40`, `0x47e2f0` | the mini-games' movers |
| `0x40a0c0` | the input recorder (`[App+0xb8]`, its capture mode): 0x4841d0 and the values of actions 0..0x11 |

## 7. In the port

- `src/input.c`: the table (`input_reset`, `input_begin`, `input_set`, `input_end` and the four readers), the
  bindings (`input_bindings_cfg` reads general.cfg's two tables and its mode, `input_bindings_default` has Setup's)
  and the keyboard's part (`input_keyboard`).
- `src/view.c`: the window keeps the keys by DirectInput code (the scan code, | 0x80 when extended). Each frame runs
  §3's order on one table: the start, the keyboard, Return let go in the menus, `--press` (each code set for one
  frame, `hold` keeps 6 set for 1.5 s), the pause test, the key sequences, then the end. The menus read the table's
  Pressed and 0x4841d0 (their `MENU_KEY` bits), and message 1175 reads 0x4841d0(6). The table is reset with each
  level (the original's `0x4069f5`).
- **So the viewer's menu keys are the original's**: Space confirms (or Return let go), Z goes back, the arrows move,
  P pauses. The free camera keeps WASD, Q/E and its arrows when the game camera is off.
- **Esc is ours** (`menu_escape`): in play it is the pause key, and on the pause page the pause key again, so the game
  goes on. On the main menu it chooses Quit, which asks first. On the other pages it is back: the pages that have no
  back (the title, the questions and the messages with Continue alone) ignore it. Before the menus it skips a video.

**Checked.** Under `tools/vmtrace.py --keys`, App's table 0 after the input frame (`0x4040ff`): Space's first frame
state 1 with E`+4` = dt, then 2 with E`+4` growing by dt; Left from both sets, E`+4` by 2 dt; the frame after the key
goes up, state 0x80000000, E`+4` = 0, E`+0x10` = 0, and nothing the frame after. `menucmp` pages 0x24 and 0x02 are
unchanged (page 0x1d's saved shot already differed before the change), and `--press` still steers LvlMenu from the
language page to the main menu.

## 8. Open

- What the game does with the actions (§6), apart from her walk, half turn and jump (ported 2026-12-06,
  [PLAYER_MOVE.md](PLAYER_MOVE.md) §12) and the tool switch 9 / 10 and tool 1's use 4 (ported 2026-12-06,
  [TOOLS.md](TOOLS.md) §7; `--press` takes `use`, `next` and `prev`) and the second stick's y on the follow camera
  (ported 2026-12-08, [CAMERA.md](CAMERA.md) §2; `--press` takes `camup` and `camdown`): tools 2..4 in use, the
  camera's centre key and its pan keys (the feed reads 0xc, 0xf and 0x10 for kind 9's camera only, which nothing sets,
  so they do nothing in this game), the mini-games'
  movers.
- The device at App`+0x10` (`0x485010`, the DirectInput mouse: a position kept within 640 × 480).
- Controllers that only speak DirectInput (§9).
- The input recorder `[App+0xb8]` and the capture mode (`0x40a0c0`).

## 9. The controllers in the port

`src/pad.c` (step 190). `pad_axis`, `pad_button` and `input_pad` are §3.2's code; what fills the pad is ours: the
first connected **XInput** controller (`xinput1_4.dll`, loaded at run time; a new one is looked for every 2 s). It is
read in every frame while the window has the focus, before the keyboard, into table 0. `--no-pad` leaves it out.
Since step 198 the game reads the keyboard and the controller in each of its steps of 0.01 s, the menus in each drawn
frame ([FRAME_RATE.md](FRAME_RATE.md) §2).

| Controller | The pad's | With general.cfg's default Configuration 2 |
|---|---|---|
| left stick, or the cross all the way | axes 0, 1 | walk; the menus' cursor |
| right stick | axes 2, 3 | the camera (0x16..0x19: the follow camera's height, MG_02's circle) |
| A | button 2 | jump; confirm |
| X | button 0 | use the dream |
| B | button 3 | the menus' back |
| Y | button 1 | (none) |
| LB, RB | buttons 4, 5 | previous / next dream |
| LT, RT | buttons 6, 7 | (none) |
| Back | button 8 | action 8 |
| Start | button 9 | pause |
| the sticks pressed | buttons 10, 11 | (none); centre the camera, which does nothing (§8) |

The numbers are those of the common DirectInput pads of the time, so general.cfg's Configuration 2 (Detect.exe's)
applies to them. Not the original's: the right stick is always the second stick, the cross moves the first stick
(unless a binding uses the hat, 0x280..0x283), and a button let go skips a video, as a key does.

**Checked.** `build.bat padref`, then `build\padref.exe game\Strawberry.exe`: the original's sections are mapped at
their address in a 32-bit process, and its `0x484090`, `0x4043a0` and `0x4840c0` run next to the port's on random pads,
bindings and frame times: 1,000,000 frames, 7,225,511 actions down or let go, every field equal bit for bit (24,574
entries differ in 100,000 frames with one wrong angle put in the port's hat). `--pad-press S:CONTROL[=V][:D][,..]`
gives a controller's state to `--view`, in `--time` runs too: on Level_01 the stick or the cross all the way gives the
arrow key's log byte for byte, a stick at −0.6 a slower walk, at −0.29 nothing; the logos, the language page, the menus and the
pause answer to it in the window. **Not tried with a real controller** (none on the test machine).

## 10. Changing the keys and buttons

`src/controls.c` (step 191) does what Detect.exe's Controls page did: it edits `general.cfg`'s two key tables (§4), which
the original's Settings::Load and `--view` both read. `--controls [DIR]` opens its window (also "Keys..." in the install
window, once the folder has an install); `--config --key ACTION=KEY` and `--button ACTION=BUTTON` do the same from a
prompt.

- **The actions** shown are those that do something in the game: the four directions (keys only: the stick always
  moves her, §3.2), jump, use, next, previous, back, pause. The other slots stay as they are.
- **A key has one action.** The action that had the key takes the old key of the one that gets it, so none is left
  without; a slot that does nothing loses it.
- **The arrows.** Configuration 2 has the arrows as its directions, and the keyboard is read through both tables (§3.1).
  So with Up on W the up arrow still walks, until it is given to another action: its code then leaves Configuration 2
  (0x400).
- **Refused**: Esc, F11, F12 (the viewer's), Enter (always the menus' confirm, §3 step 6), the Windows keys, and Num
  Lock and Pause, whose codes the window's messages and DirectInput give differently.
- **Keys are positions** (scan codes). The window shows the layout's names; `--key` looks a single character up in the
  current layout.
- **The controller's buttons** are §9's numbers. The original reads the controller through DirectInput, where an Xbox
  one numbers its buttons otherwise (A 0, B 1, X 2, Y 3): its buttons there are not those the window names.
- The viewer's own G and C keys give way when they are bound.
- **In the game** (step 192) the options' Controls page edits the same tables, used at once ([MENU.md](MENU.md) §11).
- **The hints** name the player's own keys, or the controller's buttons (step 193, [TEXT.md](TEXT.md) §4.1).

**Checked.** The window driven by posted messages (a key, a held key's repeats, Alt, Tab, a refused key, Esc, a swap,
Save); the saved file's keys through `input_bindings_cfg` and `input_keyboard`, all 256 codes: only the changed ones
differ. In a `--view` window C, bound to the jump, moves a dialogue on and no longer prints the camera. With jump on RT,
`--pad-press` rt gives A's log byte for byte, and A does nothing. Not tried: a real press in the controller's column
(a controller was found, nothing was pressed), and the original with changed keys.
