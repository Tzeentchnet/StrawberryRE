#!/usr/bin/env python3
# discscan.py - list (and optionally unpack) the Strawberry Shortcake disc: image, ISO9660, DATA1.CAB, DirectX CABs,
# and the NSIS installer Setup.exe with its install script. Every file gets its size and SHA-1.
# SPDX-License-Identifier: GPL-3.0-or-later
"""Usage:
  python tools/discscan.py <source> [--json FILE] [--script FILE] [--lang fra|eng|nor|dan] [--extract DIR]

<source> = an image (.mds/.mdf, .iso, .bin/.cue, .img/.ccd), a drive ("E:") or a folder with a copy of the disc.

  (no option)      print the listing: disc files, DATA1.CAB directory, Setup.exe payload, install summary
  --json FILE      also write the listing as JSON (sizes, dates, SHA-1s: metadata only, no game content)
  --script FILE    write the decoded NSIS install script (disassembly) of Setup.exe
  --lang L         language table used to decode the script's language strings (default eng)
  --extract DIR    unpack everything into DIR (git-ignored extract/ by convention):
                     DIR/disc/...        every file of the disc as is
                     DIR/setup/...       the Setup.exe payload (Strawberry.exe, Shaders/, Detect_*, Print_*, DLLs)
                     DIR/StrawData/...   DATA1.CAB unpacked (LZX: Windows' expand.exe, else 7-Zip)
                     DIR/d3dx9_29.dll    x86, from DirectX/Feb2006_d3dx9_29_x86.cab
                     DIR/manifest.json   size + SHA-1 of every unpacked file
The tool reads the image directly; nothing is mounted and nothing outside DIR is written."""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from disclib.iso9660 import open_source  # noqa: E402
from disclib.cab import Cabinet  # noqa: E402
from disclib.nsis import Installer, OP, ROOTS  # noqa: E402

LANGS = {'dan': 0x406, 'nor': 0x414, 'fra': 0x40c, 'eng': 0x409}
D3DX_CAB = 'DirectX/Feb2006_d3dx9_29_x86.cab'


def sha1_stream(f):
    h, n = hashlib.sha1(), 0
    for chunk in iter(lambda: f.read(4 << 20), b''):
        h.update(chunk)
        n += len(chunk)
    return n, h.hexdigest()


def sha1(b):
    return hashlib.sha1(b).hexdigest()


