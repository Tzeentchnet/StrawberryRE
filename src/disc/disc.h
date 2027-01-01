/* disc.h - reading the game disc: image files, the ISO9660/Joliet file system, a mounted drive or a folder copy,
 * and the two containers on it (Microsoft Cabinet, NSIS installer).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * C port of tools/disclib/ (image.py, iso9660.py, cab.py, nsis.py); the Python version is the reference, and both must
 * list the same files with the same SHA-1s. Paths are wide (wchar_t) everywhere; paths inside the disc use '/'.
 * Errors: functions return 0 on success and -1 on failure, with a message in disc_err (one per thread is not needed:
 * the installer is single-threaded). */
#ifndef STRAWBERRYRE_DISC_H
#define STRAWBERRYRE_DISC_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

extern wchar_t disc_err[512];
int disc_fail(const wchar_t *fmt, ...); /* formats into disc_err, returns -1 */
int disc_safe_relpath(const wchar_t *rel); /* 1 if relative path stays inside destination (no root, drive, control chars, or "..") */

/* --- image.c: sector reader ---------------------------------------------------------------------------------------- */
/* User data (2048 bytes) of logical sector lba of the data track, whatever the layout on disk:
 *   .iso (2048), .bin/.img/.mdf raw 2352 (Mode 1: data at +16, Mode 2 Form 1: at +24), .mdf 2448 (2352 + 96 subchannel).
 * Layout from the descriptor (.mds, .cue, .ccd, the trailer of a .nrg) when there is one, checked against the sync
 * pattern of LBA 16. */
typedef struct disc_image {
    void *h;              /* the data file (osfile.h) */
    uint32_t sector_size; /* bytes per sector in the file */
    uint32_t data_off;    /* offset of the 2048 user bytes in a sector */
    uint64_t start;       /* file offset of LBA 0 */
    uint32_t sectors;     /* sectors in the track (0 = up to the end of the file) */
    uint8_t *raw;         /* scratch for raw reads */
    wchar_t desc[300];    /* human-readable description of the layout */
} disc_image;

int img_open(disc_image *im, const wchar_t *path);
int img_read(disc_image *im, uint32_t lba, uint32_t count, uint8_t *out); /* count <= IMG_MAX_RUN */
void img_close(disc_image *im);
#define IMG_MAX_RUN 32

/* --- iso9660.c: the file system (also a folder or drive behind the same interface) -------------------------------- */
typedef struct disc_extent { uint32_t lba, size; } disc_extent;

typedef struct disc_entry {
    wchar_t *path;      /* '/'-separated, no ";1" */
    uint64_t size;
    disc_extent *ext;   /* image: the extents in order */
    int next;
    wchar_t *fspath;    /* folder source: the full path on disk */
} disc_entry;

typedef struct disc_fs {
    int is_image;
    disc_image img;
    int joliet;
    wchar_t label[64];
    disc_entry *e;
    int n, cap;
} disc_fs;

/* src: an image file (.mds/.mdf/.iso/.bin/.cue/.img/.ccd/.nrg), a drive ("E:" or "E:\") or a folder */
int fs_open(disc_fs *fs, const wchar_t *src);
const disc_entry *fs_find(const disc_fs *fs, const wchar_t *path); /* case-insensitive, '/' or '\' */
void fs_close(disc_fs *fs);

/* a file of the source as a read/seek stream */
typedef struct disc_file {
    disc_fs *fs;
    const disc_entry *e;
    void *h;              /* folder source: the file (osfile.h) */
    uint64_t pos;
    uint8_t *buf;         /* image source: IMG_MAX_RUN sectors of user data */
    uint64_t buf_off;     /* file offset of buf[0] */
    uint32_t buf_len;
} disc_file;

int df_open(disc_file *f, disc_fs *fs, const disc_entry *e);
size_t df_read(disc_file *f, void *dst, size_t n); /* bytes read; short only at the end of the file or on error */
int df_seek(disc_file *f, uint64_t pos);
void df_close(disc_file *f);
int df_slurp(disc_fs *fs, const disc_entry *e, uint8_t **data, size_t *size); /* whole file into malloc'ed memory */

/* --- sha1.c ------------------------------------------------------------------------------------------------------- */
typedef struct sha1_ctx { uint32_t h[5]; uint64_t len; uint8_t buf[64]; uint32_t n; } sha1_ctx;
void sha1_init(sha1_ctx *c);
void sha1_update(sha1_ctx *c, const void *data, size_t n);
void sha1_hex(sha1_ctx *c, char out[41]); /* finishes the hash */

/* --- cab.c: Microsoft Cabinet; stored, MSZIP and LZX --------------------------------------------------------------- */
/* For each file of the cabinet, want() gives the destination path (or NULL to skip it). The file is written to
 * <dest>.partial, hashed while written, then renamed; done() is called with its size and SHA-1. */
typedef struct cab_sink {
    const wchar_t *(*want)(void *ctx, const wchar_t *name, uint32_t size);
    int (*done)(void *ctx, const wchar_t *name, const wchar_t *dest, uint64_t size, const char *sha1);
    void *ctx;
} cab_sink;

int cab_extract(disc_fs *fs, const disc_entry *e, const cab_sink *sink);

/* --- lzx.c: the LZX decompressor of cabinets ------------------------------------------------------------------------ */
typedef struct lzx lzx;
lzx *lzx_new(int window_bits); /* 15 to 21; NULL = out of range or out of memory */
int lzx_frame(lzx *z, const uint8_t *in, size_t in_size, uint8_t *out, uint32_t n); /* one CFDATA into n <= 32768 bytes */
void lzx_free(lzx *z);

/* --- lzma.c: raw LZMA (5 props bytes + stream, no end marker needed) ------------------------------------------------- */
int lzma_decode_all(const uint8_t *in, size_t in_size, uint8_t **out, size_t *out_size);

/* --- nsis.c: NSIS 2.x installer, solid LZMA (as on this disc) -------------------------------------------------------- */
typedef struct nsis_file {
    wchar_t outdir[260];  /* $OUTDIR of the File instruction, e.g. "$INSTDIR\Shaders" */
    wchar_t name[260];
    uint32_t data_off;
} nsis_file;

typedef struct nsis {
    uint8_t *stream;      /* the decompressed solid stream */
    size_t stream_size;
    size_t data_base;
    const uint8_t *hdr;
    uint32_t hdr_len;
    nsis_file *files;
    int nfiles;
} nsis;

int nsis_open(nsis *n, const uint8_t *exe, size_t size);
int nsis_file_data(const nsis *n, uint32_t off, const uint8_t **data, uint32_t *size);
void nsis_close(nsis *n);

#endif
