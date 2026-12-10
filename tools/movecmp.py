#!/usr/bin/env python3
# movecmp.py - the player's position in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side.
# The original runs under tools/vmtrace.py (its level warp) with a breakpoint on her frame update 0x451e10 (ecx =
# player); each frame logs the VM time, her feet +0x240, the walk +0x2a0/+0x2a4, her state +0x25c, the ground flag
# +0x26c and what she stands on (+0x314). Then StrawberryRE.exe --view LEVEL --time S --anim-log FILE logs a POS
# line per tick with the same position. Written for ROADMAP Phase 5 (docs/PLAYER_MOVE.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/movecmp.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--exe PATH] [--view-only] [--every T]
                          [--keys "T:KEY[:D] ..."] [--tag NAME] [--soft N[,N..]]
  LEVEL: Garden, Level_01..08, MG_01..06. N: seconds of level time to compare (default 20).
  Writes DIR/move_orig_LEVEL.txt and DIR/move_view_LEVEL.txt (default out/shots), then compares them.
  --view-only: keep the original's log from an earlier run. --every T: print every T ticks (default 25) and every
  tick where the gap grows past 1 unit.
  --soft N[,N..]: log these soft presses (SOFT lines) from the start, not only from when she stands on them, and
  each frame their SOFTX line: W, node 0's points, the matrix and B+0xb4 at full precision (docs/SOFT_PRESS.md 6).
  It also writes POSX lines each frame: her feet, step, floor, contact point, slope, walk direction and +0x3ec at
  full precision (docs/PLAYER_MOVE.md 8.5).
  --keys: her input, the same in both: KEY (LEFT, RIGHT, UP, DOWN, SPACE) held from T to T+D s (default 0.15) of the
  level's VM time (vmtrace.py --keys-vm, StrawberryRE.exe --press-vm). --tag NAME: the logs are move_*_LEVEL_NAME.txt,
  so runs with keys keep the plain ones. Both logs get an INPUT line per update: the steering's input ramp S+0x58, its
  state S+0xc, S+0x12a/S+0x12b, the half turn S+0x134/S+0x138, the stick S+0x114, the pace +0x298, the gait +0x7f4,
  her animation +0xd4 (docs/PLAYER_MOVE.md §12).

