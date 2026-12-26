/* The game's own executable and libraries, prepared on the device instead of being shipped in the APK: the same bytes that
 * tools/lift_cryostasis.py made for the lifter (`upx -d`, then tools/pe_rebase.py of the BioShock port), see
 * tests/run_cryo_image_test.py. fmodex.dll is packed with UPX 2.01.
 *
 * The UPX part (NRV2E decoder, call filter, rebuilding of relocations, imports and exports) follows UCL and UPX:
 * Copyright (C) 1996-2024 Markus Franz Xaver Johannes Oberhumer
 * Copyright (C) 1996-2024 Laszlo Molnar
 * GPL-2.0-or-later, https://upx.github.io */
#include "cryo_image.h"

#include <stdlib.h>
#include <string.h>

#define LIMIT (64u << 20)
#define OPTIONAL 0xE0u            /* PE32 optional header with its 16 directories */

typedef struct { const uint8_t *p; size_t n; } view;

static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }
static uint32_t get32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
static int fits(size_t n, uint64_t at, uint64_t size) { return at <= n && size <= n - at; }

/* The PE header's offset, 0 if this is no PE32 i386 file with its section table inside. */
static uint32_t pe_header(const uint8_t *file, size_t size)
{
    if (size < 0x40 || size > LIMIT || file[0] != 'M' || file[1] != 'Z') return 0;
    uint32_t pe = get32(file + 0x3C);
    if (pe < 0x40 || !fits(size, pe, 0x18 + OPTIONAL) || memcmp(file + pe, "PE\0\0", 4) || get16(file + pe + 4) != 0x14C ||
        get16(file + pe + 0x18) != 0x10B || get16(file + pe + 0x14) != OPTIONAL ||
        !fits(size, pe + 0x18 + OPTIONAL, 40u * (uint64_t)get16(file + pe + 6))) return 0;
    return pe;
}

/* File offset of `size` bytes at an RVA, all inside one section's raw data; UINT32_MAX if there are none. */
static uint32_t file_offset(const uint8_t *file, size_t n, uint32_t pe, uint32_t rva, uint32_t size)
{
    const uint8_t *s = file + pe + 0x18 + OPTIONAL;
    for (uint32_t i = 0, count = get16(file + pe + 6); i < count; ++i, s += 40) {
        uint32_t va = get32(s + 12), raw_size = get32(s + 16), raw = get32(s + 20);
        if (rva < va || !fits(raw_size, rva - va, size)) continue;
        return fits(n, (uint64_t)raw + (rva - va), size) ? raw + (rva - va) : UINT32_MAX;
    }
    return UINT32_MAX;
}

static int rebase(uint8_t *file, size_t n, uint32_t base, const char **why)
{
    uint32_t pe = pe_header(file, n), old = get32(file + pe + 0x34), delta = base - old;
    if (!delta) return 1;
    uint32_t rva = get32(file + pe + 0xA0), left = get32(file + pe + 0xA4);
    *why = "no usable relocations";
    if (!rva || left < 8) return 0;
    while (left >= 8) {
        uint32_t at = file_offset(file, n, pe, rva, 8);
        if (at == UINT32_MAX) return 0;
        uint32_t page = get32(file + at), size = get32(file + at + 4);
        if (!size && !page) break;
        if (size < 8 || size > left || (size & 1) || (at = file_offset(file, n, pe, rva, size)) == UINT32_MAX) return 0;
        for (uint32_t i = 8; i < size; i += 2) {
            uint32_t entry = get16(file + at + i), type = entry >> 12;
            if (!type) continue;
            uint32_t target = type == 3 ? file_offset(file, n, pe, page + (entry & 0xFFF), 4) : UINT32_MAX;
            if (target == UINT32_MAX) return 0;
            put32(file + target, get32(file + target) + delta);
        }
        rva += size;
        left -= size;
    }
    put32(file + pe + 0x34, base);
    return 1;
}

/* ------------------------------------------------------------------ UPX */
typedef struct { const uint8_t *p; size_t n, at; uint32_t bits, left; int bad; } nrv;

