#!/usr/bin/env python3
# ridecmp.py - tool 4's use (0x47fd30), her butterfly (message 334, +0xc00) and the flight through her jumper +0x5f8
# in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with a breakpoint just after the tools ran
# (0x47de67, esi = the player): her +0xbfc, +0xc04, +0xc08, +0xc09, gauge +0xbac, hold +0x278, +0x280, the jumper's
# state J+0x14 and t J+0x20, on the ground +0x26c, her feet +0x240, and the butterfly's fade +0x78, cell +0x1c and
# position +0xc. StrawberryRE.exe --view LEVEL --time S --press-vm --press ... --anim-log FILE writes the same RIDE
# lines (src/view.c). Written for ROADMAP Phase 5 (docs/TOOLS.md §10).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/ridecmp.py LEVEL [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--out DIR]
                         [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: a story level (every one gives her a butterfly, message 334); tool 4 needs Level_05 or later at difficulty
  0. N: seconds of level time (default 17). --keys as tools/plantcmp.py's (USE, NEXT, PREV, SPACE = jump, ...);
  default "3:NEXT 3.5:NEXT 4:NEXT 5:USE". Writes DIR/ride_orig_LEVEL.txt and DIR/ride_view_LEVEL.txt (default
  out/shots), then compares, tick by tick: when each ride state began, the countdown, the butterfly attached and
  detached, the jumper's flaps (state 0), and the gaps in her feet, the gauge and the butterfly's fade.

Lines (t in 1/100 s of VM time):
  RIDE t tool=+0xba8 st=+0xbfc rt=+0xc04 last=+0xc08 ok=+0xc09 g=+0xbac hold=+0x278 jh=+0x280 js=J+0x14 jt=J+0x20
       gr=+0x26c pos=X,Y,Z (+0x240) bclear=+0x78 bcell=+0x1c bpos=X,Y,Z (+0xc) of the butterfly"""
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

BP_USED = 0x47de67    # 0x47dc90 after its call of 0x483180, the last tool (esi = the player)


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

        def u8(addr):
            b = dbg.read(addr, 1)
            return b[0] if b else 0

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
            tool, ride = i32(p + 0xba8), i32(p + 0xbfc)
            if tool != 4 and not ride:
                return
            b = dbg.u32(p + 0xc00)
            bc, bcell, bp = (f32(b + 0x78), i32(b + 0x1c), vec(b + 0xc)) if b else (0.0, -1, (0.0, 0.0, 0.0))
            out.write('RIDE %d tool=%d st=%d rt=%.4f last=%d ok=%d g=%.4f hold=%.4f jh=%.4f js=%d jt=%.4f gr=%d '
                      'pos=%.3f,%.3f,%.3f bclear=%.4f bcell=%d bpos=%.3f,%.3f,%.3f\n' % (
                          (t, tool, ride, f32(p + 0xc04), u8(p + 0xc08), u8(p + 0xc09), f32(p + 0xbac), f32(p + 0x278),
                           f32(p + 0x280), i32(p + 0x5f8 + 0x14), f32(p + 0x5f8 + 0x20), u8(p + 0x26c)) +
                          vec(p + 0x240) + (bc, bcell) + bp))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_USED] = on_used

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_ride_%s.txt' % a.level), '--keys', plantcmp.keys_for(a.keys, 0),
            '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] != 'RIDE':
            continue
        kv = dict(x.split('=') for x in p[2:])
        r[int(p[1])] = dict(tool=int(kv['tool']), st=int(kv['st']), rt=float(kv['rt']), last=int(kv['last']),
                            ok=int(kv['ok']), g=float(kv['g']), hold=float(kv['hold']), jh=float(kv['jh']),
                            js=int(kv['js']), jt=float(kv['jt']), gr=int(kv['gr']),
                            pos=[float(x) for x in kv['pos'].split(',')], bclear=float(kv['bclear']),
                            bcell=int(kv['bcell']), bpos=[float(x) for x in kv['bpos'].split(',')])
    return r


def events(s):
    """(t, what) at each change: the ride's state, the countdown, the butterfly attached or not, a flap"""
    ev, prev = [], None
    for t in sorted(s):
        x = s[t]
        if prev is None or x['tool'] != prev['tool']:
            ev.append((t, 'tool %d' % x['tool']))
        if prev is not None:
            if x['st'] != prev['st']:
                ev.append((t, 'state %d rt=%.3f g=%.3f' % (x['st'], x['rt'], x['g'])))
            if x['last'] != prev['last']:
                ev.append((t, 'countdown' if x['last'] else 'countdown off'))
            if (x['bcell'] >= 0) != (prev['bcell'] >= 0):
                ev.append((t, 'butterfly ' + ('attached' if x['bcell'] >= 0 else 'detached')))
            if x['st'] == 2 and x['js'] in (0, 1) and prev['js'] not in (0, 1):
                ev.append((t, 'flap'))
        prev = x
    return ev


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=17)
    ap.add_argument('--keys', default='3:NEXT 3.5:NEXT 4:NEXT 5:USE')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'ride_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'ride_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
           '--press', plantcmp.keys_for(a.keys, 1), '--anim-log', view, '--mute']
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    if not o or not v:
        sys.exit('no RIDE lines in %s' % (orig if not o else view))
    print('%s, keys %s: %d ticks of the original, %d of the viewer' % (a.level, a.keys, len(o), len(v)))
    eo, ev = events(o), events(v)
    print('  original: ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in eo))
    print('  viewer:   ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in ev))
    gaps = {}
    for t in sorted(o):
        if t not in v:
            continue
        x, y = o[t], v[t]
        if x['st'] != y['st']:
            continue
        k = 'state %d' % x['st']
        bg = abs(x['bclear'] - y['bclear']) if x['bcell'] >= 0 and y['bcell'] >= 0 else 0.0
        gaps.setdefault(k, []).append((math.dist(x['pos'], y['pos']), abs(x['pos'][1] - y['pos'][1]),
                                       abs(x['g'] - y['g']), abs(x['rt'] - y['rt']), bg, t))
    for k in sorted(gaps):
        g = gaps[k]
        d = sorted(e[0] for e in g)
        worst = max(g)
        print('  %s: %d ticks, feet gap median %.3f, max %.3f at %.2f (y %.3f); gauge max %.4f, +0xc04 max %.4f, '
              'fade max %.4f' % (k, len(g), d[len(d) // 2], worst[0], worst[5] / 100, max(e[1] for e in g),
                                 max(e[2] for e in g), max(e[3] for e in g), max(e[4] for e in g)))
    last = max(t for t in o if t in v)
    x, y = o[last], v[last]
    print('  at %.2f: original st %d g %.4f feet %s, viewer st %d g %.4f feet %s' % (
        last / 100, x['st'], x['g'], ','.join('%.2f' % c for c in x['pos']), y['st'], y['g'],
        ','.join('%.2f' % c for c in y['pos'])))
    if a.verbose:
        for t in sorted(o):
            if t in v and (o[t]['st'] or v[t]['st']):
                print('   %d %s | %s' % (t, o[t], v[t]))


if __name__ == '__main__':
    main()
