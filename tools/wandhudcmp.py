#!/usr/bin/env python3
# wandhudcmp.py - tool 3's HUD (0x48c340 .. 0x48d5d0: the ring, the spirals and their sparkles, the outfit's backdrop,
# the flash, the keys) in the ORIGINAL Strawberry.exe and in StrawberryRE.exe --view, picture by picture.
# The original runs tools/wandcmp.py's run (its keys, --set-pos and the sequence's arrows) with two more breakpoints:
# 0x457c10 when called from the HUD (0x48c3c0 .. 0x48d5d0, 0x45da70): a 2D sprite, its arguments; and just after the use
# (0x47de59): the quads of the renderer's list 4 ([0x4efea8]+0x474) that show common images 82 or 104 (the HUD's), in
# the order they were made, each vertex turned back into 640 x 480 and a depth through the camera 0x48c4a0 kept
# (its eye [0x55a118], the axes 0x55a0dc, tan(fov / 2) 0x5cd0a8, the aspect 0x5cd0bc). StrawberryRE.exe --view
# --anim-log writes the same lines from its tick (src/wandhud.c, src/view.c wand_hud_log). Written for ROADMAP
# Phase 5 (docs/TOOLS.md §9.4).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/wandhudcmp.py [LEVEL] [GAME_DIR] [--seconds N] [--keys ...] [--set-pos T:X,Y,Z] [--out DIR]
                             [--exe PATH] [--view-only] [-v]
  Defaults: Level_07, object 59's sequence (replacement 1266: simple), "3:NEXT 7:USE 13:SEQ:5", --set-pos
  5:40300,400,1290, 16 s (tools/wandcmp.py, docs/TOOLS.md §9.5).
  Writes DIR/wandhud_orig_LEVEL.txt and DIR/wandhud_view_LEVEL.txt (default out/shots; the WAND lines go to
  wand_orig/wand_view as wandcmp's), then compares, at each VM tick both drew the HUD: the pictures' kinds and counts,
  each quad's vertices (x, y in 640 x 480, the depth, u, v) and colour, each 2D sprite's arguments.

Lines (t in 1/100 s of VM time; the original's last frame of each tick):
  WHG t idx= tan= asp= pulse= slide= blink= on=          the globals 0x5cd0c4, 0x5cd0a8, 0x5cd0bc, 0x5cd08c, ...
  WH3 t i img= n= c=COLOUR x,y,d,u,v ...                  a quad of list 4 (n vertices)
  WH2 t i sprite= x= y= sx= sy= c= flag=                  a 2D sprite (0x457c10)"""
import argparse
import math
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import wandcmp  # noqa: E402
import vmtrace  # noqa: E402

BP_SPRITE = 0x457c10          # (x, y, entry*, sx, sy, colour, flag, tex)
SPRITES = 0x4cdc98            # the sprite table, 20 bytes an entry
RENDERER = 0x4efea8
IMAGES = 0x50ba1c             # the common bank's image records, 0x138 bytes each
HUD_IMAGES = (82, 104)
K_OVER, K_X, K_Y = 1.0099999904632568, 0.00315624987706542, 0.004208333324640989


def hud_caller(ret):
    return 0x48c340 <= ret < 0x48d5d0 or 0x45da70 <= ret < 0x45dac0


def run_original(a, wand_path, path):
    out = open(path, 'w')

    def extra(dbg, st):
        old_used = dbg.pre_bps[wandcmp.BP_USED]
        pend = []

        def f32(addr):
            return struct.unpack('<f', dbg.read(addr, 4))[0]

        def on_sprite(ctx):
            if not st['lvl'] or not hud_caller(dbg.u32(ctx.Esp)):
                return
            x, y = struct.unpack('<2f', dbg.read(ctx.Esp + 4, 8))
            e = dbg.u32(ctx.Esp + 12)
            sx, sy = struct.unpack('<2f', dbg.read(ctx.Esp + 16, 8))
            c, flag = dbg.u32(ctx.Esp + 24), dbg.u32(ctx.Esp + 28)
            pend.append('sprite=%d x=%.2f y=%.2f sx=%.4f sy=%.4f c=%08x flag=%x' % ((e - SPRITES) // 20, x, y, sx, sy,
                                                                                    c, flag))

        def on_used(ctx):
            old_used(ctx)
            if not st['lvl'] or st['done']:
                del pend[:]
                return
            p = ctx.Esi
            t = dbg.u32(wandcmp.vmtrace.VAR_TIME)
            r = dbg.u32(RENDERER)
            base = dbg.u32(IMAGES)
            quads = []
            e = dbg.u32(r + 0x474)
            while e and len(quads) < 400:
                tex = dbg.u32(e + 0x10)
                img = (tex - base) // 0x138 if tex >= base and (tex - base) % 0x138 == 0 else -1
                if dbg.u32(e) == 0 and dbg.u32(e + 0x30) == 0x18 and (img in HUD_IMAGES or a.all_quads):
                    quads.append((img if img in HUD_IMAGES else -tex, dbg.u32(e + 0x34), dbg.u32(e + 0x3c)))
                e = dbg.u32(e + 0x2c)
            quads.reverse()   # 0x422e80 puts each new one first
            e = dbg.u32(r + 0x450)   # the newest entry: 0x422e80 links it into its list at the next one's making
            if e and dbg.u32(e) == 0 and dbg.u32(e + 0x30) == 0x18 and dbg.u32(e + 0xc) == 4:
                tex = dbg.u32(e + 0x10)
                img = (tex - base) // 0x138 if tex >= base and (tex - base) % 0x138 == 0 else -1
                if img in HUD_IMAGES or a.all_quads:
                    quads.append((img if img in HUD_IMAGES else -tex, dbg.u32(e + 0x34), dbg.u32(e + 0x3c)))
            if not quads and not pend:
                return
            eye = struct.unpack('<3f', dbg.read(dbg.u32(0x55a118), 12))
            ax = struct.unpack('<9f', dbg.read(0x55a0dc, 36))
            rr, uu, ff = ax[0:3], ax[3:6], ax[6:9]
            tanh, asp = f32(0x5cd0a8), f32(0x5cd0bc)
            # her feet + (0, 100, 0) through the same camera: herp = where she shows on the 640 x 480 screen, herq =
            # the HUD's x, y that 0x48c5a0 would put on her
            f = struct.unpack('<3f', dbg.read(p + 0x240, 12))
            q = (f[0] - eye[0], f[1] + 100 - eye[1], f[2] - eye[2])
            d = sum(q[j] * ff[j] for j in range(3))
            xr = sum(q[j] * rr[j] for j in range(3)) / (tanh * d) if d and tanh else 0
            yr = sum(q[j] * uu[j] for j in range(3)) / (tanh * asp * d) if d and tanh else 0
            out.write('WHG %d idx=%d tan=%.5f asp=%.5f pulse=%.4f slide=%.4f blink=%.4f on=%d st=%d clock=%.4f '
                      'herp=%.2f,%.2f herq=%.2f,%.2f\n' % (
                          t, struct.unpack('<i', dbg.read(0x5cd0c4, 4))[0], tanh, asp, f32(0x5cd08c), f32(0x5cd0a4),
                          f32(0x5cd0c0), dbg.read(0x5cd094, 1)[0], struct.unpack('<i', dbg.read(p + 0xcf0, 4))[0],
                          f32(dbg.u32(0x50d174) + 0x20), (xr + 1) * 320, (1 - yr) * 240, (K_OVER - xr) / K_X,
                          (K_OVER - yr) / K_Y))
            for i, (img, n, vp) in enumerate(quads):
                raw = dbg.read(vp, 24 * n)
                vs = []
                c0 = 0
                for k in range(n):
                    x, y, z, c, u, v = struct.unpack_from('<3fI2f', raw, 24 * k)
                    c0 = c0 or c
                    q = (x - eye[0], y - eye[1], z - eye[2])
                    d = sum(q[j] * ff[j] for j in range(3))
                    if abs(d) < 1e-3 or tanh == 0:
                        vs.append('nan,nan,nan,%.4f,%.4f' % (u, v))
                        continue
                    sx = (K_OVER - sum(q[j] * rr[j] for j in range(3)) / (tanh * d)) / K_X
                    sy = (K_OVER - sum(q[j] * uu[j] for j in range(3)) / (tanh * asp * d)) / K_Y
                    vs.append('%.2f,%.2f,%.0f,%.4f,%.4f' % (sx, sy, d, u, v))
                out.write('WH3 %d %d img=%d n=%d c=%08x %s\n' % (t, i, img, n, c0, ' '.join(vs)))
            for i, s in enumerate(pend):
                out.write('WH2 %d %d %s\n' % (t, i, s))
            del pend[:]

        dbg.pre_bps[wandcmp.BP_USED] = on_used
        dbg.pre_bps[BP_SPRITE] = on_sprite

    wandcmp.run_original(a, wand_path, extra)
    out.close()


def load(path):
    """t -> {'g': dict, 'q': [(img, n, colour, [(x, y, d, u, v)])], 's': [dict]}: each tick's last frame"""
    r = {}
    for ln in open(path):
        p = ln.split()
        if not p or p[0] not in ('WHG', 'WH3', 'WH2'):
            continue
        t = int(p[1])
        if p[0] == 'WHG':
            r[t] = {'g': dict(x.split('=') for x in p[2:]), 'q': [], 's': []}
        elif t in r and p[0] == 'WH3':
            kv = dict(x.split('=') for x in p[3:6])
            vs = [tuple(float(v) for v in x.split(',')) for x in p[6:]]
            r[t]['q'].append((int(kv['img']), int(kv['n']), int(kv['c'], 16), vs))
        elif t in r:
            d = dict(x.split('=') for x in p[3:])
            r[t]['s'].append({k: (int(v, 16) if k in ('c', 'flag') else float(v)) for k, v in d.items()})
    return r


def kind(q):
    img, n, c, vs = q
    d = vs[0][2] if vs else 0
    if n > 6:
        return 'spiral'
    return {10000: 'backdrop', 9800: 'sparkle', 9500: 'spark', 9000: 'ring'}.get(round(d), 'd%.0f' % d)


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level', nargs='?', default='Level_07')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=16)
    ap.add_argument('--keys', default='3:NEXT 7:USE 13:SEQ:5')
    ap.add_argument('--set-pos', default='5:40300,400,1290')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    vmtrace.add_stalls_arg(ap)
    ap.add_argument('--all-quads', action='store_true',
                    help="log every plain quad of list 4, not only the HUD's images (their img = -texture)")
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    a.tag = None
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'wandhud_orig_%s.txt' % a.level)
    view = os.path.join(a.out, 'wandhud_view_%s.txt' % a.level)
    if not a.view_only:
        run_original(a, os.path.join(a.out, 'wand_orig_%s_hud.txt' % a.level), orig)
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'),
                                     os.path.join(root, 'StrawberryRE.exe')) if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    o = load(orig)
    if not o:
        sys.exit('no HUD lines in %s' % orig)
    for title, extra, path in (('its own clock and camera', [], view),
                               ("the original's clock replayed (--wand-hud-replay)",
                                ['--wand-hud-replay', orig], view.replace('.txt', '_replay.txt'))):
        cmd = [exe, '--view', a.level] + vmtrace.stall_args(a, orig) + [
               '--dir', a.gamedir, '--time', str(a.seconds), '--press-vm',
               '--press', wandcmp.view_keys(a.keys), '--anim-log', path, '--mute', '--set-pos', a.set_pos] + extra
        rc = subprocess.call(cmd, stdout=subprocess.DEVNULL)
        if rc:
            sys.exit('%s exited with %d' % (exe, rc))
        v = load(path)
        if not v:
            sys.exit('no HUD lines in %s' % path)
        print('%s, the viewer with %s:' % (a.level, title))
        compare(o, v, a.verbose)


