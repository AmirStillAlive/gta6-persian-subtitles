#include "win_minimal.h"
#include "pack.h"
#include "gfx_merge.h"
#include "zip_pack.h"
#include "filter.h"
#include "config.h"
#include "log.h"

/* Verified RVAs & prologues for game_scarlett_master.exe (Series X 1.0.2.1) */
#define GAME_MIN_SIZE_OF_IMAGE  0x0b000000u
#define FIND_TEXT_ENTRY_RVA     0x037580d0u
#define LOAD_MOVIE_BUFFER_RVA   0x059feb00u
#define FORMAT_MEMORY_URL_RVA   0x014e7eb0u
#define BUILD_URL_RVA           0x01a30040u
#define UI_STRING_ASSIGN_RVA    0x00ebba60u
#define BUILD_SUBTITLE_TEXT_RVA 0x02a91c10u

static const uint8_t FIND_TEXT_ENTRY_PROLOGUE[16] = {
    0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,
    0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x78
};

static const uint8_t LOAD_MOVIE_BUFFER_PROLOGUE[16] = {
    0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,
    0x83,0xec,0x30,0x31,0xc0,0x4c,0x89,0xc6
};

static const uint8_t FORMAT_MEMORY_URL_PROLOGUE[20] = {
    0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,
    0x48,0x83,0xec,0x38,0x4c,0x8b,0xbc,0x24,
    0x98,0x00,0x00,0x00
};

static const uint8_t BUILD_URL_PROLOGUE[17] = {
    0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,
    0x83,0xec,0x40,0x48,0x89,0xd6,0x48,0x89,0xcb
};

static const uint8_t BUILD_SUBTITLE_TEXT_PROLOGUE[16] = {
    0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,
    0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x78
};

/* Lock-free (entry -> key_hash, bank_idx) hash table */
#define ENTRY_MAP_CAP  (1u << 19) /* 524,288 slots */
#define ENTRY_MAP_MASK (ENTRY_MAP_CAP - 1u)

typedef struct {
    uintptr_t entry;
    uint64_t  meta; /* low 32 = key_hash, high 32 = bank_idx */
} entry_slot_t;

typedef struct {
    uint32_t  kind;
    uint32_t  _pad;
    uintptr_t name_ui_str;
} sf_location_t;

typedef void *(*find_text_entry_fn)(uint64_t *inout_bank_handle, uint32_t key_hash,
                                     uint8_t skip_override, void *out_info);
typedef uint8_t (*get_string_fn)(void *entry, uint8_t variant, void *out_struct);
typedef uint8_t (*load_movie_buffer_fn)(const char *url, void **out_buf, uint32_t *out_size);
typedef void (*format_memory_url_fn)(char *out_buf, uint32_t cap, const void *ptr,
                                     uint32_t len, uint8_t flag, const char *name);
typedef void (*build_url_fn)(void *this_ptr, uintptr_t *out_ui_str, const sf_location_t *loc);
typedef void (*ui_string_assign_fn)(uintptr_t *out_ui_str, const char *cstr);
typedef void (*build_subtitle_text_fn)(uint64_t bank_handle, uint32_t key_hash, void *out_ui_str);

#define MAX_VTABLES 32
typedef struct {
    void **vtable;
    get_string_fn orig;
} vt_record_t;

static HINSTANCE g_self_module = NULL;
static WCHAR     g_dll_dir[MAX_CONFIG_PATH];
static uintptr_t g_game_base = 0;
static uint32_t  g_game_size = 0;

static mod_config_t   g_cfg;
static persian_pack_t g_pack;
static volatile int   g_ready = 0;

static entry_slot_t *g_entry_map = NULL;

static CRITICAL_SECTION g_vt_cs;
static vt_record_t g_vt_records[MAX_VTABLES];
static volatile uint32_t g_vt_count = 0;

static CRITICAL_SECTION g_merge_cs;
static uint8_t  *g_merged_font = NULL;
static uint32_t  g_merged_font_size = 0;
static int       g_merge_attempted = 0;

static volatile int g_sub_hook_active = 0;

#define SUB_TID_SLOTS 32u
typedef struct {
    uint32_t tid;
    uint32_t depth;
} sub_tid_slot_t;
static sub_tid_slot_t g_sub_tids[SUB_TID_SLOTS];

static find_text_entry_fn     g_orig_find_text_entry = NULL;
static load_movie_buffer_fn   g_orig_load_movie_buffer = NULL;
static format_memory_url_fn   g_orig_format_memory_url = NULL;
static build_url_fn           g_orig_build_url = NULL;
static build_subtitle_text_fn g_orig_build_subtitle_text = NULL;

static volatile uint32_t g_log_translated_count = 0;
static volatile uint32_t g_log_skipped_count = 0;
static volatile uint32_t g_log_sub_count = 0;
static volatile uint32_t g_log_gfx_count = 0;
static volatile uint32_t g_log_memurl_count = 0;
static volatile uint32_t g_log_buildurl_count = 0;

#define SEEN_KEYS_CAP 256u
#define SEEN_URLS_CAP 48u
static uint64_t g_seen_text[SEEN_KEYS_CAP];
static uint64_t g_seen_memurl[SEEN_URLS_CAP];
static uint64_t g_seen_buildurl[SEEN_URLS_CAP];

static int rpm_read(uintptr_t addr, void *buf, size_t n);

static uint64_t hash_str_u64(uint64_t h, const char *s) {
    if (!s) s = "(null)";
    while (*s != '\0') {
        h ^= (uint64_t)(uint8_t)*s++;
        h *= 0x100000001b3ULL;
    }
    return h;
}

static uint64_t hash_u64(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 0x100000001b3ULL;
    return h;
}

