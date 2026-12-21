#include "zip_pack.h"
#include "win_minimal.h"

static uint16_t zrd_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t zrd_u32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* ---------- CRC-32 (IEEE 802.3) ---------- */

static uint32_t g_crc_table[256];
static int g_crc_init = 0;

static void crc32_init(void) {
    if (g_crc_init) return;
    for (uint32_t i = 0; i < 256u; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
        }
        g_crc_table[i] = c;
    }
    g_crc_init = 1;
}

uint32_t zip_crc32(const uint8_t *data, size_t len) {
    crc32_init();
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c = g_crc_table[(c ^ data[i]) & 0xffu] ^ (c >> 8);
    }
    return c ^ 0xffffffffu;
}

/* ---------- RFC 1951 Inflate (pure C, zero-CRT, tiny .bss state) ---------- */

#define HUFF_MAXBITS 15
#define HUFF_MAXLCODES 286
#define HUFF_MAXDCODES 30

typedef struct {
    int16_t count[HUFF_MAXBITS + 1];
    int16_t symbol[HUFF_MAXLCODES + HUFF_MAXDCODES];
} huff_t;

typedef struct {
    const uint8_t *src;
    size_t         src_len;
    size_t         src_pos;
    uint32_t       bitbuf;
    int            bitcnt;

    uint8_t       *dst;
    size_t         dst_cap;
    size_t         dst_pos;
} inflate_state_t;

static huff_t  g_inf_lencode;
static huff_t  g_inf_distcode;
static int16_t g_inf_lengths[HUFF_MAXLCODES + HUFF_MAXDCODES];

static int inf_bits(inflate_state_t *s, int need, uint32_t *out) {
    uint32_t val = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->src_pos >= s->src_len) return -1;
        val |= ((uint32_t)s->src[s->src_pos++]) << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = (need == 32) ? 0u : (val >> need);
    s->bitcnt -= need;
    *out = (need == 32) ? val : (val & ((1u << need) - 1u));
    return 0;
}

static int huff_construct(huff_t *h, const int16_t *length, int n) {
    int16_t offs[HUFF_MAXBITS + 1];
    for (int len = 0; len <= HUFF_MAXBITS; len++) {
        h->count[len] = 0;
    }
    for (int sym = 0; sym < n; sym++) {
        if (length[sym] < 0 || length[sym] > HUFF_MAXBITS) return -1;
        h->count[length[sym]]++;
    }
    if (h->count[0] == n) {
        return 0; /* complete, empty */
    }
    int left = 1;
    for (int len = 1; len <= HUFF_MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return -1; /* over-subscribed */
    }
    offs[1] = 0;
    for (int len = 1; len < HUFF_MAXBITS; len++) {
        offs[len + 1] = (int16_t)(offs[len] + h->count[len]);
    }
    for (int sym = 0; sym < n; sym++) {
        if (length[sym] != 0) {
            h->symbol[offs[length[sym]]++] = (int16_t)sym;
        }
    }
    return left; /* 0 = complete, >0 = incomplete */
}

