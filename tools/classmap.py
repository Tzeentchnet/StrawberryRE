#!/usr/bin/env python3
# classmap.py - the C++ classes of Strawberry.exe from their vtables (MSVC 6, no RTTI): every vtable in .rdata, its
# slots, the constructors and destructors that install it, its base class, and a name guessed from the strings its
# methods use ("CCactusPCShaders::SetShader() ...", "CCactusInterpolator : ..."). Writes out/classes.json (addresses
# only) for scripts that need the class list.
# Replaces jjmhalew/WoodyRE tools/classmap.py (GPL-3.0-or-later), which walked Woody's SetTypeInstance switch to the
# instance classes' message handlers. Strawberry's equivalent of that belongs to the message routing (ROADMAP Phase 3);
# this is the class/vtable map that the naming in Phase 2 needs first.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: classmap.py [--exe PATH] [--quiet] [VTABLE...]
  prints every vtable (or the given ones, hex) with ctor/dtor/base/name and its slots; always writes out/classes.json"""
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402

NAME_RE = re.compile(r"\b(C+Cactus[A-Za-z0-9_]+)")   # CCactusPCShaders, CCCactusCameraMotion_Cinematic, ...


def find_vtables(an):
    exe = an.exe
    s, e = exe.sec['.rdata']
    funcs = set(an.F)
    # addresses in .rdata written into objects by code: mov dword ptr [reg(+off)], imm
    installs = collections.defaultdict(set)     # vtable -> functions that install it
    for a, sz, mn, op in an._sweep(an.data):
        if mn != 'mov':
            continue
        m = re.match(r'dword ptr \[e\w\w(?: \+ 0x([0-9a-f]+))?\], 0x([0-9a-f]+)$', op)
        if m:
            v = int(m.group(2), 16)
            if s <= v < e and exe.u32(v) in funcs:
                installs[v].add((an.home(an.func_of(a)), int(m.group(1) or '0', 16)))
    starts = sorted(installs)
    vt = {}
    for k, v in enumerate(starts):
        nxt = starts[k + 1] if k + 1 < len(starts) else e
        slots = []
        p = v
        while p < nxt and exe.u32(p) in funcs and an.region(exe.u32(p)) != 'eh':
            slots.append(exe.u32(p))
            p += 4
        vt[v] = dict(slots=slots, installers=sorted(installs[v]))
    return vt


def is_deleting_dtor(an, f):
    """MSVC scalar/vector deleting destructor: tests bit 0 of its argument and calls operator delete, ret 4"""
    ins = an.instructions(f)[:40]
    t = any(i.mnemonic == 'test' and re.search(r'byte ptr \[esp \+ 0x[0-9a-f]+\], 1$|^\w+, 1$', i.op_str) for i in ins)
    d = any(i.mnemonic == 'call' and i.op_str == '0x49e2a7' for i in ins)
    r = any(i.mnemonic == 'ret' and i.op_str == '4' for i in ins)
    return t and d and r


def guess_name(an, funcs):
    exe = an.exe
    c = collections.Counter()
    srcs = collections.Counter()
    for f in funcs:
        for i in an.instructions(f):
            for n in exe.note(i.op_str):
                if not n.startswith(("'", '"')):
                    continue
                for m in NAME_RE.finditer(n):
                    c[m.group(1)] += 1
                for m in re.finditer(r'\\(\w+)\.cpp', n):
                    srcs[m.group(1)] += 1
    if c:
        return c.most_common(1)[0][0]
    if srcs:
        return srcs.most_common(1)[0][0] + '?'
    return None


def build(an):
    vt = find_vtables(an)
    by_func = collections.defaultdict(list)     # function -> vtables it installs (in code order)
    for v, d in vt.items():
        for f, off in d['installers']:
            if off == 0:
                by_func[f].append(v)
    for v, d in vt.items():
        ctors, dtors = [], []
        for f, off in d['installers']:
            if off:
                continue
            # a ctor installs v and returns this; a dtor body installs v then calls the base dtor. Deleting dtors are slots.
            if f in d['slots']:
                dtors.append(f)
            elif any(is_deleting_dtor(an, s) and f in an.F[s]['calls'] for s in d['slots']):
                dtors.append(f)
            else:
                ctors.append(f)
        d['ctors'], d['dtors'] = ctors, dtors
        d['deleting_dtor'] = [k for k, s in enumerate(d['slots']) if is_deleting_dtor(an, s)]
    # base: a ctor of v calls a ctor of b (before installing v); also share of the first slots
    ctor_of = {}
    for v, d in vt.items():
        for c in d['ctors']:
            ctor_of.setdefault(c, v)
    for v, d in vt.items():
        bases = collections.Counter()
        for c in d['ctors']:
            for callee in an.F[c]['calls']:
                if callee in ctor_of and ctor_of[callee] != v:
                    bases[ctor_of[callee]] += 1
            for other in by_func.get(c, []):
                if other != v:
                    bases[other] += 1
        d['base'] = bases.most_common(1)[0][0] if bases else None
    for v, d in vt.items():
        own = [s for s in d['slots'] if not d['base'] or s not in vt.get(d['base'], {}).get('slots', [])]
        d['name'] = guess_name(an, set(own) | set(d['ctors']))
    return vt


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    quiet = '--quiet' in argv
    want = {int(a, 16) for a in argv if not a.startswith('--')}
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    vt = build(an)
    fn = os.path.join(exelib.OUT, 'classes.json')
    json.dump({'%x' % v: dict(name=d['name'], base='%x' % d['base'] if d['base'] else None,
                              slots=['%x' % s for s in d['slots']], ctors=['%x' % c for c in d['ctors']],
                              dtors=['%x' % c for c in d['dtors']], deleting_dtor=d['deleting_dtor'])
               for v, d in sorted(vt.items())}, open(fn, 'w', encoding='utf-8'), indent=1)
    named = sum(1 for d in vt.values() if d['name'])
    print('%d vtables (%d with a name guess, %d with a base), %d slots -> %s' %
          (len(vt), named, sum(1 for d in vt.values() if d['base']), sum(len(d['slots']) for d in vt.values()), fn))
    if quiet:
        return
    for v, d in sorted(vt.items()):
        if want and v not in want:
            continue
        print('\nvtable %x  %s  %d slots  base %s  ctor %s  dtor %s  deleting dtor slot %s' %
              (v, d['name'] or '?', len(d['slots']), '%x' % d['base'] if d['base'] else '-',
               ' '.join('%x' % c for c in d['ctors']) or '-', ' '.join('%x' % c for c in d['dtors']) or '-',
               ','.join(map(str, d['deleting_dtor'])) or '-'))
        if want:
            base_slots = vt.get(d['base'], {}).get('slots', []) if d['base'] else []
            for k, s in enumerate(d['slots']):
                tag = 'inherited' if k < len(base_slots) and base_slots[k] == s else ('override' if k < len(base_slots) else 'new')
                strs = [n for i in an.instructions(s) for n in an.exe.note(i.op_str) if n.startswith("'")][:2]
                print('  [%2d] +0x%02x %x  %-9s %4d instr  %s' % (k, 4 * k, s, tag, an.F[s]['n'], ' | '.join(strs)[:90]))


if __name__ == '__main__':
    main()
