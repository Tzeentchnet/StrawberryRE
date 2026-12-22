# StrawberryRE — Roadmap

Engine reimplementation of **Strawberry Shortcake: The Sweet Dreams Game** (PC, Eko Software, 2007; French/Nordic disc
"Charlotte aux Fraises"), built on the method, tools and documentation of
[jjmhalew/WoodyRE](https://github.com/jjmhalew/WoodyRE). It plays the original game from the user's own disc. No game
files go into this repository or its releases.

*Working name: StrawberryRE. Status (2026-12-09): Phases 0, 2, 3 and 4 done; Phase 1 done apart from the small
items below; Phase 5 in progress (`StrawberryRE.exe --view LEVEL` draws the levels with their scripts running, through
D3D11, Vulkan or D3D9);
Phase 6 done apart from the sounds of classes not ported yet (the sound and the videos play); Phase 7 not started; Phase 8 begun (controllers). Everything finished, with its findings and the step-by-step log, is in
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
4. **Modern renderer**: the recomp draws through **Direct3D 11** (primary on Windows), with **Vulkan** as a goal for
   Windows and every other platform. **Direct3D 9 is a fallback only**, for machines without a D3D11 feature level 10_0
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
| VM | Same "EKO" script VM family as Woody (`Conflit: La version du compilateur est %d…`). The version number still needs checking |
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
  Strawberry.exe                    original, byte-identical (SHA-1 checked); keeps its name unless Phase 1 shows it can't (Q2)
  d3dx9_29.dll                      x86, taken from the user's disc (DirectX\Feb2006_d3dx9_29_x86.cab), app-local
  general.cfg                       written by our installer (no Detect.exe run needed)
  d3d9.dll, StrawberryRE.ini        our windowed-mode shim for the original (default; --fullscreen leaves it out)
  Detect.exe, Setup.dll, dsetup.dll from Detect_<LANG>.exe, for players who want the original config dialog
  Print.exe                         optional, from Print_<LANG>.exe
  Shaders\*.vsh                     9 PC shaders (the 5 XBOX ones are skipped)
  StrawData\...                     files from DATA1.CAB: everything except other languages' Voices\<Lang>\ (Q7)
  install.json                      what was installed: source disc, language, voices, file SHA-1s
  saves\                            recomp saves (game.sav compatible format)
```

The installer never writes the registry, and the original does not need it: the key it reads (`0x409744`) only names its
window class (Q3). It does need its folder as the **working directory**, so whatever starts it (a shortcut, or
StrawberryRE itself later) must set that.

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
- [ ] `general.cfg`: Detect.exe's slider ids, to label the two volumes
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

- [ ] `Mocap*.ani`: what the `CSTM` event types do
- [ ] Blender export: the `.ins` inline animations and the animated materials

### Phase 5: Renderer

Backend priority: **D3D11 first**, then **Vulkan**, with **D3D9 only as a fallback**. The game code never calls a
graphics API directly.

- [x] **Render interface** (`src/render/rhi.h`, 32 pipelines; [docs/RENDER_STATES.md](docs/RENDER_STATES.md))
- [x] **D3D11 backend** (`render_d3d11.c`, the default on Windows): feature level 11_0, with 10_0 as the lowest it
      accepts. *Done 2026-12-06: all of `rhi.h`, flip-model swap chain, vsync/tearing, MSAA, borderless and exclusive
      full screen (`--fullscreen`: the desktop's mode, taken again after Alt-Tab), and `--debug` prints the debug
      layer's warnings and errors and a live-object report at exit: 0 on Level_01, 07 (MSAA 4), Garden, MG_03, the
      menus and in exclusive full screen*
- [x] **Shaders in HLSL, one source for every backend** (DXBC, SPIR-V, SM 2.0/3.0). *DXBC and SM 2.0 done
      2026-12-06: all six programs the exe uses (`2bones_skin`, `SkinnedCartoon`, `straight`, `lightsource`, the inline
      toon and outline) and the fixed-function paths in `src/shaders/game.hlsl`; `tools/shadercmp.py` runs each against
      the original's vs.1.1 assembly, within 1.2 float32 ulps ([docs/FORMAT_VSH.md](docs/FORMAT_VSH.md) §10). SPIR-V
      done 2026-12-07: the same file through DXC (`hlslc --spirv`), Vulkan sets and bindings under `__spirv__` only
      (step 69).* The node programs on screen wait for a level that shows a type-4/5 node
- [ ] **The game drawn in `--view`** (static world, visibility, models, animation, the player, NPCs, faces, dialogue,
      fades, tools, voice timing, subtitles, HUD, the pickups, the menus' front end, the pause in a game and the
      level requests with App::Frame's level change, Continue and the save pages, the end of a level, the end of the
      game, the bonus area, all 44 menu pages, the game camera, the level's first frame and the input's action
      tables with the keyboard ([docs/INPUT.md](docs/INPUT.md)), the four tools in use (tool 4, the butterfly
      ride: [docs/TOOLS.md](docs/TOOLS.md) §10), type 320's swarm with her catch mode and the hurt (§6), tool 3's HUD (§9.4), the seeds
      she drops and their flight ([docs/COLLECT.md](docs/COLLECT.md) §3.1, the mini-games' §3.2), the contacts' hurt (§6.2) and the NPCs'
      ([docs/NPC.md](docs/NPC.md) §5.2), her
      press-collision events and the ray ([docs/RAY.md](docs/RAY.md)), the mini-games' ride, forks and HUD
      ([docs/MINIGAME.md](docs/MINIGAME.md)), the camera's shake and the second stick's part in the follow camera
      ([docs/CAMERA.md](docs/CAMERA.md) §4.4, §2), her camera vector's place in the frame (§2, §8), the pickups' sparkles and the take's burst
      ([docs/PARTICLE.md](docs/PARTICLE.md) §13), the frame's object list in `--time` runs and its order
      ([docs/FORMAT_INS.md](docs/FORMAT_INS.md), List), the order within a sector (the clock's relink, §9), the
      first frame under page 0x20 ([docs/VM.md](docs/VM.md) §5), the stencil shadow volumes (`0x429b90`,
      [docs/RENDER_STATES.md](docs/RENDER_STATES.md) §4.1), the KeyFinder and the locks' lists and placements
      ([docs/HUD.md](docs/HUD.md) §7), the dashboard's particles (§8), the subtitles' button icons and the cloud box's
      portrait ([docs/TEXT.md](docs/TEXT.md) §3, §5), the dialogue cards' camera object (camera 0's holder,
      [docs/DIALOG.md](docs/DIALOG.md) §2, §4), her loss, SaveAuto and her start again with the reset
      list ([docs/PLAYER_MOVE.md](docs/PLAYER_MOVE.md) §14), the fade of her loss (type 210, §14.1, and its particles,
      [docs/PARTICLE.md](docs/PARTICLE.md) §14), the gas jets (type 280: their puffs and the hurt of their cone,
      [docs/GASJET.md](docs/GASJET.md)), the bonus collectors and their lock's sequence (type 22,
      [docs/COLLECT.md](docs/COLLECT.md) §6), MG_02's game (types 70 and 71 and the sprite module,
      [docs/TOWN.md](docs/TOWN.md)), the clouds (types 230–232: their puffs and the no-collide list,
      [docs/CLOUD.md](docs/CLOUD.md)), the blowers (type 170: the wind that pushes her and its leaves,
      [docs/WIND.md](docs/WIND.md)), the pinwheels (type 240 and their glitter, [docs/PINWHEEL.md](docs/PINWHEEL.md)), tool 4's
      butterflies (its controller `+0xc78` and their sparkles, [docs/TOOLS.md](docs/TOOLS.md) §10.6), the
      lightning marks and bags of icons (types 360 and 130, [docs/TOWN.md](docs/TOWN.md) §4.4), the butterfly areas
      (type 302, [docs/TOOLS.md](docs/TOOLS.md) §10.7), the beehives (type 301 and their buzz, §10.8), the exploding
      boxes (type 11, §10.9), the sound emitters (type 370, [docs/SOUND.md](docs/SOUND.md) §12), the instances' paths
      (messages 10–12 and 17, [docs/FORMAT_INS.md](docs/FORMAT_INS.md) §4.1), the pickups' models left undrawn
      ([docs/COLLECT.md](docs/COLLECT.md) §1), the swaying quads (type 220 away from the Garden,
      [docs/SWAY.md](docs/SWAY.md)), her body drawn outside the list
      ([docs/FORMAT_INS.md](docs/FORMAT_INS.md) §9), the objects the queries skip (message 115,
      [docs/FADE.md](docs/FADE.md) §3), the fireflies (type 303, [docs/TOOLS.md](docs/TOOLS.md) §10.10), a long fall's hurt
      ([docs/TOOLS.md](docs/TOOLS.md) §6.2), the platforms' motion along their paths and the soft presses with a path
      ([docs/FORMAT_INS.md](docs/FORMAT_INS.md) §4.1), messages 1510..1512's FX ([docs/PARTICLE.md](docs/PARTICLE.md)
      §22..24), the gift boxes and their butterfly (types 27 and 111, [docs/COLLECT.md](docs/COLLECT.md) §7), the power-ups (types
      24..26: the shoe's speed, the bounce, the shield; [docs/COLLECT.md](docs/COLLECT.md) §8) and their FX
      ([docs/PARTICLE.md](docs/PARTICLE.md) §26), the FX of the bonus collectors' locks (`0x494770`, §27), the StrawberryBox locks' glow (type 150's `+0x16c`, §5), the drops of tool 1 and the trail of tool 3 in her hand (her
      controllers' particles, §28; [docs/TOOLS.md](docs/TOOLS.md) §2.1), tool 2's seeds between the box and her bag
      (kind 2's throw and its particles, §29; [docs/TOOLS.md](docs/TOOLS.md) §2.2), tool 4's take-off's and landing's
      spirals and sparkles (`0x49ba20`, §30), the wade's splash and the screen's splashes (`0x490350`, `0x495cf0`, §31), her
      wade's steps (her animation event 6: its splash and ribbons, `0x48c180`, §32), what the NPCs carry and drop (type
      270, the list of 302 sub-id 50 and the path's kinds 7 and 8, with the NPCs' clocks only while listed;
      [docs/NPC.md](docs/NPC.md) §5.4), the splat bird and its blots on the screen (type 321,
      [docs/SPLATBIRD.md](docs/SPLATBIRD.md), [docs/PARTICLE.md](docs/PARTICLE.md) §33), MG_04's dream tank (type 120,
      [docs/DREAMTANK.md](docs/DREAMTANK.md), [docs/PARTICLE.md](docs/PARTICLE.md) §34), the whirlwind (type 102, her
      hurt and loss of kind 4 and its spin; [docs/WHIRLWIND.md](docs/WHIRLWIND.md), [docs/PARTICLE.md](docs/PARTICLE.md)
      §35), the NPCs' butterfly mode (what the wand makes of an NPC, [docs/NPC.md](docs/NPC.md) §5.5), the frame's two
      passes and where the objects go in them (before the world, after the shadows, after the second blended world,
      after the depth clear: [docs/RENDER_STATES.md](docs/RENDER_STATES.md) §2.1), the lists before the camera's first
      motion (from (0, 0, 0), [docs/NPC.md](docs/NPC.md) §5.2) are done; see
      workdone.md Phase 5 and steps 23–57, 60, 62–67, 70–95, 115, 116–159, 165, 167, 168, 170). Left:
      - the other objects the classes move themselves; Level_04's object 896, in the original's list at time 0 and
        not in the port's ([docs/NPC.md](docs/NPC.md) §8)
      - the rand() draws that keep a stream off the original's: the census of step 129 (`tools/randcount.py`, 30 s
        of each level) has none left unported since step 158; the confirm page's panel sparkles (`0x44eba0`) draw a
        machine-timed number, so MG_04's dreams differ from a free run of the original (docs/DREAMTANK.md §8)
- [x] Any resolution/aspect, uncapped frame rate with fixed game logic. *Done 2026-12-21: any window size and shape since
      steps 192 and 194 ([docs/HUD.md](docs/HUD.md) §11); since step 198 the game steps every 0.01 s the same way at any
      frame rate, and the draw goes between the last two steps ([docs/FRAME_RATE.md](docs/FRAME_RATE.md)).*
- [x] **Vulkan backend** (`render_vk.c`, a goal): Vulkan 1.1, `vulkan-1.dll` loaded at run time (no SDK needed to
      build or run). Pipelines built ahead of time from the closed list above, with a pipeline cache on disk. This is
      the main path for Linux/Steam Deck and other platforms. *Done 2026-12-07 on Windows (step 69): all of `rhi.h`,
      `--view --renderer vulkan`; plain render passes rather than dynamic rendering (one path for every 1.1 driver; a
      pass that loads and stores can be split anywhere, which is all this renderer needs). `tools/backendcmp.py`:
      Level_01, Level_07, Garden, MG_03 and the menus within 1/255 of D3D11 but for 0–3 pixels (MSAA 4: 0.01 %, edge
      samples); the validation layer: 0 messages there and through full screen, resize, minimize and close.* Left:
      a window surface other than Win32 (with the Linux build below), a check on an AMD/Intel GPU (the D32S8 path),
      `VK_EXT_full_screen_exclusive` if a borderless window turns out not to be enough
- [x] **D3D9 fallback** (`render_d3d9.c`): only used when neither D3D11 nor Vulkan starts (very old GPUs/drivers, some
      VMs/remote sessions). Plain `d3d9.dll` with shaders compiled ahead of time, **no D3DX**. It isn't required for
      feature parity, and new effects may be D3D11/Vulkan-only. *Done 2026-12-21, step 199
      ([docs/RENDER_STATES.md](docs/RENDER_STATES.md) §11): all of `rhi.h` on Direct3D 9Ex; the 15 levels and the menu equal
      D3D11's but for a few edge pixels. Left: a try on an old machine, a VM or a remote session*
- [x] Backend choice: automatic (D3D11 → Vulkan → D3D9), `--renderer d3d11|vulkan|d3d9` for a run, `Renderer=` in
      `graphics.ini` for good. *Done 2026-12-07 and, with D3D9, step 199. The backends are compared with the game
      (`tools/backendcmp.py`) and without its data (`tools/rhitest.c`, also in the CI: not run there yet)*
- [ ] With antialiasing, the 2D's first row and column are half covered: a slightly brighter line at the top and left of the
      menus, on every backend ([docs/RENDER_STATES.md](docs/RENDER_STATES.md) §12)

### Phase 6: Audio and video

- [x] WAV music/voices (mmio-style chunk reader), `.rck` sound effects, 3D/stereo parameters as in DSound. *Done
      2026-12-06 ([docs/SOUND.md](docs/SOUND.md), `src/sound.c`): the manager's voices, the events, the play helpers,
      the scripts' 1120..1122 and 1701..1756, the music director, both streams with their ramps, the menus', the
      animation events', the pickups' and the voice lines' sounds, the pause, the NPCs' loop and chatter. Left: the
      sounds of the classes not ported yet (the player's moves, the tools), the DirectSound 3D pan
      (approximated)*
- [x] Cinepak + MS-ADPCM AVI player (`Videos\%d.avi`), skippable. Same sequence as the original (`0x401f20`, Phase 1
      item 4): logos 0–3 until one is missing, then the story videos 10 and 20 later on, with an option to skip the logos.
      *Done 2026-12-06 ([docs/VIDEO.md](docs/VIDEO.md)): `src/avi.c` decodes all six files exactly as Windows' own
      codecs do (`tools/videocmp.py`: every pixel and sample), `src/video.c` is the player object, `--view` runs App's
      state 2 (the logos before the language page, the bonus area's trailer, a key to skip after 60 frames,
      `--skip-intro` / `--intro` and the shim's `SkipIntro`)*
- [x] Audio backend: WASAPI/XAudio2 (or SDL2 audio on other platforms). *Done 2026-12-06: `src/audio.c`, WASAPI shared
      mode (float stereo 48 kHz, event-driven, its own thread) and a 40-channel mixer; `--mute`, `--sound-wav`*

### Phase 7: Game logic (the long one)

Much of it was ported under Phase 5's `--view` item; [docs/workdone.md](docs/workdone.md) Phase 7 lists, item by
item, what that covers. Order chosen so that each step is playable:

1. [ ] Boot flow: logos/videos → `LvlMenu` (menus, language, difficulty 1–5, save slots `game.sav`)
2. [ ] `Garden` (hub) + player controller, follow camera, collision (press nodes only, never hulls, animated root for
       distances: all from WoodyRE's notes)
3. [ ] `Level_01`…`Level_08` (Strawberry Land, Dream Land, Dream Factory): NPCs + NPC paths, camera motions
       (`CCactusCameraMotion*`), cinematics, collectibles, voices
4. [ ] Mini-games `MG_01`…`MG_06`: Dreamboat ×2, Town (finding code), Butterfly, Dream building, Car Race
       (`SET_CAMERA_MOTION_RACE`)
5. [ ] Results/save/progression; `general.cfg` options page; controls rebinding

Each feature gets a doc (`docs/<SYSTEM>.md`) and a `docs/TODO.md` row with its status, using the WoodyRE method:
decompile → document the recipe → port → compare live with the tracer.

### Phase 8: Platform, quality of life, releases

- [x] XInput game controllers. *Done 2026-12-21, step 190 (`src/pad.c`, [docs/INPUT.md](docs/INPUT.md) §9): the
      original's own pad code, equal bit for bit (`tools/padref.c`), fed from XInput. Left: a try with a real
      controller, DirectInput-only ones, SDL with the Linux build*
- [x] Keyboard and controller rebinding. *Done 2026-12-21, step 191 (`src/controls.c`, [docs/INPUT.md](docs/INPUT.md)
      §10): `--controls`, "Keys..." in the install window, `--config --key / --button`, on `general.cfg`'s own tables.
      From inside the game: step 192*
- [x] Settings in the game's own menus. *Done 2026-12-21, step 192 ([docs/MENU.md](docs/MENU.md) §11): Options leads to
      Graphics (resolution, full screen, vsync, antialiasing) and Controls (keys and buttons), in the four languages.
      The game's hint texts name the player's keys, or the controller's buttons: step 193
      ([docs/TEXT.md](docs/TEXT.md) §4.1)*
- [ ] Per-user saves (`%LOCALAPPDATA%`): put off for now (decided 2026-12-21)
- [x] Widescreen/HUD scaling options. *Done 2026-12-21, step 194 ([docs/HUD.md](docs/HUD.md) §11): the HUD and the menus
      keep their shape on any screen; the HUD's layout (wide, 4:3, stretched) and size (75 to 150 %) in the game's Graphics
      page*
- [x] Texture-pack mods. *Done 2026-12-21, step 195 (`src/texpack.c`, [docs/TEXTURES.md](docs/TEXTURES.md)): PNGs of any
      size in `mods\textures`, `--dump-textures` to start from, `--no-mods`*
- [x] CI (GitHub Actions: Windows + Linux builds, no data), tagged releases. *Done 2026-12-21, step 197
      (`.github/workflows/build.yml`, [docs/BUILDING.md](docs/BUILDING.md) §1.1): the exe on Windows, the portable parts on
      Linux, `tools/disctest.py` on both. Started by hand only. Left: the first release made from a tag*
- [ ] Linux/Steam Deck build (`build.sh`, SDL2 window/input + the Vulkan backend), with the disc reader working on image
      files. *The disc reader builds for Linux since step 196 (`build.sh`, `src/disc/osfile.c`). Left: the installer around
      it, the window, the input and the sound; put off while there is only a Windows machine to try them on*
- [ ] Later / optional: other targets (the issue #6 reporter is working on a Vita port; coordinate rather than duplicate)

---

## 5. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| The 2007 engine diverges more from Woody than the strings suggest (C++ class hierarchy, new message ids) | Less reuse, slower Phases 3–7 | Diff early (Phase 3), trust the tracer over the docs |
| D3D9 shader-path details (vertex declarations, texture stage states) | Visual mismatches | Log the D3D9 calls of the original with the tracer or an API proxy `d3d9.dll` in the local folder |
| Only one disc revision available (FR/Nordic) | Manifest covers one release | "Unverified" install mode; ask the community for the EN/DE/ES discs and Garfield/The Gift binaries |
| Three render backends triple the renderer work | Slower Phase 5 | D3D11 first and complete; Vulkan only after the game is playable on D3D11; D3D9 kept minimal; a shared render interface with a closed pipeline list |
| Matching D3D9-era look (fixed-function stages, alpha test, fog, gamma) on D3D11/Vulkan | Visual differences | Log the original's render states; screenshot comparisons against the original exe running in the same folder |
| Original exe needs registry/admin for something not found yet | Side-by-side goal weakened | Per-user shim or launcher; never touch HKLM |
| Licensing of reused code | — | GPL-3.0-or-later, provenance headers, never commit game data |

## 6. Open questions

Q1–Q4, Q6 and Q7 are answered or decided: see [docs/workdone.md](docs/workdone.md) §6.

- **Q5.** Coordinate with WoodyRE's owner and the issue #6 reporter (format deltas, string dumps). The owner asked for
  build-to-build differences

## 7. Next steps

Steps 1–199 are done; their log is in [docs/workdone.md](docs/workdone.md) §7. The playtester's report of
2026-12-12 (the key did nothing; damaging terrain did not hurt her) was steps 124 and 123, and that of 2026-12-13
(the planted trees had no collision: the dream plant's leaves) step 130. The report on 0.3.0 (the moving cloud
before Level_01's gate did not move; the other pickups showed a seed) was step 136, and that on 0.3.1 (she vanished away
from her start) step 138, that she kept her seeds after a long fall step 141, that the leaf platforms still did
not move step 142, that collecting gift boxes did nothing step 145, and that her movement jittered and the speed-up
shoe did nothing step 146; the power-ups' FX followed in step 147, the locks' sequence's FX in step 148. The report
of 2026-12-14 (silent jump pads, no balance on narrow ground, a skipped cutscene's dialogue going on, Level_01's loud
water) was step 149; the StrawberryBox locks' glow followed in step 150, tools 1 and 3's particles in step 151, tool 2's seeds in step
152, tool 4's take-off and landing in step 153, the wade's splashes in step 154, her wade's steps in step 155, what
the NPCs carry and drop in step 156, the splat bird (type 321) and its blots in step 157, MG_04's dream tank (type
120) in step 158, the whirlwind (type 102) in step 159; step 160 found that the NPCs' `0x463ef0` is not a caller
of her hurt, step 161 that the original never draws its cartoon outline, step 162 that no shadow comes
through a parent or her second body, step 163 that the camera kinds 1, 4, 7, 8 and 9 never show.
Step 164 found type 11's bit 0x800 unread and its messages 342..344 and 346 unsent; step 165 ported the menus'
particles (the music page's notes, the tally's seed burst) and found list V and 1512's list-B mode unused; step 166 found that the objects "made at run time" are the
`.ins` cameras, which the loader attaches and which do nothing. Step 167 ported the NPCs' butterfly mode (the wand's
conversion of an NPC). Step 168 found that MG_02's "fog" is the frame's order: plain objects are drawn before the
world and the blended world twice, the casters after the shadows and the dialogue cards after a depth clear. The
report on 0.6.0 was step 169: the clipped portraits were step 168's; the unlocked characters (`0x451ba0`'s swap
and her box's look), the opening's missing characters (message 1190), her moving while a gate opened (the VM's hold
skips her update) and the dropped seeds' sparkles (slot 33's `+0x174`) were ported; the held item did not
reproduce. Step 170 took her shadow away during the VM's hold and built the lists before the camera's first motion
from (0, 0, 0), as the original: Level_04 steps 3 of its 31 NPCs there, Level_05 none. Step 171 ported the pose
cache and the kept sphere (a still object is posed and relinked once, not every frame), her re-cell once a frame and
her tools' tick before the list: Level_04's lists hold the original's objects at every walk (896 is a camera).
Step 172 ported the camera feed's ray (`0x44c9bf`) and the hold it puts on the scenery in the way (slot 31
`0x4568f0`, message 1201's flag 4: the mini-games' and Level_06's objects fade to a quarter between the camera and
her); with it Level_04's lists equal the original's, order included, from 0.10 s. Step 173 found that the soft
presses' order flips with every frame, so in the original it follows the machine-timed count of page 0x20's frames,
and counted the port's tick 9 under the page as a frame. Step 174 ported the sphere cull's last pose and the blowers'
speed (type 170 is posed and relinked while in view) and read the original's list at its walk, not after its VMFrame
(one frame later): a fresh Level_03 run's lists equal the original's, order included, and the others differ only in
the parity of the groups posed every frame, which is the machine's. Step 175 sorted the 98 readers of the game's dt
`[0x55a110]` by where they run: what runs before Game::Frame stores it (her face, the wand list, tool 3's HUD, the
walk's box, respawn clocks, seeds and motes, the swarm, the dialogue, the ambience) now steps by the frame before's,
and her update by the load's 0.1 s in the frame after it: her face's dt and blink timer equal the original's in every
frame of a fresh Garden run. Step 176 ported type 326, the wand's planters that come back (slot 6 `0x4606b0`, one of
those readers): out with their FX and sound the first frame they are listed, shut and back again after the wand's
conversion, which can then take them again. Step 177 ported type 300, the dandelions (`0x4979c0` and its seeds'
`0x497760`): the Garden's three by volume 72 and Level_01's twelve blow their seeds and stay bald, as the
original's. Step 178 ported type 160, the spray of rings that message 420 starts (`0x499860` and its update
`0x4999a0`): Level_07's three at the end of the level and MG_05's two by volume 572, with its sound while in view;
`--send T:ID,ARG,..` queues a script message for tests. Step 179 ported type 340, the Garden's twelve gift stands
(`0x4643b0`, the last reader of the game's dt not ported): the seeds buy the friends, the video, the recipes and the
songs there, with the friend's card and lines, the price at the top right, the seeds' flights and the sparkle
`0x493ce0` (which tool 2's planting throws too). The report of 2026-12-16 (the rides never failed when their time ran out) was
step 180: the scripts' poll of the time, message 348, had been dropped. Step 181 gave the load's frame on the
Garden, MG_01 and MG_06 the original's game dt: 0 for the walk's readers in it, and its 0.1 s once for the pool,
the interpolators and her loss clock after the tick at 0. The report of 2026-12-16 (she stayed in the fall after
jumping up onto a moving cloud, even off it) was step 182: a ray that starts inside an object's press node leaves the
plane global `0x4ec1e0` as it was, which the port had zeroed. Step 183 gave that load frame's readers of its own dt
its 0.1 s once (the walk's in tick 9, the HUD's clocks and the voice lines after the tick at 0): the rides' HUD
clock equals the original's in every frame. Step 184 gave facecmp a frame replay (FT lines, `--face-log`): it found
the load frame's 0.1 s one ulp short (`10 × 0.01f`), `0x402d10` (the HUD, the voice lines) run before the tick that
ends its frame instead of after it, and the talking mouth's timer on the game's dt instead of the frame's own: a fresh
Garden run's face steps now equal the original's in all 1,293 frames, and voicecmp's events on its frames. Step 185
gave dialcmp a frame replay (DX lines, `--dial-log`): the cards' every placement equals the original's on fresh runs
of seven levels, and it found that the handlers' `fild` × 0.01f keeps a script's 99999999 exact where the port rounded
it to a float first (`eko_arg_k`). Step 186 drew the cards and the loss's cones only in the frames
they are placed (`+0x78` = 10 after the placer's own draw, which the render loop's slot 3 skips above 0.98). Step 187
put the original's rand() seed and the page panel's draws in vmtrace's `# F` lines: under `--vm-frames` the viewer
makes the panel's machine-timed draws, takes the seed at its tick at 0 and reports where the streams part (`VFRAND`).
It found the HUD's step under the page's last frame, the NPCs' chatter on the frame's own dt, the bumper's sound and
type 200's faces stepped while unlisted: a fresh Level_02 run's faces now equal the original's in every step. Step
188 put the level's first frames in the original's order: under the page the NPCs' first step is the closing frame's
(they stepped three times before the tick at 10, not twice), that frame runs before the tick at 0 under
`--vm-frames`, and the gas jets tick in the load's frame and, from vmtrace's new `# U` lines (the files' P lines), in
each of the page's machine-timed frames: Level_07's and Level_08's streams stay the original's (every puff of a
Level_08 run equal), soundcmp Level_07 189 of 195. The report on 0.8.3 (hurt on a jump pad, the fading cut-outs'
alpha test, the pickups' order, her standing in the air at Level_03's end) was step 189. Step 190 ported the pads
(`0x4043a0` and the pad object `0x484a70`) and feeds them from XInput. Step 191
added the controls window (`--controls`), which changes the keys and buttons in `general.cfg`, and
step 192 put them and the graphics in the game's own options menu. Step 193 made the game's hints name the player's
own keys, or the controller's buttons, step 194 kept the 2D's shape on wide screens, and step 195 added texture packs. Step 196
made the disc reader portable, with its own LZX decoder in place of `cabinet.dll`, and `.nrg` images; step 197 added the CI;
step 198 freed the frame rate, step 199 added the Direct3D 9 fallback. Next:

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
5. Without the flags the viewer still runs one 0.01 s frame per VM time, in its window too, at any screen rate (step 198). Whether the game build should run the
   machine's real frames (App::UpdateTime's dt, one or two a VM time) is left for Phase 7; MG_05's stop and Level_03's
   jump heights depend on it.
