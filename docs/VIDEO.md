# The videos

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This is how Strawberry.exe plays `StrawData\Videos\N.avi`:
the logos at the start and the bonus area's trailer. It covers App's state 2 (App::BootStep `0x401f20`), the video
player object and what is in the files. The recomp decodes the files itself (`src/avi.c`), plays them through
`src/video.c` and runs App's state 2 in `src/view.c` (`--view`). Written for ROADMAP Phase 6 (2026-12-06).

## 1. The files

| File | Frames | Sound | Length | Played |
|---|---|---|---|---|
| `0.avi` | 112 | stereo | 8.96 s | the first logo |
| `1.avi` | 75 | mono (silent) | 6.00 s | the second logo |
| `2.avi` | 153 | mono | 12.24 s | the third logo |
| `3.avi` | 155 | mono | 12.40 s | the fourth logo |
| `10.avi` | 823 | mono | 65.84 s | the trailer (every language but French) |
| `20.avi` | 760 | mono | 60.80 s | the trailer in French (`App+0x18c` 0) |

All six are made the same way:

- **Container.** A RIFF `AVI ` file: `hdrl` (`avih`, then one `strl` per stream), Adobe Premiere's `PrmL`, `Cr8r`,
  `PrmA` and `JUNQ` chunks, one `movi` list and `idx1`.
- **Chunks.** `movi` holds `00dc` (video) and `01wb` (sound) chunks, with no `rec ` lists. Each sound chunk holds 20
  ADPCM blocks (`dwSuggestedBufferSize` 21504 / 10752).
- **Video stream.** Cinepak (`cvid`), 640 × 480, 24-bit, `dwScale` 10 / `dwRate` 125 = 12.5 frames a second.
- **Sound stream.** MS-ADPCM (`wFormatTag` 2), 22050 Hz, 4 bits, 1012 samples a block (block of 512 bytes mono,
  1024 stereo), the seven standard coefficient pairs.
- **Start.** Both streams start at 0.

**Cinepak.**

- **The frame.** A 10-byte header (flags, 24-bit size, width, height, strip count), then the strips.
- **The strips.** Each has a 12-byte header (id `0x10` key / `0x11` inter, 24-bit size, y1, x1, y2, x2; a y1 of 0
  means "from the strip before") and its own V4 and V1 codebooks.
- **The codebooks.** 256 entries of four Y and one U, V each (or four Y alone: grey), carried from the strip before
  when the frame's flag bit 0 is clear.
- **The codebook chunks.** `0x20` .. `0x27` update a codebook whole, or by a 32-bit mask per 32 entries (odd ids).
- **The vector chunk.** `0x30` / `0x31` / `0x32` codes each 4 × 4 block:
  - as one V1 entry, whose four pixels each cover 2 × 2;
  - as four V4 entries, one per 2 × 2 quarter;
  - in `0x31` (inter), by a skip bit: the block keeps the frame before.
- **Colour.** R = Y + 2V, G = Y − U/2 − V, B = Y + 2U (U/2 truncated towards 0), clamped.

**MS-ADPCM.** Per channel: a predictor index, a 16-bit delta and two 16-bit samples (written out second first), then
4-bit codes, high nibble first; in stereo the nibbles alternate left, right. The prediction is (s1 × c1 + s2 × c2) >> 8;
the new sample is clamped to 16 bits; the delta is multiplied by the adaptation table (230, 230, 230, 230, 307, 409,
512, 614, 768, 614, 512, 409, 307, 230, 230, 230) >> 8, at least 16.

## 2. The player object

`[0x50c590]`, made by `0x432db0` (`new` 0x1c bytes, ctor `0x432e40`: vtable `0x4bc070`, the global set), deleted by
`0x432e00` (if `+0xc`, Stop and Release first; then the scalar deleting dtor). It wraps a DirectShow filter graph,
whose interfaces are kept in globals (ANALYSE.md §5): `0x50c594` IGraphBuilder, `0x50c598` IMediaControl, `0x50c59c`
IMediaEventEx, `0x50c5a0` IVideoWindow, `0x50c5a4` IBasicAudio, `0x50c5a8` IBasicVideo, `0x50c5ac` IMediaSeeking.

| Slot | Function | What |
|---|---|---|
| 0 | `0x432e50` | scalar deleting dtor |
| 1 | `0x432e90` | open(path): `+0xc` = 0, Video::Play `0x432fb0`; `VFW_E_NOT_FOUND` (`0x80040216`) → Release, −2; other failure → −1; success → 1 |
| 2 | `0x432ed0` | run: the first time (`+0xc` 0) `IMediaControl::Run` and `SetFocus(main window)`; `+0xc` = 1 |
| 3 | `0x432f10` | finished: `IMediaEventEx::GetEvent(.., 0)`; 1 when the event is `EC_COMPLETE` (1), freed; else 0 (another event is left unfreed) |
| 4 | `0x432f20` | stop: `IMediaControl::Stop`, `SetFocus` |
| 5 | `0x432ef0` | release: `IVideoWindow::put_Visible(0)`, `put_Owner(0)` (if the renderer is up), every interface released; `+0xc` = 0 |
| 6 | `0x406450` | (shared) |
| 7, 8 | `0x432f30`, `0x432f60` | `+8` = 1 / `+8` = 0 (return 1); unused here |
| 9 | `0x432f70` | volume(v): `[0x50c5b0]` = −10000 when v < 0.01, else `_ftol(−(1 − v) × 1000)` |
| 10 | `0x432f40` | dtor |

