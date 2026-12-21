#ifndef LOG_H
#define LOG_H

#include "win_minimal.h"

void log_init(const WCHAR *dll_dir, int enabled);
void log_write(const char *msg);
void log_kv_hex(const char *prefix, uint64_t val);
void log_kv_dec(const char *prefix, uint64_t val);
void log_kv_str(const char *prefix, const char *s);
void log_kv_wstr(const char *prefix, const WCHAR *ws);
void log_text_sample(const char *tag, uint32_t key_hash, uint32_t bank_idx,
                     uint32_t vtable_rva, uint32_t caller_rva,
                     const char *reason, const char *orig_str);
void log_close(void);

#endif /* LOG_H */
