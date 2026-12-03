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
 *   extra (8 bytes): u32 pregap, u32 length in sectors. footer: u32 file-name offset, u8 wide flag. */
#include "disc.h"
#include <windows.h>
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

static int read_at(HANDLE h, uint64_t off, void *dst, DWORD n, DWORD *got)
{
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)off;
    *got = 0;
    if (!SetFilePointerEx(h, li, NULL, FILE_BEGIN)) return -1;
    return ReadFile(h, dst, n, got, NULL) ? 0 : -1;
}

static HANDLE open_ro(const wchar_t *path)
{
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static uint64_t file_size(HANDLE h)
{
    LARGE_INTEGER li;
    return GetFileSizeEx(h, &li) ? (uint64_t)li.QuadPart : 0;
}

/* data offset of a raw layout from the sync pattern + mode byte of LBA 16 (the PVD); 0 = not raw, -1 = bad mode */
static int sniff(HANDLE h, uint64_t start, uint32_t ss)
{
    uint8_t head[24];
    DWORD got;
    if (read_at(h, start + 16ull * ss, head, sizeof head, &got) || got != sizeof head) return 0;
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
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int set_layout(disc_image *im, const wchar_t *path, uint32_t ss, uint32_t off, uint64_t start, uint32_t sectors)
{
    im->h = open_ro(path);
    if (im->h == INVALID_HANDLE_VALUE) {
        im->h = NULL;
        return disc_fail(L"%ls: cannot open (error %lu)", path, GetLastError());
    }
    im->sector_size = ss;
    im->data_off = off;
    im->start = start;
    uint64_t fs = file_size(im->h);
    uint32_t in_file = fs > start ? (uint32_t)((fs - start) / ss) : 0;
    im->sectors = sectors && sectors < in_file ? sectors : in_file;
    im->raw = malloc((size_t)ss * IMG_MAX_RUN);
    if (!im->raw) return disc_fail(L"out of memory");
    return 0;
}

static int open_mds(disc_image *im, const wchar_t *mds)
{
    HANDLE h = open_ro(mds);
    if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot open (error %lu)", mds, GetLastError());
    uint64_t n = file_size(h);
    uint8_t *d = n && n < (1u << 24) ? malloc((size_t)n + 2) : NULL;
    DWORD got = 0;
    if (!d || read_at(h, 0, d, (DWORD)n, &got) || got != n) {
        CloseHandle(h);
        free(d);
        return disc_fail(L"%ls: cannot read", mds);
    }
    CloseHandle(h);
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
        wchar_t mdf[MAX_PATH];
        replace_ext(mdf, MAX_PATH, mds, L".mdf");
        if (footer && HAS(footer, 5)) {
            uint32_t no = U32(footer);
            wchar_t name[MAX_PATH] = L"";
            if (no < n) {
                if (d[footer + 4]) { /* UTF-16LE */
                    size_t k = 0;
                    for (uint32_t q = no; q + 1 < n && k < MAX_PATH - 1 && (d[q] || d[q + 1]); q += 2)
                        name[k++] = (wchar_t)U16(q);
                    name[k] = 0;
                } else {
                    MultiByteToWideChar(CP_ACP, 0, (const char *)d + no, -1, name, MAX_PATH);
                }
            }
            if (name[0] && name[0] != L'*') sibling(mdf, MAX_PATH, mds, name); /* "*.mdf" = same name as the .mds */
        }
        if (!exists(mdf)) {
            disc_fail(L"%ls: the .mdf of %ls is missing", mdf, mds);
            goto out;
        }
        if (!ss) goto bad;
        uint32_t off = 0;
        if (ss != 2048) {
            HANDLE m = open_ro(mdf);
            int s = m == INVALID_HANDLE_VALUE ? 0 : sniff(m, start, ss);
            if (m != INVALID_HANDLE_VALUE) CloseHandle(m);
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
    HANDLE h = open_ro(cue);
    if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot open", cue);
    char text[16384];
    DWORD got = 0;
    ReadFile(h, text, sizeof text - 1, &got, NULL);
    CloseHandle(h);
    text[got] = 0;
    char fname[MAX_PATH] = "";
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
            size_t len = (size_t)(e - p) < MAX_PATH - 1 ? (size_t)(e - p) : MAX_PATH - 1;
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
            wchar_t wname[MAX_PATH], path[MAX_PATH];
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, fname, -1, wname, MAX_PATH))
                MultiByteToWideChar(CP_ACP, 0, fname, -1, wname, MAX_PATH);
            sibling(path, MAX_PATH, cue, wname);
            if (set_layout(im, path, ss, off, 0, 0)) return -1;
            _snwprintf(im->desc, 299, L"%ls (.cue): %hs", base_name(path), mode);
            return 0;
        }
    }
    return disc_fail(L"%ls: no data track", cue);
}

