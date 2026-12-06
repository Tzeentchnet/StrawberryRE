#!/usr/bin/env python3
# menucmp.py - one menu page of the original Strawberry.exe against StrawberryRE.exe --view LvlMenu --menu-page N: the
# "q2d" lines the d3d9 shim writes with a shot (src/shim/shot.c) against those of --view --q2d-dump, compared by
# tools/textcmp.py. The original runs under tools/vmtrace.py; it is steered to the page by answering "confirm" in the
# menus' input (Input::Pressed 0x484210 from 0x408000 or 0x44ddc0) until GoToPage (0x44dcb0) opens it. The shim's
# "menu" line (the cursor, the panel's clock, the pulse, the sparkles' counters as drawn) is passed to --view as
# --menu-sync. --keys answers other actions on chosen pages (down to the options, say) the same way. Written for
# ROADMAP Phase 5 (docs/MENU.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/menucmp.py --page N [--keys P:A,A,..[;P:..]] [--wait S] [--seconds S] [--out DIR] [--exe PATH]
                                 [--view-only] [GAME_DIR]
  --page: the page id (0x24 the language page, 0x01 "press a key", 0x02 the main menu, 0x1d the options, 0x1e quit).
  --keys: on page P answer the Input::Pressed actions A in turn (0 left, 1 right, 2 up, 3 down, 6 confirm, 7 back),
    one a second, instead of confirm; e.g. 2:3,3,6 for the options, 2:3,3,3,6 for "Quit". The page before page N
    is passed to --view as --menu-from.
  --wait: seconds on the page before the shot (default 2). --seconds: give up after this long (default 90).
  --out: where the files go (default out/menu): orig_<N>.png (+ .txt), view_<N>.png, view_<N>.q2d, trace_<N>.txt.
  --view-only: use the original's shot already in --out."""
import argparse
import os
import subprocess
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)
sys.path.insert(0, here)
import vmtrace  # noqa: E402
import textcmp  # noqa: E402

BP_GOTO = 0x44dcb0     # Menu::GoTo(page*), thiscall on the manager: the page becomes +0xb0, its enter runs
BP_UPDATE = 0x44dc80   # the current page's update, once a frame while a menu runs
MANAGER = 0x5349d4     # the manager: 44 page pointers, +0xb0 the current page


def shoot_original(a, png):
    for p in (png, png + '.txt', png + '.req'):
        if os.path.exists(p):
            os.remove(p)
    os.environ['STRAWBERRYRE_SHOT'] = png
    st = {'page': -1, 'since': None, 'asked': False, 'done': False, 'last': 0.0, 'from': -1}
    queue = {p: list(acts) for p, acts in a.keys.items()}

    def page_id(dbg, ptr):
        mgr = dbg.u32(MANAGER)
        for i in range(44):
            if dbg.u32(mgr + 4 * i) == ptr:
                return i
        return -1

    def setup(dbg, args):
        def on_goto(ctx):
            cur = dbg.u32(ctx.Ecx + 0xb0)   # the page it leaves: none after a LoadLevel (0x44dc50)
            st['from'] = page_id(dbg, cur) if cur else -1
            st['page'] = page_id(dbg, dbg.u32(ctx.Esp + 4))
            st['since'] = time.perf_counter() if st['page'] == a.page else None
            dbg.log('# menucmp: page 0x%02x (from 0x%02x)' % (st['page'], st['from'] & 0xff))
            if st['page'] == a.page:
                a.came_from = st['from']

        def on_update(ctx):
            if st['since'] is None or st['done']:
                return
            if not st['asked'] and time.perf_counter() - st['since'] >= a.wait:
                open(png + '.req', 'w').close()
                st['asked'] = True
                dbg.log('# menucmp: screenshot asked')
            elif st['asked'] and not os.path.exists(png + '.req') and os.path.exists(png):
                st['done'] = True
                dbg.log('# menucmp: %s written' % png)
                dbg.kill()

        def on_action(ctx):
            # confirm once a second in the menus' own input until the page is there, or the page's --keys
            code = dbg.u32(ctx.Esp + 4)
            if st['page'] == a.page:
                return None
            want = queue.get(st['page'])
            if want is not None:
                if not want or code != want[0]:
                    return None
            elif code not in vmtrace.CONFIRM:
                return None
            ret = dbg.u32(ctx.Esp)
            if not any(lo <= ret < hi for lo, hi in vmtrace.MENU_CALLERS):
                return None
            now = time.perf_counter()
            if now - st['last'] < 1.0:
                return None
            st['last'] = now
            if want:
                want.pop(0)
            dbg.log('# menucmp: action %d on page 0x%02x (caller %08x)' % (code, st['page'], ret))
            return dbg.stdcall_return(ctx, 1, 1)

        def on_black(ctx):   # App::Frame's black screen 0x401ee0 (App+0x150: a level change is pending)
            if st['since'] is not None and not st.get('black'):
                st['black'] = 1
                dbg.log('# menucmp: 0x401ee0 colour %08x (caller %08x)' % (dbg.u32(ctx.Esp + 4), dbg.u32(ctx.Esp)))

        def on_fade(ctx):    # one of App's four fades (App+0x100, 0x14 bytes each) draws its quad
            if st['since'] is not None and not st.get('fade%x' % ctx.Esi):
                st['fade%x' % ctx.Esi] = 1
                f = dbg.read(ctx.Esi, 0x14)
                dbg.log('# menucmp: fade %08x: t %r dur %r rgb %06x alpha %d dir %d, colour %08x' % (
                    (ctx.Esi,) + vmtrace.struct.unpack('<2f2IB', f[:0x11]) + (ctx.Eax,)))

        dbg.pre_bps[0x401ee0] = on_black
        dbg.pre_bps[0x44d256] = on_fade
        dbg.pre_bps[BP_GOTO] = on_goto
        dbg.pre_bps[BP_UPDATE] = on_update
        dbg.pre_bps[vmtrace.BP_ACTION] = on_action

    argv = [a.gamedir, '--seconds', str(a.seconds), '--quiet-ticks', '--out',
            os.path.join(a.out, 'trace_%02x.txt' % a.page)]
    vmtrace.main(argv, setup)
    del os.environ['STRAWBERRYRE_SHOT']
    if not st['done']:
        sys.exit('no screenshot of page 0x%02x from the original (see %s)'
                 % (a.page, os.path.join(a.out, 'trace_%02x.txt' % a.page)))


