# The EKO CODE script VM of Strawberry.exe

Phase 3 of the [ROADMAP](../ROADMAP.md). The level scripts (`StrawData/<level>/code`) are EKO CODE bytecode, the same
family as Woody Woodpecker's (2001). This document is the Strawberry diff against
[WoodyRE's docs/VM.md](https://github.com/jjmhalew/WoodyRE/blob/main/docs/VM.md) and `docs/MESSAGES.md`. All addresses
are `Strawberry.exe` (FR/Nordic disc). The names are in `tools/exelib.py` (`GAME_NAMES`).

**Result:** the C VM ([src/ekovm.c](../src/ekovm.c)) gives the same message stream as the original on **all 15
playable levels**. For a 120-second run of each, `tools/tracecmp.py` reports every init and tick identical, with the
engine → VM events and `rand()` seeds of the live trace fed back in (§10). `vmtrace.py --level NAME` reaches any level
by rewriting the game's own level request (§9.1).

## 1. The `code` file

The layout is the same as Woody's: little-endian uint32 words.

| words | content |
|---|---|
| 0–1 | `"EKO CODE"` |
| 2, 3 | `nobj`, object table offset (always 12); each entry is the object's start, relative to the code base |
| 4, 5 | `nvars`, `vars_off`: 8-byte entries (value, runtime pointer), then one watcher list `[count][obj…]` per variable |
| 6, 7 | `nvol`, `vol_off`: 16-byte entries, then one watcher list per volume |
| 8, 9 | `nstr`, `str_off`: `nstr` pointers (filled at load time, `0x447d75`), then the C strings, each padded with NULs to a word boundary; the loader (`0x447d8c`) skips the padding, so no string is empty (fixed in `ekodisasm.py` and `src/ekovm.c` on 2026-12-04: before, string *n* was the *n*-th NUL-separated piece, and Level_01's `str:6` printed as `''` instead of `Mocapdre.ani`) |
| 10, 11 | `ncol`, `col_off`: 12-byte entries, then one watcher list per collision |

- The code base is word `12 + nobj`, and the code runs up to `vars_off`.
- Word `col_off - 1` is `0xFADEFADE`.
- The last word is the **compiler version: 6 in all 16 files**. `VM::LoadCode` (`0x447b20`) compares it with the
  emulator's 6 ("Conflit: La version du compilateur est %d…"), so it is the same version as Woody's.
- Every object starts with a `JMP` over its init part. Init pass 1 runs the object with that `JMP` turned into `NOP`s
  (§5).

`python tools/ekodisasm.py game/StrawData out/ekoasm` disassembles all 16 files with **0 errors**. Keep the output
under `out/`, because it is game code. Besides decoding, the disassembler checks:

- the operand range of each opcode (volume, collision, string, variable and code-target indices);
- that every object starts with `JMP` and none overruns into the next;
- the `FADEFADE` marker;
- that the watcher lists end where the next table starts.

`--stats` counts opcodes and message ids over all files.

## 2. Runtime state

| address | meaning |
|---|---|
| `0x51f4d0` | opcode handler table, 65 slots (`VM::InitOpcodes` `0x4480f0`) |
| `0x51f5d4` | VM time, in 1/100 s (`clock × 100`, set by `Game::VMFrame` after each tick) |
| `0x51f5e8` | next object of init round 2 (`VM::InitNext`) |
| `0x51f600` | the loaded code file |
| `0x51f610` | per-object message mask (`MSGTEST`/`MSGCLEAR`, engine `0x4495a0`/`0x4495e0`) |
| `0x51f614` | per-object frame stamp (wake deduplication) |
| `0x51f618` | volume "changed" stamps; `0x51f61c`/`0x51f620` changed-volume list; `0x51f628`/`0x51f62c` changed-collision list |
| `0x51f640` | message queue: 1024 records of 48 bytes (`id`, `nargs`, 10 args); allocation `0x449880` ("Trop de mesages a l'init") |
| `0x4cb454` | frame counter: 1 at process start, +1 per tick, never reset by a level load |
| `0x4cb458`/`0x4cb45c` | the two wake lists, at most 1001 entries (`VM::Wake` `0x447850`) |
| `0x4cb5e4` | the SENDNOW callback, `0x4036f0` → `Game::RouteMessage` `0x401c40` (set by `VM::SetSendNow` `0x449820`) |
| `0x5304a0` | delay list, sorted by time (at most 1000, "MAX_DELAY") |
| `0x533b74` | DURING list (newest first) |
| `0x533b7c`/`0x533b80` | last player volume / collision |
| `0x52b670` | engine → VM callback table, 4 entries filled by `VM::InitCallbacks` `0x449a80` (ids 100–103, §7) |

Two globals are reachable with `PUSHGLOBAL`/`STOREGLOBAL`, and global 0 is `this`. Pass 1 zeroes them.

## 3. Opcodes

`VM::Step` (`0x4480b0`) bounds-checks the opcode with `cmp ecx, 0x41` and then calls `[opcode*4 + 0x51f4d0]`. Each
handler is `uint32 *handler(uint32 *pc)` and returns the next pc.

Differences from Woody:

- There are **65 slots** (Woody: 63). The new **op 64 is `SENDNOW`** (`0x448970`), placed right after `SEND`.
- Every handler up to `SEND` sits at Woody's address `+ 0x56d0`. Every handler after `SENDNOW` sits at `+ 0x5740`.
  The handler bodies are unchanged.
- Ops 2 (`END`), 47 and 63 use the default handler `0x4488b0`, which stops the run. Slot 63 is not a new opcode: it
  only fills the gap before `SENDNOW`, and it stops the run as Woody's bounds check does for 63. `SENDNOW` is the only
  new opcode.
- **21 opcodes are never used** by the 16 levels. Among them are `FOREACH`, `CUT`, `MSGTEST`, `VOL_PAIR` and
  `VOL_SEQ`. The C VM implements them anyway, from the handlers.

In the table, "uses" counts each opcode over all 16 `code` files (`ekodisasm.py --stats`).

| op | mnemonic | operands | handler | uses | meaning |
|---|---|---|---|---|---|
| 0 | NOP | 0 | `0x4488e0` | — |  |
| 1 | HANG | 0 | `0x4488d0` | — | returns the same pc (unused) |
| 2 | END | 0 | `0x4488b0` | 39330 | stop this run |
| 3 | PUSH | 1 | `0x448380` | 120410 | push immediate |
| 4 | PUSHSTR | 1 | `0x4483a0` | 129 | push string[n] |
| 5 | PUSHVAR | 1 | `0x4483d0` | 4986 | push var[n] |
| 6 | STOREVAR | 1 | `0x448400` | 4114 | var[n] = pop (wakes watchers) |
| 7 | ADD | 0 | `0x448430` | 100 |  |
| 8 | SUB | 0 | `0x448460` | 2 |  |
| 9 | MUL | 0 | `0x448490` | 1 |  |
| 10 | DIV | 0 | `0x4484c0` | 14 |  |
| 11 | NEG | 0 | `0x4484f0` | 993 |  |
| 12 | TOBOOL | 0 | `0x448510` | — | bpush(pop != 0) |
| 13 | EQ | 0 | `0x448550` | 2210 | bpush(a == b) |
| 14 | NE | 0 | `0x448590` | 18 |  |
| 15 | GT | 0 | `0x4485d0` | 30 |  |
| 16 | GE | 0 | `0x448610` | 13 |  |
| 17 | LT | 0 | `0x448650` | 9 |  |
| 18 | LE | 0 | `0x448690` | 4 |  |
| 19 | OR | 0 | `0x4486d0` | 26 | bool or |
| 20 | AND | 0 | `0x448720` | 1100 | bool and |
| 21 | NOT | 0 | `0x448770` | 200 | bool not |
| 22 | JMP | 1 | `0x4487c0` | 22454 | pc = base + n |
| 23 | JF | 1 | `0x448790` | 8622 | if !bpop: pc = base + n |
| 24 | DELAY | 2 | `0x4487e0` | 3119 | run base+b after a hundredths of a second |
| 25 | SKIP1 | 1 | `0x4488a0` | — | nop with one operand |
| 26 | DURING | 2 | `0x448850` | 294 | run base+b every tick for a hundredths of a second |
| 27 | PUSHTIME | 0 | `0x448880` | — | push the current time |
| 28 | SEND | 1 | `0x4488f0` | 32549 | pop n values; queue message {id=first, args=rest} |
| 29 | VOL_FLAG5 | 1 | `0x4489e0` | 85 | bpush(volume[n].flags bit 5) |
| 30 | VOL_STATE | 1 | `0x448aa0` | — | bpush(volume[n].flags == 0 \|\| flags & 9) |
| 31 | VOL_FLAG4 | 1 | `0x448c50` | 5678 |  |
| 32 | VOL_FLAG3 | 1 | `0x448c90` | 94 |  |
| 33 | VOL_COUNT | 1 | `0x448cd0` | — | push volume[n].count |
| 34 | FOREACH | 2 | `0x448d70` | — | for each actor in volume[a]: this = actor; run body; end at base+b |
| 35 | PUSHGLOBAL | 1 | `0x448d10` | 639 | push global[n] (0 = this) |
| 36 | STOREGLOBAL | 1 | `0x448d40` | 936 |  |
| 37 | VOL_HAS | 2 | `0x448a20` | 438 | bpush(actor b in volume[a], flags&4/0x24) |
| 38 | VOL_HASNOT | 2 | `0x448b00` | — | bpush(actor b not in volume[a]) |
| 39 | COL_FLAG5 | 1 | `0x448dd0` | 15 | collision[n] flags bit 5 |
| 40 | COL_FLAG4 | 1 | `0x448e50` | 37 |  |
| 41 | COL_FLAG6 | 1 | `0x448e10` | 6 |  |
| 42 | COL_FLAG3 | 1 | `0x448fe0` | — |  |
| 43 | JMPPOP | 0 | `0x449020` | 898 | pc = base + pop |
| 44 | VOL_SEQ | 2 | `0x449040` | — | bpush(volume[b].time - volume[a].time == 1) |
| 45 | VOL_ACTOR_F2 | 2 | `0x448b70` | 484 | bpush(actor b in volume[a] with flag 2) |
| 46 | VOL_ACTOR_F1 | 2 | `0x448be0` | 183 | bpush(actor b in volume[a] with flag 1) |
| 47 | INVALID | 0 | `0x4488b0` | — | default handler: stop |
| 48 | VOL_FLAG6 | 1 | `0x449140` | — |  |
| 49 | VOL_FLAG2 | 1 | `0x449180` | — |  |
| 50 | VOL_ALL_F1 | 1 | `0x4491c0` | — | bpush(all actors in volume[n] have flag 1) |
| 51 | COL_B3_BIT0 | 1 | `0x449210` | 122 |  |
| 52 | COL_B2_BIT0 | 1 | `0x449250` | — |  |
| 53 | COL_ALL_F4 | 1 | `0x449280` | — |  |
| 54 | COL_ACTOR_F2 | 2 | `0x448e90` | 268 |  |
| 55 | COL_ACTOR_F4 | 2 | `0x448f00` | 18 |  |
| 56 | COL_ACTOR_F1 | 2 | `0x448f70` | 36 |  |
| 57 | CUT | 1 | `0x4492d0` | — | keyword 'cut' (unimplemented): bpush(0) |
| 58 | MSGTEST | 1 | `0x449310` | — | bpush(pop & msgmask[obj n]) |
| 59 | MSGCLEAR | 1 | `0x449360` | 898 | msgmask[obj n] = 0 |
| 60 | VOL_PAIR | 3 | `0x4490a0` | — | bpush(actor c in volume[a] f1 and in volume[b] f4) |
| 61 | DELAYPOP | 1 | `0x448810` | 249 | run base+n after pop hundredths of a second |
| 62 | RANDOM | 0 | `0x449390` | 1 | push rand() % pop |
| 63 | INVALID63 | 0 | `0x4488b0` | — | default handler: stop |
| 64 | SENDNOW | 1 | `0x448970` | 434 | pop n values; hand message {id=first, args=rest} to the game at once (new in Strawberry) |

### SENDNOW

`SEND` pops *n* values and appends `{id = first, args = rest}` to the queue. `SENDNOW` pops the same record, builds it
on the stack and calls `[0x4cb5e4]` at once (`0x4036f0` → `Game::RouteMessage` `0x401c40`). So a SENDNOW message is
handled **inside** the script run, before the rest of the object continues. A SENDNOW in init pass 1 is delivered,
while the queued SENDs of pass 1 are thrown away. The scripts use it 434 times, for ids 9, 30, 110, 348, 482, 1064,
1082, 1100, 1175, 1181 and **1701** (266 of the 434).

## 4. Differences from Woody's runtime

| | Woody | Strawberry |
|---|---|---|
| opcodes | 63 (0..62; 63 or higher stops the run) | 65 slots; op 64 `SENDNOW` is new, slot 63 stops the run |
| message delivery | queue only | queue, plus `SENDNOW` straight to the router |
| init | two passes (`0x4427e0`): pass 1's messages are thrown away, only pass 2's are queued | the same two passes: pass 1 (`0x447e60`) clears the queue after each object, but its `SENDNOW` messages are delivered; then round 2 one object per call (`0x447fa0`), with the host draining the queue after each object |
| DURING list | new entries at the tail | new entries at the **head** (`0x44a0a0`) |
| wake list | not sorted; deduplicated with a per-object frame stamp, run from the end, so the object woken last runs first (`0x442269`) | swapped, **qsorted ascending** (`0x4479b0`), run from the **highest object id down**, deduplicated with the frame stamp |
| tick prologue | — | `0x4497e0` re-marks volumes with `flags & 0x24` as changed, so their watchers wake every tick |
| random | `rand()`, never seeded (the sequence starts at 1 when the process starts); the engine draws from the same `rand()`, so `RANDOM` is not deterministic from the script alone either | MSVC `rand()`; `LoadLevel` `0x406760` calls `srand(1)` at every level load (`0x406795` → `0x41ffb0`), but the engine draws from the same `rand()` (`0x41ffb0..0x420011`) between ticks, so `RANDOM` is **not** deterministic from the script alone; a replay sets the seed at each op (§10) |
| delay compares | — | unsigned (`jbe`/`ja` on the time) |

## 5. Init and tick

**Level load.** `LoadLevel` (`0x406760`) runs these steps in order:

1. `srand(1)`.
2. Set the VM time.
3. `VM::LoadCode` (`0x447b20`) and `VM::BuildTables` (`0x447bf0`).
4. `MainLoad` (`0x406e30`), which:
   1. checks that the object count equals the instance count of the `.ins` file;
   2. runs **`VM::InitPass1`** (`0x447e60`): every object once, its leading `JMP` replaced by `NOP`s, with the queue
      cleared after each object (SENDNOW messages are delivered);
   3. calls **`VM::InitNext`** (`0x447fa0`) until it returns 0. Each call runs one object from its start, and
      `Game::DrainMessages` delivers that object's queue before the next call;
   4. runs one `Game::VMFrame` (`0x406ecf` → `0x402600`, below): a tick at time 0.
5. The player's init (`0x406f40` → `0x44b6a0`), then slot 2 (the reset) of every object of class kind 2
   (`0x44a7e0`: the NPCs, docs/NPC.md §6.1).

The first frame after the level's "confirm" screen ticks again at time 0, after its objects' walk. That is the tick
where the volumes first fire (CAMERA.md §2).

**The first frame's length.** The load makes the frame after it longer than the cap, so it is always 0.1 s
(`[0x4bb240]`, ANALYSE.md), and the game's clock (`App::UpdateTime` `0x402470`: `+0x10`, a double, which step 3
below reads as `+0x20`) gets those 0.1 s. Times 1..9 never tick (`vmtrace`: `TICK time=0`, then `time=10`, on every
level), so a thread behind `DELAY 1` resumes at 10, and what tick 0 starts begins at 0.1 s of the clock. What that
frame is depends on how the level was asked for (MENU.md, `0x408f96` and `0x408594`; App::NextLevel):

- **The Garden, MG_01 and MG_06** start at once (mode 1, page 1). The load frame is the first frame of the game:
  its walk runs over 0.1 s with the init's state, the VM ticks at 0, and the time becomes 10. The second frame's dt
  is the machine's: under the debugger 0.037 to 0.056 s on MG_01 and MG_06 (the rides' logs, `+0x3ec`).
