#ifndef PACK_H
#define PACK_H

#include <stdint.h>
#include <stddef.h>

#define TRD1_MAGIC 0x31445254u /* "TRD1" */
#define MAX_FONT_SECTIONS 8

typedef struct {
    uint32_t key_hash;
    uint32_t fnv1a;
    uint32_t str_off;
} trd1_entry_t;

typedef struct {
    char name[48];
    const uint8_t *data;
    uint32_t size;
} font_section_t;

typedef struct {
    uint8_t *owned_buf;
    size_t owned_size;

    const trd1_entry_t *entries;
    uint32_t entry_count;
    const char *strings;
    uint32_t strings_size;

    font_section_t fonts[MAX_FONT_SECTIONS];
    uint32_t font_count;

    const uint8_t *primary_font;
    uint32_t primary_font_size;
    char primary_font_name[48];
} persian_pack_t;

uint32_t fnv1a_32(const char *s);

/* Parse a TRD1 buffer in place (does NOT take ownership). */
int trd1_parse(const uint8_t *buf, size_t size, persian_pack_t *out);

/* Binary search translation table by key_hash (with optional fnv1a string match). */
const char *trd1_lookup(const persian_pack_t *pack, uint32_t key_hash, const char *orig_str);

/* Checks if an uncompressed GFX movie looks like a font library. */
int gfx_is_font_movie(const uint8_t *data, uint32_t size);

#endif /* PACK_H */
