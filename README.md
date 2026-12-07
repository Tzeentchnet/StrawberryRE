# StrawberryRE

A reimplementation of the engine of *Strawberry Shortcake: The Sweet Dreams Game* (PC, Eko Software, 2007), rebuilt by
reverse engineering the original, following the method, tools and documentation of
[WoodyRE](https://github.com/jjmhalew/WoodyRE). It plays the original game from **your own disc**.

> Unofficial fan project for preservation. Not affiliated with or endorsed by Eko Software or the owners of Strawberry
> Shortcake. Strawberry Shortcake and related names are trademarks of their owners. You need your own copy of the original
> game to play.

**Status: early work.** Nothing playable yet. See [ROADMAP.md](ROADMAP.md) for the plan and what is done.

## No game files here

This repository and its releases contain **no game data**: no executables, levels, textures, sounds, videos or shaders from
the disc. The installer (Phase 1) reads them from your own disc or disc image (`.mdf/.mds`, `.iso`, `.bin/.cue`, a mounted
drive or a folder copy) and writes a local install. It installs nothing system-wide: no DirectX redistributable, no
registry entries, no admin rights. The original `Strawberry.exe` is copied unmodified next to `StrawberryRE.exe`, so you
can still run it.

Supported disc so far: the French/Nordic "Charlotte aux Fraises" disc (French, English, Norwegian, Danish). Other editions
should install in "unverified" mode. Hashes of other discs are welcome in an issue.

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
StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]
StrawberryRE.exe --verify [DIR]
StrawberryRE.exe --view LEVEL [--dir DIR] [--size WxH] [--msaa N] [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world]
```

`--install` reads the disc image directly (no mounting, no temporary copy of the 559 MB `DATA1.CAB`) and writes
`Strawberry.exe`, `d3dx9_29.dll`, the shaders and the game data into `DIR` (default
`%LOCALAPPDATA%\StrawberryRE`). The game asks for its language at every start, so the text of all four languages is
installed, but only the voices of `--lang` (`--all-voices` for all four). It checks every file against the known disc's SHA-1s. It also writes the game's `general.cfg`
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

`--view LEVEL` (`Garden`, `Level_01`…`08`, `LvlMenu`, `MG_01`…`06`) is the first piece of the recomp's own renderer
(D3D11, or Vulkan when D3D11 cannot start; `--renderer d3d11|vulkan` picks one, `--debug` turns on the API's
validation). It draws the level's sky box and static world from the installed data (`--only sky|world` for one of them).
The level is seen through its own camera (the scripts' follow, fixed and cut-scene cameras, docs/CAMERA.md) unless
`--cam` is given; G switches to the free camera. With the free camera, right mouse drag or the arrow keys look around;
WASD move, Q/E go down/up, Shift is faster. C prints the camera as a `--cam` value, F12 saves a PNG, F11 or Alt+Enter
toggles borderless full screen. `--shot FILE.png` saves one frame and exits (`python tools/backendcmp.py` takes the
same shot through D3D11 and Vulkan and compares them). `--view LvlMenu` starts as the game does,
with the logo videos (any key skips them; `--skip-intro`, or `SkipIntro=1` in `StrawberryRE.ini`, leaves them out),
and the bonus area's trailer plays too: the recomp decodes the Cinepak videos itself (docs/VIDEO.md).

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
level as glTF 2.0 with its textures to `e:/tests/strawberry/Garden/` (`--out DIR` to change; never inside the
repository, since it is game data). Then
`blender -b --factory-startup --python tools/blender_check.py -- e:/tests/strawberry/Garden/Garden.gltf --views top,persp`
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