- **Every other level** starts under page 0x20, the character's "confirm" (mode 0). The load frame is that page's
  first: its walk runs over 0.1 s (logged on Level_07: `[0x50d174]+0x28` = 0.1 at `0x402990`), the clock takes the
  0.1 s, and then stands while the page is up (`App+0x190` bit 8, `0x40253a`), with the game's dt `[0x55a110]` 0
  (`0x487a70`). The frame that closes the page is the first to tick the VM: its walk and its game's dt are the
  machine's (0.0071 s, or 0.046 s with more breakpoints), the VM ticks at 0, and the time becomes 10, the clock's
  0.1 s. So on these levels what counts the game's dt is 0.1 s behind the VM's time (less that first frame's dt),
  where on the Garden, MG_01 and MG_06 it is with it. `tools/vmtrace.py`'s warp confirms the page at 12.0 s, about
  1.5 s after the load. The frame that ticks at 10 is the machine's too (0.007 s on MG_03 and MG_05).

**The page's frames** (traced 2026-12-09 on MG_03 and Level_07: Game::Frame's flags, dt, the eye, her position and
the sparkles' throws per frame). App::StateMachine runs Game::Frame `0x403000` under the page with `App+0x190` bit 8,
which Game::Frame copies to `[0x545160]`: the fades' tick `0x456920`, the NPCs' step `0x463a90`, type 60's `0x46ca10`,
`0x46f610`, `0x4701e0`, `0x4710f0` and her update's moves (`0x451e10`'s "not paused" 0) do nothing, the cameras and
`0x44cac0` run with dt 0, the game's dt is 0, the VM's frame, `0x45a010` and `0x44baf0` are skipped. What moves:

