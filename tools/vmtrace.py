#!/usr/bin/env python3
# vmtrace.py - run the original Strawberry.exe under tools/dbglib.py and log the script VM's message stream, ticks and
# level loads, in the format tools/ekovm.py --trace writes, so tools/tracecmp.py can diff them.
# Ported from jjmhalew/WoodyRE tools/wtrace.py (GPL-3.0-or-later). Changes: the Strawberry.exe addresses
# (docs/VM.md), messages logged where the queue is drained (so 1200..1300 are in the stream, unlike Woody's trace)
# plus the immediate SENDNOW path, a level warp through App::RequestLevel, the fatal-error logger.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/vmtrace.py [GAME_DIR] [--seconds N] [--out FILE] [--level NAME] [--quiet-ticks]
                              [--keys "T:KEY[:D] ..."] [--keys-vm] [--goto LEVEL] [--allow-pause] [--debug-heap]
  GAME_DIR defaults to game/. Starts GAME_DIR/Strawberry.exe with GAME_DIR as the working directory (it needs that,
  ROADMAP Q3), so the windowed d3d9 shim and StrawberryRE.ini there apply (SkipIntro=1 saves ~30 s).
  --level MG_03 (or Level_05, Garden, ...): warp. The first time the game asks for a playable level
  (App::RequestLevel 0x407910, e.g. "new game" -> Level_01), the request is rewritten to that level with the
  arguments the game's own level-select page (menu page 38, 0x408f96) passes for it. Implies --goto LEVEL.
  Every RequestLevel call is logged as a "# RequestLevel" line.
  --quiet-ticks: leave out TICK lines of ticks that sent nothing (keeps traces of idle scenes short).
  The game stops running while its window is not the active one (WinMain 0x4094d0 waits in WaitMessage); the tracer
  keeps it active (WndProc 0x409e92 stores WM_ACTIVATEAPP's wParam: it is made 1), so it runs behind other windows.
  --allow-pause leaves that alone.
  The game runs with _NO_DEBUG_HEAP=1, as it does outside a debugger: started under one, Windows' heap fills new
  blocks with 0xbaadf00d, and the game reads some memory it never sets (the NPC follower's +0x19, docs/NPC.md §8).
  --debug-heap keeps the debugger's heap.
  --goto Level_01: the way a player gets there: "confirm" every 3 s from the first INIT until that level's code is
  loaded and its VM has ticked twice (language screen, title, main menu, new game: the defaults lead to Level_01; a
  warped level also has a "confirm to start" screen). It answers the menus' own test
  Input::Pressed(6 or 0xb) 0x484210 with yes, once per 3 s, so it needs neither focus nor DirectInput, and load times that
  vary from run to run do not matter.
  --keys: synthetic keyboard. KEY (RETURN, ESCAPE, UP, DOWN, LEFT, RIGHT, SPACE, or a DIK scancode in hex) is held
  from T to T+D seconds (default 0.15) after the first INIT. The keyboard poll 0x4847e0 is made to succeed and its
  GetDeviceState buffer gets the key, so the window needs no focus (the device is DISCL_FOREGROUND) and the real
  keyboard is ignored while the tracer runs. The game pauses the VM while a menu is up (the language screen at every
  start, docs/VM.md §5): "--keys 3:RETURN" picks the highlighted language.
  --keys-vm: T counts in seconds of the level's VM time ([0x51f5d4] / 100) instead, and only once --goto (or
  --level) has seen the level running, so a run of StrawberryRE.exe --view --press-vm gets the same input (her walk,
  tools/movecmp.py --keys).

Lines:
  LOAD <path>                  VM::LoadCode 0x447b20 (the level's code file)
  INIT time=<1/100 s>          VM::InitPass1 0x447e60 (the discarded first pass; round 2 follows object by object)
  TICK time=<1/100 s> frame=N  VM::Tick 0x447880 (time is the value set after the previous tick, docs/VM.md §2)
    SEND id [args]             a queued record, at the drain loop 0x40265e (init round 2 and every frame)
    SENDNOW id [args]          an immediate record (op 64), at its callback 0x4036f0
  # GAP <a> <b>                the level's VM ticked at a, then next at b > a + 1: a long frame (the music's start,
                               the tracer), so the times between never ticked (docs/VM.md §5). Written whatever
                               --quiet-ticks; StrawberryRE.exe --view --vm-gaps reads them (stall_args below)
  TICKEND                      VM::Tick has returned (0x402608 in Game::VMFrame); left out with --quiet-ticks for a
                               tick that sent nothing
  RAND <seed>                  a RANDOM op (0x4493b4): the CRT rand() seed before its draw, which the engine also
                               moves, so ekorun replays it
  EV <name> <a> <b>            an engine -> VM call (SetVar from outside the VM, volume/collision events, msgmask,
                               leave-all, cancel delays), the names src/ekorun.c replays (EVENTS below)
  # ...                        everything else (file opens, each format string of the game's logger 0x42de10 once,
                               exceptions)
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dbglib import Debugger  # noqa: E402

