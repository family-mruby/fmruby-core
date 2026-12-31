#pragma once
// The parts of components/fmrb_toml that hid_device_config.c uses, on tomlc99
// itself. The file is the one test_config_path names.
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "toml.h"

extern const char *test_config_path;

static inline toml_table_t *fmrb_toml_load_file_found(const char *path, char *errbuf, int size, bool *found)
{
    (void)path;
    FILE *f = fopen(test_config_path, "r");
    *found = f != NULL;
    if (!f) return NULL;
    toml_table_t *t = toml_parse_file(f, errbuf, size);
    fclose(f);
    return t;
}

static inline int64_t fmrb_toml_get_int(const toml_table_t *t, const char *key, int64_t def)
{
    toml_datum_t d = toml_int_in(t, key);
    return d.ok ? d.u.i : def;
}

static inline bool fmrb_toml_get_bool(const toml_table_t *t, const char *key, bool def)
{
    toml_datum_t d = toml_bool_in(t, key);
    return d.ok ? d.u.b : def;
}

static inline const char *fmrb_toml_get_string(const toml_table_t *t, const char *key, const char *def)
{
    toml_datum_t d = toml_string_in(t, key);
    return d.ok ? d.u.s : def;
}

static inline void fmrb_toml_xfree(void *p)
{
    free(p);
}
