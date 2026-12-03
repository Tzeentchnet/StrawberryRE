/* install.h - the installer/extractor (ROADMAP Phase 1) and its checks.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_INSTALL_H
#define STRAWBERRYRE_INSTALL_H

#include "gencfg.h"
#include <wchar.h>

/* console output (main.c): UTF-16 to the console, UTF-8 when redirected */
void say(const wchar_t *fmt, ...);
void say_err(const wchar_t *fmt, ...);

typedef struct install_opts {
    const wchar_t *src;   /* image file, drive or folder */
    const wchar_t *dest;  /* install folder */
    const char *lang;     /* "eng", "fra", "nor", "dan" */
    int print_exe;        /* also install Print.exe */
    int all_voices;       /* all four Voices\<Lang>\, not only lang's (the rest of StrawData is always installed, Q7) */
    int fullscreen;       /* leave out the windowed-mode shim (d3d9.dll + StrawberryRE.ini); default: install it */
    int borderless;       /* StrawberryRE.ini [Original] Borderless, when the ini is new */
    int scale;            /* StrawberryRE.ini [Original] Scale 1-4, when the ini is new (0 = 1) */
    int skip_intro;       /* StrawberryRE.ini [Original] SkipIntro, when the ini is new */
    gencfg_opts cfg;      /* general.cfg to write when the folder has none */
} install_opts;

int install_run(const install_opts *o);       /* 0 = done, every known file verified */
int install_verify(const wchar_t *dir);       /* 0 = every file in install.json matches */
int install_list(const wchar_t *src);         /* list the disc and the Setup.exe payload with SHA-1s */
const char *install_default_lang(void);       /* from the Windows UI language; "eng" if not on this disc */

#endif
