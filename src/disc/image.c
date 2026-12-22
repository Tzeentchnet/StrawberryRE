/* image.c - sector readers for CD images (port of tools/disclib/image.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * LBA 0 is the first sector of the data track (MSF 00:02:00). Layouts:
 *   cooked 2048 (.iso)                                    user data at 0
 *   raw 2352, Mode 1 (.bin, .img, .mdf)                   sync(12) header(4) data(2048) EDC/ECC(288)  -> data at 16
 *   raw 2352, Mode 2 Form 1                               sync(12) header(4) subheader(8) data(2048)  -> data at 24
 *   raw 2352 + 96 subchannel = 2448 (.mdf, some .img)     as raw, then 96 bytes of P-W subchannel
 * Alcohol .mds layout (libmirage's image-mds notes, checked on this disc's .mds):
 *   0x00 "MEDIA DESCRIPTOR", 0x50 u32 offset of the session blocks
 *   session block: i32 start, i32 end, u16 number, u8 blocks (+10), u8 lead-in blocks, u16 first, u16 last track,
 *                  u32 0, u32 offset of the data blocks (+20)
 *   data block (80 bytes): u8 mode, u8 subchannel, u8 adr/ctl, u8 tno, u8 point, ..., u32 extra offset (+12),
 *                  u16 sector size (+16), ..., u32 start sector (+36), u64 start offset in .mdf (+40), u32 file count,
 *                  u32 footer offset (+52)
 *   extra (8 bytes): u32 pregap, u32 length in sectors. footer: u32 file-name offset, u8 wide flag.
 * Nero .nrg layout (libmirage's image-nrg notes; everything big-endian): the tracks' data first, then a list of chunks,
 *   its offset in the last bytes: "NER5" + u64 (12 bytes) or, before Nero 5.5, "NERO" + u32 (8 bytes)
 *   chunk: 4-byte name, u32 size, data; "END!" closes the list
 *   DAOX (disc at once): 22 bytes, then 42 a track: ISRC (12), u16 sector size, u8 mode, 3 bytes, u64 offset of the
 *                  pregap, u64 of the track (LBA 0), u64 of its end. DAOI is the same with u32 offsets (30 a track)
 *   ETN2 (track at once): 32 a track: u64 offset, u64 size, u32 mode, u32 LBA, 8 bytes. ETNF: with u32 (20 a track)
 *   mode: 0, 2 = 2048; 3 = 2336; 5, 6 = 2352; 7 = audio; 0x0f, 0x11 = 2352 + 96; 0x10 = audio + 96 */
#include "disc.h"
#include "osfile.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

wchar_t disc_err[512];

int disc_fail(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf(disc_err, 511, fmt, ap);
    disc_err[511] = 0;
    va_end(ap);
    return -1;
}

static const uint8_t SYNC[12] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};

/* data offset of a raw layout from the sync pattern + mode byte of LBA 16 (the PVD); 0 = not raw, -1 = bad mode */
static int sniff(void *h, uint64_t start, uint32_t ss)
{
    uint8_t head[24];
    if (osf_read_at(h, start + 16ull * ss, head, sizeof head) != sizeof head) return 0;
    if (memcmp(head, SYNC, 12)) return 0;
    if (head[15] == 1) return 16;
    if (head[15] == 2) return 24; /* Mode 2 Form 1; Form 2 sectors are never file-system data */
    return -1;
}

static const wchar_t *base_name(const wchar_t *p)
{
    const wchar_t *b = p;
    for (; *p; p++)
        if (*p == L'\\' || *p == L'/') b = p + 1;
    return b;
}

static void replace_ext(wchar_t *dst, size_t n, const wchar_t *path, const wchar_t *ext)
{
    wcsncpy(dst, path, n - 1);
    dst[n - 1] = 0;
    wchar_t *dot = wcsrchr(dst, L'.');
    if (dot && dot > base_name(dst)) *dot = 0;
    wcsncat(dst, ext, n - wcslen(dst) - 1);
}

static void sibling(wchar_t *dst, size_t n, const wchar_t *of, const wchar_t *name)
{
    size_t dir = (size_t)(base_name(of) - of);
    if (dir >= n) dir = n - 1;
    wcsncpy(dst, of, dir);
    dst[dir] = 0;
    wcsncat(dst, name, n - wcslen(dst) - 1);
}

static int exists(const wchar_t *p)
{
    return osf_kind(p) == OSF_FILE;
}

