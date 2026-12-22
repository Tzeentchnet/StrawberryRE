/* lzx.c - the LZX decompressor of Microsoft cabinets, one 32 KB frame (one CFDATA) at a time.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Written for this project from Microsoft's published description of the format ("Microsoft LZX Data Compression
 * Format", and [MS-PATCH] for the block details):
 *   bits      16-bit little-endian words, taken from the top bit down; every frame starts on a fresh word
 *   stream    1 bit "E8 translation", then 32 bits of its file size when set; once, at the start of the folder
 *   block     3 bits type (1 verbatim, 2 aligned offset, 3 stored), 24 bits size in output bytes; may span frames
 *   trees     code lengths, coded as differences (mod 17) from the block's before, through a 20-symbol pre-tree
 *   main tree 256 literals, then position slot * 8 + length header; 249-symbol length tree; three repeated offsets
 *   E8        after decoding, the operand of each 0xE8 byte is turned from an absolute address back to a relative one
 * A match never crosses a frame and never reaches before the folder's first byte. */
#include "disc.h"
#include <stdlib.h>
#include <string.h>

enum { FRAME = 32768, MAIN_MAX = 256 + 50 * 8, LEN_SYMS = 249, FAST = 11, MAXBITS = 16 };

typedef struct tree {
    uint16_t fast[1 << FAST]; /* symbol << 5 | length; 0 = longer than FAST bits, or no code */
    uint16_t count[MAXBITS + 1], sym[MAIN_MAX];
} tree;

struct lzx {
    uint8_t *win;
    uint32_t size, pos;       /* the window (a power of two) and the next place in it */
    uint64_t total;           /* bytes decoded so far */
    int slots, started, bad;
    uint32_t e8_size;         /* 0 = no translation */
    uint32_t r[3];
    int type;
    uint32_t left;            /* bytes left in the current block */
    int odd;                  /* the current stored block is followed by a padding byte */
    uint8_t main_len[MAIN_MAX], len_len[LEN_SYMS];
    tree main, len, aligned, pre;
    const uint8_t *p, *e;     /* the frame's input */
    uint64_t bits;            /* the low nb bits are valid, the next bit on top */
    int nb, over;             /* over: words read past the end, as zeros */
    uint32_t base[50];
    uint8_t extra[50];
};

lzx *lzx_new(int window_bits)
{
    if (window_bits < 15 || window_bits > 21) return NULL;
    lzx *z = calloc(1, sizeof *z);
    if (!z) return NULL;
    z->size = 1u << window_bits;
    z->win = malloc(z->size);
    if (!z->win) {
        free(z);
        return NULL;
    }
    z->slots = window_bits == 21 ? 50 : window_bits == 20 ? 42 : window_bits * 2;
    z->r[0] = z->r[1] = z->r[2] = 1;
    for (int i = 0, b = 0; i < 50; i++) {
        z->base[i] = (uint32_t)b;
        z->extra[i] = (uint8_t)(i < 4 ? 0 : i / 2 - 1 > 17 ? 17 : i / 2 - 1);
        b += 1 << z->extra[i];
    }
    return z;
}

void lzx_free(lzx *z)
{
    if (z) free(z->win);
    free(z);
}

/* --- bits --------------------------------------------------------------------------------------------------------- */
static inline void need(lzx *z, int k) /* k <= 32 */
{
    while (z->nb < k) {
        uint32_t w = 0;
        if (z->e - z->p >= 2) w = (uint32_t)z->p[0] | (uint32_t)z->p[1] << 8, z->p += 2;
        else if (++z->over > 4) z->bad = 1; /* the decoder looks ahead, but not that far */
        z->bits = z->bits << 16 | w;
        z->nb += 16;
    }
}

static inline uint32_t take(lzx *z, int k)
{
    if (!k) return 0;
    need(z, k);
    z->nb -= k;
    return (uint32_t)(z->bits >> z->nb & ((1ull << k) - 1));
}

/* --- trees -------------------------------------------------------------------------------------------------------- */
/* 0 = built. All lengths 0 is an empty tree (allowed as long as nothing is read with it); else the code must be full,
 * or be a single symbol */
