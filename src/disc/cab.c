/* cab.c - Microsoft Cabinet extraction: stored, MSZIP (src/inflate.c) and LZX (lzx.c) folders.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The cabinet is read straight from the source (a file inside the disc image, or a file on a drive/folder) through
 * disc_file, so the 559 MB DATA1.CAB is never copied to a temporary file. Output files are written to <dest>.partial,
 * hashed as they are written, and renamed when they are complete. The layout is described in tools/disclib/cab.py.
 * (Until step 196 this went through Windows' cabinet.dll; both gave the same files.) */
#include "disc.h"
#include "osfile.h"
#include "../inflate.h"
#include <stdlib.h>
#include <string.h>

enum { BLOCK = 32768, WINDOW = 32768 };

typedef struct cab_folder { uint32_t off; uint32_t blocks; uint32_t type; } cab_folder;

typedef struct cab {
    disc_file f;
    const wchar_t *path;
    int reserve;              /* bytes before each block's data */
    cab_folder fo;            /* the folder being read */
    uint32_t next;            /* its next block */
    uint64_t at;              /* place of buf's first byte in the folder's output */
    uint32_t len;             /* bytes in buf */
    lzx *z;
    uint8_t in[65536 + 256];
    uint8_t out[WINDOW + BLOCK]; /* MSZIP: the 32 KB before, then the block; else the block at WINDOW */
    uint32_t hist;            /* bytes of history that end at out[WINDOW] */
} cab;

static uint32_t u16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }

static int corrupt(const cab *c, const wchar_t *what)
{
    return disc_fail(L"%ls: corrupt cabinet or read error (%ls)", c->path, what);
}

/* the 32-bit words XORed; one to three bytes left over go in with the first one on top */
static uint32_t checksum(const uint8_t *p, size_t n, uint32_t v)
{
    for (; n >= 4; n -= 4, p += 4) v ^= u32(p);
    uint32_t t = 0;
    while (n--) t = t << 8 | *p++;
    return v ^ t;
}

static int folder_open(cab *c, cab_folder fo)
{
    uint32_t kind = fo.type & 15;
    lzx_free(c->z);
    c->z = NULL;
    c->fo = fo;
    c->next = 0;
    c->at = 0;
    c->len = c->hist = 0;
    if (kind == 3) {
        int bits = (int)(fo.type >> 8 & 31);
        if (!(c->z = lzx_new(bits))) return disc_fail(L"%ls: LZX window 2^%d: not valid, or out of memory", c->path, bits);
    } else if (kind > 1) {
        return disc_fail(L"%ls: compression type %u is not supported", c->path, kind);
    }
    return df_seek(&c->f, fo.off);
}

/* the folder's next block into out + WINDOW */
static int folder_block(cab *c)
{
    uint8_t *h = c->in, *o = c->out + WINDOW;
    size_t head = 8 + (size_t)c->reserve;
    c->at += c->len;
    c->len = 0;
    if (c->next == c->fo.blocks) return corrupt(c, L"a file runs past the end of its folder");
    if (df_read(&c->f, h, head) != head) return corrupt(c, L"cut off");
    uint32_t sum = u32(h), cb = u16(h + 4), n = u16(h + 6);
    if (n > BLOCK || !n) return corrupt(c, L"block size");
    if (df_read(&c->f, h + head, cb) != cb) return corrupt(c, L"cut off");
    const uint8_t *d = h + head;
    if (sum && sum != checksum(h + 4, head - 4, checksum(d, cb, 0))) return corrupt(c, L"checksum");
    switch (c->fo.type & 15) {
    case 0:
        if (cb != n) return corrupt(c, L"stored block");
        memcpy(o, d, n);
        break;
    case 1: {
        /* a CFDATA is "CK" and one deflate stream; its matches reach into the 32 KB before it */
        if (cb < 2 || d[0] != 'C' || d[1] != 'K' ||
            inflate_raw(d + 2, cb - 2, o - c->hist, c->hist, c->hist + n))
            return corrupt(c, L"MSZIP block");
        break;
    }
    default:
        if (lzx_frame(c->z, d, cb, o, n)) return corrupt(c, L"LZX block");
    }
    c->next++;
    c->len = n;
    return 0;
}

/* forget the block in out, keeping what MSZIP may still refer to */
static int folder_next(cab *c)
{
    if ((c->fo.type & 15) == 1 && c->len) {
        uint32_t have = c->hist + c->len, keep = have < WINDOW ? have : WINDOW;
        memmove(c->out + WINDOW - keep, c->out + WINDOW + c->len - keep, keep);
        c->hist = keep;
    }
    return folder_block(c);
}