static int set_layout(disc_image *im, const wchar_t *path, uint32_t ss, uint32_t off, uint64_t start, uint32_t sectors)
{
    im->h = osf_open(path);
    if (!im->h) return disc_fail(L"%ls: cannot open (error %lu)", path, osf_error());
    im->sector_size = ss;
    im->data_off = off;
    im->start = start;
    uint64_t fs = osf_size(im->h);
    uint32_t in_file = fs > start ? (uint32_t)((fs - start) / ss) : 0;
    im->sectors = sectors && sectors < in_file ? sectors : in_file;
    im->raw = malloc((size_t)ss * IMG_MAX_RUN);
    if (!im->raw) return disc_fail(L"out of memory");
    return 0;
}

static int open_mds(disc_image *im, const wchar_t *mds)
{
    void *h = osf_open(mds);
    if (!h) return disc_fail(L"%ls: cannot open (error %lu)", mds, osf_error());
    uint64_t n = osf_size(h);
    uint8_t *d = n && n < (1u << 24) ? malloc((size_t)n + 2) : NULL;
    if (!d || osf_read_at(h, 0, d, (size_t)n) != n) {
        osf_close(h);
        free(d);
        return disc_fail(L"%ls: cannot read", mds);
    }
    osf_close(h);
    d[n] = d[n + 1] = 0;
#define U16(o) ((uint32_t)d[o] | (uint32_t)d[(o) + 1] << 8)
#define U32(o) (U16(o) | U16((o) + 2) << 16)
#define HAS(o, len) ((uint64_t)(o) + (len) <= n)
    int rc = -1;
    if (n < 0x54 || memcmp(d, "MEDIA DESCRIPTOR", 16)) {
        disc_fail(L"%ls: not an Alcohol .mds", mds);
        goto out;
    }
    uint32_t sess = U32(0x50);
    if (!HAS(sess, 24)) goto bad;
    uint32_t nblocks = d[sess + 10], blk = U32(sess + 20);
    for (uint32_t i = 0; i < nblocks; i++) {
        uint32_t b = blk + 80 * i;
        if (!HAS(b, 80)) goto bad;
        uint32_t mode = d[b], sub = d[b + 1], point = d[b + 4];
        if (point != 1) continue; /* 0xA0..0xA2 = lead-in entries; only track 1 matters */
        uint32_t extra = U32(b + 12), ss = U16(b + 16), footer = U32(b + 52);
        uint64_t start = (uint64_t)U32(b + 40) | (uint64_t)U32(b + 44) << 32;
        uint32_t pregap = 0, length = 0;
        if (extra && HAS(extra, 8)) {
            pregap = U32(extra);
            length = U32(extra + 4);
        }
        wchar_t mdf[OSF_PATH];
        replace_ext(mdf, OSF_PATH, mds, L".mdf");
        if (footer && HAS(footer, 5)) {
            uint32_t no = U32(footer);
            wchar_t name[OSF_PATH] = L"";
            if (no < n) {
                if (d[footer + 4]) { /* UTF-16LE */
                    size_t k = 0;
                    for (uint32_t q = no; q + 1 < n && k < OSF_PATH - 1 && (d[q] || d[q + 1]); q += 2)
                        name[k++] = (wchar_t)U16(q);
                    name[k] = 0;
                } else {
                    osf_from_local((const char *)d + no, strlen((const char *)d + no), name, OSF_PATH);
                }
            }
            if (name[0] && name[0] != L'*') sibling(mdf, OSF_PATH, mds, name); /* "*.mdf" = same name as the .mds */
        }
        if (!exists(mdf)) {
            disc_fail(L"%ls: the .mdf of %ls is missing", mdf, mds);
            goto out;
        }
        if (!ss) goto bad;
        uint32_t off = 0;
        if (ss != 2048) {
            void *m = osf_open(mdf);
            int s = m ? sniff(m, start, ss) : 0;
            if (m) osf_close(m);
            if (s <= 0) {
                disc_fail(L"%ls: sector 16 has no Mode 1/2 sync pattern at sector size %u", mdf, ss);
                goto out;
            }
            off = (uint32_t)s;
        }
        if (set_layout(im, mdf, ss, off, start, length)) goto out;
        _snwprintf(im->desc, 299, L"%ls (Alcohol .mds): track 1 mode 0x%02x, %u-byte sectors (%ls), data at +%u, "
                   L"%u sectors, pregap %u", base_name(mdf), mode, ss,
                   sub == 0 ? L"no subchannel" : sub == 8 ? L"96-byte interleaved subchannel" : L"other subchannel",
                   off, im->sectors, pregap);
        rc = 0;
        goto out;
    }
    disc_fail(L"%ls: no data track 1", mds);
    goto out;
bad:
    disc_fail(L"%ls: truncated or corrupt .mds", mds);
out:
    free(d);
    return rc;
#undef U16
#undef U32
#undef HAS
}

