/* pngread.c - png_read (png.h): a whole PNG reader with its own inflate, for the texture packs (src/texpack.c). Every
 * colour type and bit depth, tRNS and Adam7. The files come from other people: every length is checked. The chunks' CRCs
 * and the Adler-32 are not. Written for this project from RFC 1950, RFC 1951 and the PNG specification.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "png.h"

/* ---- inflate ---- */
#define FAST 10
typedef struct {
    uint16_t fast[1 << FAST];   /* symbol << 4 | length, 0 = longer than FAST bits or no code */
    uint16_t count[16], sym[288];
} Huff;

typedef struct {
    const uint8_t *p, *e;
    uint64_t bits;
    int n, bad;
} Bits;

static void refill(Bits *b)
{
    while (b->n <= 56 && b->p < b->e) b->bits |= (uint64_t)*b->p++ << b->n, b->n += 8;
}

static void drop(Bits *b, int k)
{
    if (k > b->n) b->bad = 1, b->n = 0, b->bits = 0;
    else b->bits >>= k, b->n -= k;
}

static uint32_t take(Bits *b, int k)   /* k <= 16 */
{
    if (b->n < k) refill(b);
    uint32_t v = (uint32_t)(b->bits & ((1u << k) - 1));
    drop(b, k);
    return v;
}

/* 0 = built; a code with free places is allowed (one distance code alone), one with too many is not */
static int huff_build(Huff *h, const uint8_t *len, int n)
{
    uint16_t offs[16];
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left = (left << 1) - h->count[l];
        if (left < 0) return -1;
    }
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (uint16_t)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++)
        if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
    uint32_t code = 0, at = 0;
    for (int l = 1; l <= FAST; l++, code <<= 1)
        for (int k = 0; k < h->count[l]; k++, code++, at++) {
            uint32_t r = 0;
            for (int i = 0; i < l; i++) r |= (code >> i & 1) << (l - 1 - i);
            for (; r < 1u << FAST; r += 1u << l) h->fast[r] = (uint16_t)(h->sym[at] << 4 | l);
        }
    return 0;
}

static int huff_sym(Bits *b, const Huff *h)
{
    if (b->n < 15) refill(b);
    unsigned f = h->fast[b->bits & ((1u << FAST) - 1)];
    if (f) {
        drop(b, (int)(f & 15));
        return (int)(f >> 4);
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)(b->bits >> (l - 1) & 1);
        int c = h->count[l];
        if (code - c < first) {
            drop(b, l);
            return h->sym[index + (code - first)];
        }
        index += c, first = (first + c) << 1, code <<= 1;
    }
    b->bad = 1;
    return 0;
}

/* a zlib stream into exactly out[n]; 0 = done (bytes after the n-th are not looked at) */
static int inflate_zlib(const uint8_t *src, size_t sn, uint8_t *out, size_t n)
{
    static const uint16_t lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83,
                                        99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5,
                                      5, 0 };
    static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const uint8_t dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11,
                                      12, 12, 13, 13 };
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    if (sn < 2 || (src[0] & 15) != 8 || (src[0] << 8 | src[1]) % 31 || (src[1] & 32)) return -1;
    Bits b = { src + 2, src + sn, 0, 0, 0 };
    Huff *lit = malloc(2 * sizeof *lit), *dist = lit + 1;
    if (!lit) return -1;
    size_t o = 0;
    int last = 0;
    while (!last && o < n && !b.bad) {
        last = (int)take(&b, 1);
        uint32_t type = take(&b, 2);
        uint8_t len[320];
        if (type == 0) {
            drop(&b, b.n & 7);
            uint32_t k = take(&b, 16), nk = take(&b, 16);
            if (b.bad || k != (nk ^ 0xffff)) break;
            while (k && b.n && o < n) out[o++] = (uint8_t)take(&b, 8), k--;
            if (k > n - o) k = (uint32_t)(n - o);
            if (k > (size_t)(b.e - b.p)) break;
            memcpy(out + o, b.p, k);
            o += k, b.p += k;
            continue;
        }
        if (type == 1) {
            memset(len, 8, 144), memset(len + 144, 9, 112), memset(len + 256, 7, 24), memset(len + 280, 8, 8);
            memset(len + 288, 5, 30);
            huff_build(lit, len, 288), huff_build(dist, len + 288, 30);
        } else if (type == 2) {
            int nl = (int)take(&b, 5) + 257, nd = (int)take(&b, 5) + 1, nc = (int)take(&b, 4) + 4, i = 0;
            if (nl > 286 || nd > 30) break;
            memset(len, 0, 19);
            for (int k = 0; k < nc; k++) len[order[k]] = (uint8_t)take(&b, 3);
            if (huff_build(lit, len, 19)) break;
            while (i < nl + nd && !b.bad) {
                int s = huff_sym(&b, lit), v = 0, k = 1;
                if (s < 16) v = s;
                else if (s == 16) {
                    if (!i) break;
                    v = len[i - 1], k = 3 + (int)take(&b, 2);
                } else k = s == 17 ? 3 + (int)take(&b, 3) : 11 + (int)take(&b, 7);
                if (k > nl + nd - i) break;
                memset(len + i, v, (size_t)k), i += k;
            }
            if (i < nl + nd || b.bad) break;
            if (huff_build(dist, len + nl, nd) || huff_build(lit, len, nl)) break;
        } else break;
        int end = 0;
        while (o < n && !b.bad) {
            int s = huff_sym(&b, lit);
            if (b.bad) break;
            if (s < 256) {
                out[o++] = (uint8_t)s;
                continue;
            }
            if (s == 256) {
                end = 1;
                break;
            }
            if ((s -= 257) >= 29) goto out;
            size_t l = lbase[s] + take(&b, lext[s]);
            int ds = huff_sym(&b, dist);
            if (ds >= 30) goto out;
            size_t d = dbase[ds] + take(&b, dext[ds]);
            if (b.bad || d > o) goto out;
            if (l > n - o) l = n - o;
            if (d >= l) memcpy(out + o, out + o - d, l), o += l;
            else
                for (; l; l--, o++) out[o] = out[o - d];
        }
        if (!end) break;
    }
