#!/usr/bin/env python3
"""Parser for the Mocap*.ani files (motion-capture clips) of Strawberry Shortcake: The Sweet Dreams Game (Eko, 2007).

Loaded by LoadMocap 0x406ff0 (per level, into App 0x4d554c +0x38..+0x50) through 0x421130 / 0x4213d0.
See docs/FORMAT_ANI.md. Chunks, each 'TAG' + u32 size (bytes after the size), always in this order:
  BNAM  u32 ntracks, ntracks x {u32 len, len bytes (NUL counted)}     track names (-> ani+0x10/+0x14)
  ANIH  f32 fps (-> +0xc), u32 nclips (-> +0x18), nclips x {u32 nframes, f32 last, f32 duration} (-> +0x1c)
  ANIM  nclips x ntracks x u32: bits 0-7 flags (1 = position, 2 = rotation), bits 8-31 byte offset into KEYS
  KEYS  per track with data: nframes x 8-byte packed quaternion, then nframes x vec3 position (metres)
  CSTM  u32 pool size, nclips x {'CMKL', u32 len, len bytes}: per clip events (0x4aa350)
A clip is selected by animation id 1000 + clip (0x43de80); tracks are bound to model nodes by name (0x43f800).

Use as a module:  parse_ani(data) -> dict, validate(ani) -> list of problems,
                  sample(ani, clip, track, t) -> (quat or None, pos or None)   (the engine's 0x4214c0 / 0x4217d0)
Use as a script:  python tools/aniparse.py [file.ani ...]   (no arguments: every game/StrawData/*.ani)
                  --dump FILE         tracks, clips and events
                  --bind              which .ins models of each level each loaded .ani binds to (by .mb2 name)
"""
import glob
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

FLAG_POS, FLAG_ROT = 1, 2
QSCALE = 1.0 / 524288.0         # 0x4bb250 / 0x4bbf68: 21-bit signed components, 2^-19
POS_SCALE = 100.0               # 0x4bb258: metres -> engine centimetres, applied by the position sampler
LAST_MIN = 0.0016               # 0x4bbf70: a shorter last interval counts as none
LERP_DOT = 0.999                # 0x4bbda8 / 0x4bbf6c: |dot| above it -> plain lerp instead of slerp
MOCAP_BASE = 1000               # animation ids >= 1000 select clip id - 1000

# LoadMocap 0x406ff0: level index ([0x534cf0]+0x3f0, docs/VM.md 9.1) -> the files it loads, by App slot.
# Slot +0x38 is the player's clip set (SetTypeInstance type 1), +0x50 is always MocapCha.
LEVELS = ['Level_01', 'MG_01', 'Level_02', 'MG_02', 'Level_03', 'MG_03', 'Level_04', 'Level_05', 'MG_04',
          'Level_06', 'MG_05', 'Level_07', 'MG_06', 'Level_08', 'Garden', 'LvlMenu', 'LvlMenu', 'LvlMenu']
_STORY = {0x38: 'MocapCha', 0x3c: 'MocapChb', 0x40: 'Mocapbat', 0x44: 'Mocapbir', 0x48: 'MocapSbu', 0x50: 'MocapCha'}
LEVEL_FILES = {
    'Level_01': _STORY, 'Level_02': _STORY, 'MG_02': _STORY, 'Level_03': _STORY, 'Level_04': _STORY,
    'Level_05': _STORY, 'Level_06': _STORY, 'Level_07': _STORY, 'Level_08': _STORY, 'Garden': _STORY,
    'MG_01': {0x38: 'Mocapdre', 0x50: 'MocapCha'},
    'MG_06': {0x38: 'Mocapdre', 0x50: 'MocapCha'},
    'MG_03': {0x38: 'Mocapbut', 0x50: 'MocapCha'},
    'MG_04': {0x38: 'MocapCha', 0x3c: 'MocapChb', 0x4c: 'Mocaptan', 0x50: 'MocapCha'},
    'MG_05': {0x38: 'Mocapcar', 0x40: 'Mocapbat', 0x44: 'Mocapbir', 0x48: 'MocapSbu', 0x50: 'MocapCha'},
    'LvlMenu': {},
}
UNUSED = ('Mocapfin', 'Mocapint')   # on the disc, never named by the exe

# CSTM event record sizes by type (from the offsets in the data; the meaning belongs to the receiving class)
EVENT_SIZE = {0: 24, 1: 20, 6: 4, 7: 12}


