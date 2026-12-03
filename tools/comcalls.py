#!/usr/bin/env python3
# comcalls.py - name the COM method calls of Strawberry.exe (call dword ptr [vtbl + off]) statically: D3D9, D3DX font,
# DirectInput8, DirectSound and DirectShow. Also lists the constant arguments of the D3D9 state calls
# (SetRenderState / SetTextureStageState / SetSamplerState / SetTransform / DrawPrimitive ...), the raw material for the
# closed pipeline list of the recomp's renderer (ROADMAP Phase 5).
#
# How: a light forward pass over each function's instructions tracks what the registers hold: an object of a known
# class (the renderer singleton [0x4ec378], or a class learned below), an interface pointer, its vtable, an address
# of a field, or a constant. Interface pointers are learned from the creation calls' out-parameters (Direct3DCreate9,
# IDirect3D9::CreateDevice, D3DXCreateFontA, DirectInput8Create, IDirectInput8::CreateDevice, DirectSoundCreate8,
# CreateSoundBuffer, CoCreateInstance, QueryInterface with a known IID) and from stores into globals and fields; a
# function called with a typed ecx gets that type as its this. Passes repeat until nothing new is learned.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: comcalls.py [--exe PATH] [--summary | --states | --func ADDR... | --iface NAME | --sites METHOD]
  (default --summary)  every interface: methods called, with call-site counts; then what is still unresolved
  --states             D3D9 render / texture-stage / sampler states and transforms set with constant arguments
  --func ADDR          the COM calls inside the function(s) holding ADDR
  --iface NAME         the call sites of every method of one interface (e.g. IDirect3DDevice9)
  --sites METHOD       the call sites of one method (e.g. SetVertexShaderConstantF)
  --json FILE          write everything as JSON (addresses only)"""
import collections
import json
import os
import re
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exelib  # noqa: E402
from comtables import (METHODS, GUIDS, IID_IFACE, D3DRS, D3DTSS, D3DSAMP, D3DPT, D3DTS, fmt_value, fvf)  # noqa: E402

# what is known before any pass: the renderer singleton and its interface fields (docs/ANALYSE.md §6)
SEED_GLOBALS = {0x4ec378: ('obj', 'Renderer')}
SEED_FIELDS = {('Renderer', 0x18): ('if', 'IDirect3D9'), ('Renderer', 0x1c): ('if', 'IDirect3DDevice9')}

# out-parameters of creation calls: import -> (arg index, interface or 'riid:<k>' = by the IID in argument k)
API_OUT = {
    'd3d9!Direct3DCreate9': ('ret', 'IDirect3D9'),
    'DINPUT8!DirectInput8Create': (3, 'IDirectInput8A'),
    'DSOUND!ord11': (1, 'IDirectSound8'),                       # DirectSoundCreate8
    'd3dx9_29!D3DXCreateFontA': (11, 'ID3DXFont'),
    'ole32!CoCreateInstance': (4, 'riid:3'),
}
METHOD_OUT = {
    ('IDirect3D9', 'CreateDevice'): (5, 'IDirect3DDevice9'),
    ('IDirectInput8A', 'CreateDevice'): (1, 'IDirectInputDevice8A'),
    ('IDirectSound8', 'CreateSoundBuffer'): (1, 'IDirectSoundBuffer'),
    ('IDirectSound8', 'DuplicateSoundBuffer'): (1, 'IDirectSoundBuffer'),
}
REGS = ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp')
SAVED = ('ebx', 'esi', 'edi', 'ebp')
MEM = re.compile(r'dword ptr \[(e\w\w)(?: \+ 0x([0-9a-f]+))?\]$')


class Tracker:
    def __init__(self, an):
        self.an = an
        self.exe = an.exe
        self.globals = dict(SEED_GLOBALS)
        self.fields = dict(SEED_FIELDS)
        self.this = {}                      # function -> type of ecx at entry (seeded calls)
        self.rets = {}                      # function -> what it returns in eax (an object or an interface)
        self.uf = {}                        # union-find over classes: a function (its this) or a class name
        self.uses_ecx = {f: self._uses_ecx(f) for f in an.addrs if an.region(f) == 'game'}
        self.guid_at = self._guids()
        self.calls = {}                     # call site -> (function, iface, method, args)
        self.unresolved = collections.Counter()

    def _guids(self):
        out = {}
        exe = self.exe
        for n in ('.rdata', '.data'):
            s, e = exe.sec[n]
            for va in range(s, e - 16, 4):
                if va - exe.img + 16 > len(exe.mem):
                    break
                g = str(uuid.UUID(bytes_le=bytes(exe.bytes_at(va, 16))))
                if g in GUIDS:
                    out[va] = GUIDS[g]
        return out

    def _uses_ecx(self, f):
        """True when f reads ecx before writing it (a __thiscall method)."""
        for i in self.an.instructions(f)[:40]:
            ops = i.op_str.split(', ')
            if i.mnemonic in ('call', 'ret', 'jmp') or i.mnemonic.startswith('j'):
                return False
            reads = [o for o in (ops[1:] if i.mnemonic in ('mov', 'lea', 'movzx', 'movsx') else ops) if 'ecx' in o]
            if reads or (i.mnemonic not in ('mov', 'lea', 'movzx', 'movsx') and 'ecx' in i.op_str) or                     (ops[0] != 'ecx' and 'ecx' in ops[0]):
                return True
            if ops[0] == 'ecx':
                return False
        return False

    def find(self, k):
        while self.uf.get(k, k) != k:
            self.uf[k] = self.uf.get(self.uf[k], self.uf[k])
            k = self.uf[k]
        return k

    def union(self, a, b):
        a, b = self.find(a), self.find(b)
        if a == b:
            return False
        if isinstance(b, str) and not isinstance(a, str):
            a, b = b, a
        if isinstance(a, str) and isinstance(b, str):
            return False                    # two named classes: never merge
        self.uf[b] = a
        # move the fields of b to a
        for (c, off), v in list(self.fields.items()):
            if c == b:
                del self.fields[(c, off)]
                self.fields.setdefault((a, off), v)
        return True

    def cls(self, v):
        return ('obj', self.find(v[1])) if v and v[0] == 'obj' else v

    def learn(self, key, val, table):
        if val is None or val[0] not in ('if', 'obj') or table.get(key) == val:
            return False
        if key in table and table[key] != val:
            return False                    # conflicting: keep the first
        table[key] = val
        return True

    def run_func(self, f):
        an = self.an
        st = {}
        if self.uses_ecx.get(f):
            st['ecx'] = ('obj', self.find(f))
        pushes = []
        new = False
        labels = set()
        ins = an.instructions(f)
        for i in ins:
            if i.mnemonic.startswith('j') and i.op_str.startswith('0x'):
                labels.add(int(i.op_str, 16))
        pending = collections.defaultdict(list)    # label -> states arriving by forward jumps
        dead = False                                # the previous instruction does not fall through
        for i in ins:
            mn, op = i.mnemonic, i.op_str
            if i.address in labels:         # a join: merge what arrives (null-or-object keeps the object)
                srcs = pending.pop(i.address, []) + ([] if dead else [st])
                st = self.merge(srcs) if srcs else {r: v for r, v in st.items() if r in SAVED}
            dead = False
            if mn.startswith('j') and op.startswith('0x'):
                t = int(op, 16)
                if t > i.address:
                    pending[t].append(dict(st))
                dead = mn == 'jmp'
            elif mn in ('ret', 'jmp'):
                dead = True
            ops = op.split(', ')
            dst = ops[0] if ops else ''
            if mn == 'push':
                pushes.append(self.val(st, op))
                continue
            if mn == 'call':
                args = list(reversed(pushes))
                self.on_call(f, i, st, args)
                for r in ('eax', 'ecx', 'edx'):
                    st.pop(r, None)
                ret = self._ret.get(i.address)
                if not ret and op.startswith('0x'):
                    ret = self.rets.get(int(op, 16))
                if ret:
                    st['eax'] = self.cls(ret)
                pushes = []
                continue
            if mn == 'ret':
                v = st.get('eax')
                if v and v[0] in ('obj', 'if') and f not in self.rets:
                    self.rets[f] = v
                    new = True
            if mn in ('ret', 'jmp'):
                pushes = []
            if mn == 'mov' and len(ops) == 2:
                if dst in REGS:
                    st[dst] = self.load(st, ops[1])
                    if st[dst] is None:
                        del st[dst]
                else:
                    v = st.get(ops[1]) if ops[1] in REGS else None
                    m = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', dst)
                    if m and v:
                        g = int(m.group(1), 16)
                        if v[0] == 'obj' and self.globals.get(g, (None,))[0] == 'obj':
                            new |= self.union(self.globals[g][1], v[1])
                        else:
                            new |= self.learn(g, v, self.globals)
                    m = MEM.match(dst)
                    if m and v and st.get(m.group(1), (None,))[0] == 'obj':
                        new |= self.learn((self.find(st[m.group(1)][1]), int(m.group(2) or '0', 16)), v, self.fields)
                continue
            if mn == 'lea' and dst in REGS:
                m = re.match(r'\[(e\w\w)(?: \+ 0x([0-9a-f]+))?\]$', ops[1])
                if m and st.get(m.group(1), (None,))[0] == 'obj':
                    st[dst] = ('addr', st[m.group(1)][1], int(m.group(2) or '0', 16))
                else:
                    st.pop(dst, None)
                continue
            if mn == 'xor' and len(ops) == 2 and ops[0] == ops[1] and dst in REGS:
                st[dst] = ('const', 0)
                continue
            if dst in REGS and mn not in ('cmp', 'test'):
                st.pop(dst, None)
        return new

    _ret = {}

    @staticmethod
    def merge(states):
        out = {}
        for r in set().union(*states):
            vals = [x.get(r) for x in states]
            real = {v for v in vals if v is not None and v != ('const', 0)}
            if len(real) == 1 and all(v is not None for v in vals):
                out[r] = real.pop()
            elif len(real) == 1 and next(iter(real))[0] in ('obj', 'if'):
                out[r] = next(iter(real))
        return out

    def val(self, st, op):
        if op in REGS:
            return st.get(op)
        if re.match(r'0x[0-9a-f]+$|\d+$', op):
            v = int(op, 0)
            return ('const', v)
        m = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', op)
        if m:
            g = int(m.group(1), 16)
            return self.globals.get(g) or ('mem', g)
        return None

    def load(self, st, src):
        if src in REGS:
            return st.get(src)
        if re.match(r'0x[0-9a-f]+$|\d+$', src):
            return ('const', int(src, 0))
        m = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', src)
        if m:
            return self.globals.get(int(m.group(1), 16))
        m = MEM.match(src)
        if m:
            b = st.get(m.group(1))
            off = int(m.group(2) or '0', 16)
            if b and b[0] == 'if' and off == 0:
                return ('vt', b[1])
            if b and b[0] == 'obj':
                return self.fields.get((self.find(b[1]), off))
        return None

    def out_target(self, v):
        """where an out-parameter argument points: ('g', addr) or ('f', class, off)"""
        if v is None:
            return None
        if v[0] == 'const' and self.exe.ok(v[1]) and not self.exe.in_text(v[1]):
            return ('g', v[1])
        if v[0] == 'addr':
            return ('f', self.find(v[1]), v[2])
        return None

    def set_out(self, tgt, iface):
        if not tgt or not iface:
            return False
        if tgt[0] == 'g':
            return self.learn(tgt[1], ('if', iface), self.globals)
        return self.learn((tgt[1], tgt[2]), ('if', iface), self.fields)

    def iface_of_riid(self, v):
        if v and v[0] == 'const' and v[1] in self.guid_at:
            return IID_IFACE.get(self.guid_at[v[1]])
        return None

    def on_call(self, f, i, st, args):
        an = self.an
        op = i.op_str
        mi = re.match(r'dword ptr \[0x([0-9a-f]+)\]$', op)
        if op.startswith('0x') or (mi and int(mi.group(1), 16) in self.exe.iat):
            t = int(op, 16) if op.startswith('0x') else int(mi.group(1), 16)
            name = an.name(t)
            if name in API_OUT:
                k, what = API_OUT[name]
                if what.startswith('riid:'):
                    what = self.iface_of_riid(args[int(what[5:])] if len(args) > int(what[5:]) else None)
                if k == 'ret':
                    self._ret[i.address] = ('if', what)
                elif len(args) > k:
                    self.set_out(self.out_target(args[k]), what)
                self.calls[i.address] = (f, 'api', name, args[:12])
            elif 'ecx' in st and st['ecx'][0] == 'obj' and self.uses_ecx.get(t):
                self._new |= self.union(st['ecx'][1], t)
            return
        m = MEM.match(op)
        if not m:
            return
        vt = st.get(m.group(1))
        off = int(m.group(2) or '0', 16)
        if not vt or vt[0] != 'vt':
            if m.group(1) != 'esp':
                self.unresolved[f] += 1
            return
        iface = vt[1]
        names = METHODS.get(iface, [])
        meth = names[off // 4] if off % 4 == 0 and off // 4 < len(names) else 'slot%d' % (off // 4)
        margs = args[1:]                    # args[0] is this
        self.calls[i.address] = (f, iface, meth, margs[:8])
        if meth == 'QueryInterface' and len(margs) >= 2:
            self.set_out(self.out_target(margs[1]), self.iface_of_riid(margs[0]))
        k = METHOD_OUT.get((iface, meth))
        if k and len(margs) > k[0]:
            self.set_out(self.out_target(margs[k[0]]), k[1])

    def run(self, passes=6):
        an = self.an
        funcs = [a for a in an.addrs if an.region(a) in ('game', 'eh')]
        for _ in range(passes):
            self._new = False
            self.calls = {}
            self.unresolved = collections.Counter()
            for f in funcs:
                self._new |= self.run_func(f)
            if not self._new:
                break
        return self

    def class_name(self, k):
        k = self.find(k)
        return k if isinstance(k, str) else 'class_%x' % k

    def members(self, name):
        return sorted(f for f in self.uses_ecx if self.uses_ecx[f] and self.class_name(f) == name)


def argstr(a):
    if a is None:
        return '?'
    if a[0] == 'const':
        return '0x%x' % a[1] if a[1] > 9 else str(a[1])
    if a[0] == 'if':
        return a[1]
    return '<%s>' % a[0]


def state_rows(tr):
    rows = collections.defaultdict(lambda: collections.defaultdict(set))
    for site, (f, iface, meth, args) in tr.calls.items():
        if iface != 'IDirect3DDevice9':
            continue
        c = [a[1] if a and a[0] == 'const' else None for a in args]
        if meth == 'SetRenderState' and len(c) >= 2 and c[0] is not None:
            s = D3DRS.get(c[0], str(c[0]))
            rows['SetRenderState'][(s, fmt_value('rs', s, c[1]))].add(f)
        elif meth == 'SetTextureStageState' and len(c) >= 3 and c[1] is not None:
            s = D3DTSS.get(c[1], str(c[1]))
            rows['SetTextureStageState'][('stage %s %s' % (argstr(args[0]), s), fmt_value('tss', s, c[2]))].add(f)
        elif meth == 'SetSamplerState' and len(c) >= 3 and c[1] is not None:
            s = D3DSAMP.get(c[1], str(c[1]))
            rows['SetSamplerState'][('sampler %s %s' % (argstr(args[0]), s), fmt_value('samp', s, c[2]))].add(f)
        elif meth == 'SetTransform' and c and c[0] is not None:
            rows['SetTransform'][(D3DTS.get(c[0], str(c[0])), '')].add(f)
        elif meth in ('DrawPrimitive', 'DrawIndexedPrimitive', 'DrawPrimitiveUP', 'DrawIndexedPrimitiveUP') and c:
            rows[meth][(D3DPT.get(c[0], argstr(args[0])) if c[0] is not None else argstr(args[0]), '')].add(f)
        elif meth == 'SetFVF' and c:
            rows['SetFVF'][(fvf(c[0]) if c[0] is not None else argstr(args[0]), '')].add(f)
    return rows


def main():
    argv = sys.argv[1:]
    exe_path = None
    if '--exe' in argv:
        k = argv.index('--exe'); exe_path = argv[k + 1]; del argv[k:k + 2]
    an = exelib.Analysis.load(exelib.Exe(exe_path))
    tr = Tracker(an).run()
    if '--json' in argv:
        k = argv.index('--json'); fn = argv[k + 1]; del argv[k:k + 2]
        json.dump({'calls': {'%x' % s: dict(func='%x' % f, iface=i, method=m, args=[argstr(a) for a in a_])
                             for s, (f, i, m, a_) in sorted(tr.calls.items())},
                   'globals': {'%x' % g: tr.class_name(v[1]) if v[0] == 'obj' else v[1] for g, v in tr.globals.items()},
                   'fields': {'%s+0x%x' % (tr.class_name(k_[0]), k_[1]): tr.class_name(v[1]) if v[0] == 'obj' else v[1]
                              for k_, v in tr.fields.items()}},
                  open(fn, 'w', encoding='utf-8'), indent=1)
        print('->', fn)
    mode = argv[0] if argv else '--summary'
    if mode == '--summary':
        by = collections.defaultdict(collections.Counter)
        funcs = collections.defaultdict(set)
        for s, (f, i, m, a) in tr.calls.items():
            by[i][m] += 1
            funcs[i].add(f)
        nm = lambda v: tr.class_name(v[1]) if v[0] == 'obj' else v[1]  # noqa: E731
        print('interface pointers learned: globals %s' % ', '.join('%x=%s' % (g, nm(v)) for g, v in sorted(tr.globals.items())))
        print('  fields: %s' % ', '.join('%s+0x%x=%s' % (tr.class_name(k[0]), k[1], nm(v))
                                        for k, v in sorted(tr.fields.items(), key=lambda kv: str(kv[0]))))
        groups = collections.Counter(tr.class_name(f) for f in tr.uses_ecx if tr.uses_ecx[f])
        print('  this-classes: %d methods in %d classes; Renderer has %d methods' %
              (sum(groups.values()), len(groups), groups.get('Renderer', 0)))
        for i in sorted(by, key=lambda x: -sum(by[x].values())):
            print('\n%s: %d calls in %d functions' % (i, sum(by[i].values()), len(funcs[i])))
            print('  ' + ', '.join('%s %d' % (m, n) for m, n in by[i].most_common()))
        print('\nunresolved indirect calls (call [reg+off], not esp): %d in %d functions' %
              (sum(tr.unresolved.values()), len(tr.unresolved)))
    elif mode == '--states':
        rows = state_rows(tr)
        for meth in ('SetRenderState', 'SetTextureStageState', 'SetSamplerState', 'SetTransform', 'SetFVF',
                     'DrawPrimitive', 'DrawIndexedPrimitive', 'DrawPrimitiveUP', 'DrawIndexedPrimitiveUP'):
            if meth not in rows:
                continue
            print('\n== %s (%d distinct)' % (meth, len(rows[meth])))
            for (s, v), fs in sorted(rows[meth].items()):
                print('  %-34s %-26s %s' % (s, v, ' '.join('%x' % x for x in sorted(fs)[:6]) + (' ...' if len(fs) > 6 else '')))
    elif mode == '--func':
        for a in argv[1:]:
            f = an.func_of(int(a, 16))
            print('== %x' % f)
            for s, (ff, i, m, args) in sorted(tr.calls.items()):
                if ff == f:
                    print('  %x  %s::%s(%s)' % (s, i, m, ', '.join(argstr(x) for x in args)))
    elif mode in ('--iface', '--sites'):
        want = argv[1]
        for s, (f, i, m, args) in sorted(tr.calls.items()):
            if (mode == '--iface' and i == want) or (mode == '--sites' and m == want):
                print('  %x in %x  %s::%s(%s)' % (s, f, i, m, ', '.join(argstr(x) for x in args)))
    else:
        print(__doc__)


if __name__ == '__main__':
    main()
