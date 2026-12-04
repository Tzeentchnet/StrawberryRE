#!/usr/bin/env python3
# shotcmp.py - the same view from the original Strawberry.exe and from StrawberryRE.exe --view, side by side.
# Runs the original under tools/vmtrace.py (its level warp), asks the d3d9 shim for a screenshot (src/shim/shot.c,
# STRAWBERRYRE_SHOT) once the level has run for a while, reads the camera the shim wrote next to it, and runs
# StrawberryRE.exe --view LEVEL --shot with that camera, size and field of view. Written for ROADMAP Phase 5
# (docs/RENDER_STATES.md §7: the mirrored camera).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/shotcmp.py [GAME_DIR] --level NAME [--wait S] [--seconds N] [--out DIR] [--exe PATH]
                               [--view-only] [--keys "T:KEY[:D] ..."]
  GAME_DIR defaults to game/; it needs the shim (build.bat shim, then build/original/d3d9.dll copied there).
  --level: Garden, Level_01..08, MG_01..06 (the warp of tools/vmtrace.py).
  --wait: seconds after the level's code is loaded before the shot (default 8: the warp's "confirm to start" page
  and the fade-in come first). --seconds: give up after this long (default 120).
  --out: where the pictures go (default out/shots): orig_<LEVEL>.png (+ .txt, the camera), view_<LEVEL>.png and,
  with Pillow installed, cmp_<LEVEL>.png (original left, --view right).
  --exe: the recomp to run (default out/strawberryre.exe, else StrawberryRE.exe).
  --view-only: skip the original, use the orig_<LEVEL>.png.txt already there.
  --keys: passed to vmtrace.py (synthetic keyboard from the first INIT), to move before the shot.
"""
import argparse
import os
import subprocess
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import vmtrace  # noqa: E402


def read_camera(path):
    cam = {}
    with open(path, encoding='utf-8') as f:
        for line in f:
            if line.startswith('#') or not line.strip():
                continue
            k, _, v = line.rstrip('\n').partition(' ')
            cam[k] = v
    return cam


def shoot_original(a, png):
    for p in (png, png + '.txt', png + '.req'):
        if os.path.exists(p):
            os.remove(p)
    os.environ['STRAWBERRYRE_SHOT'] = png
    st = {'loaded': None, 'asked': False, 'done': False}

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]
        old_tick = dbg.pre_bps[vmtrace.BP_TICK]

        def on_load(ctx):
            path = dbg.cstr(dbg.u32(ctx.Esp + 4))
            if st['loaded'] is None and ('\\%s\\' % a.level).lower() in path.replace('/', '\\').lower():
                st['loaded'] = time.perf_counter()
            return old_load(ctx)

        def on_tick(ctx):
            r = old_tick(ctx)
            if st['loaded'] is not None and not st['asked'] and time.perf_counter() - st['loaded'] >= a.wait:
                open(png + '.req', 'w').close()
                st['asked'] = True
                dbg.log('# shotcmp: screenshot asked at tick %d' % dbg.ntick)
            if st['asked'] and not st['done'] and not os.path.exists(png + '.req') and os.path.exists(png):
                st['done'] = True
                dbg.log('# shotcmp: %s written' % png)
                dbg.kill()
            return r

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[vmtrace.BP_TICK] = on_tick

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_%s.txt' % a.level)]
    if a.keys:
        argv += ['--keys', a.keys]
    vmtrace.main(argv, setup)
    del os.environ['STRAWBERRYRE_SHOT']
    if not st['done']:
        sys.exit('no screenshot from the original (is the shim in %s? see out/shots/trace_%s.txt)'
                 % (a.gamedir, a.level))


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--level', required=True)
    ap.add_argument('--wait', type=float, default=8)
    ap.add_argument('--seconds', type=float, default=120)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    ap.add_argument('--keys', default='')
    a = ap.parse_args()
    a.gamedir = os.path.abspath(a.gamedir)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'orig_%s.png' % a.level)
    view = os.path.join(a.out, 'view_%s.png' % a.level)
    if not a.view_only:
        shoot_original(a, orig)
    cam = read_camera(orig + '.txt')
    if 'view_args' not in cam:
        sys.exit('%s.txt has no camera (camera %s): the frame had no world draw' % (orig, cam.get('camera', '?')))
    print('original: eye %s  yaw %s  pitch %s  roll %s  mirrored %s  fovy %s  near %s  far %s'
          % (cam['eye'], cam['yaw'], cam['pitch'], cam['roll'], cam['mirrored'], cam['fovy'], cam['znear'],
             cam['zfar']))
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'), os.path.join(root, 'StrawberryRE.exe'))
                         if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    cmd = [exe, '--view', a.level, '--dir', a.gamedir] + cam['view_args'].split() + ['--shot', view]
    print(' '.join('"%s"' % c if ' ' in c else c for c in cmd))
    rc = subprocess.call(cmd)
    if rc:
        sys.exit('--view failed (%d)' % rc)
    try:
        from PIL import Image
    except ImportError:
        print('%s\n%s\n(Pillow not installed: no side-by-side picture)' % (orig, view))
        return
    o, v = Image.open(orig).convert('RGB'), Image.open(view).convert('RGB')
    if v.size != o.size:
        v = v.resize(o.size)
    c = Image.new('RGB', (o.width * 2, o.height))
    c.paste(o, (0, 0))
    c.paste(v, (o.width, 0))
    cmp_path = os.path.join(a.out, 'cmp_%s.png' % a.level)
    c.save(cmp_path)
    print(cmp_path)


if __name__ == '__main__':
    main()
