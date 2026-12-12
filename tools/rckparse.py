#!/usr/bin/env python3
"""Parser for the RKET resource banks of Strawberry Shortcake: The Sweet Dreams Game (Eko Software, 2007):
StrawData/<LVL>/<LVL>.rck (bank 1, the level bank) and StrawData/common.<lang> (bank 0, the common bank).

Woody Woodpecker's container (WoodyRE docs/RCK.md, HUD_TEXT.md §1) with the same four payload types. Loader
addresses (Strawberry.exe, see docs/FORMAT_RCK.md):
  0x427e50  RckLoad(path, ext, typemask): reads the file, calls the begin / load / end functions per type
  0x4283b0  RckRegister(bank, type, load, loadArg, free, freeArg, begin, beginArg, end, endArg); table 0x50af10
  0x4282c0  RckGet(ref): ref = bank<<24 | type<<16 | index
  0x428320  default load: skips an item of a type nobody registered
  0x42cf50  sound (both banks, only with a sound manager)     0x428610 / 0x4286e0  image (bank 0 / bank 1)
  0x446890  string (both banks, string pool 0x446760)       0x447030 -> 0x446d00  font (bank 0 only)
  0x4323b0  pixels of an image or a font page into an A8R8G8B8 texture (format 4)

File order (all little-endian):
  'RKET', u32 version (0), u32 stamp, u8 0, u8 bank, u8 ?, u8 0,
  u32 bytes[4] (the items of each type, 8-byte item headers included), u32 count[4], 8 x 0xAF
  items, type by type (0 sound, 1 image, 2 string, 3 font): u32 size, u32 junk, size bytes of payload
  sound  = u32 nbytes, u32 rate, u32 bits (16), u32 channels (1), PCM
  image  = i16 w, i16 h, u16 bpp (24/32), u16 alpha, w*h x u32 D3DCOLOR (B,G,R,A bytes, bottom row first;
           alpha 0 -> the engine forces A = 255)
  string = u16 glyph codes, 0-terminated (code n = glyph n-1 of the common font; FONT_CHARS gives the letters)
  font   = u32 n, u32 pages, u32 size, f32 H, f32 0, f32 B, f32 M, n x GLYPH (20 bytes), pages x size*size u32 (top row first)
  GLYPH  = f32 w, f32 adv, u16 x, u16 y, u16 w, u16 h, u16 page, u16 junk

Use as a module:  parse_rck(data) -> dict, build_rck(rck) -> bytes, validate(rck) -> list of problems,
                  decode_string(codes, lang) -> str
Use as a script:  python tools/rckparse.py [file ...]   (no arguments: every game/StrawData/*/*.rck and common.*)
                  --dump FILE                one line per item (strings decoded)
                  --export FILE [OUTDIR]     sounds as WAV, images and font pages as PNG, strings as UTF-8 text
                                             (default OUTDIR $STRAWBERRYRE_EXPORT/rck/<name>, or
                                             ~/StrawberryRE-export/rck/<name>; never the repo)
                  --chart FILE OUT.png       the font's glyphs in code order, labelled, for identifying letters
"""
import glob
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TYPES = ('sound', 'image', 'string', 'font')
PAD = b'\xaf' * 8

# Glyph code -> character, per language font (common.<lang>, the only bank with a font; level-bank strings use it
# too). Index 0 is the terminator. Identified from tools/rckparse.py --chart and checked by decoding every string.
FONT_CHARS = {
    'eng': '\0' '0123456789' '@XOCT°' ']`|[I%=/:+\'".-a ' 'QuitAreyos?nYNSE' 'LBKPhRbkwdvFGcpl'
           'gmVfMjD,(UH®)!™’' 'WJxz…q;_&ëéôZ©',
    'fra': '\0' '0123456789' '@XOCT°]`|[I%=/:+\'".-a ' 'QuiterEsû?onNSLR' 'UApylchvJdBégVmf'
           'MqbjxP,(DHK®)Fêà' 'GkèY’z!âîç;ÊÀÈôœ' '_Ww&ëZ©',
    'dan': '\0' '0123456789' '@XOCT°]`|[I%=/:+\'".-a ' 'AfslutErdike?Foæ' 'JNjVÆLGBypåSRnvh'
           'mbgMéØK,Dc(UH®)ø' 'PYw!™Å…’Wê;Ê_x&' 'ëôZzQ©',
    'nor': '\0' '0123456789' '@XOCT°]`|[I%=/:+\'".-a ' 'SluteErdsik?FoJN' 'VgBAKypåRnvhfmLM'
           'bj,(DUH®)æøcPYw™' '!ÅéG…ØÆ; _Wx&ëôZ' 'zQ©',   # 89 = a second blank glyph (no-break space)
}