static uint32_t nrv_byte(nrv *s) { if (s->at >= s->n) { s->bad = 1; return 0; } return s->p[s->at++]; }
static uint32_t nrv_bit(nrv *s)
{
    if (!s->left) {
        if (!fits(s->n, s->at, 4)) { s->bad = 1; return 1; }        /* 1 ends every loop below */
        s->bits = get32(s->p + s->at);
        s->at += 4;
        s->left = 32;
    }
    return s->bits >> --s->left & 1;
}

static int nrv2e(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size)
{
    nrv s = {in, in_size, 0, 0, 0, 0};
    size_t at = 0;
    uint32_t last = 1;
    while (!s.bad) {
        while (nrv_bit(&s)) {
            if (s.bad || at >= out_size) return 0;
            out[at++] = (uint8_t)nrv_byte(&s);
        }
        uint32_t offset = 1, length;
        for (;;) {
            offset = offset * 2 + nrv_bit(&s);
            if (s.bad || offset > 0x2000000u) return 0;
            if (nrv_bit(&s)) break;
            offset = (offset - 1) * 2 + nrv_bit(&s);
        }
        if (offset == 2) {
            offset = last;
            length = nrv_bit(&s);
        } else {
            offset = (offset - 3) * 256 + nrv_byte(&s);
            if (offset == UINT32_MAX) return !s.bad && at == out_size;
            length = ~offset & 1;
            last = offset = (offset >> 1) + 1;
        }
        if (length) length = 1 + nrv_bit(&s);
        else if (nrv_bit(&s)) length = 3 + nrv_bit(&s);
        else {
            length = 1;
            do {
                length = length * 2 + nrv_bit(&s);
                if (s.bad || length > LIMIT) return 0;
            } while (!nrv_bit(&s));
            length += 3;
        }
        length += 1 + (offset > 0x500);
        if (s.bad || offset > at || length > out_size - at) return 0;
        for (; length; --length, ++at) out[at] = out[at - offset];
    }
    return 0;
}

/* Filter 0x26: targets of E8/E9 stored big endian, marked with a byte the code does not use there. */
static void unfilter(uint8_t *code, uint32_t size, uint32_t add, uint8_t mark)
{
    for (uint32_t i = 0; size >= 5 && i <= size - 5; ++i)
        if ((code[i] == 0xE8 || code[i] == 0xE9) && code[i + 1] == mark) {
            put32(code + i + 1, get32be(code + i + 1) - ((uint32_t)mark << 24) - (i + 1) - add);
            i += 4;
        }
}

typedef struct {
    view in;                      /* what the packer's stub sees: the unpacked data, from the first section on */
    uint8_t *out;                 /* the same span of the image being rebuilt */
    uint32_t first;               /* RVA of in.p[0] */
    view packed;                  /* the packed file's last section, its RVA below: names and exports stay there */
    uint32_t packed_rva;
    uint8_t header[0x18 + OPTIONAL];
} upx;

static uint8_t *at_rva(const upx *u, uint32_t rva, uint32_t size)
{
    return rva >= u->first && fits(u->in.n, rva - u->first, size) ? u->out + (rva - u->first) : NULL;
}
static const uint8_t *packed_at(const upx *u, uint32_t rva, uint32_t size)
{
    return rva >= u->packed_rva && fits(u->packed.n, rva - u->packed_rva, size) ? u->packed.p + (rva - u->packed_rva) : NULL;
}
/* Length of the string there with its end, 0 if it does not end inside. */
static uint32_t text_size(const uint8_t *p, size_t n)
{
    const uint8_t *end = n ? memchr(p, 0, n) : NULL;
    return end ? (uint32_t)(end - p) + 1 : 0;
}
static const uint8_t *packed_text(const upx *u, uint32_t rva, uint32_t *size)
{
    const uint8_t *p = packed_at(u, rva, 1);
    return p && (*size = text_size(p, u->packed.n - (rva - u->packed_rva))) ? p : NULL;
}