/* Returns 1 if `sig` is newly inserted (first time seen), 0 if already seen or full. */
static int seen_mark_once(uint64_t *table, uint32_t cap, uint64_t sig) {
    if (sig == 0) sig = 1;
    for (uint32_t i = 0; i < cap; i++) {
        uint64_t cur = __atomic_load_n(&table[i], __ATOMIC_ACQUIRE);
        if (cur == sig) return 0;
        if (cur == 0) {
            uint64_t expected = 0;
            if (__atomic_compare_exchange_n(&table[i], &expected, sig, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                return 1;
            }
            if (expected == sig) return 0;
        }
    }
    return 0;
}

static void str_append_char(char *buf, size_t cap, size_t *pos, char c) {
    if (*pos + 1 < cap) {
        buf[(*pos)++] = c;
        buf[*pos] = '\0';
    }
}

static void str_append(char *buf, size_t cap, size_t *pos, const char *s) {
    if (!s) return;
    while (*s != '\0' && *pos + 1 < cap) {
        buf[(*pos)++] = *s++;
    }
    buf[*pos] = '\0';
}

static void str_append_dec(char *buf, size_t cap, size_t *pos, uint64_t v) {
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
    while (n > 0) str_append_char(buf, cap, pos, tmp[--n]);
}

static void str_append_hex(char *buf, size_t cap, size_t *pos, uint64_t v) {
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
    while (n > 0) str_append_char(buf, cap, pos, tmp[--n]);
}

/* Known original Scaleform font movie sizes from PS5 patch (for fallback detection) */
static int is_known_font_size(uint32_t sz) {
    static const uint32_t sizes[] = {
        0x0e2363u, /* gfxfontlib_efigs.gfx */
        0x520dabu, /* gfxfontlib_jefigs.gfx */
        0x5208bfu, /* gfxfontlib_japanese.gfx */
        0x1c802du, /* gfxfontlib_korean.gfx */
        0x64cbdau, /* gfxfontlib_chinese_simplified.gfx */
        0x52453du  /* gfxfontlib_chinese_traditional.gfx */
    };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        if (sz == sizes[i]) return 1;
    }
    return 0;
}

static uint32_t hash_ptr(uintptr_t p) {
    uint64_t x = ((uint64_t)p >> 3) * 0x9e3779b97f4a7c15ULL;
    return (uint32_t)(x >> 45) & ENTRY_MAP_MASK;
}

static void entry_map_put(uintptr_t entry, uint32_t key_hash, uint32_t bank_idx) {
    if (!g_entry_map || entry == 0) return;
    uint64_t meta = ((uint64_t)bank_idx << 32) | (uint64_t)key_hash;
    uint32_t idx = hash_ptr(entry);
    for (uint32_t step = 0; step < 32; step++) {
        entry_slot_t *s = &g_entry_map[(idx + step) & ENTRY_MAP_MASK];
        uintptr_t cur = __atomic_load_n(&s->entry, __ATOMIC_ACQUIRE);
        if (cur == entry) {
            __atomic_store_n(&s->meta, meta, __ATOMIC_RELEASE);
            return;
        }
        if (cur == 0) {
            uintptr_t expected = 0;
            if (__atomic_compare_exchange_n(&s->entry, &expected, entry, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&s->meta, meta, __ATOMIC_RELEASE);
                return;
            }
            if (expected == entry) {
                __atomic_store_n(&s->meta, meta, __ATOMIC_RELEASE);
                return;
            }
        }
    }
    /* Evict base slot when probe window is full */
    entry_slot_t *ev = &g_entry_map[idx];
    __atomic_store_n(&ev->meta, meta, __ATOMIC_RELEASE);
    __atomic_store_n(&ev->entry, entry, __ATOMIC_RELEASE);
}

static int entry_map_get(uintptr_t entry, uint32_t *out_key_hash, uint32_t *out_bank_idx) {
    if (!g_entry_map || entry == 0) return 0;
    uint32_t idx = hash_ptr(entry);
    for (uint32_t step = 0; step < 32; step++) {
        entry_slot_t *s = &g_entry_map[(idx + step) & ENTRY_MAP_MASK];
        uintptr_t cur = __atomic_load_n(&s->entry, __ATOMIC_ACQUIRE);
        if (cur == entry) {
            uint64_t meta = __atomic_load_n(&s->meta, __ATOMIC_ACQUIRE);
            uint32_t kh = (uint32_t)(meta & 0xffffffffu);
            if (kh == 0) return 0;
            *out_key_hash = kh;
            *out_bank_idx = (uint32_t)(meta >> 32);
            return 1;
        }
        if (cur == 0) {
            return 0;
        }
    }
    return 0;
}

static get_string_fn find_orig_get_string(void **vtable) {
    uint32_t count = __atomic_load_n(&g_vt_count, __ATOMIC_ACQUIRE);
    if (count > MAX_VTABLES) count = MAX_VTABLES;
    for (uint32_t i = 0; i < count; i++) {
        if (g_vt_records[i].vtable == vtable) {
            return g_vt_records[i].orig;
        }
    }
    return NULL;
}

static void tid_sub_enter(void) {
    DWORD tid = GetCurrentThreadId();
    if (tid == 0) return;
    for (uint32_t i = 0; i < SUB_TID_SLOTS; i++) {
        uint32_t cur = __atomic_load_n(&g_sub_tids[i].tid, __ATOMIC_ACQUIRE);
        if (cur == tid) {
            __atomic_fetch_add(&g_sub_tids[i].depth, 1u, __ATOMIC_RELEASE);
            return;
        }
    }
    for (uint32_t i = 0; i < SUB_TID_SLOTS; i++) {
        uint32_t expected = 0;
        if (__atomic_compare_exchange_n(&g_sub_tids[i].tid, &expected, tid, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_sub_tids[i].depth, 1u, __ATOMIC_RELEASE);
            return;
        }
        if (expected == tid) {
            __atomic_fetch_add(&g_sub_tids[i].depth, 1u, __ATOMIC_RELEASE);
            return;
        }
    }
}

static void tid_sub_leave(void) {
    DWORD tid = GetCurrentThreadId();
    if (tid == 0) return;
    for (uint32_t i = 0; i < SUB_TID_SLOTS; i++) {
        if (__atomic_load_n(&g_sub_tids[i].tid, __ATOMIC_ACQUIRE) == tid) {
            uint32_t prev = __atomic_fetch_sub(&g_sub_tids[i].depth, 1u, __ATOMIC_ACQ_REL);
            if (prev <= 1u) {
                __atomic_store_n(&g_sub_tids[i].depth, 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&g_sub_tids[i].tid, 0u, __ATOMIC_RELEASE);
            }
            return;
        }
    }
}

static int tid_in_subtitle(void) {
    DWORD tid = GetCurrentThreadId();
    if (tid == 0) return 0;
    for (uint32_t i = 0; i < SUB_TID_SLOTS; i++) {
        if (__atomic_load_n(&g_sub_tids[i].tid, __ATOMIC_ACQUIRE) == tid) {
            return __atomic_load_n(&g_sub_tids[i].depth, __ATOMIC_ACQUIRE) > 0u;
        }
    }
    return 0;
}

