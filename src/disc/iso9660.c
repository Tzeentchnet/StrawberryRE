/* iso9660.c - the disc's file system, a folder/drive behind the same interface, and file streams
 * (port of tools/disclib/iso9660.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Volume descriptors from LBA 16: type 1 = primary (8.3 names with ";1"), type 2 with escape %/@, %/C or %/E = Joliet
 * (UCS-2 big-endian names, long and mixed case), preferred when present. Directory record: u8 length, u8 ext attr
 * length, u32le+be extent LBA (+2), u32le+be size (+10), 7 bytes date (+18), u8 flags (+25: 2 = directory, 0x80 = more
 * extents follow), u8 unit, u8 gap, u16le+be volume seq, u8 name length (+32), name (+33). Records never cross a
 * sector: a 0 length byte means "skip to the next sector". */
#include "disc.h"
#include <windows.h>
#include <stdlib.h>
#include <string.h>

static int add(disc_fs *fs, const wchar_t *path, uint64_t size, const wchar_t *fspath)
{
    if (fs->n == fs->cap) {
        int cap = fs->cap ? fs->cap * 2 : 256;
        disc_entry *e = realloc(fs->e, sizeof *e * (size_t)cap);
        if (!e) return disc_fail(L"out of memory");
        fs->e = e;
        fs->cap = cap;
    }
    disc_entry *e = &fs->e[fs->n];
    memset(e, 0, sizeof *e);
    e->path = _wcsdup(path);
    e->size = size;
    if (fspath) e->fspath = _wcsdup(fspath);
    if (!e->path || (fspath && !e->fspath)) return disc_fail(L"out of memory");
    fs->n++;
    return 0;
}

static int add_extent(disc_entry *e, uint32_t lba, uint32_t size)
{
    disc_extent *x = realloc(e->ext, sizeof *x * (size_t)(e->next + 1));
    if (!x) return disc_fail(L"out of memory");
    e->ext = x;
    x[e->next].lba = lba;
    x[e->next].size = size;
    e->next++;
    return 0;
}

#define U32LE(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24)

static int read_span(disc_fs *fs, uint32_t lba, uint32_t size, uint8_t **out)
{
    uint32_t sectors = (size + 2047) / 2048;
    uint8_t *d = malloc((size_t)sectors * 2048 + 1);
    if (!d) return disc_fail(L"out of memory");
    for (uint32_t i = 0; i < sectors; i += IMG_MAX_RUN) {
        uint32_t k = sectors - i < IMG_MAX_RUN ? sectors - i : IMG_MAX_RUN;
        if (img_read(&fs->img, lba + i, k, d + (size_t)i * 2048)) {
            free(d);
            return -1;
        }
    }
    *out = d;
    return 0;
}

static void decode_name(const disc_fs *fs, const uint8_t *raw, uint32_t nl, wchar_t *out, size_t outn)
{
    size_t k = 0;
    if (fs->joliet) {
        for (uint32_t i = 0; i + 1 < nl && k < outn - 1; i += 2) out[k++] = (wchar_t)(raw[i] << 8 | raw[i + 1]);
    } else {
        k = (size_t)MultiByteToWideChar(1252, 0, (const char *)raw, (int)nl, out, (int)outn - 1);
    }
    out[k] = 0;
    wchar_t *semi = wcschr(out, L';');
    if (semi) *semi = 0;
    size_t len = wcslen(out);
    if (!fs->joliet && len && out[len - 1] == L'.') out[len - 1] = 0; /* "NAME." = no extension */
}

