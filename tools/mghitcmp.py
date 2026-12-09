#!/usr/bin/env python3
# mghitcmp.py - MG_05's crash sounds (0x47e2f0 at 0x47eff3: the object [0x4ec204] the walls' last query left, its
# nodes' flags 2, 4 and 8 through 0x4353f0(out, mask, 2), then the samples of the 1130 table) in the ORIGINAL
# Strawberry.exe and in StrawberryRE.exe --view, side by side (docs/MINIGAME.md §1.5). The original runs under
# tools/vmtrace.py's level warp with breakpoints on the first test's call (0x47f041: the hit type [0x4ec1f0], the ref
# [0x4ec204], the object's +4), after each test (0x47f046, 0x47f07b, 0x47f0cc: eax) and on 0x45ef00 called from the
# ride (its sample, volume and pitch). The viewer logs the same lines (--anim-log). Written for ROADMAP Phase 5 (the
# rest of the mini-games' ride).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/mghitcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--keys K] [--view-only]
  LEVEL: MG_05 (default); MG_01 and MG_06 log only their side samples. Writes DIR/mghit_orig_LEVEL.txt and
  DIR/mghit_view_LEVEL.txt (default out/shots). --keys "T:KEY[:D] ..." (VM seconds) goes to both runs.

Lines (t in 1/100 s of VM time):
  MGHIT t type slot found          the crash's test: the hit type, the object's slot (ref & 0xffffff, -1 none) and
                                   the first of the flags 2, 4, 8 its nodes hold (0 none)
  MGSMP t sample vol pitch         0x45ef00 from the ride: the sample (-1 none) and its volume and pitch
  MGLOOP t sample vol pitch        0x45ef40 from the ride's start 0x47dea0: the engine's loop
  MGPITCH t pitch                  the frame's call of [0x50bb88]'s slot 0x2c (0x47e522): the engine's pitch; the
                                   two runs' values are compared on the ticks both have"""
import argparse
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import movecmp  # noqa: E402
import vmtrace  # noqa: E402

BP_TEST = 0x47f041                  # the first 0x4353f0(out, 2, 2), ecx = edi = the object
BP_AFTER = {0x47f046: 2, 0x47f07b: 4, 0x47f0cc: 8}
BP_PLAY = 0x45ef00                  # 0x45ef00(sample, volume, pitch)
RIDE = (0x47e2f0, 0x47f750)
BP_LOOP = 0x45ef40                  # 0x45ef40(sample, volume, pitch, loop)
START = (0x47dea0, 0x47e2f0)
BP_PITCH = 0x47e522                 # call [edx + 0x2c](voice, pitch, 0xff)
HIT_TYPE, HIT_REF, OBJS, OBJTAB = 0x4ec1f0, 0x4ec204, 0x4eb1b8, 0x40


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'hit': None}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def f32(addr):
            return struct.unpack('<f', struct.pack('<I', dbg.u32(addr)))[0]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def t_now():
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100 and not st['done']:
                st['done'] = True
                out.flush()
                dbg.kill()
            return t

        def on_test(ctx):
            if not st['lvl']:
                return
            ref = dbg.u32(HIT_REF)
            o = ctx.Ecx
            slot = (dbg.u32(o + 4) & 0xffffff) if o else -1
            st['hit'] = [t_now(), dbg.u32(HIT_TYPE), slot, ref & 0xffffff, 0]

        def after(mask):
            def f(ctx):
                h = st['hit']
                if not st['lvl'] or not h:
                    return
                if ctx.Eax == 0 and not h[4]:
                    h[4] = mask
                if ctx.Eax == 0 or mask == 8:
                    out.write('MGHIT %d %d %d %d\n' % (h[0], h[1], h[2], h[4]))
                    st['hit'] = None
            return f

        def on_play(ctx):
            if not st['lvl']:
                return
            ret = dbg.u32(ctx.Esp)
            if not RIDE[0] <= ret < RIDE[1]:
                return
            s = dbg.u32(ctx.Esp + 4)
            out.write('MGSMP %d %d %.2f %.2f\n' % (t_now(), s - (1 << 32) if s >> 31 else s, f32(ctx.Esp + 8),
                                                   f32(ctx.Esp + 0xc)))

        def on_loop(ctx):
            if not st['lvl'] or not START[0] <= dbg.u32(ctx.Esp) < START[1]:
                return
            out.write('MGLOOP %d %d %.2f %.2f\n' % (t_now(), dbg.u32(ctx.Esp + 4), f32(ctx.Esp + 8),
                                                    f32(ctx.Esp + 0xc)))

        def on_pitch(ctx):
            if st['lvl']:
                out.write('MGPITCH %d %.4f\n' %(t_now(), f32(ctx.Esp + 4)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_LOOP] = on_loop
        dbg.pre_bps[BP_PITCH] = on_pitch
        dbg.pre_bps[BP_TEST] = on_test
        for addr, mask in BP_AFTER.items():
            dbg.pre_bps[addr] = after(mask)
        dbg.pre_bps[BP_PLAY] = on_play
        dbg.pre_bps[RIDE[0]] = lambda ctx: st['lvl'] and t_now()   # each ride frame, to end the run in time

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_mghit_%s.txt' % a.level)]
    if a.keys:
        argv += ['--keys', a.keys, '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = []
    for ln in open(path):
        p = ln.split()
        if p and p[0] in ('MGHIT', 'MGSMP', 'MGLOOP'):
            r.append((p[0], int(p[1]), p[2:]))
    return r


def pitches(path):
    r = {}
    for ln in open(path):
        p = ln.split()
        if p and p[0] == 'MGPITCH':
            r[int(p[1])] = float(p[2])
    return r


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='MG_05')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=40)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--keys', default='')
    ap.add_argument('--view-only', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'mghit_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'mghit_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level, '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
    if a.keys:
        cmd += ['--press-vm', '--press', movecmp.view_press(a.keys)]
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    print('%s: original %d lines, viewer %d' % (a.level, len(o), len(v)))
    for i in range(max(len(o), len(v))):
        lo = '%s %d %s' % (o[i][0], o[i][1], ' '.join(o[i][2])) if i < len(o) else '-'
        lv = '%s %d %s' % (v[i][0], v[i][1], ' '.join(v[i][2])) if i < len(v) else '-'
        same = i < len(o) and i < len(v) and o[i][0] == v[i][0] and o[i][2] == v[i][2]
        print('  %s %-40s %s' % ('=' if same else '!', lo, lv))
    po, pv = pitches(orig), pitches(view)
    both = sorted(set(po) & set(pv))
    if both:
        d = sorted(abs(po[t] - pv[t]) for t in both)
        print('pitch: %d / %d ticks, %d in both; |diff| median %.4f, max %.4f at t %d' % (
            len(po), len(pv), len(both), d[len(d) // 2], d[-1], max(both, key=lambda t: abs(po[t] - pv[t]))))
        print('  range: original %.4f .. %.4f, viewer %.4f .. %.4f' % (min(po.values()), max(po.values()),
                                                                     min(pv.values()), max(pv.values())))
        for t in both[::max(1, len(both) // 12)]:
            print('  t %6d  %.4f  %.4f' % (t, po[t], pv[t]))


if __name__ == '__main__':
    main()
