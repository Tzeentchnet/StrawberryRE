# BUILDING: the build, the Python tools, the visual checks and the repository layout

For contributors. How to build `StrawberryRE.exe` and the shim, what the analysis and comparison tools need, and where
things live. Using the built exe is in [USAGE.md](USAGE.md).

## 1. Building

Windows 10/11, nothing to install first:

```
build.bat          StrawberryRE.exe
build.bat dev      out\strawberryre.exe (console build)
build.bat ekorun   out\ekorun.exe (test harness of the script VM, docs/VM.md)
build.bat disctool out\disctool.exe (the disc reader alone, for tools\disctest.py)
build.bat padref   build\padref.exe (the original's pad code next to src\pad.c, docs/INPUT.md §9)
build.bat rhitest  build\rhitest.exe (the render backends compared, no game data; docs/RENDER_STATES.md §12)
build.bat shim     build\original\d3d9.dll only (the windowed-mode shim for the original exe)
build.bat shaders  build\shaders\shaders_dxbc.h and shaders_spirv.h only (src\shaders\*.hlsl through tools\hlslc.c:
                   Windows' d3dcompiler_47.dll for D3D11/D3D9, DXC for Vulkan's SPIR-V)
```

The C compiler is [Zig](https://ziglang.org) 0.16.0. A `zig` on `PATH` or `pip install ziglang` is used if present,
otherwise `build.bat` downloads the official build once into `tools\zig` and checks its SHA-256. The SPIR-V compiler is
[DXC](https://github.com/microsoft/DirectXShaderCompiler): a Vulkan SDK's or one on `PATH` is used if present,
otherwise the official v1.9.2609 release is downloaded once into `tools\dxc` and its SHA-256 checked the same way. The
Vulkan declarations the build needs are in the repository (`src\render\vk_min.h`, from `tools\vkhdr.py`); running the
Vulkan renderer needs only the GPU driver's `vulkan-1.dll`.

On Linux, `sh build.sh` builds the parts that are portable so far: `out/disctool` (the disc reader, `src/disc`, whose
file calls all go through `osfile.c`) and `out/ekorun` (the script VM's test harness). They can be cross-compiled on
Windows, from Git Bash, with the Zig that `build.bat` uses: `CC="<path>/zig.exe cc -target x86_64-linux-gnu" sh build.sh`.

`python tools/disctest.py out/disctool.exe` checks the disc reader without the game: a small volume in every image
layout, stored, MSZIP and LZX cabinets, and hundreds of damaged ones, all made by the script. `--disc IMAGE` adds the
real disc: all its cabinets against `datafiles.h` and Windows' `expand.exe`.

### 1.1 Builds on GitHub

`.github/workflows/build.yml` runs only when started by hand (pushes, tags and pull requests start nothing):
`gh workflow run build`, or *Run workflow* on the Actions page. It does all the Windows builds (`build.bat`,
`dev`, `ekorun`, `disctool`, `rhitest`) and `build.sh` on Linux, then `tools/disctest.py` on both, and on Windows a syntax check of `tools/*.py` and `rhitest`,
which compares the render backends that start there (none has to: the machines have no graphics card). The exe is kept as the run's
artifact. Nothing there uses game data, so the checks against the game stay local.

Started on a tag (`gh workflow run build --ref vX.Y.Z`) that equals `src/version.h`, it also makes a **draft** pre-release with the exe and its SHA-256, to be
given its notes and published by hand. A tag whose release exists already (made with `gh release create`) is left alone.

## 2. The Python tools

The Python tools in `tools\` need Python 3.10 or later.

- **Disc and install tools** need nothing else.
- **Analysis tools** for `Strawberry.exe` (`disasm.py`, `funcinfo.py`, `comcalls.py`, `coverage.py`, …; see
  [ANALYSE.md](ANALYSE.md)) also need `pip install capstone pefile`.
- **Script VM tools** (`ekodisasm.py`, `msgaudit.py`, `vmtrace.py`, `tracecmp.py`, `typemap.py`) are described in [VM.md](VM.md).
- **Data-format parsers** (`insparse.py`, `gelparse.py`, `hsmparse.py`, `matparse.py`, `colvislit.py`,
  `stsparse.py`, `mb2parse.py`, `aniparse.py`, `rckparse.py`, `vsconst.py`, …) are described in the format notes:
  [FORMAT_INS.md](FORMAT_INS.md), [FORMAT_GEL.md](FORMAT_GEL.md), [FORMAT_HSM.md](FORMAT_HSM.md),
  [FORMAT_MAT.md](FORMAT_MAT.md), [FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md), [FORMAT_STS.md](FORMAT_STS.md),
  [FORMAT_MB2.md](FORMAT_MB2.md), [FORMAT_ANI.md](FORMAT_ANI.md), [FORMAT_RCK.md](FORMAT_RCK.md),
  [FORMAT_VSH.md](FORMAT_VSH.md).
- **Render states.** `rstates.py` runs the original with the shim's render-state logger on every level and checks the
  renderer's closed pipeline list against it ([RENDER_STATES.md](RENDER_STATES.md)).
- **Comparisons with the original** (`shotcmp.py`, `backendcmp.py`, `movecmp.py`, `camcmp.py`, …) are described with
  the systems they check; the screenshot workflow is in [USAGE.md](USAGE.md) §8.

Most tools read the installed game from `game\` (§4). Unpack the disc into `extract\` with
`python tools/discscan.py <disc> --extract extract`, then install from it with `python tools/devinstall.py`
(`--windowed` adds the shim); or `StrawberryRE.exe --install <disc> --dest game`.

## 3. Visual checks in Blender

Visual checks use [Blender](https://www.blender.org) (5.x).

- `python tools/export_gltf.py Garden` (or `all`) writes a level as glTF 2.0 with its textures to `EXPORT/Garden/`,
  where `EXPORT` is the `STRAWBERRYRE_EXPORT` environment variable, or `~/StrawberryRE-export` when it is not set
  (`--out DIR` to change; never inside the repository, since it is game data; `tools/rckparse.py --export` uses the
  same folder).
- `blender -b --factory-startup --python tools/blender_check.py -- EXPORT/Garden/Garden.gltf --views top,persp`
  renders preview PNGs next to it and saves a `.blend` to open in the Blender UI (`--views focus --focus model0_`
  frames one model).
- `python tools/export_gltf.py Garden --anim` writes each animated model with its skeleton and `Mocap*.ani` clips to
  `.../Garden/anim/`, and `blender_check.py FILE --clips 0,2,15` renders the bind pose and those clips.

## 4. Repository layout

| Folder | What | In git |
|---|---|---|
| `src\` | the engine (C99) | yes |
| `tools\` | analysis and extraction tools (Python) | yes |
| `docs\` | format and system notes | yes |
| `extract\` | files unpacked from your disc (`tools\discscan.py --extract`) | **no** |
| `game\` | an installed copy of the original game, for tracing and for the analysis tools | **no** |
| `out\` | dev builds and analysis output (`disasm_full.txt`, `coverage.html`, …: code and strings of the original) | **no** |
| `ref\WoodyRE` | read-only reference checkout of WoodyRE (see [ref/README.md](../ref/README.md)) | **no** |

Nothing from the disc is ever committed: the git-ignored folders above hold game data or code derived from it.

`out\bNNN\` is step NNN's scratch folder. The docs cite the trace and compare scripts in it (`out/b157/str.py`, …), so
they stay. The saved builds (`prev.exe`, `new*.exe`, …) and the port's run logs over 20 MB in `out\b94\`..`out\b171\`, `out\m1\`, `out\cmp93\` and `out\reg92\`
were pruned on 2026-12-15 (out/ went from 156 GB to 36 GB); the original's own recordings were kept. Rebuild an older exe from
its step's commit if a diff needs it.

Pruned again on 2026-12-21: the saved builds of steps 172..195 (but `out\b195\prev.exe`, which `out/b195/shots2.py` uses) and
the port's run logs of any size, everywhere in `out\` but `out\b196\`, `out\b198\` and `out\shots\`. The original's recordings
(`*_orig_*`, `trace_*`, `frames_*`) and the scripts were kept, so a compare tool's `--view-only` makes a `*_view_*` log again.
A log of the port starts with an `MSTOP` line and a `FACE` line; `MSTOP` alone is also in the original's sound recordings.

Pruned again on 2026-12-24 (48 GB to 9.5 GB): every saved build, `out\b195\prev.exe` too (`shots2.py` and the other scripts that
name a `prev.exe` need one put there first); the port's run logs but the newest 60 s ones, `out\b202\s60\new2_*`; test pictures
of the port; and the copies of `out\shots`' recordings that `out/b98/ab.py` makes in each run folder, each compared byte for byte
with the one kept in `out\shots`. The scripts used are in `out\b203\` (`inv.py`, `dup.py`, `hdr.py`, `plan.py`, `clean.py`).

## 5. Provenance

The project is GPL-3.0-or-later. Code derived from WoodyRE (GPL-3.0-or-later) keeps a provenance header naming the
WoodyRE file and commit it comes from.
