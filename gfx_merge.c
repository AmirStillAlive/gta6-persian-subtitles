#include "gfx_merge.h"
#include "win_minimal.h"

#define MAX_GFX_FONTS 64

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void wr_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static void wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

typedef struct {
    uint8_t *buf;
    size_t   cap;
    size_t   pos;
    int      overflow;
} writer_t;

static void w_bytes(writer_t *w, const void *src, size_t n) {
    if (w->overflow || n == 0) return;
    if (n > w->cap - w->pos) {
        w->overflow = 1;
        return;
    }
    ps_memcpy(w->buf + w->pos, src, n);
    w->pos += n;
}

static void w_u8(writer_t *w, uint8_t v) { w_bytes(w, &v, 1); }

static void w_u16(writer_t *w, uint16_t v) {
    uint8_t b[2];
    wr_u16(b, v);
    w_bytes(w, b, 2);
}

static void w_u32(writer_t *w, uint32_t v) {
    uint8_t b[4];
    wr_u32(b, v);
    w_bytes(w, b, 4);
}

static void w_long_tag_hdr(writer_t *w, uint16_t tag_type, uint32_t tag_len) {
    uint16_t tc = (uint16_t)((tag_type << 6) | 0x3fu);
    w_u16(w, tc);
    w_u32(w, tag_len);
}

static size_t rect_byte_len(const uint8_t *p, size_t avail) {
    if (avail == 0) return 0;
    uint32_t nbits = (uint32_t)(p[0] >> 3);
    uint32_t total_bits = 5u + 4u * nbits;
    size_t rbytes = (size_t)((total_bits + 7u) / 8u);
    if (rbytes == 0 || rbytes > avail) return 0;
    return rbytes;
}

typedef struct {
    const uint8_t *body;
    size_t         body_len;

    uint16_t font_id;
    uint8_t  flags;
    uint8_t  lang;
    uint8_t  name_len;
    const uint8_t *name;
    char     name_cstr[96];

    uint16_t num_glyphs;
    int      wide_offsets;
    int      wide_codes;
    int      has_layout;
    int      sorted_codes;

    const uint8_t *offset_table; /* start of offset table */
    uint32_t       code_table_rel;
    const uint8_t *code_table;

    const uint8_t *layout_hdr;   /* ascent(2), descent(2), leading(2) */
    const uint8_t *advance_table;
    const uint8_t *bounds_table;
    const uint8_t *kerning_data; /* starts at u16 kerning_count */
    size_t         kerning_len;
} font3_t;

static uint32_t font3_glyph_offset(const font3_t *f, uint32_t idx) {
    if (f->wide_offsets) {
        return rd_u32(f->offset_table + (size_t)idx * 4u);
    }
    return (uint32_t)rd_u16(f->offset_table + (size_t)idx * 2u);
}

static uint16_t font3_code(const font3_t *f, uint32_t idx) {
    if (f->wide_codes) {
        return rd_u16(f->code_table + (size_t)idx * 2u);
    }
    return (uint16_t)f->code_table[idx];
}

static void font3_shape(const font3_t *f, uint32_t idx, const uint8_t **out_ptr, size_t *out_len) {
    uint32_t s0 = font3_glyph_offset(f, idx);
    uint32_t s1 = (idx + 1u < f->num_glyphs) ? font3_glyph_offset(f, idx + 1u) : f->code_table_rel;
    *out_ptr = f->offset_table + s0;
    *out_len = (size_t)(s1 - s0);
}

