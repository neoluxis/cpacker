// Enable POSIX prototypes (lstat, etc.).
#include <cc/neolux/pseudomano/packer/util.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <dirent.h>
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <io.h>
#define lstat(path, buf) stat((path), (buf))
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

void die(const char *msg) {
    perror(msg);
    exit(EXIT_FAILURE);
}

void trim(char *s) {
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    char *end = s + strlen(s);
    while (end > start && isspace((unsigned char)*(end - 1))) end--;
    size_t len = (size_t)(end - start);
    memmove(s, start, len);
    s[len] = '\0';
}

bool starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

void human_readable(off_t bytes, char *out, size_t out_len) {
    if (bytes < 1024) {
        snprintf(out, out_len, "%lld B", (long long)bytes);
    } else if (bytes < 1048576) {
        snprintf(out, out_len, "%.2f KB", (double)bytes / 1024.0);
    } else if (bytes < 1073741824) {
        snprintf(out, out_len, "%.2f MB", (double)bytes / 1048576.0);
    } else {
        snprintf(out, out_len, "%.2f GB", (double)bytes / 1073741824.0);
    }
}

void ensure_parent_dirs(const char *path) {
    char tmp[PATH_MAX];
    strncpy(tmp, path, PATH_MAX - 1);
    tmp[PATH_MAX - 1] = '\0';
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (portable_mkdir(tmp) != 0 && errno != EEXIST) die("mkdir");
            *p = '/';
        }
    }
}

int copy_file(const char *src, const char *dst) {
    ensure_parent_dirs(dst);
    int in_fd = open(src, O_RDONLY);
    if (in_fd < 0) return -1;
    int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) { close(in_fd); return -1; }

    char buf[8192];
    ssize_t n;
    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        ssize_t w = write(out_fd, buf, (size_t)n);
        if (w != n) { close(in_fd); close(out_fd); return -1; }
    }

    close(in_fd);
    close(out_fd);
    return n < 0 ? -1 : 0;
}

void remove_dir_recursive(const char *path) {
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d))) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char full[PATH_MAX];
        if (path_join2(full, sizeof(full), path, ent->d_name) != 0) { continue; }
        struct stat st;
        if (lstat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            remove_dir_recursive(full);
        } else {
            unlink(full);
        }
    }
    closedir(d);
    rmdir(path);
}

int portable_mkdir(const char *path) {
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0755);
#endif
}

char *portable_realpath(const char *path, char *resolved_path) {
#ifdef _WIN32
    return _fullpath(resolved_path, path, PATH_MAX);
#else
    return realpath(path, resolved_path);
#endif
}

#ifdef _WIN32
static int rand_hex_char(void) {
    static const char alphabet[] = "0123456789abcdef";
    return alphabet[rand() % 16];
}
#endif

char *portable_mkdtemp(char *template) {
#ifdef _WIN32
    char *x = strstr(template, "XXXXXX");
    if (!x) return NULL;
    for (int attempt = 0; attempt < 64; ++attempt) {
        for (int i = 0; i < 6; ++i) x[i] = (char)rand_hex_char();
        if (portable_mkdir(template) == 0) return template;
        if (errno == EEXIST) continue;
    }
    return NULL;
#else
    return mkdtemp(template);
#endif
}

int get_nprocs_count(void) {
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int n = (int)si.dwNumberOfProcessors;
    return n > 0 ? n : 2;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n <= 0) n = 2;
    return (int)n;
#endif
}

int safe_strcpy(char *dst, size_t dst_size, const char *src) {
    if (!dst || !src || dst_size == 0) { errno = EINVAL; return -1; }
    size_t n = strlen(src);
    if (n >= dst_size) { errno = ENAMETOOLONG; return -1; }
    memcpy(dst, src, n + 1);
    return 0;
}

int path_join2(char *dst, size_t dst_size, const char *a, const char *b) {
    if (!dst || !a || !b || dst_size == 0) { errno = EINVAL; return -1; }
    size_t need = strlen(a) + 1 + strlen(b) + 1; // a + '/' + b + NUL
    if (need > dst_size) { errno = ENAMETOOLONG; return -1; }
    snprintf(dst, dst_size, "%s/%s", a, b);
    return 0;
}

int path_join3(char *dst, size_t dst_size, const char *a, const char *b, const char *c) {
    if (!dst || !a || !b || !c || dst_size == 0) { errno = EINVAL; return -1; }
    size_t need = strlen(a) + 1 + strlen(b) + 1 + strlen(c) + 1; // a + '/' + b + '/' + c + NUL
    if (need > dst_size) { errno = ENAMETOOLONG; return -1; }
    snprintf(dst, dst_size, "%s/%s/%s", a, b, c);
    return 0;
}

int replace_ext(const char *path, const char *new_ext, char *dst, size_t dst_size) {
    if (!path || !new_ext || !dst || dst_size == 0) { errno = EINVAL; return -1; }
    const char *dot = strrchr(path, '.');
    size_t base_len = dot ? (size_t)(dot - path) : strlen(path);
    size_t need = base_len + strlen(new_ext) + 1;
    if (need > dst_size) { errno = ENAMETOOLONG; return -1; }
    memcpy(dst, path, base_len);
    strcpy(dst + base_len, new_ext);
    return 0;
}