static int build(tree *t, const uint8_t *len, int n)
{
    uint16_t offs[MAXBITS + 2];
    memset(t, 0, sizeof *t);
    int used = 0;
    for (int i = 0; i < n; i++) t->count[len[i]]++, used += len[i] != 0;
    t->count[0] = 0;
    int32_t left = 1;
    offs[1] = 0;
    for (int l = 1; l <= MAXBITS; l++) {
        left = left * 2 - t->count[l];
        if (left < 0) return -1;
        offs[l + 1] = (uint16_t)(offs[l] + t->count[l]);
    }
    if (left && used > 1) return -1;
    for (int i = 0; i < n; i++)
        if (len[i]) t->sym[offs[len[i]]++] = (uint16_t)i;
    uint32_t at = 0, k = 0;
    for (int l = 1; l <= FAST; l++)
        for (int j = 0; j < t->count[l]; j++, k++)
            for (uint32_t c = 0; c < 1u << (FAST - l); c++) t->fast[at++] = (uint16_t)(t->sym[k] << 5 | l);
    return 0;
}

static inline int symbol(lzx *z, const tree *t)
{
    need(z, MAXBITS);
    uint32_t f = t->fast[z->bits >> (z->nb - FAST) & ((1u << FAST) - 1)];
    if (f) {
        z->nb -= (int)(f & 31);
        return (int)(f >> 5);
    }
    uint32_t v = (uint32_t)(z->bits >> (z->nb - MAXBITS)) & 0xffff, first = 0, index = 0;
    for (int l = 1; l <= MAXBITS; l++) {
        uint32_t code = v >> (MAXBITS - l), c = t->count[l];
        if (code - first < c) {
            z->nb -= l;
            return t->sym[index + code - first];
        }
        index += c;
        first = (first + c) << 1;
    }
    z->bad = 1;
    return 0;
}

static int read_lengths(lzx *z, uint8_t *len, int from, int to)
{
    uint8_t pl[20];
    for (int i = 0; i < 20; i++) pl[i] = (uint8_t)take(z, 4);
    if (build(&z->pre, pl, 20)) return -1;
    for (int i = from; i < to && !z->bad;) {
        int s = symbol(z, &z->pre), run = 1, v = 0;
        if (s == 17) run = 4 + (int)take(z, 4);
        else if (s == 18) run = 20 + (int)take(z, 5);
        else if (s == 19) {
            run = 4 + (int)take(z, 1);
            s = symbol(z, &z->pre);
            if (s > 16) return -1;
            v = (len[i] + 17 - s) % 17;
        } else v = (len[i] + 17 - s) % 17;
        if (run > to - i) return -1;
        memset(len + i, v, (size_t)run);
        i += run;
    }
    return z->bad ? -1 : 0;
}

static int block_start(lzx *z)
{
    z->type = (int)take(z, 3);
    z->left = take(z, 24);
    if (z->type == 1 || z->type == 2) {
        if (z->type == 2) {
            uint8_t al[8];
            for (int i = 0; i < 8; i++) al[i] = (uint8_t)take(z, 3);
            if (build(&z->aligned, al, 8)) return -1;
        }
        int n = 256 + z->slots * 8;
        if (read_lengths(z, z->main_len, 0, 256) || read_lengths(z, z->main_len, 256, n) ||
            build(&z->main, z->main_len, n) || read_lengths(z, z->len_len, 0, LEN_SYMS) ||
            build(&z->len, z->len_len, LEN_SYMS))
            return -1;
        return 0;
    }
    if (z->type != 3) return -1;
    /* 1 to 16 bits of padding, then three offsets and the bytes themselves */
    if (z->nb % 16 == 0) need(z, z->nb + 16), z->nb -= 16;
    z->nb -= z->nb % 16;
    if (z->over) return -1;
    z->p -= z->nb / 8;
    z->nb = 0;
    if (z->e - z->p < 12) return -1;
    for (int i = 0; i < 3; i++, z->p += 4)
        z->r[i] = (uint32_t)z->p[0] | (uint32_t)z->p[1] << 8 | (uint32_t)z->p[2] << 16 | (uint32_t)z->p[3] << 24;
    z->odd = z->left & 1;
    return 0;
}

