/* osfile.h - the few file and text calls the disc reader needs, for Windows and for POSIX systems. Everything else in
 * src/disc is plain C99, so the same reader builds for both (tools/disctool.c is the program that uses it alone).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Paths are wide on both sides; on POSIX they are turned into UTF-8 at the call. */
#ifndef STRAWBERRYRE_OSFILE_H
#define STRAWBERRYRE_OSFILE_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef _WIN32
#define OSF_SEP L'\\'
#define OSF_PATH 260 /* MAX_PATH */
#else
#include <strings.h>
#define OSF_SEP L'/'
#define OSF_PATH 1024
#define _snwprintf swprintf
#define _vsnwprintf vswprintf
#define _wcsdup wcsdup
#define _wcsicmp wcscasecmp
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#endif

unsigned long osf_error(void); /* the last call's error: GetLastError() or errno */

void *osf_open(const wchar_t *path);   /* for reading; NULL = cannot */
void *osf_create(const wchar_t *path); /* a new, empty file for writing; NULL = cannot */
uint64_t osf_size(void *h);
size_t osf_read_at(void *h, uint64_t off, void *dst, size_t n); /* bytes read: short at the end or on an error */
int osf_write(void *h, const void *p, size_t n);                /* 0 = all written */
int osf_close(void *h);                                         /* 0 = closed, everything written */
int osf_rename(const wchar_t *from, const wchar_t *to);         /* over an existing file; 0 = done */
int osf_remove(const wchar_t *path);                            /* 0 = removed */
int osf_mkdirs(const wchar_t *file);                            /* every folder above file; 0 = there */

enum { OSF_NONE, OSF_FILE, OSF_DIR };
int osf_kind(const wchar_t *path);

typedef struct osf_item { wchar_t name[OSF_PATH]; uint64_t size; int dir; } osf_item;
int osf_list(const wchar_t *dir, osf_item **items); /* the folder's items, unsorted (free them); -1 = out of memory */

int osf_cmp_ci(const wchar_t *a, const wchar_t *b); /* ordinal, ignoring case */
/* n bytes at s (no terminator needed) to at most outn - 1 characters and a 0; returns their number */
size_t osf_from_1252(const char *s, size_t n, wchar_t *out, size_t outn);
size_t osf_from_utf8(const char *s, size_t n, wchar_t *out, size_t outn); /* 0 and "" when it is not UTF-8 */
size_t osf_from_local(const char *s, size_t n, wchar_t *out, size_t outn); /* the system's 8-bit text (POSIX: 1252) */
#endif
