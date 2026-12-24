/* avi.c - the game's videos: AVI (RIFF) reader, Cinepak decoder, MS-ADPCM decoder (avi.h, docs/VIDEO.md).
 * The Cinepak bitstream: a frame header (flags, size, width, height, strip count), then strips, each with its own
 * V4 and V1 codebooks (256 entries of four Y and one U, V; or four Y alone) updated in full or by a bit mask, and a
 * vector chunk that codes the strip's 4 x 4 blocks as one V1 entry (each Y covers 2 x 2 pixels), four V4 entries
 * (one per 2 x 2 quarter) or, in inter chunks, nothing (the block stays). Colour: R = Y + 2V, G = Y - U/2 - V,
 * B = Y + 2U. MS-ADPCM: blocks of a 7-byte header per channel (predictor, delta, two samples) and 4-bit codes, the
 * high nibble first (left, then right).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "avi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STRIPS 32

typedef struct {
    uint32_t v4[256][4], v1[256][4];   /* BGRA, the four pixels of each entry */
} Strip;

struct Avi {
    FILE *f;
    int w, h;
    double fps;
    int nframe;
    uint64_t *voff;    /* each video chunk's data: offset in the file, size in vsize */
    uint32_t *vsize;
    int cur;           /* the frame in pic, -1 none */
    uint32_t *pic;
    uint8_t *buf;
    uint32_t bufsz;
    Strip strip[MAX_STRIPS];
    int16_t *pcm;
    uint32_t pcm_frames;
    int channels, rate;
};

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t be24(const uint8_t *p) { return (uint32_t)p[0] << 16 | p[1] << 8 | p[2]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int clip8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* ---- Cinepak ---- */

static void codebook(uint32_t (*cb)[4], int id, const uint8_t *d, const uint8_t *end)
{
    int n = id & 4 ? 4 : 6;   /* 4: Y only (grey) */
    uint32_t flag = 0, mask = 0;
    for (int i = 0; i < 256; i++) {
        if (id & 1) {   /* a partial update: one bit per entry, 32 at a time */
            if (!(mask >>= 1)) {
                if (d + 4 > end) return;
                flag = be32(d), d += 4, mask = 0x80000000u;
            }
            if (!(flag & mask)) continue;
        }
        if (d + n > end) return;
        int u = 0, v = 0;
        if (n == 6) u = (int8_t)d[4], v = (int8_t)d[5];
        for (int k = 0; k < 4; k++) {
            int y = d[k];
            int r = clip8(y + 2 * v), g = clip8(y - u / 2 - v), b = clip8(y + 2 * u);
            cb[i][k] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
        d += n;
    }
}

static int vectors(Avi *a, const Strip *s, int id, int x1, int y1, int x2, int y2, const uint8_t *d,
                   const uint8_t *end)
{
    uint32_t flag = 0, mask = 0;
    for (int y = y1; y < y2; y += 4) {
        for (int x = x1; x < x2; x += 4) {
            if (id & 1) {   /* inter: a bit says whether the block is coded */
                if (!(mask >>= 1)) {
                    if (d + 4 > end) return -1;
                    flag = be32(d), d += 4, mask = 0x80000000u;
                }
                if (!(flag & mask)) continue;
            }
            int v4 = 0;
            if (!(id & 2)) {   /* not V1-only: a bit says V4 (1) or V1 (0) */
                if (!(mask >>= 1)) {
                    if (d + 4 > end) return -1;
                    flag = be32(d), d += 4, mask = 0x80000000u;
                }
                v4 = (flag & mask) != 0;
            }
            uint32_t px[16];
            if (v4) {
                if (d + 4 > end) return -1;
                for (int q = 0; q < 4; q++) {   /* the quarters: top-left, top-right, bottom-left, bottom-right */
                    const uint32_t *e = s->v4[d[q]];
                    int qx = (q & 1) * 2, qy = (q >> 1) * 2;
                    px[qy * 4 + qx] = e[0], px[qy * 4 + qx + 1] = e[1];
                    px[(qy + 1) * 4 + qx] = e[2], px[(qy + 1) * 4 + qx + 1] = e[3];
                }
                d += 4;
            } else {
                if (d + 1 > end) return -1;
                const uint32_t *e = s->v1[*d++];
                for (int k = 0; k < 16; k++) px[k] = e[((k >> 3) & 1) * 2 + ((k >> 1) & 1)];
            }
            for (int r = 0; r < 4 && y + r < a->h; r++)
                for (int c = 0; c < 4 && x + c < a->w; c++) a->pic[(size_t)(y + r) * a->w + x + c] = px[r * 4 + c];
        }
    }
    return 0;
}

static int cinepak(Avi *a, const uint8_t *d, uint32_t size)
{
    if (size < 10) return size == 0 ? 0 : -1;   /* an empty chunk repeats the frame */
    const uint8_t *end = d + size;
    int flags = d[0], nstrip = (int)be16(d + 8);
    if (nstrip > MAX_STRIPS) nstrip = MAX_STRIPS;
    d += 10;
    int y0 = 0;
    for (int i = 0; i < nstrip; i++) {
        if (d + 12 > end) return -1;
        Strip *s = &a->strip[i];
        int y1 = (int)be16(d + 4), x1 = (int)be16(d + 6), y2 = (int)be16(d + 8), x2 = (int)be16(d + 10);
        if (!y1) y1 = y0, y2 = y0 + (int)be16(d + 8);   /* 0: relative to the strip before */
        int32_t ssize = (int32_t)be24(d + 1) - 12;
        if (ssize < 0) return -1;
        d += 12;
        const uint8_t *send = d + ssize > end ? end : d + ssize;
        if (i > 0 && !(flags & 1)) memcpy(s, s - 1, sizeof *s);   /* the codebooks of the strip before */
        if (x2 > a->w) x2 = a->w;
        if (y2 > a->h) y2 = a->h;
        for (const uint8_t *p = d; p + 4 <= send;) {
            int id = p[0];
            uint32_t csize = be24(p + 1);
            if (csize < 4) break;
            csize -= 4;
            p += 4;
            const uint8_t *cend = p + csize > send ? send : p + csize;
            if (id >= 0x20 && id <= 0x27) codebook(id & 2 ? s->v1 : s->v4, id, p, cend);
            else if (id >= 0x30 && id <= 0x32) {
                if (vectors(a, s, id, x1, y1, x2, y2, p, cend)) return -1;
                break;
            }
            p += (csize + 1) & ~1u;
        }
        d = send;
        y0 = y2;
    }
    return 0;
}

/* ---- MS-ADPCM ---- */

static const int k_adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };

typedef struct {
    int ch, align, spb, ncoef;
    int16_t coef[32][2];
} Adpcm;

/* one block of n bytes into out; returns the frames written */
static uint32_t adpcm_block(const Adpcm *f, const uint8_t *d, uint32_t n, int16_t *out)
{
    int ch = f->ch;
    if (n < (uint32_t)(7 * ch)) return 0;
    int pred[2], delta[2], s1[2], s2[2];
    for (int c = 0; c < ch; c++) {
        pred[c] = d[c] < f->ncoef ? d[c] : 0;
        delta[c] = (int16_t)rd16(d + ch + 2 * c);
        s1[c] = (int16_t)rd16(d + 3 * ch + 2 * c);
        s2[c] = (int16_t)rd16(d + 5 * ch + 2 * c);
    }
    uint32_t o = 0;
    for (int c = 0; c < ch; c++) out[o * ch + c] = (int16_t)s2[c];
    o++;
    for (int c = 0; c < ch; c++) out[o * ch + c] = (int16_t)s1[c];
    o++;
    uint32_t nib = (n - 7 * ch) * 2, maxn = (uint32_t)(f->spb - 2) * ch;
    if (nib > maxn) nib = maxn;
    const uint8_t *p = d + 7 * ch;
    for (uint32_t i = 0; i < nib; i++) {
        int c = ch == 2 ? (int)(i & 1) : 0;
        int code = i & 1 ? p[i >> 1] & 15 : p[i >> 1] >> 4;
        int sc = code & 8 ? code - 16 : code;
        int v = (s1[c] * f->coef[pred[c]][0] + s2[c] * f->coef[pred[c]][1]) >> 8;
        v += sc * delta[c];
        v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
        s2[c] = s1[c], s1[c] = v;
        delta[c] = (k_adapt[code] * delta[c]) >> 8;
        if (delta[c] < 16) delta[c] = 16;
        out[o * ch + c] = (int16_t)v;
        if (c == ch - 1) o++;
    }
    return o;
}

/* ---- the file ---- */

void avi_close(Avi *a)
{
    if (!a) return;
    if (a->f) fclose(a->f);
    free(a->voff), free(a->vsize), free(a->pic), free(a->buf), free(a->pcm);
    free(a);
}

static void seterr(char *err, size_t n, const char *s) { if (err && n) snprintf(err, n, "%s", s); }

Avi *avi_open(const wchar_t *path, int *missing, char *err, size_t errsz)
{
    if (missing) *missing = 0;
    FILE *f = _wfopen(path, L"rb");
    if (!f) {
        if (missing) *missing = 1;
        seterr(err, errsz, "not found");
        return NULL;
    }
    Avi *a = calloc(1, sizeof *a);
    uint8_t *audio = NULL;
    size_t naudio = 0, capaudio = 0;
    int cap = 0, vstream = -1, astream = -1, nstream = 0;
    double vscale = 0, vrate = 0;
    Adpcm ad;
    memset(&ad, 0, sizeof ad);
    uint8_t h[12];
    if (!a) goto fail;
    a->f = f, a->cur = -1;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "AVI ", 4)) {
        seterr(err, errsz, "not an AVI file");
        goto fail;
    }
    _fseeki64(f, 0, SEEK_END);
    uint64_t fend = (uint64_t)_ftelli64(f), riff_end = 8 + (uint64_t)rd32(h + 4);
    if (riff_end > fend) riff_end = fend;
    /* a flat walk: LISTs (hdrl, strl, movi, rec) are entered, other chunks read or skipped */
    uint64_t pos = 12;
    const char *why = NULL;
    while (pos + 8 <= riff_end) {
        _fseeki64(f, (int64_t)pos, SEEK_SET);
        if (fread(h, 1, 8, f) != 8) break;
        uint32_t sz = rd32(h + 4);
        if (!memcmp(h, "LIST", 4)) {
            pos += 12;
            continue;
        }
        uint64_t data = pos + 8;
        pos = data + sz + (sz & 1);
        if (!memcmp(h, "strh", 4) && sz >= 32) {
            uint8_t b[32];
            if (fread(b, 1, 32, f) != 32) break;
            if (!memcmp(b, "vids", 4) && vstream < 0) vstream = nstream, vscale = rd32(b + 20), vrate = rd32(b + 24);
            else if (!memcmp(b, "auds", 4) && astream < 0) astream = nstream;
            nstream++;
        } else if (!memcmp(h, "strf", 4) && nstream > 0) {
            uint8_t b[256];
            uint32_t n = sz < sizeof b ? sz : sizeof b;
            if (fread(b, 1, n, f) != n) break;
            if (nstream - 1 == vstream && n >= 20) {
                a->w = (int)rd32(b + 4), a->h = (int)rd32(b + 8);
                if (a->h < 0) a->h = (int)(0u - (uint32_t)a->h);   /* the lowest int stays below 0: refused below */
                if (memcmp(b + 16, "cvid", 4) && memcmp(b + 16, "CVID", 4)) why = "the video is not Cinepak";
            } else if (nstream - 1 == astream && n >= 16) {
                int tag = rd16(b);
                ad.ch = rd16(b + 2), a->rate = (int)rd32(b + 4), ad.align = rd16(b + 12);
                if (tag != 2 || n < 22 || ad.ch < 1 || ad.ch > 2 || ad.align < 7 * ad.ch) why = "the sound is not MS-ADPCM";
                else {
                    ad.spb = rd16(b + 18), ad.ncoef = rd16(b + 20);
                    if (ad.spb < 2) why = "bad MS-ADPCM header";   /* a block's header alone holds two samples */
                    if (ad.ncoef > 32) ad.ncoef = 32;
                    for (int i = 0; i < ad.ncoef && 22 + 4 * i + 4 <= (int)n; i++)
                        ad.coef[i][0] = (int16_t)rd16(b + 22 + 4 * i), ad.coef[i][1] = (int16_t)rd16(b + 24 + 4 * i);
                }
            }
        } else if (h[2] == 'd' && (h[3] == 'c' || h[3] == 'b') && h[0] - '0' == vstream / 10 &&
                   h[1] - '0' == vstream % 10) {
            if (a->nframe == cap) {
                cap = cap ? cap * 2 : 1024;
                uint64_t *o = realloc(a->voff, cap * sizeof *o);
                uint32_t *s = o ? realloc(a->vsize, cap * sizeof *s) : NULL;
                if (o) a->voff = o;
                if (!s) goto oom;
                a->vsize = s;
            }
            a->voff[a->nframe] = data, a->vsize[a->nframe++] = sz;
            if (sz > a->bufsz) a->bufsz = sz;
        } else if (h[2] == 'w' && h[3] == 'b' && astream >= 0 && h[0] - '0' == astream / 10 &&
                   h[1] - '0' == astream % 10 && !why) {
            if (naudio + sz > capaudio) {
                capaudio = (naudio + sz) * 2;
                uint8_t *n = realloc(audio, capaudio);
                if (!n) goto oom;
                audio = n;
            }
            if (fread(audio + naudio, 1, sz, f) != sz) break;
            naudio += sz;
        }
    }
    if (why) {
        seterr(err, errsz, why);
        goto fail;
    }
    if (vstream < 0 || a->w <= 0 || a->h <= 0 || a->w > 4096 || a->h > 4096 || !a->nframe) {
        seterr(err, errsz, "no video stream");
        goto fail;
    }
    a->fps = vscale > 0 && vrate > 0 ? vrate / vscale : 15;
    if (!(a->pic = calloc((size_t)a->w * a->h, 4)) || !(a->buf = malloc(a->bufsz ? a->bufsz : 1))) goto oom;
    for (size_t i = 0; i < (size_t)a->w * a->h; i++) a->pic[i] = 0xFF000000u;
    if (naudio && ad.ch) {
        a->channels = ad.ch;
        size_t nblock = (naudio + ad.align - 1) / ad.align;
        if (!(a->pcm = malloc(nblock * ad.spb * ad.ch * sizeof *a->pcm))) goto oom;
        for (size_t i = 0; i < nblock; i++) {
            size_t o = i * ad.align, n = naudio - o < (size_t)ad.align ? naudio - o : (size_t)ad.align;
            a->pcm_frames += adpcm_block(&ad, audio + o, (uint32_t)n, a->pcm + (size_t)a->pcm_frames * ad.ch);
        }
    }
    free(audio);
    return a;
