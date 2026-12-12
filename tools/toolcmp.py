#!/usr/bin/env python3
# toolcmp.py - the tools the player holds (her controllers +0xc98, +0xc7c and +0xcb8) in the ORIGINAL Strawberry.exe
# and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with a breakpoint on her slot 4 0x451a60 (ecx = the
# player), which runs the controllers: each frame logs their state as the previous frame left it. StrawberryRE.exe
# --view LEVEL --time S --anim-log FILE writes the same lines after each tick (src/view.c tool_tick_all). Written for
# ROADMAP Phase 5 (docs/TOOLS.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/toolcmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [-v]
  LEVEL: Garden, Level_01, MG_02, ... N: seconds of level time (default 6).
  Writes DIR/tool_orig_LEVEL.txt and DIR/tool_view_LEVEL.txt (default out/shots), then compares them, per controller:
  - when it was shown (on), when its tool was detached faded out, and its state at the end;
  - the fade +0x78 against the time since the first sample (the original's first frames are long: the times
    differ by a constant), as how long it took to go from 0.95 to 0 when shown, and from 0 past 0.95 when hidden;
  - where the tool was put: for each of the original's samples with the tool attached, the distance to the viewer's
    track of the same tool and the angle between the two +0x34 axes there. -v: every sample.

Lines (time in 1/100 s of VM time):
  TOOL t k slot on clear cell x y z ax ay az
      k = 0 (+0xc98), 1 (+0xc7c), 2 (+0xcb8); the tool's slot, the controller's shown flag, its +0x78, its sector +0x1c
      (-1 = detached), position +0xc and its axis +0x34 (unscaled)
  SMX t ax[9] frame[9] dt
      her axes +0x34..+0x54 and the frame +0x2a8 at the end of her update's smoothing (0x452ded), and her dt +0x3ec
      (the viewer with --tool-log; paired as the TOOLX lines under --frames)
  TOOLX t k slot on clear cell x y z ax ay az bx by bz cx cy cz dt
      the same at full precision with all three axes +0x34, +0x40, +0x4c and the frame's dt (the viewer with
      --tool-log). With --frames the viewer runs the original's frames: the lines are paired by (k, VM time, nth frame
      at that time) and counted where every field is equal"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_SLOT4 = 0x451a60   # ecx = the player
BP_SMOOTH = 0x452ded  # ebp = the player: the end of her update's smoothing 0x4524db (docs/TOOLS.md 4)
CTL = ((0xc98, 8, 0x1c), (0xc7c, 4, 0xc), (0xcb8, 0, 0x24))   # controller, its object, its shown flag


def f32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<f', b)[0] if len(b) == 4 else float('nan')


