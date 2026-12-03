#!/usr/bin/env python3
# disasm.py - annotated disassembly of Strawberry.exe, whole or one address range.
# Ported from jjmhalew/WoodyRE tools/disasm.py (GPL-3.0-or-later). Function boundaries now come from tools/exelib.py
# (call targets, code pointers, immediates, padding; switch tables shown as data, EH funclets tagged with their parent)
# rather than from "after ret + padding" alone. The marker line keeps WoodyRE's format, so its scripts that read
# disasm_full.txt still work.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: disasm.py [--exe PATH] [START END] [-o FILE]
  no range: the whole .text into out/disasm_full.txt (it holds code of the original, so out/ stays git-ignored)
  START END (hex): that range to stdout (from the start of the function holding START), or to FILE with -o

Each function starts with
  ; ===== function 0041a4e0 ===== call | 2 callers | game | sub_41a4e0
(kind = entry/call/ptr/imm/pad/thunk/ehstub/unwind; region = game/crt/eh). Jump targets get loc_ labels, switch
tables .dd lines with their case labels, byte index tables .db lines. Operands that point at an import, a string or a
named CRT function are annotated after ';', and so are the COM calls tools/comcalls.py resolves."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402


def write(an, lo, hi, out, com=None):
    exe = an.exe
    com = com or {}
    targets = set()
    n = 0
    funcs = [a for a in an.addrs if lo <= a < hi]
    # the instructions of the range, skipping data
    chunks = []
    pos = lo
    for s, e in an.data + [(hi, hi)]:
        if e <= pos:
            continue
        if s >= hi:
            s = hi
        if s > pos:
            chunks.append(('code', pos, s))
        if s < hi:
            chunks.append(('data', s, min(e, hi)))
        pos = max(pos, e)
        if pos >= hi:
            break
    ins = []
    for kind, s, e in chunks:
        if kind == 'code':
            ins += [('i', i) for i in exe.disasm(s, e - s)]
        else:
            ins.append(('d', (s, e)))
    for k, i in ins:
        if k == 'i' and (i.mnemonic.startswith('j') or i.mnemonic == 'call'):
            m = re.match(r'0x([0-9a-f]+)$', i.op_str)
            if m:
                targets.add(int(m.group(1), 16))
    for t, (e, _) in an.jt.items():
        if lo <= t < hi:
            for p in range(t, e, 4):
                targets.add(exe.u32(p))
    fset = set(funcs)
    for k, x in ins:
        if k == 'd':
            s, e = x
            if s in an.jt:
                for p in range(s, e, 4):
                    out.write('%08x  .dd     0x%x  ; case %d\n' % (p, exe.u32(p), (p - s) // 4))
            elif s in an.bt:
                b = exe.bytes_at(s, e - s)
                for p in range(0, len(b), 16):
                    out.write('%08x  .db     %s\n' % (s + p, ', '.join(str(v) for v in b[p:p + 16])))
            else:
                for p in range(s, e, 16):
                    out.write('%08x  .dd     %s\n' % (p, ', '.join('0x%x' % exe.u32(q) for q in range(p, min(p + 16, e), 4))))
            continue
        i = x
        a = i.address
        if a in fset:
            f = an.F[a]
            extra = ''
            if 'parent' in f:
                extra = ' | of %x' % f['parent']
            out.write('\n; ===== function %08x ===== %s | %d callers | %s | %s%s\n'
                      % (a, f['kind'], len(an.callers.get(a, ())), an.region(a), an.name(a), extra))
        if a in targets and a not in fset:
            out.write('loc_%08x:\n' % a)
        notes = exe.note(i.op_str)
        for m in re.findall(r'0x([0-9a-f]{6,8})', i.op_str):
            v = int(m, 16)
            if v in exelib.CRT_NAMES or v in an.thunks:
                notes.append(an.name(v))
        if a in com and com[a][1] != 'api':
            notes.append('%s::%s' % (com[a][1], com[a][2]))
        out.write('%08x  %-7s %s%s\n' % (a, i.mnemonic, i.op_str, ('  ; ' + ' '.join(notes)) if notes else ''))
        n += 1
    return n


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    outfn = None
    if '-o' in argv:
        k = argv.index('-o'); outfn = argv[k + 1]; del argv[k:k + 2]
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    if len(argv) >= 2:
        lo, hi = int(argv[0], 16), int(argv[1], 16)
        lo = an.func_of(lo) or lo           # start on an instruction boundary: the enclosing function
    elif not argv:
        lo, hi = an.exe.tstart, an.exe.tend
        outfn = outfn or os.path.join(exelib.OUT, 'disasm_full.txt')
    else:
        print(__doc__)
        return
    out = open(outfn, 'w', encoding='utf-8', newline='\n') if outfn else sys.stdout
    import comcalls
    n = write(an, lo, hi, out, comcalls.Tracker(an).run().calls)
    if outfn:
        out.close()
        print('written', outfn, n, 'instructions,', sum(1 for a in an.addrs if lo <= a < hi), 'functions')


if __name__ == '__main__':
    main()