**Video::Play** `0x432fb0`:

1. `UpdateWindow`, the path to wide.
2. `CoCreateInstance(CLSID_FilterGraph, IID_IGraphBuilder)`, `RenderFile`, then the six QueryInterfaces.
3. `IBasicAudio::put_Volume([0x50c5b0])` (hundredths of a dB).
4. `IVideoWindow::put_Owner(main window)` and `put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN)`.
5. `IMediaEventEx::SetNotifyWindow(main window, 0x40d, 0)`.
6. `0x4332a0` sizes the video window: `IBasicVideo::GetVideoSize`, or the renderer's mode in full screen. It then
   calls `SetWindowPos` twice on the main window (the size, then the size plus the frame metrics 4, 5, 6) and
   `IVideoWindow::SetWindowPosition` over its client rectangle.

So the picture covers the game's window, stretched to its client area. The decoders are the system's: `iccvid.dll`
(Cinepak) and `msadp32.acm` (MS-ADPCM).

**The volume.** BootStep passes `[0x4cb018] × 0.01` (`0x40209f`). `[0x4cb018]` is general.cfg's music volume
`[0x4d546c]`, copied once by the boot (`0x403b15`): the options page changes the music but not the videos. At the
dev install's 80 the gain is 10^(−200 / 2000) = 0.79; below 1 the videos are silent.

## 3. App's state 2: App::BootStep `0x401f20`

App::Frame (`0x402190`) calls App::BootStep when App+0 is 2 (`0x401d60(2)`, which sets App+0 and nothing else). In that
state nothing else runs: no game or menu frame, no sound manager frame (`0x42b380`), and nothing is drawn or presented
(the flag at `[esp+0x13]` skips the renderer's `0x41a440`, `0x40adf0`, `0x41b7e0`). App's ctor starts in state 2 with
`App+0xf4` = 0.

| Field | What |
|---|---|
| `App+0xf0` | the step: 0 open, 1 playing, 2 (a wait on key 0xb; nothing sets it) |
| `App+0xf4` | the video's number |
| `App+0xf8` | the player object |
| `App+0xfc` | frames left before a key may skip |

**Step 0** (`0x40207a`): `sprintf("\StrawData\Videos\%d.avi", App+0xf4)`, a new player (`0x432db0`), its volume (slot 9),
then open (slot 1).

- 1: `App+0xfc` = 60, step 1.
- −1 or −2 (`0x40210a`): `0x432e00`, `App+0xf8` = 0.
  - After the trailer (10 or 20, `0x402150`): the menu's current page's enter (vtable `+0x50`), `0x401d60(0)`, the
    title music `0x42d300(0, 1)`.
  - Otherwise: ChangeLevel(15) (`0x4066e0`, LvlMenu), page 0x24 (`0x44dca0`), `0x401d60(0)`. There is no music here:
    the language page is silent.
- 0 or below −2: nothing (step 0 again next frame).

**Step 1** (`0x401f9d`):

1. `App+0xfc` − 1.
2. If finished (slot 3), go to the end below.
3. Else, if the input object `[0x559fbc]`'s slot 7 with 0 (`0x484380`: its `+0x204[0]`, set by its poll `0x484310`
   when that input was down at the last poll and is up now: a release) and `App+0xfc` ≤ 0: stop (slot 4) and release
   (slot 5); a logo sets `App+0xf4` = −10. Then go to the end.
4. Otherwise run (slot 2).

The end (`0x402003`): `0x432e00`.

- After the trailer (`0x402044`): as step 0's.
- Otherwise `App+0xf4` + 1 and step 0.

So the logos go 0, 1, 2, 3 until `4.avi` is missing. A skip makes the next number −9, which is missing too: one key
skips all the logos. A key can skip only 60 frames after the open.

**Live** (`tools/dbglib.py`, the original with `STRAWBERRYRE_SKIPINTRO=0` and its activation flag held):

| s | Event |
|---|---|
| 0.82 | open 0.avi |
| 10.22 | destroy |
| 10.24 | open 1.avi |
| 16.51 | destroy |
| 16.54 | open 2.avi |
| 29.00 | destroy |
| 29.02 | open 3.avi |
| 41.70 | destroy |
| 41.71 | open 4.avi → −2 |
| 41.71 | ChangeLevel(15) |
| 41.79 | page 0x24 |

