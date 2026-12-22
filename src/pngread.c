/* pngread.c - png_read (png.h): a whole PNG reader (inflate: src/inflate.c), for the texture packs (src/texpack.c). Every
 * colour type and bit depth, tRNS and Adam7. The files come from other people: every length is checked. The chunks' CRCs
 * and the Adler-32 are not. Written for this project from RFC 1950 and the PNG specification.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "inflate.h"
#include "png.h"

/* a zlib stream into exactly out[n]; 0 = done */
static int inflate_zlib(const uint8_t *src, size_t sn, uint8_t *out, size_t n)
{
    if (sn < 2 || (src[0] & 15) != 8 || (src[0] << 8 | src[1]) % 31 || (src[1] & 32)) return -1;
    return inflate_raw(src + 2, sn - 2, out, 0, n);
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
