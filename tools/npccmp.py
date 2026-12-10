#!/usr/bin/env python3
# npccmp.py - the walks of the NPCs (types 100..102: birds, bats, butterflies) along their NpcPaths in the ORIGINAL
# Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with a breakpoint on the NPC step 0x462470 (slot 30, from
# the tick 0x463a90; ecx = the NPC): its state as the previous frame left it. StrawberryRE.exe --view LEVEL --time S
# --anim-log FILE writes the same lines after each tick (src/npc.c). Written for ROADMAP Phase 5 (docs/NPC.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/npccmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [--every S]
                              [--speed V] [-v]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 15).
  Writes DIR/npc_orig_LEVEL.txt and DIR/npc_view_LEVEL.txt (default out/shots), then compares them. The original
  logs each NPC once every --every seconds (default 0.5) of the frames it steps it, the viewer every tick. For an NPC
  walking its path: how far each original sample is from the viewer's track, how far ahead the viewer is there
  (its walk starts before the original's long first frames), and the heading there. For one standing: its position
  and +0x40 axis at the original's last sample. NPCs the original steps before they have a path are compared with
  the viewer's NPCINIT lines (the init's lift to 70 above the floor and the reset's heading), or its NPCRESET line
  (App::EnterLevel's reset of every NPC, with the height the messages have set) after them.
  --speed V: a test of the walk where the level's NPCs stand still (speed 0) or off screen: both sides set the speed
  +0x1c8 of every NPC on a path to V before each step (the viewer's --npc-speed). -v: every sample.

Lines (time in 1/100 s of VM time):
  NPC t slot x y z heading point sub speed wait hidden path fx fy fz
      position +0xc, heading +0x290 (the turn controller +0x280's second angle, which the matrix uses), the follower's
      point +0x14 and sample +0x20, its speed +0x24 and wait +0x1c (-1 -1 0 0 without a path), +0x2e3 (hidden), 1 when
      it has a path (+0x2d4), and the matrix row +0x40 (forward: minus the heading's direction)
  NPCINIT t slot x y z heading, NPCRESET 0 slot x y z heading (the viewer's): after the init, after the reset-all"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_STEP = 0x462470   # ecx = the NPC


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'last': {}}
    out = open(path, 'w')
    every = max(1, int(round(a.every * 100)))

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            st['last'] = {}
            return old_load(ctx)

        def on_step(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            n = ctx.Ecx
            s = dbg.u32(n + 4) & 0xffffff
            k = t // every
            if st['last'].get(s) == k and not a.speed:
                return
            log = st['last'].get(s) != k
            st['last'][s] = k
            fol = dbg.u32(n + 0x2e8)
            on = 1 if dbg.u32(n + 0x2d4) and fol else 0
            if a.speed and on and f32(dbg, n + 0x1c8) != a.speed:   # before the follower reads it
                dbg.write(n + 0x1c8, struct.pack('<f', a.speed))
            if log:
                out.write('NPC %d %d %.3f %.3f %.3f %.4f %d %d %.3f %.3f %d %d %.4f %.4f %.4f\n' % (
                    t, s, f32(dbg, n + 0xc), f32(dbg, n + 0x10), f32(dbg, n + 0x14), f32(dbg, n + 0x290),
                    dbg.u32(fol + 0x14) if on else -1, dbg.u32(fol + 0x20) if on else -1,
                    f32(dbg, fol + 0x24) if on else 0, f32(dbg, fol + 0x1c) if on else 0,
                    dbg.read(n + 0x2e3, 1)[0], on, f32(dbg, n + 0x40), f32(dbg, n + 0x44), f32(dbg, n + 0x48)))

        old_tick = dbg.pre_bps[vmtrace.BP_TICK]

        def on_tick(ctx):   # done at the VM's time too: the level may step no NPC that late (Level_01's cut-scene).
            # The first tick of a level still sees the last level's time
            st['ticks'] = st.get('ticks', 0) + 1 if st['lvl'] else 0
            if st['ticks'] > 1 and not st['done'] and a.seconds * 100 < dbg.u32(vmtrace.VAR_TIME) < 1 << 31:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            return old_tick(ctx)

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_STEP] = on_step
        dbg.pre_bps[vmtrace.BP_TICK] = on_tick

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_npc_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    """{slot: [(t, fields)]}: x y z heading point sub speed wait hidden path fx fy fz"""
    r = {}
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if len(p) < 16 or p[0] != 'NPC':
                continue
            r.setdefault(int(p[2]), []).append((int(p[1]), [float(x) for x in p[3:]]))
    return r


def nearest(track, q):
    """the point of the polyline track (viewer samples) nearest q: (distance, index of the sample before it, t)"""
    best = (float('inf'), 0, 0.0)
    for k in range(len(track) - 1):
        a, b = track[k][1][:3], track[k + 1][1][:3]
        ab = [b[i] - a[i] for i in range(3)]
        l2 = sum(x * x for x in ab)
        u = 0.0 if l2 == 0 else max(0.0, min(1.0, sum((q[i] - a[i]) * ab[i] for i in range(3)) / l2))
        c = [a[i] + u * ab[i] for i in range(3)]
        d = math.dist(c, q)
        if d < best[0]:
            best = (d, k, track[k][0] + u * (track[k + 1][0] - track[k][0]))
    if len(track) == 1:
        best = (math.dist(track[0][1][:3], q), 0, float(track[0][0]))
    return best


def adiff(a, b):
    d = abs(a - b) % (2 * math.pi)
    return min(d, 2 * math.pi - d)


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=15)
    ap.add_argument('--every', type=float, default=0.5)
    ap.add_argument('--speed', type=float, default=0)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'npc_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'npc_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view] +
                         (['--npc-speed', str(a.speed)] if a.speed else []), stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig), load(view)
    init = {}
    with open(view) as f:
        for ln in f:
            p = ln.split()
            if len(p) >= 7 and p[0] in ('NPCINIT', 'NPCRESET'):   # the reset-all after the init, when there
                init[int(p[2])] = [float(x) for x in p[3:7]]
    firsts = [(s, o[s][0][1]) for s in sorted(o) if o[s][0][1][9] == 0 and s in init]
    if firsts:   # the original's first step before any path: where the init and reset left it
        dy = max(abs(po[1] - init[s][1]) for s, po in firsts)
        dxz = max(math.hypot(po[0] - init[s][0], po[2] - init[s][2]) for s, po in firsts)
        dh = max(adiff(po[3], init[s][3]) for s, po in firsts)
        print('init (%d NPCs stepped before a path): position within %.3f in xz and %.3f in y, heading within %.4f' % (
            len(firsts), dxz, dy, dh))
    print('%s: %d NPCs stepped in the original, %d in the viewer' % (a.level, len(o), len(v)))
    worst = []
    for s in sorted(o):
        if s not in v:
            print('  slot %d: only in the original' % s)
            continue
        walk = [x for x in o[s] if x[1][9] == 1]
        track = [x for x in v[s] if x[1][9] == 1]
        if not walk and track:
            print('  slot %4d: stepped only before its path (the init above)' % s)
            continue
        if not walk or not track:   # standing: position and axis at the original's last sample
            to, po = o[s][-1]
            tv, pv = min(v[s], key=lambda x: abs(x[0] - to))
            d = math.dist(po[:3], pv[:3])
            print('  slot %4d: standing (path %d/%d), at %6.2f s position %.2f off, axis %.4f' % (
                s, po[9], pv[9], to / 100, d, math.dist(po[10:13], pv[10:13])))
            worst.append(d)
            continue
        dmax, lag, hmax, prev = 0.0, [], 0.0, None
        for to, po in walk:
            near = [x for x in track if abs(x[0] - to) <= 150]   # the same lap: within 1.5 s
            d, k, tv = nearest(near or track, po[:3])
            track_k = (near or track)[k]
            dmax = max(dmax, d)
            if prev is not None and math.dist(prev, po[:3]) > 0.01:   # moved: a parked one matches any time
                lag.append(tv - to)
            prev = po[:3]
            hv = track_k[1][3]
            hmax = max(hmax, adiff(po[3], hv))
            if a.verbose:
                print('  %4d %6.2f  orig %s  view %.2f s %s  (%.2f)' % (s, to / 100, ' '.join('%g' % x for x in po[:9]),
                                                                    tv / 100, ' '.join('%g' % x for x in track_k[1][:9]), d))
        worst.append(dmax)
        print('  slot %4d: %3d samples on its path, at most %.2f off the viewer track, the viewer %+.2f..%+.2f s '
              'ahead, heading within %.3f' % (s, len(walk), dmax, -max(lag or [0]) / 100, -min(lag or [0]) / 100, hmax))
    if worst:
        print('%d of %d NPCs within 1 unit of the viewer' % (sum(1 for w in worst if w <= 1), len(worst)))


if __name__ == '__main__':
    main()