static int walk(disc_fs *fs, uint32_t lba, uint32_t size, const wchar_t *prefix, int depth)
{
    if (depth > 32) return disc_fail(L"directory tree deeper than 32: corrupt image?");
    uint8_t *d;
    if (read_span(fs, lba, size, &d)) return -1;
    int rc = 0;
    disc_entry *pending = NULL;
    int pending_idx = -1;
    for (uint32_t p = 0; p < size;) {
        uint32_t ln = d[p];
        if (!ln) {
            p = (p / 2048 + 1) * 2048;
            continue;
        }
        if (p + 33 > size || p + ln > size || 33 + (uint32_t)d[p + 32] > ln) {
            rc = disc_fail(L"corrupt directory record at LBA %u", lba + p / 2048);
            break;
        }
        uint32_t ext = U32LE(d + p + 2), sz = U32LE(d + p + 10), flags = d[p + 25], nl = d[p + 32];
        const uint8_t *raw = d + p + 33;
        p += ln;
        if (nl == 1 && (raw[0] == 0 || raw[0] == 1)) continue; /* "." and ".." */
        wchar_t name[256], path[1024];
        decode_name(fs, raw, nl, name, 256);
        _snwprintf(path, 1023, L"%ls%ls", prefix, name);
        path[1023] = 0;
        if (flags & 2) {
            wcsncat(path, L"/", 1023 - wcslen(path));
            if ((rc = walk(fs, ext, sz, path, depth + 1))) break;
            continue;
        }
        if (pending_idx >= 0 && !wcscmp(fs->e[pending_idx].path, path)) {
            pending = &fs->e[pending_idx];
            pending->size += sz;
        } else {
            if ((rc = add(fs, path, sz, NULL))) break;
            pending_idx = fs->n - 1;
            pending = &fs->e[pending_idx];
        }
        if ((rc = add_extent(pending, ext, sz))) break;
        if (!(flags & 0x80)) pending_idx = -1;
    }
    free(d);
    return rc;
}

static int open_iso(disc_fs *fs, const wchar_t *path)
{
    if (img_open(&fs->img, path)) return -1;
    fs->is_image = 1;
    uint8_t vd[2048], pvd[2048], jol[2048];
    int have_pvd = 0, have_jol = 0;
    for (uint32_t lba = 16; lba < 64; lba++) {
        if (img_read(&fs->img, lba, 1, vd)) return -1;
        if (memcmp(vd + 1, "CD001", 5)) return disc_fail(L"LBA %u: not an ISO9660 volume descriptor", lba);
        if (vd[0] == 255) break;
        if (vd[0] == 1 && !have_pvd) memcpy(pvd, vd, 2048), have_pvd = 1;
        if (vd[0] == 2 && vd[88] == '%' && vd[89] == '/' && (vd[90] == '@' || vd[90] == 'C' || vd[90] == 'E'))
            memcpy(jol, vd, 2048), have_jol = 1;
    }
    if (!have_pvd) return disc_fail(L"no primary volume descriptor");
    fs->joliet = have_jol;
    const uint8_t *v = have_jol ? jol : pvd;
    wchar_t label[33];
    if (have_jol) {
        for (int i = 0; i < 16; i++) label[i] = (wchar_t)(v[40 + 2 * i] << 8 | v[41 + 2 * i]);
        label[16] = 0;
    } else {
        for (int i = 0; i < 32; i++) label[i] = v[40 + i];
        label[32] = 0;
    }
    for (int i = (int)wcslen(label) - 1; i >= 0 && (label[i] == L' ' || !label[i]); i--) label[i] = 0;
    wcsncpy(fs->label, label, 63);
    return walk(fs, U32LE(v + 156 + 2), U32LE(v + 156 + 10), L"", 0);
}

static int cmp_ci(const wchar_t *a, const wchar_t *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) - CSTR_EQUAL; }