KEYS = (78, 79, 80, 81)   # the sequence's keys: which one is drawn depends on the shuffle's rand() state


def compare(o, v, verbose):
    print('  the HUD on %d ticks of the original (%.2f .. %.2f s), %d of the viewer (%.2f .. %.2f s)' % (
        len(o), min(o) / 100, max(o) / 100, len(v), min(v) / 100, max(v) / 100))
    # by kind, at the ticks where both are in the same state with the same pictures: the worst differences
    worst = {}
    same = differ = other_state = 0
    for t in sorted(set(o) & set(v)):
        if o[t]['g'].get('st') != v[t]['g'].get('st'):
            other_state += 1
            continue
        ko = [kind(q) for q in o[t]['q']]
        kv = [kind(q) for q in v[t]['q']]
        so = ['key' if s['sprite'] in KEYS else int(s['sprite']) for s in o[t]['s']]
        sv = ['key' if s['sprite'] in KEYS else int(s['sprite']) for s in v[t]['s']]
        if ko != kv or so != sv:
            differ += 1
            if differ <= 5 or verbose:
                print('  %.2f state %s: original %s %s, viewer %s %s' % (t / 100, o[t]['g'].get('st'), summary(ko), so,
                                                                       summary(kv), sv))
            continue
        same += 1
        for qo, qv, k in zip(o[t]['q'], v[t]['q'], ko):
            w = worst.setdefault('%s st%s' % (k, o[t]['g'].get('st')), [0, 0, 0, 0, 0, None, []])
            w[4] += 1
            if qo[0] != qv[0] or qo[1] != qv[1] or qo[2] != qv[2]:
                w[3] += 1
            for po, pv in zip(qo[3], qv[3]):
                dp = max(abs(po[0] - pv[0]), abs(po[1] - pv[1]))
                w[6].append(dp)
                if dp > w[0]:
                    w[0], w[5] = dp, (t, po, pv)
                w[1] = max(w[1], abs(po[2] - pv[2]))
                w[2] = max(w[2], abs(po[3] - pv[3]), abs(po[4] - pv[4]))
        for s1, s2, k in zip(o[t]['s'], v[t]['s'], so):
            w = worst.setdefault('2D %s st%s' % (k, o[t]['g'].get('st')), [0, 0, 0, 0, 0, None, []])
            w[4] += 1
            dp = max(abs(s1['x'] - s2['x']), abs(s1['y'] - s2['y']))
            w[6].append(dp)
            if dp > w[0]:
                w[0], w[5] = dp, (t, (s1['x'], s1['y']), (s2['x'], s2['y']))
            w[2] = max(w[2], abs(s1['sx'] - s2['sx']), abs(s1['sy'] - s2['sy']))
            if s1['c'] != s2['c'] or s1['flag'] != s2['flag']:
                w[3] += 1
                if w[3] <= 2:
                    print('  %.2f %s: colour %08x flag %x | %08x %x' % (t / 100, k, s1['c'], s1['flag'], s2['c'],
                                                                      s2['flag']))
    print('  %d common ticks in the same state with the same pictures, %d with others, %d in another state' % (
        same, differ, other_state))
    for k in sorted(worst, key=str):
        w = worst[k]
        at = w[5]
        ds = sorted(w[6]) or [0]
        print('  %-14s %5d: position median %.2f, within 1: %.1f %%, worst %.2f (depth %.1f), uv/scale within %.4f, '
              '%d differ in image or colour%s'
              % (k, w[4], ds[len(ds) // 2], 100.0 * sum(1 for d in ds if d <= 1) / len(ds), w[0], w[1], w[2], w[3],
                 '' if not at or not w[0] else
                 '; worst at %.2f: %s | %s' % (at[0] / 100, fmt(at[1]), fmt(at[2]))))


def summary(ks):
    out = {}
    for k in ks:
        out[k] = out.get(k, 0) + 1
    return ' '.join('%s x%d' % kv for kv in sorted(out.items()))


def fmt(p):
    return '(%s)' % ', '.join('%.2f' % x for x in p[:2])


if __name__ == '__main__':
    main()
