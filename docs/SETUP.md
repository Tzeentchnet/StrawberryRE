# SETUP.md: Detect.exe / Setup.dll and every field of general.cfg

The original's settings tool is `Detect.exe` (an MFC property sheet: Display, Sound, Controls) plus `Setup.dll`, which
does the hardware detection and writes the file. The design is the same as Woody's (WoodyRE `docs/SETUP.md`), but this
build moved to Direct3D 9 and the block grew from 0x11c to 0x150 bytes. `Strawberry.exe` runs `Detect.exe` when
`general.cfg` is missing (`0x4018e3`). StrawberryRE writes the file itself (`src/gencfg.c`, `tools/gencfg.py`), so
`Detect.exe` never has to run.

Method: static analysis of `Setup.dll` (imagebase 0x10000000; exports `Detect` 0x100022d0, `SaveConfig` 0x100026a0,
`DefaultControlSettings`, `InputDetect`, `WaitInput`, `GetStringFromCode`, `SafeExit`) and `Strawberry.exe` (capstone +
pefile), checked against a `general.cfg` that `Detect_ENG.exe` wrote on Windows 11 (ROADMAP §7 step 4).
`python tools/gencfg.py dump FILE` prints any cfg field by field.

Addresses `0x10xxxxxx` are in Setup.dll and `0x4xxxxx` are in Strawberry.exe.

## 0. Summary

- **File** = magic `0x20092004` (4 bytes) + a 0x150-byte block. Setup.dll keeps the block at `0x10015c80`; the game reads it
  into `0x4d53e8` (`0x401880`). A wrong magic is an error. The game **writes the block back** (`0x4019e0`, called from
  the message loop at `0x409676`), and its options menu stores the volumes in it (`0x408511`, `0x478d9f`). An installer
  must therefore never overwrite an existing cfg.
- **The game reads**: graphic quality `+0x3c`, mode `+0x40/+0x44/+0x48`, `+0x50` (vsync checkbox), the four sound
  switches `+0x68..+0x74`, the two volumes `+0x80/+0x84`, speakers `+0x98`, both key tables `+0xac..+0x138`, and the
  controller mode `+0x140/+0x144`. It ignores the adapter, the device GUIDs and caps, the sound device, the joystick GUID and
  the Language value.
- **The language is not in the cfg** (ROADMAP Q1, §3). `+0x14c` is `HKCU\Software\Eko Software\The Gift : Language`, left
  over from *The Gift*, and nothing reads it.
- **The four `Detect_<LANG>.exe` have identical code.** They differ only in resources (dialog text). Installing
  `Detect_ENG` or `Detect_FRA` changes the dialog language, nothing else.
- **Default mode bug**: Setup.dll records the index of 640x480 while it builds the mode list, then qsorts the list
  (`0x1000205c`) without updating that index. A fresh `Detect.exe` therefore stores whatever mode ends up in that slot
  (1024x768 on the test machine). StrawberryRE chooses the mode on purpose: 1024x768 if the primary display lists it,
  otherwise 640x480, or `--mode WxH`.
- **Full screen needs a listed mode**: `0x41a560` walks the adapter's mode list for exactly w×h and picks a back-buffer
  format from the bpp (32 or 16). Pick a mode the display has. The windowed shim presumably does not care, but that is
  not checked yet.
- **Controller default = keyboard only** (`+0x144` = 1), even when a joystick is found. `--pad analog|digital` turns the
  joystick on in Detect.exe's terms; the game itself reads every pad it finds whatever this says
  ([INPUT.md](INPUT.md) §3.2).
- Same `CoInitialize` trap as Woody: Setup's sound enumeration (`0x10001cb0`) gives up if COM is already initialised.

## 1. general.cfg field by field

"cfg" = offset in the block; file offset = cfg + 4. "Setup" = where Setup.dll's value comes from (defaults `0x10002180`,
copy-back in `SaveConfig` `0x100026a0`). "Detect" = the value `Detect_ENG.exe` wrote on the test machine. "Ours" = what
`gencfg` writes.