static int parse_define_font3(const uint8_t *body, size_t len, font3_t *out) {
    ps_memset(out, 0, sizeof(*out));
    if (len < 7u) return -1;

    out->body = body;
    out->body_len = len;
    out->font_id = rd_u16(body + 0);
    out->flags = body[2];
    out->lang = body[3];
    out->name_len = body[4];
    size_t pos = 5u;
    if (pos + out->name_len + 2u > len) return -1;

    out->name = body + pos;
    size_t copy_n = out->name_len;
    if (copy_n >= sizeof(out->name_cstr)) copy_n = sizeof(out->name_cstr) - 1u;
    for (size_t i = 0; i < copy_n; i++) {
        uint8_t c = out->name[i];
        out->name_cstr[i] = (char)c;
        if (c == 0) break;
    }
    out->name_cstr[copy_n] = '\0';
    pos += out->name_len;

    out->num_glyphs = rd_u16(body + pos);
    pos += 2u;

    out->has_layout   = (out->flags & 0x80u) != 0;
    out->wide_offsets = (out->flags & 0x08u) != 0;
    out->wide_codes   = (out->flags & 0x04u) != 0;

    if (out->num_glyphs == 0) {
        return 0;
    }

    size_t off_entry_sz = out->wide_offsets ? 4u : 2u;
    size_t off_tbl_bytes = (size_t)(out->num_glyphs + 1u) * off_entry_sz;
    if (pos + off_tbl_bytes > len) return -1;

    out->offset_table = body + pos;
    size_t avail_from_off = len - pos;
    out->code_table_rel = out->wide_offsets
        ? rd_u32(out->offset_table + (size_t)out->num_glyphs * 4u)
        : (uint32_t)rd_u16(out->offset_table + (size_t)out->num_glyphs * 2u);

    if (out->code_table_rel < off_tbl_bytes || out->code_table_rel > avail_from_off) return -1;

    /* Validate monotonically non-decreasing glyph offsets */
    uint32_t prev = (uint32_t)off_tbl_bytes;
    for (uint32_t i = 0; i < out->num_glyphs; i++) {
        uint32_t cur = font3_glyph_offset(out, i);
        if (cur < prev || cur > out->code_table_rel) return -1;
        prev = cur;
    }

    size_t code_pos = pos + out->code_table_rel;
    size_t code_entry_sz = out->wide_codes ? 2u : 1u;
    size_t code_bytes = (size_t)out->num_glyphs * code_entry_sz;
    if (code_pos + code_bytes > len) return -1;

    out->code_table = body + code_pos;
    out->sorted_codes = 1;
    uint16_t prev_cp = 0;
    for (uint32_t i = 0; i < out->num_glyphs; i++) {
        uint16_t cp = font3_code(out, i);
        if (i > 0 && cp < prev_cp) {
            out->sorted_codes = 0;
            break;
        }
        prev_cp = cp;
    }

    size_t after_ct = code_pos + code_bytes;
    if (out->has_layout) {
        size_t adv_bytes = (size_t)out->num_glyphs * 2u;
        if (after_ct + 6u + adv_bytes > len) return -1;
        out->layout_hdr = body + after_ct;
        out->advance_table = body + after_ct + 6u;
        out->bounds_table = out->advance_table + adv_bytes;

        size_t bp = after_ct + 6u + adv_bytes;
        for (uint32_t i = 0; i < out->num_glyphs; i++) {
            size_t rl = rect_byte_len(body + bp, len - bp);
            if (rl == 0) return -1;
            bp += rl;
        }
        if (bp + 2u <= len) {
            out->kerning_data = body + bp;
            out->kerning_len = len - bp;
            uint16_t kc = rd_u16(out->kerning_data);
            size_t expected = 2u + (size_t)kc * (out->wide_codes ? 6u : 4u);
            if (expected <= out->kerning_len) {
                out->kerning_len = expected;
            }
        }
    }

    return 0;
}

static size_t swf_header_size(const uint8_t *gfx, size_t size) {
    if (!gfx || size < 13u) return 0;
    if (gfx[0] != 'G' || gfx[1] != 'F' || gfx[2] != 'X') return 0;
    size_t rect_len = rect_byte_len(gfx + 8u, size - 8u);
    if (rect_len == 0) return 0;
    size_t hdr = 8u + rect_len + 4u;
    if (hdr > size) return 0;
    return hdr;
}

