#!/usr/bin/env python3
# pickfxcmp.py - the pickups' sparkles (0x495270 / 0x495bf0, their updates 0x495350 / 0x495b20 and fades 0x495430 /
# 0x495a70) and the take's burst (0x4954f0, its update 0x495620 and the dashboard's launch at 0x495781) in the
# ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, side by side (docs/PARTICLE.md §13). The original runs under
# tools/vmtrace.py's level warp with breakpoints on the three spawns (PORB, PBURST, with the CRT's holdrand), at the
# launch (DASH), just after her catch (0x452110: --set-pos moves her +0xc and +0x240 there, once) and just after the
# pool's walk (0x487abf: PART lines of the five updates, the pool's dt). The viewer writes the same lines
# (--anim-log). Written for ROADMAP Phase 5 (the seeds' sparkle and pickup burst).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/pickfxcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--set-pos T:X,Y,Z] [--out DIR] [--exe PATH]
                           [--view-only]
  LEVEL: default Level_01, her feet moved onto the seed of slot 2181 at 14 s (its take). Writes
  DIR/pickfx_orig_LEVEL.txt and DIR/pickfx_view_LEVEL.txt (default out/shots).

Lines (t in 1/100 s of VM time):
  PORB t slot energy [at=x,y,z seed=n]       three sparkles thrown (the original adds where and the CRT's holdrand)
  PBURST t slot img x y z [seed=n]           the take's burst (the original's slot is -1: 0x4954f0 is not told it)
  DASH t kind ...                            its first particle starts the dashboard's (1 a seed, 2 an energy pickup)
  PDT t dt                                   the pool's dt of the walk (the original's; the viewer's is 0.01)
  PART t i fn=F t=.. pos=x,y,z size=.. ang=.. rgba=.. kind=.. img=.. age=.. ...
     fn 10 a sparkle (owner, phase, r, org), 11 its fade, 12 the burst (org, phi, om, delay, launch)"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402

BP_ORB_SEED = 0x495270    # (at, seed)
BP_ORB_PICK = 0x495bf0    # (at, pickup)
BP_BURST = 0x4954f0       # (at, id)
BP_DASH = 0x495781        # 0x495620 at u >= 0.2 with +0x5c set (esi = the particle)
BP_CAUGHT = 0x452110      # her update 0x451e10, after 0x454d40 (ebp = the player)
BP_FRAME = 0x487abf       # 0x487a70, just after the pool's walk 0x48d700
BP_WALK = 0x402990        # the walk of the frame's list, before the frame's VMFrame (--list-at)
POOL = 0x5cd0cc
IMAGES = 0x50ba1c
SEED = 0x4d2470
POOL_DT = 0x55a110
CAMERA = 0x4efea8         # the camera the sphere tick asks: +0x38 its eye
OBJECTS = 0x4eb1b8        # +0x40: the objects by slot
FN = {0x495350: (10, 0), 0x495b20: (10, 1), 0x495430: (11, 0), 0x495a70: (11, 1), 0x495620: (12, 0)}