| cfg | Setup source | Detect | Ours | Strawberry.exe |
|---|---|---|---|---|
| 0x00, 0x04 | 1 at the end of `Detect` (`0x10002532`, `0x10002538`) | 1, 1 | 1, 1 | not read |
| 0x08 | selected device `[0x100185e0]`; one D3D9 adapter (0) | 0 | 0 | not read |
| 0x0c..0x28 | zeroed by SaveConfig | 0 | 0 | not read |
| 0x2c | 1 (`0x10002774`) | 1 | 1 | not read |
| 0x30, 0x34, 0x38 | device caps tables `0x100276e4`, `0x10027870`, `0x100279b8` | 0, 0, 0 | 0 | not read |
| **0x3c** | `[0x10027b94]`, default 1 | 1 | `--quality`, 1 | display init arg 7 (`0x403a1d` → `0x419ff0`, `[obj+0xc]`). Detect: "Graphic quality" Low / Medium / High |
| **0x40, 0x44, 0x48** | mode list `0x100186d4 + 12·i` (w, h, 32); default meant to be 640x480 (above) | 1024, 768, 32 | `--mode`, 1024×768 or 640×480; 32 | display init args 3–5 (`0x403a39..0x403a4d`) |
| 0x4c | `[0x10027db4]` | 0 | 0 | not read |
| **0x50** | `[0x10027d14]`, default 0 | 0 | 0 | display init arg 8, stored as a bool (`0x41a039`). Detect's checkbox 0x3f2 reads "Disable vertical sync". The windowed path presents with `D3DPRESENT_INTERVAL_IMMEDIATE` whatever its value (`0x41a3df`); the full-screen effect is still to be checked (Phase 2) |
| 0x54 | `[0x10027d64]` | 0 | 0 | not read |
| 0x58..0x64 | never written | 0 | 0 | not read |
| **0x68** | `[0x10027e04]`, default 1 | 1 | 1 | `[0x4caffc]` (`0x403abd`): sound effects on; also `0x450144` |
| **0x6c** | `[0x10027e08]`, default 1 | 1 | 1 | `[0x4cb000]`: music on |
| **0x70** | `[0x10027e0c]`, default 1 | 1 | 1 | `[0x4cb004]`: cinematic sound on (also `0x4020b6`) |
| **0x74** | `[0x10027e10]`, default 0 | 0 | 0 | `[0x4cb008]`: "Invert Left/Right" |
| 0x78, 0x7c | `[0x10027e14]`, `[0x10027e18]` | 0, 0 | 0 | not read |
| **0x80** | `[0x10027e1c]`, default **30** | 30 | 30 | `[0x4cb00c]` → `0x42ce70`; written back by the in-game options (`0x408511`, `0x478d9f`) |
| **0x84** | `[0x10027e20]`, default **80** | 80 | 80 | `[0x4cb014]` → `0x42ce90`, and `[0x4cb010]` = scaled value capped at 100; written back by the in-game options |
| 0x88 | `[0x10027e24]`, default 100 | 100 | 100 | not read |
| 0x8c | sound device index `[0x10027e30]` (default −1, then the enumeration) | 2 | 0 | not read |
| 0x90, 0x94 | DSCAPS of that device (`0x10029234`, `0x10029284`) | 0, 1 | 0, 0 | not read |
| **0x98** | `[0x10027e28]`, default 0 | 0 | 0 | `[0x4cb01c]`: speaker configuration (Detect strings 0x477..0x47f: 0 system default … 8 surround) |
| 0x9c..0xa8 | joystick instance GUID (`0x10012838`, from `InputDetect`) | a DirectInput GUID | 0 | not read |
| **0xac..0xf0** | key table "Configuration 1" (keyboard, DIK codes), `0x100292d4`; default `0x1000f040` | default | default, `--key` ([INPUT.md](INPUT.md) §10) | `0x44fe84..0x450131` through `0x450190` |
| **0xf4..0x138** | key table "Configuration 2" (joystick), `0x1002931c`; default `0x1000f088` | default | default, `--button` | same |
| 0x13c | joystick found `[0x10029364]` | 1 | 0 | not read |
| **0x140** | `[0x10029370]`, default 0: Detect radio "Digital" = 1 / "Analog" = 0 | 0 | 1 for `--pad digital` | `0x44fe4a`: 0 → mode 2 (analog), else mode 1 (digital) |
| **0x144** | `[0x10029374]`, default **1**: "Keyboard" = 1 / "Joystick" = 0 | 1 | 1, 0 for `--pad analog/digital` | `0x44fe2f`: 1 → mode 0 (keyboard only) |
| 0x148 | byte `[0x10029378]` | 0 | 0 | not read |
| 0x14c | `HKCU\Software\Eko Software\The Gift : Language` (`0x10002251..0x100022a9`, 0 without the key) | 0 | 0 | not read |

