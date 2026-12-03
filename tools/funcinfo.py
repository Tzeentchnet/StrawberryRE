#!/usr/bin/env python3
# funcinfo.py - what is known about the function holding an address: kind, region, size, callers (and their
# functions), callees (named), the code pointers to it (vtable slots), imports, strings and COM calls.
# Ported from jjmhalew/WoodyRE tools/funcinfo.py (GPL-3.0-or-later); reads tools/exelib.py's analysis instead of
# parsing disasm_full.txt.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: funcinfo.py [--exe PATH] [--com] ADDR [ADDR...]   (hex; --com also lists the COM calls, via comcalls.py)"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    com = '--com' in argv
    argv = [a for a in argv if a != '--com']
    if not argv:
        print(__doc__)
        return
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    exe = an.exe
    calls = {}
    if com:
        import comcalls
        calls = comcalls.Tracker(an).run().calls
    for arg in argv:
        a = int(arg, 16)
        f = an.func_of(a)
        if f is None:
            print('%x: not in .text' % a)
            continue
        F = an.F[f]
        home = an.home(f)
        print('=== %08x is in function %08x (%s) [%s, %s, %d instructions, ends %08x]' %
              (a, f, an.name(f), F['kind'], an.region(f), F['n'], F['end']))
        if home != f:
            print('  funclet of %08x (%s)' % (home, an.name(home)))
        cs = sorted(an.callers.get(f, ()))
        print('  callers (%d): %s' % (len(cs), ' '.join('%x' % c for c in cs[:24])))
        if F['ptr']:
            print('  pointed to from: %s' % ' '.join('%x(%s)' % (p, exe.section_of(p)) for p in F['ptr']))
        print('  calls: %s' % ' '.join(an.name(c) if c in exelib.CRT_NAMES or c in exe.iat or c in an.thunks
                                       else '%x' % c for c in F['calls'][:40]))
        strs = []
        for i in an.instructions(f):
            for n in exe.note(i.op_str):
                if n not in strs and not n.startswith(tuple(d + '!' for d in ('KERNEL32', 'USER32'))):
                    strs.append(n)
        for s in strs[:30]:
            print('    ' + s)
        for s, (ff, i, m, args) in sorted(calls.items()):
            if ff == f and i != 'api':
                print('    %x %s::%s' % (s, i, m))


if __name__ == '__main__':
    main()
