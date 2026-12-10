#!/usr/bin/env python3
# swarmcmp.py - type 320's swarm (0x45d190), her catch mode (+0xd18, 0x454d40) and the hurt it sends (0x453c70) in the
# ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with a breakpoint just after her catch
# (0x452110, ebp = the player): the swarm [0x558654]'s state +0x3a4, catches left +0x3a0, hurt clock +0x3a8, state
# clock +0x3ac, blink +0x3bc and its objects' +0xc, her +0xd18, +0xd1c, the push S+0x110 (+0x75c), +0x2f8, +0x27c and
# her feet +0x240. StrawberryRE.exe --view LEVEL --time S --press-vm --press ... --anim-log FILE writes the same SW
# lines (src/view.c). Written for ROADMAP Phase 5 (docs/TOOLS.md §6).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/swarmcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--set-pos T:X,Y,Z]
                          [--out DIR] [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: default Level_02 (the swarm 1386, its volume 484). N: seconds of level time (default 16). --keys as
  tools/plantcmp.py's; UP is her catch (action 2). --set-pos (default 5:149240,2950,62197, inside volume 484): her
  feet moved there at VM time T in both, after her catch. Writes DIR/swarm_orig_LEVEL.txt and DIR/swarm_view_LEVEL.txt
  (default out/shots), then compares, tick by tick: when the swarm's state changed, her catch mode, each catch and
  each hurt, the gaps in her feet and in the push's clock, and how far the objects are from her in each.

Lines (t in 1/100 s of VM time):
  SW t st=+0x3a4 left=+0x3a0 ht=+0x3a8 stt=+0x3ac blink=+0x3bc cm=+0xd18 ct=+0xd1c push=+0x75c lock=+0x2f8
     cl=+0x27c pos=X,Y,Z (+0x240) then obj:X,Y,Z per listed object
  HURT t kind=K obj=N pos=X,Y,Z: each call of the hurt 0x453c70 (the swarm's kind 0, the contacts' kind 2); the
     original's HURTDIR t dir=X,Y,Z on the next tick is the push's direction it set (the viewer's HURT line has dir=)"""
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
BP_HURT = 0x453c70     # her slot 36, the hurt (ecx = the player, [esp+4] = the hit {obj, ..., kind +0x24})
SWARM = 0x558654       # the type 320 object, one at most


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
            if st.get('hurt'):   # the push's direction S+0xc0 (+0x70c) the hurt set
                st['hurt'] = False
                out.write('HURTDIR %d dir=%.4f,%.4f,%.4f\n' % ((t,) + vec(p + 0x70c)))
            if a.set_pos and not st.get('moved') and t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = struct.pack('<3f', *[float(v) for v in a.set_pos.split(':')[1].split(',')])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                st['moved'] = True
                out.write('SETPOS %d %s\n' % (t, a.set_pos))
            s = dbg.u32(SWARM)
            if not s:
                return
            state, cm = i32(s + 0x3a4), u8(p + 0xd18)
            if not state and not cm:
                return
            out.write('SW %d st=%d left=%d ht=%.4f stt=%.4f blink=%d cm=%d ct=%.4f push=%.4f lock=%.4f cl=%.4f '
                      'pos=%.3f,%.3f,%.3f' % ((t, state, i32(s + 0x3a0), f32(s + 0x3a8), f32(s + 0x3ac), u8(s + 0x3bc),
                                               cm, f32(p + 0xd1c), f32(p + 0x75c), f32(p + 0x2f8), f32(p + 0x27c)) +
                                              vec(p + 0x240)))
            for i in range(min(i32(s + 0x39c), 10)):
                o = dbg.u32(s + 0x16c + 0x38 * i)
                if o:
                    out.write(' %d:%.2f,%.2f,%.2f' % ((dbg.u32(o + 4) & 0xffffff,) + vec(o + 0xc)))
            out.write('\n')

        def on_hurt(ctx):
            if not st['lvl'] or st['done']:
                return
            hit = dbg.u32(ctx.Esp + 4)
            o = dbg.u32(hit)
            out.write('HURT %d kind=%d obj=%d pos=%.3f,%.3f,%.3f\n' % (
                (dbg.u32(vmtrace.VAR_TIME), i32(hit + 0x24), (dbg.u32(o + 4) & 0xffffff) if o else -1) +
                vec(ctx.Ecx + 0x240)))
            st['hurt'] = True

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_HURT] = on_hurt
        dbg.pre_bps[BP_CAUGHT] = on_caught

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_swarm_%s.txt' % a.level), '--keys-vm']
    if a.keys:
        argv += ['--keys', plantcmp.keys_for(a.keys, 0)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    r = {}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] != 'SW':
            continue
        kv = dict(x.split('=') for x in p[2:] if '=' in x)
        objs = {}
        for x in p[2:]:
            if '=' not in x:
                k, v = x.split(':')
                objs[int(k)] = [float(c) for c in v.split(',')]
        r[int(p[1])] = dict(st=int(kv['st']), left=int(kv['left']), ht=float(kv['ht']), stt=float(kv['stt']),
                            blink=int(kv['blink']), cm=int(kv['cm']), ct=float(kv['ct']), push=float(kv['push']),
                            lock=float(kv['lock']), cl=float(kv['cl']),
                            pos=[float(x) for x in kv['pos'].split(',')], objs=objs)
    return r


def hurts(path):
    """the HURT lines: (t, kind, obj) and, for the original, the HURTDIR that follows (the viewer's has dir=)"""
    r, last = [], None
    for ln in open(path):
        p = ln.split()
        if not p or p[0] not in ('HURT', 'HURTDIR'):
            continue
        kv = dict(x.split('=') for x in p[2:] if '=' in x)
        if p[0] == 'HURT':
            last = dict(t=int(p[1]), kind=int(kv['kind']), obj=int(kv['obj']), dir=None)
            r.append(last)
        if 'dir' in kv and last:
            last['dir'] = [float(x) for x in kv['dir'].split(',')]
    return r


def events(s):
    """(t, what) at each change: the swarm's state, her catch mode, a catch, a hurt (the push's clock restarted)"""
    ev, prev = [], None
    for t in sorted(s):
        x = s[t]
        if prev is None:
            ev.append((t, 'state %d left %d' % (x['st'], x['left'])))
        else:
            if x['st'] != prev['st']:
                ev.append((t, 'state %d' % x['st']))
            if x['cm'] != prev['cm']:
                ev.append((t, 'catch mode %s' % ('on' if x['cm'] else 'off')))
            if x['left'] < prev['left']:
                ev.append((t, 'catch, left %d' % x['left']))
            if x['push'] > prev['push'] + 0.05:
                ev.append((t, 'hurt'))
        prev = x
    return ev


def spread(x):
    """the objects' mean distance from her feet"""
    d = [math.dist(q, x['pos']) for q in x['objs'].values()]
    return sum(d) / len(d) if d else 0.0


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_02')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=16)
    ap.add_argument('--keys', default='')
    ap.add_argument('--set-pos', default='5:149240,2950,62197')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--tag')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tag = a.level + ('_' + a.tag if a.tag else '')
    orig = os.path.join(a.out, 'swarm_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'swarm_view_%s.txt' % tag)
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
    o, v = load(orig), load(view)
    if not o or not v:
        sys.exit('no SW lines in %s' % (orig if not o else view))
    print('%s, keys "%s": %d ticks of the original, %d of the viewer' % (a.level, a.keys, len(o), len(v)))
    eo, ev = events(o), events(v)
    print('  original: ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in eo))
    print('  viewer:   ' + '; '.join('%.2f %s' % (t / 100, w) for t, w in ev))
    ho, hv = hurts(orig), hurts(view)
    for name, h in (('original', ho), ('viewer', hv)):
        print('  %s hurts: ' % name + '; '.join('%.2f kind %d obj %d dir %s' % (
            x['t'] / 100, x['kind'], x['obj'], ','.join('%.4f' % c for c in x['dir']) if x['dir'] else '?')
            for x in h))
    gaps = {}
    for t in sorted(o):
        if t not in v:
            continue
        x, y = o[t], v[t]
        k = 'state %d' % x['st'] if x['st'] == y['st'] else 'states %d/%d' % (x['st'], y['st'])
        gaps.setdefault(k, []).append((math.dist(x['pos'], y['pos']), abs(x['push'] - y['push']),
                                       abs(x['ht'] - y['ht']), spread(x), spread(y), t))
    for k in sorted(gaps):
        g = gaps[k]
        d = sorted(e[0] for e in g)
        worst = max(g)
        print('  %s: %d ticks, feet gap median %.3f, max %.3f at %.2f; push max %.4f, hurt clock max %.4f; objects '
              'from her: original mean %.0f, viewer %.0f' % (
                  k, len(g), d[len(d) // 2], worst[0], worst[5] / 100, max(e[1] for e in g), max(e[2] for e in g),
                  sum(e[3] for e in g) / len(g), sum(e[4] for e in g) / len(g)))
    if a.verbose:
        for t in sorted(o):
            if t in v:
                x, y = dict(o[t]), dict(v[t])
                x.pop('objs'), y.pop('objs')
                print('   %d %s | %s' % (t, x, y))


if __name__ == '__main__':
    main()
