#!/usr/bin/env python3
# msgaudit.py - the messages the levels' scripts send that the port does not handle.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: msgaudit.py [DATA_DIR]   (default game/StrawData)
Sets every SEND and SENDNOW of the 16 levels' code against the two tables of src/view.c (k_msg_sent, k_msg_now), which say
which message ids the port handles and for which class (message 1200's type) of the object they go to. Prints one line a
level for each id, or id and class, that none takes. The ids and objects are the constants pushed before the send; a send
whose id is computed is only counted, and one whose object is computed is checked by its id alone. The same check runs in
the game itself ("dropped message ..." on the console, msg_check), on what really is sent. docs/VM.md §6.1."""
import collections
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ekodisasm  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def table(src, name):
    body = re.search(r'%s\[\] = \{(.*?)\n\};' % name, src, re.S).group(1)
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    return [tuple(map(int, m)) for m in re.findall(r'\{ *(\d+), *(\d+), *(-?\d+), *(-?\d+) *\}', body)]


def taken(tab, mid, types):
    """None: the id is unknown; False: known, but not for any of the object's types; True: taken"""
    rows = [r for r in tab if r[0] <= mid <= r[1]]
    if not rows:
        return None
    return types is None or any(r[2] < 0 or any(r[2] <= t <= r[3] for t in types) for r in rows)


def main():
    data = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'game', 'StrawData')
    with open(os.path.join(ROOT, 'src', 'view.c'), encoding='utf-8') as f:
        src = f.read()
    tabs = {'SEND': table(src, 'k_msg_sent'), 'SENDNOW': table(src, 'k_msg_now')}
    total = computed = bad = 0
    for level in sorted(os.listdir(data)):
        path = os.path.join(data, level, 'code')
        if not os.path.isfile(path):
            continue
        sends = ekosends(path)
        types = collections.defaultdict(set)
        for op, a in sends:
            if op == 'SEND' and a[0] == 1200 and len(a) >= 3 and a[1] is not None and a[2] is not None:
                types[a[1] & 0xffffff].add(a[2])
        miss = collections.Counter()
        for op, a in sends:
            total += 1
            if a[0] is None:
                computed += 1
                continue
            t = None
            if a[0] < 500 and len(a) >= 2 and a[1] is not None:
                t = types.get(a[1] & 0xffffff) or {-1}
            r = taken(tabs[op], a[0], t)
            if not r:
                miss[(op, a[0], 'not ported' if r is None else 'not for class ' + '/'.join(map(str, sorted(t))))] += 1
        for (op, mid, why), n in sorted(miss.items()):
            print('%-8s %-7s %5d x %-4d %s' % (level, op, mid, n, why))
            bad += n
    print('%d sends, %d with a computed id (not checked), %d not taken' % (total, computed, bad))


def ekosends(path):
    """[(op, [id, args...])] with None for what is not a constant"""
    out, stack = [], []
    c = ekodisasm.Code(path)
    for _pc, _n, op, args in c.decode(0, c.code_len):
        val = args[0] if args else None
        if op in ('SEND', 'SENDNOW'):
            a = stack[-val:] if val else []
            out.append((op, [None] * (val - len(a)) + a))
            stack = []
        elif op == 'PUSH':
            stack.append(val)
        elif op == 'NEG' and stack and stack[-1] is not None:
            stack[-1] = -stack[-1]
        elif op in ('PUSHVAR', 'PUSHGLOBAL', 'PUSHSTR'):
            stack.append(None)
        elif op in ('ADD', 'SUB', 'MUL', 'DIV'):
            stack = stack[:-2] + [None]
        else:
            stack = []
    return out


if __name__ == '__main__':
    main()
