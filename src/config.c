#include <cc/neolux/pseudomano/packer/config.h>
#include <cc/neolux/pseudomano/packer/util.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define DEFAULT_OUTPUT "novia.zip"
#define DEFAULT_COMP_FORMAT "zip"
#define DEFAULT_COMP_LEVEL 9

static void strlist_push(StrList *list, const char *value) {
    if (list->count + 1 > list->cap) {
        size_t new_cap = list->cap ? list->cap * 2 : 8;
        char **new_items = realloc(list->items, new_cap * sizeof(char *));
        if (!new_items) die("realloc");
        list->items = new_items;
        list->cap = new_cap;
    }
    list->items[list->count] = strdup(value);
    if (!list->items[list->count]) die("strdup");
    list->count++;
}

void config_init(Config *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    safe_strcpy(cfg->output_name, sizeof(cfg->output_name), DEFAULT_OUTPUT);
    safe_strcpy(cfg->comp_format, sizeof(cfg->comp_format), DEFAULT_COMP_FORMAT);
    cfg->comp_level = DEFAULT_COMP_LEVEL;
}

void config_free(Config *cfg) {
    for (size_t i = 0; i < cfg->patterns.count; ++i) free(cfg->patterns.items[i]);
    free(cfg->patterns.items);
}

void parse_manifest(const char *path, Config *cfg) {
    FILE *f = fopen(path, "r");
    if (!f) die("fopen manifest");

    bool in_section = false;
    bool expect_artifact = false;
    bool in_compress = false;

    char line[PATH_MAX];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        // 移除注释（# 及之后的内容）
        char *comment = strchr(line, '#');
        if (comment) *comment = '\0';
        trim(line);
        if (line[0] == '\0') continue;

        if (starts_with(line, "artifect:")) {
            expect_artifact = true;
            in_section = false;
            in_compress = false;
            continue;
        }

        if (starts_with(line, "compress:")) {
            in_compress = true;
            in_section = false;
            expect_artifact = false;
            continue;
        }

        if (starts_with(line, "in:")) {
            in_section = true;
            in_compress = false;
            expect_artifact = false;
            continue;
        }

        if (expect_artifact && starts_with(line, "-")) {
            const char *p = line;
            while (*p && (*p == '-' || isspace((unsigned char)*p))) p++;
            if (*p) safe_strcpy(cfg->output_name, sizeof(cfg->output_name), p);
            expect_artifact = false;
            continue;
        }

        if (in_compress) {
            if (starts_with(line, "format:")) {
                const char *p = strchr(line, ':');
                if (p) {
                    p++;
                    while (isspace((unsigned char)*p)) p++;
                    if (*p) safe_strcpy(cfg->comp_format, sizeof(cfg->comp_format), p);
                }
            } else if (starts_with(line, "level:")) {
                const char *p = strchr(line, ':');
                if (p) {
                    cfg->comp_level = atoi(p + 1);
                    if (cfg->comp_level <= 0) cfg->comp_level = DEFAULT_COMP_LEVEL;
                    if (cfg->comp_level > 9) cfg->comp_level = 9;
                }
            } else if (!starts_with(line, "-")) {
                in_compress = false;
            }
            continue;
        }

        if (in_section) {
            if (!starts_with(line, "-")) {
                in_section = false;
                continue;
            }
            const char *p = line;
            while (*p && (*p == '-' || isspace((unsigned char)*p))) p++;
            if (*p) strlist_push(&cfg->patterns, p);
        }
    }

    fclose(f);
}
