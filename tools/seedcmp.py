#!/usr/bin/env python3
# seedcmp.py - the seeds she drops when hurt (0x454cc0 -> 0x465540), their throw (0x465630) and flight (0x465830) in
# the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side. Both get the same seeds on the taken list
# at the --set-pos time (the viewer's --give-seeds picks the first N attached type-20 slots and logs them; the original
# gets those objects written into the list 0x558744 and the count 0x5593e0), and the swarm's hurt drops them.
# The original runs under tools/vmtrace.py with breakpoints at her catch (0x452110: the set position, the list, and a
# SEEDFLY line per given seed that flies), at 0x465540 (SEEDSDROP) and in 0x465630 after the seed is set (0x465816:
# SEED). Written for ROADMAP Phase 5 (docs/COLLECT.md §3.1).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/seedcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--set-pos T:X,Y,Z] [--seeds N] [--out DIR]
                         [--exe PATH] [--view-only] [-v]
  LEVEL: default Level_02 with her feet set inside the swarm's volume 484 at 5 s (as tools/swarmcmp.py), so that the
  swarm hurts her at about 8.35 s. N seeds (default 5). Writes DIR/seed_orig_LEVEL.txt, DIR/seed_view_LEVEL.txt and
  DIR/seed_replay_LEVEL.txt (default out/shots). The viewer runs twice: on its own (the throws: each seed's start, its
  speed's size and line, its bounce; the speed's sign and height follow the CRT rand, which the viewer does not draw
  as the original does), then with --seed-replay, the original's speeds and bounces, for the flights: the drops, the
  fade, the end, the bounces, and the gap between the tracks at the same time from the drop.

Lines (t in 1/100 s of VM time):
  GIVE t n slot...            SEEDSDROP t n count
  SEED t slot x y z vx vy vz bounce
  SEEDFLY t slot x y z left"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_CAUGHT = 0x452110   # her update 0x451e10, after 0x454d40 (ebp = the player)
BP_DROP = 0x465540     # 0x465540(n, pos)
BP_THROWN = 0x465816   # 0x465630 after slot 29 (esi = the seed)
LIST, COUNT = 0x558744, 0x5593e0
SEED_VT = 0x4bda90


