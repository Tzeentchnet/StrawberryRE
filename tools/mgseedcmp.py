#!/usr/bin/env python3
# mgseedcmp.py - the seeds she drops in a mini-game crash (0x47e2f0 -> 0x465b70 -> 0x465bd0) and their flight
# (0x465dd0) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side (docs/COLLECT.md §3.2).
# The original runs under tools/vmtrace.py's level warp with breakpoints on 0x465b70 (MGDROP: n, the count, her feet
# and her axes +0x34/+0x40), in 0x465bd0 once the seed's speed is set (0x465d93: MGSEED) and at the end of the flight
# (0x465ed4: MGFLY, with the object [0x50d110] the flight is anchored to). The viewer logs the same lines
# (--anim-log). Written for ROADMAP Phase 5 (the rest of the mini-games' ride).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/mgseedcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
                            [--orig-only]
  LEVEL: MG_01, MG_03, MG_05, MG_06. Writes DIR/mgseed_orig_LEVEL.txt, DIR/mgseed_view_LEVEL.txt and
  DIR/mgseed_replay_LEVEL.txt (default out/shots). The viewer runs twice: on its own (the drops, the slots, the
  speeds' sizes; their directions follow the CRT rand, which the viewer does not draw as the original does there),
  then with --seed-replay, the original's speeds, for the flights.

Lines (t in 1/100 s of VM time):
  MGDROP t n count fx fy fz ax ay az bx by bz     (her feet, her +0x34 and +0x40 axes)
  MGSEED t slot x y z vx vy vz
  MGFLY t slot x y z left anchor ax ay az          (the anchor's slot and +0xc)"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_DROP = 0x465b70     # 0x465b70(n, feet, axes)
BP_THROWN = 0x465d93   # 0x465bd0 once +0x180 is final (esi = the seed)
BP_FLOWN = 0x465ed4    # the end of 0x465dd0 (esi = the seed)
VAR_ANCHOR = 0x50d110  # the last object 0x434950 (slot 3) ran on
COUNT = 0x5593e0


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def vec(addr, n=3):
            b = dbg.read(addr, 4 * n)
            return struct.unpack('<%df' % n, b) if len(b) == 4 * n else (float('nan'),) * n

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

        def on_drop(ctx):
            if not st['lvl']:
                return
            t = t_now()
            n, c = dbg.u32(ctx.Esp + 4), dbg.u32(COUNT)
            feet, ax = vec(dbg.u32(ctx.Esp + 8)), vec(dbg.u32(ctx.Esp + 0xc), 6)
            out.write('MGDROP %d %d %d %s\n' % (t, min(n, c), c, ' '.join('%.4f' % x for x in feet + ax)))

        def on_thrown(ctx):
            if not st['lvl']:
                return
            o = ctx.Esi
            out.write('MGSEED %d %d %s\n' % (t_now(), dbg.u32(o + 4) & 0xffff,
                                             ' '.join('%.3f' % x for x in vec(o + 0xc) + vec(o + 0x180))))

        def on_flown(ctx):
            if not st['lvl']:
                return
            o, an = ctx.Esi, dbg.u32(VAR_ANCHOR)
            out.write('MGFLY %d %d %s %.4f %d %s\n' % (
                t_now(), dbg.u32(o + 4) & 0xffff, ' '.join('%.3f' % x for x in vec(o + 0xc)), vec(o + 0x18c, 1)[0],
                (dbg.u32(an + 4) & 0xffff) if an else -1, ' '.join('%.3f' % x for x in vec(an + 0xc))))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_DROP] = on_drop
        dbg.pre_bps[BP_THROWN] = on_thrown
        dbg.pre_bps[BP_FLOWN] = on_flown

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_mgseed_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {'drop': [], 'seed': [], 'fly': {}}
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'MGDROP':
            r['drop'].append((int(p[1]), int(p[2]), int(p[3]), [float(x) for x in p[4:]]))
        elif p[0] == 'MGSEED':
            r['seed'].append((int(p[1]), int(p[2]), [float(x) for x in p[3:9]]))
        elif p[0] == 'MGFLY':
            f = [float(x) for x in p[3:7]]
            r['fly'].setdefault(int(p[2]), {}).setdefault(int(p[1]), (f[0:3], f[3], int(p[7])))
    return r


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
    ap.add_argument('--orig-only', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'mgseed_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'mgseed_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    if a.orig_only:
        return
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    replay = os.path.join(a.out, 'mgseed_replay_%s.txt' % a.level)
    for log, extra in ((view, []), (replay, ['--seed-replay', orig])):
        rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                              '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log',
                              log] + extra)
        if rc:
            sys.exit('%s exited with %d' % (exe, rc))

    o, v, r = load(orig), load(view), load(replay)
    print('%s: drops original %s, viewer %s' % (a.level, [(d[0], d[1], d[2]) for d in o['drop']],
                                                [(d[0], d[1], d[2]) for d in v['drop']]))
    for do, dv in zip(o['drop'], v['drop']):
        print('  drop %d/%d feet gap %.2f, axes gap %.4f' % (
            do[0], dv[0], max(abs(x - y) for x, y in zip(do[3][:3], dv[3][:3])),
            max(abs(x - y) for x, y in zip(do[3][3:], dv[3][3:]))))
    for so, sv in zip(o['seed'], v['seed']):
        vo, vv = so[2][3:], sv[2][3:]
        print('  seed %d/%d slot %d/%d |v| %.2f/%.2f v %s / %s' % (
            so[0], sv[0], so[1], sv[1], math.hypot(*vo), math.hypot(*vv), ' '.join('%.1f' % x for x in vo),
            ' '.join('%.1f' % x for x in vv)))
    # the flights with the original's speeds: per slot both have, the gap at the same time from the slot's first MGFLY
    print("with the original's speeds:")
    for slot in sorted(set(o['fly']) & set(r['fly'])):
        fo, fv = o['fly'][slot], r['fly'][slot]
        to, tv = sorted(fo), sorted(fv)
        gaps = []
        for i in range(min(len(to), len(tv))):
            po, pv = fo[to[i]][0], fv[tv[i]][0]
            gaps.append(max(abs(x - y) for x, y in zip(po, pv)))
        print('  fly slot %d: original %d..%d (anchor %d), viewer %d..%d (anchor %d), gap median %.2f, worst %.2f' % (
            slot, to[0], to[-1], fo[to[0]][2], tv[0], tv[-1], fv[tv[0]][2], sorted(gaps)[len(gaps) // 2] if gaps
            else 0, max(gaps) if gaps else 0))


if __name__ == '__main__':
    main()
