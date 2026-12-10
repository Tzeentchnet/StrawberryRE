#!/usr/bin/env python3
# framelabels.py - the VM time each frame of a ride's log runs under against the clock (docs/VM.md 5, the frames'
# labels). Written for ROADMAP Phase 5.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/framelabels.py LOG [LOG ...] [--from T] [-v]
  LOG: tools/mgcmp.py's log of the original (out/shots/mg_orig_<LEVEL>.txt) or of the viewer (mg_view_<LEVEL>.txt),
  one MG line a frame with its VM time and its dt (App::UpdateTime's +0x28).
  The original's Game::VMFrame ends a frame: it ticks at the time the frame before set, then sets the time from the
  clock, so the frame labelled T starts at a clock in [T / 100, (T + 1) / 100). This fits an offset X so that every
  frame's label is floor(100 x (C - X)), C the sum of the dt of the frames before it (the load frame's 0.1 s
  included), and prints the range of X that does: one that holds within the logged dt's rounding (about 2e-4 s) is
  the rule; an empty range ('none') names the frames that break it (-v lists every such frame against X = 0)."""
import argparse


def frames(path):
    out = []
    with open(path, errors='replace') as f:
        for ln in f:
            if not ln.startswith('MG '):
                continue
            p = ln.split()
            d = dict(kv.split('=', 1) for kv in p[2:] if '=' in kv)
            if 'dt' in d:
                out.append((int(p[1]), float(d['dt'])))
    return out


def fit(rows, start):
    lo, hi, wlo, whi, c = -1e9, 1e9, None, None, 0.0
    bad = []
    for i, (t, dt) in enumerate(rows):
        if i and t >= start:
            a, b = c - (t + 1) / 100.0, c - t / 100.0   # t/100 <= c - X < (t+1)/100
            if a > lo:
                lo, wlo = a, t
            if b < hi:
                hi, whi = b, t
            if int(c * 100 + 1e-6) != t:
                bad.append((t, c, dt))
        c += dt
    return lo, hi, wlo, whi, bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('logs', nargs='+')
    ap.add_argument('--from', dest='start', type=int, default=20, help='the first VM time checked (default 20)')
    ap.add_argument('-v', '--verbose', action='store_true')
    a = ap.parse_args()
    for path in a.logs:
        rows = frames(path)
        lo, hi, wlo, whi, bad = fit(rows, a.start)
        rng = '(%.5f, %.5f]' % (lo, hi) if lo <= hi + 5e-4 else 'none'
        print('%s: %d frames, X in %s (tightest at %s, %s); %d frames off floor(100 C)'
              % (path, len(rows), rng, wlo, whi, len(bad)))
        for t, c, dt in bad if a.verbose else bad[:5]:
            print('  label %d: starts at %.4f s (floor %d), dt %.4f' % (t, c, int(c * 100 + 1e-6), dt))


if __name__ == '__main__':
    main()
