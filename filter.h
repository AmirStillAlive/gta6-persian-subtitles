#ifndef FILTER_H
#define FILTER_H

#include <stdint.h>

#define FILTER_MODE_DIALOGUE 0
#define FILTER_MODE_ALL      1

#define CALLER_FILTER_BOTH    0
#define CALLER_FILTER_GETTEXT 1
#define CALLER_FILTER_TEXTOBJ 2

#define MAX_FILTER_LIST 64

typedef struct {
    int mode;
    int allow_caller;

    uint32_t allow_vtables[MAX_FILTER_LIST];
    uint32_t allow_vtable_count;

    uint32_t deny_vtables[MAX_FILTER_LIST];
    uint32_t deny_vtable_count;

    uint32_t allow_banks[MAX_FILTER_LIST];
    uint32_t allow_bank_count;

    uint32_t deny_banks[MAX_FILTER_LIST];
    uint32_t deny_bank_count;
} filter_config_t;

/* Returns 1 to translate, 0 to keep original English. If reason != NULL, sets short static tag. */
int should_translate_dialogue(const char *orig_str,
                              uint32_t key_hash,
                              uint32_t bank_idx,
                              uint32_t vtable_rva,
                              uint32_t caller_rva,
                              const filter_config_t *cfg,
                              const char **reason);

#endif /* FILTER_H */