def nsis_summary(n):
    """what the install script does, as a list of lines (current language table)"""
    s = n.string
    out = []
    for i, (op, *p) in enumerate(n.entries):
        if op == OP['WriteReg']:
            out.append(f'registry  {ROOTS.get(p[0] & 0xffffffff, hex(p[0]))}\\{s(p[1])} : {s(p[2]) or "(default)"} = {s(p[3])!r}')
        elif op == OP['ReadReg']:
            out.append(f'reads     {ROOTS.get(p[1] & 0xffffffff, hex(p[1]))}\\{s(p[2])} : {s(p[3])}')
        elif op == OP['CreateShortCut']:
            out.append(f'shortcut  {s(p[0])} -> {s(p[1])}')
        elif op == OP['Exec'] or op == OP['ExecShell']:
            out.append(f'runs      {s(p[0]) if op == OP["Exec"] else s(p[1])}')
        elif op == OP['Rename']:
            out.append(f'rename    {s(p[0])} -> {s(p[1])}')
        elif op == OP['RegisterDLL']:
            dll, fn = s(p[0]), s(p[1])
            if not dll.startswith('$PLUGINSDIR') or 'CABSetup' in dll:
                # the plugin's arguments are the Push instructions right before the call
                args = []
                j = i - 1
                while j >= 0 and n.entries[j][0] == OP['Push'] and not n.entries[j][2] and not n.entries[j][3]:
                    args.insert(0, s(n.entries[j][1]))
                    j -= 1
                out.append(f'plugin    {os.path.basename(dll)}::{fn} {" ".join(args)}')
        elif op == OP['WriteUninstaller']:
            out.append(f'writes    {s(p[0])} (uninstaller)')
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], formatter_class=argparse.RawDescriptionHelpFormatter,
                                 epilog=__doc__)
    ap.add_argument('source')
    ap.add_argument('--json')
    ap.add_argument('--script')
    ap.add_argument('--lang', default='eng', choices=sorted(LANGS))
    ap.add_argument('--extract')
    a = ap.parse_args()

    fs, reader = open_source(a.source)
    rep = {'source': os.path.basename(a.source.rstrip('\\/')), 'image': reader.desc if reader else 'folder/drive',
           'volume': fs.label, 'disc': [], 'cab': {}, 'setup': {}}
    print(f'source:  {rep["image"]}')
    if reader:
        print(f'volume:  {fs.label} (PVD {fs.pvd_label}, created {fs.created[:4]}-{fs.created[4:6]}-{fs.created[6:8]}, '
              f'{fs.volume_sectors} sectors, {"Joliet" if fs.joliet else "ISO9660 only"})')
        rep['created'] = fs.created

    # --- disc files ---------------------------------------------------------------------------------------------------
    print('\n== disc files')
    for e in fs.files():
        with fs.open(e) as f:
            n, h = sha1_stream(f)
        rep['disc'].append({'path': e.path, 'size': e.size, 'date': e.date, 'sha1': h})
        print(f'{e.size:11d}  {h}  {e.path}')

    # --- cabinets -----------------------------------------------------------------------------------------------------
    for name in ('DATA1.CAB', D3DX_CAB):
        e = fs.find(name)
        if not e:
            print(f'\n(no {name} on this disc)')
            continue
        cab = Cabinet(fs.open(e))
        info = {'folders': [cab.compression(i) for i in range(len(cab.folders))], 'files': []}
        print(f'\n== {e.path}: {len(cab.files)} files, {sum(x.size for x in cab.files)} bytes, '
              f'{", ".join(sorted(set(info["folders"])))}')
        hashes = {}
        if cab.decodable():
            hashes = {k: sha1(v) for k, v in cab.extract_all().items()}
        for x in cab.files:
            info['files'].append({'path': x.name, 'size': x.size, 'date': x.date, 'sha1': hashes.get(x.name)})
            if name != 'DATA1.CAB' or len(cab.files) < 40:
                print(f'{x.size:11d}  {hashes.get(x.name, "-" * 40)}  {x.name}')
        if name == 'DATA1.CAB':
            tops = {}
            for x in cab.files:
                t = x.name.split('/')[0] if '/' in x.name else '(root)'
                c, s = tops.get(t, (0, 0))
                tops[t] = (c + 1, s + x.size)
            for t, (c, s) in sorted(tops.items(), key=lambda kv: kv[0].lower()):
                print(f'{s:11d}  {c:4d} files  {t}')
            print('  (contents are LZX: SHA-1s need --extract)')
        rep['cab'][e.path] = info

    # --- Setup.exe (NSIS) ---------------------------------------------------------------------------------------------
    e = fs.find('Setup.exe')
    if e:
        with fs.open(e) as f:
            inst = Installer(f.read())
        ids = [lid for lid, _ in inst.langtables]
        inst.lang = ids.index(LANGS[a.lang]) if LANGS[a.lang] in ids else 0
        print(f'\n== Setup.exe: NSIS 2.x, {"solid " if inst.solid else ""}{inst.method}, header {inst.hdr_len} bytes, '
              f'{len(inst.entries)} instructions, {len(inst.sections)} sections, languages '
              f'{", ".join(hex(i) for i in ids)}')
        print(f'install dir: {inst.string(inst.install_dir_ptr)}')
        files = []
        seen = {}
        for idx, outdir, fname, off in inst.files():
            data = inst.file_data(off)
            path = fname if fname.startswith('$') else (outdir + '\\' + fname)
            files.append({'entry': idx, 'path': path, 'size': len(data), 'sha1': sha1(data), 'data_offset': off})
            if off in seen:
                continue
            seen[off] = 1
            print(f'{len(data):11d}  {sha1(data)}  {path}')
        print('\n-- what the install script does')
        summary = nsis_summary(inst)
        for line in summary:
            print('  ' + line)
        rep['setup'] = {'compression': ('solid ' if inst.solid else '') + inst.method, 'languages': ids,
                        'install_dir': inst.string(inst.install_dir_ptr), 'files': files, 'script_summary': summary}
        if a.script:
            with open(a.script, 'w', encoding='utf-8') as f:
                f.write(f'; Setup.exe install script, decoded by tools/discscan.py (language table {LANGS[a.lang]:#x})\n')
                f.write('\n'.join(inst.disassemble()) + '\n')
            print(f'\nscript written to {a.script}')

    if a.json:
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump(rep, f, indent=1, ensure_ascii=False)
        print(f'listing written to {a.json}')

    if a.extract:
        extract(fs, a.extract, inst if e else None)


