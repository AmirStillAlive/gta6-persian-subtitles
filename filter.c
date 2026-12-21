#include "filter.h"
#include "win_minimal.h"

/* Known return-address RVAs (immediately after `call [reg+8]`) for TextEntry::GetString */
#define CALLER_GETTEXT_RVA_MIN 0x0375d2b0u
#define CALLER_GETTEXT_RVA_MAX 0x0375d2c0u
#define CALLER_TEXTOBJ_RVA_MIN 0x00c3f490u
#define CALLER_TEXTOBJ_RVA_MAX 0x00c3f4a5u

static int u32_in_list(uint32_t val, const uint32_t *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (list[i] == val) return 1;
    }
    return 0;
}

static int is_ascii_upper(char c) { return c >= 'A' && c <= 'Z'; }
static int is_ascii_lower(char c) { return c >= 'a' && c <= 'z'; }
static int is_ascii_alpha(char c) { return is_ascii_upper(c) || is_ascii_lower(c); }
static int is_ascii_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static int has_forbidden_token(const char *s) {
    static const char *const tokens[] = {
        "~INPUT_",
        "~PAD_",
        "~BLIP_",
        "~HC_",
        "~HUD_",
        "~b~Tip:",
        "~b~Hint:",
        "~a~",
        "~1~",
        "~2~",
        "%s",
        "%d",
        "%i",
        "%u",
        "%f"
    };
    for (size_t i = 0; i < sizeof(tokens) / sizeof(tokens[0]); i++) {
        if (ps_str_contains_ci(s, tokens[i])) {
            return 1;
        }
    }
    return 0;
}

static int is_word_sep(char c) {
    return is_ascii_space(c) || c == '/' || c == '\\' || c == '|';
}

/* Strip short RAGE inline style tags like ~z~, ~s~, ~w~, ~y~, ~r~, ~b~, ~g~, ~n~ when scanning. */
static const char *skip_rage_tag(const char *p) {
    if (*p != '~') return p;
    const char *q = p + 1;
    int len = 0;
    while (*q != '\0' && *q != '~' && len < 6) {
        q++;
        len++;
    }
    if (*q == '~' && len > 0 && len <= 4) {
        return q + 1;
    }
    return p;
}

static int is_sentence_punct(char c) {
    return c == '.' || c == '!' || c == '?';
}

static int is_clause_punct(char c) {
    return c == '.' || c == '!' || c == '?' || c == ',' || c == ';';
}

