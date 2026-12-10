#!/usr/bin/env python3
# partcmp.py - the particle pool's list B (0x48ddc0, 0x48d700) and the hurt's stars (0x48b690) in the ORIGINAL
# Strawberry.exe and in StrawberryRE.exe --view, side by side, with the same keys.
# The original runs under tools/vmtrace.py (its level warp, --keys-vm) with breakpoints on the stars 0x48b690 (their
# point and camera mask, camera 0's axes 0x55a0dc / e8 / f4 and eye 0x55a118), just after the pool's frame (0x487abf:
# list B of [0x5cd0cc], +0x157c0, 0x94 each, the count +0x70cb4; only the stars' ones, updates 0x48ba50 and 0x48b940)
# and just after her catch (0x452110, for --set-pos). StrawberryRE.exe --view LEVEL --time S --anim-log FILE writes the
# same PART and STARS lines (src/view.c). Written for ROADMAP Phase 5 (docs/PARTICLE.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/partcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--keys "T:KEY[:D] ..."] [--set-pos T:X,Y,Z]
                         [--out DIR] [--exe PATH] [--view-only] [--tag NAME] [-v]
  LEVEL: default Level_02 with tools/swarmcmp.py's run (her feet in volume 484 at 5 s, the swarm's hurts). Writes
  DIR/part_orig_LEVEL.txt and DIR/part_view_LEVEL.txt (default out/shots), then compares each burst of stars: when,
  where, the stars' sizes, turns and ways out (in camera 0's plane: the viewer's camera is its own), how long they
  live, and on each of the original's lines the viewer's updates (src/particle.c) applied to its t.

Lines (t in 1/100 s of VM time):
  STARS t at=X,Y,Z mask=M r=X,Y,Z u=X,Y,Z f=X,Y,Z eye=X,Y,Z   a call of 0x48b690 and camera 0
  PART t i fn=F t=T pos=X,Y,Z size=S ang=A rgba=RRGGBBAA kind=K [org=X,Y,Z dir=X,Y,Z]   list B after the frame
     (fn 1 the glow 0x48ba50, 2 a star 0x48b940)"""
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
BP_STARS = 0x48b690    # (at, mask) from the hurt 0x453c70
BP_FRAME = 0x487abf    # 0x487a70, just after the pool's frame 0x48d700
POOL = 0x5cd0cc
FN = {0x48ba50: 1, 0x48b940: 2}
COMMON = 0x50ba1c      # the common bank's texture records, 0x138 each


def run_original(a, path):
    st = {'lvl': False, 'done': False}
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
            if a.set_pos and not st.get('moved') and t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = struct.pack('<3f', *[float(v) for v in a.set_pos.split(':')[1].split(',')])
                dbg.write(p + 0xc, xyz)
                dbg.write(p + 0x240, xyz)
                st['moved'] = True
                out.write('SETPOS %d %s\n' % (t, a.set_pos))

        def on_stars(ctx):
            if not st['lvl'] or st['done']:
                return
            at = vec(dbg.u32(ctx.Esp + 4))
            out.write('STARS %d at=%.2f,%.2f,%.2f mask=%d r=%.4f,%.4f,%.4f u=%.4f,%.4f,%.4f f=%.4f,%.4f,%.4f '
                      'eye=%.2f,%.2f,%.2f\n' % ((dbg.u32(vmtrace.VAR_TIME),) + at + (dbg.u32(ctx.Esp + 8),)
                                                + vec(0x55a0dc) + vec(0x55a0e8) + vec(0x55a0f4)
                                                + vec(dbg.u32(0x55a118))))

        def on_frame(ctx):
            if not st['lvl'] or st['done']:
                return
            pool = dbg.u32(POOL)
            n = dbg.u32(pool + 0x70cb4)
            if not pool or n <= 0 or n > 1000:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            base = pool + 0x157c0
            raw = dbg.read(base, n * 0x94)
            bank = dbg.u32(COMMON)
            for i in range(n):
                r = raw[i * 0x94:(i + 1) * 0x94]
                fn = FN.get(struct.unpack_from('<I', r, 0x88)[0])
                if not fn:
                    continue
                life, age, pt = struct.unpack_from('<3f', r, 0)
                pos = struct.unpack_from('<3f', r, 0xc)
                rgba = r[0x1c:0x20]
                ang = struct.unpack_from('<i', r, 0x20)[0]
                size = struct.unpack_from('<f', r, 0x24)[0]
                img = (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138
                kind = struct.unpack_from('<i', r, 0x38)[0]
                ln = 'PART %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%s kind=%d img=%d age=%.4f' % (
                    (t, i, fn, pt) + pos + (size, ang, rgba.hex(), kind, img, age))
                if fn == 2:
                    ln += ' org=%.2f,%.2f,%.2f dir=%.4f,%.4f,%.4f' % (struct.unpack_from('<3f', r, 0x58)
                                                                      + struct.unpack_from('<3f', r, 0x64))
                out.write(ln + '\n')

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_CAUGHT] = on_caught
        dbg.pre_bps[BP_STARS] = on_stars
        dbg.pre_bps[BP_FRAME] = on_frame

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_part_%s.txt' % a.level), '--keys-vm']
    if a.keys:
        argv += ['--keys', plantcmp.keys_for(a.keys, 0)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def kv(p):
    return dict(x.split('=', 1) for x in p if '=' in x)


def fl(s):
    return [float(x) for x in s.split(',')]


def load(path):
    """the bursts (STARS lines) and, per tick, the list's lines in order"""
    bursts, ticks = [], {}
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'STARS':
            d = kv(p[2:])
            bursts.append(dict(t=int(p[1]), at=fl(d['at']), r=fl(d['r']), u=fl(d['u']), f=fl(d['f'])))
        elif p[0] == 'PART':
            d = kv(p[3:])
            if int(d['fn']) not in (1, 2):   # the stars' only (tools/wandpartcmp.py reads the others)
                continue
            e = dict(i=int(p[2]), fn=int(d['fn']), t=float(d['t']), pos=fl(d['pos']), size=float(d['size']),
                     ang=int(d['ang']), rgba=d['rgba'], kind=int(d['kind']))
            if 'org' in d:
                e['org'], e['dir'] = fl(d['org']), fl(d['dir'])
            frames = ticks.setdefault(int(p[1]), [[]])
            if any(x['i'] == e['i'] for x in frames[-1]):   # the original draws more than one frame a tick
                frames.append([])
            frames[-1].append(e)
    return bursts, {t: f[0] for t, f in ticks.items()}, [e for f in ticks.values() for es in f for e in es]