def _u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def parse_rck(data):
    if len(data) < 0x38 or data[:4] != b'RKET':
        raise ValueError('not an RKET bank')
    version, stamp = struct.unpack_from('<iI', data, 4)
    if version != 0:
        raise ValueError('version %d (the loader wants 0)' % version)
    hdr = data[0x0c:0x10]
    nbytes = list(struct.unpack_from('<4I', data, 0x10))
    count = list(struct.unpack_from('<4I', data, 0x20))
    if data[0x30:0x38] != PAD:
        raise ValueError('header padding %s' % data[0x30:0x38].hex())
    p = 0x38
    items = {t: [] for t in TYPES}
    for t, name in enumerate(TYPES):
        start = p
        for i in range(count[t]):
            if p + 8 > len(data):
                raise EOFError('%s %d header past the end' % (name, i))
            size, junk = struct.unpack_from('<II', data, p)
            raw = data[p + 8:p + 8 + size]
            if len(raw) != size:
                raise EOFError('%s %d payload past the end' % (name, i))
            it = {'junk': junk, 'raw': raw}
            it.update(PAYLOAD[name](raw))
            items[name].append(it)
            p += 8 + size
        if p - start != nbytes[t]:
            raise ValueError('%s: %d bytes, header says %d' % (name, p - start, nbytes[t]))
    if p != len(data):
        raise ValueError('%d bytes after the last item' % (len(data) - p))
    return {'stamp': stamp, 'hdr': hdr, 'bank': hdr[1], 'nbytes': nbytes, 'count': count, 'items': items,
            'size': len(data)}


def _sound(raw):
    nbytes, rate, bits, channels = struct.unpack_from('<4I', raw, 0)
    if nbytes != len(raw) - 16:
        raise ValueError('sound: %d PCM bytes, payload has %d' % (nbytes, len(raw) - 16))
    return {'rate': rate, 'bits': bits, 'channels': channels, 'pcm': raw[16:]}


def _image(raw):
    w, h, bpp, alpha = struct.unpack_from('<hhHH', raw, 0)
    if len(raw) != 8 + w * h * 4:
        raise ValueError('image %dx%d: %d bytes' % (w, h, len(raw)))
    return {'w': w, 'h': h, 'bpp': bpp, 'alpha': alpha, 'pixels': raw[8:]}


