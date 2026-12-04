#!/usr/bin/env python3
# skyprobe.py - run the original Strawberry.exe under tools/dbglib.py (through tools/vmtrace.py, for its level warp)
# and dump what the backdrop draw 0x40a5c0 binds: for every frame object of the backdrop material ([0x50c574],
# docs/FORMAT_MAT.md §3-4) its size, the CPU pixel buffer at +0x1c that 0x423780 copies into the texture while the
# counter at +0x20 is non-zero, and that buffer as a PNG. Written for ROADMAP Phase 5 (the sky, RENDER_STATES.md §2).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/skyprobe.py [GAME_DIR] --level NAME [--after N] [--every M] [--count K] [--out DIR]
  GAME_DIR defaults to game/. --level as in tools/vmtrace.py (Garden, Level_01..08, MG_01..06).
  The dumps are taken at calls N, N+M, ... of 0x40a5c0 (default 400, 200, 3 dumps) into --out (default
  out/skyprobe): <LEVEL>_<call>_L<layer>F<frame>.png (the +0x1c buffer, rows in memory order) and a report on stdout.
  The PNGs hold pixels of the original's data: out/ is git-ignored."""
import argparse
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vmtrace  # noqa: E402

SKY_DRAW = 0x40a5c0
SKY_PTR = 0x50c574      # first frame object of the backdrop material
CAMERA = 0x4efea8       # +0x38..+0x40: the eye 0x40a5c0 centres the box on
FRAME_SIZE = 0x138


def write_png(path, w, h, bgra):
    rows = b''.join(b'\0' + b''.join(bytes((bgra[i + 2], bgra[i + 1], bgra[i], bgra[i + 3]))
                                     for i in range(y * w * 4, (y + 1) * w * 4, 4)) for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--level', required=True)
    ap.add_argument('--after', type=int, default=400)
    ap.add_argument('--every', type=int, default=200)
    ap.add_argument('--count', type=int, default=3)
    ap.add_argument('--seconds', type=float, default=90)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'skyprobe'))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    st = {'calls': 0, 'dumps': 0}

    def dump(dbg):
        first = dbg.u32(SKY_PTR)
        cam = dbg.u32(CAMERA)
        eye = struct.unpack('<3f', dbg.read(cam + 0x38, 12))
        print('== call %d  frames at %08x  eye %.1f %.1f %.1f' % (st['calls'], first, *eye))
        nlayers = dbg.u32(first + 8)
        rec = dbg.u32(first + 0x10)
        fr = first
        for layer in range(nlayers):
            n = dbg.u32(fr + 0xc)
            for k in range(n):
                o = fr + k * FRAME_SIZE
                w, h = dbg.u32(o), dbg.u32(o + 4)
                buf, cnt, tex = dbg.u32(o + 0x1c), dbg.u32(o + 0x20), dbg.u32(o + 0x18)
                print('  layer %d frame %d  %dx%d  tex %08x  buf %08x  pending %d' % (layer, k, w, h, tex, buf, cnt))
                if buf and 0 < w <= 2048 and 0 < h <= 2048:
                    name = os.path.join(a.out, '%s_%d_L%dF%d.png' % (a.level, st['calls'], layer, k))
                    write_png(name, w, h, dbg.read(buf, w * h * 4))
            fr += n * FRAME_SIZE
        print('  record %08x: a %s  b %s  c %s' % (rec, struct.unpack('<4I', dbg.read(rec + 8, 16)),
                                                 struct.unpack('<4f', dbg.read(rec + 0x30, 16)),
                                                 struct.unpack('<4f', dbg.read(rec + 0x1c, 16))))
        sys.stdout.flush()

    def setup(dbg, args):
        def on_sky(ctx):
            st['calls'] += 1
            c = st['calls'] - a.after
            if c >= 0 and c % a.every == 0 and st['dumps'] < a.count and dbg.u32(SKY_PTR):
                st['dumps'] += 1
                dump(dbg)
        dbg.pre_bps[SKY_DRAW] = on_sky

    vmtrace.main([a.gamedir, '--seconds', str(a.seconds), '--quiet-ticks', '--out', os.devnull,
                  '--level', a.level], setup)
    print('%d calls of 0x40a5c0, %d dumps in %s' % (st['calls'], st['dumps'], a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
