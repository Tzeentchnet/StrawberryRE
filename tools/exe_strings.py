#!/usr/bin/env python3
# exe_strings.py - the strings of Strawberry.exe that matter for the analysis (paths, file formats, engine classes,
# errors, debug output), with how often code references each and from which functions.
# Ported from jjmhalew/WoodyRE tools/exe_strings.py (GPL-3.0-or-later): Strawberry's keyword list, reference counts,
# and the CRT's own strings left out.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: exe_strings.py [--exe PATH] [--all] [--unref] [--grep REGEX]
  default: strings matching the keyword list; --all: every string of 5+ characters; --unref: also those no code
  references (by default only referenced strings are listed); --grep: only those matching REGEX (case-insensitive)"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402
from string_refs import strings, refs_index  # noqa: E402

KW = ['.gel', '.ins', '.lit', '.col', '.vis', '.rck', '.mat', '.hsm', '.mb2', '.std', '.sts', '.ani', '.avi', '.wav',
      '.vsh', '.cfg', '.sav', '.bin', '.cpp', '.h', 'code', 'common', 'StrawData', 'Music', 'Voices', 'Videos',
      'Shaders', 'Cactus', 'CCactus', 'Eko', 'EKO', 'D3D', 'Direct', 'Device', 'shader', 'Shader', 'vertex', 'Vertex',
      'error', 'Error', 'Erreur', 'erreur', 'Warning', 'Conflit', 'version', 'Version', 'level', 'Level', 'Mocap',
      'Camera', 'camera', 'Cinematic', 'script', 'Script', 'message', 'Message', 'Save', 'save', 'Load', 'load',
      'Software', '%s', '%d', '%f', 'Strawberry', 'Garfield', 'Gift', 'NOTAPVS', 'Fx', 'FX', 'Sound', 'sound',
      'Max ', 'Too many', 'Unable', 'Impossible', 'manque', 'introuvable']


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    grep = None
    if '--grep' in argv:
        k = argv.index('--grep'); grep = re.compile(argv[k + 1], re.I); del argv[k:k + 2]
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    exe = an.exe
    idx = refs_index(an)
    allstr = strings(exe, 5)
    rows = []
    for va, s in allstr:
        refs = [a for o in range(len(s)) for a, _ in idx.get(va + o, ())]
        funcs = sorted({an.home(an.func_of(a)) for a in refs} - {None})
        if funcs and all(an.region(f) == 'crt' for f in funcs):
            continue                        # the runtime's own messages
        if not refs and '--unref' not in argv:
            continue
        if grep:
            if not grep.search(s):
                continue
        elif '--all' not in argv and not any(k in s for k in KW):
            continue
        rows.append((va, s, len(refs), funcs))
    print('%d strings' % len(rows))
    for va, s, n, funcs in rows:
        print('%x %3d  %-70r %s' % (va, n, s[:120], ' '.join('%x' % f for f in funcs[:4])))


if __name__ == '__main__':
    main()
