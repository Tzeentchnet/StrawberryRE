/* view.h - StrawberryRE.exe --view LEVEL (src/view.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_VIEW_H
#define STRAWBERRYRE_VIEW_H

#include <wchar.h>

/* gamedir holds StrawData\; argv = the arguments after --view (with --dir already taken out). Returns the exit code */
int view_run(const wchar_t *gamedir, int argc, wchar_t **argv);

#endif
