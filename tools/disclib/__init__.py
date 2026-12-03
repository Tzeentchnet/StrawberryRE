# disclib - read the game's disc image without mounting or unpacking it.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   image.py    sector readers: .mds/.mdf, .iso, .bin/.cue, .img/.ccd, raw-sector sniffing
#   iso9660.py  ISO9660 + Joliet file system over a sector reader; a plain folder or drive behind the same interface
#   cab.py      Microsoft Cabinet listing (extraction goes through expand.exe / 7-Zip, see discscan.py)
#   nsis.py     NSIS 2.x installer: firstheader, solid/non-solid LZMA/zlib, header blocks, the install script, files
#
# Everything reads lazily and streams: the 559 MB DATA1.CAB is never copied to read its directory.
