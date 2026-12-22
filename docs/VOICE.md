# The voice lines and their subtitle box

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers the controller at `App+0x132c`
(`0x4718b0` .. `0x471ec0`): how Strawberry.exe plays a voice line, times its subtitle box and makes the speaker talk
while the line plays. The port is in `src/voice.c` (`--view`). It covers the clock, the states, the lengths and the
talking. The box itself (its clouds and text) is drawn by `src/text.c`, documented in [TEXT.md](TEXT.md). The line
itself plays on the voice stream since 2026-12-06 ([SOUND.md](SOUND.md) §8). Checked against the original with
`tools/voicecmp.py` (§5). Written for ROADMAP Phase 5 (2026-12-05).

## 1. The fields

| Offset | Meaning |
|---|---|
| `+0x00` | the state: 0 idle, 1 the box comes up, 2 shown, 3 a pause before it goes, 5 it goes down, 4 a pause before the next line's text |
| `+0x08` | the state's clock |
| `+0x0c` | a line is queued on the stream and is not playing yet |
| `+0x0d` | the line is playing |
| `+0x10` | `m_fTimeSynchroStream`: the seconds since the line started playing |
| `+0x14` | the line's length in this language + 0.5 s |
| `+0x18` .. `+0x20` | the box's three text ids (the first is the line's id) |
| `+0x24` | the VM variable that ends the line when it is not 0; −1 = none |
| `+0x28` | −1: the argument `0x49b430` places the box with |

The constructor sets everything to 0. The state starts at 0.

## 2. The table `0x4cfed8`

The table has 60 lines of 32 bytes each and ends at id −1. Each line holds its id (also the first text id of its
subtitle), its track on the stream (`0x42d8d0`) and six lengths in seconds from `+8`: FRA, ENG, two unused columns
(2.0), DAN, NOR. The lookup (`0x471c30`, and inline in `0x471c80`) reads the column `App+0x18c` (docs/SETUP.md),
with languages 2 and 3 mapped to columns 4 and 5. On level index 0 (Level_01) line `0x200d4` is not found
(`0x471cf3`), so it is not played there.

