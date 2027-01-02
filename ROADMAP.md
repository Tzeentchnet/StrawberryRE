# StrawberryRE — Roadmap

Engine reimplementation of **Strawberry Shortcake: The Sweet Dreams Game** (PC, Eko Software, 2007; French/Nordic disc
"Charlotte aux Fraises"), built on the method, tools and documentation of
[jjmhalew/WoodyRE](https://github.com/jjmhalew/WoodyRE). It plays the original game from the user's own disc. No game
files go into this repository or its releases.

*Working name: StrawberryRE. Status (2027-01-01, step 206; the latest release is 0.10.2, step 205): Phases 0 to 6 done apart
from the small items below, Phase 7 (the whole game, checked from start to end) in progress, Phase 8 in progress (Linux is
the big item left). Everything finished, with its findings and the step-by-step log, is in
[docs/workdone.md](docs/workdone.md). Assessment date: 2026-12-02.*

---

## 1. Goals

1. **Recomp executable** (`StrawberryRE.exe`): a native, modern reimplementation of the game engine that reads the
   original data files, runs on Windows 10/11 with no runtimes installed, and later runs on other platforms.
2. **Installer / extractor** that reads the disc image directly (`.mdf/.mds`, `.iso`, `.bin/.cue`, a mounted drive, or a
   folder copy) and produces a self-contained local install. It installs **nothing system-wide**: no DirectX redistributable,
   no HKLM registry, no NSIS uninstaller, no admin rights.
3. **Side-by-side install**: the original `Strawberry.exe` is installed (unmodified) in the same folder as the recomp, so
   it can still be run and used as the reference for traces and comparisons.
4. **Modern renderer**: the recomp draws through **Direct3D 11** (primary on Windows), with **Vulkan** on
   Windows as the second choice and for every other platform. **Direct3D 9 is a fallback only**, for machines without a D3D11 feature level 10_0
   GPU. The recomp never depends on D3DX or any DirectX redistributable (only on the `d3d11.dll`/`d3d9.dll`/`vulkan-1.dll`
   that come with Windows or the GPU driver).

Non-goals (for now): changing gameplay, shipping game data, Xbox-specific paths (the disc ships Xbox shaders that the PC
build never loads).

---

## 2. Assessment

### 2.1 The disc image

The reference dump: `Shortcake.mdf` + `.mds` of the "Charlotte aux Fraises" disc (Alcohol 120%, 2022 dump, no read
errors).

| Property | Value |
|---|---|
| Format | Raw CD, **2448-byte sectors** (2352 raw + 96 subchannel), Mode 1, 1 session / 1 track, 300,673 sectors |
| User data | offset 16 in each sector, 2048 bytes |
| File system | ISO9660 + Joliet, volume `SHORTCAKE`, created 2007-08-16 |
| Copy protection | **None found**. The subchannel is only there because of how it was dumped; the exe has standard MSVC sections and normal entropy, and no protection driver or checks were found |

Disc root:

| File | Size | What it is |
|---|---|---|
| `AUTORUN.INF` | 52 B | `open=Lanceur.exe` |
| `LANCEUR.EXE` | 36 KB | Launcher: checks `HKLM\...\Uninstall\Strawberry Shortcake`, then runs `setup.exe` or the game |
| `SETUP.EXE` | 1.8 MB | **NSIS installer (branding "v2.24"), solid LZMA:23**. Holds the exe, shaders and tools (below). Install script decoded: [docs/INSTALL.md](docs/INSTALL.md) |
| `DATA1.CAB` | 559 MB | **Microsoft Cabinet**, 1 folder, **LZX (window 2^18)**, 521 files = all the game data |
| `DIRECTX\` | ~60 MB | DirectX 9.0c redistributable (Feb 2006). `FEB20064.CAB` (Joliet: `Feb2006_d3dx9_29_x86.cab`, MSZIP) holds the x86 `d3dx9_29.dll` |
| `STRAWBER.ICO` | 166 KB | Icon |

Contents of the NSIS payload (`SETUP.EXE`):

- `Strawberry.exe`: the game (1,073,152 bytes, linked 2007-08-10)
- `Shaders\*.vsh`: 14 vertex shaders (9 PC: `straight`, `Lightsource`, `Skinned`, `SkinnedCartoon`, `2bones_skin`,
  `2bones_skin_vs1_1` (same bytes as `2bones_skin`), `billboard`, `deform`, `modifuv`; and 5 with `XBOX` in the name).
  `Strawberry.exe` names only 4 of them as files (`straight`, `2bones_skin`, `SkinnedCartoon`, `lightsource`); with
  `D3DXAssembleShader` imported, the others may be inline strings or unused (Phase 4). *Answered (Phase 2): those 4
  files plus 2 inline vs.1.1 programs; the other 5 PC shaders are never loaded (docs/ANALYSE.md §6.3)*
- `Detect_{FRA,ENG,NOR,DAN}.exe`, `Setup.dll`, `dsetup.dll`: the configuration tool, one per language (MFC property sheet,
  same design as Woody's `Detect.exe`/`Setup.dll`; see WoodyRE `docs/SETUP.md`)
- `Print_{FRA,ENG,NOR,DAN}.exe`: a bonus colouring-page printer (7.9 MB of bitmaps), optional
- NSIS plugins (`CABSetup.dll`, `LangDLL.dll`, ...): the installer itself. We don't need these.

Contents of `DATA1.CAB` (extracted under `StrawData\`):

- 16 level folders: `Garden`, `Level_01`…`Level_08`, `MG_01`…`MG_06` (mini-games), `LvlMenu`. Each holds
  `.col .gel .hsm .ins .lit .mat .mb2 .rck .std .sts .vis` plus `code` (the script bytecode)
- `common.{fra,eng,nor,dan}`: about 15.5 MB per language (common resource bank)
- `Mocap*.ani` (11 files): separate motion-capture animation files (new compared with Woody)
- `Music\*.wav` (23), `Voices\{Fra,Eng,Nor,Dan}\...\*.wav`, `Voices\Free.wav`
- `Videos\{0,1,2,3,10,20}.avi`: **Cinepak 640×480 video + MS-ADPCM audio**

The exe also references `TITLEGER.WAV` / `TITLESPA.WAV`, so German and Spanish editions exist (other discs).

### 2.2 `Strawberry.exe`

| Property | Value |
|---|---|
| Toolchain | MSVC 6, PE32 GUI, imagebase 0x400000, **no relocations**, static CRT, no RTTI |
| Size | `.text` 0xB90A2 (~740 KB of code, CRT included), `.data` 0x1112F8 virtual |
| Imports | `d3d9`, **`d3dx9_29.dll`** (`D3DXAssembleShader`, `D3DXAssembleShaderFromFileA`, `D3DXCreateFontA`), `DINPUT8`, `DSOUND` (ordinal 11 = `DirectSoundCreate8`), `WINMM` (mmio for WAV), `ole32` (COM, most likely DirectShow for the AVIs), `comdlg32` (developer level picker), `ADVAPI32` (registry read) |
| Source paths in strings | `C:\EkoProject\CactusProject\CactusMessageHub\...`, `C:\EkoProject\StrawberryCode\Main\MainInit.cpp`, `MainLoad.cpp` |
| Engine class names | `CCactusPCShaders`, `CCactusCameraMotionManager`, `CCactusInterpolator`, `CCCactusCameraMotion_Cinematic`, … |
| VM | Same "EKO" script VM family as Woody (`Conflit: La version du compilateur est %d…`). *Checked (Phase 3): compiler version 6, as Woody's* |
| Config | `general.cfg`; if it is missing, the game **runs `Detect.exe`** (`0x4018e3`, spawn) |
| Saves | `game.sav`; `SavePos.bin` is a debug-only file (same as in Woody) |
| Registry | Reads `HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\`**`Garfield Saving Arlene`** (`0x409744`), a key copy-pasted from another game. `Setup.dll` reads `HKCU/HKLM\Software\Eko Software\The Gift`. Both show code shared across Eko titles |
| Data paths | `\StrawData\<Level>\<Level>.gel`, `\StrawData\Videos\%d.avi`, `Shaders/straight.vsh`, `MUSIC\*.WAV`, `VOICES\…` |
| SHA-1 | `91893096da02be870caa3ed69d6550775e8de36e` |

Other SHA-1s (this disc):

| File | SHA-1 |
|---|---|
| `SETUP.EXE` | `cb6b54a253d50f570a0e65c6347481afa28cf182` |
| `LANCEUR.EXE` | `a98fb665d844420490dc1db0a83d94edad6738c1` |
| `DATA1.CAB` | `624d9b5d4b3c68a39396476963edc84c3e8b3516` |
| `Setup.dll` (from SETUP.EXE) | `80e83929a82c03520b658c5e8be80f1f4788b97d` |

**Why the original setup is painful on Windows 11:** it runs an NSIS installer that writes HKLM (needs admin), runs DXSETUP
from 2006 to get `d3dx9_29.dll`, and relies on `Detect.exe` (an MFC app that calls DirectX-setup ordinals) to write
`general.cfg`. None of that is needed if you copy `d3dx9_29.dll` next to the exe and write a valid `general.cfg` yourself.

### 2.3 How it compares with WoodyRE (Woody Woodpecker, 2001)

From the WoodyRE README, issue #6 (the owner's reply of 2026-12-01) and the clone (commit `84797a2`, 2026-11-14):

| Area | Woody (2001) | Strawberry (2007) | Reuse from WoodyRE |
|---|---|---|---|
| Script VM | EKO CODE, 63 opcodes, compiler v6, 1/100 s tick | Same VM, compiler v6, 65 opcodes (new op 64 `SENDNOW`); see docs/VM.md | **High**: `docs/VM.md`, `tools/ekodisasm.py`, `tools/ekovm.py`, `src/ekovm.c`, after checking the version and opcode table |
| Message catalogue | `docs/MESSAGES.md` | Likely renumbered/extended (issue #6) | Medium: as a starting point, diff it |
| Level formats | `.gel .ins .tex .col .vis .lit` | `.gel .ins .col .vis .lit` + new **`.hsm .mat .mb2 .std .sts`**, no `.tex` | Medium: `docs/FORMAT_*.md`, `tools/gelparse.py`/`insparse.py`/`levelparse.py` as starting points |
| Animation | Keyframes inline in `.ins` | `.ins` + external **`Mocap*.ani`** | Low: new format; WoodyRE's logical-animation table and the conjugated-quaternion trap still apply |
| Resource banks | RKET `.rck` (audio/2D/fonts) | `.rck` per level + `common.<lang>` | Medium: `docs/RCK.md`, `tools/rckparse.py` |
| Renderer | DDraw7/D3D7, fixed function | **D3D9 + vs_1_1 vertex shaders** (skinning, cartoon outline, billboards, deform, UV anim) | Low: architecture only (per the owner). New renderer needed |
| Video | HNM6 | **Cinepak AVI** | None: new decoder (Cinepak and MS-ADPCM are small) |
| Audio | Cryo sound library, `Music.bf` | DirectSound + loose WAV | Low: simpler than Woody |
| Input | WinMM joystick | DirectInput8 | Platform layer pattern |
| Config tool | `Detect.exe`/`Setup.dll` → `Woody.cfg` | Same design → `general.cfg` | **High**: `docs/SETUP.md` method, `tools/native/cfgprobe.c` |
| Data install | `datasetup.c` copies from the CD | Data is inside CAB (LZX) + NSIS (LZMA) | Medium: the UI flow and manifest/SHA-1 verification; the extraction itself is new |
| Platform layer | `plat.h`, `plat_sdl.c`, `pad_sdl.c`, `gles/` | — | **High** |
| Tracing | `tools/wtrace.py` (Win32 debugger), `tracecmp.py`, `coverage.py` | Original runs on Win11 once `d3dx9_29.dll` is app-local | **High**: the most valuable reusable piece |

Licensing: WoodyRE is GPL-3.0-or-later. The owner says the docs, format findings and tools can be used freely, and code
taken from `src/` is GPL-3.0. **This project is therefore GPL-3.0-or-later**, and every file taken from WoodyRE keeps a
provenance header.

**Scale.** WoodyRE took ~400 commits and ~34 analysis rounds, giving ~30k lines of C plus ~60 docs. Strawberry has
roughly the same amount of game code. It has fewer action systems (a children's platformer plus 6 mini-games) but a
newer, more C++-heavy engine and a shader renderer.

**Bonus finding for issue #6, question 4:** the `Garfield Saving Arlene` registry key in `Strawberry.exe` and
`Software\Eko Software\The Gift` in `Setup.dll` point to *Garfield: Saving Arlene* (2005) and *The Gift* as Cactus-engine
siblings.

---

## 3. Target install layout

```
<InstallDir>\                       (default: %LOCALAPPDATA%\StrawberryRE, or any folder the user picks)
  StrawberryRE.exe                  recomp (ours)
  Strawberry.exe                    original, byte-identical (SHA-1 checked), under its own name (Q2)
  d3dx9_29.dll                      x86, taken from the user's disc (DirectX\Feb2006_d3dx9_29_x86.cab), app-local
  general.cfg                       written by our installer (no Detect.exe run needed)
  d3d9.dll, StrawberryRE.ini        our windowed-mode shim for the original (default; --fullscreen leaves it out)
  Detect.exe, Setup.dll, dsetup.dll from Detect_<LANG>.exe, for players who want the original config dialog
  Print.exe                         optional, from Print_<LANG>.exe
  Shaders\*.vsh                     9 PC shaders (the 5 XBOX ones are skipped)
  StrawData\...                     files from DATA1.CAB: everything except other languages' Voices\<Lang>\ (Q7)
  install.json                      what was installed: source disc, language, voices, file SHA-1s
  saves\game.sav                    the recomp's saves, in the original's format; game.sav.bak is one that could not be read
  graphics.ini                      the recomp's graphics settings, written by its options menu
  StrawberryRE.vkcache              next to the recomp's exe, once Vulkan was used: its compiled pipelines
  mods\textures\                    texture packs, if the player adds any (docs/TEXTURES.md)
  mods\dump\                        the game's textures as PNGs, from --dump-textures
```

The installer never writes the registry, and the original does not need it: the key it reads (`0x409744`) only names its
window class (Q3). It does need its folder as the **working directory**: StrawberryRE sets that when it starts
it, and a shortcut must too.

---

## 4. Phases

Each phase ends with something usable. Phase 1 already gives a playable game: the original running cleanly on Win11 from a
local copy.

Finished items are in [docs/workdone.md](docs/workdone.md); each phase below lists only what is left.

### Phase 0: Repository bootstrap

Done.

### Phase 1: Disc reader, installer/extractor, original running on Win11

Done apart from:

- [ ] `.nrg` (Nero) images: read since step 196; left: a try with one that Nero wrote
- [ ] A Start-menu shortcut (it would be the only thing written outside the folder, so it needs its own option)
- [ ] DInput8 pads with the original

**Done when:** from `Shortcake.mdf`, one command produces a folder in which both the original `Strawberry.exe` and (later)
`StrawberryRE.exe` run, with nothing installed system-wide and every file hash-verified.

### Phase 2: Static analysis baseline

Done ([docs/ANALYSE.md](docs/ANALYSE.md)).

### Phase 3: Script VM and message catalogue

Done ([docs/VM.md](docs/VM.md)), apart from:

- [ ] Left open: the references only cover a standing player for ~2 minutes; the 21 opcodes no level uses are
      untested against the original

### Phase 4: Data formats

Done: every format reads byte-exact on all 16 levels. Left open:

- [ ] Blender export: the `.ins` inline animations and the animated materials

### Phase 5: Renderer

Backend priority: **D3D11 first**, then **Vulkan**, with **D3D9 only as a fallback**. The game code never calls a
graphics API directly.

Done: the render interface, the three backends (D3D11, Vulkan, D3D9) and the choice between them, the shaders, any
window size and frame rate, and the game drawn in `--view` with its scripts, characters, particles, shadows, HUD and
menus. The original never draws its cartoon outlines and no script uses camera kinds 1, 4, 7, 8 and 9 (steps 161 and
163), so there is nothing to port there. Left:

- [ ] The small paths under "Not ported" in the system notes (`docs/*.md`): mostly code that no script of the 16 levels
      reaches. The ones that can show: the soft presses' world collision and bounce sounds
      ([docs/SOFT_PRESS.md](docs/SOFT_PRESS.md) §7), the dynamic floor list but for the dream plant, her idle count after
      a bumper ([docs/PLAYER_MOVE.md](docs/PLAYER_MOVE.md) §11)
- [ ] With antialiasing, the 2D's first row and column are half covered: a slightly brighter line at the top and left of the
      menus, on every backend ([docs/RENDER_STATES.md](docs/RENDER_STATES.md) §12)
- [ ] Vulkan: a window surface other than Win32 (with Phase 8's Linux build); `VK_EXT_full_screen_exclusive` if a
      borderless window turns out not to be enough
- [ ] Tries on other hardware: §7.1

### Phase 6: Audio and video

Done: the sounds, the music, the voices and the videos ([docs/SOUND.md](docs/SOUND.md), [docs/VIDEO.md](docs/VIDEO.md)).
The port plays every sound event that the original's classes send. Left:

- [ ] When the sound device goes away (headphones unplugged), the sound stays off until the game is started again:
      `src/audio.c` never opens its output a second time. Found by reading the code (step 206), not tried
- [ ] The DirectSound 3D pan is approximated, without doppler and cones ([docs/SOUND.md](docs/SOUND.md) §10, §11)

### Phase 7: The whole game in the new engine

In progress, and the main goal now. Nearly all of the game logic was ported under Phase 5, since the picture cannot be checked
without the logic that moves it: `--view LvlMenu` plays from the logos to the end of the game.
[docs/workdone.md](docs/workdone.md) Phase 7 lists what is covered. The comparisons with the original mostly cover a level's
first minute or two; the bugs that stop a player were found by playing. Left, in this order:

1. **Nothing the scripts ask for is dropped.** Every message without a handler is told on the console ("dropped message ...") and
   by `tools/msgaudit.py` for all 16 levels at once ([docs/VM.md](docs/VM.md) §6.1; step 201). None is left since step 202 (the
   camera zones of message 90). Left:
   - [ ] the kinds and sub-ids inside a message that are not ported. Known: 122's kind 1 ([docs/SOFT_PRESS.md](docs/SOFT_PRESS.md)
         §1), a body of its own (`0x4adf50` to `0x4b2040`) for 11 props, by object id: 2 in the Garden, 46 to 48, 62 and 63 in
         Level_04, 304 to 308 in Level_06
   - [ ] where the eye has no `.vis` entry the original draws only what a camera zone shows, the port every batch
         ([docs/FORMAT_COL_VIS_LIT.md](docs/FORMAT_COL_VIS_LIT.md) §2.1): whether play gets there
2. **The frame's length: decided 2026-12-21, the fixed 0.01 s step stays** (§7.2 item 5). The play-throughs below are done on it.
3. [ ] **A scripted run of each level's key points to its own end** (message 1076; the Garden's 1078), at difficulties 0 and 4, so
       that a later change can be checked again without playing. The test options are there: `--set-pos`, `--press`,
       `--send`, `--difficulty`
4. [ ] **A play-through by hand** of the 14 levels and the Garden at difficulty 0, the console's output kept. A box is ticked
       when that part works:

   | Level | start | goal | loss and restart | its end | save and reload |
   |---|---|---|---|---|---|
   | Level_01 | | | | | |
   | MG_01 | | | | | |
   | Level_02 | | | | | |
   | MG_02 | | | | | |
   | Level_03 | | | | | |
   | MG_03 | | | | | |
   | Level_04 | | | | | |
   | Level_05 | | | | | |
   | MG_04 | | | | | |
   | Level_06 | | | | | |
   | MG_05 | | | | | |
   | Level_07 | | | | | |
   | MG_06 | | | | | |
   | Level_08 | | | | | |
   | Garden | | | | | |

5. [ ] **The chain**: a new game to the credits, then the next difficulty (Level_08's end starts Level_01 again one higher, up to
       4: other objects, her tools from the start, other times on the rides); the bonus area, the friends and the recipes; a
       `game.sav` that the original wrote, taken over (the game offers to copy it since step 206) and back
6. **As a program**, before a double-click starts it. Esc, the pause without the focus, the developer's keys, the message after a
   lost graphics device and the original's `game.sav` are done (step 206). Left:
   - [ ] a start that fails says why: `--view` writes its errors to the console only, and a double-click has none
   - [ ] the window's title is the viewer's (level, sector, floor, batches, frame rate)
   - [ ] going on with a new graphics device after a loss, where the game ends with a message today
7. [ ] **Its own start**: a double-click starts the new engine; `--play` keeps starting the original. To be decided with it: what
       Play in the install window starts (today the original)

**Done when** someone has finished the game from a double-click without a developer option, every level above is ticked, and no
dropped message is left unexplained.

Each feature gets a doc (`docs/<SYSTEM>.md`), using the WoodyRE method: decompile → document the recipe → port → compare
live with the tracer.

### Phase 8: Platform, quality of life, releases

Done: XInput controllers, rebinding, settings in the game's menus, wide screens and the HUD's size, texture packs, the
frame rate, CI. Left:

- [ ] Controllers that only speak DirectInput; SDL with the Linux build
- [ ] Per-user saves (`%LOCALAPPDATA%`): put off for now (decided 2026-12-21)
- [ ] CI: the first run with `rhitest` (step 199) and the syntax check of the tools (step 206), and the release job. Runs are
      started by hand only, the last one on 2026-12-22; the releases so far were built and published from the development
      machine ([docs/BUILDING.md](docs/BUILDING.md) §1.1)
- [ ] Linux/Steam Deck build (`build.sh`, SDL2 window/input + the Vulkan backend). *The disc reader builds for Linux since step
      196. Left: the installer around it, the reading of the level files (`level_read_file()`), the window, the input and the
      sound; put off while there is only a Windows machine to try them on*
- [ ] Upkeep, left over from the audit of step 206; nothing a player sees:
      - `src/view.c` (16,233 lines) split into its systems, a part at a time, with the 60 s logs compared after each
      - a `sanitize` target in `build.bat` (step 203 ran Clang's checkers by hand), and builds that skip what has not changed
      - the numbers after `--view`'s options checked: `--fov abc` is taken as 0
- [ ] Later / optional: other targets (the issue #6 reporter is working on a Vita port; coordinate rather than duplicate)

---

## 5. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| The 2007 engine diverges more from Woody than the strings suggest (C++ class hierarchy, new message ids) | Less reuse, slower Phases 3–7 | Diff early (Phase 3), trust the tracer over the docs |
| D3D9 shader-path details (vertex declarations, texture stage states) | Visual mismatches | Log the D3D9 calls of the original with the tracer or an API proxy `d3d9.dll` in the local folder |
| Only one disc revision available (FR/Nordic) | Manifest covers one release | "Unverified" install mode; ask the community for the EN/DE/ES discs and Garfield/The Gift binaries |
| Three render backends triple the renderer work | Slower Phase 5 | A shared render interface with a closed pipeline list. *All three done (step 199); `tools/rhitest.c` and `tools/backendcmp.py` keep them equal* |
| Matching D3D9-era look (fixed-function stages, alpha test, fog, gamma) on D3D11/Vulkan | Visual differences | Log the original's render states; screenshot comparisons against the original exe running in the same folder |
| Original exe needs registry/admin for something not found yet | Side-by-side goal weakened | Per-user shim or launcher; never touch HKLM |
| Licensing of reused code | — | GPL-3.0-or-later, provenance headers, never commit game data |

## 6. Open questions

Q1–Q4, Q6 and Q7 are answered or decided: see [docs/workdone.md](docs/workdone.md) §6.

- **Q5.** Coordinate with WoodyRE's owner and the issue #6 reporter (format deltas, string dumps). The owner asked for
  build-to-build differences

## 7. Next steps

The order of work is Phase 7's list. Not needed for it, and not to hold it up: §7.2's items 1 to 4, the Linux build,
and the small items left of Phases 1, 3, 4 and 8.

Steps 1–206 are done; their log is in [docs/workdone.md](docs/workdone.md) §7.

### 7.1 To be tried

Written and checked here, but only on one Windows 11 machine, nearly always on its NVIDIA GPU, and with simulated controller
input:

- [ ] a real XInput controller, also with keys and buttons changed; the original with changed keys
- [ ] a play-through from start to end, also with a texture pack
- [ ] an Intel GPU; an AMD one with Direct3D 11 and 9 (Vulkan and its D32S8 path work on an AMD processor's own graphics:
      step 206, [docs/RENDER_STATES.md](docs/RENDER_STATES.md) §12)
- [ ] the sound by ear: the last steps compared it only through the logs and recordings
- [ ] the graphics device lost for real (a driver update while the game runs); another window in front during the bonus
      area's trailer
- [ ] Direct3D 9 on what it is for: an old machine, a virtual machine, a remote session
- [ ] Windows 10; screens at other rates than 144 Hz, and wider than 21:9
- [ ] another edition of the disc, and a `.nrg` image that Nero wrote
- [ ] a native reader for the Danish, Norwegian and French words of our own menus

### 7.2 Exactness against the original (optional)

Differences of a frame or of a value's last digits; kept for when a comparison needs them.

1. The x87's precision. The original runs at 24 bits (control word 0x007f, Direct3D's), so every x87 operation rounds
   to a float. Since steps 103 to 108 the soft presses, her physics, the Ways, the rides, the cameras and the NPCs are
   in float. On fresh runs under `--frames` her POSX lines and Level_03's four presses equal the original's in every
   frame, as do the rides' MGX lines on all four mini-games, the cameras' CAMX lines on the Garden, MG_01 and MG_05,
   and the NPCs' NPCX lines on Level_04, 07, 08, MG_02 and MG_05 (`tools/constcmp.py` checks the constants). The
   wand's fade and her blender's count are the original's too, and since step 109 her pose: the samplers, slerps,
   blender, walk and world matrix in the original's order, with her axes as `0x453670` builds them. toolcmp `--frames`:
   the tool at her hand equals the original's in every frame of the Garden's 8 s run and of Level_03's saved run since
   step 113 runs her clock once a frame, and since step 114 the walls are in float too (the polygon tests `0x4179c0`
   and `0x43d010`, the objects' share and her sweep's frame `+0x2a8`). Still left out: the cinematic node's pose
   (axes 1.5e-7 off), the ride's hop in a run, the HUD ring's 5 pixels.
2. Her last frames off on fresh runs. Since step 114 (the walls in her frame and in float) every wall push of the
   traced runs equals the original's, and the tool at her hand equals it in every frame of the step-110 fresh run of
   Level_03 (675 of 675). Left: on step 114's fresh Level_03 run her axes 6e-6 off in one frame at 1.97 s, her landing
   on press 1164 (the smoothing toward the press node's frame, `0x4b6d40`), and her floor there 4 ulps off two frames
   later (the tool at her hand equal in 1,159 of 1,161 frames); on its Level_02 run her feet up to 1.2e-4 (an ulp) off
   in 9 frames between 0.20 and 1.17 s (her start on the slope), the walls' pushes equal; the step-111 run's 2 frames
   of a blend whose clip changes while it runs (y within 7.6e-6); a fresh movecmp run's floor 1 ulp off in one frame
   at 0.79 s. Also the load's blend 1025 → 1000, which blendcmp `--frames` does not see in the viewer; Level_03's
   landing blends and Level_07's sound event 33 are at the original's frame under `--frames`, without it 0.01 to 0.03
   s off (item 5).
3. The game's dt `[0x55a110]` under `--vm-frames`: every ported reader takes the dt of its side of the store since
   step 175 ([docs/VM.md](docs/VM.md) §5, "Who reads which"), and since step 179 every reader is ported (the last
   classes: types 326, 300, 160 and 340, steps 176..179), and since step 181 the load's frame on the Garden, MG_01
   and MG_06 reads 0 and steps the pool, the interpolators and her loss clock by its 0.1 s once, and since step 183
   the readers of that frame's own dt too (the plants, the fades, the soft presses, the HUD's clocks, the voice
   lines). Since step 184 facecmp `--frames` pairs the faces frame by frame, and since step 185 dialcmp `--frames`
   the dialogue cards (every placement equal on seven levels). Since step 187 a fresh run's `# F` lines carry the
   original's rand() seed, so the page levels' streams start equal (Level_02's faces and blinks equal in every
   step), and since step 188 the frames before the tick at 0 run in the original's order (the NPCs' first step in the
   closing frame, the jets through the page from the P lines). Left: MG_01's blinks from 6.88 s, a blink a frame
   early at Level_02's 3.30 s, and Level_08's fireflies a frame off on a run with long frames.
4. Fresh runs of the original with the `# F` lines for the tools that log per tick, not per frame (camcmp, animcmp,
   npccmp, soundcmp, voicecmp, wakecmp), then the whole compare suite with `--frames`. None of the saved traces in
   `out/shots` has them; only blendcmp Level_03's and camcmp MG_05's fresh runs do. Runs from step 187 on also carry
   the seeds (soundcmp Level_07: 158 of 195 lines, the rest mostly the NPCs' chatter of item 3). `--frames` also settles the old
   pairing question at a gap, since the viewer's labels are then the original's.
5. Without the flags the viewer still runs one 0.01 s frame per VM time, in its window too, at any screen rate
   (step 198). **Decided 2026-12-21: it stays so in the game too**, and does not run the machine's real frames
   (App::UpdateTime's dt, one or two a VM time). The run is then the same on every machine, and step 198 builds on it.
   The cost: MG_05's stop is about 15 to 20 units from the original's, whose own runs differ by 7
   ([docs/MINIGAME.md](docs/MINIGAME.md)), and a jump is not lower after a long frame, as the original's is
   ([docs/PLAYER_MOVE.md](docs/PLAYER_MOVE.md)).
