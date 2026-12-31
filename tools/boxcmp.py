#!/usr/bin/env python3
# boxcmp.py - tool 2's use (0x483180), her StrawberryBox (message 333, +0xc10) and its fall (type 350's tick
# 0x45f990) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with a breakpoint just after the use returned
# (0x47de67, esi = the player): her +0xbd8, gauge +0xbac and hold +0x278, and the box's fade +0x78, cell +0x1c,
# position +0xc, scale +0x58, +0x178 (falling), +0x170 (its speed), +0x179 (on the ground), +0x174 (its slide), and of
# its contact +0x17c the object and the collision it presses (+0x1d0: a button). StrawberryRE.exe --view
# LEVEL --time S --press-vm --press ... --anim-log FILE writes the same BOX lines (src/view.c). Written for ROADMAP
# Phase 5 (docs/TOOLS.md §8).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/boxcmp.py LEVEL [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--set-pos T:X,Y,Z[;T:X,Y,Z]]
                         [--out DIR] [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: a level whose script gives her a box (message 333): Level_04..08, MG_04, MG_06. N: seconds of level time
  (default 14). --keys as tools/plantcmp.py's (USE, NEXT, PREV, LEFT, ...); default "3:NEXT 3.5:NEXT 5:USE".
  --set-pos: her feet are moved there at T s of level time, in both, near a lock for example (the scripts' 1200
  [obj, 150]; the box goes to the lock within its radius of her, which is a button on Level_05..08).
  Writes DIR/box_orig_LEVEL.txt and DIR/box_view_LEVEL.txt (default out/shots), then compares, tick by tick: when
  +0xbd8 was set (the use) and the gauge and hold then; when the box was detached by the fade, attached again, began
  to fall and landed; the collisions it pressed; the gap in its position and scale over its growth and after it.

Lines (t in 1/100 s of VM time):
  BOX t tool=+0xba8 bt=+0xbd8 g=+0xbac hold=+0x278 clear=+0x78 cell=+0x1c pos=X,Y,Z scale=+0x58 fall=+0x178 vy=+0x170 gr=+0x179
      slide=+0x174 on=its contact's object col=+0x1d0
  HER t pos=X,Y,Z (her feet +0xc; the original only, the viewer has them in its POS lines)"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402
import plantcmp  # noqa: E402

BP_USED = 0x47de67    # 0x47dc90 after its call of 0x483180 (esi = the player)


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def f32(addr):
            b = dbg.read(addr, 4)
            return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')

        def vec(addr):
            b = dbg.read(addr, 12)
            return struct.unpack('<3f', b) if len(b) == 12 else (float('nan'),) * 3

        def i32(addr):
            b = dbg.read(addr, 4)
            return struct.unpack('<i', b)[0] if len(b) == 4 else 0

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_used(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            p = ctx.Esi
            if a.moves and t >= a.moves[0][0] * 100:
                xyz = struct.pack('<3f', *a.moves.pop(0)[1])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                out.write('SETPOS %d\n' % t)
            b = dbg.u32(p + 0xc10)
            if not b:
                return
            fl = dbg.read(b + 0x178, 2)
            c = dbg.u32(b + 0x180)
            out.write('HER %d pos=%.3f,%.3f,%.3f\n' % ((t,) + vec(p + 0xc)))
            out.write('BOX %d tool=%d bt=%.4f g=%.4f hold=%.4f clear=%.4f cell=%d pos=%.3f,%.3f,%.3f scale=%.4f fall=%d '
                      'vy=%.3f gr=%d slide=%.3f on=%d col=%d\n' % ((t, i32(p + 0xba8), f32(p + 0xbd8), f32(p + 0xbac), f32(p + 0x278), f32(b + 0x78),
                                            i32(b + 0x1c)) + vec(b + 0xc) + (f32(b + 0x58), fl[0], f32(b + 0x170),
                                                                             fl[1], f32(b + 0x174),
                                                                             dbg.u32(c + 4) & 0xffffff if c else -1,
                                                                             i32(b + 0x1d0))))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_USED] = on_used

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_box_%s.txt' % a.level), '--keys', plantcmp.keys_for(a.keys, 0),
            '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] != 'BOX' or len(p) < 13 - 1:
            continue
        kv = dict(x.split('=') for x in p[2:])
        r[int(p[1])] = dict(tool=int(kv.get('tool', 0)), bt=float(kv['bt']), g=float(kv['g']), hold=float(kv['hold']), clear=float(kv['clear']),
                            cell=int(kv['cell']), pos=[float(x) for x in kv['pos'].split(',')],
                            scale=float(kv['scale']), fall=int(kv['fall']), vy=float(kv['vy']), gr=int(kv['gr']),
                            slide=float(kv.get('slide', 0)), on=int(kv.get('on', -1)), col=int(kv.get('col', -1)))
    return r


def events(s):
    """(t, what) at each change: the use (bt jumps up), detached/attached, falling, on the ground"""
    ev, prev = [], None
    for t in sorted(s):
        x = s[t]
        if prev is None or x['tool'] != prev['tool']:
            ev.append((t, 'tool %d' % x['tool']))
        if prev is not None:
            if x['bt'] > prev['bt'] + 0.5:
                ev.append((t, 'use g=%.2f hold=%.4f' % (x['g'], x['hold'])))
            if (x['cell'] >= 0) != (prev['cell'] >= 0):
                ev.append((t, 'attached' if x['cell'] >= 0 else 'detached'))
            if x['fall'] != prev['fall']:
                ev.append((t, 'falls' if x['fall'] else 'fall over'))
            if x['gr'] != prev['gr']:
                ev.append((t, 'on the ground' if x['gr'] else 'in the air'))
            if x['col'] != prev['col']:
                ev.append((t, 'presses %d of object %d' % (x['col'], x['on']) if x['col'] >= 0 else
                           'releases %d' % prev['col']))
        prev = x
    return ev


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=14)
    ap.add_argument('--keys', default='3:NEXT 3.5:NEXT 5:USE')
    ap.add_argument('--set-pos', default='')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    a.moves = [(float(m.split(':')[0]), [float(x) for x in m.split(':')[1].split(',')])
               for m in a.set_pos.split(';') if m]
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'box_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'box_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
           '--press', plantcmp.keys_for(a.keys, 1), '--anim-log', view, '--mute']
    if a.set_pos:
        cmd += ['--set-pos', a.set_pos]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    if not o or not v:
        sys.exit('no BOX lines in %s' % (orig if not o else view))
    print('%s, keys %s: %d ticks of the original, %d of the viewer' % (a.level, a.keys, len(o), len(v)))
    eo, ev = events(o), events(v)
    print('  original: ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in eo))
    print('  viewer:   ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in ev))
    gaps = {'grow': [], 'rest': []}
    for t in sorted(o):
        if t not in v:
            continue
        x, y = o[t], v[t]
        if x['cell'] < 0 or y['cell'] < 0:
            continue
        d = math.dist(x['pos'], y['pos'])
        k = 'grow' if 0 < x['bt'] < 2 else 'rest' if x['fall'] else None
        if k:
            gaps[k].append((d, abs(x['scale'] - y['scale']), t))
    for k, g in gaps.items():
        if g:
            g.sort()
            med = g[len(g) // 2][0]
            worst = g[-1]
            print('  %s: %d ticks, position gap median %.3f, max %.3f at %.2f; scale gap max %.4f' % (
                k, len(g), med, worst[0], worst[2] / 100, max(x[1] for x in g)))
    last = max(t for t in o if t in v)
    x, y = o[last], v[last]
    print('  at %.2f: original %s (scale %.4f, cell %d), viewer %s (scale %.4f, cell %d)' % (
        last / 100, ','.join('%.2f' % c for c in x['pos']), x['scale'], x['cell'],
        ','.join('%.2f' % c for c in y['pos']), y['scale'], y['cell']))
    if a.verbose:
        for t in sorted(o):
            if t in v and o[t]['bt'] > 0:
                print('   %d %s | %s' % (t, o[t], v[t]))


if __name__ == '__main__':
    main()
