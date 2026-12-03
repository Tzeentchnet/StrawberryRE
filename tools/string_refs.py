#!/usr/bin/env python3
# string_refs.py - find strings in Strawberry.exe and the instructions that reference them, with the function each
# reference is in. Ported from jjmhalew/WoodyRE tools/string_refs.py (GPL-3.0-or-later): it now finds every string
# that contains the needle (not only the first byte match), and every instruction whose operand is the string's address.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: string_refs.py [--exe PATH] [-i] NEEDLE [NEEDLE...]    (-i: ignore case)"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402


def strings(exe, minlen=4):
    """(va, text) of every NUL-terminated string outside .text"""
    out = []
    for n, (s, e) in exe.sec.items():
        if n == '.text':
            continue
        raw = exe.mem[s - exe.img:e - exe.img]
        for m in re.finditer(rb'[\x20-\x7e\r\n\t][\x20-\x7e\r\n\t\xa0-\xff]{%d,}\x00' % (minlen - 1), raw):
            out.append((s + m.start(), m.group(0)[:-1].decode('latin1')))
    return out


def refs_index(an):
    """immediate operand value -> [instruction addresses]"""
    import collections
    idx = collections.defaultdict(list)
    for a, sz, mn, op in an._sweep(an.data):
        for m in re.findall(r'0x([0-9a-f]{6,8})', op):
            idx[int(m, 16)].append((a, mn + ' ' + op))
    return idx


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    icase = '-i' in argv
    needles = [a for a in argv if a != '-i']
    if not needles:
        print(__doc__)
        return
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    exe = an.exe
    idx = refs_index(an)
    allstr = strings(exe)
    for nd in needles:
        hits = [(va, s) for va, s in allstr if (nd.lower() in s.lower() if icase else nd in s)]
        if not hits:
            print('not found: %r' % nd)
        for va, s in hits:
            # a reference can point into the string (a suffix), so look at every address of it
            rs = [(a, t, va + o) for o in range(len(s)) for a, t in idx.get(va + o, ())]
            print('string %r at %x (%s), %d refs' % (s[:100], va, exe.section_of(va), len(rs)))
            for a, t, tgt in rs:
                f = an.home(an.func_of(a)) or 0
                print('  ref @%08x in %08x (%s)%s  %s' % (a, f, an.name(f),
                                                        '' if tgt == va else ' +%d' % (tgt - va), t))


if __name__ == '__main__':
    main()
