# StrawberryRE — Work done

The finished part of the [ROADMAP](../ROADMAP.md), moved here on 2026-12-05 so the roadmap lists only what is
left. Sections keep the roadmap's names and numbers, so references such as "ROADMAP Phase 1 item 4", "ROADMAP Q3"
or "ROADMAP §7 step 4" in the other docs are found here.

Status at 2026-12-05:

*Working name: StrawberryRE. Status: Phase 0 done, Phase 1 mostly done (the C installer works from the disc image,
from the command line or its install window, and writes `general.cfg`; `StrawberryRE.exe --play` starts the original
from that folder in a window, logo videos optional), Phase 2 baseline done (analysis tools, [docs/ANALYSE.md](ANALYSE.md)), Phase 3 done (the C script VM gives the same
message stream as the original on all 15 playable levels, [docs/VM.md](VM.md)), Phase 4 done (every level file, the `common.<lang>` banks and the `Mocap*.ani` read byte-exact,
[docs/FORMAT_INS.md](FORMAT_INS.md), [docs/FORMAT_GEL.md](FORMAT_GEL.md),
[docs/FORMAT_HSM.md](FORMAT_HSM.md), [docs/FORMAT_MAT.md](FORMAT_MAT.md), [docs/FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md),
[docs/FORMAT_STS.md](FORMAT_STS.md), [docs/FORMAT_MB2.md](FORMAT_MB2.md), [docs/FORMAT_ANI.md](FORMAT_ANI.md),
[docs/FORMAT_RCK.md](FORMAT_RCK.md), [docs/FORMAT_VSH.md](FORMAT_VSH.md)), Phase 5 started (the render interface with
its closed list of 32 pipelines measured on every level, [docs/RENDER_STATES.md](RENDER_STATES.md); the HLSL
shader toolchain; the D3D11 backend, and `StrawberryRE.exe --view LEVEL` drawing the static world, culled as the
original culls it, and the `.hsm` models on all 16 levels with the level's scripts running: node and mocap animation,
the player's clips, walk, jump, fall, slide and bumpers, the soft presses, faces, dialogue cards, clip blends, the
fade, the NPCs' paths and the tools she holds, each checked against the original through the shim's captures and screenshots).
Assessment date: 2026-12-02; status updated 2026-12-05.*

---

## 4. Phases (finished items)

### Phase 0: Repository bootstrap (small)

- [x] `git init`, GPL-3.0 `LICENSE`, README with the "your own disc, no game files" policy, `.gitignore` (`extract/`,
      `game/`, `out/`, `*.mdf`, `*.cab`, …)
- [x] Build: `build.bat` with Zig `cc` (same approach as WoodyRE: nothing to install, SHA-256-pinned download).
      C99, x86-64 baseline. Add `build.sh` later. (Hash checked with .NET, not `Get-FileHash`, which fails when
      Windows PowerShell is started from PowerShell 7.) `src/main.c` is a CLI stub with the Phase 1 options
- [x] Shader toolchain: shaders are written once in HLSL and compiled **offline at build time**. D3D11/D3D9 bytecode
      comes from `d3dcompiler_47.dll`, which ships with Windows 10/11. SPIR-V for Vulkan comes from DXC (SHA-256-pinned
      download, like Zig). The compiled bytecode is embedded in the exe, so players need no shader compiler.
      *Done 2026-12-03 for DXBC: `tools/hlslc.c` compiles `src/shaders/shaders.lst` (SM 4.0 and SM 2.0) into
      `build/shaders/shaders_dxbc.h` (`build.bat shaders`; the exe builds run it first), with reproducible output.
      Done 2026-12-07 for SPIR-V (step 69): `hlslc --spirv DXC` runs DXC on the list's SM 6.0 lines into
      `build/shaders/shaders_spirv.h`; DXC is the pinned v1.9.2609 release in `tools/dxc`, a Vulkan SDK's or one on
      PATH, else that release is downloaded and checked against its SHA-256*
- [x] Bring in WoodyRE as reference: a read-only clone in `ref/WoodyRE` (git-ignored), pinned to `84797a2`; see `ref/README.md`
- [x] `.recomp.json` (same schema as WoodyRE) with this disc's hashes (validates against recomp.fyi's v1 schema)
- [x] Developer layout as in WoodyRE: `extract/` = disc contents (`tools/discscan.py --extract`), `game/` = installed
      original (`tools/devinstall.py`), both git-ignored

### Phase 1: Disc reader, installer/extractor, original running on Win11

The extractor is a module of `StrawberryRE.exe` (first-start flow, as in WoodyRE's `datasetup.c`) and also a command-line
mode (`StrawberryRE.exe --install <image|drive|folder> [--dest DIR] [--lang fra]`) for scripting and testing.

**Python reference implementation done** (`tools/disclib/`: `image.py`, `iso9660.py`, `cab.py`, `nsis.py`; CLI
`tools/discscan.py`; install logic `tools/devinstall.py`). It reads `Shortcake.mds` directly and reproduces every SHA-1
above. The C items below port it.

**C port done (2026-12-02)**: `src/disc/` (`image.c`, `iso9660.c`, `cab.c`, `lzma.c`, `nsis.c`, `sha1.c`) + `src/install.c`.
`StrawberryRE.exe --install Shortcake.mds --lang eng` wrote the same 316 files (before Q7 (b); now `--lang fra` gives 323) with the same SHA-1s as
`devinstall.py --lang eng` (707 MB in about 7 s), with all 316 checked against `src/datafiles.h`. `--list <src>` prints the
disc and Setup.exe payload with SHA-1s (all 34 + 26 match), and `--verify [DIR]` re-hashes an install. Tested sources:
`.mds`, `.mdf`, a folder copy, and `.iso`/`.cue+.bin`/headerless `.bin` made from the `.mdf`.

1. **Image readers** (`src/disc/`)
   - [x] `.mds` parser (sector size, subchannel, track start) → `.mdf` sector reader (2448/2352/2048)
   - [x] `.iso` (2048), `.bin/.cue` (2352, Mode 1 and Mode 2 Form 1), `.img/.ccd`, headerless images sniffed
   - [x] Mounted drive / plain folder (Windows mounts `.iso` itself; `.mdf` needs our reader)
   - [x] ISO9660 reader (+Joliet names, multi-extent files); case-insensitive lookup, strip `;1`
2. **Container readers**
   - [x] **MS-CAB with LZX** (our own decoder since step 196): Windows' built-in `cabinet.dll` FDI API (`src/disc/cab.c`), streamed from the image
         with no temporary copy of the 559 MB CAB; output hashed while written. Also unpacks the MSZIP d3dx CAB
   - [x] **NSIS 2.x** solid-LZMA payload: parse the firstheader, decompress (`src/disc/lzma.c`, our own decoder written
         from the public-domain LZMA spec, so no SDK to vendor), walk the header's entries to recover file names. Only
         solid LZMA in C (this disc's format); the Python reader also handles the other layouts. Recover the **install script** too (the `EW_*` opcodes) to learn
         exactly what the original setup writes: target folders, the `common.<lang>` rename, language handling, registry
         values, the `general.cfg` default. *Script recovered (Python): [docs/INSTALL.md](INSTALL.md). It writes
         no `general.cfg` and unpacks every language; the only per-language choice is `Detect_<L>`/`Print_<L>` →
         `Detect.exe`/`Print.exe`*
3. **Install logic**
   - [x] Language choice (FRA/ENG/NOR/DAN on this disc; `--lang`, default from the Windows UI language). **Decided
         (Q7 (b)):** the game asks for the language on a screen at every start, so every install gets all four
         `common.*` and `Music\Title*.wav`, and only the `--lang` language's `Voices\<Lang>\` (`--all-voices`: all four).
         `--lang` also picks `Detect_<L>`/`Print_<L>`. A `--lang fra` install is 323 files, 801 MB, the same in C and in
         `devinstall.py`. English has 70 voice files, not 71: no `Voices\Eng\02\43.wav`
   - [x] App-local `d3dx9_29.dll` from `DirectX\Feb2006_d3dx9_29_x86.cab` (8.3: `FEB20064.CAB`). It is MSZIP, not LZX,
         so plain inflate unpacks it. Never run DXSETUP
   - [x] **`general.cfg` writer** (`src/gencfg.c`, reference `tools/gencfg.py` with a `dump` decoder; same bytes for the
         same options). Every field is in [docs/SETUP.md](SETUP.md), from static analysis of `Setup.dll` and of the
         reads in `Strawberry.exe`. It matches the file `Detect.exe` wrote on every field the game reads. `--install` writes
         it only when the folder has none (the game rewrites it), and `--config [DIR]` rewrites it. Options: `--mode WxH`
         (default 1024x768 if the display lists it, else 640x480; Setup.dll's own default is broken, see SETUP.md §2),
         `--quality 0-2`, `--pad keyboard|analog|digital` (the original defaults to keyboard only). `devinstall.py` writes it
         too. **Live-checked 2026-12-02:** `Strawberry.exe` starts with the generated cfg and `Detect.exe` never runs.
         *Answered (step 206): the volumes are `+0x80`, the sound effects', and `+0x84`, the music's (SETUP.md §1)*
   - [x] Manifest + SHA-1 of every file (`src/datafiles.h`, generated by `tools/mkmanifest.py` from
         `extract/manifest.json`; 581 entries) for this disc; `--verify`. A known file with another hash stops the
         install; files of unknown discs (German/Spanish/English-only editions) install as "unverified" and are listed
   - [x] Atomic finish: each file is written to `.partial` and renamed; `install.json` is deleted first and written last,
         so its presence means a complete install
   - [x] Progress UI (`src/setupui.c`, 2026-12-02): a plain Win32 window, laid out in code at per-monitor DPI, opened
         by a double-click when no install is found, or by `--setup`. It finds the disc in a CD/DVD drive (else image
         and folder pickers), and offers the folder, the voice language, graphics quality, resolution, controls, the
         window/borderless/skip-intro options, all voices and Print.exe. It shows the size needed (from
         `src/datafiles.h`) and the free space, then runs `install_run()` on a worker thread with a progress bar, the
         log (`say_hook`) and **Cancel**, which stops after the current file, leaves no `.partial` files and writes no
         `install.json`. It copies `StrawberryRE.exe` into the install folder; **Play** then starts the original
         from there. *Live (2026-12-02): install from `Shortcake.mds` in 7 s, `--verify` 323 files / 0 problems;
         Cancel; Play starts `Strawberry.exe` in the folder.* Not done: a Start-menu shortcut (it would be the
         only thing written outside the folder, so it would need its own option)
   - [x] Embed the windowed-mode shim (`d3d9.dll`) in `StrawberryRE.exe` (RCDATA `IDR_D3D9_SHIM`, `src/resource.h`;
         `build.bat` builds the 32-bit DLL before the exe). `--install` writes it **by default**, because the original's
         full screen is black on Win11, plus `StrawberryRE.ini` when the folder has none (`--borderless`, `--scale N`).
         `--fullscreen` leaves it out and removes our earlier `d3d9.dll` (recognised by the `StrawberryRE.ini` string
         in it; any other `d3d9.dll` is left alone). Listed in `install.json` as our own file, not a disc file.
         Live-checked: the language screen appears in a window from such an install. (`devinstall.py` keeps
         `--windowed` opt-in)
4. **Running the original on Win11**
   - [x] Confirm `Strawberry.exe` starts from the local folder. *Live (2026-12-02), `StrawberryRE.exe --install
         --lang fra` into a fresh folder + the windowed shim: no registry entries, generated `general.cfg` accepted, logo
         videos with sound, language screen, title screen, main menu, a new adventure with its first in-engine cutscene,
         all in a window at 1024x768. **The working directory must be the install folder**: started with another CWD,
         the game exits within seconds without a window (it opens `general.cfg`, `StrawData\...` relative to the CWD).
         Any shortcut or launcher we make must set "Start in". Still open: DInput8 pads*
   - [x] **Launcher** `StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]` (`src/main.c`): starts
         `Strawberry.exe` with DIR as its working directory (default: the exe's own folder if it holds the game, else
         `%LOCALAPPDATA%\StrawberryRE`). Started with no arguments, `StrawberryRE.exe` does the same while the recomp
         has no engine. *Live (2026-12-02): started from another CWD (also by double-click), the game runs; a folder
         without the game gives a clear error.*
   - [x] **Skip the logo videos**: shim `SkipIntro=1`. `--install --skip-intro` writes it into a new ini, and
         `--play --skip-intro` / `--intro` sets `STRAWBERRYRE_SKIPINTRO` for one run. The boot state machine
         (`0x401f20`, video index at `this+0xf4`) plays `StrawData\Videos\<n>.avi` for n = 0, 1, 2, … through
         DirectShow (`CoCreateInstance(CLSID_FilterGraph)`, `IGraphBuilder::RenderFile`, `0x432fb0`). When the next
         file fails to open it leaves the intro for the language screen (`VFW_E_NOT_FOUND` → −2 at `0x432ea7` →
         `0x40210a`). That is how it ends after `3.avi`, since there is no `4.avi`. The shim hooks the import of
         `CoCreateInstance` and answers `VFW_E_NOT_FOUND` for `0.avi`–`3.avi`. `10.avi` and `20.avi` are videos
         started later through the same state machine, and still play. The game's own skip key on a logo skips the
         rest too (it sets the index to −10). *Live (2026-12-02): straight to the language screen; the shim log shows
         one `RenderFile(...0.avi): skipped`.*
   - [x] Confirm the original can keep the name `Strawberry.exe` next to `StrawberryRE.exe` (**decided default**): it
         ran with `StrawberryRE.exe` in the same folder, under its own name, so no rename is needed
   - [x] Windowed play of the original: on Win11 its exclusive full screen stays **black after the logo videos** (the
         game runs behind it). The engine has a complete windowed path (`0x41a366`) but no way to turn it on, so
         `src/shim/d3d9_shim.c` (`build.bat shim`, 32-bit) is an optional app-local `d3d9.dll` that forces
         `Windowed = TRUE` in `CreateDevice`/`Reset` and gives the game's popup window a title bar. Settings in
         `StrawberryRE.ini [Original]` (`Windowed`, `Borderless`, `Scale`, `FreeMouse`, `Cursor`, `Log`). The game takes
         its DInput mouse **exclusive + foreground** (`0x485085`) and hides the cursor (`ShowCursor(FALSE)` `0x40994b`,
         `SetCursor(NULL)` on `WM_SETCURSOR` `0x409e82`), so in a window the mouse was dead: the shim patches those
         three imports in memory (mouse → non-exclusive, cursor kept visible). `devinstall.py --windowed` installs
         it, and `StrawberryRE.exe --install` installs it by default (item 3). The exe stays byte-identical. The game
         **pauses while its window is not in the foreground** (videos included): traces and automated runs must give it
         focus. The same DLL is where the Phase 2
         D3D9 call logger goes. Note for Phase 5: the recomp's D3D9 fallback must load `d3d9.dll` from the system folder
         by full path, or it would pick up this shim


### Phase 2: Static analysis baseline

*Done 2026-12-03: [docs/ANALYSE.md](ANALYSE.md). Coverage 8.1 % of the game code named (from 2.0 %).*

- [x] Port WoodyRE's analysis tools to Strawberry: `disasm.py`, `funcinfo.py`, `string_refs.py`, `exe_strings.py`,
      `exe_tables.py`, `classmap.py`, `coverage.py` (+ the HTML coverage map). They share `tools/exelib.py`, which finds
      functions from call targets, code pointers, immediates and padding, keeps switch tables and dinput8.lib's data
      formats out of the code, and gives each C++ EH funclet to its function (3,842 functions: 2,856 game, 341 CRT,
      645 funclets). New: `tools/comcalls.py` names the COM calls and lists the constant D3D9 states
- [x] Use the assert/source-file strings (`CCactus*` class names, `C:\EkoProject\...cpp`) and the vtables to name
      functions (`GAME_NAMES` in `exelib.py`; `classmap.py`: 158 vtables, 133 with a base, few named because few
      strings name a class). The MSVC6 runtime is **`0x49dc20..0x4a9a90`, in the middle of the game code**; the 54
      runtime functions the game calls are named (ANALYSE.md §2–3). No STL
- [x] Import table → subsystem map: D3D9 device/vertex declarations, DSound, DInput8, mmio, COM/DirectShow
      (`exe_tables.py imports`, `comcalls.py`: 524 device calls in 48 functions, the DirectShow video player, D3DX used
      only for the font and shader assembly)
- [x] `docs/ANALYSE.md`: memory map, globals, main loop, frame timing (WoodyRE: "several formulas are per frame, not per
      second"). **Variable time step**: one update per frame, `dt` from QPC clamped to `(0, 0.1]` s, scaled by a game
      speed; the game freezes when not in the foreground because the loop calls `WaitMessage` (by design)
- Found on the way: the PC build loads only 4 `.vsh` files (`straight`, `lightsource`, `2bones_skin`, `SkinnedCartoon`)
  plus 2 inline vs.1.1 programs, and no pixel shader (ANALYSE.md §6.3); `SetTypeInstance` is `0x404ea0` (messages
  1200–1202); the VM dispatch is `0x4480b0` with 62 handler slots (§8, the Phase 3 starting points)
- [x] A D3D9 call logger in the shim for the dynamic side: done 2026-12-03 in Phase 5, `src/shim/renderlog.c` +
      `tools/rstates.py` ([docs/RENDER_STATES.md](RENDER_STATES.md)): the full device state at every draw, per level

### Phase 3: Script VM and message catalogue

Done 2026-12-03; details in [docs/VM.md](VM.md).

- [x] `code` file header: compiler version 6 in all 16 files, the same as the emulator's 6 in `VM::LoadCode`
      (`0x447b20`); the layout is Woody's, with `0xFADEFADE` before the collision table
- [x] Opcode dispatch `VM::Step` `0x4480b0`, table filled by `0x4480f0`: **65 slots**, Woody's 63 plus op 64
      `SENDNOW` (a message handed to the router at once). `tools/ekodisasm.py`: 0 errors on all 16 `code` files
- [x] Message routing (`Game::DrainMessages` `0x402640` → `SetTypeInstance` for 1200..1300, else the router
      `0x401c40` by id range), and the type → class map (`tools/typemap.py`: 53 script types, 48 classes; only type 1
      builds the player)
- [x] **Live tracer**: `tools/vmtrace.py` (+ `dbglib.py`), with `--goto` driving the menus through `Input::Pressed`
      and the inactive-window freeze turned off. `--level NAME` reaches any level by rewriting the game's own level
      request (`App::RequestLevel` `0x407910`, VM.md §9.1). Reference streams for all 15 playable levels (kept under
      `out/`)
- [x] C VM `src/ekovm.c` + harness `src/ekorun.c` (`build.bat ekorun`): `tools/tracecmp.py` finds every init and
      tick identical to the original on all 15 playable levels (120 s each, 2026-12-03), with the engine events and
      the shared `rand()` seeds replayed
- [x] Level forcing (2026-12-03): the level-select menu page 38 and a disabled developer level picker (dialog 102,
      `level.nam`) found in the exe; the tracer uses the request path instead (VM.md §9.1)

### Phase 4: Data formats

All parsers must pass a "byte-exact to EOF on all 16 levels" check, as in WoodyRE.

- [x] `.ins` (models, skeletons, instances, cameras, volumes): done 2026-12-03, [docs/FORMAT_INS.md](FORMAT_INS.md),
      `tools/insparse.py` reads all 16 files byte-exact. Woody's format with 3 new node fields, UV triangle groups in
      place of the 16-byte triangle list (36 B/triangle, a subset kept when the `.hsm` option is on) and a 4-bit split
      in the instance id. Cross-check: `nslots == nobj` on all 16 levels; volume/collision ids match the code header on
      11 (5 levels have 1–24 more volumes in the code, as in Woody)
- [x] `.gel` (geometry + kd-tree): done 2026-12-03, [docs/FORMAT_GEL.md](FORMAT_GEL.md), `tools/gelparse.py`
      reads all 16 files byte-exact and every WoodyRE invariant holds (kd-tree, sectors, neighbour links). No portals,
      `0x00RRGGBB` vertex colours, stored kd count. All polygons of a level share one material value: the `.gel` is the
      collision + visibility mesh, and the world is drawn from the `.sts`
- [x] `.hsm` (hardware-skinned meshes): done 2026-12-03, [docs/FORMAT_HSM.md](FORMAT_HSM.md),
      `tools/hsmparse.py` reads all 16 files byte-exact. Chunked (`BML1`/`MSH1`/`SKIP`/`STR1`/`PCK1`/`EML1`), one
      object per `.ins` model: D3D9 vertex streams (position, normal, colour, UV, 2-bone weights, D3DCOLOR bone slots)
      and a u16 triangle list, cut into packs of at most 16 bones. Joined packs = the `.ins` UV groups in order, 89 of
      them doubled with back faces. Used only when the device has vs_1_1 (`Renderer+0x29`), else the `.ins` CPU path
- [x] `.mat` (materials + textures, Woody's `.tex`): done 2026-12-03, [docs/FORMAT_MAT.md](FORMAT_MAT.md),
      `tools/matparse.py` reads all 16 files byte-exact (`--png` exports a frame). Chunked (`MATF`/`MAT `/`TEX `),
      8-bit palettized power-of-two textures with a BGRA palette, layers × frames per material. Material = blend mode
      (opaque, alpha test, additive, alpha blend sorted into 100 layers, no-z-write), the two-sided flag (0x08: exactly
      the 89 doubled `.hsm` groups; the exe never reads it), clock-driven frame animation (6 modes), the sky backdrop
      and the face tags (3000 mouth, 3001/3002 eyes). Material id `0xFFFFFFFF` = none (the 20 one-group `.hsm` SKIPs)
- [x] `.col`, `.vis`, `.lit`: done 2026-12-03, [docs/FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md),
      `tools/colvislit.py` reads all 16 levels byte-exact. `.col` is Woody's (phase masks included); `.vis` has the same
      records but one per **sector**, keyed by the floor group under the viewer (no fallback entry); `.lit` is down to
      one white light per level, whose file position is never used: the engine moves it next to the camera every
      frame. `.ins` instances + cameras + lights fill the object table exactly on all 16 levels
- [x] `.sts`/`.std` (static world render meshes): done 2026-12-03, [docs/FORMAT_STS.md](FORMAT_STS.md),
      `tools/stsparse.py` reads all 32 files byte-exact. One batch per `.gel` group of textured, vertex-lit triangle
      strips (FVF XYZ|DIFFUSE|TEX1, one sub per `.mat` material), drawn for the groups the `.vis` marks. The `.std` is
      the `.gel` mesh in the same format, for a debug view the game never loads
- [x] `.mb2` (node names): done 2026-12-03, [docs/FORMAT_MB2.md](FORMAT_MB2.md), `tools/mb2parse.py`. `BNAM`
      string table indexed by the `.ins` node id (exactly `1 … n−1` on all 16 levels). Prefixes `~1:` (offset nodes),
      `@` (= the hull nodes), `¤OptiObjet` (= the bbox nodes). `0x43f800` binds the nodes by name to an animation
      set's track names (`node+0x28`), the way in for `Mocap*.ani`
- [x] `.rck` + `common.<lang>`: done 2026-12-03, [docs/FORMAT_RCK.md](FORMAT_RCK.md), `tools/rckparse.py`
      reads all 20 banks byte-exact (16 levels + 4 languages). Woody's RKET container (the header's per-type byte
      totals now known) with 16-bit PCM sounds, bottom-up BGRA images, glyph-code strings and Woody's font. Each
      language has its own font and glyph order: `FONT_CHARS` decodes all 901 strings of each (English by eye, the
      others by matching glyph shapes). The level-bank strings are unreferenced leftovers. Open: the `@1`/`@2` markup
- [x] `Mocap*.ani`: done 2026-12-03, [docs/FORMAT_ANI.md](FORMAT_ANI.md), `tools/aniparse.py` reads all 11
      byte-exact. Chunked (`BNAM`/`ANIH`/`ANIM`/`KEYS`/`CSTM`): named tracks, clips at 50 fps (MocapCha 30), 8-byte
      packed quaternions (3 × 21 bits) + metre positions, per-clip timed events. Animation id 1000 + clip; tracks bind
      to nodes by `.mb2` name (`0x43f800`) and hold model-space transforms relative to a T-pose bind pose whose joints
      are the `.ins` node `tail` positions (that field answered). `LoadMocap` `0x406ff0` picks the files per level;
      `Mocapfin`/`Mocapint` are never loaded. What the `CSTM` event types do: answered since, FORMAT_ANI.md §7
- [x] Visual checks in **Blender** (no web viewer: decided 2026-12-03): done 2026-12-03. `tools/export_gltf.py`
      writes glTF 2.0 (the `.sts` world per `.gel` group, the `.hsm` models at their `.ins` instances, `.mat` textures
      as PNG, `.mb2` names) to a folder outside the repo (`$STRAWBERRYRE_EXPORT/<LEVEL>/`) by default, never into the repo. `tools/blender_check.py`
      imports it headless, shows texture × vertex colour × 2 as emission, renders `top`/`persp`/`models`/`focus`
      PNGs and saves a `.blend`. All 16 levels import and look right. It confirmed centimetre units, the instance quaternions, and `.hsm` vertices in bind-pose model space (Z-up models). `--anim` adds
      skeletons, skinning and the `Mocap*.ani` clips (checked: girls, Bat, Bird, DreamTank, Dreamboat). Still to
      add: the `.ins` inline animations, animated materials. *Corrected 2026-12-03: the exports negated z, but a
      screenshot of the original showed the data is right-handed, y up, as glTF (RENDER_STATES.md §7). They now keep
      the axes, and `blender_check.py --game-cam` renders from the original's camera to lay over its screenshot*
- [x] Shaders: done 2026-12-03, [docs/FORMAT_VSH.md](FORMAT_VSH.md), `tools/vsconst.py` (a live probe of every
      `SetVertexShaderConstantF` site). The exe loads 4 files + 2 inline programs; the register layouts of all of
      them are written down and checked live in 7 scenes. **Only the skinned path draws with shaders there**:
      `2bones_skin` (lit, mode 7) and `SkinnedCartoon` (mode 5: a half-Lambert coordinate into a code-made 2-band ramp
      texture, which gives the cel look). The `straight`/`lightsource` and inline toon/outline paths run their setup but
      no render node of their type was drawn, so no outline was seen; everything else is fixed function

### Phase 5: Renderer (in progress: what is done so far)

- [x] **Render interface** (`src/render/rhi.h`): a thin layer shaped around what this game draws, not a general
      engine. It covers buffers, textures, a fixed set of pipeline states (blend, depth, cull, alpha test as a shader
      variant), constant blocks, draw calls and present. The original's D3D9 render-state combinations are captured in
      Phase 2/4 and turned into a closed list of pipelines. Vulkan needs exactly that, and D3D11 state objects map onto it
      1:1. *Done 2026-12-03 (the interface; no backend yet): [docs/RENDER_STATES.md](RENDER_STATES.md). The
      shim's render-state logger on the menus + all 15 levels (24.6 M draws) reduces to **32 pipelines**
      (`src/render/rhi_pipelines.h`), 4 vertex + 4 pixel programs, 4 layouts and **one** sampler state.
      `tools/rstates.py report --check` maps every logged draw to its entry. Found on the way: the original draws
      every frame into an off-screen 1024×768 A8R8G8B8 target and StretchRects it to the backbuffer (`0x41a440`), and
      it has stencil shadow volumes (`0x429b90`), drawn by `--view` since step 115*
- (partly done; what is left is in the ROADMAP) **D3D11 backend** (`render_d3d11.c`, the default on Windows): feature level 11_0, with 10_0 as the lowest it
      accepts. Plain C through `COBJMACROS`; the headers come with Zig/mingw. Flip-model swap chain, any resolution or
      aspect ratio, borderless/exclusive full screen, vsync on/off, MSAA. *Mostly done 2026-12-03:
      `src/render/render_d3d11.c` implements all of `rhi.h`. `d3d11.dll` is loaded at run time and all 32 pipelines are
      built at start-up. There is a FLIP_DISCARD swap chain (FLIP_SEQUENTIAL as fallback) with tearing when vsync is
      off, a D24S8 main target (MSAA resolved at present), aspect-kept scaling to the window, a per-frame ring for the
      immediate draws (fans become lists) and `rhi_read_pixels` for screenshots. Borderless full screen exists in the
      viewer (F11 / Alt+Enter). Done 2026-12-06: exclusive full screen (`--view --fullscreen`) and the `--debug`
      layer's messages (step 68)*
- (partly done; what is left is in the ROADMAP) **Shaders in HLSL, one source for every backend**: rewrite the 6 programs the exe uses (docs/FORMAT_VSH.md:
      `2bones_skin` and `SkinnedCartoon` first, as only they drew in the scenes probed; then `straight`, `lightsource` and
      the inline toon/outline pair; `Skinned`, `billboard`, `deform`, `modifuv` are never loaded) and add pixel shaders
      for the D3D9 fixed-function texture stages the original sets (the `MODULATE2X` chain and the toon ramp). Compiled to DXBC (D3D11, SM 4.0/5.0), SPIR-V (Vulkan) and
      SM 2.0/3.0 (D3D9 fallback). *Started 2026-12-03: `src/shaders/game.hlsl` has both skinned programs (FORMAT_VSH
      §4.2/4.3, with the original c0..c64 register layout as the constant buffer), the two fixed-function vertex paths
      (FVF `0x142`, `0x144`) and the pixel side of the stages (`MODULATE2X` chain, alpha test, ramp). They compile
      for SM 4.0 and SM 2.0 but are not yet checked on screen. 2026-12-06: the other four programs too, and every one
      checked against the original's assembly (step 68). 2026-12-07: SPIR-V, for the Vulkan backend (step 69)*
- [x] **Vulkan backend** (`render_vk.c`): Vulkan 1.1, the main path for Linux/Steam Deck. *Done 2026-12-07 on
      Windows (step 69): all of `rhi.h` behind `--renderer vulkan`, pixel for pixel D3D11's picture
      (`tools/backendcmp.py`), the validation layer silent; what is left (other window systems, other GPUs) is in the
      ROADMAP*
- (partly done; what is left is in the ROADMAP) Static world (`.gel` + `.mat` + `.lit`), visibility (`.vis` + kd-tree), skinned characters, cartoon outlines,
      particles, 2D/HUD, fonts (a glyph atlas from the `.rck`/system font in place of `D3DXCreateFont`). *Started
      2026-12-03: `src/level/` loads the `.sts` and `.mat` in C, and `StrawberryRE.exe --view LEVEL` draws the
      static world as `0x4208b0`/`0x420c20` do: opaque and alpha-tested subs, then the blended subs in 100 layers, with
      animated material frames. All 16 levels load, with the triangle counts of FORMAT_STS.md. It has a free camera,
      `--cam`, and `--shot FILE.png`. It found that **the original's camera is mirrored** (RENDER_STATES.md §7), which is
      why it culls CW. The sky box (`0x40a5c0`) is drawn as the original does, checked against its own sky pass
      (RENDER_STATES.md §9). The `.hsm` models are drawn at their `.ins` instances (`src/level/ins.c`, `hsm.c`; counts
      equal to the Python parsers' on all 16 levels) through the skinned pipelines, in the bind pose: every palette
      bone is the instance's world matrix. On Garden they lay over the original's screenshot (`tools/shotcmp.py`),
      apart from objects the scripts hide or move. The parallax backdrop of the 10 tag-0x400 levels (`0x433390`) is
      drawn since 2026-12-04 (`src/parallax.c`, after the opaque world as `0x40b403` does); its packets equal the
      original's vertex for vertex on Garden, Level_02, Level_07 and MG_03 (RENDER_STATES.md §9). The world batches are culled as the
      original culls them since 2026-12-04 (`src/level/gel.c`): the `.vis` entry of the camera's sector and floor group,
      filtered by the group table the level's own code opens in its first ticks (run in the C VM inside the viewer). The
      batch lists equal the original's, in order, on all 15 playable levels (FORMAT_COL_VIS_LIT.md §2.1). The instances
      are posed by their `.ins` node animation since 2026-12-04 (`src/level/anim.c`: the pose walk `0x43e1c0`, the
      PlayAnim messages and the clock). The level's code keeps running in the viewer and starts the animations, and
      each pack's palette is `pose · translate(−tail)`. That equals the original's uploads (captured by the shim,
      `tools/skincmp.py`) within 0.001 on Garden, Level_02 and Level_07 (FORMAT_INS.md §8). Since 2026-12-04 the
      objects are drawn as the original picks them: attached to sectors, shown and hidden by the scripts' messages,
      listed by the second half of `0x4147b0` and culled by sphere (`0x435590`, `0x466430`). The base-class cull
      agrees with the original's on every listed object of the levels compared (FORMAT_INS.md §9). The mocap (`.ani`)
      clips play since 2026-12-04 (`src/level/ani.c`, the request controller in `anim.c`). Birds, bats and the player
      stand on request 0 of their controller, and type 190 plays the cutscene clips the scripts name. The pose equals
      the original's uploads within 0.01 wherever the clip is known (FORMAT_ANI.md §8). Since 2026-12-04 the player
      chooses her clip as the original does (`src/player.c`: the scripts' walks, the stand, the fidgets, the hold of
      message 310; FORMAT_ANI.md §9). Since 2026-12-04 she walks where the scripts steer her: along the Ways, on the
      floor of the world and its objects, put down after a teleport ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md)), and the
      bumpers fly her along the original's curve (message 410, state 3). Since 2026-12-04 she jumps when the scripts
      say so and falls off ledges (the jumper `+0x5f8`, message 338, the sweep's vertical half and the ground test).
      Since 2026-12-04 the soft presses sink and spring back under her (`src/soft.c`, message 122 [inst, 3],
      [docs/SOFT_PRESS.md](SOFT_PRESS.md)), and the instances' matrices follow them. Since 2026-12-04 the walls
      push her out (`0x414e10`, PLAYER_MOVE.md §9), and she slides down slopes that are too steep (PLAYER_MOVE.md
      §10). Since 2026-12-04 the player and the friends blink, pull faces and talk through their texture lists, and
      the clips' events reach their listeners ([docs/FACE.md](FACE.md)). Since 2026-12-04 the friends' dialogue
      cards show in front of the camera (type 110: intro, talk with the queued clips, outro) and cross-fade their
      clips through the pose blender `inst+0x90` ([docs/DIALOG.md](DIALOG.md)). On Garden and Level_06 the
      events match the original's in order and spacing, and on Garden the card lies over the original's picture.
      Since 2026-12-05 the player's clip changes blend as the original's do (the count's table `0x441e70`, the
      bumper's own starts; DIALOG.md §3.1). Since 2026-12-05 objects fade in and out as the scripts' messages 320/321
      say, are drawn see-through below 253/255 (depth and alpha first, then blended, far to near) and stop being floors
      and walls past 0.9 ([docs/FADE.md](FADE.md)); Level_03's stars have the original's alpha. Since 2026-12-05 the birds and bats walk and fly
      along their NpcPaths, turning as they go ([docs/NPC.md](NPC.md)); on Level_07 and Level_08 they keep to the
      original's tracks within 0.85. Since 2026-12-05 she turns with her facing, holds her picked tool at her hand and
      the others fade out there at the start ([docs/TOOLS.md](TOOLS.md)). Since 2026-12-05 the
      friends talk for as long as their voice lines last, timed as the original's controller `0x4718b0`
      ([docs/VOICE.md](VOICE.md)). Since 2026-12-05 the subtitles are drawn: the cloud box and the text box
      `App+0x8c` in the common bank's font, with the shadow, the fades and the `@1`/`@2` highlights; on Garden, Level_03
      and Level_05 every 2D quad equals the original's ([docs/TEXT.md](TEXT.md)). Since 2026-12-05 the HUD is
      drawn once the scripts' message 1151 lets it show: the outfit icon, the collection panel with its turning sprites
      and count, and on the story levels the tools' gauge and the tool wheel. On Level_02, Garden and Level_07 every
      HUD quad equals the original's, apart from the count of collectibles taken ([docs/HUD.md](HUD.md)). Since
      2026-12-05 `--view LvlMenu --menu-page N` draws the menus' first pages: the language page and the main menu
      equal the original's quad for quad ([docs/MENU.md](MENU.md)). Not drawn yet: the sound, the other objects
      the classes move themselves, the HUD's particles, the menus' other pages. The sound plays since 2026-12-06
      ([docs/SOUND.md](SOUND.md)). The characters are drawn with `SkinnedCartoon` and the key light since 2026-12-04, with the
      original's constants on every object compared (FORMAT_VSH.md §4.4)*

**Moved here from the ROADMAP on 2026-12-21**, as it stood after step 199. What was still open in it is in the ROADMAP; its two
leftovers were closed: Level_04's object 896 is an `.ins` camera (step 171), and the confirm page's panel draws come
from the original's frame lines under `--vm-frames` (step 187).

- [x] **Render interface** (`src/render/rhi.h`, 32 pipelines; [docs/RENDER_STATES.md](RENDER_STATES.md))
- [x] **D3D11 backend** (`render_d3d11.c`, the default on Windows): feature level 11_0, with 10_0 as the lowest it
      accepts. *Done 2026-12-06: all of `rhi.h`, flip-model swap chain, vsync/tearing, MSAA, borderless and exclusive
      full screen (`--fullscreen`: the desktop's mode, taken again after Alt-Tab), and `--debug` prints the debug
      layer's warnings and errors and a live-object report at exit: 0 on Level_01, 07 (MSAA 4), Garden, MG_03, the
      menus and in exclusive full screen*
- [x] **Shaders in HLSL, one source for every backend** (DXBC, SPIR-V, SM 2.0/3.0). *DXBC and SM 2.0 done
      2026-12-06: all six programs the exe uses (`2bones_skin`, `SkinnedCartoon`, `straight`, `lightsource`, the inline
      toon and outline) and the fixed-function paths in `src/shaders/game.hlsl`; `tools/shadercmp.py` runs each against
      the original's vs.1.1 assembly, within 1.2 float32 ulps ([docs/FORMAT_VSH.md](FORMAT_VSH.md) §10). SPIR-V
      done 2026-12-07: the same file through DXC (`hlslc --spirv`), Vulkan sets and bindings under `__spirv__` only
      (step 69).* The node programs on screen wait for a level that shows a type-4/5 node
- [ ] **The game drawn in `--view`** (static world, visibility, models, animation, the player, NPCs, faces, dialogue,
      fades, tools, voice timing, subtitles, HUD, the pickups, the menus' front end, the pause in a game and the
      level requests with App::Frame's level change, Continue and the save pages, the end of a level, the end of the
      game, the bonus area, all 44 menu pages, the game camera, the level's first frame and the input's action
      tables with the keyboard ([docs/INPUT.md](INPUT.md)), the four tools in use (tool 4, the butterfly
      ride: [docs/TOOLS.md](TOOLS.md) §10), type 320's swarm with her catch mode and the hurt (§6), tool 3's HUD (§9.4), the seeds
      she drops and their flight ([docs/COLLECT.md](COLLECT.md) §3.1, the mini-games' §3.2), the contacts' hurt (§6.2) and the NPCs'
      ([docs/NPC.md](NPC.md) §5.2), her
      press-collision events and the ray ([docs/RAY.md](RAY.md)), the mini-games' ride, forks and HUD
      ([docs/MINIGAME.md](MINIGAME.md)), the camera's shake and the second stick's part in the follow camera
      ([docs/CAMERA.md](CAMERA.md) §4.4, §2), her camera vector's place in the frame (§2, §8), the pickups' sparkles and the take's burst
      ([docs/PARTICLE.md](PARTICLE.md) §13), the frame's object list in `--time` runs and its order
      ([docs/FORMAT_INS.md](FORMAT_INS.md), List), the order within a sector (the clock's relink, §9), the
      first frame under page 0x20 ([docs/VM.md](VM.md) §5), the stencil shadow volumes (`0x429b90`,
      [docs/RENDER_STATES.md](RENDER_STATES.md) §4.1), the KeyFinder and the locks' lists and placements
      ([docs/HUD.md](HUD.md) §7), the dashboard's particles (§8), the subtitles' button icons and the cloud box's
      portrait ([docs/TEXT.md](TEXT.md) §3, §5), the dialogue cards' camera object (camera 0's holder,
      [docs/DIALOG.md](DIALOG.md) §2, §4), her loss, SaveAuto and her start again with the reset
      list ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §14), the fade of her loss (type 210, §14.1, and its particles,
      [docs/PARTICLE.md](PARTICLE.md) §14), the gas jets (type 280: their puffs and the hurt of their cone,
      [docs/GASJET.md](GASJET.md)), the bonus collectors and their lock's sequence (type 22,
      [docs/COLLECT.md](COLLECT.md) §6), MG_02's game (types 70 and 71 and the sprite module,
      [docs/TOWN.md](TOWN.md)), the clouds (types 230–232: their puffs and the no-collide list,
      [docs/CLOUD.md](CLOUD.md)), the blowers (type 170: the wind that pushes her and its leaves,
      [docs/WIND.md](WIND.md)), the pinwheels (type 240 and their glitter, [docs/PINWHEEL.md](PINWHEEL.md)), tool 4's
      butterflies (its controller `+0xc78` and their sparkles, [docs/TOOLS.md](TOOLS.md) §10.6), the
      lightning marks and bags of icons (types 360 and 130, [docs/TOWN.md](TOWN.md) §4.4), the butterfly areas
      (type 302, [docs/TOOLS.md](TOOLS.md) §10.7), the beehives (type 301 and their buzz, §10.8), the exploding
      boxes (type 11, §10.9), the sound emitters (type 370, [docs/SOUND.md](SOUND.md) §12), the instances' paths
      (messages 10–12 and 17, [docs/FORMAT_INS.md](FORMAT_INS.md) §4.1), the pickups' models left undrawn
      ([docs/COLLECT.md](COLLECT.md) §1), the swaying quads (type 220 away from the Garden,
      [docs/SWAY.md](SWAY.md)), her body drawn outside the list
      ([docs/FORMAT_INS.md](FORMAT_INS.md) §9), the objects the queries skip (message 115,
      [docs/FADE.md](FADE.md) §3), the fireflies (type 303, [docs/TOOLS.md](TOOLS.md) §10.10), a long fall's hurt
      ([docs/TOOLS.md](TOOLS.md) §6.2), the platforms' motion along their paths and the soft presses with a path
      ([docs/FORMAT_INS.md](FORMAT_INS.md) §4.1), messages 1510..1512's FX ([docs/PARTICLE.md](PARTICLE.md)
      §22..24), the gift boxes and their butterfly (types 27 and 111, [docs/COLLECT.md](COLLECT.md) §7), the power-ups (types
      24..26: the shoe's speed, the bounce, the shield; [docs/COLLECT.md](COLLECT.md) §8) and their FX
      ([docs/PARTICLE.md](PARTICLE.md) §26), the FX of the bonus collectors' locks (`0x494770`, §27), the StrawberryBox locks' glow (type 150's `+0x16c`, §5), the drops of tool 1 and the trail of tool 3 in her hand (her
      controllers' particles, §28; [docs/TOOLS.md](TOOLS.md) §2.1), tool 2's seeds between the box and her bag
      (kind 2's throw and its particles, §29; [docs/TOOLS.md](TOOLS.md) §2.2), tool 4's take-off's and landing's
      spirals and sparkles (`0x49ba20`, §30), the wade's splash and the screen's splashes (`0x490350`, `0x495cf0`, §31), her
      wade's steps (her animation event 6: its splash and ribbons, `0x48c180`, §32), what the NPCs carry and drop (type
      270, the list of 302 sub-id 50 and the path's kinds 7 and 8, with the NPCs' clocks only while listed;
      [docs/NPC.md](NPC.md) §5.4), the splat bird and its blots on the screen (type 321,
      [docs/SPLATBIRD.md](SPLATBIRD.md), [docs/PARTICLE.md](PARTICLE.md) §33), MG_04's dream tank (type 120,
      [docs/DREAMTANK.md](DREAMTANK.md), [docs/PARTICLE.md](PARTICLE.md) §34), the whirlwind (type 102, her
      hurt and loss of kind 4 and its spin; [docs/WHIRLWIND.md](WHIRLWIND.md), [docs/PARTICLE.md](PARTICLE.md)
      §35), the NPCs' butterfly mode (what the wand makes of an NPC, [docs/NPC.md](NPC.md) §5.5), the frame's two
      passes and where the objects go in them (before the world, after the shadows, after the second blended world,
      after the depth clear: [docs/RENDER_STATES.md](RENDER_STATES.md) §2.1), the lists before the camera's first
      motion (from (0, 0, 0), [docs/NPC.md](NPC.md) §5.2) are done; see
      workdone.md Phase 5 and steps 23–57, 60, 62–67, 70–95, 115, 116–159, 165, 167, 168, 170). Left:
      - the other objects the classes move themselves; Level_04's object 896, in the original's list at time 0 and
        not in the port's ([docs/NPC.md](NPC.md) §8)
      - the rand() draws that keep a stream off the original's: the census of step 129 (`tools/randcount.py`, 30 s
        of each level) has none left unported since step 158; the confirm page's panel sparkles (`0x44eba0`) draw a
        machine-timed number, so MG_04's dreams differ from a free run of the original (docs/DREAMTANK.md §8)
- [x] Any resolution/aspect, uncapped frame rate with fixed game logic. *Done 2026-12-21: any window size and shape since
      steps 192 and 194 ([docs/HUD.md](HUD.md) §11); since step 198 the game steps every 0.01 s the same way at any
      frame rate, and the draw goes between the last two steps ([docs/FRAME_RATE.md](FRAME_RATE.md)).*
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
      ([docs/RENDER_STATES.md](RENDER_STATES.md) §11): all of `rhi.h` on Direct3D 9Ex; the 15 levels and the menu equal
      D3D11's but for a few edge pixels. Left: a try on an old machine, a VM or a remote session*
- [x] Backend choice: automatic (D3D11 → Vulkan → D3D9), `--renderer d3d11|vulkan|d3d9` for a run, `Renderer=` in
      `graphics.ini` for good. *Done 2026-12-07 and, with D3D9, step 199. The backends are compared with the game
      (`tools/backendcmp.py`) and without its data (`tools/rhitest.c`, also in the CI: not run there yet)*
- [ ] With antialiasing, the 2D's first row and column are half covered: a slightly brighter line at the top and left of the
      menus, on every backend ([docs/RENDER_STATES.md](RENDER_STATES.md) §12)

### Phase 6: Audio and video

Moved here from the ROADMAP on 2026-12-21. The "sounds of the classes not ported yet" came with those classes: every caller of
the sound event queue `0x456200` has its counterpart in `src/`, the last one, her idle voice, since step 200.

- [x] WAV music/voices (mmio-style chunk reader), `.rck` sound effects, 3D/stereo parameters as in DSound. *Done
      2026-12-06 ([docs/SOUND.md](SOUND.md), `src/sound.c`): the manager's voices, the events, the play helpers,
      the scripts' 1120..1122 and 1701..1756, the music director, both streams with their ramps, the menus', the
      animation events', the pickups' and the voice lines' sounds, the pause, the NPCs' loop and chatter. Left: the
      sounds of the classes not ported yet (the player's moves, the tools), the DirectSound 3D pan
      (approximated)*
- [x] Cinepak + MS-ADPCM AVI player (`Videos\%d.avi`), skippable. Same sequence as the original (`0x401f20`, Phase 1
      item 4): logos 0–3 until one is missing, then the story videos 10 and 20 later on, with an option to skip the logos.
      *Done 2026-12-06 ([docs/VIDEO.md](VIDEO.md)): `src/avi.c` decodes all six files exactly as Windows' own
      codecs do (`tools/videocmp.py`: every pixel and sample), `src/video.c` is the player object, `--view` runs App's
      state 2 (the logos before the language page, the bonus area's trailer, a key to skip after 60 frames,
      `--skip-intro` / `--intro` and the shim's `SkipIntro`)*
- [x] Audio backend: WASAPI/XAudio2 (or SDL2 audio on other platforms). *Done 2026-12-06: `src/audio.c`, WASAPI shared
      mode (float stereo 48 kHz, event-driven, its own thread) and a 40-channel mixer; `--mute`, `--sound-wav`*

### Phase 7: Game logic (in progress: what is done so far)

The numbers below are the roadmap's five items as they were until step 200; the list there is now the way to a game
played and checked from start to end. None of the five is finished. Most of the game logic was ported early, step by step under Phase 5's
"the game drawn in `--view`", because the renderer cannot be checked against the original without the logic that
moves what it draws. `StrawberryRE.exe --view LvlMenu` therefore already plays the game from its logos to its end
with the keyboard ([USAGE.md](USAGE.md) §7). This section records, item by item, what of Phase 7 that work covers;
what is left is in the ROADMAP. Status at 2027-01-01 (step 206, after version 0.10.2); item 6 is the one of today's list.

- (partly done) **1. Boot flow.** *The logo videos, then the story videos 10 and 20, skippable (Phase 6,
  [docs/VIDEO.md](VIDEO.md)). The menus: the language page and the main menu (step 50), the front end (51), the pause
  in a game (52), the level requests and App::Frame's level change (53), the save pages and Continue (54), all 44
  pages and page 0's action (60), all through the original's action tables (64); [docs/MENU.md](MENU.md). Left: the
  game build itself (today it is `--view LvlMenu`), and the saves and difficulty checked as a whole game*
- (partly done) **2. `Garden` + player controller, follow camera, collision.** *Her clips, walk, jump, fall, slide
  and bumpers (steps 33–36), the walls (38, in float since 114), the slide (39), her input (65), her state machine, the
  tools in use (70, 71, [docs/TOOLS.md](TOOLS.md)), her loss, SaveAuto and the reset list (120, 121), all in the
  original's x87 precision since steps 103–109 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md)). The game camera (62), its
  shake and the second stick (87), her camera vector (88), in float (107; [docs/CAMERA.md](CAMERA.md)). Collision on
  the press nodes only, as WoodyRE's notes say: the floor, wall and ray queries ([docs/RAY.md](RAY.md)), the soft
  presses ([docs/SOFT_PRESS.md](SOFT_PRESS.md)), the objects the queries skip (139). Left: the last frames that drift
  on fresh runs (ROADMAP §7.2 items 1–2). The friend she plays as (169)*
- (partly done) **3. `Level_01`…`Level_08`.** *The NPCs and their paths ([docs/NPC.md](NPC.md)), their hurt (76) and
  what they carry (156); the camera motions the scripts use (82); the dialogue cards and their camera (122,
  [docs/DIALOG.md](DIALOG.md)), the faces ([docs/FACE.md](FACE.md)), the voices and subtitles
  ([docs/VOICE.md](VOICE.md), [docs/TEXT.md](TEXT.md)); the collectibles, keys, gift boxes and power-ups
  ([docs/COLLECT.md](COLLECT.md); 124, 145, 146); the hurt and its kinds (72, 74); the level objects (gas
  jets, clouds, blowers, pinwheels, butterfly areas, beehives, exploding boxes, fireflies, swaying quads, the splat
  bird, the whirlwind: their docs are listed in Phase 5 above); the HUD ([docs/HUD.md](HUD.md)); the sounds
  ([docs/SOUND.md](SOUND.md)). The camera zones (202), the StrawberryBox on buttons and belts (205). The NPCs' butterfly
  mode (167), MG_02's
  "fog" (168); the objects made at run time and the unused camera motions turned out to need nothing (163, 166). Left: a
  checked play-through*
- (partly done) **4. Mini-games `MG_01`…`MG_06`.** *The ride, its forks and HUD (81, 82), the seeds dropped in a
  crash (83), the wake (84), the samples and engine sound (85, 86), the rides' first frames (91), MG_05's obstacles
  and start (92, 96), in float (106) ([docs/MINIGAME.md](MINIGAME.md)); MG_02's town game (125,
  [docs/TOWN.md](TOWN.md)); MG_04's dream tank (158, [docs/DREAMTANK.md](DREAMTANK.md)). Left: whether the game
  build runs the machine's real frames, on which MG_05's stop depends (ROADMAP §7.2 item 5)*
- (partly done) **5. Results, save, progression; options; rebinding.** *The end of a level, App::NextLevel and its
  pages (55), the end of the game (56), the bonus area and the level select (57), SaveAuto (120). general.cfg's two
  key tables are read as Settings::Load reads them (64). The options page writes `general.cfg`, with our graphics and controls
  pages beside it (191, 192, 194). Left: a whole game's saves and progression checked*
- (partly done) **6. As a program.** *Since step 206: Esc pauses in play and goes on again, goes back in the menus and asks on
  the main menu whether to quit; without the focus the game, its sound and its videos stand still (not in the runs the tools
  drive); G and C move the camera only with `--cam`, `--debug` or `--dev-keys`; a lost graphics device ends the game with a
  message, on Direct3D 11 and Vulkan; the original's `game.sav` is offered for a copy into `saves\` when there is none there
  ([USAGE.md](USAGE.md) §7, [MENU.md](MENU.md), [INPUT.md](INPUT.md)). Left: a failed start's message, the window's title,
  going on with a new device*

### Phase 8: Platform, quality of life, releases (in progress: what is done so far)

Moved here from the ROADMAP on 2026-12-21; its open items are still there.

- [x] XInput game controllers. *Done 2026-12-21, step 190 (`src/pad.c`, [docs/INPUT.md](INPUT.md) §9): the
      original's own pad code, equal bit for bit (`tools/padref.c`), fed from XInput. Left: a try with a real
      controller, DirectInput-only ones, SDL with the Linux build*
- [x] Keyboard and controller rebinding. *Done 2026-12-21, step 191 (`src/controls.c`, [docs/INPUT.md](INPUT.md)
      §10): `--controls`, "Keys..." in the install window, `--config --key / --button`, on `general.cfg`'s own tables.
      From inside the game: step 192*
- [x] Settings in the game's own menus. *Done 2026-12-21, step 192 ([docs/MENU.md](MENU.md) §11): Options leads to
      Graphics (resolution, full screen, vsync, antialiasing) and Controls (keys and buttons), in the four languages.
      The game's hint texts name the player's keys, or the controller's buttons: step 193
      ([docs/TEXT.md](TEXT.md) §4.1)*
- [ ] Per-user saves (`%LOCALAPPDATA%`): put off for now (decided 2026-12-21)
- [x] Widescreen/HUD scaling options. *Done 2026-12-21, step 194 ([docs/HUD.md](HUD.md) §11): the HUD and the menus
      keep their shape on any screen; the HUD's layout (wide, 4:3, stretched) and size (75 to 150 %) in the game's Graphics
      page*
- [x] Texture-pack mods. *Done 2026-12-21, step 195 (`src/texpack.c`, [docs/TEXTURES.md](TEXTURES.md)): PNGs of any
      size in `mods\textures`, `--dump-textures` to start from, `--no-mods`*
- [x] CI (GitHub Actions: Windows + Linux builds, no data), tagged releases. *Done 2026-12-21, step 197
      (`.github/workflows/build.yml`, [docs/BUILDING.md](BUILDING.md) §1.1): the exe on Windows, the portable parts on
      Linux, `tools/disctest.py` on both. Started by hand only. Left: the first release made from a tag*
- [ ] Linux/Steam Deck build (`build.sh`, SDL2 window/input + the Vulkan backend), with the disc reader working on image
      files. *The disc reader builds for Linux since step 196 (`build.sh`, `src/disc/osfile.c`). Left: the installer around
      it, the window, the input and the sound; put off while there is only a Windows machine to try them on*
- [ ] Later / optional: other targets (the issue #6 reporter is working on a Vita port; coordinate rather than duplicate)

---

## 6. Answered and decided questions

- **Q1. Answered (2026-12-02): in the game itself.** Not through the installer, the cfg or the registry: the four
  `Detect_<LANG>.exe` have identical code, and nothing reads cfg `+0x14c`, a leftover *The Gift* registry value. The game
  object starts with language 1 = ENG and always loads `StrawData\common.eng` first (`0x40344d`, `0x403c38`, `0x403da0`).
  A language screen at every start (`0x408e5c`) then switches the bank extension and the voice table to FRA/DAN/NOR. It is not stored
  anywhere we have found yet (`game.sav` still to check). Details: [docs/SETUP.md](SETUP.md) §3. This affects Q4, see Q7.
- **Q2. Decided (2026-12-02):** the original keeps the name `Strawberry.exe` and the recomp is `StrawberryRE.exe`, if
  Phase 1 confirms that works. A rename is the fallback only. *Confirmed live (2026-12-02): it runs under that name
  with `StrawberryRE.exe` in the same folder.*
- **Q3.** Does the original find its data through the HKLM key it reads (`0x409744`), or relative to its folder/CWD?
  **Answered (2026-12-02): neither matters for the data.** The value read at `0x409744` (`ProgramDir`) is only the
  **window class name** (`0x40974d`; without the key it is `"Strawberry"`). The game runs from a local folder with no
  registry entries at all (step-4 test). It does find its files relative to the **working directory**, not the exe's
  folder: started with another CWD it exits at once (live, 2026-12-02).
- **Q4. Decided (2026-12-02):** install only the chosen language. *Replaced by Q7 (b).*
- **Q6. Decided (2026-12-02):** renderer: D3D11 first, Vulkan as a goal, D3D9 only as a fallback (Goal 4, Phase 5).
- **Q7. Decided (2026-12-02): (b).** The original always boots with `common.eng` and shows a language screen at every
  start, so a one-language install other than English could not start. Every install now gets all four `common.*`
  (~62 MB) and all four `Music\Title*.wav` (~21 MB, the first entry of each language's voice table), plus the voices
  of `--lang` only (`--all-voices`: all). A missing voice WAV is silent: `CStream::Play` (`0x431010`) fails cleanly
  (static), and a Danish new game on a `--lang fra` install played its first cutscene without voices or errors (live).
  The other options were (a) only add `common.eng` and leave the other menu choices broken, and (c) install
  everything (~+290 MB, as the original setup does). Details: [docs/SETUP.md](SETUP.md) §3

---

## 7. Step log (the roadmap's "First concrete steps")

1. ~~Phase 0 bootstrap (repo, licence, build script, WoodyRE reference clone).~~ Done 2026-12-02.
2. ~~`tools/discscan.py`: MDS/MDF + ISO9660 + CAB + NSIS listing with SHA-1s.~~ Done 2026-12-02, plus `--extract`
   and `--json`.
3. ~~NSIS script decode → write `docs/INSTALL.md`.~~ Done 2026-12-02 (`discscan.py --script`).
4. Manual Phase 1 test: copy the extracted files + app-local `d3dx9_29.dll` + a `general.cfg` from `Detect.exe` into a
   folder and start `Strawberry.exe` on Win11. Record what breaks. *Result (2026-12-02): `Detect.exe` starts when
   `general.cfg` is missing and writes it (340 bytes); the game then plays the videos with sound and stays black in full
   screen after the logo → windowed shim (Phase 1 item 4). Prepared: `tools/devinstall.py --lang eng` builds
   `game/` (316 files, 741 MB, nothing outside the folder). Still to do: run `Strawberry.exe` there, which starts
   `Detect.exe` first because there is no `general.cfg` yet, and write down what happens.*
5. ~~Start the C extractor (`src/disc/`).~~ Done 2026-12-02: `StrawberryRE.exe --install` reproduces `devinstall.py`
   byte for byte from `Shortcake.mds`.
6. ~~The `general.cfg` writer.~~ Done 2026-12-02 (`src/gencfg.c`, docs/SETUP.md). It also answered Q1 and reopened the
   one-language install (Q7).
7. ~~Settle Q7 and live-test `Strawberry.exe` with the generated cfg.~~ Done 2026-12-02: Q7 = (b), and a
   `StrawberryRE.exe --install --lang fra` folder + the windowed shim plays without `Detect.exe` (docs/SETUP.md §3).
8. ~~Embed the shim in `StrawberryRE.exe`.~~ Done 2026-12-02: installed by default, `--fullscreen` to leave it out.
9. ~~A way to start the original with the right working directory.~~ Done 2026-12-02: `StrawberryRE.exe --play`
   (also the no-argument start when an install is found), plus `SkipIntro` to skip the logo videos.
10. ~~The first-start window (progress UI, language and window options).~~ Done 2026-12-02 (`src/setupui.c`,
    `--setup`).
11. ~~Phase 2 (static analysis baseline).~~ Done 2026-12-03: the analysis tools and `docs/ANALYSE.md`.
12. ~~Phase 3 (script VM and message catalogue).~~ Done 2026-12-03: `docs/VM.md`, `ekodisasm.py`, `vmtrace.py`,
    `tracecmp.py`, `typemap.py`, `src/ekovm.c`; the C VM matches the original's message stream on all 15 playable levels (`--level` warp, 2026-12-03).
13. ~~Phase 4 starts with `.ins`.~~ Done 2026-12-03: `docs/FORMAT_INS.md`, `tools/insparse.py` (16/16 byte-exact,
    object counts match the code headers).
14. ~~`.gel` (`0x413d50`).~~ Done 2026-12-03: `docs/FORMAT_GEL.md`, `tools/gelparse.py` (16/16 byte-exact).
15. ~~`.hsm` (`0x41eae0`/`0x41eea0`).~~ Done 2026-12-03: `docs/FORMAT_HSM.md`, `tools/hsmparse.py` (16/16 byte-exact,
    packs match the `.ins` UV groups).
16. ~~`.mat` (`0x431e00`, the material table at `0x50c584`).~~ Done 2026-12-03: `docs/FORMAT_MAT.md`,
    `tools/matparse.py` (16/16 byte-exact; it also answered the `.hsm` doubled groups and SKIP models).
17. ~~`.col` (`0x41c560`), `.vis` (`0x414420`), `.lit` (`0x41f880`).~~ Done 2026-12-03: `docs/FORMAT_COL_VIS_LIT.md`,
    `tools/colvislit.py` (16/16 byte-exact).
18. ~~`.sts`/`.std` (`0x4200c0`) and `.mb2` (`0x41e594`).~~ Done 2026-12-03: `docs/FORMAT_STS.md`,
    `docs/FORMAT_MB2.md`, `tools/stsparse.py`, `tools/mb2parse.py` (all byte-exact).
19. ~~`tools/export_gltf.py` + headless Blender check.~~ Done 2026-12-03: `tools/export_gltf.py`,
    `tools/blender_check.py`; all 16 levels import and render.
20. ~~`Mocap*.ani` (through the `0x43f800` name binding), with skeletons and clips in the glTF export.~~ Done
    2026-12-03: `docs/FORMAT_ANI.md`, `tools/aniparse.py` (11/11 byte-exact), `export_gltf.py --anim`,
    `blender_check.py --clips`.
21. ~~`.rck`/`common.<lang>` (`0x427e50`).~~ Done 2026-12-03: `docs/FORMAT_RCK.md`, `tools/rckparse.py` (20/20
    byte-exact, all strings of the four languages decoded).
22. ~~The 9 PC `.vsh` shaders and their constant registers, the last Phase 4 item.~~ Done 2026-12-03:
    `docs/FORMAT_VSH.md`, `tools/vsconst.py`. Phase 4 is complete.
23. ~~Phase 5 starts with the render interface (`src/render/rhi.h`) and the shader toolchain in `build.bat`, with
    the two skinned programs of FORMAT_VSH.md §4 as the first HLSL.~~ Done 2026-12-03: the shim's render-state logger
    (`src/shim/renderlog.c`, `tools/rstates.py`, docs/RENDER_STATES.md) gave the closed list of 32 pipelines;
    `rhi.h`/`rhi_pipelines.h`; `tools/hlslc.c` + `src/shaders/game.hlsl` (SM 4.0 + 2.0) in `build.bat`.
24. ~~`render_d3d11.c` behind `rhi.h`, and a first viewer mode of `StrawberryRE.exe` (`--view LEVEL`).~~ Done
    2026-12-03 for the static world: `src/render/render_d3d11.c`, `src/level/sts.c` + `mat.c`, `src/view.c`. The
    camera and projection come from the live `c0..c3` (mirrored, 70° across at 4:3, near plane about 6 cm;
    RENDER_STATES.md §7).
25. ~~A screenshot hook in the d3d9 shim, so the original and `--view --shot` can be compared at the same camera.~~
    Done 2026-12-03: `src/shim/shot.c` (F12 / `Shot=1` / `STRAWBERRYRE_SHOT`) writes the picture and its camera;
    `tools/shotcmp.py --level L` takes both pictures side by side. On Garden the static world lines up. The data is
    right-handed, so `export_gltf.py` no longer mirrors z (RENDER_STATES.md §7).
26. Started 2026-12-03: the sky box `0x40a5c0` (`src/view.c`, `--only sky|world`), checked against the original's sky
    pass with new shim captures (sky draws + `.aftersky.png`, the `STRAWBERRYRE_PROBE` pixel probe) and
    `tools/skyprobe.py`. These showed that on the 10 tag-0x400 levels the visible sky is a parallax layer built on the
    CPU (`0x433390` → `0x433cb0`) and drawn in the instance pass (RENDER_STATES.md §9). Next: port that layer, then the
    `.hsm` instances in bind pose (`.ins` +
    `.hsm` loaders in C), and `.vis` culling, each checked with `shotcmp.py`. The shadow pass and the unbound textures
    (RENDER_STATES.md §4.1/4.2) come after that.
27. ~~The parallax layer (`0x4334f0`/`0x433cb0`).~~ Done 2026-12-04: `src/parallax.c`; the shim records the
    original's packets and `shotcmp.py` compares them with `--view --px-dump` (same packets, textures and UVs on 4
    levels; RENDER_STATES.md §9). Next: `.vis` culling, then the instances' poses and animation (`.ins` tracks, `.ani`)
    and which instances draw with `SkinnedCartoon`.
28. ~~`.vis` culling.~~ Done 2026-12-04: `src/level/gel.c`; same batch lists as the original on all 15 playable
    levels (FORMAT_COL_VIS_LIT.md §2.1).
29. ~~The instances' `.ins` node animation.~~ Done 2026-12-04: `src/level/anim.c` (pose walk `0x43e1c0`, samplers,
    PlayAnim messages 1–5/7/8 and the clock). The viewer keeps the level's code running (`--time S`). The shim lists
    the skinned draws of a shot with their constants, and `tools/skincmp.py` matches them: the palette is
    `pose · translate(−tail)` (FORMAT_INS.md §8). Next: the mocap clips of the class-driven instances (which clip each
    class plays), instance hide/show, then `SkinnedCartoon` and the lights.
30. ~~Instance hide/show and the object cull.~~ Done 2026-12-04: `src/view.c` keeps the original's per-sector object
    lists (attach `0x413a50`, detach `0x413b10`), applies the messages that move objects in and out of them (30, 1180
    with `--difficulty`, 1111, 1200, the player's 332–334/495, and 302/372/426/473 of their owner classes), builds the
    frame's list as `0x4147b0` does and culls it with the base sphere (`0x435590`, the `.ins` bbox node) or the class
    sphere (`0x466430`). `tools/shotcmp.py` reads the original's object table and list (`.insts`) and compares them with
    `--view --obj-dump`. On 10 levels the base cull agrees on 1,063 of 1,067 listed objects (the other 4 are on two
    mini-games whose camera moves between the shot and the read). MG_03 attaches the same objects as the original, the
    others differ by 1 to 13 (FORMAT_INS.md §9). Still different: objects the classes move (the player, her tools, types
    100, 110 and 200), the player's pickups, objects posed through `0x43fe40` (drawn without the cull test), and one VM
    divergence on Level_02. Next: the mocap clips of the class-driven instances, then `SkinnedCartoon` and the lights.
31. ~~The mocap clips of the class-driven instances.~~ Done 2026-12-04:
    - The `.ani` file, its binding (`0x43f800`) and the pose walk (`0x43e730`, model space with the world matrix on
      top) in `src/level/ani.c`. Mocap ids in the clock and PlayAnim. The request controller (`0x435980`, priorities
      over a descriptor table; the player's at `0x4d1358`, the flyers' at `0x4d1c60`) in `src/level/anim.c`.
    - The classes in `src/view.c`. Types 100/101 and the player post request 0. Type 190's 445/446/447 load and play
      the scripts' clips: this is how `Mocapint`/`Mocapfin` are used, the Level_01 and Level_08 cutscenes. SENDNOW 9
      answers an animation's length.
    - `tools/skincmp.py --mocap` fits the original's draws. Six instances on five levels match to 0.0001–0.036, among
      them the player (Level_07, MG_03, MG_05), the Level_01 cutscene and Lemon (FORMAT_ANI.md §8). `--view` checks the
      port: the mocap palettes within 0.0071 on all 15 levels.
    - A fix: the code files' strings are word-padded, and `ekodisasm.py` and `src/ekovm.c` mis-numbered them after the
      first padded one (VM.md §1).
    - Still different: the player's fidgets and movement, the friends (types 110, 200), and the Level_01 cutscene's
      start (an engine event; 0.126 s). Next: `SkinnedCartoon` and the lights, then the player class.
32. ~~`SkinnedCartoon` and the lights.~~ Done 2026-12-04:
    - Mode 5 is bit `0x20` of the instance's `+0x128`. Messages 1191/1192 (the cutscene characters), the player class,
      type 110's cards and the classes that carry objects set it (FORMAT_VSH.md §4.4). A live break on every writer
      found the friends' bit. `c5` is the instance colour `+0x134` (message 65); `c6` is 0.5 for mode 5.
    - The key light (light 0, FORMAT_COL_VIS_LIT.md §3.2) sits at eye + 1500 right + 1250 up + 2000 forward, with a
      range of the distance to the player + 800. MG_02 (level index 3) leaves it fixed. Objects with `0x41` query it
      in their tick (`0x434950` → `0x41fc20`).
    - `--view` draws mode 5 through `SkinnedCartoon` with the ramp (`0x432ce0`) and places the light each frame.
      `tools/shotcmp.py` records each object's `+0x128`, `+0x134` and light record; `tools/skincmp.py --view` checks
      `c5`, `c6`, `c8`, `c12` and `c13`. All 42 objects that both draw at the same place agree, on all 15 levels.
    - Fixed: `world_free` used the object table after freeing it (step 31), so `--view` crashed on exit.
    - Still open: the fade alpha (`c6.w`), the shader-less paths of the non-skinned meshes (`0x444870`, `0x445a40`),
      the shadow volumes. Next: the player class (her movement, her choice of clip), then the friends.
33. ~~The player's choice of clip.~~ Done 2026-12-04:
    - `src/player.c` ports her frame's choice (`0x47c6c0` → `0x47c710` / `0x47d080`). Message 331 walks or runs her
      for one frame (4 under 0.4 of `+0x198` = 400, 10 above), 330/325/339 set her speed and flags, and 368 her tool.
      Standing 3 s gives a fidget picked by her tool from `rand()`, played until 3 s + twice its length.
    - What holds her: the hold `+0x278`, 0.5 s at her start and n / 100 s by message 310, which the scripts send
      while they steer her (FORMAT_ANI.md §9). Message 311 teleports her and makes her leave every volume.
    - `--view` runs it with the level's code. SENDNOW 482 (the collector bonus) and 1175 (a key) are answered, and the
      player's volume test (base slot 20, `0x437fd0`, the `.ins` volume nodes' face planes) sends the scripts their
      enter and leave events (FORMAT_INS.md §10). `--anim-log FILE` logs her requests and picks.
    - `tools/animcmp.py LEVEL` breaks on the original's choice and pick and compares the two timelines, aligned.
      Level_07: 15 of 15, Garden 12 of 15, Level_06 11 of 14, in order and within 0.36 s until the `rand()` streams
      give other picks. Each side's picks follow the formula from its own seed.
    - Still different: her movement and what depends on it (Level_02's "Way" start, the volumes that end MG_02's
      runs, Level_03's fall and release), her landing at the start, the first frame's request 1. Next: her movement
      (the Way paths `0x451690`/`0x46ec10`, the steering, the jump and fall states `+0x5f8`), then the friends.
34. ~~Her movement along the Ways.~~ Done 2026-12-04 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md)):
    - `src/way.c`: the `WAY_2D` table (type 5, 32 entries, message 1200 adds, 315 sets the priority) and the query
      `0x46ec10`. It picks a Way by distance and priority (300 units), samples 46 Catmull-Rom points around the
      nearest segment, and gives the point, the Way's height and the flat tangent. The polyline searches
      `0x4402d0`/`0x440550` are ported.
    - `src/player.c`: the steering `0x47a260` (S`+0x28` = the tangent, negated when `+0x29f`; a walk turns her
      facing along it), state 0's step `+0x250` = dt · speed · S`+0x28`, her facing `0x479b70`, message 316.
    - `src/view.c`:
      - Her start and the level's reset (`0x4513c0`, `0x450c40`): the Way snap `0x451690`, then the drop
        `0x479910` (85 up, then down by the floor query). It runs after the init script, before the first tick.
      - The teleport 311 `0x450b40`, which faces her by the target's first marker node (`0x4372c0`) and reverses
        her on a Way that runs against her.
      - The floor query `0x4169e0`: the `.gel` walk `0x416ad0`, then each walked cell's `.col` objects through
        `0x438bd0` (the press nodes' polygons, kept by `src/level/ins.c`; `col_load` in `gel.c`). The step is
        projected on the floor and her feet are put on it.
    - `tools/movecmp.py LEVEL` logs her feet in the original (breakpoint `0x451e10`) and in `--view` and measures one
      against the other's path (off the path, height there, lag):
      - Level_02: 127 of 127 ticks within 0.37 until a bumper flies her.
      - MG_02: 1,505 of 1,984 ticks within 1 unit, with the teleport's reverse walk at speed −400.
      - Level_03: the same until message 338 makes her jump.
    - animcmp: Level_02 10 of 15 (9 before), MG_02 11 of 17 (10), Level_03 13 of 30 (1). The other levels are
      unchanged.
    - Still different:
      - MG_02's steep slope, where the original gains speed (gravity);
      - an object only the original moves (MG_02 at 13 s);
      - the dynamic floor list.

      Next: the bumper (410 → `0x47d8e0`, state 3 `0x47d500`), the jump and fall states (`+0x5f8`, message 338),
      the sweep `0x4b7490` with its walls; then the friends.
35. ~~The bumper.~~ Done 2026-12-04 (PLAYER_MOVE.md §7):
    - Message 410 [player, target, middle, cs] (`0x45481b` → `0x47d8e0`) takes the target's marker direction
      (`0x4372c0`), puts the target on the floor under it (`0x4169e0`) and starts state 3. She stops following the
      Ways and turns to the target in 0.2 s.
    - `src/player.c` flies state 3 (`0x47d500`): two Catmull-Rom legs (`0x4aa2a0`, `way_curve_point` in
      `src/way.c`), start → middle → target, each half the time. 0.15 s before the landing she turns onto the Way
      there, and `+0x29f` follows the Way's tangent against the marker's direction. The landing resets her
      controller and posts request 27; request 47 plays while she flies.
    - The facing turn `0x47ba50` / `0x47acf0` (a slerp between two yaws) is ported as the angle turned evenly.
    - `tools/movecmp.py`, with the original logged again:
      - Level_02: 417 of 418 ticks of 4.5 s on the path. The flight is within 0.3 of the original's curve and lands
        on its point; her facing agrees within 0.3°.
      - Level_04: 547 of 549 ticks of 6 s, the flight 0.00 off the path.
    - animcmp: Level_02 13 of 15 (10 before), Level_04 7 of 7. The other levels are unchanged, and all 15 run 60 s
      in `--view`.
    - Still different: after a landing the original's first fidget comes later (2.75 s on Level_02, 6.2 s on
      Level_04); the bumper's camera and sounds.

      Next: the jump and fall states (`+0x5f8`, message 338, Level_03), the sweep `0x4b7490` with its walls; then the
      friends.
36. ~~The jump and the fall.~~ Done 2026-12-04 (PLAYER_MOVE.md §8):
    - The jumper `+0x5f8` in `src/player.c` (`0x44cb40` … `0x44d170`): a parabola in time from the physics table
      `+0x184` (column 0 of `0x4d11d4`; set 0 rises 260 in 0.31 s, set 1 900), whose step gives each frame's rise,
      the turn to falling at the top, the blended speed below the start, the landing and the states 0–5. Walking off
      a ledge starts a fall. Message 338 [player, kind] (`0x4542c0`) starts a scripted jump at once.
    - Her choice in the air (`0x47cf10`): 20 rising, 21/22 falling, 23 at the landing, 25 after a long fall.
    - `src/view.c`: the sweep `0x4b7490` without its walls (modes rising, falling, level; substeps of 20; the floor
      clamp and the 32-unit follow) and the ground test `0x4b7210` (a ray along the contact's normal from 43 above
      her feet to 2.2 below, approximated by the floor query until the polygon stays the same). The drop probes from
      `+0x184` = 43, not 85.
    - `tools/movecmp.py` logs the jumper, the contact object and the physics table. Level_03: the path within 0.79
      for 4 s through three jumps and a bumper; the first jump within 2.4 in y until the landing. Level_02 and
      Level_04 unchanged, MG_02 1,564 of 1,984 (1,505). animcmp: Level_03 22 of 35 (13 of 30), MG_02 12 of 18.
    - Still different: the mushrooms of Level_03 are soft presses (message 122 [inst, 3], a behaviour at `+0x98`
      whose points give under her), so she lands 8–11 lower; MG_02's slide; her input (the button, the cut and
      coyote jumps are ported but never pressed).

      Next: the soft presses (`0x4b2160`, `0x4b5600`), the sweep's walls (`0x414e10`) and the slide; then the
      friends.
37. ~~The soft presses.~~ Done 2026-12-04 ([docs/SOFT_PRESS.md](SOFT_PRESS.md)):
    - Message 122 [inst, 3] gives an object the behaviour of vtable `0x4bc354` (`src/soft.c`): its press nodes' points
      in world space with springs along the polygons' edges and diagonals (init `0x4b2160`, reset `0x4b25b0`). A
      0.02 s step (`0x4b3570`) applies gravity 1.32, her weight, a spring at the object's base, a push back home and
      8 passes over the springs each way. The tick (`0x4b3210`) then rebuilds the instance's matrix from node 0's
      first three points, so the model, its floor and its volumes sink and tilt under her. It runs only within 800
      of the player (slot 9 `0x44f750`, `0x402990`). Message 123's parameter sets and fields are ported too, though
      no script sends it. 122 [inst, 3] goes to 642 objects on the 8 story levels.
    - Her physics (`0x4795b9`) lifts the weight off the last object she pressed and presses the one she stands on
      (`0x4b5600`: up to 3 a substep under her feet, nothing 300 away). The ground test makes an instance's floor her
      contact (`0x4b731e`).
    - `tools/movecmp.py` logs the objects she stands on (SOFT: position, matrix, the body's first point) and
      compares them at the lag that best fits. Level_03: mushroom 1162 within 0.03 for its first second, the three
      she jumps to within 3–6. Her jumps start and land where the original's do: she lands on 1163 at −116.70 (the
      original −115.53, 8–11 lower before), and the third jump lands on 185.27 on both sides. The path stays within
      0.73. Level_02 418 of 419, Level_04 548 of 550, MG_02 1,564 of 1,984: unchanged. animcmp Level_03: the first
      three jumps within 0.1 s, 19 of 32 against a new run of the original, which jumps a fourth time (its scripts
      send 338 four times in that run, three in movecmp's).
    - Still different: the soft press's world collision (message 123 [inst, 4, 7, n], never sent) and sounds; the
      viewer ticks every soft press in range, seen or not (no game camera); behaviour kind 1 (`0x4bc324`: Garden,
      Level_04, Level_06).

      Next: the sweep's walls (`0x414e10`) and the slide; then the friends.
38. ~~The sweep's walls.~~ Done 2026-12-04 (PLAYER_MOVE.md §9):
    - `src/level/gel.c`: the flood over the cells the body's band touches (`0x417700`, `0x417600`, the bbox test
      `0x417470`: Woody's) and the body against one polygon (`0x4179c0`, and `0x43d010` for an object's). It differs
      from Woody's in three ways. The polygon is clipped into the part above the centre and the part below. The body
      below the centre is a frustum down to a radius of 13.75, not a cone. The push points away from the contact,
      not along the polygon's normal.
    - `src/view.c`: an object's share (slot `0x30` = `0x439950`: the radius cull, the press polygons in world space,
      a node with S inside it touches without pushing, head bit 8 never pushes) and the query (`wall_test`: the
      largest push each way per axis). The sweep pushes S by 0.9 of it, again while it is longer than 5, at most 5
      times a substep; the band starts at her feet + 34 when she started on the ground, + 2 in the air. Her frame
      `+0x2a8` (a turn about her vertical) is left out, as it changes only the rounding.
    - `tools/movecmp.py` logs the original's wall contacts (WALL: the query and its push in world space) and the
      matrix of the object she pushes against. `--view --wall-replay ORIGLOG` asks the port the same questions, with
      the original's soft-press matrices. Level_03, in the runs where a long frame makes the first jump low and she
      flies into mushroom 1163: 46 of the 47 contacts agree within 0.0015. On Garden, Level_01/02/04–08, MG_02,
      MG_03 and MG_05 no wall touches her in 10–15 s, and the paths are unchanged. So no live contact with a `.gel`
      polygon yet: that half waits for her input.
    - Still different: the slide on MG_02's 45° slope (`+0x28c` only picks her clip in the air, and the walls do not
      push her there, so its speed comes from elsewhere); the head check (the ray `0x416410`); the walls' dynamic
      list.

      Next: the slide (where MG_02's speed comes from), then the friends.
39. ~~The slide.~~ Done 2026-12-04 (PLAYER_MOVE.md §10):
    - MG_02's speed on its 45° slope comes from the steering's velocity (`0x454f00`), which state 0 adds to her step.
      It sums three speed ramps (`0x482fa0` … `0x483060`: a speed that eases to a target as (t / T)²). With no input
      only the slide's (S`+0x8c`) moves.
    - After the ground test, `0x4798a0` keeps the floor's normal (S`+0xf4`, with the last frame's ground flag) and sets
      `+0x28c` below n.y 0.71. The steering (`0x47b140`) then starts the slide on the ground. Its ramp rises to 800 in
      0.25 s along n × (n × up) flattened, a direction kept for the whole slide. A gentler floor ends it: on the ground
      the ramp falls back in 0.25 s; in the air the velocity is held at 0 for 10 frames (S`+0x124`), then the ramp is
      reset. `0x479b70` resets it all.
    - Her clip: a sliding speed sends the choice to the air's (`0x47d320`), which counts it as falling (21/22) and
      holds back the landing's 23 while `+0x28c` is set.
    - The port's ray had to change too. Her 45° contact normal starts it 30 units down the slope, past its foot, so the
      floor under that point missed and she was in the air for 4 frames. Now the polygon under her feet is tried when
      the first answer lies past the ray's end.
    - `tools/movecmp.py` logs the slide (SLIDE) on both sides:
      - MG_02: the same start, direction and curve (251.26 at the slope's foot in the original, 250.88 in the viewer).
      - MG_02's path: 1,946 of 1,949 ticks within 1 unit (1,534 against the same run before; the 3 are the teleport's
        first frames).
      - animcmp MG_02: 13 of 17 (12 of 18).
      - Garden, Level_01–08, MG_03 and MG_05 are unchanged, paths and clips.

      Next: the friends (types 110 and 200: their clips and the scripts' moves).
40. ~~The faces.~~ Done 2026-12-04 ([docs/FACE.md](FACE.md)):
    - Type 200's "behaviour object" (`+0x16c`, `0x47beb0`..`0x47c640`) is a face controller, which the player also has
      (`+0xc58`). It picks the frames of the eyes and the mouth (materials tagged 3001, 3002, 3000) through the
      instance's texture list (`inst+0x120/0x124`): blinks in runs of 1–3 from `rand()`, expressions (message 450),
      talking (452, a fixed mouth pattern every 0.1 s), resets (451).
    - The texture list: the `.ins` loader keeps each model's multi-frame UV-group materials (`src/level/ins.c`). The
      instance pass asks `0x4a9bc0` for their frame: 0, a clock mode, or a fixed one (mode 7). Messages 21/23/24/25
      play, loop, stop or fix them (`src/face.c`). So an instance shows frame 0 of a clock-animated material until
      a script starts it.
    - The `CSTM` events: the window `0x435200` (`src/level/anim.c`, with the controller's restart) and
      `0x4aa350` (`src/level/ani.c`). The listeners of the player, the characters and type 200 are in `src/view.c`:
      type 7 holds a face frame or talks, type 1 (a footstep) draws a `rand()`.
    - `tools/facecmp.py` breaks on the original's `0x47c090`, its blink `rand()`s and its events. Every viewer blink
      step follows the formula on 8 levels (13–27 steps each; the one miss is message 450 shutting her eyes). The CSTM
      events are the same in order on 7 levels, 28 of 29 on MG_02, mostly within 0.1 s. Shots show her eyes shut and
      open.
    - Every friend (type 200) is a type-110 dialogue card (message 372), so in the world nothing but the init touches
      their faces. In the original one friend per level talks during a dialogue: not ported.

      Next: the type-110 dialogue cards (373 shows a card in front of the camera, `0x45c920`; `0x45cdb0` makes the
      speaker talk), then the friends' clips.
41. ~~The dialogue cards.~~ Done 2026-12-04 ([docs/DIALOG.md](DIALOG.md)):
    - Type 110 (vtable `0x4bd5c4`) holds the friends' type-200 objects as cards (message 372: MocapCha, bit `0x20`, a
      pose blender, detached) and shows one in front of the camera (373): the intro clip 19, the face talks 0.25 s
      before its end, then clip 20 with the clips 375 queues (`0x45cb80`), held t × 0.01 − 1 s or until 376, the
      outro clip 23, then detached (`0x45c5c0`).
    - `0x45c920` places the card at eye + 100 s c0 − 190 s c1 + 540 c2, with axes (−c0, c2, c1) scaled (s, 1, s),
      s = tan(fov/2) / tan(17.5°), re-celled at the eye and posed.
    - The pose blender `inst+0x90` (`0x441dc0`..`0x442410`: two slot sets swapped at a start, a per-node slerp/lerp
      from the start pose over 0.3 s) runs in the mocap walk (`ani_pose_blend`); `anim_play` = `0x435d70`,
      `anim_pass_len` = `0x435e30`. The viewer's camera object is set before `--time` runs.
    - `tools/dialcmp.py`: Garden 6 of 6 and Level_06 8 of 8 events in order and spacing (0.2 s early: the original's
      two long first frames); the card matrix on the formula within 0.04 (original) and 0.0001 (port). shotcmp Garden:
      the card lies over the original's.
    - Not ported: the voice/subtitle controller `0x4718b0` (with the audio, Phase 6), the player's blends.

      Next: the player's blends (`0x451e10`, `0x454fb0`, `0x47d500`, `0x47d8e0`, `0x47f750`, `0x480020`).
42. ~~The player's blends.~~ Done 2026-12-05 (DIALOG.md §3.1):
    - The count `0x441e90` starts a blend of its own when the animation changed since the last frame: the first entry
      of the blender's table (`+0x24`, `+0x28`; {from, to, t, keep}, −1 = any) that matches. With keep = 0,
      `0x435ce0` starts the new clip at the old one's phase. The player's ctor `0x4506d0` picks one of four tables
      by the level index: MG_03, MG_01/MG_06, MG_05, and the 106 entries of the rest.
    - Her own calls: the bumper's 0.3 s at the flight (`0x47d8e0`) and the landing (`0x47d500`) are ported; the end of
      state 1, the dream's start and two others are documented, not ported (states the port does not have).
    - The port (`blend_count` in `anim_clock`) keeps `0x435ce0`'s new start for the next frame's first clock, as the
      original's clock has already used the phase.
    - `tools/blendcmp.py`: on Garden, Level_02–04, Level_07 and MG_02 every blend both sides share comes in the same
      order, 0.07–0.11 s early (the original's long first frames). This covers walk/stand, jump/fall/landing, fidgets
      and the bumper. The rest are request differences that were there before (animcmp unchanged).

      Next: the other objects the classes move themselves, or the fade alpha.
43. ~~The fade alpha.~~ Done 2026-12-05 ([docs/FADE.md](FADE.md)):
    - `+0x78` is how far an object is faded out. The base handler `0x456a40` takes message 320 [obj, n] (target
      `+0x158` = n / 100, slot 29 `0x4568c0`) and 321 [obj, n] (rate `+0x15c` = n / 100 per second, slot 28). The base
      tick `0x456920` moves `+0x78` toward the target. Crossing 0.9 sets or clears `+8` bit `0x40`, which the six
      queries of the base class (the floor `0x438bd0`, the walls `0x439950` and four more) skip. Level_02, Level_03,
      Level_07 and MG_02 fade dozens of objects in and out this way.
    - The draw (`0x443320`, `0x442790`): alpha a = (1 − `+0x78`)(1 − `+0x7c`). Below 253/255 the opaque packs get render
      mode 1 (distance cut) or 3. `c6.w` = a for every pack, and additive packs also get `c6.rgb` × a (FORMAT_VSH.md §4.4
      corrected: that is the pack's render mode 5, not SkinnedCartoon).
    - Mode 3 is drawn twice, far to near: depth and alpha only (`SKIN_BLEND_ALPHAONLY`), then the colour blended
      (`SKIN_BLEND_ZWRITE_A`). This answers part of RENDER_STATES.md §8 item 4. Mode 1 is drawn once with
      `SKIN_BLEND_ZWRITE` (MG_05/MG_06 only, not compared draw by draw). Cartoon objects keep the blend off.
    - Checked: of the 15 levels' shots only Level_03 has faded draws, six of the Star at `c6` = (1, 1, 1, 0.5): three
      stars, two draws each. `tools/skincmp.py --view` gives the three the same alpha (difference 0.00), and they are
      now see-through in the picture. No other level's viewer has a faded object at its shot, apart from Level_05's
      object 667 (faded out, `+8` = `0xc1` in the original, which has no skinned draws in that shot). `tools/movecmp.py`
      paths on Garden, Level_01–08, MG_02, MG_03 and MG_05 are the same as before.
    - Not ported: the hold `0x4568f0` (the camera fading the object in front of it), the classes that set `+0x78`
      themselves (types 60, 110, 310, 24–26, the player's `+0xc10`).

      Next: the other objects the classes move themselves (types 100/101 flying, type 320's list, the tools she holds).
44. ~~The NPCs along their paths.~~ Done 2026-12-05 ([docs/NPC.md](NPC.md)):
    - Types 100 and 101 (the birds and bats, vtable `0x4bd7dc`) walk an NpcPath (type 50) as message 302 sets them up
      (sub-ids 40 path, 41 height, 42 speed, 43 flying, 45/46 restart, 47 hidden at the end, 49 the placed facing).
      The follower `0x4805a0` takes the path's trajectory as a closed Catmull-Rom curve, ten samples a span, speeds up
      at 700/s, slows within 30 of a stop and waits there (NpcPath's message 304 records). The turn controller
      `+0x280` turns it at 6.28/s, and the matrix `0x463b80` is made from the heading every step.
    - The init `0x463690` puts every NPC 70 above the world's floor and draws two `rand()`s; a flying one keeps its
      height above the floor every step (slot 49 `0x462ba0`). The request `0x462940` is posted (1/2 only when flying
      at height 0).
    - `tools/npccmp.py`: on Level_07 and Level_08 (the levels whose NPCs walk on screen from the start) all 11
      walking NPCs stay within 0.85 of the viewer's track (6 within 0.04), the viewer 0.13–0.22 s ahead (the
      original's first frames); Level_04's bats with `--speed 200` within 0.18; 14 of 15 initial positions exact; the
      matrix axis within 0.0001. Player paths and blends unchanged.
    - Not ported: type 102 (its own step `0x4634c0`), the butterfly mode the player's code starts, the list (sub-id
      50) and the path's kinds 7/8, the volumes, the player's push, the sound timers and their `rand()`s. The viewer
      steps every attached NPC; the original only those on screen.

      Next: type 320's list and the tools she holds (re-celled at her hand every tick, `0x489f86`, `0x48a4b5`).
45. ~~The tools she holds.~~ Done 2026-12-05 ([docs/TOOLS.md](TOOLS.md)):
    - Message 495 [player, kind, obj] gives her four tools at every level's start; her slot 4 `0x451a60` (after the
      listed objects' slot 3 in `0x402990`) runs the controllers `+0xc98` (`0x48a2f0`, tool 1), `+0xc7c` (`0x48aa70`,
      tool 3) and `+0xcb8` (`0x489880`, tool 2, with kind 3). The picked tool is shown while her animation is not
      1029/1035..1039 (`0x454eb0`): `+0x78` = 0.95, then down at 3/s; the others climb at 5/s and are detached past
      0.95. A tool is put at the world matrix of her first mesh node whose N`+0xc` holds `0x10000000` (`0x435360`,
      `0x435510`) and re-celled; kind 2 every frame. The loader keeps the mesh list S`+0x30` and N`+0xc`.
    - The tool index starts at 0 when the level index is at most 2 at difficulty 0 (`0x4509c9`), not a save's progress:
      the viewer derives it. Plain `.ins` instances get no fade tick (slot 6 `0x4358f0`).
    - Her matrix: `+0x34` = (fz, 0, −fx), `+0x40` = −facing, `+0x4c` = up (read from the original; the viewer drew her
      with her `.ins` rotation before).
    - `tools/toolcmp.py`: on Garden, Level_02/03/05/07/08 every shown flag, detach and end state as the original's;
      at her hand within a median 0.008–4.7 of her feet (Level_03 12, her pose in the bounces); paths unchanged.
    - Type 320 (415/416 list birds and bats; 417 from a volume sends them flying round her until she catches n, through
      her input) documented, not ported.

      Next: the tools in use and type 320's swarm need the player's input; or the voice/subtitle controller `0x4718b0`.
46. ~~The voice lines' timing and talking.~~ Done 2026-12-05 ([docs/VOICE.md](VOICE.md)):
    - The controller `App+0x132c` (`0x4718b0` .. `0x471ec0`, `src/voice.c`): message 1061 [line, text 2, text 3, var]
      starts a line (`0x471c80`), and 1064 [line, var] asks its length + 1.5 s into var × 100 (`0x471bc0`, answered at
      once). The table `0x4cfed8` holds 60 lines with a length per language (`App+0x18c`, `--lang eng|fra|dan|nor`);
      `0x200d4` is skipped on Level_01.
    - Six states: the box comes up over 1 s (0.5 s when no line is on the stream), the text shows and the line starts
      playing (`0x471de0`, the holder's speaker talks), the talk stops 0.5 s before the line's length, the script's
      variable ends it (`0x471e60`), 0.5 s, then down over 0.5 s; a new line while one is shown waits 0.5 s for its
      text. While no line is queued or playing, the speaker's face is reset every frame.
    - `tools/voicecmp.py`: on Garden, Level_01, Level_02 and Level_03 every event is the original's (34 of 34), in
      order, the viewer 0.1 s ahead (Level_03 0.5 s: its script reaches 1064 sooner; the gaps within are the same).
    - Not ported: the sound (the stream `[0x50ba54]`, Phase 6), the box's draw (`0x49b430`, `0x471fc0`; its height is
      kept), the other callers (types 321 and 111, `0x4643b0` / `0x4649e0`).

      Next: the subtitle box's draw (the text banks, `0x471fc0`), or the tools in use and type 320's swarm.
47. ~~The subtitles.~~ Done 2026-12-05 ([docs/TEXT.md](TEXT.md)):
    - `src/text.c` loads `StrawData\common.<lang>` (the images, strings and font) and ports the font (`0x428a70`,
      `0x446bb0`: Woody's, with the colour at `+0x70` and y set, not added, per glyph). It also ports the 2D quads with
      the original's clipping (`0x421ed0` in 640 × 480 units, `0x422630` in pixels) and the text box `App+0x8c`. The
      layout `0x471fc0` starts at size 26 and goes down until every line fits, then draws at one size less, lines 28
      apart. The frame `0x4724f0` fades in and out over 0.5 s and draws a `#330033` drop shadow 1.8 units off, with the
      markup table of strings 2..14. The voice lines' cloud box `0x49b430` is three 170 × 170 quads of image 83. The
      voice controller fills, hides and places the box (VOICE.md corrected: x is 190, not 176).
    - The shim writes the shot frame's 2D (`q2d` lines: every `DrawPrimitiveUP` of FVF `0x144`), and `--view
      --q2d-dump` writes the viewer's in the same form. `tools/textcmp.py` compares them: Garden 173, Level_05 165 (the
      green `@2keys@2`) and Level_03 223 quads (long lines, size 23) are equal to the original's in position, uv and
      colour. The original's other two draws are the shadow fill and the alpha mask.
    - Not ported: the button icons (no subtitle uses them), the portrait (message 1063), message 1062's reset,
      `0x44bc40`'s box. Message 1060 (the script's text box) is never sent.

      Next: the HUD and menus' 2D (the same quads and font), or the tools in use and type 320's swarm.
48. ~~The HUD.~~ Done 2026-12-05 ([docs/HUD.md](HUD.md)):
    - `0x402d10` calls the HUD object's `0x458da0` before the voice lines and the text box, unless the VM's `+0x10`
      (message 1150 sets it, 1151 clears it; every level but Level_07 hides the HUD for its intro) or `+8` (1172 /
      1173) is set. By the level index it draws the outfit icon `0x457f70`, the collection panel `0x458000` (two frames,
      three sprites that turn once in 2 s about (60, 145), and "x N" in the common font at size 25 with a shadow,
      N = `[0x5593e0]`, the type-20 collectibles taken), and on the story levels the tool's change `0x4590f0`
      (message 368 through `0x459070`: the gauge and the wheel slide to the middle, the new tool bounces, then back),
      the gauge `0x458540` (its fill `[0x5451a8]` follows the player's `+0xbac` at 1 a second) and the wheel `0x458290`
      / `0x458e90` (up to four tools, the held one large in the middle, a 0.2 s turn at a change).
    - The sprites come from the table `0x4cdc98` through three helpers: `0x457b50` (integer, `0x421a20`), `0x457c10`
      (centred, `0x421ed0`) and `0x457d20` (turned, by the 512-step tables `0x5cc814`/`0x5cb804`, through `0x422330`).
      Flag `0x207` is additive (`SPRITE_ADD`): the 2D list now carries each quad's blend.
    - The player's ctor gives her tools by the level index at difficulty 0 (`0x450987`: tool 1 past index 2, 3 past
      4, 4 past 6, 2 past 7; all of them at a higher difficulty), so Level_01/Level_02 show no gauge or wheel.
    - The shim writes the HUD's clocks, fill, dt and count with a shot; `tools/textcmp.py` passes the clocks to
      `--view --hud-clock` and compares the blends too. Level_02 12/12 and Garden 12/12 quads equal the original's;
      Level_07 21/21, the count's digit aside (the original had taken 2). The subtitle checks are unchanged.
    - Not ported: the dashboard's particles (`0x472d80`, `0x490ce0`), the KeyFinder `0x459250`, the mini-games' HUD
      (`0x4908b0`, `0x458b30`), and the collectibles' pickup that would change the count.

      Next: the collectibles' pickup and the count.
49. ~~The pickups.~~ Done 2026-12-05 ([docs/COLLECT.md](COLLECT.md)):
    - The scripts take a pickup: its object's code sends message 300 [obj] when she enters its volume (5,247 such
      SENDs). Types 20, 21 and 23 (the class `0x4bd9f8`) send it to slot 34 through their handler `0x465210`.
    - The seed (type 20, `0x465470`): taken when its retake delay `+0x18c` is at most 4.5 (5 only for a seed she has
      dropped). It joins the list `0x558744`, the count `[0x5593e0]` goes up, the sound step `[0x5593c8]` (0..6) and
      the time `[0x5593c4]` are set, the seed goes on the reset list and is detached, and she leaves its first volume
      at once (`0x449b30`, as the original's trace shows).
    - The energy pickups (types 21 and 23, `0x466070`): her gauge `+0xbac` + 1 (the 0.25 branch is never used), at most
      1; hidden (`+0x78` = 1) for 4 s, then back once she is 130 away (`0x465f60`), its fade tick skipped meanwhile.
    - `src/collect.c`, `pickup` in `src/view.c`; the HUD's count is the seeds taken. `--anim-log` writes TAKE and BACK
      lines.
    - Level_07: the viewer takes the original's two seeds (1003, 1004) 0.09 s ahead, and `tools/textcmp.py --wait 12`
      gives 21 / 21 HUD quads equal to the original's, "x 2" included. movecmp, animcmp, voicecmp, npccmp and toolcmp
      on Level_07 are unchanged. The mini-games' seeds (39–125 in the original's traces) need their player; types 21
      and 23 are not taken in any reference.
    - Not ported: the sparkles, bursts and sounds, the seeds she drops when hurt (`0x465540`, `0x465b70` and their
      flights), the reset list (`0x456790`).
50. ~~The menus' 2D, first pages.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md)):
    - The 44 pages found by their vtables (slot `+0x1c` = `0x44ea90`), with each one's items, update and draw.
    - The base page: the update `0x44ddc0` (the pulse, the input, up/down/left/right/confirm/back), the item list
      `0x44df50` (the size fitted to the widest item, minus 1; the pulse 3 cos(4 pi t); the slider and toggle
      arrows, which MENU.md first took for a bar; the "press a key" blink; the shadow and the colours).
    - The panel `0x44eba0` and its clocks `0x44eb20`: every caller passes 5, so its slide and flash states never run.
      It draws twenty sparkles (counters `0x4cba40`, re-armed by rand), the panel, the bottom corner and the banner
      from common image 117, the two bobbing pictures from LvlMenu.rck, the language's logo and the title.
    - App::StateMachine before the page: App's four screen fades `App+0x100` (`0x44d1c0`, drawn with dt 0 in the
      menus, so LoadLevel's fade from black stays at alpha 0xfe behind the language page; level 16 has none) and the
      backdrop (common image 118). The engine's white 32 x 32 `[0x50c570]` is a text bank of its own.
    - Ported in `src/menu.c`: pages 0x24 (the language page `0x476ba0`), 0x02 (the main menu, panel and list) and
      0x00. `--view LvlMenu` loads the level's bank (images, no font: `text_bank_load_level`) and opens page 0x24,
      or `--menu-page N`; the arrows, Enter and Backspace drive it. The HUD is no longer drawn on the menu pages but
      page 0 (only App::StateMachine calls it there).
    - `tools/menucmp.py --page N` steers the original to the page by answering "confirm", and the shim writes a
      "menu" line (cursor, the panel's clock, the pulse, the sparkles) that `--view --menu-sync` applies: page 0x24
      10 / 10 and page 0x02 134 / 134 textured quads equal the original's at 1024 x 768. textcmp on Garden is
      unchanged (173 / 173).
    - Not ported: the other 41 pages (page 1's intro, the pause page, the options and save pages, the second base's
      list `0x473610`), the state machine's actions, the sounds.

      Next: the menus' next pages (page 1, the pause page, the second base's list) and the state machine's actions.
51. ~~The menus' front end.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md)):
    - Page 1 ("press a key", `0x4753a0` / `0x4753f0`): its intro, the panel sliding in over 1 s, the logo and the
      title fading in, the pictures sliding in, a 0.5 s additive flash of the level images 1 and 2, then the pictures
      bobbing; three lines of strings 0x382..0x384 at size 16; its own colours (`0xfeff66cc`, `0xfe7f0000`) and size 40.
    - The second base (`0x473300`: the update `0x4733f0`, a state machine of eight, and the list `0x473610`) and the
      frame `0x559e98` it shares (`0x481720` .. `0x482010`: fade, height, move, the two ends of common image 117).
      An action comes back only after the frame has closed (0.5 or 0.75 s).
    - Pages 0x1d (the options: two sliders on the volumes `[0x4d5468]`/`[0x4d546c]`, Continue; the base list from the
      main menu, the frame from elsewhere), 0x1e ("Are you sure?" / "Quit", its table turned round by its enter) and
      0x1a (pause: its white flash, the backdrop, the frame; not checked, the original shows it only in a game).
    - App::StateMachine's switch `0x409184` for these pages: the language (a reload as level 16 with the language's
      common bank), page 1 → 2, the options and back, quit and back; a new game, Continue, the end and back to the
      game are printed by `--view`, not followed. MENU.md's pages 3 and 4 corrected (the save slots, not the
      options); the base list's arrows are at v 430.5, its fit uses the page's size.
    - `tools/menucmp.py --keys P:A,..` steers the original with other actions than confirm; the shim's "menu" line
      gives the update's dt, the volumes, the second base's state and page 1's state and clock; `--view
      --menu-sync` settles the page for 5 s and draws with the original's dt. Page 1 is equal at every step of its
      intro (8, 340, 341, 343 and 339 quads), page 0x1d 158 / 158, page 0x1e 42 / 42; pages 0x24 (10 / 10) and 0x02
      (136 / 136) and textcmp Garden (173 / 173) unchanged.
    - Not ported: the other 37 pages (the save and load pages, the bonus area, the level select), page 0's and the
      save object's actions, the request's fade-out, the pause page in a game, the sounds.
52. ~~The pause in a game.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md) §1.3):
    - App::Frame's pause key (`0x403fd1`: `Input::Pressed(0xb)` in a game, allowed by `0x44bad0` unless the VM's
      `+0x11`, set by message 1195, or a voice line starting) opens page 0x1a (`0x407fa0`, App+0 = 0). With App+0x190
      bit 8 the game clock stands, the VM's frame is skipped, the frame's dt `[0x55a110]` is 0, the voice lines and
      the text box are drawn with dt 0 and the HUD not at all. `--view` on a story level: P pauses, its game clock
      stands, the arrows, Enter and Backspace drive pages 0x1a, 0x1d and 0x1e; Continue goes back to the game;
      `--menu-page 0x1a|0x1d|0x1e` starts paused.
    - App's four screen fades in a game: LoadLevel's fade from black and the scripts' 1080..1085 (`0x44ae33` ..
      `0x44ae9b`: fade in or out from black or white over n / 100 s on the first free fade, or one black or white
      screen), drawn by App::Frame after Game::Frame with the frame's dt and frozen while paused.
    - `tools/menucmp.py --level NAME` warps the original into a level, presses its pause key in App::Frame's own test
      and reads the page, the frame `0x559e98`, the menu's globals and App's fades before every update; the shim's
      "menu" line gives App+0xc8 for the shot frame and `--view --menu-raw` puts that state in place, so a page is
      compared at any point of its animation. Level_02: page 0x1a 2 / 2 (flash), 10 / 10 (frame opening), 29 / 29
      (settled, with the script's fade frozen at alpha 0x8f), 11 / 11 and 1 / 1 (Continue's flash and close); 0x1d
      66 / 66 and 0x1e 40 / 40 from the pause page. Unchanged: textcmp Garden 173 / 173, Level_07 21 / 21, Level_02
      12 / 12 (22 s), menucmp page 0x02 136 / 136.
    - Not ported: the pause's sound and message 1195's music, Quit's Yes in a game (back to LvlMenu) and the
      Garden's page 6, the other fade starters (`0x45f36f`, `0x45f547`, `0x47ef1e`).
53. ~~The level requests and the level change.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md) §1.2.1):
    - RequestLevel (`0x407910`): `App+0x150`/`+0x158` pending, `+0x154` the time, a fade-out to black on the first free
      fade (`0x401e70`); App::StateMachine skips the action switch while it is pending (`0x408151`). App::Frame
      (`0x4022f7`) takes the timer's dt off `+0x154` every frame (paused or not), draws the black screen `0x401ec0`
      from 0.08 s and changes level after the present once it is at most 0: ChangeLevel, `0x401d60(mode)`, the page.
      In the menus the fade-out stands at its start (dt 0) and draws alpha 0, so the page stays until the black.
    - The save object (`0x45eba0`, vtable `0x4bd78c`): slot `+4` is `0x472f20` (0) and `+0xc` `0x45ebf0` (0 when
      `game.sav` opens, else 7), so level 15's checks before level 16 (`0x4023a7`) never open pages 0x17/0x19 on the
      PC; Continue's switch (`0x408318`) then opens page 0xc or the one for 7.
    - `--view` follows the requests in the same window: the language page (level 16 with the language's common bank),
      New Adventure (Level_01, a game), Quit → Yes in a game (LvlMenu page 1), the scripts' 1075; the world is freed
      and the next level loaded (the volumes kept), with LoadLevel's fade and the request's page. `--press S:KEY,..`
      presses menu keys at seconds of the run. Fixed on the way: `--time`'s ticks no longer move LvlMenu's fades
      (step 52 made page 0x24 draw its fade at 0xf6; 10 / 10 again).
    - Traced with breakpoints on RequestLevel, App::Frame, `0x401ee0`, the fades' draw and ChangeLevel: the language
      page's request 13 frames, black on the last 12; New Adventure's 71 frames, black on the last 11; Quit → Yes on
      Level_02 74 frames after the confirm (the frame closing), then 71 frames with the fade-out at alpha 0 and the
      script's fade standing at 0x89, black on the last 12, ChangeLevel(16) and page 1. Unchanged: menucmp 0x24
      10 / 10, 0x01 339 / 339, 0x02 136 / 136, 0x1d 158 / 158, 0x1e 42 / 42; in a game page 0x1a at its five states,
      0x1d and 0x1e; textcmp Garden 173 / 173, Level_07 21 / 21, Level_02 12 / 12.
    - Not ported: App::NextLevel's page 0x20 over the next level, the Garden's page 6, Continue's save pages, the end
      of the game, the stream's fade-out.
54. ~~The save pages and Continue.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md) §1.2, §7.8–7.10, §10):
    - `game.sav` (`src/save.c`, `tools/savegame.py`): the save object `App+0xc4` from `+4`, 0xd4 bytes: the version
      `0x60703`, four progress slots of 0x20 bytes (level, seeds, difficulty, 16 bytes the bonus pages read, done),
      four music and four sound-effect volumes, four pad values and 0x20 bytes nothing reads. Slot `+0xc`
      (`0x45ebf0`) 0 / 7 by whether it opens, `+0x10` (`0x45eca0`) writes, `+0x14` (`0x45ed70`) reads and checks the
      version ("Save file %s is obsolete..."). The recomp keeps it in `saves\game.sav` of the game folder, or
      `--save FILE`; the same bytes, so the original's file works.
    - App::StateMachine's actions for pages 2 (New Adventure clears the progress; Continue by `+0xc`), 3, 4, 5, 6, 7,
      8, 9, 0xa, 0xb, 0x18 and the per-frame pages 0xc, 0xd, 0xf (`App+0xd4` counting down, then the read or
      write); a slot's load sets the progress, the difficulty and the volumes (music 0 becomes 1); page 5's Continue
      Adventure requests the progress's level (mode 0, page 0x20; (1, 1) for MG_01 / MG_06), Fantasy Garden the Garden.
    - The message pages 6..0x19 (update `0x472f50`, draw `0x473050`: their tops, flags and enter cursors), page 5 on
      the second base, and pages 3 / 4's slot grid (`0x4821c0`, seven states; four frames of style 2 sliding in at 600
      a second, opening, the text fading in; `0x482620`: the level's name, "Difficulty" and its five marks, the glow,
      the seed and its count, or "Free"; its own up/down/left/right). The frame's style 2 draws its middle band; a
      never-opened frame's 0 / 0 gives `_ftol`'s low half 0.
    - `--view` runs the action switch every frame (the pages that act without input), carries the progress, the save
      and the Garden's return level across level changes, `--shot-at S` shoots at a time of the run (across level
      changes); `--menu-page 3/4` reads the save first. `tools/menucmp.py --save FILE` gives both the same `game.sav`.
    - Checked against the original: page 3 189 / 189 quads, page 5 63 / 63, page 8 (no save) 121 / 121, page 0xb (an
      obsolete save) 46 / 46, the same pages in turn in the traces. Continue → slot → Continue Adventure loads the
      slot's level in `--view`; page 6 → 4 → a slot → 0xd → 9 writes `game.sav` (checked with `savegame.py`).
      Unchanged: menucmp 0x01 339, 0x02 136, 0x1d 158, 0x1e 42, 0x24 10; in a game 0x1a at its five states, 0x1d,
      0x1e; Quit → Yes → LvlMenu.
    - Not ported: the end of a level (message 1076) and its pages 0x21 / 0x2b, App::NextLevel and page 0x20, page
      0x2a; page 4 is not checked against the original (only a level's end opens it); the pad value is kept as read.
55. ~~The end of a level, App::NextLevel and pages 0x20, 0x21, 0x2b.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md)
    §1.2, §1.2.1, §6, §7.11–7.14):
    - The level's end `0x4079f0` (message 1076 and the key sequence `0x404120`): the mini-games MG_01/03/05/06 played
      again when the player's `+0xb84` (message 349's time) is at most 0; else the progress's next level (Level_08:
      the difficulty up, at most 4, and Level_01 again), the difficulty into the progress, page 6 after MG_02 / MG_04
      or page 0x21, the world standing. App::NextLevel `0x407c70`: MG_01 and MG_06 at once after Level_01 and
      Level_07, Level_08 to the end of the game (0x1f, not ported), else the next level with page 0x20 over it.
    - Page 0x21 (the seeds taken in the level counting into the total, the pulse, held confirm to hurry), page 0x2b
      ("Do you want to go to the Fantasy Garden?", skipped once the 12 bonus bytes are all set; the panel sliding out),
      page 0x20 (the six characters, the locked ones refused, the slide at 500 a second; its confirm starts the game
      and five frames later sets the player's friend, which the HUD's icon follows). The panel's states 3 and 4 run
      (the step 50 note that they never run was wrong for these pages). The menu code's globals (the dt, the pulse,
      the panel's clocks and sparkles) are kept across level changes, as in the original.
    - `tools/menucmp.py --end-after S` calls the level's end in the original in place of the pause key, `--view-level`
      shoots another level in `--view`; `tools/textcmp.py` now checks positions and texels too. Checked on Level_02:
      page 0x21 61 / 61, 0x2b 103 / 103 settled and 8 / 8 sliding out, 0x20 over MG_02 139 / 139 settled, 126 / 126
      after a slide and mid-slide. Unchanged: 0x24 10, 0x01 347, 0x02 134, 0x1d 160, 0x1e 40, in a game 0x1a 29 and
      0x1e 41, page 3 with a save, textcmp Garden 173 / 173. In `--view`: New Adventure → the key sequence → 0x21 → 6 →
      7 → 0x2b → No → MG_01; Level_02 → … → MG_02 with page 0x20, a locked friend refused, Strawberry confirmed.
    - Not ported: page 0x1f (the end of the game), the tally's burst and sounds, the friend's model swap, the
      mini-game's countdown, the level select's `App+0xec`, `App+0x190` bit 0x20's reader; page 4 and page 0x21
      while counting are not checked against the original.
56. ~~The end of the game, page 0x1f.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md) §7.15):
    - Page 0x1f (enter `0x4785b0`, update `0x478610`), opened on LvlMenu by App::NextLevel after Level_08: the
      slideshow of LvlMenu.rck's images 0x0b..0x20 (each held 5 s, the next fading in over 0.7 s), image 0's flying
      picture (150 a second from x 1200, bobbing by the cosine table), and the credits `0x471260` (the table
      `0x4cf770`: 79 right-aligned lines, strings 0x32f..0x37e but 0x366, each line's size by its leading codes, a
      shadow; 25 units a second; once they have all gone by they start again and the picture holds). Confirm goes
      back to page 1 (App::StateMachine's action, `0x401d60(0)`).
    - `tools/menucmp.py`'s snapshot gives the credits' scroll and done flag, `--view --menu-raw` applies them.
      Checked after Level_08's end (`--level Level_08 --end-after 12 --keys "0x21:6;6:6;7:2,6;0x2b:3,6" --view-level
      LvlMenu`): 116 / 116 quads at 8.1 s on the page, 87 / 87 mid cross-fade, 347 / 347 at 45 s. In `--view`:
      Level_08 → the key sequence → 0x21 → 6 → 7 → 0x2b → No → LvlMenu 0x1f → confirm → page 1. Unchanged: 0x24
      10, 0x01 339, 0x02 136, 0x1d 160, 0x1e 42, page 3 189, page 5 63; in a game 0x1a, 0x1e, 0x21, 0x2b, 0x20.
    - Not ported: the page's ten particles (`0x49b710`), the credits' picture entries and other alignments (no
      entry uses them), the end of the game `0x407dd0`.
57. ~~The bonus area and the level select.~~ Done 2026-12-05 ([docs/MENU.md](MENU.md) §6, §7.16–7.19):
    - Page 0x2a (Recipes, Trailer, Music, Play a level, locked by the progress's bonus bytes 5..11), the recipes 0x28
      (four, each by its byte) and 0x29 (the warning, confirm after 4 s, then each recipe's pages turned with the
      arrows), the music 0x25 (two pieces, the pictures crossing the screen, a padlock by bytes 10 and 11) and the
      level select 0x26 (fourteen levels in the order played, the difficulty with its five marks and padlocks, a level
      past the progress's refused at difficulty 0); App::StateMachine's actions for all five; RequestLevel's `App+0xec`
      and the level's end back to page 0x26. The second base's padlocks. The panel's states 1 (the flash after a
      recipe, Music or Play a level) and 2 run after all (the doc had said they never did). The trailer is App's
      video state (Phase 6); `--view` says so and stays on page 0x2a.
    - `--view --slot I` takes the save's slot I as the progress; `tools/savegame.py --owned` sets a slot's bonus
      bytes; `tools/menucmp.py --slot`, keys on the target page too, and `--raw` (the game path's snapshot on the
      front end). Checked (1024 × 768, 0.000 px): 0x2a 51 / 51, 0x28 125 / 125, 0x26 112 / 112 and 114 / 114 (locked),
      0x25 48 / 48, 0x29 177 / 177 (the warning) and 1330 / 1330 (recipe 0, page 3), the flash on 0x28 132 / 132 and
      state 2 on 0x2a 11 / 11. Unchanged: 0x24 10, 0x01 348, 0x02 134, 0x1d 158, 0x1e 41, page 3 186, page 5 60; in a
      game 0x1a 28.
    - Not ported: the trailer's video, the music's playback and particles (`0x49b710`, `0x472d80`), page 0x27.
58. ~~The sound (Phase 6).~~ Done 2026-12-06 ([docs/SOUND.md](SOUND.md)):
    - `src/sound.c`, the sound manager `[0x50ba54]`: the 256 voices with their end, group and distance; the 115
      sound events of `0x4ce408` with their chains (`0x456200`, `0x456300`, `0x456240`); `0x45f000` and its helpers;
      the scripts' 1701..1756 (the voices kept in VM variables, 1717's 3D at an instance, the music's 1755/1756), the
      cut-scenes' own voice line 1195..1197, the ambience `[0x558600]` (1120..1122 and its tick `0x45b9d0`, with its
      `rand()`s); App's music director (`0x456ce0`, `0x456c30`, the levels' music by `0x407e70`); the music and
      voice streams (`0x42d300` .. `0x42da50`) with their ramps, fade-outs and the pause's 1 s wait; the volumes from
      `general.cfg` (`+0x84`, `+0x88`), the options and the slots, the voices' min(100, music × 1.2).
    - `src/audio.c`: WASAPI shared mode (float stereo 48 kHz, converted by Windows), event-driven on its own thread,
      and a mixer of 40 channels (linear interpolation, gains ramped per buffer). `src/text.c` keeps the banks'
      sounds (type 0: 16-bit mono PCM).
    - Wired into `--view`: the menus' sounds (0x3f, 0x40, 0x41, 0x42, 0x43 where the original plays them, the bonus
      key sequence's 0x6e, the tally's rising step, the music page's two pieces and the title after), the animation
      events (the player's 2D sounds and footsteps, the characters' 3D ones), the seeds' and energy pickups' events,
      the voice controller's stream calls, RequestLevel's and the unload's, `0x401d60`'s groups and the pause, the
      listener at the camera; the level's `.rck` loaded for its sounds. `--mute`, `--sound-wav FILE` (the mix as a
      WAV), `--sound-log FILE`.
    - `tools/soundcmp.py`: the streams' calls, the submits (the sample id from `0x4282c0`, who asked through
      `0x45f000`) and the queue, original against `--view`. Level_01, 30 s: 57 of 90 lines the same, among them the
      script voices, the cut-scene's line (VQUEUE 21, VPLAY, the music ducked), the music; the ambience's sounds are
      the original's but at other times (`rand()` drawn by parts not ported). Every level runs 40 s with its music
      and no sample missing; a recording of Level_01 has the music ducked under the line. Unchanged: facecmp
      Level_02, npccmp Level_07, voicecmp Level_02, menucmp 0x1d 158 / 158.
    - Not ported: the classes' sounds (the player's moves, the NPCs' loop and chatter, the tools, the mini-games),
      the director's other modes, `0x44b760`, the type-310 lock on footsteps; the DirectSound 3D pan is approximated
      (the distance law is DirectSound's); the videos.
59. ~~The videos (Phase 6).~~ Done 2026-12-06 ([docs/VIDEO.md](VIDEO.md)):
    - `src/avi.c`: the AVI reader (one walk of the RIFF chunks, each video chunk's offset kept, the sound decoded at
      open), the Cinepak decoder (strips, V4/V1 codebooks with their partial updates and the carry between strips,
      intra/inter/V1-only vector chunks) and the MS-ADPCM decoder. `src/video.c`: the player object `[0x50c590]`
      (vtable `0x4bc070`: open 1 / −1 / −2, run once, finished at the longer stream's end, the volume of slot 9
      `0x432f70` from general.cfg's music volume `[0x4cb018]`), its sound on mixer channel 26. `rhi_texture_create_dynamic`
      and `rhi_texture_update` for the picture.
    - App's state 2, App::BootStep `0x401f20`, in `--view`: it runs alone (no game, menu or sound frame, the level's
      clock stands), the picture over black kept 4:3; the logos 0..3 until `4.avi` is missing, then LvlMenu's page
      0x24; a key released after 60 frames skips (a logo skips them all: −10, then −9 is missing). The trailer (page
      0x2a's action 7): the music stopped (`0x42d420(0)`), `10.avi` (20 in French), then page 0x2a's enter again
      (`menu_reenter`) and the title music. `--skip-intro` / `--intro`, `STRAWBERRYRE_SKIPINTRO` and the shim's
      `SkipIntro`; `--press` keys count as releases in a video; `--shot-at` shoots a video's frame.
    - Found live (the original's boot under `tools/dbglib.py`): no music on the language page. The title plays only
      after the trailer (`0x40206d`, `0x402175`); SOUND.md §5 said otherwise and `--view` played it at LvlMenu's
      first load. Both corrected.
    - `tools/aviref.c` (`build.bat aviref`, 32-bit: iccvid.dll through AVIFile, msadp32.acm through ACM),
      `StrawberryRE.exe --avi-dump`, `tools/videocmp.py`: all six videos, 2078 frames and 3,859,768 samples, 0
      differ. `--view LvlMenu --intro`: the four logos at their lengths, then page 0x24; shots at frames 49 of `0.avi`
      and 37 of `10.avi`; an early Enter ignored, a later one skips the trailer. Unchanged: menucmp 0x24 10 / 10,
      0x01, 0x2a 52 / 52.
    - Not ported: the original's 0.2–0.4 s start-up past each video's end, step 2 (nothing sets it).
60. ~~The menus' last pages and page 0's action (Phase 5).~~ Done 2026-12-06 ([docs/MENU.md](MENU.md) §1.2, §3,
    §7.20, §8):
    - Found: the PC never opens pages 0x1b, 0x1c, 0x22, 0x23 or 0x27. Nothing names 0x1c, 0x23 or 0x27; 0x1b needs
      pad 0's "connected" (`0x406600`) to answer false, and it always answers 1; 0x22 needs the options' action
      0x1b, which none of their items gives. Page 0's action (`0x4081cb`) waits on the developer input recorder
      `[App+0xb8]` only while it replays; otherwise it asks for LvlMenu's page 1 at once.
    - `src/menu.c`: the five pages ported anyway (0x1b and 0x1c base pages; 0x22's red frame and string 0x35 fitted
      to 560; 0x23's 5 s of black; 0x27's picture, HUD sprite 20 at 1.4 for 3 s) with App::StateMachine's cases
      (0x1b and 0x1c on the pause key every frame, `App+0xdc`; 0x22 back to the options; 0x23 a new game's LvlMenu;
      0x27 the level select), and page 0's. `hud_sprite_at` (`0x457b50`) in `src/hud.c`. `--menu-page` takes every
      page, 0x1b in a game too.
    - `tools/menucmp.py --force P:Q`: the original's GoToPage(P) opens page Q. At 1024 × 768, all 0.000 px: 0x1b
      317 / 317, 0x1c 317 / 317, 0x22 53 / 53, with `--raw` 0x27 2 / 2 and 0x23 1 / 1, 0x1b over Level_02 319 / 319;
      0x27 → 0x26 by itself in both (117 / 117), 0x23 → RequestLevel(0.5, 16, 0, 1) after 5 s. Unchanged: 0x24 10,
      0x02 134, 0x1d 161, in a game 0x1a 28.
    - MENU.md §9's trailer line removed (step 59 ported it).
61. ~~The NPCs' sounds (Phase 6).~~ Done 2026-12-06 ([docs/NPC.md](NPC.md) §5.1, §7; [docs/SOUND.md](SOUND.md) §3,
    §10):
    - The end of the step `0x462470`: the loop (event 0x34, asked for once through `+0x35c`, unless the NPC flies at
      height 0) and the chatter `0x4630b0` (`+0x34c`). The chatter speaks at the NPC's first step, then in bursts
      of 1 to 3 sounds 0.5 s apart, 2 to 4 s between bursts, from 53..56 for the birds (`+0x2fb` = 1 from the ctor)
      or 57..59 for the bats (SetTypeInstance's `0x463050(0)` for type 101). Slot 18 `0x4626b0` stops the loop.
      `0x4149d0`, from the list build `0x4026a0`, calls it for each object that leaves the frame's list. The class
      word's sub-kind 0x80 would silence both parts; types 100 and 101 keep the ctor's 0.
    - `src/npc.c`: `npc_loop_start`, `npc_chatter`. `src/view.c`: both run in `npc_tick` for the NPCs in the last
      list, or for every attached one before the first list; `npc_unlisted` runs after each `obj_list`.
    - `tools/soundcmp.py`: the queue and stop lines carry the object's slot. The stop (`0x456240`) is logged but not
      compared. `--objects` lists each object's events and the gaps between them.
    - Level_07: the original's six listed birds and the viewer's NPCs have the same shape (52 once, bursts 0.50–0.51
      s apart, 2.0–4.0 s between). Windowed, the viewer's list gives the same six; the ten others are stopped at
      its first list. Level_01: 66 of 89 lines the same (57 of 90 before). Its original steps six NPCs in its first
      frame and stops their loops as they leave the list at 0.10 s; the viewer has them detached before its first
      tick (NPC.md §8, item 6). Unchanged: npccmp Level_07, blendcmp, movecmp, facecmp and voicecmp Level_02.
62. ~~The game camera (Phase 5).~~ Done 2026-12-06 ([docs/CAMERA.md](CAMERA.md)):
    - **Decompiled.**
      - Camera 0's three holders (A `0x4da4f0`, the free one; B `0x4dbac0`, the scripts'; C `0x4dd108`, the
        cinematic one) with the selector `0x4de6d0`, and the motion manager.
      - Kind 2 at an instance (`0x410d40`) and kind 10, the 2DCAMERA (`0x40ed60`). The 2DCAMERA turns toward minus
        the player's facing once per frame, with a side distance, heights and a front / rear lead; message 560 sets
        its six parameters.
      - Holder C (`0x40f7c0`), which reads the camera node, flag 0x800, of message 550's posed object.
      - CCactusInterpolator (`0x4134e0` .. `0x413620`) and the messages 500..564 (`0x40d260`).
      - The feed `0x44bc40` and the frame order: the player, the cameras, the objects (her slot 4 sets `+0x2d0`),
        then the VM.
    - **Found.**
      - The level's first frame ticks the VM at time 0, and the next tick is at 10. On Level_01 a camera volume
        fires at time 0, and the cut-scene's 550 behind `DELAY 1` comes in the next tick. `src/view.c` now runs that
        first tick before the clock moves.
      - The `.ins` file's CAMERA points are instances the scripts name. Garden's 521 [0, 625] is one, so
        `src/level/ins.c` keeps them (`Ins.camera`).
    - **Ported.**
      - `src/camera.c`.
      - `src/view.c` is the host: the player's `+0x2d0` from her first flag-2 mesh node (`player_cam_target`), the
        objects' and CAMERA points' positions, and the camera node from `obj_pose`.
      - The window draws through the selected holder (eye, yaw, pitch, the fov across) unless `--cam` is given.
        That holder also drives the culling, the NPC lists, the listener and the lights. **G** switches to the free
        camera.
    - **`tools/camcmp.py`.** It logs the original's holder after `0x40c300` (breakpoint `0x44c833`) and the viewer's
      ticks (`--anim-log`). With `--shift 0.1`:
      - Garden: kind 2 exact, and the follow within 2–4 units.
      - Level_01: holder C, eye median 1.9 over 1,400 frames, forward within 0.31°.
      - Level_02: eye median 5.4.
      - Level_07: eye median 2.4.
      - The follow turns once per frame, so the viewer's 100 Hz settles a little slower than the original's ~168
        fps under the debugger.
    - **Other comparisons.** blendcmp Level_02 7 of 8 (6 before), animcmp Level_02 14 of 15 (13 before), and
      toolcmp Level_02's worst axis error from 157.6° to 153.9°. Unchanged: soundcmp Level_01 and Level_07, npccmp
      Level_07, voicecmp Level_01 and Level_02, facecmp Level_02, movecmp Level_01. movecmp Level_02 has 953 of 973
      ticks within 1 unit (954 before).
    - **Not ported.** Kinds 3–7 and 9, the stick, the shake, cameras 1..3 (CAMERA.md §9).
63. ~~The level's first frame (Phase 5).~~ Done 2026-12-06 ([docs/NPC.md](NPC.md) §5, §6.1; [docs/VM.md](VM.md) §5):
    - **Traced.** On Level_01, `App::EnterLevel` runs these in order:
      1. `MainLoad`, which ends with a `Game::VMFrame` of its own (a quiet tick at time 0).
      2. The player's init `0x44b6a0`.
      3. `0x44a7e0`: slot 2, the reset, of every object of class kind 2. Those are the NPCs (`0x462360`) and type 102.
      4. The "confirm" screen.
      5. The first frame after it walks the objects at time 0 (Level_01's six listed NPCs are stepped there), then
         ticks the VM at 0.
      6. The walk at 0.10, then the tick at 10, where the threads behind `DELAY 1` detach the six (1180 [obj, 30],
         30 [obj, 0]).
    - **Found: the debug heap.** Under the tracer, 1822, 1824 and 1827 hid themselves at their first step. They read
      their follower's `+0x19`, which nothing sets before a path, and the heap Windows gives a debugged process
      fills it with `0xbaadf00d`. Run with `_NO_DEBUG_HEAP=1`, the byte was 0 and they did not hide.
      `tools/vmtrace.py` now sets `_NO_DEBUG_HEAP=1` for every tool (`--debug-heap` turns it off).
    - **Seen.** After its first step, an NPC with no path turns half round (§5 had only derived it).
    - **Ported.**
      - `npc_reset` is split out of `npc_init` (src/npc.c). `npc_reset_all` runs it after `player_begin`: home,
        facing, lifted with the messages' height, attached and shown. It writes an NPCRESET line to `--anim-log`.
      - `script_run` walks the NPCs at time 0 before the first tick (`class_tick(w, 0, 1)`).
    - **Tools.** `tools/npccmp.py` also stops at the VM's time, since Level_01 steps no NPC after 0.1 s. It compares
      the first steps with NPCRESET when that line is there.
    - **Checked.**
      - npccmp's first steps before a path are exact on Level_01, Level_07 and Level_08. Level_08's slot 1838 was 70
        off in y (NPC.md §8 items 5–7 closed).
      - soundcmp Level_01: 71 of 90 the same (66 before). Level_07: 168 of 197 (165 before).
      - Unchanged: camcmp Level_01 with `--shift 0.1` (eye median 2.0), movecmp Level_01 and Level_02, npccmp
        Level_07, blendcmp Level_02 7 of 8, facecmp Level_02, and voicecmp Level_01 (9 / 9) and Level_02 (8 / 8).
64. ~~The input (Phase 5/7).~~ Done 2026-12-06 ([docs/INPUT.md](INPUT.md)). The three next steps listed after step 63
    (the tools in use, the mini-games' player, the camera's stick) all need the player's input, which nothing had
    ported, so this step comes first:
    - **Decompiled.**
      - The action table (`0x483fc0`, four at App`+0x24`): 26 entries (value, held time, wait, state, last state),
        the frame's start `0x484090` and end `0x4840c0`, the set `0x484130` and the readers `0x484210` (pressed),
        `0x4841d0` (down), `0x484260` (let go) and `0x4842a0` (value).
      - App's input frame `0x403e90`: the devices' updates, then each table's start, the pads (`0x4043a0`) and the
        keyboard (`0x404850`, both key sets into table 0), the pause test, Return let go in the menus as action 6,
        the key sequences `0x404120`, each table's end.
      - Settings::Load's keys (`0x44fdf0`): general.cfg's two key tables, slot by slot, into the settings' `+0x108`
        (action × 2 + set): 0..3 left, right, up, down; 4 use; 6 jump and confirm; 7 back; 9 / 10 the dreams; 11
        pause; 12 the camera's centre; 14..17 its pan (17 never set: the keyboard's loop stops at 16).
      - Who reads them (INPUT.md §6): her steering `0x47a260`, her state 0 `0x453370` (the jump), tool 1's use
        `0x483a50` (Pressed(4) on her `+0x3e4`, which the ctor sets to table 0), the camera feed's second stick, the
        menus, message 1175 (`0x4841d0(6)`, not Input::Pressed).
    - **Found.**
      - The key sequences move on when a code is let go, not pressed; any other code let go or down sends them
        back to the start.
      - An arrow key is set twice a frame (Configuration 2's direction slots hold the arrow codes too), so its held
        time grows by 2 dt.
      - The waits E`+8` and `+0x20c` are never set: the readers never refuse.
    - **Ported.**
      - `src/input.c`: the table, the bindings from general.cfg (Setup's defaults without it) and the keyboard.
      - `src/view.c`: the window keeps the keys by DirectInput code. Each frame runs App's order on table 0, the
        menus and the pause read it (so their keys are now the original's: the arrows, Space or Return let go, Z,
        P), `--press` sets the code for a frame, the key sequences are the original's, and message 1175 answers
        from the table. The table is reset with each level (`0x4069f5`).
    - **Checked.** Under `tools/vmtrace.py --keys`, the original's table 0 after its input frame (`0x4040ff`) goes
      through the states the port gives: Space 1 then 2, its held time growing by dt; Left from both sets, by 2 dt;
      the frame after a key goes up, 0x80000000 with the held time 0. menucmp 0x24 10 / 10 and 0x02 134 / 134
      unchanged (0x1d's saved original already differed before the change); `--press` still steers LvlMenu from the
      language page to the main menu.
    - **Not ported.** What the game does with them: her walk, turn and jump, the tools, the camera's keys
      (INPUT.md §8); the pads.
65. ~~Her input in the game (Phase 5).~~ Done 2026-12-06 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §12):
    - **Decompiled.**
      - The gate (`0x47b9a0`): her steering reads the input only on the ground, not landing and not on a scripted
        walk; off, the flags and the state S`+0xc` are cleared.
      - The stick (`0x47a260`'s input branches): the half turn (S`+0x134`, then a wait of 1.25 × its clip's
        length), the Way's forward and back from the camera's direction, the stop, the facing to turn to S`+0x1c`,
        the angle π − atan2(x, y) about the camera's direction (`0x40f660`'s quaternion), the magnitude S`+0x114`,
        and off a Way the turn rate `0x47a020`.
      - The input ramp S`+0x58` (full 400, halved when hurried; up 0.25 s, down 0.1 s) and its states `0x47b460`
        (0 standing, 1 starting, 2 moving, 3 stopping), `0x47b070`'s facing hand-over, the velocity's input part.
      - The clip choice `0x47c710` in state 2: walk start 3 / 5, walk 4 / 6, run start 9, run 10 from a pace
        `+0x298` of 0.6, the half turn 15 / 16 / 18; `0x435c50` rescales a clip's speed keeping its phase; the
        gait `+0x7f4`.
      - The jump: state 0 `0x453370` presses action 6 into `0x44cc50`, not on levels 3 and 8; `0x454150` restarts
        the idle count on actions 0..3, 4 and 6.
    - **Ported.** `src/player.c` (`steer_input`, `move_states`, `quat_rotate`, `turn_rate`, `anim_rescale`, the
      ground's sub-state switch), `src/view.c` (the window's arrows and Space into `PlayerIn`, `--press S:KEY:D`
      held over a span, `--press-vm` counting from the level's VM time, the preroll's input frame before each tick).
    - **Tools.** `tools/vmtrace.py --keys-vm` counts the keys from the level's VM time; `tools/movecmp.py --keys`
      sends the same keys to both and logs the input's fields (INPUT lines).
    - **Checked.** Level_07 with right 3 s, left 2 s, Space: 1025 of 1251 ticks on the path; the ramp, the states,
      the half turn (0.1778 s, clip 1012, then 0.2222 s), the run and the jump as the original's. The rest come from
      the walls (instance 12's object walls at the foot of the fall, the landing pushed out). Without keys movecmp
      Level_01, Level_02 and Garden unchanged, MG_02 except S`+0x130` (`0x479b70` clears it), animcmp Level_02 14 / 15
      and blendcmp 7 / 8 unchanged.
    - **Not ported.** The pads' stick, the hurried walk's source, the tools' actions, the camera's keys.
66. ~~Tool 1 in use and the dream plant (Phase 5).~~ Done 2026-12-06 ([docs/TOOLS.md](TOOLS.md) §7):
    - **Decompiled.**
      - The tool switch `0x47dc90`: MG_02 and MG_04 force tool 3; otherwise, unless a use runs, on the Garden, while
        the HUD's tool picture changes or with fewer than two tools, actions 10 / 9 walk the order 1, 3, 2, 4 to the
        previous / next owned tool (`+0xbe1`, the idle time). Her hold `+0x278` counts down before it.
      - Tool 1's use `0x483a50`: the conditions (hold, `+0xbb0`, index 1, on the ground, gauge 0.25, no half turn),
        the probe `0x483940` every frame at her feet, 150 back, 150 on (the Way's point, the floor + 20, no room on
        an object's floor, more than 200 off, or in the walls at radius 150, 300 up), its answers written whatever
        they are; on action 4 the clip 29 (2.6667 s), the gauge −0.25, the hold, sounds `0x1b` / `0x66` / `0x65`;
        the plant 0.3 s in, 100 to the side of the Way's point, facing back along its tangent.
      - Type 60 (ctor `0x46c570`, list `0x559800`): 360's leaves, the pick `0x46c740`, the start `0x46c7c0`, the tick
        `0x46ca10` (states 1 grow, 2 hold or until its walls touch something, 3 fade, 4 outfit 2's; the leaves at
        the plant's markers through their soft presses; the outfit's mesh mask `+0x150`; outfit 4's bob).
      - The dynamic list `0x4eb1d4` (`0x402780`): the moving objects (`+8` bit 0x20) of the sectors seen from her
        feet + 71 that the floor and the walls test after their cells' refs; the plant's start sets the bit.
    - **Ported.** `src/tool.c` (`tool_switch`, `tool_use`), `src/plant.c`, `src/view.c` (the plant's tick, the
      probe, the leaves' frames, the draw's mesh mask, `dyn_list` with the plant alone on it, `--press use / next /
      prev`), `src/soft.c` (`soft_place`).
    - **Tools.** `tools/plantcmp.py`: USE, PLANTED, PLANT, PROBE, PRESS and PICK lines from the original's
      breakpoints, the same from `--view --anim-log`, compared.
    - **Checked.** Level_07: the switches at the same ticks; the uses at the same ticks with the same clip, gauge and
      hold; the probe within 0.12–0.3 (her feet); the starts, axes and states' times within a tick; the growth within
      0.0002 of the formula. A second use next to the first plant finds room 150 ahead in both (the walls hit plant
      46), and plant 46's state 2 ends when plant 47 appears (+5.01 / +5.02). The leaves are 5–13 off (state 1's last
      frame length). movecmp, toolcmp, animcmp and blendcmp give the same numbers as before.
    - **Not ported.** Tools 2..4 in use, the sparkle `0x493ce0`, kind 0's particles, outfit 4's ray, the rest of the
      dynamic list; type 320's swarm.
67. ~~Tool 2 in use, the StrawberryBox, and the ray (Phase 5).~~ Done 2026-12-06 ([docs/TOOLS.md](TOOLS.md) §8,
    [docs/RAY.md](RAY.md)):
    - **Decompiled.**
      - The ray `0x416410`: the world's half `0x4164f0` (the cells left by the nearest exit face over the faces found
        in the first cell, polygons stamped and unstamped when met past the cell's way out, the edge test `0x4177f0`,
        the links), the objects' slot `0x24` `0x439210` (the sphere for a uniform scale, the node's inverse
        `0x4a9e60`, the edges from vertex 0, "a inside" at 0) and the dynamic list; its globals and 16 callers.
      - Tool 2's use `0x483180`: the conditions, room at a lock or by the ray 100 ahead, the gauge, `+0xbd8` = 5, clip
        32, the hold, sounds `0x65` / `0x66`; the 5 s (the box out before fades over 3 s, then it grows 2 s at the lock
        or 100 ahead on the floor under the ceiling, u + 0.2 sin(12.56 u), rising 125 (1 − u²)); its end (her axes,
        scale 1, `0x45fd50`).
      - Message 333 (`+0xc10`); type 350, the box (init, reset, handler 330, the fall `0x45f990` with the ground test
        `0x4b7210` along (0, −1, 0)); type 150, the lock (list `0x559858`, radius 1000, message 365, `0x46d5e0`);
        `0x4b7210`'s ray and floor halves; `0x415f20`, the half-line ray.
      - Seen: tool 3's use `0x454fb0` (targets `+0xbe4`, a four-key sequence, HUD `0x48c3c0`..) and tool 4's
        `0x47fd30` (the butterfly of message 334, a ride `+0xbfc` 1..3).
    - **Ported.** `src/level/gel.c` (`gel_ray_world`), `src/view.c` (`inst_ray`, `ray_test`, `--ray-replay`; the box's
      use callbacks, the locks, messages 333, 330, 365, `box_tick`, the BOX log line; type 350 out of the fade tick),
      `src/tool.c` (`tool_box`; the switch waits for `+0xbd8`), `src/player.c` (`+0xbd8` at her start).
    - **Tools.** `tools/raycmp.py` (every ray of the original, cast again by the port); `tools/boxcmp.py` (BOX lines
      after the use, with keys).
    - **Checked.** raycmp: 20741 rays on Level_01, 03, 07 and Garden, all but 3 of the same type and object (those 3
      where Level_03's moving instance 1165 and Level_07's first frame stand), fractions within 0.00002 but on Level_03 (0.049).
      boxcmp Level_07: a use and a second one after a walk, the switch, the use, the fade, attach, fall and landing
      within a tick, the box within her feet's gap (1.1–1.6) and its scale within 0.016. movecmp, toolcmp, npccmp,
      plantcmp, animcmp and blendcmp give the same numbers as before.
    - **Not ported.** The seeds' flight (kind 2's `+0x28`), the lock's particles, the box's platform motion, slide
      along the Way and `0x43bc90`; her ground test still stands in for the ray; tools 3 and 4 in use.
68. ~~The D3D11 backend's last items and the remaining HLSL programs (Phase 5).~~ Done 2026-12-06
    ([docs/FORMAT_VSH.md](FORMAT_VSH.md) §6, §10, [docs/RENDER_STATES.md](RENDER_STATES.md) §4.3):
    - **Found.** `0x4274b0` draws only the inline toon (`[0x50aefc]`, stage 1 `MODULATE2X`, one `DrawPrimitive`); the
      outline pass is `0x426bc0`'s alone. FORMAT_VSH §6 said both drew it.
    - **Ported.** `src/shaders/game.hlsl`: `vs_straight`, `vs_lightsource`, `vs_toon`, `vs_outline` (the two inline
      programs read from the exe at `0x4ca778` / `0x4ca8c0`) and `ps_toon` (stage 1 `MODULATE`), SM 4.0 and SM 2.0; a
      node constant block (`c0..c20`, slot 2). `rhi.h`/`rhi_pipelines.h`: five `NODE_*` entries with the frame's
      default states, `RHI_LAYOUT_XYZ_N_C_T` built against `vs_lightsource`. `tools/rstates.py --check` maps the
      logger's programs 1, 2, 6, 7 to them. `render_d3d11.c`: `rhi_set_fullscreen` (exclusive, the output's desktop
      mode, taken again after Alt-Tab at most once a second, no `ALLOW_TEARING` while exclusive, windowed again
      before release); with `--debug` the info queue's warnings and errors go to stderr and the debugger (each id 3
      times, then counted) and a live-object report at exit. `--view --fullscreen` (F11 / Alt+Enter then toggle it).
    - **Tools.** `tools/vsout.c` (`build.bat vsout`): one compiled program on WARP, outputs by stream output.
      `tools/shadercmp.py`: the original's vs.1.1 (files and exe strings) in an interpreter against it.
    - **Checked.** shadercmp: all six programs, three constant sets of 2000 vertices each, within 1.2 float32 ulps
      of the terms' magnitude, `SkinnedCartoon`'s no-light case included; a wrong source fails. `rstates.py report
      --check` on the 16 logs: every draw has its entry. The debug layer: 0 warnings or errors on Level_01, Level_07
      (12 s, MSAA 4), Garden, MG_03, the menus and Level_02 in exclusive full screen (3440×1440, 4 s), no live
      objects but the device at exit.
    - **Not done.** The node programs on screen (no type-4/5 node drew in any scene probed); Alt-Tab out of and back
      into exclusive full screen was not tried by hand; SPIR-V and the other backends.
69. ~~The Vulkan backend and the SPIR-V programs (Phase 5).~~ Done 2026-12-07
    ([docs/RENDER_STATES.md](RENDER_STATES.md) §10):
    - **Backends side by side.** `src/render/rhi_backend.h`: each backend defines `RHI_IMPL(name)` and so builds
      `rhi.h`'s functions under its own names (`rhi_d3d11_draw`, `rhi_vk_draw`), ending with its `RhiOps` table;
      `rhi.c` keeps the public `rhi_*`: `rhi_create` tries D3D11 then Vulkan (or the one `RhiDesc.backend` names), the
      rest call the started one's table (one device at a time). `render_d3d11.c` is unchanged but for its first and
      last lines. `--view --renderer d3d11|vulkan|auto`.
    - **SPIR-V.** `game.hlsl` gets `[[vk::binding]]` under `__spirv__` only, so fxc's input is as before: set 0 = the
      three blocks (bindings 0..2) and the two samplers (3, 4), sets 1 and 2 = stage 0's and stage 1's texture.
      DXC's layout of the blocks is the D3D one (`Bones` at 272 = `c17`); locations follow declaration order on both
      sides. `tools/hlslc.c --spirv DXC` and `shaders.lst`'s 15 `*_6_0` lines; `build.bat` finds or fetches DXC.
    - **Declarations.** `src/render/vk_min.h`, written by `tools/vkhdr.py` from the Khronos headers (SDK 1.4.363):
      the 323 declarations `render_vk.c` names, and what they name, copied verbatim (`vulkan_core.h` itself pulls in
      the video headers and is 1.4 MB). No SDK is needed to build; every function is loaded at run time.
    - **The backend.** `src/render/render_vk.c` (RENDER_STATES.md §10): all 37 entries × 3 topologies × 2 kinds of
      target built at start (223 pipelines with the blit: 0.43 s cold, 0.38 s with `StrawberryRE.vkcache`, D3D11
      0.28 s), the D3D viewport flipped, two frames in flight, a 16 MB stream per frame (constants as dynamic uniform
      buffers, immediate vertices, picture updates), device-local buffers and textures through an upload command
      buffer, 64 MB memory blocks, deferred destruction, a borderless window for `rhi_set_fullscreen`, and `--debug`
      through `VK_LAYER_KHRONOS_validation`.
    - **Checked** (RTX 5070, NVIDIA 32.0.16.2140). `tools/backendcmp.py` (the same `--view --shot` through each
      backend, compared per pixel; new): Level_01, Level_07, Garden, MG_03 and LvlMenu at `--time 6` 0, 0, 2, 3 and
      0 pixels of 921600 past 2/255, Level_01's frame 2 none past 1; MSAA 4 on Level_07 and Garden 119 and 64 pixels
      (0.013 %, 0.007 %: edge samples). A boot video plays the right way up through `rhi_texture_update` (the frame
      differs between runs: the video runs on real time). The validation layer: 0 messages on all of them, and live
      through full screen → window (F11) → resize → minimize → restore → full screen → close; the debug layer the same
      on the D3D11 side. 7400 fps on D3D11 and 9900–10300 on Vulkan without vsync on Level_07.
    - **Not done.** A surface other than Win32 (the Linux build), an AMD or Intel GPU (D32S8 when there is no D24S8:
      written, not run), `VK_EXT_full_screen_exclusive`, the D3D9 backend.
70. ~~Tool 3 in use, the dream wand, and her press-collision events (Phase 5).~~ Done 2026-12-07
    ([docs/TOOLS.md](TOOLS.md) §9):
    - **The wand.** `src/wand.c`: the table `0x534d48` (`0x455b20` from messages 1110/1111, the NPCs' and type 326's
      inits; emptied by `0x455b10`), its tick `0x455ed0` (the replacement's growth, the converted object's fade, the
      spark's flight), the search `0x455c90`, the conversion `0x455de0`, and the use `0x454fb0`: the direct use (clip
      31, the spark at 1.1 s) or the four-key sequence through states 1..8 (`+0xcf0`: zooms through the fov, the keys
      from the outfit's set shuffled by rand(), the objects frozen in states 3..7). The switch waits for `+0xcf0`.
    - **The simple flag** is `0x456100` on the replacement, not the object (0x455b20's third argument): no replacement
      gives 0, plain instances' slot 8 (`0x472f20`) returns 0 and gives 1. The class words of types 0, 22, 27, 150 (1)
      and 20, 23, 170 (0) read from the original's table; Level_07 and Level_08 equal it entry by entry.
    - **Press-collision events.** The ground test `0x4b7210` presses, keeps or unpresses the VM collision
      `inst+0x84`[S`+0x44` + (flags >> 16)] of the press node she stands on (`0x449b70`, `0x449bb0`, `0x449bf0`; her
      `+0x54`). The loader keeps the collision ids after the volume ids. Level_07's press 12 now sends her big jump
      (message 338) at 7.42 s as in the original, and the paths stay together through both trampolines.
    - **Tools.** `tools/vmtrace.py` keeps the keyboard buffer once a key was given (writes all 256 bytes and DI_OK):
      a release used to leave the key down in the original. `tools/wandcmp.py` (WAND lines; TABLE lines of the
      original's table at 4 s; `--set-pos T:X,Y,Z` moves her feet `+0xc`/`+0x240` in both, `--view --set-pos` in the
      viewer). The viewer logs WANDADD, PCOL and SETPOS lines.
    - **Checked.** Level_07 with `--set-pos` beside the bush 1105 (direct use) and object 59 (the sequence): uses,
      states, keys given, conversion, fade, detach and growth within a tick or the original's frame-dt drift (≤ 0.03 s),
      scale within 0.025, fade within 0.03, fov within 1.95 (TOOLS.md §9.5). The convertibles are out of reach on foot
      there. movecmp Level_01, Level_02, MG_02, Garden as before (the viewer's POS lines byte-equal to the last build's
      on Level_01–04, 08, MG_02, Garden), Level_07 with keys 1031 of 1236 (1025 of 1251); toolcmp Level_02, 07, MG_02,
      Garden and plantcmp Level_07 as before; boxcmp Level_07 events within a tick, the box within 2.4 (her feet).
    - **Not done.** The wand's HUD and glows, her blend layer in a direct use (the spark's flight 0.022 s longer from
      the wand's tip), the key order (the shared rand() state), class words of other replacement types; tool 4.
71. ~~Tool 4 in use, the butterfly ride (Phase 5).~~ Done 2026-12-07 ([docs/TOOLS.md](TOOLS.md) §10):
    - **The ride.** `src/tool.c` `tool_ride` = `0x47fd30`: with tool 4, action 4 and the gauge × 6 above 1, the
      take-off (`+0xbfc` = 1, request 33 for 1.5 s, the hold and `+0x280`), the flight (2: request 46, `+0xc04` = the
      gauge × 6 as the gauge drains at 1/6 per s; action 4 or a low gauge leaves a quarter of clip 34), the landing
      (3: request 34, the butterfly fades out), then she drops from where she is. Message 334 gives the butterfly
      (every story level), MocapChb bound; it plays clip 1000 and follows her matrix in the flight (`0x452e13`),
      fading in to 0.75 and out at 0.5 per s.
    - **Her jumper in the flight** (`src/player.c`, PLAYER_MOVE.md §8.2): `+0xbfc` = 2 makes J`+0x44` 0 and the
      speed past the parabola 0 (she hovers), keeps her from landing, zeroes the fall and lets the jump button flap
      once t > 0.5; `0x44d080` starts it hovering, `0x44d030` drops her at the end; state 0 counts the button in the
      flight, runs her always forward (S`+0x12f`) and waits while `+0x280` runs. The switch waits for the ride;
      message 339 is ignored during it.
    - **Found.** Her update `0x451e10` writes her matrix `+0x34..+0x54` from a quaternion (`0x452b6c`..`0x452cb6`).
    - **Tools.** `tools/ridecmp.py` (RIDE lines; break at `0x47de67`).
    - **Checked.** Level_07: the take-off, flight, countdown, landing, its end and the butterfly attached/detached
      within 1–2 ticks (the original's frame dt); flaps at 7.01, 7.82, 9.01 and the use's cut at 10.50 in both; her
      feet within 27 in the flight (11 with flaps), the gauge within 0.002, the fade within 0.013. The viewer's other
      lines byte-equal to the last build's on Level_01–04, 08, MG_02, Garden and Level_07 (box, wand, plant keys).
    - **Not done.** The take-off's and the landing's particles (`0x49ba20`), tool 4's controller `+0xc78`, the ride's
      end when she is hurt (`0x480210` from `0x453c70`).
72. ~~Type 320's swarm, her catch mode and the hurt (Phase 5).~~ Done 2026-12-07 ([docs/TOOLS.md](TOOLS.md) §6;
    [docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §13):
    - **The swarm.** `src/swarm.c` = type 320: messages 1200 (the ctor), 415/416 (a bird or a bat listed, its mocap
      bound, detached), 417 (`0x45d430`: placed around her, clip 1000 looped, attached), 418 (`0x45d960`: they fly
      off), 419; the tick `0x45d190` after the objects' walk: the steering `0x45d610` (calls `0x4630b0`, wing sound,
      offsets around her feet, the yaw turned at dt × 4, 800 per s, the height following), state 1 for 2 s, state 2's
      hurt every 2 s without a catch in the last second and its blinking icon (sprite 0x50 above her), state 3 for
      3 s then stopped.
    - **Her catch mode** `+0xd18` (`src/player.c`): `0x454d10`, and `0x454d40` after the tools: action 2 catches one
      (sound 0x5e, request 49/50 and `+0xd1c`), the call 0x3c every 4.5–5.5 s; her input off during the catch's clip,
      no jump (nor during `+0x27c`), half speed, the tools' switch and uses blocked, clips 48/51/52/53.
    - **The hurt** `0x453c70` kind 0 (`src/view.c` `player_hurt`): its refusals, the push back for clip 28's length
      with request 28, 5 seeds off the count, the ride's end `0x480210`, the lock `+0x2f8`, tool 1's use cut, the
      sounds. **The push** S`+0xc0` (`0x479d10`, `0x47b350`, in the velocity `0x47b5c0`).
    - **Found.** Her physics hurts her on contact with an instance whose collision primitive has bit 8 (kind 2,
      `0x4793db`); Level_02's object 1393 is one.
    - **Tools.** `tools/swarmcmp.py` (SW lines; break at `0x452110`, `--set-pos`).
    - **Checked.** Level_02 with her feet set inside volume 484 at 5 s: 417, the states, her catch mode and the four
      hurts within a tick (the original's frame dt); with two catches (UP at 7.8 and 8.0) the catches, the dismissal,
      the end of her catch mode and the swarm's stop on the same ticks; the push and the lock equal, her feet 344
      back against 339. The viewer's other lines byte-equal to the last build's on Level_01–04, 08, MG_02, Garden and
      Level_07 (box, wand, plant keys).
    - **Not done.** The seeds' flight after the drop (`0x465630`, `0x465830`), the stars `0x48b690` and the rumble
      `0x454b80`, the contacts' kind 2 hurt.
73. ~~The seeds she drops and their flight (Phase 5).~~ Done 2026-12-07 ([docs/COLLECT.md](COLLECT.md) §3.1, §5):
    - **The drop** `0x465540` (from the hurt's `0x454cc0(5, 0)`, 85 above her feet): the nearest Way's point and
      direction (`0x46ec10`, its return not tested), the floor under that point (`0x4169e0`), then the last n seeds
      taken thrown from there with `+0x190` = i % 5 (the doc had i / 5: the `idiv`'s remainder is kept).
    - **The throw** `0x465630` (`src/collect.c` `seed_throw`): forward or back along the Way (`rand() % 2`), up by
      `rand() / 32767 x 4`, normalized, x 380; the bounce `+0x194` from its fall to that floor; re-celled, shown at once,
      on the dynamic list, `+0x17c` cleared (the doc said the flight set it), the sparkle's 3 rand().
    - **The flight** `0x465830` (`seed_fly`, from `src/view.c` `seed_tick`): the clock `+0x18c` (the fade from 1 s
      left, detached at 0), the fall at 900, the ray: stays, y turned over, a wall (|ny| < 0.3) turns it back, a floor
      gives the bounce; every fifth frame back on the Way and along it. Retaken from 0.5 s (`+0x18c` <= 4.5).
    - **Tools.** `tools/seedcmp.py` (SEED, SEEDFLY lines; breaks at `0x465540`, `0x465816`, `0x452110`); the viewer's
      `--give-seeds N` and `--seed-replay FILE` (tests).
    - **Checked.** Level_02, her feet in volume 484 at 5 s, 5 seeds: starts within 0.008, |v| 380 on the Way's line,
      the original's bounces equal the formula; with the original's speeds the tracks within a median of 2.7–4.4 and
      at most 20 (frame dt), the distances within 3.3, the fade from 4.02 / 4.01 s, the end at 5.00 s in both; seed
      738 taken again and dropped at 10.34 / 10.35 and 12.33 / 12.35 in both. The viewer's other lines byte-equal to
      the last build's on Level_01–04, 08, MG_02, Garden, Level_07 and the swarm's Level_02 run.
    - **Not done.** The mini-games' throw and flight (`0x465bd0`, `0x465dd0`), the long fall's drop (`0x451e10` →
      `0x454cc0`), the sparkles, the reset list.
74. ~~The contacts' hurt, kind 2 (Phase 5).~~ Done 2026-12-07 ([docs/TOOLS.md](TOOLS.md) §6.2, §6.3;
    [PLAYER_MOVE.md](PLAYER_MOVE.md) §13):
    - **The contacts.** An object's share of the wall test (`0x439950`) keeps {object, press node} in the 16-entry
      ring `[0x4efd80]+4` (`0x4a9b80`) for a node's first touching polygon and for a body inside the node, stamped
      with `0x4c613c`, which the sweep bumps at its start; `src/view.c` `contact_push`, `contact_first`/`contact_next`
      (`0x4a9a90`, `0x4a9ae0`: the newest first, one per object).
    - **The walk** `0x479324`..`0x47945c` (`player_contacts`, right after the sweep in `player_move`, with her feet
      `+0x240` set to the sweep's out as in the original): the first contact whose node has bit 8 ends it; type 325
      (class word 5 | 0x60) would be taken (`0x466b20`, not ported), any other hurts her with kind 2 unless the lock
      `+0x2f8` runs.
    - **Kind 2** in the hurt `0x453c70` (`player_hurt(w, kind, obj)`): as kind 0 but the push back along the Way
      (`+0x674` × −1 unless `+0x29f`), her facing negated off a Way. Found `+0xd2c` (`0x454e60`, type 26's
      `0x46e170`): with it running the hurting object is converted by the wand's table instead; not ported.
    - **Fixed.** Her steering turns her to the Way's tangent while a push runs (`0x47a703`); the port only did so with
      the stick, so after the swarm's first push her later pushes went the wrong way (−x instead of along the Way).
    - **Tools.** `tools/swarmcmp.py`: a breakpoint on `0x453c70` (HURT lines with kind and object, HURTDIR the push's
      direction `+0x70c`); the viewer's HURT lines carry kind, object and direction.
    - **Checked.** Level_02, her feet in volume 484 at 5 s: kind 2 by object 1393 at 8.91 / 8.92 with the same
      direction (−0.0308, 0, −0.9995), the four kind 0 hurts within the frame dt, all five directions along the Way
      (12.35 equal to 4 decimals, the others off by where she stands), her feet at rest within 1.4–6.4 after each
      push. The viewer's lines byte-equal to the last build's (but HURT) on Level_01–04, 08, MG_02, Garden, Level_07
      (with the wand's, ride's, box's and plant's keys) and the swarm's catch run.
    - **Not done.** Type 325's take (`0x466b20`), `+0xd2c`, the stars and the rumble.
75. ~~Type 325, the wade (Phase 5).~~ Done 2026-12-07 ([docs/TOOLS.md](TOOLS.md) §6.4; [PLAYER_MOVE.md](PLAYER_MOVE.md)
    §12.1):
    - **The object** (`src/view.c`): 20 instances on Level_01, 03, 05, 06. Its reset (slot 2 `0x466ae0`: mesh mask
      `+0x150` = 2, `+0x178` = `+0x17c` = 0, `+0x180` = 10), message 493 [obj, n] (`0x466c90`: the wade n s; 16 of
      them get 2), the take `0x466b20` from her contacts (her `+0xd30` = `+0x180`, the 171 rand() of the sparkles
      `0x490350` and the screen effect `0x495cf0`, not shown, `+0x17c` = `+0x180`, mask 4, sound 10, `+8` bit 0x40),
      its tick `0x466bd0` (the clock, and its return when out of view, 200 away and the clock out); `+0x174` from
      camera 0's holder (`sphere_seen`), as `--time` runs before any frame.
    - **Her wade** `+0xd30` (`src/player.c`): from her start 0, counted down after the catch (`0x4521e9`); half speed
      (`0x47b8c0`, which her update also runs before the tools, `0x4520ef`: `player_params`), no jump (`0x4533e2`),
      no fidget, and the clips 7, 8 and 19 in the clip choice `0x47c710`.
    - **Tools.** `tools/wadecmp.py` (WADE, HURT, WD, OB lines; breaks at `0x466b20`, `0x466ae0`, `0x453c70`,
      `0x452110`); the viewer's `--obj-dump` slot lines carry the instances' positions.
    - **Checked.** Level_03 760 at 5 s (2 s): the take, the halved speed, the end and the clips on the same ticks (the
      end 7.01 / 7.02); Level_05 710 at 17 s (10 s) with a 9 s walk: the wade's clips 1040/1041 on the same ticks, her
      feet within 1.7 (median 0.2), with a reversal within 2.4; `+0x174` set in both throughout. The viewer's other
      lines byte-equal to the last build's on Level_01–08, MG_02, Garden, Level_07 (plant, box, wand, ride keys) and
      the swarm's runs.
    - **Found.** The NPCs (types 100/101) hurt her with kind 0 on contact (`0x4629f0`, a slot at `0x4bd8d4`):
      Level_03's 405 and 408 at 18.86 s with her input on; not ported.
    - **Not done.** The sparkles and the screen effect; the return checked against the original.
76. ~~The NPCs' contact hurt (Phase 5).~~ Done 2026-12-07 ([docs/NPC.md](NPC.md) §5, §5.2; [TOOLS.md](TOOLS.md) §6.2):
    - **The test.** The NPC's step (`0x46257e`) runs slot 62 (`0x4629f0`) when its sphere, twice its radius `+0x1b0`,
      is in the camera's view (`0x423610`); slot 62 runs the cylinders' test `0x43c0e0` against each player: the
      NPC's `+0xc`, radius `+0x1b0` and height `+0x1a8` (25, 25), hers with her radius `+0x188` (50) and height
      `+0x190` × `+0x60` (170) × 0.8; touching in xz under the radii's sum and each base below the other's top. Then
      the hurt with kind 0 (her facing negated; the hit's direction from the NPC to her is not read).
    - **Ported** in `src/view.c`: `npc_contact` after the step of a shown NPC, behind `cam_sees` (the frustum part of
      `sphere_seen`, split out).
    - **Tools.** `tools/npchurtcmp.py` (NPCT, HURT, HP lines; `--track`: NT, HURTR and the port's test on the
      original's tests; breaks at `0x4629f0`, `0x453c70`, `0x452110`).
    - **Checked.** Level_03, her feet set on NPC 408's loop at 17 s: the original's hurt at 18.09 (64.2 apart, 67.9
      the tick before), its refused calls to 18.21; the port's test agrees with all 4775 of the original's tests. The
      viewer's hurt by 408 at 20.82 (push 0.4667, lock 0.5667 as the original's): its NPCs are out of phase, as the
      original steps only listed NPCs (NPC.md §7). The viewer's lines byte-equal to the last build's on Level_01–08,
      MG_02, Garden (30 s), the swarm's and the wade's runs and Level_07's ride, box, wand and plant keys.
    - **Not done.** The stars and the rumble; the NPCs' phase when unlisted.
77. ~~Tool 3's HUD (Phase 5).~~ Done 2026-12-07 ([docs/TOOLS.md](TOOLS.md) §9.4, §9.6):
    - **The pieces.** The use `0x454fb0` draws its states 2..8 through `0x48c340` .. `0x48d5d0`:
      - the camera cache `0x48c4a0` (tan(fov / 2), the screen's aspect, the outfit's index);
      - the ring `0x48c3c0`, as a 2D sprite or a quad 9000 ahead, between her screen point `0x48d060` and the centre,
        with its 1 s pulse;
      - the five spirals `0x48cfc0` → `0x48ca00` (39-quad strips 9500 ahead with sparks), with their sparkles
        `0x48d120` 9800 ahead;
      - the outfit's backdrop `0x48c340` 10000 ahead;
      - the additive flash `0x48c960`;
      - the keys' row `0x48d250` with the asked key's blink (`0x45da70`);
      - the reset `0x48d5d0`.

      The screen to world `0x48c5a0` uses the camera's eye and axes `0x55a0dc` / `0x55a0e8` / `0x55a0f4`.
    - **Ported.** `src/wandhud.c` (the tick builds the pieces in 640 × 480 and a depth) and `src/wand.c` (the calls in
      the use's order; `zoom` returns the fov it sets, for `0x48c4a0`). The sprite table's entries 40, 48–67, 78, 79
      and 81 are added (`src/hud.c`, `hud_sprite_rect`, `hud_sin_table`). In `src/view.c`:
      - `wand_hud_in` projects her point through camera 0's holder, as `--time` draws no frame;
      - `draw_wand_hud` draws the quads as EFFECT_BLEND before the models, farthest first;
      - `draw_2d` draws the 2D sprites;
      - `--wand-hud-replay` is a test that replays the original's game clock.
    - **Found.**
      - `0x55a0dc` is the unmirrored right (the view matrix's column 0 negated). Without that, the port drew the HUD
        mirrored.
      - The quads go into the renderer's list 4 (`[0x4efea8]+0x474`). `0x422e80` links an entry only when the next
        one is taken, so the newest (`[R+0x450]`) is pending when a tick ends. Reading only the list makes the
        backdrop look missing.
      - The original's game clock (`[0x50d174]+0x20`) leads the VM's time by 0.011–0.108 s, since it counts frames
        and the VM counts 100 Hz ticks. The spirals turn with it.
    - **Tools.** `tools/wandhudcmp.py` (breaks `0x457c10` filtered to the HUD's callers, and `0x47de59` reading list 4
      and the pending entry, turned back into 640 × 480 through the camera's globals). The viewer's WHG, WH3 and WH2
      lines. `tools/wandcmp.py` `run_original(..., extra)`.
    - **Checked.** Level_07, object 59's sequence (7.82 .. 14.97 s): 429 of the common ticks have the same state and
      pictures. With the original's clock replayed:
      - the backdrop matches exactly;
      - the 3D ring of states 3 and 7 is within 0.01, and the 2D ring within 0.81;
      - the keys have a median of 0 (1.3 at worst);
      - state 5's spirals, sparks and sparkles have a median of 0 and are within 1 for 99 %, with a worst case of one
        step of the angle table;
      - states 4, 6 and 8 and the flashes follow the original's frame-dt progress (ring within 19 and 53).

      The viewer's other lines are byte-equal to the last build's on Level_01–08, MG_02, Garden (30 s), and
      Level_07's wand runs (object 59, the bush 1105).
    - **Not done.**
      - The glows and sparks (`0x5cd0cc`, `0x48dfc0`, `0x48f6d0`).
      - Her blend layer in a direct use.
      - The pulse, slide and blink are timed by the frame's dt.
      - A live screenshot of the HUD. In a live `--view` run, the camera stays on the level's opening view after
        `--set-pos`, even with `--cam`, so the sequence never starts.
78. ~~The hurt's stars and rumble (Phase 5).~~ Done 2026-12-07 ([docs/PARTICLE.md](PARTICLE.md); [TOOLS.md](TOOLS.md)
    §6.2):
    - **The pool.** `[0x5cd0cc]` (`0x55a328`) holds four lists, T, B, V and M (0x58, 0x94, 0x90 and 0xa4 bytes). A
      dead entry is replaced by the last one (`0x48de70`). LoadLevel clears the lists (`0x48d610`).
    - **The walk.** `0x48d700` runs once a frame from `0x487a70` (Game::Frame `0x4032ef`, after the VM's tick), with
      the game's dt. Each live entry gets t = age / life, then its update; a B entry also gets a camera-facing quad
      (`0x485450`, `0x486c40`, by the camera's axes `0x55a0dc`, with four uv layouts) in the renderer's list `+0x38`
      (`0x486600`).
    - **The renderer's lists.** R`+0x464` + 4 k, 32 of them. The instance pass `0x425bd0` → `0x425c00` draws lists
      3..6, depth-sorted into 256 buckets (`0x4261b0`):
      - list 3: alpha only with z write, then blended;
      - list 4: blended, no z write (EFFECT_BLEND, as tool 3's HUD);
      - list 6: blended, z off;
      - list 5: added, ONE / ONE (EFFECT_ADD).
    - **The stars** `0x48b690(her feet + 85, her cameras)`. For each camera on: a glow (life 0.3, side t·175, alpha
      (1 − t)·128) and 8 stars (life 0.4, side 20..40, 4 rand() each). Each star's way out is k·45° ± 25 steps in the
      camera's plane. Its update `0x48b940` flies it out sin(t·128 steps)·150 and back, adds a streak from its start
      (`0x487330`: 10 wide, facing the eye, black to 0x1a, list 5), fades it from 255 and turns it half a circle,
      either way by rand().
    - **The rumble** `0x454b80` is slot 2 of the DirectInput pad (vtable `0x4bee94`). It is `0x484ec0`, a bare
      `ret 8`, so the PC has no rumble. Nothing to port.
    - **Ported.** `src/particle.c` (list B, the stars, their updates, the quad and the streak). In `src/view.c`:
      - `player_hurt` throws the stars by camera 0's axes from its holder (`cam0_axes`), in place of the 32 bare
        rand() it took;
      - `part_frame` runs in the tick where `0x4032ef` does;
      - `draw_particles` draws them after the models;
      - STARS and PART lines go to `--anim-log`.
    - **Tools.** `tools/partcmp.py` breaks at `0x48b690` and just after the walk (`0x487abf`: list B's stars). It reads
      only the first frame of a tick: the original draws more than one per 1/100 s.
    - **Checked.** Level_02, the swarm's run:
      - the five bursts are one tick apart in both, each 8 stars and a glow, seen for 0.40 s;
      - the ways out are within k·45° ± 17° in both, and camera 0's axes agree;
      - the viewer's updates on the original's 2461 lines give the centre within 0.023, the side within 0.013, and
        the alpha and turn within 1;
      - the viewer's other lines are byte-equal to the last build's on Level_01–08, MG_02, Garden (30 s), the swarm's
        run and the NPCs' hurt run;
      - a `--cam` screenshot shows the stars and their streaks.
    - **Not done.**
      - Lists T, V and M, and the pool's other users: tool 3's glows and sparks, the wade's sparkles, the seeds'
        sparkle, the tools' and the menus' particles.
      - Cameras 1..3.
79. ~~Tool 3's glows, spark and bursts (Phase 5).~~ Done 2026-12-07 ([docs/PARTICLE.md](PARTICLE.md) §5–7, §9;
    [TOOLS.md](TOOLS.md) §9.1, §9.6):
    - **The glow** `0x48dfc0`, at each dream entry's `+0x10`: one rand() at registration (its phase), two rings
      (images 44 and 45, list 5, turning opposite ways and pulsing by their clocks) and a disc (46, list 4) 50 toward
      the eye above the object, brightening toward 0.6 while she targets it, and for a simple object a swaying sign
      (112). Its tick `0x48e080` runs from the table's tick, which keeps an entry going for 200 frames after it was
      last posed (`0x455ede`; the doc's "5 frames" was wrong).
    - **The spark** `0x48e6c0`: a list T timer of life distance × 0.00125 (the flight) flying a corkscrew on an arc to
      the object, dropping sparkles (66) every 0.015 s and glows (15) every 0.05 s, each with a thrown-away rand().
    - **The bursts** `0x48f6d0` → `0x48eb30`: a direct use's 20 petals, alternately in list B (image 12) and list M
      (image 13, its own turning matrix, quad `0x485d50`), spiralling up and out and fading after 0.6; a simple
      object's 20 smoke of image 82 cut to her outfit's rect (uvs 6) and 20 added smoke (11), again 0.4 s later by a
      T timer. List M is ported (`0x48de20`, `0x4862f0`); the pool's draws skip while the sequence is frozen.
    - **Ported.** `src/particle.c` (lists T and M, the spark, the bursts, uvs 6), `src/wand.c` (the glow, `posed_at`,
      the spark's flight from the pool), `src/view.c` (the pool's host, the glows' quads sorted with the pool's,
      PARTT / PART / PARTM / GLOW / GLOWQ lines).
    - **Tools.** `tools/wandpartcmp.py --run bush|seq` (Level_07's two wand runs, with the glow's state, its quads
      from the renderer's lists and the pool's lists T, B, M just after the walk); `tools/partcmp.py` reads only the
      stars' PART lines.
    - **Checked.**
      - bush: glows within 0.04, the spark at 7.10 in both, 10 + 10 petals at 7.28 / 7.29 from the same point, the
        viewer's petals on the original's lines within 0.22 (B) and 0.15 (M);
      - seq: the glow within 0.015 over 851 ticks, ending at 15.42 in both, its quads within 0.77; the smoke at
        14.97 / 14.96 and 15.37 in both, sides within 0.006;
      - the registration's rand() changes only the viewer's rand()-driven lines (POS, CAM, NPC unchanged; Garden
        equal), and the sequence's keys are now drawn as the original's (1 0 1 0); without it the build is
        byte-equal to the last one's on Level_01–08, MG_02, Garden and the swarm's run.
    - **Not done.** List V; the box locks' glow; the wade's, seeds', tools' and menus' particles; her blend layer in
      a direct use.
80. ~~Her blend layer in tool 3's direct use (Phase 5).~~ Done 2026-12-07 ([docs/DIALOG.md](DIALOG.md) §3.2;
    [TOOLS.md](TOOLS.md) §9.2, §9.6; [FORMAT_INS.md](FORMAT_INS.md) §2.1):
    - **The layers.** The blender's 16 layers of 24 bytes at `+0x2c` (count `+0x1ac`): `0x4423c0` adds one,
      `0x442400` takes them all away; her `0x47dc90` clears them before the tools' uses each frame (`0x47de46`). In
      the pose `0x441f70`, a node with a track whose `N+0x1c` holds a layer's bit takes slerp(a1 at t1, a0 at t0,
      1 − w) and the lerp of the positions in place of its sample (the last such layer wins); its rotation counts as
      found and its position not, so the walk takes its offset from the parent. Then the usual blend.
    - **The direct use** (`0x455235`): while `+0xcf8` > 0, after its countdown, a layer {w 1, t0 0, t1 = the length
      of request 31 − `+0xcf8`, a0 = her `+0xd4`, a1 = 1016, bit 29}.
    - **The node mask `N+0x1c`.** Zeroed by the loader, then at run time the node's `N+0xc` ORed with those of its
      ancestors (read on Charlotte's 65 tracked nodes in the original: R_Shoulder's `0x20000000` puts bit 29 on her
      right arm and hand). Its setter was not found; the port computes it in the loader (`InsNode.mask`).
    - **Ported.** `src/level/ani.c` (`layer_node`, `ani_blend_layer`, `ani_blend_layers_clear`), `src/level/ins.c`
      (the mask), `src/wand.c` and `src/view.c` (`wh_layer`, the clear before the uses, the INFO lines' layer count).
    - **Tools.** `tools/wandcmp.py --tip`: TIP lines (the wand at her slot 4 `0x451a60`) and LAYER lines (`0x4423c0`'s
      records) in the original, compared with the viewer's TOOL and INFO lines.
    - **Checked.** Level_07's bush run: the layer from 7.00 to 8.19 in both; the wand at her hand within 1.91 (median
      0.94) in its first 0.2 s and 1.58 (median 0.08) after, where it was 17 off by median and 59 at worst; the
      spark's flight 0.1622 / 0.1596 (was 0.186), the petals at 7.28 / 7.26. The viewer's logs are byte-equal to the
      last build's on Level_01–08, MG_02, Garden and the sequence run; on the bush run they change from 7.00, and
      the shorter flight's fewer sparkles (rand()) change her fidget at 10.16.
81. ~~The mini-games' player and HUD (Phase 5).~~ Done 2026-12-08 ([docs/MINIGAME.md](MINIGAME.md); [HUD.md](HUD.md)
    §1, §7; [VM.md](VM.md) §6):
    - **The ride.** Message 335 [player, inst] puts her on the instance's trajectory (`+0xa78`, `0x47dea0`): point 3 +
      200 along it, speed 900, the level's side and height ranges and wall body, scale 0.1 / 0.2 / 1, the length
      `+0xb88` and the time `+0xb84`. Her update `0x451e10` then runs only `0x47e2f0`. That frame steps the hop
      (`0x47f7b0`; message 337 `0x47f750`). It sets the ring's alpha and centre (the fov 80 × boost) and moves the
      point by her facing × speed. The point snaps to the trajectory and then, in xz, to a 46-point Catmull-Rom curve
      about her segment, and she turns toward the curve by one 0.09 step (`0x47f430`). The hold `+0x278` and the time
      count down; the arrows ramp the side and height, the jump button the boost (1 .. 1.25, sounds 0x53 / 0x54). Her
      feet sit off the curve by the side and up by the height and the hop. The wall test `0x414e10` gives the crash
      (white flash, request 0x3d / 0x43 / 0x47, sounds), else the animation (0x38 .. 0x3c, 0x45, 0x46, 0x4c) and the
      side sounds' rand().
    - **Her facing.** `0x479b70` keeps only the facing's x and z. Her start `0x4513c0` runs after the init script's
      335, facing her along minus her `+0x40` axis (the ctor's `+0x414`) when no Way snaps her; the viewer's
      `player_begin` now starts from that, not from (0, 0, 0).
    - **The forks** (type 330, `0x45dad0`, `0x45db10`, `0x45ddb0`). 395 starts the choice: her speed to 400 over 1 s,
      the side picks the branch, the overlay `0x45de60`. 396 [fork, a, b] starts the way: her hold 3 s
      (`0x454b30(3)`), her side ± t × 400, the black fade `0x45e260`, and at 2 s her point at the branch's object.
      397 sets the picture.
    - **The HUD.** The ring `0x4908b0` (eight sprites 44, turning in 5 s, sized and coloured by the boost), the timer
      `0x458b30` (minutes:seconds, pulsing red under 15 s), the bar `0x47f9b0` with its marker, `0x4598f0`'s time-over
      text, the forks' overlay. These are sprites 44 and 68–77 of the table.
    - **The VarInterpolators.** Message 1100 [var, from, to, kind, n], sent or sent now (`0x44adcb` → `0x472ba0`): 64
      CCactusInterpolators that ramp a script variable, stepped each frame by `0x472ca0` (Game::Frame `0x4032c6`). The
      scripts drive the ride's speed with them.
    - **Ported.** `src/ride.c` / `ride.h` (new), `src/hud.c` (`ring`, `timer`, `hud_ride_draw`, `hud_fork_draw`),
      `src/camera.c` (`cam_interp_start`, `cam_interp_step`), `src/text.c` (`text_font_cell`), and `src/view.c` (the
      messages, the hosts, `ride_tick`, `vip_start`, the MG and FORK lines).
    - **Tools.** `tools/mgcmp.py`: a break on `0x47e2f0` logs the ride, her feet, facing and animation, the HUD's
      ring and the forks (list `0x55866c`) in the original, and compares them with the viewer's MG and FORK lines.
    - **Checked.** MG_01 for 30 s: the speeds within a tick, her point 33 ahead from the original's first frames,
      the time within 0.005. MG_01 with keys: side within 2.3, height within 3, boost within 0.0013, the same
      animations. MG_06 for 60 s: the first fork's states within 3 ticks, the time 161.892 / 161.941 at 50 s.
      MG_03 for 40 s: within 7 through the first stop and the restart, at most 68 later at speed 2000. MG_05 for 40 s:
      the stop, the restart and the turns, with the script about 10 ticks earlier in the viewer. The ring's centre
      differs where the camera does (kind 6 is not ported). The viewer's logs are byte-equal to the last build's on
      Level_01–08, MG_02 and Garden.
    - **Not done.** The mini-games' camera; the seeds dropped in a crash; MG_05's hit objects; the engine's, sides'
      and hits' sounds; the wake's particles; `0x451ce0`'s outfit sync.
82. ~~The camera's other motions and the forks' snaps (Phase 5).~~ Done 2026-12-08 ([docs/CAMERA.md](CAMERA.md) §3,
    §3.2–3.5, §6–9; [MINIGAME.md](MINIGAME.md) §3, §6, §7; [HUD.md](HUD.md)):
    - **The motions.** The manager's objects and updates (kind 1 `0x40e0d0` .. kind 10 `0x40ed60`, vtables
      `0x4bbd88` .. `0x4bbd6c`) and the messages' setters. The scripts send 522 (kind 3), 523 (kind 5) and 526
      (kind 6) of the unported ones; 524, 525 and 527 are never sent.
    - **Kind 3, the slide** (`0x410c70`, 522 [cam, inst, path, speed] → `0x40c510`): the eye moves in a straight line
      at the speed toward the path's point nearest the instance (`0x4402d0`), and aims again when it arrives.
    - **Kind 5, the rail** (`0x4108a0`, its point `0x410a90`; 523 [cam, inst, path, a, b] with c 0.5, 530 with c →
      `0x40c6e0`): the nearest point, pulled toward the instance by at most a in xz, set back b along its segment, at
      the path's height; a glide over c s when the segment changes.
    - **Kind 6, the circle** (`0x40fd00`, init `0x40fc70`; 526 [cam, inst] → `0x40c800` with dir = eye − vector):
      the angle turns toward the yaw of M+0x150 at g × M+0x170 (g the gap / π in 0.2 .. 1), the radius toward M+0x164
      at 450 per second, the eye at the raised vector + radius × (cos a, 0, sin a) tilted by M+0x168; the ray to the
      eye cuts the radius in the setter's pass. The feed (`0x44c202`) aims it each frame at the player's `+0x40`
      (minus her facing) at π a second, the radius by the level (MG_03 250, MG_05 810 at 200 up, else 300), and on
      MG_02 by the second stick (tilt 0.2 .. 0.7, `0x5349b8` within ±1.5, the look-at's offset (1 − tilt) × 350).
    - **The vector on a ride.** Her slot 4 (`0x451a66`) sets her `+0x2d0` to her trajectory point `+0xa80`, on MG_05
      with "decal Y target" (the tweak `0x4cd8c8`, −100).
    - **The forks' snaps.** 396 (`0x45e0c0`): kind 2 at the fork's `+0x170` = the eye `0x55a118` (rising by
      `+0x17c` = 0); the end of state 2 (`0x45dcc4`): `0x40c800` behind her again.
    - **Ported.** `src/camera.c` / `camera.h` (`CamSlide`, `CamRail`, `CamCircle`, `cam_hold`, `cam_circle`, the
      feed's kind 6 and MG_02 part, the host's `ray` and `path`), `src/ride.c` (the forks' camera events),
      `src/view.c` (`cam_ray`, `cam_path`, her ride point as `cam_target`, the second stick into the feed).
    - **Tools.** `tools/camcmp.py`'s CIR lines (kind 6's fields, her `+0x40` and facing in the original).
    - **Checked.** MG_01 40 s: the circle's angle 1.2015 / 1.2081 to 1.57109, radius 300, eye within 6–20 (her
      point's lead), forward median 0.015°. MG_06 60 s: the fork's hold within 0.66, kind 6 within 10–39. MG_03 40 s:
      kinds 3 and 6, eye median 10.3. MG_05 40 s (`--shift 0.09`): kind 3 within 1–8, kind 6's target y 298.885 in
      both; its first 0.5 s differ (526 in the init code, the angle from the previous level's eye). MG_02 60 s: kind
      5 exact from 31 s, kind 6 exact after 0.4 s; eye median 0.000 over 7,592 frames. mgcmp MG_01: the ring's
      largest gap 305.3 → 17.3 pixels. The viewer's logs are byte-equal to the last build's on Level_01–08 and Garden
      (60 s); MG_01 and MG_02 change in their CAM and CIR lines and the ring's centre.
    - **Not done.** The shake (`0x489570`, 540..542); kind 6's object pass-by and push (`0x40fcd0`, `0x415360`);
      kinds 4, 7, 8, 9; the second stick outside MG_02. Level_04, 05, 06 and 08 send their 522 / 523 later than
      the 60 s compared; those are not checked against the original yet.
83. ~~The seeds she drops in a mini-game crash (Phase 5).~~ Done 2026-12-08 ([docs/COLLECT.md](COLLECT.md) §3.2, §5;
    [MINIGAME.md](MINIGAME.md) §1.2, §6):
    - **The drop** `0x465b70(difficulty × 3 + 5, her feet, her axes +0x34)` from the crash (`0x47ef44`): the last n
      taken, the last first, each thrown by `0x465bd0`. The count drops by n.
    - **The throw** `0x465bd0`: four rand() / 32767. The speed is 500..600 (doubled on MG_05), along a × her `+0x34`
      + b × her `+0x40` with a in ±0.5 and b forward (−0.1 .. −0.5; on MG_05 backward, 0.8 .. 1), y = 1 .. 2, then
      normalized. Its position is not set: it is re-celled where she took it, shown at once, with the sparkle's 3
      rand().
    - **The flight** `0x465dd0`: the clock, fade and end as the hurt's seeds; vy −= 1000 dt; `+0xc` = the anchor's
      `+0xc` + v × (1 − left × 0.2) × 5. The anchor is `[0x50d110]`, the object the base tick `0x434950` last ran
      on, which is always her in the original's trace. The seeds are not retaken: their volumes hold her at once and
      the take refuses the 300 (left > 4.5).
    - **Ported.** `src/collect.c` (`seed_mg_throw`, `seed_mg_fly`) and `src/view.c` (`seeds_drop_mg` from the ride
      host's crash, `seed_mg_tick`, `--seed-replay` reading MGSEED lines too).
    - **Tools.** `tools/mgseedcmp.py`: MGDROP / MGSEED / MGFLY in both, and a replay run with the original's speeds.
    - **Checked.** MG_06 25 s: the same 5 seeds dropped at 18.87 / 18.86, feet within 0.34, axes within 0.0001,
      |v| 545..600 in both (the directions follow the CRT rand, which is not in step there). The anchor is her on
      every frame. With the original's speeds, both follow the closed form (within 0.28 / 0.05). The end is at
      23.87 / 23.85. The same five volumes are entered on the crash's frame and left at 19.43..19.48 /
      19.35..19.47. MG_05: backward throws at 1000..1200 in both; its drops differ with the ride (the viewer's extra
      crash at 23.88 s). The viewer's logs are byte-equal to the last build's on Level_01–08, MG_02 and Garden (60
      s); MG_01, 03, 05 and 06 change from their first crash.
    - **Not done.** The seeds' sparkle `0x495270` (its rand() is drawn); the wake's particles, whose rand() would put
      the throws' directions in step.
84. ~~The mini-games' wake and type 8's motes (Phase 5).~~ Done 2026-12-08 ([docs/PARTICLE.md](PARTICLE.md) §11;
    [MINIGAME.md](MINIGAME.md) §1.2, §6; [COLLECT.md](COLLECT.md) §5):
    - **The ride's vectors.** At `0x47f29b` the ride copies her new facing to `[0x559aa0]` and her point `+0xa80` to
      `[0x559ac0]`, on every mini-game.
    - **The wake** `0x49b930(her, facing × speed)`, MG_01 and MG_06. The clock `[0x5ceb30]` counts the game's dt. Her
      model's markers 0 and 1 (`0x4372c0(0, out, 0 / 1)`, else "No vector in the boat for the FX") go to `0x5ceb18` /
      `0x5ceb24`. Every 0.5 s, one billboard `0x49b7c0` is thrown from the point the toggle `[0x4d23d0]` picks (it
      starts at 1): life 1, image 8, list 4, rand() % 512. Its update `0x49b8b0` follows the static point
      + t × −200 × v̂ + (0, 100 t, 0), side (t + 0.25) × 64, alpha (1 − t) × 255.
    - **Type 8, the motes** (vtable `0x4be858`, ctor `0x46e420`: `+0x174` = `[0x559acc]`++; the dtor zeroes the
      count; slots 1 and 2 clear `+0x16c` and `+0x170`). Its slot 6 `0x46e980` runs every 0.25 s by the pool's dt:
      the phase += 0.1416, then rand() % 2 picks a mote `0x46e540` (images 4..6, list 4, 4 draws) or a glow
      `0x46e770` (image 7, list 5, 3 draws), life 7.5. Their updates `0x46e600` / `0x46e810`: the centre
      P + F × d, with d = (1 − age × 0.2) × 4000, + w × row 1 of `0x40f660`(sin a · F, cos a), with a = phase / 2 and
      w = (1 − u) × 525 + 700, u = 1 − d / 4000; the turn by dt × 250 / 125; the phase by dt × 0.31416. The mote's
      alpha is min(u × 383, 255) × 0.75 and the glow's grey min(u × 92, 92).
    - **Ported.** `src/ride.c` (`fx_dir`, `fx_pt`, the host's `wake`), `src/particle.c` (`part_wake`, `wake`,
      `part_mote_tick`, `mote`), `src/view.c` (`mh_wake` and `obj_marker_pt`, type 8 numbered by message 1200 and
      ticked after her update, the WAKE / MOTE / FX lines).
    - **Tools.** `tools/wakecmp.py` (WAKE, MOTE, FX and the particles' PART lines in both, their closed forms, the
      CRT's draws from holdrand `0x4d2470`); `tools/randcount.py` (the original's rand() callers on a level).
    - **Checked.** MG_01, 20 s: the boat's points from her `+0xc` within 2.1 (median 1.4), 39 wake spawns after the
      first in both (periods 50–51 / 51 ticks), the wake particles on the update within 0.014 / 0.007. MG_06, 20 s:
      the same six type 8 objects (slots 2–7, count 6); spawns every 25.7 / 25 ticks; all 274,686 / 294,750 particle
      lines on the update within 0.078 / 0.080, alpha within 1. The CRT's draws by 18 s: 1864 in the original, 1565
      in the viewer (83 before the motes). They cannot be in step, because the original spawns by its frame rate.
      The viewer's logs are byte-equal to the last build's on Level_01–08, MG_02 and Garden (60 s); MG_03 and MG_05
      differ only by the FX lines.
    - **Not done.** The seeds' sparkle and pickup burst (`0x495270`, `0x4954f0`), `0x494230`'s draws, tool 4's
      controller particles (`0x48b130`, `0x48b220`); the crash seeds' directions stay out of step.
85. ~~The mini-games' samples and MG_05's crash sounds (Phase 5).~~ Done 2026-12-08 ([docs/MINIGAME.md](MINIGAME.md)
    §1.2, §1.5, §6, §7; [SOUND.md](SOUND.md) §7):
    - **The table.** Message 1130 [sample, k] (`0x44b38a` → `0x4711d0`) sets entry k of `0x559df4` (20 entries, all
      −1 at the load: `0x4711b0` from `0x406a20`); `0x4711e0(k)` reads it. MG_05 sets 0..14, MG_01 and MG_06 15..18,
      Level_02 5..9, MG_02 19, all level sounds.
    - **The side sounds.** `0x45ef00(entry, 1, 1)`: on MG_05 entry rand() % 4 + 11 whatever it holds, on MG_01 and
      MG_06 entry rand() % 4 + 15 when it is set.
    - **MG_05's crash** (`0x47f01e`). The object `[0x4ec204]` names (the walls' last object hit; `0x414e10` does not
      clear it). `0x4353f0(out, mask, 2)` for masks 2, 4, 8: the first of its mesh nodes, then its marker nodes, whose
      N+0xc holds the mask (0, and its point; else −1). Flag 2: event 0x42 + rand() % 6 and entry 2; 4: the event and
      entry rand() % 2 + 3; 8: the event and entry 2 at 0.6; none: entry 10.
    - **Ported.** `src/ride.c` (the crash's branch, the side sounds through `sample` and `play`), `src/view.c` (the
      table and message 1130, `mh_sample`, `mh_play`, `mh_hit` on `wall_inst`, MGHIT / MGSMP lines).
    - **Tools.** `tools/mghitcmp.py` (breakpoints on the test's call and results and on `0x45ef00` from the ride).
    - **Checked.** MG_05, 40 s: the original crashes into slots 1013 (flag 8), 235 (flag 4) and 1017 (flag 8). The
      viewer crashes into 30 (flag 2) and 235 (flag 4, entry 3 on 26.60 / 26.88), its ride running ahead. Every
      slot's flag matches the .ins data. MG_01 with keys at 25..31 s: the side samples on the same ticks, the first
      three the same entries. MG_06 at 12..16 s: the same ticks, the entries by rand(). The samples play (no SMISS).
      The viewer's logs are byte-equal to the last build's on Level_01–08, MG_02 and Garden (60 s), and on MG_01, 03
      and 06 (40 s). MG_05 changes from its first crash: the sounds and their two rand() draws.
    - **Not done.** The engine's loop and pitch; the camera's shake; the Level_02 type of `0x466130` / `0x4661a0`,
      which plays entries 5..9.
86. ~~The mini-games' engine loop and pitch (Phase 5).~~ Done 2026-12-09 ([docs/MINIGAME.md](MINIGAME.md) §1.1, §1.2,
    §7; [SOUND.md](SOUND.md) §1.1):
    - **The loop.** The ride's start `0x47dea0` plays `0x45ef40(sample, volume × 0.01, pitch, −1)` on event 0x67
      (MG_03, 0.4), 0x50 (MG_05, 1) or 0x56 (MG_01, MG_06, 0.8) of the queue's table, into `+0xb68`; only the
      level's end stops it.
    - **The pitch.** Each frame `0x47e489`: a + (s / speed − 1) × b with s as forced (1 when the speed is not above
      0); (a, b) = (0.4, 0.6) on MG_03, (0.8, 1.6) on MG_01 / MG_06, (1, 1.5) on MG_05; through the manager's slot
      0x2c `0x42e8c0` → `0x42e090` (+0x50, +0x5c = fistp(rate × pitch), +0x34). `0x42ba60` → `0x42ef10` gives the
      channel that frequency every frame (the rate when it is 0 or above 8 × the rate).
    - **Ported.** `src/ride.c` (`engine`, the host's `loop` and `pitch`), `src/sound.c` (`snd_set_pitch`,
      `snd_event_volume`, `voice_rate`: the channel's rate set each tick), `src/view.c` (`mh_loop`, `mh_pitch`,
      MGLOOP / MGPITCH lines).
    - **Tools.** `tools/mghitcmp.py` also breaks on `0x45ef40` from the start and on `0x47e522`, and compares the
      pitch tick by tick.
    - **Checked** (30 s, the jump button held from 20 s). MG_01: the same loop (sample 88, 0.70, 0.8); the pitch equal
      on 2,932 of 2,933 ticks, the ramp to 1.2 on the same ticks; the one other is a one-frame dip both have, a
      tick apart. MG_06 the same. MG_03: sample 108 at 0.4, within 0.0009, up to 0.55. MG_05: sample 82 at 1, up
      to 1.375 in both, the boost and crash times off by the ride's known lead. The viewer's logs are byte-equal to
      the last build's on Level_01–08, MG_02 and Garden (60 s); on MG_01, 03, 05 and 06 (40 s) only the voices'
      numbers on the SPLAY lines move, the loop holding one.
    - **Not done.** The camera's shake; the seeds' sparkle and pickup burst.
87. ~~The camera's shake and the second stick on the follow camera (Phase 5).~~ Done 2026-12-08
    ([docs/CAMERA.md](CAMERA.md) §2, §3.6, §4.4, §7–§9; [PARTICLE.md](PARTICLE.md) §12; [MINIGAME.md](MINIGAME.md)
    §1.2; [INPUT.md](INPUT.md) §6, §8; [VM.md](VM.md) §6):
    - **The shake is the scripts' holder's**, not kind 9's object: `+0x162c` its length T, `+0x1630` its clock,
      `+0x1634` the step waiting, `+0x1638` its size A. `0x40e760`, from the holder's frame `0x40e3e0`, adds (0, y, 0)
      to the point the axes look at: y = sin(50 t) × d × (1 / (t + 1) − k) × A / (1 − k), k = 1 / (T + 1), d the
      distance from the eye to the look-at.
    - **Its starts.** `0x489570(cam, T, amp)` (A = amp × 0.0005): message 1058 [cam, n, amp] (`0x44b2f1`, T = n / 100;
      64 sends in Level_02, 04–07, MG_02 and MG_05) and MG_05's crash (0.5, 30). `0x489530` (A = amp × 0.05): message
      1057, never sent. Both first take a timer of the particle pool's list T (life T, update `0x4895d0`), which
      hands the pool's dt to the holder each frame (`0x40dbf0` → `0x40e750`).
    - **Messages 540..542** set, keep and put back kind 9's parameters (M+0x230: `0x413300`, `0x413280`,
      `0x4132c0`). No script sends them, and nothing selects kind 9.
    - **The stick.** The feed `0x44c5ba`: with its byte `+0x78` (1 from the level's start, message 1105 [0 / 1],
      134 sends), the second stick's y moves M+0x194 by y × dt × 2a between 1 and 2a, a = the follow's distance ×
      0.00125; else it drifts to 1 at a per second. The feed takes the manager of the holder the selector gives,
      the cinematic one's included. The half turn `S+0x134` was already ported; `0x453890` is her loss handler.
    - **Ported.** `src/camera.c` (`shake_step`, `cam_shake`, `cam_shake_step`, the feed's M+0x194 and holder, the
      SHK line), `src/particle.c` (`part_shake`, the host's `shake`), `src/view.c` (`shake_start`, messages 1057,
      1058 and 1105, `mh_shake`, `--press` `camup` / `camdown`, the SHAKE and STICK lines).
    - **Tools.** `tools/camcmp.py`: SHAKE (a breakpoint on `0x40e720`), SHK and STICK lines, the closed form's
      check, `--stick "T:Y:D"` (writes action 0x18 / 0x19 into the original's table at the feed's entry), `--keys`.
    - **Checked** (the original's / the viewer's times). Level_02: the shake at 2.48 / 2.40 s (0.25 s, A 0.005); the
      switch off until 3.69 / 3.61 s, M+0x194 then up to 2.5 and back at 1 at 7.18 s in both. Level_04: 1.10 / 1.01 s
      (1 s, 0.0075). Level_06: 12.18 / 12.02 and 15.19 / 15.02 s (2 s, 0.005). MG_05: 3.41 / 3.31 s (4 s, 0.0025),
      the crashes' at 22.88 / 23.88 and 26.89 / 26.60 s (0.5 s, 0.015). Level_07 with the stick: off 1 over
      3.00..6.48 s in both, up to 4.0, within 0.05. Both sides' forward axes are within 0.002° of the closed form in
      every frame of a shake. The viewer's logs are byte-equal to the last build's on Garden, Level_03, 05, 07, 08,
      MG_01–04 and MG_06 (60 s) apart from the new STICK line; Level_02, 04, 06 and MG_05 change in their shakes'
      CAM and PARTT lines (MG_05's ring too), Level_01 in 200 CAM lines after its cut-scene.
    - **Not done.** The scripts' holder after Level_01's cut-scene starts 2.6 s away from her (the original is at
      her at once; it was so before this step); kind 9 and 540..542; the feed's reset when she starts again.
88. ~~Her camera vector's place in the frame (Phase 5).~~ Done 2026-12-08 ([docs/CAMERA.md](CAMERA.md) §2, §7–§9;
    [TOOLS.md](TOOLS.md) §2; [MINIGAME.md](MINIGAME.md) §7):
    - **The order.** The players' update `0x4028b0` runs each player's `0x451e10` and `0x455ab0`, then slot 3 of
      each of her instances (`0x452ee0(i)`), then her slot 4 `0x451a60`, which sets her `+0x2d0`; the feed and the
      cameras (`0x4025d0`) come after it in the same frame. The objects' walk `0x402990` leaves the class words of
      kind 1 (slot 8, `+0x164`: her and her instances) out of its slots 3 and 4. So the cameras see her vector of
      this frame, not the last one's as steps 45 and 62 had it; the follow's lead, written into it, lasts until
      the next frame's slot 4.
    - **Ported.** `src/view.c`: `player_cam_target(w, now, set)` sets `cam_target` before `cam_feed` and `cam_tick`;
      `tool_tick_all` (the controllers, still at the tick's end) only takes her pose from it.
    - **Checked** (`tools/camcmp.py` on the same traces, the build before / after). Level_01, the 529 frames after
      the cut-scene (43.41 s in both): the eye and look-at glided in over 2.6 s from up to 1,967 away / eye within
      0.62, look-at within 0.001. Level_02: eye median 6.5 / 6.1, look-at 3.7 / 2.4. Level_07: 2.385 / 2.369. Garden:
      3.853 / 3.854. MG_03: eye median 10.3 / 6.3, max 119.6 / 100.2. MG_02: 0.000 in both. `tools/mgcmp.py`, the
      ring's centre on the screen over 40 s: MG_01 17.3 / 5.0 pixels, MG_06 17.3 / 5.0, MG_03 14.1 / 5.0. MG_01,
      MG_06 and MG_05's eye and look-at are a tick of her way further off (MG_06's eye median 10.2 / 25.2): her
      point's lead on the rides, which the late vector had hidden by a tick. The viewer's logs (60 s) change only
      in the CAM lines (every level but MG_04, whose log is byte-equal) and, on the rides, the CIR lines, the MG
      lines' ring and MG_05's SHK lines.
    - **Not done.** The controllers of her slot 4 run after the cameras in the viewer; the rides' lead from the
      original's first frames (MINIGAME.md §7).
89. ~~The pickups' sparkles and the take's burst (Phase 5).~~ Done 2026-12-09 ([docs/PARTICLE.md](PARTICLE.md) §10,
    §13; [COLLECT.md](COLLECT.md) §5):
    - **The sparkles** `0x495270(at, seed)` / `0x495bf0(at, pickup)`, thrown on the frame the sphere tick's `+0x174`
      becomes set (and for the seeds she drops). Each is three particles of list B: image 11 / 81, list 5, side 100,
      one rand() % 512 each, k = 0, 0xaa, 0x154. Their update `0x495350` / `0x495b20` holds the age at 0 and turns
      them at 400 steps a second, 35 / 55 out in the xz plane, about the seed's `+0xc` of the frame / about at. They
      are black in tool 3's sequence. Once `+0x174` is clear they fade over 0.3 s (`0x495430` / `0x495a70`).
    - **The glow** `0x495090` / `0x495860`: the pickup's two quads of the frame while `+0x174` is set (images 9 / 49
      and 47 / 48 / 55, grey or alpha fistp((1 − `+0x78`) × 255)).
    - **The take's burst** `0x4954f0(at, 0x1000b / 0x10051)`: ten particles, three rand() each (the turn, the speed
      1 + r × 0.5, the wait r × 0.3). After the wait, u = (age − wait) × 2.5: a ring of 110 that closes to 10 while
      it rises 100, turned by i × 1.3 − 4u × speed, grey (1 − u) × 128. At u ≥ 0.2 particle 0 starts the
      dashboard's particle (`0x494190` / `0x4943a0`, not ported).
    - **The frame's list.** The walk `0x402990` runs slot 6 only for the objects of the frame's list, in its order. A
      pickup off the list keeps `+0x174`, and its sparkles go on turning.
    - **Ported.** `src/particle.c` (`part_orbit`, `orbit`, `part_pickburst`, `pickburst`, `part_pick_glow`; the
      host's `obj_seen`, `frozen`, `launch`), `src/view.c` (`pick_fx_tick` over the frame's list, or every attached
      pickup before the first; `ph_launch`; the glow quads in `draw_particles`; the PSEEN, PORB, PBURST, DASH lines,
      and the PART lines of fn 10–12).
    - **Tools.** `tools/pickfxcmp.py`: PORB, PBURST and DASH at the original's throws and launch, and after its walk
      the PART lines of the five updates, the pool's dt, the eye, and the watched slots' `+0x174` and list (PSEEN,
      PLIST). `--set-pos` works in both.
    - **Checked.** Level_01, her feet on seed 2181 at 46 s: the same four throws at 46.00, the burst at 46.01 and
      launch kind 1 in both; the sparkles within 0.009 of the closed form, the bursts within 0.113 / 0.079, grey
      within 1. Level_02 at `seedcmp.py`'s place: the same 16 throws, energy pickup 1385's burst at 9.23 / 9.24 and its
      return at 13.23 / 13.24. The launch follows each run's wait (12–14 / 23–24 ticks). The intro's cinematic cut is
      9 ticks later in the original (12.13 / 12.04 s). The viewer's logs (60 s) are byte-equal to the last build's on
      all 15 levels apart from the PORB / PBURST lines' new `seed=`.
    - **Not done.** `--time` has no frame list, so its runs tick every attached pickup in slot order. The original
      throws in its list's order (2182, 2181, 1129, 1095 on Level_01), and its CRT stream is far ahead (12,232 / 862
      draws by 46 s). The glow quads are not checked against the original; the dashboard's particles are not ported.
90. ~~The frame's object list in `--time` runs (Phase 5).~~ Done 2026-12-09 ([docs/FORMAT_INS.md](FORMAT_INS.md),
    List; [NPC.md](NPC.md) §5, §7; [PARTICLE.md](PARTICLE.md) §13.5; [CAMERA.md](CAMERA.md) §2):
    - **The walk.** Every loop of `0x402990` walks the frame's list (`gel+0x44`), slot 6 included: slot 6 of each
      listed object, then slot 3 and slot 4 of those that passed the cull. CAMERA.md §2 and TOOLS.md §2 said slot 6
      ran for every object.
    - **The list's order.** `0x4147b0` puts each object at the head of `gel+0x44` (`0x41494c`), so the list is its
      walk backwards: the last pair's sector first. The viewer appended; it now reverses. Within a sector the order is
      the history of attaches: the loader's (file order, each at the head), message 1200's, and the relink
      `0x413ab0(+0x6c)` with which the clock `0x4438a0` ends for each object it poses, once a frame (the base cull
      poses inside the list's walk, the walk's slot 3 poses the rest that passed the cull). So the objects in view
      move to their sectors' heads, two seeds in view swap from frame to frame, and an object can change sector
      (Level_01's 1117). Not ported.
    - **Ported.** `src/view.c`: `tick_list`, the list of each `--time` tick (the preroll and `--anim-log`) from camera
      0's holder once it has a motion (else the free camera's eye; `--vis-pos`'s point with it), with slot 18 after
      it, and one before the NPCs' walk at time 0 (the "confirm" screen's last list); `obj_list` reversed; an NPC steps
      (slot 6) only while listed, or before the first list; `--list-log S[,S..]` writes the list as built at those
      ticks (OLIST, slot:sector).
    - **Tools.** `tools/pickfxcmp.py --list-at S[,S..]`: the original's whole list at its first walk from S (slot =
      `+4 & 0xffffff`, sector `+0x1c`), and the viewer's (`--list-log`).
    - **Checked.** Level_01 at 5 and 45.99 s: the same objects but for five the original makes at run time
      (1811, 2286, 2287, 2293, 2294; they are the `.ins` cameras, step 166), the sectors in the same order (before: reversed); within the
      sectors another order. `tools/shotcmp.py --view-only` on the ten saved shots: the same objects and cull as
      before, the sectors in the original's order on 9. The list at time 0 holds the six NPCs the original's first
      frame lists on Level_01 (1822, 1824, 1827, 1937, 1949, 1958) and the six birds on Level_07. Over 60 s the viewer
      steps no NPC on Garden, Level_02, 03 and 06, the two bats on Level_04, six on Level_07 and five on Level_08 (NPC.md
      §7's counts for the original); before, every attached one. Level_02's 14 throws at the teleport come in the
      original's order; Level_01's at 46.00 not (2181, 2182, 1095, 1129 against 2182, 2181, 1129, 1095), the sectors'
      own order. `tools/npccmp.py --view-only` gives the same as the last build on Level_07 and Level_04.
    - **The logs.** Against the last build (60 s): Garden and MG_04 byte-equal; the NPC lines drop from 48,064 to 6 on
      Level_01 (192,046 to 0 on Level_03); off-list NPCs stop their loops (SSTOP); MG_03 / MG_05 throw 148 / 208
      sparkles (174 / 369); the rest follows the CRT's draws.
    - **Not done.** Level_04's camera has no motion at the walk at time 0, so all 31 NPCs step there once. The order
      within a sector; the objects made at run time. The other ticks that the original runs for the listed objects
      only (the fades, the plants, the soft presses, the tools) still run for every attached one.
91. ~~The rides' first frames (Phase 5).~~ Done 2026-12-09 ([docs/VM.md](VM.md) §5; [MINIGAME.md](MINIGAME.md) §1,
    §7; [CAMERA.md](CAMERA.md) §2, §8; [PLAYER_MOVE.md](PLAYER_MOVE.md) §4):
    - **The first frame.** The original's first frame after the load is always 0.1 s (the dt cap): it walks the
      objects with the init's state, then the VM ticks at 0 and its time becomes 10. Times 1..9 never tick. The rides'
      logs show it: MG_01's frame at VM 0 has dt 0.1, the start's hold 0.5 and time 305.2, and 310 / 349 / 336 come
      at 10. The second frame (0.007 to 0.056 s under the debugger) is the machine's.
    - **Ported.** `src/view.c` `script_run`: ticks 1..9 walk without the VM; the tick at 0 runs at 10 (time 0 for the
      tick, 10 for the drain), then the tick at 10; the cameras run once in that frame (at 9, dt 0.09: the 2DCAMERA
      turns once a frame); type 200's slot 6 in that frame only for the listed objects (its list is the original's).
      The preroll without `--time` runs to 11 (the visibility pairs). Message 311 ends with `0x47f950` (the ride's
      point at the target) and resets her box (`+0xc10` slot 2).
    - **Checked** against the saved original traces, the last build (with `--shift 0.1` where the tools have it)
      against this one: MG_05's ride exact from 10 to 20.7 s, the restart at 20.70 s within 15 until 24 s (before: 353
      off); Level_02's walk lag −9 → +1 tick, Level_07's −10 → −1; camcmp on Level_02/04/06/07, MG_03/05 and a new
      Level_08 trace (eye median 0.11: the last build's kind-2 eye glided from (0, 0, 0)); blendcmp Level_02 −0.07..−0.09
      → +0.00..+0.02 s; voicecmp Level_02 −0.10 → ±0.01 s, Garden −0.18 → −0.09 s; dialcmp −0.18..−0.25 → −0.09..−0.16
      s (Garden, Level_06); npccmp Level_07 / 08 +0.09 s ahead → 0.00..0.01; toolcmp Level_07 her hand −4 → 0 ticks;
      facecmp's CSTM events within 0.02 s on Level_02, 04, 07, MG_02. All 15 levels run 60 s.
    - **Not done.** MG_01 and MG_06 keep the original's second frame (33 and 27 units of her point). On Level_04 the
      viewer's list at time 0 holds every NPC (NPC.md §7), so slot 35's face shuts in the first frame until 6.46 s;
      Level_08's slot 1838 fires a clip event at 0.05 s the original does not. MG_05's crash into slot 1013 at 22.7 s
      (an animated model 37) does not happen in the viewer. The rest of the first frame (her update, the rides, the
      NPCs) runs as nine ticks of 0.01 s, not one of 0.1 s.
92. ~~MG_05's moving obstacles (Phase 5).~~ Done 2026-12-09 ([docs/NPC.md](NPC.md) §5.3; [MINIGAME.md](MINIGAME.md) §7;
    [FORMAT_INS.md](FORMAT_INS.md) §10):
    - **The obstacle.** `tools/mghitcmp.py --obj 1013` in the original: slot 1013 (model 37, its one 7.5 s animation)
      has played it to its end by 22 s, and two press nodes stand on her line. 3 [1013, 0, 1, 150] starts it at 16.14
      s, sent when slot 431 enters volume 0x3000196. Slot 431 is a type-101 NPC that runs ahead of her with sub-id 48
      [1] (`+0x2fc`), and its volumes were not ported.
    - **The NPCs' volumes** (`0x4625b7` → `0x43ced0` → slot 19 `0x437df0`): the point 71 above the NPC, the `.gel`
      cell under it, that cell's `.col` refs, and the test of FORMAT_INS.md §10. It fires the volume events
      `0x449950` / `0x4499c0` / `0x449a20` at once, with the NPC's id. A hide skips it. The pickup classes (types 20,
      21, 23..26) have a stub slot 3, so slot 19 reads them with whatever matrices the frame's pool holds at their
      `+0x68`. Those are their own only when the player's query posed them in that frame (`tools/mghitcmp.py
      --npc-vol`: NVQ, NVT, NVM).
    - **The player's query** `0x43cf50` as the original asks it: the cell under her point, its `.col` refs, then the
      dynamic list, each object once. It used to test every instance.
    - **Ported.** `src/view.c`: `obj_volume`, `player_volumes`, `npc_volumes` (from `npc_tick`), `Obj.vstamp`,
      `World.vol_gen`; NVOL lines in `--anim-log`.
    - **Checked.** The NPCs' events against the original's `volenter` / `volleave`, one for one: MG_05 31 of 31 over
      40 s (−1..+2 ticks), Level_07 150 of 150 over 60 s (147 within 2 ticks), MG_02 11 of 11 (0..−4), Level_01 4 and
      Level_08 1 at time 0. MG_05's crashes are those of the original: slot 1013 flag 8 at 22.88 s, 235 at 26.88 /
      26.89, 1017 at 35.00 / 35.01. The shakes come at the same times (`tools/camcmp.py`), and so do the seeds she
      drops, with the same slots (`tools/mgseedcmp.py`). Level_07's 1108 and 1110 and MG_02's 160, 198, 199 and 205
      stop stepping after their volumes, as in the original (`tools/npccmp.py --view-only` Level_07: 6 of 6 within 1).
      MG_02's player events now match the original's. Against the last build, over 60 s, Garden, Level_02, 03, 06 and
      MG_04 are byte-equal. Level_04, 05, MG_01 change only in the order of volume events within a tick; MG_03 and
      MG_06 have entries one tick later, at the cell's edge, as the original's positions show.
    - **Not done.** Level_07's 1110 and MG_02's 160 walk 0.04..0.10 s ahead of the original, so their events do too.
      The original's stale matrices are not modelled: a pickup the player's query did not reach counts as outside.
93. ~~The order within a sector (Phase 5).~~ Done 2026-12-09 ([docs/FORMAT_INS.md](FORMAT_INS.md) §9, the sector
    lists' order; [NPC.md](NPC.md) §5.3; [VM.md](VM.md) §5; [CAMERA.md](CAMERA.md) §2; [PARTICLE.md](PARTICLE.md)
    §13):
    - **The relink.** The clock `0x4438a0` poses an object at most once a frame (`+0x64` against the frame count
      `[[0x50d174]]`, bumped by `0x402470`). Its tail `0x44449f` calls `0x413ab0(+0x6c)` unless `+8 & 0x20`: it
      detaches the object and attaches it at the head of the sector under its first top-level node (kind-0x80 nodes
      skipped). Slot 3 `0x434950` and the pickups' slot 20 `0x464f40` call it. The objects posed through slot 3 are the
      ones her query and the NPCs' slot 19 test, the base cull `0x435590` (always), the sphere cull `0x466430` (in view,
      with mesh or hull nodes) and the walk's second loop (`+8 & 0x80`). The stub slot 3 `0x402ff0` (types 20, 21,
      23..26) never poses. The list build `0x4147b0` gives bit-0x20 objects bit 0x80 without a cull.
    - **The frame's order.** `Game::Frame` `0x403000` builds the list (`0x4030f1` → `0x4026a0`) after the players'
      update (her query) and the cameras, and before the walk. The docs had it after the frame. Level_07 traced: each
      step re-cells its NPC (`0x4624eb`), and the drain's `0x481411` in the tick at 10 moves 1113 below 605, so the walk
      steps 613, 611, 605, 1113, 1110, 1108 from the next frame.
    - **Ported.** `src/view.c`: `obj_clock` (`Obj.pgen`, `World.pose_gen`), `obj_bit20`, the cull's clock in
      `obj_list` (the next object read before the cull, as `0x4147b0` does), `cull_view` (camera 0's view in `--time`
      ticks), `walk_pose`, the clock in `player_volumes` and `npc_volumes`; `class_tick` runs her first, then the
      listed objects in the list's order (`CT_HER`, `CT_WALK`, `CT_NPC`); a tick runs the dynamic list, her update,
      her query, the cameras (`cam_frame`), the list and the walk in that order. `anim_held` in `src/level/anim.c`
      draws an object already posed in the frame from its clock's last state.
    - **Checked** against the original: Level_01's four throws at 46.00 s in its order (2182, 2181, 1129, 1095); the
      NPCs' volume events on Level_07 at 0.10 and 3.38 s in its order; MG_03's first frame seeds 834, 835, 833, 832,
      831, 830 in its order; `tools/shotcmp.py --view-only` on the 10 saved shots, objects in another sector or floor
      group 49 → 38 (Garden 2 → 1, Level_01 28 → 27, Level_02 2 → 0, Level_03 8 → 6, Level_07 4 → 0, MG_05 1 → 0),
      the cull's agreement unchanged. The A/B of the compare tools against the last build: movement on 12 levels,
      cameras, tools, voices, wand and the rides unchanged; npccmp Level_04 0 of 2 → 3 of 5 within 1; soundcmp
      Level_01 67 → 68 of 90. The draws that follow the CRT's `rand()` move with the new order: MG_02's two blends at
      −0.01 s (were +0.00), one fidget −2.13 s (was −0.33), facecmp's counts, seedcmp Level_02 one tick longer.
    - **Not done.** Bit 0x20 is approximated by type, the classes' movers and her tools (from the original's
      `.insts`). The objects the cull relinks flip their sector's order every frame, so that order depends on how
      many frames the original draws. Level_01's slot 1494 now lands in another sector than the original's shot.
      Live mode builds its list in the draw. The original's stale matrices (the pickups' stub slot 3) are not
      modelled. MG_03's first frame (the split of ticks 1 and 9, the extra throws of 847..849, 990, 991) belongs to
      the rest of the first frame.
94. ~~The NPCs that walk ahead (Phase 5).~~ Done 2026-12-09 ([docs/NPC.md](NPC.md) §5.3, §7; [SOUND.md](SOUND.md) §5;
    [VM.md](VM.md) §5):
    - **Not the walk.** `tools/npccmp.py --every 0.01` on Level_07 (5 s) and MG_02 (30 s): every NPC within
      0.00..+0.01 s of the original but Level_07's 1110 (+0.06..+0.08 s) and MG_02's 199 (−0.02..−0.01 s); 160 has
      no lead in this run. `0x4805a0` checked against `follow` instruction by instruction. 1110 stands at its path's
      start at speed 0 until a thread sends 302 sub-ids 42 [2000] and 45 at 60; the original sent them at 66.
    - **The music's stall.** Every saved Level_07 trace (ten) has one frame of 0.065 to 0.11 s after the tick at 58
      or 59, and MG_02 and Level_08 one of 0.064 / 0.067 s there. Timed per call of App::Frame and Game::Frame
      (breakpoints after each call, a scratch probe on `tools/vmtrace.py`): all of it is in the sound step `0x402b50`,
      in the music director `0x456c30`, the start of the level's music stream (no `CreateFileA`: `mmio`). The VM's
      next tick then jumps (59 → 66, 60 → 70), so a thread that waits for a time in between wakes late. The viewer
      has no stall: 1110's lead is the original's.
    - **The director's start.** The music starts at 0.50 s of the VM's time on MG_01 but at 0.59 / 0.60 s on Level_01
      and Level_07 (soundcmp's traces). Traced (`0x456c30` with `App+0x5c`, `[0x55a110]`, `[0x50d174]+0x28` at
      `0x4021ce` and `0x402990`): every level but the Garden, MG_01 and MG_06 starts under page 0x20, whose first
      frame takes the load's 0.1 s into the game's clock; the game's dt is 0 while the page is up, and the frame
      that ticks the VM at 0 has the machine's dt (0.0071 s). The director counts from there, while the VM's time is
      already 10.
    - **Ported.** `World.page20` (the level select's and the saved level's (0, 0x20), App::NextLevel's page; the
      command line's level as `tools/vmtrace.py`'s warp starts it). In ticks 1..9 the director and the event queue
      do not run; after the tick at 0's drain they run once with that frame's dt (0.1 s, or 0.01 under page 0x20),
      before the tick at 10. Under page 0x20 the ambience (`0x45b9d0`, which reads the last frame's game dt) skips
      ticks 1..9.
    - **Checked** against the original: the music at 0.50 / 0.59 / 0.59 s on MG_01, Level_01 and Level_07 (were
      0.51 / 0.51 / 0.51; the original 0.50 / 0.59 / 0.60); the NPCs' first-frame sounds on Level_01 and Level_07
      at 0.10 s as in the original (were 0.01). soundcmp Level_01 68 of 90 and Level_07 159 of 197 as before. The
      viewer's logs (60 s) against the last build's on all 15 levels: only the music's start and the first
      frame's queued sounds (tick 1 → 10) and the channels after them change.
    - **Not done.** The rest of the first frame under page 0x20 (ROADMAP §7). The stall is not modelled.
95. ~~The rest of the first frame (Phase 5).~~ Done 2026-12-09 ([docs/VM.md](VM.md) §5, the page's frames):
    - **Traced.** A scratch probe on `tools/vmtrace.py` (breakpoints on Game::Frame `0x403000`, her update
      `0x451e10`, the sparkles' spawns, VM::Tick and `0x4032f4`) logs each frame's `App+0`, `App+0x190`, dt, the
      game's clock, the eye and her position on MG_03 and Level_07. Under page 0x20 Game::Frame runs every frame with
      bit 8, so `[0x545160]` is set and the game's dt is 0. The load's frame (0.1 s) is the only one that moves
      anything: the cameras take a place with dt 0 (Level_07's eye 922.23, 197.55, 970.18), the list is built from
      that eye and every sparkle of the first frame is thrown there (MG_03's 16 in the order 834 .. 841, 843 .. 845,
      992, 833 .. 830); on a ride the ride's frame `0x47e2f0` runs over its 0.1 s (her update calls it whatever the
      pause) and puts her on the rail. The page's later frames (240 to 300 under the tracer) move nothing. The
      frame that closes it (App+0 1, the machine's dt) is the first unpaused one: its cameras move (Level_07's eye to
      832.44), then the VM ticks at 0. The ride's frame is not called again before 10.
    - **Ported** (`src/view.c`, `script_run`). Under page 0x20 tick 1 is the load's frame, paused: the dynamic list,
      the ride's frame with dt 0.1 (`ride_tick` takes a dt), the cameras with dt 0 (`cam_frame`'s `paused`), the
      list, the pickups' sphere test and throws, the voice lines and the text box with dt 0. Ticks 2..8 run nothing.
      Tick 9 is the frame that closes the page: a whole tick with the cameras over 0.01 s and no ride frame.
    - **Checked** against the original: MG_03 throws the original's 16 in its order at tick 1 and none other (were 15
      at 1, five of them never thrown by the original, and six at 9); Level_07's eye at 1 and 9 is the original's of
      the load's frame and of the closing one (922.231 / 832.450). The compare tools on the saved originals against
      the last build: camcmp eye median Level_01 0.066 → 0.053, Level_02 6.04 → 5.76, Level_07 2.58 → 2.37, MG_05
      8.29 → 9.04 (over 5..10 s 5.2 → 2.0, over 10..20 s 7.3 → 9.0, the kind-3 motion's history while she stands);
      movecmp her feet at 10 the original's on Level_03 (y 2.02 off before); mgcmp MG_05 wait −0.10 at 10 as in the
      original and her facing at the original's 0.2403 / 0.4485 in the two frames after, the ride 5.8 .. 14 off
      over 1..5.5 s (9.6 .. 18); soundcmp Level_01 69 → 70 of 90, Level_07 159 → 162 of 197; toolcmp Level_07 the
      tool's track median 0.435 → 0.360, its axis 1.51 → 0.43 deg; facecmp's counts move with the CRT's draws
      (MG_02 33 of 33). The viewer's logs (60 s) are byte-equal to the last build's on the Garden, MG_01 and MG_06.
    - **Not done.** Her anim 1009 on MG_05's ride comes a tick late (1000 at 10). The kind-6 eye at MG_05's start
      is about 300 from the original's in both builds. The dialogs' tick and the HUD's under the page are not
      traced. The stall of the music's start is not modelled.
96. ~~MG_05's start (Phase 5).~~ Done 2026-12-09 ([docs/CAMERA.md](CAMERA.md) §3.4, §8;
    [PLAYER_MOVE.md](PLAYER_MOVE.md) §4):
    - **The kind-6 eye.** A breakpoint in 526's handler (`0x40d5fb`) on the original: the warp loads LvlMenu twice,
      then MG_05, whose init code sends 526 [0, player]. Every holder is reset by the load (kind 0, eye (0, 0, 0)), and
      her vector `+0x2d0` is the ctor's (`0x4506d0`: `+0x240` and `+0x2d0` = the instance's `+0xc`), her `.ins`
      position (−46.29, 411.0, −26.33), since her start runs after the init script. dir = −that gives the original's
      angle 0.51719. The viewer set `cam_target` only from her first slot 4, so dir was 0 and the angle π/2.
      Ported: `cam_target` = her `.ins` position at her creation.
    - **Her anim 1009.** Her start (`0x4513c0`, slot 2 `0x451680`, which the reset `0x450c40` calls after the init
      script) resets her controller (`+0x7dc`'s slot 6 at `0x45146f`). The viewer kept the creation's request 0 and
      the ride start's 0x44, and entry 0's priority (1100) beat the ride's 0x4c (1009, 1020) in the frame that closes
      page 0x20. Ported: `player_begin` empties her controller.
    - **Checked** against the saved originals: camcmp MG_05 over 0..0.49 s eye median 301.7 → 0.000 (max 17.1, the
      two sides' frames), the first eye the original's (−4617.067, 498.885, 2825.440); over 40 s the forward median
      0.112° → 0.062°, max 49.5° → 10.5°. MG_05's anim 1009 at 10 as in the original (REQ at tick 9, the closing
      frame). The viewer's logs (60 s) are byte-equal to the last build's on the Garden, Level_01..08, MG_02 and
      MG_04; MG_03's first request comes at 9 (56) instead of 0 then 56 at 10; on MG_01 and MG_06 her first request
      is the ride's 56 (sync) where it was 0, which moves the wake's first particles (45 lines, 0.02 .. 0.45 s;
      wakecmp, mgcmp, camcmp unchanged); MG_05 changes from the camera on. MG_05's rand() stream moved (her clips'
      events with the new requests): the crash's entry at 26.88 s is now 4 where the original has 3 (rand() % 2,
      which matched by chance), and the seeds' velocities there differ as before (the stream is not in step,
      MINIGAME.md §7).
    - **Not done.** The stall of the music's start is not modelled (ROADMAP §7).
97. ~~The original's stalls (Phase 5).~~ Done 2026-12-09 ([docs/VM.md](VM.md) §5, the stalls; [NPC.md](NPC.md) §7;
    [SOUND.md](SOUND.md) §5):
    - **Traced.** The wall clock of `vmtrace.py`'s TICK lines on Level_07: the tick at 58 at 13.196 s, the one at 59 at
      13.277 s, the one at 68 at 13.286 s. `Game::VMFrame` ends a frame (it ticks at the time the frame before set,
      then sets the time from this frame's clock), so the frame between the ticks T(i-1) and T(i) has the dt
      T(i+1) - T(i): the frame after 58 starts the music and lasts 0.08 s, the next one takes it as its dt (camcmp's
      eye moves 49 there, 6 in a frame; movecmp's walk 38) and ticks at 59, then 68. Every frame still has its tick:
      the scripts' 331 (her walk for one frame, sent from a volume test once a tick) moves her over the long dt.
      Skipping the ticks alone, with the viewer's 0.01 s frames in between, left her standing 0.08 s (camcmp
      Level_07 eye median 2.37 → 27.6), and so did a long frame placed after the tick at 59.
    - **Ported.** `tools/vmtrace.py` writes `# GAP A B` (the level's ticks at A, then B > A + 1, whatever
      `--quiet-ticks`). `StrawberryRE.exe --view --vm-gaps FILE` (`vm_gaps_load`, `vm_gap`, `vm_frame_dt`): the frame
      after the tick before A runs with dt (B - A) / 100 s, A + 1 .. B - 1 run nothing, a gap from 10 gives its dt to
      the frame after 10. The frame's steps take `World.fdt` instead of 0.01 (46 calls: the classes, her update and
      tools, the NPCs, the cameras, the particles, the HUD, the voice lines, the sounds); the animation events count
      frames (`World.nskip`). The compare tools that run the viewer over time (27: anim .. wandpart) take `--stalls`
      (`vmtrace.add_stalls_arg`, `stall_args`): the run's `# GAP` lines, or for an older trace its TICK lines and the
      tool's own log, where that logs every frame (gaps of at most 11 between 10 VM times on each side 6 of 10 seen).
    - **Checked.** Without `--vm-gaps` the viewer's 60 s logs are byte-equal to the last build's on all 15 levels. A
      live camcmp Level_07 (3 s) with its `# GAP` lines (10 → 15, 59 → 67, 71 → 76): the eye median over 0.59..0.80 s
      7.17 → 2.10, over 0.80..1.50 s 5.09 → 1.53, over 0.20..0.59 s 1.17 → 2.51 (the gap from 10), over 0.10..3.00 s
      3.20 → 2.47. A live npccmp Level_07 `--every 0.01` (4 s): 1110 +0.05..+0.06 → +0.00..+0.01 s; the others'
      largest gaps 0.10 → 0.37 at 0.15 and 0.59 s. The saved originals with `--stalls` against without: camcmp eye
      median Garden 3.85 → 1.31, MG_01 3.54 → 0.46, Level_07 2.37 → 2.09 (forward 0.016 → 0.006 deg), MG_06 25.16 →
      24.53, Level_02 5.76 → 6.30, MG_05 9.04 → 12.57; Level_06's shakes at 12.18 / 15.18 s (the original's 12.18 /
      15.19; were 12.11 / 15.11) and its kind-10 switch at 17.58 s (17.59; was 17.51); voicecmp Level_06 −0.08 → −0.01
      s, MG_02 −0.01..+0.01 → −0.01..+0.06 s; movecmp Garden 132 → 262 of 1971 ticks within 1 unit, MG_02 1686 → 1643;
      npccmp Level_07 1110 +0.09..+0.10 → +0.01 s. facecmp's check of the viewer's blinks assumes 0.01 s frames and
      flags the long ones.
    - **Not done.** The frame between the ticks at 0 and 10 is not the viewer's: on Level_02 her walk (331 from a
      volume test that the tick at 10 wakes with her `pvolin` of that frame) starts at 11 instead of 10, and with the
      run's gap 10 → 15 at 15 (camcmp's shake 2.49 → 2.53 s, the original's 2.48). The original's two frames at one
      VM time (the tracer's 0.005 s frames) are one tick in the viewer.
98. ~~The frame between the ticks at 0 and 10 (Phase 5).~~ Done 2026-12-10 ([docs/VM.md](VM.md) §5, the second frame):
    - **Traced.** A per-frame trace of the original on Level_02 and MG_01 (`tools/frametrace.py`, new:
      App::UpdateTime's dt and clock, App+0 and App+0x190 at `0x402562`, Game::Frame's entry, with `vmtrace`'s ticks):
      the frame that closes page 0x20 keeps its clock at the load's 0.1 s (bit 8 still set at its UpdateTime), ticks
      at 0 and sets 10; the second frame lasts the machine's 0.00687 s, runs her volume query (`EV pvolin`), ticks at
      10 (the threads behind `DELAY 1`) and sets 10 again; the frame after it ticks at 10 once more. On MG_01 (no
      page) the load frame ticks at 0 and the second frame lasts 0.046 s under the tracer, ticks at 10 and sets 14.
      The 108 saved traces have two shapes after the tick at 0: the VM ticks twice at 10, the frame after the second
      one carrying the jump (Level_02's camera run: 0, 10, 10, 15), or the second frame is itself the tracer's long
      one (MG_01: 0, 10, 14; Level_08's walk: 0, 10, 11).
    - **Ported.** `game_frame` (the tick's `Game::Frame`, split out of `script_run`) runs the second frame after the
      tick at 0 and the load frame's sound step: her update and volume query, the cameras, the list, the walk, the
      classes, the director. Its dt (`vm_frame_x_dt`): 0.007 s when the original ticked twice at 10 (`--vm-gaps`' `10
      10`, `tools/vmtrace.py` `twice_at_10` from the trace's TICK lines and frame counts; the frame after the tick at
      10 then carries a gap from 10, as before), else the jump from 10 its own tick sets (0.01 s without `--vm-gaps`).
      Its clock is a quarter tick before 10 (`frame_now`), so a blend started in it is not taken for one started in
      the next frame, and it counts as a frame of its own in the animation events (`nskip`). It ticks the faces of its
      list's friends only, as the load frame does (`frame_x`). Her clock now poses her every frame: on Level_02 (no
      camera mark, no tool before 10) her walk's blend at 10 started from the blend slot's identity and put her tools
      20 units off.
    - **Checked** against the saved originals (the compare tools, `--view-only`), the last build against this one,
      without and with `--stalls`: Level_02 her walk requested at 10 (was 11; the original's PBLEND 1000 → 1004 at
      0.10), blendcmp Level_02 +0.01 / +0.04..+0.05 → +0.00..+0.01 / +0.00..+0.04 s, the shake at 2.48 s (the
      original's; was 2.49 / 2.53), camcmp Level_02 eye median 5.76 → 5.61 / 6.30 → 5.31, pickfxcmp Level_02's sparkle
      at the original's tick (1 / 4 ticks off before); movecmp Level_08 280 → 967 of 967 ticks within 1 unit, with
      `--stalls` Level_03 358 → 416 of 580 and MG_02 1643 → 1686 of 1968; toolcmp Level_08 track median 0.66 → 0.29 /
      0.10, Level_02 0.95 → 1.86 / 3.47 → 2.14; with `--stalls` camcmp MG_06 eye median 24.53 → 13.56, MG_01 0.457 →
      0.429, mgcmp's largest point gap MG_06 567 → 111 and MG_01 90 → 62, animcmp Level_07 15 of 16 → 15 of 15
      requests aligned (picks 7 → 6, the original's), soundcmp Level_07 160 → 162 of 197. Worse: the music starts a
      tick earlier on every level (MG_01, the Garden, MG_06 0.49 s, the original's 0.50; Level_01 and Level_07 0.58,
      the original's 0.59 and 0.60), Level_03's blends from 0.77 s 0.01 s earlier (-0.02..-0.01), camcmp MG_05 9.04 →
      9.60 / 12.57 → 13.13, Level_07 2.37 → 2.40 / 2.09 → 2.11; MG_02's blinks moved with the rand() draws of the
      extra frame (facecmp 33 → 35 face sets).
    - **Not done.** The music's start and Level_03's blends: with the second frame the director's sum of dt is the
      original's clock in the usual shape (0, 10, 11), so the tick left looks like the viewer's labels of the frames
      after it, not their dt (ROADMAP §7). The wake's particles on MG_01 and MG_06 log NaN positions (`WAKE` p0/p1,
      `PART`), already in the last build's logs.
99. ~~The wake's NaN and MG_05's camera (Phase 5).~~ Done 2026-12-10 ([docs/FORMAT_INS.md](FORMAT_INS.md), the
    clock; [MINIGAME.md](MINIGAME.md) §5, MG_05's stop; [VM.md](VM.md) §5, the frames' labels):
    - **The NaN.** Her pose on MG_01 and MG_06 went NaN at 0.43 s: her ride clip (1000, looped, speed 1) was started
      at 0.01 in the load frame's walk and clocked at 0, so its phase was below 0, and the clock's wrap, which adds
      the whole passes to the start for a phase below 0 as for one above 1 (right for a backward clip only), moved the
      start further ahead on each frame until it was infinite at 0.42 s. The original guards it before the phase
      (`0x443986`): a running clip whose start is later than the clock (`[0x50d174]+0x20`) starts a frame's dt
      (`+0x28`) before it. Ported: `anim_clock` takes the frame's dt and does the same.
    - **Checked.** The 60 s logs of the other 13 levels are byte-equal to the last build's; MG_01 and MG_06 change
      only in their WAKE and PART lines and, on MG_06, in the two crashes she no longer has: mgseedcmp's drops on
      MG_06 are the original's three (1887, 2489, 3083; the viewer a tick earlier), where the last build had two more
      at 20.93 and 22.99 s. tools/wakecmp.py, which stopped on the NaN, runs again: her markers' points from her
      `+0xc` within a median 2.0 / 1.6 (worst 3.1) of the original's on MG_01 and 2.0 / 1.6 on MG_06 (worst 10 with
      `--stalls`). The other compare tools' numbers are unchanged.
    - **MG_05's camera** (ROADMAP §7 item 1, eye median 13.1 with `--stalls`, 9.6 without). Not the slide: from 10 s
      its eye stands at her point on its path, and she stops 13.1 further along the rail than in the original's run
      (20.9 in mgcmp's run of the original, whose own stop is 7.3 from the camera run's). Her ramp to 0 starts from
      volume 609 (SENDNOW 1100, then 336 every tick), so the stop depends on the frames' length at the crossing and
      along the two-frame chain to the ride: about 15 units at 0.01 against 0.007 s. Not ported (the original's frames
      between the ticks).
    - **The frames' labels.** `tools/framelabels.py` (new) fits the original's rule on the MG lines' dt: a frame's
      VM time is floor(100 × the clock at its start), on four rides within 2e-4 s. The viewer's frames fit it too
      without `--stalls`; at a gap its long frame is labelled A − 1 where the original's is A (the same frame between
      the ticks at A − 1 and A). Tried and left out: the long frame after the tick at A (the rides' labels right,
      mgcmp's largest gap MG_01 62 → 26, MG_06 111 → 22, but the ticks wrong: camcmp Garden 1.31 → 5.16, MG_01 0.43 →
      1.55, animcmp Level_07 17 → 28), and a second frame of 0.007 s by default (Level_03's walk 61.6 → 71.7 %,
      Level_08's 100 → 29 %, the music's start unchanged on Level_01 and a tick earlier on MG_01).
100. ~~The music's start (Phase 5).~~ Done 2026-12-10 ([docs/SOUND.md](SOUND.md) §5, the sound step's time;
    [VM.md](VM.md) §5):
    - **Traced.** `tools/frametrace.py` logs the director's tick (`0x456c30`: `App+0x60`, `[0x55a110]`, the VM's
      time) and the music's play (`0x42d300`) per frame; run on Level_01, MG_01 and Level_07. Game::Frame runs the
      sound step `0x402b50` after its VMFrame ticked and set the next tick's time (`DIR vm=58` after `TICK 57`), with
      the frame's own dt. It counts MG_01's load frame (0.1 s), or the page's closing frame (0.0069 / 0.0068 s, not
      in the clock), and every frame after; the music at 50, 59 and 60, the original's soundcmp runs' times.
    - **Not the count.** The viewer's director had the original's count (float32: it fires in its frames 49 and 58)
      but logged its frame's own time, where the original's carries the next tick's; the same for every queued event
      the step plays (the original's queue at 224, play at 225; the viewer's both at 238).
    - **Ported.** `game_frame` runs the sound step with the sound's time at the next tick's (`vm_next_tick`; the
      second frame's 10, or its jump with `--vm-gaps` when the VM ticked once at 10), and `script_run` the drain after
      each tick. Tried and left out: the VM's own time at the next tick's in the drain (as at 0): camcmp Level_01's
      eye median 0.053 → 0.283, soundcmp Level_01 worse.
    - **Checked.** soundcmp: the music at 0.59 s on Level_01 (was 0.58; the original 0.59) and 0.59 on Level_07 (was
      0.58; the original's 0.60 is its frames' jitter at the crossing), MG_01 0.50 in the 60 s log (was 0.49); exact
      matches Level_01 26 → 32 (her first voice line's six lines at 0.11 s), Level_07 19 → 20; the same with
      `--stalls`. The 60 s logs of all 15 levels differ from the last build's in their sound lines only; the other 26
      compare tools' numbers are unchanged.
    - **Not done.** Level_03's blends (her cycle shorter by 0.01 to 0.02 s) and Level_07's event 33 a tick late
      (ROADMAP §7).
101. ~~The original's frames (Phase 5).~~ Done 2026-12-11 ([docs/VM.md](VM.md) §5, the original's frames;
    [MINIGAME.md](MINIGAME.md) §5; [PLAYER_MOVE.md](PLAYER_MOVE.md) §6; [SOFT_PRESS.md](SOFT_PRESS.md) §4):
    - **Traced.** `tools/vmtrace.py` logs `# F T dt C` at every tick: the clock object `[0x50d174]`'s `+0x28` (the
      frame's own dt) and `+0x20` (the clock after it). On a fresh Level_03 run, 3,189 of 3,190 frames' labels are
      floor(100 × the clock at its start). mgcmp's MG lines carry the frame's own dt (their labels fit the sum of the dts before),
      and movecmp's POS lines carry the frame before's (`[0x55a110]`), so frame k takes line k + 1's.
    - **Ported.** `--vm-frames FILE` (`vm_frames_load`, `vf_skip`) runs the original's frames, each with its own dt
      under its label, after the tick that ended the frame before. Under page 0x20, the first is the frame that closes
      the page: her update does not move her in it, and the soft presses do not tick (`frame_p`). The compare tools
      take `--frames` (`vmtrace.frame_args`, `level_frames`, `log_frames`). Without the flag, the 60 s logs of all 15
      levels are byte-equal to the last build's.
    - **Checked** with `--frames`:
      - movecmp: her path within 0.02 on Level_01, 02, 04, 06, 07 and 08. Level_07 has 123 → 925 of 925 ticks on it,
        MG_02 1,686 → 1,968 of 1,968, the Garden 132 → 770 of 1,971.
      - mgcmp, largest point gap: MG_01 54 → 1.3, MG_03 68 → 0.7, MG_06 572 → 1.5, MG_05 382 → 1.4 (her stop, ROADMAP
        step 3).
      - A live camcmp MG_05 over 20 s: eye median 4.10 → 2.48, look-at 10.0 → 1.90.
      - blendcmp Level_03: her cycle −0.01 s (was −0.02); the last two blends exact.
    - **Tried and left out.** Pairing the frames by label (`--vm-frames-label`). The closing page frame's rule without
      the replay: Level_08's path fell from 100 to 29 %.
    - **Not done.** Level_03's soft-press launch heights and its bumper at 2.22 s, and the Garden's turn at 1.52 s.
      Fresh `# F` runs for the per-tick tools (ROADMAP §7).
102. ~~Level_03 under the original's frames (Phase 5).~~ Done 2026-12-11 ([docs/SOFT_PRESS.md](SOFT_PRESS.md) §4–6;
    [PLAYER_MOVE.md](PLAYER_MOVE.md) §7.2, §8.1, §8.3; [VM.md](VM.md) §5; [FORMAT_INS.md](FORMAT_INS.md) §3):
    - **Traced.** movecmp logs the presses' B`+0x24` (SOFT `acc=`), the frames' dt at full precision (POS, vmtrace's
      `# F`), her contact record (ON: `+0x31c`, `+0x320`, `+0x32c`), with `--soft N,..` the given presses from the
      start, and the x87 control word (FPU). Three Level_03 runs of the original: the saved one and two fresh ones.
    - **Found.**
      - The presses' first tick is in the frame that closes page 0x20, with its dt (B`+0x24` = 0.0070425 at the next
        frame). The viewer ticked them in tick 9 with 0.01 s instead, so every press stepped about 0.003 s early.
      - A scripted jump's first step takes the dt of the frame that the tick ends (her `+0x3ec`), not 0.01.
      - The platform motion (`0x4b6ef0`, `0x4b6ac0`) carries her down a press that sinks 2.53 in one step, past the
        ground test's 2.2.
      - Her physics runs during the bumper's flight, and its ground test lifts her weight off the press.
      - The presses tick only on the frame's list, past its cull.
      - The x87 runs at 24-bit precision (control word 0x007f: Direct3D's, the device created with flags 0x44), not
        53. LoadIns's rotation (`0x41e04a`) gives exact right angles only at 24 bits.
    - **Ported.** `frame_p` ticks the presses and tick 9 does not (with `--vm-frames` under the page). Message 338
      passes `w->fdt`. `plat_store` / `plat_motion` / `mat34_inverse_x87` (in floats). Her physics after
      `player_fly`, with no step and her pace from where the flight put her. `soft_tick_all` checks `Obj.stamp` and
      `Obj.drawn`. `instance_rows` follows `0x41e04a` in floats. `--soft-log` (a test).
    - **Checked**, with `--frames`:
      - Level_03: her path within 0.08 at every tick (580 of 580; 415 before), and 575 / 576 of 576 on the fresh
        runs. B`+0x24` is the original's to 7 digits in every frame, and the four presses are within 0.01 to 0.17
        (1162 was 2.15, 1165 28.7).
      - Level_02 and Level_04 at 100 % (largest height gap 1.50 → 0.55 and 0.09).
      - The other levels and the rides unchanged. blendcmp Level_03: 11 of 12 the same (10), the bumper's blends
        at 2.22 s exact.

      Without the flag, the compare tools are unchanged but for Level_03:
      - with `--stalls`, faces 0.52 → 0.05, voices 3.05 → 0.13 s, tools 0.98 → 0.55, path 71.7 → 64.8 %;
      - its jumps' launch heights depend on the presses' 0.02 s steps, which the viewer's 0.01 s frames place
        elsewhere.

      Her start on Level_01 now holds at −366.346 as in the original; with the platform motion and the old rotation
      it walked 0.13 in 60 s. All 15 levels run 60 s.
    - **Not done.** The port's double intermediates where the original rounds every operation to a float. Level_03's
      landing blends 0.01 to 0.03 s early (ROADMAP §7).
103. ~~The soft presses in float (Phase 5).~~ Done 2026-12-11 ([docs/SOFT_PRESS.md](SOFT_PRESS.md) §2, §6):
    - **Traced.** movecmp `--soft N,..` also writes SOFTX lines each frame: B`+0x28..+0x54` (W), node 0's points, the
      matrix and B`+0xb4`, all at full precision. The viewer's `--soft-log` writes the same. Two fresh Level_03 runs.
    - **Ported.** `src/soft.c` is all `float`, in the original's order of operations: under the x87's 24-bit
      precision, each operation of the original rounds to a float, as an SSE `float` operation does. The reset's
      inverse (`0x4b2ef7..0x4b3170`): the determinant and the translation row as the original groups them, with each
      2 × 2 product rounded first.
    - **Checked**, under `--frames`, on the fresh run that logs the four presses from the start:
      - 1162 and 1163 bit-exact in all 395 frames (before: their matrices were off from ticks 23 and 31);
      - 1165 exact in 310 frames (57 before);
      - 1164 exact in 102 (43 before): one point's y is one ulp off at 0.25 s, with nobody on it.

      On the other fresh run, 1162 is exact in all 819 frames, and 1163 until 0.25 s after she lands on it (her
      feet). Without the flag the compare suite's numbers are unchanged (toolcmp Level_03 1.286 → 1.288; with
      `--stalls` all equal), and so are movecmp and mgcmp under `--frames` on every level. The 60 s logs of the 14 other
      levels are byte-equal to the last build's. On Level_03 the presses and her path move in the third decimal. All
      15 levels run 60 s.
    - **Not found.** The one-ulp step on 1164: the velocity, centroids, substeps, bounce, anchor, edge passes and rest
      lengths follow the disassembly operation by operation, and the world collision B`+0xb4` is 0.
    - **Not done.** Her sweep and floor queries in float (the force under her feet), the Ways, the rides (ROADMAP §7).
104. ~~Her physics in float (Phase 5).~~ Done 2026-12-11 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §8.3, §8.5;
    [docs/RAY.md](RAY.md) §5; [docs/SOFT_PRESS.md](SOFT_PRESS.md) §6):
    - **Traced.** movecmp `--soft` also writes POSX lines each frame at full precision: her feet `+0x240`, the step
      `+0x250`, `+0x264`, `+0x268`, the contact point `+0x32c`, the slope `+0x740`, the walk direction `+0x674` and
      `+0x3ec`. The viewer's `--soft-log` writes the same, and an ONX line (its contact record) to set against the
      original's ON line. Two fresh Level_03 runs.
    - **Found.**
      - Under `--frames` the drain read 0.01 for the last frame's dt when no frame had run since the last call: on a
        fresh run, the scripted jump at tick 17 follows the long frame at 10, and its first step takes that frame's
        0.0695 s (her `+0x3ec`).
      - Her ground test casts the real ray `0x416410`. The port's stand-in (the floor query's planes) cannot round
        the same way.
      - The ray's direction is not the stored plane. `0x4b6d40` builds her contact's frame again each frame: on an
        object, the contact point and point + normal in the press node's frame (`0x4b6ef0` keeps both) go through
        the node's pose now, and the normal is their difference.
      - `0x4a9e60` inverts a node with a uniform scale as the transpose over s², not by cofactors.
      - The instance ray's world plane sums its rows in another order than the floor's does (`0x4397a8`,
        `0x4390b7`).
    - **Ported.** All in `float`, in the original's order of operations:
      - `src/view.c`: the ground test on `ray_test` (`ray_meet` and `ray_plane` are gone), the ray's start n × 43 + feet
        rounded twice, the contact normal (`plat_normal`, `plat.nloc`), `inst_floor`, `inst_ray`,
        `mat34_inverse_scaled` (`0x4a9e60` with the object's scale `+0x58..+0x60`, `obj_scale`), the sweep;
        `--vm-frames` keeps the last frame's dt across calls.
      - `src/level/gel.c`: the ray's world half.
      - `src/way.c`: the Way query and its curves (`0x4402d0`, `0x440550`, `0x4aa0d0`, `0x4aa1d0`, `0x4aa2a0`,
        `0x46ec10`).
      - `src/player.c`: the step along the Way (`+0x3ec` × `+0x2a0` rounded first), the jumper (`0x44cbf0`,
        `0x44cc20`, `0x44cf00`, the cut at −0.1), the fall and rise sums.
    - **Checked.**
      - On the fresh Level_03 run under `--frames`, her POSX lines equal the original's in every frame up to tick
        150, where she lands on 1164; after that her path stays within 0.0005. Before, none was exact.
      - 1163 is bit-exact in all 834 frames of that run and in all 741 of the other fresh run. Before, it went off
        0.25 s after she landed on it.
      - movecmp `--frames` on every saved level: the Garden 770 → 1971 of 1971 (its waypoint turn at 1.52 s was the
        rounding), Level_02's largest y gap 0.55 → 0.12, Level_03's off-path gap 0.08 → 0.00, the rest unchanged.
        mgcmp unchanged.
      - Without the flags: camcmp Garden's eye median 3.85 → 4.35 (`--stalls` 1.31 → 1.51), movecmp Garden's path
        6.7 → 12.7 % (13.3 → 24.6 %), toolcmp within 0.04, the rest equal.
      - All 15 levels run 60 s; over the 60 s her path is within 0.6 of the last build's, with the same log lines.
    - **Not done.** 1164's one-ulp step at 0.25 s (it feeds her path from her landing on it); the sweep's frame
      `+0x2a8` in the walls and the head check; `+0x50` < 0.9 in her physics (`0x4794e2`); the rides (ROADMAP §7).
105. ~~Press 1164's one ulp: the gravity constant (Phase 5).~~ Done 2026-12-10 ([docs/SOFT_PRESS.md](SOFT_PRESS.md)
    §4, §6; [docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §5, §7.1, §8.5):
    - **Found.**
      - The exe's gravity at `0x4bf820` is the float 0x3fa8f5c2 (1.31999993), one ulp under the float nearest 1.32
        that `src/soft.c` had. The step's code was right operation by operation.
      - The exe has 17 float constants one or two ulps from a short decimal. The port uses ten and had five as the
        decimal: the gravity, and in `src/menu.c` the panel's corners (`0x4bd2a8` 379.599976, `0x4bd2ac` 212.300018,
        `0x4bd2b0` 427.699982) and the pause page's `0x4beb98` 1.80000007.
      - The bumper's start `0x47d8e0` and its landing do not write her ground flag `+0x26c`; the port cleared and
        set it there.
    - **Ported.**
      - `src/soft.c`: the gravity as the exe has it; `src/menu.c`: the four constants.
      - `src/level/gel.c`: the world's floor query `0x416ad0` in float, in the original's order.
      - `src/player.c`: the bumper leaves the ground flag to the ground test.
      - `src/view.c`: the POSX line's contact point is the ground test's, on the world's floor too.
      - `tools/constcmp.py`: every number a source line names by an address of the exe's `.rdata` or `.data`,
        against the bytes there (167 match, none off).
    - **Checked.**
      - On the three fresh Level_03 runs under `--frames`: all four presses equal the original's in every frame,
        position and matrix (1164 was exact in 102 of 395, 1165 in 310).
      - Her POSX lines equal the original's in all 832 frames of the 6 s run, every field (396 after the gravity
        alone, 831 with the floor query, 832 with the ground flag).
      - The compare suite without the flags and with `--stalls`: equal but toolcmp Level_08 (0.333 → 0.308;
        `--stalls` 0.065 → 0.075). movecmp and mgcmp `--frames` on every saved level: equal.
      - All 15 levels run 60 s. Their logs differ from the last build's by floor heights in the last digit (Garden,
        Level_01, 03, 07, MG_02: her path within 0.001) and the ground flag in the bumper's first frame (Level_02,
        04). Level_08's path leaves the last build's at 3.16 s and is 0.14 from it after 60 s.
106. ~~The rides in float (Phase 5).~~ Done 2026-12-10 ([docs/MINIGAME.md](MINIGAME.md) §1.2, §5, §7):
    - **Traced.** `tools/mgcmp.py` writes an MGX line each ride frame on both sides (the viewer with `--ride-log`): the
      path point, speed, boost, side, height, hop, time, wait, hold, her feet, her facing, the key ramps and the dt at
      nine digits. Under `--frames` it counts the frames whose fields all equal the original's. Fresh runs of the
      original with `# F` lines: MG_01 12 s, MG_03, MG_05 and MG_06 14 s, MG_01 34 s with keys.
    - **Found.**
      - The order of the ride's sums (`0x47e2f0`, `0x47f430`, `0x440910`, `0x47f7b0`): the lengths, the turn's dot,
        its angle × t before the angle is rounded, the quaternion's x with the sine unrounded, the matrix rows, her
        feet as 0 + the point.
      - The VarInterpolators' step `0x472ca0` (Game::Frame `0x4032c6`) runs after the frame's VM tick (`0x403223`),
        with that frame's dt. The viewer stepped them before the tick.
      - The original has one ride frame of 0.1 s before the VM's time is 10, and none in the frame that closes page
        0x20. The viewer ran nine of 0.01 s.
      - The start's speed `+0xa90` is 1800, not 900.
    - **Ported.**
      - `src/ride.c` in float, in the original's order.
      - `src/view.c`: the VarInterpolators step at the start of the frame after the tick, with the dt of the frame
        before (`vip_dt`); the ride's one first frame of 0.1 s; no ride frame in the page's closing frame;
        `--ride-log` (the MGX lines).
      - `tools/mgcmp.py`: the MGX lines and their count under `--frames`.
    - **Checked.**
      - Under `--frames` on the fresh runs every MGX field equals the original's in every frame: MG_01 1677 of 1677,
        MG_03 291 of 291, MG_05 289 of 289, MG_06 289 of 289, MG_01 with keys 710 of 710 (side ±200, height 50,
        boost 1.19). The last build's largest point gaps there: 0.10, 0.71, 22.8, 2.03.
      - mgcmp `--frames` on the saved runs (dt of five digits): the point MG_01 1.32 → 0.095, MG_03 0.67 → 0.63,
        MG_05 1.36 → 0.34, MG_06 1.5 → 0.81; the speed within 1 on all four (51, 4, 93, 11). movecmp `--frames`:
        equal.
      - The compare suite without the flags: camcmp MG_03's eye 6.261 → 6.256, MG_05's 9.579 → 9.58, mgcmp MG_03's
        point 67.83 → 67.82, the rest equal. With `--stalls`: camcmp's eye MG_01 0.429 → 0.42, MG_03 6.304 → 6.332,
        MG_05 13.114 → 14.213, MG_06 13.563 → 13.126; mgcmp's point MG_01 62.02 → 62.14, MG_03 68.45 → 68.28,
        MG_06 110.8 → 111.0.
      - All 15 levels run 60 s. The logs of the 11 levels without a ride are byte-equal to the last build's.
      - `tools/constcmp.py`: 170 match, none off.
    - **Not done.** The hop (message 337) is not in the runs. The HUD's ring is up to 5 pixels off (its projection).
      The cameras, NPCs and wand in float (ROADMAP §7).
107. ~~The cameras in float (Phase 5).~~ Done 2026-12-10 ([docs/CAMERA.md](CAMERA.md) §7–9,
    [docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §4, §8.3, [docs/VM.md](VM.md) §5):
    - **Traced.** `tools/camcmp.py` writes a CAMX line each frame on both sides under `--frames` (the original after
      the cameras' update `0x44c833`, the viewer with `--cam-log`): the selected holder's eye, look-at and axes at nine
      digits. It counts the frames whose fields all equal the original's. Fresh runs with `# F` lines: the Garden,
      Level_01, MG_01, MG_05. `tools/vmtrace.py` passes the `# F` lines' clock C on (`frame_args`: "T dt C").
    - **Found.**
      - After the init script `0x450cb0` re-inits the follow camera (`0x40e930`) along her `+0x40`, the negated facing
        from before its start, unless the saved state `+0x420` is set. The viewer never did, and the Garden's eye was
        1,560 units off.
      - That facing is what her creation's start left. The creation's start snaps her against the Ways made so far:
        the Garden's exist then, Level_02's do not.
      - Her first ground ray after her start runs along the contact record's normal `+0x30`, which the start's reset
        `0x4b6aa0` sets to (0, 1, 0). The viewer cast it along the floor's normal, and the Garden's feet were 64 ulps
        off.
      - The facing setter `0x479b70` normalizes in float.
      - Under `--frames`, the cinematic holder (Level_01) needs the original's clock `+0x20` as the frame's time.
        The animations a tick starts begin at the clock of the frame that ran it.
    - **Ported.**
      - `src/camera.c` in float, in the original's order. `cam_restart` (`0x450cb0`'s re-init) and `cam_logx`.
      - `src/view.c`:
        - her creation's snap and facing;
        - `player_begin` as `0x450cb0` then `0x450c40`;
        - the contact's normal (`plat.n`, `plat_reset`);
        - her one update of 0.1 s in the load's frame;
        - the clock C as `frame_now` and `vm_now` under `--vm-frames`;
        - `frame_t`, which keeps the logs' and tests' labels at the VM's time.
      - `src/player.c`: `player_face` in float.
    - **Checked.**
      - camcmp `--frames`: Garden 249 of 249 CAMX frames equal, MG_01 248 of 248, MG_05 244 of 244. Level_01: the eye
        in all 250 frames, the axes within 1.5e-7.
      - Level_03 under `--frames`: her POSX lines 832 of 832 and the four presses in every frame, on both fresh runs,
        as before.
      - movecmp `--frames`: Level_02 0.25 → 0.00 off the path, y 0.12 → 0.05; the rest equal. mgcmp `--frames`:
        equal.
      - The compare suite without the flags: camcmp Level_02's eye 5.659 → 5.607, Level_07's 2.402 → 2.403,
        toolcmp Level_02 1.866 → 1.856. With `--stalls`: 5.477 → 5.312, 2.106 → 2.107, 2.186 → 2.137. The rest are
        equal.
      - Without the flags, Level_03's 2 s log is byte-equal to the last build's. All 15 levels run 60 s.
        `tools/constcmp.py`: 187 match, none off.
    - **Not done.** The cinematic node's pose in float, `0x450cb0`'s branch on `+0x420`, and fresh `# F` runs of
      the other camera levels. The NPCs and the wand in float (ROADMAP §7).
108. ~~The NPCs in float, the wand's fade and her blender (Phase 5).~~ Done 2026-12-12 ([docs/NPC.md](NPC.md) §7,
    [docs/TOOLS.md](TOOLS.md) §2, §5, [docs/DIALOG.md](DIALOG.md) §3.1, [docs/VM.md](VM.md) §5):
    - **Traced.**
      - `tools/npccmp.py` writes an NPCX line at every step on both sides (the viewer with `--npc-log`): the position,
        the follower, the turn controller `+0x280` and the frame's dt `+0x2ac` at nine digits. Under `--frames` it
        pairs them by NPC, VM time and step.
      - `tools/toolcmp.py` writes a TOOLX line per controller and frame (the viewer with `--tool-log`): the fade, the
        cell, the position and all three axes. An ANIMX line has her clock, the frame's clock and her blender. Under
        `--frames` it pairs the TOOLX lines frame by frame.
      - Fresh runs with `# F` lines: npccmp Level_04, 07, 08, MG_02, MG_05 (12 s); toolcmp Garden (8 s), Level_03.
    - **Found.**
      - The NPC step's arithmetic is the x87's at 24 bits. The port had the heading's differences, the turn's
        distance, the slow-down, the speed cap, the samples, the look point, the lift and the chatter in double.
      - A snapped turn `0x480b80` does not write `+0x294`: the original keeps whatever was there.
      - The tool controllers `0x48a2f0`, `0x48aa70` and `0x489880` read the game's dt `[0x55a110]`, which Game::Frame
        sets to the frame's own only at `0x4032ef`, after her slot 4: they step by the frame before's. The NPCs' tick
        reads the clock's `+0x28`, the frame's own.
      - The blender's `+0x10` counts down by each frame's dt in the clock (`0x441e90`, with `+0x28`); the weight is
        1 − `+0x10` / `+0xc`. The port counted from the start time with 0.01 s frames (`BLEND_DT`), so under
        `--vm-frames` her blends ran at the wrong pace and the tool at her hand was up to 11 units off.
      - Level_03: the original restarts her clip 1005 at 0.18 s; the viewer plays it once at 0.17 s.
    - **Ported.**
      - `src/npc.c` in float, in the original's order; `fpatan`, `fsin`, `fcos` in double until the next operation.
      - `src/level/anim.c`, `src/level/ani.c`, `src/level/level.h`: `AniBlend.left` (`+0x10`), counted down at the
        first clock of each frame by its dt; the start's test is `+0xc` == `+0x10`; the pose at 1 − left / dur.
      - `src/view.c`: the tool controllers step by `vip_dt`; `--npc-log`, `--tool-log`.
      - `src/tool.c`: the fade in float. `src/tool.h` written as UTF-8 (it had three cp1252 `§`).
    - **Checked.**
      - npccmp `--frames`: every field of every step equal on all five fresh runs: Level_07 4,781 of 4,781, Level_08
        6,305 of 6,305, Level_04 2,924 of 2,924, MG_02 1,309 of 1,309, MG_05 3,374 of 3,374 (0 to 62 % before).
      - toolcmp `--frames`, Garden 8 s: her clock and blender equal in every frame; the fade in every frame (up to
        0.25 off before); the position within 2.5e-4 and the axes within 1.4e-6 (11 and 0.26 before). Level_03
        within the same from 0.18 s, up to 0.85 before it (the clip's restart).
      - camcmp `--frames` (Garden, Level_01, MG_01, MG_05), movecmp and mgcmp `--frames` on every saved level: equal.
      - The compare suite without the flags: toolcmp Level_03 1.289 → 1.249, the rest equal. With `--stalls`:
        toolcmp Level_02 2.137 → 1.84, Level_03 0.546 → 0.56, the fades' |d| 0.54–0.59 → 0.50–0.53.
      - All 15 levels run 60 s. Against the last build: MG_03 and MG_04 byte-equal; the NPC paths within 0.009 and
        their headings within 2e-4; the mini-games' wake in the last digit; Level_03's tool at her hand from its
        first frame (the blend through the long first frame). `tools/constcmp.py`: 201 match, none off.
    - **Not done.** Her pose in the original's float order (the samplers `0x4214c0` / `0x4217d0`, the slerp
      `0x43f1d0` / `0x442410`, the blend `0x441f70`, the walk `0x43e730`, her base); the other readers of
      `[0x55a110]` under `--vm-frames`; Level_03's restart of clip 1005 (ROADMAP §7).
109. ~~Her pose in float (Phase 5).~~ Done 2026-12-12 ([docs/FORMAT_ANI.md](FORMAT_ANI.md) §3.4, §4,
    [docs/TOOLS.md](TOOLS.md) §4):
    - **Traced.** toolcmp `--frames` (TOOLX: the tool at her hand at nine digits) on the saved fresh Garden (8 s) and
      Level_03 runs, and a new Garden run with ANIMX lines. Two run-time tracers kept under `out/b109/py`: `posetr.py`
      (each mocap pose call `0x43dfa3` with its time) and `tbl.py` (toolcmp's run plus every blender write `0x44237c`
      while a blend runs: both slots of each node).
    - **Found.**
      - The samplers, slerps, blender, walk and world matrix in the original's float order (FORMAT_ANI.md §3.4): the key
        quaternion's w, the slerps' dot products (the samplers w, z, x, y; the blender's x, z, y, w and z, y, x, w),
        the position's r × 100 first, the blender's position f·old + (1 − f)·new, the walk's s·x, s·y, s·z products and
        its norm, the offset's z, y, x sum, and the world matrix `0x443d8d`, which the clock puts on after the walk
        with its own per-element order.
      - A node with a rotation and neither a position key nor an ancestor gets the translation 0 (`0x43e990`).
      - Her axes `+0x34..+0x4c` are written by `0x453670`: the facing S`+0x10` normalized once more, then two cross
        products with up = (0, 1, 0). The port used the facing as it was, about 1e-7 off in x and z.
      - Her update smooths her axes toward a press node's pose or while she is tilted (`0x4524db`..`0x452ded`,
        TOOLS.md §4); upright it copies them to her frame `+0x2a8`.
      - The original poses her once a frame and leaves stack data in the slot position of a track with a rotation and
        no position key; the walk never reads it.
    - **Ported.** `src/level/ani.c`: the above (`slerp` with the dot order of each caller; `ani_slerp` is the
      blender's), the sampler's r unclamped. `src/view.c` `obj_base`: her axes as `0x453670` builds them.
    - **Checked.**
      - toolcmp `--frames`, Garden 8 s: 31 → 2,201 of 2,208 TOOLX frames equal (her axes' y components 1,900 → 7 off
        after the order, x and z after `0x453670`). The 7 left follow the frames her clip 1004 wraps: about 1e-6 of
        rotation with her clock, the pose's time and blender equal; not found.
      - Level_03 (saved run): from 0.47 s every frame equal but 0.77–0.84 s, which follows clip 1005's restart. A fresh
        6 s run: the blender's slots equal in every blend but the one after the restart and one within 7.6e-6.
      - camcmp `--frames` (Garden, Level_01, MG_01, MG_05), npccmp `--frames` (Level_04, 07, 08, MG_02, MG_05),
        movecmp and mgcmp `--frames` on every saved level: as the last build.
      - The compare suite without the flags and with `--stalls`: every summary equal.
      - All 15 levels run 60 s. Against the last build: MG_02 to MG_05 byte-equal, the TOOL lines within 0.001, the
        mini-games' WAKE within 0.016. `tools/constcmp.py`: 204 match, none off.
    - **Not done.** The 7 wrap frames; her smoothing while tilted or on a press node (`0x4524db`); Level_03's
      restart of clip 1005 (ROADMAP §7).
110. ~~Her character put on, and the bumper's blend in the log (Phase 5).~~ Done 2026-12-12
    ([docs/MENU.md](MENU.md) §7.14):
    - **Traced.** A tracer on the controller's slot 6 (`0x4359d0`) with each call's return chain, on Level_03: her
      controller drops its request at 0.17 s from START_JUMPER (`0x4542cf`, ported) and at 0.18 s from `0x451ccb`, the
      end of `0x451ba0`, which App+0x17c's count (`0x403228`, Game::Frame after its VM tick) runs five frames after the
      one that closes page 0x20.
    - **Ported.** `src/view.c`: `char_tick` at the start of `game_frame` (the count, then `0x451ba0`'s outfit and the
      controller's slot 6), armed with 5 in the frame that closes page 0x20; the main loop's own count is gone. The
      bumper's 0.3 s blend (`0x47da78`) is logged where it starts under `--vm-frames` (its start is the drain's clock,
      which her next clock's PBLEND test never sees), labelled with the next tick's time as the original's
      (`World.drain_t`).
    - **Checked.**
      - toolcmp `--frames`, Level_03: clip 1005 restarts at the original's clock (ANIMX 0.190148905 in the saved run,
        0.291103214 in the fresh one); TOOLX 119 → 313 of 345 frames equal (saved run), 165 → 396 of 675 (fresh 6 s
        run). Garden unchanged (2,201 of 2,208).
      - blendcmp `--frames`, Level_03: 12 of 13 at the original's frame, the landing blends 1007 → 1009 and
        1009 → 1004 among them (they come 0.01 to 0.03 s early only without `--frames`, the viewer's own frames); the
        load's 1025 → 1000 is not logged.
      - soundcmp `--frames` on a fresh Level_07 run: event 33 queued at 0.89 s on both sides.
      - The compare suite: every summary equal without flags; with `--stalls` Level_03's animcmp (a request at 0.47
        for the original's 0.48, was 0.46) and toolcmp (the track's median 0.560 → 0.474) are closer.
      - camcmp, npccmp, movecmp and mgcmp `--frames`: as the last build. All 15 levels run 60 s, their logs
        byte-equal to the last build's. `tools/constcmp.py`: 204 match, none off.
    - **Not done.** The load's blend 1025 → 1000; Level_03's frames left off (from 0.20 s in the fresh run).
111. ~~Her axes smoothed on the presses (Phase 5).~~ Done 2026-12-12 ([docs/TOOLS.md](TOOLS.md) §4,
    [docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §1):
    - **Traced.** On the step-110 fresh Level_03 run the first frame off (0.20 s) had her clock, her feet and the
      blender's slots equal: the tool was 0.15 off with her axes 2.5e-3 off. She had stood on soft press 1162 at
      0.12 s, where her update's smoothing (`0x4524db`..`0x452ded`) turns her axes toward the press node's frame, and
      eases them back at 1/3 in the air. A new tracer (`out/b111/py/smtr.py`: toolcmp's own run plus her `+0x34` and
      `+0x2a8` at `0x452ded`) on a fresh 6 s run; toolcmp now logs the same (SMX lines) and pairs them under
      `--frames`.
    - **Found.**
      - The smoothing in detail (TOOLS.md §4): both matrices to quaternions by the same inline code with their own
        trace orders, the angle by `_CIacos` against 1° (a double), the rate min(dt × 4.712, angle) / angle, the lerp
        past ±0.999 and the slerp toward the nearer of q and −q otherwise (`fpatan`, the sines unrounded), and the
        matrix of the conjugate with w² summed last, written to `+0x34` and the frame alike.
      - The press node's frame `0x4b6d40` (rows: row 1 × row 2, the forward, the normal) needs a vector the port did
        not keep: `+0x350`, her facing negated, laid on the contact's plane and carried into the node's frame by
        `0x4b6b30` with the object's scale, at the start of her physics and on landing on an object.
      - `+0x34` keeps the smoothed axes until her next physics (`0x453650`), so her clock poses her with them.
    - **Ported.** `src/view.c`: `player_smooth` after `player_update` (her axes and frame in `Player.ax`, `frame`,
      `frame_set`, `ax_own`; `obj_base` takes them while `ax_own`), `plat_frame` (`0x4b6d40`'s frame on an object),
      `plat_fwd` (`0x4b6b30`, `plat.floc`) at both of its calls, `player_axes` (`0x453670`, shared with `obj_base`).
    - **Checked.**
      - toolcmp `--frames`, Level_03: the saved run 313 → 343 of 345 frames equal; the step-110 fresh run 396 → 399
        of 675, the largest gap of the tool 4.23 → 0.014 (frame 0.20 s equal); the new fresh run's SMX lines equal in
        every frame up to 2.22 s, among them the three frames tilted on press 1165 (2.19–2.21 s), 692 of 835 in all.
        Garden 2,198 of 2,204, as the last build.
      - The compare suite: every summary equal but toolcmp Level_03's: without flags closer (the offset at her hand
        median 6.118 → 6.044, the `+0x34` axis 9.24 → 9.14°); with `--stalls` the axis's largest gap 8.06 → 8.09°
        (the median 1.87 both).
      - camcmp, npccmp, movecmp and mgcmp `--frames`: as the last build. All 15 levels run 60 s: 14 byte-equal to the
        last build's, Level_03's TOOL lines differ (79). `tools/constcmp.py`: 210 match, none off.
    - **Not done.** Her facing turn `0x47ba50` / `0x47acf0` in floats (from 2.22 s her axes are 1e-7 off: the
      flight's turn, which the port runs in yaw angles); the frame `+0x2a8` in the walls' sweep.
112. ~~Her facing turn in floats (Phase 5).~~ Done 2026-12-12 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §7.3):
    - **Traced.** toolcmp's new SMX lines on the fresh Level_03 run of step 111: her axes equal the original's up to
      2.22 s, where the bumper flight starts her turn to its target, then 1e-7 off (her facing, rebuilt by
      `0x453650` each frame).
    - **Found.**
      - `0x47ba50` builds the frame (up × v, up, v) of the target and of her facing and keeps their quaternions by the
        smoothing's inline code; `0x47acf0` slerps them in floats, θ = `_CIacos`(d) stored as a float, and writes the
        facing as the third row of the conjugate's matrix. The port turned the yaw angle in doubles.
      - `_CIacos` keeps the game's precision bits (`0x4a57a5`), so its (1 + x)(1 − x) and square root round to
        floats; only `fpatan` is wide.
      - The bumper's direction to its target (`0x47d97e`) is normalized in floats.
    - **Ported.** `src/player.c`: `turn_quat`, `player_turn` and `player_turn_tick` as the original (`Player.turn_to`,
      `turn_from` the quaternions), `x87_acos` (also the smoothing's angle in `src/view.c`), the bumper's direction in
      floats.
    - **Checked.**
      - toolcmp `--frames` on the fresh Level_03 run of step 111: her axes and frame (SMX) 692 → 835 of 835 frames
        equal, the tool at her hand 2,147 → 2,433 of 2,505 (the 72 left within 3e-5 of position and 1.2e-6 of axes:
        frames after a clip change, the kind of the Garden's 7). The saved Level_03 runs and the Garden as the last
        build (343 of 345, 399 of 675, 2,198 of 2,204).
      - The compare suite with and without `--stalls`: every summary equal. camcmp, npccmp, movecmp and mgcmp
        `--frames`: as the last build. All 15 levels run 60 s: 13 byte-equal to the last build's, Level_02's CAM lines
        (22) and a FOL and a TOOL line after its flights in the last digit, Level_04's 2 TOOL lines.
        `tools/constcmp.py`: 211 match, none off.
    - **Not done.** The 72 frames above; the frame `+0x2a8` in the walls' sweep.
113. ~~Her clock once a frame (Phase 5).~~ Done 2026-12-12 ([docs/FORMAT_ANI.md](FORMAT_ANI.md) §3.4):
    - **Traced.** Three new run-time tracers (kept under `out/b113/py`), each a toolcmp run of the original with
      breakpoints added, against the viewer with a temporary log: `pmtr.py` (her model-space pose after the walk,
      `0x43dfa8`), `bltr2.py` (her blender's input and output per node, `0x4420ce` and `0x44237c`), `tpos.py` /
      `gtr.py` (her POSX lines at `0x451e10` and the ground test's ray, `0x4b725f`).
    - **Found.**
      - Her pose differs only in blends, and there only through the blend's old slot; the old slot was written by
        the frame before with a clip time 86 ulps off: 0.00853824522 where the original posed at 0.00853832532.
      - The original runs an instance's clock once a frame. A pass that wraps or moves to the next clip carries its
        time `+0xd0` on; the port's clock gave the same value, but the port runs it again in the frame (her camera
        target, the tools, the draw), and the run after recomputes the time as (now − `+0xcc`) × speed, which gives
        it back only to within some ulps, and poses her again into the blender's slot.
    - **Ported.** `src/level/anim.c`: `anim_clock` run again at the same time with the clock's fields as its last
      run left them gives that run's animation and time (`InsAnimState.memo`); `anim_held` too.
    - **Checked.**
      - toolcmp `--frames`, the tool at her hand: the Garden 2,198 → 2,204 of 2,204 frames equal (the step-109 wrap
        frames), Level_03's saved run 343 → 345 of 345, the fresh run of step 111 2,433 → 2,503 of 2,505 (the 2 left:
        one frame, y within 7.6e-6, in a blend whose clip changes while it runs), the step-110 fresh run 399 → 419 of
        675.
      - The compare suite with and without `--stalls`: every summary equal. camcmp, npccmp, movecmp and mgcmp
        `--frames`: as the last build. All 15 levels run 60 s: 13 byte-equal to the last build's, Level_05's 2 TOOL
        lines and MG_06's one WAKE line in the last digit. `tools/constcmp.py`: 211 match, none off.
    - **Not done.** The step-110 fresh run and three new ones (tracers that slow the frames down) still drift by an
      ulp from about 0.4 s: her position, after a wall push in the sweep (object 1163, Level_03), which the original
      computes in her frame (a copy of `+0x2a8` passed to `0x4b7490`, turned about her feet, `0x4b76c1`; the push
      back through its inverse, `0x4b7767`..`0x4b79b0`) and the port in world space. A fresh movecmp run (`--soft
      1164`) equal in all 830 frames; another one frame with her floor 1 ulp off at 0.79 s (not looked at).
114. ~~The walls in her frame, in float (Phase 5).~~ Done 2026-12-12 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §9):
    - **Traced.** `out/b114/py/wtr.py` (a toolcmp run of the original with breakpoints added; optional keys and
      seedcmp's set-pos) logs every call of `0x4179c0` and `0x43d010` with its inputs and outputs as raw floats
      (W4, W3 lines; with the frame, the `.gel` vertices before they turned), the sweep after each query (`0x4b7757`:
      S, the frame, the push) and the push back (`0x4b79b0`). `out/b114/cyl.c` includes `src/level/gel.c` and replays
      them.
      The original runs one instance at a time: two tracers in parallel leave the second with an empty run.
    - **Found.**
      - The polygon tests were in doubles. The two copies were compiled apart: in the clip, an edge with one crossing
        divides and one with more multiplies by a shared reciprocal (each of the 14 cases has its form), and the
        frustum's radius at an edge's end sums (K + down) + Q.y in `0x4179c0`, (K + Q.y) + down in `0x43d010`.
      - The frame: her physics copies `+0x2a8` with its rows 1, 2, 0 as the turned x, y, z (`0x479202`); the sweep
        turns it about her feet each pass (`0x4b76c1`); `0x414e10` turns the `.gel` vertices in place (`0x414f2f`)
        and keeps the plane; `0x439950` turns an object's node origin and points after the node's matrix, its planes
        from the world-space points (with a frame, the first point through the matrix again for d); the push comes
        back through the inverse by cofactors (`0x4b7767`) and S.y moves by its y times √(F1² + F7²).
      - `0x439950`'s uniform and general copies sum the points' and planes' products in their own orders (the uniform
        copy's z: ((p.z m22 + m20 p.x) + p.y m21) + m23); its scale is `+0x58`..`+0x60` (`obj_scale`, as the floor's).
      - Her start `0x4513c0(1)` builds her axes from the facing she has before its turn and copies them to the frame.
    - **Ported.** `src/level/gel.c`: `gel_cyl_poly` in floats per copy (`obj`), `gel_frame_point`; `src/view.c`:
      `wall_test` and `inst_wall` in floats with the frame (`wall_point`), the sweep's frame and `sweep_unturn`,
      `player_start_frame` at her three starts. The other wall queries (the tools' probe, the dream plant, the rides)
      pass no frame.
    - **Checked.**
      - The harness: 27,603 `.gel` polygon tests (4 contacts, Level_02 with the set-pos) and 1,543 object polygon
        tests (65 contacts, Level_03) equal to the bit, 82,809 turned vertices equal; the sweep's 39 passes of
        Level_03's 6 s run and Level_02's 2 equal (S, frame, both pushes).
      - toolcmp `--frames`: the step-110 fresh run of Level_03 419 → 675 of 675 frames; the new 6 s run 805 → 1,159 of
        1,161 (SMX 303 → 386 of 387); the Garden, the saved Level_03 run and the step-111 run unchanged (2,204, 345,
        2,503). POSX: Level_03's new run 210 → 386 of 387 frames, Level_02's 446 → 604 of 614.
      - The compare suite with and without `--stalls`: the key numbers equal; the runs that touch walls (part, seed
        and swarm on Level_02 with the set-pos, the ride on Level_07) move within 0.01 (the seed's start gap 0.008 →
        0.004). camcmp, npccmp, movecmp and mgcmp `--frames`: as the last build. All 15 levels' 60 s logs byte-equal.
        `tools/constcmp.py`: 211 match, none off.
    - **Not done.** The `.gel` walls in play: the Ways keep her off them (no contact in 12 s of any level with up
      held); Level_03's one frame at 1.97 s (her landing on press 1164) and Level_02's first frames on its slope
      (ROADMAP §7).
115. ~~The stencil shadows (Phase 5).~~ Done 2026-12-12 ([docs/RENDER_STATES.md](RENDER_STATES.md) §2, §4.1;
    [FORMAT_INS.md](FORMAT_INS.md) §2.2):
    - **Traced.** `out/b115/py/shtr.py` (toolcmp's original run with breakpoints on `0x429620`, `0x428e90` and the two
      strips' links) logs each caster's position, `+0x128`, `+0x13c`..`+0x144`, light 0's position and range and the
      darkness k; `out/b115/py/ordtr.py` logs the order of `0x40adf0`'s passes in a frame.
    - **Found.**
      - The manager `[0x50ba3c]` (`0x428d70(4, 1)`, mode 1) keeps the frame's strips; `0x429620` builds them for the
        listed objects of kind 1 and the players' bodies whose `+0x128` has bit 1 and whose model has hull nodes, per
        light of the object's light record (at most `+0x13c`), with k = a + (b − a)(1 − d / r) (`+0x140`, `+0x144`).
        `0x428e90` finds the outline of each hull node's lit polygons through the `.ins` extra lists (the polygon
        beyond each edge), chains it, and makes a side strip extruded 100 × away from the light and a cap.
      - The pass draws per k the strips with stencil +1 (cull CCW) and −1 (cull CW), then a full-screen black quad of
        alpha k × 255 where 0x80 ≤ stencil: the side with a net count below zero darkens.
      - The shadows come before the instances (`0x40adf0`'s first pass over the views, after the world), not after as
        RENDER_STATES.md §2 said: the volumes test against the world's depth alone, so no character shadows itself.
      - Light 0's range is the player's distance + 800 from her `+0xc`. The viewer took it from her `.ins` placement,
        which she leaves when she moves; `obj_at` now gives an object's `+0xc` as the frame has it (light 0's range,
        the mode-5 light test, the shadows).
    - **Ported.** `src/level/ins.c` keeps the hull nodes (`InsModel.hull`), their polygons and the extra lists
      (`InsNode.adj`); `src/view.c`: the casters' fields (the player, 1191, 1192, message 60), `shadow_build` /
      `shadow_volume` once a drawn frame, `draw_shadows` after the world and before the models (the pipelines
      `SHADOW_*` of `rhi_pipelines.h`, already in both backends).
    - **Checked.**
      - Level_02 at tick 1968 against the original's saved shot (`tools/shotcmp.py --view-only`): the shadow's outline
        on the ground equal, its darkening 0.7529 of the colour under it against the original's 0.7541 (median over
        4,147 pixels); k 0.2472, the original's trace 0.2471 at the same distance formula. Her body as the original's
        (no shadow of her own; drawn after the volumes it showed her hat's shadow on her face and a fin at her hand).
      - D3D11 and Vulkan equal but 1 pixel, as before (the shadow pass first unbound stage 1, the cartoon ramp, which
        the skinned draws bind once: it no longer touches the textures). All 15 levels' 60 s logs byte-equal to the
        last build's.
    - **Not done.** Attached objects (the root's fields through `+0x138`), a player's second body (`0x452ee0(1)`,
      +0xc00 in her modes 2 and 3) and the views' masks (`+0x24`). The Garden's shots differ from the original's in
      their save state (a grown plant), so they were not compared.
    - **Fixed on the way.** `--view LEVEL --time S --no-models` (and `--only`) crashed: without the models drawn the
      viewer did not set up their clocks, which the level's code and the classes run on. The flags now only stop the
      draw.
116. ~~The KeyFinder (Phase 5).~~ Done 2026-12-12 ([docs/HUD.md](HUD.md) §7; [VM.md](VM.md) §6):
    - **Traced.** `out/b115/py/kftr.py` (toolcmp's original run, her feet moved at a given time as `wandcmp --set-pos`
      does) logs at `0x459250` her `+0xc`, `+0x18` and the active lock's entries (done, floor group, the `.vis` byte,
      position), at `0x4594e0` the state, d, the alpha, `+0x44` / `+0x48`, camera 0's eye and matrix and the key,
      and each `0x457d20` / `0x457c10` the KeyFinder makes. `out/b115/py/kfchk.py` runs the port's formulas on
      those inputs.
    - **Found.**
      - The key is a bonus collector (type 22) of the active type-310 lock: 405 [lock, placed, collector, a, b, f]
        adds an entry (at most 5), 406 [lock] makes the lock active. `0x467ba0` keeps the nearest collector not done,
        attached, whose floor group sees hers, within 4123 (17e6 squared).
      - The state is 2 from the HUD's ctor (`0x459230`) and 0 while a key is found; state 1 (a fade) is set by
        nothing. The alpha ramps up from 4000 to 3500 and down from 1500 to 1000; below 1000 the dot is not drawn.
      - Level_08 has a lock active from its first tick, Level_03 one tick after its lock's 1200; the others' locks
        wait for the story.
    - **Ported.** `src/view.c`: type 310's list (its ctor and init in `class_start`), messages 405 and 406 (406 has
      one argument: the dispatcher's two-argument test now lets it through), `keyfinder_key` / `keyfinder_tick` after
      the HUD's tick (`--anim-log`: `KEYF`); `src/hud.c`: sprite 71 and `hud_keyfinder_draw` after the outfit icon.
    - **Checked.**
      - The port's formulas on the original's inputs (Level_03 with her moved 800, 1204, 2002 and 3701 from
        collector 165; Level_08 from the start): 215 frames, the direction within 1.2e-7, every angle, alpha, colour
        and position of the 4 quads equal. The first frame after each move: the same d and alpha in both runs.
      - `tools/textcmp.py --level Level_08 --wait 15`: the KeyFinder's 4 quads are the original's quads 1..4 (order,
        texture, blend, colour; positions within 1 px). The original's 4 more quads after the panel are the dashboard's
        particles (not ported).
      - D3D11 and Vulkan equal on Level_08 at 15 s; all 15 levels' 60 s logs equal to the last build's but the new
        `KEYF` lines (Level_08 only).
    - **Not done.** The locks' placement of their objects (`0x4372c0` markers), the bonus collectors' fill (type 22's
      tick) and the done bytes, the locks' sequence (`0x4674a0`). Her floor group is taken at her position each time,
      where the original keeps it from her last re-cell (one frame apart after a `--set-pos`).
    - **Seen on the way.** Under the tracer the original's frames are 4–5 ticks apart, and her walk in Level_08's
      intro ends 16.4 units from the viewer's (the frame-timing effect of ROADMAP §7).
117. ~~The locks' placement (Phase 5).~~ Done 2026-12-12 ([docs/HUD.md](HUD.md) §7):
    - **Found.** Message 405 also moves its placed object to the lock instance's marker `S+0x4c − n − 1`: its first
      point, the axes (p0 − p1 normalized, (0, 1, 0) and their cross product) with its scale, re-celled, `+0xac` = 0 and
      the mesh mask `0xffefffff`. Level_08 places three objects (1830..1832) from its first tick, one above the other
      100 apart; the viewer had left them at their `.ins` places (21352.1, 622 / 467 / 294, 1615.0 against the
      original's 21337.4, 584 / 484 / 384, 1618.1 in `textcmp`'s object dump).
    - **Ported.** `src/view.c`, message 405: `obj_marker_pts` on the lock, the rows and the mask, `obj_detach` /
      `obj_attach`; `--anim-log` `LOCKP`.
    - **Checked.** `out/b115/py/lktr.py` (a breakpoint after `0x4677f0`'s `0x413ab0`): all 14 placements of the first
      3 s equal to the original's (position, axes, scale): Level_03's two, three each on Level_05, 06, 07 and 08. `tools/textcmp.py --level Level_08 --wait 15`:
      the three objects' cull spheres equal to the original's. All 15 levels' 60 s logs equal to step 116's but the new
      `LOCKP` lines (Level_03, 05, 06, 07, 08).
    - **Not done.** The bonus collectors' fill and the locks' sequence (HUD.md §8).
118. ~~The dashboard's particles (Phase 5).~~ Done 2026-12-12 ([docs/HUD.md](HUD.md) §8):
    - **Traced.** `out/b115/py/dshtr.py` logs the original's dashboard callbacks (`0x490be0`, `0x494230`, `0x494410`,
      `0x4945a0`, `0x4946a0`) with each slot's fields, their sprite calls and the spawns (`0x490ce0`, `0x4941c0`,
      `0x4943a0`); `out/b115/py/dshchk.py` runs the port's formulas on them.
    - **Found.** The pool `[0x559e6c]` (20 slots, groups 0 and 1) holds the gauge's sparkles (group 1, run in the
      gauge's draw) and the pickups' flights to the panel with their trails (group 0, run before the outfit icon). The
      sparkles and the trails draw rand(), 9 and 20 in Level_07's first 20 s; the trails come every 0.04 s of a flight
      as its frames see them.
    - **Ported.** `src/hud.c`: the pool (`DashPart`, `dash_alloc`, `dash_run`, `dash_draw`), the sparkle in
      `gauge_tick`, `hud_dash_seed` / `hud_dash_energy`, sprites 34 and 37; `src/view.c`: the particles' launch
      (`ph_launch`) starts the flights (the distance now in floats as the original's), `--anim-log` `DASHS`.
    - **Checked.**
      - Level_07, 20 s: 225 of the original's sprite calls and spawns equal to the port's formulas on its slots
        (sprite, angle, colour, blend; position and scale within 5e-5). The port's run: sparkles from tick 16 every
        0.09 s at x 483..578 (the original's from 14 at 484..578, its frames 9–10 ticks apart); the first flight at
        tick 118 from (220.86, 240.00), distance 943.40 (the original's 220.8612, 239.9999, 943.3988).
      - `tools/textcmp.py --level Level_08 --wait 15`: 29 quads in both (25 in the viewer before); the four sparkles'
        ages and angles differ with the frames and the stream.
      - The 60 s logs change from the first sparkle or flight on in Level_03..08, MG_01, 03, 05, 06 (the rand() stream);
        Garden, Level_01, 02, MG_02, 04 equal. The compare suite with and without `--stalls`: only rand-dependent
        lines move (the fidget picks: Level_04 and Level_07 now aligned, Level_06 less; MG_06's rand() count closer
        to the original's, 1526 of 1606 at tick 1600 against 1511).
    - **Not done.** The pool's menu users, the flights of types 22 and 27 (classes not ported).
    - **Seen on the way.** Two `--time 1.27` shots of Level_07 differ from run to run (23,183 pixels with the same
      exe, step 117's too), so a backend comparison there needs a steadier frame; Level_08 at 15 s: D3D11 and Vulkan
      equal.
119. ~~The subtitles' button icons and the cloud box's portrait (Phase 5).~~ Done 2026-12-12 ([docs/TEXT.md](TEXT.md) §3, §5):
    - **Found.** `0x4723e0(k, x, y, 32)` takes the pen truncated (`_ftol`, the call at `0x4728b6`) and draws common
      image 26 (its record at `+0x1fb0`, 312 bytes each) by `0x421a20` from a jump table of cells. The portrait: message
      1063 (`0x44b29f`) stores its argument at the voice's `+0x28`, which each line's start sets to −1 (`0x471ca2`);
      `0x49b430` maps 0..5 through a jump table to the HUD sprite table at `0x4cde50` (entry 22), sprites 21, 22, 24,
      25, 26, 23, drawn at (35, y + 15 rounded) after the clouds.
    - **Ported.** `src/text.c` `button_icon` in `textbox_draw`; `src/voice.c` `Voice.portrait`, `voice_portrait`;
      `src/view.c` message 1063 and the portrait after `text_cloud_box`.
    - **Checked.** No subtitle uses an icon and no script sends 1063, so the 15 levels' 60 s logs are byte-equal to
      step 118's. With the portrait forced to 2 for a test, Level_01 at 15 s shows sprite 24 at the clouds' left edge.
120. ~~Her loss, SaveAuto and the reset list (Phase 5).~~ Done 2026-12-12 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §14):
    - **Traced.** An `out/` tracer of the controller `0x44baf0` (state, clock, her `+0x25c`, `+0x2e8`, `+0x300`,
      `+0x2ec`, `+0x2f4`, `+0x408`, `+0x414`, the fader), with breakpoints on the loss, the fade, SaveAuto, her start
      and the reset list's functions, her feet moved into Level_03's pit (volume 692).
    - **Found.** Message 1020 (the pits' volumes, 170 sends) is her loss of kind 1 (`0x453890`), and 1030 is SaveAuto
      (`0x451120`, then the list cleared). The controller counts 1 s from her start, then waits for her state 2,
      counts her `+0x300` (0.5 for kind 1), fades at 0.5 and respawns at 0. The respawn: she leaves the volumes,
      message-mask bit 1 for two updates, the reset list's slot 2s, the NPCs' reset, and her start `0x44b760` from
      `+0x408`/`+0x414` with the 2DCAMERA's saved fields. The list's appenders are types 20, 22, 320 and message 306.
    - **Ported.** `src/view.c` (`player_save`, `player_loss`, `lose_tick`, `player_respawn`, `player_restart`, the
      reset list with type 20's and 320's slot 2), `src/player.c` (`player_set_state`, the start's `+0x2e8`, `+0x2ec`,
      state 0), `src/camera.c` (`cam_follow`); `--anim-log` SAVE, LOSS, LOSE, FADE, RESPAWN, RESET.
    - **Checked.** The pit test gives the same sequence as the original, and the saved y and direction are equal
      (x, z: her place at the save's tick). The Level_07 test resets both seeds taken. The 15 levels' 60 s logs are
      equal to step 119's but for the new lines (a LOSE on each level, SAVE on Level_02, 03, 08).
    - **Not done.** The fade (type 210), losses of kinds 2–4, the pool `0x459fe0` resets, the level-specific camera
      fields of `0x44b760` (as at the level's start), the music request of her start (`0x456ce0(1)`).
121. ~~The fade of her loss (Phase 5).~~ Done 2026-12-12 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §14.1,
    [docs/PARTICLE.md](PARTICLE.md) §14):
    - **Traced.** `out/b121/lftr.py`: her feet moved into Level_03's pit at 4 s (as step 120), then at the end of
      `0x45bea0` (`0x45c452`) the camera locals, `+0x180`, `+0x184` and the three objects' `+0xc`, axes and scale; the
      billboard spawns (`0x490e5b`) and each billboard update's end (`0x490fb9`), all as `%.9g`.
    - **Found.** Type 210 (`0x45bbe0`, vtable `0x4bd510`), one per level 1–8, gets three ice-cream cones by message
      455 (456 and 457 are never sent). Its tick `0x45bd10` (Game::Frame `0x40317c`) swings them in front of the
      camera over the fade's 2 s, turned by u π, object 1 upside down from below, scale 0.09 tan(fov/2)/tan(17.5°).
      Its first frame starts 3 timers per object (`0x490d40`, `0x490df0`): a billboard of image 51 every 0.2 s for
      1 s, flying 300 up (or down) from the moving object (`0x490ea0`, `0x489640`). The respawn's `0x487a50` does not
      empty the pool (`0x48d630` calls each entry's `+0x18`, which nothing sets), so they live on. The x87's precision
      control does not round `fsin`/`fcos`: the tangents are the extended quotient rounded once.
    - **Ported.** `src/lossfade.c` (`lossfade_place`); `src/particle.c` (`part_lossfade`, `lossfade_t`, `lossfade`,
      `way_frame`, `quat_matf`); `src/view.c` (`World.lf`, messages 455–457, `lf_start` from `lose_tick`, `lf_tick`,
      `lf_place` from camera 0's holder, `player_respawn` no longer clears the pool and stops sound event 0x61);
      `--anim-log` LFADE, LFCAM, LFOBJ, LFEND.
    - **Checked.**
      - A harness (`out/b121/chk.c`, which includes the port's `lossfade.c` and `particle.c`) on the original's
        inputs: all 522 placements (position, axes, scale) and all 3,510 billboard updates (position, grey) bit for
        bit. With the sine and cosine rounded to floats first, the scale was 1 ulp off in 351 of the 522.
      - The port's run on the original's frames (`--vm-frames`): its loss comes one frame earlier (427 against the
        original's fade at 429: her fall after the `--set-pos`). The billboards come in five bursts of 9 at 429, 449,
        470, 491 and 511 against the original's 429, 450, 470, 490 and 511.
      - Shots at 4.36, 4.6 and 5.2 s of the pit test: the cones come in, cover the screen, and the stars fill it. Not
        compared with the original's picture. Shots of Level_01, 03, 07 and 08 at 15 s byte-equal to step 120's.
      - The 15 levels' 60 s logs are byte-equal to step 120's (no loss in them; the first build broke every
        dialogue: the new cases sat between 372 and the 373 it falls into).
    - **Not done.** The fade compared on screen with the original's. The dialogue's camera in `--time` runs (step 122).
122. ~~The dialogue cards' camera object (Phase 5).~~ Done 2026-12-12 ([docs/DIALOG.md](DIALOG.md) §2, §4, §6):
    - **Found.** `0x45c920` computes s as `0x45bea0` does (`0x45ca54` .. `0x45ca8c`): fov × π/360 in float, `fsin` /
      `fcos` divided by `fdivp` for each tangent, then the float quotient. The port took it in doubles. The position's
      sums (`0x45caad` .. `0x45cb43`): eye + (100 s) c0, then (−190 s) c1, then 540 c2, each product and sum a float,
      as the port had them.
    - **Ported.** `src/dialog.c` `dialog_scale` (s, also used by `lossfade_place`); `src/view.c` `cam_obj`: the camera
      object is camera 0's holder once the game camera runs (as the fade's since step 121), else `World.cam`, for the
      dialogue's tick, its DCAM/DCARD log and the fade.
    - **Checked.**
      - dialcmp `--view-only` (Garden 25 s, Level_06 22 s): the same events as before; Garden's first DCAM and DCARD
        lines equal to the original's in every printed digit; Level_06's follow its camera (pitch 0.003 off, the fov
        ramp 0.1 s early). Before, the cards stood in front of the free camera's corner.
      - The 15 levels' 60 s logs: only DCAM and DCARD lines differ from step 121's (on the 12 levels with a dialogue;
        Level_01, Level_07 and MG_06 byte-equal).
      - Step 121's harness with `dialog_scale` linked in: 522 of 522 placements and 3,510 of 3,510 billboards still
        bit-exact.
      - Window shots (Garden at 6 and 12.5 s: within 2 levels, around the card; Level_06 at 7 s: 4,380 pixels over
        2 levels spread over the scene, against 2,277 between two runs of the same exe).
123. ~~The gas jets, type 280 (Phase 5).~~ Done 2026-12-12 ([docs/GASJET.md](GASJET.md); [PARTICLE.md](PARTICLE.md)
    §15; [TOOLS.md](TOOLS.md) §6.2). A playtester found damaging terrain that did not hurt her.
    - **Found.** Eight places in the exe call her slot 36, the hurt. The port had three: the swarm, the NPCs' contact
      and her contacts. Type 280 (89 objects on seven levels; "Jet de gaz") was not ported at all. Each jet blows
      puffs of list T along its marker (`0x460b10`: 5 `rand()` a puff) and hurts her with kind 0 inside a cone (`0x461450`).
      The cone runs from the source along the marker; it is speed² / 140 + 125 long, or as message 470 [7] gives it,
      and its radius grows from 30 to 250 (470 [8]). The scripts switch the hurt on and off with 470 [6]. The puffs'
      update `0x460f00` slows them across y, lifts the slow ones, grows them and fades them out, and their quads go into
      a batch per jet (`0x461740`, `0x4875e0`).
    - **Ported.** `src/gasjet.c` (the init, message 470, the tick, the puff, the cone), `PART_T_JET` in
      `src/particle.c`, the list and the hooks in `src/view.c` (`jet_make`, `jet_tick`, `jets_batch`, the draw).
      The jets tick only for the frame's listed objects: not before the port's first list, nor in the first frame
      under page 0x20.
    - **Checked.**
      - `out/b123/jttr.py` traces the original and `out/b123/chk.c` runs the port's functions on the traced inputs.
        Level_02, her feet set in front of jet 756 at 4 s: 50 cone tests (3 hits), 514 emissions and 7,591 puff
        updates, all bit-exact.
      - wadecmp: the hurt at 4.00 s in both.
      - randcount: the jets' draws are 400 / 400 on Level_05 (20 s), 202 / 200 on Level_08, and none in either on
        Level_04 (10 s).
      - The 60 s logs: equal on the eight levels without jets; on the others they differ only in the JET lines and,
        where jets are in view, the rand() stream.
      - A Level_05 shot shows the steam.
124. ~~The key: the bonus collectors and their lock's sequence (Phase 5).~~ Done 2026-12-12 ([docs/COLLECT.md](COLLECT.md)
    §6; [HUD.md](HUD.md) §7; [PARTICLE.md](PARTICLE.md) §16; [VM.md](VM.md) §6). A playtester found that the key did
    nothing.
    - **Found.** The KeyFinder leads her to a lock's bonus collectors (type 22), but the port ran none of type 22:
      480 and 481 (its list) were dropped, 482 always answered 0, 0, message 300 took nothing, and the lock's fill and
      sequence (`0x467100`, `0x467140`, `0x4674a0`) were missing. So a key could not be taken, and the scripts
      waiting on 482 for all keys never went on.
    - **Ported.** Type 22's list, take (0.75 s, the reset list), tick (the crossing of 0.5625, the fill, the count)
      and reset; its sparkles `0x494bb0` and its take's `0x494e70`; the lock's fill and its five states (the VM held,
      the placed object shown and played, sounds 0x18..0x1a, its fade and detach, the camera on the lock and back to
      her), with four camera entry points on raw vectors in `src/camera.c`.
    - **Also fixed.** The 512-step cos / sin tables (`0x4895f0`) take the angle product rounded to a float: the
      original's memory holds that in all 1,024 entries; the port had 299 cosines and 288 sines one step off.
    - **Checked.**
      - `out/b124/ktr.py` traces the original on Level_03 with her feet set on collector 164 at 17 s: the take, the
        crossing, the fill (0.74 s after the take; the port's 0.75 s), the lock's eye and look-at equal to the printed
        digits, the states' lengths equal (1, 0, 2.5, 1, 1 s).
      - `out/b124/chk.c` replays the original's sparkle inputs through the port: 78 calls with 56 sparkles and 40
        take steps with 8 sparkles, all bit-exact (3 sparkles were one step off in y before the tables' fix).
      - The 60 s logs against step 123: the new KEYLIST lines on the six levels with collectors; the pickups' orbit
        sparkles move by 0.01 on Level_04, MG_01, 03, 05 and 06 (the tables); nothing else.
125. ~~MG_02's game: types 70 and 71 and the sprite module (Phase 5).~~ Done 2026-12-12 ([docs/TOWN.md](TOWN.md);
    [GASJET.md](GASJET.md) §10). The roadmap listed type 70's slot 33 among the hurt's other callers.
    - **Found.** MG_02's 91 bonuses (type 70) and its game (type 71, object 55) were not ported: the rounds' messages
      370 and 371 were dropped, nothing was drawn, no icon could be taken nor trap trodden on, and a round's variable
      was never set. Of the hurt's other callers, `0x45b2c0` is a projectile pool that only type 10 fills, and no
      script makes one.
    - **Ported.** Type 70's init, reset, tick, test and counts; type 71's handler, its four states (the fail's fade and
      her start again from the save, the end's variable) and its HUD (sprites 16 and 17 with their counts); the save
      `0x450fa0`; the hurt's kind 1 (no push direction); the sprite module `0x491a20..0x492250` (the icon, its shadow,
      the traps' flash, the marks' glows `PART_SPR_GLOW`, its clock) and the 32 ripples' timers.
    - **Checked.**
      - `out/b125/ttr.py` traces the original on MG_02 with her feet set at 21 s on bonus 63's icon and on one of its
        traps: the hits (the marker, the time), the save's position and facing, and the game's counts equal to the
        printed digits.
      - `out/b125/mc.py`: 1,848 marks made for type 70 at load in both.
      - The 60 s logs against step 124: the 14 other levels byte-equal; MG_02 gains the TOWN and glow lines, and its
        rand() stream moves (types 120, 130 and 360, which also draw from it, are not ported).
      - shotcmp on MG_02 at 23 s: the HUD's two counts in the original's places.
126. ~~The clouds: types 230, 231 and 232 (Phase 5).~~ Done 2026-12-12 ([docs/CLOUD.md](CLOUD.md)). A playtester
    found the clouds missing before Level_01's first locked gate.
    - **Found.** The 176 clouds (83 on Level_01, 89 on Level_08, a few on Level_03 and 07) were not ported. The port
      drew their model's mesh, which the original never draws (slot 3 `0x487f00` passes bit 4 on to nothing), as
      hard-edged shards. Their init's 97 rand() a cloud were not drawn, and the clouds' press boxes were solid to her
      sweep, where the original's no-collide list lets her through.
    - **Ported.** The type's sizes and picture `0x488900`; the init `0x488090` (the press box's top face, shrunk, 15
      puffs at its edges' middles and random points); slot 3's count and its batch (the wobble `0x488580`, the
      camera-facing puffs `0x4885d0`, the texture list's frame); the render loop's slot 3 call after the walk; player
      0's no-collide list `0x4799d0` and its bit 0x40 around her sweep.
    - **Checked.**
      - `tools/randcount.py`: the original's cloud init draws 8,051 rand() on Level_01 and 145 on Level_07, in the
        first tick, the port's counts.
      - Shots before Level_01's first gate: the puffs under the key and beside the gate as in the retail picture;
        Level_07 and Level_08's night clouds; Vulkan agrees with D3D11.
      - Her feet set above a cloud at 60 s: she lands and stands on it in both builds.
      - The 60 s logs against step 125: the 11 levels without clouds byte-equal; the four with clouds gain CLOUDINIT
        and NOCOL lines and their rand() stream moves. The A/B tools: sound closer on Level_01 (116 to 97) and
        Level_07 (839 to 642); Level_07's animation and blend scores worse (5.8 to 16.8, 0.03 to 15.8), its stream
        being off by the 1,800 draws of `0x498e80` (not ported) either way.
127. ~~The blowers: type 170 and its leaves (Phase 5).~~ Done 2026-12-12 ([docs/WIND.md](WIND.md); [PARTICLE.md](PARTICLE.md)
    §18). The roadmap listed `0x498e80`'s 1,800 draws at Level_07's load among the rand() users not ported.
    - **Found.** `0x498e80` is the init of the FX "WindyLeaf" of type 170, the "Blowing Instance": 71 fans and vents
      on seven levels that blow along a marker. None of it was ported: messages 430..432 were dropped, nothing
      blew, no leaf flew, and the updrafts that carry her (Level_04's pulsing vents, Level_07's red fans,
      Level_08's slanted ones) did nothing.
    - **Ported.** The class (the list `0x5594b8`, the ctor's defaults, slots 1 and 2 each starting the leaves, the
      handler: the cone on its marker, the wind on or off with its ramp, the leaves alone; the tick: the strength,
      the sphere, the sound 0xc / 0xd); the leaves (`0x498e80`, `0x499180`, `0x499840`: billboards or quads turned
      by their own matrix, spiralling along the cone); her push in her physics (`0x46a560`: the nearest cone, 300
      deeper to enter than to stay; her step + way × dt × 400, request 47, the jumper's reset, sounds 0x15, 0x16,
      0x68/0x69, 0x71).
    - **Checked.**
      - `tools/randcount.py`: the original's `0x498e80` draws 1,800 on Level_07 and 1,020 on Level_01 in the first
        3 s, as the port.
      - `out/b127/wtr.py` traces the original with her feet set in a cone; the port on its frames: her step after
        the push equal in 111 of 111 frames on Level_04 and 198 of 198 on Level_08 (a slanted blower, and the next
        one catching her), the enter and leave times equal through two of Level_04's fan cycles.
      - `out/b127/chk.c` replays the traced leaves through `src/particle.c`: Level_08's quads (44 inits, 1,074
        steps) and Level_04's billboards (291 inits, 691 steps), 42,000 leaves, all bit-exact.
      - The 60 s logs against step 126: the 8 levels without blowers byte-equal; the 7 with them gain the WIND
        lines and their rand() stream moves (type 240's FX `0x490fc0` and others still keep it off the
        original's).
128. ~~The pinwheels: type 240 and its glitter (Phase 5).~~ Done 2026-12-12 ([docs/PINWHEEL.md](PINWHEEL.md);
    [PARTICLE.md](PARTICLE.md) §19). The roadmap listed type 240's FX `0x490fc0` among the rand() users not ported.
    - **Found.** Type 240 is the pinwheels along Level_07's path (75, and 5 on Level_03). The port drew them, but
      none of the glitter they throw from their six arms. Its timer `0x491060` is the original's busiest rand()
      user on Level_07: 1,092 draws in its first 10 s. The scripts' message 465 (on) carries the object alone, and
      the dispatcher dropped such one-argument messages unless listed.
    - **Ported.** The class: the ctor and slots 1 and 2, 465 / 466, the tick (the sphere test of radius 120, the FX
      started again every tick while unseen, sound 0x1c in and out of view), slot 18's stop. The FX: a timer of list
      T held while the object is seen. It writes the object's distance to the eye and, every 0.05 s, throws a
      billboard from each marker with bit 1: near, image 51 flying 100 out in 0.3 s, growing and fading; far
      (beyond 2,449.5), one held round of image 57. Also `0x4372c0(mask, out, idx)` for any mask and index.
    - **Checked.**
      - `out/b128/ftr.py` traces the original (and takes the shim's picture); `out/b128/chk.c` replays the trace
        through `src/particle.c`. On Level_07 from its start: 3,414 near updates and 360 billboards made, all
        equal. With her feet set back so that the first pinwheel is far: 1,836 near and 366 far updates and 228
        billboards made, all equal.
      - The picture at 3 s from the original's camera: the glitter as in the original's.
      - The rand() stream: 120 draws a second in the port against the original's ~109. The round is the same; the
        timer's clock is set back to the period, not carried over, so the frame length decides how often it
        throws (Next steps 5).
      - The 60 s logs against step 127: 13 levels byte-equal. Level_03 gains its init timers, and Level_07 the
        sparks, sound 0x1c and a moved rand() stream. Tool 4's controller `0x48b1a0` (5 draws) is the last of
        the original's Level_07 callers in its first 10 s that is not ported.
129. ~~Tool 4's controller: the butterflies about her (Phase 5).~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md) §10.6;
    [PARTICLE.md](PARTICLE.md) §20). The roadmap listed tool 4's controller `0x48b1a0` as the last of the original's
    Level_07 rand() callers in its first 10 s that was not ported.
    - **Found.** `tools/randcount.py` on all 15 levels (30 s each): every level draws 105 rand() in tool 4's
      controller before its first frame (her ctor's 30, then 25 in each of her three starts), whether or not tool 4
      is ever picked. The controller is five little butterflies (images 58..60) that fly about her while tool 4 is
      picked, each two flapping wing quads in list 4, fading out in 0.25 s when it is put away, with two sparkles
      at each when it is picked. None of it was ported.
    - **Ported.** `src/flutter.c`: the ctor `0x48b1a0`, the reset `0x48b220` / `0x48b540` (her creation's start,
      both starts of her begin, her start after a loss), the frame `0x48b450` (first of her slot 4's controllers),
      the step `0x48b2e0` with the angle helpers, the wings `0x48ad70` (drawn among list 4's entries after the
      clouds), the sparkles' check `0x48b550`; `part_flutter_spark` and its update `0x48b640` in `src/particle.c`.
    - **Checked.**
      - `out/b129/btr.py` traces the original on Level_07 with tool 4 picked at 4 s, put away at 9 s and picked
        again at 10 s; `out/b129/chk.c` replays 719 frames, the last start and 3,590 butterflies' wings through
        `src/flutter.c`, all bit-exact; 623 of 623 sparkle updates equal.
      - The viewer's three resets are at the original's places, and its stream is at the original's count after
        the first two (55 draws). By her begin the viewer is 193 draws behind the original (2,242 against
        2,435): `out/b129/win.py` puts them on types 130 and 360's sprite markers (`0x491de0` from `0x45fd90`, 28
        calls, and `0x466600`, 12 calls, with `0x491e40`), not ported. This gap was there before this step.
      - Shots: the butterflies by her as in the original's at 5 s; Vulkan equal to D3D11.
      - The 60 s logs against step 128: on all 15 levels only the FLUTR lines are new, and the rand() stream moves
        by the 105 draws.
      - The A/B tools: Level_07's blend score from 15.75 to 0.03; its animation score from 5.91 to 38.59 and
        Level_06's from 18.35 to 29.27; sound on Level_01 152 to 196 and Level_07 659 to 860. With the 193 draws
        of types 130 and 360 still missing, these scores are not a measure of this step.
130. ~~A playtester's report: the trees she plants have no collision.~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md) §7.3–7.5).
    - **Found.** Two kinds of object appear at run time: the wand's replacements (§9) and tool 1's dream plant (§7).
      The wand's are placed in the level: they are in the `.col` refs of their cells (Level_07's two trees, model 18,
      and its 48 flowers, model 34; Level_08's the same), and on Level_07 she walks into tree 877 after bush 123's
      conversion and stops at x 101831, as before against the bush. The dream plant's leaves are the platforms she
      climbs, and the message 360 handler `0x46d1a0` sets `+8` bit `0x20` on both (`0x46d1fe`, `0x46d20c`), which
      puts them on the frame's dynamic list wherever the plant moves them. The port set the bit on the plant alone,
      so the floor and the walls never saw the leaves: she fell through them.
    - **Fixed.** Message 360 sets `Obj.moves` on both leaves.
    - **Checked.**
      - Her feet set above leaf 49 at 8.5 s after "6:USE" on Level_07: the original (a wandcmp copy logging every tick)
        and the port both land her on it at 8.9 s and ride its soft press between y 164 and 181; the step-129 exe
        drops her through to the ground (y -2.9).
      - plantcmp "6:USE 9.5:USE" on a fresh run of the original under its frames (`--vm-frames`): plant 46 at 6.29 s
        and plant 47 at 9.80 s as in the original, positions and probe within 0.011 (both builds). Running free, the
        port now finds no room at 9.5 s: leaf 50, 2.8 lower than in the original because of the frame lengths
        (§7.5), touches the probe's cylinder at +150.
      - The 60 s logs against step 129: byte-equal on all 15 levels.
131. ~~The sprite module's other users, types 360 and 130 (the ROADMAP's "types 130 and 360's markers", the 193 draws
    Level_07's load was behind by her begin).~~ Done 2026-12-13 ([docs/TOWN.md](TOWN.md) §4.4,
    [docs/PARTICLE.md](PARTICLE.md) §21).
    - **Found.** Type 360 (66 lightning marks on Level_02, Level_03 and Level_07) and type 130 (11 bags of icons on
      Level_02, Level_03, Level_07 and MG_02) were made without their marks. Nothing drew them, and their load's
      rand() was missing: 6 a mark, 35 a bag. MG_02's game carries its bag on a ride (message 400) and drops it
      (401). When the bag lands it sets the game's variable, so the port's MG_02 never had the bag fall.
    - **Ported.**
      - Type 360: the init (`0x466600`) and the flash in its tick (`0x466640`).
      - Type 130:
        - the init `0x45fd90` and the handler `0x460260`;
        - message 400's inverse in `0x4602b4`'s order;
        - the tick `0x45fdf0` (the carry, then the fall onto the floor);
        - the landing's variable, burst and sample, and the render `0x460000`.
      - In the pool (`src/particle.c`): the burst `0x492420` and its update `0x492560`, and the following glows
        `0x4922b0` / `0x492360` (`src/sprite.c`).
      - The frame's sprite quads are now cleared before the pool's frame, so the pool's flashes are kept.
      - `--anim-log` gains BAG, BAGLAND, M400, OFF and BURST lines on MG_02, and RANDEND (the seed at the end) on
        every level.
    - **Checked.**
      - `out/b131/btr.py` traces the original on MG_02. Under its frames (`--vm-frames`) the bag is carried from
        12.25 s: 218 of 218 carry ticks and 108 of 108 fall ticks are bit-exact. It lands at 15.50 s at
        (1179.969, 251.224, −1244.177), as in the original.
      - The burst: `out/b131/chk.c` seeds the port's burst with the original's traced holdrand and point. All 20
        entries are bit-exact: position, way and mark.
      - randcount at 30 s, the port against the original's census:
        - MG_02: 10,223 against 10,244;
        - Level_02: following glows 150 against 149; MG_02's 77 against 77; still glows 438 against 439.
      - shotcmp:
        - Level_01 and Level_02 match.
        - Level_07 shows the lightning marks' flashes at the original's places.
        - MG_02 at 24 s shows the pieces at the original's places. The original fogs the far house and the pieces;
          the port does not (the fog, left in the ROADMAP).
      - The 60 s logs against step 130:
        - 11 levels byte-equal apart from RANDEND;
        - Level_02, Level_03, Level_07 and MG_02 gain the marks' draws, so their rand() stream moves;
        - MG_02 gains the bag's lines.
132. ~~The rand() users of the Garden, Level_01 and Level_03 (the ROADMAP's `0x496610`, `0x4967d0`, `0x496730`,
    `0x4968b0`).~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md) §10.7).
    - **Found.** They are type 302, the butterfly areas (class `0x466ce0`): 4 on the Garden, 16 on Level_01 and 1 on
      Level_03, each given its butterflies by message 490. The port made the objects but dropped the message, so
      nothing flew and the load's rand() was missing: 5 draws a butterfly, 1 more for its size. The butterflies are
      tool 4's (step 129): the same wings and step, their targets random points of the object's box.
      The other rand() users the census lists by these levels are types 301 (`0x496e90`, `0x4970a0`) and 303
      (Level_08's `0x496a60`, `0x496b60`, `0x49d650`), left in the ROADMAP.
    - **Ported.**
      - In `src/flutter.c`: the set `0x496730`, the reset `0x4967d0`, the goal `0x496610` and the step `0x4968b0`.
      - In `src/view.c`: the class (ctor, slots 1 and 2, the handler `0x466ea0`'s 490 / 491, the tick `0x466e60`).
        Their wings go to list 4 with tool 4's. `instance_rot` gives the owner's axes as LoadIns builds them.
      - `--anim-log` gains AREA (the set) and AREAF (each tick of a seen area) lines.
    - **Checked.**
      - `out/b132/atr.py` traces the original's sets and ticks as raw words; `out/b132/chk.c` replays them through
        `src/flutter.c`:
        - Level_03, 6 s: the set and 102 ticks of 20 butterflies bit-exact;
        - Level_01, 4 s: 16 sets and 81 ticks bit-exact, the boxes turned and scaled.
      - Level_03's stream after the set equals the original's. On Level_01 the port is 953 draws behind before the
        first set (`0x4889d0`, not ported).
      - Under the original's frames Level_03's area first ticks at 1.27 s, as in the original.
      - randcount at 30 s, the port's gain against the original's callers: Level_03 1,487 (1,464), Level_01 1,263
        (1,256), Garden 249 (240). The Garden's areas are not seen in 30 s, in both.
      - shotcmp of Level_03: the little butterflies above the platform, as in the original's.
      - The 60 s logs against step 131:
        - 12 levels byte-equal;
        - the Garden, Level_01 and Level_03 gain the AREA lines, and their rand() stream moves.
133. ~~The rand() users of the Garden and Level_01, type 301's `0x496e90` and `0x4970a0` (the ROADMAP's "class
    `0x467fb0`, messages 485..488").~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md) §10.8).
    - **Found.** Type 301 is a beehive: one on the Garden (a stump, object 619), three on
      Level_01. Each sends out ten bees (billboards, pictures 70 and 69 by turns) when the scripts' volumes send
      message 486 [obj, 1], and calls them home with 486 [obj, 0]. While they are out the hive buzzes (sound event
      0xb, looping, its volume ramped). The port made the objects but dropped messages 485..488, so no bee flew, no
      buzz played and the load's draws were missing: 30 a set (three sets a hive), 10 a 486.
    - **Ported.**
      - In `src/flutter.c`: the bees `0x496e90` (the set), `0x4970a0` / `0x496fb0` (the targets), `0x497500` ..
        `0x497570` (the calls), `0x4975b0` and the tick `0x4971d0` with its billboards.
      - In `src/view.c`: the class (ctor, slots 1, 2 and 18, the handler `0x4682c0`, the tick `0x4681b0` with the
        sound's start `0x468400`, volume `0x468460` and stop `0x4683d0`). The bees go to list 4 with the frame's
        other billboards. Messages 487 and 488 carry no argument and pass the dispatcher.
      - In `src/sound.c`: `snd_set_volume` (the manager's slot 0x28 `0x42e870`) and `snd_stop` (`0x42cb70`).
      - `--anim-log` gains HIVE (the make, with its position and way, and each message), HIVEF (each tick of a seen
        hive) and HIVESND lines.
    - **Checked.**
      - `out/b133/ktr.py` traces the original's sets, messages, ticks and billboards as raw words; `out/b133/run.sh`
        replays them through `src/flutter.c`:
        - the Garden, dropped through volume 66 at 2 s: 3 sets, both 486s, 1,029 ticks and 3,556 billboards
          bit-exact;
        - Level_01, set by 2282 at 62 s: 6 sets, 2 486s, 204 ticks of the three hives and 1,660 billboards
          bit-exact.
      - The 486's wait of each bee first missed by an ulp in two of ten bees: the constant `0x4bf0ac` is
        0.0300000012 (`0x3cf5c290`), not 0.03f.
      - The stream after each set and 486 equals the original's (30 and 10 draws). In 30 s (the logs' RANDEND, out/b132/nd.py) the port
        gains 89 draws on the Garden and 285 on Level_01 (the original's callers: 90 and 290; other callers move with the
        stream).
      - Under the original's frames, the Garden's hive ticks from 3.64 s to 12 s in both (1,029 ticks), and the buzz
        starts at 2.02 s. The first 20 ticks equal; then the stream (other callers) gives other targets.
      - The original's shot: the bees about the stump's top.
      - The 60 s logs against step 132:
        - 13 levels byte-equal;
        - the Garden and Level_01 gain the HIVE lines, and their rand() stream moves.
      - ab.py: only soundcmp Level_01 differs (|d| 229.4 → 191.9).
134. ~~The rand() users of Level_02, Level_04 and Level_05, type 11's `0x46f240` (the ROADMAP's census: 474, 42 and
    132 draws).~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md) §10.9).
    - **Found.** Type 11 is an exploding box: 79 on Level_02, 7 on Level_04, 22 on Level_05. When she stands on one
      the script sends 345 (a burst of 8 billboards and a sound), then 340 1 s later: the box breaks into its pieces,
      which fly out, spin, bounce on the ground below and fade over 2 s, and it comes back 3 s later. The scripts keep
      the boxes at difficulty 4 alone (1180 [obj, 16]); at the others they are detached and inert. The port made the
      objects but dropped the class, so the load's 6 draws a box were missing, and at difficulty 4 she stood on boxes
      that never broke.
    - **Ported.**
      - In `src/crate.c`: the init `0x46f240`'s arrays and parameters, slot 2's part on the arrays, the break
        `0x46f8f0`'s velocities and spins, and slot 3 `0x4701e0`'s two loops (the pieces' turn, offset, fall and
        bounce; their matrices), in the original's float order.
      - In `src/view.c`: the class (slots 1, 2, 3, 6 and 7 `0x4701c0`, messages 340 and 345, which carry no argument
        and pass the dispatcher). The pieces are placed into the pose wherever the box is posed in state 1, and move
        in the first pose of a frame whose clock has run.
      - In `src/particle.c`: the burst `0x492de0`, its timer `0x492e20` and its billboards `0x492c80`.
      - In `src/level/ins.c`: N+0x10, N+0x20 (InsNode.group) and N+0x60 (InsNode.center), which the break reads.
      - `--anim-log` gains CRATE (the make, 345, 340 with the ground, each state) and CRATEF (each step of the pieces)
        lines.
    - **Checked.**
      - `out/b134/btr.py` traces the original's inits, resets, messages, ticks and poses as raw words, with the draws;
        `--diff 4` sets the difficulty at the load. `out/b134/run.sh` replays them through `src/crate.c`: Level_02 at
        difficulty 4, set on box 0x285 at 3 s, 12 s: the 79 inits, the break and its 148 poses bit-exact. The
        trace's N+0x60 equal the loader's.
      - The port's run of the same (`--difficulty 4 --set-pos 3:55803,2330,12546`): 345 at 3.26 s, 340 at 4.26 s with
        the ground 925.176758 (the original's), states 2 and 3 at 6.26 and 6.27 s, back at 9.28 s; the original's
        at 3.36, 4.37, 6.37, 6.38 and 9.38 s (she lands 0.1 s sooner). 201 steps of the pieces in the 2 s.
      - The inits step the load's stream by 6 draws a box: 474, 42 and 132.
      - The 60 s logs against step 133:
        - 12 levels byte-equal;
        - Level_02, 04 and 05 gain the CRATE lines, and their rand() stream moves.
      - ab.py: no key number differs from step 133's.
    - **Left.** `+0x164` bit 0x800 (her aim), messages 342..344 and 346 (no script sends them), and `0x46f7b0`, the
      hit and the break from the projectile pool, which never runs. A shot of the break: `--shot-at` without `--press`
      shows the start camera, not her.
135. ~~The rand() user of Level_02, type 370's `0x466130` (the ROADMAP's census: 30 draws).~~ Done 2026-12-13
    ([docs/SOUND.md](SOUND.md) §12).
    - **Found.** Type 370 is a sound emitter: Level_02's 15 instances of model 23, whose mesh node 2 flies a loop in
      its 15 s animation. Its init starts a sample of the 1130 table (rand() % 2 + 5) looping for good at the object.
      Its slot 4 moves that loop onto the node and plays a one-shot (rand() % 3 + 7) every rand01 × 4 + 2 s. Slot 4
      runs from the walk `0x402990`'s third loop, for the listed objects whose cull passed. The port dropped the
      class, so the load's 2 draws an emitter were missing and Level_02 had none of these sounds.
    - **Ported.**
      - In `src/view.c`: slot 1 `0x466130` (`emit_make`) and slot 4 `0x4661a0` (`emit_tick`, with `0x4353f0(out, 2,
        1)`'s point). `walk_slot4` is the walk's third loop, after `walk_pose`.
      - In `src/sound.c`: `snd_set_pos`, the voice's `+0x64`.
      - `--anim-log` gains EMIT (the make, each one-shot) and EMITF (each tick) lines.
    - **Checked.**
      - `out/b135/str.py` traces the original on Level_02, set at 3 s on box 0x285's place, 12 s:
        - the 15 inits: the same samples, clocks and stream as the port's;
        - 1,896 ticks of emitters 0x12a and 0x12c;
        - `out/b135/ck.py` steps their clocks in float32: 1,894 of 1,894 steps and 5 fires.
      - Under the original's frames (`--vm-frames`, `--set-pos 3:55803,2330,12546`), `out/b135/pair.py`:
        - all 1,896 points of the flying node are bit-exact;
        - the clocks are equal up to the first fire;
        - the first one-shots fire in the original's frames (3.96 and 4.67 s); their samples then differ by the
          stream alone.
      - In a free run from her start no emitter is seen in 60 s, in both. The original's census at 30 s has the
        inits' draws alone.
      - The 60 s logs against step 134:
        - 14 levels byte-equal;
        - Level_02 gains the EMIT lines and 34 draws in 60 s (the 30 inits; the rest move with the stream).
      - ab.py: no key number differs from step 134's.
136. ~~A playtester's report on 0.3.0: the moving cloud before Level_01's gate does not move, and the pickups that are
    not seeds show the seed's picture over their own.~~ Done 2026-12-13 ([docs/FORMAT_INS.md](FORMAT_INS.md) §4.1,
    [COLLECT.md](COLLECT.md) §1).
    - **Found.**
      - The cloud is a lift: its instance has a trajectory, and the script sends 11 [0x6e6, 0, 400, 1] at the load.
        Messages 10, 11, 12 and 17 of the base handler `0x43a7d0` start, loop, pause and resume an instance's path. The
        clock `0x4438a0` then moves it along the path each time it poses it (`0x43fe40`). The port dropped the
        messages, so no path ran: the moving platforms of Level_01, 03, 04, 05, 07 and 08 stood still.
      - The pickup classes' slot 3 is the stub `0x402ff0`, so the original never draws their model. The port drew it.
        All of Level_01's 709 pickups share model 46, whose material is the seed.
    - **Ported.**
      - In `src/view.c`: `traj_msg` (10, 11, 12, 17, with the start point and the re-cell) and `traj_step` (`0x43fe40`
        in `obj_clock`, in the original's float order). The bit 0x20 it sets is Obj.moves: the dynamic list.
      - `traj_fresh`: the queries' slot-3 call on a stale pose (the floor, the walls, the ray) runs the clock for an
        instance with a path, so she tests a platform where it is in this frame.
      - `draw_obj` skips the pickup types (`slot3_stub`).
      - `--anim-log` gains TRAJ and TRAJF lines.
    - **Checked.**
      - `out/b135/ttr.py` traces the original's follower and starts, and `out/b135/tpair.py` pairs them:
        - under the original's frames, Level_01's lift 0x6e6 is bit-exact in 1,661 of 1,662 poses (20 s); the one
          left is tick 10, the first frame's quarter tick;
        - Level_05's key 153: the starts (reversed, 9,999.99 s at 0 and 6 s at 0.10 s) are the original's.
      - Set on the lift at 60.5 s (`--set-pos 60.5:8050,1100,-90`), she rides it between y 326 and 605. Before, she
        stood at 603.
      - shotcmp of Level_02 at the original's shot: the pink cloud pickup now shows only its picture and glow, as in
        the original; the step-135 build drew a seed over it.
      - The 60 s logs against step 135:
        - 10 levels byte-equal;
        - Level_01, 03, 07 and 08 equal but for the new TRAJ and TRAJF lines;
        - on Level_05 the key 153's place in the key list is its path's end, where message 10 puts it.
      - ab.py: no key number differs from step 135's.
137. ~~The rand() user of Level_01 and Level_08, `0x4889d0` (the ROADMAP's census: 945 and 792 draws).~~ Done
    2026-12-13 ([docs/SWAY.md](SWAY.md)).
    - **Found.**
      - `0x4889d0` is the init of type 220's other class. SetTypeInstance makes the base object for type 220 on the
        Garden alone (`App+0xe4` = 14); on any other level a 0x220-byte object of vtable `0x4bb93c`. Level_01 has
        315 (model 14) and Level_08 264 (model 8): the tufts of grass.
      - The class never draws its model. The first time the render loop poses it, it takes the 4 corners of its
        model's kept UV group (one of the 7 of the data with `keep` set) through the pose. Each frame its top two
        corners then sway along the camera's right, each by sin(phase × 6.28) × 13 % of the width, the phases at
        0.4 a second, and the quad goes to the blended list 4 with the group's material.
      - The port made the base object everywhere, so the tufts stood still, drawn from the `.hsm`, and the load's
        3 draws an object were missing.
    - **Ported.**
      - In `src/level/ins.c`: the kept UV groups (`InsModel.group`) and, for their models, the points with their
        colours (`InsModel.vpt`).
      - In `src/sway.c`: the init `0x4889d0`, message 460 (`0x4894c0`, which no script sends), the corners
        `0x488f40` (with `0x4891d0`, `0x488dc0`, `0x488e40`), the step `0x488c60` and the batch `0x488ab0`, in the
        original's float order.
      - In `src/view.c`: `sway_make` at message 1200, `sways_render` after the clouds', the quads among the blended
        list's entries, and `draw_obj` skips the class's model.
      - Two draws the port was missing at the load, hidden from step 129's census because their helpers were ported
        for other callers: type 102's init (`0x4631a0` → `0x463690` → `0x420010`, one draw) and type 150's glow
        (`0x46d546` → `0x48dfc0`, one draw). Only the draws are ported.
      - `--anim-log` gains SWAY (the init) and SWAYB (the corners) lines.
    - **Checked.**
      - `out/b137/wtr.py` traces the original's inits, builds and steps as raw words; `out/b137/cmpib.py` compares
        the inits and builds with the port's log; `out/b137/chk.c` replays each traced step through `src/sway.c`:
        - Level_01, 4 s: the 315 inits (phases, flips, seeds) equal; the 27 builds' corners, widths and colours
          bit-exact; 2,944 of 2,944 steps bit-exact (phases, sines, drawn points);
        - Level_08, 4 s: 264 inits, 7 builds and 2,071 of 2,071 steps, the same;
        - the same objects build in the first and second frames as in the original.
      - Without type 102's and type 150's draws, Level_01's inits were 2 draws behind from object 0x726 and
        Level_08's 9 behind from 0x796. With them the blowers' inits of Level_05, 06 and 07 take the original's seeds
        too: 6 of 6, 20 of 20 and 6 of 6 (step 136's build: 3, 16 and 0).
      - Shots: Level_01's tufts stand upright and lean; Vulkan equals D3D11 pixel for pixel; shotcmp of Level_01
        shows the grass in both.
      - The 60 s logs against step 136:
        - 10 levels byte-equal;
        - Level_01 and 08 gain the SWAY and SWAYB lines;
        - on Level_05, 06 and 07 the rand() stream moves (blinks, her idle picks).
      - ab.py against step 136's build: Level_01's sound |d| 192 → 131, Level_07's blend |d| 15.75 → 0.03 and tool
        0.43 → 0.36, Level_06's anim 29.3 → 18.2; Level_07's anim 6.0 → 16.7 and sound 739 → 840. Those levels
        changed only by the stream, which now equals the original's at their load.
    - **Left.** The quads on screen against the original's picture, frame for frame.
138. ~~A playtester's report on 0.3.1: she vanished away from her start.~~ Done 2026-12-13
    ([docs/FORMAT_INS.md](FORMAT_INS.md) §9).
    - **Found.**
      - Nothing re-cells the player as she moves: her bit 0x20 skips the clock's relink, and none of her functions
        call `0x413ab0`. Her sector stays the one she was attached in, so the frame's list holds her only while that
        sector is in view.
      - The original does not draw her through the list. Game::Frame's `0x402d90` (`0x403106`) calls slot 3 with 4
        for each player's bodies (`0x452ee0`) every frame, and the render loop `0x402df0` skips the listed objects of
        kind 1. Slot 3 `0x434950` draws nothing when she is detached (`+0x1c` = -1).
    - **Ported.** In `src/view.c`, `draw_models` adds her whenever she is attached, listed or not.
    - **Checked.**
      - Level_01 at difficulty 2, set on the moving leaf 0x52e and on the ground by the pit: drawn now, missing before.
      - The 30 s logs against step 137 byte-equal on Level_01, 03, 07, the Garden and MG_05; Level_03's opening shot
        pixel-equal.
139. ~~Message 115: the objects the floor, wall and ray queries skip.~~ Done 2026-12-13 ([docs/FADE.md](FADE.md) §3).
    - **Found.**
      - The base handler `0x43a7d0` (`0x43a7fa`) sets `+8` bit 0x40 to `on != 0` for [obj, on], and the floor, wall
        and ray queries skip such objects. The port had no case for it.
      - The scripts send [obj, 1] at the load to 184 plain instances (vtable `0x4bc270`, no message 1200, so no fade
        tick or class reset clears it): Level_01's 120 and Level_08's 63 bramble bushes (models 23 and 22, one press
        node each) and one of Level_03's model 17. The port let her stand on the brambles in the pits.
    - **Ported.** Message 115 in `src/view.c`; `--anim-log` gains NOQUERY lines.
    - **Checked.**
      - Level_01, set-pos onto 0xb7 at 61 s: she falls through to -219.7 where step 138 stopped her at -132.8, and the
        pit's loss comes on the same frame.
      - The 60 s logs against step 138 byte-equal on all 15 levels but for the NOQUERY lines (Level_01 120, Level_03
        1, Level_08 63).
140. ~~The rand() user of Level_08, type 303 (`0x496a60`, `0x496b60`; the ROADMAP's census).~~ Done 2026-12-13
    ([docs/TOOLS.md](TOOLS.md) §10.10).
    - **Found.**
      - Type 303 (class `0x467d30`) is Level_08's 25 fireflies: four billboards an object that fly about random points
        over it, each over a pulsing glow (list 5). The port made the objects but no FX, so nothing flew and the
        load's 1,600 draws (32 a set, slot 1 and message 483 each) were missing.
      - The census put `0x49d650` under type 303. It is message 1510's FX (`0x487ba0`, the 1500..1599 route), which no
        class owns; messages 1510..1512 are not ported ([docs/VM.md](VM.md) §6).
      - Under page 0x20 the frame that closes the page read a `vip_dt` of 0.01, left by no frame the port ran. The
        original's `[0x55a110]` there is the page's, 0: type 303 ticks with dt 0 in that frame (the trace), so the
        port's fireflies were one 0.01 step ahead from the start.
    - **Ported.**
      - In `src/flutter.c`: the set `0x496a60`, the target `0x496b60` and the tick `0x496c00`, in the original's float
        order.
      - In `src/view.c`: the class (slot 1 at message 1200, the handler `0x467f50`'s 483, the tick `0x467f10`). Its
        billboards go with the hives' (`g_hiveq`, now 512). `--anim-log` gains FIREFLY and FIREFLYF lines.
      - `vip_dt` = 0 for the frame that closes page 0x20 (`script_run`).
    - **Checked.**
      - `out/b140/gtr.py` traces the original; `out/b140/run.sh` replays through `src/flutter.c`. Level_08, 8 s: the 50
        sets and the 718 ticks of object 2308 with their 5,744 billboards bit-exact. The seed after each set and 483
        equals the original's.
      - Under the original's frames (`--vm-frames`, `out/b140/pair.py`): the first 46 ticks equal the original's; then a
        target takes a draw that unported callers have moved. Before the `vip_dt` fix none equalled.
      - The original's shot at 6 s and the port's at 7 s: the fireflies glow by the tree right of her start.
        (shotcmp's view of Level_08 at that frame is black in the step-139 build too.)
      - The 60 s logs against step 139: the Garden, MG_01 and MG_06 byte-equal. Every page-0x20 level changes in that
        one frame: the pickups' sparkles age 0 there (was 0.01), type 210's fade does not step. Level_08 gains the
        FIREFLY lines and its stream moves.
      - ab.py, with and without `--stalls`: only MG_02's anim changes, 2.77 → 2.13. The `--frames` summaries of
        movecmp, mgcmp, camcmp and npccmp (25) are unchanged.
141. ~~A playtester's report: she does not lose seeds from fall damage.~~ Done 2026-12-13 ([docs/TOOLS.md](TOOLS.md)
    §6.2).
    - **Found.** The landing of a fall of more than 1,000 (air state 4, `0x47d006`) sets `+0x2fc`, and the next update
      hurts her at `0x4523ba`. The port posted request 25 but left the hurt out (PLAYER_MOVE.md §11's list), so she
      kept her seeds.
    - **Ported.** `src/player.c` sets `fall_hurt` (`+0x2fc`) with request 25; `src/view.c`'s `fall_hurt`, between
      her physics and the clip choice: the hold = max(hold, clip 25's length), the controller reset and request 25,
      5 seeds dropped from 50 above the hurt's point (`seeds_drop` gains the height, `0x454cc0`'s second argument),
      sounds 0x14 and 0x42 + rand() % 6. `--anim-log` FALLHURT lines.
    - **Checked.**
      - `tools/seedcmp.py Level_02 --seconds 9 --set-pos 5:149240,4950,62197 --seeds 8`: the original drops seeds
        737..741 at 6.79 s with 3 left, the port the same at 6.80 (the hurt's usual one-tick label offset); starts 0.000
        apart, |v| 380 both, along the same line. With the original's speeds the five flights end within 0.01 s.
        Before the step the port dropped none.
      - The 60 s logs against step 140 byte-equal on all 15 levels (no long fall in them).
142. ~~A playtester's report: the leaf platforms still don't move.~~ Done 2026-12-13
    ([docs/FORMAT_INS.md](FORMAT_INS.md) §4.1).
    - **Found.**
      - Step 136's paths moved the leaves, but she did not ride them sideways. The platform motion `0x4b6ac0` poses
        her contact's object through `0x438490`, which runs its clock (and so the path follower) when it is stale.
        The port's `plat_motion` posed without the clock, so it read last frame's point, and the motion was 0 on
        the frame's first pose. Up and down the floor snap hid this (step 136's lift); sideways the leaf slid out
        from under her. Level_01's leaf 0x428: she fell to y 0.65 after a second.
      - A soft press with a path (122 [inst, 3] and message 10/11) did not move at all: the follower wrote the
        port's `Obj.rows`, and `obj_base` reads the soft body's rows. In the original both write `+0xc`; the
        follower's comes last before each pose, and the body never reads it. Level_01's leaf 0x48 (difficulty 0,
        started by volume 426 when she lands on it) and Level_03's 0x19, 0x9a, 0x188 and 0x189.
    - **Ported.** In `src/view.c`: `traj_fresh` in `plat_store`, `plat_motion` and `plat_normal`; `Obj.tj_own`, set by
      the follower and by messages 10 and 11, cleared by a soft tick once the path no longer runs; `obj_base` takes
      a soft press's matrix with the path's translation while it is set.
    - **Checked.** `out/b130/wc.py` (her feet every tick in the original, with its set-pos) against the port:
      - Level_01's leaf 0x428 (`--set-pos 30:22678,260,2584`): she rides it there and back, within 0.3 of the
        original (median; max 0.87) until it turns at 35 s, then a steady ~2.8 behind (two frames of its motion).
        The step-141 build dropped her to the ground.
      - Leaf 0x48 at difficulty 0 (`--set-pos 61:15262,260,2569`): the path starts at 61.51 s in both, she pops
        from y 167.9 to 194.9 on the next frame in both (the path's y over the sunk body), and rides 1,100 there and
        back with y within 0.01 of the original (the body's tilt, 194.25..195.09) and x within ~2.
      - Level_03's 0x19 (`--set-pos 20:-45080,-1550,-44823`): she bounces on it, rides it ~520 and falls off at
        ~27.5 s in both, within 0.5 along the ride; the step-141 build held her at its start. Her landing after
        the fall is 12 off in x.
      - Level_01's lift (step 136's set-pos): the same heights 325..865, and now its small x/z drift carries her.
      - A shot at 66 s: she stands on 0x48 over the bramble pit (step 141's build: still at its start).
      - The 60 s logs against step 141 byte-equal on all 15 levels.
143. ~~The rand() user of Level_08, message 1510's FX (`0x49d650`; the ROADMAP's census: 3,094).~~ Done 2026-12-13
    ([docs/PARTICLE.md](PARTICLE.md) §22).
    - **Found.** The FX router `0x487ba0`'s case 3 takes the object's first marker of bit 1 and its way, and
      `0x49d650` makes 14 list-B billboards of image 51 (one rand() % 512 each) that leave the marker in pairs at 300
      and 150 a second and fall back by a², turned to face the eye (`0x49d760`). The scripts chain them along 18
      objects on Level_01, Level_08 and MG_05; the port dropped the message.
    - **Ported.** `part_fx1510` and `fx1510` in `src/particle.c`; message 1510 in `src/view.c` (let through the
      one-argument filter); `--anim-log` FX1510 lines.
    - **Checked.**
      - `out/b142/fxtr.py` traces the original raw and `out/b142/run.sh` replays it through `out/b142/chk.c`:
        Level_08, 14 s: 132 FX, 1,848 particles and 19,936 updates bit-exact.
      - The 18 objects' marker points and ways equal the original's bit for bit.
      - `out/b142/g1tr.py` (the stores to global 1): the opening's state machine jumps into the chain at 11.50 s;
        the original's first FX at 11.61 s, the port's at 11.60, the next 30 within a tick or two. One fresh run of
        the original started it at 2.51 s.
      - Level_08's rand() draws in 30 s: 21,234 against the census's 21,247 (step 142: 18,134); the port's 221 FX
        are its 3,094 draws.
      - The 60 s logs against step 142 byte-equal on 14 levels; Level_08 gains the FX1510 lines and its particles,
        and its rand() stream moves from 11.6 s.
144. ~~Messages 1511 and 1512's FX (`0x49cdc0`, `0x49c570`; Level_01, Level_02 and the Garden).~~ Done 2026-12-14
    ([docs/PARTICLE.md](PARTICLE.md) §23, §24).
    - **Found.** The router `0x487ba0`'s cases 4 and 5 take the object's marker and way as 1510 does. 1511 makes 36
      list-B billboards: a head that grows and fades, and a ring of 7 spokes, each with 4 followers, that opens
      across the line of sight (`0x49d060`, `0x49d1b0`, `0x49d400`). 1512 [obj, 100, 200, 10, `0x1000d`, 1] makes
      10 leaves of list M, each turned by a random matrix (WindyLeaf's), that swing about the way and fade
      (`0x49c7f0`), then plays sound 14 + rand() % 4. The sends wait on her entering volumes: Level_02's volume 21
      starts a chain of 1510 and 1511; the Garden's volumes 63 and 71 and Level_01's 532.. send 1512. None fires in
      the first 60 s of a level, and the step-129 census saw no draws from them in its 30 s runs.
    - **Ported.** `part_fx1511`, `part_fx1512` and their updates in `src/particle.c` (the random matrix as
      `mat_rand_turn`, shared with the blower's leaves); messages 1511 and 1512 in `src/view.c` with 1510's marker
      and way, the sound through `snd_event`; `--anim-log` FX1511 and FX1512 lines. 1512's list-B mode (flag 0) is
      left out: no script sends it.
    - **Checked.**
      - `out/b144/fxtr2.py` traces the original with her set into the volumes at 3 s; `out/b144/run.sh` replays the
        traces through `out/b144/chk2.c`. Garden (volume 63): 10 leaves, sound 15, 2,205 updates bit-exact. Level_01
        (volume 532): 10 leaves, sound 17, 1,757 updates. Level_02 (volume 21): 3 FX of 36, the seed after each,
        4,604 updates. The first replay found the follower loop's count: it tests j < 4 before j steps, so four.
      - The FX's points equal the original's. The ways are equal except the Garden's: (1, 0, 0) in the port,
        (1, 0, −2.5e−8) in the original, its marker's second point one ulp off in z (the object's pose).
      - 1512 at 3.28 s in both on the Garden and Level_01. On Level_02 the original's chain started 7 ticks later
        (her fall into the volume after the set).
      - A shot at 4.0 s with the original's camera: the leaves in the same cluster in both.
      - The 60 s logs against step 143 byte-equal on all 15 levels.
145. ~~The gift boxes (type 27) and the gift's butterfly (type 111).~~ Done 2026-12-14 ([docs/COLLECT.md](COLLECT.md)
    §7, [docs/PARTICLE.md](PARTICLE.md) §25). A playtester's report: collecting gift boxes did nothing.
    - **Found.** The 38 GiftBonus boxes are type 27; each script gives its box 10 seeds (473, which detaches them) and
      its volume sends 300. The port detached the seeds and dropped the 300, so the seeds were lost. In the original
      the take (`0x46db80`) opens the lid (clip 1 at 1.8, sound 0x12, sparkles from its marker); when the clip is
      nearly done the box calls the level's butterfly (type 111, `[0x558698]`, `0x45e7a0`), which rises from it toward
      the camera with a trail for at most 2.5 s (`0x45e450`, from Game::Frame before the walk). On arrival a friend
      (`0x45cc60`'s shuffle, skipping her outfit's) says one of six lines with her card shown, and the box hands its
      seeds to her count one every 0.2 s, each with a HUD flight. Level_01's boxes exist only at difficulties 1..4
      (1180 mask 30).
    - **Ported.** `Obj.gift` and `Obj.in_gift`, 473, the init, `gift_take`, `gift_tick` and `seed_take` (message 300's
      seed take, shared) in `src/view.c`; the flight, its axes and the friend's pick in `src/collect.c` (`GiftFly`,
      `gift_fly_start`, `gift_fly_step`, `gift_axes`, `gift_friend`), its call and update in `src/view.c` (`gbf_call`,
      `gbf_tick`), the card through `dialog_start` (`src/dialog.c`), the line through the voice controller; the
      sparkles in `src/particle.c` (`part_gift_fx`, `part_gift_trail`). `--anim-log` GIFT, GBF, GBFLINE lines.
    - **Checked.** `out/b145/gtr.py` traces the original raw; `out/b145/run.sh` replays it through `out/b145/chk.c`.
      Level_01, difficulty 1, her set beside box 0x946 at 70 s: the start, 130 flight steps, the friend's pick, 84
      trail and 41 box sparkles bit-exact (the first replay found the up axis's squares summed (x² + y²) + z²). The
      take's clock 1.4999187 in both; the arrival 2.51 s after the call in both; the same ten seeds 0.2 s apart from
      1 s after it; the line's end its length + 1.5 s later. The port's shots show the butterfly rising with its trail,
      then the friend's card and line with the count going up.
    - The 60 s logs against step 144 byte-equal on all 15 levels (no box is opened in them).
    - **Not ported.** The power-ups, types 24..26 (the Seed model, 40 instances): `+0xd24`, `+0xd2c`, `+0xd28` for 10
      s, their sparkles and FX.
146. ~~Her movement's jitter; the power-ups (types 24, 25 and 26).~~ Done 2026-12-14 ([docs/CAMERA.md](CAMERA.md) §8,
    [docs/COLLECT.md](COLLECT.md) §8). A playtester's report: Strawberry's movement jitters, and the speed-up power-up
    (the shoe) does not work.
    - **The jitter.** The window's frame took camera 0's eye before running its ticks and drew the objects after them,
      so she was drawn 1 or 2 ticks ahead of the camera that follows her, alternating at 60 Hz. Now the ticks run
      first, then the eye; the ticks read the camera object as before, so no log changes. A temporary log of her head
      on screen (Level_08, 16 s held right): her x reversed 919 times over 1,037 ticks (steps up to 10 px) with the old
      order, once (at most 0.41 px) with the new.
    - **Found.** The shoe is type 24 (21 instances), with types 25 (2) and 26 (17) beside it: never ported, so not
      drawn (their model is not, §1) and their 300 did nothing. The take (`0x46df80`, `0x46e170`, `0x46e380`) gives
      her `+0xd24`, `+0xd2c` or `+0xd28` for `+0x17c` s (10, or 305's n / 100), plays sound 6 and the Bonus music
      (director mode 2, back to 1 when the clock runs out in her update `0x45211e`), and hides for 4 s as the energy
      pickups. The shoe: full speed × 1.5, always forward, the clips 13, 14, 17 and 12. Type 26: a forced big jump
      whenever she is on the ground (`0x4534dd`), sound 0x64. Type 25: what would hurt her is converted through the
      wand's table. Both skip the long fall's hurt.
    - **Ported.** `Obj.pow_len`, the take in `pickup`, 305, the quads (`part_power_glow`, `0x49a600`) and sparkles
      (`part_orbit` kind 2, `0x49a960`) in `pick_fx_tick`, the respawn and fade skip as types 21 and 23's, her clocks
      and the music in her update, the shield in `player_hurt` (`src/view.c`); `Player.boost`, `bounce`, `shield`
      in `player_params`, `player_steer`, `player_ground`, `player_air`, cleared by `player_start` (`src/player.c`).
      Also the landing's clip while she steers: 11 (12 with the shoe), where the port always posted 23.
    - **Checked.** `out/b130/wc.py Level_08 --set-pos 13:8989,1100,1832`: the shoe taken at 13.01 s, she runs on at
      600 a second in both games, is pushed back by the hazard 1946 four times in both, and stops 7 s after the take
      (x 10760.1 in the original, 10752.0 in the port). Level_03's type 26: bounces of about 830 every 2 s for 10 s.
    - The 60 s logs against step 145: byte-equal on 14 levels; Level_08 from 11.50 s, where the power-up 1935 comes
      into view and its sparkles take the 3 rand() draws the original's census has at `0x49a9df`.
    - **Not ported.** The power-ups' FX of list V (the takes' and hers while one runs); her jump's voice
      (0x48 + rand() % 6) as before.
147. ~~The power-ups' FX (`0x49b370`, `0x49b000`, `0x49b200`).~~ Done 2026-12-14 ([docs/PARTICLE.md](PARTICLE.md) §26,
    [docs/COLLECT.md](COLLECT.md) §8). The item step 146 left.
    - **Found.** They are not list V: each take starts timers of list T that run for the take's length, or until her
      clock runs out (then the update sets the life to 0 and draws nothing). The shoe's four timers (`0x49b240`) each
      draw a band of speed lines across the screen through the integer screen quad `0x421a20` (common image 113,
      1524 × 254 at y 0, 127, 300 or 427, the texels scrolled by speed × 508 a second and wrapped at 127, grey fading
      in over 0.3 s and out over the last 0.7 s, added). Type 25's timer (`0x49aa50`, one rand() at the take) writes two
      quads straight into the renderer's list 5: a starburst (image 110) about her middle, 20 toward the eye, turning
      4 times over its life in opposite ways, its size easing in to 0.8 over 0.6 s and its grey pulsing 64..104.
      Type 26's timer (`0x49b060`) takes the point 20 behind her node of mask `0x4000000` each frame and, once it is
      60 from the last one, leaves a bubble there (list B, image 111, side 80, one rand(), fading over 1 s).
    - **Ported.** `part_power_fx`, `shoe_t`, `shield_t`, `bounce_t`, `power_trail` and `part_shield_quads` in
      `src/particle.c` (`PART_T_SHOE`, `PART_T_SHIELD`, `PART_T_BOUNCE`, `PART_POWER_TRAIL`); the host's `power`,
      `her_pos` and `her_node`, the take's call, the strips in the frame's 2D list and the starburst in list 5 of
      `draw_particles` in `src/view.c`; `--anim-log` POWFX lines.
    - **Checked.** `out/b147/ptr.py` traces the original raw and `out/b147/run.sh` replays it through `out/b147/chk.c`:
      Level_08's shoe (her set beside it at 13 s): 1,864 strip updates bit-exact; Level_03's type 25 (at 17 s): the
      turn's rand() and 786 updates of 12 vertices bit-exact; Level_03's type 26 (at 17 s, three takes): 923 updates,
      238 bubbles (point, turn, seed) and 9,464 bubble updates bit-exact. The port's own run lays the trail at the
      original's cadence. Shots of the original (14 s, 18 s, 19 s) and the port's show the same strips, starburst and
      bubbles.
    - The 60 s logs against step 146 byte-equal on all 15 levels (no power-up is taken in them).
148. ~~The FX `0x494770` of the bonus collectors' locks.~~ Done 2026-12-14 ([docs/PARTICLE.md](PARTICLE.md) §27,
    [docs/HUD.md](HUD.md) §7). An item of Phase 5's list left since step 124.
    - **Found.** The lock's fill (`0x467140`) and its state 3 (the clock crossing 0.5) call `0x494770(placed, pos, v,
      len)` with len 1 and 0.7: a timer of list T whose update `0x4947f0` makes one billboard every 0.035 s (6 rand():
      side, image 67 or 16, turn, the share u and three offsets) between the placed object's first two bit-1 markers
      (B + (A − B) × 0.75 × u, each axis ± 30), pulled 100 toward the eye, list 5; their update `0x494b30` fades them in
      and out over their 1 s life (grey 2 min(t, 1 − t) × 128) and grows them by 40 a second. pos and v only set a
      field nothing reads, as does the way out the update computes at `+0x5c`.
    - **Ported.** `part_lock_fx`, `lock_t`, `lock_upd` (`PART_T_LOCK`, `PART_LOCK`) in `src/particle.c`; `klock_fx`
      from `klock_fill` and `klock_tick` in `src/view.c`; `--anim-log` LOCKFX lines with the markers' points.
    - **Checked.** `out/b148/ftr.py` traces the original raw and `out/b148/run.sh` replays it through `out/b148/chk.c`:
      Level_03, her set on collector 164 at 19 s: both FX, 38 billboards and 836 billboard updates bit-exact. The
      port's markers equal the original's; its billboards gather at the same point; the shots show the glows at the
      keyhole in both games.
    - The 60 s logs against step 147 byte-equal on all 15 levels (no lock is filled in them).
    - **Not ported.** The StrawberryBox locks' own glow (type 150's `+0x16c`).
149. ~~A playtester's report: the jump pads were silent, she never balanced on narrow ground, a skipped cutscene's
    dialogue went on, Level_01's water was very loud.~~ Done 2026-12-14 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §8.1,
    [docs/FORMAT_ANI.md](FORMAT_ANI.md) §9, [docs/VM.md](VM.md) §6, [docs/SOUND.md](SOUND.md) §7).
    - **Found.** The pads send 338 [player, 0]: `0x4542c0` plays sound 7 after the jump, and every jump start
      `0x44d0d0` draws `rand() % 6` for her voice 0x48 + r (and 0x64 under the bounce power-up); the port had neither,
      so its `rand()` stream also lacked the census's draws at `0x44d108`. 339 [player] (balance, `+0x29e`) and 325
      have one argument, and view.c's dispatcher drops one-argument messages it does not list: her balance clips (1,
      5, 6, 18 and the half speed), already ported, never ran. A cutscene's skip (1175, global 1 = 99) first
      sends SENDNOW 110 [itself], the base handler's `VM::CancelDelays` `0x449e40`, which the port ignored, so the
      lines it had queued kept starting. 1717 placed a script voice at the object's placed rows, (0, 0, 0) for a plain
      instance: Level_01's eight river loops (level sample 6) played in phase from one point.
    - **Ported.** `Player.snd` / `nsnd` queued by `jump_start` and `player_jump_msg`, played by `her_sounds` after the
      steering and message 338 (replaces `Player.bounced`); 325 and 339 through the dispatcher; 110 in `script_now`
      (`eko_cancel_delays`); `snd_inst_pos` through `obj_at` (`src/player.c`, `src/player.h`, `src/view.c`).
    - **Checked.** Level_03 (fresh soundcmp run of the original, 5 s): jump voices at 0.18, 0.84, 1.51 and 2.22 s in
      the original, at 0.18, 0.85 and 1.52 s in the port (its run makes three jumps, §8.4); the voices differ by the
      stream. Level_01 with `--press 15:enter:0.3`: before, seven more lines to 42.6 s after the skip; now the line on
      show ends and none follow. Level_06 set in volume 23 at 40 s: 55 ticks of 339 reach her (none before). Level_01
      live: the river loops' distances now 800 to 33,000 (one in range) instead of one shared distance, about 12 dB
      quieter at the start.
    - The 60 s logs against step 148 byte-equal on 14 levels; Level_03 from 0.18 s (the three jump voices and their
      draws, after which the faces' picks move).
    - **Not checked.** Her balance clips against the original under a set-pos on the Way (the set-pos at the
      volume's instance point leaves the Way and she falls through).
150. ~~The StrawberryBox locks' glow (type 150's `+0x16c`).~~ Done 2026-12-14 ([docs/PARTICLE.md](PARTICLE.md) §5,
    [docs/TOOLS.md](TOOLS.md) §8.1). The item step 148 left.
    - **Found.** The ctor `0x46d470` inits the glow of tool 3's table (`0x48dfc0(obj, 0, 0)`, one rand()) and sets its
      height to 100 (`0x48e680`). The lock's slot 6 `0x46d6c0` runs the base tick, forces the glow's light to 0
      (`0x48e660(0)`) unless `0x46d5e0` picked the lock this frame (`0x46d6a0`: `+0x23c`, forced light 1), ticks the
      glow `0x48e080` and clears `+0x23c`. Her target `+0xbe8` is never a lock, so the glow sleeps until the box's use
      picks it: on the press, then each frame of the box's last 2 s, the rings and disc 100 above the lock, the light
      rising to 1 at 3 a second and fading after. The glow's centre moves 50 away from the eye (PARTICLE.md §5 said
      toward). Under the x87's 24 bits each product rounds before its sum (dt·3, dt·speed, dt·4).
    - **Ported.** `wand_glow_init` and `wand_glow_tick` split from the wand table's (`src/wand.c`, now in float);
      `lock_glow`, `lock_lit`, `lock_tick` from `pick_fx_tick`, and the light in `lock_find` (`src/view.c`);
      `--anim-log` LOCKLIT and LOCKGLOW (raw words) lines.
    - **Checked.** `out/b150/ltr.py` traces the original raw; Level_07, her set beside lock 0x266 at 20 s, NEXT NEXT
      USE: the original and the port light it on the same frames (23.01 s, then 26.00 to 28.00 s); replayed with the
      original's frames (`--vm-frames`), all 106 awake states equal bit for bit (`out/b150/cmp.py`; 60 before the
      float change, the light then 1 ulp off). Shots at 26.4 and 27.5 s show the same rings at the lock.
      wandpartcmp `--view-only` (bush, seq): summaries unchanged.
    - The 60 s logs against step 149 byte-equal on all 15 levels (no box is used at a lock in them).
    - **Not found.** A brown haze about the lock's pad in the original's shots while the box grows (at 26.4 s as at
      27.5 s), absent in the port: not the glow; its source is not identified.
151. ~~The particles of the tools in her hand (her controllers kinds 0 and 1).~~ Done 2026-12-14
    ([docs/TOOLS.md](TOOLS.md) §2.1, [docs/PARTICLE.md](PARTICLE.md) §28, §20). From the ROADMAP's "the tools'
    particles".
    - **Found.** After the placement, kinds 0 (tool 1, the can, `0x48a2f0`) and 1 (tool 3, the wand, `0x48aa70`) take
      the tool's first bit-1 marker. The frame a tool is shown, `0x48b5a0` throws two sparkles there (the docs had it
      as a sound). While shown, a timer `+0` counts down: kind 1 refills it with 0.035 s, kind 0 with the next of four
      steps (0.025, 0.035, 0.03, 0.35 s at `0x4d21d4`), or 0.05 s while she waters (`0x483f50`: her use timer within
      [len − 2.3, len − 0.3] of clip 29's length); tool 1's use zeroes it as the plant starts. When it runs out, kind 0
      drops 1 billboard (image 68, life 0.8, 2 rand()) if the nozzle moved more than 20 and she is on the ground, or
      3 spread by ±0.6 (life 0.5, 5 rand() each) while she waters, flying at 300 along the nozzle's way; their update
      `0x48a840` pulls them down at 800, fades them, and turns each along its fall on the screen through camera 0's
      view matrix (the renderer's R`+0x20c`, `0x423200`). Kind 1 leaves one sparkle (image 67, list 5, side 40, life
      1, 1 rand()) if the tip moved more than 20, greyed out by `0x48ad30`.
    - **Ported.** `part_drip`, `drip`, `part_wand_trail`, `wand_trail` and `PartHost.view2` (`src/particle.c`,
      `src/particle.h`); the timers and `TOOL_SHOWN` / `TOOL_FX` in `tool_step`, the zeroing in `tool_use`
      (`src/tool.c`, `src/tool.h`); `tool_fx`, the watering test and `ph_view2` (`src/view.c`); `--anim-log` TOOLFX.
    - **Checked.** `out/b151/ttr.py` traces the original raw, `out/b151/run.sh` replays it through `out/b151/chk.c`,
      `out/b151/cmp.py` pairs its events with the port's on the original's frames. Level_07, "3:NEXT 4:PREV 4.5:NEXT
      5:PREV 6:USE": 134 particles made with their seeds, 4,068 drop updates and 94 trail updates bit-exact; all 168
      events at the same frames with the same flags and timers, the points 0.0125 off (her hand's matrix on Level_07).
      Level_03, 8 s: 11 drops, 1,059 updates bit-exact, all 73 events equal, points included, and the port's own
      drops turned as the original's in all 1,059 updates. Shots at 6.62 s of the watering: the drops in both.
    - The 60 s logs against step 150 byte-equal on Level_01, Level_02 and the six mini-games (no tool in her hand);
      on the other seven from 0.11 s, where tool 1 is first shown and its sparkles draw 2 rand() as in the original.
    - **Not ported.** Kind 2's throw (`+0x28`..`+0x34`) and its three kinds of billboards (the seed bag).
    - **Seen, not looked into.** In the shots at 6.62 s the port draws the dream plant's leaves as one big green sheet
      about her where the original shows a small sprout with flowers (the previous build too).
152. ~~Tool 2's seeds: kind 2's throw and its particles.~~ Done 2026-12-14 ([docs/TOOLS.md](TOOLS.md) §2.2,
    [docs/PARTICLE.md](PARTICLE.md) §29). From the ROADMAP's "the tools' particles".
    - **Found.** Kind 2's "seed bag" throw is the seeds flying between the StrawberryBox and her bag over the box's
      5 s. Tool 2's use starts it (`0x48a210(box)`, `0x48a0d0(0)`; `0x48a0d0(1)`, back, when the gauge is short and
      the box out); each frame of the 5 s sets b to the box (`0x48a230`), and under 2 s a to its point on the floor
      (`0x4836f9`). The controller is 0x38 bytes, not 0x34: `+0x34` is the sparkles' timer, which a start does not
      reset. In `0x489880`, before the placement: t += dt, over past 5.5 s (or 1 s back); the seeds at her node
      `0x8000000` for 0.97 < t ≤ 4.37 (not back), detached after; glints (image 44, life 0.5, falling at 150) every
      0.08 s from the seeds' marker in [1.57, 2], [2.44, 2.75], [3, 3.4]; every 0.2 s in [0, 0.5] and [3, 4.5] two
      sparkles (images 16 and 44, 6 rand() each) about b, 60 toward the eye before 3 s and 30 up after, and from 3 s
      a ring of 6 puffs (image 18) about a, whose update is type 11's shards' with 30 for 60.
    - **Ported.** `tool_throw_start`, `tool_throw` and the points in `tool_box` (`src/tool.c`, `src/tool.h`:
      `ToolThrow`, `THR_*`, `ToolHost.box_at` and `.tools`, `box_grow`'s floor point); `part_seed_glint`,
      `part_seed_ring`, `part_seed_spark` and their updates (`src/particle.c`; `crate_shard` takes its height);
      `tool_throw_fx`, `tool_seeds_place`, `tc_box_at` (`src/view.c`); `--anim-log` THROW and SEEDS.
    - **Checked.** `out/b152/ktr.py` traces the original raw, `out/b152/run.sh` replays it through `out/b152/chk.c`,
      `out/b152/cmp.py` pairs the events with the port's on the original's frames. Level_07, "3:NEXT 3.5:NEXT 5:USE",
      12 s: 15 glints, 42 ring puffs and 20 sparkles made with their seeds, and 3,654 updates, bit-exact; all 24
      events at the original's frames, the throw's time and timers equal in all 421 frames, a and b within 0.0086
      (her place on Level_07); the seeds placed in the same 260 frames within 0.0086. Shots at 8.4 s: the ring and
      sparkles about the new box in both.
    - The 60 s logs against step 151 byte-equal on all 15 levels (no box use in them).
    - **Not run.** The back throw (the gauge short): a fifth use on Level_07 found no room along her walk.
153. ~~Tool 4's take-off and landing: their spirals and sparkles (`0x49ba20`).~~ Done 2026-12-14
    ([docs/PARTICLE.md](PARTICLE.md) §30, [docs/TOOLS.md](TOOLS.md) §10.4). From the ROADMAP's "the tools'
    particles".
    - **Found.** Tool 4's use calls `0x49ba20(her +0xc, 100, 250, up)` at the take-off (`0x47fe6d`, up) and at the
      landing (`0x48004d`). It takes two timers of list T, whose update `0x49bc30` draws a spiral straight into the
      renderer's list 5: its head climbs 150 a second (from her feet, or for the landing down from 200 above), and up
      to 12 points 15 apart below it, turned half a turn apart, radii 100 and 80 widening by 1.2, each point two
      vertices 20 above and below (image 71), fading in the spiral's top 30 %. Each timer draws one rand() and drops
      it. Then 10 sparkles of list B (image 72, added, 5 rand() each) circle her 20..200 up at 70..120, either way,
      for 1.5..2 s; their update `0x49c0b0` greys them in over the first 0.2 of their life and, past 0.8, steps down to
      32 and fades (`(1 − (t − 0.2) × 1.25) × 128`). The spirals' update reads the game's dt with the pool's pause flag
      `[0x55a11c]`, which comes to the pool's dt.
    - **Ported.** `part_ride_fx`, `helix_t`, `part_helix_points`, `part_helix_verts`, `ride_spark` (`src/particle.c`,
      `src/particle.h`: `PART_T_HELIX`, `PART_RIDE_SPARK`, `PartTimer.hx_*`); `RideHost.fx` (`src/tool.c`,
      `src/tool.h`); `rh_fx` and the strips in `draw_particles` (`src/view.c`); `--anim-log` RIDEFX and HELIX.
    - **Checked.** `out/b153/rtr.py` traces the original raw, `out/b153/run.sh` replays it through `out/b153/chk.c`,
      `out/b153/cmp.py` pairs the spirals with the port's on the original's frames. Level_07, "3:NEXT 3.5:NEXT 4:NEXT
      5:USE", 17 s: the take-off at 5.00 s and the landing at 14.09 s in both; 4 spirals and 20 sparkles made with
      their seeds, 946 spiral updates (9,174 vertex pairs) and 2,639 sparkle updates bit-exact; the climb and the
      point count equal in all 946 updates, the feet within 0.015 (her place on Level_07). The sparkles' lives differ
      in the free run, since the rand() stream on Level_07 was already off. Shots at 6.0 s show the ribbons and the
      sparkles about her middle in both; the port's landing at 14.6 s shows them coming down.
    - The 60 s logs against step 152 byte-equal on all 15 levels (no ride in them).
154. ~~The wade's take: its splash and the screen's splashes (`0x490350`, `0x495cf0`).~~ Done 2026-12-14
    ([docs/PARTICLE.md](PARTICLE.md) §31, [docs/TOOLS.md](TOOLS.md) §6.4). From the ROADMAP's "the particle pool's
    other users".
    - **Found.** `0x490350(at, s, flag)` throws 20 drops of list B (image 77, blended, 6 rand() each) out 25 s from
      at at 400 s, and a flash (side 200 s, one rand()) whose pictures follow its life in thirds: 108, 109, 76 with flag
      1 (the wade's, a purple splash), else 74, 75, 76. The drops' update `0x490580` is tool 1's drip's with a fall of
      1000. `0x495cf0(n, len)` lays n splashes on the screen, one in each n-th of the width, 80..120 above its bottom,
      100..150 across, each a quarter of image 86 (5 rand() each); `0x495e00`, in the pool's frame before its walk,
      grows their height (7.5..22.5 a second, slowing by 1.6), fades them over their last 0.3 s and writes their quads
      straight into the renderer's list 7, drawn at the frame's end with the 2D. Its mode `[0x5cea14]` is only ever
      set to 0. The splash's other callers (types 270 and 321, her animation event 6) are not ported.
    - **Ported.** `part_splash`, `splash_flash`, `part_splats`, `part_splats_tick` (`src/particle.c`,
      `src/particle.h`: `PART_SPLASH`, `PART_SPLASH_FLASH`, `PART_WADE_FLASH`, `PartScreen`, `ParticlePool.scr`; the
      drip takes its fall); `text_quad_raw` (`src/text.c`); `wade_take` and the quads in `draw_2d` (`src/view.c`);
      `--anim-log` WADEFX and SPLAT.
    - **Checked.** `out/b154/wtr.py` traces the original raw, `out/b154/run.sh` replays it through `out/b154/chk.c`.
      Level_03, her set above 760 at 5 s, 9 s: the take at 5.00 s in both; the 21 billboards and the 10 splashes made
      with their seeds, 206 screen ticks (12,918 vertices), 1,216 drop updates and 13 flash updates, bit-exact. Shots
      at 5.4 s show the splashes along the bottom in both.
    - The 60 s logs against step 153 byte-equal on all 15 levels (no take in them); the take's run equal but for the
      new lines, with the same 171 rand().
    - **Seen.** VM time 500 holds two of the original's frames and its take came in the second, so the port's
      `--set-pos` (5 or 5.01) puts the take a frame early or late on `--vm-frames`.
155. ~~Her wade's steps: the splash and the ribbons of her animation event 6 (`0x48c180`, `0x48ba90`).~~ Done
    2026-12-14 ([docs/PARTICLE.md](PARTICLE.md) §32). From the ROADMAP's "the splash's other callers".
    - **Found.** Event 6 is in one clip only, her wade's walk 1041 (`MocapCha`), at 0.3 and 0.8 s with the record 0 or
      1; the player's listener `0x454be0` calls `0x48c180(her, 1 << 26 or 1 << 25)`. That takes a timer of list T
      (life 10000, update `0x48ba90`) which keeps her marker node's axes 0 and 1 and its point, then splashes there
      with s = 0.5 and flag 0 (`0x490350`, step 154: 121 rand()). Each frame the update finds the node again; once it
      is 100 away the timer ends, else it writes two ribbons into the renderer's list 4 (blended, colour 0xff310f48):
      from the points (0, 0, -12) and (0, -13, -12) of the node now, 10 wide across the camera and the node's axis 2,
      to the same points at the step, levelled (axis 2 taken as (0, 1, 0)), 10 wide across the camera's forward;
      the picture is 87 + the distance x 0.15 (14 at most). So her feet leave purple streaks on the floor while
      she wades. The steps she stands on are kept until she moves 100 away.
    - **Ported.** `part_wade_step`, `wade_t`, `part_wade_quad` (`src/particle.c`, `src/particle.h`: `PART_T_WADE`,
      `PartTimer.wd_*`, `PartHost.cam_f`); event 6 in `on_event`, `ph_cam_f` and the ribbons in `draw_particles`
      (`src/view.c`); `--anim-log` WSTEP and WRIB.
    - **Checked.** `out/b155/wtr.py` traces the original raw, `out/b155/run.sh` replays it through `out/b155/chk.c`
      (and the splashes through step 154's). Level_05, her set above 710 at 17 s with "17.7:RIGHT:9", 28 s: 14 steps
      in both, each within a tick of the original's (her feet within 1.7, step 75); their stored words, the 15
      splashes' 315 billboards with their seeds, 12,497 drop and 137 flash updates, and the 1,124 updates (2,248
      ribbons and their pictures) bit-exact. Each step's ribbons end within 1 to 3 ticks of the original's, and the
      last four stay while she stands, as in the original. Shots at 19.5 s show the purple streaks at her feet in both.
    - The 60 s logs against step 154 byte-equal on all 15 levels (she does not wade in them); the wade's run equal
      in line count, its rand()-driven lines moving after the first step's splash.
156. ~~What the NPCs carry and drop: type 270, 302 sub-id 50 and the path's kinds 7 and 8 (`0x461d10`, `0x461d80`,
    `0x461df0`).~~ Done 2026-12-14 ([docs/NPC.md](NPC.md) §5.4). From the ROADMAP's "the splash's other callers" and
    "path kinds 7/8".
    - **Found.** 302 sub-id 50 [obj] stores the object in the NPC's list (`+0x330`, count `+0x344`); the follower's
      kind 7 calls slot 61, which picks the current one up (`0x461d10`: state 1, at the NPC's first bit-1 marker point
      with its axes, faded in from 0.95 at 2 a second, clip 0 looped), and kind 8 slot 60, which drops it (`0x461d80`:
      state 2, speed −300) and moves on to the next. Type 270's tick follows the marker while carried; falling, its
      speed drops by 2000 a second, and once it is less than 100 above the floor (the query skipping it) it splashes
      at the floor + 35 (`0x490350(.., 1, 0)`), plays sound 0x1b there and is put away (detached). Its init detaches
      it, but SetTypeInstance attaches it again: it is put away the first time it is listed. 36 objects, 22 NPCs on
      Level_01 (difficulties 1..4), 04, 05, 06 and 08. The scripts send the 1200s at time 0 and the lists at 0.11 s,
      so no entry holds an object a 1200 deleted. The original runs an NPC's clock only while it is listed, and its
      first clock after a gap carries one pass: the port ran every NPC's clock every tick, so the marker of a carrying
      NPC was up to 10 units off.
    - **Ported.** `npc_list_add`, `NpcCarry` in the follower (`src/npc.c`, `src/npc.h`); `carry_init`,
      `carry_place`, `carry_pick`, `carry_drop`, `npc_carry`, `carry_tick`, `clear_step`, `Obj.cr`, the 1200's init,
      302 sub-id 50, the tick in `class_tick` (`src/view.c`); an NPC off the list no longer runs its request,
      controller, clock or events; `npc_axes` builds axis 0 as the cross product `0x4103d0` does (the zeros' signs);
      `--anim-log` CARRY, CARRYF, CARRYSPLASH.
    - **Checked.** `out/b156/ctr.py` traces the original raw, `out/b156/cmp.py` pairs its ticks with the port's on
      `--vm-frames`. Level_08, her set at (−9324, 1000, 16482) at 2 s, 30 s: NPCs 2037 and 2041's 15 pick-ups, 17
      drops and 13 splashes at the original's ticks; the 1,215 ticks of their objects (position, axes, fall, clock,
      fade) and the 13 splash points bit-exact, and step 154's check on the splashes: 273 billboards, 9,524 drop and
      113 flash updates bit-exact. A second fresh run (15 s): 205 of 205 ticks. Shots at 13.5 s alike.
    - The 60 s logs against step 155 byte-equal on 14 levels, MG_02 but for one line's −0 (an NPC's axis 0 copied by
      message 400); camcmp, npccmp, movecmp and mgcmp `--frames` unchanged, and the A/B suite's summaries too.
157. ~~The splat bird: type 321 (`0x456fa0`), its blots on the screen (`0x48f790`, `0x48f8e0`).~~ Done 2026-12-14
    ([docs/SPLATBIRD.md](SPLATBIRD.md), [docs/PARTICLE.md](PARTICLE.md) §33). From the ROADMAP's "the splash's last
    other caller, type 321".
    - **Found.** Message 425 [bird, load] (Level_02 1160 and 1423, Level_08 1939) starts it: the bird flies at the
      camera along a Catmull-Rom curve (1.5 s from 1200 ahead and 400 up, fading in; 1.5 s on to 100 ahead and 50
      up, its points following the camera each tick), its load at the bird's marker 1; then the splash, and the
      screen gets 70 blots (a twin of step 154's screen splashes, with their own array) with card 5 and a line. In
      state 4 the player presses up quickly: each press adds 0.05 to a speed that falls 0.3 a second, and the level
      rises by 0.3 × the speed each tick; the wipe's head crosses the screen as the level goes to 1, with foam,
      bubbles and a squeak, and wipes the blots it touches; clean, the end sparkles. After 30 s another line, and
      the blots slide off. The prompt (sprite 80) blinks 0.2 s on and off. The respawn stops it all.
    - **Ported.** `src/splatbird.c`, `src/splatbird.h` (the class on a `SplatHost`); `part_blots`, `part_blots_wipe`,
      `part_blots_end`, `part_blots_reset`, `part_blots_tick`, the foam, bubble and glint timers and the timers'
      sprites (`PartBlots`, `PartSpr`; `src/particle.c`, `src/particle.h`); `dialog_outro`, `dialog_stop`
      (`src/dialog.c`); sprites 41..43 and 45 (`src/hud.c`); the 1200's init, messages 425 and 426, the tick after
      the gift's butterfly, the respawn, the pool's host, the blots' quads, the sprites and the prompt in `draw_2d`
      (`src/view.c`); `--anim-log` SB, SBCAM, SBSTART, SBSPLASH, BLOTSND.
    - **Checked.** `out/b157/str.py` traces the original raw, `out/b157/cmp.py` pairs its ticks with the port's on
      `--vm-frames`, `sh out/b157/run.sh TRACE` replays the blots through `out/b157/chk.c`. Level_02, her set at
      volume 339 at 5 s, up for 0.08 s every 0.2 s from 9 s, 20 s: the start, the splash (its point bit-exact), the
      blots, the line's end and the clean screen at the original's ticks; the 259 placements' points bit-exact from
      the original's camera words, every tick's words bit-exact but in the 12 ticks where the port's camera is an
      ulp off; the blots' 1,680 frames, 1,010 timers and 14,011 sprites bit-exact, and with the original's seed at
      their start (a temporary hook) the free run follows it to state 0. Given up (42 s, no presses): 3,974 frames
      with the slide bit-exact, 30.0 s in state 4 and 3 s in state 6 in both (her arrival 2 ticks off); shots at 36
      s alike.
    - The 60 s logs against step 156 byte-equal on all 15 levels; camcmp, npccmp, movecmp and mgcmp `--frames`
      unchanged, and the A/B suite's summaries too.
158. ~~MG_04's dream tank: type 120 (`0x46aca0`), its trails and bursts (`0x499cd0`, `0x499ef0`, `0x49a1a0`).~~ Done
    2026-12-15 ([docs/DREAMTANK.md](DREAMTANK.md), [docs/PARTICLE.md](PARTICLE.md) §34). From the ROADMAP's "the
    sprite module's last other user, type 120" and its last rand() users.
    - **Found.** Messages 380..387 give the game its lanes, its good and bad dreams, the difficulty's settings, the
      variable to set when won, and six tanks (one per girl). 387 puts her into the tank: her request and controller
      do nothing and she is not drawn, while the tank follows her +0xc and plays its clips by the keys. Each tick of
      state 1 spawns a dream on a lane every period (good with p_good), gives each good dream a trail of glows and
      each bad one the sprite module's flash, and catches what comes near: a good dream counts one, a bad one takes
      the penalty off, each with a burst, a 2D sound, the tank's clip 1005 and her held. At the target the dreams
      left burst, the tank plays 1006, and the HUD (sprite 18 and the count left) fades out before the variable is
      set. The last tank of message 386 is Angel Cake's (`A_DreamTank`): her update's end (`0x451ce0`) calls
      `0x46be10` with her outfit each frame, which puts her own (`C_DreamTank`, the first) in its place.
    - **Ported.** `src/dreamtank.c`, `src/dreamtank.h` (the class on a `TankHost`, `dtank_outfit` for `0x46be10`);
      `part_tank_trail`, `part_tank_burst` and their updates (`src/particle.c`, `src/particle.h`); sprite 18,
      `hud_tank_layout`, `hud_tank_draw` (`src/hud.c`, `src/hud.h`); the 1200's init, messages 380..387, the walk's
      tick, the tank at her update's end, her update, controller and draw gated in the tank, the HUD in `draw_2d`
      (`src/view.c`); `--anim-log` DT, DTMSG, DTAP, DTHB, DTSND, DTFL, DTHUD, DTSAY, DTSEED; test options
      `--tank-seeds`, `--tank-target`.
    - **Checked.** `out/b158/ttr.py` traces the original raw, `out/b158/cmp.py` pairs its ticks with the port's on
      `--vm-frames` and `--tank-seeds` (the confirm page's panel draws rand() a machine-timed number of times, so
      the streams part after it), `out/b158/cmp2.py` the side effects, and `sh out/b158/run.sh TRACE` replays the
      particles through `out/b158/chk.c`. MG_04, SPACE at 3, 6 and 9 s: 2,367 of 2,367 ticks; with the keys held
      from 12 s (target 4, 50 s): 2,752 of 2,752 ticks, the 4 sounds, 37 clips, 4 holds, 5,616 flashes and 2,752
      HUDs in order; won with target 1 (17.87 s, the variable at 18.89 s, 387 [24, 1] at 19.90 s): 1,435 of 1,435
      ticks with the tank object 59 in each; idle (the page timed out at 28.8 s): 757 of 757. The particles of the
      last three runs bit-exact: 6,518 emitter calls, 9 bursts, 65,213 trail and 4,195 burst updates. Shots at 14 s
      alike (Strawberry in her tank; before `0x46be10` was ported the port showed Angel Cake's).
    - The 60 s logs against step 157 byte-equal on the 14 other levels, MG_04's the game from the timed-out page on;
      camcmp, npccmp, movecmp and mgcmp `--frames` unchanged, and the A/B suite's summaries too.

159. ~~The whirlwind: type 102 (`0x4631a0`, `0x4634c0`, `0x463600`), her hurt and loss of kind 4 and its spin, its
    FX (`0x493000`).~~ Done 2026-12-15 ([docs/WHIRLWIND.md](WHIRLWIND.md), [docs/PARTICLE.md](PARTICLE.md) §35).
    From the ROADMAP's "NPC type 102" and "the hurt's other callers: type 102's slot 62".
    - **Found.** Type 102 is an NPC with no mesh and no mocap. Message 436 sets its whirlwind's height and radii, and
      302 sub-id 100 makes the reset show it at home instead of hiding it. Its first step makes the FX (a list-T
      emitter: strips climbing in a spiral, a swirl of billboards, a ring of dust every 0.2 s) and sound 0x1f; each
      step puts its point in `+0x3fc` and counts `+0x41c` down, which ends the old FX after a reset. Its contact
      (slot 62, once) hurts her with kind 4, which no push, lock or tool 3 refuses, and slows it to a halt. The loss
      of kind 4 sends camera message 560 and starts the spin `0x47dac0`, run before her physics in state 2 with clip
      47: she turns faster and faster and spirals in to its middle until the respawn. Level_01's two whirlwinds need
      difficulty 3 or 4: its object 1 asks the difficulty with a sent 1181, which the port answered only as a
      SENDNOW, so var 0 stayed 0 on Level_01 at every difficulty.
    - **Ported.** `npc_init_twister`, `npc_reset_twister`, `npc_speed` and the `Npc` fields (`src/npc.c`,
      `src/npc.h`); `part_twister`, `twist_t`, `twist_strip`, `part_twist_verts`, `twist_swirl`, `twist_ring` and the
      host's `twist` callback (`src/particle.c`, `src/particle.h`); the loss's spin fields (`src/player.h`) and clip 47
      in state 2 (`src/player.c`); the creation, reset, messages 30, 436, 302 sub-id 100, a sent 1181, the step
      (type 102 has no controller, so the class walk ticks it apart, and only from a list), the contact, her hurt and
      loss of kind 4, `twister_spin`, and the strips drawn in list 4 with image 53 (`src/view.c`); `--anim-log` TW,
      TWFX, TWC, TWRESET, HURT, TWLOSS, TWSPIN; `--set-pos` takes several points.
    - **Checked.** `out/b159/wtr.py` traces the original raw, `out/b159/cmp.py` pairs the steps and the spin on
      `--vm-frames`, and `sh out/b159/run.sh TRACE` replays the FX through `out/b159/chk.c`. Level_01, difficulty
      3, her set at 70 and 70.5 s, 77 s: 1709's FX at 70.39 s, all 130 steps bit-exact, the hurt and loss at 71.67 s,
      all 75 spin frames bit-exact with her point, the respawn's reset at 74.75 s in both. 334 emitter runs, 924 strip
      updates (12,187 points with their vertices), 1,600 swirl and 4,200 ring updates bit-exact; shots at 71.2 s
      alike (the haze and the strips at the left edge). Level_05, 12 s: the
      original steps neither whirlwind (794 is shown at home), nor does the port now.
    - The 60 s logs against step 158 byte-equal on 11 levels; Level_01, 05, 06 and 08 differ only by the new
      TWRESET lines.

160. ~~The hurt's other callers: the NPCs' handler `0x463ef0`.~~ Done 2026-12-15 ([docs/GASJET.md](GASJET.md) §10,
    [docs/NPC.md](NPC.md) §3). From the ROADMAP's "the hurt's other callers: the NPCs' handler `0x463ef0`".
    - **Found.** `0x463ef0` is not a caller of her slot 36. It is the handler (slot 15) of the NPCs' base class,
      vtable `0x4bd8e0`, which the ctor `0x462100` writes before the final one. Its message 302 takes sub-ids 4..30
      (jump table `0x46429c`): flags `+0x2dc`..`+0x2e1`, floats `+0x21c`..`+0x268`, slot 2, `0x463ee0`, and sub-id
      25, which builds a hurt record (`0x479a80`) and calls slot 36 of the NPC itself (`[esi]+0x90`). Every NPC
      vtable has `0x406610` there (`xor eax, eax; ret 4`).
    - **It never runs.** Types 100 and 101's handler `0x4626e0`, and type 102's `0x463600` through it, pass
      `0x463ef0` every message but 30 and 302; 302's sub-ids outside 40..50 go to `0x462900`, which returns. No
      script sends them either: the 16 levels' code sends 302 1,456 times, all with sub-ids 40..50 or 100.
    - Nothing to port. Of the slot-36 callers GASJET.md §10 listed, only `0x45b2c0` (type 10's projectiles, which no
      script makes) remains unported.

161. ~~The cartoon outlines.~~ Done 2026-12-15 ([docs/FORMAT_VSH.md](FORMAT_VSH.md) §6.1). From the ROADMAP's "cartoon
    outlines, the shader-less paths of the non-skinned meshes (`0x444870`, `0x445a40`)".
    - **Found: the original never draws them.** The outline is `0x426bc0`'s second draw, for render nodes of type 5
      in `0x425c00`'s lists. Only `0x445a40` makes such nodes, and `0x443320` calls it only for a mode-5 instance
      (`+0x128` bit `0x20`) whose mesh object has `+8` clear. The `.ins` loader sets `+8` = 1 (`0x41f690(1)`)
      whenever the renderer has vertex shaders and the level's `.hsm` opens (`0x447260`), which is every level of
      every install. Without vertex shaders `+8` is 0, but `0x443320` then clears bits `0x60` at every draw, so
      `0x444870` runs instead. The other stores of a type 5 (`0x42b7cf`, `0x42cbbf`, `0x471aa0`) are states of other
      state machines.
    - So the outline, the inline toon (`0x426bc0`, `0x4274b0`'s per-node draw) and, where vertex shaders exist, the
      non-skinned paths are dead code. That agrees with RENDER_STATES.md's logs (no draw of those programs in 24.6 M).
      Nothing to port; the ROADMAP's item is gone, and USAGE.md no longer lists the outlines (or the shadows, drawn
      since step 115) as missing.

162. ~~The shadows of objects attached to another and of a player's second body.~~ Done 2026-12-15
    ([docs/RENDER_STATES.md](RENDER_STATES.md) §4.1). From the ROADMAP's "the shadows of objects attached to another
    (their root's `+0x13c`, `+0x138`) and of a player's second body (`0x452ee0(1)`)".
    - **Found: neither happens.** A game object's parent `+0x138` is 0 from the base ctor (`0x4345e8`) and from
      SetTypeInstance's copy of the `.ins` instance; the other writers of a `+0x138` are other structures. Her second
      body is her `+0xc00` in her states 2 and 3, the butterfly of message 334, which gets neither `+0x128` bit 1 (the
      cast test `0x42965d`) nor a `+0x13c`; no script sends 1191, 1192 or 60 to any level's butterfly.
    - The port already casts from the object itself and from her first body only; `src/view.c`'s comment now says
      why. The ROADMAP's lone "particles" left from the old renderer item went with it: the particle work left is
      the pool's list V item.

163. ~~The camera's motions no script uses (kinds 1, 4, 7, 8 and 9).~~ Done 2026-12-15 ([docs/CAMERA.md](CAMERA.md)
    §9.1).
    - **Found: none of them shows.** The kind M+0x198 is written only by `0x40df00`. Kind 1, a fly camera (`0x40e0d0`:
      six inputs × the camera's axes × 500 × 0.1), is set by message 520 and, at every level's load (`0x40bed0`), on the
      render camera `0x4d6300`, which no viewport uses: `[0x4da4e8]` is −1 from that same function and nothing else
      writes it. Kinds 4, 7 and 9 come only from messages 527, 524 and 525. Kind 8 is never set.
    - No script on the 16 levels sends 520, 524, 525 or 527, and no code puts those ids in a message.
    - Nothing to port; CAMERA.md's tables say so.

164. ~~Type 11's `+0x164` bit 0x800 and its messages 342..344 and 346.~~ Done 2026-12-15 ([docs/TOOLS.md](TOOLS.md)
    §10.9).
    - **Found: neither is used.** `0x44e06a` and `0x473fc6`, which the ROADMAP called her aim, are in the menus' item
      lists `0x44df50` and `0x473610` and test a menu item's flags. A scan of every load of a `+0x164` field for a
      test of 0x800 finds none: the box's slot 2 and hit write the bit and nothing reads it. The 16 levels' scripts
      never send 342, 343, 344 or 346, and no code stores those ids.
    - Nothing to port.

165. ~~The particle pool's list V and its other users; message 1512's list-B mode.~~ Done 2026-12-15
    ([docs/HUD.md](HUD.md) §8.1, [docs/PARTICLE.md](PARTICLE.md) §1, §10, §24, [docs/MENU.md](MENU.md) §7.12, §7.15,
    §7.18).
    - **Found: list V and the list-B mode are not used.** Only the walk, the clear and the removal touch list V's head
      `+0x70cb8`; nothing adds an entry. The nine sends of 1512 (Garden, Level_01) all carry flag 1, and no code
      sends 1512. The dashboard's particles (step 118) and `0x49c570` (step 144) were already ported.
    - **Ported: the menus' use of the dashboard pool.** `0x49b710(x, y)` starts ten notes in group 0 (callback
      `0x49b5e0`: a rising arc with a cosine wobble, growing to a random cap, looping every 3 s). The music page's
      confirm clears the pool and starts them at (135, 275), and its draw runs group 0 after the two pictures; the
      tally (0x21) starts the seed burst `0x4941c0(280, 190, 2000, 230, 350, 0)` on tick 1 and runs group 0 after the
      count; both pages, and the credits' enter (which starts ten that nothing runs) and confirm, clear it.
      `hud_dash_menu`, `hud_dash_clear`, `hud_dash_page` in `src/hud.c`; the menus reach the `Hud` through
      `Menu.hud`. The view's HUD now runs only off the menus (page ≤ 0), as Game::Frame's does (App+0).
    - Checked: the original's music page has 7 note quads whose scales and wobble fit the formulas (the youngest's
      speed 673); its credits page has none. The 15 levels' 60 s logs are byte-equal to the previous build's, and the
      12 saved menu pages compare as before.

166. ~~The objects the original makes at run time.~~ Done 2026-12-15 ([docs/FORMAT_INS.md](FORMAT_INS.md) §9).
    - **Found: none is made at run time.** The five slots that Level_01's list holds in the original and not in the
      viewer (1811, 2286, 2287, 2293, 2294; step 90, and again at 5 s with this build: 214 against 209 objects, no
      other difference) are `.ins` cameras. The loader makes an object of each (`0x41e36f`, vtable `0x4bbeb8`, kind 3)
      and attaches it to its sector, so the cameras in the drawn sectors join the frame's list.
    - **They do nothing.** Every slot of the vtable but 16 (the position, for message 521) is a stub that returns
      0, false or nothing; the walks of the list call those or skip the object (the cull returns 0, so bit 0x80 stays
      clear), and the passes for the player skip kind 3. The other objects keep their order. The table's only writers
      are the loader, the light's loader and SetTypeInstance (in place), so no object joins it at run time.
    - Nothing to port; the port keeps the cameras out of its lists.

167. ~~The NPCs' butterfly mode (`+0x2fa`, `0x462c80`, `0x462e10`).~~ Done 2026-12-15 ([docs/NPC.md](NPC.md) §5.5,
    [docs/FADE.md](FADE.md) §4). From the ROADMAP's "the NPCs' butterfly mode".
    - **Found.** It is what tool 3 does to an NPC. Every NPC joins the wand's table at its init with no replacement,
      so the direct use converts one: `0x455de0` calls its slot 63 `0x462c80`. The 8 story levels give their NPCs a
      butterfly mesh (message 302 sub-id 44, 242 sends; n, the spread, is 200 in 195 of them). Slot 63 snaps the fade
      to 1, stops its clip, sets `+0x2fa` and starts three butterflies (18 rand(), picture 73), then lets go of the
      object it carries (slot 60). In the mode the step runs `0x462e10` instead of its walk: each butterfly picks a
      point within the spread of the mesh's point when its timer runs out and flies there at 300 a second, its wings
      drawn as tool 4's. The loop stops; there is no chatter and no request. The reset `0x462360` ends the mode and
      clears the wand entry's `+0xd`.
    - **Ported.** `flutter_npc_start` and `flutter_npc_fly` (`src/flutter.c`, reusing tool 4's wings and turns), the
      NPC's fields (`src/npc.h`), slot 63 (`wh_npc_convert`), the mode's step in `npc_tick`, sub-id 44's point and the
      reset (`src/view.c`).
    - **And the draw.** NPCs are cartoon objects, which the port drew whole when faded (CARTOON_A). The original's
      shot shows nothing of a converted NPC, so the port now draws no pack of a cartoon object at alpha 0.
    - **Checked.** `out/b167/btr.py` on Level_07 ("3:NEXT 7:USE 9:USE", her set at (11800, −150, 200) at 5 s). NPC 611
      is converted at 9.32 s (the port: 9.34), with mesh 610 and spread 500. Slot 63 (1 of 1) and all 412 steps of
      its butterflies are bit-exact through `out/b167/chk.exe`, seeds included. The shots at 10.5 s with the
      original's camera agree that the NPC is gone. The 15 levels' 60 s logs are byte-equal to the previous build's.

168. ~~The fog: the original's shot of MG_02 at 24 s pales the far house and the bag's pieces, the port's does not
    (step 131).~~ Done 2026-12-15 ([docs/RENDER_STATES.md](RENDER_STATES.md) §2.1, [docs/FADE.md](FADE.md) §4,
    [docs/DIALOG.md](DIALOG.md) §2).
    - **Found: there is no fog; the frame's order differs.** The pixel probe on the house's roof shows the house drawn
      before the world, then the level's cloud sheet (a blended `.sts` sub, `0x420fcb`) drawn over it twice. A trace
      of the frame (`out/b168/py/ordtr.py`) gives `0x40adf0`'s two passes: the sky, the renderer's slot 1 (list 0, key
      `0x80000000`), the world opaque and blended, the shadows; then slot 3 (list 0, key `0x40000000`), the parallax's
      instance pass, the world's blended subs again, the instance passes on `App+0x84` and on the lists 3..6
      (`0x425bd0`), slot 7; then a depth clear and the list `0x4d62ec`.
    - The key of an object's blocks is `0x80000000`, or `0x40000000` when its `+0x128` has bit 1 (`0x4433d4`). So
      the opaque packs of plain instances, NPCs and most classes come before the world, which hides them by depth;
      the shadows fall on them and the blended world covers them twice. Those of the player and the other casters
      come after the shadows. Faded objects and blended packs come after the second blended world.
    - The objects whose listener `+0x9c` is `0x4d62ec` (372's cards, 455's fade objects, 426's object) put all their
      blocks into that list (`0x443014`), drawn after the depth clear: the world never hides a dialogue card.
    - **Ported.** `draw_models` (`src/view.c`) draws in those four places; the frame draws the blended world twice,
      the shadows after the first objects, and clears the depth before the cards (`Obj.late`).
    - **Checked.** The 15 levels' 60 s logs are byte-equal to the previous build's. `tools/shotcmp.py --view-only` on
      the saved shots, mean difference to the original: Level_02 9.71 → 2.08, Level_07 6.69 → 2.86, Level_08 6.57 →
      2.52, MG_03 12.75 → 6.93, MG_05 11.67 → 8.61 (the dialogue card whole instead of cut by the floor), Level_03
      8.27 → 7.20, Garden 9.25 → 8.86, the others unchanged; MG_02 at 23.72 s 7.55 → 2.07, the roof `a4c7f2` against
      the original's `a4c8f3`. `tools/backendcmp.py`: Vulkan within 1/255 of D3D11 (Level_07 without `--time` varies
      run to run with the previous build too).
169. ~~A playtester's report on 0.6.0: the dialogue portraits clipped through the world, she held something on the
    first level, the intro's camera moved at random with characters missing at "Strawberry Shortcake!", she could
    move while a gate unlocked, the sparkles of the seeds she dropped never went away, the unlocked characters showed
    Strawberry.~~ Done 2026-12-15 ([docs/MENU.md](MENU.md) §7.14, [docs/RENDER_STATES.md](RENDER_STATES.md) §2.1,
    [docs/HUD.md](HUD.md) §7, [docs/COLLECT.md](COLLECT.md) §3.2, [docs/TOOLS.md](TOOLS.md) §8.1).
    - **The portraits** were step 168's: the dialogue cards are drawn after a depth clear. `tools/shotcmp.py
      --view-only` on MG_05: the step-167 build's card is cut by the floor, step 168's whole, as the original's.
    - **The unlocked characters.** `0x451ba0`'s swap was not ported. Every story level sends five 332 [player, obj];
      `0x4543e1` files each friend by the first bit 1 << 1..6 of its mesh nodes' tags (`0x435360`), gives it her
      mocap set, a blender with her automatic blends, a shadow and kind 1. `0x451ba0` detaches them all and the one
      worn takes her clock's fields `+0xc0..+0xfc` and becomes her controller's object, her face's and her body
      (`0x452ee0(0)`); `0x451ce0` puts it at her place every update. Ported as `friend_add` and `friend_wear`
      (`src/view.c`): her slot takes the friend's model and instance (Obj.model / inst, a new `tex` and face), her
      own scale stays (`World.her_model`). `0x451ce0` also sets her box's mesh mask `+0x150` (0x20, or 1 << 3, 2, 4, 1,
      6 for the friends 0..4): the port had left it at −1 and drew every look of the box at once (`dtank_her`).
      `--character N` (page 0x20's carousel, 0..5) picks one for a `--view` run. Level_03 at 20 s with 1, 3 and 5: Angel
      Cake, Raspberry Torte and a third friend, as the HUD's icon shows, each in her walk with the watering can at
      her hand. Choosing her own again (page 0x20 from the pause) puts her model back, without the fields (0x451bf9).
    - **The opening's missing characters.** Message 1190 [obj] (`0x459af0`) was not ported: the object joins a list
      that `0x459b60` draws every frame whatever the cull (sphere at `+0xc`, radius 100, attached). Level_01's opening
      sends it for her double 1678, the butterfly 1706 and the friend who calls her (1682 at difficulty 0), whose
      clip runs her over the bridge while her bbox node's sphere stays at rest, so the port culled her. The camera's
      CAM lines already equal the original's (`out/shots/cam_orig_Level_01.txt`, within 0.7 through 30 s); the shot
      looked random because it framed an empty bridge. Ported (`World.always`, `draw_models`); shots at 12.5, 15 and
      18 s now show the friend on the bridge and at the gate.
    - **Moving while a gate opens.** Game::Frame's player walk `0x4028b0` skips every player's update while the
      VM's hold `[0x5349b4]+8` (= `App+0x94`'s `+8`) is set: the lock's sequence `0x4674a0` from state 1 to the end of
      state 5, and message 1172. The port kept the flag (`hud.vm8`) for the HUD only; `class_tick` now skips her
      update while it is set (her clock still runs). Level_03 `--set-pos 17:-46698,-1500,-29027 --press 19:right:3`:
      before, she walked 570 units during the sequence; now she stands from 17.84 to 23.39 s.
    - **The dropped seeds' sparkles.** A dropped seed's flight ends with slot 33 `0x466410`, which clears `+0x174`
      before detaching; the cleared flag sends its three orbiting sparkles (`0x495270`) to their 0.3 s fade. The
      port only detached it (`seed_end` now does both, for `seed_tick` and `seed_mg_tick`). Level_02 `--set-pos
      5:149240,4950,62197 --give-seeds 8 --time 20`: 27 orbiting particles left for good after 14.5 s before, the 3 of
      pickup 503 in view now.
    - **Held item: not reproduced.** On Level_01 at difficulty 0 her tool index is 0 on every tick of the 60 s and
      90 s runs, and her hands are empty in shots of v0.6.0 and of this build. At difficulty 1 and up the ctor
      (`0x4509b5`) owns every tool and she holds the watering can, and in the Garden (level index 14) at every
      difficulty: the original does the same (step 109's toolcmp Garden run, equal in every frame).
    - **Checked.** The 15 levels' 60 s logs byte-equal to step 168's (none picks a character, opens a lock or drops a
      seed in them). **Not checked** against the original: the worn friend's pose and look (no trace of a run with a
      character), Level_08's 1190 (object 1114), her shadow during the hold (`0x4031aa` casts none; the port still
      does). The previous exe was out/b169/prev.exe (pruned 2026-12-15).
170. ~~Her shadow during the VM's hold (step 169's "not checked"), and the NPCs the port steps before its first list
    (the ROADMAP's Phase 5 list, [docs/NPC.md](NPC.md) §8 item 1).~~ Done 2026-12-15 ([docs/NPC.md](NPC.md) §5.2, §7,
    [docs/HUD.md](HUD.md) §7, [docs/RENDER_STATES.md](RENDER_STATES.md) §4.1).
    - **Her shadow.** Game::Frame casts her bodies' shadows (`0x4031c2`..`0x4031ea`, `0x429620`) only while the VM's
      hold `[0x5349b4]+8` is clear (`0x4031aa`), read after the frame's walks. `shadow_build` now skips her then. A
      free camera on Level_03 during the lock's sequence (`--time 20 --set-pos 17:-46698,-1500,-29027 --press
      19:right:3 --cam -46692,-1100,-29400,0,-45`): the previous build draws her shadow, this one none (601 pixels).
    - **The first lists.** `out/b170/py/ltr.py LEVEL S DIR [T1]` logs `0x4026a0`'s points before `0x4145f0`, the
      list at each walk `0x402990` and the NPC steps `0x462470`. Until camera 0 has a motion its eye is (0, 0, 0):
      Level_04's list from there has 89 objects and the walks at 0 and at 0.10 step 358, 364 and 366; Level_05's
      (0, 0, 0) has no `.vis` entry, `0x4145f0` keeps the lookup's 0 and `0x4147b0` lists nothing. The port kept no
      list there and stepped every attached NPC (31 on Level_04 and on Level_05, three times). `tick_list` now
      builds the list from (0, 0, 0) with no view until the camera's first motion, and `obj_list` lists nothing
      for an eye with no entry when the level has `.vis` data (it listed every sector).
    - **Checked.** Level_04's port list at 0 equals the original's but for object 896 (open, NPC.md §8); its NPC
      lines at 0, 0.09 and 0.10 step 358, 364, 366, and npccmp `--view-only` and `--frames`: 5 NPCs stepped in the
      original, 5 in the viewer (31 before), the bats' paths unchanged. Level_05 steps none. rand() draws in 30 s
      against the census (`out/b129/rc`): Level_04 16129 → 16057 (the original 16077), Level_05 5287 → 5231
      (5266; the confirm page's panel draws a machine-timed 16..37). The 60 s logs: 13 levels byte-equal, Level_04
      and Level_05 without the NPCs' steps at 0 and their sounds' draws. The `--frames` suite's summaries equal but
      for npccmp Level_04's count. The previous exe was out/b170/prev.exe (pruned 2026-12-15).
171. ~~The order of the objects in the frame's list (step 170's Level_04 object 896 and the order after the cull).~~
    Done 2026-12-15 ([docs/FORMAT_INS.md](FORMAT_INS.md) §9, §9.1, [docs/NPC.md](NPC.md) §8).
    - **896.** An `.ins` camera (`0x41e36f`), which step 166 left out of the port's lists on purpose.
    - **The pose cache.** The clock `0x4438a0` takes a cached pose (`0x50cce8`: hit `0x434d70`, keep `0x434e50`,
      the allocator `0x444820` over six buckets) for a still object with no path and then neither poses nor
      relinks it; the cull `0x435590` keeps a still object's sphere (`+0xac` = 1) and poses only what passes the
      frustum and distance tests (a model with no mesh or hull nodes when stale). Ported as `pc_test`, `pc_keep`
      and the cull's `sph`; the loader's `+0xac` = 2 for models with light nodes needs `.ins`'s `S+0x24` count
      (`InsModel.nlight`). Messages 3 and 4 clear it; message 122 kind 3 (the soft presses) clears the cache fields
      and poses once (`0x4b25b0`).
    - **Her re-cell.** Her update relinks her once a frame at (x, 43 + y, z) (`0x4537c0`), though her bit 0x20 skips
      the clock's relink; `her_recell` after her tick (and the ride's). The markers' readers pose a stale object
      (`0x4372c0`), as `traj_fresh` does now for models without a trajectory.
    - **Her tools before the list.** Her slot 4 runs the tool controllers (`0x48aa70`, `0x48a2f0`, `0x489880`, in that
      order) inside her update, before `Game::Frame` builds the list; the port ticked them after the walk, so tools 44,
      50 and 51 were missing from Level_04's list at 0.10 s.
    - **Checked.** Level_04 (`out/b170/py/ltr.py`) from 0 to 0.30 s: the same set as the original at every walk (the
      previous build differed at 0.10), the order equal up to 261, which the camera feed's ray (`0x44c9bf`, not
      ported) poses every frame. Level_03 `tools/pickfxcmp.py --frames --list-at 0.5,1,2,3`: the same sets; the
      longest common order 122/119/120/122 of 171 (81/92/88/83 before); the soft presses' group in the reverse of the
      original's order (open). toolcmp equal to the previous build; the `--frames` suite's summaries equal. 60 s
      logs: MG_01, 02, 03, 05, 06 byte-equal; Garden, Level_02, 05, 06, MG_04 the same lines reordered; Level_01, 03,
      04, 07, 08 differ in the walk's order (particles, sways, rand draws; Level_03 two more TRAJF at 0 from the
      presses' pose). rand() draws in 30 s against the census: Level_01 11965 (orig 11968, was 11969), Level_03 5596
      (5607, 5603), Level_04 16053 (16077, 16057), Level_07 6482 (6206, 6475), Level_08 21262 (21247, 21245). The
      previous exe was out/b171/prev.exe (pruned 2026-12-15).
172. ~~The camera feed's ray (`0x44c9bf`) and the hold it calls (slot 31 `0x4568f0`, [docs/FADE.md](FADE.md) §6
    item 3).~~ Done 2026-12-15 ([docs/FADE.md](FADE.md) §2, [docs/RAY.md](RAY.md) §4, [docs/VM.md](VM.md),
    [docs/FORMAT_INS.md](FORMAT_INS.md) §9.1).
    - **The ray.** The end of `0x44bc40`, after the cameras ran: from her camera's eye pushed back 50 units to her
      `+0xc` plus 100 times her `+0x4c` (up), mask −1, every frame while there is a player (`out/b172/py/fray.py`
      logs it: FRAY, FHIT, FHOLD). `feed_ray` at the end of `cam_frame`; `--feed-log` writes the port's FRAY lines.
    - **The hold.** A hit object (type 3) whose class word has `0x1000` gets slot 31: rate 4, target 0.75, `+0x160`
      = `+0x161` = 1; the tick ends the hold the frame after the ray stops hitting it (`clear_step`). Message 320
      clears both flags. The bit comes from message 1201 [inst, flags] (`0x404f44`: flags 1, 4, 8 set `0x800`,
      `0x1000`, `0x2000`, flag 2 `+8` bit `0x100`; 1202 `0x404ed8` clears them), which the port ignored: 423 in the
      scripts, all flag 4, on MG_01, MG_03, MG_05, MG_06 and Level_06 (`out/b172/py/m1201.py`). The byte `0x545160`
      that skips the fade tick is App+0x190 bit 3 (`0x403077`).
    - **The queries' clock.** `traj_fresh` now runs slot 3 for every stale object but the classes with the stub slot
      3, as `0x439210` (`0x43926b`) and the other queries do (step 171's entry said so; the change was not in it).
      So the ray relinks Level_04's 261 after her tools.
    - **Checked.** MG_01 over 97 s: the port's rays equal the original's (A, B, the hit and its fraction), and the
      objects held are the original's in order, each for the same span a tick earlier (11, 53, 434, 82, 425, 419, 105,
      113). Level_04's lists (`out/b170/py/ltr.py`) equal the original's, order included, at 0.10, 0.20, 0.22, 0.29
      and 0.30 s (0.17: 266 and 168 of sector 29 swapped). Level_03 `pickfxcmp --list-at 0.5,1,2,3`: the same sets,
      the longest common order 126/125/129/125 of 171 (step 171: 122/119/120/122). toolcmp and the `--frames`
      suite equal to step 171's. 60 s logs: 11 levels byte-equal; Level_01, 03, 07 and 08 differ only in the paths'
      first TRAJF line, now at tick 1 instead of 9 (the original clocks them in its frames at time 0: the clock
      `0x4438a0` on Level_01's 1766 and 1064 in frames 0 to 3, `out/b172/py/tj.py`). The previous exe was
      out/b171/new.exe (pruned 2026-12-15).
173. ~~The soft presses' order on Level_03's list (step 171's open item).~~ Done 2026-12-15
    ([docs/FORMAT_INS.md](FORMAT_INS.md) §9.1).
    - **Every frame flips them.** The presses 93..97, 124..128 and the box 1401 are posed in every frame (by the cull
      and the camera feed's ray: never cached, never a kept sphere), and the cull's walk sends each posed object to
      its sector's head, so their order flips at every walk, through the page 0x20 frames at time 0 too
      (`out/b171/py/rtr.py`). The count of those frames is the machine's: 28, 29, 30 and 35 walks at 0 in four traced
      runs, and two fresh runs (out/b173/R1, R2) had the presses in opposite orders at 0.51 s. The trace's `# F` lines
      hold five frames at 0, so `--frames` cannot replay that parity.
    - **Tick 9 under page 0x20.** The port's frame at tick 9 (the one that closes the page, or under `--vm-frames` one
      more of the page's) shared tick 1's `pose_gen`, so its cull posed nothing and the flips lost a step. It now
      counts as a frame of its own (`game_frame`).
    - **Checked.** Step 172's saved Level_03 run (`tools/pickfxcmp.py --frames --list-at 0.5,1,2,3`): the presses in
      the original's order at all four times; the longest common order 170/169/166/161 of 171 (was 126/125/129/125),
      the pickfx summary equal to step 172's. Left: the type 170 blowers 1052 and 888 (no mesh: the cull's other
      path `0x435897`), 1402 against 1401 from 1 s, the groups of sectors 36, 38 and 45 at 3 s. toolcmp and the
      `--frames` suite's summaries equal to step 172's. 60 s logs: 11 levels byte-equal; Level_01, 03, 07 and 08 add
      the paths' clock at tick 9 (TRAJF; the original clocks them in its frames at time 0, step 172), and Level_01
      swaps two NOCOL lines at 10. The previous exe was out/b173/prev.exe (pruned 2026-12-21).
174. ~~The rest of Level_03's list order (step 173's open items: the blowers 1052 and 888, the box 1402, sectors 36, 38
    and 45).~~ Done 2026-12-16 ([docs/FORMAT_INS.md](FORMAT_INS.md) §9, §9.1, [docs/WIND.md](WIND.md) §3).
    - **The blowers.** The sphere cull `0x466430` ends (`0x4665d3`) as the base cull's `0x435897`: slot 3 when the
      frustum and distance tests passed and the object was not posed in this frame. The port's sphere cull posed only
      models with mesh or hull nodes (`0x4664dd`), so it never posed the type 170 blowers. Their tick `0x46a280`
      writes `+0xc4` = −1 first (`0x46a28f`), so the clock never takes a cached pose for them; the original's walk
      runs it in the frames under page 0x20 too (`+0xc4` = −1 from the second frame at time 0, `out/b174/py/ctr.py`,
      which logs slot 3's, the clock's and message 3's callers with the cache fields). `obj_cull` now clocks a
      sphere-class object at its end, and `class_tick` writes the blowers' speed for every listed one, the page's
      frames included.
    - **Which frame's list.** `tools/pickfxcmp.py` read the original's list in `0x487a70`, after the frame's VMFrame
      (`0x4032ef` after `0x403223`), where the time is already the next tick's: its OLIST t was the list of the frame
      before the first frame at t (`out/b174/py/ptr.py`: pickfxcmp's run with the relinks per frame), the port's the
      list of that first frame, written twice for two frames at one time. For what is posed every frame that is one
      flip: step 173's "presses in the original's order" on the saved run compared two frames. The tool now reads it
      at the walk `0x402990` (as `out/b170/py/ltr.py`), and the port writes it once.
    - **1402 and the groups.** 1402's animation starts with message 3 from the tick at 0.50 s (`DELAY 50` in its
      init), and the next frame's cull poses it: on both sides. Read at the right frame, every difference left in
      sectors 32, 34, 44, 45 and 46 is the groups posed every frame at the other parity (`out/b174/flipcmp.py ORIG
      VIEW LEVEL`), the machine's count of page 0x20's frames (step 173): the saved run and fresh F2 at the other
      parity, fresh F1 and F3 at the port's.
    - **Checked.** Fresh Level_03 run F3 (`tools/pickfxcmp.py Level_03 --frames --list-at
      0.49,0.5,0.51,0.52,0.53,1,2,3`): the port's lists equal the original's, order included, at all eight times (171
      of 171; the previous build 169..170, 1052 and 888 out of place); the saved run, F1 and F2: per sector equal or
      flipped, nothing else. toolcmp and the `--frames` suite's summaries equal to step 173's; 60 s logs of all 15
      levels byte-equal. The previous exe was out/b174/prev.exe (pruned 2026-12-21).
175. ~~The game's dt `[0x55a110]` under `--vm-frames` (ROADMAP §7 item 3): what reads it before Game::Frame's
    `0x487a70` sets it steps by the frame before's.~~ Done 2026-12-16 ([docs/VM.md](VM.md) §5, [docs/FACE.md](FACE.md),
    [docs/DIALOG.md](DIALOG.md); src/view.c, src/wand.c, src/wand.h).
    - **The census.** `out/b175/py/dtf.py` lists the 98 functions with a `[0x55a110]` operand (function starts: the
      call targets and the class slots of out/classes.json), `roots.py` their callers up to Game::Frame's call sites
      or a slot. Before the store (`0x4032ef`): her update (`0x4030d4`), the walk's slot 6 ticks, `0x403115` ..
      `0x40319a`, the VM's tick (`0x403223`); after it: `0x402d10` and `0x402b50`. Checked against each port reader's
      dt: the key `0x464d90`, the plants `0x46ca10` and the wade `0x466bd0` read the clock's `+0x28` (the frame's own,
      as the port had).
    - **Changed to the frame before's** (`vip_dt`): her face and type 200's (`0x47bf60`), the wand list's tick
      `0x455ed0` (`tool_wand` takes it apart from her `+0x3ec`, which the use `0x454fb0` steps by), tool 3's HUD
      (`0x48d060` .. in her update), the box `0x45f990`, the respawn clocks `0x465f60` / `0x46de60` / `0x46e050` /
      `0x46e260`, the seeds' flight `0x465830` / `0x465dd0`, the motes `0x46e980`, the swarm `0x45d190`, the dialogue
      `0x45c5c0`, and the ambience `0x45b9d0` (Game::Frame `0x40318b`: the port ran it after `vip_dt` took the frame's
      own, so `game_frame` keeps the frame before's as `gdt`).
    - **The load's frame.** A fresh Garden run of the original (`out/b175/py/ftr.py LEVEL S DIR`: toolcmp's run with
      `0x47bf60`'s timer `+0x18` and `[0x55a110]` at `0x47bf8b`) reads 0.1 in the frame after the load: her update
      ran once for it with 0.1 s. Her update, the ride's face (now also once, at tick 1) and what they read take it
      there (`her_gdt`); the pool, the interpolators and the walk, which the port steps in each of ticks 1..9, keep
      tick 9's (0.1 there doubled MG_01's and MG_06's type 8 draws: wakecmp's 282/282 at 200 went to 282/307).
    - **Checked.** On the original's frames (`--vm-frames`, `out/b175/py/fcmp2.py ORIG VIEW OWNER`): the Garden's
      547 face steps equal the original's, dt and timer bit for bit (the previous build: the frame's own dt in each);
      Level_02's 808 steps all at the original's dt, the timer from the first blink on a `rand()` draw away (page
      0x20's machine-timed draws). toolcmp's four reference runs and the `--frames` suite's summaries equal to step
      174's. Free runs: facecmp nearer the original on the Garden (0 blinks off, was 1), Level_02 (82 faces set of 83,
      was 92), Level_03 (125 of 127, was 121), Level_08 and MG_02, Level_07 42 of 37 (was 40); animcmp MG_02 16 of 16
      requests aligned (was 14), Level_07's 5 s offsets gone; soundcmp Level_01 / 07 moved by the faces' `rand()`
      (the same with the ambience on its old dt). 60 s logs: MG_01 and MG_06 byte-equal, the others from her first
      face step at 0.28 s. The previous exe was out/b175/prev.exe (pruned 2026-12-21).
176. ~~Type 326, the wand's planters that come back (ROADMAP §7 item 3: its slot 6 `0x4606b0` read `[0x55a110]` and
    was not ported).~~ Done 2026-12-16 ([docs/TOOLS.md](TOOLS.md) §9.5, [docs/PARTICLE.md](PARTICLE.md) §36,
    [docs/VM.md](VM.md) §5; src/view.c, src/particle.c, src/particle.h, src/wand.c, src/wand.h).
    - **The readers left.** The five functions with a `[0x55a110]` operand that src never names are classes: type 326
      (`0x4606b0`, its FX's timers under `0x492670`), type 300 (`0x4979c0`, `0x4975d0`), type 160 (`0x499860`); type
      340's `0x4643b0` is named only in the docs. Type 326 overrides slots 1, 6 and 7: its init lists it with the wand,
      its tick is a six-state machine (out, open, still; the conversion's fade out, shut, fade in) with two FX of the
      pool, and the port had only hidden it (`+8` bit 0x40) at the conversion, for good, its entry never re-armed.
    - **The port.** `t326_tick` from `class_tick` for the listed ones, by `vip_dt` (the walk's slot 6 runs before the
      store: the trace's slot 6 dt is the pool's of the frame before), clips through `anim_play` / `anim_pass_len`,
      the fade through `clear`, sound `0x5a` through `snd_event`; the wand's conversion calls `WandHost.t326`
      (`wh_t326`: state 4, 0.5 s, `gone`). The FX: `part_t326_rise` (`0x492670` / `0x492910`: a line of 5 shards along
      the object's first axis every 0.13 s for 2 s, then rings of 8 every 0.2 s) and `part_t326_puff` (`0x492630` /
      `0x4926c0`: 3 puffs every 0.1 s for 1 s), `crate_shard` with the alpha's full value (`0x492d30` is `0x492c80`
      at 128).
    - **Checked.** `out/b176/py/str.py Level_04 80 DIR --setpos "65:-1400,100,-3000" --keys "66:NEXT 68:USE"` (raw
      words: the slot 6 ticks, the conversion, clips, sounds, timers, each billboard made and each update): on the
      original's frames the port's states change in the same frames for all five planters, with the same timers and
      fades (TOOLS.md §9.5); `out/b176/chk.exe` (mk.py, cmp.py) replays the FX: 760 shards, 198 puffs, 511 seeds
      and 19,474 updates bit-exact, the axis equal to the original's `+0x34`. A free run converts 700 again at 78 s.
      No planter is listed in any level's first 60 s, so the 60 s logs of all 15 levels are byte-equal; toolcmp's
      four reference runs equal. The previous exe was out/b176/prev.exe (pruned 2026-12-21).
177. ~~Type 300, the dandelions (ROADMAP §7 item 3: its tick `0x4979c0` and its seeds' update `0x497760`, under
    `0x4975d0`, read `[0x55a110]` and were not ported).~~ Done 2026-12-16 ([docs/TOOLS.md](TOOLS.md) §10.11,
    [docs/PARTICLE.md](PARTICLE.md) §37, [docs/VM.md](VM.md) §5; src/flutter.c, src/flutter.h, src/particle.c,
    src/particle.h, src/view.c).
    - **What it is.** Type 300 (class `0x4684c0`) is a dandelion: a billboard 50 over the object (the head, image
      61) that message 475 blows (20 seeds of the pool's along the object's marker way, image 64 into 62) and turns
      bald (image 63) over 1 s, faded out from 10 to 11 s; 476 sets it again. The Garden's 3 (643..645, blown one
      second apart by volume 72, set again 20 s later) and Level_01's 12; the port made them as plain objects with
      nothing drawn.
    - **The port.** `Dandelion` (`dandelion_set`, `dandelion_blow`, `dandelion_tick`) in src/flutter.c, ticked from
      the walk by `vip_dt` as the fireflies are, its billboards into the hives' list; the seeds `part_dandelion` /
      `dandelion_upd` in src/particle.c. The seeds' update draws a second quad (`0x486d90` from `0x497760`): the
      pool now keeps such quads in `xq`, which `game_frame` adds to the same list after the walk. Messages 475..477
      join the one-argument ids the dispatcher lets through.
    - **Checked.** `out/b177/py/ptr.py Garden 20 DIR --setpos "5:12613.8,506.7,181.8"` (raw words of the handler,
      sets, blows, seeds made, ticks and updates): `out/b177/chk.exe` (mk.py, cmp.py) replays the 2,747 ticks, the
      60 seeds made (with the seed after each), their 24,700 updates and 2,060 second quads bit-exact. On the
      original's frames 2,410 of the 2,423 (object, VM time) tick groups are equal (count and dt, `out/b177/pair.py`);
      the rest are at 5.38..5.46 s, where her camera after the set-pos differs (the original stalls 10 VM times after
      it and she walks on before falling, so 475 comes at 5.38 s there, 5.27 s in the port). Shots of both at 6.5 s
      show the heads and the seeds alike. No dandelion is blown or seen in any level's first 60 s, so the 60 s logs
      of all 15 levels are byte-equal but for the new DANDELION make lines; toolcmp's four reference runs equal. The
      previous exe was out/b177/prev.exe (pruned 2026-12-21).
178. ~~Type 160, a spray of rings (ROADMAP §7 item 3: its update `0x4999a0`, under its start `0x499860`, read
    `[0x55a110]` and was not ported).~~ Done 2026-12-16 ([docs/PARTICLE.md](PARTICLE.md) §38, [docs/VM.md](VM.md) §5;
    src/particle.c, src/particle.h, src/view.c).
    - **What it is.** Type 160 (class `0x46a820` on the sphere base) is a spray that message 420 starts: 100
      billboards of the pool's (image 42, added) in ten rings of ten, 0.1 s apart, each on a quarter circle about the
      way to its first marker, rising and falling along it, turned toward the camera, spreading 300 units a second
      and going round once a second while the object is in view; it starts again the tick after the object comes
      into view, with sound event 0x1e while it is in view. Level_07's 1223..1225 at the end of the level (global
      state 50) and MG_05's 1375 and 1376 by volume 572; the port made them as plain objects.
    - **The port.** `part_t160` / `t160_upd` (src/particle.c; `Particle.dying` is `+0x80`), `t160_start` (messages
      420 / 421) and `t160_tick` (from `class_tick` for the listed ones) in src/view.c, slot 18's sound stop with the
      pinwheels' (`spin_unlisted`). 420 and 421 join the one-argument ids the dispatcher lets through. A test flag:
      `--send T:ID,ARG,..` queues a message after the first VM tick at T s or later (`SENDTEST` in `--anim-log`),
      as a script would have.
    - **Checked.** `python -I out/b178/py/ttr.py Level_07 76 DIR --setpos "70:122700,-3400,4200"` (the set-pos puts
      her into the end's volume; the scripts send the three 420s at 70.08, 70.70 and 71.20 s; raw words of the
      handler, starts, ticks, sounds, particles made, updates with the owner's flag and the eye):
      `out/b178/chk.exe` (mk.py, cmp.py) replays the 500 particles made (with the seed after each) and their 23,660
      updates bit-exact. On the original's frames (`--vm-frames`, `--set-pos 70.01:...`) the starts, the starts
      again and the sound come in the same frames for all three. Shots at 70.65 s (out/b178/s7, port_70_65.png) show
      the spray at the end gate's candy cane in both, nothing in the previous build. No 420 comes in any level's
      first 60 s: the 60 s logs of all 15 levels are byte-equal; toolcmp's four reference runs equal. MG_05's pair is
      not reached in a free run (the ride crashes without steering): `--send "10:420,16778591"` starts 1375 there.
      The previous exe was out/b178/prev.exe (pruned 2026-12-21).
179. ~~Type 340, the Garden's gift stands (ROADMAP §7 item 3: its tick `0x4643b0` read `[0x55a110]` and was the last
    reader not ported).~~ Done 2026-12-16 ([docs/COLLECT.md](COLLECT.md) §9, [docs/PARTICLE.md](PARTICLE.md) §39,
    [docs/VM.md](VM.md) §5, HUD.md §8, DIALOG.md, VOICE.md, TOOLS.md; src/view.c, src/hud.c, src/hud.h,
    src/particle.c, src/particle.h).
    - **What it is.** Type 340 (vtable `0x4bb4dc` on the base `0x4345b0`) is where the seeds a game keeps buy its
      sixteen bonus bytes: twelve stands in the Garden, the five friends at 300 seeds, a video at 400, the four
      recipes at 200 and two songs at 150. While she stands in its volume (message 352 every tick) the dialogue
      holder's card 0 shows with the stand's line ("Here you can unlock Lemon Meringue to use in the game.") and
      "Seeds needed: 300" at the top right (`0x459750`); the use buys it: the seeds fly from the count to it each
      frame, the sparkle `0x493ce0`, the price off the progress and its byte set, and the stand (a flower plant, at
      scale 0.01 until then) grows from the ground with a wobble in 1.5 s and opens its bud; the gift on top fades
      back in, and when she climbs onto it (355) "Great! You have unlocked a new gift!" with a jingle. Without the
      seeds, "I'm sorry! You don't have enough seeds..." and the price pulses bigger and redder. The port had them as
      plain objects at full size, and their messages were dropped.
    - **The port.** `t340_tick` / `t340_msg` / `t340_set` / `t340_buy` / `gift_price` (src/view.c, `Obj.t340`), the
      tick from `class_tick` for the listed ones by `vip_dt`; 352 and 355 join the one-argument ids the drain lets
      through. The price is queued by the walk (`World.price`, cleared at the walk's start so `--time` shots keep it)
      and drawn by `hud_price_draw` (src/hud.c). The sparkle: `part_sparkle` / `sparkle_t` (src/particle.c), its
      billboards type 11's shards and type 326's puffs (the same updates); tool 2's planting now throws it too. A test
      flag: `--seeds N` sets the progress's seeds for a `--view` run.
    - **Checked.** `python -I out/b179/py/gtr.py Garden 18 DIR --setpos "5:-1681,900,-143;11:-3057,10,957;12:-1523,
      1000,-233" --seeds 5:1000 --keys "9:USE"` (raw words of the tick, the messages and every call it makes) and the
      port on its frames (`--vm-frames`, each `--set-pos` 0.01 s later, `--seeds 1000 --press-vm --press
      "9:use:0.15"`), `python out/b179/py/pair.py TRACE PORTLOG`: the states, timers and scales equal the original's
      bit for bit in 185 of 186 ticks (the last a log artifact), the card at 5.33 s, the buy at 9.00 s, the reveal at
      12.48 s and the end at 16.48 s in the same frames; the flights at the same distances, their screen x 1 ulp off
      (the projection). The scale's `0x4bd9ec` is 31.415998 (`0x41fb53f7`): typed as 31.416f it was 1 ulp off.
      `out/b179/chk.exe` (mk.py, cmp.py) replays the sparkle's 111 billboards bit-exact. Shots at the original's
      camera: at 7 s the price, card and line as the original's (the first build lost the price in `--time` shots:
      the draw cleared the queue before the shot's frame); at 9.6 s the plant growing in its sparkle. The 60 s logs:
      14 levels byte-equal, the Garden's but for its 36 `T340MSG` lines; toolcmp's four reference runs and plantcmp's
      saved Level_07 run equal. The previous exe was out/b179/prev.exe (pruned 2026-12-21).

180. ~~The playtest report of 2026-12-16: the rides (MG_01's car chase, MG_03's butterfly, MG_05, MG_06's dream
    boat) never failed when the time ran out, at any difficulty.~~ Done 2026-12-16 ([docs/MINIGAME.md](MINIGAME.md)
    §1.6; src/view.c).
    - **What it was.** The time is the scripts' to end: each ride's object 1 polls it every tick with SENDNOW 348
      [player, var 5] (her handler's case `0x45457a`: `VM::SetVar(var, _ftol(+0xb84))`) and, at 0, holds her, takes
      the speed to 0, plays the time-up line (global 1 = 2) and after 2 s waits for the button, whose 1076 plays the
      mini-game again (`0x4079f0`, already ported). The port dropped 348, so var 5 kept the start time the script had
      stored and the branch never ran.
    - **The port.** `script_now` handles 348 for the player: `eko_set_var(var, (int32_t)mg_time)`.
    - **Checked.** Each ride with the time set to 3 s at 15 s (`--send 15:349,16777217,3`, MG_03's player
      16777216): she stops when the time is below 1 s (the timer at 0:00), the speed ramps to 0 and the time-up
      dialogue starts (MG_01 at tick 2651, MG_03 2051, MG_05 2271, MG_06 1701), none of which the previous build did;
      on MG_06 a press after it (`--press 25:enter`) ends the level with RequestLevel(0.5, 12, 1, 1), MG_06 again. The
      60 s logs of all 15 levels are byte-equal (no ride's time runs out that early). The previous exe was
      out/b180/prev.exe (pruned 2026-12-21).

181. ~~The load's frame on the Garden, MG_01 and MG_06 (ROADMAP §7 item 3: the viewer stepped the pool, the
    interpolators and the walk in each of ticks 1..9 by its own 0.01 s).~~ Done 2026-12-16 ([docs/VM.md](VM.md) §5,
    [docs/FACE.md](FACE.md); src/view.c).
    - **What it was.** Without page 0x20 the load's frame is one Game::Frame of 0.1 s. What it reads before
      `0x4032ef` stores the game dt `[0x55a110]` is what the menus left there, 0 (step 175's Garden face trace: 0 in
      every step before the frame labelled 10); its steps after its VM tick at 0 (the interpolators and the loss
      clock `0x44baf0` at `0x4032c6`, the pool `0x487a70` at `0x4032ef`) take its own 0.1 s once. The port runs those
      steps at the start of its next `game_frame` by `vip_dt`, which was 0 in tick 1, 0.01 in ticks 2..9 and 0.01
      (tick 9's) in the second frame: the walk's classes stepped 0.08 s in the load's frame, the pool and the
      interpolators 0.09 s by the second frame's end, and only her update (`her_gdt`) read the 0.1.
    - **The port.** `vip_dt` stays 0 through ticks 1..9 without the page and is 0.1 at the second frame (`frame_x`);
      `her_gdt` is gone (it equals `vip_dt` now). The pool's `FX` log lines carry its dt, as the original's do.
    - **Checked.** wakecmp MG_01 / MG_06 on the saved originals: type 8's first particles at 10 now as the
      original's (age 0.1000, t 0, not yet moved, alpha 0; the previous build: age 0.09, already moved), a mote's age
      equal to the clock after it; spawns, seeds and the rand() counts unchanged, the closed form's worst 0.078 /
      0.080 (with the pool's dt in `FX`). The `--frames` suite (cam, npc, move, mg), toolcmp's four reference runs and
      the A/B suite's other summaries equal to the previous build's. 60 s logs: 12 levels byte-equal, MG_03 and
      MG_05 but for `FX`'s dt; the Garden's loss clock state 1 at 100, not 101; MG_01's and MG_06's particles 0.01 s
      older. Left: the readers of the frame's own dt in the load's frame (the plants, the fades, the HUD's clocks, the
      voice lines, the soft presses), still 9 × 0.01 s. The previous exe was out/b181/prev.exe (pruned 2026-12-21).

182. ~~Stuck in the fall after jumping up onto a moving cloud (the playtest report of 2026-12-16: she jumps up onto
    a Level_01 cloud, plays the fall and keeps it after she has left the cloud).~~ Done 2026-12-16
    ([docs/RAY.md](RAY.md) §3, [docs/CLOUD.md](CLOUD.md) §7; src/view.c).
    - **What it was.** The clouds are on her no-collide list, so she rises through one from below; the ground test
      then finds its top. Under Level_01's lift 1766 (the ground at 60, the lift's top at 326 and up) a jump that
      just reaches it puts her feet inside the cloud's press box, so the ground test's ray (43 along her contact's
      normal, to 2.2 below her feet) starts inside the node. The original's `0x439210` then sets type 3, fraction 0,
      the object and the node (`0x4398e1`..`0x43991c`) and leaves the plane `0x4ec1e0` as it was: the plane of the
      last hit any ray or floor query wrote (the world's halves write it only on a hit, `0x416397`, `0x41695c`,
      `0x416cf9`; `0x414b10` at the load sets (0, 1, 0, 0)). Her feet go to the ray's start, so she rises 43 a frame
      out of the box onto its top. The port's `GelRay` started at zero, so the plane was (0, 0, 0): her contact's
      normal became 0, every later ray had length 0 and hit the same way, and with n.y = 0 below the slide's
      limit the slide started with a zero direction (speed 800, mode 2). Off the cloud in the air the slide's
      ramp is left as it is, and the 10 frames that reset it need |speed × dir| > 0.01 (`0x47b5c0`), so it never
      fell back: with the slide's speed not 0, `0x47cf10` posts the fall (21) on the ground too, for good.
    - **The port.** `World.qplane` is the global: `ray_test` and `floor_query` take it into a result whose world
      half did not hit, and leave theirs in it; `inst_ray`'s inside case does not write the plane.
    - **Checked.** `--set-pos 65.5:8050,250,-90` and a jump at each of 67.00..68.75 s by 0.25 under the lift: the
      previous build kept a zero normal and the slide's 800 in 6 of the 8 and ended in the fall (anim 1008) on the
      ground after walking off; now none, she stands on the lift and on the ground after it (anim 1000). The
      ray-replay runs of the A/B suite against the original's recorded rays: the misses' plane now equals the
      original's in 1,022 of Level_01's 1,212 (Garden 1,840 / 2,082, Level_03 1,570 / 2,797, Level_07 2,056 /
      2,064; none before; the replay casts the recorded rays alone, not the floor queries between them), the hits'
      unchanged; the suite's other summaries equal. The 60 s logs of all 15 levels are byte-equal. The previous
      exe was out/b182/prev.exe (pruned 2026-12-21).
183. ~~The load's frame's own dt on the Garden, MG_01 and MG_06 (ROADMAP §7 item 3: the readers of the clock's
    `+0x28` stepped 0.01 in each of the viewer's ticks 1..9, where the original's one load frame steps 0.1 once).~~
    Done 2026-12-17 ([docs/VM.md](VM.md) §5; src/view.c).
    - **What it was.** Step 181 gave the readers of the game's dt `[0x55a110]` the original's 0 and 0.1; those of the
      frame's own dt kept the viewer's 0.01 a tick. In the walk (the plants, the fades, the soft presses, the NPCs'
      step) that is 0.09 s where the original has 0.1 s (a soft press: 4 steps of 0.02, not 5); `0x402d10` (the
      HUD's clocks, the voice lines, the text box, type 321's prompt) runs at Game::Frame's `0x4032f6`, after the
      VM's tick at 0, so the port also ran it before that tick.
    - **The port.** Without page 0x20 the frame dt of ticks 1..8 is 0 and that of tick 9 the load's 0.1 s (tick 9
      runs after the cameras, so its walk has the original's list; her update keeps its 0.1 s in tick 1). game_frame
      skips `0x402d10` (now `frame_hud`) in ticks 1..9; script_run runs it once after the tick at 0's drain with 0.1,
      before the load frame's sound step (`0x4032fd`).
    - **Checked.** mgcmp `--frames` on the saved MG_01 / MG_06: the HUD's clock `[0x54519c]+0xc` (the fourth `ring`
      field) was 0.09 at 10 and 0.01 behind the original's to the end (2,760 of 2,761 and 2,773 of 2,774 frames
      below 20 s off; MG_01's largest gap 4.995 at the clock's wrap); now 1 (a rounding) and 0, largest 0.01.
      voicecmp Garden: the first VIDLE at the original's 0.10 s (was 0.01 s). The `--frames` suite's other summaries,
      toolcmp's four reference runs and the A/B suite's other summaries equal to step 182's. 60 s logs: the 12 page
      levels byte-equal; the Garden's and the rides' only differences are the voice step's VRESET lines (once at 10,
      not at 1..9) and the ring clock. The previous exe was out/b183/prev.exe (pruned 2026-12-21).
184. ~~A frame replay for the faces in facecmp (ROADMAP §7 item 3: only step 175's tracer paired them per frame).~~
    Done 2026-12-17 ([docs/FACE.md](FACE.md) §2, §6, [docs/VM.md](VM.md) §5; src/face.c, src/view.c,
    tools/facecmp.py).
    - **The tool.** facecmp's original run logs an FT line at each face step `0x47bf60` past its texture check
      (`0x47bf75`): the state, the shut eyes, the blinks left, the timer, the mouth's step and timer, the five holds'
      timers, the game's dt `[0x55a110]` and the frame's own (the clock's `+0x28`), the floats as raw words. The
      viewer writes the same with `--face-log` (Face.on_step). Under `--frames` (a fresh run's trace has the frames)
      they are paired by (slot, VM time, nth step) after 10, every field exact, and the blinks' rand() seeds are
      counted (a seed that differs makes the waits after it differ: not the face's).
    - **What it found.** (1) The load frame's game dt in the second frame (`vip_dt`) was `10 × 0.01f`, which rounds
      to 0x3dcccccc, one ulp below the 0.1f of `[0x4bb240]` (0x3dcccccd): her face's timer an ulp off from 0.16 to
      0.23 s on the Garden. The load frame's other 0.1 s (`frame_hud`, the sound step, tick 9's frame dt) were the
      same product: all are 0.1f now. (2) `0x402d10` (`frame_hud`: the HUD's clocks, the voice lines, the text box,
      type 321's prompt) runs at Game::Frame's `0x4032f6`, after the frame's VMFrame `0x403223` and its drain; the
      port ran it at the end of `game_frame`, before the tick that follows. So a voice line that a tick's message
      1061 started counted its first dt a frame late: its box showed a frame after the original's (out/b184/py/vtr.py
      traces `0x4718b0` per frame: the original's first count is the dt of the frame whose VMFrame started it), and
      the friend's talk (VTALK, which resets her face) came after her face's step in that frame, where the original's
      comes before. `frame_hud` now runs at the next `game_frame`'s start, after the pool's step, with the frame
      before's dt (`hud_due`, `hud_dt`), as the interpolators and the pool already did. (3) The talking mouth's timer
      (`0x47bff0`) steps by the clock's `+0x28`, the frame's own dt, not `[0x55a110]` as the rest of the face:
      `face_tick` takes both.
    - **Checked.** facecmp `--frames` on a fresh Garden run (20 s): the FT lines equal in 1,293 of 1,293 steps (her
      face and the friend's, every field), the 24 blink seeds equal (before: 228 of 1,190, the friend's talk 9 steps
      late, the mouth's timer off from it). Level_02, Level_03 and Level_06 (page 0x20) equal up to the first blink
      draw after the page, whose seed differs (the page's frames at time 0 draw a machine-timed number of rand());
      the talk fields (state, mouth step and timer) equal in all 1,820 of Level_03's steps. MG_01's friend equal up
      to its first draw at 6.88 s, whose seed differs (left). voicecmp `--frames` on a fresh Garden run: all six
      events at the original's labels (the second line's box was 0.01 s early on these frames). The `--frames`
      suite (cam, npc, move, mg), toolcmp's four reference runs: summaries equal to step 183's. A/B suite: equal but
      animcmp Level_06 (12 of 12 fidget requests aligned, within 0.24 s; was 12 of 13, 5.75 s) and MG_02 (14 of 16,
      a fidget pick moved: the rand() stream, as below), facecmp Level_03 (121 faces, was 125, original 127) and
      wakecmp MG_06 (draw counts +1 or 2 at 18 s). 60 s logs: the HUD's lines (VRESET, DASHS, VSHOW, VTALK, VEND,
      KEYF) carry the next tick's time, as the original's; where a voice line's face reset now comes before a
      friend's blink, that blink's rand() draw moves a tick and the levels' later draws with it (Level_03 from
      13.53 s, Level_06 from 11.11 s); MG_01's and MG_06's first type-8 particles' angle by the 0.1f. The previous
      exe was out/b184/prev.exe (pruned 2026-12-21).
185. ~~A frame replay for the dialogue cards in dialcmp (ROADMAP §7 item 3: its DCARD lines were the port's rows and
    the original's axes and scale, once a second, at 4 decimals).~~
    Done 2026-12-17 ([docs/DIALOG.md](DIALOG.md) §6; src/dialog.c, src/dialog.h, src/ekovm.h, src/view.c,
    src/dreamtank.c, src/player.c, src/sound.c, tools/dialcmp.py).
    - **The tool.** dialcmp's original run writes a DX line at each placement once the card is posed (`0x45cb6d`):
      the holder's state `+0x28c`, the intro's timer `+0x290`, the hold `+0x294`, the game's dt `[0x55a110]`, the
      camera `0x45c920` read (from `0x45ca54`: fov, eye, c0..c2) and the card's `+0xc`, axes `+0x34..+0x54` and scales
      `+0x58..+0x60`, the floats as raw words. The viewer writes the same with `--dial-log` (the host's `trace`;
      `dialog_place_parts` gives the axes and scales apart, and `dialog_place` builds the rows from them, bit for bit
      as before). Under `--frames` they are paired by (card, VM time, nth placement) after 10, every field exact.
    - **What it found.** MG_04's second card (373 with t = 99999999): the original holds it 999998.9375 s, the port
      999999. `0x45c853` loads t with `fild`, which is exact, and `fmul 0.01f` rounds the product once to 24 bits; the
      port's `(float)t * 0.01f` rounded t to 1e8 first. `eko_arg_k` (`src/ekovm.h`, a double product, exact for |t| <
      2^29) is now used by the 16 handlers that scale a message's int by 0.01f: 373 and 375 (the cards), NpcPath's
      304 (`0x46da13`: MG_05's point value 999999.938, as the original's), the dream tank's, her landing's, the
      music's and the voice's stops, the ambience's 1120..1122, the screen fades' 1080..1085, 1512's, type 210's 456
      and the VarInterpolators'. Below 2^24 nothing changes.
    - **Checked.** dialcmp `--frames` on fresh runs: Garden (25 s) 1,888 of 1,888 placements equal, Level_02 759 of
      759, Level_03 1,414 of 1,414, Level_06 1,212 of 1,212, MG_01 3,778 of 3,778, MG_04 2,440 of 2,440 (1,497 before
      the fix: the hold from 19.21 s), MG_05 1,630 of 1,630; all 66 events at the original's labels. The `--frames`
      suite (cam, npc, move, mg) and toolcmp's four reference runs: summaries equal to step 184's. 60 s logs: 12
      levels byte-equal; MG_02's and MG_04's DSTART hold and MG_05's NPC point value 1000000 → 999999.938. The
      previous exe was out/b185/prev.exe (pruned 2026-12-21).
186. ~~The dialogue cards and the loss's cones drawn only in the frames their holder places them.~~
    Done 2026-12-18 ([docs/FADE.md](FADE.md) §2, §4, [docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §14.1; src/view.c).
    - **The original.** Type 110's card holder (`0x45cb5b`..`0x45cb74`) and type 210's loss fade (`0x45c394`..
      `0x45c3b1`) set the object's `+0x78` to 0, call its slot 3 with −1 (which builds its render blocks) and then set
      `+0x78` to 10. The base slot 3 makes blocks only while `+0x78` is not above 0.98 (`0x434c67`, `[0x4bc2e8]`; it
      still poses the object), so the render loop's own slot 3 (4) skips them: a card or a cone shows only in the
      frames its holder places it. Once the fade's `+0x180` runs out (or the card holder stops), they stay where they
      were last put, undrawn.
    - **The port.** `dial_place` (both placers) stamps `Obj.sgen` with the frame (`World.pose_gen`) and sets `clear` to
      10; `obj_clear` reads 0 in that frame and the stored value after, and `draw_obj` returns at once above 0.98,
      as `0x434c67` (the other classes that fade an object to 1 by script now skip it too). Before, the port drew them
      at their last place for good: the cones could show up where the respawn left them.
    - **Checked.** Level_03's pit test (`--set-pos 4:49,-1634,-1372`): the cones (objects 673..675) are drawn mid-fade,
      shots at 4.6 and 5.2 s equal to the previous exe's pixel for pixel; the Garden's and Level_03's cards drawn
      while their dialogue runs (6.5 s shot equal). 60 s logs: all 15 levels byte-equal (the change draws only). The
      previous exe was out/b186/prev.exe (pruned 2026-12-21).
187. ~~The rand() stream under `--vm-frames`: the original's seed in the frame lines, and what it found (ROADMAP §7
    items 3 and 4: on the page levels the streams parted at the page, so no rand() user could be paired).~~
    Done 2026-12-19 ([docs/VM.md](VM.md) §5, [MENU.md](MENU.md) §6, [NPC.md](NPC.md) §5.1, [FACE.md](FACE.md) §4,
    [PLAYER_MOVE.md](PLAYER_MOVE.md) §7.1; src/view.c, src/npc.h, tools/vmtrace.py).
    - **The tool.** vmtrace's `# F` lines carry the CRT's holdrand `[0x4d2470]` as the tick starts and the menu
      panel's draws since the tick before (a breakpoint at its one `rand()`, `0x44ed8e`); `level_frames` sums the
      panel's over the page into the first line and `frame_args` writes both as columns 4 and 5. The viewer under
      `--vm-frames` makes the panel's draws before the NPCs' first step (`VFPANEL`), takes the original's seed at its
      tick at 0 (`VFSEED`: the port's own was already equal on fresh Level_02 and 07 runs, Level_08's 10 and 100 draws
      short), and logs the first tick whose seed differs (`VFRAND`, `VFRANDS` at the end); `--vm-frames-reseed` (a
      test) takes it at every tick.
      out/b187/py/rtr.py traces the original's rand() callers in one run with its frames, and pair.py pairs them per
      tick with a port run that logs its own callers (a temporary hook in `crt_rand`, removed).
    - **What it found.** (1) Under page 0x20 with `--vm-frames` the HUD's `0x402d10` stepped by tick 9's 0.01 where
      that page frame's own dt is 0: the gauge's fill and sparkle clock `[0x5451ac]` ran 0.01 s ahead and its
      sparkles `0x490ce0` (one `rand()` each) came 1 to 5 ticks early on Level_07; now 0. (2) The NPCs' chatter
      `0x4630b0` steps by `[0x55a110]` (`0x4630b6`), the frame before's dt in the walk, where the port gave it the
      frame's own (the swarm's and the bird's took `vip_dt` already). (3) The bumper's start `0x47d8e0` ends with a
      2D sound, `0x48 + rand() % 6` while the VM's `+0x10` is set (the intro, message 1150), else 8 (`0x47da7d`): not
      ported, so Level_02's bumper at 1.47 s left the port a draw behind. (4) Type 200's tick (its face) ran for every
      attached object after the first frame, where the original runs it for the listed ones: Level_02's 1166 blinked
      from 0.10 s instead of 3.12 s, Level_08's 1114..1922 each stepped once. The lists are the original's since
      steps 171..174, so it now runs for the listed ones only.
    - **Checked.** Fresh runs under `--frames`: facecmp Level_02 2,103 of 2,103 FT steps and 21 of 21 blink draws
      equal (231 of 2,423 on step 184's seedless run; that run now 271), Level_08 her face and 1919's only, as the
      original's; with `--vm-frames-reseed` Level_02's 20 s differ in one tick (a blink a frame early at 3.30 s);
      soundcmp Level_07 158 of 195 lines (139 of 177 before). dialcmp on step 185's seven runs: every placement and
      event unchanged; the `--frames` suite (cam, npc, move, mg), toolcmp's four reference runs and step 184's face
      runs unchanged or better. 60 s logs: Garden, Level_01, 05, 06, MG_01, 03, 04, 06 byte-equal; the chatter's
      sounds a tick off on Level_07, 08, MG_02, MG_05, the faces and the rand() users after them on Level_02, 03, 04,
      08, the bumper's sound on Level_02. Left: the pickups' orbits `0x495270` come before the NPCs' first step in the
      original and after it in the port, so Level_07's NPCs take each other's first bursts; Level_08's gas jets tick
      in the original's page frames (their first puffs before the tick at 0), the port's not. The previous exe was
      out/b187/prev.exe (pruned 2026-12-21).
188. ~~The level's first frames in the original's order: the NPCs' first step in the frame that closes page 0x20, the
    gas jets in the load's and the page's frames (ROADMAP §7 item 3's leftovers from step 187).~~
    Done 2026-12-19 ([docs/VM.md](VM.md) §5, [NPC.md](NPC.md) §6.1, [GASJET.md](GASJET.md) §4, [MENU.md](MENU.md) §6;
    src/view.c, tools/vmtrace.py).
    - **The original.** out/b188/py/ftr.py and ftr8.py log UpdateTime, the walk, the NPC steps (`0x462470`), their
      chatter, the orbits, the jets' tick (with the clock's and the game's dt), the panel's draws and VM::Tick in the
      first frames. Under page 0x20: the load's frame (type 111's butterflies, then the walk: the orbits, the jets
      with dt 0.1; the NPCs' slot 6 steps none), the page's frames (machine-timed: none on most rtr.py and toolcmp
      runs, 72 under facecmp on Level_08; the jets on the clock's own dt, the pool with the game's dt 0 but each puff
      by its jet's step, the panel's draws), then the closing frame: its walk steps the NPCs first (chatter) and
      ticks the jets, then its VMFrame ticks at 0. So Level_04's 358, 364, 366 and Level_07's six step twice before
      the tick at 10; the port stepped them three times (`script_run`'s first walk, tick 9, `frame_x`) and drew the
      panel's and the chatter's rand() before tick 1's orbits.
    - **The port.** Under the page `script_run`'s first walk steps no NPC (their first step is tick 9's, the closing
      frame). `page_frames` (tick 1) ticks the listed jets with the load's 0.1 after the orbits and makes the panel's
      draws after them. With `--vm-frames`: `frame_x`, the closing frame, runs before the tick at 0 (`vm_frame_x`;
      its walk under sound time 0, its sound step after the tick with its own dt), tick 9 is a page frame and steps
      no NPC. vmtrace logs `# U dt n` lines (UpdateTime `0x402521`: the frame's dt, the panel's draws since the line
      before) from a level's load to its tick at 10, and `frame_args` writes the ones before the closing frame's tick
      at 0 as `P dt n` lines (`level_frames_page`): `page_frames` runs the page's frames from them (jets, the pool
      with dt 0, the panel), tick 9 is the last (`page_jet_dt`), and with no page frame tick 9's pool step leaves
      the puffs alone (`pool_nojet`). `pool_frame` is game_frame's pool step, shared.
    - **Checked.** Level_07 (step 187's out/b187/r7): the first interval draws in the original's order (50
      butterflies, 9 orbits, 27 panel, 18 chatter), the seed equal for 20 s (parted at 2.31 s). Level_08: a fresh run
      (out/b188/r8) equal for 12 s, step 187's r8 now equal (10 draws short before), facecmp's run with 72 page frames
      (out/b188/fc8) equal for 8 s with and without `--vm-frames-reseed` (100 short before), facecmp's FT lines on it
      all 516 steps; a jet trace (out/b123/jttr.py into out/b188/j8, `python out/b188/py/jpair.py ORIG PORT` with a
      temporary SB_JETLOG in src/gasjet.c): all 42 new puffs and 3,850 puff updates of 4 s equal (the life field
      aside: the hook is after the end's store). soundcmp `--frames` on step 187's seeded Level_07 run (out/b187/s7c,
      31 s): 189 of 195 lines the same, within -0.33..+0.01 s (160, -19.36..+15.24 s before). The `--frames` suite
      (cam, npc, move, mg), toolcmp's four reference runs, dialcmp's seven runs and facecmp/voicecmp on the Garden
      and Level_02: summaries equal to step 187's. 60 s logs: 9 levels byte-equal; Level_01, 04, MG_05 the NPCs'
      first step (and their sounds) at tick 9 instead of 0; MG_02 one step fewer, a chatter burst a tick later and
      the rand() users after it; Level_07, 08 the draws in the new order (and Level_08's jets from tick 1). Left: on
      a run with long frames (out/b188/j8f) Level_08's fireflies retarget a frame off (step 187's exe too). The
      previous exe was out/b188/prev.exe (pruned 2026-12-21).
189. ~~A player's four reports on 0.8.3: hurt when a jump from high up ends on a jump pad, alpha test faults, pickups
    drawn wrong, Strawberry standing in the air at the end of Level_03.~~
    Done 2026-12-21 ([docs/PLAYER_MOVE.md](PLAYER_MOVE.md) §8, [FADE.md](FADE.md) §4, [PARTICLE.md](PARTICLE.md) §3,
    §13; src/player.c, src/view.c, src/render/rhi_pipelines.h).
    - **The jump pads.** Message 338 clears her pending fall hurt (`0x4542c6`, +0x2fc); the port did not. Dropped
      from 1500 above four pads (Level_07's 12 and 16, Level_08's 252 and 383): hurt 4 of 4 before, 0 now; the
      original on pad 12: pending, cleared, no hurt.
    - **Standing in the air.** At Level_03's butterfly she stands in a collision box whose ground ray lifts her 43 a
      frame. The original's head check (`0x4b7adf`..`0x4b7c43`, two rays) puts her back; now ported. She ends at y
      1240.790 as in the original (2172 before).
    - **The alpha test.** `0x423780` sets it by the material's mode whatever the blend; the port's fading cut-outs had
      none and wrote depth through their clear texels. Three `*_AT` pipelines. Checked with the same fade forced on
      the Garden's trees in both (out/b189/py/fade.py).
    - **The pickups.** The instance pass `0x425c00` walks one set of 256 depth buckets for its lists 3, 4, 6 and 5;
      the port drew the faded objects, the blended packs, the added ones, then the blended quads and the added quads,
      each apart, so a pickup's glow covered its picture. `draw_lists` merges them, and list 1 comes after. And the
      test of what the camera sees (`cam_sees`, `tick_list`) was at 4:3 whatever the window: the pickups at the sides
      of a wide one were missing (`view_aspect`; unchanged at 4:3).
    - **Checked.** 30 s logs of the 15 levels byte-equal to 0.8.3's; Vulkan and D3D11 give the same picture on 6 of
      the 8 levels compared, the other two (Level_03, Level_08) an animation tick apart, as before the change;
      shots next to pickups on Level_01, 02, 04, 07, 08 beside the original's. The backdrop's vertical cut where its
      u passes below 0 is the original's own (its packets have it). The previous exe was out/b189/prev.exe (pruned
      2026-12-21).
190. ~~Game controllers (Phase 8's first item).~~
    Done 2026-12-21 ([docs/INPUT.md](INPUT.md) §3.2, §9; src/pad.c, src/pad.h, src/view.c, tools/padref.c, build.bat).
    - **The original.** The pad object `0x484a70` read whole: axes in ±4096 with a dead zone of 0.3, the hat, axis
      halves as buttons, the second stick the device's third and fourth axes, the vibration empty. The controller mode
      of general.cfg only matters in the capture mode: the pads are read in every frame whatever it says. Action 12
      (centre the camera) and the pan keys only reach camera kind 9, which nothing sets.
    - **The port.** `pad_axis`, `pad_button`, `input_pad` (`0x4043a0`), filled from the first XInput controller, with
      the buttons numbered for general.cfg's Configuration 2; the cross as the first stick; a button let go skips a
      video. `--no-pad`; `--pad-press` for tests.
    - **Checked.** `build\padref.exe` runs the original's own functions next to the port's: 1,000,000 random frames,
      every field of the action table equal bit for bit. 60 s logs of the 15 levels byte-equal to step 189's. Level_01
      with the stick or the cross all the way gives the arrow key's log; the logos, menus and pause work from the pad.
      Not tried with a real controller. The previous exe was out/b190/prev.exe (pruned 2026-12-21).
191. ~~Keyboard and controller rebinding (Phase 8).~~
    Done 2026-12-21 ([docs/INPUT.md](INPUT.md) §10; src/controls.c, src/controls.h, src/gencfg.c, src/main.c,
    src/setupui.c, src/view.c, build.bat).
    - **The window.** `--controls` and the install window's "Keys...": Detect.exe's Controls page on `general.cfg`'s two
      key tables, which the original and `--view` both read. A key taken from an action is swapped with the old one.
    - **`--config`** rebuilt the file from Setup's defaults, so a new resolution reset the volumes (and would have reset
      the keys). It now changes only what is given; `--defaults` resets the rest. `--key` and `--button` are new.
    - **The viewer's G and C** no longer act when they are bound.
    - **Checked.** A new file's bytes equal the previous exe's (four option sets) and tools/gencfg.py's. The checks of
      INPUT.md §10. 60 s logs of the 15 levels byte-equal to step 190's. Not tried: a real press in the controller's
      column, the original with changed keys. The previous exe was out/b191/prev.exe (pruned 2026-12-21).
192. ~~Graphics and controls in the game's own menus.~~
    Done 2026-12-21 ([docs/MENU.md](MENU.md) §11; src/menu.c, src/menu.h, src/gametext.c, src/gametext.h, src/view.c,
    src/controls.c, src/controls.h, src/render/, build.bat).
    - **The pages.** Options, on the front end and in the pause menu, leads to Graphics (resolution, full screen, vertical
      sync, antialiasing) and Controls (a key and a controller button for each action, Defaults), drawn with the
      original's frame, font, colours and sounds, in its four languages. Changes apply at once.
    - **The renderer.** `rhi_set_options` (D3D11 and Vulkan) changes the render size, the samples and the vsync of a
      running device.
    - **Kept** in `graphics.ini` (new) and `general.cfg`; the options' Continue now writes the volumes there, as the
      original does.
    - **Checked.** The checks of MENU.md §11. 60 s logs of the 15 levels byte-equal to step 191's. Not tried: a real
      controller's button, a device without 8 samples, the exclusive full screen with the page. The Danish, Norwegian
      and French words that are ours need a native reader. The previous exe was out/b192/prev.exe (pruned 2026-12-21).
193. ~~The hints name the player's own keys.~~
    Done 2026-12-21 ([docs/TEXT.md](TEXT.md) §4.1; src/gametext.c, src/gametext.h, src/controls.c, src/controls.h,
    src/text.c, src/text.h, src/view.c).
    - **What.** "Press the JUMP key (SPACE)" and the twelve others like it in each language name the key in
      `general.cfg`, or the controller's button when the controller was used last. A line made too long by it is drawn
      smaller.
    - **Checked.** The checks of TEXT.md §4.1. 60 s logs of the 15 levels byte-equal to step 192's. Not tried: a real
      controller, a key changed in the pause menu and the hint after it in one run. The previous exe was
      out/b193/prev.exe (pruned 2026-12-21).
194. ~~Wide screens and the HUD's size (Phase 8).~~
    Done 2026-12-21 ([docs/HUD.md](HUD.md) §11; src/text.c, src/text.h, src/hud.c, src/menu.c, src/menu.h, src/gametext.c,
    src/gametext.h, src/wandhud.c, src/wandhud.h, src/view.c).
    - **What.** The 2D is no longer stretched on a screen that is not 4:3: the HUD at the edges, the menus and the voice
      lines in the middle, the pictures cut to cover. HUD layout and HUD size on the Graphics page, `--hud-layout`,
      `--hud-size`.
    - **Fixed on the way.** In a wide window the ring, the flights and the KeyFinder were placed as if it were 4:3, and tool
      3's backdrop ended before the right side; above 768 lines the splashes and blots were too small.
    - **Checked.** The checks of HUD.md §11: at 4:3, or stretched, every quad equals the previous step's. 60 s logs of the 15
      levels byte-equal to step 193's. Not tried: the KeyFinder in play on a wide screen. The Danish, Norwegian and
      French words that are ours need a native reader. The previous exe was out/b194/prev.exe (pruned 2026-12-21).
195. ~~Texture packs (Phase 8).~~
    Done 2026-12-21 ([docs/TEXTURES.md](TEXTURES.md); src/texpack.c, src/texpack.h, src/pngread.c, src/png.c, src/png.h,
    src/text.c, src/text.h, src/view.c, src/main.c, build.bat).
    - **What.** A PNG of any size in the game folder's `mods\textures` replaces a material's frame, a bank's picture or a
      font page, found by a hash of the original's pixels in its name, as in WoodyRE. `--dump-textures` writes all 928
      textures once, with a list of their 3,242 uses; `--no-mods` leaves the pack out.
    - **The reader** (`png_read`) is our own, every kind of PNG, with its own inflate: no library, no system codec.
    - **Smaller levels** stop at the original's size, since the game has no mipmaps: an unchanged copy draws the original's picture.
    - **Checked.** The checks of TEXTURES.md §3. 60 s logs of the 15 levels byte-equal to step 194's. Not tried: a pack
      through a whole game, a texture above 2048 a side in a level. Per-user saves, the item before it, are put off. The
      previous exe was out/b195/prev.exe (pruned 2026-12-24).
196. ~~The disc reader on its own feet: LZX, `.nrg`, Linux (Phases 1 and 8).~~
    Done 2026-12-21 ([docs/BUILDING.md](BUILDING.md) §1; src/disc/, src/inflate.c, src/inflate.h, src/pngread.c,
    src/setupui.c, src/main.c, tools/disctool.c, tools/disctest.py, tools/disctest_lzx.cab, tools/disclib/image.py,
    build.bat, build.sh).
    - **Cabinets.** `src/disc/lzx.c`, written from Microsoft's description of the format, replaces `cabinet.dll`; MSZIP goes
      through the PNG reader's inflate, now in `src/inflate.c`. No libmspack needed.
    - **`.nrg`.** Nero's two versions, disc at once and track at once, in the C and the Python reader. The layout is
      libmirage's; no image that Nero wrote was at hand.
    - **Portable.** Every file call of `src/disc` goes through `osfile.c` (Windows and POSIX). `build.sh` builds
      `disctool`, the reader alone, and `ekorun`; Zig compiles both for Linux from Windows.
    - **Found.** The first version had 3 of DATA1.CAB's 521 files wrong: a match from almost a whole window back lies just
      after its own copy and overlaps it, which `memcpy` does not allow. `disctest.py` now has data for that case.
    - **Checked.** All 26 cabinets of the disc equal `expand.exe`'s output and `datafiles.h`; an install equals the previous
      exe's in all 539 files, also from a `.nrg` made of the disc (12 s against 10 s with `cabinet.dll`); 10,000 damaged
      cabinets, 3,000 of them in a build that stops on undefined behaviour, without a crash; step 195's 211 PNGs. 60 s logs
      of the 15 levels byte-equal to step 195's. The previous exe was out/b196/prev.exe (pruned 2026-12-24).
197. ~~Continuous builds (Phase 8).~~
    Done 2026-12-21 ([docs/BUILDING.md](BUILDING.md) §1.1; .github/workflows/build.yml).
    - **What.** GitHub Actions builds everything on Windows and the portable parts on Linux, runs `tools/disctest.py` on
      both, keeps the exe as an artifact, and drafts a release when run on a version tag. Started by hand only since
      the same day, to save the account's Actions minutes.
    - **Checked.** The first run: 364 checks on Windows, 356 on Linux (no `makecab.exe` there), 0 failed; the disc reader's
      first run on a Linux system. Not tried: the release job (no tag was pushed), the artifact's exe with the game.
198. ~~The frame rate: a fixed game step under any (Phase 5).~~
    Done 2026-12-21 ([docs/FRAME_RATE.md](FRAME_RATE.md); src/view.c, src/particle.c, src/particle.h, src/level/anim.c,
    src/level/level.h, src/menu.c, src/menu.h).
    - **Found.** The keys were read once a drawn frame: above 100 frames a second a short press was lost when no tick fell
      in that frame. The draw made the objects' lists and stepped their animations, so a run depended on the frame rate.
      And one or two ticks a frame moved the picture unevenly.
    - **Now** every tick reads its own input and makes its own list, the draw changes nothing the ticks read, and it goes
      between the last two ticks: the camera, the objects' nodes, the particles' and the other quads. Cuts and jumps
      stay hard. A stall steps 0.1 s at most, as in the original.
    - **The menus.** The character page's slide stood above 1,000 frames a second and was 14 % slow at 144 (its rounding);
      the panel's sparkles ran with the frame rate. Both fixed.
    - **Options.** `--smooth`, `--no-smooth`, `Smooth` in `graphics.ini`; for tests `--frame-rate N` and `--live S`.
    - **Checked.** The window's 60 s logs equal the windowless ones on the 15 levels at 30, 60 and 144 frames a second, and
      with keys on nine levels up to 500. Windowless logs byte-equal to step 197's, 32 of 32 still pictures equal. Ten quick
      taps of the jump key: none heard before, all ten now. The rest is in FRAME_RATE.md §5. Not tried: a real controller,
      a whole play-through, real screens at other rates than 144 Hz. The previous exe was out/b198/prev.exe (pruned 2026-12-24).
199. ~~The Direct3D 9 fallback and the choice of renderer (Phase 5).~~
    Done 2026-12-21 ([docs/RENDER_STATES.md](RENDER_STATES.md) §11, §12; src/render/render_d3d9.c, src/render/rhi.c,
    src/render/rhi.h, src/render/rhi_backend.h, src/render/render_vk.c, src/view.c, src/main.c, tools/rhitest.c,
    tools/backendcmp.py, build.bat, .github/workflows/build.yml).
    - **What.** All of `rhi.h` on Direct3D 9Ex, with the SM 2.0 programs, third in the automatic order. `--renderer d3d9`;
      `Renderer=` in `graphics.ini`, which goes back to automatic when the one it names does not start.
    - **`rhitest`** compares the backends without the game's data: every pipeline, those no level draws with too, and the rest
      of the interface. The CI runs it on what starts there.
    - **Found.** `backendcmp.py` compared a level's second frame, black or nearly so on most levels. It shoots at 4 s now, on
      a fixed clock, with the levels side by side. With antialiasing the 2D's first row and column are half covered on every
      backend: in the ROADMAP.
    - **Checked.** The results of RENDER_STATES.md §12. Live D3D9 windows without a failed call: resize, F11, minimize,
      `--fullscreen`, the Graphics page's settings, the logos, two level changes. The order, with D3D11 and Vulkan
      kept from starting. 60 s logs of the 15 levels byte-equal to step 198's. Level_01 without vsync: 3,576 frames a second,
      3,856 on D3D11. Not tried: an AMD or Intel GPU, an old machine, a VM, a remote session, the new CI step. The
      previous exe was out/b199/prev.exe (pruned 2026-12-24).
200. ~~Her voice while she stands idle (sound 0x6f; found by the audit of 2026-12-21).~~
    Done 2026-12-21 ([docs/SOUND.md](SOUND.md) §3; src/player.c, src/player.h, src/view.c).
    - **What.** The frame that takes her past 3 s of standing draws `rand() % 3`, and 0 queues event 0x6f, 2D (`0x47d13d`). The port
      made the draw and dropped the sound. It is queued with her jumps' voices now, in the same frame.
    - **Checked.** Level_07 against the original's recording: event 0x6f and its sample 0x75 at 4.50 s, the original's at 4.51.
      60 s logs of the 15 levels: a voice at each fidget whose draw is 0 (ten on six levels) and at no other, a mixer
      channel after it on Level_06, nothing else; the nine levels without one byte-equal to step 198's. Not checked by ear.
      The previous exe was out/b200/prev.exe (pruned 2026-12-24).
201. ~~The messages the port dropped (Phase 7), found by a review of the roadmap.~~
    Done 2026-12-21 ([docs/VM.md](VM.md) §6.1, [MENU.md](MENU.md) §1, [VOICE.md](VOICE.md) §4,
    [FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §2.1; src/view.c, src/voice.c, src/voice.h, src/text.c, src/text.h,
    tools/msgaudit.py).
    - **What it was.** A message without a handler vanished without a word, as 348 had until step 180. Five did: 1078 (the
      Garden's way out did nothing), 1140 (Level_04's locked chest stood with its keys already in the locks), 1062 (a
      skipped cutscene's line and box stayed), and 30 and 1082 as SENDNOW (a pickup missing on MG_01 and MG_06; on
      MG_02 only the first tick of a black screen, which a queued 1082 repeats).
    - **Now** they are ported, and `msg_check` tells each dropped message once per level, id and class. `tools/msgaudit.py` sets
      all 32,983 sends of the scripts against the same tables: only message 90's 39 are left (ROADMAP Phase 7 item 1).
      1010 is the original's debug print, an empty function.
    - **Checked.** She is put in the Garden's volume 78: page 0x1e; No goes back to the game, Yes to page 6, then a save or page 7
      and LvlMenu's page 5. 60 s logs: 14 levels byte-equal to step 200's; MG_01 differs from 16.10 s, where pickup 40
      appears, the tick at which the original's trace sends it. Cutscenes
      skipped: at 9 s MG_01's playing line stops and MG_05's box goes; on MG_02 and MG_06 the reset comes with nothing up.
      Level_04's chest before and after: its keys are hidden now.
    - **Not checked.** Level_07's skip (not reached in 40 s runs with the button held); MG_02's 1082; the exit from a Garden
      entered out of a story level; anything by ear. None of the new pictures was compared with one of the original.
      The previous exe was out/b201/prev.exe (pruned 2026-12-24).
202. ~~Message 90, the camera zones (Phase 7 item 1): the last message the port dropped.~~
    Done 2026-12-21 ([FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md) §2.1, [VM.md](VM.md) §6.1; src/view.c).
    - **What it does.** While the eye is in one of a zone's volumes, scenery is shown or hidden whatever the `.vis` data says. On
      MG_05 the corridor ended in a hole where the door and the room behind it are.
    - **Also.** A listed object whose floor group, or message 93's, is not seen is not drawn (the culls' mask). The volume test,
      her volumes' too, computes in the exe's floats and order; the inverse in doubles is gone.
    - **Checked.** 240 points in and around the 16 zones, the original's eye put there: the batches equal at the 203 with a
      `.vis` entry, the lists at 235; the rest from the original's earlier points (FORMAT_COL_VIS_LIT.md §2.1). Step 201's
      build has other lists at 31 of the 75 points on MG_01, MG_03 and MG_06. 60 s logs: 12 levels byte-equal to step 201's,
      MG_01 and MG_06 but for the new ZONE line; MG_05 differs from 35.03 s, where its camera enters zone 408.
    - **Not checked.** The pictures of the zones other than MG_05's 408, 412; a whole ride. Tools: out/b202 (zorig.py, zhold.py,
      zcmp.py). The previous exe was out/b202/prev.exe (pruned 2026-12-24).
203. ~~An audit of the code, the tools and the docs, and a clean-up of out/.~~
    Done 2026-12-24 (src/main.c, src/avi.c, src/level/gel.c, src/level/ins.c, src/level/hsm.c, comments in src/view.c, unused
    imports in seven tools, [USAGE.md](USAGE.md) §2, [BUILDING.md](BUILDING.md) §4).
    - **`--help` was cut off** after 2,047 characters, in the middle of the paragraph on `--install`: `put` formatted into a fixed
      buffer. It takes the length it needs now. Asked for, the help goes to the standard output (after a mistake still to the
      error output), its two badly broken lines are wrapped, and `--mute` is in it.
    - **Damaged files.** A video whose sound says fewer than 2 samples a block made `adpcm_block` write past its buffer; it is
      refused now. A `.vis` with a bad entry count read a null pointer while it was freed. By reading only: the `.ins` reader could free
      a block twice when out of memory, the `.hsm` reader looked at an unset value for an unknown stream. None of it happens with
      the disc's own files.
    - **Checked.** All 15 levels for 60 s, and for 80 s with keys at `--difficulty 4`, drawing on the three backends and five runs
      through menus and level changes, without a report from Clang's address and undefined-behaviour checkers. The readers of the PNG,
      AVI and level files on files damaged at random (out/b203/fz.c). 60 s logs of the 15 levels byte-equal to step 202's.
      `disctest.py` with the disc, `rhitest`, `padref`, `videocmp.py`, `shadercmp.py`, `backendcmp.py`, `constcmp.py`,
      `msgaudit.py` and the format parsers pass.
    - **Not checked.** The original was not run; the compare tools' A/B suite was not run, since the logs are equal; anything by ear.
204. ~~Output redirected in cmd.exe, found while 0.10.1 was tested.~~
    Done 2026-12-24 (src/main.c).
    - **What it was.** In cmd.exe, `StrawberryRE.exe --help > help.txt` and `StrawberryRE.exe --help | more` gave nothing, and so
      did every other option: the text went to the console. The release exe is a windowed program, and `AttachConsole` put the
      console in place of the file or pipe that cmd had given it. PowerShell and Git Bash were not affected, nor was the `dev`
      build, a console program. The line is as old as the launcher.
    - **Now** `attach_console` puts a redirected output back.
    - **Checked.** The release exe before and after, in a cmd console: a file, `| find`, `| more`, `> NUL`, the error output to a
      file, only the standard output to a file, a `--view` run to a file; and that without a redirection the text is on the screen,
      from cmd and from PowerShell. 60 s logs of the 15 levels byte-equal to step 202's.
205. ~~The StrawberryBox on a button (Phase 7), reported from play: the box lay on it and the button stayed up.~~
    Done 2026-12-31 ([TOOLS.md](TOOLS.md) §8.1, §8.4, §8.5, §9.3; src/view.c, tools/boxcmp.py).
    - **What it was.** In the original, the box's ground test ends like hers: it presses the collision of what the box stands on,
      by the same calls, so a button goes down under either of them. The port had left that out, together with the box's
      volume events, the motion of what it stands on, its slide along the Way and the push back from her. TOOLS.md said that no
      script slides a box; the conveyor belts of Level_05 and Level_06 do, once its volume events tell them that it is there.
    - **Now** all of it is ported. The box holds a button down, sinks with it, and lets go when it grows at its next place. The belts
      carry it. Her press events moved out of `player_move` into `contact_col`, which both use.
    - **Checked against the original.** Level_07's lock 614: the press at 28.00 / 28.01 s and the box within 0.193 of the original's
      at rest; a second use elsewhere: the button up at 36.00 / 36.01 s. A belt of Level_06: the same speed and the same last
      place, and with her in its way the box stops within a frame's step of the original's.
    - **Checked in the port.** The box presses 23 of the 25 buttons of Level_05 to Level_08; the other two are hidden by their own script.
      Pictures of Level_07's button: red and up before, green and down now. 60 s logs of the 15 levels equal to step 202's but
      for the BOX lines' three new fields. The compare tools' saved runs (out/b98/ab.py): the 94 that run without extra options
      give the same summaries as step 204's build. `constcmp.py` and `msgaudit.py` pass.
    - **Not checked.** The original on Level_05 and Level_08; what a button opens, beyond its colour and its animation; anything
      by ear.
206. ~~A second audit of the code ([antigrav.md](../antigrav.md)), the game as a program (Phase 7 item 6), and the roadmap
    checked against both.~~
    Done 2027-01-01 (src/install.c, src/save.c, src/menu.c, src/view.c, src/video.c, src/audio.c, src/ekovm.c, src/main.c,
    src/disc, src/render and others; [USAGE.md](USAGE.md) §7, [MENU.md](MENU.md), [INPUT.md](INPUT.md), [VIDEO.md](VIDEO.md)).
    - **Damaged or hostile files.** Names out of a disc image, a cabinet, the setup program or `install.json` can no longer
      lead out of the install folder. `--verify` reports a broken entry as INVALID and checks the files after it. A save is
      written beside the old one and then takes its place; a `game.sav` that cannot be read no longer stops saving, and is kept
      as `game.sav.bak`. Sizes and failed writes are checked in the installer, `ekorun` and `--avi-dump`.
    - **As a program.** Esc closed the game at once; it pauses now, and goes back in the menus. Without the focus the game stands
      still, as the original does; its logos and the trailer too, where the original's play on. G and C need an option. The
      original's `game.sav` is offered for a copy. A lost graphics device froze the picture; the game ends with a message now.
    - **Found while checking it.** Yes to the main menu's Quit was only logged, which nobody noticed while Esc closed the game. It
      ends the run now, after the fade, as `0x407dd0` does.
    - **The roadmap.** Out of it, answered long ago: animation event 6 (step 155) and which volume is which in `general.cfg`. New in
      it: the sound after its device went away, a failed start without a console, the window's title, and the upkeep that the
      audit had put off. Not taken over from the audit's list: the VM's `>` in `eko_msgmask_set` (the array has the one entry more
      that it lets through), one `rand()` stream for the whole program (the original has one too), and a cabinet's directory read
      in pieces (the disc's has 521 files).
    - **Checked.** 60 s logs of the 15 levels byte-equal to step 205's. Every target of `build.bat` and the Linux cross-build of
      `disctool` and `ekorun` without a warning; `disctest.py` (364 checks), `rhitest` (98 comparisons, also with `--msaa 4
      --debug`), `backendcmp.py` on four levels, `constcmp.py` and `msgaudit.py` pass. In live windows, by posted messages: Esc on
      the pause page, in Options and on the main menu, Quit, the focus lost in a logo and in the Garden, a save over a short and
      an empty `game.sav`, the copy of the original's, and a simulated device loss on D3D11 and Vulkan.
    - **An AMD GPU, the first try.** Vulkan on the processor's own Radeon graphics beside the RTX 5070, with the D32S8 depth
      format: the pictures of the 16 levels differ from the RTX's only by the filtering of textures and at one star's glow, not to
      the eye; 144 frames a second on Level_01, no message from the validation layer ([RENDER_STATES.md](RENDER_STATES.md) §12).
    - **Not checked.** A real loss of the device; the focus lost during the bonus area's trailer; the shim inside the original;
      the Linux programs on Linux; the sanitizers on the new code; a play-through; anything by ear.
