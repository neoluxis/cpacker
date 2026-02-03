#pragma once

#include <stddef.h>
#include <sys/types.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} StrList;

typedef struct {
    char output_name[PATH_MAX];
    char comp_format[32];
    int comp_level;
    StrList patterns;
} Config;

void config_init(Config *cfg);
void config_free(Config *cfg);
void parse_manifest(const char *path, Config *cfg);
