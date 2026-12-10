#!/usr/bin/env python3
# blendcmp.py - the player's pose blends in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with breakpoints on her update 0x451e10 (which object she
# is), the blender's start 0x442390 (from the count 0x441e90's table, or a call of her own: the return address tells
# them apart) and 0x435ce0 (the count's phase sync). StrawberryRE.exe --view LEVEL --time S --anim-log FILE writes the
# same lines (src/view.c, src/level/anim.c). Written for ROADMAP Phase 5 (docs/DIALOG.md §3).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/blendcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 15).
  Writes DIR/blend_orig_LEVEL.txt and DIR/blend_view_LEVEL.txt (default out/shots), then compares them.

Lines (time in 1/100 s of VM time):
  PBLEND t slot dur from to caller     a blend started on her pose: its length, the animation at the last count
                                       (+0x04) and the one now (+0xd4); the caller: 441f03 = the table, else her own
                                       call (the original's return address; "own" in the viewer)
  PSYNC t slot frac                    0x435ce0: the new clip goes on at the old one's phase frac"""
import argparse
import difflib
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_UPDATE = 0x451e10   # ecx = the player
BP_BLEND = 0x442390    # ecx = the blender (its +0 the instance), [esp+4] = the time
BP_SYNC = 0x435ce0     # [esp+4] = the instance, [esp+8] = the phase (+0x08)
AUTO = 0x441f03        # 0x442390's return address in the count


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'player': 0}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            st['player'] = 0
            return old_load(ctx)

        def now():
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100 and not st['done']:
                st['done'] = True
                out.flush()
                dbg.kill()
            return t

        def live():
            return st['lvl'] and not st['done'] and st['player']

        def slot(o):
            return dbg.u32(o + 4) & 0xffffff if o else -1

        def on_update(ctx):
            if st['lvl']:
                st['player'] = ctx.Ecx

        def on_blend(ctx):
            b = ctx.Ecx
            inst = dbg.u32(b)
            if not live() or inst != st['player']:
                return
            if f32(dbg, b + 0xc) == f32(dbg, b + 0x10):   # one started this frame: 0x442390 does nothing
                return
            out.write('PBLEND %d %d %.4f %d %d %x\n' % (now(), slot(inst), f32(dbg, ctx.Esp + 4),
                                                         struct.unpack('<i', struct.pack('<I', dbg.u32(b + 4)))[0],
                                                         dbg.u32(inst + 0xd4), dbg.u32(ctx.Esp)))

        def on_sync(ctx):
            inst = dbg.u32(ctx.Esp + 4)
            if live() and inst == st['player']:
                out.write('PSYNC %d %d %.4f\n' % (now(), slot(inst), f32(dbg, ctx.Esp + 8)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_UPDATE] = on_update
        dbg.pre_bps[BP_BLEND] = on_blend
        dbg.pre_bps[BP_SYNC] = on_sync

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_blend_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    ev = []
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if len(p) >= 4 and p[0] in ('PBLEND', 'PSYNC'):
                ev.append((p[0], int(p[1]), p[2:]))
    return ev


def key(e):
    # length and from: for her own calls the original reads +0xd4 before the clock and the viewer after it
    tag, _, r = e
    if tag != 'PBLEND':
        return (tag,)
    auto = len(r) > 4 and r[4] == '%x' % AUTO
    return (tag, '%.2f' % float(r[1]), r[2], r[3] if auto else 'own')


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=15)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'blend_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'blend_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view],
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    lim = a.seconds * 100
    o, v = [e for e in load(orig) if e[1] <= lim], [e for e in load(view) if e[1] <= lim]
    print('%s: %d blends and syncs in the original, %d in the viewer' % (a.level, len(o), len(v)))
    # in order: difflib's alignment on (tag, length, from)
    def row(x, side):
        return '  %-6s %-30s %s' % (x[0], ' '.join(x[2][1:]), side)
    same = 0
    sm = difflib.SequenceMatcher(None, [key(e) for e in o], [key(e) for e in v], autojunk=False)
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == 'equal':
            for e, x in zip(o[i1:i2], v[j1:j2]):
                print(row(e, 'orig %6.2f s  view %6.2f s  (%+.2f)' % (e[1] / 100, x[1] / 100, (x[1] - e[1]) / 100)))
                same += 1
            continue
        for e in o[i1:i2]:
            print(row(e, 'orig %6.2f s  view -' % (e[1] / 100)))
        for x in v[j1:j2]:
            print(row(x, 'orig -         view %6.2f s' % (x[1] / 100)))
    print('%d of %d the same' % (same, len(o)))


if __name__ == '__main__':
    main()
