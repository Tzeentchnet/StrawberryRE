#!/usr/bin/env python3
# devinstall.py - build an install of the ORIGINAL game from a discscan.py --extract folder, the way StrawberryRE's
# installer will (ROADMAP §3, Phase 1): a self-contained folder, one language's voices, nothing written outside it.
# SPDX-License-Identifier: GPL-3.0-or-later
"""Usage: python tools/devinstall.py [--src extract] [--dest game] [--lang eng|fra|nor|dan] [--all-voices] [--print]
                                   [--windowed [--borderless] [--scale N]]

Writes into DEST (git-ignored game/ by convention):
  Strawberry.exe, Setup.dll, dsetup.dll        from the Setup.exe payload, byte-identical
  Detect.exe                                   Detect_<LANG>.exe, renamed as the original setup does (docs/INSTALL.md)
  Print.exe                                    Print_<LANG>.exe, only with --print
  d3dx9_29.dll                                 x86, app-local (no DXSETUP)
  Shaders\\*.vsh                                the 9 PC shaders (the 5 *XBOX* ones are skipped)
  StrawData\\...                                DATA1.CAB contents, except the other languages' Voices\\<Lang>\\
                                               (--all-voices: all). All four common.<lang> and Title<Lang>.wav are
                                               installed: the game boots in English and has its own language menu (Q7)
  d3d9.dll + StrawberryRE.ini                  only with --windowed: our shim (build.bat shim) that runs the original
                                               in a window (src/shim/d3d9_shim.c); delete both to go back
  install.json                                 source, language, size + SHA-1 of every installed file
  general.cfg                                  the settings Detect.exe would write (tools/gencfg.py; --mode WxH),
                                               only when DEST has none: the game rewrites it with the player's settings
Existing files in DEST are overwritten, other files there are left alone."""
import argparse
import hashlib
import json
import os
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gencfg  # noqa: E402