static int huff_decode(inflate_state_t *s, const huff_t *h, int *out_sym) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= HUFF_MAXBITS; len++) {
        uint32_t bit = 0;
        if (inf_bits(s, 1, &bit) != 0) return -1;
        code |= (int)bit;
        int count = h->count[len];
        if (code - count < first) {
            *out_sym = h->symbol[index + (code - first)];
            return 0;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_codes(inflate_state_t *s, const huff_t *lencode, const huff_t *distcode) {
    static const uint16_t lbase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const uint8_t lext[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const uint16_t dbase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const uint8_t dext[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        int sym = 0;
        if (huff_decode(s, lencode, &sym) != 0) return -1;
        if (sym < 256) {
            if (s->dst_pos >= s->dst_cap) return -2;
            s->dst[s->dst_pos++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -3;
            uint32_t extra = 0;
            if (lext[sym] > 0 && inf_bits(s, lext[sym], &extra) != 0) return -1;
            size_t len = (size_t)lbase[sym] + (size_t)extra;

            int dsym = 0;
            if (huff_decode(s, distcode, &dsym) != 0) return -1;
            if (dsym >= 30) return -4;
            uint32_t dextra = 0;
            if (dext[dsym] > 0 && inf_bits(s, dext[dsym], &dextra) != 0) return -1;
            size_t dist = (size_t)dbase[dsym] + (size_t)dextra;

            if (dist == 0 || dist > s->dst_pos) return -5;
            if (len > s->dst_cap - s->dst_pos) return -2;
            for (size_t i = 0; i < len; i++) {
                s->dst[s->dst_pos] = s->dst[s->dst_pos - dist];
                s->dst_pos++;
            }
        }
    }
}

static int inf_stored(inflate_state_t *s) {
    /* Align to byte boundary */
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->src_pos + 4u > s->src_len) return -1;
    uint16_t len = zrd_u16(s->src + s->src_pos);
    uint16_t nlen = zrd_u16(s->src + s->src_pos + 2u);
    s->src_pos += 4u;
    if ((uint16_t)(len ^ nlen) != 0xffffu) return -2;
    if (len > s->src_len - s->src_pos) return -1;
    if (len > s->dst_cap - s->dst_pos) return -3;
    ps_memcpy(s->dst + s->dst_pos, s->src + s->src_pos, len);
    s->src_pos += len;
    s->dst_pos += len;
    return 0;
}

static int inf_fixed(inflate_state_t *s) {
    int i = 0;
    for (; i < 144; i++) g_inf_lengths[i] = 8;
    for (; i < 256; i++) g_inf_lengths[i] = 9;
    for (; i < 280; i++) g_inf_lengths[i] = 7;
    for (; i < 288; i++) g_inf_lengths[i] = 8;
    if (huff_construct(&g_inf_lencode, g_inf_lengths, 288) != 0) return -1;

    for (i = 0; i < 30; i++) g_inf_lengths[i] = 5;
    if (huff_construct(&g_inf_distcode, g_inf_lengths, 30) < 0) return -1;

    return inf_codes(s, &g_inf_lencode, &g_inf_distcode);
}

static int inf_dynamic(inflate_state_t *s) {
    static const uint8_t order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint32_t v = 0;
    if (inf_bits(s, 5, &v) != 0) return -1;
    int nlen = (int)v + 257;
    if (inf_bits(s, 5, &v) != 0) return -1;
    int ndist = (int)v + 1;
    if (inf_bits(s, 4, &v) != 0) return -1;
    int ncode = (int)v + 4;

    if (nlen > HUFF_MAXLCODES || ndist > HUFF_MAXDCODES) return -2;

    int idx = 0;
    for (; idx < ncode; idx++) {
        if (inf_bits(s, 3, &v) != 0) return -1;
        g_inf_lengths[order[idx]] = (int16_t)v;
    }
    for (; idx < 19; idx++) {
        g_inf_lengths[order[idx]] = 0;
    }
    if (huff_construct(&g_inf_lencode, g_inf_lengths, 19) != 0) return -3;

    idx = 0;
    int total = nlen + ndist;
    while (idx < total) {
        int sym = 0;
        if (huff_decode(s, &g_inf_lencode, &sym) != 0) return -4;
        if (sym < 16) {
            g_inf_lengths[idx++] = (int16_t)sym;
        } else {
            int16_t rep_val = 0;
            int rep_len = 0;
            if (sym == 16) {
                if (idx == 0) return -5;
                rep_val = g_inf_lengths[idx - 1];
                if (inf_bits(s, 2, &v) != 0) return -1;
                rep_len = 3 + (int)v;
            } else if (sym == 17) {
                if (inf_bits(s, 3, &v) != 0) return -1;
                rep_len = 3 + (int)v;
            } else if (sym == 18) {
                if (inf_bits(s, 7, &v) != 0) return -1;
                rep_len = 11 + (int)v;
            } else {
                return -6;
            }
            if (idx + rep_len > total) return -7;
            while (rep_len-- > 0) {
                g_inf_lengths[idx++] = rep_val;
            }
        }
    }

    if (g_inf_lengths[256] == 0) return -8;
    if (huff_construct(&g_inf_lencode, g_inf_lengths, nlen) < 0) return -9;
    if (huff_construct(&g_inf_distcode, g_inf_lengths + nlen, ndist) < 0) return -10;

    return inf_codes(s, &g_inf_lencode, &g_inf_distcode);
}

int zip_inflate(const uint8_t *src, size_t src_len,
                uint8_t *dst, size_t dst_cap, size_t *out_len) {
    if (!src || !dst || !out_len) return -1;
    inflate_state_t s;
    s.src = src;
    s.src_len = src_len;
    s.src_pos = 0;
    s.bitbuf = 0;
    s.bitcnt = 0;
    s.dst = dst;
    s.dst_cap = dst_cap;
    s.dst_pos = 0;

    for (;;) {
        uint32_t bfinal = 0, btype = 0;
        if (inf_bits(&s, 1, &bfinal) != 0) return -10;
        if (inf_bits(&s, 2, &btype) != 0) return -10;
        int rc = -1;
        if (btype == 0u) rc = inf_stored(&s);
        else if (btype == 1u) rc = inf_fixed(&s);
        else if (btype == 2u) rc = inf_dynamic(&s);
        else return -11;
        if (rc != 0) return rc - 100;
        if (bfinal != 0u) break;
    }

    *out_len = s.dst_pos;
    return 0;
}

/* ---------- TSV parser + iterative heapsort ---------- */

static int parse_hex_u32_prefix(const char **pp, uint32_t *out) {
    const char *p = *pp;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    uint32_t v = 0;
    int digits = 0;
    while (*p != '\0' && *p != '\t' && *p != '\r' && *p != '\n') {
        char c = *p;
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(10 + c - 'a');
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(10 + c - 'A');
        else return 0;
        if (digits >= 8) return 0;
        v = (v << 4) | d;
        digits++;
        p++;
    }
    if (digits == 0 || *p != '\t') return 0;
    *out = v;
    *pp = p;
    return 1;
}

static void sift_down(trd1_entry_t *arr, uint32_t start, uint32_t end) {
    uint32_t root = start;
    for (;;) {
        uint32_t child = root * 2u + 1u;
        if (child >= end) break;
        uint32_t swap = root;
        if (arr[swap].key_hash < arr[child].key_hash) swap = child;
        if (child + 1u < end && arr[swap].key_hash < arr[child + 1u].key_hash) swap = child + 1u;
        if (swap == root) break;
        trd1_entry_t tmp = arr[root];
        arr[root] = arr[swap];
        arr[swap] = tmp;
        root = swap;
    }
}

static void sort_entries_by_key(trd1_entry_t *arr, uint32_t n) {
    if (n < 2u) return;
    int sorted = 1;
    for (uint32_t i = 1u; i < n; i++) {
        if (arr[i].key_hash < arr[i - 1u].key_hash) {
            sorted = 0;
            break;
        }
    }
    if (sorted) return;

    for (uint32_t start = n / 2u; start > 0u; ) {
        start--;
        sift_down(arr, start, n);
    }
    for (uint32_t end = n; end > 1u; ) {
        end--;
        trd1_entry_t tmp = arr[0];
        arr[0] = arr[end];
        arr[end] = tmp;
        sift_down(arr, 0u, end);
    }
}

static int parse_tsv_in_place(uint8_t *tsv_buf, size_t tsv_len,
                              persian_pack_t *out,
                              zip_alloc_fn alloc_fn, zip_free_fn free_fn) {
    (void)free_fn;
    tsv_buf[tsv_len] = '\0';

    char *start = (char *)tsv_buf;
    if (tsv_len >= 3u && tsv_buf[0] == 0xefu && tsv_buf[1] == 0xbbu && tsv_buf[2] == 0xbfu) {
        start += 3;
    }

    /* Pass 1: count valid entries */
    uint32_t count = 0;
    const char *p = start;
    while (*p != '\0') {
        const char *line = p;
        while (*p != '\0' && *p != '\n' && *p != '\r') p++;
        if (line[0] != '\0' && line[0] != '#' && line[0] != ';') {
            const char *lp = line;
            uint32_t kh = 0;
            if (parse_hex_u32_prefix(&lp, &kh) && lp + 1 < p) {
                count++;
            }
        }
        while (*p == '\n' || *p == '\r') p++;
    }
    if (count == 0) return -20;

    trd1_entry_t *entries = (trd1_entry_t *)alloc_fn((size_t)count * sizeof(trd1_entry_t));
    if (!entries) return -21;

    /* Pass 2: populate entries and null-terminate text in place */
    uint32_t idx = 0;
    char *mp = start;
    while (*mp != '\0' && idx < count) {
        char *line = mp;
        while (*mp != '\0' && *mp != '\n' && *mp != '\r') mp++;
        char *line_end = mp;
        if (*mp != '\0') {
            *mp++ = '\0';
            while (*mp == '\n' || *mp == '\r') mp++;
        }
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;

        const char *lp = line;
        uint32_t kh = 0;
        if (!parse_hex_u32_prefix(&lp, &kh)) continue;
        char *text_start = (char *)(lp + 1);
        if (text_start >= line_end) continue;

        size_t off = (size_t)(text_start - (char *)tsv_buf);
        if (off > 0xffffffffu) continue;

        entries[idx].key_hash = kh;
        entries[idx].fnv1a = 0u;
        entries[idx].str_off = (uint32_t)off;
        idx++;
    }

    sort_entries_by_key(entries, idx);

    out->entries = entries;
    out->entry_count = idx;
    out->strings = (const char *)tsv_buf;
    out->strings_size = (uint32_t)(tsv_len + 1u);
    return 0;
}

/* ---------- PKZIP archive reader ---------- */

typedef struct {
    int      found;
    uint16_t method;
    uint32_t crc32;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t local_hdr_off;
    char     name[64];
} zip_entry_t;

static int ends_with_ci(const char *s, const char *suffix) {
    size_t sl = ps_strlen(s);
    size_t xl = ps_strlen(suffix);
    if (sl < xl) return 0;
    return ps_stricmp(s + (sl - xl), suffix) == 0;
}

static int extract_entry(const uint8_t *zip_buf, size_t zip_size,
                         const zip_entry_t *e,
                         zip_alloc_fn alloc_fn, zip_free_fn free_fn,
                         uint8_t **out_buf, size_t *out_size, size_t extra_tail) {
    if (!e->found || e->local_hdr_off + 30u > zip_size) return -30;
    const uint8_t *lh = zip_buf + e->local_hdr_off;
    if (zrd_u32(lh) != 0x04034b50u) return -31;

    uint16_t fname_len = zrd_u16(lh + 26u);
    uint16_t extra_len = zrd_u16(lh + 28u);
    size_t data_off = (size_t)e->local_hdr_off + 30u + (size_t)fname_len + (size_t)extra_len;
    if (data_off > zip_size || e->comp_size > zip_size - data_off) return -32;

    size_t alloc_sz = (size_t)e->uncomp_size + extra_tail;
    if (alloc_sz == 0) return -33;
    uint8_t *dst = (uint8_t *)alloc_fn(alloc_sz);
    if (!dst) return -34;

    if (e->method == 0u) {
        if (e->comp_size != e->uncomp_size) {
            free_fn(dst);
            return -35;
        }
        ps_memcpy(dst, zip_buf + data_off, e->uncomp_size);
    } else if (e->method == 8u) {
        size_t got = 0;
        int irc = zip_inflate(zip_buf + data_off, e->comp_size, dst, e->uncomp_size, &got);
        if (irc != 0 || got != e->uncomp_size) {
            free_fn(dst);
            return -36;
        }
    } else {
        free_fn(dst);
        return -37;
    }

    if (zip_crc32(dst, e->uncomp_size) != e->crc32) {
        free_fn(dst);
        return -38;
    }

    *out_buf = dst;
    *out_size = e->uncomp_size;
    return 0;
}

int zip_load_persian_pack(const uint8_t *zip_buf, size_t zip_size,
                          persian_pack_t *out,
                          zip_alloc_fn alloc_fn, zip_free_fn free_fn) {
    if (!zip_buf || !out || !alloc_fn || !free_fn || zip_size < 22u) return -1;
    ps_memset(out, 0, sizeof(*out));

    /* Find End of Central Directory (0x06054b50) with exact comment length match */
    size_t min_pos = (zip_size > 65557u) ? (zip_size - 65557u) : 0u;
    size_t eocd_pos = zip_size;
    for (size_t i = zip_size - 22u; ; i--) {
        if (zrd_u32(zip_buf + i) == 0x06054b50u) {
            uint16_t comment_len = zrd_u16(zip_buf + i + 20u);
            if (i + 22u + (size_t)comment_len == zip_size) {
                eocd_pos = i;
                break;
            }
        }
        if (i == min_pos) break;
    }
    if (eocd_pos == zip_size) return -2;

    uint16_t cd_count = zrd_u16(zip_buf + eocd_pos + 10u);
    uint32_t cd_size  = zrd_u32(zip_buf + eocd_pos + 12u);
    uint32_t cd_off   = zrd_u32(zip_buf + eocd_pos + 16u);
    if ((size_t)cd_off > zip_size || (size_t)cd_size > zip_size - (size_t)cd_off) return -3;

    zip_entry_t dict_tsv, dict_trd1, font_ent;
    ps_memset(&dict_tsv, 0, sizeof(dict_tsv));
    ps_memset(&dict_trd1, 0, sizeof(dict_trd1));
    ps_memset(&font_ent, 0, sizeof(font_ent));

    size_t pos = cd_off;
    for (uint16_t i = 0; i < cd_count && pos + 46u <= zip_size; i++) {
        const uint8_t *cd = zip_buf + pos;
        if (zrd_u32(cd) != 0x02014b50u) return -4;

        uint16_t method    = zrd_u16(cd + 10u);
        uint32_t crc       = zrd_u32(cd + 16u);
        uint32_t comp_sz   = zrd_u32(cd + 20u);
        uint32_t uncomp_sz = zrd_u32(cd + 24u);
        uint16_t fn_len    = zrd_u16(cd + 28u);
        uint16_t ex_len    = zrd_u16(cd + 30u);
        uint16_t cm_len    = zrd_u16(cd + 32u);
        uint32_t lh_off    = zrd_u32(cd + 42u);

        if (pos + 46u + fn_len + ex_len + cm_len > zip_size) return -5;

        char name[64];
        size_t copy_n = fn_len < 63u ? fn_len : 63u;
        ps_memcpy(name, cd + 46u, copy_n);
        name[copy_n] = '\0';

        /* Compare basename (in case ZIP has folder prefix) */
        const char *base = name;
        for (size_t k = 0; k < copy_n; k++) {
            if (name[k] == '/' || name[k] == '\\') base = name + k + 1;
        }

        zip_entry_t *dst_e = NULL;
        if (ps_stricmp(base, "subtitles.tsv") == 0) {
            dst_e = &dict_tsv;
        } else if (ps_stricmp(base, "subtitles.trd1") == 0) {
            dst_e = &dict_trd1;
        } else if (ps_stricmp(base, "persian_font.gfx") == 0 ||
                   (!font_ent.found && ends_with_ci(base, ".gfx"))) {
            dst_e = &font_ent;
        }

        if (dst_e) {
            dst_e->found = 1;
            dst_e->method = method;
            dst_e->crc32 = crc;
            dst_e->comp_size = comp_sz;
            dst_e->uncomp_size = uncomp_sz;
            dst_e->local_hdr_off = lh_off;
            ps_memcpy(dst_e->name, base, ps_strlen(base) + 1u);
        }

        pos += 46u + (size_t)fn_len + (size_t)ex_len + (size_t)cm_len;
    }

    if (!dict_tsv.found && !dict_trd1.found) return -6;
    if (!font_ent.found) return -7;

    /* Extract dictionary */
    uint8_t *dict_buf = NULL;
    size_t dict_sz = 0;
    if (dict_tsv.found) {
        if (dict_tsv.uncomp_size >= 0x7fffffffu) return -23;
        int rc = extract_entry(zip_buf, zip_size, &dict_tsv, alloc_fn, free_fn,
                               &dict_buf, &dict_sz, 1u);
        if (rc != 0) return rc;
        rc = parse_tsv_in_place(dict_buf, dict_sz, out, alloc_fn, free_fn);
        if (rc != 0) {
            free_fn(dict_buf);
            return rc;
        }
    } else {
        int rc = extract_entry(zip_buf, zip_size, &dict_trd1, alloc_fn, free_fn,
                               &dict_buf, &dict_sz, 0u);
        if (rc != 0) return rc;
        if (trd1_parse(dict_buf, dict_sz, out) != 0) {
            free_fn(dict_buf);
            return -22;
        }
    }

    /* Extract font */
    uint8_t *font_buf = NULL;
    size_t font_sz = 0;
    int frc = extract_entry(zip_buf, zip_size, &font_ent, alloc_fn, free_fn,
                            &font_buf, &font_sz, 0u);
    if (frc != 0) {
        free_fn(dict_buf);
        if (dict_tsv.found && out->entries) free_fn((void *)out->entries);
        ps_memset(out, 0, sizeof(*out));
        return frc;
    }

    out->font_count = 1u;
    size_t fn_copy = ps_strlen(font_ent.name);
    if (fn_copy >= sizeof(out->fonts[0].name)) fn_copy = sizeof(out->fonts[0].name) - 1u;
    ps_memcpy(out->fonts[0].name, font_ent.name, fn_copy);
    out->fonts[0].name[fn_copy] = '\0';
    out->fonts[0].data = font_buf;
    out->fonts[0].size = (uint32_t)font_sz;

    out->primary_font = font_buf;
    out->primary_font_size = (uint32_t)font_sz;
    ps_memcpy(out->primary_font_name, out->fonts[0].name, fn_copy + 1u);
    out->owned_buf = dict_buf;
    out->owned_size = dict_sz;
    return 0;
}