static void hook_BuildSubtitleText(uint64_t bank_handle, uint32_t key_hash, void *out_ui_str) {
    tid_sub_enter();
    g_orig_build_subtitle_text(bank_handle, key_hash, out_ui_str);
    tid_sub_leave();
}

static int u32_in_list_local(uint32_t val, const uint32_t *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (list[i] == val) return 1;
    }
    return 0;
}

static uint8_t hook_GetString(void *entry, uint8_t variant, void *out_struct) {
    uintptr_t caller_addr = (uintptr_t)__builtin_return_address(0);
    if (!entry) return 0;
    void **vtable = *(void ***)entry;
    get_string_fn orig = find_orig_get_string(vtable);
    if (!orig) return 0;

    uint8_t ok = orig(entry, variant, out_struct);
    if (!ok || !out_struct || !__atomic_load_n(&g_ready, __ATOMIC_ACQUIRE)) {
        return ok;
    }

    const char **str_slot = (const char **)((uint8_t *)out_struct + 0x18);
    const char *orig_str = *str_slot;
    if (!orig_str || orig_str[0] == '\0') {
        return ok;
    }

    uint32_t key_hash = 0;
    uint32_t bank_idx = 0;
    if (!entry_map_get((uintptr_t)entry, &key_hash, &bank_idx)) {
        return ok;
    }

    const char *translated = trd1_lookup(&g_pack, key_hash, orig_str);
    if (!translated || translated[0] == '\0') {
        return ok;
    }

    uint32_t vt_rva = 0;
    uintptr_t vt_addr = (uintptr_t)vtable;
    if (g_game_base && vt_addr >= g_game_base && vt_addr - g_game_base < g_game_size) {
        vt_rva = (uint32_t)(vt_addr - g_game_base);
    }
    uint32_t caller_rva = 0;
    if (g_game_base && caller_addr >= g_game_base && caller_addr - g_game_base < g_game_size) {
        caller_rva = (uint32_t)(caller_addr - g_game_base);
    }

    int in_sub = tid_in_subtitle();
    int strict_sub = (g_cfg.filter.mode == FILTER_MODE_DIALOGUE &&
                      g_cfg.filter.allow_vtable_count == 0 &&
                      g_cfg.filter.allow_bank_count == 0 &&
                      __atomic_load_n(&g_sub_hook_active, __ATOMIC_ACQUIRE));

    const char *reason = NULL;
    int do_translate = 0;
    const char *log_tag = "SKIP";

    if (strict_sub) {
        if (in_sub) {
            if (g_cfg.filter.deny_vtable_count > 0 &&
                u32_in_list_local(vt_rva, g_cfg.filter.deny_vtables, g_cfg.filter.deny_vtable_count)) {
                do_translate = 0;
                reason = "deny_vtable";
                log_tag = "SKIP";
            } else if (g_cfg.filter.deny_bank_count > 0 &&
                       u32_in_list_local(bank_idx, g_cfg.filter.deny_banks, g_cfg.filter.deny_bank_count)) {
                do_translate = 0;
                reason = "deny_bank";
                log_tag = "SKIP";
            } else {
                do_translate = 1;
                reason = "subtitle_fn";
                log_tag = "SUB";
            }
        } else {
            do_translate = 0;
            reason = "not_subtitle";
            log_tag = "SKIP";
        }
    } else if (in_sub && g_cfg.filter.mode == FILTER_MODE_DIALOGUE) {
        if (g_cfg.filter.deny_vtable_count > 0 &&
            u32_in_list_local(vt_rva, g_cfg.filter.deny_vtables, g_cfg.filter.deny_vtable_count)) {
            do_translate = 0;
            reason = "deny_vtable";
            log_tag = "SKIP";
        } else if (g_cfg.filter.deny_bank_count > 0 &&
                   u32_in_list_local(bank_idx, g_cfg.filter.deny_banks, g_cfg.filter.deny_bank_count)) {
            do_translate = 0;
            reason = "deny_bank";
            log_tag = "SKIP";
        } else {
            do_translate = 1;
            reason = "subtitle_fn";
            log_tag = "SUB";
        }
    } else {
        do_translate = should_translate_dialogue(orig_str, key_hash, bank_idx, vt_rva, caller_rva, &g_cfg.filter, &reason);
        log_tag = do_translate ? "TR" : "SKIP";
    }

    if (do_translate) {
        *str_slot = translated;
    }

    if (g_cfg.debug_log) {
        uint64_t sig = 0xcbf29ce484222325ULL;
        sig = hash_u64(sig, ((uint64_t)bank_idx << 32) | (uint64_t)key_hash);
        sig = hash_u64(sig, ((uint64_t)caller_rva << 2) | (uint64_t)(in_sub ? 2u : 0u) | (uint64_t)(do_translate ? 1u : 0u));
        if (seen_mark_once(g_seen_text, SEEN_KEYS_CAP, sig)) {
            if (in_sub) {
                uint32_t n = __atomic_fetch_add(&g_log_sub_count, 1, __ATOMIC_RELAXED);
                if (n < 60) {
                    log_text_sample(log_tag, key_hash, bank_idx, vt_rva, caller_rva, reason, orig_str);
                }
            } else if (do_translate) {
                uint32_t n = __atomic_fetch_add(&g_log_translated_count, 1, __ATOMIC_RELAXED);
                if (n < 60) {
                    log_text_sample(log_tag, key_hash, bank_idx, vt_rva, caller_rva, reason, orig_str);
                }
            } else {
                uint32_t n = __atomic_fetch_add(&g_log_skipped_count, 1, __ATOMIC_RELAXED);
                if (n < 60) {
                    log_text_sample(log_tag, key_hash, bank_idx, vt_rva, caller_rva, reason, orig_str);
                }
            }
        }
    }
    return ok;
}