static int compare32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static int upx_relocations(upx *u, uint32_t list, uint32_t image_base)
{
    uint32_t dir = get32(u->header + 0xA0), room = get32(u->header + 0xA4), count = 0, place = (uint32_t)-4;
    if (list >= u->in.n) return 0;
    const uint8_t *p = u->in.p + list, *end = u->in.p + u->in.n;
    uint32_t *rows = malloc((size_t)(end - p) * sizeof *rows);
    int ok = 0;
    if (!rows) return 0;
    for (; p < end && *p; ++p) {
        uint32_t step = *p;
        if (step >= 0xF0) {
            if (end - p < 3) goto done;
            step = (step & 15) << 16 | get16(p + 1);
            p += 2;
            if (!step) {
                if (end - p < 5) goto done;
                step = get32(p + 1);
                p += 4;
            }
        }
        place += step;
        if (!fits(u->in.n, place, 4)) goto done;
        put32(u->out + place, get32be(u->in.p + place) + image_base + u->first);
        rows[count++] = place + u->first;
    }
    if (p == end) goto done;
    qsort(rows, count, sizeof *rows, compare32);
    uint8_t *out = at_rva(u, dir, room);
    if (!out) goto done;
    uint32_t used = 0;
    for (uint32_t i = 0; i < count;) {
        uint32_t page = rows[i] & ~0xFFFu, start = used;
        if (!fits(room, used, 8)) goto done;
        for (used += 8; i < count && (rows[i] & ~0xFFFu) == page; ++i, used += 2) {
            if (!fits(room, used, 2)) goto done;
            put16(out + used, 0x3000u | (rows[i] & 0xFFF));
        }
        if (used & 2) {
            if (!fits(room, used, 2)) goto done;
            put16(out + used, 0);
            used += 2;
        }
        put32(out + start, page);
        put32(out + start + 4, used - start);
    }
    memset(out + used, 0, room - used);
    ok = 1;
done:
    free(rows);
    return ok;
}

static int upx_imports(upx *u, uint32_t list, uint32_t names, uint32_t packed_imports)
{
    uint32_t dir = get32(u->header + 0x80);
    if (list >= u->in.n) return 0;
    uint32_t dll_bytes = 0;
    for (int pass = 0; pass < 2; ++pass) {                          /* 0: only the length of the DLL names */
        uint32_t dll_at = names, name_at = names, names_start = 0, descriptor = dir, sum = 0;
        if (pass) name_at = names_start = names + ((dll_bytes + 1) & ~1u);
        size_t at = list;
        for (;;) {
            if (!fits(u->in.n, at, 4)) return 0;
            uint32_t dll = get32(u->in.p + at), size;
            if (!dll) break;
            if (!fits(u->in.n, at, 8)) return 0;
            uint32_t slot = get32(u->in.p + at + 4) + u->first;
            const uint8_t *name = packed_text(u, packed_imports + dll, &size);
            if (!name) return 0;
            sum += size;
            if (pass) {
                uint8_t *row = at_rva(u, descriptor, 20);
                if (!row) return 0;
                uint32_t to = names ? dll_at : get32(row + 12);
                uint8_t *target = at_rva(u, to, size);
                if (!target) return 0;
                memcpy(target, name, size);
                put32(row + 12, to);
                put32(row + 16, slot);
                dll_at += size;
                descriptor += 20;
            }
            for (at += 8;; slot += 4) {
                if (at >= u->in.n) return 0;
                uint32_t kind = u->in.p[at], value = 0;
                uint8_t *cell = pass ? at_rva(u, slot, 4) : NULL;
                if (pass && !cell) return 0;
                if (!kind) { if (pass) put32(cell, 0); ++at; break; }
                if (kind == 1) {
                    uint32_t length = text_size(u->in.p + at + 1, u->in.n - at - 1);
                    if (!length) return 0;
                    if (pass) {
                        if (names && ((name_at - names_start) & 1)) --name_at;
                        uint32_t to = names ? name_at : get32(cell);
                        uint8_t *target = at_rva(u, to, length + 2);
                        if (!target) return 0;
                        memcpy(target + 2, u->in.p + at + 1, length);
                        value = to;
                        name_at += 2 + length;
                    }
                    at += 1 + (size_t)length;
                } else if (kind == 0xFF) {
                    if (!fits(u->in.n, at, 3)) return 0;
                    value = get16(u->in.p + at + 1) | 0x80000000u;
                    at += 3;
                } else {
                    if (!fits(u->in.n, at, 5)) return 0;
                    const uint8_t *link = packed_at(u, packed_imports + get32(u->in.p + at + 1), 4);
                    if (!link) return 0;
                    value = get32(link);
                    at += 5;
                }
                if (pass) put32(cell, value);
            }
        }
        dll_bytes = sum;
    }
    return 1;
}

