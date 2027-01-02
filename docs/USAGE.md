# USAGE: the installer, the launcher and the engine preview, option by option

How to use `StrawberryRE.exe` as it is now: installing the original game from a disc, starting it, changing its
settings, and running the recomp's engine preview (`--view`). The short version is in the [README](../README.md); what
the original setup does and why the installer differs is in [INSTALL.md](INSTALL.md).

## 1. The install window

Double-click `StrawberryRE.exe`. When it finds no install, it opens the install window. The game's disc is picked up
from a CD/DVD drive if it is in one; otherwise choose a disc image or a folder copy. Then pick the folder, the voice
language and the options, and press **Install**, then **Play**. The window does the same as `--install` (§3), with a
progress bar, and copies `StrawberryRE.exe` into the folder it installs into. `StrawberryRE.exe --setup` opens the
window even when an install exists.

## 2. The commands

```
StrawberryRE.exe --install <Shortcake.mds | image.iso | image.cue | E: | folder> [--dest DIR] [--lang eng|fra|nor|dan] [--all-voices] [--print]
                 [--fullscreen | --borderless] [--scale 1-4] [--mode WxH] [--pad keyboard|analog|digital] [--skip-intro]
                 [--quality 0-2]
StrawberryRE.exe --setup
StrawberryRE.exe --play [DIR] [--skip-intro | --intro] [--wait]
StrawberryRE.exe --config [DIR] [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital]
                 [--key ACTION=KEY] [--button ACTION=BUTTON] [--defaults]
StrawberryRE.exe --controls [DIR]
StrawberryRE.exe --verify [DIR]
StrawberryRE.exe --list <image | drive | folder>
StrawberryRE.exe --dump-textures [DIR]
StrawberryRE.exe --view LEVEL [--dir DIR] [--size WxH] [--msaa N] [--fov DEG] [--no-vsync] [--fullscreen]
                 [--smooth | --no-smooth] [--hud-layout wide|4:3|stretch] [--hud-size 75|100|125|150]
                 [--renderer d3d11|vulkan|d3d9] [--debug] [--skip-intro | --intro]
                 [--no-pad] [--no-mods] [--mute] [--cam X,Y,Z,YAW,PITCH] [--shot FILE.png] [--only sky|world|models]
                 [--no-models]
```

`StrawberryRE.exe --help` lists them too, and `--version` prints the version. The options that the comparison tools use
(`--time`, `--anim-log`, …) are described with the systems they check.

## 3. `--install`

`--install` reads the disc image directly (no mounting, no temporary copy of the 559 MB `DATA1.CAB`) and writes
`Strawberry.exe`, `d3dx9_29.dll`, the shaders and the game data into `DIR` (default `%LOCALAPPDATA%\StrawberryRE`).
It installs nothing system-wide: no DirectX redistributable, no registry entries, no admin rights. The original
`Strawberry.exe` is copied unmodified.

- **Languages.** The game asks for its language at every start, so the text of all four languages is installed, but
  only the voices of `--lang` (`--all-voices` for all four).
- **Verification.** From the known disc it checks every file against its SHA-1s (other editions: §6).
- **Settings.** It writes the game's `general.cfg` (see [SETUP.md](SETUP.md); `--mode WxH`, `--pad analog`,
  `--quality`), so `Detect.exe` does not need to run.
- **Windowed-mode shim.** On Windows 11 the original's full screen stays black after the logo videos, so `--install`
  also puts our windowed-mode shim next to it (`d3d9.dll` + `StrawberryRE.ini`; `Strawberry.exe` itself is not
  changed). The shim also frees the mouse and keeps the cursor visible in the window. `--borderless` and `--scale N`
  set its window; `--fullscreen` leaves it out (and removes an earlier one of ours; any other `d3d9.dll` is left
  alone). Its settings are in the `[Original]` section of `StrawberryRE.ini` (`Windowed`, `Borderless`, `Scale`,
  `FreeMouse`, `Cursor`, `Log`, `SkipIntro`, `Shot`).