static void maybe_patch_vtable(void *entry) {
    if (!entry) return;
    void **vtable = *(void ***)entry;
    if (!vtable) return;

    /* Fast path without lock */
    if (find_orig_get_string(vtable) != NULL) return;

    /* Validate vtable resides within game image */
    uintptr_t vt_addr = (uintptr_t)vtable;
    if (!g_game_base || vt_addr < g_game_base || vt_addr - g_game_base + 16u > g_game_size) {
        return;
    }

    EnterCriticalSection(&g_vt_cs);
    if (find_orig_get_string(vtable) == NULL) {
        uint32_t idx = g_vt_count;
        if (idx < MAX_VTABLES) {
            void *orig_fn = vtable[1]; /* MSVC x64 ABI: vtable[1] (+0x8) = GetString */
            if (orig_fn && orig_fn != (void *)hook_GetString) {
                g_vt_records[idx].vtable = vtable;
                g_vt_records[idx].orig = (get_string_fn)orig_fn;
                __sync_synchronize();
                __atomic_store_n(&g_vt_count, idx + 1u, __ATOMIC_RELEASE);

                DWORD old_prot = 0;
                if (VirtualProtect(&vtable[1], sizeof(void *), PAGE_READWRITE, &old_prot)) {
                    vtable[1] = (void *)hook_GetString;
                    DWORD dummy = 0;
                    VirtualProtect(&vtable[1], sizeof(void *), old_prot, &dummy);
                    uint32_t vt_rva = (uint32_t)(vt_addr - g_game_base);
                    log_kv_hex("patched TextEntry vtable[1] at RVA ", vt_rva);
                } else {
                    log_kv_hex("VirtualProtect failed for vtable at ", vt_addr);
                }
            }
        }
    }
    LeaveCriticalSection(&g_vt_cs);
}

static void *hook_FindTextEntry(uint64_t *inout_bank_handle, uint32_t key_hash,
                                uint8_t skip_override, void *out_info) {
    void *entry = g_orig_find_text_entry(inout_bank_handle, key_hash, skip_override, out_info);
    if (entry && __atomic_load_n(&g_ready, __ATOMIC_ACQUIRE)) {
        uint32_t bank_idx = 0;
        if (inout_bank_handle) {
            bank_idx = (uint32_t)(*inout_bank_handle >> 32);
        }
        entry_map_put((uintptr_t)entry, key_hash, bank_idx);
        maybe_patch_vtable(entry);
    }
    return entry;
}

static int url_is_font(const char *url) {
    if (!url) return 0;
    return ps_str_contains_ci(url, "gfxfontlib") ||
           ps_str_contains_ci(url, "font_lib");
}

static int safe_is_gfx_font_movie(const void *ptr, uint32_t len) {
    if (!ptr || len < 0x40000u) return 0;
    uint8_t hdr[4];
    if (!rpm_read((uintptr_t)ptr, hdr, 4)) return 0;
    if (hdr[0] != 'G' || hdr[1] != 'F' || hdr[2] != 'X') return 0;
    return gfx_is_font_movie((const uint8_t *)ptr, len);
}

static const char *ui_str_text(uintptr_t raw) {
    uintptr_t blk = raw & ~(uintptr_t)3;
    return blk ? (const char *)(blk + 12) : NULL;
}

static int parse_memory_url(const char *url, uintptr_t *out_ptr, uint32_t *out_len, const char **out_tag) {
    if (!url || ps_strnicmp(url, "memory:$", 8) != 0) return 0;
    const char *p = url + 8;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;

    uintptr_t mem_ptr = 0;
    int hex_digits = 0;
    while (*p != '\0' && *p != ',') {
        char c = *p++;
        uint32_t d = 0;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return 0;
        mem_ptr = (mem_ptr << 4) | d;
        hex_digits++;
    }
    if (hex_digits == 0 || *p != ',') return 0;
    p++;

    uint64_t mem_len = 0;
    int dec_digits = 0;
    while (*p >= '0' && *p <= '9') {
        mem_len = mem_len * 10u + (uint64_t)(*p - '0');
        if (mem_len > 0xffffffffULL) return 0;
        p++;
        dec_digits++;
    }
    if (dec_digits == 0) return 0;

    const char *tag = NULL;
    const char *colon = p;
    while (*colon != '\0' && *colon != ':') colon++;
    if (*colon == ':' && colon[1] != '\0') {
        tag = colon + 1;
    }

    *out_ptr = mem_ptr;
    *out_len = (uint32_t)mem_len;
    *out_tag = tag;
    return 1;
}

static const uint8_t *select_font_for_url(const char *url, uint32_t orig_size, uint32_t *out_size) {
    (void)orig_size;
    if (url && g_pack.font_count > 1) {
        for (uint32_t i = 0; i < g_pack.font_count; i++) {
            const font_section_t *fs = &g_pack.fonts[i];
            if (fs->name[0] != '\0' && ps_str_contains_ci(url, fs->name)) {
                *out_size = fs->size;
                return fs->data;
            }
        }
    }
    if (g_pack.primary_font && g_pack.primary_font_size > 0) {
        *out_size = g_pack.primary_font_size;
        return g_pack.primary_font;
    }
    return NULL;
}

static int is_our_font_ptr(const void *ptr) {
    if (!ptr) return 0;
    if (g_pack.primary_font && ptr == g_pack.primary_font) return 1;
    if (g_merged_font && ptr == g_merged_font) return 1;
    return 0;
}

static void dump_orig_font_if_debug(const uint8_t *data, uint32_t size) {
    if (!g_cfg.debug_log || !data || size == 0 || g_dll_dir[0] == 0) return;
    WCHAR path[MAX_CONFIG_PATH];
    size_t i = 0;
    while (g_dll_dir[i] != 0 && i < MAX_CONFIG_PATH - 32u) {
        path[i] = g_dll_dir[i];
        i++;
    }
    const char *fname = "orig_gfxfontlib_efigs.gfx";
    for (size_t j = 0; fname[j] != '\0' && i + 1u < MAX_CONFIG_PATH; j++) {
        path[i++] = (WCHAR)(uint8_t)fname[j];
    }
    path[i] = 0;

    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ,
                           NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, data, size, &written, NULL);
    CloseHandle(h);
    log_kv_dec("dumped orig_gfxfontlib_efigs.gfx bytes=", written);
}