def main():
    ap = argparse.ArgumentParser(usage=__doc__)
    ap.add_argument('gamedir', nargs='?', default=os.path.join(root, 'game'))
    ap.add_argument('--page', required=True, type=lambda s: int(s, 0))
    ap.add_argument('--keys', default='', help='P:A,A,..;P:..')
    ap.add_argument('--wait', type=float, default=2)
    ap.add_argument('--seconds', type=float, default=90)
    ap.add_argument('--out', default=os.path.join(root, 'out', 'menu'))
    ap.add_argument('--exe')
    ap.add_argument('--view-only', action='store_true')
    a = ap.parse_args()
    keys = {}
    for part in filter(None, a.keys.split(';')):
        pg, acts = part.split(':')
        keys[int(pg, 0)] = [int(x, 0) for x in acts.split(',') if x]
    a.keys = keys
    a.came_from = -1
    a.gamedir = os.path.abspath(a.gamedir)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'orig_%02x.png' % a.page)
    if not a.view_only:
        shoot_original(a, orig)
    menu, size = None, '640x480'
    with open(orig + '.txt', encoding='utf-8') as f:
        for line in f:
            if line.startswith('menu '):
                menu = line.split()
            elif line.startswith('image '):
                size = line.split()[1]   # the original's backbuffer: --view draws at the same size
    if menu:
        print('original: page %s, cursor %s, clock %s, pulse %s' % (menu[2], menu[4], menu[6], menu[8]))
    exe = a.exe or next((p for p in (os.path.join(root, 'out', 'strawberryre.exe'), os.path.join(root, 'StrawberryRE.exe'))
                         if os.path.exists(p)), None)
    if not exe:
        sys.exit('no StrawberryRE.exe: build.bat dev')
    view = os.path.join(a.out, 'view_%02x.png' % a.page)
    q2d = os.path.join(a.out, 'view_%02x.q2d' % a.page)
    cmd = [exe, '--view', 'LvlMenu', '--dir', a.gamedir, '--size', size, '--menu-page', '0x%x' % a.page,
           '--shot', view, '--q2d-dump', q2d]
    if menu:
        cmd += ['--menu-sync', orig + '.txt']
    if a.came_from >= 0:
        cmd += ['--menu-from', '0x%x' % a.came_from]
    elif a.view_only and a.keys:
        cmd += ['--menu-from', '0x%x' % max(a.keys)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.exit('%s failed:\n%s%s' % (' '.join(cmd), r.stdout, r.stderr))
    ok = textcmp.compare(orig + '.txt', q2d)
    print('page 0x%02x: %s' % (a.page, 'the same' if ok else 'different'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