def i32(dbg, a):
    b = dbg.read(a, 4)
    return struct.unpack('<i', b)[0] if len(b) == 4 else 0


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_slot4(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()
                return
            p = ctx.Ecx
            st['me'] = p
            bl = dbg.u32(p + 0x90)   # her blender: its layer count +0x1ac (0x4423c0)
            out.write('INFO %d tool %d anim %d layers %d feet %.3f %.3f %.3f\n' % (
                t, dbg.u32(p + 0xba8), i32(dbg, p + 0xd4), i32(dbg, bl + 0x1ac) if bl else -1,
                f32(dbg, p + 0x240), f32(dbg, p + 0x244), f32(dbg, p + 0x248)))
            bf = dbg.read(bl + 4, 0x10) if bl else b''
            out.write('ANIMX %d %d %.9g %.9g %.9g %.9g %d %.9g %.9g %.9g %d\n' % (   # her clock (+0xc4..+0xd4), the
                t, i32(dbg, p + 0xd4), f32(dbg, p + 0xc4), f32(dbg, p + 0xcc), f32(dbg, p + 0xd0),   # clock, blender
                f32(dbg, dbg.u32(vmtrace.CLOCK) + 0x20), struct.unpack('<i', bf[:4])[0] if bf else -1,
                *(struct.unpack('<3f', bf[4:16]) if bf else (0, 0, 0)), i32(dbg, bl + 0x1ac) if bl else -1))
            for k, (c, ob, on) in enumerate(CTL):
                o = dbg.u32(p + c + ob)
                if not o:
                    continue
                out.write('TOOL %d %d %d %d %.4f %d %.3f %.3f %.3f %.4f %.4f %.4f\n' % (
                    t, k, dbg.u32(o + 4) & 0xffffff, dbg.u32(p + c + on), f32(dbg, o + 0x78), i32(dbg, o + 0x1c),
                    f32(dbg, o + 0xc), f32(dbg, o + 0x10), f32(dbg, o + 0x14),
                    f32(dbg, o + 0x34), f32(dbg, o + 0x38), f32(dbg, o + 0x3c)))
                out.write('TOOLX %d %d %d %d %.9g %d %s %.9g\n' % (
                    t, k, dbg.u32(o + 4) & 0xffffff, dbg.u32(p + c + on), f32(dbg, o + 0x78), i32(dbg, o + 0x1c),
                    ' '.join('%.9g' % x for x in struct.unpack('<3f', dbg.read(o + 0xc, 12))
                             + struct.unpack('<9f', dbg.read(o + 0x34, 36))),
                    f32(dbg, dbg.u32(vmtrace.CLOCK) + 0x28)))

        def on_smooth(ctx):   # the end of her update's smoothing: her axes +0x34 and its frame +0x2a8
            if not st['lvl'] or st['done'] or ctx.Ebp != st.get('me'):
                return
            out.write('SMX %d %s %.9g\n' % (dbg.u32(vmtrace.VAR_TIME), ' '.join(
                '%.9g' % x for x in struct.unpack('<9f', dbg.read(ctx.Ebp + 0x34, 36))
                + struct.unpack('<9f', dbg.read(ctx.Ebp + 0x2a8, 36))), f32(dbg, ctx.Ebp + 0x3ec)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_SLOT4] = on_slot4
        dbg.pre_bps[BP_SMOOTH] = on_smooth

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_tool_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def load(path):
    """{k: [(t, slot, on, clear, cell, pos, axis)]}, info lines"""
    r, info = {}, []
    with open(path) as f:
        for ln in f:
            p = ln.split()
            if len(p) >= 13 and p[0] == 'TOOL':
                r.setdefault(int(p[2]), []).append((int(p[1]), int(p[3]), int(p[4]), float(p[5]), int(p[6]),
                                                    [float(x) for x in p[7:10]], [float(x) for x in p[10:13]]))
            elif len(p) >= 5 and p[0] == 'INFO':   # t, tool, anim, feet (None in older logs)
                info.append((int(p[1]), int(p[3]), int(p[5]),
                             [float(x) for x in p[9:12]] if len(p) >= 12 and p[8] == 'feet' else None))
    return r, info


def events(s):
    """(first t shown, first t detached at 1, first t at 0 after shown, last sample)"""
    t_on = next((x[0] for x in s if x[2]), None)
    t_off = next((x[0] for x in s if x[4] == -1 and x[3] >= 1.0 and x[0] > s[0][0]), None)
    t_zero = next((x[0] for x in s if x[2] and x[3] == 0.0), None)
    return t_on, t_off, t_zero, s[-1]


def nearest(track, q):
    """the point of the polyline track (viewer samples: (t, pos, axis)) nearest q: (distance, its axis, its t)"""
    best = (float('inf'), None, 0.0)
    for k in range(len(track) - 1):
        a, b = track[k][1], track[k + 1][1]
        ab = [b[i] - a[i] for i in range(3)]
        l2 = sum(x * x for x in ab)
        u = 0.0 if l2 == 0 else max(0.0, min(1.0, sum((q[i] - a[i]) * ab[i] for i in range(3)) / l2))
        c = [a[i] + u * ab[i] for i in range(3)]
        d = math.dist(c, q)
        if d < best[0]:
            ax = [track[k][2][i] + u * (track[k + 1][2][i] - track[k][2][i]) for i in range(3)]
            best = (d, ax, track[k][0] + u * (track[k + 1][0] - track[k][0]))
    if len(track) == 1:
        best = (math.dist(track[0][1], q), track[0][2], float(track[0][0]))
    return best


def angle(a, b):
    la, lb = math.hypot(*a), math.hypot(*b)
    if not la or not lb:
        return float('nan')
    return math.degrees(math.acos(max(-1.0, min(1.0, sum(a[i] * b[i] for i in range(3)) / (la * lb)))))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=6)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'tool_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'tool_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    rc = subprocess.call([exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
                          '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view, '--tool-log'],
                         stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    (o, oinfo), (v, vinfo) = load(orig), load(view)
    tools = sorted({x[1] for x in oinfo if x[0] > 0})
    print('%s: the original\'s tool index %s' % (a.level, ' '.join(map(str, tools)) or '-'))
    for k in sorted(set(o) | set(v)):
        if k not in o or k not in v:
            print('  controller %d: only in the %s' % (k, 'original' if k in o else 'viewer'))
            continue
        os_, vs = o[k], v[k]
        o0, v0 = os_[0][0], vs[0][0]
        oe, ve = events(os_), events(vs)
        rel = lambda t, t0: '-' if t is None else '%.2f' % ((t - t0) / 100)
        print('  controller %d, slot %d (viewer %d): shown at +%s s (viewer +%s), detached at +%s (+%s), at 0 at +%s '
              '(+%s) from the first sample; at the end: shown %d/%d, +0x78 %.3f/%.3f, %s/%s' % (
                  k, os_[0][1], vs[0][1], rel(oe[0], o0), rel(ve[0], v0), rel(oe[1], o0), rel(ve[1], v0),
                  rel(oe[2], o0), rel(ve[2], v0), oe[3][2], ve[3][2], oe[3][3], ve[3][3],
                  'attached' if oe[3][4] != -1 else 'detached', 'attached' if ve[3][4] != -1 else 'detached'))
        track = [(x[0], x[5], x[6]) for x in vs if x[4] != -1]
        ds, angs = [], []
        prev = None
        for x in os_:
            if x[4] == -1 or not track:
                continue
            if prev is not None and x[5] == prev:   # not moved since the last frame: not placed again
                continue
            prev = x[5]
            d, ax, tv = nearest(track, x[5])
            g = angle(ax, x[6]) if ax else float('nan')
            ds.append(d)
            angs.append(g)
            if a.verbose:
                print('    t=%d (viewer %.1f) d=%.3f axis %.2f deg' % (x[0], tv, d, g))
        if ds:
            sd = sorted(ds)
            print('    placed: %d samples, distance to the viewer\'s track: median %.3f, max %.3f; +0x34 axis within '
                  '%.2f deg (median %.2f)' % (len(ds), sd[len(sd) // 2], sd[-1], max(angs),
                                              sorted(angs)[len(angs) // 2]))
        hand(a, k, os_, vs, oinfo, vinfo)
    if a.frames:
        compare_x(a.level, orig, view)
        compare_sm(a.level, orig, view)


TOOLX = 'slot on clear cell x y z ax ay az bx by bz cx cy cz'.split()


def load_x(path):
    """the TOOLX lines by (controller, VM time, nth frame at that time)"""
    rows, nth = {}, {}
    for line in open(path):
        w = line.split()
        if len(w) < 4 or w[0] != 'TOOLX':
            continue
        k = (int(w[2]), int(w[1]))
        nth[k] = nth.get(k, 0) + 1
        rows[k + (nth[k],)] = [float(x) for x in w[3:]]
    return rows


def compare_x(level, orig, view, show=5):
    """under --frames: the viewer's TOOLX lines against the original's, frame by frame from the first after the VM's
    time 10. The position and axes only once the viewer has placed the tool (before, the original's hold its .ins
    matrix)"""
    o, v = load_x(orig), load_x(view)
    ks = [k for k in sorted(o) if k[1] > 10 and k in v]
    if not ks:
        print('%s: no TOOLX lines to pair' % level)
        return
    print('  TOOLX: %d frames of the original, %d of the viewer, %d paired' % (
        sum(1 for k in o if k[1] > 10), sum(1 for k in v if k[1] > 10), len(ks)))
    pos = TOOLX.index('x')
    exact, count, first, worst, per = 0, {}, {}, {}, {}
    for k in ks:
        placed = any(v[k][pos:pos + 12])
        bad = [i for i in range(len(TOOLX)) if o[k][i] != v[k][i] and (placed or i < pos)]
        pk = per.setdefault(k[0], [0, 0, None])
        pk[1] += 1
        if not bad:
            exact += 1
            pk[0] += 1
            continue
        pk[2] = pk[2] or k[1]
        for i in bad:
            count[i] = count.get(i, 0) + 1
            first.setdefault(i, k[1])
            worst[i] = max(worst.get(i, 0.0), abs(o[k][i] - v[k][i]))
        if show > 0:
            show -= 1
            print('  tool %d %5d.%d %s (dt %.9g/%.9g)' % (k[0], k[1], k[2], ' '.join(
                '%s %.9g/%.9g' % (TOOLX[i], o[k][i], v[k][i]) for i in bad), o[k][-1], v[k][-1]))
    for c in sorted(per):
        print('  controller %d: %d of %d frames equal%s' % (c, per[c][0], per[c][1],
                                                          ' (the first off at %d)' % per[c][2] if per[c][2] else ''))
    print('%s: the TOOLX lines equal in %d of %d frames%s' % (level, exact, len(ks), ''.join(
        '; %s in %d (from %d, at most %.3g)' % (TOOLX[i], count[i], first[i], worst[i]) for i in sorted(count))))


def compare_sm(level, orig, view, show=3):
    """under --frames: her axes +0x34 and the smoothing's frame +0x2a8 at the end of her update's smoothing (SMX
    lines), paired by (VM time, nth frame at that time) from the first after time 10"""
    def load(path):
        rows, nth = {}, {}
        for line in open(path):
            w = line.split()
            if len(w) >= 20 and w[0] == 'SMX':
                t = int(w[1])
                nth[t] = nth.get(t, 0) + 1
                rows[(t, nth[t])] = [float(x) for x in w[2:20]]
        return rows
    o, v = load(orig), load(view)
    ks = [k for k in sorted(o) if k[0] > 10 and k in v]
    if not ks:
        return
    bad = [k for k in ks if o[k] != v[k]]
    for k in bad[:show]:
        print('  SMX %5d.%d: axes within %.3g, frame within %.3g' % (k[0], k[1], max(
            abs(x - y) for x, y in zip(o[k][:9], v[k][:9])), max(abs(x - y) for x, y in zip(o[k][9:], v[k][9:]))))
    print('%s: her axes and frame (SMX) equal in %d of %d frames%s' % (
        level, len(ks) - len(bad), len(ks), ' (the first off at %d)' % bad[0][0] if bad else ''))


def hand(a, k, os_, vs, oinfo, vinfo):
    """the tool at her hand as an offset from her feet, the original's samples against the viewer's ticks shifted by
    the whole number of ticks that fits best (the original's first frames put it behind). The original's line is
    read before the frame's placement and after her update: its feet are one frame ahead of its tool"""
    ofeet = {t: f for t, _, _, f in oinfo if f}
    vfeet = {t: f for t, _, _, f in vinfo if f}
    vo = {x[0]: (x[5], x[6]) for x in vs if x[4] != -1 and x[0] in vfeet}
    oo = []
    for x in os_:
        if x[4] != -1 and x[0] in ofeet and (not oo or oo[-1][1] != x[5]):
            oo.append((x[0], x[5], x[6]))
    if not oo or not vo:
        return
    off = lambda p, f: [p[i] - f[i] for i in range(3)]
    best = None
    for s in range(-30, 31):
        e = [math.dist(off(p, ofeet[t]), off(vo[t + s][0], vfeet[t + s])) for t, p, _ in oo if t + s in vo]
        if len(e) >= len(oo) // 2:
            e.sort()
            if best is None or e[len(e) // 2] < best[1]:
                best = (s, e[len(e) // 2], e[-1], len(e))
    if best:
        s = best[0]
        g = sorted(angle(ax, vo[t + s][1]) for t, _, ax in oo if t + s in vo)
        print('    at her hand, the viewer %+d ticks: offset from her feet within %.3f (median %.3f, %d samples); '
              '+0x34 axis median %.2f deg, max %.2f' % (s, best[2], best[1], best[3], g[len(g) // 2], g[-1]))


if __name__ == '__main__':
    main()
