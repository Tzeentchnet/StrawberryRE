#!/usr/bin/env python3
# voicecmp.py - the voice and subtitle controller App+0x132c (0x4718b0 .. 0x471ec0) in the ORIGINAL Strawberry.exe and
# in StrawberryRE.exe --view, side by side. The original runs under tools/vmtrace.py (its level warp) with breakpoints
# on the line's start 0x471c80, the length 0x471bc0, the box's text 0x471de0, the end 0x471e60 and the holder's face
# calls 0x45cdb0 / 0x45cd60 made from the controller. StrawberryRE.exe --view LEVEL --time S --anim-log FILE writes the
# same lines (src/voice.c). Written for ROADMAP Phase 5 (docs/VOICE.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/voicecmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_01, Level_03, ... N: seconds of level time (default 25).
  Writes DIR/voice_orig_LEVEL.txt and DIR/voice_view_LEVEL.txt (default out/shots), then compares them.

Lines (time in 1/100 s of VM time):
  VSTART t line var     0x471c80: a voice line (message 1061 and the classes 321, 111, 0x4643b0 / 0x4649e0)
  VLEN t line var       0x471bc0: its length asked (message 1064)
  VSHOW t line 0        0x471de0: the box shows the line's text (and a queued line starts playing)
  VEND t state 0        0x471e60: the line's end asked, in that state (only 2 ends it)
  VTALK t holder card / VRESET t holder card    the holder's speaker talks (0x45cdb0) / is reset (0x45cd60)
The comparison folds the resets of consecutive frames into one VIDLE line (start .. end): the controller resets the
face every frame while no line is queued or playing."""
import argparse
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_START = 0x471c80    # ecx = controller, [esp+4] line, [esp+8] text 2, [esp+0xc] text 3, [esp+0x10] var
BP_LEN = 0x471bc0      # [esp+4] line, [esp+8] var
BP_SHOW = 0x471de0     # ecx = controller (+0x18 the line)
BP_END = 0x471e60      # ecx = controller (+0 the state)
BP_TALK = 0x45cdb0     # ecx = holder [0x558638]
BP_RESET = 0x45cd60
VOICE = (0x4718b0, 0x471ec0)


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def now():
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100 and not st['done']:
                st['done'] = True
                out.flush()
                dbg.kill()
            return t

        def live():
            return st['lvl'] and not st['done']

        def slot(o):
            return dbg.u32(o + 4) & 0xffffff if o else -1

        def i32(v):
            return v - (1 << 32) if v & 0x80000000 else v

        def on_start(ctx):
            if live():
                out.write('VSTART %d %d %d\n' % (now(), dbg.u32(ctx.Esp + 4), i32(dbg.u32(ctx.Esp + 0x10))))

        def on_len(ctx):
            if live():
                out.write('VLEN %d %d %d\n' % (now(), dbg.u32(ctx.Esp + 4), i32(dbg.u32(ctx.Esp + 8))))

        def on_show(ctx):
            if live():
                out.write('VSHOW %d %d 0\n' % (now(), dbg.u32(ctx.Ecx + 0x18)))

        def on_end(ctx):
            if live():
                out.write('VEND %d %d 0\n' % (now(), i32(dbg.u32(ctx.Ecx))))

        def face(tag):
            def f(ctx):
                if live() and VOICE[0] <= dbg.u32(ctx.Esp) < VOICE[1]:
                    h = ctx.Ecx
                    out.write('%s %d %d %d\n' % (tag, now(), slot(h), slot(dbg.u32(h + 0x288))))
            return f

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_START] = on_start
        dbg.pre_bps[BP_LEN] = on_len
        dbg.pre_bps[BP_SHOW] = on_show
        dbg.pre_bps[BP_END] = on_end
        dbg.pre_bps[BP_TALK] = face('VTALK')
        dbg.pre_bps[BP_RESET] = face('VRESET')

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_voice_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    """the V lines, with the resets of consecutive frames (at most 0.15 s apart) folded into VIDLE start end"""
    ev, idle = [], None
    for line in open(path):
        w = line.split()
        if not w or w[0] not in ('VSTART', 'VLEN', 'VSHOW', 'VEND', 'VTALK', 'VRESET') or len(w) < 3:
            continue
        tag, t, rest = w[0], int(w[1]), w[2:]
        if tag == 'VRESET':
            if idle and t - idle[1] <= 15:
                idle[1] = t
                continue
            if idle:
                ev.append(('VIDLE', idle[0], ['%d' % (idle[1] - idle[0] >= 15)]))
            idle = [t, t]
            continue
        ev.append((tag, t, rest))
    if idle:
        ev.append(('VIDLE', idle[0], ['%d' % (idle[1] - idle[0] >= 15)]))
    ev.sort(key=lambda e: e[1])
    return ev


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=25)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'voice_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'voice_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view],
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    print('%s: %d voice events in the original, %d in the viewer (VIDLE 1 = a run of resets, 0 = one)' % (
        a.level, len(o), len(v)))
    keyed = {}
    for e in v:
        keyed.setdefault((e[0], tuple(e[2])), []).append(e[1])
    same, diffs = 0, []
    for tag, t, rest in o:
        ts = keyed.get((tag, tuple(rest)))
        if ts:
            tv = ts.pop(0)
            same += 1
            diffs.append(tv - t)
            print('  %-7s %-20s orig %6.2f s  view %6.2f s  (%+.2f)' % (tag, ' '.join(rest), t / 100, tv / 100,
                                                                     (tv - t) / 100))
        else:
            print('  %-7s %-20s orig %6.2f s  view -' % (tag, ' '.join(rest), t / 100))
    for k, ts in keyed.items():
        for tv in ts:
            print('  %-7s %-20s orig -         view %6.2f s' % (k[0], ' '.join(k[1]), tv / 100))
    if diffs:
        print('%d of %d the same, viewer - original %+.2f .. %+.2f s' % (same, len(o), min(diffs) / 100,
                                                                       max(diffs) / 100))
    else:
        print('0 of %d the same' % len(o))


if __name__ == '__main__':
    main()
