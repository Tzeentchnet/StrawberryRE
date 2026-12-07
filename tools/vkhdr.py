#!/usr/bin/env python3
"""vkhdr.py - writes src/render/vk_min.h: the part of the official Vulkan headers that render_vk.c uses.

    python tools/vkhdr.py [--include DIR] [--scan src/render/render_vk.c] [-o src/render/vk_min.h]

DIR is the "vulkan" folder of the Khronos headers (Vulkan-Headers' include/vulkan, or a Vulkan SDK's Include/vulkan;
default: %VULKAN_SDK%/Include/vulkan). vulkan_core.h includes some twenty video headers and is 1.4 MB; the backend uses
a few hundred of its declarations. This copies those, and whatever they name, as they are written in vulkan_core.h and
vulkan_win32.h (same text, same order: the Khronos header's own licence, Apache-2.0 OR MIT, stays on the result), so
the build needs neither the SDK nor a download for them. Run it again after render_vk.c starts using something new:
the compile fails on the missing name until then.

What is copied: the preamble of vulkan_core.h (the handle macros, the version macros, the base types) with
vk_platform.h's calling-convention block in place of its #include; then each declaration (a #define, a typedef, a
VK_DEFINE_*_HANDLE line) that render_vk.c names, directly or through another copied declaration. An enum value pulls in
its whole enum. Prototypes are never copied: the backend loads every function through vkGetInstanceProcAddr (PFN_*).
"""
import argparse
import os
import re
import sys

IDENT = re.compile(r'\b(?:Vk|PFN_vk|VK_|vk_)\w*')
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))


