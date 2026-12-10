#!/usr/bin/env python3
# raycmp.py - the ray 0x416410 (the world's 0x4164f0, then the instances' slot 0x24 0x439210 and the dynamic list) in
# the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, on the same rays.
# The original runs under tools/vmtrace.py (its level warp, optionally --keys-vm) with a breakpoint on the ray's entry
# (its arguments a, b, the cell and the caller) and one on its exit 0x4164e9 (the globals it leaves: the type
# 0x4ec1f0, the fraction 0x4ec1f4, the plane 0x4ec1e0 and the object 0x4ec204). StrawberryRE.exe --view LEVEL --time S
# --ray-replay ORIG --anim-log FILE casts each of those rays again at the tick of its VM time (src/view.c ray_replay)
# and writes RAYREP lines. Written for ROADMAP Phase 5 (docs/RAY.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/raycmp.py LEVEL [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--out DIR] [--exe PATH]
                         [--view-only] [-v]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 10). --keys as tools/plantcmp.py's.
  Writes DIR/ray_orig_LEVEL.txt and DIR/ray_view_LEVEL.txt (default out/shots), then compares, per caller: how many
  rays found the same type (0 nothing, 1 a = b, 2 the world, 3 an instance, and for 3 the same object), and for the
  hits of the same type the largest gap in the fraction and in the plane.

Lines (t in 1/100 s of VM time):
  RAY t caller ax ay az bx by bz -> type frac nx ny nz d obj          (the original's)
  RAYREP t caller ax ay az bx by bz type frac nx ny nz d obj | type frac nx ny nz d obj   (the original's, the port's)"""
import argparse
import collections
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402
import plantcmp  # noqa: E402

BP_RAY = 0x416410     # entry: [esp] the return address, [esp+4] a, [esp+8] b, [esp+0xc] the cell
BP_RAY_END = 0x4164e9 # the common exit


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'cur': None}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def vec(addr):
            b = dbg.read(addr, 12)
            return struct.unpack('<3f', b) if len(b) == 12 else (float('nan'),) * 3

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_ray(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            sp = ctx.Esp
            st['cur'] = (t, dbg.u32(sp) - 5) + vec(dbg.u32(sp + 4)) + vec(dbg.u32(sp + 8))

        def on_end(ctx):
            c = st['cur']
            if c is None or st['done']:
                return
            st['cur'] = None
            typ = dbg.u32(0x4ec1f0)
            fr = struct.unpack('<f', dbg.read(0x4ec1f4, 4))[0]
            pl = struct.unpack('<4f', dbg.read(0x4ec1e0, 16))
            obj = dbg.u32(0x4ec204) if typ == 3 else 0
            out.write('RAY %d %x %.3f %.3f %.3f %.3f %.3f %.3f -> %d %.5f %.4f %.4f %.4f %.3f %u\n' % (
                (c + (typ, fr) + pl + (obj,))))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_RAY] = on_ray
        dbg.pre_bps[BP_RAY_END] = on_end

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_ray_%s.txt' % a.level)]
    if a.keys:
        argv += ['--keys', plantcmp.keys_for(a.keys, 0), '--keys-vm']
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=10)
    ap.add_argument('--keys', default='')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'ray_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'ray_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--ray-replay', orig,
           '--anim-log', view]
    if a.keys:
        cmd += ['--press-vm', '--press', plantcmp.keys_for(a.keys, 1)]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    per = collections.OrderedDict()
    n = 0
    for ln in open(view):
        if not ln.startswith('RAYREP '):
            continue
        p = ln.split()
        k = p.index('|')
        o, v = p[9:k], p[k + 1:]
        n += 1
        caller = p[2]
        s = per.setdefault(caller, dict(n=0, same=0, types=collections.Counter(), dfr=0.0, dpl=0.0, bad=[]))
        s['n'] += 1
        ot, vt = int(o[0]), int(v[0])
        s['types'][ot] += 1
        same = ot == vt and (ot != 3 or o[6] == v[6])
        if same:
            s['same'] += 1
            if ot in (2, 3):
                s['dfr'] = max(s['dfr'], abs(float(o[1]) - float(v[1])))
                s['dpl'] = max(s['dpl'], max(abs(float(o[i]) - float(v[i])) for i in range(2, 5)))
        elif len(s['bad']) < 5:
            s['bad'].append(ln.strip())
    if not n:
        sys.exit('no RAYREP lines in %s' % view)
    print('%s: %d rays' % (a.level, n))
    for c, s in per.items():
        print('  caller %s: %d rays (types %s), %d the same; same-type hits: fraction within %.5f, normal within %.4f' % (
            c, s['n'], ' '.join('%d:%d' % kv for kv in sorted(s['types'].items())), s['same'], s['dfr'], s['dpl']))
        if a.verbose or s['same'] < s['n']:
            for b in s['bad']:
                print('    ' + b)


if __name__ == '__main__':
    main()