def run_original(a, path):
    st = {'lvl': False, 'done': False, 'frame': -1, 'moved': False, 'seen': {},
          'list_at': sorted(int(round(float(s) * 100)) for s in a.list_at.split(',') if s)}
    watch = [int(s) for s in a.watch.split(',') if s]
    out = open(path, 'w')

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def vec(addr, n=3):
            b = dbg.read(addr, 4 * n)
            return struct.unpack('<%df' % n, b) if len(b) == 4 * n else (float('nan'),) * n

        def v3(x):
            return ','.join('%.2f' % y for y in x)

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

        def on_orb(energy):
            def f(ctx):
                if not st['lvl']:
                    return
                at, o = dbg.u32(ctx.Esp + 4), dbg.u32(ctx.Esp + 8)
                out.write('PORB %d %d %d at=%s seed=%d\n' % (t_now(), dbg.u32(o + 4) & 0xffff, energy, v3(vec(at)),
                                                             dbg.u32(SEED)))
            return f

        def on_burst(ctx):
            if not st['lvl']:
                return
            x, y, z = vec(dbg.u32(ctx.Esp + 4))
            out.write('PBURST %d -1 %d %.3f %.3f %.3f seed=%d\n' % (t_now(), dbg.u32(ctx.Esp + 8) & 0xffff, x, y, z,
                                                                   dbg.u32(SEED)))

        def on_dash(ctx):
            if st['lvl']:
                out.write('DASH %d %d\n' % (t_now(), dbg.u32(ctx.Esi + 0x5c)))

        def on_caught(ctx):
            if not st['lvl'] or st['moved'] or not a.set_pos:
                return
            t = t_now()
            if t >= float(a.set_pos.split(':')[0]) * 100:
                xyz = [float(v) for v in a.set_pos.split(':')[1].split(',')]
                b = struct.pack('<3f', *xyz)
                dbg.write(ctx.Ebp + 0xc, b)
                dbg.write(ctx.Ebp + 0x240, b)
                st['moved'] = True
                out.write('SETPOS %d %.3f %.3f %.3f\n' % ((t,) + tuple(xyz)))

        def on_frame(ctx):
            if not st['lvl'] or st['done']:
                return
            t = t_now()
            if t == st['frame']:
                return
            st['frame'] = t
            cam = dbg.u32(CAMERA)
            if cam:
                out.write('EYE %d %s\n' % (t, v3(vec(cam + 0x38))))
            gel = dbg.u32(OBJECTS)
            table = dbg.u32(gel + 0x40)
            listed, o, n = set(), dbg.u32(gel + 0x44), 0
            while o and n < 5000 and watch:   # the frame's list (+0x44, next +0x2c) the walk 0x402990 ticks
                listed.add(o)
                o, n = dbg.u32(o + 0x2c), n + 1
            for s in watch:   # the sphere tick's +0x174 (0x466390)
                o = dbg.u32(table + 4 * s) if table else 0
                seen = dbg.read(o + 0x174, 1)[0] if o else -1
                if st['seen'].get(s) != seen:
                    st['seen'][s] = seen
                    out.write('PSEEN %d %d %d\n' % (t, s, seen))
                on = int(o in listed)
                if st['seen'].get(-1 - s) != on:
                    st['seen'][-1 - s] = on
                    out.write('PLIST %d %d %d\n' % (t, s, on))
            pool = dbg.u32(POOL)
            if not pool:
                return
            nb = struct.unpack('<i', dbg.read(pool + 0x70cb4, 4))[0]
            out.write('PDT %d %.6f\n' % (t, vec(POOL_DT, 1)[0]))
            bank = dbg.u32(IMAGES)
            if not 0 < nb <= 1000:
                return
            raw = dbg.read(pool + 0x157c0, nb * 0x94)
            for i in range(nb):
                r = raw[i * 0x94:(i + 1) * 0x94]
                upd = struct.unpack_from('<I', r, 0x88)[0]
                if upd not in FN:
                    continue
                fn, energy = FN[upd]
                life, age, pt = struct.unpack_from('<3f', r, 0)
                head = 'PART %d %d fn=%d t=%.4f pos=%.2f,%.2f,%.2f size=%.2f ang=%d rgba=%s kind=%d img=%d age=%.4f' % (
                    (t, i, fn, pt) + struct.unpack_from('<3f', r, 0xc)
                    + (struct.unpack_from('<f', r, 0x24)[0], struct.unpack_from('<i', r, 0x20)[0], r[0x1c:0x20].hex(),
                       struct.unpack_from('<i', r, 0x38)[0], (struct.unpack_from('<I', r, 0x30)[0] - bank) // 0x138,
                       age))
                if fn == 12:
                    out.write('%s org=%s phi=%.4f om=%.4f delay=%.4f launch=%d\n' % (
                        head, v3(struct.unpack_from('<3f', r, 0x70)), struct.unpack_from('<f', r, 0x60)[0],
                        struct.unpack_from('<f', r, 0x64)[0], struct.unpack_from('<f', r, 0x84)[0],
                        struct.unpack_from('<i', r, 0x5c)[0]))
                    continue
                o = struct.unpack_from('<I', r, 0x58)[0]
                org = struct.unpack_from('<3f', r, 0x64) if energy else vec(o + 0xc)   # what the update turns about
                out.write('%s owner=%d phase=%.3f r=%.1f org=%s\n' % (
                    head, dbg.u32(o + 4) & 0xffff, struct.unpack_from('<f', r, 0x5c)[0],
                    struct.unpack_from('<f', r, 0x60)[0], v3(org)))

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_ORB_SEED] = on_orb(0)
        dbg.pre_bps[BP_ORB_PICK] = on_orb(1)
        dbg.pre_bps[BP_BURST] = on_burst
        dbg.pre_bps[BP_DASH] = on_dash
        dbg.pre_bps[BP_CAUGHT] = on_caught
        dbg.pre_bps[BP_FRAME] = on_frame

        def on_walk(ctx):   # OLIST t n slot:sector .. (+4 & 0xffffff, +0x1c): the frame's own list at its walk, before
            # its VMFrame (0x487a70 runs after it, where the time is already the next tick's: one frame later)
            if not st['lvl'] or st['done'] or not st['list_at']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t < st['list_at'][0]:
                return
            gel = dbg.u32(OBJECTS)
            o, ent = dbg.u32(gel + 0x44), []
            while o and len(ent) < 5000:
                ent.append('%d:%d' % (dbg.u32(o + 4) & 0xffffff, struct.unpack('<i', dbg.read(o + 0x1c, 4))[0]))
                o = dbg.u32(o + 0x2c)
            while st['list_at'] and t >= st['list_at'][0]:
                st['list_at'].pop(0)
                out.write('OLIST %d %d %s\n' % (t, len(ent), ' '.join(ent)))
        if BP_WALK in dbg.pre_bps:
            prev_walk = dbg.pre_bps[BP_WALK]
            dbg.pre_bps[BP_WALK] = lambda ctx: (on_walk(ctx), prev_walk(ctx))[1]
        else:
            dbg.pre_bps[BP_WALK] = on_walk

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_pickfx_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    out.close()
    if not st['done']:
        sys.exit('the original did not reach %g s of %s (see %s)' % (a.seconds, a.level, path))


