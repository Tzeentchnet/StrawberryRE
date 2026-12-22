# WOODYRE: how StrawberryRE relates to WoodyRE, what it takes, where it differs, what it adds

[WoodyRE](https://github.com/jjmhalew/WoodyRE) reimplements the engine of *Woody Woodpecker: Escape from Buzz Buzzard
Park* (PC, Eko Software / Cryo, 2001). StrawberryRE does the same for *Strawberry Shortcake: The Sweet Dreams Game*
(PC, Eko Software, 2007), a later game on the same family of Eko engines. This note is for anyone who knows one
project and wants to find their way in the other, or wants to move a finding from one to the other.

The comparison is against the reference checkout in `ref/WoodyRE`, pinned to `84797a2` (2026-11-14; see
[ref/README.md](../ref/README.md)). The first assessment is [ROADMAP.md](../ROADMAP.md) §2.3; this note brings it up to
date with what the analysis has confirmed since.

## 1. Two games, one engine family

Both games run Eko's engine: the same "EKO" script VM, the same level-file family, the same resource bank container,
the same `Detect.exe`/`Setup.dll` configuration design. Six years separate them. Strawberry's build is a newer,
more C++-heavy version of the engine (Eko's source paths call it `CactusProject`), with vertex shaders, mocap
animation and AVI video in place of Woody's fixed-function renderer and HNM video.

`Strawberry.exe` reads the registry key `Uninstall\Garfield Saving Arlene` and `Setup.dll` reads
`Software\Eko Software\The Gift`: both copied from other Eko titles. So *Garfield: Saving Arlene* (2005) and *The Gift*
are most likely siblings on the same engine, and a third project could start from both of these.

| | WoodyRE | StrawberryRE |
|---|---|---|
| Game | Woody Woodpecker, 2001 | Strawberry Shortcake, 2007 |
| Original's APIs | DirectDraw 7 / Direct3D 7, WinMM joystick, Cryo sound library | Direct3D 9 + D3DX, DirectInput 8, DirectSound, DirectShow |
| Recomp's renderer | OpenGL 1.1 (Win32), OpenGL ES 2.0 (`src/gles/`) | Direct3D 11, Vulkan, Direct3D 9; HLSL compiled to DXBC and SPIR-V |
| Platforms | Windows, Linux / Steam Deck, Android, Switch (homebrew) | Windows; Linux / Steam Deck planned (ROADMAP Phase 8) |
| Stage | a playable game, with releases | installer and launcher usable; the engine an experimental preview |
| Licence | GPL-3.0-or-later | GPL-3.0-or-later |

## 2. What StrawberryRE takes from WoodyRE

**The method.** Decompile a system, document its recipe in `docs/<SYSTEM>.md` with the original's addresses, port it,
then compare the port live against the original with a tracer. Data parsers must read every level byte-exact to the end
of the file. The developer layout (`extract/`, `game/`, `out/`, all git-ignored), the "your own disc, no game files"
policy and the zero-install build (`build.bat` with a SHA-256-pinned Zig) are WoodyRE's too.

**Code** (each file keeps a provenance header naming its WoodyRE source and the commit):

| StrawberryRE | From WoodyRE | Changes |
|---|---|---|
| `src/ekovm.c`, `src/ekovm.h` | the same files | the Strawberry VM differences (§3.1), listed in `ekovm.h` |
| `src/ekorun.c` | the same file | Strawberry's two-pass init |
| `src/crtrand.h` | the same file | Strawberry seeds with `srand(1)` at each level load |
| `src/texpack.c` | the file names, folders and kind of hash of its `texpack.c` | our own PNG reader, other hashed pixels, smaller levels only down to the original's size ([TEXTURES.md](TEXTURES.md)) |

**Tools:** `disasm.py`, `funcinfo.py`, `string_refs.py`, `exe_strings.py`, `exe_tables.py` (D3D9/DInput8/DSound/
DirectShow GUIDs in place of DDraw7/D3D7), `coverage.py`, `ekodisasm.py` (the 65-slot opcode table),
`dbglib.py` (the debugger class of WoodyRE's `wtrace.py`), and `exelib.py` (WoodyRE's function finding and class map,
extended). `classmap.py` replaces WoodyRE's, which walked a switch Strawberry does not have. The format parsers
(`gelparse.py`, `insparse.py`, `colvislit.py`, `rckparse.py`) started from WoodyRE's and were changed where
Strawberry's loaders differ. [ANALYSE.md](ANALYSE.md) has the full tool table with a "Ported from WoodyRE" column.

**Docs.** WoodyRE's notes were the starting point of [VM.md](VM.md) (written as a diff against WoodyRE's `VM.md` and
`MESSAGES.md`), [SETUP.md](SETUP.md), [TEXT.md](TEXT.md), the `FORMAT_*.md` notes and
[PLAYER_MOVE.md](PLAYER_MOVE.md). Each credits WoodyRE where it takes from it.

**Not taken yet:** the platform layer (`plat.h`, `plat_sdl.c`, `pad_sdl.c`), planned for Phase 8 with the
Linux build.

## 3. Where the engines differ

### 3.1 The script VM

The same VM, compiler version 6, 1/100 s tick. Details in [VM.md](VM.md) §4:

| | Woody | Strawberry |
|---|---|---|
| Opcodes | 63 | 65 slots: the new op 64 `SENDNOW` delivers a message straight to the router; slot 63 stops the run |
| Init | two passes; pass 1's messages are thrown away | the same two passes, but pass 1's `SENDNOW` messages are delivered; pass 2 one object per call with the queue drained after each |
| DURING list | new entries at the tail | at the head |
| Wake list | not sorted, deduplicated, run from the end | sorted, run from the highest object id down, deduplicated |
| Random | `rand()`, never seeded; the engine draws from it too | `srand(1)` at each level load, but the engine draws from the same `rand()` between ticks |
| Message ids | WoodyRE's `MESSAGES.md` | renumbered per game: only the shape carries over |

### 3.2 Data

| Woody | Strawberry | Notes |
|---|---|---|
| `.gel` | `.gel` | Woody's portals gone; node count stored ([FORMAT_GEL.md](FORMAT_GEL.md)) |
| `.ins` | `.ins` | 3 new node fields; UV triangle groups replace the triangle list ([FORMAT_INS.md](FORMAT_INS.md)) |
| `.tex` | `.mat` | a new chunked layout ([FORMAT_MAT.md](FORMAT_MAT.md)) |
| `.col` `.vis` `.lit` | `.col` `.vis` `.lit` | `.col` is Woody's; `.vis` has sectors for cells; `.lit`'s face lists and shadow BSPs gone ([FORMAT_COL_VIS_LIT.md](FORMAT_COL_VIS_LIT.md)) |
| keyframes in `.ins` | `.ins` + `Mocap*.ani` | a new format ([FORMAT_ANI.md](FORMAT_ANI.md)) |
| — | `.hsm` `.mb2` `.sts` | new ([FORMAT_HSM.md](FORMAT_HSM.md), [FORMAT_MB2.md](FORMAT_MB2.md), [FORMAT_STS.md](FORMAT_STS.md)) |
| RKET `.rck` | RKET `.rck` per level + `common.<lang>` | the same container and payload types ([FORMAT_RCK.md](FORMAT_RCK.md)) |
| HNM6 video | Cinepak + MS-ADPCM AVI | a new decoder ([VIDEO.md](VIDEO.md)) |
| `Music.bf` | loose WAV | [SOUND.md](SOUND.md) |
| — | `.vsh` (vs_1_1) | the shaders ([FORMAT_VSH.md](FORMAT_VSH.md)) |

### 3.3 Systems

- **Text.** Woody's font, with the colour moved from `+0x60` to `+0x70` ([TEXT.md](TEXT.md)).
- **Instances and animation.** The base class is Woody's; the message cases are renumbered, and a still frame takes
  the new animation's length, not the old one's.
- **Collision.** The same structure as Woody's `PERSO_MOVE.md` §6.5 with a different body and push: the push goes away
  from the contact point, not along the polygon's normal ([PLAYER_MOVE.md](PLAYER_MOVE.md)).
- **Configuration.** The same `Detect.exe`/`Setup.dll` design, with the same `CoInitialize` trap ([SETUP.md](SETUP.md)).
- **Precision.** Strawberry's Direct3D 9 device sets the x87 to 24-bit precision, so the original computes in float.
  The ported physics, rides and cameras follow the original's order of operations in float to match it frame for
  frame ([PLAYER_MOVE.md](PLAYER_MOVE.md) §8; ROADMAP §7). WoodyRE's warning that several formulas are per frame,
  not per second, applies here too ([ANALYSE.md](ANALYSE.md)).

## 4. Where the projects differ

- **Getting the data.** WoodyRE copies loose files from the CD (`datasetup.c`). Strawberry's data sits inside an NSIS
  installer (LZMA) and a cabinet (LZX), so StrawberryRE reads both itself, straight from the disc image, with no
  mounting ([INSTALL.md](INSTALL.md)).
- **The original kept runnable.** StrawberryRE installs the unmodified original next to the recomp, with an app-local
  `d3dx9_29.dll` and a windowed-mode shim `d3d9.dll`, because the original's full screen stays black on Windows 11. The
  same shim logs the original's render states, saves its screenshots and finds which call drew a pixel, so it is also
  the main comparison tool ([USAGE.md](USAGE.md) §8, [RENDER_STATES.md](RENDER_STATES.md)).
- **The renderer.** WoodyRE replaces a fixed-function D3D7 renderer with OpenGL. StrawberryRE replaces a shader-based
  D3D9 renderer: one HLSL source for every backend, checked against the original's vs_1_1 assembly
  ([FORMAT_VSH.md](FORMAT_VSH.md) §10), behind a closed pipeline list ([RENDER_STATES.md](RENDER_STATES.md)).

## 5. What StrawberryRE adds for WoodyRE and later Eko projects

- **The engine's evolution, documented as diffs.** Where a system is Woody's, the notes here say what changed between
  the 2001 and 2007 builds, with both sides' addresses. WoodyRE's owner asked for such build-to-build differences
  (ROADMAP Q5).
- **The sibling games.** The Garfield and The Gift registry keys (§1) answer WoodyRE's issue #6, question 4.
- **Tools that could flow back.** `exelib.py`'s function finding (from call targets, code pointers and switch tables,
  not only "after `ret` and padding") and `string_refs.py`, which finds every string that contains the needle, not
  only the first match.
- **A disc reader for packed installs** (NSIS and CAB), for later Eko games shipped the same way.

## 6. Working across both

- Read WoodyRE's code and docs in `ref/WoodyRE` (git-ignored, read-only), at the pinned commit. Move the pin on purpose
  and note the new commit in [ref/README.md](../ref/README.md).
- A file copied or adapted from WoodyRE starts with the provenance header in [ref/README.md](../ref/README.md). Docs
  and findings may be used freely (the owner's reply in WoodyRE issue #6), but credit them in the doc's header anyway.
- Trust the tracer over either project's docs: Strawberry's engine looks like Woody's in many places and differs in
  details (§3).
- The coordination with WoodyRE's owner and the issue #6 reporter (who works on a Vita port) is ROADMAP Q5.
