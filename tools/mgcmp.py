#!/usr/bin/env python3
# mgcmp.py - the mini-games' ride (docs/MINIGAME.md) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view,
# side by side. The original runs under tools/vmtrace.py (its level warp) with a breakpoint on the ride's frame
# 0x47e2f0 (ecx = player, from her update 0x451e10 while +0xa78 holds the trajectory): each frame logs, as the last
# frame left them, the path point +0xa80, the speed +0xa90, the boost +0xa94, the side +0xa98, the height +0xadc, the
# hop +0xb78 / +0xb7c, the time +0xb84, the crash's wait +0xb40, the hold +0x278, her feet +0x240, her facing S+0x10
# (+0x65c), her animation +0xd4, the HUD's ring [0x54519c] +0, +0x10, +0x14 and the forks (type 330, the list
# 0x55866c: +0x16c, +0x18c, +0x190, +0x191). Then StrawberryRE.exe --view LEVEL --time S --anim-log FILE logs the same
# MG and FORK lines once a tick. Written for ROADMAP Phase 5/7 (the mini-games' player and HUD).
# Both sides also write an MGX line: the path point, speed, boost, side, height, hop +0xb78 / +0xb80, time, wait,
# hold, her feet, her facing, the four key ramps +0xb44, +0xb48, +0xb54, +0xb58 and the frame's dt +0x3ec at full
# precision (the viewer with --ride-log); under --frames they are compared frame by frame (compare_x).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/mgcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [--every T]
                         [--keys "T:KEY[:D] ..."] [--tag NAME]
  LEVEL: MG_01, MG_03, MG_05, MG_06. Writes DIR/mg_orig_LEVEL.txt and DIR/mg_view_LEVEL.txt (default out/shots).
  --keys as tools/movecmp.py (LEFT, RIGHT, UP, DOWN, SPACE; held from T to T+D s of VM time).