- **Working directory.** Run `Strawberry.exe` with the install folder as its working directory: it finds its files
  relative to it, and exits without a window otherwise. `--play` does this for you.

`--verify` re-checks an install against its `install.json`.

## 4. `--play`

`--play` starts the original with the right working directory (default folder: next to `StrawberryRE.exe`, else
`%LOCALAPPDATA%\StrawberryRE`). Double-clicking `StrawberryRE.exe` does the same once an install exists.

The logo videos at start can be skipped: `SkipIntro=1` in `StrawberryRE.ini` (written by `--install --skip-intro`), or
`--play --skip-intro` / `--intro` for one run. The game goes straight to its language screen, and the story videos
later in the game still play. This needs the windowed-mode shim.

The original pauses while its window is not in the foreground.

## 5. `--controls`, `--config` and `--list`

`--controls` opens a window with the keys and the controller's buttons: click one, press the new key or button, then
**Save**. The install window's **Keys...** button opens it too. An action that loses its key takes the old key of the one
that got it. The new engine and the original read the same file (`general.cfg`) when they start, but the original numbers
an Xbox controller's buttons differently ([INPUT.md](INPUT.md) §10). Close the game first: the original writes the file
back.

`--config` changes `general.cfg` (the original's settings: display mode, quality, the pad mode, the keys). Only what is
given changes; `--defaults` resets the rest, volumes and keys included. `--key jump=c` and `--button jump=B` change the
controls: the actions are `up`, `down`, `left`, `right` (keys only), `jump`, `use`, `next`, `prev`, `back` and `pause`.
`--list` prints every
file of a disc or image with its size and SHA-1, marked against the known disc.

## 6. What has been tested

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
- **Disc sources**: `.mds/.mdf`, `.iso`, `.cue/.bin`, `.ccd/.img`, `.nrg` (Nero), a mounted drive and a folder copy. The `.nrg` reader
  has only been tried with images made by our own scripts from the published layout, not with one that Nero wrote; if
  yours is refused, mount it or convert it, and please open an issue.
- **The recomp's renderers**: on an NVIDIA GPU all three were tried; on AMD only Vulkan, on a processor's own graphics; on Intel
  none yet, nor Direct3D 9 on the old machines it is for. Direct3D 11 is the default.

## 7. The engine preview: `--view`

**Experimental.** `--view LEVEL` (`LvlMenu`, `Garden`, `Level_01`…`08`, `MG_01`…`06`) runs the recomp's own engine on
the installed data: the level with its scripts, the player, the NPCs, the tools, the mini-games, the sound, the voices
and subtitles, the HUD and the menus. `--view LvlMenu` starts as the game does (logo videos, language page, save slots)
and moves between levels as the game does. It is played with the keyboard, using the original's keys
([INPUT.md](INPUT.md)) or your own (§5), or with an Xbox-type (XInput) controller (below). It is a preview, not the finished game:
it goes from the logos to the end, but nobody has yet played and checked it from start to end. [ROADMAP.md](../ROADMAP.md) §4 and §7 list what is left. Compare against the original before reporting a bug.

- **Starting it.** In PowerShell a program of the current folder needs `.\` in front:
  `.\StrawberryRE.exe --view LvlMenu`. The game is looked for next to the exe, in `%LOCALAPPDATA%\StrawberryRE`, in
  `game\` next to the exe, then in the current folder and its `game\`; `--dir DIR` names another.
- **Settings.** Options in the main menu or the pause menu has **Graphics** (resolution, full screen, vertical sync,
  antialiasing, the HUD's layout and size) and **Controls** (keys and controller buttons: choose one, confirm, press the new one; Esc leaves it).
  Changes apply at once. The graphics are kept in `graphics.ini` in the game folder, which `--size`, `--msaa` and
  `--no-vsync` override for one run; the controls and the volumes in `general.cfg`, which the original reads too.
- **Wide screens.** The picture shows more at the sides, and the HUD and the menus keep their shape. `--hud-layout wide`
  puts the HUD at the screen's edges, `4:3` in its middle, `stretch` stretches all the 2D as the original does;
  `--hud-size 75|100|125|150` is its size in percent ([HUD.md](HUD.md) §11).
- **Frame rate.** The game steps 100 times a second and is drawn at the screen's rate, whatever that is, or as fast as the
  machine can with `--no-vsync` (vertical sync off in Graphics). The picture moves evenly between two steps;
  `--no-smooth`, or `Smooth=0` in `graphics.ini`, turns that off ([FRAME_RATE.md](FRAME_RATE.md)).
- **Texture packs.** A PNG of any size in `mods\textures` in the game folder replaces a texture of the game.
  `--dump-textures` writes all of them to `mods\dump` to start from; `--no-mods` leaves the pack out for one run
  ([TEXTURES.md](TEXTURES.md)).
- **Controller.** The first XInput controller connected, at any time: left stick or cross to walk and in the menus,
  right stick for the camera, A to jump and confirm, X to use the dream, B back, LB / RB to change dream, Start to
  pause ([INPUT.md](INPUT.md) §9). The buttons follow `general.cfg`'s joystick table. `--no-pad` ignores it.
  Controllers that only speak DirectInput are not read. It has not been tried with a real controller yet: reports are
  welcome.
- **Renderer.** It draws through Direct3D 11, else Vulkan, else Direct3D 9: the first that starts.
  `--renderer d3d11|vulkan|d3d9` picks one for a run. `Renderer=` in the `[Graphics]` section of `graphics.ini` (`auto`,
  `d3d11`, `vulkan`, `d3d9`) picks one for good; if that one does not start, the choice is automatic again. `--debug`
  turns on the API's validation. `--only sky|world|models` draws one part; `--no-models` leaves the models
  out.
- **Cameras.** The level is seen through its own camera (the scripts' follow, fixed and cut-scene cameras,
  [CAMERA.md](CAMERA.md)) unless `--cam` is given. With `--cam`, `--debug` or `--dev-keys`, G switches to the free
  camera: right mouse drag or the arrow keys look around; WASD move, Q/E go down/up, Shift is faster. C prints the
  camera as a `--cam` value.
- **Pausing.** Esc or P pauses, and goes on again from the pause page. In the menus Esc goes back; on the main menu it asks
  whether to quit. The game also pauses, sound and videos too, while its window does not have the focus.
- **Saved games.** They are in `saves\game.sav` of the game folder. If there is none yet and the original has its own
  `game.sav` there, the start offers to copy it. A file that cannot be read is kept as `game.sav.bak` at the next save.
- **Window.** F12 saves a PNG, F11 or Alt+Enter toggles borderless full screen. `--shot FILE.png` saves one frame and
  exits (`python tools/backendcmp.py` takes the same shot through each renderer and compares them).
- **Sound.** The volumes are in the game's options; `--mute` runs without sound ([SOUND.md](SOUND.md)).
- **Videos.** Any key skips the logo videos (`--skip-intro`, or `SkipIntro=1` in `StrawberryRE.ini`, leaves them
  out), and the bonus area's trailer plays too: the recomp decodes the Cinepak videos itself ([VIDEO.md](VIDEO.md)).

- **Reporting a bug.** Started from a command prompt, it tells there what the level's scripts asked for and it cannot do yet
  ("dropped message ..."). Please add those lines to the report.

## 8. Comparing with the original

`Shot=1` in the `[Original]` section of `StrawberryRE.ini` makes F12 in `Strawberry.exe` save `shots\orig_NNNN.png`.
Each picture gets a `.txt` with that frame's camera and the `--view` arguments that show the same view, plus the
frame's sky draws (their textures as `.skyN.png`). `python tools/shotcmp.py --level Garden` does both runs and puts the
two pictures side by side in `out\shots`; its shot also saves `.aftersky.png`, the original's target right after its
sky pass.

With `STRAWBERRYRE_PROBE="x,y;x,y"` set, the shim lists in `.probe.txt` every draw of that frame that changes one of
those pixels (call site, FVF, texture, colour): the quickest way to find out which code drew something.