LANGS = {'eng': 'Eng', 'fra': 'Fra', 'nor': 'Nor', 'dan': 'Dan'}
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def voice_lang_of(rel):
    """the language of a StrawData Voices/<Lang>/ path ('eng'...), or None for files every install gets. common.<lang>
    and Music/Title<Lang>.wav are not filtered (ROADMAP Q7 (b)): the game boots with common.eng and the English title
    music and loads the others from its own language menu. A missing voice WAV only plays as silence."""
    m = re.match(r'voices/(eng|fra|nor|dan)/', rel.lower())
    if m:
        return m.group(1)
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], epilog=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--src', default=os.path.join(ROOT, 'extract'))
    ap.add_argument('--dest', default=os.path.join(ROOT, 'game'))
    ap.add_argument('--lang', default='eng', choices=sorted(LANGS))
    ap.add_argument('--all-voices', '--all-langs', dest='all_voices', action='store_true',
                    help="every language's voices, not only --lang's")
    ap.add_argument('--print', action='store_true', help='also install Print.exe (the colouring-page printer)')
    ap.add_argument('--windowed', action='store_true', help='install the d3d9.dll windowed-mode shim')
    ap.add_argument('--borderless', action='store_true', help='with --windowed: no title bar')
    ap.add_argument('--scale', type=int, default=1, help='with --windowed: window = resolution x N (1-4)')
    ap.add_argument('--log', action='store_true', help='with --windowed: the shim writes d3d9_shim.log')
    ap.add_argument('--skip-intro', action='store_true', help='with --windowed: the shim skips the logo videos')
    ap.add_argument('--mode', default='1024x768', help='general.cfg resolution WxH (only when DEST has no general.cfg)')
    a = ap.parse_args()

    setup = os.path.join(a.src, 'setup')
    sd_src = os.path.join(a.src, 'StrawData')
    for need in (os.path.join(setup, 'Strawberry.exe'), sd_src, os.path.join(a.src, 'd3dx9_29.dll')):
        if not os.path.exists(need):
            sys.exit(f'{need} is missing: run tools/discscan.py <image> --extract {a.src} first')

    L = a.lang.upper()
    plan = [  # (source, relative destination)
        (os.path.join(setup, 'Strawberry.exe'), 'Strawberry.exe'),
        (os.path.join(setup, 'Setup.dll'), 'Setup.dll'),
        (os.path.join(setup, 'dsetup.dll'), 'dsetup.dll'),
        (os.path.join(setup, f'Detect_{L}.exe'), 'Detect.exe'),
        (os.path.join(a.src, 'd3dx9_29.dll'), 'd3dx9_29.dll'),
    ]
    if a.windowed:
        shim = os.path.join(ROOT, 'build', 'original', 'd3d9.dll')
        if not os.path.exists(shim):
            sys.exit(f'{shim} is missing: run build.bat shim first')
        plan.append((shim, 'd3d9.dll'))
    if a.print:
        plan.append((os.path.join(setup, f'Print_{L}.exe'), 'Print.exe'))
    for f in sorted(os.listdir(os.path.join(setup, 'Shaders')), key=str.lower):
        if f.lower().endswith('.vsh') and 'xbox' not in f.lower():
            plan.append((os.path.join(setup, 'Shaders', f), 'Shaders/' + f))
    skipped = 0
    for d, dirs, fs in os.walk(sd_src):
        dirs.sort(key=str.lower)
        for f in sorted(fs, key=str.lower):
            full = os.path.join(d, f)
            rel = os.path.relpath(full, sd_src).replace(os.sep, '/')
            lg = voice_lang_of(rel)
            if lg and lg != a.lang and not a.all_voices:
                skipped += 1
                continue
            plan.append((full, 'StrawData/' + rel))

    dest = os.path.abspath(a.dest)
    files = []
    total = 0
    for src, rel in plan:
        out = os.path.join(dest, rel.replace('/', os.sep))
        os.makedirs(os.path.dirname(out), exist_ok=True)
        h = hashlib.sha1()
        with open(src, 'rb') as fi, open(out + '.partial', 'wb') as fo:
            for chunk in iter(lambda: fi.read(4 << 20), b''):
                h.update(chunk)
                fo.write(chunk)
        os.replace(out + '.partial', out)
        size = os.path.getsize(out)
        total += size
        files.append({'path': rel, 'size': size, 'sha1': h.hexdigest()})

    if a.windowed:
        with open(os.path.join(dest, 'StrawberryRE.ini'), 'w', encoding='ascii') as f:
            f.write('; settings of the d3d9.dll shim for the original Strawberry.exe (src/shim/d3d9_shim.c)\n'
                    f'[Original]\nWindowed=1\nBorderless={int(a.borderless)}\nScale={max(1, min(4, a.scale))}\n'
                    'FreeMouse=1\nCursor=1\n'
                    f'SkipIntro={int(a.skip_intro)}\n'
                    f'Log={int(a.log)}\n')
    cfg = os.path.join(dest, 'general.cfg')
    cfg_new = not os.path.exists(cfg)
    if cfg_new:
        w, h = (int(x) for x in a.mode.lower().split('x'))
        with open(cfg, 'wb') as f:
            f.write(gencfg.build(w, h))
    info = {'installer': 'tools/devinstall.py', 'source': os.path.relpath(a.src, ROOT).replace(os.sep, '/'),
            'language': a.lang, 'voices': 'all' if a.all_voices else a.lang, 'files': files}
    with open(os.path.join(dest, 'install.json'), 'w', encoding='utf-8') as f:
        json.dump(info, f, indent=1)
    print(f'{dest}: {len(files)} files, {total / 1e6:.0f} MB, language {a.lang}, voices {info["voices"]}'
          f'{f", {skipped} voice files of other languages left out" if skipped else ""}')
    print(f'general.cfg: {"written" if cfg_new else "kept the one already there"}. Start Strawberry.exe from that folder.')


if __name__ == '__main__':
    main()
