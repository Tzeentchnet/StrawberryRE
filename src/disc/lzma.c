/* lzma.c - raw LZMA decoder (5 props bytes, then the range-coded stream), whole output in memory.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Written from the LZMA specification (Igor Pavlov's lzma-specification.txt / LzmaSpec.cpp, public domain). Used for
 * the solid NSIS payload of Setup.exe (~40 MB unpacked), which has neither an end marker nor a stored size: decoding
 * stops at the end marker if there is one, otherwise when the input runs out, and the symbol that ran past the end is
 * dropped. The callers know the real sizes from the data's own structure. */
#include "disc.h"
#include <stdlib.h>
#include <string.h>

typedef uint16_t prob;
#define PROB_INIT 1024 /* (1 << 11) / 2 */

typedef struct rc {
    const uint8_t *in;
    size_t pos, size;
    uint32_t range, code;
    int overflow, corrupt;
} rc;

static uint8_t rc_byte(rc *r)
{
    if (r->pos < r->size) return r->in[r->pos++];
    r->overflow = 1;
    return 0;
}

static void rc_norm(rc *r)
{
    if (r->range < (1u << 24)) {
        r->range <<= 8;
        r->code = (r->code << 8) | rc_byte(r);
    }
}

static unsigned rc_bit(rc *r, prob *p)
{
    uint32_t bound = (r->range >> 11) * *p;
    unsigned bit;
    if (r->code < bound) {
        r->range = bound;
        *p += (prob)(((1u << 11) - *p) >> 5);
        bit = 0;
    } else {
        r->range -= bound;
        r->code -= bound;
        *p -= (prob)(*p >> 5);
        bit = 1;
    }
    rc_norm(r);
    return bit;
}

static uint32_t rc_direct(rc *r, unsigned n)
{
    uint32_t res = 0;
    do {
        r->range >>= 1;
        r->code -= r->range;
        uint32_t t = 0u - (r->code >> 31);
        r->code += r->range & t;
        if (r->code == r->range) r->corrupt = 1;
        rc_norm(r);
        res = (res << 1) + (t + 1);
    } while (--n);
    return res;
}

static unsigned tree(rc *r, prob *probs, unsigned bits)
{
    unsigned m = 1;
    for (unsigned i = 0; i < bits; i++) m = (m << 1) + rc_bit(r, &probs[m]);
    return m - (1u << bits);
}

static unsigned tree_rev(rc *r, prob *probs, unsigned bits)
{
    unsigned m = 1, sym = 0;
    for (unsigned i = 0; i < bits; i++) {
        unsigned bit = rc_bit(r, &probs[m]);
        m = (m << 1) + bit;
        sym |= bit << i;
    }
    return sym;
}

typedef struct lenc { prob choice, choice2, low[16][8], mid[16][8], high[256]; } lenc;

static unsigned len_decode(rc *r, lenc *l, unsigned ps)
{
    if (!rc_bit(r, &l->choice)) return tree(r, l->low[ps], 3);
    if (!rc_bit(r, &l->choice2)) return 8 + tree(r, l->mid[ps], 3);
    return 16 + tree(r, l->high, 8);
}

static void init_probs(prob *p, size_t n)
{
    for (size_t i = 0; i < n; i++) p[i] = PROB_INIT;
}

typedef struct model {
    prob is_match[12 << 4], is_rep[12], is_rep_g0[12], is_rep_g1[12], is_rep_g2[12], is_rep0_long[12 << 4];
    prob pos_slot[4][64], pos_dec[115], align[16];
    lenc len, rep_len;
} model;