def run_original(a, path, slots):
    st = {'lvl': False, 'done': False, 'given': False}
    out = open(path, 'w')
    objs = {}

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def f32(addr):
            b = dbg.read(addr, 4)
            return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')

        def vec(addr):
            b = dbg.read(addr, 12)
            return struct.unpack('<3f', b) if len(b) == 12 else (float('nan'),) * 3

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def slot_of(o):
            return dbg.u32(o + 4) & 0xffff

        def on_caught(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            p = ctx.Ebp
            if not st['given'] and t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = struct.pack('<3f', *[float(v) for v in a.set_pos.split(':')[1].split(',')])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                table = dbg.u32(dbg.u32(0x4eb1b8) + 0x40)
                n = dbg.u32(COUNT)
                given = []
                for s in slots:
                    o = dbg.u32(table + 4 * s)
                    if not o or dbg.u32(o) != SEED_VT:
                        sys.exit('slot %d is not a seed in the original' % s)
                    dbg.write(LIST + 4 * n, struct.pack('<I', o))
                    n += 1
                    objs[o] = s
                    given.append(s)
                dbg.write(COUNT, struct.pack('<I', n))
                st['given'] = True
                out.write('SETPOS %d %s\nGIVE %d %d %s\n' % (t, a.set_pos, t, len(given), ' '.join(map(str, given))))
            for o, s in objs.items():
                if dbg.u32(o + 0x178) and dbg.u32(o + 0x1c) != 0xffffffff:
                    out.write('SEEDFLY %d %d %.3f %.3f %.3f %.3f\n' % ((t, s) + vec(o + 0xc) + (f32(o + 0x18c),)))

        def on_drop(ctx):
            if not st['lvl']:
                return
            n, c = dbg.u32(ctx.Esp + 4), dbg.u32(COUNT)
            out.write('SEEDSDROP %d %d %d\n' % (dbg.u32(vmtrace.VAR_TIME), min(n, c), c - min(n, c)))

        def on_thrown(ctx):
            if not st['lvl']:
                return
            o = ctx.Esi
            out.write('SEED %d %d %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n' % (
                (dbg.u32(vmtrace.VAR_TIME), slot_of(o)) + vec(o + 0xc) + vec(o + 0x180) + (f32(o + 0x194),)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_CAUGHT] = on_caught
        dbg.pre_bps[BP_DROP] = on_drop
        dbg.pre_bps[BP_THROWN] = on_thrown

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_seed_%s.txt' % a.level), '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {'give': [], 'drop': [], 'seed': {}, 'fly': {}}
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'GIVE':
            r['give'] = [int(x) for x in p[3:]]
        elif p[0] == 'SEEDSDROP':
            r['drop'].append((int(p[1]), int(p[2]), int(p[3])))
        elif p[0] == 'SEED':
            f = [float(x) for x in p[3:]]
            r['seed'].setdefault(int(p[2]), []).append((int(p[1]), f[0:3], f[3:6], f[6]))
        elif p[0] == 'SEEDFLY':
            f = [float(x) for x in p[3:]]
            r['fly'].setdefault(int(p[2]), []).append((int(p[1]), f[0:3], f[3]))
    return r


def summary(fly, t0):
    """the flight from the drop at t0: its last tick, the tick the clock passed 1, the apexes' and floors' heights,
    and how far it ended from where it started (in xz)"""
    f = [x for x in fly if x[0] >= t0]
    if not f:
        return None
    ys = [x[1][1] for x in f]
    tops = [ys[i] for i in range(1, len(ys) - 1) if ys[i] >= ys[i - 1] and ys[i] > ys[i + 1]]
    lows = [ys[i] for i in range(1, len(ys) - 1) if ys[i] <= ys[i - 1] and ys[i] < ys[i + 1]]
    fade = next((x[0] for x in f if x[2] < 1.0), None)
    a, b = f[0][1], f[-1][1]
    return dict(end=f[-1][0] - t0, fade=None if fade is None else fade - t0, tops=tops, lows=lows,
                xz=math.hypot(b[0] - a[0], b[2] - a[2]), last=b)


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_02')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=15)
    ap.add_argument('--set-pos', default='5:149240,2950,62197')
    ap.add_argument('--seeds', type=int, default=5)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'seed_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'seed_view_%s.txt' % a.level)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view, '--mute',
           '--set-pos', a.set_pos, '--give-seeds', str(a.seeds)]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    v = load(view)
    if not v['give']:
        sys.exit('no GIVE line in %s' % view)
    if not a.view_only:
        run_original(a, orig, v['give'])
    o = load(orig)
    rep = os.path.join(a.out, 'seed_replay_%s.txt' % a.level)
    rc = subprocess.call(cmd[:cmd.index('--anim-log') + 1] + [rep] + cmd[cmd.index('--anim-log') + 2:] +
                         ['--seed-replay', orig], stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    r = load(rep)
    print('%s, seeds %s' % (a.level, ' '.join(map(str, v['give']))))
    print('  drops: original %s; viewer %s' % (o['drop'], v['drop']))
    for s in v['give']:
        so, sv = o['seed'].get(s), v['seed'].get(s)
        if not so or not sv:
            print('  seed %d: thrown in the original %s, in the viewer %s' % (s, bool(so), bool(sv)))
            continue
        (to, po, vo, bo), (tv, pv, vv, bv) = so[0], sv[0]
        ho, hv = math.hypot(vo[0], vo[2]), math.hypot(vv[0], vv[2])
        cosd = (vo[0] * vv[0] + vo[2] * vv[2]) / (ho * hv) if ho and hv else 0
        print('  seed %d thrown at %.2f / %.2f: start gap %.3f; |v| %.2f / %.2f, vy %.1f / %.1f, xz along the same line '
              '(|cos| %.4f); bounce %.2f / %.2f' % (s, to / 100, tv / 100, math.dist(po, pv), math.hypot(*vo),
                                                     math.hypot(*vv), vo[1], vv[1], abs(cosd), bo, bv))
    print("  with the original's speeds: drops %s" % r['drop'])
    for s in v['give']:
        so, sv = o['seed'].get(s), r['seed'].get(s)
        if not so or not sv:
            continue
        to, tv = so[0][0], sv[0][0]
        fo, fv = summary(o['fly'].get(s, []), to), summary(r['fly'].get(s, []), tv)
        tr = {x[0] - tv: x[1] for x in r['fly'].get(s, []) if x[0] >= tv}
        gaps = sorted((math.dist(x[1], tr[x[0] - to]), x[0]) for x in o['fly'].get(s, [])
                      if x[0] >= to and x[0] - to in tr and x[0] - to < 500)
        if gaps:
            print('  seed %d: track gap median %.2f, max %.2f at %.2f s from the drop (%d ticks)' % (
                s, gaps[len(gaps) // 2][0], gaps[-1][0], (gaps[-1][1] - to) / 100, len(gaps)))
        if fo and fv:
            print('    flight: end %.2f / %.2f s, fade %.2f / %.2f s, %d / %d bounces, tops %.1f / %.1f, floors %.1f / '
                  '%.1f, went %.1f / %.1f in xz' % (
                      fo['end'] / 100, fv['end'] / 100, (fo['fade'] or 0) / 100, (fv['fade'] or 0) / 100,
                      len(fo['lows']), len(fv['lows']), max(fo['tops'] or [0]), max(fv['tops'] or [0]),
                      min(fo['lows'] or [0]), min(fv['lows'] or [0]), fo['xz'], fv['xz']))
            if a.verbose:
                print('      original tops %s lows %s' % (['%.1f' % y for y in fo['tops']], ['%.1f' % y for y in fo['lows']]))
                print('      viewer   tops %s lows %s' % (['%.1f' % y for y in fv['tops']], ['%.1f' % y for y in fv['lows']]))


if __name__ == '__main__':
    main()