/* The packer moved the export directory next to its own resources; the original place gets it back. */
static int upx_exports(upx *u, uint32_t from)
{
    uint32_t to = get32(u->header + 0x78), room = get32(u->header + 0x7C), size;
    if (!room || to == from) return 1;
    const uint8_t *in = packed_at(u, from, 40);
    uint8_t *out = at_rva(u, to, room);
    if (!in || !out || room < 40) return 0;
    uint32_t functions = get32(in + 20), named = get32(in + 24);
    if (functions > 0x10000 || named > 0x10000) return 0;
    uint32_t addresses = 40, pointers = addresses + 4 * functions, ordinals = pointers + 4 * named, text = ordinals + 2 * named;
    const uint8_t *in_addresses = packed_at(u, get32(in + 28), 4 * functions), *in_names = packed_at(u, get32(in + 32), 4 * named),
        *in_ordinals = packed_at(u, get32(in + 36), 2 * named), *name = packed_text(u, get32(in + 12), &size);
    if (!in_addresses || (named && (!in_names || !in_ordinals)) || !name || !fits(room, text, size)) return 0;
    memcpy(out, in, 40);
    put32(out + 12, to + text);
    put32(out + 28, to + addresses);
    put32(out + 32, to + pointers);
    put32(out + 36, to + ordinals);
    memcpy(out + addresses, in_addresses, 4 * (size_t)functions);
    if (named) memcpy(out + ordinals, in_ordinals, 2 * (size_t)named);
    memcpy(out + text, name, size);
    text += size;
    for (uint32_t i = 0; i < named; ++i) {
        name = packed_text(u, get32(in_names + 4 * i), &size);
        if (!name || !fits(room, text, size)) return 0;
        put32(out + pointers + 4 * i, to + text);
        memcpy(out + text, name, size);
        text += size;
    }
    return 1;
}

