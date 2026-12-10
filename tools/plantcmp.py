#!/usr/bin/env python3
# plantcmp.py - tool 1's use and the dream plant (type 60) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe
# --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with breakpoints: just after her tool 1's
# use 0x483a50 returned (0x47de52, esi = the player), on the plant's start 0x46c7c0 (ecx = the plant, its arguments on
# the stack), on the plant's tick 0x46ca10 (ecx = the plant, as the previous frame left it), in the probe 0x483940
# after its floor (0x4839c3) and its walls (0x483a0b), on the key (0x483ca9) and on the pick (0x483cbe). StrawberryRE.exe
# --view LEVEL --time S --press-vm --press ... --anim-log FILE writes the same lines (src/view.c: USE, PLANTED,
# PLANT). Written for ROADMAP Phase 5 (docs/TOOLS.md §7).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/plantcmp.py LEVEL [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--out DIR] [--exe PATH]
                           [--view-only] [--tag NAME] [-v]
  LEVEL: Level_01..08 (the levels with type 60, where she has tool 1), Garden. N: seconds of level time (default 12).
  --keys: as tools/movecmp.py's, in seconds of the level's VM time; KEY USE (DIK 0x38, action 4), NEXT (0x0f, 9),
  PREV (0x2a, 10), or movecmp's LEFT, RIGHT, UP, DOWN, SPACE. Default "3:USE".
  Writes DIR/plant_orig_LEVEL.txt and DIR/plant_view_LEVEL.txt (default out/shots), then compares:
  - the use: the tick it started, clip 29's length (+0xbb0 at the press), the gauge +0xbac and the hold +0x278 after
    it, and the probe's point, the Way's tangent and the point 20 above the floor (+0xbb4, +0xbc0, +0xbcc);
  - the start 0x46c7c0: its tick and arguments;
  - each plant's states: when each began (from the start), and its scale against plant_grow(t); its position and axis;
    where its leaves were at the end of state 1 and in state 2 (the soft presses settle), and when they went.