/* size bytes at off of the open folder to dest */
static int extract_file(cab *c, const cab_sink *sink, const wchar_t *name, const wchar_t *dest_in, uint64_t off,
                        uint32_t size)
{
    wchar_t dest[OSF_PATH], partial[OSF_PATH + 8];
    if (wcslen(dest_in) >= OSF_PATH) return disc_fail(L"%ls: the path is too long", dest_in);
    wcscpy(dest, dest_in);
    wcscpy(partial, dest);
    wcscat(partial, L".partial");
    if (osf_mkdirs(dest)) return disc_fail(L"%ls: cannot create its folder (error %lu)", dest, osf_error());
    void *out = osf_create(partial);
    if (!out) return disc_fail(L"%ls: cannot write (error %lu)", partial, osf_error());
    sha1_ctx sha;
    sha1_init(&sha);
    int rc = 0;
    for (uint32_t left = size; left && !rc;) {
        if (off >= c->at + c->len) {
            rc = folder_next(c);
            continue;
        }
        uint32_t in = (uint32_t)(off - c->at), take = c->len - in < left ? c->len - in : left;
        const uint8_t *p = c->out + WINDOW + in;
        if (osf_write(out, p, take)) rc = disc_fail(L"%ls: cannot write (error %lu)", partial, osf_error());
        sha1_update(&sha, p, take);
        off += take;
        left -= take;
    }
    if (osf_close(out) && !rc) rc = disc_fail(L"%ls: cannot write (error %lu)", partial, osf_error());
    if (rc) return rc;
    char hex[41];
    sha1_hex(&sha, hex);
    if (osf_rename(partial, dest))
        return disc_fail(L"%ls: cannot rename the finished file (error %lu)", dest, osf_error());
    return sink->done(sink->ctx, name, dest, size, hex) ? -1 : 0;
}

/* a name that stays below the folder it is put in: no drive, no root, no ".." */
static int safe_name(const wchar_t *n)
{
    if (!*n || *n == L'/' || wcschr(n, L':')) return 0;
    for (const wchar_t *p = n; p; p = wcschr(p, L'/')) {
        if (*p == L'/') p++;
        if (p[0] == L'.' && p[1] == L'.' && (!p[2] || p[2] == L'/')) return 0;
    }
    return 1;
}

static int run(cab *c, const cab_sink *sink)
{
    uint8_t h[40];
    if (df_read(&c->f, h, 36) != 36 || memcmp(h, "MSCF", 4)) return disc_fail(L"%ls: not a cabinet", c->path);
    uint32_t files_at = u32(h + 16), nfolders = u16(h + 26), nfiles = u16(h + 28), flags = u16(h + 30), skip = 0, fres = 0;
    if (flags & 3)
        return disc_fail(L"the cabinet continues in another cabinet: multi-cabinet sets are not supported");
    if (flags & 4) {
        if (df_read(&c->f, h + 36, 4) != 4) return corrupt(c, L"cut off");
        skip = u16(h + 36), fres = h[38], c->reserve = h[39];
    }
    if (df_seek(&c->f, c->f.pos + skip)) return corrupt(c, L"cut off");
    /* the directory: at most 65535 files of 16 bytes and a name of up to 256 */
    size_t max = (size_t)nfiles * (16 + 257), fsize = (size_t)nfolders * (8 + fres);
    cab_folder *fo = calloc(nfolders + 1, sizeof *fo);
    uint8_t *raw = malloc(fsize + max + 1);
    int rc = -1;
    if (!fo || !raw) {
        disc_fail(L"out of memory");
        goto out;
    }
    if (df_read(&c->f, raw, fsize) != fsize) {
        corrupt(c, L"cut off");
        goto out;
    }
    for (uint32_t i = 0; i < nfolders; i++) {
        const uint8_t *p = raw + i * (8 + fres);
        fo[i] = (cab_folder){u32(p), u16(p + 4), u16(p + 6)};
    }
    if (df_seek(&c->f, files_at)) {
        corrupt(c, L"cut off");
        goto out;
    }
    size_t n = df_read(&c->f, raw, max), p = 0;
    uint32_t open = UINT32_MAX;
    for (uint32_t i = 0; i < nfiles; i++) {
        const uint8_t *nul = p + 17 <= n ? memchr(raw + p + 16, 0, n - p - 16) : NULL;
        if (!nul) {
            corrupt(c, L"directory");
            goto out;
        }
        const uint8_t *e = raw + p;
        uint32_t size = u32(e), off = u32(e + 4), folder = u16(e + 8), attr = u16(e + 14);
        const char *s = (const char *)e + 16;
        size_t len = (size_t)(nul - (e + 16));
        p = (size_t)(nul - raw) + 1;
        wchar_t name[OSF_PATH];
        if (attr & 0x80) osf_from_utf8(s, len, name, OSF_PATH);
        else osf_from_1252(s, len, name, OSF_PATH);
        for (wchar_t *q = name; *q; q++)
            if (*q == L'\\') *q = L'/';
        if (folder >= nfolders || !safe_name(name)) {
            corrupt(c, L"directory");
            goto out;
        }
        const wchar_t *dest = sink->want(sink->ctx, name, size);
        if (!dest) continue;
        if ((folder != open || off < c->at) && folder_open(c, fo[folder])) goto out; /* files usually come in order */
        open = folder;
        if (extract_file(c, sink, name, dest, off, size)) goto out;
    }
    rc = 0;
out:
    free(fo);
    free(raw);
    return rc;
}

int cab_extract(disc_fs *fs, const disc_entry *e, const cab_sink *sink)
{
    cab *c = calloc(1, sizeof *c);
    if (!c) return disc_fail(L"out of memory");
    c->path = e->path;
    disc_err[0] = 0;
    int rc = -1;
    if (!df_open(&c->f, fs, e)) {
        rc = run(c, sink);
        df_close(&c->f);
    }
    lzx_free(c->z);
    free(c);
    return rc;
}