Each video ends 0.2–0.4 s after its length. No `0x42d300` comes in 55 s: the title music plays only after the
trailer. (SOUND.md §5 said it plays at the boot's end; corrected there.)

**The trailer** (page 0x2a's action 7, `0x40861d`; MENU.md §7.16):

1. `App+0xf0` = 0, `App+0xf4` = 10 (20 when `App+0x18c` is 0, French), `App+0xf8` = 0.
2. `0x401d60(2)`.
3. The music stopped at once (`0x42d420(0)`) and one sound manager frame (`0x42b380(dt)`) (`0x408641`).
4. At its end, or after a skip, page 0x2a's enter runs again and the title music starts.

**The shim's SkipIntro** (src/shim/d3d9_shim.c) answers `VFW_E_NOT_FOUND` for `0.avi` .. `3.avi`: step 0's −2, so
the language page comes at once.

## 4. The recomp

- **`src/avi.c`.** Reads the RIFF chunks in one walk, keeps each video chunk's offset and decodes the whole sound
  track at open. `avi_frame(n)` decodes in order from the last frame (from 0 when going back).
- **`src/video.c`.** The player object:
  - open → 1 / −1 / −2 as slot 1;
  - run starts a clock (QPC) and the sound on mixer channel 26 (`src/audio.c`) at slot 9's gain, 10^(cb / 2000);
  - finished is the clock past the longer stream;
  - the picture is frame floor(t × 12.5), as the renderer shows each frame from its time stamp.
- **`src/view.c`.** App's state 2 (`Boot`, `boot_step`, `boot_draw`) runs alone in the frame loop:
  - nothing else ticks while it runs, and the level's clock stands;
  - the picture is drawn over a black screen, kept 4:3 in the target (the original stretches it to the client area,
    which is 4:3 in its modes);
  - a skip is a key released, not F11 or F12, or Esc pressed (`--press` keys count as releases while a video plays);
  - while the window is without the focus, the picture, the sound and the clock stand (`video_pause`; ours).
- **When the logos play.** `--view LvlMenu` plays them as the game does unless `--skip-intro`, `STRAWBERRYRE_SKIPINTRO=1`
  or `SkipIntro=1` in the game folder's `StrawberryRE.ini` (the shim's setting); `--intro` plays them whatever the
  ini says. They do not play with `--menu-page`, `--menu-sync`, `--menu-raw`, `--anim-log` or `--shot` without
  `--shot-at`: the checks start on their page. `--shot-at S` shoots a video's frame too.
- **The trailer.** Page 0x2a's action 7 starts state 2 with the music stopped. At the end `menu_reenter` runs the
  page's enter again and `snd_music_play(0, 1)` restarts the title music.
- **The language page is silent.** The title music at LvlMenu's first load is gone.

## 5. Checked

- **`build.bat aviref` → `build\aviref.exe`** (32-bit, `tools/aviref.c`). It decodes a video with Windows' own
  codecs: AVIFile's `AVIStreamGetFrame` with a 24-bit `BITMAPINFOHEADER` (iccvid.dll), and ACM's `acmStreamConvert`
  (msadp32.acm). It writes `OUT.rgb` (every frame, BGRA top-down) and `OUT.pcm`.
- **`StrawberryRE.exe --avi-dump FILE OUT`** writes the same two files from `src/avi.c`.
- **`python tools/videocmp.py [N ..]`** runs both and compares. All six: 2078 frames, 0 pixels differ; 3,859,768
  samples, 0 differ.
- **`--view LvlMenu --intro`:**
  - the four logos end at 8.96, 6.00, 12.24 and 12.40 s of their clocks, then `4.avi` is missing and page 0x24
    comes;
  - a shot at 4 s is frame 49 (mean difference 1.9 at 1280 × 960 after averaging 2 × 2);
  - the recorded mix has the logos' sound and silence on the language page.
- **The trailer** (`--menu-page 0x2a --slot 0` with all bonus bytes, `--press 1:down,1.5:enter,1.7:enter`):
  - `10.avi` plays; a shot at 5 s is frame 37 (difference 1.0; the video fades in from black);
  - an Enter 0.3 s after the open is ignored (60 frames);
  - an Enter at 8 s skips it: page 0x2a's enter again, `MSTOP 0` before and `MPLAY 0 1` after.
- **Unchanged:** menucmp 0x24 10 / 10, 0x01, 0x2a 52 / 52.

## 6. Open

- **The pause** differs on purpose. The original's loop waits while its window is not in the foreground (`WaitMessage`), but
  DirectShow plays on, so after a long pause the video is over. Since step 206 the recomp's stands still instead and goes
  on where it was (`video_pause`).
- **What the original shows between the open and Run** (one frame), and the 0.2–0.4 s it takes past each video's
  length (the graph's start-up and `EC_COMPLETE`'s delivery). The recomp ends at the exact length.
- **The input object `[0x559fbc]`'s slot 0:** which keys or buttons set it (the recomp takes any key).
- **Step 2** (key 0xb after `App+0xfc` frames, with the renderer's `0x41a440` and `0x40adf0`): nothing sets
  `App+0xf0` = 2 in this build.
