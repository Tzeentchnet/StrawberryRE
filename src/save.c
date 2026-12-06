/* save.c - the progress and game.sav (docs/MENU.md §10). See save.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "save.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#ifdef _WIN32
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

int save_read(SaveFile *s, const wchar_t *path)
{
    FILE *f = path ? _wfopen(path, L"rb") : NULL;
    if (!f) return 0;
    size_t n = fread(s, 1, sizeof *s, f);
    (void)n;   /* 0x447160: the count is not checked */
    fclose(f);
    return s->version == SAVE_VERSION;
}

int save_write(SaveFile *s, const wchar_t *path)
{
    if (!path) return 0;
    {   /* the recomp's saves\ folder may not be there yet; the original writes next to itself */
        wchar_t dir[520];
        wcsncpy(dir, path, 519);
        dir[519] = 0;
        wchar_t *sl = wcsrchr(dir, L'\\');
        if (sl && sl > dir) *sl = 0, _wmkdir(dir);
    }
    FILE *f = _wfopen(path, L"wb");
    if (!f) return 0;
    s->version = SAVE_VERSION;
    fwrite(s, 1, sizeof *s, f);
    fclose(f);
    return 1;
}