- **The load's frame** (the page's first, 0.1 s): the cameras take their place (Level_07's eye 922.23, 197.55,
  970.18 from its default; MG_03's 11035.60, −375.47, 36745.90), the list is built from that eye, and the pickups'
  slot 6 throws every sparkle of the first frame there (MG_03's 16: 834 .. 841, 843 .. 845, 992, 833 .. 830 in that
  order; Level_07's 1003 .. 1005). On a ride her update calls the ride's frame `0x47e2f0` whatever the pause: it runs
  here over the 0.1 s (MG_03's and MG_05's wait −0.1 and hold 0.4 at 10, her facing's one turn) and puts her on the
  rail (MG_03: from 10637.9, −7316.3, 32684.2 to 10577.6, −515.8, 37812.6).
- **The page's later frames** (about 240 to 300 under the tracer, the machine's dt): nothing traced moves: the eye,
  her, the throws, the ride (no call of `0x47e2f0` before 10).
- **The frame that closes it** (App+0 1, bit 8 clear, the machine's dt: 0.0061 s on MG_03, 0.0084 s on Level_07): the
  first unpaused frame. Its cameras move (Level_07's eye to 832.44, 197.55, 1040.44), then the VM ticks at 0.

The music director (SOUND.md §5) shows it: it counts the game's dt from LoadLevel's 0.5 s, so MG_01's music starts
at 0.50 s of the VM's time and Level_01's and Level_07's at 0.59 and 0.60 s.

The viewer (`script_run`, 2026-12-09) walks ticks 1..9 without the VM, then runs the tick at 0 (with the time at 0,
then 10 for the drain) and the tick at 10. Its cameras run once in that frame, at 9 with dt 0.09, since the 2DCAMERA
turns once a frame (CAMERA.md §4.2). The second frame runs between the two ticks (below, since 2026-12-10). Before
this the viewer ticked at 1..9 and ran about 0.09 s ahead of the original in every comparison (the `--shift 0.1` of CAMERA.md §8). The sound step of that frame
(`0x402b50`: the director and the event queue) runs once, after the tick at 0's drain and before the tick at 10,
with the load's 0.1 s, or a tick's 0.01 s under page 0x20 (`World.page20`; 2026-12-09). Under page 0x20 the ambience
(`0x45b9d0`, which reads the last frame's game dt) skips ticks 1..9. On the Garden, MG_01 and MG_06 ticks 1..9 run as
the load frame's walk. Under page 0x20 (2026-12-09) tick 1 is the page's first frame: the dynamic list, the ride's
frame over 0.1 s, the cameras with dt 0, the list, the pickups' sphere test and throws, the voice lines and the text
box with dt 0, nothing else; ticks 2..8 are the page's later frames and run nothing; tick 9 is the frame that closes
the page, a whole tick (its cameras with 0.01 s, no ride frame), before the VM's tick at 0.

**The second frame** (traced 2026-12-10 on Level_02 and MG_01 with `tools/frametrace.py`: App::UpdateTime's dt
`+0x28`, its clock `+0x20`, App+0 and App+0x190 at `0x402562`, Game::Frame's entry and `vmtrace`'s ticks, per frame).
The load's frame takes the 0.1 s into the clock with App+0x190 0x11; the page's frames (0x19) leave it at 0.1. The
frame that closes the page has App+0 1 but still bit 8 at its UpdateTime, so its clock stands at 0.1; it runs
Game::Frame (her volume query: `EV pvolin`), ticks at 0 and sets the time to 10. The next frame, the second, has
App+0x190 0x11 and the machine's dt (0.00687 s; clock 0.10687): its Game::Frame and her volume query run, then the VM
ticks at 10, where the threads behind `DELAY 1` wake (302, 1180, 473 ...) and read what that query found, and sets the
time to 10 again. The frame after it ticks at 10 a second time (0.037 s under the tracer, then 14). On MG_01 (no page)
the load frame (App+0 1, 0x11) ticks at 0 and sets 10, and the second frame lasts 0.046 s under the tracer, ticks at
10 and sets 14. Every saved trace (`out/shots/trace_*`, 108 runs) has one of two shapes after its tick at 0: the
second frame sets 10 and the VM ticks twice at 10 (0, 10, 10, 15 on Level_02's camera run), the frame after it
carrying the jump; or the second frame is itself the tracer's long one and sets the jump (0, 10, 14 on MG_01; 0, 10,
11 on Level_08's walk). The viewer ran the ticks at 0 and 10 back to back, so the tick at 10 did not see the second
frame's query: on Level_02 her walk (331 from a volume test that the tick at 10 wakes) started at 11.

The viewer (2026-12-10, `script_run`) runs the second frame after the tick at 0 and the load frame's sound step, a
whole `Game::Frame` (`game_frame`) at the time 10, with a quarter tick less as its clock (`frame_now`: the tests of a
clock against the frame's, a blend started this frame or the sync, see two frames) and its own frame in the animation
events' count. It ticks the faces of its list's friends only, as the load frame does. Its dt (`vm_frame_x_dt`): with
`--vm-gaps`' line `10 10` (`vmtrace.twice_at_10`, from the trace's TICK lines and their frame counts) the machine's
0.007 s, the frame after the tick at 10 then carrying a gap from 10; otherwise the jump from 10 its tick sets, a
tick's 0.01 s without `--vm-gaps`. Her clock now poses her every frame (it fills the blend's slots, `0x441f70`):
Level_02's model has no camera mark and no tool until the tick at 10, so her walk's blend there started from the
slot's identity and threw her tools 20 units off.

**A tick's order in the viewer** (since 2026-12-09) is the VM's tick and its drain (the end of the original's last
frame), then `Game::Frame`'s: the frame count (`App::UpdateTime`), the dynamic list, her update with her volume query,
the cameras, the frame's list and its cull, then the walk over that list in its order (CAMERA.md §2, FORMAT_INS.md §9).
Before, her query and the list came at the end of the tick and the walk ran in slot order with the previous tick's
list. The frame's sound step (`0x402b50`, SOUND.md §5) and the drain run in the original after Game::VMFrame set the
next tick's time: the viewer logs what they play with the time of its next tick (2026-12-10; the VM's own time in its
drain stays the tick's).

**The stalls** (2026-12-09). `Game::VMFrame` ends a frame: it ticks at the time the frame before set, then sets the
time from this frame's clock. So the frame between the ticks T(i-1) and T(i) has the dt T(i+1) - T(i), and a long
frame shows as a jump in the ticks' times. Traced on Level_07 with the wall clock of `vmtrace.py`'s TICK lines: the
frame after the tick at 58 starts the music (SOUND.md §5) and lasts 0.08 s; the next frame takes it as its dt (the eye
moves 49 where a frame moves it 6, her walk 38) and ticks at 59; the one after that ticks at 68. Times 60..67 never
tick, and a thread that waits for one of them wakes at 68. The tracer's breakpoints make such frames too (Level_02:
the ticks 10, 10, 15). Every frame is still preceded by a tick: the scripts' 331 (her walk for one frame), sent once a
tick, moves her over the long frame's whole dt. `tools/vmtrace.py` writes `# GAP A B` when the level's VM ticks at A,
then at B > A + 1. `StrawberryRE.exe --view --vm-gaps FILE` replays them (`vm_gap`, `vm_frame_dt`): the frame after
the tick before A runs with dt (B - A) / 100 s (`World.fdt`, which the frame's steps take instead of 0.01), the times
A + 1 .. B - 1 run nothing, and the animation events count frames, not VM times (`World.nskip`). A gap from 10 goes
to the second frame or to the one after it (below, the second frame). The compare tools take `--stalls` (`vmtrace.stall_args`): the gaps from their
run's trace, or for a trace from before the `# GAP` lines, from its TICK lines and the tool's own log where that logs
every frame (a frame lasts at most 0.1 s, so a gap of more than 11 is a stretch neither logged). Without `--vm-gaps`
the viewer's logs are byte-equal to before.

**The frames' labels** (2026-12-10, `tools/framelabels.py` on the MG lines' dt of mgcmp's saved originals: MG_01,
MG_03, MG_05, MG_06, 4,095 to 8,531 frames). The VM time a frame runs under, which the compare tools log, is
floor(100 × C), C the sum of the dt of the frames before it, the load frame's 0.1 s included, within the logged dt's
rounding (2e-4 s). So the original's frames labelled T start at a clock in [T / 100, (T + 1) / 100), one or two of them
a label at the machine's 0.006 .. 0.008 s, each ending with a tick at T. The viewer runs one frame of 0.01 s per VM
time, after that time's tick: its frame labelled T starts at T / 100 (T / 100 + 0.007 with `10 10`), which fits the
same rule, but in tick order it is the original's frame that ends with the next tick. At a gap A → B the viewer's long
frame comes after the tick at A − 1 and before the one at A, as the original's does (on Level_07 the frame with the
long dt ticks at 59, then a frame of the machine's ticks at 68), but it is labelled A − 1 where the original labels it
A, and its next frame A where the original's is B. Moving the long frame after the tick at A instead (tried
2026-12-10) puts the labels right for the rides (mgcmp's largest point gap with `--stalls` MG_01 62 → 26, MG_06 111 →
22) and the ticks wrong (camcmp Garden 1.31 → 5.16, MG_01 0.43 → 1.55, animcmp Level_07 17 → 28): it is the tools'
pairing, not the frame. A second frame of 0.007 s by default (the untraced machine's shape 0, 10, 10, 11) did not move
the music's start either (Level_01 0.58 s, the original's 0.59; MG_01 0.49 → 0.48 with the load frame's last 0.01 s
added on the levels without the page), so both were left out.

**The original's frames** (2026-12-11). `tools/vmtrace.py` logs `# F T dt C` at every tick, whatever
`--quiet-ticks`. T is the tick's time. dt and C are the clock object `[0x50d174]`'s `+0x28`, the frame's own dt
(App::UpdateTime's), and its `+0x20`, the clock after the frame. On a fresh blendcmp run of Level_03, every frame has
C(k) = C(k − 1) + dt(k), and 3,189 of its 3,190 frames have T(k) = floor(100 × (C(k) − dt(k))); the other is a
rounding at a boundary.

The tools' own logs carry the dts too:
- **mgcmp's MG lines** (the ride's frame `0x47e2f0`) have the frame's own dt. Their labels fit floor(100 × the sum of
  the dts before) on 4,095 to 8,531 frames, except for 44 to 107 at a boundary's rounding. Paired one frame later,
  500 to 8,500 miss.
- **movecmp's POS lines** (her update's entry `0x451e10`) have the frame before's dt (`[0x55a110]`, which `0x487a70`
  sets later in Game::Frame). So frame k takes line k + 1's dt.

