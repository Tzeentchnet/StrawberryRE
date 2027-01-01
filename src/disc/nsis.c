/* nsis.c - the files inside an NSIS 2.x installer (port of the payload part of tools/disclib/nsis.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Layout (NSIS 2.x fileform.h, checked on this disc's Setup.exe, NSIS 2.25):
 *   at a 512-byte aligned offset, the firstheader (28 bytes): u32 flags, u32 0xDEADBEEF, "NullsoftInst",
 *     u32 header length, u32 length of everything from the firstheader on
 *   solid LZMA: ONE stream (5 props bytes + raw LZMA) holding u32 header length, header, then each file as
 *     u32 length + bytes; a File instruction's data offset counts from the end of the header.
 *   header: u32 flags, 8 blocks (u32 offset, u32 count): pages, sections, entries, strings, lang tables, ...
 *   entry: 7 x u32 = opcode + 6 parameters. Opcode 11 = CreateDirectory/SetOutPath (p1 != 0 = SetOutPath, p0 = path),
 *     20 = File (p1 = name, p2 = data offset).
 *   strings: zero-terminated cp1252, escape bytes 252 (next byte literal), 253 variable, 254 shell folder,
 *     255 language string, each escape followed by 2 bytes.
 * Only solid LZMA is supported here (the format of this disc); the Python reference also reads the other layouts. */
#include "disc.h"
#include "osfile.h"
#include <stdlib.h>
#include <string.h>

static const char *const VARS[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "R0", "R1", "R2", "R3", "R4", "R5", "R6", "R7", "R8", "R9",
    "CMDLINE", "INSTDIR", "OUTDIR", "EXEDIR", "LANGUAGE", "TEMP", "PLUGINSDIR", "HWNDPARENT", "_CLICK", "_OUTDIR"};

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* string p of the string table, variables written as $NAME, cp1252 -> wide */
static void nsis_string(const uint8_t *tab, size_t tab_len, int32_t p, wchar_t *out, size_t outn)
{
    char s[1024];
    size_t k = 0;
    if (p < 0 || (size_t)p >= tab_len) {
        wcsncpy(out, L"$(LSTR)", outn);
        return;
    }
    for (size_t i = (size_t)p; i < tab_len && tab[i] && k < sizeof s - 16; i++) {
        uint8_t c = tab[i];
        if (c < 252) {
            s[k++] = (char)c;
            continue;
        }
        if (c == 252) {
            if (i + 1 < tab_len) s[k++] = (char)tab[++i];
            continue;
        }
        if (i + 2 >= tab_len) break;
        unsigned v = (tab[i + 1] & 0x7fu) | (tab[i + 2] & 0x7fu) << 7;
        i += 2;
        const char *ins = c == 253 ? (v < sizeof VARS / sizeof *VARS ? VARS[v] : "_v") : c == 254 ? "SHELL" : "(LSTR)";
        s[k++] = '$';
        for (; *ins && k < sizeof s - 2; ins++) s[k++] = *ins;
    }
    s[k] = 0;
    osf_from_1252(s, strlen(s), out, outn);
}

int nsis_open(nsis *n, const uint8_t *exe, size_t size)
{
    static const uint8_t SIG[16] = {0xef, 0xbe, 0xad, 0xde, 'N', 'u', 'l', 'l', 's', 'o', 'f', 't', 'I', 'n', 's', 't'};
    memset(n, 0, sizeof *n);
    size_t p;
    for (p = 0; p + 28 <= size; p += 512)
        if (!memcmp(exe + p + 4, SIG, 16)) break;
    if (p + 28 > size) return disc_fail(L"no NSIS firstheader (not an NSIS 2.x installer?)");
    uint32_t hdr_len = rd32(exe + p + 20), all_len = rd32(exe + p + 24);
    if (all_len < 28 || p + all_len > size) return disc_fail(L"NSIS data runs past the end of the file");
    const uint8_t *body = exe + p + 28;
    size_t body_len = all_len - 28;
    if (body_len < 9 || body[0] != 0x5d || !rd32(body + 1))
        return disc_fail(L"this NSIS installer is not solid LZMA: not supported by the C reader yet");
    if (lzma_decode_all(body, body_len, &n->stream, &n->stream_size)) return -1;
    if (n->stream_size < 4 || rd32(n->stream) != hdr_len || 4 + (size_t)hdr_len > n->stream_size) {
        nsis_close(n);
        return disc_fail(L"NSIS header length does not match the firstheader");
    }
    n->hdr = n->stream + 4;
    n->hdr_len = hdr_len;
    n->data_base = 4 + (size_t)hdr_len;

    const uint8_t *h = n->hdr;
    if (hdr_len < 4 + 8 * 8) goto bad;
    uint32_t ent_off = rd32(h + 4 + 8 * 2), ent_n = rd32(h + 4 + 8 * 2 + 4);
    uint32_t str_off = rd32(h + 4 + 8 * 3), lang_off = rd32(h + 4 + 8 * 4);
    if ((uint64_t)ent_off + 28ull * ent_n > hdr_len || str_off > lang_off || lang_off > hdr_len) goto bad;
    const uint8_t *tab = h + str_off;
    size_t tab_len = lang_off - str_off;
    wchar_t outdir[260] = L"$INSTDIR";
    int cap = 0;
    for (uint32_t i = 0; i < ent_n; i++) {
        const uint8_t *e = h + ent_off + 28 * i;
        uint32_t op = rd32(e);
        if (op == 11 && rd32(e + 8)) {
            nsis_string(tab, tab_len, (int32_t)rd32(e + 4), outdir, 260);
        } else if (op == 20) {
            if (n->nfiles == cap) {
                int ncap = cap ? cap * 2 : 64;
                nsis_file *f = realloc(n->files, sizeof *f * (size_t)ncap);
                if (!f) {
                    nsis_close(n);
                    return disc_fail(L"out of memory");
                }
                n->files = f;
                cap = ncap;
            }
            nsis_file *f = &n->files[n->nfiles++];
            wcscpy(f->outdir, outdir);
            nsis_string(tab, tab_len, (int32_t)rd32(e + 8), f->name, 260);
            f->data_off = rd32(e + 12);
        }
    }
    return 0;
bad:
    nsis_close(n);
    return disc_fail(L"corrupt NSIS header");
}

int nsis_file_data(const nsis *n, uint32_t off, const uint8_t **data, uint32_t *size)
{
    if (n->data_base > n->stream_size || off > n->stream_size - n->data_base)
        return disc_fail(L"NSIS file offset %u is past the end of the data", off);
    size_t p = n->data_base + off;
    if (n->stream_size - p < 4) return disc_fail(L"NSIS file offset %u is past the end of the data", off);
    uint32_t len = rd32(n->stream + p);
    if ((len & 0x80000000u) || len > n->stream_size - p - 4)
        return disc_fail(L"NSIS file at offset %u runs past the end of the data", off);
    *data = n->stream + p + 4;
    *size = len;
    return 0;
}

void nsis_close(nsis *n)
{
    free(n->stream);
    free(n->files);
    memset(n, 0, sizeof *n);
}