def kv(p):
    return {x.split('=', 1)[0]: x.split('=', 1)[1] for x in p if '=' in x}


def fl(s):
    return [float(x) for x in s.split(',')]


def load(path, dt_default):
    r = {'orb': [], 'burst': [], 'dash': [], 'setpos': None, 'res': {10: [], 11: [], 12: []}, 'grey': {10: [], 11: [],
         12: []}, 'n': {10: 0, 11: 0, 12: 0}, 'sign': [0, 0], 'fade': {}, 'life': {}, 'turns': {}}
    dt = dt_default
    spawn = {}   # owner -> the VM time of its last PORB (the original's next walk may come a tick later)
    for ln in open(path):
        p = ln.split()
        if not p:
            continue
        if p[0] == 'PORB':
            d = kv(p[4:])
            r['orb'].append((int(p[1]), int(p[2]), int(p[3]), int(d['seed']) if 'seed' in d else None))
            spawn[int(p[2])] = int(p[1])
        elif p[0] == 'PBURST':
            d = kv(p[7:])
            r['burst'].append((int(p[1]), int(p[3]), [float(x) for x in p[4:7]],
                               int(d['seed']) if 'seed' in d else None))
        elif p[0] == 'DASH':
            r['dash'].append((int(p[1]), int(p[2])))
        elif p[0] == 'SETPOS':
            r['setpos'] = int(p[1])
        elif p[0] == 'PDT':
            dt = float(p[2])
        elif p[0] == 'PART' and p[3] in ('fn=10', 'fn=11', 'fn=12'):
            fn = int(p[3][3:])
            d = kv(p[3:])
            pos, age, grey = fl(d['pos']), float(d['age']), int(d['rgba'][0:2], 16)
            a0 = age - dt   # the age the update saw (the walk adds dt after it)
            r['n'][fn] += 1
            if fn in (10, 11):
                org, ph, rad = fl(d['org']), float(d['phase']), float(d['r'])
                k = int(math.floor(ph + 0.5)) & 0x1ff   # fistp, round to nearest
                e = (org[0] + math.sin(k * math.pi / 256) * rad, org[1], org[2] + math.cos(k * math.pi / 256) * rad)
                r['res'][fn].append(max(abs(x - y) for x, y in zip(e, pos)))
                key = (int(d['owner']), d['org'])
                ow = int(d['owner'])
                if fn == 10 and ow in spawn:   # the first lines after its spawn (the turn stays)
                    tr = r['turns'].setdefault((ow, spawn[ow]), {})
                    if len(tr) < 3 and int(p[2]) not in tr:
                        tr[int(p[2])] = int(d['ang'])
                if fn == 11:
                    r['grey'][fn].append(abs(grey - int((1 - a0 * 3.3333333) * 128)))
                    r['fade'].setdefault(int(d['owner']), int(p[1]))
                else:
                    r['grey'][fn].append(0 if grey in (0, 0x80) else 255)
                r['life'].setdefault(key, [int(p[1]), int(p[1])])[1] = int(p[1])
            else:
                delay = float(d['delay'])
                if int(d['launch']) and not r.get('ldelay'):   # the first particle's wait: it launches at u >= 0.2
                    r['ldelay'] = delay
                if a0 < delay:
                    continue
                u = (a0 - delay) * 2.5
                org, phi, om = fl(d['org']), float(d['phi']), float(d['om'])
                A, B = 100 * u - 30, 100 * (1 - u) + 10
                th = phi - 4 * u * om
                best = None
                for s in (1, -1):   # the turn's sense, as 0x40f660 builds the matrix
                    e = (org[0] + B * math.sin(s * th), org[1] + A, org[2] + B * math.cos(s * th))
                    g = max(abs(x - y) for x, y in zip(e, pos))
                    if best is None or g < best[0]:
                        best = (g, s)
                r['res'][12].append(best[0])
                r['sign'][best[1] < 0] += 1
                r['grey'][12].append(abs(grey - int((1 - u) * 128)))
    return r


