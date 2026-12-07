#!/usr/bin/env python3
# backendcmp.py - the same --view shot through each render backend, compared pixel by pixel (ROADMAP Phase 5:
# "comparing screenshots between backends"). The backends run the same programs (src/shaders/game.hlsl as DXBC and as
# SPIR-V) with the same states, so the pictures should differ by rounding only: a wrong cull mode, blend, flipped axis
# or missing draw shows as a large difference.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/backendcmp.py [--level NAME ...] [--backends d3d11,vulkan] [--exe PATH] [--out DIR]
                                  [--tolerance N] [--max-bad F] [-- EXTRA --view OPTIONS]
  --level: Level_01..08, Garden, MG_01..06, LvlMenu (default: Level_01 Level_07 Garden MG_03 LvlMenu); several allowed.
  --backends: the first is the reference (default d3d11,vulkan).
  --exe: the recomp (default out/strawberryre.exe, else StrawberryRE.exe).
  --out: where the pictures go (default out/backends): <LEVEL>_<backend>.png and <LEVEL>_diff.png (the difference x8).
  --tolerance: a channel differing by more than this counts (default 2 of 255).
  --max-bad: the share of pixels past the tolerance that fails a level (default 0.001 = 0.1 %).
  Options after "--" go to every --view run (e.g. -- --msaa 4 --time 5 --cam X,Y,Z,YAW,PITCH).
Each run is "--view LEVEL --shot FILE --debug", so the validation layers' messages are printed too.
Exit status 1 when a level fails or a run does not write its shot.
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))


def main():
    argv = sys.argv[1:]
    extra = []
    if '--' in argv:
        extra = argv[argv.index('--') + 1:]
        argv = argv[:argv.index('--')]
    ap = argparse.ArgumentParser(usage=__doc__.replace('%', '%%'))
    ap.add_argument('--level', action='append')
    ap.add_argument('--backends', default='d3d11,vulkan')
    ap.add_argument('--exe')
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'backends'))
    ap.add_argument('--tolerance', type=int, default=2)
    ap.add_argument('--max-bad', type=float, default=0.001)
    a = ap.parse_args(argv)
    try:
        from PIL import Image, ImageChops
    except ImportError:
        sys.exit('backendcmp: needs Pillow (pip install pillow)')
    exe = a.exe
    if not exe:
        exe = os.path.join(ROOT, 'out', 'strawberryre.exe')
        if not os.path.isfile(exe):
            exe = os.path.join(ROOT, 'StrawberryRE.exe')
    levels = a.level or ['Level_01', 'Level_07', 'Garden', 'MG_03', 'LvlMenu']
    backends = a.backends.split(',')
    os.makedirs(a.out, exist_ok=True)
    failed = 0
    for level in levels:
        shots = {}
        for b in backends:
            png = os.path.join(a.out, '%s_%s.png' % (level, b))
            if os.path.exists(png):
                os.remove(png)
            cmd = [exe, '--view', level, '--renderer', b, '--shot', png, '--debug'] + extra
            p = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, errors='replace')
            for line in (p.stdout + p.stderr).splitlines():
                if 'debug' in line or 'validation' in line or 'error' in line.lower():
                    print('  %s %s: %s' % (level, b, line))
            if p.returncode or not os.path.exists(png):
                print('%s: %s wrote no shot (exit %d)' % (level, b, p.returncode))
                failed += 1
                break
            shots[b] = Image.open(png).convert('RGBA')
        if len(shots) < len(backends):
            continue
        ref = shots[backends[0]]
        for b in backends[1:]:
            img = shots[b]
            if img.size != ref.size:
                print('%s: %s is %dx%d, %s %dx%d' % (level, b, *img.size, backends[0], *ref.size))
                failed += 1
                continue
            diff = ImageChops.difference(ref, img)
            bands = diff.split()
            rgb = ImageChops.lighter(ImageChops.lighter(bands[0], bands[1]), bands[2])
            hist = rgb.histogram()
            total = ref.size[0] * ref.size[1]
            bad = sum(hist[a.tolerance + 1:])
            worst = max(i for i, n in enumerate(hist) if n) if any(hist) else 0
            alpha_bad = sum(bands[3].histogram()[a.tolerance + 1:])
            share = bad / total
            ok = share <= a.max_bad
            failed += not ok
            print('%s: %s vs %s: %d of %d pixels past %d (%.4f %%), largest %d; alpha past %d: %d  %s' %
                  (level, b, backends[0], bad, total, a.tolerance, 100 * share, worst, a.tolerance, alpha_bad,
                   'OK' if ok else 'DIFFERENT'))
            rgb.point(lambda v: min(255, v * 8)).save(os.path.join(a.out, '%s_diff.png' % level))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