out:
    free(lit);
    return o == n && !b.bad ? 0 : -1;
}

/* ---- the picture ---- */
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int unfilter(uint8_t *raw, size_t row, uint32_t h, size_t bpp)
{
    const uint8_t *up = NULL;
    for (uint32_t y = 0; y < h; y++, raw += row + 1) {
        uint8_t *p = raw + 1;
        switch (raw[0]) {
        case 0: break;
        case 1:
            for (size_t i = bpp; i < row; i++) p[i] = (uint8_t)(p[i] + p[i - bpp]);
            break;
        case 2:
            if (up)
                for (size_t i = 0; i < row; i++) p[i] = (uint8_t)(p[i] + up[i]);
            break;
        case 3:
            for (size_t i = 0; i < row; i++) p[i] = (uint8_t)(p[i] + ((i >= bpp ? p[i - bpp] : 0) + (up ? up[i] : 0)) / 2);
            break;
        case 4:
            for (size_t i = 0; i < row; i++) {
                int a = i >= bpp ? p[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0;
                int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
                p[i] = (uint8_t)(p[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
            }
            break;
        default: return -1;
        }
        up = p;
    }
    return 0;
}

typedef struct {
    int depth, type, nch;
    uint32_t pal[256];   /* 0xAARRGGBB */
    int has_key;
    unsigned key[3];     /* tRNS of types 0 and 2: this colour is transparent */
} Fmt;

static uint32_t pixel(const Fmt *f, const uint8_t *row, uint32_t x)
{
    unsigned c[4] = { 0, 0, 0, 0 };   /* 8 bits */
    int key = f->has_key;
    if (f->depth < 8) {
        unsigned v = row[(size_t)x * f->depth / 8] >> (8 - f->depth - x * (unsigned)f->depth % 8) & ((1u << f->depth) - 1);
        if (f->type == 3) return f->pal[v];
        key = key && v == f->key[0];
        c[0] = v * 255 / ((1u << f->depth) - 1);
    } else {
        const uint8_t *p = row + (size_t)x * f->nch * (f->depth / 8);
        for (int k = 0; k < f->nch; k++) {
            unsigned v = f->depth == 16 ? (unsigned)p[2 * k] << 8 | p[2 * k + 1] : p[k];
            if (k < 3 && key && v != f->key[k]) key = 0;
            c[k] = f->depth == 16 ? v >> 8 : v;
        }
        if (f->type == 3) return f->pal[c[0]];
    }
    unsigned a = f->type == 4 ? c[1] : f->type == 6 ? c[3] : key ? 0 : 255;
    if (f->type == 0 || f->type == 4) c[1] = c[2] = c[0];
    return a << 24 | c[0] << 16 | c[1] << 8 | c[2];
}

uint32_t *png_read(const void *data, size_t n, int max, int *w, int *h, const char **why)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    static const uint8_t pass[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 },
                                        { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };   /* x, y, dx, dy */
    const uint8_t *d = data;
    uint8_t *z = NULL, *raw = NULL;
    uint32_t *px = NULL;
    size_t zn = 0;
    *why = "not a PNG";
    if (n < 33 || memcmp(d, sig, 8) || be32(d + 8) != 13 || memcmp(d + 12, "IHDR", 4)) return NULL;
    uint32_t W = be32(d + 16), H = be32(d + 20);
    Fmt f;
    memset(&f, 0, sizeof f);
    f.depth = d[24], f.type = d[25];
    for (int i = 0; i < 256; i++) f.pal[i] = 0xff000000u;
    f.nch = f.type == 2 ? 3 : f.type == 4 ? 2 : f.type == 6 ? 4 : 1;
    int ok = f.depth == 8 || (f.depth == 16 && f.type != 3) ||
             ((f.depth == 1 || f.depth == 2 || f.depth == 4) && (f.type == 0 || f.type == 3));
    *why = "a kind of PNG that does not exist";
    if (!ok || f.type == 1 || f.type == 5 || f.type > 6 || d[26] || d[27] || d[28] > 1) return NULL;
    *why = "too big";
    if (!W || !H || W > (uint32_t)max || H > (uint32_t)max) return NULL;
    *why = "out of memory";
    if (!(z = malloc(n))) return NULL;
    for (size_t o = 33; n - o >= 12; ) {
        size_t k = be32(d + o);
        const uint8_t *t = d + o + 4, *c = d + o + 8;
        if (k > n - o - 12) break;   /* cut off: inflate finds what is missing */
        if (!memcmp(t, "IDAT", 4)) memcpy(z + zn, c, k), zn += k;
        else if (!memcmp(t, "PLTE", 4))
            for (size_t i = 0; i < k / 3 && i < 256; i++)
                f.pal[i] = 0xff000000u | (uint32_t)c[3 * i] << 16 | (uint32_t)c[3 * i + 1] << 8 | c[3 * i + 2];
        else if (!memcmp(t, "tRNS", 4)) {
            if (f.type == 3)
                for (size_t i = 0; i < k && i < 256; i++) f.pal[i] = (f.pal[i] & 0xffffff) | (uint32_t)c[i] << 24;
            else if ((f.type == 0 && k >= 2) || (f.type == 2 && k >= 6)) {
                f.has_key = 1;
                for (int i = 0; i < f.nch; i++) f.key[i] = (unsigned)c[2 * i] << 8 | c[2 * i + 1];
            }
        } else if (!memcmp(t, "IEND", 4)) break;
        o += 12 + k;
    }
    size_t bits = (size_t)f.nch * f.depth, bpp = bits < 8 ? 1 : bits / 8, total = 0;
    int np = d[28] ? 7 : 1;
    uint32_t pw[7], ph[7];
    for (int i = 0; i < np; i++) {
        pw[i] = d[28] ? (W + pass[i][2] - 1 - pass[i][0]) / pass[i][2] : W;
        ph[i] = d[28] ? (H + pass[i][3] - 1 - pass[i][1]) / pass[i][3] : H;
        if (pw[i]) total += ((pw[i] * bits + 7) / 8 + 1) * ph[i];
    }
    if (!(raw = malloc(total)) || !(px = malloc((size_t)W * H * 4))) goto fail;
    *why = "damaged";
    if (inflate_zlib(z, zn, raw, total)) goto fail;
    uint8_t *at = raw;
    for (int i = 0; i < np; i++) {
        size_t row = (pw[i] * bits + 7) / 8;
        if (!pw[i] || !ph[i]) continue;
        if (unfilter(at, row, ph[i], bpp)) goto fail;
        for (uint32_t y = 0; y < ph[i]; y++, at += row + 1) {
            uint32_t *o = px + (size_t)W * (d[28] ? pass[i][1] + y * pass[i][3] : y);
            const uint8_t *s = at + 1;
            if (d[28])
                for (uint32_t x = 0; x < pw[i]; x++) o[pass[i][0] + x * pass[i][2]] = pixel(&f, s, x);
            else if (f.type == 6 && f.depth == 8)
                for (uint32_t x = 0; x < W; x++, s += 4)
                    o[x] = (uint32_t)s[3] << 24 | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
            else
                for (uint32_t x = 0; x < W; x++) o[x] = pixel(&f, s, x);
        }
    }
    free(z), free(raw);
    *w = (int)W, *h = (int)H;
    return px;
fail:
    free(z), free(raw), free(px);
    return NULL;
}