The two volumes: `+0x80` is the sound effects', which the game hands to `0x42ce70`, and `+0x84` the music's, to `0x42ce90`
([SOUND.md](SOUND.md) §1). Which slider of Detect.exe writes which was not looked at; the writer only needs Setup's defaults.

### 1.1 Key tables

18 slots each, in Detect.exe's order (strings 0x87..0x92, then 0xa7..0xac). Values: DIK scan code; `0x200 + n` = joystick
button n; the arrow codes in Configuration 2 = the stick; `0x400` = no key.

| slot | name | Configuration 1 | Configuration 2 |
|---|---|---|---|
| 0–3 | Up, Down, Left, Right | ↑ ↓ ← → (0xc8 0xd0 0xcb 0xcd) | the stick |
| 4 | Use dream | Left Alt (0x38) | button 0 |
| 5 | (not used) | none | none |
| 6 | Jump | Space (0x39) | button 2 |
| 7, 8 | (not used) | Z (0x2c), X (0x2d) | buttons 3, 8 |
| 9 | Next dream | Tab (0x0f) | button 5 |
| 10 | Previous dream | Left Shift (0x2a) | button 4 |
| 11 | Pause | P (0x19) | button 9 |
| 12 | Centre camera | Numpad 0 (0x52) | button 11 |
| 13 | (not used) | none | none |
| 14–17 | Pan camera left, right, up, down | Numpad 4, 6, 8, 2 | none |

## 2. Display modes (Setup.dll `0x10001f10`)

`Direct3DCreate9`, adapter 0, `EnumAdapterModes(D3DFMT_X8R8G8B8)`. A mode is kept when it is at least 640×480 and its
w×h is not already listed (refresh rates collapse). The index of 640×480 is remembered (`0x10002018`), then the list is
qsorted (`0x1000205c`, compare `0x10001eb0`). The remembered index is not updated, so with no cfg the default is whatever
mode now sits in that slot. When a cfg exists, `Detect` looks its w×h×bpp up in the sorted list (`0x10002469..0x100024a4`).
`Log3d.txt` ("w" mode, `0x10001f17`) is written next to Setup.dll.

## 3. Language (ROADMAP Q1)

The language is chosen **in the game**, not by the setup:

- The game object's `+0x18c` is the language: **0 FRA, 1 ENG, 2 DAN, 3 NOR**. It is set to 1 in the constructor (`0x40344d`).
  `0x403c38` copies `".eng"` into `+0x184`, the extension of the common bank, and `0x403da0` loads
  `\StrawData\Common` + that extension. **So every start loads `common.eng` first**, whatever the install language.
- A menu switch (`0x408e5c`, items 0x14..0x17) sets ENG / FRA / DAN / NOR. Each case sets `+0x18c`, the extension
  (`.eng`, `.fra`, `.dan`, `.nor`) and that language's voice table (`0x4c3190`, `0x4c35ec`, `0x4c3304`, `0x4c3478`), then
  reloads.
- Nothing stores the choice: not general.cfg (nothing reads `+0x14c`), and no registry value. Whether `game.sav` keeps it
  is still to be checked (Phase 3/7).
- **Live (2026-12-02):** that menu is a **language screen shown at every start**, right after the logo videos (Dansk,
  English, Français, Norsk; English highlighted). Picking one shows that language's title screen ("Charlotte aux Fraises
  – Voyage au pays des fraisi-rêves", "Jordbær Marie – Søde drømme-spillet", ...).
- Each voice table (`0x4c3190` ...) starts with that language's title music (`MUSIC\TITLE<LANG>.WAV`), followed by the
  shared music and then the voices. All of them are played through `CStream::Play` (`0x431010`). A file that does not
  open logs "Wave file OPEN Not OK" (the logger `0x4311f0` is an empty `ret`) and returns 0; the caller `0x42f450`
  returns false with a NULL handle. **A missing WAV is silent, not fatal.**

**Consequence for the install (ROADMAP Q7, decided (b)):** every install gets all four `common.<lang>` (~62 MB) and all
four `Music\Title<Lang>.wav` (~21 MB), so any choice on the language screen works; only `Voices\<Lang>\` is limited to the
`--lang` language (`--all-voices` for all four). Checked live on a `--lang fra` install: French works fully; Danish
reaches the main menu and starts a new adventure, and its first cutscene plays without voices and without errors.