BP_DRAIN = 0x40265e        # in Game::DrainMessages 0x402640: esi = record (after the call to Queue::Get 0x4498e0)
BP_SENDNOW = 0x4036f0      # Game::OnSendNow(record*), installed with VM::SetSendNow 0x449820
BP_TICK = 0x447880         # VM::Tick
BP_TICKEND = 0x402608      # Game::VMFrame 0x402600, right after its call to VM::Tick
BP_RANDOM = 0x4493b4       # VM::Op_RANDOM 0x449390, at its call to the CRT rand() 0x49ec88
BP_PANEL = 0x44ed8e        # the panel 0x44eba0, at its one rand() (0x41ffd0(-300, -5): a sparkle's new counter)
BP_UTDT = 0x402521         # App::UpdateTime 0x402470 right after it stored the frame's dt (+0x28, 0x40251e)
VAR_HOLDRAND = 0x4d2470    # the CRT rand() seed; the engine draws from it too (0x41ffb0..0x420011)
BP_LOAD = 0x447b20         # VM::LoadCode(const char *path)
BP_INIT = 0x447e60         # VM::InitPass1
BP_LOGGER = 0x42de10       # the game's printf-style error logger ("ERREUR FATALE ...")
BP_ACTIVATE = 0x409e92     # WndProc, WM_ACTIVATEAPP: mov [0x4d62dc], edi (the app-is-active flag)
BP_ACTION = 0x484210       # Input::Pressed(action): true once when the action's key goes down (the menus ask this)
CONFIRM = (6, 0xb)         # confirm: 6 in the menu widget 0x44dee2 (0xb or 6 for its kind-1 items), 0xb in 0x408000
MENU_CALLERS = ((0x408000, 0x40913c),   # the game-state machine (title, language screen)
                (0x44ddc0, 0x44df40),   # the menu widget's input method (actions 0..3 move, 6 confirm, 7 back)
                (0x477c40, 0x477d30),   # page 0x21's update (the seeds of the level: confirm)
                (0x4773c0, 0x4774b0))   # page 0x29's update (a recipe: confirm after the warning, left, right)
BP_KEYPOLL = 0x48480d      # Keyboard::Poll 0x4847e0, right after IDirectInputDevice8::GetDeviceState(256, buf)
KEYBUF_ESP = 8             # buf is at [esp+8] there
DIK = {'ESCAPE': 0x01, 'RETURN': 0x1c, 'SPACE': 0x39, 'UP': 0xc8, 'DOWN': 0xd0, 'LEFT': 0xcb, 'RIGHT': 0xcd,
       'LCONTROL': 0x1d, 'LSHIFT': 0x2a, 'TAB': 0x0f}
VAR_TIME = 0x51f5d4
CLOCK = 0x50d174           # the clock: +0x20 the game's clock, +0x28 the frame's dt (App::UpdateTime 0x402470)
VAR_FRAME = 0x4cb454
LEVEL_TABLE = 0x4c585c     # 18 pointers to "\StrawData\<lvl>\<lvl>.gel"; 0..14 playable, 15..17 are LvlMenu
PLAYABLE = 15
BP_REQLEVEL = 0x407910     # App::RequestLevel(float fade, int level, int mode, int page), thiscall, ret 0x10
# (mode, page) that menu page 38 (the level-select page, 0x408f96) passes for each level index (docs/VM.md §9)
WARP_ARGS = {0: (0, 0x20), 1: (1, 1), 2: (0, 0x20), 3: (0, 0x20), 4: (0, 0x20), 5: (0, 0x20), 6: (0, 0x20),
             7: (0, 0x20), 8: (0, 0x20), 9: (0, 0x20), 10: (0, 0x20), 11: (0, 0x20), 12: (1, 1), 13: (0, 0x20),
             14: (1, 1)}

