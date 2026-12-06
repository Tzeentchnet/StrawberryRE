#!/usr/bin/env python3
# videocmp.py - src/avi.c against Windows' own codecs (docs/VIDEO.md): decodes each video with build\aviref.exe
# (iccvid.dll and msadp32.acm, the codecs the original's DirectShow graph uses) and with StrawberryRE --avi-dump, then
# compares every frame's pixels and every sample.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: videocmp.py [--dir GAME] [--exe out/strawberryre.exe] [--keep DIR] [N ...]
  N: the videos (StrawData/Videos/N.avi), default all six. Prints per video the frames that differ, the largest
  difference of a channel, and the sound's samples that differ. Needs build.bat aviref and build.bat dev first."""
import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dir', default=os.path.join(ROOT, 'game'))
    ap.add_argument('--exe', default=os.path.join(ROOT, 'out', 'strawberryre.exe'))
    ap.add_argument('--ref', default=os.path.join(ROOT, 'build', 'aviref.exe'))
    ap.add_argument('--keep', help='write the decoded files here instead of a temporary folder')
    ap.add_argument('n', nargs='*', type=int, default=[0, 1, 2, 3, 10, 20])
    a = ap.parse_args()
    tmp = a.keep or tempfile.mkdtemp(prefix='videocmp')
    os.makedirs(tmp, exist_ok=True)
    bad = 0
    for n in a.n:
        avi = os.path.join(a.dir, 'StrawData', 'Videos', '%d.avi' % n)
        ref, re_ = os.path.join(tmp, 'ref%d' % n), os.path.join(tmp, 're%d' % n)
        subprocess.run([a.ref, avi, ref], check=True, stdout=subprocess.DEVNULL)
        subprocess.run([a.exe, '--avi-dump', avi, re_], check=True, stdout=subprocess.DEVNULL)
        fr = np.fromfile(ref + '.rgb', np.uint8)
        fo = np.fromfile(re_ + '.rgb', np.uint8)
        px = 640 * 480 * 4
        if fr.size != fo.size:
            print('%d.avi: %d frames, the reference %d' % (n, fo.size // px, fr.size // px))
            bad += 1
            continue
        fr = fr.reshape(-1, 480 * 640, 4).astype(np.int16)
        fo = fo.reshape(-1, 480 * 640, 4).astype(np.int16)
        d = np.abs(fr - fo).max(axis=2)
        nf = int((d.max(axis=1) > 0).sum())
        npx = int((d > 0).sum())
        line = '%d.avi: %d frames, %d differ (%d pixels, largest %d)' % (n, fr.shape[0], nf, npx, int(d.max()))
        if nf:
            first = int(np.argmax(d.max(axis=1) > 0))
            line += ', first frame %d' % first
        pr = np.fromfile(ref + '.pcm', np.int16) if os.path.exists(ref + '.pcm') else np.zeros(0, np.int16)
        po = np.fromfile(re_ + '.pcm', np.int16) if os.path.exists(re_ + '.pcm') else np.zeros(0, np.int16)
        m = min(pr.size, po.size)
        ds = np.abs(pr[:m].astype(np.int32) - po[:m].astype(np.int32))
        line += '; sound %d / %d samples, %d differ (largest %d)' % (po.size, pr.size, int((ds > 0).sum()),
                                                                     int(ds.max()) if m else 0)
        print(line)
        bad += nf > 0 or pr.size != po.size or (ds > 0).any()
        if not a.keep:
            for f in (ref, re_):
                for e in ('.rgb', '.pcm'):
                    if os.path.exists(f + e):
                        os.remove(f + e)
    if not a.keep:
        os.rmdir(tmp)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