def draws(seeds):
    """holdrand -> the number of rand() since srand(1)"""
    want, out, h, n = set(seeds), {}, 1, 0
    while want - set(out) and n < 5000000:
        if h in want:
            out.setdefault(h, n)
        h = (h * 214013 + 2531011) & 0xffffffff
        n += 1
    return out


def stat(xs):
    xs = sorted(xs)
    return '%d, median %.3f, worst %.3f' % (len(xs), xs[len(xs) // 2], xs[-1]) if xs else 'none'


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_01')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=20)
    ap.add_argument('--set-pos', default=None)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--watch', default='2181,2182,2468,2469,2470,999',
                    help='slots whose +0x174 and place on the frame\'s list the original\'s run logs (PSEEN, PLIST)')
    ap.add_argument('--list-at', default='',
                    help='S[,S..]: both runs write the frame\'s whole list (OLIST, slot:sector in its order) at the '
                         'first walk from VM time S (the original\'s at 0x402990, before its VMFrame)')
    a = ap.parse_args()
    if a.set_pos is None and a.level.lower() == 'level_01':
        a.set_pos = '14:2934.14,120,-1.10'
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'pickfx_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'pickfx_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
           '--dir', a.gamedir, '--time', str(a.seconds), '--anim-log', view]
    if a.set_pos:
        cmd += ['--set-pos', a.set_pos]
    if a.list_at:
        cmd += ['--list-log', a.list_at]
    rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
    if rc:
        sys.exit('%s exited with %d' % (exe, rc))
    o, v = load(orig, 0.01), load(view, 0.01)
    # the spawns, matched by slot in order
    for name, d in (('original', o), ('viewer', v)):
        print('%s: %d sparkle spawns, %d bursts, %d launches%s' % (
            name, len(d['orb']), len(d['burst']), len(d['dash']),
            '; moved at %d' % d['setpos'] if d['setpos'] is not None else ''))
    vo = {}
    for e in v['orb']:
        vo.setdefault(e[1], []).append(e[0])
    gaps, miss = [], []
    used = {}
    for t, slot, en, _ in o['orb']:
        k = used.get(slot, 0)
        if k < len(vo.get(slot, [])):
            gaps.append((slot, t, vo[slot][k]))
            used[slot] = k + 1
        else:
            miss.append((slot, t))
    extra = [(s, ts[used.get(s, 0):]) for s, ts in vo.items() if len(ts) > used.get(s, 0)]
    print('sparkles in both: %d; their times (original / viewer): %s' % (len(gaps), ', '.join(
        '%d %d/%d' % g for g in gaps[:24])))
    if gaps:
        print('  time gap: %s ticks' % stat([abs(b - a) for _, a, b in gaps]))
    if miss:
        print('  the original\'s only: %s' % ', '.join('%d@%d' % m for m in miss[:24]))
    if extra:
        print('  the viewer\'s only: %s' % ', '.join('%d@%s' % (s, '/'.join(map(str, ts))) for s, ts in extra[:24]))
    for (to, io, ao, so), (tv, iv, av, sv) in zip(o['burst'], v['burst']):
        print('burst: original %d img %d at %s, viewer %d img %d at %s (gap %.3f)' % (
            to, io, ','.join('%.2f' % x for x in ao), tv, iv, ','.join('%.2f' % x for x in av),
            max(abs(x - y) for x, y in zip(ao, av))))
    for (to, ko), (tv, kv_) in zip(o['dash'], v['dash']):
        bo = next((b[0] for b in reversed(o['burst']) if b[0] <= to), None)
        bv = next((b[0] for b in reversed(v['burst']) if b[0] <= tv), None)
        print('launch: original %d kind %d (%s after its burst; its wait %.4f + 0.08 s), viewer %d kind %d (%s after; '
              '%.4f + 0.08 s)' % (to, ko, to - bo if bo is not None else '?', o.get('ldelay', -1), tv, kv_,
                                  tv - bv if bv is not None else '?', v.get('ldelay', -1)))
    # the fades: when the owner's +0x174 cleared, and how long the sparkles lived
    fo, fv = o['fade'], v['fade']
    for s in sorted(set(fo) | set(fv)):
        print('fade of %d: original %s, viewer %s' % (s, fo.get(s, '-'), fv.get(s, '-')))
    # each line against its update's closed form
    for name, d in (('original', o), ('viewer', v)):
        print('%s: sparkle %d lines, centre off %s; fade %d lines, centre off %s, grey off %s; burst %d lines, centre '
              'off %s (sense +%d/-%d), grey off %s' % (
                  name, d['n'][10], stat(d['res'][10]), d['n'][11], stat(d['res'][11]), stat(d['grey'][11]),
                  d['n'][12], stat(d['res'][12]), d['sign'][0], d['sign'][1], stat(d['grey'][12])))
    # the CRT's draws at the spawns, and the turns each spawn gave its particles
    seeds = [e[3] for d in (o, v) for e in d['orb'] + d['burst'] if e[3] is not None]
    if seeds:
        idx = draws(seeds)
        for name, d in (('original', o), ('viewer', v)):
            ev = [(e[0], 'burst' if isinstance(e[2], list) else str(e[1]), idx.get(e[3], -1))
                  for e in d['orb'] + d['burst'] if e[3] is not None]
            print('%s: rand() draws since srand(1) at the spawns: %s' % (name, ', '.join(
                '%d %s: %d' % e for e in sorted(ev, key=lambda x: (x[0], x[2]))[:24])))
    for name, d in (('original', o), ('viewer', v)):
        print('%s: the sparkles\' turns: %s' % (name, '; '.join(
            '%d@%d %s' % (s, t, '/'.join(str(a[k]) for k in sorted(a)))
            for (s, t), a in sorted(d['turns'].items(), key=lambda x: (x[0][1], x[0][0]))[:12])))


if __name__ == '__main__':
    main()