def statements(text):
    """(names, text, deps-text) for every top-level declaration after the preamble, in order. Preprocessor lines that
    are not #define (guards, #ifdef VK_NO_PROTOTYPES, #include) are dropped, and so is everything inside
    #ifndef VK_NO_PROTOTYPES ... #endif."""
    lines = text.split('\n')
    out = []
    i = 0
    skip_depth = 0      # inside the prototypes' #ifndef
    depth = 0           # #if nesting, to find the prototypes' #endif
    while i < len(lines):
        ln = lines[i]
        s = ln.strip()
        if s.startswith('#'):
            d = s[1:].strip()
            if d.startswith('if'):
                depth += 1
                if d.startswith('ifndef VK_NO_PROTOTYPES') and not skip_depth:
                    skip_depth = depth
            elif d.startswith('endif'):
                if skip_depth == depth:
                    skip_depth = 0
                depth -= 1
            elif d.startswith('define') and not skip_depth:
                body = [ln]
                while body[-1].rstrip().endswith('\\'):
                    i += 1
                    body.append(lines[i])
                m = re.match(r'\s*#\s*define\s+(\w+)', ln)
                out.append(([m.group(1)], '\n'.join(body)))
            i += 1
            continue
        if skip_depth or not s or s.startswith('//'):
            i += 1
            continue
        m = re.match(r'VK_DEFINE_(?:NON_DISPATCHABLE_)?HANDLE\((\w+)\)', s)
        if m:
            out.append(([m.group(1)], ln))
            i += 1
            continue
        if s.startswith('typedef') or s.startswith('static const'):
            body = [ln]
            nest = ln.count('{') - ln.count('}')
            while not (nest == 0 and body[-1].rstrip().endswith(';')):
                i += 1
                body.append(lines[i])
                nest += lines[i].count('{') - lines[i].count('}')
            t = '\n'.join(body)
            names = []
            m = re.search(r'\(VKAPI_PTR \*(\w+)\)', t)
            if m:
                names.append(m.group(1))
            elif s.startswith('static const'):
                names.append(re.search(r'(\w+)\s*=', t).group(1))
            else:
                names.append(re.search(r'(\w+)\s*;\s*$', t).group(1))
                if re.match(r'\s*typedef\s+enum', t):   # the values are names too
                    names += re.findall(r'^\s*(VK_\w+)\s*=', t, re.M)
            out.append((names, t))
            i += 1
            continue
        i += 1   # extern "C" braces and the like
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sdk = os.environ.get('VULKAN_SDK', '')
    ap.add_argument('--include', default=os.path.join(sdk, 'Include', 'vulkan') if sdk else None)
    ap.add_argument('--scan', action='append', default=None)
    ap.add_argument('-o', '--out', default=os.path.join(ROOT, 'src', 'render', 'vk_min.h'))
    a = ap.parse_args()
    if not a.include or not os.path.isfile(os.path.join(a.include, 'vulkan_core.h')):
        sys.exit('vkhdr: give --include, the folder of vulkan_core.h')
    scan = a.scan or [os.path.join(ROOT, 'src', 'render', 'render_vk.c')]

    core = open(os.path.join(a.include, 'vulkan_core.h'), encoding='utf-8').read().replace('\r\n', '\n')
    win32 = open(os.path.join(a.include, 'vulkan_win32.h'), encoding='utf-8').read().replace('\r\n', '\n')
    platform = open(os.path.join(a.include, 'vk_platform.h'), encoding='utf-8').read().replace('\r\n', '\n')

    cut = core.index('typedef enum VkResult {')
    pre = core[:cut]
    pre = pre[pre.index('// VK_VERSION_1_0 is a preprocessor guard'):]
    cc = platform[platform.index('#if defined(_WIN32)'):]
    cc = cc[:cc.index('#if !defined(VK_NO_STDDEF_H)')].rstrip()
    pre = pre.replace('#include "vk_platform.h"', cc + '\n#include <stddef.h>\n#include <stdint.h>')
    m = re.search(r'#define VK_HEADER_VERSION (\d+)', core)
    version = m.group(1) if m else '?'
    pre_names = set(IDENT.findall(pre))

    decls = [('core', n, t) for n, t in statements(core[cut:])] + \
            [('win32', n, t) for n, t in statements(win32[win32.index('#define VK_KHR_win32_surface 1'):])]
    by_name = {}
    for k, (_, names, t) in enumerate(decls):
        for n in names:
            by_name.setdefault(n, k)

    want = set()
    for f in scan:
        src = open(f, encoding='utf-8').read()
        src = re.sub(r'/\*.*?\*/|//[^\n]*', ' ', src, flags=re.S)
        want |= set(IDENT.findall(src))
        want |= set('PFN_' + n for n in re.findall(r'(?<![A-Za-z0-9_])vk[A-Z]\w*', src))   # loaded functions
    keep = set()
    todo = [n for n in want if n in by_name]
    missing = sorted(n for n in want if n not in by_name and n not in pre_names and not n.startswith('vk_'))
    while todo:
        k = by_name[todo.pop()]
        if k in keep:
            continue
        keep.add(k)
        names = set(decls[k][1])
        for n in IDENT.findall(decls[k][2]):
            if n not in names and n in by_name and by_name[n] not in keep:
                todo.append(n)

    o = []
    o.append('/* vk_min.h - generated by tools/vkhdr.py from the Khronos Vulkan headers (VK_HEADER_VERSION %s): the\n'
             ' * declarations render_vk.c uses, copied as they are. Do not edit: run "python tools/vkhdr.py" again.\n'
             ' *\n'
             ' * Copyright 2015-2026 The Khronos Group Inc.\n'
             ' * SPDX-License-Identifier: Apache-2.0 OR MIT\n'
             ' */\n' % version)
    o.append('#ifndef STRAWBERRYRE_VK_MIN_H\n#define STRAWBERRYRE_VK_MIN_H\n')
    o.append('#ifdef _WIN32\n#include <windows.h>   /* HWND, HINSTANCE of VkWin32SurfaceCreateInfoKHR */\n#endif\n')
    o.append(pre.rstrip() + '\n')
    where = None
    for k in sorted(keep):
        if decls[k][0] != where:
            where = decls[k][0]
            o.append('\n/* ---- from vulkan_%s.h ---- */' % where)
            if where == 'win32':
                o.append('#ifdef _WIN32')
        o.append(decls[k][2])
    if where == 'win32':
        o.append('#endif')
    o.append('\n#endif')
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(o) + '\n')
    print('vkhdr: %d declarations -> %s' % (len(keep), a.out))
    if missing:
        print('vkhdr: not in the headers (names of render_vk.c itself?): ' + ' '.join(missing))


if __name__ == '__main__':
    main()
