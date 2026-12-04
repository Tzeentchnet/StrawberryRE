/* crtrand.h - the MSVC C runtime rand() that Strawberry.exe links (0x49ec88), its one random number stream.
 *
 * Derived from jjmhalew/WoodyRE src/crtrand.h (GPL-3.0-or-later). rand: holdrand = holdrand * 214013 + 2531011 in the
 * per-thread data, returns (holdrand >> 16) & 0x7fff. Unlike Woody.exe, Strawberry.exe calls srand: LoadLevel 0x406760
 * calls 0x41ffb0(1) = srand(1) at every level load (0x406795), so the stream restarts at 1 with each level. The game's
 * wrappers 0x41ffc0.. and the VM's RANDOM (0x4493b4) draw from it (5 call sites in all).
 *
 * crt_rand() and crt_srand() are defined in ekovm.c, which both the game and the ekorun harness link.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef CRTRAND_H
#define CRTRAND_H
#include <stdint.h>

uint32_t crt_rand(void);          /* 0x49ec88: 0..32767 */
void crt_srand(uint32_t seed);    /* 0x49ec7e */
uint32_t crt_rand_seed(void);     /* the seed (holdrand) as it is now, for logs */

#endif