The original runs once a rendered frame, the viewer once a tick: for each VM time the original's first frame of that
tick (the state the last frame of the tick before left) is compared with the viewer's state at the start of the
tick."""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402
import movecmp  # noqa: E402

BP_FRAME = 0x47e2f0    # the ride's frame (ecx = player)
VAR_HUD = 0x54519c     # the HUD object: +0 the ring's alpha, +0x10/+0x14 its centre
VAR_FORKS = 0x55866c   # type 330's list, count 0x558694
VAR_NFORKS = 0x558694


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_frame(ctx):
            if not st['lvl'] or st['done']:
                return
            b = dbg.read(ctx.Ecx, 0xc00)
            if len(b) < 0xc00:
                return
            t = dbg.u32(vmtrace.VAR_TIME)

            def f(o):
                return struct.unpack_from('<f', b, o)[0]

            def i(o):
                return struct.unpack_from('<i', b, o)[0]
            hud = dbg.u32(VAR_HUD)
            h = struct.unpack('<6f', dbg.read(hud, 24)) if hud else (0,) * 6
            out.write('MG %d pt=%.3f,%.3f,%.3f sp=%.3f boost=%.4f side=%.3f h=%.3f hop=%.3f,%d,%.4f time=%.4f '
                      'wait=%.4f hold=%.4f pos=%.3f,%.3f,%.3f face=%.4f,%.4f,%.4f anim=%d lr=%.4f,%.4f ud=%.4f,%.4f '
                      'ring=%.4f,%.2f,%.2f,%.4f dt=%.5f scale=%.3f\n' % (
                          t, f(0xa80), f(0xa84), f(0xa88), f(0xa90), f(0xa94), f(0xa98), f(0xadc), f(0xb78),
                          i(0xb7c), f(0xb80), f(0xb84), f(0xb40), f(0x278), f(0x240), f(0x244), f(0x248), f(0x65c),
                          f(0x660), f(0x664), i(0xd4), f(0xb44), f(0xb48), f(0xb54), f(0xb58), h[0], h[4], h[5], h[3],
                          f(0x3ec), f(0x58)))
            # the same at full precision (the x87 runs at 24 bits: the port's floats can equal these bit for bit)
            out.write('MGX %d %s\n' % (t, ' '.join('%.9g' % f(o) for o in (
                0xa80, 0xa84, 0xa88, 0xa90, 0xa94, 0xa98, 0xadc, 0xb78, 0xb80, 0xb84, 0xb40, 0x278, 0x240, 0x244,
                0x248, 0x65c, 0x660, 0x664, 0xb44, 0xb48, 0xb54, 0xb58, 0x3ec))))
            n = dbg.u32(VAR_NFORKS) or 0
            for k in range(min(n, 8)):
                o = dbg.u32(VAR_FORKS + 4 * k)
                fb = dbg.read(o, 0x19c)
                if len(fb) < 0x19c:
                    continue
                out.write('FORK %d %d id=%d st=%d t=%.4f ch=%d,%d blink=%.4f sp=%.3f\n' % (
                    t, k, dbg.u32(o + 4) & 0xffffff, struct.unpack_from('<i', fb, 0x16c)[0],
                    struct.unpack_from('<f', fb, 0x18c)[0], fb[0x190], fb[0x191],
                    struct.unpack_from('<f', fb, 0x198)[0], struct.unpack_from('<f', fb, 0x194)[0]))
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_FRAME] = on_frame

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_mg_%s.txt' % name(a))]
    if a.keys:
        argv += ['--keys', a.keys, '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def name(a):
    return a.level + ('_' + a.tag if a.tag else '')


def load(path):
    """per VM time, the first MG line of that tick as a dict"""
    rows = {}
    for line in open(path):
        w = line.split()
        if len(w) < 3 or w[0] != 'MG':
            continue
        t = int(w[1])
        if t in rows:
            continue
        d = {}
        for kv in w[2:]:
            k, _, v = kv.partition('=')
            d[k] = [float(x) for x in v.split(',')]
        rows[t] = d
    return rows


MGX = 'ptx pty ptz sp boost side h hop hopt time wait hold x y z fx fy fz lt rt ut dn'.split()


def load_x(path):
    """the MGX lines by (VM time, nth frame at that time)"""
    rows, nth = {}, {}
    for line in open(path):
        w = line.split()
        if len(w) < 3 or w[0] != 'MGX':
            continue
        t = int(w[1])
        nth[t] = nth.get(t, 0) + 1
        rows[(t, nth[t])] = [float(x) for x in w[2:]]
    return rows


def compare_x(level, orig, view, show=5):
    """under --frames the viewer runs the original's frames: its MGX lines against the original's, frame by frame
    from the first after the VM's time 10, every field at full precision"""
    o, v = load_x(orig), load_x(view)
    ks = [k for k in sorted(o) if k[0] > 10 and k in v]
    if not ks:
        return
    exact, count, first, worst = 0, {}, {}, {}
    for k in ks:
        bad = [i for i in range(len(MGX)) if o[k][i] != v[k][i]]
        if not bad:
            exact += 1
            continue
        for i in bad:
            count[i] = count.get(i, 0) + 1
            first.setdefault(i, k[0])
            worst[i] = max(worst.get(i, 0.0), abs(o[k][i] - v[k][i]))
        if show > 0:
            show -= 1
            print('  %5d.%d %s (dt %.9g/%.9g)' % (k[0], k[1], ' '.join(
                '%s %.9g/%.9g' % (MGX[i], o[k][i], v[k][i]) for i in bad), o[k][-1], v[k][-1]))
    print('%s: the MGX lines equal in %d of %d frames%s' % (level, exact, len(ks), ''.join(
        '; %s in %d (from %d, at most %.3g)' % (MGX[i], count[i], first[i], worst[i]) for i in sorted(count))))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=20)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--orig-only', action='store_true')
    ap.add_argument('--every', type=int, default=50)
    ap.add_argument('--keys', default='')
    ap.add_argument('--tag', default='')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'mg_orig_%s.txt' % name(a))
    view = os.path.join(a.out, 'mg_view_%s.txt' % name(a))
    if not a.view_only:
        run_original(a, orig)
    if a.orig_only:
        return
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view, '--ride-log']
    if a.keys:
        cmd += ['--press-vm', '--press', movecmp.view_press(a.keys)]
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))

    op, vp = load(orig), load(view)
    ts = sorted(t for t in op if t in vp and 0 < t <= a.seconds * 100)
    if not ts:
        sys.exit('no common VM times (original %d lines, viewer %d)' % (len(op), len(vp)))
    keys = ('pt', 'pos', 'sp', 'boost', 'side', 'h', 'time', 'anim', 'ring')
    worst = {k: 0.0 for k in keys}
    print('%s: %d ticks compared (original from %d, viewer from %d)' % (a.level, len(ts), min(op), min(vp)))
    for t in ts:
        o, v = op[t], vp[t]
        gaps = {}
        for k in keys:
            if k in o and k in v:
                gaps[k] = max(abs(x - y) for x, y in zip(o[k], v[k]))
                worst[k] = max(worst[k], gaps[k])
        if t % a.every == 0:
            print('  %5d pos %9.2f %9.2f %9.2f | %9.2f %9.2f %9.2f  sp %7.2f/%7.2f boost %.3f/%.3f side %7.2f/%7.2f '
                  'time %7.3f/%7.3f anim %d/%d' % (
                      t, *o['pos'], *v['pos'], o['sp'][0], v['sp'][0], o['boost'][0], v['boost'][0], o['side'][0],
                      v['side'][0], o['time'][0], v['time'][0], o['anim'][0], v['anim'][0]))
    print('%s: the largest gaps: %s' % (a.level, ', '.join('%s %.4g' % (k, worst[k]) for k in keys)))
    if a.frames:
        compare_x(a.level, orig, view)


if __name__ == '__main__':
    main()