**Two dts in a frame** (2026-12-12, step 108). Game::Frame stores the frame's dt in the game's dt `[0x55a110]` only
at `0x4032ef` (`0x487a70`, 0 under a page), after the players' update `0x4028b0`, the cameras and the objects' walk
`0x402990`. What runs before and reads `[0x55a110]` steps by the frame before's dt; what reads the clock's `+0x28`
(the NPCs' tick `0x463a90`, the clocks' blender count `0x441e90`, her ride) and what `0x487a70` calls after the store
(`0x461740`, `0x49c300`, `0x48f8e0`, `0x495e00`, `0x48d700`, `0x461a50`, `0x492130`) by the frame's own. About 130
functions read `[0x55a110]`. With the viewer's 0.01 s ticks both are the same; under `--vm-frames` they are not. The
viewer gives the frame before's (`vip_dt`) to the VarInterpolators, the particles and, since step 108, her tool
controllers (`0x48a2f0`, `0x48aa70`, `0x489880`: toolcmp's fade then equals the original's in every frame).

**Who reads which** (2026-12-16, step 175). The 98 functions that read `[0x55a110]`, by where they run
(`out/b175/py`'s census: each reader's callers up to Game::Frame's call sites or a class slot):
- *Before the store, so the frame before's dt* (the port's `vip_dt`): her update `0x4028b0` (`0x4030d4`: the face
  tick `0x47bf60`, the wand list `0x455ed0` with its glows `0x48e080` and flights `0x48e6c0`, tool 3's HUD `0x48c3c0`
  / `0x48d250`); type 111 and the bird (`0x403115`, `0x403133`); the walk's slot 6
  ticks (the box `0x45f990`, the respawn clocks `0x465f60` / `0x46de60` / `0x46e050` / `0x46e260`, the seeds' flight
  `0x465830` / `0x465dd0`, the motes `0x46e980`, the lock `0x4674a0`, type 27, 70, 71, 120, 303 and the others the
  port already gave it, type 326 `0x4606b0` since step 176, type 300's dandelions `0x4979c0` since step 177, type 340's gift stands `0x4643b0` since step 179: the last
  reader not ported); the swarm `0x45d190` (`0x40315e`), the dialogue `0x45c5c0` / `0x45cb80` (`0x40316d`), type
  210's fade (`0x40317c`), the ambience `0x45b9d0` (`0x40318b`), the ripples (`0x40319a`); the script handlers of the
  VM's tick (`0x403223`).
- *After it, so the frame's own:* the HUD's clocks and the voice lines (`0x402d10` at `0x4032f6`, `0x4908b0`), the
  music director and the sound events (`0x402b50` at `0x4032fd`), and what `0x487a70` calls (the pool's walk:
  type 326's timers `0x492910` / `0x4926c0` and their billboards', which the census counts under `0x492670`; a
  dandelion's seeds `0x497760`, which it counts under `0x4975d0`, the dandelion's handler's; since step 178 type
  160's spray `0x4999a0`, which it counts under `0x499860`, the class's start; since step 179 the sparkle `0x493d20`,
  which it counts under `0x493ce0`).
- *Not `[0x55a110]` at all:* the plants' tick `0x46ca10`, the key `0x464d90`, the wade `0x466bd0`, the base fade
  `0x456920`, her update's own `+0x3ec` (the clock's `+0x28`, through `0x453340`): the frame's own.