static int should_inject_persian_cp(uint16_t cp) {
    /* Arabic/Persian blocks, punctuation, ZWNJ/ZWJ/RLM, dashes, presentation forms A & B,
     * plus guillemets « » used heavily in Persian dialogue if missing in original. */
    if (cp >= 0x0600u) return 1;
    if (cp == 0x00abu || cp == 0x00bbu) return 1;
    return 0;
}

typedef struct {
    const font3_t *src; /* orig or persian */
    uint32_t       idx;
    uint16_t       cp;
} glyph_ref_t;

static int emit_merged_font3(writer_t *w, const font3_t *orig, const font3_t *fa,
                             uint32_t *out_added, uint8_t *scratch_bounds_buf,
                             glyph_ref_t *order_buf, size_t order_cap,
                             uint32_t *offset_buf) {
    (void)scratch_bounds_buf;
    if (!orig->sorted_codes || !fa->sorted_codes || orig->num_glyphs == 0 || fa->num_glyphs == 0) {
        *out_added = 0;
        return 1; /* signal caller to copy orig verbatim */
    }

    /* Two-pointer merge: keep ALL orig glyphs; inject missing Persian codepoints. */
    size_t count = 0;
    uint32_t added = 0;
    uint32_t i = 0, j = 0;
    while (i < orig->num_glyphs || j < fa->num_glyphs) {
        if (count >= order_cap) return -5;
        if (i < orig->num_glyphs && j < fa->num_glyphs) {
            uint16_t ca = font3_code(orig, i);
            uint16_t cb = font3_code(fa, j);
            if (ca < cb) {
                order_buf[count].src = orig;
                order_buf[count].idx = i++;
                order_buf[count].cp = ca;
                count++;
            } else if (ca == cb) {
                /* Always preserve original English/Latin glyph verbatim */
                order_buf[count].src = orig;
                order_buf[count].idx = i++;
                j++;
                order_buf[count].cp = ca;
                count++;
            } else {
                if (should_inject_persian_cp(cb)) {
                    order_buf[count].src = fa;
                    order_buf[count].idx = j;
                    order_buf[count].cp = cb;
                    count++;
                    added++;
                }
                j++;
            }
        } else if (i < orig->num_glyphs) {
            uint16_t ca = font3_code(orig, i);
            order_buf[count].src = orig;
            order_buf[count].idx = i++;
            order_buf[count].cp = ca;
            count++;
        } else {
            uint16_t cb = font3_code(fa, j);
            if (should_inject_persian_cp(cb)) {
                order_buf[count].src = fa;
                order_buf[count].idx = j;
                order_buf[count].cp = cb;
                count++;
                added++;
            }
            j++;
        }
    }

    if (added == 0) {
        *out_added = 0;
        return 1; /* no changes needed */
    }
    if (count > 0xffffu) {
        return -3;
    }

    /* Precompute total glyph shapes length and bounds pointers in a single pass */
    uint32_t ng = (uint32_t)count;
    size_t off_tbl_bytes = (size_t)(ng + 1u) * 4u;
    size_t shapes_total = 0;
    for (uint32_t k = 0; k < ng; k++) {
        const uint8_t *sp = NULL;
        size_t sl = 0;
        font3_shape(order_buf[k].src, order_buf[k].idx, &sp, &sl);
        if (off_tbl_bytes + shapes_total > 0xffffffffu) return -3;
        offset_buf[k] = (uint32_t)(off_tbl_bytes + shapes_total);
        shapes_total += sl;
    }
    if (off_tbl_bytes + shapes_total > 0xffffffffu) return -3;
    uint32_t code_table_rel = (uint32_t)(off_tbl_bytes + shapes_total);

    /* Walk orig/fa bounds sequentially (O(N+M)) into writer AFTER computing total tag size.
     * To avoid a separate bounds buffer, write tag header with placeholder length and patch it! */
    size_t hdr_pos = w->pos;
    w_long_tag_hdr(w, 75u, 0u);
    size_t body_start = w->pos;

    uint8_t new_flags = (uint8_t)(orig->flags | 0x0cu); /* WideOffsets | WideCodes */
    w_u16(w, orig->font_id);
    w_u8(w, new_flags);
    w_u8(w, orig->lang);
    w_u8(w, orig->name_len);
    w_bytes(w, orig->name, orig->name_len);
    w_u16(w, (uint16_t)ng);

    for (uint32_t k = 0; k < ng; k++) {
        w_u32(w, offset_buf[k]);
    }
    w_u32(w, code_table_rel);

    for (uint32_t k = 0; k < ng; k++) {
        const uint8_t *sp = NULL;
        size_t sl = 0;
        font3_shape(order_buf[k].src, order_buf[k].idx, &sp, &sl);
        w_bytes(w, sp, sl);
    }

    for (uint32_t k = 0; k < ng; k++) {
        w_u16(w, order_buf[k].cp);
    }

    if (orig->has_layout) {
        static const uint8_t empty_rect[1] = { 0x00 };
        static const uint8_t zero_adv[2] = { 0x00, 0x00 };
        w_bytes(w, orig->layout_hdr, 6u);

        for (uint32_t k = 0; k < ng; k++) {
            const font3_t *sf = order_buf[k].src;
            if (sf->has_layout && sf->advance_table) {
                w_bytes(w, sf->advance_table + (size_t)order_buf[k].idx * 2u, 2u);
            } else {
                w_bytes(w, zero_adv, 2u);
            }
        }

        /* O(N+M) cursor tracking for bounds RECTs in orig and fa */
        const uint8_t *op = orig->bounds_table;
        size_t oavail = orig->bounds_table ? (size_t)((orig->body + orig->body_len) - op) : 0;
        uint32_t ocursor = 0;

        const uint8_t *fp = fa->bounds_table;
        size_t favail = fa->bounds_table ? (size_t)((fa->body + fa->body_len) - fp) : 0;
        uint32_t fcursor = 0;

        for (uint32_t k = 0; k < ng; k++) {
            const font3_t *sf = order_buf[k].src;
            uint32_t target_idx = order_buf[k].idx;
            if (sf == orig) {
                while (ocursor < target_idx && oavail > 0) {
                    size_t rl = rect_byte_len(op, oavail);
                    if (rl == 0) return -3;
                    op += rl; oavail -= rl; ocursor++;
                }
                size_t rl = rect_byte_len(op, oavail);
                if (rl == 0) return -3;
                w_bytes(w, op, rl);
                op += rl; oavail -= rl; ocursor++;
            } else if (sf->has_layout && sf->bounds_table) {
                while (fcursor < target_idx && favail > 0) {
                    size_t rl = rect_byte_len(fp, favail);
                    if (rl == 0) return -3;
                    fp += rl; favail -= rl; fcursor++;
                }
                size_t rl = rect_byte_len(fp, favail);
                if (rl == 0) return -3;
                w_bytes(w, fp, rl);
                fp += rl; favail -= rl; fcursor++;
            } else {
                w_bytes(w, empty_rect, 1u);
            }
            if (w->overflow) return -5;
        }

        /* KerningRecord uses character codes (not glyph indices), so preserve original kerning! */
        if (orig->kerning_data && orig->kerning_len >= 2u) {
            if (orig->wide_codes) {
                w_bytes(w, orig->kerning_data, orig->kerning_len);
            } else {
                /* Upgrade kerning records from u8 codes to u16 codes because new_flags sets WideCodes */
                uint16_t kc = rd_u16(orig->kerning_data);
                size_t max_kc = (orig->kerning_len - 2u) / 4u;
                if (kc > max_kc) kc = (uint16_t)max_kc;
                w_u16(w, kc);
                const uint8_t *kp = orig->kerning_data + 2u;
                for (uint16_t c = 0; c < kc; c++) {
                    w_u16(w, (uint16_t)kp[0]);
                    w_u16(w, (uint16_t)kp[1]);
                    w_bytes(w, kp + 2u, 2u); /* adjustment i16 */
                    kp += 4u;
                }
            }
        } else {
            w_u16(w, 0u);
        }
    }

    if (w->overflow) return -5;

    size_t body_len = w->pos - body_start;
    if (body_len > 0xffffffffu) return -3;
    wr_u32(w->buf + hdr_pos + 2u, (uint32_t)body_len);
    *out_added = added;
    return 0;
}

