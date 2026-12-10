#!/usr/bin/env python3
# npchurtcmp.py - the NPCs' contact hurt (types 100/101, slot 62 0x4629f0) in the ORIGINAL Strawberry.exe and in
# StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with breakpoints on the NPCs' test 0x4629f0
# (ecx = the NPC: its slot, +0xc, its radius +0x1b0 and height +0x1a8, once per NPC), on the hurt 0x453c70 (the hit:
# its object, kind +0x24, direction +8) and just after her catch (0x452110, ebp = the player: her +0xc, the push
# S+0x110 = +0x75c and the lock +0x2f8 while a push or the lock runs). StrawberryRE.exe --view LEVEL --time S
# --anim-log FILE writes the same NPCT, HURT and HP lines (src/view.c). Written for ROADMAP Phase 5 (docs/NPC.md §5.2).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/npchurtcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--set-pos T:X,Y,Z]
                           [--out DIR] [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: default Level_03 (its NPCs 405 and 408 run into her once her input is on, at 18 s). --keys as
  tools/plantcmp.py's. Writes DIR/npchurt_orig_LEVEL.txt and DIR/npchurt_view_LEVEL.txt (default out/shots), then
  compares the hurts (time, kind, object, direction), the NPCs' radii and her position.

Lines (t in 1/100 s of VM time):
  NPCT t SLOT r=+0x1b0 h=+0x1a8          the first test of each NPC (its radius and height)
  NT t SLOT X,Y,Z her=X,Y,Z              --track: each test (the NPC's +0xc and hers); HURTR the refused hurts
  HURT t kind=K obj=N dir=X,Y,Z npc=X,Y,Z each hurt 0x453c70 not refused (the hit's direction, the NPC's +0xc)
  HP t pos=X,Y,Z push=S lock=L            her +0xc while a push or the lock runs, and on the tick after"""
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

BP_CAUGHT = 0x452110   # her update 0x451e10, after its call of 0x454d40 (ebp = the player)
BP_TEST = 0x4629f0     # the NPCs' slot 62 (ecx = the NPC), from their step 0x462470 when their sphere is in view
BP_HURT = 0x453c70     # her slot 36, the hurt (ecx = the player, [esp+4] = the hit {obj, 0, dir, ..., kind +0x24})


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'logged': False, 'npcs': set()}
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
            st['p'] = p
            if a.set_pos and not st.get('moved') and t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = struct.pack('<3f', *[float(v) for v in a.set_pos.split(':')[1].split(',')])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                st['moved'] = True
                out.write('SETPOS %d %s\n' % (t, a.set_pos))
            push, lock = f32(p + 0x75c), f32(p + 0x2f8)
            on = push > 0 or lock > 0
            if on or st['logged']:
                out.write('HP %d pos=%.3f,%.3f,%.3f push=%.4f lock=%.4f\n' % ((t,) + vec(p + 0xc) + (push, lock)))
            st['logged'] = on

        def on_test(ctx):
            if not st['lvl'] or st['done']:
                return
            o = ctx.Ecx
            slot = dbg.u32(o + 4) & 0xffffff
            if a.track:
                out.write('NT %d %d %.3f,%.3f,%.3f her=%.3f,%.3f,%.3f\n' % (
                    (dbg.u32(vmtrace.VAR_TIME), slot) + vec(o + 0xc) + (vec(st['p'] + 0xc) if 'p' in st else (0, 0, 0))))
            if slot in st['npcs']:
                return
            st['npcs'].add(slot)
            out.write('NPCT %d %d r=%g h=%g\n' % (dbg.u32(vmtrace.VAR_TIME), slot, f32(o + 0x1b0), f32(o + 0x1a8)))

        def on_hurt(ctx):
            if not st['lvl'] or st['done']:
                return
            p = ctx.Ecx
            hit = dbg.u32(ctx.Esp + 4)
            o = dbg.u32(hit)
            if dbg.u32(p + 0x25c) == 2 or f32(p + 0x75c) > 0 or f32(p + 0x2f8) > 0:
                if a.track:   # refused (the viewer logs only the hurts that land)
                    out.write('HURTR %d obj=%d pos=%.3f,%.3f,%.3f\n' % (
                        (dbg.u32(vmtrace.VAR_TIME), (dbg.u32(o + 4) & 0xffffff) if o else -1) + vec(p + 0xc)))
                return
            out.write('HURT %d kind=%d obj=%d dir=%.4f,%.4f,%.4f npc=%.3f,%.3f,%.3f\n' % (
                (dbg.u32(vmtrace.VAR_TIME), i32(hit + 0x24), (dbg.u32(o + 4) & 0xffffff) if o else -1)
                + vec(hit + 8) + (vec(o + 0xc) if o else (0.0, 0.0, 0.0))))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_HURT] = on_hurt
        dbg.pre_bps[BP_CAUGHT] = on_caught
        dbg.pre_bps[BP_TEST] = on_test

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_npchurt_%s.txt' % a.level), '--keys-vm']
    if a.keys:
        argv += ['--keys', plantcmp.keys_for(a.keys, 0)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    hp, ev, npc = {}, [], {}
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'HURT':
            kv = dict(x.split('=') for x in p[2:] if '=' in x)
            ev.append((int(p[1]), int(kv['kind']), int(kv['obj']),
                       [float(x) for x in kv['dir'].split(',')] if 'dir' in kv else None,
                       [float(x) for x in kv['npc'].split(',')] if 'npc' in kv else None))
        elif p[0] == 'NPCT':
            npc[int(p[2])] = ' '.join(p[3:])
        elif p[0] == 'HP':
            kv = dict(x.split('=') for x in p[2:])
            hp[int(p[1])] = dict(pos=[float(x) for x in kv['pos'].split(',')], push=float(kv['push']),
                                 lock=float(kv['lock']))
    return hp, ev, npc


def check_tests(path, npc_r=25.0, npc_h=25.0, her_r=50 * 0.8, her_h=170 * 0.8):
    """--track: the cylinders' test 0x43c0e0 as src/view.c npc_contact makes it, on each NT line of the original
    (its NPC's +0xc and hers), against the original's calls of the hurt (HURT and HURTR) on that tick"""
    tests, calls = [], set()
    for ln in open(path):
        p = ln.split()
        if p and p[0] == 'NT':
            tests.append((int(p[1]), int(p[2]), [float(x) for x in p[3].split(',')],
                          [float(x) for x in p[4].split('=')[1].split(',')]))
        elif p and p[0] in ('HURT', 'HURTR'):
            calls.add((int(p[1]), int(dict(x.split('=') for x in p[2:] if '=' in x)['obj'])))
    ok, bad, edge = 0, [], []
    for t, s, n, h in tests:
        d = math.hypot(n[0] - h[0], n[2] - h[2])
        pred = d < npc_r + her_r and npc_h + n[1] > h[1] and her_h + h[1] > n[1]
        if pred == ((t, s) in calls):
            ok += 1
        else:
            bad.append((t, s, d))
        if abs(d - (npc_r + her_r)) < 8:
            edge.append((t, s, d, pred))
    return ok, bad, edge


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_03')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=22)
    ap.add_argument('--keys', default='')
    ap.add_argument('--set-pos', default='')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--track', action='store_true', help='NT lines: the position of each NPC at each test')
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'npchurt_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'npchurt_view_%s.txt' % tag)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view, '--mute']
    if a.keys:
        cmd += ['--press-vm', '--press', plantcmp.keys_for(a.keys, 1)]
    if a.set_pos:
        cmd += ['--set-pos', a.set_pos]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    (oh, oe, on), (vh, ve, vn) = load(orig), load(view)
    print('%s, keys "%s": %d NPCs tested in the original, %d in the viewer' % (a.level, a.keys, len(on), len(vn)))
    for s in sorted(set(on) | set(vn)):
        if on.get(s) != vn.get(s):
            print('  NPC %d: original %s, viewer %s' % (s, on.get(s), vn.get(s)))
    for name, ev in (('original', oe), ('viewer', ve)):
        print('  %s hurts: ' % name + '; '.join(
            '%.2f kind %d obj %d%s' % (t / 100, k, o, ' dir %.4f,%.4f,%.4f' % tuple(d) if d else '')
            for t, k, o, d, _ in ev))
    both = sorted(set(oh) & set(vh))
    if both:
        d = [math.dist(oh[t]['pos'], vh[t]['pos']) for t in both]
        k = max(range(len(d)), key=lambda i: d[i])
        print('  %d common push ticks: her position gap median %.3f, max %.3f at %.2f' % (
            len(both), sorted(d)[len(d) // 2], d[k], both[k] / 100))
    if a.track and not a.view_only:
        ok, bad, edge = check_tests(orig)
        print('  the test on the original\'s %d NPC tests: %d agree with its calls of the hurt, %d not%s' % (
            ok + len(bad), ok, len(bad), (': ' + ', '.join('%.2f %d at %.2f' % (t / 100, s, d) for t, s, d in bad[:10]))
            if bad else ''))
        print('  near the edge (65): ' + ', '.join('%.2f %d %.2f %s' % (t / 100, s, d, 'in' if p else 'out')
                                                  for t, s, d, p in edge[:12]))
    if a.verbose:
        for t in sorted(set(oh) | set(vh)):
            print('   %d %s | %s' % (t, oh.get(t), vh.get(t)))


if __name__ == '__main__':
    main()
