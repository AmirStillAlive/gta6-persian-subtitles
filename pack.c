#include "pack.h"
#include "win_minimal.h"

/* Verified v1.1.0 fallback key tables from GTA-VI-PS5-Persian-Patch-v1.1.0.elf (.rodata) */
static const uint8_t DEFAULT_KT_A[44] = {
    0xb7,0x9d,0xfa,0x18,0x00,0x19,0x2e,0xd1,0x4a,0x29,0x1a,0x12,0x42,0x8b,0x75,0xa9,
    0xfa,0xa8,0x36,0xa1,0xa5,0x35,0x3d,0xad,0xcc,0x15,0x9c,0xef,0x85,0x92,0x6a,0x98,
    0xca,0xe0,0x3e,0xcd,0xb6,0x43,0x89,0x21,0x8d,0x86,0x7c,0x9c
};

static const uint8_t DEFAULT_KT_B[44] = {
    0x5f,0x25,0x92,0x05,0xa8,0x2a,0x21,0xa4,0x3a,0xc6,0x03,0xfa,0x65,0xe6,0x87,0xe3,
    0x3a,0x87,0xc8,0x1c,0xb4,0x91,0x73,0x74,0xf0,0x39,0xc4,0x70,0x91,0xc6,0x12,0x66,
    0x07,0xeb,0x75,0x87,0x1d,0x8c,0x70,0xe6,0xbd,0xf8,0xe5,0xb1
};

static const uint8_t DEFAULT_KT_P[44] = {
    0x0d,0x11,0x1b,0x09,0x2b,0x0b,0x29,0x0a,0x01,0x00,0x1f,0x05,0x1d,0x0c,0x18,0x16,
    0x1a,0x06,0x26,0x17,0x07,0x22,0x1c,0x02,0x0e,0x23,0x25,0x03,0x13,0x04,0x12,0x08,
    0x20,0x19,0x0f,0x14,0x21,0x10,0x15,0x1e,0x28,0x24,0x27,0x2a
};

static uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static uint64_t read_u64_le(const uint8_t *p) {
    return ((uint64_t)read_u32_le(p)) | ((uint64_t)read_u32_le(p + 4) << 32);
}

