/* osfile.c - osfile.h for Windows and POSIX.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "osfile.h"
#include <stdlib.h>
#include <string.h>

/* --- text, the same everywhere ------------------------------------------------------------------------------------ */
size_t osf_from_1252(const char *s, size_t n, wchar_t *out, size_t outn)
{
    static const uint16_t hi[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160,
                                    0x2039, 0x152, 0x8d, 0x17d, 0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
                                    0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
    size_t k = 0;
    for (; k < n && k + 1 < outn; k++) {
        uint8_t c = (uint8_t)s[k];
        out[k] = (wchar_t)(c >= 0x80 && c < 0xa0 ? hi[c - 0x80] : c);
    }
    out[k] = 0;
    return k;
}

size_t osf_from_utf8(const char *s, size_t n, wchar_t *out, size_t outn)
{
    static const uint32_t least[4] = {0, 0x80, 0x800, 0x10000};
    size_t k = 0;
    for (size_t i = 0; i < n;) {
        uint32_t c = (uint8_t)s[i++];
        int more = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : -1;
        if (more < 0 || (size_t)more > n - i) goto bad;
        if (more) c &= 0x3fu >> more;
        for (int j = 0; j < more; j++) {
            uint32_t t = (uint8_t)s[i++];
            if ((t & 0xc0) != 0x80) goto bad;
            c = c << 6 | (t & 0x3f);
        }
        if (c < least[more] || c > 0x10ffff || (c >= 0xd800 && c < 0xe000)) goto bad;
        int pair = sizeof(wchar_t) == 2 && c > 0xffff;
        if (k + 1 + (size_t)pair >= outn) break;
        if (pair) {
            out[k++] = (wchar_t)(0xd800 + ((c - 0x10000) >> 10));
            out[k++] = (wchar_t)(0xdc00 + ((c - 0x10000) & 0x3ff));
        } else {
            out[k++] = (wchar_t)c;
        }
    }
    out[k] = 0;
    return k;
bad:
    out[0] = 0;
    return 0;
}

#ifdef _WIN32
#include <windows.h>

unsigned long osf_error(void) { return GetLastError(); }

static void *checked(HANDLE h) { return h == INVALID_HANDLE_VALUE ? NULL : h; }

void *osf_open(const wchar_t *path)
{
    return checked(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL));
}

void *osf_create(const wchar_t *path)
{
    return checked(CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
}

uint64_t osf_size(void *h)
{
    LARGE_INTEGER li;
    return GetFileSizeEx(h, &li) ? (uint64_t)li.QuadPart : 0;
}

size_t osf_read_at(void *h, uint64_t off, void *dst, size_t n)
{
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)off;
    if (!SetFilePointerEx(h, li, NULL, FILE_BEGIN)) return 0;
    size_t done = 0;
    while (done < n) {
        DWORD want = n - done > (1u << 30) ? (1u << 30) : (DWORD)(n - done), got = 0;
        if (!ReadFile(h, (uint8_t *)dst + done, want, &got, NULL) || !got) break;
        done += got;
    }
    return done;
}

int osf_write(void *h, const void *p, size_t n)
{
    size_t done = 0;
    while (done < n) {
        DWORD want = n - done > (1u << 30) ? (1u << 30) : (DWORD)(n - done), put = 0;
        if (!WriteFile(h, (const uint8_t *)p + done, want, &put, NULL) || !put) return -1;
        done += put;
    }
    return 0;
}

int osf_close(void *h) { return CloseHandle(h) ? 0 : -1; }

int osf_rename(const wchar_t *from, const wchar_t *to)
{
    return MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}

int osf_remove(const wchar_t *path) { return DeleteFileW(path) ? 0 : -1; }

static int make_dir(const wchar_t *p)
{
    return CreateDirectoryW(p, NULL) || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : -1;
}
#define ROOT_LEN 3 /* "C:\" */

int osf_kind(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a == INVALID_FILE_ATTRIBUTES ? OSF_NONE : a & FILE_ATTRIBUTE_DIRECTORY ? OSF_DIR : OSF_FILE;
}

int osf_cmp_ci(const wchar_t *a, const wchar_t *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) - CSTR_EQUAL; }

size_t osf_from_local(const char *s, size_t n, wchar_t *out, size_t outn)
{
    int k = n ? MultiByteToWideChar(CP_ACP, 0, s, (int)n, out, (int)outn - 1) : 0;
    out[k] = 0;
    return (size_t)k;
}

#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wctype.h>

unsigned long osf_error(void) { return (unsigned long)errno; }

/* path in UTF-8; 0 = fits */
static int narrow(const wchar_t *w, char *out, size_t n)
{
    size_t k = 0;
    for (; *w; w++) {
        uint32_t c = (uint32_t)*w;
        if (k + 5 > n) {
            errno = ENAMETOOLONG;
            return -1;
        }
        if (c < 0x80) {
            out[k++] = (char)c;
        } else if (c < 0x800) {
            out[k++] = (char)(0xc0 | c >> 6);
            out[k++] = (char)(0x80 | (c & 0x3f));
        } else if (c < 0x10000) {
            out[k++] = (char)(0xe0 | c >> 12);
            out[k++] = (char)(0x80 | (c >> 6 & 0x3f));
            out[k++] = (char)(0x80 | (c & 0x3f));
        } else {
            out[k++] = (char)(0xf0 | c >> 18);
            out[k++] = (char)(0x80 | (c >> 12 & 0x3f));
            out[k++] = (char)(0x80 | (c >> 6 & 0x3f));
            out[k++] = (char)(0x80 | (c & 0x3f));
        }
    }
    out[k] = 0;
    return 0;
}

