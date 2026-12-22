/* png.c - see png.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "png.h"

static uint32_t crc_table[256];

static uint32_t crc32_of(uint32_t c, const unsigned char *p, size_t n)
{
    if (!crc_table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t k = i;
            for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            crc_table[i] = k;
        }
    c = ~c;
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

static void put_be(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24), p[1] = (unsigned char)(v >> 16), p[2] = (unsigned char)(v >> 8),
    p[3] = (unsigned char)v;
}

static void chunk(FILE *f, const char *type, const unsigned char *data, uint32_t n)
{
    unsigned char h[8];
    put_be(h, n);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    uint32_t c = crc32_of(crc32_of(0, (const unsigned char *)type, 4), data, n);
    put_be(h, c);
    fwrite(h, 1, 4, f);
}

static int write_any(FILE *f, const void *bgra, int w, int h, size_t pitch, int alpha)
{
    size_t row = (size_t)w * (alpha ? 4 : 3) + 1, raw_n = row * h;
    unsigned char *raw = malloc(raw_n);
    size_t nblk = (raw_n + 65534) / 65535, z_n = 2 + raw_n + nblk * 5 + 4;
    unsigned char *z = malloc(z_n);
    if (!raw || !z) {
        free(raw);
        free(z);
        return -1;
    }
    for (int y = 0; y < h; y++) {
        unsigned char *o = raw + row * y;
        const unsigned char *s = (const unsigned char *)bgra + pitch * y;
        *o++ = 0;
        for (int x = 0; x < w; x++, s += 4) {
            *o++ = s[2], *o++ = s[1], *o++ = s[0];
            if (alpha) *o++ = s[3];
        }
    }
    size_t o = 0;
    z[o++] = 0x78, z[o++] = 0x01;
    uint32_t s1 = 1, s2 = 0;
    for (size_t i = 0; i < raw_n; i++) s1 = (s1 + raw[i]) % 65521, s2 = (s2 + s1) % 65521;
    for (size_t at = 0; at < raw_n; at += 65535) {
        size_t n = raw_n - at < 65535 ? raw_n - at : 65535;
        z[o++] = at + n == raw_n;
        z[o++] = (unsigned char)n, z[o++] = (unsigned char)(n >> 8);
        z[o++] = (unsigned char)~n, z[o++] = (unsigned char)(~n >> 8);
        memcpy(z + o, raw + at, n);
        o += n;
    }
    put_be(z + o, (s2 << 16) | s1);
    o += 4;
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    unsigned char ihdr[13];
    put_be(ihdr, (uint32_t)w);
    put_be(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8, ihdr[9] = alpha ? 6 : 2, ihdr[10] = ihdr[11] = ihdr[12] = 0;   /* 8-bit RGB or RGBA */
    fwrite(sig, 1, 8, f);
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, (uint32_t)o);
    chunk(f, "IEND", NULL, 0);
    free(raw);
    free(z);
    return ferror(f) ? -1 : 0;
}

int png_write(FILE *f, const void *bgra, int w, int h, size_t pitch) { return write_any(f, bgra, w, h, pitch, 0); }
int png_write_alpha(FILE *f, const void *bgra, int w, int h, size_t pitch) { return write_any(f, bgra, w, h, pitch, 1); }