/* .cue: the first data track of the first FILE */
static int open_cue(disc_image *im, const wchar_t *cue)
{
    void *h = osf_open(cue);
    if (!h) return disc_fail(L"%ls: cannot open", cue);
    char text[16384];
    size_t got = osf_read_at(h, 0, text, sizeof text - 1);
    osf_close(h);
    text[got] = 0;
    char fname[OSF_PATH] = "";
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!_strnicmp(line, "FILE", 4) && (line[4] == ' ' || line[4] == '\t')) {
            char *p = line + 5;
            while (*p == ' ') p++;
            char *e;
            if (*p == '"') {
                e = strchr(++p, '"');
            } else {
                e = strchr(p, ' ');
            }
            if (!e) continue;
            size_t len = (size_t)(e - p) < OSF_PATH - 1 ? (size_t)(e - p) : OSF_PATH - 1;
            memcpy(fname, p, len);
            fname[len] = 0;
        } else if (!_strnicmp(line, "TRACK", 5) && fname[0]) {
            char mode[32] = "";
            int num;
            if (sscanf(line + 5, "%d %31s", &num, mode) != 2) continue;
            uint32_t ss, off;
            if (!_stricmp(mode, "AUDIO")) continue;
            else if (!_stricmp(mode, "MODE1/2048")) ss = 2048, off = 0;
            else if (!_stricmp(mode, "MODE1/2352")) ss = 2352, off = 16;
            else if (!_stricmp(mode, "MODE2/2352")) ss = 2352, off = 24;
            else if (!_stricmp(mode, "MODE2/2336")) ss = 2336, off = 8;
            else return disc_fail(L"%ls: unsupported track mode %hs", cue, mode);
            wchar_t wname[OSF_PATH], path[OSF_PATH];
            if (!osf_from_utf8(fname, strlen(fname), wname, OSF_PATH))
                osf_from_local(fname, strlen(fname), wname, OSF_PATH);
            sibling(path, OSF_PATH, cue, wname);
            if (set_layout(im, path, ss, off, 0, 0)) return -1;
            _snwprintf(im->desc, 299, L"%ls (.cue): %hs", base_name(path), mode);
            return 0;
        }
    }
    return disc_fail(L"%ls: no data track", cue);
}

static uint64_t be(const uint8_t *p, int n)
{
    uint64_t v = 0;
    while (n--) v = v << 8 | *p++;
    return v;
}

/* .nrg: the first data track */
static int open_nrg(disc_image *im, const wchar_t *path)
{
    void *h = osf_open(path);
    if (!h) return disc_fail(L"%ls: cannot open (error %lu)", path, osf_error());
    uint64_t n = osf_size(h), at = 0, end = 0;
    uint8_t t[12];
    if (n >= 12 && osf_read_at(h, n - 12, t, 12) == 12) {
        if (!memcmp(t, "NER5", 4)) at = be(t + 4, 8), end = n - 12;
        else if (!memcmp(t + 4, "NERO", 4)) at = be(t + 8, 4), end = n - 8;
    }
    int rc = -1;
    if (!end) {
        disc_fail(L"%ls: not a Nero image (no NER5 or NERO at its end)", path);
        goto out;
    }
    for (int k = 0; k < 1000 && at < end && end - at >= 8; k++) {
        uint8_t c[8], d[22 + 99 * 42];
        if (osf_read_at(h, at, c, 8) != 8) break;
        uint64_t size = be(c + 4, 4);
        if (!memcmp(c, "END!", 4) || size > end - at - 8) break;
        int dao = !memcmp(c, "DAOX", 4) ? 8 : !memcmp(c, "DAOI", 4) ? 4 : 0;
        int tao = !memcmp(c, "ETN2", 4) ? 8 : !memcmp(c, "ETNF", 4) ? 4 : 0, w = dao + tao;
        size_t head = dao ? 22 : 0, each = dao ? 18 + 3 * (size_t)dao : 2 * (size_t)tao + (tao == 8 ? 16 : 12);
        size_t got = !w ? 0 : osf_read_at(h, at + 8, d, size < sizeof d ? (size_t)size : sizeof d);
        at += 8 + size;
        for (size_t p = head; w && p + each <= got; p += each) {
            const uint8_t *q = d + p;
            uint32_t mode = dao ? q[14] : q[2 * w + 3];
            uint64_t start = dao ? be(q + 18 + w, w) : be(q, w), stop = dao ? be(q + 18 + 2 * w, w) : start + be(q + w, w);
            if (mode == 7 || mode == 0x10) continue; /* audio */
            uint32_t ss = mode == 3 ? 2336 : mode == 5 || mode == 6 ? 2352 : mode == 0xf || mode == 0x11 ? 2448 : 2048;
            if (dao && be(q + 12, 2)) ss = (uint32_t)be(q + 12, 2);
            int off = ss == 2048 ? 0 : ss == 2336 ? 8 : 16;
            if (ss != 2048 && ss != 2336 && (ss < 2352 || (off = sniff(h, start, ss)) <= 0)) {
                disc_fail(L"%ls: sector 16 has no Mode 1/2 sync pattern at sector size %u", path, ss);
                goto out;
            }
            if (stop <= start || stop > n) {
                disc_fail(L"%ls: the track runs past the end of the file: truncated or corrupt .nrg", path);
                goto out;
            }
            if (set_layout(im, path, ss, (uint32_t)off, start, (uint32_t)((stop - start) / ss))) goto out;
            _snwprintf(im->desc, 299, L"%ls (Nero .nrg, %ls): mode 0x%02x, %u-byte sectors, data at +%d, %u sectors",
                       base_name(path), dao ? L"disc at once" : L"track at once", mode, ss, off, im->sectors);
            rc = 0;
            goto out;
        }
    }
    disc_fail(L"%ls: no data track in the Nero image", path);
out:
    osf_close(h);
    return rc;
}