Lines (t in 1/100 s of VM time):
  USE t tool=K t=+0xbb0 g=+0xbac hold=+0x278 at=X,Y,Z dir=X,Y,Z pr=X,Y,Z pos=X,Y,Z (her feet +0x240)
  PLANTED t slot ax ay az bx by bz px py pz rev
  PLANT t slot state t age scale clear cell x y z ax ay az [leaf clear cell x y z] x 2
  the original's only: PROBE t floor|wall type=T obj=SLOT at=X,Y,Z (the type 0x4ec1f0 and, for 3 on the walls, the
  object 0x4ec204); PRESS t ok=0|1 (action 4 pressed, room or not); PICK t SLOT (0x46c740's plant, -1 none)"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_USED = 0x47de52    # 0x47dc90 after its call of 0x483a50 (esi = the player)
BP_START = 0x46c7c0   # the plant's start (ecx = the plant; at, b, probe, rev on the stack)
BP_TICK = 0x46ca10    # the plant's tick, slot 6 (ecx = the plant)
BP_FLOOR = 0x4839c3   # the probe 0x483940 after its floor query (edi = the point, [0x4ec1f0] the type)
BP_WALL = 0x483a0b    # the probe after its wall test 0x414e10 ([0x4ec1f0] the type, [0x4ec204] the object)
KEYS = {'USE': ('38', 'use'), 'NEXT': ('0f', 'next'), 'PREV': ('2a', 'prev'), 'LEFT': ('LEFT', 'left'),
        'RIGHT': ('RIGHT', 'right'), 'UP': ('UP', 'up'), 'DOWN': ('DOWN', 'down'), 'SPACE': ('SPACE', 'enter')}


def keys_for(keys, side):
    out = []
    for item in keys.split():
        p = item.split(':')
        k = KEYS[p[1].upper()][side]
        d = p[2] if len(p) > 2 else '0.15'
        out.append('%s:%s:%s' % (p[0], k, d))
    return (' ' if side == 0 else ',').join(out)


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

        def stop(t):
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return True
            return False

        def on_used(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if stop(t):
                return
            p = ctx.Esi
            out.write('USE %d tool=%d t=%.4f g=%.4f hold=%.4f at=%.3f,%.3f,%.3f dir=%.4f,%.4f,%.4f '
                      'pr=%.3f,%.3f,%.3f pos=%.3f,%.3f,%.3f\n' % (
                          (t, i32(p + 0xba8), f32(p + 0xbb0), f32(p + 0xbac), f32(p + 0x278)) + vec(p + 0xbb4) +
                          vec(p + 0xbc0) + vec(p + 0xbcc) + vec(p + 0x240)))

        def on_start(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            sp = ctx.Esp
            out.write('PLANTED %d %d %.3f %.3f %.3f %.4f %.4f %.4f %.3f %.3f %.3f %d\n' % (
                (t, dbg.u32(ctx.Ecx + 4) & 0xffffff) + vec(dbg.u32(sp + 4)) + vec(dbg.u32(sp + 8)) +
                vec(dbg.u32(sp + 12)) + (dbg.u32(sp + 16) & 0xff,)))

        def on_tick(ctx):
            if not st['lvl'] or st['done']:
                return
            p = ctx.Ecx
            state = dbg.u32(p + 0x16c)
            if not state:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            line = 'PLANT %d %d %d %.4f %.4f %.4f %.4f %d %.3f %.3f %.3f %.4f %.4f %.4f' % (
                (t, dbg.u32(p + 4) & 0xffffff, state, f32(p + 0x170), f32(p + 0x190), f32(p + 0x58), f32(p + 0x78),
                 i32(p + 0x1c)) + vec(p + 0xc) + vec(p + 0x34))
            for off in (0x174, 0x178):
                q = dbg.u32(p + off)
                if q:
                    line += ' %d %.4f %d %.3f %.3f %.3f' % ((dbg.u32(q + 4) & 0xffffff, f32(q + 0x78), i32(q + 0x1c)) +
                                                           vec(q + 0xc))
                else:
                    line += ' -1 0 -1 0 0 0'
            out.write(line + '\n')

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_USED] = on_used
        dbg.pre_bps[BP_START] = on_start
        dbg.pre_bps[BP_TICK] = on_tick

        def on_probe(kind):
            def f(ctx):
                if not st['lvl'] or st['done']:
                    return
                t = dbg.u32(vmtrace.VAR_TIME)
                typ = dbg.u32(0x4ec1f0)
                out.write('PROBE %d %s type=%d obj=%d at=%.3f,%.3f,%.3f\n' % (
                    (t, kind, typ, i32(0x4ec204) if typ == 3 else -1) + vec(ctx.Edi)))
            return f
        def on_press(ctx):
            if not st['lvl'] or st['done'] or not dbg.read(ctx.Esp + 0xf, 1)[0]:
                return
            out.write('PRESS %d ok=%d\n' % (dbg.u32(vmtrace.VAR_TIME), ctx.Ebx & 0xff))

        def on_pick(ctx):
            if st['lvl'] and not st['done']:
                out.write('PICK %d %d\n' % (dbg.u32(vmtrace.VAR_TIME),
                                            (dbg.u32(ctx.Eax + 4) & 0xffffff) if ctx.Eax else -1))
        dbg.pre_bps[0x483ca9] = on_press
        dbg.pre_bps[0x483cbe] = on_pick
        dbg.pre_bps[BP_FLOOR] = on_probe('floor')
        dbg.pre_bps[BP_WALL] = on_probe('wall')

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_plant_%s.txt' % a.level), '--keys', keys_for(a.keys, 0), '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def vec3(s):
    return [float(x) for x in s.split('=')[1].split(',')]


def load(path):
    use, started, plant = [], [], {}
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'USE' and len(p) >= 9:
            kv = {x.split('=')[0]: x for x in p[2:]}
            use.append((int(p[1]), int(kv['tool'].split('=')[1]), float(kv['t'].split('=')[1]),
                        float(kv['g'].split('=')[1]), float(kv['hold'].split('=')[1]), vec3(kv['at']),
                        vec3(kv['dir']), vec3(kv['pr'])))
        elif p[0] == 'PLANTED' and len(p) >= 13:
            started.append((int(p[1]), int(p[2]), [float(x) for x in p[3:6]], [float(x) for x in p[6:9]],
                            [float(x) for x in p[9:12]], int(p[12])))
        elif p[0] == 'PLANT' and len(p) >= 27:
            leaves = []
            for k in range(2):
                q = p[15 + 6 * k:21 + 6 * k]
                leaves.append((int(q[0]), float(q[1]), int(q[2]), [float(x) for x in q[3:6]]))
            plant.setdefault(int(p[2]), []).append(dict(
                t=int(p[1]), state=int(p[3]), st=float(p[4]), age=float(p[5]), scale=float(p[6]), clear=float(p[7]),
                cell=int(p[8]), pos=[float(x) for x in p[9:12]], axis=[float(x) for x in p[12:15]], leaves=leaves))
    return use, started, plant


def grow(t):
    u = t * 0.6666666865348816
    v = 1.0 - u
    s = math.cos(v * 1.5707999467849731) + math.sin((1.0 - v) * v * 31.415998458862305) * 0.15000000596046448
    return max(s, 0.009999999776482582)


def presses(use):
    """the ticks a use started: +0xbb0 jumped up"""
    r, prev = [], 0.0
    for u in use:
        if u[2] > prev + 0.05:
            r.append(u)
        prev = u[2]
    return r


def fmt(v):
    return '(%s)' % ', '.join('%.3f' % x for x in v)


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=12)
    ap.add_argument('--keys', default='3:USE')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'plant_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'plant_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
                          '--press', keys_for(a.keys, 1), '--anim-log', view, '--mute'], stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    (ou, os_, op), (vu, vs, vp) = load(orig), load(view)
    print('%s, keys %s' % (a.level, a.keys))
    def switches(use):
        r, prev = [], None
        for u in use:
            if u[1] != prev:
                r.append('%d at %.2f' % (u[1], u[0] / 100))
            prev = u[1]
        return ', '.join(r)
    print('  tool index: original %s; viewer %s' % (switches(ou), switches(vu)))
    po, pv = presses(ou), presses(vu)
    print('  uses: original %d, viewer %d' % (len(po), len(pv)))
    for x, y in zip(po, pv):
        print('    at %d (viewer %d): clip 29 %.4f / %.4f, gauge %.4f / %.4f, hold %.4f / %.4f' % (
            x[0], y[0], x[2], y[2], x[3], y[3], x[4], y[4]))
        print('      probe: at %s / %s (%.3f), dir %s / %s, 20 up %s / %s' % (
            fmt(x[5]), fmt(y[5]), math.dist(x[5], y[5]), fmt(x[6]), fmt(y[6]), fmt(x[7]), fmt(y[7])))
    for x, y in zip(os_, vs):
        print('  start at %d (viewer %d), plant %d / %d: at %s / %s (%.3f), b %s / %s, probe %s / %s, rev %d / %d' % (
            x[0], y[0], x[1], y[1], fmt(x[2]), fmt(y[2]), math.dist(x[2], y[2]), fmt(x[3]), fmt(y[3]), fmt(x[4]),
            fmt(y[4]), x[5], y[5]))
    if len(os_) != len(vs):
        print('  starts: original %d, viewer %d' % (len(os_), len(vs)))
    for slot in sorted(set(op) | set(vp)):
        if slot not in op or slot not in vp:
            print('  plant %d: only in the %s' % (slot, 'original' if slot in op else 'viewer'))
            continue
        o, v = op[slot], vp[slot]
        print('  plant %d: %d samples / %d' % (slot, len(o), len(v)))

        def begins(s):
            r, prev = [], None
            for x in s:
                if x['state'] != prev:
                    r.append((x['state'], x['t']))
                prev = x['state']
            return r
        bo, bv = begins(o), begins(v)
        print('    states (from the first sample): original %s; viewer %s' % (
            ', '.join('%d at +%.2f' % (s, (t - bo[0][1]) / 100) for s, t in bo),
            ', '.join('%d at +%.2f' % (s, (t - bv[0][1]) / 100) for s, t in bv)))
        g = [abs(x['scale'] - grow(x['st'])) for x in o if x['state'] == 1 and x['st'] > 0]
        if g:
            print('    state 1: the original\'s scale against plant_grow(t): within %.6f over %d samples' % (max(g), len(g)))
        print('    position %s / %s (%.4f), axis %s / %s' % (fmt(o[0]['pos']), fmt(v[0]['pos']),
                                                           math.dist(o[0]['pos'], v[0]['pos']), fmt(o[0]['axis']),
                                                           fmt(v[0]['axis'])))
        for k in range(2):
            def at(s, state, last):
                xs = [x for x in s if x['state'] == state and x['leaves'][k][2] != -1]
                return xs[-1 if last else len(xs) // 2] if xs else None
            for state, last, name in ((1, True, 'end of state 1'), (2, False, 'middle of state 2'),
                                      (2, True, 'end of state 2')):
                xo, xv = at(o, state, last), at(v, state, last)
                if xo and xv:
                    lo, lv = xo['leaves'][k], xv['leaves'][k]
                    print('    leaf %d (%d / %d), %s (t %.2f / %.2f): %s / %s (%.3f)' % (
                        k + 1, lo[0], lv[0], name, xo['st'], xv['st'], fmt(lo[3]), fmt(lv[3]), math.dist(lo[3], lv[3])))
            def gone(s):
                seen = False
                for x in s:
                    if x['leaves'][k][2] != -1:
                        seen = True
                    elif seen:
                        return x['t']
                return None
            go, gv = gone(o), gone(v)
            if go or gv:
                print('    leaf %d detached at +%s / +%s' % (k + 1, '-' if go is None else '%.2f' % ((go - bo[0][1]) / 100),
                                                         '-' if gv is None else '%.2f' % ((gv - bv[0][1]) / 100)))
        if a.verbose:
            for x in o:
                print('      o %d s=%d t=%.3f scale=%.4f clear=%.3f leaves %s %s' % (
                    x['t'], x['state'], x['st'], x['scale'], x['clear'], fmt(x['leaves'][0][3]), fmt(x['leaves'][1][3])))


if __name__ == '__main__':
    main()