static const uint8_t *select_font_with_merge(const void *orig_ptr, uint32_t orig_size,
                                             const char *url, uint32_t *out_size) {
    uint32_t fa_sz = 0;
    const uint8_t *fa_data = select_font_for_url(url, orig_size, &fa_sz);
    if (!fa_data || fa_sz == 0) return NULL;

    /* Try once to merge Persian glyphs into the game's original English GFX
     * so all UI fonts, metrics, advances, and kerning remain 100% original. */
    if (orig_ptr && orig_size >= 16u && !is_our_font_ptr(orig_ptr)) {
        EnterCriticalSection(&g_merge_cs);
        if (!g_merge_attempted) {
            g_merge_attempted = 1;
            uint8_t hdr[4];
            if (rpm_read((uintptr_t)orig_ptr, hdr, 4)) {
                size_t cap = (size_t)orig_size + (size_t)fa_sz + 0x100000u;
                uint8_t *out_buf = (uint8_t *)VirtualAlloc(NULL, cap,
                                                           MEM_COMMIT | MEM_RESERVE,
                                                           PAGE_READWRITE);
                if (out_buf) {
                    size_t merged_sz = 0;
                    gfx_merge_stats_t st;
                    int rc = gfx_merge_persian_fonts((const uint8_t *)orig_ptr, orig_size,
                                                     fa_data, fa_sz,
                                                     out_buf, cap, &merged_sz, &st);
                    if (rc == 0 && merged_sz > 0) {
                        g_merged_font = out_buf;
                        g_merged_font_size = (uint32_t)merged_sz;
                        char msg[256];
                        size_t pos = 0;
                        msg[0] = '\0';
                        str_append(msg, sizeof(msg), &pos, "font merge OK: orig_fonts=");
                        str_append_dec(msg, sizeof(msg), &pos, st.orig_fonts);
                        str_append(msg, sizeof(msg), &pos, " matched=");
                        str_append_dec(msg, sizeof(msg), &pos, st.matched_fonts);
                        str_append(msg, sizeof(msg), &pos, " modified=");
                        str_append_dec(msg, sizeof(msg), &pos, st.modified_fonts);
                        str_append(msg, sizeof(msg), &pos, " added_glyphs=");
                        str_append_dec(msg, sizeof(msg), &pos, st.added_glyphs_total);
                        str_append(msg, sizeof(msg), &pos, " skipped_align=");
                        str_append_dec(msg, sizeof(msg), &pos, st.skipped_align_zones);
                        str_append(msg, sizeof(msg), &pos, " bytes=");
                        str_append_dec(msg, sizeof(msg), &pos, merged_sz);
                        log_write(msg);
                    } else {
                        VirtualFree(out_buf, 0, MEM_RELEASE);
                        char msg[320];
                        size_t pos = 0;
                        msg[0] = '\0';
                        str_append(msg, sizeof(msg), &pos, "font merge FAILED rc=-");
                        str_append_dec(msg, sizeof(msg), &pos, (uint32_t)(rc < 0 ? -rc : rc));
                        str_append(msg, sizeof(msg), &pos, " orig_magic=");
                        str_append_char(msg, sizeof(msg), &pos, (st.orig_magic[0] >= 32 && st.orig_magic[0] < 127) ? (char)st.orig_magic[0] : '?');
                        str_append_char(msg, sizeof(msg), &pos, (st.orig_magic[1] >= 32 && st.orig_magic[1] < 127) ? (char)st.orig_magic[1] : '?');
                        str_append_char(msg, sizeof(msg), &pos, (st.orig_magic[2] >= 32 && st.orig_magic[2] < 127) ? (char)st.orig_magic[2] : '?');
                        str_append(msg, sizeof(msg), &pos, " orig_tags=");
                        str_append_dec(msg, sizeof(msg), &pos, st.orig_tags);
                        str_append(msg, sizeof(msg), &pos, " non_font3=");
                        str_append_dec(msg, sizeof(msg), &pos, st.non_font3_font_tags);
                        str_append(msg, sizeof(msg), &pos, " ids=[");
                        for (uint32_t k = 0; k < st.orig_tag_id_count; k++) {
                            if (k > 0) str_append_char(msg, sizeof(msg), &pos, ',');
                            str_append_dec(msg, sizeof(msg), &pos, st.orig_tag_ids[k]);
                        }
                        str_append_char(msg, sizeof(msg), &pos, ']');
                        log_write(msg);
                        dump_orig_font_if_debug((const uint8_t *)orig_ptr, orig_size);
                    }
                } else {
                    log_write("font merge FAILED: VirtualAlloc failed");
                }
            }
        }
        LeaveCriticalSection(&g_merge_cs);
    }

    if (g_merged_font && g_merged_font_size > 0) {
        *out_size = g_merged_font_size;
        return g_merged_font;
    }

    *out_size = fa_sz;
    return fa_data;
}

static uint8_t hook_LoadMovieBuffer(const char *url, void **out_buf, uint32_t *out_size) {
    if (__atomic_load_n(&g_ready, __ATOMIC_ACQUIRE) && g_cfg.swap_font &&
        url && out_buf && out_size && g_pack.primary_font) {
        if (url_is_font(url)) {
            uint32_t fsz = 0;
            const uint8_t *fdata = select_font_for_url(url, 0, &fsz);
            if (fdata && fsz > 0) {
                *out_buf = (void *)fdata;
                *out_size = fsz;
                log_kv_str("font swap (URL match): ", url);
                return 0; /* non-owning buffer */
            }
        }
    }

    uint8_t ret = g_orig_load_movie_buffer(url, out_buf, out_size);

    if (__atomic_load_n(&g_ready, __ATOMIC_ACQUIRE) && out_buf && out_size) {
        const uint8_t *data = (const uint8_t *)(*out_buf);
        uint32_t sz = *out_size;
        int is_gfx = (data && sz >= 8u && data[1] == 'F' && data[2] == 'X' &&
                      (data[0] == 'G' || data[0] == 'C'));
        if (is_gfx && g_cfg.debug_log) {
            uint32_t n = __atomic_fetch_add(&g_log_gfx_count, 1, __ATOMIC_RELAXED);
            if (n < 32) {
                log_kv_str("GFX load: ", url ? url : "(null)");
                log_kv_dec("  GFX size=", sz);
            }
        }

        /* Only swap post-call when orig returned 0 (non-owning) so we never leak a heap buffer */
        if (ret == 0 && g_cfg.swap_font && is_gfx && g_pack.primary_font) {
            int match = 0;
            if (url && ps_str_contains_ci(url, "gfxfontlib")) match = 1;
            else if (is_known_font_size(sz)) match = 1;
            else if (gfx_is_font_movie(data, sz)) match = 1;

            if (match) {
                uint32_t fsz = 0;
                const uint8_t *fdata = select_font_for_url(url, sz, &fsz);
                if (fdata && fsz > 0) {
                    *out_buf = (void *)fdata;
                    *out_size = fsz;
                    log_kv_str("font swap (memory match): ", url ? url : "(null)");
                    return 0;
                }
            }
        }
    }

    return ret;
}