int lzma_decode_all(const uint8_t *in, size_t in_size, uint8_t **out_p, size_t *out_size)
{
    if (in_size < 5 + 5) return disc_fail(L"LZMA stream too short");
    unsigned d = in[0];
    if (d >= 9 * 5 * 5) return disc_fail(L"bad LZMA properties byte");
    unsigned lc = d % 9, lp = (d / 9) % 5, pb = d / 45;
    model *m = malloc(sizeof *m);
    size_t nlit = (size_t)0x300 << (lc + lp);
    prob *lit = malloc(nlit * sizeof *lit);
    size_t cap = in_size * 4 + (1 << 20), n = 0;
    uint8_t *out = malloc(cap);
    if (!m || !lit || !out) {
        free(m), free(lit), free(out);
        return disc_fail(L"out of memory");
    }
    init_probs((prob *)m, sizeof *m / sizeof(prob));
    init_probs(lit, nlit);

    rc r = {in + 5, 0, in_size - 5, 0xffffffffu, 0, 0, 0};
    int bad_start = rc_byte(&r) != 0;
    for (int i = 0; i < 4; i++) r.code = (r.code << 8) | rc_byte(&r);
    if (bad_start || r.code == r.range) {
        free(m), free(lit), free(out);
        return disc_fail(L"corrupt LZMA stream (bad first bytes)");
    }

    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    unsigned state = 0;
    int rc_ret = 0;
    for (;;) {
        size_t sym_start = n;
        if (cap - n < 300) {
            size_t nc = cap * 2;
            uint8_t *o = realloc(out, nc);
            if (!o) {
                rc_ret = disc_fail(L"out of memory");
                break;
            }
            out = o;
            cap = nc;
        }
        unsigned ps = (unsigned)n & ((1u << pb) - 1);
        if (!rc_bit(&r, &m->is_match[(state << 4) + ps])) {
            unsigned prev = n ? out[n - 1] : 0;
            prob *p = lit + 0x300 * (size_t)(((n & ((1u << lp) - 1)) << lc) + (prev >> (8 - lc)));
            unsigned s = 1;
            if (state >= 7) {
                if (rep0 >= n) break;
                unsigned mb = out[n - rep0 - 1];
                do {
                    unsigned mbit = (mb >> 7) & 1;
                    mb <<= 1;
                    unsigned bit = rc_bit(&r, &p[((1 + mbit) << 8) + s]);
                    s = (s << 1) | bit;
                    if (mbit != bit) break;
                } while (s < 0x100);
            }
            while (s < 0x100) s = (s << 1) | rc_bit(&r, &p[s]);
            if (r.overflow) { n = sym_start; break; }
            out[n++] = (uint8_t)s;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        unsigned len;
        if (rc_bit(&r, &m->is_rep[state])) {
            if (!n) break;
            if (!rc_bit(&r, &m->is_rep_g0[state])) {
                if (!rc_bit(&r, &m->is_rep0_long[(state << 4) + ps])) {
                    if (r.overflow || rep0 >= n) { n = sym_start; break; }
                    state = state < 7 ? 9 : 11;
                    out[n] = out[n - rep0 - 1];
                    n++;
                    continue;
                }
            } else {
                uint32_t dist;
                if (!rc_bit(&r, &m->is_rep_g1[state])) {
                    dist = rep1;
                } else {
                    if (!rc_bit(&r, &m->is_rep_g2[state])) {
                        dist = rep2;
                    } else {
                        dist = rep3;
                        rep3 = rep2;
                    }
                    rep2 = rep1;
                }
                rep1 = rep0;
                rep0 = dist;
            }
            len = len_decode(&r, &m->rep_len, ps);
            state = state < 7 ? 8 : 11;
        } else {
            rep3 = rep2;
            rep2 = rep1;
            rep1 = rep0;
            len = len_decode(&r, &m->len, ps);
            state = state < 7 ? 7 : 10;
            unsigned ls = len < 3 ? len : 3;
            unsigned slot = tree(&r, m->pos_slot[ls], 6);
            uint32_t dist;
            if (slot < 4) {
                dist = slot;
            } else {
                unsigned nd = (slot >> 1) - 1;
                dist = (2u | (slot & 1)) << nd;
                if (slot < 14) {
                    dist += tree_rev(&r, m->pos_dec + dist - slot, nd);
                } else {
                    dist += rc_direct(&r, nd - 4) << 4;
                    dist += tree_rev(&r, m->align, 4);
                }
            }
            rep0 = dist;
            if (rep0 == 0xffffffffu) break; /* end marker */
        }
        len += 2;
        if (r.overflow || rep0 >= n) { n = sym_start; break; }
        if (cap - n < len) {
            size_t nc = cap * 2 + len;
            uint8_t *o = realloc(out, nc);
            if (!o) {
                rc_ret = disc_fail(L"out of memory");
                break;
            }
            out = o;
            cap = nc;
        }
        for (unsigned i = 0; i < len; i++, n++) out[n] = out[n - rep0 - 1];
    }
    free(m);
    free(lit);
    /* r.corrupt is not checked: without an end marker the last, dropped symbol is decoded from the padding */
    if (rc_ret || !n) {
        free(out);
        return rc_ret ? rc_ret : disc_fail(L"corrupt LZMA stream");
    }
    *out_p = out;
    *out_size = n;
    return 0;
}
