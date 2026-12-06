#!/usr/bin/env python3
# menucmp.py - one menu page of the original Strawberry.exe against StrawberryRE.exe --view LvlMenu --menu-page N: the
# "q2d" lines the d3d9 shim writes with a shot (src/shim/shot.c) against those of --view --q2d-dump, compared by
# tools/textcmp.py. The original runs under tools/vmtrace.py; it is steered to the page by answering "confirm" in the
# menus' input (Input::Pressed 0x484210 from 0x408000 or 0x44ddc0) until GoToPage (0x44dcb0) opens it. The shim's
# "menu" line (the cursor, the panel's clock, the pulse, the sparkles' counters as drawn) is passed to --view as
# --menu-sync. --keys answers other actions on chosen pages (down to the options, say) the same way. With --level the
# original is warped into a story level (tools/vmtrace.py --level) and its pause key is answered in App::Frame's own
# test (0x403fd9), so the pause page and the pages it opens are checked in a game; there the page's object, the frame
# 0x559e98 and the menu's globals are read before every update (0x44dc80) and the ones of the shot frame (App+0xc8, the
# shim's "frame") go to --view as --menu-raw, so a page is checked mid-way as well as settled. Written for ROADMAP
# Phase 5 (docs/MENU.md).
# SPDX-License-Identifier: GPL-3.0-or-later
"""usage: python tools/menucmp.py --page N [--keys P:A,A,..[;P:..]] [--wait S] [--seconds S] [--out DIR] [--exe PATH]
                                 [--level NAME [--pause-after S]] [--view-only] [GAME_DIR]
  --page: the page id (0x24 the language page, 0x01 "press a key", 0x02 the main menu, 0x1d the options, 0x1e quit).
  --keys: on page P answer the Input::Pressed actions A in turn (0 left, 1 right, 2 up, 3 down, 6 confirm, 7 back),
    one a second, instead of confirm; e.g. 2:3,3,6 for the options, 2:3,3,3,6 for "Quit". The page before page N
    is passed to --view as --menu-from. Keys given for page N itself are answered there too, and the --wait starts
    after the last (page 0x29: "0x29:6,1", the recipe's second page).
  --wait: seconds on the page before the shot (default 2). --seconds: give up after this long (default 90).
  --out: where the files go (default out/menu): orig_<N>.png (+ .txt), view_<N>.png, view_<N>.q2d, trace_<N>.txt.
  --level: in a game (Garden, Level_01..08): the pause key is answered once a second from --pause-after seconds
    (default 12) after the level's code is loaded until page 0x1a opens; --page 0x1a, or 0x1d / 0x1e with
    --keys 0x1a:3,6 / 0x1a:3,3,6. --wait may be short (0.3 s: the pause page's white flash).
  --end-after: with --level, the level ends (0x4079f0(0.5), as message 1076 or the key sequence ends it) this many
    seconds after its code is loaded, in place of the pause key; then page 0x21 (or 6) opens, and --keys steers on
    to 0x2b, the next level's 0x20: e.g. --page 0x20 --keys "0x21:6;6:6;7:2,6;0x2b:3,6".
  --view-level: the level --view shoots the page on, when it is not --level (page 0x20 comes on the next one).
  --save: a game.sav (tools/savegame.py) the original reads as game.sav in its folder for the run (one already there
    is put back after) and --view as --save, for the slot pages (Continue: --keys 2:3,6).
  --slot: --view takes the progress of that slot of --save, as page 3's confirm loads it (the pages after it: 5, the
    bonus area 0x2a and its pages 0x28, 0x29, 0x25, 0x26), e.g. --page 0x2a --keys "2:3,6;3:6;5:3,3,6" --slot 0.
  --raw: in the front end too, the page's object, the frame and the menu's globals of the shot frame go to --view as
    --menu-raw (as with --level), for a page caught moving: e.g. --page 0x28 --keys "..;0x28:6" --wait 0.2, the
    panel's flash after a recipe is chosen.
  --force P:Q: the original's first GoToPage(P) opens page Q instead (its page pointer from the manager), for the pages
    nothing opens on the PC: e.g. --page 0x22 --force 2:0x22 (0x1b, 0x1c, 0x22, 0x23, 0x27 from page 1).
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
PAUSE_RET = 0x403fde   # App::Frame's in-game test Input::Pressed(0xb) at 0x403fd9 returns here
END_RET = 0x403ffd     # past that test
LEVEL_END = 0x4079f0   # App's level end (message 1076, the cheat 0x404120): thiscall, one float
APP = 0x4d62d0         # the App object: +0xc8 App::Frame's counter
FRAME = 0x559e98       # the second base's frame (MENU.md 7.5)
RAW_PAGE, RAW_FRAME = 0x78, 0x6c


def snapshot(dbg, ctx):
    """the menu's state before this update (0x44dc80: ecx the manager, [esp+4] the frame's dt), as a "menuraw" line"""
    import struct
    cur = dbg.u32(ctx.Ecx + 0xb0)
    if not cur:
        return None, None
    mgr = dbg.u32(MANAGER)
    page = next((i for i in range(44) if dbg.u32(mgr + 4 * i) == cur), -1)
    dt, = struct.unpack('<f', dbg.read(ctx.Esp + 4, 4))
    mdt, = struct.unpack('<f', dbg.read(0x4cb994, 4))
    pulse, ca, cb, state = struct.unpack('<3fi', dbg.read(0x5349d8, 16))
    spark = struct.unpack('<20i', dbg.read(0x4cba40, 80))
    vol = struct.unpack('<2i', dbg.read(0x4d5468, 8))
    app = dbg.u32(APP)
    scroll, = struct.unpack('<f', dbg.read(0x559e4c, 4))   # the credits of page 0x1f (0x471260)
    line = ('menuraw page %d dt %.9g mdt %.9g pulse %.9g a %.9g b %.9g state %d vol %d %d spark %s obj %s frame %s fades %s'
            ' scroll %.9g %d'
            % (page, dt, mdt, pulse, ca, cb, state, vol[0], vol[1], ' '.join(map(str, spark)),
               dbg.read(cur, RAW_PAGE).hex(), dbg.read(FRAME, RAW_FRAME).hex(), dbg.read(app + 0x100, 0x50).hex(),
               scroll, dbg.read(0x559e50, 1)[0]))
    return dbg.u32(app + 0xc8), line


def shoot_original(a, png):
    for p in (png, png + '.txt', png + '.req'):
        if os.path.exists(p):
            os.remove(p)
    os.environ['STRAWBERRYRE_SHOT'] = png
    st = {'page': -1, 'since': None, 'asked': False, 'done': False, 'last': 0.0, 'from': -1, 'loaded': None,
          'snaps': {}, 'time': None}
    queue = {p: list(acts) for p, acts in a.keys.items()}

    def page_id(dbg, ptr):
        mgr = dbg.u32(MANAGER)
        for i in range(44):
            if dbg.u32(mgr + 4 * i) == ptr:
                return i
        return -1

    def setup(dbg, args):
        def on_goto(ctx):
            if a.force and not st.get('forced') and page_id(dbg, dbg.u32(ctx.Esp + 4)) == a.force[0]:
                # --force: the page pointer of page Q in place of page P's, before the GoToPage runs its enter
                st['forced'] = True
                dbg.write(ctx.Esp + 4, vmtrace.struct.pack('<I', dbg.u32(dbg.u32(MANAGER) + 4 * a.force[1])))
                dbg.log('# menucmp: GoToPage(0x%02x) made GoToPage(0x%02x)' % a.force)
            cur = dbg.u32(ctx.Ecx + 0xb0)   # the page it leaves: none after a LoadLevel (0x44dc50)
            st['from'] = page_id(dbg, cur) if cur else -1
            st['page'] = page_id(dbg, dbg.u32(ctx.Esp + 4))
            st['since'] = time.perf_counter() if st['page'] == a.page and not queue.get(a.page) else None
            dbg.log('# menucmp: page 0x%02x (from 0x%02x)' % (st['page'], st['from'] & 0xff))
            if st['page'] == a.page:
                a.came_from = st['from']

        def on_update(ctx):
            if (a.level or a.raw) and not st['done']:
                n, line = snapshot(dbg, ctx)
                if line:
                    st['snaps'][n] = line
                    st['snaps'].pop(n - 64, None)
                    st['time'] = dbg.u32(vmtrace.VAR_TIME)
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
            if a.level:
                r = level_action(ctx, code)
                if r is not None or old_action is None:
                    return r
                return old_action(ctx)
            if st['page'] == a.page and not queue.get(a.page):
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
                if st['page'] == a.page and not want:   # the page's own keys done: the wait starts
                    st['since'] = now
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

        def level_action(ctx, code):
            # in a game: the pause key in App::Frame's test once a second, from --pause-after s after the level's
            # code is loaded until a page opens; then --keys on the pages
            ret = dbg.u32(ctx.Esp)
            now = time.perf_counter()
            cur = dbg.u32(dbg.u32(MANAGER) + 0xb0)
            if ret == PAUSE_RET and a.end_after is not None:
                # the level's end in place of the pause key's test: 0x4079f0(0.5) on the App, the same thiscall
                # shape with one argument, returning past the test (0x403ffd), as the cheat 0x404120 calls it
                if (code != 0xb or cur or st.get('ended') or st['loaded'] is None
                        or now - st['loaded'] < a.end_after):
                    return None
                st['ended'] = True
                dbg.write(ctx.Esp, vmtrace.struct.pack('<If', END_RET, 0.5))
                ctx.Ecx = dbg.u32(APP)
                ctx.Eip = LEVEL_END
                dbg.log('# menucmp: the level ends (0x4079f0) at %.2f s in the level' % (now - st['loaded']))
                return 'skip'
            if ret == PAUSE_RET:
                if (code != 0xb or cur or st['loaded'] is None or now - st['loaded'] < a.pause_after
                        or now - st['last'] < 1.0 or st['page'] == a.page):
                    return None
                st['last'] = now
                dbg.log('# menucmp: the pause key at %.2f s in the level' % (now - st['loaded']))
                return dbg.stdcall_return(ctx, 1, 1)
            if not cur:   # in a game, --keys may act on the page shot too (Continue's flash)
                return None
            want = queue.get(st['page'])
            if not want or code != want[0] or not any(lo <= ret < hi for lo, hi in vmtrace.MENU_CALLERS):
                return None
            if now - st['last'] < 1.0:
                return None
            st['last'] = now
            want.pop(0)
            dbg.log('# menucmp: action %d on page 0x%02x (caller %08x)' % (code, st['page'], ret))
            return dbg.stdcall_return(ctx, 1, 1)

        old_action = dbg.pre_bps.get(vmtrace.BP_ACTION)
        old_load = dbg.pre_bps[vmtrace.BP_LOAD]

        def on_load(ctx):
            path = dbg.cstr(dbg.u32(ctx.Esp + 4))
            if a.level and st['loaded'] is None and ('\\%s\\' % a.level).lower() in path.replace('/', '\\').lower():
                st['loaded'] = time.perf_counter()
            return old_load(ctx)

        dbg.pre_bps[vmtrace.BP_LOAD] = on_load
        dbg.pre_bps[0x401ee0] = on_black
        dbg.pre_bps[0x44d256] = on_fade
        dbg.pre_bps[BP_GOTO] = on_goto
        dbg.pre_bps[BP_UPDATE] = on_update
        dbg.pre_bps[vmtrace.BP_ACTION] = on_action

    argv = [a.gamedir, '--seconds', str(a.seconds), '--quiet-ticks', '--out',
            os.path.join(a.out, 'trace_%02x.txt' % a.page)]
    if a.level:
        argv += ['--level', a.level]
    vmtrace.main(argv, setup)
    del os.environ['STRAWBERRYRE_SHOT']
    if (a.level or a.raw) and st['done']:
        # the snapshot of the frame the shim drew (its "menu" line's App+0xc8)
        n = None
        with open(png + '.txt', encoding='utf-8') as f:
            for line in f:
                w = line.split()
                if w and w[0] == 'menu' and 'frame' in w:
                    n = int(w[w.index('frame') + 1])
        if n not in st['snaps']:
            sys.exit('no snapshot of the shot frame %s (have %s)' % (n, sorted(st['snaps'])[-5:]))
        with open(png + '.raw', 'w', encoding='utf-8') as f:
            f.write(st['snaps'][n] + '\n')
            f.write('vmtime %d\n' % (st['time'] or 0))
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
    ap.add_argument('--level')
    ap.add_argument('--pause-after', type=float, default=12)
    ap.add_argument('--end-after', type=float)
    ap.add_argument('--view-level')
    ap.add_argument('--save')
    ap.add_argument('--slot', type=int)
    ap.add_argument('--raw', action='store_true')
    ap.add_argument('--force')
    a = ap.parse_args()
    keys = {}
    for part in filter(None, a.keys.split(';')):
        pg, acts = part.split(':')
        keys[int(pg, 0)] = [int(x, 0) for x in acts.split(',') if x]
    a.keys = keys
    a.force = tuple(int(x, 0) for x in a.force.split(':')) if a.force else None
    a.came_from = -1
    a.gamedir = os.path.abspath(a.gamedir)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    orig = os.path.join(a.out, 'orig_%02x.png' % a.page)
    if not a.view_only:
        sav = os.path.join(a.gamedir, 'game.sav')
        keep = None
        if a.save:
            if os.path.exists(sav):
                with open(sav, 'rb') as f:
                    keep = f.read()
            with open(a.save, 'rb') as f, open(sav, 'wb') as g:
                g.write(f.read())
        try:
            shoot_original(a, orig)
        finally:
            if a.save:
                if keep is not None:
                    with open(sav, 'wb') as g:
                        g.write(keep)
                elif os.path.exists(sav):
                    os.remove(sav)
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
    cmd = [exe, '--view', a.view_level or a.level or 'LvlMenu', '--dir', a.gamedir, '--size', size, '--menu-page', '0x%x' % a.page,
           '--shot', view, '--q2d-dump', q2d]
    if a.level:
        # the original's state before its shot frame's update, its camera and the level's code time
        with open(orig + '.txt', encoding='utf-8') as f:
            for line in f:
                if line.startswith('view_args '):
                    cmd += [x for x in line.split()[1:]]
        with open(orig + '.raw', encoding='utf-8') as f:
            for line in f:
                if line.startswith('vmtime '):
                    cmd += ['--time', '%.2f' % (int(line.split()[1]) / 100.0)]
    if a.level or a.raw:
        cmd += ['--menu-raw', orig + '.raw']
    elif menu:
        cmd += ['--menu-sync', orig + '.txt']
    if a.save:
        cmd += ['--save', os.path.abspath(a.save)]
    if a.slot is not None:
        cmd += ['--slot', str(a.slot)]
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
