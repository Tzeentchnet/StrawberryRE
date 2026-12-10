#!/usr/bin/env python3
# wadecmp.py - type 325's take (0x466b20), its return (slot 2, 0x466ae0) and her wade +0xd30 in the ORIGINAL
# Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with breakpoints on the take (ecx = the object:
# its slot, +0x178 taken, +0x180 the wade it gives), on its reset (after the level's start: a return) and just after
# her catch (0x452110, ebp = the player): her +0xd30, the input ramp's full speed +0x6b8 and speed +0x6b0, her
# animation +0xd4 and her feet +0x240, while the wade runs and on the tick after. StrawberryRE.exe --view LEVEL --time
# S --set-pos ... --anim-log FILE writes the same WADE and WD lines (src/view.c). Written for ROADMAP Phase 5
# (docs/TOOLS.md §6.4).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/wadecmp.py [LEVEL] [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--set-pos T:X,Y,Z]
                         [--out DIR] [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: default Level_03 (object 760, whose wade the script sets to 2 s with message 493). --set-pos (default
  5:-11223,-1250,-28424, above 760): her feet moved there at VM time T in both, after her catch. --keys as
  tools/plantcmp.py's. Writes DIR/wade_orig_LEVEL.txt and DIR/wade_view_LEVEL.txt (default out/shots), then compares
  the takes and returns, the wade's ticks, her speed and animation, and her feet.

Lines (t in 1/100 s of VM time):
  WADE t take SLOT WADE        the take ran on a not-yet-taken object (the original's breakpoint skips the others)
  WADE t back SLOT             its reset after the level's start: back to be taken again
  HURT t kind=K obj=N           each call of the hurt 0x453c70
  OB t SLOT seen=+0x174 clock=+0x17c taken=+0x178   a taken object, each tick until its return
  WD t wade=+0xd30 full=+0x6b8 sp=+0x6b0 anim=+0xd4 pos=X,Y,Z (+0x240), while +0xd30 > 0 and on the tick after"""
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

BP_CAUGHT = 0x452110   # her update 0x451e10, after its call of 0x454d40 (ebp = the player), before 0x4521e9
BP_TAKE = 0x466b20     # type 325's take (ecx = the object), from her physics' contacts 0x479324
BP_HURT = 0x453c70     # her slot 36, the hurt (ecx = the player, [esp+4] = the hit {obj, ..., kind +0x24})
BP_RESET = 0x466ae0    # type 325's slot 2 (ecx = the object): its start, and its return in its tick 0x466bd0


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'logged': False}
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
            st['run'] = True
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            p = ctx.Ebp
            if a.set_pos and not st.get('moved') and t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = struct.pack('<3f', *[float(v) for v in a.set_pos.split(':')[1].split(',')])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                st['moved'] = True
                out.write('SETPOS %d %s\n' % (t, a.set_pos))
            wade = f32(p + 0xd30)
            if wade > 0 or st['logged']:
                out.write('WD %d wade=%.4f full=%g sp=%.4f anim=%d pos=%.3f,%.3f,%.3f\n' % (
                    (t, wade, f32(p + 0x6b8), f32(p + 0x6b0), i32(p + 0xd4)) + vec(p + 0x240)))
            st['logged'] = wade > 0
            for o in list(st.setdefault('objs', [])):   # the taken objects until their return
                taken = dbg.u32(o + 0x178)
                out.write('OB %d %d seen=%d clock=%.4f taken=%d\n' % (t, dbg.u32(o + 4) & 0xffffff, dbg.read(o + 0x174, 1)[0],
                                                                    f32(o + 0x17c), taken))
                if not taken:
                    st['objs'].remove(o)

        def on_take(ctx):
            if not st['lvl'] or st['done']:
                return
            o = ctx.Ecx
            if dbg.u32(o + 0x178):
                return
            out.write('WADE %d take %d %.3f\n' % (dbg.u32(vmtrace.VAR_TIME), dbg.u32(o + 4) & 0xffffff,
                                                  f32(o + 0x180)))
            st.setdefault('objs', []).append(o)

        def on_reset(ctx):
            if not st['lvl'] or st['done'] or not st.get('run'):
                return
            out.write('WADE %d back %d\n' % (dbg.u32(vmtrace.VAR_TIME), dbg.u32(ctx.Ecx + 4) & 0xffffff))

        def on_hurt(ctx):
            if not st['lvl'] or st['done']:
                return
            hit = dbg.u32(ctx.Esp + 4)
            o = dbg.u32(hit)
            out.write('HURT %d kind=%d obj=%d\n' % (dbg.u32(vmtrace.VAR_TIME), i32(hit + 0x24),
                                                    (dbg.u32(o + 4) & 0xffffff) if o else -1))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_HURT] = on_hurt
        dbg.pre_bps[BP_CAUGHT] = on_caught
        dbg.pre_bps[BP_TAKE] = on_take
        dbg.pre_bps[BP_RESET] = on_reset

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_wade_%s.txt' % a.level), '--keys-vm']
    if a.keys:
        argv += ['--keys', plantcmp.keys_for(a.keys, 0)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    wd, ev = {}, []
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'WADE':
            ev.append((int(p[1]), ' '.join(p[2:])))
        elif p[0] == 'HURT':
            ev.append((int(p[1]), 'hurt ' + ' '.join(x for x in p[2:] if x.startswith(('kind=', 'obj=')))))
        elif p[0] == 'WD':
            kv = dict(x.split('=') for x in p[2:])
            wd[int(p[1])] = dict(wade=float(kv['wade']), full=float(kv['full']), sp=float(kv['sp']),
                                 anim=int(kv['anim']), pos=[float(x) for x in kv['pos'].split(',')])
    return wd, ev


def runs(wd, key):
    """the runs of equal values of key: (first tick, last tick, value), over gaps of a few ticks"""
    r = []
    for t in sorted(wd):
        v = wd[t][key]
        if r and r[-1][2] == v and t - r[-1][1] <= 8:   # the original's frames can skip ticks
            r[-1][1] = t
        else:
            r.append([t, t, v])
    return r


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_03')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=9)
    ap.add_argument('--keys', default='')
    ap.add_argument('--set-pos', default='5:-11223,-1250,-28424')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'wade_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'wade_view_%s.txt' % tag)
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
    (ow, oe), (vw, ve) = load(orig), load(view)
    print('%s, keys "%s": %d wade ticks in the original, %d in the viewer' % (a.level, a.keys, len(ow), len(vw)))
    print('  original: ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in oe))
    print('  viewer:   ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in ve))
    for key in ('full', 'anim'):
        for name, wd in (('original', ow), ('viewer', vw)):
            print('  %s %s: ' % (name, key) + ', '.join('%.2f-%.2f %g' % (r[0] / 100, r[1] / 100, r[2])
                                                    for r in runs(wd, key)))
    both = sorted(set(ow) & set(vw))
    if both:
        d = [math.dist(ow[t]['pos'], vw[t]['pos']) for t in both]
        w = [abs(ow[t]['wade'] - vw[t]['wade']) for t in both]
        s = [abs(ow[t]['sp'] - vw[t]['sp']) for t in both]
        k = max(range(len(d)), key=lambda i: d[i])
        print('  %d common ticks: feet gap median %.3f, max %.3f at %.2f; wade max %.4f; speed max %.3f' % (
            len(both), sorted(d)[len(d) // 2], d[k], both[k] / 100, max(w), max(s)))
    if a.verbose:
        for t in sorted(set(ow) | set(vw)):
            print('   %d %s | %s' % (t, ow.get(t), vw.get(t)))


if __name__ == '__main__':
    main()