def _string(raw):
    if len(raw) % 2 or raw[-2:] != b'\0\0':
        raise ValueError('string not 0-terminated u16')
    codes = struct.unpack('<%dH' % (len(raw) // 2), raw)[:-1]
    if 0 in codes:
        raise ValueError('string with an inner 0')
    return {'codes': codes}


def _font(raw):
    n, pages, size = struct.unpack_from('<3I', raw, 0)
    H, unused, B, M = struct.unpack_from('<4f', raw, 12)
    if len(raw) != 0x1c + 20 * n + pages * size * size * 4:
        raise ValueError('font: %d bytes for %d glyphs, %d pages of %d' % (len(raw), n, pages, size))
    glyphs = []
    for g in range(n):
        fw, adv, x, y, w, h, page, junk = struct.unpack_from('<2f6H', raw, 0x1c + 20 * g)
        glyphs.append({'fw': fw, 'adv': adv, 'x': x, 'y': y, 'w': w, 'h': h, 'page': page, 'junk': junk})
    o = 0x1c + 20 * n
    pagedata = [raw[o + i * size * size * 4:o + (i + 1) * size * size * 4] for i in range(pages)]
    return {'n': n, 'pages': pages, 'pagesize': size, 'H': H, 'unused': unused, 'B': B, 'M': M,
            'glyphs': glyphs, 'pagedata': pagedata}


PAYLOAD = {'sound': _sound, 'image': _image, 'string': _string, 'font': _font}


def build_rck(rck):
    """Write the bank back from the parsed items (the payloads are kept raw; this checks the container)."""
    body = []
    nbytes = []
    for name in TYPES:
        part = b''.join(struct.pack('<II', len(it['raw']), it['junk']) + it['raw'] for it in rck['items'][name])
        body.append(part)
        nbytes.append(len(part))
    return (b'RKET' + struct.pack('<iI', 0, rck['stamp']) + rck['hdr'] + struct.pack('<4I', *nbytes) +
            struct.pack('<4I', *[len(rck['items'][n]) for n in TYPES]) + PAD + b''.join(body))


def validate(rck, lang=None):
    bad = []
    bank = rck['bank']
    if bank > 16:
        bad.append('bank %d > 16' % bank)
    fonts = rck['items']['font']
    if bank == 0 and len(fonts) != 1:
        bad.append('common bank with %d fonts (MainInit 0x403ddc exits without one)' % len(fonts))
    if bank != 0 and fonts:
        bad.append('level bank with a font: nobody registers type 3 for bank 1, it would be skipped')
    for i, s in enumerate(rck['items']['sound']):
        if s['bits'] != 16 or s['channels'] != 1 or s['rate'] not in (11025, 22050, 44100):
            bad.append('sound %d: %d Hz %d bit %d ch' % (i, s['rate'], s['bits'], s['channels']))
    for i, im in enumerate(rck['items']['image']):
        if im['bpp'] not in (24, 32) or im['alpha'] not in (0, 1):
            bad.append('image %d: bpp %d alpha %d' % (i, im['bpp'], im['alpha']))
    for f in fonts:
        for g, gl in enumerate(f['glyphs']):
            if gl['fw'] != gl['w'] or gl['page'] >= f['pages'] or gl['x'] + gl['w'] > f['pagesize'] or \
                    gl['y'] + gl['h'] > f['pagesize']:
                bad.append('glyph %d: %r' % (g + 1, gl))
    if lang in FONT_CHARS and bank == 0:   # the level-bank strings are unreferenced leftovers (FORMAT_RCK.md §4)
        nglyph = len(FONT_CHARS[lang]) - 1
        for i, s in enumerate(rck['items']['string']):
            hi = [c for c in s['codes'] if c > nglyph and c != 4000]
            if hi:
                bad.append('string %d: codes %s past the %s font' % (i, hi[:5], lang))
    return bad


def decode_string(codes, lang):
    chars = FONT_CHARS.get(lang)
    out = []
    for c in codes:
        if c == 4000:
            out.append('\n')
        elif chars and c < len(chars):
            out.append(chars[c])
        else:
            out.append('{%d}' % c)
    return ''.join(out)


def bank_lang(path):
    """The language whose font decodes this bank's strings: common.<lang> itself, eng for the level banks
    (every start loads common.eng first, docs/SETUP.md; a level bank's strings are shared by all languages)."""
    ext = os.path.splitext(path)[1][1:].lower()
    return ext if ext in ('eng', 'fra', 'dan', 'nor') else 'eng'


def write_png(path, w, h, bgra, force_alpha=False, bottom_up=False):
    rows = []
    for y in (range(h - 1, -1, -1) if bottom_up else range(h)):
        row = bytearray(b'\0')
        for i in range(y * w * 4, (y + 1) * w * 4, 4):
            row += bytes((bgra[i + 2], bgra[i + 1], bgra[i], 255 if force_alpha else bgra[i + 3]))
        rows.append(bytes(row))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b''))


def write_wav(path, s):
    pcm = s['pcm']
    ba = s['channels'] * s['bits'] // 8
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' +
                struct.pack('<IHHIIHH', 16, 1, s['channels'], s['rate'], s['rate'] * ba, ba, s['bits']) +
                b'data' + struct.pack('<I', len(pcm)) + pcm)


def glyph_alpha(font, g):
    """The glyph's alpha plane as rows of bytes (the RGB of the pages is white)."""
    gl = font['glyphs'][g]
    page = font['pagedata'][gl['page']]
    S = font['pagesize']
    return tuple(bytes(page[((gl['y'] + r) * S + gl['x']) * 4 + 3 + 4 * c] for c in range(gl['w']))
                 for r in range(gl['h']))


