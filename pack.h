#ifndef PACK_H
#define PACK_H

#include <stdint.h>
#include <stddef.h>

#define TRP1_MAGIC 0x31505254u /* "TRP1" */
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

void tr_key_get_from_tables(const uint8_t kt_a[44], const uint8_t kt_b[44], const uint8_t kt_p[44],
                            uint8_t key_out[32], uint8_t nonce_out[12]);
void tr_key_get_default(uint8_t key_out[32], uint8_t nonce_out[12]);

void chacha20_xor(const uint8_t key[32], const uint8_t nonce[12],
                  uint8_t *buf, size_t len, uint64_t stream_offset);

uint32_t fnv1a_32(const char *s);

int elf64_find_section(const uint8_t *elf, size_t elf_size, const char *sec_name,
                       uint64_t *out_off, uint64_t *out_size, uint64_t *out_addr);

int elf64_find_key_tables(const uint8_t *elf, size_t elf_size,
                          uint8_t kt_a[44], uint8_t kt_b[44], uint8_t kt_p[44]);

/* Parse a decrypted TRP1 buffer in place (does NOT take ownership). */
int trp1_parse(const uint8_t *buf, size_t size, persian_pack_t *out);

/* Parse a TRD1 buffer in place (used by unit tests and trp1_parse). */
int trd1_parse(const uint8_t *buf, size_t size, persian_pack_t *out);

/* Decrypts ELF .arabic_pack in place if needed, or parses TRP1 directly.
 * On success returns 0 and populates *out. Caller keeps buf alive if not owned. */
const char *trd1_lookup(const persian_pack_t *pack, uint32_t key_hash, const char *orig_str);

/* Checks if an uncompressed GFX movie looks like a font library. */
int gfx_is_font_movie(const uint8_t *data, uint32_t size);

#endif /* PACK_H */
