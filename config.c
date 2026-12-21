#include "config.h"

#ifdef _WIN32

static void wstr_copy(WCHAR *dst, size_t cap, const WCHAR *src) {
    size_t i = 0;
    if (!cap) return;
    while (src[i] != 0 && i + 1 < cap) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

static void wstr_append_ascii(WCHAR *dst, size_t cap, const char *src) {
    size_t i = 0;
    while (dst[i] != 0 && i < cap) i++;
    size_t j = 0;
    while (src[j] != '\0' && i + 1 < cap) {
        dst[i++] = (WCHAR)(uint8_t)src[j++];
    }
    if (cap > 0) dst[i < cap ? i : cap - 1] = 0;
}

static void ascii_to_wstr(WCHAR *dst, size_t cap, const char *src) {
    size_t i = 0;
    if (!cap) return;
    while (src[i] != '\0' && i + 1 < cap) {
        dst[i] = (WCHAR)(uint8_t)src[i];
        i++;
    }
    dst[i] = 0;
}

static int file_exists_w(const WCHAR *path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    return 1;
}

static char *trim_ascii(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t len = ps_strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                       s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static int parse_u32(const char *s, uint32_t *out) {
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') return 0;
    uint32_t base = 10;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    uint32_t val = 0;
    int digits = 0;
    while (*s != '\0') {
        char c = *s;
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f') d = (uint32_t)(10 + c - 'a');
        else if (base == 16 && c >= 'A' && c <= 'F') d = (uint32_t)(10 + c - 'A');
        else break;
        val = val * base + d;
        digits++;
        s++;
    }
    if (!digits) return 0;
    *out = val;
    return 1;
}

static void parse_u32_list(const char *val, uint32_t *out_list, uint32_t *out_count) {
    uint32_t n = 0;
    const char *p = val;
    while (*p != '\0' && n < MAX_FILTER_LIST) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (*p == '\0') break;
        char tok[32];
        size_t ti = 0;
        while (*p != '\0' && *p != ',' && ti + 1 < sizeof(tok)) {
            tok[ti++] = *p++;
        }
        tok[ti] = '\0';
        uint32_t num = 0;
        if (parse_u32(tok, &num)) {
            out_list[n++] = num;
        }
        while (*p != '\0' && *p != ',') p++;
    }
    *out_count = n;
}

void config_init_defaults(mod_config_t *cfg) {
    ps_memset(cfg, 0, sizeof(*cfg));
    cfg->filter.mode = FILTER_MODE_DIALOGUE;
    cfg->filter.allow_caller = CALLER_FILTER_BOTH;
    cfg->swap_font = 1;
    cfg->debug_log = 1;
}

static void apply_kv(mod_config_t *cfg, char *key, char *val) {
    key = trim_ascii(key);
    val = trim_ascii(val);
    if (key[0] == '\0') return;

    if (ps_stricmp(key, "mode") == 0) {
        if (ps_stricmp(val, "all") == 0) cfg->filter.mode = FILTER_MODE_ALL;
        else cfg->filter.mode = FILTER_MODE_DIALOGUE;
    } else if (ps_stricmp(key, "pack_path") == 0) {
        if (val[0] != '\0') ascii_to_wstr(cfg->pack_path, MAX_CONFIG_PATH, val);
    } else if (ps_stricmp(key, "swap_font") == 0) {
        uint32_t n = 1;
        if (parse_u32(val, &n)) cfg->swap_font = (n != 0);
    } else if (ps_stricmp(key, "debug_log") == 0) {
        uint32_t n = 1;
        if (parse_u32(val, &n)) cfg->debug_log = (n != 0);
    } else if (ps_stricmp(key, "allow_caller") == 0) {
        if (ps_stricmp(val, "gettext") == 0) cfg->filter.allow_caller = CALLER_FILTER_GETTEXT;
        else if (ps_stricmp(val, "textobj") == 0) cfg->filter.allow_caller = CALLER_FILTER_TEXTOBJ;
        else cfg->filter.allow_caller = CALLER_FILTER_BOTH;
    } else if (ps_stricmp(key, "allow_vtables") == 0) {
        parse_u32_list(val, cfg->filter.allow_vtables, &cfg->filter.allow_vtable_count);
    } else if (ps_stricmp(key, "deny_vtables") == 0) {
        parse_u32_list(val, cfg->filter.deny_vtables, &cfg->filter.deny_vtable_count);
    } else if (ps_stricmp(key, "allow_banks") == 0) {
        parse_u32_list(val, cfg->filter.allow_banks, &cfg->filter.allow_bank_count);
    } else if (ps_stricmp(key, "deny_banks") == 0) {
        parse_u32_list(val, cfg->filter.deny_banks, &cfg->filter.deny_bank_count);
    }
}

void config_load_from_dll_dir(const WCHAR *dll_dir, mod_config_t *cfg) {
    config_init_defaults(cfg);

    WCHAR ini_path[MAX_CONFIG_PATH];
    wstr_copy(ini_path, MAX_CONFIG_PATH, dll_dir);
    wstr_append_ascii(ini_path, MAX_CONFIG_PATH, "persian_subtitles.ini");

    HANDLE h = CreateFileW(ini_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;

    static char buf[8192];
    DWORD got = 0;
    if (ReadFile(h, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
        buf[got] = '\0';
        char *p = buf;
        /* Skip UTF-8 BOM if present */
        if ((uint8_t)p[0] == 0xef && (uint8_t)p[1] == 0xbb && (uint8_t)p[2] == 0xbf) {
            p += 3;
        }
        while (*p != '\0') {
            char *line = p;
            while (*p != '\0' && *p != '\n' && *p != '\r') p++;
            if (*p != '\0') *p++ = '\0';
            while (*p == '\n' || *p == '\r') p++;

            line = trim_ascii(line);
            if (line[0] == '\0' || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;

            char *eq = line;
            while (*eq != '\0' && *eq != '=') eq++;
            if (*eq != '=') continue;
            *eq = '\0';
            apply_kv(cfg, line, eq + 1);
        }
    }
    CloseHandle(h);
}

int config_resolve_pack_path(const WCHAR *dll_dir, const mod_config_t *cfg, WCHAR out_path[MAX_CONFIG_PATH]) {
    if (cfg->pack_path[0] != 0) {
        if (file_exists_w(cfg->pack_path)) {
            wstr_copy(out_path, MAX_CONFIG_PATH, cfg->pack_path);
            return 1;
        }
        /* Try relative to DLL dir */
        wstr_copy(out_path, MAX_CONFIG_PATH, dll_dir);
        size_t len = 0;
        while (out_path[len] != 0) len++;
        size_t j = 0;
        while (cfg->pack_path[j] != 0 && len + 1 < MAX_CONFIG_PATH) {
            out_path[len++] = cfg->pack_path[j++];
        }
        out_path[len] = 0;
        if (file_exists_w(out_path)) return 1;
    }

    wstr_copy(out_path, MAX_CONFIG_PATH, dll_dir);
    wstr_append_ascii(out_path, MAX_CONFIG_PATH, "persian_subtitles.zip");
    if (file_exists_w(out_path)) return 1;

    wstr_copy(out_path, MAX_CONFIG_PATH, dll_dir);
    wstr_append_ascii(out_path, MAX_CONFIG_PATH, "persian_pack.trp");
    if (file_exists_w(out_path)) return 1;

    wstr_copy(out_path, MAX_CONFIG_PATH, dll_dir);
    wstr_append_ascii(out_path, MAX_CONFIG_PATH, "GTA-VI-PS5-Persian-Patch-v1.1.0.elf");
    if (file_exists_w(out_path)) return 1;

    out_path[0] = 0;
    return 0;
}

#endif /* _WIN32 */