def _chunks(data):
    o, out = 0, []
    while o < len(data):
        if o + 8 > len(data):
            raise EOFError('chunk header past EOF at 0x%x' % o)
        tag, n = struct.unpack_from('<4sI', data, o)
        if o + 8 + n > len(data):
            raise EOFError('chunk %r past EOF at 0x%x' % (tag, o))
        out.append((tag, data[o + 8:o + 8 + n]))
        o += 8 + n
    return out


def parse_cstm_clip(body):
    """One clip's event block: u32 n, n x {f32 time, u16 offset, u16 type}, then the records (offsets from +4)."""
    n = struct.unpack_from('<I', body)[0]
    ev = []
    for i in range(n):
        t, off, typ = struct.unpack_from('<fHH', body, 4 + 8 * i)
        size = EVENT_SIZE.get(typ)
        rec = body[4 + off:4 + off + size] if size else body[4 + off:]
        ev.append({'time': t, 'offset': off, 'type': typ, 'record': rec})
    return ev


def parse_ani(data):
    ch = _chunks(data)
    tags = [t for t, _ in ch]
    a = {'tags': tags, 'size': len(data)}
    d = dict(ch)
    b = d[b'BNAM']
    n = struct.unpack_from('<I', b)[0]
    o, names = 4, []
    for _ in range(n):
        ln = struct.unpack_from('<I', b, o)[0]
        names.append(b[o + 4:o + 4 + ln])
        o += 4 + ln
    a['bnam_consumed'] = o == len(b)
    a['raw_names'] = names
    a['names'] = [x.rstrip(b'\0').decode('latin-1') for x in names]
    h = d[b'ANIH']
    a['fps'], nclips = struct.unpack_from('<fI', h)
    a['anih_size_ok'] = len(h) == 8 + 12 * nclips
    a['clips'] = [dict(zip(('nframes', 'last', 'duration'), struct.unpack_from('<Iff', h, 8 + 12 * k)))
                  for k in range(nclips)]
    m = d[b'ANIM']
    a['anim_size_ok'] = len(m) == 4 * nclips * n
    ent = struct.unpack_from('<%dI' % (len(m) // 4), m)
    for k, c in enumerate(a['clips']):
        c['tracks'] = [{'flags': e & 0xff, 'offset': e >> 8} for e in ent[k * n:(k + 1) * n]]
    a['keys'] = d[b'KEYS']
    cs = d[b'CSTM']
    a['cstm_pool'] = struct.unpack_from('<I', cs)[0]
    o = 4
    for c in a['clips']:
        tag, ln = struct.unpack_from('<4sI', cs, o)
        c['cstm_tag'] = tag
        c['events'] = parse_cstm_clip(cs[o + 8:o + 8 + ln])
        c['cstm_len'] = ln
        o += 8 + ln
    a['cstm_consumed'] = o == len(cs)
    return a


def track_size(nframes, flags):
    return nframes * ((8 if flags & FLAG_ROT else 0) + (12 if flags & FLAG_POS else 0))


def validate(a):
    bad = []
    if a['tags'] != [b'BNAM', b'ANIH', b'ANIM', b'KEYS', b'CSTM']:
        bad.append('chunk order %r' % a['tags'])
    for k in ('bnam_consumed', 'anih_size_ok', 'anim_size_ok', 'cstm_consumed'):
        if not a[k]:
            bad.append(k)
    for i, raw in enumerate(a['raw_names']):
        if not raw.endswith(b'\0') or b'\0' in raw[:-1]:
            bad.append('name %d not one NUL-terminated string' % i)
    if len(set(a['names'])) != len(a['names']):
        bad.append('duplicate track names')
    exp = 0
    for ci, c in enumerate(a['clips']):
        if abs(c['duration'] - ((c['nframes'] - 2) / a['fps'] + c['last'])) > 1e-5:
            bad.append('clip %d: duration %g != (nframes-2)/fps + last' % (ci, c['duration']))
        if c['nframes'] < 2:
            bad.append('clip %d: %d frames' % (ci, c['nframes']))
        for ti, t in enumerate(c['tracks']):
            if t['flags'] & ~3:
                bad.append('clip %d track %d: flags 0x%x' % (ci, ti, t['flags']))
            if t['flags'] == FLAG_POS:
                bad.append('clip %d track %d: position without rotation' % (ci, ti))
            # tracks with data are packed in order; a track without data holds the running offset
            if t['offset'] != exp:
                bad.append('clip %d track %d: offset %d, expected %d' % (ci, ti, t['offset'], exp))
            exp = t['offset'] + track_size(c['nframes'], t['flags'])
        if c['cstm_tag'] != b'CMKL':
            bad.append('clip %d: CSTM tag %r' % (ci, c['cstm_tag']))
        times = [e['time'] for e in c['events']]
        if times != sorted(times):
            bad.append('clip %d: events not sorted by time' % ci)
        for e in c['events']:
            if e['type'] not in EVENT_SIZE:
                bad.append('clip %d: event type %d' % (ci, e['type']))
    if exp != len(a['keys']):
        bad.append('KEYS: %d bytes used of %d' % (exp, len(a['keys'])))
    if a['cstm_pool'] != sum(c['cstm_len'] for c in a['clips']):
        bad.append('CSTM pool %d != sum of clip sizes' % a['cstm_pool'])
    for ci, c in enumerate(a['clips']):
        for ti, t in enumerate(c['tracks']):
            if t['flags'] & FLAG_ROT:
                for f in range(c['nframes']):
                    x, y, z = decode_quat(a['keys'], t['offset'] + 8 * f)
                    if x * x + y * y + z * z > 1.0 + 1e-6:
                        bad.append('clip %d track %d frame %d: |xyz| > 1' % (ci, ti, f))
                        break
    return bad


def _s21(v):
    v &= 0x1fffff
    return v - 0x200000 if v & 0x100000 else v


def decode_quat(keys, off):
    """0x4218f0: 64 bits = x:21 | y:21 | z:21 (+1 unused low bit of the first dword... see FORMAT_ANI.md 3.2).
    Returns (x, y, z); w = sqrt(1 - x^2 - y^2 - z^2) >= 0."""
    a, b = struct.unpack_from('<II', keys, off)
    x = _s21(a >> 11)
    y = _s21(((a & 0x7ff) << 10) | (b >> 22))
    z = _s21(b)
    return x * QSCALE, y * QSCALE, z * QSCALE


def quat_at(keys, off):
    x, y, z = decode_quat(keys, off)
    return (x, y, z, math.sqrt(abs(1.0 - x * x - y * y - z * z)))


def pos_at(keys, off):
    x, y, z = struct.unpack_from('<3f', keys, off)
    return (x * POS_SCALE, y * POS_SCALE, z * POS_SCALE)


def _frame(a, c, t):
    """frame index and fraction as 0x4214c0 / 0x4217d0 compute them (no clamping, like the engine)."""
    fps = a['fps']
    f = int(math.floor(t * fps))
    r = t - f / fps
    if f == c['nframes'] - 2:
        r = r / c['last'] if c['last'] >= LAST_MIN else 0.0
    else:
        r = r * fps
    return f, r


def _slerp(q0, q1, r):
    d = sum(p * q for p, q in zip(q0, q1))
    if d > LERP_DOT:
        return tuple((1 - r) * p + r * q for p, q in zip(q0, q1))
    if d < -LERP_DOT:
        return tuple((1 - r) * p - r * q for p, q in zip(q0, q1))
    if sum((p - q) ** 2 for p, q in zip(q0, q1)) > sum((p + q) ** 2 for p, q in zip(q0, q1)):
        q1 = tuple(-q for q in q1)
        d = -d
    s = math.sqrt(abs(1 - d * d))
    th = math.atan2(s, d)
    k0, k1 = math.sin((1 - r) * th) / s, math.sin(r * th) / s
    return tuple(k0 * p + k1 * q for p, q in zip(q0, q1))


def sample(a, clip, track, t):
    """(quat (x, y, z, w) or None, position in engine units or None) of a track at time t (seconds)."""
    c = a['clips'][clip]
    tr = c['tracks'][track]
    f, r = _frame(a, c, t)
    q = p = None
    if tr['flags'] & FLAG_ROT:
        o = tr['offset'] + 8 * f
        q = _slerp(quat_at(a['keys'], o), quat_at(a['keys'], o + 8), r)
    if tr['flags'] & FLAG_POS:
        o = tr['offset'] + (8 * c['nframes'] if tr['flags'] & FLAG_ROT else 0) + 12 * f
        p0, p1 = pos_at(a['keys'], o), pos_at(a['keys'], o + 12)
        p = tuple((1 - r) * u + r * v for u, v in zip(p0, p1))
    return q, p


def frame_keys(a, clip, track):
    """The stored keys of a track: [(time, quat or None, pos or None)], at k/fps for k < nframes-1 and the last
    key at the clip duration (dropped when the last interval is shorter than LAST_MIN: the engine never shows it)."""
    c = a['clips'][clip]
    tr = c['tracks'][track]
    n = c['nframes']
    out = []
    for k in range(n):
        if k == n - 1:
            if c['last'] < LAST_MIN:
                break
            t = c['duration']
        else:
            t = k / a['fps']
        q = quat_at(a['keys'], tr['offset'] + 8 * k) if tr['flags'] & FLAG_ROT else None
        p = None
        if tr['flags'] & FLAG_POS:
            p = pos_at(a['keys'], tr['offset'] + (8 * n if tr['flags'] & FLAG_ROT else 0) + 12 * k)
        out.append((t, q, p))
    return out


def quat_matrix(q):
    """The engine's 3x3 row-vector rotation of a track quaternion (0x43e9a7 in 0x43e730): built from (-x, -y, -z, w),
    with 2/|q|^2 as the scale, and with the y and z axes swapped and negated (file space -> model space).
    Row-vector convention (v' = v . M): M[r] is row r."""
    x, y, z, w = -q[0], -q[1], -q[2], q[3]
    n = x * x + y * y + z * z + w * w
    s = 2.0 / n if n else 1.0
    xx, yy, zz = s * x * x, s * y * y, s * z * z
    xy, xz, yz = s * x * y, s * x * z, s * y * z
    wx, wy, wz = s * w * x, s * w * y, s * w * z
    return [[1 - (yy + zz), xz - wy, -(xy + wz)],
            [xz + wy, 1 - (xx + yy), -(yz - wx)],
            [-(xy - wz), -(yz + wx), 1 - (xx + zz)]]


def file_to_model(p):
    """A track position (already x100) in model space: (-x, -z, y) (0x43e909)."""
    return (-p[0], -p[2], p[1])


def f32s(words):
    return struct.unpack('<%df' % len(words), struct.pack('<%dI' % len(words), *words))


def bind_tracks(a, model, names):
    """0x43f800: node+0x28 = index of the track whose name equals the node's .mb2 name, else -1 (per node, 1-based)."""
    idx = {n: i for i, n in enumerate(a['names'])}
    return [None] + [idx.get(names[nd['id']], -1) for nd in model['nodes']]


def pose(a, clip, t, model, names, binding=None):
    """World (model-space) matrices of a model's nodes for a mocap clip at time t, as 0x43e730 computes them from an
    identity base. Returns {node (1-based): (R row-vector 3x3, translation)}; '~' nodes and nodes the walk skips get
    their parent's matrix (they are pass-through in the engine)."""
    nodes = model['nodes']
    binding = binding or bind_tracks(a, model, names)
    ident = ([[1.0, 0, 0], [0, 1.0, 0], [0, 0, 1.0]], (0.0, 0.0, 0.0))
    out = {}

    def nm(i):
        return names[nodes[i - 1]['id']]

    def walk(i, parent):
        while i != -1:
            nd = nodes[i - 1]
            if nm(i).startswith('~'):
                out[i] = parent
                walk(nd['first_child'], parent)
            elif nd['flags'] & 0x80:
                out[i] = parent
            else:
                q = p = None
                if binding[i] != -1:
                    q, p = sample(a, clip, binding[i], t)
                off = None
                if p is None:
                    j = nd['parent']
                    while j not in (-1, 0) and nm(j).startswith('~'):
                        j = nodes[j - 1]['parent']
                    if j not in (-1, 0):
                        ta, tb = f32s(nd['tail']), f32s(nodes[j - 1]['tail'])
                        off = tuple(u - v for u, v in zip(ta, tb))
                pr, pt = parent
                if q is None and p is None and off is None:
                    m = parent
                else:
                    if p is not None:
                        tr = file_to_model(p)
                    elif off is not None:
                        tr = tuple(sum(off[k] * pr[k][c] for k in range(3)) + pt[c] for c in range(3))
                    else:
                        tr = (0.0, 0.0, 0.0)
                    m = (quat_matrix(q) if q is not None else pr, tr)
                out[i] = m
                walk(nd['first_child'], m)
            i = nd['next_sibling']

    walk(model['first_top_node'], ident)
    return out


def default_files():
    return sorted(glob.glob(os.path.join('game', 'StrawData', '*.ani')), key=str.lower)


def find_ani(stem):
    for f in default_files():
        if os.path.splitext(os.path.basename(f))[0].lower() == stem.lower():
            return f
    return None


def summary(path, a):
    flags = {}
    for c in a['clips']:
        for t in c['tracks']:
            flags[t['flags']] = flags.get(t['flags'], 0) + 1
    nev = sum(len(c['events']) for c in a['clips'])
    return '%-14s %8d B  %2d tracks  %4.0f fps  %2d clips  %5.1f s  keys %7d B  tracks rot+pos/rot/none %d/%d/%d  ' \
           'events %d' % (os.path.basename(path), a['size'], len(a['names']), a['fps'], len(a['clips']),
                          sum(c['duration'] for c in a['clips']), len(a['keys']), flags.get(3, 0),
                          flags.get(2, 0), flags.get(0, 0), nev)


def dump(path):
    a = parse_ani(open(path, 'rb').read())
    print(summary(path, a))
    for i, n in enumerate(a['names']):
        fl = ''.join('PR'[0] if c['tracks'][i]['flags'] & 1 else '.' for c in a['clips'])
        print('  track %2d %-16s pos in clips: %s' % (i, n, fl))
    for ci, c in enumerate(a['clips']):
        print('  clip %2d (anim %d): %3d frames  %.3f s  last %.4f  %d events' % (
            ci, MOCAP_BASE + ci, c['nframes'], c['duration'], c['last'], len(c['events'])))
        for e in c['events']:
            words = struct.unpack_from('<%dI' % (len(e['record']) // 4), e['record'])
            print('      t=%6.3f type %d  %s' % (e['time'], e['type'], ' '.join('%08x' % w for w in words)))


def bind_report():
    """For each level, the .ins models each loaded .ani binds to: 0x43f800 sets node+0x28 to the index of the
    track with the node's exact .mb2 name, else -1."""
    import insparse
    import mb2parse
    cache = {}
    for lv in sorted(LEVEL_FILES):
        files = LEVEL_FILES[lv]
        d = os.path.join('game', 'StrawData', lv)
        if not os.path.exists(os.path.join(d, lv + '.ins')):
            continue
        ins = insparse.parse_ins(open(os.path.join(d, lv + '.ins'), 'rb').read())
        names = mb2parse.parse_mb2(open(os.path.join(d, lv + '.mb2'), 'rb').read())['names']
        print('%s: %s' % (lv, ', '.join('+0x%x %s' % kv for kv in sorted(files.items())) or 'no mocap'))
        for stem in sorted(set(files.values())):
            if stem not in cache:
                cache[stem] = parse_ani(open(find_ani(stem), 'rb').read())
            a = cache[stem]
            tracks = set(a['names'])
            hits = []
            for mi, m in enumerate(ins['models']):
                nn = {names[nd['id']] for nd in m['nodes']}
                k = len(tracks & nn)
                if k:
                    top = names[m['nodes'][0]['id']] if m['nodes'] else ''
                    hits.append((k, mi, top, len(m['instances'])))
            hits.sort(reverse=True)
            print('    %-9s %2d tracks -> %s' % (stem, len(tracks), '; '.join(
                'model %d %s (%d/%d, %d inst)' % (mi, top, k, len(tracks), ni) for k, mi, top, ni in hits[:4])
                or 'no model'))


def main(argv):
    args = argv[1:]
    if args[:1] == ['--dump']:
        for p in args[1:]:
            dump(p)
        return 0
    if args[:1] == ['--bind']:
        bind_report()
        return 0
    files = args or default_files()
    if not files:
        print('no .ani files found (run from the repository root with game/ installed)')
        return 1
    nbad = 0
    for p in files:
        a = parse_ani(open(p, 'rb').read())
        bad = validate(a)
        print(summary(p, a) + ('  OK' if not bad else ''))
        for b in bad[:10]:
            print('    ' + b)
        nbad += bool(bad)
    print('%d/%d files byte-exact with every check passing' % (len(files) - nbad, len(files)))
    return 1 if nbad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
