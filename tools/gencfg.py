#!/usr/bin/env python3
# gencfg.py - write or decode general.cfg, the settings file of the original Strawberry.exe (docs/SETUP.md).
# Reference for src/gencfg.c: both write the same bytes for the same options.
# SPDX-License-Identifier: GPL-3.0-or-later
"""Usage: python tools/gencfg.py write DIR [--mode WxH] [--quality 0-2] [--pad keyboard|analog|digital] [--force]
       python tools/gencfg.py dump FILE

general.cfg = magic 0x20092004 + 0x150 bytes (Setup.dll SaveConfig 0x100026a0; Strawberry.exe reads it at 0x401880 into
0x4d53e8). "write" makes the file Setup.dll's Detect + SaveConfig would make on a fresh detection, so the original never
has to run Detect.exe. Fields the game does not read get the values Detect.exe wrote on a real machine.
"dump" prints every field by name."""
import argparse
import os
import struct
import sys

MAGIC = 0x20092004
SIZE = 0x150

# Configuration 1 (keyboard, DIK scan codes) and Configuration 2 (joystick: 0xc8.. = the stick, 0x200 + n = button n),
# 0x400 = no key. Setup.dll tables 0x1000f040 / 0x1000f088; slot names = Detect.exe strings 0x87..0x92, 0xa7..0xac.
KEYS1 = [0xc8, 0xd0, 0xcb, 0xcd, 0x38, 0x400, 0x39, 0x2c, 0x2d, 0x0f, 0x2a, 0x19, 0x52, 0x400, 0x4b, 0x4d, 0x48, 0x50]
KEYS2 = [0xc8, 0xd0, 0xcb, 0xcd, 0x200, 0x400, 0x202, 0x203, 0x208, 0x205, 0x204, 0x209, 0x20b, 0x400, 0x400, 0x400,
         0x400, 0x400]
SLOTS = ['Up', 'Down', 'Left', 'Right', 'Use dream', '(not used)', 'Jump', '(not used)', '(not used)', 'Next dream',
         'Previous dream', 'Pause', 'Centre camera', '(not used)', 'Pan camera left', 'Pan camera right',
         'Pan camera up', 'Pan camera down']
PADS = {'keyboard': (0, 1), 'analog': (0, 0), 'digital': (1, 0)}  # -> (+0x140 digital, +0x144 keyboard only)

# offset: (name, read by Strawberry.exe?)
FIELDS = {
    0x00: ('detected (1)', 0), 0x04: ('detected (1)', 0), 0x08: ('adapter index', 0),
    0x2c: ('1', 0), 0x30: ('device caps A', 0), 0x34: ('device caps B', 0), 0x38: ('device caps C', 0),
    0x3c: ('graphic quality 0 Low / 1 Medium / 2 High', 1),
    0x40: ('width', 1), 0x44: ('height', 1), 0x48: ('bits per pixel', 1),
    0x4c: ('?', 0), 0x50: ('"Disable vertical sync" checkbox', 1), 0x54: ('?', 0),
    0x68: ('sound effects on', 1), 0x6c: ('music on', 1), 0x70: ('cinematic sound on', 1),
    0x74: ('invert left/right', 1), 0x78: ('?', 0), 0x7c: ('?', 0),
    0x80: ('volume slider 1 (0..100)', 1), 0x84: ('volume slider 2 (0..100)', 1), 0x88: ('volume 3 (no slider)', 0),
    0x8c: ('sound device index', 0), 0x90: ('DSCAPS max 3D static buffers', 0),
    0x94: ('DSCAPS max mixing static buffers', 0), 0x98: ('speaker configuration 0..8', 1),
    0x13c: ('joystick found', 0), 0x140: ('joystick mode: 1 digital / 0 analog', 1),
    0x144: ('controller: 1 keyboard only / 0 joystick', 1), 0x148: ('flag (byte)', 0),
    0x14c: ('Language (HKCU\\Software\\Eko Software\\The Gift)', 0),
}


def build(width=1024, height=768, quality=1, pad='keyboard'):
    d = bytearray(SIZE)

    def put(off, v):
        struct.pack_into('<i', d, off, v)
    put(0x00, 1)
    put(0x04, 1)
    put(0x2c, 1)
    put(0x3c, quality)
    put(0x40, width)
    put(0x44, height)
    put(0x48, 32)
    for off in (0x68, 0x6c, 0x70):
        put(off, 1)
    put(0x80, 30)
    put(0x84, 80)
    put(0x88, 100)
    for i in range(18):
        put(0xac + 4 * i, KEYS1[i])
        put(0xf4 + 4 * i, KEYS2[i])
    digital, keyboard = PADS[pad]
    put(0x140, digital)
    put(0x144, keyboard)
    return struct.pack('<I', MAGIC) + bytes(d)


def dump(data):
    if len(data) != 4 + SIZE or struct.unpack_from('<I', data)[0] != MAGIC:
        sys.exit('not a general.cfg: %d bytes, magic %#x' % (len(data), struct.unpack_from('<I', data)[0]))
    d = data[4:]
    v = lambda off: struct.unpack_from('<i', d, off)[0]
    for off in range(0, SIZE, 4):
        if 0x9c <= off < 0xac:
            if off == 0x9c:
                print('+0x09c  joystick instance GUID %s  (not read)' % d[0x9c:0xac].hex())
            continue
        if 0xac <= off < 0x13c:
            cfg, i = (1, (off - 0xac) // 4) if off < 0xf4 else (2, (off - 0xf4) // 4)
            print('+0x%03x  config %d %-17s %#x' % (off, cfg, SLOTS[i], v(off)))
            continue
        name, read = FIELDS.get(off, ('', 0))
        if not name and not v(off):
            continue
        print('+0x%03x  %-48s %d%s' % (off, name or '?', v(off), '' if read else '  (not read)'))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], epilog=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    w = sub.add_parser('write')
    w.add_argument('dir')
    w.add_argument('--mode', default='1024x768')
    w.add_argument('--quality', type=int, default=1, choices=(0, 1, 2))
    w.add_argument('--pad', default='keyboard', choices=sorted(PADS))
    w.add_argument('--force', action='store_true', help='replace an existing general.cfg')
    d = sub.add_parser('dump')
    d.add_argument('file')
    a = ap.parse_args()
    if a.cmd == 'dump':
        with open(a.file, 'rb') as f:
            dump(f.read())
        return
    wd, ht = (int(x) for x in a.mode.lower().split('x'))
    path = os.path.join(a.dir, 'general.cfg')
    if os.path.exists(path) and not a.force:
        sys.exit('%s exists (the game rewrites it with the player\'s settings); --force replaces it' % path)
    with open(path, 'wb') as f:
        f.write(build(wd, ht, a.quality, a.pad))
    print('wrote', path)


if __name__ == '__main__':
    main()
