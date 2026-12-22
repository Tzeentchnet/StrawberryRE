# The sound

Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007). This page covers how Strawberry.exe plays its sound:

- the sound manager `[0x50ba54]` (ctor `0x42ad60`, `App+0x54`): its voices, its two WAV streams (the music and the
  voice lines) and their volume ramps;
- the game's sound events (the queue `[0x54515c]` and the table `0x4ce408`);
- the play helpers `0x45eec0` .. `0x45efc0`;
- the scripts' messages 1120 .. 1122 (the ambience) and 1701 .. 1756;
- App's music director `App+0x5c`;
- who calls them: the menus, the animation events, the pickups, the voice controller, App's level changes and the
  pause.

The port is `src/sound.c`, on a small mixer of its own (`src/audio.c`, WASAPI). `--view` plays it. It is checked
against the original with `tools/soundcmp.py` (§10). Written for ROADMAP Phase 6 (2026-12-06).

## 1. The manager

The ctor `0x42ad60` builds the manager and stores it in `[0x50ba54]` and `App+0x54`. Its init `0x42b120(0x100)`
makes a pool of 256 voices of 0x108 bytes each and 24 channel records of 0x44 bytes (the low layer `0x42ee50`: the
DirectSound buffers). The fields used here:

| Offset | Meaning |
|---|---|
| `+0x04` | the frame runs (set to 1 by `0x401d60(1)`) |
| `+0x08` | the group heard: 0 the game's, 1 the menus' (§1.2) |
| `+0x38` | the voices' clock, `+= dt` each frame |
| `+0x49` | 0: the DirectSound 3D path (§1.3) |
| `+0xb0`, `+0xb4` | voices on, streams on |
| `+0xc0` / `+0xd8` | the sound effects' volume, as an int 0..100 and as a float 0..1 (`0x42ce70`) |
| `+0xc4` / `+0xdc` | the music's (`0x42ce90`) |
| `+0xc8` / `+0xe0` | the voice lines' (`0x42cf10`): min(100, music × 1.2), from `0x403a80`, the options `0x478cef` and a slot's load |
| `+0xe8` | the voice stream's queued track |
| `+0xec`, `+0xf0` | the file table `0x4c3478` and its count (93, `[0x4c3a48]`) |
| `+0xf4` .. `+0x120` | the music stream (§2) |
| `+0x124` .. `+0x150` | the voice stream (§2) |

The volumes come from `general.cfg` at the boot. The file is read to `0x4d53e8` after its 4-byte version, so the
sound effects' volume `[0x4d5468]` is the file's `+0x84` (30 on a fresh install) and the music's `[0x4d546c]` is
`+0x88` (80). A save slot carries its own pair (MENU.md §10).

**The frame.** `0x402b50` (from Game::Frame, and from the menus through `0x402fd0`) runs four steps in order:

1. the music director `0x456c30` (§5);
2. the listener `0x42de70` / `0x42de50` from the camera;
3. the event queue `0x456300` (§3), skipped while `App+0x190` bit 8 is set (a paused game);
4. the manager's frame `0x42b380(dt)` with the timer's dt.

`0x42b380` runs only when `+4` is set and `+0xc ≠ −1`. It updates the voices (`0x42b3d0` → `0x42b430` per voice),
then the streams (`0x42d110`, `0x42d750`), adds dt to the clock, and runs the low layer `0x42ec50`.

### 1.1 A voice