static const font3_t *find_persian_match(const font3_t *fa_fonts, uint32_t fa_count, const font3_t *orig) {
    for (uint32_t i = 0; i < fa_count; i++) {
        if (orig->name_cstr[0] != '\0' && fa_fonts[i].name_cstr[0] != '\0' &&
            ps_stricmp(orig->name_cstr, fa_fonts[i].name_cstr) == 0) {
            return &fa_fonts[i];
        }
    }
    for (uint32_t i = 0; i < fa_count; i++) {
        if (fa_fonts[i].font_id == orig->font_id) {
            return &fa_fonts[i];
        }
    }
    /* Fallback to font 1 (futura_book) if IDs/names don't match at all */
    if (fa_count > 0) return &fa_fonts[0];
    return NULL;
}

static void record_tag_id(gfx_merge_stats_t *st, uint32_t tt) {
    if (!st) return;
    st->orig_tags++;
    for (uint32_t i = 0; i < st->orig_tag_id_count; i++) {
        if (st->orig_tag_ids[i] == tt) return;
    }
    if (st->orig_tag_id_count < 16u) {
        st->orig_tag_ids[st->orig_tag_id_count++] = tt;
    }
}

int gfx_merge_persian_fonts(const uint8_t *orig_gfx, size_t orig_size,
                            const uint8_t *persian_gfx, size_t persian_size,
                            uint8_t *out_buf, size_t out_cap,
                            size_t *out_size,
                            gfx_merge_stats_t *stats) {
    if (stats) ps_memset(stats, 0, sizeof(*stats));
    if (!orig_gfx || !persian_gfx || !out_buf || !out_size || orig_size < 16u || persian_size < 16u) {
        return -1;
    }
    if (stats) {
        for (int i = 0; i < 3; i++) {
            stats->orig_magic[i] = orig_gfx[i];
            stats->persian_magic[i] = persian_gfx[i];
        }
    }

    size_t orig_hdr = swf_header_size(orig_gfx, orig_size);
    size_t fa_hdr = swf_header_size(persian_gfx, persian_size);
    if (orig_hdr == 0 || fa_hdr == 0) {
        return -2;
    }

    /* Index DefineFont3 tags in persian_gfx (static .bss avoids large Win64 stack frame) */
    static font3_t fa_fonts[MAX_GFX_FONTS];
    uint32_t fa_count = 0;
    size_t pos = fa_hdr;
    while (pos + 2u <= persian_size) {
        uint16_t tc = rd_u16(persian_gfx + pos);
        pos += 2u;
        uint16_t tt = (uint16_t)(tc >> 6);
        uint32_t tl = (uint32_t)(tc & 0x3fu);
        if (tl == 0x3fu) {
            if (pos + 4u > persian_size) return -3;
            tl = rd_u32(persian_gfx + pos);
            pos += 4u;
        }
        if (tl > persian_size - pos) return -3;
        if (tt == 75u && fa_count < MAX_GFX_FONTS) {
            if (parse_define_font3(persian_gfx + pos, tl, &fa_fonts[fa_count]) == 0) {
                fa_count++;
            }
        }
        pos += tl;
        if (tt == 0u) break;
    }
    if (fa_count == 0) return -4;

    /* Scratch buffers at the tail of out_buf? Safer: caller can give out_cap with headroom,
     * OR keep static scratch (not needed if we size safely). Use a small stack? Too big for 16384 glyphs
     * in Win64 kernel/user stacks (no __chkstk!). Instead place scratch at the end of out_buf?
     * Even cleaner: use a separate scratch? Wait - let's check max glyph count:
     * orig + persian <= ~16,384 glyphs -> glyph_ref_t[16384] = 256 KB, uint32_t[16384] = 64 KB.
     * In fact, reserving 512 KB at the top of out_buf (or keeping a tiny static array in .bss) is zero-malloc
     * and zero-stack-probe! Actually .bss doesn't bloat the DLL on disk at all! */
    static glyph_ref_t s_order[16384];
    static uint32_t    s_offsets[16384];

    writer_t w;
    w.buf = out_buf;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;

    w_bytes(&w, orig_gfx, orig_hdr);
    if (w.overflow) return -5;

    uint16_t modified_ids[MAX_GFX_FONTS];
    uint32_t modified_count = 0;

    pos = orig_hdr;
    while (pos + 2u <= orig_size) {
        size_t tag_start = pos;
        uint16_t tc = rd_u16(orig_gfx + pos);
        pos += 2u;
        uint16_t tt = (uint16_t)(tc >> 6);
        uint32_t tl = (uint32_t)(tc & 0x3fu);
        if (tl == 0x3fu) {
            if (pos + 4u > orig_size) return -3;
            tl = rd_u32(orig_gfx + pos);
            pos += 4u;
        }
        if (tl > orig_size - pos) return -3;
        size_t raw_tag_len = (pos - tag_start) + tl;

        record_tag_id(stats, tt);
        if (tt == 10u || tt == 48u || tt == 1003u || tt == 1006u) {
            if (stats) stats->non_font3_font_tags++;
        }

        if (tt == 75u) {
            if (stats) stats->orig_fonts++;
            font3_t orig_f;
            if (parse_define_font3(orig_gfx + pos, tl, &orig_f) == 0) {
                const font3_t *fa_f = find_persian_match(fa_fonts, fa_count, &orig_f);
                if (fa_f) {
                    if (stats) stats->matched_fonts++;
                    uint32_t added = 0;
                    int mr = emit_merged_font3(&w, &orig_f, fa_f, &added, NULL,
                                               s_order, 16384u, s_offsets);
                    if (mr == 0) {
                        if (stats) {
                            stats->modified_fonts++;
                            stats->added_glyphs_total += added;
                        }
                        if (modified_count < MAX_GFX_FONTS) {
                            modified_ids[modified_count++] = orig_f.font_id;
                        }
                        pos += tl;
                        continue;
                    } else if (mr < 0) {
                        return mr;
                    }
                }
            }
            /* Fallback: copy original DefineFont3 verbatim */
            w_bytes(&w, orig_gfx + tag_start, raw_tag_len);
        } else if (tt == 73u && tl >= 2u) {
            /* DefineFontAlignZones references glyph indices; skip if that font was modified */
            uint16_t fid = rd_u16(orig_gfx + pos);
            int skip = 0;
            for (uint32_t i = 0; i < modified_count; i++) {
                if (modified_ids[i] == fid) { skip = 1; break; }
            }
            if (skip) {
                if (stats) stats->skipped_align_zones++;
            } else {
                w_bytes(&w, orig_gfx + tag_start, raw_tag_len);
            }
        } else {
            w_bytes(&w, orig_gfx + tag_start, raw_tag_len);
        }

        if (w.overflow) return -5;
        pos += tl;
        if (tt == 0u) break;
    }

    if (stats && stats->modified_fonts == 0) {
        return -4;
    }

    /* Patch SWF/GFX FileLength field */
    if (w.pos > 0xffffffffu) return -3;
    wr_u32(out_buf + 4u, (uint32_t)w.pos);
    *out_size = w.pos;
    return 0;
}
