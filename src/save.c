/* save.c - the progress and game.sav (docs/MENU.md §10). See save.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "save.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#endif

typedef char save_size_check[sizeof(SaveFile) == 0xd4 && sizeof(SaveProgress) == 0x20 ? 1 : -1];

void save_progress_clear(SaveProgress *p) { memset(p, 0, sizeof *p); }

int save_slot_free(const SaveProgress *p) { return p->level == 0 && p->difficulty == 0; }

int save_check(const wchar_t *path)
{
    FILE *f = path ? _wfopen(path, L"rb") : NULL;
    if (!f) return 7;
    fclose(f);
    return 0;
}

/* -1 the file does not open, 0 it is cut short or of another version, 1 read; *s is cleared unless 1 */
static int load(SaveFile *s, const wchar_t *path)
{
    memset(s, 0, sizeof *s);
    FILE *f = path ? _wfopen(path, L"rb") : NULL;
    if (!f) return -1;
    size_t n = fread(s, 1, sizeof *s, f);
    fclose(f);
    if (n == sizeof *s && s->version == SAVE_VERSION) return 1;
    memset(s, 0, sizeof *s);
    return 0;
}

int save_read(SaveFile *s, const wchar_t *path) { return s && load(s, path) == 1; }

int save_damaged(const wchar_t *path)
{
    SaveFile s;
    return load(&s, path) == 0;
}

int save_write(SaveFile *s, const wchar_t *path)
{
    if (!s || !path) return 0;
    wchar_t dir[520], partial[528], bak[528];
    wcsncpy(dir, path, 519);
    dir[519] = 0;
    wchar_t *sl = wcsrchr(dir, L'\\'), *sl2 = wcsrchr(dir, L'/');
    if (sl2 && (!sl || sl2 > sl)) sl = sl2;
    if (sl && sl > dir) {
        *sl = 0;
        _wmkdir(dir);
    }
    if (_snwprintf(partial, 527, L"%ls.partial", path) < 0) return 0;
    partial[527] = 0;
    SaveFile out = *s;
    out.version = SAVE_VERSION;
    FILE *f = _wfopen(partial, L"wb");
    if (!f) return 0;
    int ok = fwrite(&out, 1, sizeof out, f) == sizeof out;
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        _wremove(partial);
        return 0;
    }
    int keep = save_damaged(path) && _snwprintf(bak, 527, L"%ls.bak", path) > 0;
    bak[527] = 0;
#ifdef _WIN32
    if (keep) MoveFileExW(path, bak, MOVEFILE_REPLACE_EXISTING);
    if (!MoveFileExW(partial, path, MOVEFILE_REPLACE_EXISTING)) {
        _wremove(partial);
        return 0;
    }
#else
    if (keep) _wrename(path, bak);
    if (_wrename(partial, path) != 0) {
        _wremove(partial);
        return 0;
    }
#endif
    s->version = SAVE_VERSION;
    return 1;
}
