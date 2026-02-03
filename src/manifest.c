#include <cc/neolux/pseudomano/packer/manifest.h>
#include <cc/neolux/pseudomano/packer/util.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define MANIFEST_BASENAME "MANIFEST"

typedef struct {
    char path[PATH_MAX];
    off_t size;
} FileEntry;

typedef struct {
    FileEntry *items;
    size_t count;
    size_t cap;
} FileList;

static void filelist_push(FileList *list, const char *path, off_t size) {
    if (list->count + 1 > list->cap) {
        size_t new_cap = list->cap ? list->cap * 2 : 16;
        FileEntry *new_items = realloc(list->items, new_cap * sizeof(FileEntry));
        if (!new_items) die("realloc");
        list->items = new_items;
        list->cap = new_cap;
    }
    if (safe_strcpy(list->items[list->count].path, PATH_MAX, path) != 0) {
        die("manifest path too long");
    }
    list->items[list->count].size = size;
    list->count++;
}

static int cmp_file_entry(const void *a, const void *b) {
    const FileEntry *fa = (const FileEntry *)a;
    const FileEntry *fb = (const FileEntry *)b;
    return strcmp(fa->path, fb->path);
}

static void walk_files(const char *root, const char *rel, FileList *out) {
    char full[PATH_MAX];
    if (rel && rel[0]) {
        if (path_join2(full, sizeof(full), root, rel) != 0) return;
    } else {
        if (safe_strcpy(full, sizeof(full), root) != 0) return;
    }

    DIR *d = opendir(full);
    if (!d) return;

    struct dirent *ent;
    while ((ent = readdir(d))) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (strcmp(ent->d_name, MANIFEST_BASENAME) == 0) continue;

        char sub_rel[PATH_MAX];
        if (rel && rel[0]) {
            if (path_join2(sub_rel, sizeof(sub_rel), rel, ent->d_name) != 0) continue;
        } else {
            if (safe_strcpy(sub_rel, sizeof(sub_rel), ent->d_name) != 0) continue;
        }

        char sub_full[PATH_MAX];
        if (path_join2(sub_full, sizeof(sub_full), root, sub_rel) != 0) continue;

        struct stat st;
        if (stat(sub_full, &st) != 0) continue;

        if (S_ISDIR(st.st_mode)) {
            walk_files(root, sub_rel, out);
        } else if (S_ISREG(st.st_mode)) {
            filelist_push(out, sub_rel, st.st_size);
        }
    }

    closedir(d);
}

void write_manifest(const char *temp_dir, const Config *cfg) {
    char manifest_path[PATH_MAX];
    if (path_join2(manifest_path, sizeof(manifest_path), temp_dir, MANIFEST_BASENAME) != 0) die("manifest path too long");

    FileList list = {0};
    walk_files(temp_dir, "", &list);
    qsort(list.items, list.count, sizeof(FileEntry), cmp_file_entry);

    FILE *mf = fopen(manifest_path, "w");
    if (!mf) die("fopen manifest out");

    time_t now = time(NULL);
    char tbuf[64];
    strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", localtime(&now));

    fprintf(mf, "# Atarashi Package Manifest\n");
    fprintf(mf, "# Generated: %s\n", tbuf);
    fprintf(mf, "# Package: %s\n", cfg->output_name);
        fprintf(mf, "# Compression: %s (level=%d)\n", cfg->comp_format, cfg->comp_level);
    fprintf(mf, "\nFILES:\n");

    off_t total_size = 0;
    for (size_t i = 0; i < list.count; ++i) {
        char hr[32];
        human_readable(list.items[i].size, hr, sizeof(hr));
            fprintf(mf, "  - %s (%s, %lld bytes)\n", list.items[i].path, hr, (long long)list.items[i].size);
        total_size += list.items[i].size;
    }

    char hr_total[32];
    human_readable(total_size, hr_total, sizeof(hr_total));

    fprintf(mf, "\nSTATISTICS:\n");
    fprintf(mf, "  Total files: %zu\n", list.count);
    fprintf(mf, "  Total size (uncompressed): %s (%lld bytes)\n", hr_total, (long long)total_size);

    fclose(mf);
    free(list.items);
}
