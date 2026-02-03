#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <sys/types.h>

void die(const char *msg);
void trim(char *s);
bool starts_with(const char *s, const char *prefix);
void human_readable(off_t bytes, char *out, size_t out_len);
void ensure_parent_dirs(const char *path);
int copy_file(const char *src, const char *dst);
void remove_dir_recursive(const char *path);

int portable_mkdir(const char *path);
char *portable_realpath(const char *path, char *resolved_path);
char *portable_mkdtemp(char *template);
int get_nprocs_count(void);

// Safe helpers to avoid format-truncation warnings
int safe_strcpy(char *dst, size_t dst_size, const char *src);
int path_join2(char *dst, size_t dst_size, const char *a, const char *b);
int path_join3(char *dst, size_t dst_size, const char *a, const char *b, const char *c);
int replace_ext(const char *path, const char *new_ext, char *dst, size_t dst_size);
