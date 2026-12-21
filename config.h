#ifndef CONFIG_H
#define CONFIG_H

#include "win_minimal.h"
#include "filter.h"

#define MAX_CONFIG_PATH 512

typedef struct {
    filter_config_t filter;
    WCHAR pack_path[MAX_CONFIG_PATH];
    int swap_font;
    int debug_log;
} mod_config_t;

void config_init_defaults(mod_config_t *cfg);
void config_load_from_dll_dir(const WCHAR *dll_dir, mod_config_t *cfg);
int  config_resolve_pack_path(const WCHAR *dll_dir, const mod_config_t *cfg, WCHAR out_path[MAX_CONFIG_PATH]);

#endif /* CONFIG_H */