static int walk_dir(disc_fs *fs, const wchar_t *root, const wchar_t *rel, int depth)
{
    if (depth > 32) return disc_fail(L"%ls: folders nested deeper than 32", root);
    wchar_t pat[MAX_PATH * 2];
    _snwprintf(pat, MAX_PATH * 2 - 1, L"%ls%ls*", root, rel);
    pat[MAX_PATH * 2 - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    /* collect, sort case-insensitively (as the Python FolderFS does), then add files and recurse */
    WIN32_FIND_DATAW *list = NULL;
    int n = 0, cap = 0, rc = 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 32;
            WIN32_FIND_DATAW *l = realloc(list, sizeof *l * (size_t)cap);
            if (!l) { rc = disc_fail(L"out of memory"); break; }
            list = l;
        }
        list[n++] = fd;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && cmp_ci(list[j - 1].cFileName, list[j].cFileName) > 0; j--) {
            WIN32_FIND_DATAW t = list[j];
            list[j] = list[j - 1];
            list[j - 1] = t;
        }
    for (int i = 0; i < n && !rc; i++) {
        wchar_t r[MAX_PATH * 2], full[MAX_PATH * 2];
        _snwprintf(r, MAX_PATH * 2 - 1, L"%ls%ls", rel, list[i].cFileName);
        r[MAX_PATH * 2 - 1] = 0;
        if (list[i].dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            wcsncat(r, L"\\", MAX_PATH * 2 - 1 - wcslen(r));
            rc = walk_dir(fs, root, r, depth + 1);
            continue;
        }
        _snwprintf(full, MAX_PATH * 2 - 1, L"%ls%ls", root, r);
        full[MAX_PATH * 2 - 1] = 0;
        for (wchar_t *q = r; *q; q++)
            if (*q == L'\\') *q = L'/';
        rc = add(fs, r, (uint64_t)list[i].nFileSizeHigh << 32 | list[i].nFileSizeLow, full);
    }
    free(list);
    return rc;
}

int fs_open(disc_fs *fs, const wchar_t *src)
{
    memset(fs, 0, sizeof *fs);
    DWORD a = GetFileAttributesW(src);
    size_t len = wcslen(src);
    int drive = len >= 2 && len <= 3 && src[1] == L':';
    if (drive || (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY))) {
        wchar_t root[MAX_PATH];
        wcsncpy(root, src, MAX_PATH - 2);
        root[MAX_PATH - 2] = 0;
        len = wcslen(root);
        if (len && root[len - 1] != L'\\' && root[len - 1] != L'/') wcscat(root, L"\\");
        if (GetFileAttributesW(root) == INVALID_FILE_ATTRIBUTES)
            return disc_fail(L"%ls: no disc in the drive, or the folder does not exist", src);
        wchar_t vol[64] = L"";
        if (drive && GetVolumeInformationW(root, vol, 64, NULL, NULL, NULL, NULL, 0)) {
            wcsncpy(fs->label, vol, 63);
        } else {
            wchar_t tmp[MAX_PATH];
            wcscpy(tmp, root);
            tmp[wcslen(tmp) - 1] = 0;
            const wchar_t *b = wcsrchr(tmp, L'\\');
            wcsncpy(fs->label, b ? b + 1 : tmp, 63);
        }
        int rc = walk_dir(fs, root, L"", 0);
        if (rc) fs_close(fs);
        return rc;
    }
    if (a == INVALID_FILE_ATTRIBUTES) return disc_fail(L"%ls: not found", src);
    int rc = open_iso(fs, src);
    if (rc) {
        wchar_t keep[512];
        wcscpy(keep, disc_err);
        fs_close(fs);
        wcscpy(disc_err, keep);
    }
    return rc;
}

const disc_entry *fs_find(const disc_fs *fs, const wchar_t *path)
{
    wchar_t p[1024];
    while (*path == L'/' || *path == L'\\') path++;
    wcsncpy(p, path, 1023);
    p[1023] = 0;
    for (wchar_t *q = p; *q; q++)
        if (*q == L'\\') *q = L'/';
    for (int i = 0; i < fs->n; i++)
        if (!cmp_ci(fs->e[i].path, p)) return &fs->e[i];
    return NULL;
}

void fs_close(disc_fs *fs)
{
    for (int i = 0; i < fs->n; i++) {
        free(fs->e[i].path);
        free(fs->e[i].ext);
        free(fs->e[i].fspath);
    }
    free(fs->e);
    if (fs->is_image) img_close(&fs->img);
    memset(fs, 0, sizeof *fs);
}