/* --- a frame ------------------------------------------------------------------------------------------------------ */
static int coded(lzx *z, uint32_t run)
{
    uint8_t *w = z->win;
    uint32_t mask = z->size - 1, pos = z->pos;
    uint64_t total = z->total;
    while (run) {
        int s = symbol(z, &z->main);
        if (z->bad) return -1;
        if (s < 256) {
            w[pos++ & mask] = (uint8_t)s;
            total++;
            run--;
            continue;
        }
        s -= 256;
        uint32_t len = (uint32_t)(s & 7) + 2, off;
        if (len == 9) len += (uint32_t)symbol(z, &z->len);
        int slot = s >> 3;
        if (slot < 3) {
            off = z->r[slot];
            z->r[slot] = z->r[0];
        } else {
            int x = z->extra[slot];
            off = z->base[slot] - 2;
            if (z->type == 2 && x >= 3) {
                off += take(z, x - 3) << 3;
                off += (uint32_t)symbol(z, &z->aligned);
            } else {
                off += take(z, x);
            }
            z->r[2] = z->r[1];
            z->r[1] = z->r[0];
        }
        z->r[0] = off;
        if (z->bad || len > run || !off || off > total || off > z->size) return -1;
        run -= len;
        total += len;
        uint32_t from = pos - off;
        if ((pos & mask) + len <= z->size && (from & mask) + len <= z->size && off >= len) {
            /* memmove: from nearly a whole window back, the source starts just after the destination and overlaps it */
            memmove(w + (pos & mask), w + (from & mask), len);
            pos += len;
        } else {
            for (; len; len--) w[pos++ & mask] = w[from++ & mask];
        }
    }
    z->pos = pos & mask;
    z->total = total;
    return 0;
}

static void undo_e8(const lzx *z, uint8_t *d, uint32_t n, uint64_t start)
{
    if (!z->e8_size || start >= (uint64_t)FRAME * 32768 || n <= 10) return;
    for (uint32_t i = 0; i < n - 10; i++) {
        if (d[i] != 0xe8) continue;
        uint8_t *q = d + i + 1;
        int64_t cur = (int64_t)start + i;
        int64_t a = (int32_t)((uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24);
        if (a >= -cur && a < (int64_t)z->e8_size) {
            uint32_t rel = (uint32_t)(a >= 0 ? a - cur : a + (int64_t)z->e8_size);
            for (int k = 0; k < 4; k++) q[k] = (uint8_t)(rel >> (8 * k));
        }
        i += 4;
    }
}

int lzx_frame(lzx *z, const uint8_t *in, size_t in_size, uint8_t *out, uint32_t n)
{
    if (z->bad || !n || n > FRAME || (z->total & (FRAME - 1))) return -1; /* only the last frame may be short */
    uint64_t start = z->total;
    uint32_t from = z->pos;
    z->p = in;
    z->e = in + in_size;
    z->bits = 0;
    z->nb = z->over = 0;
    if (!z->started) {
        z->started = 1;
        if (take(z, 1)) z->e8_size = take(z, 32);
    }
    for (uint32_t left = n; left;) {
        if (!z->left) {
            if (block_start(z) || z->bad) goto corrupt;
            if (!z->left) continue;
        }
        uint32_t run = z->left < left ? z->left : left;
        if (z->type == 3) {
            if ((size_t)(z->e - z->p) < run) goto corrupt;
            memcpy(z->win + z->pos, z->p, run); /* frames are aligned in the window, so it never wraps here */
            z->p += run;
            z->pos = (z->pos + run) & (z->size - 1);
            z->total += run;
        } else if (coded(z, run)) {
            goto corrupt;
        }
        z->left -= run;
        if (z->type == 3 && !z->left && z->odd && z->p < z->e) z->p++;
        left -= run;
    }
    memcpy(out, z->win + from, n);
    undo_e8(z, out, n, start);
    return 0;
corrupt:
    z->bad = 1;
    return -1;
}
