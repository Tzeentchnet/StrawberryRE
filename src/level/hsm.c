/* hsm.c - the .hsm GPU meshes (docs/FORMAT_HSM.md; loader 0x41eae0/0x41eea0, ported from tools/hsmparse.py).
 * The streams stay in the file buffer: the caller uploads them as they are (declaration 1, FORMAT_VSH.md §2).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "level.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG_BML1 0x424d4c31u
#define TAG_EML1 0x454d4c31u
#define TAG_MSH1 0x48534d31u
#define TAG_SKIP 0x534b4950u
#define TAG_STR1 0x53545231u
#define TAG_PCK1 0x50434b31u

const uint32_t hsm_stride[HSM_NSTREAM] = { 12, 12, 16, 4, 4, 8 };

typedef struct {
    const unsigned char *p;
    size_t n, o;
    int bad;
} Rd;

static uint32_t u32(Rd *r)
{
    if (r->bad || r->n - r->o < 4) {
        r->bad = 1;
        return 0;
    }
    uint32_t v;
    memcpy(&v, r->p + r->o, 4);
    r->o += 4;
    return v;
}

void hsm_free(Hsm *h)
{
    if (h->obj)
        for (uint32_t i = 0; i < h->nobj; i++) free(h->obj[i].pack);
    free(h->obj);
    free(h->data);
    memset(h, 0, sizeof *h);
}

/* stream type -> (slot, format code, components); the PC build's native formats (0x41edc0) */
static int stream_slot(uint32_t type, uint32_t *fmt, uint32_t *comp)
{
    switch (type) {
    case 0x0001: *fmt = 1, *comp = 3; return HSM_POS;
    case 0x0004: *fmt = 1, *comp = 3; return HSM_NRM;
    case 0x0010: *fmt = 5, *comp = 4; return HSM_COLOR;
    case 0x0012: *fmt = 1, *comp = 2; return HSM_UV;
    case 0x0020: *fmt = 1, *comp = 4; return HSM_WEIGHT;
    case 0x0021: *fmt = 5, *comp = 4; return HSM_SLOT;
    case 0x1000: *fmt = 4, *comp = 3; return HSM_NSTREAM;   /* the index stream */
    }
    return -1;
}

static const char *read_mesh(Rd *r, HsmObject *o)
{
    o->nvert = u32(r);
    uint32_t nvs = u32(r);
    o->ntri = u32(r);
    uint32_t nis = u32(r);
    o->npack = u32(r);
    uint32_t maxpal = u32(r);
    if (r->bad || o->npack > (r->n - r->o) / 36 || maxpal > 16) return "bad mesh header";
    for (uint32_t s = 0; s < nvs + nis; s++) {
        uint32_t tag = u32(r), size = u32(r), type = u32(r), not_native = u32(r), fmt = u32(r), comp = u32(r);
        if (r->bad || tag != TAG_STR1 || size < 16 || size - 16 > r->n - r->o) return "bad stream";
        uint32_t want_fmt = 0, want_comp = 0;
        int slot = stream_slot(type, &want_fmt, &want_comp);
        uint64_t count = slot == HSM_NSTREAM ? o->ntri : o->nvert;
        uint64_t esize = want_fmt == 1 ? 4 : want_fmt == 4 ? 2 : 1;
        /* 0x41eea0 skips a stream it cannot use; every stream of the data is usable, so here that is an error */
        if (slot < 0 || not_native || fmt != want_fmt || comp != want_comp || size - 16 != esize * comp * count)
            return "unexpected stream";
        if (slot == HSM_NSTREAM) o->tri = (const uint16_t *)(r->p + r->o);
        else o->stream[slot] = r->p + r->o;
        r->o += size - 16;
    }
    for (int s = 0; s < HSM_NSTREAM; s++)
        if (!o->stream[s]) return "missing stream";
    if (!o->tri) return "missing index stream";
    o->pack = calloc(o->npack ? o->npack : 1, sizeof *o->pack);
    if (!o->pack) return "out of memory";
    for (uint32_t k = 0; k < o->npack; k++) {
        HsmPack *p = &o->pack[k];
        uint32_t tag = u32(r), size = u32(r);
        p->field4 = u32(r);
        p->material = u32(r);
        p->first_vertex = u32(r);
        p->nvertex = u32(r);
        p->first_tri = u32(r);
        p->ntri = u32(r);
        p->npal = u32(r);
        if (r->bad || tag != TAG_PCK1 || p->npal > 16 || size != 28 + 4 * p->npal) return "bad pack";
        for (uint32_t i = 0; i < p->npal; i++) p->pal[i] = u32(r);
        if ((uint64_t)p->first_vertex + p->nvertex > o->nvert || (uint64_t)p->first_tri + p->ntri > o->ntri)
            return "pack out of range";
    }
    return r->bad ? "truncated pack" : NULL;
}

int hsm_load(const wchar_t *path, Hsm *h, char *err, size_t errn)
{
    memset(h, 0, sizeof *h);
    size_t size;
    unsigned char *data = level_read_file(path, &size, err, errn);
    if (!data) return -1;
    h->data = data;
    Rd r = { data, size, 0, 0 };
    const char *why = NULL;
    if (u32(&r) != TAG_BML1 || u32(&r) != 8) {
        why = "not a .hsm file";
        goto out;
    }
    h->nobj = u32(&r);
    u32(&r);   /* exporter version, unused */
    if (r.bad || h->nobj > size / 12) {
        why = "bad header";
        goto out;
    }
    h->obj = calloc(h->nobj ? h->nobj : 1, sizeof *h->obj);
    if (!h->obj) {
        why = "out of memory";
        goto out;
    }
    for (uint32_t i = 0;; i++) {
        uint32_t tag = u32(&r), sz = u32(&r);
        if (r.bad) {
            why = "truncated";
            break;
        }
        if (tag == TAG_EML1) {
            if (i != h->nobj) why = "object count";
            else if (r.o != size) why = "bytes after the end tag";
            break;
        }
        if (i >= h->nobj) {
            why = "more objects than the header says";
            break;
        }
        uint32_t id = u32(&r);
        if (id != i) {   /* "Object ID is bad : %d != %d" */
            why = "object id";
            break;
        }
        if (tag == TAG_SKIP && sz == 0) h->obj[i].skip = 1;
        else if (tag == TAG_MSH1 && sz == 28) {
            if ((why = read_mesh(&r, &h->obj[i]))) break;
        } else {
            why = "unexpected chunk";
            break;
        }
    }
out:
    if (why) {
        snprintf(err, errn, "%s at 0x%zx", why, r.o);
        hsm_free(h);
        return -1;
    }
    return 0;
}
