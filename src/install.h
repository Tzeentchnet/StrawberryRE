/* install.h - the installer/extractor (ROADMAP Phase 1) and its checks.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_INSTALL_H
#define STRAWBERRYRE_INSTALL_H

#include "gencfg.h"
#include <wchar.h>

/* console output (main.c): UTF-16 to the console, UTF-8 when redirected */
void say(const wchar_t *fmt, ...);
void say_err(const wchar_t *fmt, ...);
/* when set, say/say_err hand their text here instead of the console (the setup window, src/setupui.c); called from
 * whatever thread printed */
extern void (*say_hook)(int is_err, const wchar_t *text);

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
    /* optional, for the setup window: bytes written so far out of install_expected_bytes(), after each file; and a
     * flag that stops the install at the next file (install.json is then not written: an incomplete install) */
    void (*progress)(void *ctx, unsigned long long done, unsigned long long total);
    void *progress_ctx;
    volatile long *cancel;
} install_opts;

int install_run(const install_opts *o);       /* 0 = done; on the known disc every known file verified, another
                                                 edition installed unverified (install.c, known_disc) */
int install_verify(const wchar_t *dir);       /* 0 = every file in install.json matches */
int install_list(const wchar_t *src);         /* list the disc and the Setup.exe payload with SHA-1s */
const char *install_default_lang(void);       /* from the Windows UI language; "eng" if not on this disc */
/* bytes an install with these options writes, from the known disc's manifest (src/datafiles.h); the windowed-mode shim
 * and the text files are not counted */
unsigned long long install_expected_bytes(const install_opts *o);

#endif
