#!/usr/bin/env python3
# randcount.py - who draws the CRT's rand() (0x49ec88) in the ORIGINAL Strawberry.exe on one level: a breakpoint on
# rand() under tools/vmtrace.py's level warp counts its callers (the return address, then the function holding it
# and that function's caller) from the level's load (srand(1), 0x406795) to N seconds of VM time. The draws decide
# where the stream is when a ported rand() user runs (docs/MINIGAME.md §6). Written for ROADMAP Phase 5.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/randcount.py LEVEL [GAME_DIR] [--seconds N] [--out DIR] [--every T]
  Prints the callers by count; with --every T also the draws per T ticks by caller."""
import argparse
import collections
import os
import struct
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import exelib  # noqa: E402
import vmtrace  # noqa: E402

BP_RAND = 0x49ec88


def main():
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('level')
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--seconds', type=float, default=20)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'shots'))
    ap.add_argument('--every', type=int, default=0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    st = {'lvl': False, 'done': False}
    count = collections.Counter()
    buckets = collections.defaultdict(collections.Counter)

    def setup(dbg, args):
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            name = dbg.cstr(dbg.u32(ctx.Esp + 4)).replace('/', '\\').lower()
            st['lvl'] = ('\\%s\\' % a.level.lower()) in name
            if st['lvl']:
                count.clear()
                buckets.clear()
            return old_load(ctx)

        def on_rand(ctx):
            if not st['lvl'] or st['done']:
                return
            t = dbg.u32(vmtrace.VAR_TIME)
            if t > a.seconds * 100:
                st['done'] = True
                dbg.kill()
                return
            ret = dbg.u32(ctx.Esp)
            # the wrappers 0x41ffc0 (no push), 0x41ffd0 and 0x41fff0 (one push): their caller's return address
            up = dbg.u32(ctx.Esp + (4 if ret == 0x41ffc5 else 8)) if ret in (0x41ffc5, 0x41ffd6, 0x41fff6) else 0
            key = (ret, up)
            count[key] += 1
            if a.every:
                buckets[t // a.every][key] += 1

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[BP_RAND] = on_rand

    argv = [a.gamedir, '--level', a.level, '--seconds', str(a.seconds + 90), '--quiet-ticks',
            '--out', os.path.join(a.out, 'trace_rand_%s.txt' % a.level)]
    vmtrace.main(argv, setup)
    if not st['done']:
        sys.exit('the original did not reach %g s of %s' % (a.seconds, a.level))
    an = exelib.Analysis.load(exelib.Exe(None))

    def fn(addr):
        f = an.func_of(addr) if addr else None
        return '%08x' % f if f is not None else '?'

    print('%s: %d draws in %g s' % (a.level, sum(count.values()), a.seconds))
    for (ret, up), n in count.most_common():
        print('  %6d  ret %08x (in %s)%s' % (n, ret, fn(ret), '  <- %08x (in %s)' % (up, fn(up)) if up else ''))
    if a.every:
        keys = [k for k, _ in count.most_common(6)]
        print('per %d ticks: %s' % (a.every, ' | '.join('%08x' % (k[1] or k[0]) for k in keys)))
        for b in sorted(buckets):
            print('  %5d: %s' % (b * a.every, ' '.join('%5d' % buckets[b][k] for k in keys)))


if __name__ == '__main__':
    main()