/* headerless image: try the layouts */
static int open_raw(disc_image *im, const wchar_t *path)
{
    void *h = osf_open(path);
    if (!h) return disc_fail(L"%ls: cannot open (error %lu)", path, osf_error());
    static const uint32_t sizes[] = {2352, 2448, 2048};
    for (int i = 0; i < 3; i++) {
        uint32_t ss = sizes[i];
        int off;
        if (ss == 2048) {
            uint8_t vd[6];
            if (osf_read_at(h, 16 * 2048, vd, 6) != 6 || memcmp(vd + 1, "CD001", 5)) continue;
            off = 0;
        } else {
            off = sniff(h, 0, ss);
            if (off < 0) {
                osf_close(h);
                return disc_fail(L"%ls: unsupported sector mode", path);
            }
            if (!off) continue;
        }
        osf_close(h);
        if (set_layout(im, path, ss, (uint32_t)off, 0, 0)) return -1;
        _snwprintf(im->desc, 299, L"%ls: %u-byte sectors, data at +%d (sniffed)", base_name(path), ss, off);
        return 0;
    }
    osf_close(h);
    return disc_fail(L"%ls: no ISO9660 volume found as 2048, 2352 or 2448-byte sectors", path);
}

int img_open(disc_image *im, const wchar_t *path)
{
    memset(im, 0, sizeof *im);
    const wchar_t *ext = wcsrchr(base_name(path), L'.');
    ext = ext ? ext : L"";
    wchar_t other[OSF_PATH];
    if (!_wcsicmp(ext, L".mds")) return open_mds(im, path);
    if (!_wcsicmp(ext, L".mdf")) {
        replace_ext(other, OSF_PATH, path, L".mds");
        if (exists(other)) return open_mds(im, other);
    }
    if (!_wcsicmp(ext, L".cue")) return open_cue(im, path);
    if (!_wcsicmp(ext, L".ccd")) {
        replace_ext(other, OSF_PATH, path, L".img");
        if (exists(other)) return open_raw(im, other);
    }
    if (!_wcsicmp(ext, L".nrg"))
        return open_nrg(im, path);
    return open_raw(im, path);
}

int img_read(disc_image *im, uint32_t lba, uint32_t count, uint8_t *out)
{
    if (!count) return 0;
    if (count > IMG_MAX_RUN || lba >= im->sectors || count > im->sectors - lba)
        return disc_fail(L"read past the end of the image (LBA %u + %u of %u)", lba, count, im->sectors);
    uint64_t off = im->start + (uint64_t)lba * im->sector_size;
    if (im->sector_size == 2048 && im->data_off == 0) {
        if (osf_read_at(im->h, off, out, count * 2048) != count * 2048)
            return disc_fail(L"read error at LBA %u (error %lu)", lba, osf_error());
        return 0;
    }
    size_t want = (size_t)count * im->sector_size;
    if (osf_read_at(im->h, off, im->raw, want) != want)
        return disc_fail(L"read error at LBA %u (error %lu)", lba, osf_error());
    for (uint32_t i = 0; i < count; i++)
        memcpy(out + (size_t)i * 2048, im->raw + (size_t)i * im->sector_size + im->data_off, 2048);
    return 0;
}

void img_close(disc_image *im)
{
    if (im->h) osf_close(im->h);
    free(im->raw);
    memset(im, 0, sizeof *im);
}
