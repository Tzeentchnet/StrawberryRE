/* inflate.h - raw deflate.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef STRAWBERRYRE_INFLATE_H
#define STRAWBERRYRE_INFLATE_H
#include <stddef.h>
#include <stdint.h>

/* src into out[from] .. out[n - 1]; out[0] .. out[from - 1] is the history that matches may reach back to. 0 = all n are
 * there (what follows in src is not looked at) */
int inflate_raw(const uint8_t *src, size_t sn, uint8_t *out, size_t from, size_t n);
#endif