def expand_cab(cab_path, dest):
    """unpack an LZX cabinet with folder paths: Windows' expand.exe, else 7-Zip"""
    windir = os.environ.get('SystemRoot', r'C:\Windows')
    exp = os.path.join(windir, 'System32', 'expand.exe')  # by full path: Git's coreutils "expand" may come first on PATH
    if os.path.exists(exp):
        r = subprocess.run([exp, cab_path, '-F:*', dest], capture_output=True, text=True)
        if r.returncode == 0:
            return 'expand.exe'
    for z in (shutil.which('7z'), r'C:\Program Files\7-Zip\7z.exe', r'C:\Program Files (x86)\7-Zip\7z.exe'):
        if z and os.path.exists(z):
            r = subprocess.run([z, 'x', '-y', f'-o{dest}', cab_path], capture_output=True, text=True)
            if r.returncode == 0:
                return '7-Zip'
    raise SystemExit('cannot unpack the LZX cabinet: neither expand.exe nor 7-Zip worked')


def extract(fs, dest, inst):
    dest = os.path.abspath(dest)
    os.makedirs(dest, exist_ok=True)
    manifest = []

    def put(rel, data):
        p = os.path.join(dest, rel.replace('/', os.sep))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f:
            f.write(data)

    print(f'\nextracting into {dest}')
    for e in fs.files():
        p = os.path.join(dest, 'disc', e.path.replace('/', os.sep))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with fs.open(e) as src, open(p, 'wb') as out:
            shutil.copyfileobj(src, out, 4 << 20)
    print('  disc/ done')
    if inst:
        seen = set()
        for idx, outdir, fname, off in inst.files():
            if fname.startswith('$PLUGINSDIR'):
                rel = 'setup/$PLUGINSDIR/' + fname.split('\\')[-1]
            else:
                sub = outdir.replace('$_OUTDIR', '').replace('$INSTDIR', '').strip('\\')
                rel = 'setup/' + (sub + '/' if sub else '') + fname
            if rel in seen:
                continue
            seen.add(rel)
            put(rel, inst.file_data(off))
        print('  setup/ done')
    d3dx = fs.find(D3DX_CAB)
    if d3dx:
        put('d3dx9_29.dll', Cabinet(fs.open(d3dx)).extract_all()['d3dx9_29.dll'])
        print('  d3dx9_29.dll done')
    cab = os.path.join(dest, 'disc', 'DATA1.CAB')
    if os.path.exists(cab):
        sd = os.path.join(dest, 'StrawData')
        os.makedirs(sd, exist_ok=True)
        tool = expand_cab(cab, sd)
        with open(cab, 'rb') as f:
            want = {x.name.lower(): x.size for x in Cabinet(f).files}
        got = {}
        for d, _, fs_ in os.walk(sd):
            for f in fs_:
                got[os.path.relpath(os.path.join(d, f), sd).replace(os.sep, '/').lower()] = os.path.getsize(os.path.join(d, f))
        bad = [k for k, v in want.items() if got.get(k) != v]
        if bad:
            raise SystemExit(f'StrawData/: {len(bad)} files missing or of the wrong size after {tool}, e.g. {bad[:3]}')
        print(f'  StrawData/ done ({tool}, {len(want)} files checked against the CAB directory)')
    for d, dirs, fs_ in os.walk(dest):
        dirs.sort(key=str.lower)
        for f in sorted(fs_, key=str.lower):
            full = os.path.join(d, f)
            rel = os.path.relpath(full, dest).replace(os.sep, '/')
            if rel == 'manifest.json':
                continue
            with open(full, 'rb') as fh:
                n, h = sha1_stream(fh)
            manifest.append({'path': rel, 'size': n, 'sha1': h})
    with open(os.path.join(dest, 'manifest.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, indent=1, ensure_ascii=False)
    print(f'  manifest.json: {len(manifest)} files')


if __name__ == '__main__':
    main()
