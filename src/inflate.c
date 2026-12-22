/* inflate.c - raw deflate (RFC 1951), for the PNG reader (src/pngread.c) and MSZIP cabinets (src/disc/cab.c). The data
 * comes from other people's files: every length is checked. Written for this project from the RFC.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "inflate.h"

#include <stdlib.h>
#include <string.h>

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

int inflate_raw(const uint8_t *src, size_t sn, uint8_t *out, size_t o, size_t n)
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
    Bits b = { src, src + sn, 0, 0, 0 };
    Huff *lit = malloc(2 * sizeof *lit), *dist = lit + 1;
    if (!lit) return -1;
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
