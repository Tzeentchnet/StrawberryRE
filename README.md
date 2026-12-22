# StrawberryRE

A reimplementation of the engine of *Strawberry Shortcake: The Sweet Dreams Game* (PC, Eko Software, 2007), rebuilt by
reverse engineering the original, following the method, tools and documentation of
[WoodyRE](https://github.com/jjmhalew/WoodyRE) ([how the two compare](docs/WOODYRE.md)). It works from **your own
disc**: today it installs the original game and runs it on Windows 11, and the new engine that will replace the original's
can be tried as a preview.

> Unofficial fan project for preservation. Not affiliated with or endorsed by Eko Software or the owners of Strawberry
> Shortcake. Strawberry Shortcake and related names are trademarks of their owners. You need your own copy of the original
> game to play.

## Goals

Keep the game playable on modern systems, from the disc people already own, without the workarounds the original now
needs.

1. **A native engine** (`StrawberryRE.exe`) that reads the original data files and runs on Windows 10/11 with no
   runtimes installed, drawing through Direct3D 11 or Vulkan (Direct3D 9 on old machines), and later on Linux and the
   Steam Deck.
2. **An installer that needs nothing from the system.** It reads the disc or disc image directly and makes a
   self-contained folder: no admin rights, no registry, no DirectX redistributable.
3. **The original kept beside it**, unmodified and runnable, both to play today and as the reference that every part
   of the new engine is checked against.

No game data is in this repository or its releases.

### What it fixes in the original

| The original on a modern PC | StrawberryRE |
|---|---|
| The setup needs admin rights, installs into Program Files and writes system-wide registry keys | installs into any folder you choose, per user; uninstalling is deleting the folder |
| It installs the 2006 DirectX 9.0c redistributable to get `d3dx9_29.dll` | puts that one DLL next to the game, from your disc |
| It needs `Detect.exe` to write its settings file at the first start | writes `general.cfg` itself, with the resolution and pad mode you pick |
| On Windows 11 the full screen **stays black after the logo videos**, and the game has no windowed mode | a small shim turns on the engine's own windowed path (framed, borderless or scaled); the exe is not changed |
| In a window, the mouse is dead and the cursor hidden | the shim frees the mouse and keeps the cursor visible |
| Started from any other folder, it quits without a word | the launcher always starts it in its own folder |
| The logo videos play at every start | can be skipped (the story videos still play) |
| Only Direct3D 9, 32-bit, Windows | the new engine (a preview so far): 64-bit, Direct3D 11 or Vulkan (Direct3D 9 on old machines), XInput controllers and wide screens; other platforms planned |

## Installation

You need the game's disc, or an image or copy of it, about 750 MB of free space, and 64-bit Windows 10 or 11 (only
Windows 11 has been tested so far).

1. Download `StrawberryRE.exe` from the [Releases](../../releases) page, or build it yourself
   ([docs/BUILDING.md](docs/BUILDING.md)). Put it in a folder of its own. The exe is not signed, so Windows SmartScreen
   may say "Windows protected your PC" at the first start: *More info*, then *Run anyway*.
2. Double-click it. The install window finds the disc in a CD/DVD drive, or lets you choose a disc image (`.mds/.mdf`,
   `.iso`, `.cue/.bin`, `.ccd/.img`, `.nrg`) or a folder copy.
3. Pick the folder, the voice language and the options, and press **Install**, then **Play**.

After that, double-clicking `StrawberryRE.exe` in the install folder starts the original game, in a window. The new engine
is started with `--view LvlMenu`. From a command prompt (in PowerShell, write `.\StrawberryRE.exe`):

```
StrawberryRE.exe --install <Shortcake.mds | image.iso | image.cue | E: | folder> [--dest DIR] [--lang eng|fra|nor|dan]
StrawberryRE.exe --play [DIR] [--skip-intro]        the original game
StrawberryRE.exe --view LvlMenu [--dir DIR]         the new engine (preview)
StrawberryRE.exe --help
```