oom:
    seterr(err, errsz, "out of memory");
fail:
    free(audio);
    if (a) avi_close(a);
    else fclose(f);
    return NULL;
}

int avi_width(const Avi *a) { return a->w; }
int avi_height(const Avi *a) { return a->h; }
int avi_frames(const Avi *a) { return a->nframe; }
double avi_fps(const Avi *a) { return a->fps; }

double avi_duration(const Avi *a)
{
    double v = a->nframe / a->fps, s = a->rate > 0 ? (double)a->pcm_frames / a->rate : 0;
    return v > s ? v : s;
}

const uint32_t *avi_frame(Avi *a, int n)
{
    if (n >= a->nframe) n = a->nframe - 1;
    if (n < 0) n = 0;
    if (n < a->cur) a->cur = -1;
    while (a->cur < n) {
        int k = a->cur + 1;
        uint32_t sz = a->vsize[k];
        if (_fseeki64(a->f, (int64_t)a->voff[k], SEEK_SET) || fread(a->buf, 1, sz, a->f) != sz) return NULL;
        if (cinepak(a, a->buf, sz)) return NULL;
        a->cur = k;
    }
    return a->pic;
}

const int16_t *avi_pcm(const Avi *a, uint32_t *frames, int *channels, int *rate)
{
    if (frames) *frames = a->pcm_frames;
    if (channels) *channels = a->channels;
    if (rate) *rate = a->rate;
    return a->pcm;
}