| Offset | Meaning |
|---|---|
| `+0x00` | flags: 1 one shot, 2 loops, 4 2D, 8 3D |
| `+0x04` | started |
| `+0x18` | the sample |
| `+0x2c` | the group (§1.2) |
| `+0x30` | the clock at the submit |
| `+0x34` | the sample's length in seconds, the pitch included |
| `+0x38` | how long it plays: the loop time, or the length of a one shot |
| `+0x50` | the pitch ratio; `0x42e090` (the manager's slot 0x2c, MINIGAME.md §1.2) sets it on a playing voice |
| `+0x58` | a delay before it starts |
| `+0x5c` | the frequency, which `0x42ba60` → `0x42ef10` gives the channel every frame (the rate when it is 0 or above 8 × the rate) |
| `+0x60` | a length to fit the sample into (the pitch from it) |
| `+0x64` | the position (3D) |
| `+0x7c`, `+0x80`, `+0x84` | the min distance, the max distance, the distance it is heard to |
| `+0x88` + 32 × listener | per listener: the 3D weight, `+0x8c` the volume, `+0x90` a pan, `+0x94` fade × volume, `+0x98` the attenuation, `+0x9c` the pan |

**The submit** `0x42dd00(sample)`:

1. length = frames / rate;
2. with `+0x60` set: pitch = length / `+0x60`;
3. frequency = `fistp(rate × pitch)`; length /= pitch;
4. no flag 8 → flag 4 (2D);
5. not a loop → flag 1, and its play length = its length when it was 0.

**The end.** A loop of play length 0 never ends. Any other voice ends once delay + start + play length ≤ the clock,
then fades out over 1/60 s.

**The channels.** A voice gets one of the 24 channels while one is free (`0x42c480`). Its channel fades in and out
over 1/60 s (`0x3c888889`). It is muted (with the same fade) when it is past `+0x84` from the listener, or when its
group is not the manager's `+8`.

### 1.2 The groups

The menus' sounds have group 1 (`0x45eec0`), all others group 0. `0x401d60(mode)` sets the manager's `+8` and so
silences the other group:

- `0x401d60(1)`, to the game: `+8` = 0, `+4` = 1;
- `0x401d60(0)`, to the front end or a paused game: `+8` = 1, the voice stream paused (`0x42d610(0)`), the music's
  multiplier back to 1 over 0.5 s (`0x42da00(1.0, 0.5)`).

App::Frame `0x40222b` resumes the voice stream (`0x42d6b0(0)`) on the first game frame after a pause.

### 1.3 The volume and the 3D

The final gain of a voice is volume × fade × the sound effects' volume. The DirectSound attenuation is `2000 ×
log10(v)` hundredths of a dB (`0x430970`), so the gain is linear in v. The pan curve: v ≥ 0 → `10000 + 2000 ×
log10(100v / 100)`.

A 3D voice goes through DirectSound 3D:

- min = `+0x7c` × 0.01 and max = `+0x80` × 0.01 (the buffer's struct: `+0xc` max, `+0x10` min);
- the position relative to the camera, mirrored in x (the handedness);
- rolloff 1: gain = min / clamp(distance, min, max).

## 2. The streams

The music and the voice lines are WAV files read from the disk by the sound thread (`0x42f450`, NWaveIO's mmio
reader `0x431700`). The file table `0x4c3478` has 93 entries:

- 0 the title (`MUSIC\TITLE<LANG>.WAV`);
- 1..20 the music (DF01..04, DL01..04, JINGLE01..03, MG, RACE, SL01..03, BONUS, UC_01..03);
- 21..92 the voice lines (`VOICES\<LANG>\..`; 54 and 92 are `VOICES\FREE.WAV`).

The language folder is Eng, Fra, Dan or Nor; `0x403a80` and `0x408000` write it into the strings. All the files are
16-bit stereo 22050 Hz PCM.

| Music | Voice | Meaning |
|---|---|---|
| `+0xf4` | `+0x124` | the handle |
| `+0x120` | `+0x150` | flags: 1 playing, 2 paused (the voice: or queued), 4 stopping, 8 the pause's wait |
| `+0x110` | `+0x140` | the volume now |
| `+0x108` | `+0x138` | the volume (the manager's, each frame) |
| `+0x10c` | `+0x13c` | the target |
| `+0x11c` | `+0x14c` | the multiplier |
| `+0x114`, `+0x118` | `+0x144`, `+0x148` | the ramp's start and length |
| `+0xf8`, `+0xfc` | `+0x128`, `+0x12c` | the fade-out's length and clock |
| `+0x100`, `+0x104` | | the pause's |

**The ramp** `0x42d7c0` runs per stream on the clock `[0x50d174]`:

1. unless the stream is stopping (flag 4): target = multiplier × volume;
2. k = (now − start) / length, clamped to 0..1 (NaN → 0);
3. volume now = (1 − k) × volume now + k × target.

**The music calls:**

- **`0x42d300(i, loop)`, play.** Stops a playing stream at once. Then volume = target = the music's, ramp length 1,
  the ramp from now. Opens entry i (flags 2 | loop), sets flag 1, clears 2 and 4. A music volume of 0 pauses it at
  once.
- **`0x42d420(t)`, stop.** t = 0 on a playing stream stops it now (volume 0, flags 1 and 2 cleared). Otherwise flag
  4, a fade-out over t: target 0, ramp length t.
- **`0x42d4d0(t)`, pause.** t = 0 pauses at once (flag 2). Otherwise flags 8 | 2 with a ramp to 0. The frame pauses
  the stream once its clock reaches 1.0, whatever t is: it compares with 1.0, not t.
- **`0x42d570(t)`, resume.** Resumes at once and clears flag 2. With t ≠ 0: flag 8 and a ramp from 0 to the volume
  over t.
- **`0x42da00(m, t)`, the multiplier.** m, ramped over t: 0.5 while a voice line plays, back to 1 after.

**The voice calls:**

- **`0x42d8d0(i, 0)`, queue.** `+0xe8` = i, the line stopped (`0x42da50(0)`), flag 2 set and flag 1 cleared.
- **`0x42d910(&clock, 0)`, play.** Returns when flag 1 is already set. Otherwise clears flag 4, ramp length 0.1,
  volume = target = the voice volume, opens `+0xe8`, sets flag 1 and clears 2, and zeroes the caller's clock.
- **`0x42da50(t)`, stop.** Stops at once, or fades out over t.
- **`0x42d610(0)` / `0x42d6b0(0)`, pause / resume.**

**The stream frame** `0x42d110` runs inside `0x42b380` with the timer's dt:

1. the music's fade-out clock: at its length the stream stops (flags 1, 2 and 4 cleared);
2. the pause clock, up to 1.0;
3. the voice's fade-out: at its length it stops (flags 1 and 4 cleared).

Then `0x42d750` copies the manager's volumes into the streams, runs the ramps and sets each device volume.

## 3. The sound events

`0x456200(id, obj)` queues event id for object obj (0: 2D) on `[0x54515c]`. At most 0x20 are pending, and 0x20 play.
The table `0x4ce408` has 115 entries of 28 bytes (`0x45eea0`):

| Field | Meaning |
|---|---|
| sample | a common bank sound |
| volume | in % |
| pitch | negative: a length to fit (`+0x60`) |
| loop time | 0 a one shot; the loops have 99999 s or more |
| next | the event that follows (−1 none) |
| delay | the wait before the next one (negative: the voice's length) |
| range r | min r × 100, max r × 300, heard to (r + 1) × 300 |

`0x456300(dt)`, each frame: the pending events become active. An active event without a voice gets one:

- a loop time above 0 → the loop flag and its length;
- the pitch, or the length to fit;
- with an object: 3D at obj `+0xc` (copied, `0x42dca0`);
- volume × 0.01, then the submit.

Then its clock runs. A one shot with no next is removed. One with a next moves on to it once the delay has passed.

`0x456240(id, obj)` stops the matching active events (their voices, `0x42cb70(v, 0)`) and drops the matching pending
ones.

Who queues what (77 calls; those the port makes):

| Caller | Event |
|---|---|
| a seed taken `0x4654cc` (COLLECT.md §2) | 0x20 + the step, 2D |
| an energy pickup `0x4660a1` (COLLECT.md §4) | 5, 2D |
| page 0x21's tally `0x477e07` | event 0x20 + its step's sample, played as a menu sound (§6) |
| an NPC's step `0x462470` ([NPC.md](NPC.md) §5.1) | 0x34, the loop, once; stopped (`0x456240`) by its slot 18 `0x4626b0` when it leaves the frame's list |
| its chatter `0x4630b0` | 53..56 (birds) or 57..59 (bats), 3D at the NPC, in bursts |

The others (the player's moves, the tools, the mini-games, type 320's use of `0x4630b0`) wait on their
classes (§11); type 321's (its bird's calls, 0x34 and 0xa, and its blots' 0x61..0x63) is ported since step 157
([SPLATBIRD.md](SPLATBIRD.md)).

## 4. The play helpers and the animation events

`0x45f000(sample, obj, min, volume, pitch, loop time, group, pos)`:

- the sample's id is bank << 24 | type << 16 | n (`0x4282c0`): common sound n = n, a level sound = `0x0100nnnn`;
- no obj and no pos: 2D;
- otherwise 3D at pos, or at obj `+0xc`: min, max = 3 × min, heard to 5 × min (`0x4bb288`, `0x4bbdd4`);
- a negative pitch is a length to fit;
- a loop time ≠ 0 loops; one ≠ −1 is the loop's length.

The helpers all return 0 unless `[0x534cf0]+0x3e4` (the manager) is set:

| Helper | Call |
|---|---|
| `0x45eec0(s, v, p)` | 2D, group 1: the menus |
| `0x45ef00(s, v, p)` | 2D, group 0 |
| `0x45ef40(s, v, p, loop)` | 2D, group 0, looping |
| `0x45ef80(s, obj, min, v, p, pos)` | 3D |
| `0x45efc0(s, obj, min, v, p, loop, group)` | 3D at obj `+0xc`: type 301's buzz (event 0xb, looping; [TOOLS.md](TOOLS.md) §10.8), its volume set each tick through the manager's slot 0x28 `0x42e870` |

**The animation events** (the CSTM window, FORMAT_ANI.md §2.4; FACE.md §6). The records are int and float words:

- the player's `0x454be0`:
  - type 0 `{sound, volume, ., ., pitch, .}`: `0x45ef00(sound, volume, pitch)`;
  - type 1, a footstep `{a, b, volume, pitch, .}`: `0x45ef00(a + rand() % (b − a + 1), volume, pitch)`, unless a
    type-310 lock is active;
  - type 6 is not a sound (`0x48c180`);
- the characters' `0x44a9b0` (types 100..102):
  - type 0: `0x45ef80(sound, the character, min = +0x14, volume, pitch)`;
  - type 1: `0x45ef80(a + rand() % (b − a + 1), the character, min = +0x10, volume = +8, pitch = +0xc)`.

## 5. App's music director `App+0x5c`

`{mode, t}`. `0x456ce0(m)`: a different mode is kept. When t ≤ 0, t = 0.5 and the music fades out over 0.3 s. The
tick `0x456c30` runs t down with the game's dt `[0x55a110]` (0 while paused). When t crosses 0 it plays:

| Mode | Music |
|---|---|
| 1 | the level's, by `App+0xe4` through `0x407e70` |
| 2 | 17, Bonus |
| 3, 4, 5 | 9, 10, 11 (the jingles) |

`0x407e70`'s levels, `App+0xe4` → file:

| `App+0xe4` | Level | File |
|---|---|---|
| 0 | Level_01 | 14 |
| 1 | MG_01 | 13 |
| 2 | Level_02 | 5 |
| 3 | MG_02 | 12 |
| 4 | Level_03 | 6 |
| 5 | MG_03 | 13 |
| 6 | Level_04 | 1 |
| 7 | Level_05 | 2 |
| 8 | MG_04 | 12 |
| 9 | Level_06 | 3 |
| 10 | MG_05 | 13 |
| 11 | Level_07 | 7 |
| 12 | MG_06 | 13 |
| 13 | Level_08 | 15 |
| 14 | Garden | 0 |
| 15 | LvlMenu (the language page) | none |
| 16 | LvlMenu | 0 |

LoadLevel resets the director (`0x40697f`) and calls `0x456ce0(1)`. **When the music starts** (traced 2026-12-09:
`0x456c30` with `App+0x5c`, `[0x55a110]` and the VM's time, `0x456ce0`, `0x42d300`): the game's dt is 0 while
page 0x20 is up, so the 0.5 s count from the first frame that ticks the VM. On the Garden, MG_01 and MG_06 that
frame is the load's 0.1 s; on the other levels it is the machine's (0.007 s), while the VM's time is already 10
(VM.md §5). MG_01's music starts at 0.50 s of the VM's time, Level_01's at 0.59 s and Level_07's at 0.60 s. The
viewer ran the director in its ticks 1..9 and started them all at 0.51 s; it now gives the first frame's sound
step its dt once, after the tick at 0 (`script_run`): MG_01 0.50 s, Level_01 0.59 s, Level_07 0.59 s. Since the
second frame runs between the ticks at 0 and 10 (2026-12-10, VM.md §5) and counts its dt, a tick earlier: MG_01 0.49 s,
Level_01 and Level_07 0.58 s.

**The sound step's time** (traced 2026-12-10 with `tools/frametrace.py`'s `DIR` and `MPLAY` lines: `0x456c30`'s
`App+0x60` and `[0x55a110]`, the VM's time, per frame). Game::Frame runs `0x402b50` last (`0x4032fd`), after its
VMFrame (`0x403223`) ticked and set the next tick's time and after `0x487a70` set the game's dt: the director's frame
after `TICK 57` runs at 58. It counts the frame's own dt: on MG_01 the load frame's 0.1 s (at 10), then every
frame's; under page 0x20 the page's frames' 0 and the closing frame's dt (Level_01 0.0069 s, Level_07 0.0068 s, at
10), which the clock does not take. It reaches 0 at MG_01's clock 0.5026 (at 50), Level_01's 0.5988 (59) and
Level_07's 0.6002 (60), so what the sound step plays (the music, the queued events' `SPLAY`: queued at 224, played at
225) carries the next tick's time. The viewer's director had the original's count (float32: 41 frames of 0.01 s
after MG_01's 0.1, 50 after Level_01's closing 0.01) but logged its frame's own time. It now runs the step with the
time of its next tick (`vm_next_tick`; the second frame's 10, or its jump with `--vm-gaps` when the VM ticked once
at 10), and the drain after a tick with that time in the sound's log (the VM's own time in the drain stays the tick's:
set to the next one, camcmp Level_01's eye median went 0.053 → 0.283). MG_01 0.50 s, Level_01 0.59 s, Level_07 0.59 s
(the original's frames of 0.006 to 0.010 s put its crossing just past 0.60, where 0.01 s frames sit on it).

**The music's stall.** The frame that starts the music is long in the original: 0.065 to 0.11 s on Level_07 over
ten traced runs, 0.064 s on MG_02 and 0.067 s on Level_08 (timed per call of App::Frame and Game::Frame: all of it in
`0x456c30`, the stream's start; no `CreateFileA` is seen, the WAV opens through `mmio`). The next frame's dt takes
it, so the VM's next tick jumps (Level_07: 59 → 66, or 60 → 70), and a thread waiting for a time in between wakes
late. Level_07's NPC 1110 waits for 60 (302 sub-ids 42 [2000] and 45): it starts 0.06 to 0.10 s late in the
original, which `tools/npccmp.py` shows as the viewer that far ahead (NPC.md §7). The viewer has no stall of its own:
the compare tools' `--stalls` replay a run's long frames (`--vm-gaps`, VM.md §5). The title (`0x42d300(0, 1)`) plays at the
trailer's end (`0x40206d`, `0x402175`: App::BootStep's paths for videos 10 and 20 only, VIDEO.md §3). After the logos
App::BootStep goes to the language page by `0x40210a`, which plays nothing: the language page is silent (live, 55 s
from the start with no `0x42d300`). The other callers of `0x456ce0`: the player
(modes 1 and 2), `0x4646e1` (1), `0x464aab` (3).

## 6. The menus

All the menu sounds are `0x45eec0(s, 0.5, 1)`, in group 1:

| Sound | Where |
|---|---|
| 0x41 | up `0x44e7f0` and down `0x44e860`: once for each item passed, labels included; the slot grid's moves `0x482de0` / `0x482ef0` whether or not the cursor moved; page 0x20's slide `0x476af0` / `0x476b20`; the level select's difficulty `0x4752c0` / `0x4752f0` when it changed |
| 0x42 | right `0x44e8f0` / left `0x44e9b0`: a slider that moved or a toggle |
| 0x3f | confirm `0x44eab0` on a selectable item (pages 1 and 2 through `0x475f70` / `0x478b20`); the slot grid's `0x482d80`; page 0x21's `0x477aa0` |
| 0x43 | confirm on a locked 0x400 item; page 0x20's locked friend `0x476b50`; the level select's refusal `0x475320`; the music page's padlock `0x474810` |
| 0x40 | back `0x44ea60` when the page's flags (vtable `+0x2c`) have bit 2; page 0x21's back `0x477ac0` |

The language page's moves and confirm make no sound.

Other menu sounds:

- the bonus key sequence `0x404260`: `0x45eec0(0x6e, 1, 1)`;
- the music page (`0x474810`): the item's string `0x202e8` plays file 0x12, `0x202e9` plays 0x13 (`0x42d300(i, 1)`).
  Its back (`0x4748b0`) plays the title again after one;
- page 0x21's tally (`0x477d30`), at each burst: event 0x20 + step's sample (the queue's vtable `+0`). The step goes up
  (back to 0 at 7) when the last burst was less than 1 s ago, else it is 0.

## 7. The scripts

The ambience `[0x558600]` (ctor `0x45b970`, deleted at the unload) is ticked by Game::Frame (`0x40318b` →
`0x45b9d0`) with the game's dt. Its fields:

- `+0x300` the count of entries, at most 0x20 of 0x18 bytes: sample, lo, hi, the clock, the volume;
- `+0x304` the loop's voice;
- `+0x308` the gain (1);
- `+0x30c`, `+0x310` the loop's sample and volume.

| Message | Handler | Meaning |
|---|---|---|
| 1120 [sample, lo, hi, vol] | `0x44b31a` → `0x45ba60` | a sound played every lo..hi s (all x / 100); the first wait is 1 + rand01 × (hi − 1) |
| 1121 [sample, vol] | `0x44b361` → `0x45bae0` | the loop: the last one stopped, this one played with `0x45ef40(s, vol × gain, 1, −1)` |
| 1122 [v] | `0x44b3a3` → `0x45bb50` | the gain = v / 100; v ≤ 0 stops the loop, otherwise it is played again at the new gain (the old voice is not stopped) |
| 1130 [sample, k] | `0x44b38a` → `0x4711d0` | the table `0x559df4` (20 entries, all −1 at the load: `0x4711b0` from `0x406a20`) gets sample k; `0x4711e0(k)` reads it. MG_05 sets 0..14, MG_01 and MG_06 15..18, Level_02 5..9, MG_02 19 (all level sounds, `0x01000000` + n). The ride's samples, [MINIGAME.md](MINIGAME.md) §1.5 |

The tick: each entry's clock -= dt. At 0 or below the clock += rand01 × (hi − lo) + lo and `0x45ef00(sample,
vol × gain, 1)` plays. rand01 is `0x41fff0`, rand() / 32767 (x87). The ambience draws `rand()`, so it moves every
later `rand()` of the level.

The voices of the scripts (`0x42a750`; a voice is kept in a VM variable, in the original its address):

| Message | Meaning |
|---|---|
| 1701 [var] | SENDNOW: a voice into var (`0x4493e0`) |
| 1702 [h, x] | `+0x4c` |
| 1703 [h, mask, v] | listener 0's volume v / 100 when mask is 0 or has bit 0 |
| 1704 [h, mask, %] | `+0x90` |
| 1705 [h, mask, w] | `+0x88` |
| 1706 [h, p] | the pitch p / 100 |
| 1707 [h, t] | the length to fit t / 100 |
| 1708 [h, t] | the loop time t / 100 |
| 1709, 1710 [h, t] | `+0x54`, the delay `+0x58` |
| 1712, 1713, 1714 [h, d] | min, max, heard to |
| 1715 [h] | loops |
| 1717 [h, inst] | 3D at the instance's `+0xc` (copied), `+0x4c` = 0xff ("Call Tridi on an already Played sound!"); the port reads the object's base (`obj_at`): before step 149 it read the placed rows, (0, 0, 0) for a plain instance, so Level_01's eight river loops (level sample 6 at instances 1813..1820, min 1000 or 800, max 2000, heard to 3000) played in phase from one point, about eight times as loud |
| 1718 [h, g] | the group |
| 1750 [h, sample] | played ("Problem during PlaySound! Impossible to validate sound.") |
| 1751 [h] | stopped |
| 1755 [i, loop] | the music, `0x42d300(i, loop == 1)` |
| 1756 [n] | the music's fade-out over n / 100 s |

The scripts use 1701 (266 times), 1703, 1706, 1712..1715, 1717 and 1750 (266).

A cut-scene's own voice line (`0x44aab0`):

- **1195 [track]:** the VM's `+0x11` = 1, the line stopped, the track queued (`0x42d8d0(track, 0)`);
- **1196:** `+0x11` = 0, the line played (`0x42d910(0, 0)`), the music at half (`0x42da00(0.5, 0.5)`);
- **1197 [n]:** `+0x11` = 0, the line stopped over n / 100 s, the music back to 1.

`0x44b760` (called from `0x44b717` and `0x44bbac`) stops a line left from 1195 or from the voice controller, and
puts the music back to 1. Not ported.

## 8. The voice lines' controller

The controller `App+0x132c` (VOICE.md) drives the voice stream:

- the start `0x471c80`: the line stopped (`0x42da50(0)`), its track queued (`0x42d8d0`), the music at half
  (`0x42da00(0.5, 0.5)`);
- the box's text `0x471de0`: a queued line plays (`0x42d910(&clock, 0)`);
- the end `0x471e60`, and the tick when the line's time is up: the line out over 1 s (`0x42da50(1.0)`), the music
  back to 1 over 0.5 s;
- the reset `0x471ec0`: the same, when a line was playing.

## 9. App

| Function | Effect on the sound |
|---|---|
| `0x401d60(mode)` | §1.2 |
| RequestLevel `0x407910` | the music out over fade × 0.9 (`0x42d420`), the voice line stopped, the music's multiplier back to 1 |
| the unload `0x407650` | the queue deleted, every voice stopped (`0x42cdf0`), both streams stopped at once, one manager frame |
| the end of the game `0x407dd0` | like RequestLevel |
| the options and a slot's load | `0x42ce70(sfx)`, `0x42ce90(music)` (to 0 pauses the music, from 0 resumes it), `0x42cf10(min(100, music × 1.2))` |

## 10. The port

`src/sound.c` keeps the manager's logic:

- the 256 voices with their end, group and distance;
- the events and their chains;
- `0x45f000`;
- the scripts' messages;
- the ambience;
- both streams with their ramps, fade-outs and pauses;
- the director;
- the volumes.

It feeds `src/audio.c`, which mixes 40 channels of 16-bit PCM (24 for the voices, then the music and the voice line)
with linear interpolation. The output is WASAPI shared mode, float stereo 48 kHz, which Windows converts to the
device's format; the gains are ramped over one 40 ms buffer.

Where the port differs:

- The 24 DirectSound channels become gain envelopes. A muted voice keeps its channel and advances.
- The DirectSound 3D pan is approximated: the far side goes down to half by the angle. The distance law (min /
  clamp(d, min, max)) is DirectSound's.
- The streams are memory-mapped files, not read by a thread.

`--view` calls it from the places the original does:

- the start of a level: the banks (`StrawData\<level>\<level>.rck`, for the level sounds), the volumes, the
  director's reset and mode 1, the ambience's reset;
- each frame: `0x401d60`'s mode, the volumes, the listener at the camera, the manager's frame with the frame's dt;
- each 1/100 s tick (the VM's): the director, the event queue and the ambience with the game's dt;
- the level change: the unload.

`--view` options for the sound:

- `--mute`: the sound runs and logs without an output;
- `--sound-wav FILE`: the mix recorded as a float WAV;
- `--sound-log FILE`: the lines of `tools/soundcmp.py` in a windowed run (`--anim-log` has them too).

`python tools/soundcmp.py LEVEL [--seconds N]` runs the original under `tools/vmtrace.py`. It breaks on the music
stream's play, stop, pause, resume and multiplier, the voice stream's queue, play and stop, the submit `0x42dd00`
(with the sample id from the lookup `0x4282c0` before it, and who asked through `0x45f000`), the queue `0x456200`
and the stop `0x456240`. Each queue and stop line carries its object's slot (`+4 & 0xffffff`, −1 for none). The tool
compares those lines with the viewer's, slots included. It leaves the stops out of the comparison, because classes
not ported call `0x456240` every frame. `--objects` lists each object's events with the gaps between them, stops
included.

**Checked on Level_01 (30 s)**: 57 of 90 lines the same when first checked; 66 of 89 since the NPCs' sounds (the
slots compared; NPC.md §7):

- The level start's director fade, the script voices (1701 + 1750: eight 3D `0x01000006` at 0) and the cut-scene's
  voice line (1195 / 1196: VSTOP, VQUEUE 21, VSTOP, VPLAY 21, MDUCK 0.5) appear in the same order. The viewer is 0.10
  s ahead (the original's first frame takes 10 ticks). The level's music (`MPLAY 14 1`) comes at 0.51 s, against the
  original's 0.59 s.
- The ambience's ten sounds (1120 × 5 and the loop 1121) are the original's samples and volumes. Their times differ
  because the two sides draw `rand()` differently: the NPCs each steps (NPC.md §7), and the player's opening
  animation.
- The NPCs' sounds (events 52..59) are in since step 61. The original's first frame steps six NPCs that the viewer
  never steps (NPC.md §8), and the viewer steps others, so the ids differ. Missing: the player's type-0 sounds
  (`0x6c`, her animation differs).

**Other checks:**

- Each level runs 40 s with no sample or file missing, each with its music: Garden 0, Level_02 5, Level_03 6,
  Level_04 1, Level_05 2, Level_06 3, Level_07 7, Level_08 15, the mini-games 12 or 13.
- The menus give 0x3f, 0x41 and 0x40 where §6 says. A pause in a game pauses the voice line and mutes the game's
  sounds.
- A recording of Level_01 (`--sound-wav`) has the music ducked under the line, then up when it ends.
- Unchanged: facecmp Level_02, npccmp Level_07, voicecmp Level_02, menucmp 0x1d (158 / 158).

## 11. Not ported

- Her voice while she stands idle (`0x47d13d`: sound 0x6f when `rand() % 3` is 0). The port makes the draw, not the sound. All
  the other callers of `0x456200` are ported with their classes (checked against the disassembly 2026-12-21).
- The player's type-310 lock on footsteps (always off here).
- The director's other modes: the player's 1 / 2, `0x4646e1`, `0x464aab`.
- The stream's thread, the device lost, the DirectSound 3D doppler and cones.
- The listener's other three slots (split screen; never used).

## 12. Type 370, the sound emitters

Vtable `0x4bb298` (the base class's, but for slots 1, 4, 17 and 18), 0x188 bytes. Only Level_02's scripts make them:
15 instances, all of model 23. Model 23 has four nodes; mesh node 2 (N+8 = 2) flies a loop through its 15 s animation,
about 1,000 units a second. Each emitter is a looping sound that follows that node, plus a one-shot every 2 to 6 s.

- **The init, slot 1 `0x466130`.** After the base init `0x456800`:
  - `+0x16c` = 0, then the sample rand() % 2 + 5 of the 1130 table (`0x4711e0`);
  - `+0x170` = the object's `+0xc`;
  - `+0x16c` = `0x45efc0(sample, this, 500, 1, 1, -1, +0x170)`: the sample loops for good at `+0x170`, min distance
    500;
  - `+0x17c` = rand01 × 2 (`0x41fff0`, then `fadd st, st`).

  Two draws an object: 30 on the load of Level_02.
- **The tick, slot 4 `0x4661a0`.** The walk `0x402990`'s third loop (`0x402a5e`) runs slot 4 of each listed object
  whose cull passed (`+8` bit 0x80), but the players', after the slot-3 loop. Here:
  - `0x4353f0(+0x170, 2, 1)`: the object is posed by slot 3 when `+0x64` is not this frame's. Then `+0x170` = the
    posed translation of the first mesh node (S+0x30), else marker node (S+0x50), whose N+8 holds bit 2. With none it
    is kept (it answers −1).
  - The loop's voice `+0x16c` takes that position (its `+0x64`).
  - `+0x17c` −= the game's dt `[0x55a110]`. The walk runs before Game::Frame's `0x487a70` sets it, so this is the
    frame before's.
  - At 0 or below (`test ah, 0x41` against 0.0 `0x4bb23c`): `+0x17c` = rand01 × 4 (`0x4bbe24`) + 2 (`0x4bbdc0`), and
    the sample rand() % 3 + 7 plays once at `+0x170` (`0x45ef80(s, 0, 500, 1, 1, +0x170)`).
- **Slots 17 and 18** are the empty `0x42de10`. Nothing stops the loops: they play on when the object leaves the
  frame's list, until the level ends.

On Level_02 the samples are `0x01000007` and `0x01000008` for the loops, `0x01000009` .. `0x0100000b` for the
one-shots.

**The port.** `src/view.c`:

- `emit_make` (slot 1), from SetTypeInstance's 1200;
- `emit_tick` (slot 4), from `walk_slot4`, the walk's third loop, after `walk_pose`;
- `snd_set_pos` in `src/sound.c`, the voice's `+0x64`.

`--anim-log` gains these lines:

- EMIT (the make, with its sample, seed and clock; each one-shot);
- EMITF (each tick: seed, clock and position).

**Checked (step 135).**

- `out/b135/str.py` traces the original (the inits, the plays, the ticks and the node's point, the draws) on
  Level_02, with her set at 3 s on box 0x285's place. The emitters 0x12a and 0x12c then tick (1,896 ticks in 12 s).
  - The 15 inits: the same samples, clocks and stream as the port's.
  - `out/b135/ck.py` steps the trace's clocks in float32: 1,894 of 1,894 steps and the 5 fires.
- Under the original's frames (`--vm-frames`, the set-pos at 3.00), `out/b135/pair.py`: all 1,896 points are
  bit-exact. The clocks are equal up to the first fire. Both first one-shots fire in the original's frames (3.96 and
  4.67 s); their samples then differ only by the stream.
- In a free run from her start no emitter is seen in 60 s, in both: the original's census at 30 s has the inits'
  draws alone.
