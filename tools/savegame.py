#!/usr/bin/env python3
# savegame.py - reads and writes game.sav, the save file of Strawberry.exe (and of StrawberryRE.exe, same bytes): the
# save object App+0xc4 from +4 on, 0xd4 bytes (docs/MENU.md §10, src/save.h). For tests: the original reads game.sav in
# its own folder (game\game.sav), StrawberryRE.exe --view in game\saves\game.sav or --save's path. Written for ROADMAP
# Phase 5.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/savegame.py FILE                     prints the slots
          python tools/savegame.py FILE --set I:LEVEL,SEEDS,DIFF[,MUSIC,SFX] [--owned I:B+B+..] [--set ..]
                                                            writes the slots given (the others free, or kept when FILE
                                                            is there), version 0x60703
  LEVEL is the level index (0 Level_01 .. 13 Level_08, 14 Garden); a slot with level 0 and difficulty 0 shows as Free.
  --owned sets the slot's bonus bytes B (the progress's +0xc: 0..4 the friends, 5 the trailer, 6..9 the recipes, 10 and
  11 the music; 'all' for the sixteen), after the --set of that slot."""
import os
import struct
import sys

VERSION = 0x60703
SIZE = 0xd4
LEVELS = ['Level_01', 'MG_01', 'Level_02', 'MG_02', 'Level_03', 'MG_03', 'Level_04', 'Level_05', 'MG_04', 'Level_06',
          'MG_05', 'Level_07', 'MG_06', 'Level_08', 'Garden']


def parse(data):
    data = data.ljust(SIZE, b'\0')
    ver = struct.unpack_from('<I', data, 0)[0]
    slots = []
    for i in range(4):
        level, seeds, diff = struct.unpack_from('<3i', data, 4 + 0x20 * i)
        owned = data[4 + 0x20 * i + 0xc:4 + 0x20 * i + 0x1c]
        done = data[4 + 0x20 * i + 0x1c]
        slots.append({'level': level, 'seeds': seeds, 'diff': diff, 'owned': owned, 'done': done})
    music = struct.unpack_from('<4i', data, 0x84)
    sfx = struct.unpack_from('<4i', data, 0x94)
    pad = struct.unpack_from('<4f', data, 0xa4)
    return ver, slots, music, sfx, pad, data


def build(slots, music, sfx, pad, rest):
    out = bytearray(struct.pack('<I', VERSION))
    for s in slots:
        out += struct.pack('<3i', s['level'], s['seeds'], s['diff']) + bytes(s['owned']).ljust(16, b'\0')[:16]
        out += bytes([s['done'] & 0xff, 0, 0, 0])
    out += struct.pack('<4i', *music) + struct.pack('<4i', *sfx) + struct.pack('<4f', *pad)
    out += rest[:0x20].ljust(0x20, b'\0')
    assert len(out) == SIZE
    return bytes(out)


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 1
    path = argv[0]
    sets = []
    owned = []
    i = 1
    while i < len(argv):
        if argv[i] == '--set' and i + 1 < len(argv):
            k, v = argv[i + 1].split(':', 1)
            n = [int(x, 0) for x in v.split(',')]
            sets.append((int(k), n))
            i += 2
        elif argv[i] == '--owned' and i + 1 < len(argv):
            k, v = argv[i + 1].split(':', 1)
            b = bytearray(16)
            for x in (range(16) if v == 'all' else [int(t, 0) for t in v.split('+')]):
                b[x] = 1
            owned.append((int(k), bytes(b)))
            i += 2
        else:
            print('unknown argument %s' % argv[i])
            return 1
    if sets or owned:
        if os.path.exists(path):
            with open(path, 'rb') as f:
                _, slots, music, sfx, pad, data = parse(f.read())
            music, sfx, pad, rest = list(music), list(sfx), list(pad), data[0xb4:0xd4]
        else:
            slots = [{'level': 0, 'seeds': 0, 'diff': 0, 'owned': b'', 'done': 0} for _ in range(4)]
            music, sfx, pad, rest = [0] * 4, [0] * 4, [0.0] * 4, b''
        for k, n in sets:
            slots[k] = {'level': n[0], 'seeds': n[1], 'diff': n[2], 'owned': b'', 'done': 0}
            if len(n) >= 5:
                music[k], sfx[k] = n[3], n[4]
        for k, b in owned:
            slots[k]['owned'] = b
        with open(path, 'wb') as f:
            f.write(build(slots, music, sfx, pad, rest))
    with open(path, 'rb') as f:
        data = f.read()
    ver, slots, music, sfx, pad, _ = parse(data)
    print('%s: %d bytes, version 0x%x%s' % (path, len(data), ver, '' if ver == VERSION else ' (obsolete)'))
    for k, s in enumerate(slots):
        free = s['level'] == 0 and s['diff'] == 0
        name = LEVELS[s['level']] if 0 <= s['level'] < len(LEVELS) else '?'
        print('  slot %d: %s  level %d %s, seeds %d, difficulty %d, music %d, sfx %d, pad %g, owned %s%s' % (
            k, 'free' if free else 'game', s['level'], name, s['seeds'], s['diff'], music[k], sfx[k], pad[k],
            s['owned'].hex(), ', done' if s['done'] else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