static uint32_t rotl32(uint32_t v, int c) {
    return (v << c) | (v >> (32 - c));
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void qround(uint32_t s[16], int a, int b, int c, int d) {
    s[a] += s[b]; s[d] = rotl32(s[d] ^ s[a], 16);
    s[c] += s[d]; s[b] = rotl32(s[b] ^ s[c], 12);
    s[a] += s[b]; s[d] = rotl32(s[d] ^ s[a], 8);
    s[c] += s[d]; s[b] = rotl32(s[b] ^ s[c], 7);
}

static void chacha20_block(const uint32_t key_w[8], const uint32_t nonce_w[3],
                           uint32_t counter, uint8_t out[64]) {
    uint32_t st[16];
    st[0] = 0x61707865u; /* "expa" */
    st[1] = 0x3320646eu; /* "nd 3" */
    st[2] = 0x79622d32u; /* "2-by" */
    st[3] = 0x6b206574u; /* "te k" */
    for (int i = 0; i < 8; i++) st[4 + i] = key_w[i];
    st[12] = counter;
    st[13] = nonce_w[0];
    st[14] = nonce_w[1];
    st[15] = nonce_w[2];

    uint32_t w[16];
    for (int i = 0; i < 16; i++) w[i] = st[i];

    for (int i = 0; i < 10; i++) {
        qround(w, 0, 4, 8, 12);
        qround(w, 1, 5, 9, 13);
        qround(w, 2, 6, 10, 14);
        qround(w, 3, 7, 11, 15);
        qround(w, 0, 5, 10, 15);
        qround(w, 1, 6, 11, 12);
        qround(w, 2, 7, 8, 13);
        qround(w, 3, 4, 9, 14);
    }

    for (int i = 0; i < 16; i++) {
        write_u32_le(out + i * 4, w[i] + st[i]);
    }
}

void tr_key_get_from_tables(const uint8_t kt_a[44], const uint8_t kt_b[44], const uint8_t kt_p[44],
                            uint8_t key_out[32], uint8_t nonce_out[12]) {
    uint8_t tmp[44];
    ps_memset(tmp, 0, sizeof(tmp));
    uint8_t al = 0x3bu;
    for (int i = 0; i < 44; i++) {
        int j = i + 7;
        if (j >= 44) j -= 44;
        uint8_t r10 = kt_a[j];
        r10 = (uint8_t)((r10 << 3) | (r10 >> 5));
        uint8_t v = (uint8_t)(kt_a[i] ^ al ^ r10 ^ kt_b[i]);
        al = (uint8_t)(al + 0x9du);
        uint8_t dst = kt_p[i];
        if (dst < 44) {
            tmp[dst] = v;
        }
    }
    ps_memcpy(key_out, tmp, 32);
    ps_memcpy(nonce_out, tmp + 32, 12);
}

void tr_key_get_default(uint8_t key_out[32], uint8_t nonce_out[12]) {
    tr_key_get_from_tables(DEFAULT_KT_A, DEFAULT_KT_B, DEFAULT_KT_P, key_out, nonce_out);
}

void chacha20_xor(const uint8_t key[32], const uint8_t nonce[12],
                  uint8_t *buf, size_t len, uint64_t stream_offset) {
    uint32_t key_w[8];
    uint32_t nonce_w[3];
    for (int i = 0; i < 8; i++) key_w[i] = read_u32_le(key + i * 4);
    for (int i = 0; i < 3; i++) nonce_w[i] = read_u32_le(nonce + i * 4);

    uint8_t ks[64];
    size_t pos = 0;
    while (pos < len) {
        uint64_t abs_off = stream_offset + pos;
        uint32_t ctr = (uint32_t)(abs_off >> 6);
        size_t in_blk = (size_t)(abs_off & 63u);
        chacha20_block(key_w, nonce_w, ctr, ks);
        size_t take = 64u - in_blk;
        if (take > len - pos) take = len - pos;
        for (size_t i = 0; i < take; i++) {
            buf[pos + i] ^= ks[in_blk + i];
        }
        pos += take;
    }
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

int elf64_find_section(const uint8_t *elf, size_t elf_size, const char *sec_name,
                       uint64_t *out_off, uint64_t *out_size, uint64_t *out_addr) {
    if (!elf || elf_size < 64 || !sec_name) return -1;
    if (elf[0] != 0x7f || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') return -1;
    if (elf[4] != 2 || elf[5] != 1) return -1; /* ELF64 little-endian */

    uint64_t e_shoff = read_u64_le(elf + 40);
    uint16_t e_shentsize = read_u16_le(elf + 58);
    uint16_t e_shnum = read_u16_le(elf + 60);
    uint16_t e_shstrndx = read_u16_le(elf + 62);

    if (e_shentsize < 64 || e_shnum == 0 || e_shstrndx >= e_shnum) return -1;
    if (e_shoff > elf_size) return -1;
    uint64_t sh_table_bytes = (uint64_t)e_shnum * (uint64_t)e_shentsize;
    if (sh_table_bytes > elf_size - e_shoff) return -1;

    const uint8_t *shstr_hdr = elf + e_shoff + (uint64_t)e_shstrndx * e_shentsize;
    uint64_t shstr_off = read_u64_le(shstr_hdr + 24);
    uint64_t shstr_sz = read_u64_le(shstr_hdr + 32);
    if (shstr_off > elf_size || shstr_sz > elf_size - shstr_off) return -1;
    const char *shstr = (const char *)(elf + shstr_off);

    for (uint16_t i = 0; i < e_shnum; i++) {
        const uint8_t *sh = elf + e_shoff + (uint64_t)i * e_shentsize;
        uint32_t name_off = read_u32_le(sh + 0);
        if (name_off >= shstr_sz) continue;
        /* Ensure bounded comparison */
        size_t max_len = (size_t)(shstr_sz - name_off);
        size_t target_len = ps_strlen(sec_name);
        if (target_len < max_len &&
            ps_memcmp(shstr + name_off, sec_name, target_len) == 0 &&
            shstr[name_off + target_len] == '\0') {
            uint64_t addr = read_u64_le(sh + 16);
            uint64_t off  = read_u64_le(sh + 24);
            uint64_t sz   = read_u64_le(sh + 32);
            if (off > elf_size || sz > elf_size - off) return -1;
            if (out_off)  *out_off  = off;
            if (out_size) *out_size = sz;
            if (out_addr) *out_addr = addr;
            return 0;
        }
    }
    return -1;
}

int elf64_find_key_tables(const uint8_t *elf, size_t elf_size,
                          uint8_t kt_a[44], uint8_t kt_b[44], uint8_t kt_p[44]) {
    uint64_t sym_off = 0, sym_sz = 0, sym_addr = 0;
    uint64_t str_off = 0, str_sz = 0, str_addr = 0;
    uint64_t ro_off = 0, ro_sz = 0, ro_addr = 0;

    if (elf64_find_section(elf, elf_size, ".symtab", &sym_off, &sym_sz, &sym_addr) == 0 &&
        elf64_find_section(elf, elf_size, ".strtab", &str_off, &str_sz, &str_addr) == 0 &&
        elf64_find_section(elf, elf_size, ".rodata", &ro_off, &ro_sz, &ro_addr) == 0) {
        const char *strtab = (const char *)(elf + str_off);
        uint64_t found_a = 0, found_b = 0, found_p = 0;
        int ha = 0, hb = 0, hp = 0;
        size_t count = (size_t)(sym_sz / 24u);
        for (size_t i = 0; i < count; i++) {
            const uint8_t *sym = elf + sym_off + i * 24u;
            uint32_t st_name = read_u32_le(sym + 0);
            uint64_t st_val  = read_u64_le(sym + 8);
            if (st_name >= str_sz) continue;
            if (st_val < ro_addr || st_val - ro_addr + 44u > ro_sz) continue;
            const char *name = strtab + st_name;
            size_t avail = (size_t)(str_sz - st_name);
            if (avail > 7 && ps_memcmp(name, "tr_kt_a", 7) == 0 && name[7] == '\0') {
                found_a = ro_off + (st_val - ro_addr);
                ha = 1;
            } else if (avail > 7 && ps_memcmp(name, "tr_kt_b", 7) == 0 && name[7] == '\0') {
                found_b = ro_off + (st_val - ro_addr);
                hb = 1;
            } else if (avail > 7 && ps_memcmp(name, "tr_kt_p", 7) == 0 && name[7] == '\0') {
                found_p = ro_off + (st_val - ro_addr);
                hp = 1;
            }
        }
        if (ha && hb && hp) {
            ps_memcpy(kt_a, elf + found_a, 44);
            ps_memcpy(kt_b, elf + found_b, 44);
            ps_memcpy(kt_p, elf + found_p, 44);
            return 0;
        }
    }

    ps_memcpy(kt_a, DEFAULT_KT_A, 44);
    ps_memcpy(kt_b, DEFAULT_KT_B, 44);
    ps_memcpy(kt_p, DEFAULT_KT_P, 44);
    return 1; /* used fallback */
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

int trp1_parse(const uint8_t *buf, size_t size, persian_pack_t *out) {
    if (!buf || !out || size < 8u) return -1;
    uint32_t magic = read_u32_le(buf + 0);
    uint32_t nsec  = read_u32_le(buf + 4);
    if (magic != TRP1_MAGIC || nsec == 0 || nsec > 16u) return -1;
    uint64_t hdr_end = 8u + (uint64_t)nsec * 56u;
    if (hdr_end > size) return -1;

    out->entries = NULL;
    out->entry_count = 0;
    out->strings = NULL;
    out->strings_size = 0;
    out->font_count = 0;
    out->primary_font = NULL;
    out->primary_font_size = 0;
    out->primary_font_name[0] = '\0';

    int has_dict = 0;
    for (uint32_t i = 0; i < nsec; i++) {
        const uint8_t *d = buf + 8u + (uint64_t)i * 56u;
        char name[48];
        ps_memcpy(name, d, 47);
        name[47] = '\0';
        uint32_t off = read_u32_le(d + 48);
        uint32_t sz  = read_u32_le(d + 52);
        if ((uint64_t)off > size || (uint64_t)sz > size - off) return -1;

        if (ps_strcmp(name, "dict") == 0) {
            if (trd1_parse(buf + off, sz, out) != 0) return -1;
            has_dict = 1;
        } else if (out->font_count < MAX_FONT_SECTIONS) {
            font_section_t *fs = &out->fonts[out->font_count++];
            ps_memcpy(fs->name, name, sizeof(fs->name));
            fs->data = buf + off;
            fs->size = sz;

            /* Prefer efigs font as primary, otherwise take first valid font section */
            if (!out->primary_font ||
                ps_str_contains_ci(name, "efigs") ||
                ps_str_contains_ci(name, "fontlib")) {
                if (!out->primary_font || !ps_str_contains_ci(out->primary_font_name, "efigs")) {
                    out->primary_font = fs->data;
                    out->primary_font_size = fs->size;
                    ps_memcpy(out->primary_font_name, fs->name, sizeof(out->primary_font_name));
                }
            }
        }
    }

    return has_dict ? 0 : -1;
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
