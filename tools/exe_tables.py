#!/usr/bin/env python3
# exe_tables.py - the tables of Strawberry.exe an analysis starts from: the subsystem map (every import, grouped by
# DLL, with the game functions that call it), the GUIDs in the image (named from tools/comtables.py), the switch jump
# tables, the dispatch tables (call [reg*4 + T]) and the most-called functions.
# Ported from jjmhalew/WoodyRE tools/exe_tables.py (GPL-3.0-or-later): D3D9/DInput8/DSound/DirectShow GUIDs in place
# of Woody's DDraw7/D3D7 ones, the import map added, functions and tables from tools/exelib.py.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: exe_tables.py [--exe PATH] [imports | guids | switches | dispatch | called | all]   (default all)"""
import collections
import os
import re
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402
from comtables import GUIDS  # noqa: E402

SUBSYSTEM = {'d3d9': 'Direct3D 9', 'd3dx9_29': 'D3DX 9 (Feb 2006)', 'DINPUT8': 'DirectInput 8', 'DSOUND': 'DirectSound',
             'WINMM': 'WinMM mmio (WAV files)', 'ole32': 'COM (DirectShow videos)', 'comdlg32': 'common dialogs',
             'ADVAPI32': 'registry', 'USER32': 'window, messages, dialogs', 'KERNEL32': 'kernel'}
ORDINALS = {'DSOUND!ord11': 'DirectSoundCreate8'}


def imports(an):
    exe = an.exe
    by_dll = collections.defaultdict(list)
    for iat, name in exe.iat.items():
        by_dll[name.split('!')[0]].append((iat, name))
    callers = collections.defaultdict(set)
    for f in an.addrs:
        for c in an.F[f]['calls']:
            if c in exe.iat:
                callers[c].add(an.home(f))
    for t, iat in an.thunks.items():
        for f in an.callers.get(t, ()):
            callers[iat].add(an.home(f))
    print('=== imports by DLL: name -> game functions that call it (CRT callers left out)')
    for dll in sorted(by_dll, key=lambda d: (d in ('KERNEL32',), d)):
        rows = sorted(by_dll[dll], key=lambda x: x[1])
        print('\n%s (%s): %d imports' % (dll, SUBSYSTEM.get(dll, ''), len(rows)))
        for iat, name in rows:
            fs = sorted(f for f in callers[iat] if an.region(f) != 'crt' and f not in an.thunks)
            if not fs and dll == 'KERNEL32':
                continue                    # used by the runtime only
            fn = name.split('!')[1]
            print('  %-34s %s' % (ORDINALS.get(name, fn), ' '.join(
                an.name(f) if f in exelib.GAME_NAMES else '%x' % f for f in fs) or '(runtime only)'))


def guids(an):
    exe = an.exe
    print('=== GUIDs in .rdata/.data (by the SDK name)')
    for n in ('.rdata', '.data'):
        s, e = exe.sec[n]
        for va in range(s, e - 16, 4):
            if va - exe.img + 16 > len(exe.mem):
                break
            g = str(uuid.UUID(bytes_le=bytes(exe.bytes_at(va, 16))))
            if g in GUIDS:
                print('  %x  %s  %s' % (va, g, GUIDS[g]))


def switches(an):
    print('=== switch jump tables (jmp [reg*4 + T]), most cases first')
    rows = []
    for t, (e, at) in an.jt.items():
        bt = next((b for b, (be, bat) in an.bt.items() if bat == at), None)
        nkeys = an.bt[bt][0] - bt if bt else (e - t) // 4
        rows.append(((e - t) // 4, nkeys, at, t, bt))
    for n, k, at, t, bt in sorted(rows, reverse=True)[:40]:
        f = an.home(an.func_of(at))
        print('  jmp at %x in %x  table %x  %3d cases%s' % (at, f, t, n, '  byte table %x, %d keys' % (bt, k) if bt else ''))
    print('  total: %d tables (%d with a byte index table)' % (len(rows), len(an.bt)))


def dispatch(an):
    print('=== dispatch through a table of code pointers (call/jmp dword ptr [reg*4 + T] outside .text)')
    exe = an.exe
    for a, sz, mn, op in an._sweep(an.data):
        m = re.match(r'dword ptr \[e\w\w\*4 \+ 0x([0-9a-f]+)\]$', op)
        if mn in ('call', 'jmp') and m and not exe.in_text(int(m.group(1), 16)):
            t = int(m.group(1), 16)
            print('  %s at %x in %x  table %x (%s)' % (mn, a, an.home(an.func_of(a)), t, exe.section_of(t)))


def called(an):
    print('=== most-called functions (direct calls)')
    rows = sorted(((len(an.callers.get(f, ())), f) for f in an.addrs), reverse=True)[:40]
    for n, f in rows:
        print('  %4d  %x  %-8s %s' % (n, f, an.region(f), an.name(f)))


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    what = argv[0] if argv else 'all'
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    for name, fn in (('imports', imports), ('guids', guids), ('switches', switches), ('dispatch', dispatch),
                     ('called', called)):
        if what in (name, 'all'):
            fn(an)
            print()


if __name__ == '__main__':
    main()