def chart(font, path, cols=16, scale=1):
    """Every glyph in code order on a grid, white on dark grey, with the code drawn as tiny digits above it."""
    cw, ch = 50, 76
    n = font['n']
    rows = (n + cols - 1) // cols
    W, Hh = cols * cw, rows * ch
    img = bytearray([40, 40, 40, 255] * (W * Hh))
    digits = ['111101101101111', '010110010010111', '111001111100111', '111001111001111', '101101111001001',
              '111100111001111', '111100111101111', '111001001001001', '111101111101111', '111101111001111']

    def put(x, y, v):
        if 0 <= x < W and 0 <= y < Hh:
            o = (y * W + x) * 4
            img[o:o + 3] = bytes((v, v, v)) if isinstance(v, int) else v
    for g in range(n):
        ox, oy = (g % cols) * cw, (g // cols) * ch
        for k, d in enumerate(str(g + 1)):
            for b, bit in enumerate(digits[int(d)]):
                if bit == '1':
                    put(ox + 2 + k * 4 + b % 3, oy + 2 + b // 3, (60, 200, 255))
        a = glyph_alpha(font, g)
        for r, row in enumerate(a[:ch - 10]):
            for c, v in enumerate(row[:cw]):
                put(ox + c, oy + 10 + r, 40 + v * 215 // 255)
    _write_rgba(path, W, Hh, img)


def _write_rgba(path, w, h, rgba):
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    rows = b''.join(b'\0' + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def default_files():
    d = os.path.join(ROOT, 'game', 'StrawData')
    return sorted(glob.glob(os.path.join(d, '*', '*.rck'))) + sorted(glob.glob(os.path.join(d, 'common.*')))


def load(path):
    with open(path, 'rb') as f:
        return parse_rck(f.read())


def dump(path):
    rck = load(path)
    lang = bank_lang(path)
    print('%s: bank %d, stamp 0x%08x, header %s, %d sounds, %d images, %d strings, %d fonts' % (
        os.path.basename(path), rck['bank'], rck['stamp'], rck['hdr'].hex(), *rck['count']))
    for i, s in enumerate(rck['items']['sound']):
        print('  sound  %3d  %5d Hz %2d bit %d ch %7.3f s' % (i, s['rate'], s['bits'], s['channels'],
                                                           len(s['pcm']) / (s['rate'] * s['bits'] // 8 * s['channels'])))
    for i, im in enumerate(rck['items']['image']):
        print('  image  %3d  %3dx%-3d bpp %d alpha %d' % (i, im['w'], im['h'], im['bpp'], im['alpha']))
    for i, s in enumerate(rck['items']['string']):
        print('  string %3d  %s' % (i, decode_string(s['codes'], lang).encode('unicode_escape').decode('ascii')
                                     if lang in FONT_CHARS else list(s['codes'])))
    for f in rck['items']['font']:
        print('  font       %d glyphs, %d pages of %d, H %g B %g M %g' % (f['n'], f['pages'], f['pagesize'],
                                                                         f['H'], f['B'], f['M']))


def export(path, out):
    rck = load(path)
    lang = bank_lang(path)
    os.makedirs(out, exist_ok=True)
    for i, s in enumerate(rck['items']['sound']):
        write_wav(os.path.join(out, 'sound_%03d.wav' % i), s)
    for i, im in enumerate(rck['items']['image']):
        write_png(os.path.join(out, 'image_%03d.png' % i), im['w'], im['h'], im['pixels'], not im['alpha'], True)
    for f in rck['items']['font']:
        for p, data in enumerate(f['pagedata']):
            write_png(os.path.join(out, 'font_page%d.png' % p), f['pagesize'], f['pagesize'], data)
        chart(f, os.path.join(out, 'font_chart.png'))
    if rck['items']['string']:
        with open(os.path.join(out, 'strings.txt'), 'w', encoding='utf-8') as f:
            for i, s in enumerate(rck['items']['string']):
                f.write('%d\t%s\n' % (i, decode_string(s['codes'], lang).replace('\n', '\\n')))
    print('%s -> %s: %d sounds, %d images, %d strings, %d fonts' % (os.path.basename(path), out, *rck['count']))


def main(argv):
    if argv[:1] == ['--dump']:
        dump(argv[1])
        return 0
    if argv[:1] == ['--export']:
        name = os.path.basename(argv[1]).replace('.', '_')
        base = os.environ.get('STRAWBERRYRE_EXPORT') or os.path.join(os.path.expanduser('~'), 'StrawberryRE-export')
        export(argv[1], argv[2] if len(argv) > 2 else os.path.join(base, 'rck', name))
        return 0
    if argv[:1] == ['--chart']:
        chart(load(argv[1])['items']['font'][0], argv[2])
        return 0
    files = argv or default_files()
    if not files:
        print('no .rck banks (install the game into game/ first, see docs/BUILDING.md)')
        return 1
    failed = 0
    for path in files:
        name = os.path.basename(path)
        with open(path, 'rb') as f:
            data = f.read()
        try:
            rck = parse_rck(data)
            bad = validate(rck, bank_lang(path))
            if build_rck(rck) != data:
                bad.append('rebuild differs')
        except (ValueError, EOFError) as e:
            print('FAIL %-14s %s' % (name, e))
            failed += 1
            continue
        print('%-4s %-14s bank %d  sounds %3d  images %3d  strings %3d  fonts %d' % (
            'FAIL' if bad else 'ok', name, rck['bank'], *rck['count']))
        for b in bad[:10]:
            print('         ' + b)
        failed += bool(bad)
    print('%d/%d banks byte-exact and every check passes' % (len(files) - failed, len(files)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