# engine -> VM entry points (docs/VM.md §5): address -> (name, how to read a, b)
#   'ab': cdecl (a, b);  'a': cdecl (a), b = 0;  'rec': the 0x449840 table handlers (record*, args*): vol = args[1], actor = args[2]
EVENTS = {
    0x4493e0: ('setvar', 'ab'),        # SetVar(var, value); STOREVAR's own call (from 0x448400) is left out
    0x449950: ('volenter', 'rec'), 0x4499c0: ('volin', 'rec'), 0x449a20: ('volleave', 'rec'),
    0x449ab0: ('pvolenter', 'ab'), 0x449af0: ('pvolin', 'ab'), 0x449b30: ('pvolleave', 'ab'),
    0x449b70: ('pcolpress', 'ab'), 0x449bb0: ('pcolin', 'ab'), 0x449bf0: ('pcolunpress', 'ab'),
    0x449c30: ('colpress', 'ab'), 0x449c70: ('colin', 'ab'), 0x449cb0: ('colunpress', 'ab'),
    0x4495a0: ('maskset', 'ab'), 0x4495e0: ('maskclear', 'ab'),
    0x449730: ('leaveall', 'a'), 0x449e40: ('canceldelays', 'a'),
}
VM_HANDLERS = (0x448380, 0x4493e0)     # return addresses inside the opcode handlers: the VM's own calls

IAT = {0x4bb050: 'CreateFileA', 0x4bb14c: 'MessageBoxA', 0x4bb040: 'LoadLibraryA', 0x4bb0d0: 'CreateProcessA',
       0x4bb108: 'ExitProcess'}


VAR_CODE = 0x51f600        # the loaded code file (VM::LoadCode); its string pointers are filled in place (0x447d75)
_strings = {'base': None, 'ptrs': {}}