Every option, the settings file and the windowed-mode shim are described in [docs/USAGE.md](docs/USAGE.md).

**Which discs work.** Tested with the French/Nordic "Charlotte aux Fraises" disc (French, English, Norwegian, Danish),
whose every file is checked against known SHA-1s. Other editions (English-only, German, Spanish) install as
"unverified" and have never been tried on a real disc. If you have one, please open an issue with the output of
`StrawberryRE.exe --list <your disc>` (file names, sizes and SHA-1s; no game data) and whether it installs and runs.
`.nrg` (Nero) images have only been tried with ones we made ourselves. Details: [docs/USAGE.md](docs/USAGE.md) §6.

## Features

### Now

**Installer and launcher: usable.** This is how you play the game today.

- Installs from a disc, a disc image or a folder copy, reading the image directly (no mounting, no temporary copies),
  and checks every file against its SHA-1s; `--verify` re-checks an install later.
- Installs the text of all four languages and the voices of the one you pick (or all of them).
- Writes the game's settings, and `--config` changes them later; `--controls` changes the keys and the controller's buttons.
- Runs the original in a window on Windows 11, with the logo videos skippable.

**The new engine: an experimental preview, not a game yet.** `StrawberryRE.exe --view LvlMenu` runs the game's own
menus, levels, scripts, player, NPCs, tools and mini-games, with sound, voices, subtitles, the HUD and the videos,
through Direct3D 11, Vulkan or Direct3D 9.

- Played with the keyboard or an XInput controller (so far tried only with simulated input, not a real controller).
- Its options menu also sets the graphics, the keys and the controller's buttons.
- Any window shape, wide screens included, and any frame rate: the game itself runs the same at all of them
  ([docs/FRAME_RATE.md](docs/FRAME_RATE.md)).
- Texture packs ([docs/TEXTURES.md](docs/TEXTURES.md)).

It goes from the logos to the end of the game, but nobody has yet played and checked it from start to end, and it has only
run on one Windows 11 machine with an NVIDIA GPU, so expect it to look or behave wrong in places. Bug reports are welcome;
compare against the original before reporting. See [docs/USAGE.md](docs/USAGE.md) §7.

### Planned

- **The whole game in the new engine:** every level and mini-game, the saves and the progression played and checked from
  start to end, then the new engine as what a double-click starts.
- **Platforms:** a Linux / Steam Deck build on Vulkan; controllers that only speak DirectInput.
- **Tries on other machines:** a real controller, AMD and Intel GPUs, Windows 10, old PCs. You can help: the list is in
  [ROADMAP.md](ROADMAP.md) §7.1.
- **Installer:** an optional Start-menu shortcut.
- **The original:** game controllers tried with it.

The plan, phase by phase, is in [ROADMAP.md](ROADMAP.md); what is done, with its findings, is in
[docs/workdone.md](docs/workdone.md).

## Documentation

- [docs/USAGE.md](docs/USAGE.md): every command and option, the windowed-mode shim, the engine preview, comparing with
  the original
- [docs/TEXTURES.md](docs/TEXTURES.md): making and using texture packs
- [docs/FRAME_RATE.md](docs/FRAME_RATE.md): how the new engine draws at any frame rate
- [docs/BUILDING.md](docs/BUILDING.md): building, the Python and Blender tools, the repository layout
- [docs/WOODYRE.md](docs/WOODYRE.md): how this project compares with and complements WoodyRE
- [docs/INSTALL.md](docs/INSTALL.md): what the original setup does, and what the installer does instead
- [docs/ANALYSE.md](docs/ANALYSE.md): the analysis of the original `Strawberry.exe` and the tools for it
- `docs/FORMAT_*.md` and the system notes (`VM.md`, `CAMERA.md`, `PLAYER_MOVE.md`, …): the reverse-engineered file
  formats and game systems

## Licence

GPL-3.0-or-later (see [LICENSE](LICENSE)). Code derived from WoodyRE (GPL-3.0-or-later) keeps a provenance header naming
the WoodyRE file and commit it comes from.