static void hook_FormatMemoryUrl(char *out_buf, uint32_t cap, const void *ptr,
                                 uint32_t len, uint8_t flag, const char *name) {
    if (__atomic_load_n(&g_ready, __ATOMIC_ACQUIRE)) {
        if (g_cfg.debug_log) {
            uint64_t sig = 0xcbf29ce484222325ULL;
            sig = hash_str_u64(sig, name);
            sig = hash_u64(sig, len);
            if (seen_mark_once(g_seen_memurl, SEEN_URLS_CAP, sig)) {
                uint32_t n = __atomic_fetch_add(&g_log_memurl_count, 1, __ATOMIC_RELAXED);
                if (n < 48) {
                    char msg[320];
                    size_t pos = 0;
                    msg[0] = '\0';
                    str_append(msg, sizeof(msg), &pos, "FormatMemoryUrl name=");
                    str_append(msg, sizeof(msg), &pos, name ? name : "(null)");
                    str_append(msg, sizeof(msg), &pos, " len=");
                    str_append_dec(msg, sizeof(msg), &pos, len);
                    log_write(msg);
                }
            }
        }

        if (g_cfg.swap_font && g_pack.primary_font && !is_our_font_ptr(ptr)) {
            int match = 0;
            if (url_is_font(name)) match = 1;
            else if (is_known_font_size(len)) match = 1;
            else if (safe_is_gfx_font_movie(ptr, len)) match = 1;

            if (match) {
                uint32_t fsz = 0;
                const uint8_t *fdata = select_font_with_merge(ptr, len, name, &fsz);
                if (fdata && fsz > 0) {
                    ptr = fdata;
                    len = fsz;
                    log_kv_str("font swap (FormatMemoryUrl): ", name ? name : "(null)");
                }
            }
        }
    }

    g_orig_format_memory_url(out_buf, cap, ptr, len, flag, name);
}

static void hook_BuildURL(void *this_ptr, uintptr_t *out_ui_str, const sf_location_t *loc) {
    g_orig_build_url(this_ptr, out_ui_str, loc);

    if (!__atomic_load_n(&g_ready, __ATOMIC_ACQUIRE)) return;

    const char *loc_name = loc ? ui_str_text(loc->name_ui_str) : NULL;
    const char *out_text = out_ui_str ? ui_str_text(*out_ui_str) : NULL;

    if (g_cfg.debug_log) {
        uint64_t sig = 0xcbf29ce484222325ULL;
        sig = hash_str_u64(sig, loc_name);
        sig = hash_u64(sig, 0xffu);
        sig = hash_str_u64(sig, out_text);
        if (seen_mark_once(g_seen_buildurl, SEEN_URLS_CAP, sig)) {
            uint32_t n = __atomic_fetch_add(&g_log_buildurl_count, 1, __ATOMIC_RELAXED);
            if (n < 48) {
                char msg[440];
                size_t pos = 0;
                msg[0] = '\0';
                str_append(msg, sizeof(msg), &pos, "BuildURL loc=");
                str_append(msg, sizeof(msg), &pos, loc_name ? loc_name : "(null)");
                str_append(msg, sizeof(msg), &pos, " out=");
                str_append(msg, sizeof(msg), &pos, out_text ? out_text : "(null)");
                log_write(msg);
            }
        }
    }

    if (!g_cfg.swap_font || !g_pack.primary_font || !out_ui_str) return;

    uintptr_t mem_ptr = 0;
    uint32_t mem_len = 0;
    const char *parsed_tag = NULL;
    int is_mem_url = parse_memory_url(out_text, &mem_ptr, &mem_len, &parsed_tag);
    if (is_mem_url && is_our_font_ptr((const void *)mem_ptr)) {
        return; /* Already swapped */
    }

    int match = 0;
    if (url_is_font(loc_name) || url_is_font(out_text)) {
        match = 1;
    } else if (is_mem_url && mem_ptr != 0) {
        if (is_known_font_size(mem_len) || safe_is_gfx_font_movie((const void *)mem_ptr, mem_len)) {
            match = 1;
        }
    }

    if (!match) return;

    const char *tag = parsed_tag ? parsed_tag :
                      ((loc_name && loc_name[0] != '\0') ? loc_name : "gfxfontlib_efigs.gfx");
    uint32_t fsz = 0;
    const uint8_t *fdata = select_font_with_merge(is_mem_url ? (const void *)mem_ptr : NULL,
                                                  mem_len, tag, &fsz);
    if (!fdata || fsz == 0) return;

    if (is_mem_url && mem_ptr == (uintptr_t)fdata) {
        return; /* Already swapped to selected font */
    }

    char new_url[256];
    size_t pos = 0;
    new_url[0] = '\0';
    str_append(new_url, sizeof(new_url), &pos, "memory:$");
    str_append_hex(new_url, sizeof(new_url), &pos, (uintptr_t)fdata);
    str_append_char(new_url, sizeof(new_url), &pos, ',');
    str_append_dec(new_url, sizeof(new_url), &pos, fsz);
    str_append(new_url, sizeof(new_url), &pos, ",0:");
    str_append(new_url, sizeof(new_url), &pos, tag);

    ui_string_assign_fn assign = (ui_string_assign_fn)(g_game_base + UI_STRING_ASSIGN_RVA);
    assign(out_ui_str, new_url);
    log_kv_str("font swap (BuildURL): ", new_url);
}

static void write_abs_jmp(uint8_t *dst, uintptr_t target) {
    dst[0] = 0xff;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    ps_memcpy(dst + 6, &target, 8);
}

static int install_detour_n(uintptr_t target, const uint8_t *expected, size_t stolen_len,
                            uintptr_t hook_fn, void **out_trampoline) {
    if (!expected || !out_trampoline || stolen_len < 14u || stolen_len > 32u) {
        return -5;
    }

    uint8_t current[32];
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)target, current, stolen_len, &got) ||
        got != stolen_len) {
        return -1;
    }
    if (ps_memcmp(current, expected, stolen_len) != 0) {
        return -2;
    }

    uint8_t *tramp = (uint8_t *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE,
                                             PAGE_EXECUTE_READWRITE);
    if (!tramp) return -3;

    ps_memcpy(tramp, expected, stolen_len);
    write_abs_jmp(tramp + stolen_len, target + stolen_len);

    DWORD old_prot = 0;
    if (!VirtualProtect((LPVOID)target, stolen_len, PAGE_EXECUTE_READWRITE, &old_prot)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return -4;
    }

    uint8_t patch[32];
    write_abs_jmp(patch, hook_fn);
    for (size_t i = 14u; i < stolen_len; i++) {
        patch[i] = 0x90;
    }
    ps_memcpy((void *)target, patch, stolen_len);

    DWORD dummy = 0;
    VirtualProtect((LPVOID)target, stolen_len, old_prot, &dummy);

    *out_trampoline = tramp;
    return 0;
}

