#include "log.h"

#ifdef _WIN32

static CRITICAL_SECTION g_log_cs;
static HANDLE g_log_file = INVALID_HANDLE_VALUE;
static int g_log_enabled = 0;
static int g_log_init_done = 0;

static void buf_append_str(char *buf, size_t cap, size_t *pos, const char *s) {
    if (!s) s = "(null)";
    while (*s != '\0' && *pos + 1 < cap) {
        buf[(*pos)++] = *s++;
    }
    buf[*pos] = '\0';
}

static void buf_append_char(char *buf, size_t cap, size_t *pos, char c) {
    if (*pos + 1 < cap) {
        buf[(*pos)++] = c;
        buf[*pos] = '\0';
    }
}

static void buf_append_dec(char *buf, size_t cap, size_t *pos, uint64_t v) {
    char tmp[24];
    int n = 0;
    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v > 0 && n < 24) {
            tmp[n++] = (char)('0' + (v % 10));
            v /= 10;
        }
    }
    while (n > 0) buf_append_char(buf, cap, pos, tmp[--n]);
}

static void buf_append_hex(char *buf, size_t cap, size_t *pos, uint64_t v, int min_digits) {
    static const char hex[] = "0123456789abcdef";
    char tmp[16];
    int n = 0;
    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v > 0 && n < 16) {
            tmp[n++] = hex[v & 0xfu];
            v >>= 4;
        }
    }
    while (n < min_digits && n < 16) tmp[n++] = '0';
    while (n > 0) buf_append_char(buf, cap, pos, tmp[--n]);
}

static void buf_append_sanitized(char *buf, size_t cap, size_t *pos, const char *s, size_t max_chars) {
    if (!s) {
        buf_append_str(buf, cap, pos, "(null)");
        return;
    }
    for (size_t i = 0; s[i] != '\0' && i < max_chars; i++) {
        char c = s[i];
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        buf_append_char(buf, cap, pos, c);
    }
}

static void write_line_locked(const char *line, size_t len) {
    OutputDebugStringA(line);
    if (g_log_file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(g_log_file, line, (DWORD)len, &written, NULL);
        FlushFileBuffers(g_log_file);
    }
}

void log_init(const WCHAR *dll_dir, int enabled) {
    if (!g_log_init_done) {
        InitializeCriticalSection(&g_log_cs);
        g_log_init_done = 1;
    }
    EnterCriticalSection(&g_log_cs);
    g_log_enabled = enabled;
    if (enabled && g_log_file == INVALID_HANDLE_VALUE) {
        WCHAR path[512];
        size_t i = 0;
        while (dll_dir[i] != 0 && i < 480) {
            path[i] = dll_dir[i];
            i++;
        }
        const char *name = "persian_subtitles.log";
        size_t j = 0;
        while (name[j] != '\0' && i + 1 < 512) {
            path[i++] = (WCHAR)(uint8_t)name[j++];
        }
        path[i] = 0;
        g_log_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    LeaveCriticalSection(&g_log_cs);
}

void log_write(const char *msg) {
    if (!g_log_init_done || !g_log_enabled || !msg) return;
    char buf[512];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, msg);
    buf_append_str(buf, sizeof(buf), &pos, "\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_kv_hex(const char *prefix, uint64_t val) {
    if (!g_log_init_done || !g_log_enabled) return;
    char buf[256];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, prefix);
    buf_append_str(buf, sizeof(buf), &pos, "0x");
    buf_append_hex(buf, sizeof(buf), &pos, val, 1);
    buf_append_str(buf, sizeof(buf), &pos, "\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_kv_dec(const char *prefix, uint64_t val) {
    if (!g_log_init_done || !g_log_enabled) return;
    char buf[256];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, prefix);
    buf_append_dec(buf, sizeof(buf), &pos, val);
    buf_append_str(buf, sizeof(buf), &pos, "\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_kv_str(const char *prefix, const char *s) {
    if (!g_log_init_done || !g_log_enabled) return;
    char buf[512];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, prefix);
    buf_append_sanitized(buf, sizeof(buf), &pos, s, 200);
    buf_append_str(buf, sizeof(buf), &pos, "\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_kv_wstr(const char *prefix, const WCHAR *ws) {
    if (!g_log_init_done || !g_log_enabled) return;
    char buf[512];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, prefix);
    if (ws) {
        for (size_t i = 0; ws[i] != 0 && i < 300; i++) {
            WCHAR wc = ws[i];
            buf_append_char(buf, sizeof(buf), &pos, (wc < 128) ? (char)wc : '?');
        }
    }
    buf_append_str(buf, sizeof(buf), &pos, "\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_text_sample(const char *tag, uint32_t key_hash, uint32_t bank_idx,
                     uint32_t vtable_rva, uint32_t caller_rva,
                     const char *reason, const char *orig_str) {
    if (!g_log_init_done || !g_log_enabled) return;
    char buf[512];
    size_t pos = 0;
    buf[0] = '\0';
    buf_append_str(buf, sizeof(buf), &pos, "[ps] ");
    buf_append_str(buf, sizeof(buf), &pos, tag);
    buf_append_str(buf, sizeof(buf), &pos, " key=0x");
    buf_append_hex(buf, sizeof(buf), &pos, key_hash, 8);
    buf_append_str(buf, sizeof(buf), &pos, " bank=");
    buf_append_dec(buf, sizeof(buf), &pos, bank_idx);
    buf_append_str(buf, sizeof(buf), &pos, " vt=0x");
    buf_append_hex(buf, sizeof(buf), &pos, vtable_rva, 7);
    buf_append_str(buf, sizeof(buf), &pos, " ret=0x");
    buf_append_hex(buf, sizeof(buf), &pos, caller_rva, 7);
    buf_append_str(buf, sizeof(buf), &pos, " reason=");
    buf_append_str(buf, sizeof(buf), &pos, reason ? reason : "-");
    buf_append_str(buf, sizeof(buf), &pos, " text=\"");
    buf_append_sanitized(buf, sizeof(buf), &pos, orig_str, 160);
    buf_append_str(buf, sizeof(buf), &pos, "\"\r\n");

    EnterCriticalSection(&g_log_cs);
    write_line_locked(buf, pos);
    LeaveCriticalSection(&g_log_cs);
}

void log_close(void) {
    if (!g_log_init_done) return;
    EnterCriticalSection(&g_log_cs);
    if (g_log_file != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log_file);
        g_log_file = INVALID_HANDLE_VALUE;
    }
    LeaveCriticalSection(&g_log_cs);
}

#endif /* _WIN32 */
