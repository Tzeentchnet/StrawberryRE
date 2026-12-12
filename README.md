# StrawberryRE

A reimplementation of the engine of *Strawberry Shortcake: The Sweet Dreams Game* (PC, Eko Software, 2007), rebuilt by
reverse engineering the original, following the method, tools and documentation of
[WoodyRE](https://github.com/jjmhalew/WoodyRE). It plays the original game from **your own disc**.

> Unofficial fan project for preservation. Not affiliated with or endorsed by Eko Software or the owners of Strawberry
> Shortcake. Strawberry Shortcake and related names are trademarks of their owners. You need your own copy of the original
> game to play.

## Status

Two parts, at different stages:

- **The installer and launcher: usable.** `StrawberryRE.exe` installs the original game from your disc or disc image
  into a folder, with nothing installed system-wide, and starts the original `Strawberry.exe` so that it runs on
  Windows 11, in a window, with the logo videos skippable. This is how you play the game today.
- **The reimplemented engine: an experimental preview, not a game yet.** `StrawberryRE.exe --view LvlMenu` runs the
  game's own menus, levels, scripts, player, NPCs, tools and mini-games in the new engine (Direct3D 11 or Vulkan), but
  with parts missing: the cartoon outlines, the shadows, most particles, some objects and camera motions. There are no
  settings, no game controllers and no checked play-through from start to end. Expect it to look and behave wrong in
  places. Bug reports are welcome; compare against the original before reporting.

See [ROADMAP.md](ROADMAP.md) for the plan and what is left, and [docs/workdone.md](docs/workdone.md) for what is done.

## What has been tested

- **One disc**: the French/Nordic "Charlotte aux Fraises" disc (French, English, Norwegian, Danish; `Strawberry.exe`
  SHA-1 `91893096da02be870caa3ed69d6550775e8de36e`). Every installed file is checked against its SHA-1s.
- **Other editions** (English-only, German, Spanish, other revisions) have **never been tried on a real disc**. The
  installer tells the known disc by the sizes of its `Setup.exe` and `DATA1.CAB`; any other disc is installed as
  another edition: files equal to the known disc's are marked verified, the rest "unverified" (`"known_disc": false`
  in `install.json`, and `--verify` then checks them against that install's own hashes). A missing `Detect_<LANG>.exe`
  or `d3dx9_29.dll` is only a warning there. Whether those editions run, and whether the recomp reads their data, is
  unknown. If you have one, please open an issue with the output of `StrawberryRE.exe --list <your disc>` (file names,
  sizes and SHA-1s; no game data) and whether it installs and runs.
- **Windows 11** only so far (Windows 10 is expected to work, but is untested). No Linux or macOS build yet.
- **Disc sources**: `.mds/.mdf`, `.iso`, `.cue/.bin`, `.ccd/.img`, a mounted drive and a folder copy. `.nrg` (Nero)
  images are not read: mount or convert them.
- **The recomp's Vulkan renderer** has not been tried on AMD or Intel GPUs yet. Direct3D 11 is the default.

## No game files here

This repository and its releases contain **no game data**: no executables, levels, textures, sounds, videos or shaders from
the disc. The installer (Phase 1) reads them from your own disc or disc image (`.mdf/.mds`, `.iso`, `.bin/.cue`, a mounted
drive or a folder copy) and writes a local install. It installs nothing system-wide: no DirectX redistributable, no
registry entries, no admin rights. The original `Strawberry.exe` is copied unmodified next to `StrawberryRE.exe`, so you
can still run it.

## Installing the original game from your disc

The easy way: double-click `StrawberryRE.exe`. When it finds no install, it opens the install window. The game's disc is
picked up from a CD/DVD drive if it is in one; otherwise choose a disc image or a folder copy. Then pick the folder,
the voice language and the options, and press **Install**, then **Play**. The window does the same as `--install`
below, with a progress bar, and copies `StrawberryRE.exe` into the folder it installs into.
`StrawberryRE.exe --setup` opens the window even when an install exists.

From a command prompt:

```
StrawberryRE.exe --install <Shortcake.mds | image.iso | image.cue | E: | folder> [--dest DIR] [--lang eng|fra|nor|dan] [--all-voices] [--print]
                 [--fullscreen | --borderless] [--scale 1-4] [--mode WxH] [--pad keyboard|analog|digital] [--skip-intro]
                 [--quality 0-2]
StrawberryRE.exe --setup
StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]
StrawberryRE.exe --config [DIR] [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital]
StrawberryRE.exe --verify [DIR]
StrawberryRE.exe --list <image | drive | folder>
StrawberryRE.exe --view LEVEL [--dir DIR] [--size WxH] [--msaa N] [--fov DEG] [--no-vsync] [--fullscreen]
                 [--renderer d3d11|vulkan] [--debug] [--skip-intro | --intro]
                 [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world|models] [--no-models]
```

`StrawberryRE.exe --help` lists them all.

`--install` reads the disc image directly (no mounting, no temporary copy of the 559 MB `DATA1.CAB`) and writes
`Strawberry.exe`, `d3dx9_29.dll`, the shaders and the game data into `DIR` (default
`%LOCALAPPDATA%\StrawberryRE`). The game asks for its language at every start, so the text of all four languages is
installed, but only the voices of `--lang` (`--all-voices` for all four). From the known disc it checks every file against its SHA-1s (other editions: see
"What has been tested"). It also writes the game's `general.cfg`
(see [docs/SETUP.md](docs/SETUP.md); `--mode WxH`, `--pad analog`), so `Detect.exe` does not need to run. Then run
`Strawberry.exe` there, with that folder as the working directory (it finds its files relative to it). On Windows 11 its full screen stays black after the logo videos, so `--install` also
puts our windowed-mode shim next to it (`d3d9.dll` + `StrawberryRE.ini`, see ROADMAP Phase 1; `Strawberry.exe` itself is
not changed). `--fullscreen` leaves it out. `--verify` re-checks an install against its
`install.json`.

`--play` starts the original with the right working directory (default folder: next to `StrawberryRE.exe`, else
`%LOCALAPPDATA%\StrawberryRE`). Double-clicking `StrawberryRE.exe` does the same while the recomp has no engine of its
own. The logo videos at start can be skipped: `SkipIntro=1` in `StrawberryRE.ini` (written by `--install --skip-intro`),
or `--play --skip-intro` / `--intro` for one run. The game goes straight to its language screen, and the story videos
later in the game still play. This needs the windowed-mode shim.

`--config` rewrites `general.cfg` (the original's settings). `--list` prints every file of a disc or image with its
size and SHA-1, marked against the known disc.

## The engine preview: `--view`

**Experimental.** `--view LEVEL` (`LvlMenu`, `Garden`, `Level_01`…`08`, `MG_01`…`06`) runs the recomp's own engine
on the installed data: the level with its scripts, the player, the NPCs, the tools, the mini-games, the sound, the
voices and subtitles, the HUD and the menus. `--view LvlMenu` starts as the game does (logo videos, language page,
save slots) and moves between levels as the game does. It is played with the keyboard, using the original's keys
([docs/INPUT.md](docs/INPUT.md)); game controllers are not supported yet. It is a developer viewer, not the finished
game: the cartoon outlines, the shadows, most particles, some objects and some camera motions are missing, and it has
no settings page. [ROADMAP.md](ROADMAP.md) Phase 5 lists what is left.

It draws through Direct3D 11, or Vulkan when D3D11 cannot start (`--renderer d3d11|vulkan` picks one, `--debug` turns
on the API's validation). `--only sky|world|models` draws one part. The level is seen through its own camera (the
scripts' follow, fixed and cut-scene cameras, docs/CAMERA.md) unless `--cam` is given; G switches to the free camera. With the free camera, right mouse drag or the arrow keys look around;
WASD move, Q/E go down/up, Shift is faster. C prints the camera as a `--cam` value, F12 saves a PNG, F11 or Alt+Enter
toggles borderless full screen. `--shot FILE.png` saves one frame and exits (`python tools/backendcmp.py` takes the
same shot through D3D11 and Vulkan and compares them). Any key skips the logo videos (`--skip-intro`, or
`SkipIntro=1` in `StrawberryRE.ini`, leaves them out), and the bonus area's trailer plays too: the recomp decodes the
Cinepak videos itself (docs/VIDEO.md).

To compare with the original: `Shot=1` in the `[Original]` section of `StrawberryRE.ini` makes F12 in
`Strawberry.exe` save `shots\orig_NNNN.png`. Each picture gets a `.txt` with that frame's camera and the `--view`
arguments that show the same view, plus the frame's sky draws (their textures as `.skyN.png`). `python
tools/shotcmp.py --level Garden` does both runs and puts the two pictures side by side in `out\shots`; its shot also
saves `.aftersky.png`, the original's target right after its sky pass. With `STRAWBERRYRE_PROBE="x,y;x,y"` set, the
shim lists in `.probe.txt` every draw of that frame that changes one of those pixels (call site, FVF, texture,
colour): the quickest way to find out which code drew something.

## Building

Windows 10/11, nothing to install first:

```
build.bat          StrawberryRE.exe
build.bat dev      out\strawberryre.exe (console build)
build.bat ekorun   out\ekorun.exe (test harness of the script VM, docs/VM.md)
build.bat shim     build\original\d3d9.dll only (the windowed-mode shim for the original exe)
build.bat shaders  build\shaders\shaders_dxbc.h and shaders_spirv.h only (src\shaders\*.hlsl through tools\hlslc.c:
                   Windows' d3dcompiler_47.dll for D3D11/D3D9, DXC for Vulkan's SPIR-V)
```

The C compiler is [Zig](https://ziglang.org) 0.16.0. A `zig` on `PATH` or `pip install ziglang` is used if present, otherwise
`build.bat` downloads the official build once into `tools\zig` and checks its SHA-256. The SPIR-V compiler is
[DXC](https://github.com/microsoft/DirectXShaderCompiler): a Vulkan SDK's or one on `PATH` is used if present, otherwise
the official v1.9.2609 release is downloaded once into `tools\dxc` and its SHA-256 checked the same way. The Vulkan
declarations the build needs are in the repository (`src\render\vk_min.h`, from `tools\vkhdr.py`); running the Vulkan
renderer needs only the GPU driver's `vulkan-1.dll`.

The Python tools in `tools\` need Python 3.10 or later. The disc and install tools need nothing else; the analysis tools
for `Strawberry.exe` (`disasm.py`, `funcinfo.py`, `comcalls.py`, `coverage.py`, …; see [docs/ANALYSE.md](docs/ANALYSE.md))
also need `pip install capstone pefile`. The script VM tools (`ekodisasm.py`, `vmtrace.py`, `tracecmp.py`, `typemap.py`)
are described in [docs/VM.md](docs/VM.md). The data-format parsers (`insparse.py`, `gelparse.py`, `hsmparse.py`, `matparse.py`, `colvislit.py`, `stsparse.py`, `mb2parse.py`, `aniparse.py`, `rckparse.py`, `vsconst.py`, …) are described in `docs/FORMAT_*.md`
([docs/FORMAT_INS.md](docs/FORMAT_INS.md), [docs/FORMAT_GEL.md](docs/FORMAT_GEL.md),
[docs/FORMAT_HSM.md](docs/FORMAT_HSM.md), [docs/FORMAT_MAT.md](docs/FORMAT_MAT.md),
[docs/FORMAT_COL_VIS_LIT.md](docs/FORMAT_COL_VIS_LIT.md), [docs/FORMAT_STS.md](docs/FORMAT_STS.md),
[docs/FORMAT_MB2.md](docs/FORMAT_MB2.md), [docs/FORMAT_ANI.md](docs/FORMAT_ANI.md), [docs/FORMAT_RCK.md](docs/FORMAT_RCK.md),
[docs/FORMAT_VSH.md](docs/FORMAT_VSH.md)). `rstates.py` runs the original with the shim's render-state logger on every
level and checks the renderer's closed pipeline list against it ([docs/RENDER_STATES.md](docs/RENDER_STATES.md)).

Visual checks use [Blender](https://www.blender.org) (5.x). `python tools/export_gltf.py Garden` (or `all`) writes a
level as glTF 2.0 with its textures to `EXPORT/Garden/`, where `EXPORT` is the `STRAWBERRYRE_EXPORT` environment
variable, or `~/StrawberryRE-export` when it is not set (`--out DIR` to change; never inside the repository, since it
is game data; `tools/rckparse.py --export` uses the same folder). Then
`blender -b --factory-startup --python tools/blender_check.py -- EXPORT/Garden/Garden.gltf --views top,persp`
renders preview PNGs next to it and saves a `.blend` to open in the Blender UI (`--views focus --focus model0_` frames
one model). `python tools/export_gltf.py Garden --anim` writes each animated model with its skeleton and
`Mocap*.ani` clips to `.../Garden/anim/`, and `blender_check.py FILE --clips 0,2,15` renders the bind pose and those clips.

## Developer layout

| Folder | What | In git |
|---|---|---|
| `src\` | the engine (C99) | yes |
| `tools\` | analysis and extraction tools (Python) | yes |
| `docs\` | format and system notes | yes |
| `extract\` | files unpacked from your disc (`tools\discscan.py --extract`) | **no** |
| `game\` | an installed copy of the original game, for tracing and for the analysis tools | **no** |
| `out\` | dev builds and analysis output (`disasm_full.txt`, `coverage.html`, …: code and strings of the original) | **no** |
| `ref\WoodyRE` | read-only reference checkout of WoodyRE (see [ref/README.md](ref/README.md)) | **no** |

## Licence

GPL-3.0-or-later (see [LICENSE](LICENSE)). Code derived from WoodyRE (GPL-3.0-or-later) keeps a provenance header naming
the WoodyRE file and commit it comes from.
