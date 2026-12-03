/* cab.c - Microsoft Cabinet extraction through Windows' own cabinet.dll (the FDI API: stored, MSZIP, LZX, Quantum).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The cabinet is read straight from the source (a file inside the disc image, or a file on a drive/folder) through
 * disc_file, so the 559 MB DATA1.CAB is never copied to a temporary file. FDI's open callback has no user pointer:
 * the "file name" we hand to FDICopy is "|<address of a cab_src>", and our open callback turns it back into a stream.
 * Output files are written to <dest>.partial, hashed as FDI writes them, and renamed when FDI closes them.
 * Non-Windows builds will need a portable LZX decoder instead (libmspack, LGPL-2.1; ROADMAP Phase 1 / Phase 8). */
#include "disc.h"
#include <windows.h>
#include <fcntl.h>
#include <fdi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct cab_src { disc_fs *fs; const disc_entry *e; } cab_src;

enum { H_SRC = 1, H_OUT = 2 };

typedef struct cab_handle {
    int kind;
    disc_file f;            /* H_SRC */
    HANDLE out;             /* H_OUT */
    sha1_ctx sha;
    uint64_t written;
    wchar_t name[MAX_PATH];
    wchar_t dest[MAX_PATH];
    wchar_t partial[MAX_PATH + 8];
} cab_handle;

typedef struct cab_job { const cab_sink *sink; int failed; } cab_job;

static FNALLOC(fdi_alloc) { return malloc(cb); }
static FNFREE(fdi_free) { free(pv); }

static FNOPEN(fdi_open)
{
    (void)oflag;
    (void)pmode;
    void *p = NULL;
    if (pszFile[0] != '|' || sscanf(pszFile + 1, "%p", &p) != 1 || !p) return -1;
    cab_src *s = p;
    cab_handle *h = calloc(1, sizeof *h);
    if (!h) return -1;
    h->kind = H_SRC;
    if (df_open(&h->f, s->fs, s->e)) {
        free(h);
        return -1;
    }
    return (INT_PTR)h;
}

static FNREAD(fdi_read)
{
    cab_handle *h = (cab_handle *)hf;
    if (h->kind != H_SRC) return (UINT)-1;
    return (UINT)df_read(&h->f, pv, cb);
}

static FNWRITE(fdi_write)
{
    cab_handle *h = (cab_handle *)hf;
    if (h->kind != H_OUT) return (UINT)-1;
    DWORD put = 0;
    if (cb && (!WriteFile(h->out, pv, cb, &put, NULL) || put != cb)) return (UINT)-1;
    sha1_update(&h->sha, pv, cb);
    h->written += cb;
    return cb;
}

static FNCLOSE(fdi_close)
{
    cab_handle *h = (cab_handle *)hf;
    if (h->kind == H_SRC) df_close(&h->f);
    else if (h->out) CloseHandle(h->out);
    free(h);
    return 0;
}

static FNSEEK(fdi_seek)
{
    cab_handle *h = (cab_handle *)hf;
    if (h->kind != H_SRC) return -1;
    int64_t base = seektype == SEEK_SET ? 0 : seektype == SEEK_CUR ? (int64_t)h->f.pos : (int64_t)h->f.e->size;
    int64_t to = base + dist;
    if (to < 0 || df_seek(&h->f, (uint64_t)to)) return -1;
    return (__LONG32)to;
}

static int make_dirs(const wchar_t *file)
{
    wchar_t p[MAX_PATH];
    wcsncpy(p, file, MAX_PATH - 1);
    p[MAX_PATH - 1] = 0;
    for (wchar_t *q = p + 3; *q; q++) {
        if (*q != L'\\' && *q != L'/') continue;
        wchar_t c = *q;
        *q = 0;
        if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
            return disc_fail(L"%ls: cannot create the folder (error %lu)", p, GetLastError());
        *q = c;
    }
    return 0;
}

static FNFDINOTIFY(fdi_notify)
{
    cab_job *job = pfdin->pv;
    switch (fdint) {
    case fdintCOPY_FILE: {
        wchar_t name[MAX_PATH];
        UINT cp = (pfdin->attribs & _A_NAME_IS_UTF) ? CP_UTF8 : 1252;
        if (!MultiByteToWideChar(cp, 0, pfdin->psz1, -1, name, MAX_PATH)) return -1;
        for (wchar_t *q = name; *q; q++)
            if (*q == L'\\') *q = L'/';
        const wchar_t *dest = job->sink->want(job->sink->ctx, name, (uint32_t)pfdin->cb);
        if (!dest) return 0; /* skip */
        cab_handle *h = calloc(1, sizeof *h);
        if (!h) return -1;
        h->kind = H_OUT;
        wcsncpy(h->name, name, MAX_PATH - 1);
        wcsncpy(h->dest, dest, MAX_PATH - 1);
        _snwprintf(h->partial, MAX_PATH + 7, L"%ls.partial", h->dest);
        if (make_dirs(h->dest)) {
            free(h);
            job->failed = 1;
            return -1;
        }
        h->out = CreateFileW(h->partial, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h->out == INVALID_HANDLE_VALUE) {
            disc_fail(L"%ls: cannot write (error %lu)", h->partial, GetLastError());
            free(h);
            job->failed = 1;
            return -1;
        }
        sha1_init(&h->sha);
        return (INT_PTR)h;
    }
    case fdintCLOSE_FILE_INFO: {
        cab_handle *h = (cab_handle *)pfdin->hf;
        CloseHandle(h->out);
        h->out = NULL;
        char hex[41];
        sha1_hex(&h->sha, hex);
        int ok = MoveFileExW(h->partial, h->dest, MOVEFILE_REPLACE_EXISTING);
        if (!ok) disc_fail(L"%ls: cannot rename the finished file (error %lu)", h->dest, GetLastError());
        if (ok && job->sink->done(job->sink->ctx, h->name, h->dest, h->written, hex)) ok = 0;
        free(h);
        if (!ok) job->failed = 1;
        return ok ? TRUE : -1;
    }
    case fdintNEXT_CABINET:
        disc_fail(L"the cabinet continues in another cabinet: multi-cabinet sets are not supported");
        job->failed = 1;
        return -1;
    default:
        return 0;
    }
}

int cab_extract(disc_fs *fs, const disc_entry *cab, const cab_sink *sink)
{
    ERF erf;
    memset(&erf, 0, sizeof erf);
    HFDI fdi = FDICreate(fdi_alloc, fdi_free, fdi_open, fdi_read, fdi_write, fdi_close, fdi_seek, cpuUNKNOWN, &erf);
    if (!fdi) return disc_fail(L"cabinet.dll: FDICreate failed (%d)", erf.erfOper);
    cab_src src = {fs, cab};
    char token[64];
    snprintf(token, sizeof token, "%p", (void *)&src);
    cab_job job = {sink, 0};
    disc_err[0] = 0;
    BOOL ok = FDICopy(fdi, token, (char *)"|", 0, fdi_notify, NULL, &job);
    FDIDestroy(fdi);
    if (ok && !job.failed) return 0;
    if (!disc_err[0] || !job.failed)
        disc_fail(L"%ls: cabinet extraction failed (FDI error %d%ls)", cab->path, erf.erfOper,
                  erf.erfOper == FDIERROR_CORRUPT_CABINET ? L", corrupt cabinet or read error"
                  : erf.erfOper == FDIERROR_BAD_COMPR_TYPE ? L", unknown compression" : L"");
    return -1;
}