Without the page the load's frame (ticks 1..9 in the viewer) is one frame of 0.1 s whose readers before the store read
what the menus left in `[0x55a110]`, 0 (the Garden's face tick: 0 in every step before the frame labelled 10), and
whose steps after its VM tick at 0 (the interpolators and her loss clock `0x44baf0` at `0x4032c6`, the pool
`0x487a70` at `0x4032ef`, with the clock's `+0x28`) take its 0.1 s once. The viewer runs those steps at the start of
its next `game_frame` by `vip_dt`, so since step 181 `vip_dt` stays 0 through ticks 1..9 and is 0.1 at the second
frame (`frame_x`): the walk's classes, the motes, the dialogue and the swarm step by 0 in the load's frame, as the
original's, and the pool, the interpolators and the loss clock by 0.1 once, after the tick at 0 (before, by 0.01 in
each of ticks 2..9 and 0.01 again in the second frame: MG_01's and MG_06's motes 0.01 s younger than the clock, her
loss clock on the Garden a tick late). Type 8's first particles at 10: age 0.1, not yet moved, alpha 0, as the
original's (wakecmp; the port's `FX` lines carry the pool's dt since). With page 0x20 that frame reads 0. The
readers of the frame's own dt (the clock's `+0x28`) take its 0.1 s once too, since step 183: in the walk (the plants,
the fades, the soft presses, the NPCs' step) the viewer's frame dt is 0 in ticks 1..8 and 0.1 in tick 9, after the
cameras, whose list is the original's frame's (her update keeps its 0.1 s in tick 1); `0x402d10` (the HUD's clocks,
the voice lines and the text box, type 321's prompt), which runs after the VM's tick at 0 (`0x4032f6`), runs there
once (`frame_hud`), before the sound step. Before, all of them stepped 0.01 in each of ticks 1..9: the HUD's clock
`[0x54519c]+0xc` (mgcmp's fourth `ring` field) was 0.09 at 10 and 0.01 behind the original's for the whole ride on
MG_01 and MG_06 (2,760 of 2,761 frames off; now 1, a rounding, and 0), and the Garden's first voice step (VIDLE) at
0.01 s where the original's is at 0.10 s (voicecmp).
That frame's 0.1 s is the constant `[0x4bb240]`, 0.1f (0x3dcccccd), everywhere the viewer gives it: `10 × 0.01f`
rounds to 0x3dcccccc, which put her face's timer an ulp off on the Garden (step 184, facecmp `--frames`).

**`0x402d10` after the tick** (2026-12-17, step 184). In every frame, not only the load's, `0x402d10` (the HUD's
clocks, the voice lines, the text box, type 321's prompt) runs after Game::VMFrame (`0x403223`) and its drain, with
the frame's own dt, and logs under the time VMFrame set (out/b184/py/vtr.py: walk, VMFrame, then `0x4718b0`). The
viewer ran it at the end of `game_frame`, before the tick that ends the frame: a voice line message 1061 started
counted its first dt a frame late (its box shown a frame after the original's), and the friend's talk it starts came
after her face's step in that frame instead of before. It runs now at the next `game_frame`'s start, after the
interpolators and the pool (`hud_due`, with the frame before's dt `hud_dt`), as those already did; voicecmp `--frames`
and facecmp `--frames` on fresh Garden runs then equal the original's (FACE.md §6).

`StrawberryRE.exe --view --vm-frames FILE` runs those frames (`vm_frames_load`, "T dt [C]" lines from the frame before
the first at 10 on):
- Frame k runs under its label T(k) with its dt, after the tick that ended frame k − 1, at T(k − 1).
- A time with two frames ticks twice. A time with none is not ticked (`vf_skip`), and the animation events count it
  as they count a gap's times (`nskip`).
- The drain's sound time is the next frame's label (`vm_next_tick`).
- With the C column (`frame_args` writes it from a run's `# F` lines, step 107), a frame's clock (`frame_now`) is C,
  the original's own, and the load's frame (or the page's) reads the first line's. What a tick's messages start
  (an animation's start, a pose, a blend) takes the clock of the frame that ran the tick (`vm_now`). The logs and the
  ticks the classes compare with keep the VM's time (`frame_t`), not round(100 × C): Level_03's two frames at 10 read
  0.1087 and 0.1717. Level_01's cinematic eye equals the original's in all 250 frames with it.
- Without C, a later frame under the same label has its clock half of the earlier frames' dt on, at most 0.0045 s.
- Under page 0x20, the first line's frame is the one that closes the page. Its UpdateTime still has the page's bit, so
  her update does not move her (every page level's original logs her at her start until the frame after it). The
  soft presses take their first tick in it, with its dt (`frame_p`; B`+0x24` on Level_03, [SOFT_PRESS.md](SOFT_PRESS.md)
  §4), and not in the viewer's tick 9. The tick at 0's walk (331) moves her from the next frame on. Since step 188 the
  viewer runs it before the tick at 0, as the original's Game::Frame does (its walk, then VMFrame ticks at 0), with
  the sound time 0 for its walk (the NPCs' first sounds at 0.00 s) and its sound step (`0x402b50`) after the tick,
  with its own dt. The file's next line is then the second frame, after the tick at 0 with no tick of its own.
- `P dt n` lines (since step 188, `frame_args` from the run's `# U` lines) are the frames before the tick at 0: the
  load's, page 0x20's and the one that closes it, with the clock's dt and the panel's draws in each (below).
- On the Garden, MG_01 and MG_06, the viewer's ticks 1..9 are the load's frame, and the first line's frame is the
  second frame.
- Past the last line, the viewer's own 0.01 s frames go on.

Without `--vm-frames`, the logs are byte-equal to before. The compare tools take `--frames` (`vmtrace.frame_args`):
the run's `# F` lines, else the POS or MG dts of the tool's own log (`log_frames`).

**The rand() stream under `--vm-frames`** (2026-12-19, step 187). Since step 187 the `# F` lines carry two more
fields, `# F T dt C S P`: S is the CRT's holdrand `[0x4d2470]` as the tick starts (VM::Tick `0x447880`), P the draws
of the menu panel's sparkles (`0x44eba0`, its one `rand()` at `0x44ed8e`, MENU.md §6) since the tick before.
`level_frames` sums P over the page's ticks into the first line, and `frame_args` writes both as two more columns.
Page 0x20's panel draws a machine-timed count (27 and 23 on two Level_07 runs), which the viewer never draws, so the
streams parted there. Now:
- In `script_run`'s first frame, before the NPCs' first step (their chatter, NPC.md §5.1), the viewer makes the P draws
  (`VFPANEL`). In the original they come after type 111's butterflies (`0x48b130`) and the pickups' orbits
  (`0x495270`) and before the NPCs' chatter in the frame that closes the page; since step 188 the viewer's do too
  (after tick 1's orbits, or frame by frame from the P lines, below).
- At its tick at 0 it compares its seed with the original's S and then takes S (`VFSEED t port orig draws`): on fresh
  runs of Level_02 and Level_07 the port's own seed equals S with the panel's draws (31 and 27 short without them);
  on Level_08 it is 10 and 100 draws short on two runs (the gas jets' puffs in the page's frames, below).
- At each later tick it compares (the first `VFRAND t port orig draws` line; `VFRANDS n` counts them at the end).
  `--vm-frames-reseed` (a test) takes S at every tick and logs each tick that differs, so each line is a frame that
  draws another count: out/b187/py/pair.py pairs such a run's draws with a trace of the original's callers (rtr.py).
What it found: the HUD's 0x402d10 stepped by tick 9's 0.01 under the page with `--vm-frames` where that page frame's
own dt is 0 (the gauge's fill and its sparkle clock `[0x5451ac]` 0.01 s ahead: the sparkles `0x490ce0` 1 to 5 ticks
early on Level_07); the NPCs' chatter took the frame's own dt where `0x4630b6` reads `[0x55a110]` (NPC.md §5.1); the
bumper's start (message 410) drew its sound's `rand()`, which the port lacked (PLAYER_MOVE.md §7.1); type 200's faces
stepped while not listed (FACE.md §4). On a fresh Level_02 run the two streams then stay equal for all 20 s but
one blink a frame early, and facecmp's FT lines equal in all 2,103 steps (231 of 2,423 on step 184's run without
seeds). Left after step 187: the original's pickups' orbits come before the NPCs' first step, the port's after it,
so on Level_07 the NPCs' first bursts took each other's draws (first parting at 2.31 s); Level_08's gas jets tick in
the page's frames in the original, which the port skipped (below).

**The frames before the tick at 0** (2026-12-19, step 188). out/b188/py/ftr.py and ftr8.py log the original's
UpdateTime, walk, NPC steps, gas jet ticks, orbits, panel draws and VM ticks in a level's first frames. Under page
0x20 the order is:
1. The load's frame (dt 0.1): type 111's butterflies (`0x48b130`), then the walk: the NPCs' slot 6 runs but does not
   step them (`[0x545160]`), the pickups' orbits (`0x495270`), the gas jets' tick `0x460b10` with the clock's dt.
2. The page's frames, a machine-timed count (none on most runs under rtr.py or toolcmp; 72 frames, 1.69 s, under
   facecmp on Level_08): each walks the list again (the jets on the clock's own dt, the machine's), `0x487a70(1)`
   steps the pool with the game's dt 0 (a puff still moves by its jet's `+0x1d4`, GASJET.md §5), and the panel
   draws its sparkles.
3. The frame that closes the page: its walk steps the NPCs for the first time (their chatter `0x4630b0`) and ticks
   the jets with its dt, then its VMFrame ticks at 0 (`# F 0 dt`), then its `0x487a70(0)` stores its dt as the game's.
4. The second frame: the NPCs' second step, then the tick at 10.

So the original steps Level_04's 358, 364 and 366 and Level_07's six NPCs twice before the tick at 10, where the port
stepped them three times: in `script_run`'s first walk at 0 (meant for the levels without the page, whose load frame
it is), in tick 9 and in `frame_x`. Since step 188:
- Under the page, `script_run`'s first walk steps no NPC: their first step is tick 9's (the closing frame), or with
  `--vm-frames` `frame_x`'s, which now runs before the tick at 0; tick 9 is then a page frame and steps none.
- vmtrace logs a `# U dt n` line at each UpdateTime (`0x402521`, after it stored `+0x28`) from a level's load to its
  tick at 10, n the panel's draws since the line before. `level_frames_page` keeps those before the closing frame's
  tick at 0, and `frame_args` writes them as `P dt n` lines.
- The viewer's tick 1 (the load's frame) ticks the listed jets with 0.1 after the orbits (`page_frames`), then with
  P lines the page's frames but the last (the pool's step with dt 0 at each one's start, the panel's draws after
  each), and tick 9 is the last page frame (its jets with its P dt, `page_jet_dt`). Without the flag, tick 9 is the
  closing frame and ticks the jets with its 0.01. With P lines and no page frame, tick 9's pool step at `frame_x`'s
  start leaves the puffs alone (`pool_nojet`: the original has no frame there). Without P lines (older traces) the
  panel's draws all come after the load's frame (`VFPANEL`).
Checked: a fresh Level_08 run (out/b188/r8) keeps the original's seed at every tick for 12 s (step 187's runs: 10
draws short at the tick at 0); facecmp's run with 72 page frames (out/b188/fc8) for 8 s, also with
`--vm-frames-reseed` (100 draws short before); a jet trace (out/b123/jttr.py on out/b188/j8, out/b188/py/jpair.py):
all 42 new puffs and all 3,850 puff updates of 4 s equal the original's, values included. Level_07's first interval
draws in the original's order (50 butterflies, 9 orbits, 27 panel, 18 chatter) and its seed stays equal for 20 s
(parted at 2.31 s). Left: on a run with long frames (out/b188/j8f, jttr under facecmp) Level_08's fireflies (type 303)
retarget a frame off, alternately early and late (the step 187 exe too).

Results with `--frames`, against the saved originals:

| Check | Before (no flag / `--stalls`) | With `--frames` |
|---|---|---|
| movecmp Level_07, ticks on her path | 123 / 123 of 925 | 925 of 925 |
| movecmp MG_02 | 1,686 / 1,686 of 1,968 | 1,968 of 1,968 |
| movecmp Garden | 132 / 262 of 1,971 | 770 of 1,971 |
| movecmp Level_01, 02, 04, 06, 08 | — | within 0.02 off the path |
| mgcmp largest point gap, MG_01 | 54 / 62 | 1.3 |
| mgcmp MG_03 | 68 / 68 | 0.7 |
| mgcmp MG_05 (her stop, [MINIGAME.md](MINIGAME.md) §5) | 382 / 382 | 1.4 |
| mgcmp MG_06 | 572 / 111 | 1.5 |
| live camcmp MG_05 over 20 s, eye median | 4.10 / 4.55 | 2.48 |
| same run, look-at median | 10.0 | 1.90 |
| same run, forward median | 0.023° | 0.002° |
| blendcmp Level_03, her cycle | −0.01 to −0.02 s | −0.01 s; the last two blends exact |

Still off with `--frames`:
- Level_03, 415 of 580: the soft presses' launch heights on jumps 2 and 3 (5 to 6 units off), and the bumper at
  2.22 s, where the viewer falls at 2.15.
- The Garden's waypoint turn at 1.52 s (positions 0.006 apart).
- Level_05's gap of 1,157, the same with or without the flags.

Tried and left out:
- Pairing the frames by label (`--vm-frames-label`: each frame after a tick at its own label, as the viewer's own
  frames are): worse than the original's order.
- The closing page frame's rule (her moves off) without the replay: it helped Level_03's blends, but Level_08's path
  fell from 100 to 29 %.

**Frame.** `Game::VMFrame` (`0x402600`) runs these steps:

1. `VM::Tick` (`0x447880`):
   1. Prologue `0x4497e0` (see §4).
   2. Expired delays run in time order (`0x4479c0`, `0x449dd0`).
   3. DURINGs run (`0x447a10`). Expired ones are dropped.
   4. The wake lists are swapped (`0x447980`). The new run list is qsorted and run from the end. An object whose
      stamp equals the current frame is skipped, and the others get stamped.
   5. The changed volume and collision lists are cleared (`0x447a60`, `0x447ac0`), and the frame counter `0x4cb454`
      is incremented.
2. Retry the deferred messages (`0x401b70`, §6).
3. Set the VM time for the next tick (`0x51f5d4 = clock × 100`).
4. `Game::DrainMessages` (`0x402640`).

The VM does not tick while a menu is open (App `+0x190` bit 3), or while the window is inactive (§9).

## 6. Message routing

`Game::DrainMessages` (`0x402640`) walks the queue in order:

- ids **1200..1300** go to **`SetTypeInstance` `0x404ea0`** (1200 [inst, type] makes the class object; 1201 and 1202 [inst, flags] set
  and clear bits of its class word, flag 4 the camera's hold, [FADE.md](FADE.md) §2; the others do nothing);
- every other id goes to **`Game::RouteMessage` `0x401c40`**.

A record the router returns true for is **deferred** (`0x401b20`) and retried each frame (`0x401b70`). Message 6
(`0x401bc0`) cancels deferred messages 7 and 8.

| ids | handler | notes |
|---|---|---|
| 6 | `0x401bc0` | cancels deferred 7/8 |
| < 500 | `MessageHub` `0x421030` → the instance's vtable slot 15 (`+0x3c`) | the per-instance messages (`CactusMessageHub.cpp`); arg 0 is the instance |
| 500..999 | `0x40d260` | 525 is rewritten to 526; 542 is special-cased |
| 1000..1499 | `0x44aab0` on `[0x5349b4]` | the 198-key switch noted in ANALYSE.md §8 |
| 1500..1599 | `0x487ba0` on `[0x55a118]` | the FX: 1500 `0x49d990`, 1501 `0x49c200`, 1502 `0x49c330`, 1510 `0x49d650` (14 particles along [obj]'s first marker), 1511 `0x49cdc0` (36 particles there), 1512 `0x49c570` (n leaves of list M there, and a sound); 1510..1512 ported ([PARTICLE.md](PARTICLE.md) §22..24; 1512's list-B mode, flag 0, not: no script sends it), 1500..1502 not (no script sends them) |
| 1600..1800 | `0x42a750` | |

The ids the scripts send, over all 16 levels (`ekodisasm.py --stats`; 608 SENDs have an id that is not a constant):

| route | kind | distinct ids | messages |
|---|---|---|---|
| < 500 (instance) | SEND | 104 | 14,922 |
| 500–999 | SEND | 15: 500–504, 506, 521–523, 526, 528, 550, 560, 563, 564 | 3,422 |
| 1000–1499 | SEND | 34, including 1200 (8,696) and 1201 (423) | 12,342 |
| 1500–1599 | SEND | 3: 1510–1512 | 70 |
| 1600–1800 | SEND | 8: 1703, 1706, 1712–1715, 1717, 1750 | 1,185 |
| < 500 | SENDNOW | 9, 30, 110, 348, 482 | 70 |
| 1000–1499 | SENDNOW | 1064, 1082, 1100, 1175, 1181 | 92 |
| 1600–1800 | SENDNOW | 1701 | 266 |

SENDNOW 110 [inst] is the base handler's case `0x43aa9b` (`0x43a7d0`, which the classes' handlers fall back to):
`VM::CancelDelays` `0x449e40` on the instance's object. The cutscenes poll the button (1175); a press sets global 1 to 99,
and the state-99 branch first sends 110 to its own object (Level_06's 1208, Level_01's 1096 and 1678, …), which drops
the DELAYs of the lines it had queued (the next 1061 and 373), then ends the line on show by its variable. The port
did not handle it until step 149, so a skipped cutscene's dialogue went on (Level_01 skipped at 15 s: seven more lines
to 42.6 s; now none). 25 sends on 14 levels.

Message ids are assigned per Strawberry, so WoodyRE's `MESSAGES.md` numbers do not carry over beyond the shape (an
instance id first, then arguments). The per-id catalogue is Phase 6 work, as each class gets named.

The ids that attach or detach objects (30, 1180, 1110/1111, the player's 332–334 and 495, and 302, 372, 426 and 473 of
four other classes) are listed in [FORMAT_INS.md](FORMAT_INS.md) §9 with their handlers. SENDNOW (or SEND) 1100
[var, from, to, kind, n] ramps var with one of the 64 VarInterpolators ([MINIGAME.md](MINIGAME.md) §5). SENDNOW 1181
[var] writes the difficulty (`[[0x534cf0]+0x3f4]`, 0..4) into var, and the original's level warp plays at 0. Two more
instance messages feed the cull: 93 [inst, other] sets `+0x80` to other's floor group and 94 [inst, on] turns on the
distance cut `+0x118`. 320 [obj, n] fades an object toward n % (100 = gone) and 321 [obj, n] sets the speed to n %
per second ([FADE.md](FADE.md)). 1058 [cam, n, amp] shakes a camera for n / 100 s (64 sends; 1057 is its coarser
twin, never sent), and 1105 [0 / 1] lets the second stick raise the follow camera or not (134 sends):
[CAMERA.md](CAMERA.md) §4.4 and §2.

The mocap messages are listed in [FORMAT_ANI.md](FORMAT_ANI.md) §8: 445 [obj, name], 446 and 447 [obj, clip, inst,
var] of type 190, and SENDNOW 9 [inst, anim, var], which writes GetAnimDuration(anim) × 100 into var (`0x43aab3`). The
Level_01 cutscene waits a third of that between its clips, so a host that does not answer 9 runs all of them in one
tick.

Two more SENDNOWs are asked every tick on most levels (the references hold 38,624 of 482 and 85,463 of 1175):

- 482 [obj, n, all], type 22's handler `0x464e80` (the "Collector bonus" list: 480 [obj] adds obj, 481 clears the list
  and the count): n = the bonuses collected (`0x558738`), all = 1 when that equals the list's length (`0x55873c`) and is
  not 0. Level_07's opening waits on it before it makes the player run (message 331).
- 1175 [var, x], `0x44ad01`: var = `0x4841d0(6)` on the first action table (the action button down), 1 or 0
  ([INPUT.md](INPUT.md) §2).

`--view` answers 482 from the collectors' list and count (since step 124, [COLLECT.md](COLLECT.md) §6) and 1175
from its action table (INPUT.md §7). The
player's own messages (325, 330, 331, 339, 368) are in [FORMAT_ANI.md](FORMAT_ANI.md) §9, and her volume events in
[FORMAT_INS.md](FORMAT_INS.md) §10.

The bonus collectors have locks (type 310): 405 [lock, placed, collector, a, b, f] adds an entry and 406 [lock]
makes the lock the active one (handler `0x4677f0`). The KeyFinder reads them ([HUD.md](HUD.md) §7).

### 6.1 Messages the port drops

A message that reaches no handler does nothing, in the original as in the port, so a missing one shows only as something that
does not happen. `src/view.c` has two tables, `k_msg_sent` (SEND) and `k_msg_now` (SENDNOW): the ids the port handles and the
class (message 1200's type) of the object they go to. Whatever is in neither is told once per level, id and class:

    dropped message 90 at 0.00 s of MG_01: not ported; 0x1000204 0x2 0x0      (until step 202)

`python tools/msgaudit.py` sets every send of the 16 levels against the same tables, without running anything. A new handler
needs its line there. Neither looks inside a message: a kind or sub-id that a handler passes over is not told. Since step 202 none
is left. 1010 (122 sends) is a debug print through the empty `0x42de10`.

## 7. Engine → VM entry points

These are the calls through which the engine changes VM state. The tracer logs them (`EV` lines), and `ekorun` replays
them.

| address | name | effect |
|---|---|---|
| `0x4493e0` | `VM::SetVar` | var = value; wakes the watchers. Also called by `STOREVAR`, and those calls are not events |
| `0x449950` / `0x4499c0` / `0x449a20` | volume enter / in / leave | callbacks 101 / 103 / 102 through `0x52b670`; record args 1, 2 = volume, actor |
| `0x449ab0` / `0x449af0` / `0x449b30` | player volume enter / in / leave | |
| `0x449b70` / `0x449bb0` / `0x449bf0` | player collision press / in / unpress | her StrawberryBox calls them too, with its own id ([TOOLS.md](TOOLS.md) §8.4) |
| `0x449c30` / `0x449c70` / `0x449cb0` | collision press / in / unpress | |
| `0x4495a0` / `0x4495e0` | message mask set / clear | per-object bits that `MSGTEST`/`MSGCLEAR` read |
| `0x449730` | `VM::ActorLeaveAll` | removes an actor from every volume and collision list |
| `0x449e40` | `VM::CancelDelays` | drops an object's pending delays |

## 8. SetTypeInstance: the type → class map

Message 1200 `(instance, type)` turns an instance into an object of a C++ class. `SetTypeInstance` (`0x404ea0`)
dispatches on the type through a compare chain from `0x404feb`, with three jump tables (`0x406238`, `0x406284`,
`0x406378`) and their byte index tables. Each case calls `operator new` (`0x49e2b2`) with the class size, then the
constructor, then stores the vtable.

`python tools/typemap.py` walks this chain symbolically for every type the scripts use. It needs `out/classes.json`,
which comes from `tools/classmap.py`. Its findings:

- The scripts use **53 types** in **8,696** messages 1200. They reach 51 distinct cases and 48 distinct vtables.
- **Type 1 is the player** (0xd3c bytes, constructor `0x4505a0`, a 54-slot vtable). `SetTypeInstance` also holds the
  string "Only one Strawberry instance is allowed!!!".
- Most classes derive from the 33-slot base `0x4bbc0c`. That base is type 0, and type 220 uses it directly as well.
- Constructor `0x4345b0` is the base constructor: the case writes the final vtable itself.

In the table, "uses" counts the messages 1200 with that type. The case is the address the dispatch chain reaches.

| type | uses | case | size | constructor | vtable | slots |
|---|---|---|---|---|---|---|
| 0 | 664 | `0x00405012` | 0x174 | `0x4345b0` | `0x4bbc0c` | 33 |
| 1 | 16 | `0x0040502e` | 0xd3c | `0x4505a0` | `0x4bd2d0` | 54 |
| 5 | 95 | `0x0040511b` | 0x178 | `0x46e9f0` | `0x4be90c` | 33 |
| 8 | 12 | `0x00405154` | 0x180 | `0x46e420` | `0x4be858` | 33 |
| 11 | 108 | `0x004050e2` | 0x1d4 | `0x46f080` | `0x4be99c` | 33 |
| 20 | 4689 | `0x0040518d` | 0x1ac | `0x465240` | `0x4bda90` | 35 |
| 21 | 307 | `0x004051e8` | 0x188 | `0x465ee0` | `0x4bdb40` | 35 |
| 22 | 73 | `0x0040525d` | 0x194 | `0x465160` | `0x4bbc9c` | 35 |
| 23 | 97 | `0x00405222` | 0x188 | `0x465ee0` | `0x4bdb40` | 35 |
| 24 | 21 | `0x004052bc` | 0x188 | `0x46de00` | `0x4be690` | 35 |
| 25 | 2 | `0x0040532e` | 0x188 | `0x46dff0` | `0x4be728` | 35 |
| 26 | 17 | `0x004052f5` | 0x188 | `0x46e1e0` | `0x4be7c0` | 35 |
| 27 | 38 | `0x00405363` | 0x1b8 | `0x46db30` | `0x4be5f8` | 35 |
| 50 | 277 | `0x004053a9` | 0x17c | `0x46d740` | `0x4be568` | 33 |
| 60 | 24 | `0x0040544a` | 0x1a0 | `0x46c570` | `0x4be43c` | 33 |
| 70 | 91 | `0x00405483` | 0x18c | `0x46bec0` | `0x4be394` | 36 |
| 71 | 1 | `0x00405550` | 0x20c | `0x4345b0` | `0x4bbb84` | 34 |
| 100 | 174 | `0x004054bc` | 0x404 | `0x462100` | `0x4bd7dc` | 65 |
| 101 | 94 | `0x00405502` | 0x404 | `0x462100` | `0x4bd7dc` | 65 |
| 102 | 10 | `0x00405a15` | 0x438 | `0x462100` | `0x4bb830` | 64 |
| 110 | 15 | `0x004055d3` | 0x2a4 | `0x45c4a0` | `0x4bd5c4` | 33 |
| 111 | 7 | `0x0040560c` | 0x198 | `0x45e2f0` | `0x4bd6f8` | 33 |
| 120 | 1 | `0x00405645` | 0xd60 | `0x46aa70` | `0x4be2f0` | 33 |
| 130 | 11 | `0x0040567e` | 0x244 | `0x4345b0` | `0x4bbaf4` | 33 |
| 140 | 10 | `0x00405701` | 0x174 | `0x4345b0` | `0x4bba64` | 33 |
| 150 | 25 | `0x00405411` | 0x24c | `0x46d470` | `0x4be4d4` | 33 |
| 160 | 5 | `0x00405784` | 0x190 | `0x46a820` | `0x4be254` | 36 |
| 170 | 71 | `0x004057bd` | 0xe8c | `0x46a080` | `0x4be1bc` | 34 |
| 190 | 7 | `0x0040582f` | 0x178 | `0x468970` | `0x4be088` | 33 |
| 200 | 85 | `0x00405868` | 0x1d0 | `0x4345b0` | `0x4bb9d4` | 33 |
| 210 | 8 | `0x004059dc` | 0x19c | `0x45bbe0` | `0x4bd510` | 33 |
| 220 | 900 | `0x004058eb` | 0x174 | `0x4345b0` | `0x4bbc0c` | 33 |
| 230 | 87 | `0x00405a74` | 0x63c | `0x4345b0` | `0x4bb7a0` | 33 |
| 231 | 2 | `0x00405a74` | 0x63c | `0x4345b0` | `0x4bb7a0` | 33 |
| 232 | 87 | `0x00405a74` | 0x63c | `0x4345b0` | `0x4bb7a0` | 33 |
| 240 | 80 | `0x00405b29` | 0x188 | `0x468750` | `0x4bdfec` | 36 |
| 270 | 36 | `0x00405b62` | 0x188 | `0x4345b0` | `0x4bb710` | 33 |
| 280 | 89 | `0x00405be5` | 0x228 | `0x4345b0` | `0x4bb67c` | 34 |
| 290 | 127 | `0x00405c68` | 0x164 | `0x4345b0` | `0x4bb600` | 28 |
| 300 | 15 | `0x00405cc7` | 0x23c | `0x4684c0` | `0x4bdf58` | 34 |
| 301 | 4 | `0x00405d00` | 0x430 | `0x467fb0` | `0x4bdec4` | 34 |
| 302 | 21 | `0x00405dab` | 0x19c | `0x466ce0` | `0x4bdd08` | 34 |
| 303 | 25 | `0x00405d39` | 0x290 | `0x467d30` | `0x4bde30` | 34 |
| 310 | 23 | `0x00405d72` | 0x218 | `0x466f50` | `0x4bdd9c` | 33 |
| 320 | 3 | `0x00405de4` | 0x3c8 | `0x45ce10` | `0x4bd654` | 33 |
| 321 | 2 | `0x00405e1d` | 0x1e4 | `0x456d20` | `0x4bd3e4` | 33 |
| 325 | 20 | `0x00405e56` | 0x18c | `0x466a60` | `0x4bdc70` | 34 |
| 326 | 13 | `0x00405e8f` | 0x190 | `0x466260` | `0x4bb56c` | 34 |
| 330 | 6 | `0x00405f71` | 0x1a4 | `0x4345b0` | `0x4bb44c` | 33 |
| 340 | 12 | `0x00405eee` | 0x1a8 | `0x4345b0` | `0x4bb4dc` | 33 |
| 350 | 8 | `0x00405ff4` | 0x1dc | `0x4345b0` | `0x4bb3bc` | 33 |
| 360 | 66 | `0x00406077` | 0x198 | `0x466260` | `0x4bb328` | 34 |
| 370 | 15 | `0x004060d6` | 0x188 | `0x4345b0` | `0x4bb298` | 33 |

Notes:

- Types 230–232 share one case. Types 21 and 23 share a class but not a case.
- Type 220's case `0x4058eb` makes the base object only when `App+0xe4` is 14 (the Garden); on any other level it
  makes a 0x220-byte object of vtable `0x4bb93c`, the swaying quads ([SWAY.md](SWAY.md)).
- Types 100, 101 and 102 share constructor `0x462100`. Type 102 is larger (0x438 bytes) and has its own vtable.
- In Woody the player was any instance that received types 1/2/3/18/19. In Strawberry only type 1 builds it.

## 9. Tracing the original

[tools/vmtrace.py](../tools/vmtrace.py) runs `Strawberry.exe` under a small Win32 debugger
([tools/dbglib.py](../tools/dbglib.py), Python + ctypes, `int3` breakpoints, no install) and writes one line per
event:

| line | breakpoint | content |
|---|---|---|
| `LOAD path` | `0x447b20` | the code file being loaded |
| `INIT time=` | `0x447e60` | start of the level's init |
| `TICK time= frame= t=` | `0x447880` | start of each tick |
| `TICKEND` | `0x402608` | `VM::Tick` has returned to `Game::VMFrame`: the `EV` lines after it come from the host |
| `RAND seed` | `0x4493b4` | a `RANDOM` op, with the CRT seed `[0x4d2470]` before its `rand()` |
| `  SEND id [args]` | `0x40265e` in the drain (esi = record) | each queued message, in delivery order |
| `  SENDNOW id [args]` | `0x4036f0` | each immediate message |
| `EV name a b` | the §7 entry points | engine → VM calls. Calls whose return address lies inside the opcode handlers `0x448380..0x4493e0` are skipped, because those are the VM's own |
| `# log: …` | `0x42de10` | the game's debug logger, each format string once |

String arguments print as `'str:N'`, the string's index in the level's code file. The tracer reads the pointers
through `[0x51f600]`, and the C VM pushes `EKO_STR_TAG | N` instead of a pointer. So both sides print the same text.

Three things are needed to get a long trace from the original:

- **The game freezes while its window is inactive.** `WndProc` stores `WM_ACTIVATEAPP`'s `wParam` in `[0x4d62dc]`
  (`0x409e92`), and the main loop then waits in `WaitMessage`. The tracer forces that value to 1, so the game keeps
  running behind the terminal. `--allow-pause` turns this off.
- **The menus are driven through `Input::Pressed` (`0x484210(action)`), not keys.** The DirectInput keyboard is
  foreground-only, so injected keys (`--keys`, at `0x48480d`) are unreliable. Instead, `--goto Level_01` answers "yes"
  to confirm actions 6 and `0xb` once per 3-second mark, only when the caller is a menu: the language screen
  `0x408000..0x40913c` or the menu widget `0x44ddc0..0x44df40`. The in-game test of action `0xb` at `0x403fd9` is left
  alone. Pressing stops once the level's code is loaded and the VM has ticked twice after that. Every answer is
  logged as a `# --goto:` line.
- **Any level is reached by rewriting one level request (`--level NAME`)**, see §9.1. The level table is not a
  shortcut: redirecting the slots of `0x4c585c` crashes at `0x421ac2`, because the menu graphics come from
  `LvlMenu.rck`.

`MessageBoxA` is answered OK automatically, and `CreateFileA`, `LoadLibraryA`, `CreateProcessA` and `ExitProcess` are
logged.

The reference streams are recorded like this and kept under `out/trace/`, because they contain game data:

```
python tools/vmtrace.py --seconds 120 --level MG_03 --out out/trace/live_MG_03.txt
```

Do not use `--quiet-ticks` for a reference trace: it drops the TICK lines that `tracecmp.py` needs.

### 9.1 How the game changes level, and forcing one

The level index is the slot of the level table `0x4c585c` (18 pointers to `\StrawData\<lvl>\<lvl>.gel`):

| index | level | index | level | index | level |
|---|---|---|---|---|---|
| 0 | Level_01 | 5 | MG_03 | 10 | MG_05 |
| 1 | MG_01 | 6 | Level_04 | 11 | Level_07 |
| 2 | Level_02 | 7 | Level_05 | 12 | MG_06 |
| 3 | MG_02 | 8 | MG_04 | 13 | Level_08 |
| 4 | Level_03 | 9 | Level_06 | 14 | Garden |
| | | | | 15–17 | LvlMenu |

- **`App::RequestLevel` (`0x407910`)** `(float fade, int level, int mode, int page)` (thiscall, `ret 0x10`) is how
  everything asks for a level. It stores the request in `App+0x158` (pending), `+0x15c` (level), `+0x160` (mode),
  `+0x164` (page) and starts a fade. `App::Frame` (`0x4023fa`) then calls `App::ChangeLevel(level)` (`0x4066e0`),
  then `0x401d60(mode)`. If the state is 0 (front end) it opens menu page `page`, or calls `0x407fc0` when `page` is 1.
  The callers are:
  - the front end (`App::StateMachine` `0x408000`). A new game is `RequestLevel(0.5, 0, 1, 1)` (`0x40830e`).
  - `App::NextLevel` (`0x407c70`), on the current level `App+0xe4`. It gives the story order: index i → i + 1 for
    0..12, 13 (Level_08) → 16 (the menu, page 31), and 16 → 0.
  - message **1075** `[level]` in the 1000-range switch `0x44aab0`: `RequestLevel(1.5, level, 1, 1)`. Of the 16
    scripts, only `Level_03` pushes 1075.
- **`App::ChangeLevel`** loads `0x4c585c[level]` through `App::EnterLevel` (`0x406760`, the "LoadLevel" of §5), which
  stores the index in `[0x534cf0]+0x3f0` and `App+0xe4`.
- **A level-select menu page exists: page 38** (`0x408f96`). Its items 29–43 request every playable level, and item 28
  goes back to page 42. Page 42's item 9 opens page 38, and page 39 opens it on confirm. Where page 42 sits in the menu
  tree, and whether page 38 is locked, is not traced yet. The `(mode, page)` page 38 passes is `(1, 1)` for MG_01,
  MG_06 and Garden, and `(0, 32)` for the rest. Page 32 is a "confirm to start" screen (`0x408172`), and the VM does
  not tick while it is up.
- **A developer level picker is still in the exe, but switched off.** When `[0x534cf0]+0x3e8` is set,
  `App::ChangeLevel` opens dialog 102 (`0x409e00`, proc `0x409ae0`) instead of using the table. The dialog is a combo
  box of recent `.gel` paths kept in `level.nam` (10 × 256 bytes), a "..." button that opens `GetOpenFileName` on
  `*.gel`, and OK/Cancel (Cancel calls `exit(1)`). The same flag makes the boot load index 18 through that dialog
  (`0x403846`) and switches the language bank from `.eng` to `.rck` (`0x403c66`). Only `Settings::Defaults`
  (`0x44fce0`) writes the flag, with 0, so the retail game never shows the dialog.

`vmtrace.py --level NAME` uses `RequestLevel`. The first request for a playable level (index < 15; with `--goto` it
is the new game's request for Level_01) is rewritten in place to `NAME`'s index and the `(mode, page)` that page 38
passes for it, and `--goto NAME` confirms the menus until that level runs. Every request is logged as a
`# RequestLevel` line. Since nothing in the file table or the code changes, the menu and the HUD load as in a normal
game.

## 10. The C VM and the comparison

- [src/ekovm.h](../src/ekovm.h) / [src/ekovm.c](../src/ekovm.c) is WoodyRE's VM with the §4 changes. Its API:
  - `eko_load`;
  - `eko_init_pass1`, plus `eko_init_next` until it returns 0, with the host draining the queue after each object;
  - `eko_tick` (the host sets `vm->time` first) and the queue accessors;
  - the `on_now` callback for SENDNOW, and `on_random`, called by `RANDOM` before its `rand()`;
  - the §7 entry points;
  - `crt_rand`/`crt_srand`, the MSVC LCG ([src/crtrand.h](../src/crtrand.h)).
- [src/ekorun.c](../src/ekorun.c) is the harness, built with `build.bat ekorun` (→ `out\ekorun.exe`). It runs in one
  of two modes:
  - `ekorun <code> [ticks]` runs a level with no engine;
  - `ekorun <code> @script` replays the `init`/`tick`/`ev` lines that `tracecmp.py` writes. Each `ev` is applied once
    as many messages have been printed as in the live trace. An event the trace shows after `TICKEND` becomes `evh`:
    it waits until `eko_tick` has returned. Without that, a `SENDNOW` of the tick reaches the anchor first, and the
    event lands inside the tick. That broke MG_03 at tick 3,209: a `pvolenter` was applied mid-tick, and the end of
    the same tick cleared the volume's flags before its watcher ran. Each `RAND` line becomes a `rand <seed>` line,
    and the n-th `RANDOM` of the replay starts from the n-th seed (`on_random` → `crt_srand`).
- [tools/tracecmp.py](../tools/tracecmp.py) splits a live trace at each `LOAD`, builds the script, runs `ekorun` and
  compares the init and each tick.

Results (2026-12-03): one 120-second trace per playable level, each made with
`vmtrace.py --seconds 120 --level <L>` and checked with `tracecmp.py out/trace/live_<L>.txt --level <L>`. Every
init and every tick is identical:

| level | init msgs | ticks | tick msgs | | level | init msgs | ticks | tick msgs |
|---|---|---|---|---|---|---|---|---|
| Level_01 | 2,722 | 14,071 | 6,437 | | MG_01 | 923 | 15,645 | 22,287 |
| Level_02 | 1,359 | 15,791 | 2,390 | | MG_02 | 252 | 15,456 | 9,163 |
| Level_03 | 1,374 | 13,528 | 15,385 | | MG_03 | 661 | 15,587 | 20,375 |
| Level_04 | 714 | 12,466 | 26,415 | | MG_04 | 95 | 15,468 | 2,753 |
| Level_05 | 768 | 13,032 | 28,113 | | MG_05 | 917 | 15,206 | 20,007 |
| Level_06 | 1,537 | 13,472 | 28,796 | | MG_06 | 923 | 15,508 | 19,103 |
| Level_07 | 964 | 12,139 | 12,676 | | Garden | 470 | 15,738 | 2,009 |
| Level_08 | 2,342 | 11,836 | 13,575 | | | | | |

The `LvlMenu` loads before each level match too. When `--seconds` stops the game, the last tick of the trace is cut
short, so `tracecmp.py` leaves it out (it prints a note). MG_03 is the only level that used `RANDOM` in these runs
(18 seeds).

Without the `ev` lines the two streams diverge within the first ticks of `Level_01`, so the replay is what makes the
comparison meaningful. With no events, `ekorun` also runs 200 ticks of each of the 16 levels with no error and empty
stacks.

## 11. Open points

- The references cover the first ~2 minutes of each level, with the player standing still (nothing presses keys in
  the level). Script paths that need the player to move (most volume and collision triggers, level ends) are only
  covered where the level's own scripted cameras and NPCs trigger them.
- Where page 42 sits in the menu tree, and whether the level-select page 38 is locked until a level is reached (§9.1).
- The 21 unused opcodes are implemented from their handlers but untested against the original.
- What each message id means: the routing above names the handler for each range, not the meaning of each id. That
  comes with the classes in Phases 5–6, starting with the 1000-range switch `0x44aab0` and the instance vtable slot 15.
- The deferred-message path (`0x401b20`/`0x401b70`) and message 6 belong to the host and are not in `ekovm.c`. A port
  of the router must keep them.