def string_ptrs(dbg):
    """{char* -> index} of the current level's strings, as PUSHSTR pushes them (ekorun prints EKO_STR_TAG | index)."""
    base = dbg.u32(VAR_CODE)
    if base != _strings['base']:
        hdr = dbg.read(base, 48) if base else b''
        ptrs = {}
        if len(hdr) == 48:
            nstr, str_off = struct.unpack_from('<2I', hdr, 32)
            raw = dbg.read(base + 4 * str_off, 4 * nstr) if 0 < nstr < 10000 else b''
            ptrs = {p: i for i, p in enumerate(struct.unpack('<%dI' % (len(raw) // 4), raw))}
        _strings.update(base=base, ptrs=ptrs)
    return _strings['ptrs']


def fmt_arg(x, strs):
    if x in strs:
        return "'str:%d'" % strs[x]
    if x >= 0x1000000:
        return "'0x%x'" % x
    return "'%d'" % struct.unpack('<i', struct.pack('<I', x))[0]


def fmt_record(dbg, rec):
    b = dbg.read(rec, 48)
    if len(b) < 48:
        return None
    w = struct.unpack('<12I', b)
    mid, nargs = w[0], min(w[1], 10)
    strs = string_ptrs(dbg) if any(x >= 0x1000000 for x in w[2:2 + nargs]) else {}
    return '%u [%s]' % (mid, ', '.join(fmt_arg(x, strs) for x in w[2:2 + nargs]))


def log_times(path):
    """the VM times (1/100 s) of a compare tool's log of the original: each line's first or second field"""
    r = set()
    with open(path, encoding='utf-8', errors='replace') as f:
        for ln in f:
            p = ln.split()
            for x in p[:2]:
                if x.isdigit():
                    r.add(int(x))
                    break
    return r


def twice_at_10(seq):
    """seq: the level's (time, frame) of its TICK lines. After the level's load the VM ticks at 0 (MainLoad), at 0
    again (the first frame of the game, or the one that closes page 0x20), then at 10 at the end of the frame between
    them (docs/VM.md 5). That frame sets the next tick's time from its clock: on most runs it lasts the machine's
    0.006 .. 0.008 s and the VM ticks at 10 once more, the frame after it carrying the jump (Level_02: 0, 10, 10, 15);
    or it is itself the tracer's long frame (MG_01: 0, 10, 14). True for the first. --quiet-ticks leaves out a tick
    that sent nothing: a frame count that skips one after the tick at 10 is taken as a second tick at 10"""
    z = next((k for k, (t, _) in enumerate(seq) if t == 0), None)   # MainLoad's (an earlier level's last may precede)
    i = None if z is None else next((k for k in range(z, len(seq)) if seq[k][0] >= 10), None)
    if i is None or i + 1 >= len(seq) or seq[i][0] != 10:
        return False
    (t0, f0), (t1, f1) = seq[i], seq[i + 1]
    return t1 == 10 or (f0 >= 0 and f1 > f0 + 1)


def level_gaps(trace, level, log=None):
    """[(a, b)]: the VM times a .. b of LEVEL's run between which the original did not tick (a >= 10), and where they
    came from. From the trace's '# GAP' lines after the level's last LOAD; a trace from before them (2026-12-09) has
    only its TICK lines, which --quiet-ticks thins out, so the gaps come from those and the times of the tool's own
    log of the same run (log): exact where that logs every frame (camcmp's CAM, movecmp's POS, mgcmp, toolcmp), so only
    the gaps of at most 11 between 10 VM times on each side that are 6 of 10 seen are kept.
    (10, 10) is not a gap: the original ticked twice at 10 (twice_at_10), so its frame between the ticks at 0 and 10
    was short and the next one carries the jump from 10"""
    want = ('\\%s\\code' % level).lower()
    lvl = on = False   # the level's last load; a later load of another level ends it
    gaps, ticks, seq = [], set(), []
    with open(trace, encoding='utf-8', errors='replace') as f:
        for ln in f:
            if ln.startswith('LOAD '):
                on = ln.rstrip().lower().endswith(want)
                if on:
                    lvl, gaps, ticks, seq = True, [], set(), []
                continue
            if not on:
                pass
            elif ln.startswith('# GAP '):
                p = ln.split()
                gaps.append((int(p[2]), int(p[3])))
            elif ln.startswith('TICK time='):
                p = ln.split()
                ticks.add(int(p[1][5:]))
                seq.append((int(p[1][5:]), int(p[2][6:]) if p[2].startswith('frame=') else -1))
    if not lvl:
        return [], 'no LOAD of %s in %s' % (level, trace)
    twice = [(10, 10)] if twice_at_10(seq) else []
    if gaps:
        return twice + [g for g in gaps if g[0] >= 10], 'its GAP lines'
    have = ticks | (log_times(log) if log and os.path.exists(log) else set())
    times = sorted(have)
    have |= set(range(1, 10))   # never ticked: the level's first frame (docs/VM.md 5)

    def dense(lo, hi):   # the original's frames seen at 6 of these 10 VM times
        return sum(1 for x in range(lo, hi) if x in have) >= 6

    # a frame lasts at most 0.1 s ([0x4bb240], docs/ANALYSE.md 4.2), so a longer gap is a stretch neither logged
    gaps = [(p, t) for p, t in zip(times, times[1:])
            if t > p + 1 and p >= 10 and t - p <= 11 and dense(p - 10, p) and dense(t + 1, t + 11)]
    return twice + gaps, 'its TICK lines and %s (an older trace: the gaps where they log every frame)' % os.path.basename(log or '-')


def add_stalls_arg(ap):
    ap.add_argument('--stalls', action='store_true',
                    help="the viewer skips the VM ticks the original's run skipped (its long frames: the music's "
                         'start, the tracer), read from its vmtrace log (StrawberryRE.exe --vm-gaps)')
    ap.add_argument('--frames', action='store_true',
                    help="the viewer runs the original's run's frames, their VM times and dt (StrawberryRE.exe "
                         "--vm-frames), from its vmtrace log's '# F' lines or the tool's own log (frame_args)")
    ap.add_argument('--frames-label', action='store_true', help=argparse.SUPPRESS)


def level_frames(trace, level):
    """[(time, dt, clock)]: LEVEL's frames in its run's vmtrace log ('# F' lines after the level's last LOAD), from the
    one before the first at 10 (the frame that closes page 0x20, or the load's) on; [] for a trace from before them
    (2026-12-11). The clock is [0x50d174]+0x20 in that frame (its start + its dt), what the animations' clock reads;
    since 2026-12-19 a fourth field is the CRT's holdrand [0x4d2470] as the frame's tick starts (VM::Tick 0x447880),
    which the viewer's --vm-frames sets at its tick at 0 and checks at the later ones (VFSEED / VFRAND lines), and a
    fifth the panel's rand() draws since the tick before (0x44eba0: page 0x20's sparkles, which the viewer draws in
    their place, before the NPCs' first step)"""
    return level_frames_page(trace, level)[0]


def level_frames_page(trace, level):
    """level_frames' frames, and the frames before the tick at 0 [(dt, panel)]: the '# U' lines (since 2026-12-19,
    step 188) before the closing frame's tick at 0, the load's frame (0.1 s), page 0x20's frames and the one that closes
    it (or the load's alone without the page); panel the panel's draws in that frame (the next line's count)"""
    want = ('\\%s\\code' % level).lower()
    on, fr, us = False, [], []
    with open(trace, encoding='utf-8', errors='replace') as f:
        for ln in f:
            if ln.startswith('LOAD '):
                on = ln.rstrip().lower().endswith(want)
                if on:
                    fr, us = [], []
            elif on and ln.startswith('# F '):
                p = ln.split()
                fr.append((int(p[2]), float(p[3])) + ((float(p[4]),) if len(p) > 4 else ()) + tuple(int(x) for x in p[5:7]))
            elif on and ln.startswith('# U '):
                p = ln.split()
                us.append((len(fr), float(p[2]), int(p[3])))
    k = max(0, next((k for k, q in enumerate(fr) if q[0] >= 10), len(fr)) - 1)
    if fr and len(fr[k]) > 4:   # the panel's draws of all the page's frames, in the one that closes it
        fr[k] = fr[k][:4] + (sum(q[4] for q in fr[:k + 1] if len(q) > 4),)
    pre = [u for u in us if u[0] <= k]   # the frames before the closing frame's tick at 0 (fr[k])
    page = [(pre[j][1], us[j + 1][2] if j + 1 < len(us) else 0) for j in range(len(pre))]
    return fr[k:], page


def log_frames(log):
    """[(time, dt)]: the frames of a tool's log of the original that logs every frame (movecmp's POS lines: the start
    of her update), from the one before the first at 10 on. The line's dt is the game's [0x55a110], which 0x487a70 sets later in
    Game::Frame: the frame before's; the frame's own (App::UpdateTime's) is the next line's. mgcmp's MG lines (the ride's
    frame 0x47e2f0, after 0x487a70) have the frame's own: their labels are floor(100 x the sum of the dts before)"""
    fr, mg = [], False
    with open(log, encoding='utf-8', errors='replace') as f:
        for ln in f:
            if ln.startswith('POS ') and ' dt=' in ln:
                p = ln.split()
                fr.append((int(p[1]), float(p[-1][3:])))
            elif ln.startswith('MG ') and ' dt=' in ln:
                mg = True
                fr.append((int(ln.split()[1]), float(ln.split(' dt=')[1].split()[0])))
    if not mg:
        fr = [(t, d) for (t, _), (_, d) in zip(fr, fr[1:])]
    return fr[max(0, next((k for k, (t, _) in enumerate(fr) if t >= 10), len(fr)) - 1):]


def frame_args(a, orig):
    """with --frames, the viewer's arguments that run the original's frames (--vm-frames and a file of 'time dt'
    lines, DIR/frames_<x>_<tag>.txt, with the frame's clock as a third column from a vmtrace log): from the run's
    vmtrace log, else from the tool's log where it has them"""
    d, base = os.path.split(orig)
    x, tag = base[:-4].split('_orig_', 1)
    trace = next((p for p in (os.path.join(d, 'trace_%s_%s.txt' % (x, tag)), os.path.join(d, 'trace_%s_%s.txt' % (x, a.level)))
                  if os.path.exists(p)), None)
    (fr, page), src = (level_frames_page(trace, a.level), 'its # F lines') if trace else (([], []), '-')
    if not fr and os.path.exists(orig):
        fr, src = log_frames(orig), 'the dt of %s' % base
    if not fr:
        print('--frames: no frames of the original for %s: the viewer ticks every 0.01 s' % base)
        return []
    path = os.path.join(d, 'frames_%s_%s.txt' % (x, tag))
    with open(path, 'w') as f:
        f.writelines('P %.9g %d\n' % q for q in page)   # the frames before the tick at 0 (the viewer's page_frames)
        f.writelines(' '.join(['%d' % q[0]] + ['%.9g' % x for x in q[1:3]] + ['%d' % x for x in q[3:]]) + '\n' for q in fr)
    print("--frames: %d frames of the original (%s), %d VM times" % (len(fr), src, len(set(q[0] for q in fr))))
    return ['--vm-frames', path] + (['--vm-frames-label'] if getattr(a, 'frames_label', False) else [])


def stall_args(a, orig):
    """with --stalls, the viewer's arguments that skip the ticks the original's run skipped: --vm-gaps and a file of
    them. orig is the tool's log of the original (DIR/<x>_orig_<tag>.txt); its run's vmtrace log is DIR/trace_<x>_<tag>.txt
    (or DIR/trace_<x>_<LEVEL>.txt). The gaps go to DIR/gaps_<x>_<tag>.txt, with a line '10 10' when the run ticked twice
    at 10 (twice_at_10)"""
    if getattr(a, 'frames', False):
        return frame_args(a, orig)
    if not getattr(a, 'stalls', False):
        return []
    d, base = os.path.split(orig)
    x, tag = base[:-4].split('_orig_', 1)
    trace = next((p for p in (os.path.join(d, 'trace_%s_%s.txt' % (x, tag)), os.path.join(d, 'trace_%s_%s.txt' % (x, a.level)))
                  if os.path.exists(p)), None)
    if not trace:
        print('--stalls: no trace_%s_%s.txt next to %s: the viewer ticks every 0.01 s' % (x, tag, base))
        return []
    gaps, src = level_gaps(trace, a.level, orig)
    path = os.path.join(d, 'gaps_%s_%s.txt' % (x, tag))
    with open(path, 'w') as f:
        f.writelines('%d %d\n' % g for g in gaps)
    print("--stalls: %d gaps in the original's ticks (%s), %d VM times not ticked; the first: %s"
          % (len(gaps), src, sum(q - p - 1 for p, q in gaps if q > p), ' '.join('%d->%d' % g for g in gaps[:6]) or '-'))
    return ['--vm-gaps', path]


def main(argv=None, setup=None):
    # setup(dbg, args), if given, runs before the game starts: other probes add their own breakpoints there
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('gamedir', nargs='?', default=os.path.join(os.path.dirname(here), 'game'))
    ap.add_argument('--seconds', type=float, default=0)
    ap.add_argument('--out', default='-')
    ap.add_argument('--level')
    ap.add_argument('--quiet-ticks', action='store_true')
    ap.add_argument('--keys', default='')
    ap.add_argument('--keys-vm', action='store_true')
    ap.add_argument('--allow-pause', action='store_true')
    ap.add_argument('--goto')
    ap.add_argument('--debug-heap', action='store_true')
    a = ap.parse_args(argv)
    if not a.debug_heap:
        os.environ['_NO_DEBUG_HEAP'] = '1'   # inherited by the game (CreateProcessA with no environment block)
    keys = []
    for item in a.keys.split():
        parts = item.split(':')
        k = DIK.get(parts[1].upper()) if parts[1].upper() in DIK else int(parts[1], 16)
        keys.append((float(parts[0]), float(parts[2]) if len(parts) > 2 else 0.15, k))
    out = sys.stdout if a.out == '-' else open(a.out, 'w', encoding='utf-8', buffering=1)
    gamedir = os.path.abspath(a.gamedir)
    exe = os.path.join(gamedir, 'Strawberry.exe')
    dbg = Debugger(exe, gamedir, out)
    st = {'tick': None, 'init': None, 'held': (), 'goto': bool(a.goto), 'mark': 0, 'arrived': None, 'prev': None,
          'panel': 0, 'upanel': 0, 'page': False, 'seen0': False}

    def flush_tick():
        # with --quiet-ticks the TICK line is written only once the tick sends something
        if st['tick'] is not None:
            dbg.log(st['tick'])
            st['tick'] = None

    def on_drain(ctx):
        s = fmt_record(dbg, ctx.Esi)
        if s:
            flush_tick()
            dbg.log('  SEND ' + s)
            dbg.nmsg += 1

    def on_sendnow(ctx):
        s = fmt_record(dbg, dbg.u32(ctx.Esp + 4))
        if s:
            flush_tick()
            dbg.log('  SENDNOW ' + s)
            dbg.nmsg += 1

    def on_tick(ctx):
        dbg.ntick += 1
        line = 'TICK time=%s frame=%s t=%.3f' % (dbg.u32(VAR_TIME), dbg.u32(VAR_FRAME), time.perf_counter() - dbg.t0)
        t, prev = dbg.u32(VAR_TIME), st['prev']
        if prev is not None and prev + 1 < t < prev + 1000:   # not the first tick of a level, which may still see
            dbg.log('# GAP %d %d' % (prev, t))                # the last level's time (below 0 or far ahead)
        st['prev'] = t
        clk = dbg.u32(CLOCK)   # the frame's dt and clock (App::UpdateTime 0x402470), whatever --quiet-ticks
        if clk:
            # the CRT's seed as the tick starts, and the panel's draws since the last tick (a menu page's sparkles: page
            # 0x20's frames, which the viewer does not draw, draw a machine-timed count)
            dbg.log('# F %d %.9g %.9g %d %d' % ((t,) + struct.unpack('<2f', dbg.read(clk + 0x28, 4) + dbg.read(clk + 0x20, 4))
                                                + (dbg.u32(VAR_HOLDRAND), st['panel'])))
        st['panel'] = 0
        if t == 0:
            st['seen0'] = True
        elif st['seen0'] and 10 <= t < 1000000:   # the level's first frames are over (the page's, the closing one,
            st['page'] = False                    # the second; a level's first tick may see the last one's time)
        if a.quiet_ticks:
            st['tick'] = line
        else:
            dbg.log(line)
        # --goto keeps confirming after the load until the level's VM runs: a level started from the level-select
        # page first shows menu page 32 ("confirm to start"), and the VM does not tick while a menu is up
        if st['goto'] and st['arrived'] is not None and dbg.ntick - st['arrived'] >= 2:
            st['goto'] = False
            dbg.log('# --goto: %s is running, no more keys' % a.goto)

    def on_tickend(ctx):
        # the EV lines after it come from the host, not from inside the tick (tracecmp.py writes them as evh)
        if st['tick'] is None:
            dbg.log('TICKEND')

    def on_panel(ctx):
        st['panel'] += 1
        st['upanel'] += 1

    def on_utdt(ctx):
        # from a level's load to its tick at 10, each frame's dt as App::UpdateTime stores it and the panel's draws
        # since the last of these lines (the frame before's): page 0x20's frames, whose clock dt the gas jets read
        if st['page']:
            dbg.log('# U %.9g %d' % (struct.unpack('<f', dbg.read(dbg.u32(CLOCK) + 0x28, 4))[0], st['upanel']))
        st['upanel'] = 0

    def on_random(ctx):
        flush_tick()
        dbg.log('RAND %d' % dbg.u32(VAR_HOLDRAND))

    def on_load(ctx):
        path = dbg.cstr(dbg.u32(ctx.Esp + 4))
        dbg.log('LOAD %s' % path)
        st['prev'] = None
        st['panel'] = 0
        st['upanel'], st['page'], st['seen0'] = 0, True, False
        if a.goto and st['arrived'] is None and ('\\%s\\' % a.goto).lower() in path.lower():
            st['arrived'] = dbg.ntick
            dbg.log('# --goto: %s loaded' % a.goto)

    def on_init(ctx):
        dbg.log('INIT time=%s' % dbg.u32(VAR_TIME))
        if st['init'] is None:
            st['init'] = time.perf_counter()

    def on_keypoll(ctx):
        if st['init'] is None:
            return
        if a.keys_vm:
            if st['arrived'] is None or st['goto']:
                return
            t = dbg.u32(VAR_TIME) / 100.0
        else:
            t = time.perf_counter() - st['init']
        held = tuple(k for t0, d, k in keys if t0 <= t < t0 + d)
        if held != st['held']:
            dbg.log('# keys %s at %.2f s' % (' '.join('%02x' % k for k in held) or '-', t))
            st['held'] = held
        if held or st.get('owned'):
            # once a key was given the buffer stays ours: GetDeviceState fails without the focus, and the game, which
            # then only re-acquires, would keep the last keys down after the release
            st['owned'] = True
            buf = ctx.Esp + KEYBUF_ESP
            state = bytearray(256)
            for k in held:
                state[k] = 0x80
            dbg.write(buf, bytes(state))
            ctx.Eax = 0               # DI_OK: the mapping loop runs instead of Acquire (dbglib writes ctx back)

    def on_action(ctx):
        # --goto: the first menu "confirm" test (Input::Pressed(6 or 0xb)) after each 3 s mark answers yes, once
        if not st['goto'] or st['init'] is None or dbg.u32(ctx.Esp + 4) not in CONFIRM:
            return None
        ret = dbg.u32(ctx.Esp)
        if not any(lo <= ret < hi for lo, hi in MENU_CALLERS):
            return None                           # e.g. 0x403fd9, the in-game test that runs first every frame
        mark = int((time.perf_counter() - st['init']) // 3)
        if mark <= st['mark']:
            return None
        st['mark'] = mark
        dbg.log('# --goto: confirm at %.2f s (caller %08x)' % (time.perf_counter() - st['init'], dbg.u32(ctx.Esp)))
        return dbg.stdcall_return(ctx, 1, 1)      # thiscall, ret 4

    seen_fmt = set()

    def on_logger(ctx):
        # the logger also prints per-frame debug values (camera, particles): each format string once
        p = dbg.u32(ctx.Esp + 4)
        if p and 0x400000 <= p < 0x600000 and p not in seen_fmt:
            seen_fmt.add(p)
            dbg.log('# LOG %s' % dbg.cstr(p, 300).rstrip())

    def on_createfile(ctx):
        dbg.log('# CreateFileA %s' % dbg.cstr(dbg.u32(ctx.Esp + 4)))

    def on_msgbox(ctx):
        dbg.log('# MessageBoxA text=%r caption=%r -> auto OK'
                % (dbg.cstr(dbg.u32(ctx.Esp + 8)), dbg.cstr(dbg.u32(ctx.Esp + 12))))
        return dbg.stdcall_return(ctx, 4, 1)

    def on_loadlib(ctx):
        dbg.log('# LoadLibraryA %s' % dbg.cstr(dbg.u32(ctx.Esp + 4)))

    def on_createproc(ctx):
        p1, p2 = dbg.u32(ctx.Esp + 4), dbg.u32(ctx.Esp + 8)
        dbg.log('# CreateProcessA %s %s' % (dbg.cstr(p1) if p1 else '', dbg.cstr(p2) if p2 else ''))

    def on_exit(ctx):
        dbg.log('# ExitProcess %d' % dbg.u32(ctx.Esp + 4))

    warp = {'to': None}
    if a.level:
        import pefile
        pe = pefile.PE(exe, fast_load=True)
        img = pe.get_memory_mapped_image()
        table = struct.unpack_from('<%dI' % PLAYABLE, img, LEVEL_TABLE - 0x400000)
        want = (r'\StrawData\%s\%s.gel' % (a.level, a.level)).lower().encode()
        match = [i for i, p in enumerate(table)
                 if img[p - 0x400000:p - 0x400000 + len(want) + 1].lower() == want + b'\0']
        if not match:
            sys.exit('unknown level %s (Level_01..Level_08, MG_01..MG_06 or Garden)' % a.level)
        warp['to'] = match[0]
        if not a.goto:
            a.goto = a.level
            st['goto'] = True

    def on_reqlevel(ctx):
        lvl, mode, page = dbg.u32(ctx.Esp + 8), dbg.u32(ctx.Esp + 12), dbg.u32(ctx.Esp + 16)
        dbg.log('# RequestLevel level=%d mode=%d page=%d (caller %08x)' % (lvl, mode, page, dbg.u32(ctx.Esp)))
        if warp['to'] is not None and lvl < PLAYABLE:
            to = warp['to']
            m, p = WARP_ARGS[to]
            dbg.write(ctx.Esp + 8, struct.pack('<3I', to, m, p))
            dbg.log('# --level: rewritten to level=%d mode=%d page=%d (%s)' % (to, m, p, a.level))
            warp['to'] = None

    def make_event(name, how):
        def on_event(ctx):
            ret = dbg.u32(ctx.Esp)
            if VM_HANDLERS[0] <= ret < VM_HANDLERS[1]:
                return
            if how == 'rec':
                args = dbg.u32(ctx.Esp + 8)
                a, b = dbg.u32(args + 4), dbg.u32(args + 8)
            else:
                a, b = dbg.u32(ctx.Esp + 4), (dbg.u32(ctx.Esp + 8) if how == 'ab' else 0)
            flush_tick()
            dbg.log('EV %s %d %d' % (name, a, b))
        return on_event

    def on_activate(ctx):
        if ctx.Edi == 0:
            ctx.Edi = 1               # also what DefWindowProc gets: harmless for WM_ACTIVATEAPP

    if not a.allow_pause:
        dbg.pre_bps[BP_ACTIVATE] = on_activate
    for addr, (name, how) in EVENTS.items():
        dbg.pre_bps[addr] = make_event(name, how)
    if keys:
        dbg.pre_bps[BP_KEYPOLL] = on_keypoll
    if a.goto:
        dbg.pre_bps[BP_ACTION] = on_action
    dbg.pre_bps[BP_REQLEVEL] = on_reqlevel
    dbg.pre_bps.update({BP_DRAIN: on_drain, BP_SENDNOW: on_sendnow, BP_TICK: on_tick, BP_TICKEND: on_tickend, BP_RANDOM: on_random,
                        BP_LOAD: on_load, BP_PANEL: on_panel, BP_UTDT: on_utdt,
                        BP_INIT: on_init, BP_LOGGER: on_logger})
    names = {'CreateFileA': on_createfile, 'MessageBoxA': on_msgbox, 'LoadLibraryA': on_loadlib,
             'CreateProcessA': on_createproc, 'ExitProcess': on_exit}
    dbg.iat_bps.update({slot: names[n] for slot, n in IAT.items()})
    if setup:
        setup(dbg, a)
    try:
        dbg.run(a.seconds)
    except KeyboardInterrupt:
        dbg.kill()
    finally:
        out.flush()


if __name__ == '__main__':
    main()