static uint8_t *unpack(const uint8_t *file, size_t n, uint32_t pe, size_t *out_size, const char **why)
{
    const uint8_t *sections = file + pe + 0x18 + OPTIONAL, *mark = NULL;
    uint8_t *data = NULL, *image = NULL, *result = NULL;
    *why = "unsupported UPX format";
    if (get16(file + pe + 6) != 3) return NULL;
    for (size_t at = pe; at + 32 <= n && at < pe + 0x800u; ++at) if (!memcmp(file + at, "UPX!", 4)) { mark = file + at; break; }
    /* version, format 9 (w32/pe), method 8 (NRV2E, 32-bit little endian) */
    if (!mark || mark[4] > 13 || mark[5] != 9 || mark[6] != 8) return NULL;
    uint32_t unpacked = get32(mark + 16), packed = get32(mark + 20), filter = mark[28];
    if (unpacked < 0x200 || unpacked > LIMIT || !fits(n, (size_t)(mark - file) + 32, packed) || (filter && filter != 0x26)) return NULL;
    upx u = {0};
    uint32_t raw = get32(sections + 80 + 20), raw_size = get32(sections + 80 + 16);
    if (!fits(n, raw, raw_size)) return NULL;
    u.packed = (view){file + raw, raw_size};
    u.packed_rva = get32(sections + 80 + 12);

    *why = "damaged UPX data";
    data = malloc(unpacked);
    image = malloc(unpacked);
    if (!data || !image || !nrv2e(mark + 32, packed, data, unpacked)) goto done;
    uint32_t extra = get32(data + unpacked - 4);
    if (!fits(unpacked, extra, sizeof u.header)) goto done;
    memcpy(u.header, data + extra, sizeof u.header);
    extra += sizeof u.header;
    uint32_t count = get16(u.header + 6), headers = get32(u.header + 0x54);
    if (memcmp(u.header, "PE\0\0", 4) || get16(u.header + 0x18) != 0x10B || get16(u.header + 0x14) != OPTIONAL || !count || count > 64 ||
        !fits(unpacked, extra, 40 * count)) goto done;
    const uint8_t *table = data + extra;
    u.first = get32(table + 12);
    extra += 40 * count;
    uint8_t tail[13] = {0};                                         /* where the lists start: imports 4 + 4, relocations 4 + 1 */
    const uint8_t *list = tail;
    memcpy(tail, data + extra, unpacked - extra < sizeof tail ? unpacked - extra : sizeof tail);
    if (filter) {
        uint32_t code = get32(u.header + 0x2C), size = get32(u.header + 0x1C);
        if (code < u.first || !fits(unpacked, code - u.first, size)) goto done;
        /* The table and the lists read below lie behind the code. */
        unfilter(data + (code - u.first), size, code - u.first, mark[29]);
    }
    memcpy(image, data, unpacked);
    u.in = (view){data, unpacked};
    u.out = image;
    if (get32(u.header + 0x80) && get32(u.header + 0x84) > 20) {
        if (!upx_imports(&u, get32(list), get32(list + 4), get32(file + pe + 0x80))) goto done;
        list += 8;
    }
    if (get32(u.header + 0xA0) && get32(u.header + 0xA4) && !(get16(u.header + 0x16) & 1) &&
        !upx_relocations(&u, get32(list), get32(u.header + 0x34))) goto done;
    if (!upx_exports(&u, get32(file + pe + 0x78))) goto done;

    size_t total = headers;
    if ((uint64_t)pe + sizeof u.header + 40 * count > headers || headers > LIMIT) goto done;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *s = table + 40 * i;
        uint32_t size = get32(s + 16), at = get32(s + 20), va = get32(s + 12);
        if (!size) continue;
        if (at < headers || !fits(LIMIT, at, size) || va < u.first || va - u.first > unpacked) goto done;
        if ((size_t)at + size > total) total = (size_t)at + size;
    }
    result = calloc(1, total);
    if (!result) goto done;
    memcpy(result, file, pe);
    memcpy(result + pe, u.header, sizeof u.header);
    memcpy(result + pe + sizeof u.header, table, 40 * count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *s = table + 40 * i;
        uint32_t size = get32(s + 16), from = get32(s + 12) - u.first;
        if (size) memcpy(result + get32(s + 20), image + from, size < unpacked - from ? size : unpacked - from);
    }
    *out_size = total;
done:
    free(data);
    free(image);
    return result;
}

uint8_t *cryo_image_prepare(const uint8_t *file, size_t size, uint32_t base, size_t *out_size, const char **why)
{
    const char *unused;
    if (!why) why = &unused;
    *why = "not a 32-bit Windows program";
    uint32_t pe = pe_header(file, size);
    if (!pe) return NULL;
    uint8_t *out;
    if (get16(file + pe + 6) && !memcmp(file + pe + 0x18 + OPTIONAL, "UPX0", 4)) {
        out = unpack(file, size, pe, &size, why);
        if (!out) return NULL;
        *why = "damaged UPX data";
        if (!pe_header(out, size)) { free(out); return NULL; }
    } else {
        *why = "out of memory";
        out = malloc(size);
        if (!out) return NULL;
        memcpy(out, file, size);
    }
    if (!rebase(out, size, base, why)) { free(out); return NULL; }
    *out_size = size;
    *why = "";
    return out;
}