static int rpm_read(uintptr_t addr, void *buf, size_t n) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (LPCVOID)addr, buf, n, &got) && got == n;
}

static uintptr_t find_game_image(uint32_t *out_size) {
    uintptr_t own = (uintptr_t)GetModuleHandleW(NULL);
    uintptr_t addr = 0x10000u;
    MEMORY_BASIC_INFORMATION mbi;

    while (addr < 0x7fffffff0000ULL &&
           VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) != 0) {
        uintptr_t base = (uintptr_t)mbi.BaseAddress;
        size_t rsz = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && base == (uintptr_t)mbi.AllocationBase &&
            base != own && rsz >= 0x1000u) {
            uint8_t mz[2];
            if (rpm_read(base, mz, 2) && mz[0] == 'M' && mz[1] == 'Z') {
                uint32_t e_lfanew = 0;
                if (rpm_read(base + 0x3cu, &e_lfanew, 4) && e_lfanew >= 0x40u && e_lfanew < 0x1000u) {
                    uint8_t pe_hdr[0x60];
                    if (rpm_read(base + e_lfanew, pe_hdr, sizeof(pe_hdr)) &&
                        pe_hdr[0] == 'P' && pe_hdr[1] == 'E' && pe_hdr[2] == 0 && pe_hdr[3] == 0) {
                        uint32_t size_of_image = 0;
                        ps_memcpy(&size_of_image, pe_hdr + 24 + 56, 4);
                        if (size_of_image >= GAME_MIN_SIZE_OF_IMAGE) {
                            uint8_t p1[sizeof(FIND_TEXT_ENTRY_PROLOGUE)];
                            uint8_t p2[sizeof(BUILD_URL_PROLOGUE)];
                            if (rpm_read(base + FIND_TEXT_ENTRY_RVA, p1, sizeof(p1)) &&
                                ps_memcmp(p1, FIND_TEXT_ENTRY_PROLOGUE, sizeof(p1)) == 0 &&
                                rpm_read(base + BUILD_URL_RVA, p2, sizeof(p2)) &&
                                ps_memcmp(p2, BUILD_URL_PROLOGUE, sizeof(p2)) == 0) {
                                *out_size = size_of_image;
                                return base;
                            }
                        }
                    }
                }
            }
        }
        uintptr_t next = base + (rsz >= 0x1000u ? rsz : 0x1000u);
        if (next <= addr) break;
        addr = next;
    }
    return 0;
}

static uint8_t *read_entire_file(const WCHAR *path, size_t *out_size) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;

    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0 || fsz.QuadPart > 0x20000000LL) {
        CloseHandle(h);
        return NULL;
    }

    size_t total = (size_t)fsz.QuadPart;
    uint8_t *buf = (uint8_t *)VirtualAlloc(NULL, total, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        CloseHandle(h);
        return NULL;
    }

    size_t offset = 0;
    while (offset < total) {
        DWORD chunk = (total - offset > 0x01000000u) ? 0x01000000u : (DWORD)(total - offset);
        DWORD got = 0;
        if (!ReadFile(h, buf + offset, chunk, &got, NULL) || got == 0) {
            VirtualFree(buf, 0, MEM_RELEASE);
            CloseHandle(h);
            return NULL;
        }
        offset += got;
    }

    CloseHandle(h);
    *out_size = total;
    return buf;
}

static void *win_valloc(size_t size) {
    if (size == 0) return NULL;
    return VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
}

static void win_vfree(void *ptr) {
    if (ptr) VirtualFree(ptr, 0, MEM_RELEASE);
}

static int load_pack_file(const WCHAR *path) {
    size_t fsz = 0;
    uint8_t *file_buf = read_entire_file(path, &fsz);
    if (!file_buf) {
        log_write("failed to read pack file");
        return -1;
    }

    if (fsz >= 22u && file_buf[0] == 'P' && file_buf[1] == 'K') {
        int zrc = zip_load_persian_pack(file_buf, fsz, &g_pack, win_valloc, win_vfree);
        VirtualFree(file_buf, 0, MEM_RELEASE);
        if (zrc == 0) {
            log_write("loaded persian_subtitles.zip");
            return 0;
        }
        log_kv_dec("ZIP pack load failed rc=-", (uint64_t)(zrc < 0 ? -zrc : zrc));
        return zrc;
    }

    if (fsz >= 8u && file_buf[0] == 'T' && file_buf[1] == 'R' && file_buf[2] == 'P' && file_buf[3] == '1') {
        if (trp1_parse(file_buf, fsz, &g_pack) == 0) {
            g_pack.owned_buf = file_buf;
            g_pack.owned_size = fsz;
            return 0;
        }
        VirtualFree(file_buf, 0, MEM_RELEASE);
        log_write("invalid TRP1 pack");
        return -2;
    }

    if (fsz >= 64u && file_buf[0] == 0x7f && file_buf[1] == 'E' && file_buf[2] == 'L' && file_buf[3] == 'F') {
        uint64_t pack_off = 0, pack_sz = 0, pack_addr = 0;
        if (elf64_find_section(file_buf, fsz, ".arabic_pack", &pack_off, &pack_sz, &pack_addr) != 0) {
            VirtualFree(file_buf, 0, MEM_RELEASE);
            log_write("ELF missing .arabic_pack section");
            return -3;
        }

        uint8_t kt_a[44], kt_b[44], kt_p[44];
        int used_fallback = elf64_find_key_tables(file_buf, fsz, kt_a, kt_b, kt_p);
        log_write(used_fallback ? "using built-in v1.1.0 key tables" : "loaded key tables from ELF .symtab");

        uint8_t key[32], nonce[12];
        tr_key_get_from_tables(kt_a, kt_b, kt_p, key, nonce);

        uint8_t *pack_buf = (uint8_t *)VirtualAlloc(NULL, (size_t)pack_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!pack_buf) {
            VirtualFree(file_buf, 0, MEM_RELEASE);
            log_write("VirtualAlloc failed for decrypted pack");
            return -4;
        }
        ps_memcpy(pack_buf, file_buf + pack_off, (size_t)pack_sz);
        VirtualFree(file_buf, 0, MEM_RELEASE);

        chacha20_xor(key, nonce, pack_buf, (size_t)pack_sz, 0);
        ps_memset(key, 0, sizeof(key));
        ps_memset(nonce, 0, sizeof(nonce));

        if (trp1_parse(pack_buf, (size_t)pack_sz, &g_pack) != 0) {
            VirtualFree(pack_buf, 0, MEM_RELEASE);
            log_write("decrypted .arabic_pack failed TRP1 validation");
            return -5;
        }
        g_pack.owned_buf = pack_buf;
        g_pack.owned_size = (size_t)pack_sz;
        return 0;
    }

    VirtualFree(file_buf, 0, MEM_RELEASE);
    log_write("unrecognized pack format (expected ZIP, TRP1, or ELF64)");
    return -6;
}

