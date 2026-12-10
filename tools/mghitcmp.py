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
                                   two runs' values are compared on the ticks both have
The original's run only (2026-12-09, ROADMAP step 92):
  --obj SLOT [--obj-from T --obj-to T] [--obj-mats [--obj-node N]]
  MGOBJ ride|hit t slot fl= sect= posed= now= anim= pos= speed= start= ph= dyn= node:x,y,z ..
                                   at each ride frame (and each crash test) the object's +8, +0x1c, its pose's frame
                                   +0x64 and the frame's count, its clock (+0xd4, +0xd0, +0xc4, +0xcc), its phase bit
                                   +0xfc, whether it is on the dynamic list, and its press nodes' origins from the
                                   frame's matrices ([0x50d174]+0x2c, 0x30 a node, its first at +0x68)
  MGMAT t node base= m0..m11       one node's matrix as stored there (the first press node, or --obj-node)
  --npc-vol
  NVQ t npc x y z                  0x43ced0: an NPC's volume query (+0x2fc), the point 71 above it
  NVT t slot fl= sect= posed= base= vt=   0x437df0 (slot 19) from it: each owner asked, before its pose's refresh
  NVM t slot posed= base= node= m0..m11   0x437e16, after the refresh: the first volume node's matrix the test reads"""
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
FRAME = 0x50d174                    # the frame: +0 its count, +0x2c the node matrices
DYN, DYN_N = 0x4eb1d4, 0x4ec214     # the dynamic list (0x402780) and its count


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

        def obj_line(tag):
            # MGOBJ: the object a.obj's clock and its press nodes' origins, from the frame's matrices
            # ([0x50d174]+0x2c, 0x30 a node, the object's first at +0x68), as they were last posed (+0x64)
            t = t_now()
            if a.obj is None or not a.obj_from <= t <= a.obj_to:
                return
            tab = dbg.u32(dbg.u32(OBJS) + OBJTAB)
            o = dbg.u32(tab + 4 * a.obj) if tab else 0
            if not o:
                return
            s = dbg.u32(o + 0x14c)
            mats = dbg.u32(dbg.u32(FRAME) + 0x2c)
            nd = dbg.read(dbg.u32(s + 0x58), 4 * dbg.u32(s + 0x54)) if s else b''
            dyn = [dbg.u32(DYN + 4 * k) for k in range(min(dbg.u32(DYN_N), 1023))]
            parts = []
            for (n,) in struct.iter_unpack('<I', nd):
                m = struct.unpack('<12f', dbg.read(mats + 0x30 * (n + dbg.u32(o + 0x68) - 1), 0x30))
                parts.append('%d:%.1f,%.1f,%.1f' % (n, m[9], m[10], m[11]))
            out.write('MGOBJ %s %d %d fl=%x sect=%d posed=%d now=%d anim=%d pos=%.4f speed=%.4f start=%.4f '
                      'ph=%x dyn=%d %s\n' % (tag, t, a.obj, dbg.u32(o + 8), dbg.u32(o + 0x1c) - (
                          1 << 32 if dbg.u32(o + 0x1c) >> 31 else 0), dbg.u32(o + 0x64), dbg.u32(dbg.u32(FRAME)),
                          dbg.u32(o + 0xd4) - (1 << 32 if dbg.u32(o + 0xd4) >> 31 else 0), f32(o + 0xd0),
                          f32(o + 0xc4), f32(o + 0xcc), dbg.u32(o + 0xfc), o in dyn, ' '.join(parts)))
            if a.obj_mats:
                n = a.obj_node or (struct.unpack('<I', nd[:4])[0] if nd else 1)
                raw = dbg.read((mats + 0x30 * (n + dbg.u32(o + 0x68) - 1)) & 0xffffffff, 0x30)
                out.write('MGMAT %d %d base=%d %s\n' % (t, n, dbg.u32(o + 0x68), ' '.join(
                    '%.4f' % x for x in struct.unpack('<12f', raw)) if len(raw) == 0x30 else '-'))

        def on_nvq(ctx):
            # 0x43ced0(point, -1, actor): an NPC's volumes (+0x2fc), the point 71 above it
            if not st['lvl'] or not a.npc_vol:
                return
            p = struct.unpack('<3f', dbg.read(dbg.u32(ctx.Esp + 4), 12))
            out.write('NVQ %d %d %.3f %.3f %.3f\n' % (t_now(), dbg.u32(dbg.u32(ctx.Esp + 0xc) + 4) & 0xffffff, *p))

        def on_nvt(ctx):
            # 0x437df0 (slot 19) from 0x43ced0: the owner asked, its +8 and +0x1c
            if not st['lvl'] or not a.npc_vol or dbg.u32(ctx.Esp) != 0x43cf40:
                return
            o = ctx.Ecx
            out.write('NVT %d %d fl=%x sect=%d posed=%d base=%d vt=%x\n' % (
                t_now(), dbg.u32(o + 4) & 0xffffff, dbg.u32(o + 8),
                dbg.u32(o + 0x1c) - (1 << 32 if dbg.u32(o + 0x1c) >> 31 else 0), dbg.u32(o + 0x64), dbg.u32(o + 0x68),
                dbg.u32(o)))
            st['nvt'] = o

        def on_nvm(ctx):
            # 0x437e16, after the pose: the matrices the test reads (first volume node)
            o = st.pop('nvt', None)
            if not st['lvl'] or not a.npc_vol or o is None or ctx.Edi != o:
                return
            s = dbg.u32(o + 0x14c)
            n = dbg.u32(dbg.u32(s + 0x48))
            base = dbg.u32(o + 0x68)
            raw = dbg.read((dbg.u32(dbg.u32(FRAME) + 0x2c) + 0x30 * (n + base - 1)) & 0xffffffff, 0x30)
            out.write('NVM %d %d posed=%d base=%d node=%d %s\n' % (
                t_now(), dbg.u32(o + 4) & 0xffffff, dbg.u32(o + 0x64), base, n,
                ' '.join('%.3f' % x for x in struct.unpack('<12f', raw)) if len(raw) == 0x30 else '-'))

        def on_test(ctx):
            if not st['lvl']:
                return
            ref = dbg.u32(HIT_REF)
            o = ctx.Ecx
            slot = (dbg.u32(o + 4) & 0xffffff) if o else -1
            st['hit'] = [t_now(), dbg.u32(HIT_TYPE), slot, ref & 0xffffff, 0]
            obj_line('hit')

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
        if a.npc_vol:
            dbg.pre_bps[0x43ced0] = on_nvq
            dbg.pre_bps[0x437df0] = on_nvt
            dbg.pre_bps[0x437e16] = on_nvm
        dbg.pre_bps[RIDE[0]] = lambda ctx: st['lvl'] and (t_now(), obj_line('ride'))   # each ride frame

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
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--obj', type=int, help='log this slot each ride frame (MGOBJ) from --obj-from to --obj-to')
    ap.add_argument('--obj-from', type=int, default=0, help='VM time (1/100 s)')
    ap.add_argument('--obj-to', type=int, default=1 << 30)
    ap.add_argument('--obj-mats', action='store_true', help='also its first press node\'s matrix (MGMAT)')
    ap.add_argument('--npc-vol', action='store_true', help='log the NPCs\' volume queries (NVQ, NVT)')
    ap.add_argument('--obj-node', type=int, default=0, help='MGMAT: this node (1-based), not the first press node')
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
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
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
