#!/usr/bin/env python3
# typemap.py - the SetTypeInstance type -> C++ class map of Strawberry.exe: for every type the level scripts pass to
# message 1200, the case of SetTypeInstance 0x404ea0 it reaches, the size it allocates, the constructor it calls and the
# vtable the object ends up with (tools/classmap.py's out/classes.json names the classes).
# New for Strawberry; WoodyRE's classmap.py walked Woody's equivalent table (0x403502) by hand.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/typemap.py [--exe PATH] [--data game/StrawData] [--all N]
  Walks the compare/switch chain of SetTypeInstance from 0x404feb with eax = type (cmp/jcc, jump tables, byte index
  tables, add/sub/dec/inc), then the case: the push before operator new (size), the first call after it (constructor),
  the last vtable stored into the new object. --all N: every type 0..N-1, not only the ones the scripts use.
"""
import argparse
import os
import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402
from ekodisasm import Code, code_paths  # noqa: E402

DISPATCH = 0x404feb          # mov eax, [edi + 0xc] (the type) ... the chain starts here
NEW = 0x49e2b2               # operator new
ENDS = (0x4061b4, 0x4061b6, 0x406223)   # the shared epilogue of SetTypeInstance


def script_types(data):
    """type -> number of 1200 messages with it, over all levels (PUSH 1200, PUSH inst, PUSH type, SEND 3)."""
    out = Counter()
    for p in code_paths(data):
        c = Code(p)
        bounds = c.object_bounds()
        for start in sorted(bounds):
            ins = list(c.decode(start, bounds[start]))
            for i, (pc, op, name, args) in enumerate(ins):
                if name in ('SEND', 'SENDNOW') and args[0] == 3 and i >= 3:
                    a, t = ins[i - 3], ins[i - 1]
                    if a[2] == 'PUSH' and a[3][0] == 1200 and t[2] == 'PUSH':
                        out[t[3][0]] += 1
    return out


def parse_op(op):
    return [s.strip() for s in op.split(',')]


def walk(exe, t, limit=64):
    """Follow the dispatch chain with eax = t; returns the address of the case block."""
    regs = {'eax': t}
    flags = None
    va = DISPATCH
    for _ in range(limit):
        i = exe.disasm(va, 16)[0]
        mn, ops = i.mnemonic, parse_op(i.op_str)
        nxt = i.address + i.size
        if mn == 'mov' and ops[0] == 'eax' and ops[1] == 'dword ptr [edi + 0xc]':
            regs['eax'] = t
        elif mn == 'mov' and ops[0] == 'byte ptr [esp + 0x2c]':
            pass
        elif mn == 'cmp' and ops[0] in regs and re.match(r'(0x[0-9a-f]+|\d+)$', ops[1]):
            flags = (regs[ops[0]], int(ops[1], 0))
        elif mn in ('add', 'sub') and ops[0] in regs and re.match(r'-?(0x[0-9a-f]+|\d+)$', ops[1]):
            v = int(ops[1], 0)
            regs[ops[0]] = (regs[ops[0]] + (v if mn == 'add' else -v)) & 0xffffffff
        elif mn in ('dec', 'inc') and ops[0] in regs:
            regs[ops[0]] = (regs[ops[0]] + (1 if mn == 'inc' else -1)) & 0xffffffff
        elif mn == 'lea' and ops[0] in ('eax', 'ecx', 'edx'):
            m = re.match(r'\[(e\w\w) ([+-]) (0x[0-9a-f]+|\d+)\]$', ops[1])
            if not m or m.group(1) not in regs:
                return va
            v = int(m.group(3), 0)
            regs[ops[0]] = (regs[m.group(1)] + (v if m.group(2) == '+' else -v)) & 0xffffffff
        elif mn == 'xor' and ops[0] == ops[1]:
            regs[ops[0]] = 0
        elif mn in ('mov', 'movzx'):
            m = re.match(r'byte ptr \[(e\w\w) \+ 0x([0-9a-f]+)\]$', ops[1])
            if not m or m.group(1) not in regs:
                return va
            regs[ops[0].replace('cl', 'ecx').replace('dl', 'edx').replace('al', 'eax')] = \
                exe.u8(int(m.group(2), 16) + regs[m.group(1)])
        elif mn.startswith('j'):
            if mn == 'jmp':
                m = re.match(r'dword ptr \[(e\w\w)\*4 \+ 0x([0-9a-f]+)\]$', ops[0])
                if m:
                    va = exe.u32(int(m.group(2), 16) + 4 * regs[m.group(1)])
                    continue
                va = int(ops[0], 16)
                continue
            a, b = flags
            sa = a - (1 << 32) if a >= 1 << 31 else a
            sb = b - (1 << 32) if b >= 1 << 31 else b
            take = {'je': a == b, 'jne': a != b, 'jg': sa > sb, 'jge': sa >= sb, 'jl': sa < sb, 'jle': sa <= sb,
                    'ja': a > b, 'jae': a >= b, 'jb': a < b, 'jbe': a <= b}.get(mn)
            if take is None:
                return va
            va = int(ops[0], 16) if take else nxt
            continue
        else:
            return va
        va = nxt
    return va


def case_info(exe, va, vtables, limit=120):
    """size, constructor, vtables stored in the case block starting at va (follows plain jmps)."""
    size = ctor = None
    last_push = None
    stored = []
    after_new = False
    hops = 0
    for _ in range(limit):
        if va in ENDS:
            break
        i = exe.disasm(va, 16)[0]
        mn, op = i.mnemonic, i.op_str
        nxt = i.address + i.size
        if mn == 'push':
            last_push = op
        elif mn == 'call':
            tgt = int(op, 16) if re.match(r'0x[0-9a-f]+$', op) else None
            if tgt == NEW:
                size = int(last_push, 0) if last_push and re.match(r'(0x[0-9a-f]+|\d+)$', last_push) else None
                after_new = True
            elif tgt and after_new and ctor is None:
                ctor = tgt
        elif mn == 'mov':
            m = re.match(r'dword ptr \[e\w\w\], 0x([0-9a-f]+)$', op)
            if m and int(m.group(1), 16) in vtables:
                stored.append(int(m.group(1), 16))
        elif mn == 'jmp' and re.match(r'0x[0-9a-f]+$', op):
            hops += 1
            if hops > 3:
                break
            va = int(op, 16)
            continue
        elif mn in ('ret',):
            break
        va = nxt
    return size, ctor, stored


def ctor_vtable(exe, an, ctor, vtables):
    """The last vtable a constructor stores (the most derived one)."""
    if ctor is None or ctor not in an.F:
        return None
    last = None
    for i in an.instructions(ctor):
        m = re.match(r'dword ptr \[e\w\w\], 0x([0-9a-f]+)$', i.op_str)
        if i.mnemonic == 'mov' and m and int(m.group(1), 16) in vtables:
            last = int(m.group(1), 16)
    return last


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe')
    ap.add_argument('--data', default=os.path.join(os.path.dirname(here), 'game', 'StrawData'))
    ap.add_argument('--all', type=int, default=0)
    a = ap.parse_args()
    exe = exelib.Exe(a.exe)
    an = exelib.Analysis.load(exe)
    classes_path = os.path.join(exelib.OUT, 'classes.json')
    if not os.path.isfile(classes_path):
        sys.exit('out/classes.json missing: run tools/classmap.py first')
    classes = {int(k, 16): v for k, v in __import__('json').load(open(classes_path, encoding='utf-8')).items()}
    vtables = set(classes)
    used = script_types(a.data)
    types = sorted(set(used) | set(range(a.all)))
    by_case = defaultdict(list)
    rows = []
    for t in types:
        case = walk(exe, t)
        size, ctor, stored = case_info(exe, case, vtables)
        vt = stored[-1] if stored else ctor_vtable(exe, an, ctor, vtables)
        rows.append((t, case, size, ctor, vt))
        by_case[case].append(t)
    print('%-5s %6s  %-9s %-6s %-9s %-9s %-7s %s' % ('type', 'uses', 'case', 'size', 'ctor', 'vtable', 'slots', 'name'))
    for t, case, size, ctor, vt in rows:
        c = classes.get(vt, {})
        print('%-5d %6d  %08x  %-6s %-9s %-9s %-7s %s' % (
            t, used.get(t, 0), case, ('0x%x' % size) if size else '-', ('%x' % ctor) if ctor else '(inline)',
            ('%x' % vt) if vt else '-', len(c.get('slots', [])) or '-', c.get('name') or ''))
    print('\n%d types used by the scripts (%d messages 1200), %d distinct cases, %d distinct vtables'
          % (len(used), sum(used.values()), len(by_case), len({r[4] for r in rows if r[4]})))


if __name__ == '__main__':
    main()
