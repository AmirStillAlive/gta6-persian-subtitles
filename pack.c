#include "pack.h"
#include "win_minimal.h"

static uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

uint32_t fnv1a_32(const char *s) {
    uint32_t h = 0x811c9dc5u;
    if (!s) return h;
    while (*s != '\0') {
        h ^= (uint32_t)(uint8_t)(*s++);
        h *= 0x01000193u;
    }
    return h;
}

int trd1_parse(const uint8_t *buf, size_t size, persian_pack_t *out) {
    if (!buf || !out || size < 16u) return -1;
    uint32_t magic = read_u32_le(buf + 0);
    if (magic != TRD1_MAGIC) return -1;
    uint32_t count = read_u32_le(buf + 4);
    uint32_t str_sz = read_u32_le(buf + 8);
    uint64_t tbl_bytes = (uint64_t)count * 12u;
    if (tbl_bytes > size - 16u) return -1;
    uint64_t str_off = 16u + tbl_bytes;
    if ((uint64_t)str_sz > size - str_off) return -1;

    out->entries = (const trd1_entry_t *)(buf + 16u);
    out->entry_count = count;
    out->strings = (const char *)(buf + str_off);
    out->strings_size = str_sz;
    return 0;
}

const char *trd1_lookup(const persian_pack_t *pack, uint32_t key_hash, const char *orig_str) {
    if (!pack || !pack->entries || pack->entry_count == 0 || !pack->strings || !orig_str) {
        return NULL;
    }

    /* Binary search lower bound for key_hash */
    uint32_t lo = 0;
    uint32_t hi = pack->entry_count;
    while (lo < hi) {
        uint32_t mid = lo + ((hi - lo) >> 1);
        if (pack->entries[mid].key_hash < key_hash) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    if (lo >= pack->entry_count || pack->entries[lo].key_hash != key_hash) {
        return NULL;
    }

    uint32_t orig_hash = fnv1a_32(orig_str);
    const char *wildcard = NULL;
    for (uint32_t i = lo; i < pack->entry_count && pack->entries[i].key_hash == key_hash; i++) {
        uint32_t f = pack->entries[i].fnv1a;
        uint32_t off = pack->entries[i].str_off;
        if (off >= pack->strings_size) continue;
        const char *cand = pack->strings + off;
        if (f == orig_hash) {
            return cand;
        }
        if (f == 0 && !wildcard) {
            wildcard = cand;
        }
    }
    return wildcard;
}

int gfx_is_font_movie(const uint8_t *data, uint32_t size) {
    if (!data || size < 16u) return 0;
    if (!(data[1] == 'F' && data[2] == 'X' && (data[0] == 'G' || data[0] == 'C'))) return 0;
    if (data[0] != 'G' || size < 0x40000u) return 0;

    static const char *const markers[] = {
        "font_lib_efigs",
        "gfxfontlib",
        "DefineFont",
        "$Font"
    };
    uint32_t scan_len = size < 0x100000u ? size : 0x100000u;
    for (int m = 0; m < 4; m++) {
        size_t mlen = ps_strlen(markers[m]);
        if (mlen == 0 || mlen > scan_len) continue;
        uint32_t limit = scan_len - (uint32_t)mlen;
        for (uint32_t i = 0; i <= limit; i++) {
            if (ps_strnicmp((const char *)(data + i), markers[m], mlen) == 0) {
                return 1;
            }
        }
    }
    return 0;
}
