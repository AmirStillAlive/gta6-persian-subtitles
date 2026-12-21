#ifndef ZIP_PACK_H
#define ZIP_PACK_H

#include <stdint.h>
#include <stddef.h>
#include "pack.h"

typedef void *(*zip_alloc_fn)(size_t size);
typedef void  (*zip_free_fn)(void *ptr);

/* Compute IEEE 802.3 CRC-32. */
uint32_t zip_crc32(const uint8_t *data, size_t len);

/* Inflate a raw RFC 1951 deflate stream into dst[0..dst_cap).
 * Returns 0 on success, negative error code on failure. */
int zip_inflate(const uint8_t *src, size_t src_len,
                uint8_t *dst, size_t dst_cap, size_t *out_len);

/* Load a standard PKZIP Persian subtitles archive (containing subtitles.tsv or
 * subtitles.trd1, plus persian_font.gfx / *.gfx) into *out.
 *
 * Returns 0 on success, negative error code on failure.
 * On success, allocated buffers remain owned for the lifetime of the process. */
int zip_load_persian_pack(const uint8_t *zip_buf, size_t zip_size,
                          persian_pack_t *out,
                          zip_alloc_fn alloc_fn, zip_free_fn free_fn);

#endif /* ZIP_PACK_H */
