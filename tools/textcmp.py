#!/usr/bin/env python3
# textcmp.py - the 2D of one frame, the original Strawberry.exe against StrawberryRE.exe --view: the "q2d" lines the
# d3d9 shim writes with a shot (src/shim/shot.c: every DrawPrimitiveUP of FVF 0x144) against those of
# --view --q2d-dump (src/view.c: the voice lines' clouds and the text box, src/text.c). Written for ROADMAP Phase 5
# (docs/TEXT.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/textcmp.py --level NAME [--wait S] [--out DIR] [--exe PATH] [--view-only] [GAME_DIR]
  Runs tools/shotcmp.py (the original's shot with its 2D, then --view's at the same camera and time), then
  --view again with --q2d-dump, and compares the textured quads in order: the texture's size, the six vertices'
  positions, colours and uvs. The original's untextured draws (screen fades, the alpha mask) are listed, not compared.
  --view-only: use the original's shot already in --out.
  python tools/textcmp.py --cmp ORIG.png.txt VIEW.q2d   compares two files that are already there."""
import argparse
import os
import re
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)

VTX = re.compile(r'\(([-\d.e]+) ([-\d.e]+) ([-\d.e]+) ([-\d.e]+) #([0-9a-f]{8}) ([-\d.e]+) ([-\d.e]+)\)')


def read_q2d(path):
    out = []
    with open(path, encoding='utf-8') as f:
        for line in f:
            if not line.startswith('q2d '):
                continue
            w = line.split()
            size = w[8]
            tex = int(w[7])
            vs = [(float(m[0]), float(m[1]), int(m[4], 16), float(m[5]), float(m[6])) for m in VTX.findall(line)]
            out.append({'tex': tex, 'size': size, 'blend': ' '.join(w[10:12]), 'v': vs})
    return out


def compare(orig_txt, view_q2d):
    o = read_q2d(orig_txt)
    v = read_q2d(view_q2d)
    untex = [q for q in o if q['tex'] < 0]
    o = [q for q in o if q['tex'] >= 0]
    print('2D: original %d textured quads (+%d untextured: %s), --view %d'
          % (len(o), len(untex), ', '.join('#%08x' % q['v'][0][2] for q in untex) or '-', len(v)))
    n = min(len(o), len(v))
    dpos = duv = 0.0
    dcol = size_diff = nblend = 0
    worst = None
    for i in range(n):
        a, b = o[i], v[i]
        if a['blend'] != b['blend']:
            nblend += 1
            if nblend <= 5:
                print('  quad %d: blend %s / %s' % (i, a['blend'], b['blend']))
        if a['size'] != b['size'] or len(a['v']) != len(b['v']):
            size_diff += 1
            if size_diff <= 5:
                print('  quad %d: texture %s / %s, %d / %d vertices' % (i, a['size'], b['size'], len(a['v']),
                                                                         len(b['v'])))
            continue
        for p, q in zip(a['v'], b['v']):
            d = max(abs(p[0] - q[0]), abs(p[1] - q[1]))
            if d > dpos:
                dpos, worst = d, i
            duv = max(duv, abs(p[3] - q[3]), abs(p[4] - q[4]))
            if p[2] != q[2]:
                dcol += 1
                if dcol <= 5:
                    print('  quad %d: colour #%08x / #%08x' % (i, p[2], q[2]))
    print('  %d compared: %d differ in texture size, %d in blend; worst position difference %.3f px (quad %s), worst '
          'uv difference %.5f, %d vertex colours differ' % (n, size_diff, nblend, dpos, worst, duv, dcol))
    if len(o) != len(v):
        print('  the counts differ by %d' % (len(v) - len(o)))
    # positions within half a pixel and uvs within a thousandth: the same quad
    return size_diff == 0 and nblend == 0 and dcol == 0 and len(o) == len(v) and dpos <= 0.5 and duv <= 0.001


def read_hud(path):
    """the shim's "hud" line: the panel's clock [0x5451a4] at the frame's first 2D draw, the gauge's, dt, the count"""
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('hud '):
                w = line.split()
                return {w[i]: float(w[i + 1]) for i in range(1, len(w) - 1, 2)}
    return None


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--level')
    ap.add_argument('--wait', default='6')
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    ap.add_argument('--cmp', nargs=2)
    a = ap.parse_args()
    if a.cmp:
        sys.exit(0 if compare(*a.cmp) else 1)
    if not a.level:
        sys.exit(__doc__)
    cmd = [sys.executable, os.path.join(here, 'shotcmp.py'), a.gamedir, '--level', a.level, '--wait', a.wait,
           '--out', a.out]
    if a.exe:
        cmd += ['--exe', a.exe]
    if a.view_only:
        cmd += ['--view-only']
    subprocess.run(cmd, check=True)
    orig = os.path.join(a.out, 'orig_%s.png' % a.level)
    cam, tick = {}, None
    with open(orig + '.txt', encoding='utf-8') as f:
        for line in f:
            k, _, val = line.rstrip('\n').partition(' ')
            cam[k] = val
    with open(orig + '.insts', encoding='utf-8') as f:
        for line in f:
            if line.startswith('tick '):
                tick = int(line.split()[1])
                break
    exe = a.exe or next(p for p in (os.path.join(root, 'out', 'strawberryre.exe'), os.path.join(root, 'StrawberryRE.exe'))
                        if os.path.exists(p))
    dump = os.path.join(a.out, 'view_%s.q2d' % a.level)
    vcmd = [exe, '--view', a.level, '--dir', a.gamedir] + cam['view_args'].split() + [
        '--shot', os.path.join(a.out, 'view_%s.png' % a.level), '--q2d-dump', dump]
    if tick is not None:
        vcmd += ['--time', '%.2f' % (tick / 100.0)]
    hud = read_hud(orig + '.txt')
    if hud:   # 0x458000 drew with the clock before its "+= dt" (docs/HUD.md)
        print('hud: original clocks %.4f, %.4f (dt %.4f), fill %.3f, %d taken' % (hud['spin'], hud['gauge'], hud['dt'],
                                                                              hud.get('fill', -1), hud['count']))
        vcmd += ['--hud-clock', '%.6f,%.6f' % (max(hud['spin'] - hud['dt'], 0.0), max(hud['gauge'] - hud['dt'], 0.0))]
    subprocess.run(vcmd, check=True, stdout=subprocess.DEVNULL)
    sys.exit(0 if compare(orig + '.txt', dump) else 1)


if __name__ == '__main__':
    main()