/* headerless image: try the layouts */
static int open_raw(disc_image *im, const wchar_t *path)
{
    HANDLE h = open_ro(path);
    if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot open (error %lu)", path, GetLastError());
    static const uint32_t sizes[] = {2352, 2448, 2048};
    for (int i = 0; i < 3; i++) {
        uint32_t ss = sizes[i];
        int off;
        if (ss == 2048) {
            uint8_t vd[6];
            DWORD got;
            if (read_at(h, 16 * 2048, vd, 6, &got) || got != 6 || memcmp(vd + 1, "CD001", 5)) continue;
            off = 0;
        } else {
            off = sniff(h, 0, ss);
            if (off < 0) {
                CloseHandle(h);
                return disc_fail(L"%ls: unsupported sector mode", path);
            }
            if (!off) continue;
        }
        CloseHandle(h);
        if (set_layout(im, path, ss, (uint32_t)off, 0, 0)) return -1;
        _snwprintf(im->desc, 299, L"%ls: %u-byte sectors, data at +%d (sniffed)", base_name(path), ss, off);
        return 0;
    }
    CloseHandle(h);
    return disc_fail(L"%ls: no ISO9660 volume found as 2048, 2352 or 2448-byte sectors", path);
}

int img_open(disc_image *im, const wchar_t *path)
{
    memset(im, 0, sizeof *im);
    const wchar_t *ext = wcsrchr(base_name(path), L'.');
    ext = ext ? ext : L"";
    wchar_t other[MAX_PATH];
    if (!_wcsicmp(ext, L".mds")) return open_mds(im, path);
    if (!_wcsicmp(ext, L".mdf")) {
        replace_ext(other, MAX_PATH, path, L".mds");
        if (exists(other)) return open_mds(im, other);
    }
    if (!_wcsicmp(ext, L".cue")) return open_cue(im, path);
    if (!_wcsicmp(ext, L".ccd")) {
        replace_ext(other, MAX_PATH, path, L".img");
        if (exists(other)) return open_raw(im, other);
    }
    if (!_wcsicmp(ext, L".nrg"))
        return disc_fail(L".nrg (Nero) images are not supported yet: convert to .iso, or mount it and give the drive");
    return open_raw(im, path);
}

int img_read(disc_image *im, uint32_t lba, uint32_t count, uint8_t *out)
{
    if (!count) return 0;
    if (count > IMG_MAX_RUN || lba >= im->sectors || count > im->sectors - lba)
        return disc_fail(L"read past the end of the image (LBA %u + %u of %u)", lba, count, im->sectors);
    DWORD got;
    uint64_t off = im->start + (uint64_t)lba * im->sector_size;
    if (im->sector_size == 2048 && im->data_off == 0) {
        if (read_at(im->h, off, out, count * 2048, &got) || got != count * 2048)
            return disc_fail(L"read error at LBA %u (error %lu)", lba, GetLastError());
        return 0;
    }
    DWORD want = count * im->sector_size;
    if (read_at(im->h, off, im->raw, want, &got) || got != want)
        return disc_fail(L"read error at LBA %u (error %lu)", lba, GetLastError());
    for (uint32_t i = 0; i < count; i++)
        memcpy(out + (size_t)i * 2048, im->raw + (size_t)i * im->sector_size + im->data_off, 2048);
    return 0;
}

void img_close(disc_image *im)
{
    if (im->h) CloseHandle(im->h);
    free(im->raw);
    memset(im, 0, sizeof *im);
}