The original updates her once a rendered frame (dt about 0.007 s), the viewer once a tick (0.01 s). For each VM time
the original's last frame of that tick is compared with the viewer's position at the start of the next tick."""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_UPDATE = 0x451e10   # her frame update (ecx = player), before anything moves her
BP_WALL = 0x4b774f     # in the sweep 0x4b7490, just after its wall test 0x414e10 returned
BP_WALL2 = 0x4b79b0    # ... and after it took the push back through her frame's inverse


def run_original(a, path):
    st = {'lvl': False, 'done': False}
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            return old_load(ctx)

        def on_update(ctx):
            if not st['lvl'] or st['done']:
                return
            b = dbg.read(ctx.Ecx, 0x800)
            if len(b) < 0x800:
                return
            t = dbg.u32(vmtrace.VAR_TIME)

            def f(o):
                return struct.unpack_from('<f', b, o)[0]

            def u(o):
                return struct.unpack_from('<I', b, o)[0]
            out.write('POS %d %.3f %.3f %.3f %g %d state=%d ground=%d on=%d way=%d dir=%.4f,%.4f,%.4f dt=%.9g\n' % (
                t, f(0x240), f(0x244), f(0x248), f(0x2a0), b[0x2a4], u(0x25c), b[0x26c], u(0x314), b[0x77c],
                f(0x674), f(0x678), f(0x67c), f(0x3ec)))
            if a.soft:   # --soft: her feet +0x240, step +0x250, floor +0x264/+0x268, contact point +0x32c, slope +0x740, walk +0x674, dt +0x3ec
                out.write('POSX %d %s' % (t, ' '.join('%.9g' % f(o) for o in (0x240, 0x244, 0x248, 0x250, 0x254, 0x258, 0x264, 0x268, 0x32c, 0x330, 0x334, 0x740, 0x744, 0x748, 0x674, 0x678, 0x67c, 0x3ec))) + chr(10))
            out.write('FACE %d rev=%d f10=%.4f,%.4f,%.4f f1c=%.4f,%.4f,%.4f f34=%.4f,%.4f,%.4f\n' % (
                t, b[0x29f], f(0x65c), f(0x660), f(0x664), f(0x668), f(0x66c), f(0x670), f(0x680), f(0x684),
                f(0x688)))
            # the jumper +0x5f8 (docs/PLAYER_MOVE.md §8): its state J+0x14, the parameter set J+0x18, the parabola's
            # J+0x1c, time J+0x20, height J+0x24, fall speed J+0x28, this frame's rise J+0xc; her floor +0x264, her
            # height above it +0x268, the step +0x250 and the ground flags +0x26c/+0x26d
            out.write('JUMP %d js=%d k=%d c1c=%.4f t=%.5f y=%.4f vy=%.4f dy=%.4f f2c=%.3f f34=%d f4c=%d f4e=%d f4f=%d '
                      'f50=%d floor=%.3f above=%.3f step=%.4f,%.4f,%.4f g=%d,%d par=%g,%g,%g,%g\n' % (
                          t, u(0x60c), u(0x610), f(0x614), f(0x618), f(0x61c), f(0x620), f(0x604), f(0x624),
                          b[0x62c], b[0x644], b[0x646], b[0x647], b[0x648], f(0x264), f(0x268), f(0x250), f(0x254),
                          f(0x258), b[0x26c], b[0x26d], f(0x630), f(0x634), f(0x638), f(0x63c)))
            # the slide (docs/PLAYER_MOVE.md §10): the steering's ramp S+0x8c (+0x6d8: speed +0x6e4, mode +0x704, the
            # times +0x6fc/+0x700), the floor's normal S+0xf4 (+0x740), S+0x100 (+0x74c), +0x28c, S+0x124 (+0x770)
            out.write('SLIDE %d sp=%.4f mode=%d up=%.5f down=%.5f dir=%.4f,%.4f,%.4f n=%.4f,%.4f,%.4f on=%d steep=%d '
                      'air=%d\n' % (t, f(0x6e4), u(0x704), f(0x6fc), f(0x700), f(0x6d8), f(0x6dc), f(0x6e0), f(0x740),
                                    f(0x744), f(0x748), u(0x74c), b[0x28c], u(0x770)))
            # what she stands on: the contact +0x314 (0 the world, 2 an object) and its object +0x318 (its id +4)
            cobj = u(0x318)
            if a.soft and not st.get('soft0'):   # --soft: these objects' SOFT lines from her first update on
                st['soft0'] = True
                tab = dbg.u32(dbg.u32(0x4eb1b8) + 0x40)
                for idx in a.soft:
                    ob = dbg.u32(tab + 4 * idx)
                    if ob and dbg.u32(ob + 4) & 0xffffff == idx:
                        st.setdefault('touched', {})[ob] = idx
                    else:
                        print('--soft: no object %d' % idx)
            # ... and the contact 0x4b6ef0 keeps for the platform motion 0x4b6ac0: its press node +0x31c, the point in
            # that node's frame +0x320 and in the world +0x32c (docs/SOFT_PRESS.md §5)
            out.write('ON %d type=%d obj=%08x id=%08x node=%d loc=%.9g,%.9g,%.9g pt=%.9g,%.9g,%.9g\n' % (
                t, u(0x314), cobj, dbg.u32(cobj + 4) if cobj else 0, struct.unpack_from('<i', b, 0x31c)[0], f(0x320),
                f(0x324), f(0x328), f(0x32c), f(0x330), f(0x334)))
            node = struct.unpack_from('<i', b, 0x31c)[0]
            if cobj and u(0x314) == 2 and node >= 0 and a.contact_matrix:
                # the node's posed matrix (0x438490): the pool [clock]+0x2c, entry +0x68 + the model's +0x58[node]
                k = dbg.u32(dbg.u32(dbg.u32(cobj + 0x14c) + 0x58) + 4 * node) + dbg.u32(cobj + 0x68)
                mm = struct.unpack('<12f', dbg.read(dbg.u32(dbg.u32(0x50d174) + 0x2c) + 48 * k - 0x30, 48))
                im = struct.unpack('<12f', dbg.read(cobj + 0x34, 48))   # its inst+0x34..+0x54 and the scale +0x58
                out.write('ONM %d %s inst %s\n' % (t, ' '.join('%.9g' % v for v in mm),
                                                    ' '.join('%.9g' % v for v in im)))
            # the objects she has stood on (docs/SOFT_PRESS.md): their position +0xc and matrix +0x34..+0x54, which
            # the soft press of message 122 [inst, 3] (behaviour +0x98) rewrites, and its node 0's point 0
            if cobj and u(0x314) == 2:
                st.setdefault('touched', {})[cobj] = dbg.u32(cobj + 4) & 0xffffff
            for ob, slot in st.get('touched', {}).items():
                m = struct.unpack('<3f', dbg.read(ob + 0xc, 12)) + struct.unpack('<9f', dbg.read(ob + 0x34, 36))
                beh = dbg.u32(ob + 0x98)
                p0 = (0.0, 0.0, 0.0)
                acc = 0.0
                if beh and dbg.u32(beh) == 0x4bc354:
                    nodes = dbg.u32(beh + 0x20)
                    p0 = struct.unpack('<3f', dbg.read(dbg.u32(nodes + 0x10), 12))
                    acc = struct.unpack('<f', dbg.read(beh + 0x24, 4))[0]   # B+0x24: the 0.02 s steps' clock
                out.write('SOFT %d %u %s p0=%.3f,%.3f,%.3f beh=%08x acc=%.9g\n' % (
                    t, slot, ' '.join('%.5f' % v if i >= 3 else '%.3f' % v for i, v in enumerate(m)), p0[0], p0[1],
                    p0[2], dbg.u32(beh) if beh else 0, acc))
                if slot in a.soft and beh and dbg.u32(beh) == 0x4bc354:
                    # --soft: at full precision, W (B+0x28..+0x54), node 0's points and the matrix
                    wv = struct.unpack('<12f', dbg.read(beh + 0x28, 48))
                    nd = dbg.u32(beh + 0x20)   # node 0: +0 its point count, +0x10 its points
                    npt = min(dbg.u32(nd), 32)
                    pv = struct.unpack('<%df' % (3 * npt), dbg.read(dbg.u32(nd + 0x10), 12 * npt))
                    out.write('SOFTX %d %u C %d W %s P %s M %s\n' % (
                        t, slot, dbg.u32(beh + 0xb4), ' '.join('%.9g' % v for v in wv),
                        ' '.join('%.9g' % v for v in pv), ' '.join('%.9g' % v for v in m)))
            # her input (docs/PLAYER_MOVE.md §12): the ramp S+0x58 (+0x6a4: dir, speed +0x6b0, target +0x6b4, full
            # +0x6b8, the times into it +0x6c8/+0x6cc, mode +0x6d0), its state S+0xc (+0x658), S+0x129..S+0x12b
            # (+0x775..+0x777), the half turn S+0x134 (+0x780) and its wait S+0x138 (+0x784), S+0x114 (+0x760), the
            # pace +0x298, the gait +0x7f4 and her animation +0xd4
            out.write('INPUT %d sub=%d sp=%.4f tg=%.4f full=%g mode=%d up=%.5f down=%.5f dir=%.4f,%.4f,%.4f in=%d '
                      'mv=%d,%d half=%.4f wait=%.4f mag=%.4f pace=%.4f gait=%d anim=%d\n' % (
                          t, u(0x658), f(0x6b0), f(0x6b4), f(0x6b8), u(0x6d0), f(0x6c8), f(0x6cc), f(0x6a4),
                          f(0x6a8), f(0x6ac), b[0x775], b[0x776], b[0x777], f(0x780), f(0x784), f(0x760), f(0x298),
                          struct.unpack_from('<i', b, 0x7f4)[0], struct.unpack_from('<i', b, 0xd4)[0]))
            if not st.get('par'):
                st['par'] = True
                # the x87 control word in her update: precision bits 8-9 (0 = 24-bit, 2 = 53-bit, 3 = 64-bit)
                cw = ctx.FloatSave.ControlWord & 0xffff
                out.write('FPU cw=%04x precision=%d\n' % (cw, {0: 24, 2: 53, 3: 64}.get((cw >> 8) & 3, 0)))
                out.write('PAR %s\n' % ' '.join('%g' % f(0x184 + 4 * i) for i in range(0x2f)))
                out.write('SCALE %g\n' % f(0x60))
            if t > a.seconds * 100:
                st['done'] = True
                out.flush()
                dbg.kill()

        def on_wall(ctx):
            # just after the sweep's wall test 0x414e10(&S, radius, up, down, 0, frame) returned (its arguments still
            # on the stack): keep them and the hit type 0x4ec1f0; the push is read at BP_WALL2, in world space
            st['walls'] = st.get('walls', 0) + 1
            st['wall'] = None
            if not st['lvl'] or st['done']:
                return
            typ = dbg.u32(0x4ec1f0)
            if not typ:
                return
            a0 = struct.unpack('<IfffII', dbg.read(ctx.Esp, 24))
            s = struct.unpack('<3f', dbg.read(a0[0], 12))
            fr = ''
            if a0[5] and not st.get('frame'):
                st['frame'] = True
                fr = ' frame=' + ','.join('%.4f' % v for v in struct.unpack('<12f', dbg.read(a0[5], 48)))
            st['wall'] = (dbg.u32(vmtrace.VAR_TIME), typ, s, a0[1], a0[2], a0[3], fr, dbg.u32(0x4ec204))

        def on_wall2(ctx):
            # 0x4b79b0: the push 0x4ec1d4..dc taken back through the inverse of her frame (0x4b775f), in world space
            w = st.get('wall')
            if not w:
                return
            st['wall'] = None
            push = struct.unpack('<3f', dbg.read(0x4ec1d4, 12))
            if w[1] == 3:   # the object she pushes against: its SOFT line from now on, as for those she stands on
                ob = dbg.u32(dbg.u32(dbg.u32(0x4eb1b8) + 0x40) + 4 * (w[7] & 0xffff))
                if ob:
                    st.setdefault('touched', {})[ob] = dbg.u32(ob + 4) & 0xffffff
            out.write('WALL %d type=%d S=%.3f,%.3f,%.3f r=%g up=%g down=%g push=%.4f,%.4f,%.4f inst=%d%s\n' % (
                w[0], w[1], w[2][0], w[2][1], w[2][2], w[3], w[4], w[5], push[0], push[1], push[2],
                w[7] & 0xffff if w[1] == 3 else -1, w[6]))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_UPDATE] = on_update
        dbg.pre_bps[BP_WALL] = on_wall
        dbg.pre_bps[BP_WALL2] = on_wall2

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_move_%s.txt' % name(a))]
    if a.keys:
        argv += ['--keys', a.keys, '--keys-vm']
    vmtrace.main(argv, setup)
    out.write('WALLS %d tests\n' % st.get('walls', 0))
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def name(a):
    return a.level + ('_' + a.tag if a.tag else '')


VIEW_KEYS = {'LEFT': 'left', 'RIGHT': 'right', 'UP': 'up', 'DOWN': 'down', 'SPACE': 'enter', 'RETURN': 'enter'}


def view_press(keys):
    """vmtrace's --keys 'T:KEY[:D] ...' as StrawberryRE.exe's --press 'T:key:D,...'"""
    out = []
    for item in keys.split():
        p = item.split(':')
        out.append('%s:%s:%s' % (p[0], VIEW_KEYS[p[1].upper()], p[2] if len(p) > 2 else '0.15'))
    return ','.join(out)


def load(path):
    """per VM time, the position at the start of the first update of that tick"""
    pos = {}
    for line in open(path):
        w = line.split()
        if len(w) < 7 or w[0] != 'POS':
            continue
        t = int(w[1])
        if t not in pos:
            pos[t] = (float(w[2]), float(w[3]), float(w[4]), float(w[5]), int(w[6]), ' '.join(w[7:]))
    return pos


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=20)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--every', type=int, default=25)
    ap.add_argument('--keys', default='')
    ap.add_argument('--tag', default='')
    ap.add_argument('--contact-matrix', action='store_true', help=argparse.SUPPRESS)   # ONM lines: a test
    ap.add_argument('--soft', type=lambda v: [int(x) for x in v.split(',')], default=[],
                    help='N[,N..]: these objects\' SOFT lines from the start, not only once she stands on them')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'move_orig_%s.txt' % name(a))
    view = os.path.join(a.out, 'move_view_%s.txt' % name(a))
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
    if a.keys:
        cmd += ['--press-vm', '--press', view_press(a.keys)]
    if a.soft:
        cmd += ['--soft-log', ','.join(map(str, a.soft))]
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))

    op, vp = load(orig), load(view)
    ts = sorted(t for t in op if t in vp and 0 < t <= a.seconds * 100)
    if not ts:
        sys.exit('no common VM times')
    # the path: each original position against the viewer's polyline (in xz, searched near the last match), the
    # height there and how far behind or ahead in time the viewer passed that point. The original's walk depends on
    # its frames (a frame that catches up several VM ticks moves her by one frame's dt), the viewer's on its ticks,
    # so the same path is walked with a lag
    vt = sorted(t for t in vp if t <= a.seconds * 100)
    line = [vp[t] for t in vt]

    def nearest(o, j0):
        best = None
        for j in range(max(0, j0 - 300), min(len(line) - 1, j0 + 300)):
            p, q = line[j], line[j + 1]
            dx, dz = q[0] - p[0], q[2] - p[2]
            ll = dx * dx + dz * dz
            u = 0 if ll == 0 else max(0.0, min(1.0, ((o[0] - p[0]) * dx + (o[2] - p[2]) * dz) / ll))
            x, z = p[0] + u * dx, p[2] + u * dz
            d = math.hypot(o[0] - x, o[2] - z)
            if best is None or d < best[0]:
                best = (d, j, u, p[1] + u * (q[1] - p[1]))
        return best
    print('%s: %d ticks compared' % (a.level, len(ts)))
    print('  %6s  %-28s %-28s %8s %8s  %8s %8s %6s  %s' % ('time', 'original x y z', 'viewer', 'xz gap', 'y gap',
                                                         'off path', 'y there', 'lag', 'original'))
    worst_off = worst_y = 0
    last = -1e9
    n1 = 0
    j = 0
    for t in ts:
        o, v = op[t], vp[t]
        dxz = math.hypot(o[0] - v[0], o[2] - v[2])
        dy = o[1] - v[1]
        off, j, u, yv = nearest(o, j)
        dyp = o[1] - yv
        lag = (vt[j] + u * (vt[j + 1] - vt[j])) - t
        n1 += off <= 1 and abs(dyp) <= 1
        grew = off > last + 1 or abs(dyp) > 1 and abs(dyp) > worst_y
        if t % a.every == 0 or grew:
            print('  %6d  %8.2f %8.2f %8.2f  %8.2f %8.2f %8.2f  %8.2f %8.2f  %8.2f %8.2f %6.1f  sp=%g/%g %s' % (
                t, o[0], o[1], o[2], v[0], v[1], v[2], dxz, dy, off, dyp, lag, o[3], v[3], o[5]))
            last = off
        worst_off, worst_y = max(worst_off, off), max(worst_y, abs(dyp))
    print('%s: %d of %d ticks on the viewer\'s path within 1 unit (xz and y); the largest gaps %.2f off the path, '
          '%.2f in y' % (a.level, n1, len(ts), worst_off, worst_y))
    # the soft presses she stood on (SOFT lines): the original's object against the viewer's. Each body springs from
    # its reset on, before she reaches it, and the original's first frames shift its clock as they shift her path: the
    # two are aligned by the lag (-30..30 ticks) that best fits the object's height over its first 2 s
    so, sv = load_soft(orig), load_soft(view)

    def best_lag(o, v):
        best = None
        for lag in range(-30, 31):
            d = [abs(o[t][1] - v[t - lag][1]) for t in sorted(o)[:200] if t - lag in v]
            if len(d) > 50 and (best is None or sum(d) / len(d) < best[0]):
                best = (sum(d) / len(d), lag)
        return best[1] if best else 0
    for slot in sorted(set(so) & set(sv)):
        o, v = so[slot], sv[slot]
        lag = best_lag(o, v)
        to, tv = min(o), min(o) - lag
        worst = [0.0, 0.0]
        rows = []
        for k in range(0, 400):
            if to + k not in o or tv + k not in v:
                continue
            p, q = o[to + k], v[tv + k]
            dp = max(abs(p[i] - q[i]) for i in range(3))
            dm = max(abs(p[i] - q[i]) for i in range(3, 12))
            worst = [max(worst[0], dp), max(worst[1], dm)]
            if k % a.every == 0:
                rows.append('    +%3d  y %9.3f %9.3f  m11 %.5f %.5f  pos gap %.3f  matrix gap %.5f' % (
                    k, p[1], q[1], p[7], q[7], dp, dm))
        print('soft press %d: stood on from %d (original) and %d (viewer); the viewer %+d ticks; the largest gaps %.3f '
              'in the position, %.5f in the matrix' % (slot, min(o), min(v), -lag, worst[0], worst[1]))
        print('\n'.join(rows))


def load_soft(path):
    """per object slot, per VM time: position and matrix (the original's memory order) at the first update of that
    tick"""
    out = {}
    for line in open(path):
        w = line.split()
        if len(w) < 15 or w[0] != 'SOFT':
            continue
        d = out.setdefault(int(w[2]), {})
        t = int(w[1])
        if t not in d:
            d[t] = [float(x) for x in w[3:15]]
    return out


if __name__ == '__main__':
    main()
