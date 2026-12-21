#ifndef GFX_MERGE_H
#define GFX_MERGE_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t orig_fonts;
    uint32_t matched_fonts;
    uint32_t modified_fonts;
    uint32_t added_glyphs_total;
    uint32_t skipped_align_zones;
    uint32_t orig_tags;
    uint32_t orig_tag_ids[16];
    uint32_t orig_tag_id_count;
    uint32_t non_font3_font_tags; /* tag 10/48/1006/1003 seen in orig */
    uint8_t  orig_magic[4];
    uint8_t  persian_magic[4];
} gfx_merge_stats_t;

/* Merge Persian/Arabic glyphs from `persian_gfx` into `orig_gfx` while preserving
 * all original glyphs, advances, bounds, kerning, and font metrics verbatim.
 *
 * Returns:
 *   0  on success (merged bytes written to out_buf, length stored in *out_size)
 *  -1  invalid arguments
 *  -2  orig_gfx or persian_gfx is not an uncompressed GFX movie
 *  -3  malformed SWF/GFX header or tag stream
 *  -4  orig_gfx contained no DefineFont3 tags matched with persian_gfx
 *  -5  out_buf too small (required size not guaranteed, re-alloc larger)
 */
int gfx_merge_persian_fonts(const uint8_t *orig_gfx, size_t orig_size,
                            const uint8_t *persian_gfx, size_t persian_size,
                            uint8_t *out_buf, size_t out_cap,
                            size_t *out_size,
                            gfx_merge_stats_t *stats);

#endif /* GFX_MERGE_H */