#define NARROW 4096
#define FD(h) ((int)(intptr_t)(h) - 1) /* a handle is the descriptor + 1, so that NULL is none */

static void *open_as(const wchar_t *path, int flags)
{
    char p[NARROW];
    if (narrow(path, p, sizeof p)) return NULL;
    return (void *)(intptr_t)(open(p, flags, 0666) + 1);
}

void *osf_open(const wchar_t *path) { return open_as(path, O_RDONLY); }
void *osf_create(const wchar_t *path) { return open_as(path, O_WRONLY | O_CREAT | O_TRUNC); }

uint64_t osf_size(void *h) /* lseek, not fstat: a disc drive (/dev/sr0) has a size too */
{
    off_t e = lseek(FD(h), 0, SEEK_END);
    return e < 0 ? 0 : (uint64_t)e;
}

size_t osf_read_at(void *h, uint64_t off, void *dst, size_t n)
{
    size_t done = 0;
    while (done < n) {
        ssize_t got = pread(FD(h), (uint8_t *)dst + done, n - done, (off_t)(off + done));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        done += (size_t)got;
    }
    return done;
}

int osf_write(void *h, const void *p, size_t n)
{
    size_t done = 0;
    while (done < n) {
        ssize_t put = write(FD(h), (const uint8_t *)p + done, n - done);
        if (put < 0 && errno == EINTR) continue;
        if (put <= 0) return -1;
        done += (size_t)put;
    }
    return 0;
}

int osf_close(void *h) { return close(FD(h)); }

int osf_rename(const wchar_t *from, const wchar_t *to)
{
    char a[NARROW], b[NARROW];
    return narrow(from, a, sizeof a) || narrow(to, b, sizeof b) ? -1 : rename(a, b);
}

int osf_remove(const wchar_t *path)
{
    char p[NARROW];
    return narrow(path, p, sizeof p) ? -1 : unlink(p);
}

static int make_dir(const wchar_t *w)
{
    char p[NARROW];
    if (narrow(w, p, sizeof p)) return -1;
    return !mkdir(p, 0777) || errno == EEXIST ? 0 : -1;
}
#define ROOT_LEN 1 /* "/" */

int osf_kind(const wchar_t *path)
{
    char p[NARROW];
    struct stat st;
    if (narrow(path, p, sizeof p) || stat(p, &st)) return OSF_NONE;
    return S_ISDIR(st.st_mode) ? OSF_DIR : OSF_FILE;
}

int osf_cmp_ci(const wchar_t *a, const wchar_t *b)
{
    for (;; a++, b++) {
        wint_t x = towupper((wint_t)*a), y = towupper((wint_t)*b);
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
}

size_t osf_from_local(const char *s, size_t n, wchar_t *out, size_t outn) { return osf_from_1252(s, n, out, outn); }
#endif

int osf_mkdirs(const wchar_t *file)
{
    wchar_t p[OSF_PATH];
    size_t n = wcslen(file);
    if (n >= OSF_PATH) n = OSF_PATH - 1;
    wmemcpy(p, file, n);
    p[n] = 0;
    for (size_t i = ROOT_LEN; i < n; i++) {
        if (p[i] != L'/' && p[i] != OSF_SEP) continue;
        wchar_t c = p[i];
        p[i] = 0;
        if (make_dir(p)) return -1;
        p[i] = c;
    }
    return 0;
}

static osf_item *grow(osf_item *l, int n, int *cap)
{
    if (n < *cap) return l;
    int c = *cap ? *cap * 2 : 32;
    osf_item *k = realloc(l, sizeof *k * (size_t)c);
    if (!k) free(l);
    else *cap = c;
    return k;
}

#ifdef _WIN32
int osf_list(const wchar_t *dir, osf_item **items)
{
    wchar_t pat[OSF_PATH * 2];
    WIN32_FIND_DATAW fd;
    int n = 0, cap = 0;
    *items = NULL;
    _snwprintf(pat, OSF_PATH * 2 - 1, L"%ls\\*", dir);
    pat[OSF_PATH * 2 - 1] = 0;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (!(*items = grow(*items, n, &cap))) {
            FindClose(h);
            return -1;
        }
        osf_item *it = *items + n++;
        wcscpy(it->name, fd.cFileName);
        it->size = (uint64_t)fd.nFileSizeHigh << 32 | fd.nFileSizeLow;
        it->dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}
#else
int osf_list(const wchar_t *dir, osf_item **items)
{
    char p[NARROW];
    int n = 0, cap = 0;
    *items = NULL;
    DIR *d = narrow(dir, p, sizeof p) ? NULL : opendir(p);
    if (!d) return 0;
    for (struct dirent *e; (e = readdir(d));) {
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fstatat(dirfd(d), e->d_name, &st, 0)) continue;
        if (!(*items = grow(*items, n, &cap))) {
            closedir(d);
            return -1;
        }
        osf_item *it = *items + n;
        if (!osf_from_utf8(e->d_name, strlen(e->d_name), it->name, OSF_PATH)) continue; /* not a name of the game's */
        it->size = (uint64_t)st.st_size;
        it->dir = S_ISDIR(st.st_mode);
        n++;
    }
    closedir(d);
    return n;
}
#endif