def model(e, sin):
    """src/particle.c's updates on the original's t: (pos, size, ang, alpha)"""
    t = e['t']
    if e['fn'] == 1:
        return None, t * 175, None, round((1 - t) * 128)
    k = round(t * 128) & 0x1ff
    d = sin[k] * 150
    pos = [e['org'][j] + e['dir'][j] * d for j in range(3)]
    v = t * 256
    return pos, None, (round(v), round(511 - v)), round(255 - t * 255)


def stars_of(ticks, t0):
    """the stars of the burst at t0 as they are first seen: org, dir, size; and the ticks the burst is seen in"""
    t1 = min((t for t, es in ticks.items() if t >= t0 and any(e['fn'] == 2 for e in es)), default=t0)
    first = ticks.get(t1, [])
    seen = sorted(t for t, es in ticks.items() if t >= t0 and any(e['fn'] == 2 for e in es))
    end = t0
    for t in seen:
        if t - end > 2:
            break
        end = t
    return [e for e in first if e['fn'] == 2], [e for e in first if e['fn'] == 1], end


def plane(d, b):
    """a way out in its camera's plane: (along r, along u)"""
    return (sum(d[j] * b['r'][j] for j in range(3)), sum(d[j] * b['u'][j] for j in range(3)))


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
    orig = os.path.join(a.out, 'part_orig_%s.txt' % tag)
    view = os.path.join(a.out, 'part_view_%s.txt' % tag)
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
    (ob, ot, oall), (vb, vt, _) = load(orig), load(view)
    sin = [math.sin(i * 0.012271846644580364) for i in range(512)]
    print('%s, keys "%s": %d bursts of stars in the original, %d in the viewer' % (a.level, a.keys, len(ob), len(vb)))
    for k in range(max(len(ob), len(vb))):
        o = ob[k] if k < len(ob) else None
        v = vb[k] if k < len(vb) else None
        line = '  burst %d: original %s, viewer %s' % (k, '%.2f' % (o['t'] / 100) if o else '-',
                                                      '%.2f' % (v['t'] / 100) if v else '-')
        if o and v:
            line += ', at %.2f apart (%s | %s)' % (math.dist(o['at'], v['at']), ','.join('%.1f' % x for x in o['at']),
                                                  ','.join('%.1f' % x for x in v['at']))
        print(line)
        if o and v:
            print('    camera 0: r %s | %s, u %s | %s' % tuple(','.join('%.3f' % x for x in b[c])
                                                           for c in ('r', 'u') for b in (o, v)))
        for name, b, ts in (('original', o, ot), ('viewer', v, vt)):
            if not b:
                continue
            ss, gs, end = stars_of(ts, b['t'])
            # each star's way out against k x 45 degrees in its camera's plane (rand() moves it by +-25 steps)
            dev = [(math.atan2(*plane(e['dir'], b)[::-1]) - k * math.pi / 4 + math.pi) % (2 * math.pi) - math.pi
                   for k, e in enumerate(ss)]
            print('    %s: %d stars, %d glow, seen to %.2f (%.2f s); sizes %.1f..%.1f; turns %s; ways out off k x 45 '
                  'by at most %.1f deg' % (name, len(ss), len(gs), end / 100, (end - b['t']) / 100,
                                           min((e['size'] for e in ss), default=0), max((e['size'] for e in ss), default=0),
                                           ' '.join('%d' % e['ang'] for e in ss),
                                           max((abs(d) for d in dev), default=0) * 180 / math.pi))
    # the updates on the original's t
    worst = {'pos': 0.0, 'size': 0.0, 'alpha': 0, 'ang': 0}
    n = 0
    for e in oall:
        pos, size, ang, al = model(e, sin)
        n += 1
        if ang:
            worst['ang'] = max(worst['ang'], min(abs(ang[0] - e['ang']), abs(ang[1] - e['ang'])))
        if pos:
            worst['pos'] = max(worst['pos'], math.dist(pos, e['pos']))
        if size is not None:
            worst['size'] = max(worst['size'], abs(size - e['size']))
        worst['alpha'] = max(worst['alpha'], abs(al - int(e['rgba'][6:8], 16)))
    print("  the updates on the original's %d lines: position within %.3f, size within %.3f, alpha within %d, turn "
          "within %d" % (n, worst['pos'], worst['size'], worst['alpha'], worst['ang']))
    if a.verbose:
        for t in sorted(set(ot) | set(vt)):
            print('   %d %d | %d' % (t, len(ot.get(t, [])), len(vt.get(t, []))))


if __name__ == '__main__':
    main()
