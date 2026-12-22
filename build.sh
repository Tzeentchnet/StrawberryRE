#!/bin/sh
# build.sh - the parts of StrawberryRE that already build on Linux (and other POSIX systems): out/disctool, the disc
# reader (src/disc; checked by tools/disctest.py), and out/ekorun, the script VM's test harness. The game itself needs a
# window, input and sound layer first (ROADMAP Phase 8). CC picks the compiler, e.g. CC="zig cc -target x86_64-linux-gnu".
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")"
CC=${CC:-cc}
FLAGS="-std=c99 -O2 -Wall -Wextra -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64"
mkdir -p out
$CC $FLAGS -o out/disctool tools/disctool.c src/inflate.c src/disc/osfile.c src/disc/image.c src/disc/iso9660.c \
    src/disc/cab.c src/disc/lzx.c src/disc/lzma.c src/disc/nsis.c src/disc/sha1.c
$CC $FLAGS -o out/ekorun src/ekorun.c src/ekovm.c -lm
echo "Done: out/disctool out/ekorun"