int should_translate_dialogue(const char *orig_str,
                              uint32_t key_hash,
                              uint32_t bank_idx,
                              uint32_t vtable_rva,
                              uint32_t caller_rva,
                              const filter_config_t *cfg,
                              const char **reason) {
    (void)key_hash;
    if (!orig_str || orig_str[0] == '\0') {
        if (reason) *reason = "empty";
        return 0;
    }
    if (!cfg) {
        if (reason) *reason = "nocfg";
        return 1;
    }

    /* Deny lists apply in all modes */
    if (cfg->deny_vtable_count > 0 && u32_in_list(vtable_rva, cfg->deny_vtables, cfg->deny_vtable_count)) {
        if (reason) *reason = "deny_vtable";
        return 0;
    }
    if (cfg->deny_bank_count > 0 && u32_in_list(bank_idx, cfg->deny_banks, cfg->deny_bank_count)) {
        if (reason) *reason = "deny_bank";
        return 0;
    }

    /* Caller filter */
    if (cfg->allow_caller == CALLER_FILTER_GETTEXT) {
        if (!(caller_rva >= CALLER_GETTEXT_RVA_MIN && caller_rva <= CALLER_GETTEXT_RVA_MAX)) {
            if (reason) *reason = "caller_not_gettext";
            return 0;
        }
    } else if (cfg->allow_caller == CALLER_FILTER_TEXTOBJ) {
        if (!(caller_rva >= CALLER_TEXTOBJ_RVA_MIN && caller_rva <= CALLER_TEXTOBJ_RVA_MAX)) {
            if (reason) *reason = "caller_not_textobj";
            return 0;
        }
    }

    if (cfg->mode == FILTER_MODE_ALL) {
        if (reason) *reason = "mode_all";
        return 1;
    }

    /* Explicit allow lists */
    int has_allow_list = (cfg->allow_vtable_count > 0 || cfg->allow_bank_count > 0);
    if (has_allow_list) {
        int v_ok = (cfg->allow_vtable_count == 0) ||
                   u32_in_list(vtable_rva, cfg->allow_vtables, cfg->allow_vtable_count);
        int b_ok = (cfg->allow_bank_count == 0) ||
                   u32_in_list(bank_idx, cfg->allow_banks, cfg->allow_bank_count);
        if (!v_ok) {
            if (reason) *reason = "not_in_allow_vtable";
            return 0;
        }
        if (!b_ok) {
            if (reason) *reason = "not_in_allow_bank";
            return 0;
        }
        if (has_forbidden_token(orig_str)) {
            if (reason) *reason = "token";
            return 0;
        }
        if (reason) *reason = "allow_list";
        return 1;
    }

    /* Built-in heuristic dialogue-only filter */
    if (has_forbidden_token(orig_str)) {
        if (reason) *reason = "token";
        return 0;
    }

    int has_lower = 0;
    int has_sentence_punct = 0;
    int has_clause_punct = 0;
    int has_em_dash = 0;
    int has_colon_speaker = 0;
    int word_count = 0;
    int title_case_words = 0;
    int alpha_words = 0;

    int in_word = 0;
    int word_started_upper = 0;
    int word_has_alpha = 0;
    char prev_char = 0;

    const char *p = orig_str;
    while (*p != '\0') {
        /* Skip RAGE tags like ~z~, ~s~, ~w~ */
        if (*p == '~') {
            const char *after = skip_rage_tag(p);
            if (after != p) {
                /* Treat tag boundary like separator only if it's ~n~ */
                if ((after - p) == 3 && (p[1] == 'n' || p[1] == 'N') && p[2] == '~') {
                    if (in_word) {
                        word_count++;
                        if (word_has_alpha) {
                            alpha_words++;
                            if (word_started_upper) title_case_words++;
                        }
                        in_word = 0;
                        word_has_alpha = 0;
                        word_started_upper = 0;
                    }
                }
                p = after;
                continue;
            }
        }

        uint8_t ub = (uint8_t)*p;
        /* UTF-8 em dash E2 80 94 or en dash E2 80 93 */
        if (ub == 0xe2 && (uint8_t)p[1] == 0x80 &&
            ((uint8_t)p[2] == 0x94 || (uint8_t)p[2] == 0x93)) {
            has_em_dash = 1;
            p += 3;
            continue;
        }
        if (*p == '-' && prev_char == '-') {
            has_em_dash = 1;
        }
        if (*p == ':' && p[1] == ' ' &&
            (word_count + (in_word ? 1 : 0)) <= 2 &&
            (alpha_words + (in_word && word_has_alpha ? 1 : 0)) >= 1) {
            /* Only treat as a speaker prefix if there is lowercase prose after ": " */
            const char *after = p + 2;
            while (*after != '\0') {
                if (*after == '~') {
                    const char *sk = skip_rage_tag(after);
                    if (sk != after) { after = sk; continue; }
                }
                if (is_ascii_lower(*after)) {
                    has_colon_speaker = 1;
                    break;
                }
                after++;
            }
        }

        if (is_ascii_lower(*p)) has_lower = 1;
        if (is_sentence_punct(*p)) has_sentence_punct = 1;
        if (is_clause_punct(*p)) has_clause_punct = 1;

        if (is_word_sep(*p)) {
            if (in_word) {
                word_count++;
                if (word_has_alpha) {
                    alpha_words++;
                    if (word_started_upper) title_case_words++;
                }
                in_word = 0;
                word_has_alpha = 0;
                word_started_upper = 0;
            }
        } else {
            if (!in_word) {
                in_word = 1;
                word_has_alpha = 0;
                word_started_upper = 0;
            }
            if (!word_has_alpha && is_ascii_alpha(*p)) {
                word_has_alpha = 1;
                word_started_upper = is_ascii_upper(*p);
            }
        }
        prev_char = *p;
        p++;
    }

    if (in_word) {
        word_count++;
        if (word_has_alpha) {
            alpha_words++;
            if (word_started_upper) title_case_words++;
        }
    }

    if (!has_lower) {
        if (reason) *reason = "no_lower";
        return 0;
    }

    if (word_count <= 1 && !has_sentence_punct) {
        if (reason) *reason = "single_word";
        return 0;
    }

    int all_title_case = (alpha_words > 0 && title_case_words == alpha_words);
    if (word_count >= 2 && word_count <= 4 && all_title_case && !has_clause_punct && !has_colon_speaker) {
        if (reason) *reason = "title_case_label";
        return 0;
    }

    if (has_clause_punct || has_em_dash || has_colon_speaker || (word_count >= 4 && !all_title_case)) {
        if (reason) *reason = "dialogue";
        return 1;
    }

    if (reason) *reason = "short_ui";
    return 0;
}