The viewer takes the language from `--lang eng|fra|dan|nor` (default ENG, the constructor's) and the level index
from the level table `0x4c585c` (VM.md 9.1).

## 3. The calls

- **Start `0x471c80`** (message 1061 [line, text 2, text 3, var] from the App `0x44b275`; also types 321 and 111,
  and type 340's `0x4643b0` / `0x4649e0`, [COLLECT.md](COLLECT.md) §9): stores the three text ids and the variable. If the line is in the table, any line
  still playing is stopped (`0x42da50(0)`), the new one is queued (`0x42d8d0`) with volume 0.5 over 0.5 s
  (`0x42da00`), `+0xc` is set, `+0xd` and the clock are cleared, and `+0x14` = length + 0.5. If nothing is queued
  or playing, the speaker is reset. From states 2, 3 or 4 the controller goes to state 4: from 2 the box hides
  (`0x4723d0`) and the next text waits 0.5 s; from 3 or 4 it keeps the remaining wait. From any other state it goes
  to 1 with the clock at 0.
- **Length `0x471bc0`** (message 1064 [line, var], `0x44b252`, answered at once): sets var = 0, then for a line in
  the table returns length + 1.5 s (`0x4bbdec`) and sets var = that × 100, truncated (`_ftol`). The scripts wait on
  it.
- **Text `0x471de0`**: sets the box's text (`0x472ab0(222, 345)`, then `0x471fc0(1, 3, the three ids, 0, red
  0xffff0000, pink 0xffff66cc, −1)`). A queued line starts playing here (`0x42d910`, which zeroes the clock):
  `+0xc` is cleared, `+0xd` is set, and the speaker talks.
- **End `0x471e60`**: only in state 2. It goes to state 3 with 0.5 s, hides the box, and a playing line gets volume
  1 (`0x42da50(1.0)`, `0x42da00(1.0, 0.5)`), stops talking and clears `+0xd`.

The speaker is the dialogue holder `[0x558638]` (docs/DIALOG.md): "talk" is `0x45cdb0`, "reset" is `0x45cd60`,
on its current card's face. With no holder the controller skips the call (`0x4718e4`).

## 4. The tick `0x4718b0`

The tick is called from `0x44cac0` at the end of Game::Frame (`0x4032f6`), after the objects and the dialogue
holder. First, while no line is queued or playing, it resets the speaker's face, every frame. Then, by state:

| State | What it does |
|---|---|
| 0 | the clock runs on; the box is not placed |
| 1 | the box comes up from y = 490 (`0x4beafc`) to 310 over 1 s, or 0.5 s when no line is on the stream (`0x4bb250`, `0x4bbd50`); then state 2 and the text (§3) |
| 2 | the clock runs; the speaker stops talking 0.5 s before `+0x14` (the face reset once, as it crosses), and at `+0x14` the line stops playing. The box stays until the script's variable `+0x24` is not 0, which calls the end (§3) |
| 3 | 0.5 s, then state 5 |
| 4 | 0.5 s, then state 2 and the next text |
| 5 | the box goes down over 0.5 s, then state 0 |

The box is placed at (190, y, 0) on the 640 × 480 screen through `0x49b430` (the clouds, TEXT.md §5), with the text
at x + 32, y + 35 (`0x472ad0(1.0)`, `0x472ab0`).

So a friend talks for as long as her line lasts, less half a second. The script holds the box up after that
until it sets the variable.

## 5. Checks

`python tools/voicecmp.py LEVEL` runs the original under `tools/vmtrace.py` with breakpoints on the start, the
length, the text, the end, and the holder's talk and reset when called from the controller. It runs
`StrawberryRE.exe --view LEVEL --time S --anim-log FILE` and compares the lines. Runs of resets on consecutive frames
are folded into one VIDLE.

Results (2026-12-05, ENG, 25 s each):

| level | events orig / viewer / same | viewer vs original |
|---|---|---|
| Garden | 9 / 9 / 9 | −0.09 .. −0.13 s |
| Level_01 | 9 / 9 / 9 | −0.10 .. +0.01 s |
| Level_02 | 8 / 8 / 8 | −0.10 .. +0.01 s |
| Level_03 | 8 / 8 / 8 | −0.52 .. +0.01 s |

- Every start, length, text, end, talk and idle reset is the same as the original's, in the same order and with the
  same lines and variables. Within a line the gaps are the original's to 0.01 s: the text 1 s after the start (0.5 s
  on Garden's second line and on Level_01, where nothing is playing), the face reset 0.5 s before the line's length,
  and the end when the script sets the variable.
- The viewer is about 0.1 s ahead, as in the other comparisons (the original's long first frames). On Level_03 the
  whole sequence comes 0.51 s early because the script reaches its message 1064 sooner, not because of the
  controller. The gaps inside it are the same.
- Level_01 has no VTALK: its three lines (`0x2009d`, `0x200a0`, `0x200a7`) are not in the table. They are subtitles
  with no voice, so the box comes up in 0.5 s and the speaker stays reset.

**Message 1062** (`0x44b2b7` → `0x471ec0`; `voice_reset`, step 201), which the cutscenes of Level_07, MG_01, 02, 05 and 06 send
0.4 s after they are skipped (MG_05 0.2 s): the box is gone at once (`0x471f40`), the state 0, and a playing line stops as
at its end. `--anim-log`: `VCLEAR t state`.

## 6. Not ported

Nothing known. The box's clouds, text and portrait (`+0x28`, message 1063) are drawn by `src/text.c` ([TEXT.md](TEXT.md)
§5). The other callers of the start are all ported: type 111's since step 145 ([COLLECT.md](COLLECT.md) §7), type 321's
since step 157 ([SPLATBIRD.md](SPLATBIRD.md)), type 340's `0x4643b0` / `0x4649e0` since step 179 (COLLECT.md §9).
