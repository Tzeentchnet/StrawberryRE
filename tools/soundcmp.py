#!/usr/bin/env python3
# soundcmp.py - the sound manager [0x50ba54] (docs/SOUND.md) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe
# --view, side by side. The original runs under tools/vmtrace.py (its level warp) with breakpoints on the music
# stream's play 0x42d300, stop 0x42d420, pause 0x42d4d0, resume 0x42d570 and multiplier 0x42da00, the voice stream's
# queue 0x42d8d0, play 0x42d910 and stop 0x42da50, the voices' submit 0x42dd00 (the sample's id from the bank lookup
# 0x4282c0 just before it) and the sound events' queue 0x456200. StrawberryRE.exe --view LEVEL --time S --anim-log
# FILE writes the same lines (src/sound.c). Written for ROADMAP Phase 6.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/soundcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 30).
  Writes DIR/sound_orig_LEVEL.txt and DIR/sound_view_LEVEL.txt (default out/shots), then compares them.

Lines (time in 1/100 s of VM time; floats to two decimals):
  t SPLAY id vol pitch loop 3d group [voice]   0x42dd00: a voice played (the pitch after a length to fit, the loop
                                               time when it loops, 3D or 2D, the group)
  t SQUEUE id          0x456200: a sound event queued
  t MPLAY i loop / MSTOP t / MPAUSE t / MRESUME t / MDUCK mult t    the music stream
  t VQUEUE i / VPLAY i / VSTOP t                                    the voice stream
The comparison matches each original line with the viewer's first unmatched line of the same content."""
import argparse
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

MGR = 0x50ba54
BP_MPLAY, BP_MSTOP, BP_MPAUSE, BP_MRESUME, BP_MDUCK = 0x42d300, 0x42d420, 0x42d4d0, 0x42d570, 0x42da00
BP_VQUEUE, BP_VPLAY, BP_VSTOP = 0x42d8d0, 0x42d910, 0x42da50
BP_SUBMIT, BP_LOOKUP, BP_QUEUE, BP_HELPER = 0x42dd00, 0x4282c0, 0x456200, 0x45f000
TAGS = ('SPLAY', 'SQUEUE', 'MPLAY', 'MSTOP', 'MPAUSE', 'MRESUME', 'MDUCK', 'VQUEUE', 'VPLAY', 'VSTOP')


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'id': 0}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def f32(addr):
            return struct.unpack('<f', struct.pack('<I', dbg.u32(addr)))[0]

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

        def put(fmt, *v):
            if live():
                out.write(('%d ' + fmt + '\n') % ((now(),) + v))

        def i32(v):
            return v - (1 << 32) if v & 0x80000000 else v

        def arg(ctx, k):
            return dbg.u32(ctx.Esp + 4 + 4 * k)

        def farg(ctx, k):
            return f32(ctx.Esp + 4 + 4 * k)

        def on_lookup(ctx):
            st['id'] = arg(ctx, 0)

        def on_helper(ctx):   # 0x45f000: who asked (through 0x45eec0 .. 0x45efc0, their caller)
            r = dbg.u32(ctx.Esp)
            st['by'] = dbg.u32(ctx.Esp + 0x24) if 0x45eec0 <= r < 0x45f000 else r

        def on_submit(ctx):
            v, smp = ctx.Ecx, arg(ctx, 0)
            if not smp or not live():
                return
            hdr = dbg.u32(smp)
            frames, rate = dbg.u32(hdr + 0x10), dbg.u32(dbg.u32(hdr + 0x18) + 8)
            flags, pitch, tdur = dbg.u32(v), f32(v + 0x50), f32(v + 0x60)
            if tdur != 0 and rate:
                pitch = frames / rate / tdur
            loop = f32(v + 0x38) if flags & 2 else 0.0
            put('SPLAY %08x %.2f %.3f %.1f %d %d %x', st['id'], f32(v + 0x8c), pitch, loop, (flags & 8) != 0,
                dbg.u32(v + 0x2c), st.pop('by', dbg.u32(ctx.Esp)))   # who played it (not compared)

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_LOOKUP] = on_lookup
        dbg.pre_bps[BP_SUBMIT] = on_submit
        dbg.pre_bps[BP_HELPER] = on_helper
        dbg.pre_bps[BP_QUEUE] = lambda ctx: put('SQUEUE %d', i32(arg(ctx, 0)))
        dbg.pre_bps[BP_MPLAY] = lambda ctx: put('MPLAY %d %d', i32(arg(ctx, 0)), arg(ctx, 1) & 0xff)
        dbg.pre_bps[BP_MSTOP] = lambda ctx: put('MSTOP %.2f', farg(ctx, 0))
        dbg.pre_bps[BP_MPAUSE] = lambda ctx: put('MPAUSE %.2f', farg(ctx, 0))
        dbg.pre_bps[BP_MRESUME] = lambda ctx: put('MRESUME %.2f', farg(ctx, 0))
        dbg.pre_bps[BP_MDUCK] = lambda ctx: put('MDUCK %.2f %.2f', farg(ctx, 0), farg(ctx, 1))
        dbg.pre_bps[BP_VQUEUE] = lambda ctx: put('VQUEUE %d', i32(arg(ctx, 0)))
        dbg.pre_bps[BP_VPLAY] = lambda ctx: put('VPLAY %d', i32(dbg.u32(dbg.u32(MGR) + 0xe8)))
        dbg.pre_bps[BP_VSTOP] = lambda ctx: put('VSTOP %.2f', farg(ctx, 0))

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_sound_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    ev = []
    for line in open(path):
        w = line.split()
        if len(w) < 2 or w[1] not in TAGS or not w[0].lstrip('-').isdigit():
            continue
        rest = w[2:8] if w[1] == 'SPLAY' else w[2:]   # not the voice's index
        ev.append((w[1], int(w[0]), rest))
    ev.sort(key=lambda e: e[1])
    return ev


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=30)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'sound_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'sound_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level, '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view],
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    print('%s: %d sound lines in the original, %d in the viewer' % (a.level, len(o), len(v)))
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
            print('  %-7s %-36s orig %6.2f s  view %6.2f s  (%+.2f)' % (tag, ' '.join(rest), t / 100, tv / 100,
                                                                     (tv - t) / 100))
        else:
            print('  %-7s %-36s orig %6.2f s  view -' % (tag, ' '.join(rest), t / 100))
    for k, ts in keyed.items():
        for tv in ts:
            print('  %-7s %-36s orig -         view %6.2f s' % (k[0], ' '.join(k[1]), tv / 100))
    if diffs:
        print('%d of %d the same, viewer - original %+.2f .. %+.2f s' % (same, len(o), min(diffs) / 100,
                                                                       max(diffs) / 100))
    else:
        print('0 of %d the same' % len(o))


if __name__ == '__main__':
    main()
