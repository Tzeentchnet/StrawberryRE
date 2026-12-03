#!/usr/bin/env python3
# tracecmp.py - compare a live trace of the original Strawberry.exe (tools/vmtrace.py) with the C VM (src/ekovm.c).
# Ported from jjmhalew/WoodyRE tools/tracecmp.py (GPL-3.0-or-later). Changes: the engine -> VM events of the live trace
# are replayed (ekorun's @script format), so the streams stay comparable after the player touches a volume; SENDNOW and
# the 1200..1300 messages are part of both streams; the init time comes from the trace.
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/tracecmp.py LIVE_TRACE [--data game/StrawData] [--ekorun out/ekorun.exe] [--level NAME] [--show N]

For each level the live trace loaded (each LOAD line starts one), the init time, every tick time and every engine -> VM
event (EV lines, anchored at the number of messages before them; "evh" when the trace shows them after the tick's
TICKEND, so ekorun applies them after the VM tick rather than at a SENDNOW inside it) are written as an ekorun script;
ekorun replays it and
both message streams are compared, the init and then tick by tick. Record the live trace WITHOUT --quiet-ticks: every
tick time is needed. Build ekorun with "build.bat ekorun".
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

MSG = ('  SEND ', '  SENDNOW ')


def parse_live(path):
    """-> list of levels: {'path', 'script': [lines for ekorun], 'init': [msgs], 'ticks': [(time, [msgs])]}"""
    levels, cur = [], None
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.rstrip('\n')
        if line.startswith('LOAD '):
            cur = {'path': line[5:], 'script': [], 'init': [], 'ticks': [], 'nmsg': 0, 'host': False}
            levels.append(cur)
        elif cur is None:
            continue
        elif line.startswith('INIT'):
            m = re.search(r'time=(\d+)', line)
            cur['script'].append('init %s' % (m.group(1) if m else '0'))
        elif line.startswith('TICK '):
            m = re.search(r'time=(\d+)', line)
            cur['ticks'].append((int(m.group(1)), []))
            cur['script'].append('tick %s' % m.group(1))
            cur['host'] = False
        elif line.startswith('# timeout') and cur['ticks']:
            cur['cut'] = True        # the tracer stopped the game during the last tick: it is left out of the diff
        elif line.startswith('RAND '):
            cur['script'].append('rand %s' % line.split()[1])   # ekorun hands the seeds to the RANDOM ops in order
        elif line.startswith('TICKEND'):
            cur['host'] = True       # VM::Tick has returned: what follows is the host's (deferred retries, drain, frame)
        elif line.startswith(MSG):
            (cur['ticks'][-1][1] if cur['ticks'] else cur['init']).append(line.strip())
            cur['nmsg'] += 1
        elif line.startswith('EV '):
            _, name, a, b = line.split()
            # evh: ekorun must not apply it inside the tick, even if a SENDNOW of that tick reaches the anchor
            cur['script'].append('%s %d %s %s %s' % ('evh' if cur['host'] else 'ev', cur['nmsg'], name, a, b))
    return levels


def run_emulator(ekorun, code, script):
    with tempfile.NamedTemporaryFile('w', suffix='.txt', delete=False) as tf:
        tf.write('\n'.join(script) + '\n')
        tname = tf.name
    try:
        r = subprocess.run([os.path.abspath(ekorun), code, '@' + tname], capture_output=True, text=True)
    finally:
        os.unlink(tname)
    init, ticks = [], []
    for line in r.stdout.splitlines():
        if line.startswith('TICK'):
            ticks.append([])
        elif line.startswith(MSG):
            (ticks[-1] if ticks else init).append(line.strip())
    return init, ticks, r.stderr.strip()


def diff_lists(a, b, label, show):
    n = min(len(a), len(b))
    for i in range(n):
        if a[i] != b[i]:
            print('  %s: first difference at message %d:' % (label, i))
            for j in range(max(0, i - 2), min(n, i + show)):
                mark = '>' if a[j] != b[j] else ' '
                print('   %s live: %s\n   %s emu : %s' % (mark, a[j], mark, b[j]))
            return False
    if len(a) != len(b):
        print('  %s: live has %d messages, emulator %d (the common part is identical)' % (label, len(a), len(b)))
        longer, who = (a, 'live') if len(a) > n else (b, 'emu')
        for e in longer[n:n + show]:
            print('    %s: %s' % (who, e))
        return False
    return True


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    ap = argparse.ArgumentParser()
    ap.add_argument('trace')
    ap.add_argument('--data', default=os.path.join(root, 'game', 'StrawData'))
    ap.add_argument('--ekorun', default=os.path.join(root, 'out', 'ekorun.exe'))
    ap.add_argument('--level', help='only the loads of this level')
    ap.add_argument('--show', type=int, default=6, help='lines of context at a difference')
    a = ap.parse_args()
    if not os.path.exists(a.ekorun):
        sys.exit('%s not found: run "build.bat ekorun" first' % a.ekorun)
    failed = 0
    for lv in parse_live(a.trace):
        name = lv['path'].replace('\\', '/').rstrip('/').split('/')[-2]
        if a.level and name.lower() != a.level.lower():
            continue
        code = os.path.join(a.data, name, 'code')
        ticks = lv['ticks']
        nev = sum(1 for s in lv['script'] if s.startswith(('ev ', 'evh ')))
        print('== %s: live init %d msgs, %d ticks, %d tick msgs, %d engine events'
              % (name, len(lv['init']), len(ticks), sum(len(m) for _, m in ticks), nev))
        if ticks and len(ticks) > 1 and all(m for _, m in ticks):
            print('  note: every tick has messages; a trace made with --quiet-ticks misses the silent ticks')
        einit, eticks, err = run_emulator(a.ekorun, code, lv['script'])
        if err:
            print('  ekorun: ' + err.splitlines()[-1])
        if lv.get('cut') and ticks:
            print('  note: the trace ends in the middle of a tick (--seconds): the last tick is not compared')
            ticks, eticks = ticks[:-1], eticks[:len(ticks) - 1]
        ok = diff_lists(lv['init'], einit, 'init', a.show)
        if ok:
            print('  init: identical (%d messages)' % len(einit))
        same = 0
        for i, ((t, lm), em) in enumerate(zip(ticks, eticks)):
            if lm == em:
                same += 1
                continue
            print('  tick %d (time=%d) differs:' % (i, t))
            diff_lists(lm, em, 'tick %d' % i, a.show)
            ok = False
            break
        else:
            if len(eticks) != len(ticks):
                print('  emulator ran %d ticks, the live trace has %d' % (len(eticks), len(ticks)))
                ok = False
            else:
                print('  ticks: all %d identical (%d messages)' % (same, sum(len(m) for m in eticks)))
        if not ok:
            print('  ticks identical before the first difference: %d' % same)
            failed += 1
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
