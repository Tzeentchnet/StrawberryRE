/* setupui.h - the first-start window (src/setupui.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_SETUPUI_H
#define STRAWBERRYRE_SETUPUI_H

#include <stddef.h>
#include <wchar.h>

/* Show the install window until it is closed. 1 = the player pressed Play: play_dir holds the install folder to start;
 * 0 = closed; -1 = the window could not be created. */
int setupui_run(wchar_t *play_dir, size_t n);

#endif