/* --- file streams -------------------------------------------------------------------------------------------------- */
int df_open(disc_file *f, disc_fs *fs, const disc_entry *e)
{
    memset(f, 0, sizeof *f);
    f->fs = fs;
    f->e = e;
    if (e->fspath) {
        HANDLE h = CreateFileW(e->fspath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (h == INVALID_HANDLE_VALUE) return disc_fail(L"%ls: cannot open (error %lu)", e->fspath, GetLastError());
        f->h = h;
        return 0;
    }
    f->buf = malloc(IMG_MAX_RUN * 2048);
    return f->buf ? 0 : disc_fail(L"out of memory");
}

/* fill buf with the run of sectors holding file offset pos (never past the end of its extent) */
static int fill(disc_file *f, uint64_t pos)
{
    uint64_t base = 0;
    for (int i = 0; i < f->e->next; i++) {
        const disc_extent *x = &f->e->ext[i];
        if (pos < base + x->size) {
            uint64_t rel = pos - base;
            uint64_t first = rel / 2048;
            uint64_t sectors = ((uint64_t)x->size + 2047) / 2048 - first;
            uint32_t k = sectors < IMG_MAX_RUN ? (uint32_t)sectors : IMG_MAX_RUN;
            if (img_read(&f->fs->img, x->lba + (uint32_t)first, k, f->buf)) return -1;
            f->buf_off = base + first * 2048;
            uint64_t avail = (uint64_t)x->size - first * 2048;
            f->buf_len = avail < (uint64_t)k * 2048 ? (uint32_t)avail : k * 2048;
            return 0;
        }
        base += x->size;
    }
    return disc_fail(L"read past the end of %ls", f->e->path);
}

size_t df_read(disc_file *f, void *dst, size_t n)
{
    if (f->pos >= f->e->size) return 0;
    if (n > f->e->size - f->pos) n = (size_t)(f->e->size - f->pos);
    if (f->h) {
        LARGE_INTEGER li;
        li.QuadPart = (LONGLONG)f->pos;
        SetFilePointerEx(f->h, li, NULL, FILE_BEGIN);
        size_t done = 0;
        while (done < n) {
            DWORD want = n - done > (1u << 30) ? (1u << 30) : (DWORD)(n - done), got = 0;
            if (!ReadFile(f->h, (uint8_t *)dst + done, want, &got, NULL) || !got) break;
            done += got;
        }
        f->pos += done;
        return done;
    }
    size_t done = 0;
    while (done < n) {
        if (!(f->buf_len && f->pos >= f->buf_off && f->pos < f->buf_off + f->buf_len))
            if (fill(f, f->pos)) break;
        uint32_t in = (uint32_t)(f->pos - f->buf_off);
        size_t take = f->buf_len - in;
        if (take > n - done) take = n - done;
        memcpy((uint8_t *)dst + done, f->buf + in, take);
        done += take;
        f->pos += take;
    }
    return done;
}

int df_seek(disc_file *f, uint64_t pos)
{
    if (pos > f->e->size) return disc_fail(L"seek past the end of %ls", f->e->path);
    f->pos = pos;
    return 0;
}

void df_close(disc_file *f)
{
    if (f->h) CloseHandle(f->h);
    free(f->buf);
    memset(f, 0, sizeof *f);
}

int df_slurp(disc_fs *fs, const disc_entry *e, uint8_t **data, size_t *size)
{
    if (e->size > (512u << 20)) return disc_fail(L"%ls: too large to read into memory", e->path);
    disc_file f;
    if (df_open(&f, fs, e)) return -1;
    uint8_t *d = malloc((size_t)e->size + 1);
    if (!d) {
        df_close(&f);
        return disc_fail(L"out of memory");
    }
    size_t got = df_read(&f, d, (size_t)e->size);
    df_close(&f);
    if (got != e->size) {
        free(d);
        return disc_fail(L"%ls: read error", e->path);
    }
    *data = d;
    *size = got;
    return 0;
}