static void get_dll_dir(HMODULE mod, WCHAR out_dir[MAX_CONFIG_PATH]) {
    out_dir[0] = 0;
    DWORD len = GetModuleFileNameW(mod, out_dir, MAX_CONFIG_PATH - 1);
    if (len == 0 || len >= MAX_CONFIG_PATH) return;
    DWORD last_slash = 0;
    for (DWORD i = 0; i < len; i++) {
        if (out_dir[i] == '\\' || out_dir[i] == '/') last_slash = i + 1;
    }
    out_dir[last_slash] = 0;
}

static uint32_t __stdcall worker_thread(LPVOID param) {
    (void)param;

    get_dll_dir(g_self_module, g_dll_dir);
    config_load_from_dll_dir(g_dll_dir, &g_cfg);
    log_init(g_dll_dir, g_cfg.debug_log);

    log_write("persian_subtitles.dll started");
    log_write(g_cfg.filter.mode == FILTER_MODE_DIALOGUE ? "mode=dialogue" : "mode=all");
    log_kv_dec("swap_font=", (uint64_t)g_cfg.swap_font);

    WCHAR pack_path[MAX_CONFIG_PATH];
    if (!config_resolve_pack_path(g_dll_dir, &g_cfg, pack_path)) {
        log_write("no pack file found; plugin idle");
        return 0;
    }
    log_kv_wstr("pack_path=", pack_path);

    if (load_pack_file(pack_path) != 0) {
        log_write("pack load failed; plugin idle");
        return 0;
    }
    log_kv_dec("dict entries=", g_pack.entry_count);
    log_kv_dec("font sections=", g_pack.font_count);
    if (g_pack.primary_font) {
        log_kv_str("primary font=", g_pack.primary_font_name);
        log_kv_dec("primary font bytes=", g_pack.primary_font_size);
    }

    g_entry_map = (entry_slot_t *)VirtualAlloc(NULL, (size_t)ENTRY_MAP_CAP * sizeof(entry_slot_t),
                                               MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_entry_map) {
        log_write("failed to allocate entry map");
        return 0;
    }

    log_write("scanning for game_scarlett_master.exe...");
    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < 1800000ULL) {
        uint32_t img_size = 0;
        uintptr_t base = find_game_image(&img_size);
        if (base != 0) {
            g_game_base = base;
            g_game_size = img_size;
            log_kv_hex("found game image base=", base);
            log_kv_hex("found game SizeOfImage=", img_size);

            int r1 = install_detour_n(base + FIND_TEXT_ENTRY_RVA,
                                      FIND_TEXT_ENTRY_PROLOGUE,
                                      sizeof(FIND_TEXT_ENTRY_PROLOGUE),
                                      (uintptr_t)hook_FindTextEntry,
                                      (void **)&g_orig_find_text_entry);
            int r2 = install_detour_n(base + LOAD_MOVIE_BUFFER_RVA,
                                      LOAD_MOVIE_BUFFER_PROLOGUE,
                                      sizeof(LOAD_MOVIE_BUFFER_PROLOGUE),
                                      (uintptr_t)hook_LoadMovieBuffer,
                                      (void **)&g_orig_load_movie_buffer);
            int r3 = install_detour_n(base + FORMAT_MEMORY_URL_RVA,
                                      FORMAT_MEMORY_URL_PROLOGUE,
                                      sizeof(FORMAT_MEMORY_URL_PROLOGUE),
                                      (uintptr_t)hook_FormatMemoryUrl,
                                      (void **)&g_orig_format_memory_url);
            int r4 = install_detour_n(base + BUILD_URL_RVA,
                                      BUILD_URL_PROLOGUE,
                                      sizeof(BUILD_URL_PROLOGUE),
                                      (uintptr_t)hook_BuildURL,
                                      (void **)&g_orig_build_url);
            int r5 = install_detour_n(base + BUILD_SUBTITLE_TEXT_RVA,
                                      BUILD_SUBTITLE_TEXT_PROLOGUE,
                                      sizeof(BUILD_SUBTITLE_TEXT_PROLOGUE),
                                      (uintptr_t)hook_BuildSubtitleText,
                                      (void **)&g_orig_build_subtitle_text);
            log_kv_dec("hook FindTextEntry rc=", (uint64_t)(r1 == 0 ? 0 : (uint32_t)-r1));
            log_kv_dec("hook LoadMovieBuffer rc=", (uint64_t)(r2 == 0 ? 0 : (uint32_t)-r2));
            log_kv_dec("hook FormatMemoryUrl rc=", (uint64_t)(r3 == 0 ? 0 : (uint32_t)-r3));
            log_kv_dec("hook BuildURL rc=", (uint64_t)(r4 == 0 ? 0 : (uint32_t)-r4));
            log_kv_dec("hook BuildSubtitleText rc=", (uint64_t)(r5 == 0 ? 0 : (uint32_t)-r5));
            if (r5 == 0) {
                __atomic_store_n(&g_sub_hook_active, 1, __ATOMIC_RELEASE);
            }
            if (r1 == 0) {
                __atomic_store_n(&g_ready, 1, __ATOMIC_RELEASE);
                if (r2 == 0 && r3 == 0 && r4 == 0 && r5 == 0) {
                    log_write("all hooks active and ready");
                } else {
                    log_write("FindTextEntry active (one or more secondary hooks failed)");
                }
            }
            return 0;
        }
        Sleep(10);
    }

    log_write("timed out waiting for game image");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self_module = hinst;
        InitializeCriticalSection(&g_vt_cs);
        InitializeCriticalSection(&g_merge_cs);
        HANDLE th = CreateThread(NULL, 0, worker_thread, NULL, 0, NULL);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        log_close();
    }
    return TRUE;
}
