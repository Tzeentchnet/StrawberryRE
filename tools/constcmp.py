#!/usr/bin/env python3
# constcmp.py - checks the float constants of the port against Strawberry.exe's own.
# A source line that names an address of the exe's .rdata or .data in a comment (0x4bf820) next to a number is taken
# as "this number is that constant". The tool reads the 4 bytes (and the 8) at the address and reports the lines where
# no number on the line, or on the #define's line the comment continues, rounds to the exe's float or equals its
# double. The original's x87 runs at 24 bits, so one ulp in a constant shows in the results (docs/SOFT_PRESS.md 6:
# the gravity 0x4bf820 is 0x3fa8f5c2, one ulp under 1.32f).
#   python tools/constcmp.py [--exe game/Strawberry.exe] [--all] [FILE ...]     (default: src/**/*.c, *.h)
# --all also lists the lines that match. Exit 1 when a line does not match.
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import glob
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NUM = re.compile(r'(?<![\w.])-?(?:\d+\.\d*(?:[eE][-+]?\d+)?|\.\d+(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+|\d+)(?=[fF]?\b)')
ADDR = re.compile(r'\b0x(4[0-9a-f]{5})\b')


def sections(d):
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    n, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
    base = struct.unpack_from('<I', d, pe + 24 + 28)[0]
    out = []
    for i in range(n):
        o = pe + 24 + opt + 40 * i
        name = d[o:o + 8].rstrip(b'\0').decode()
        vs, va, rs, ro = struct.unpack_from('<IIII', d, o + 8)
        out.append((name, base + va, rs, ro))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', default=os.path.join(ROOT, 'game', 'Strawberry.exe'))
    ap.add_argument('--all', action='store_true')
    ap.add_argument('files', nargs='*')
    a = ap.parse_args()
    d = open(a.exe, 'rb').read()
    secs = [s for s in sections(d) if s[0] in ('.rdata', '.data')]

    def read(addr):
        for _, va, rs, ro in secs:
            if va <= addr and addr + 8 <= va + rs:
                return d[ro + addr - va:ro + addr - va + 8]
        return None

    files = a.files or sorted(glob.glob(os.path.join(ROOT, 'src', '**', '*.[ch]'), recursive=True))
    bad = good = 0
    for fn in files:
        for ln, line in enumerate(open(fn, encoding='utf-8', errors='replace'), 1):
            cut = line.find('/*')
            code, com = (line[:cut], line[cut:]) if cut >= 0 else (line, '')
            if '//' in code:
                code, com = code.split('//', 1)
            nums = set()
            for m in NUM.finditer(ADDR.sub(' ', re.sub(r'0x[0-9a-fA-F]+', ' ', code))):
                try:
                    nums.add(float(m.group(0)))
                except ValueError:
                    pass
            if not nums:
                continue
            for m in ADDR.finditer(com):
                addr = int(m.group(1), 16)
                b = read(addr)
                if b is None:
                    continue
                f32, f64 = struct.unpack('<f', b[:4])[0], struct.unpack('<d', b)[0]
                i32 = struct.unpack('<i', b[:4])[0]
                ok = any(struct.pack('<f', v) == b[:4] or v == f64 or -v == f64 or struct.pack('<f', -v) == b[:4] or
                         v == i32 for v in nums if abs(v) < 3e38)
                # a neighbour: a number one ulp or less than 1e-6 (relative) from the exe's float is meant to be it
                near = [v for v in nums if v and f32 and abs(abs(v) - abs(f32)) <= 2e-6 * abs(f32)]
                rel = os.path.relpath(fn, ROOT).replace(os.sep, '/')
                if ok:
                    good += 1
                    if a.all:
                        print('ok   %s:%d  0x%x = %.9g' % (rel, ln, addr, f32))
                elif near:
                    bad += 1
                    print('OFF  %s:%d  0x%x is %s = %.9g (double %.17g); the line has %s' % (
                        rel, ln, addr, b[:4][::-1].hex(), f32, f64, ', '.join('%.9g' % v for v in sorted(near))))
                elif a.all:
                    print('?    %s:%d  0x%x = %.9g / %.17g / %d; the line has %s' % (
                        rel, ln, addr, f32, f64, i32, ', '.join('%.9g' % v for v in sorted(nums))))
    print('%d constants match, %d are off' % (good, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
