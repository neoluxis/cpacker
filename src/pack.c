#include <cc/neolux/pseudomano/packer/pack.h>
#include <cc/neolux/pseudomano/packer/util.h>

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifndef _WIN32
#include <glob.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#else
#include <direct.h>
#include <windows.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    char md_path[PATH_MAX];
    char pdf_path[PATH_MAX];
    char status[64];
    bool done;
    bool success;
} PDFTask;

typedef struct {
    PDFTask *tasks;
    int count;
    int current;
#ifndef _WIN32
    pthread_mutex_t mutex;
#endif
} PDFQueue;

#ifdef _WIN32
typedef struct {
    char **paths;
    size_t count;
    size_t capacity;
} WinGlob;

static void win_glob_init(WinGlob *g) {
    g->paths = NULL;
    g->count = 0;
    g->capacity = 0;
}

static void win_glob_push(WinGlob *g, const char *path) {
    if (g->count >= g->capacity) {
        size_t new_cap = (g->capacity == 0) ? 8 : (g->capacity * 2);
        char **new_paths = realloc(g->paths, new_cap * sizeof(char *));
        if (!new_paths) die("realloc win_glob");
        g->paths = new_paths;
        g->capacity = new_cap;
    }
    g->paths[g->count] = strdup(path);
    if (!g->paths[g->count]) die("strdup win_glob");
    g->count++;
}

static void win_glob_free(WinGlob *g) {
    for (size_t i = 0; i < g->count; ++i) {
        free(g->paths[i]);
    }
    free(g->paths);
    g->paths = NULL;
    g->count = 0;
    g->capacity = 0;
}

static int win_glob(const char *pattern, WinGlob *result) {
    win_glob_init(result);
    
    // Convert forward slashes to backslashes for Windows API
    char win_pattern[PATH_MAX];
    if (safe_strcpy(win_pattern, sizeof(win_pattern), pattern) != 0) return -1;
    for (char *p = win_pattern; *p; ++p) {
        if (*p == '/') *p = '\\';
    }
    
    WIN32_FIND_DATAA find_data;
    HANDLE h_find = FindFirstFileA(win_pattern, &find_data);
    
    if (h_find == INVALID_HANDLE_VALUE) {
        return -1; // no match
    }
    
    // Extract directory from pattern (use original Unix-style path)
    char dir[PATH_MAX];
    const char *last_slash = strrchr(pattern, '/');
    const char *last_backslash = strrchr(pattern, '\\');
    const char *sep = (last_slash > last_backslash) ? last_slash : last_backslash;
    
    if (sep) {
        size_t dir_len = sep - pattern;
        if (dir_len >= PATH_MAX) dir_len = PATH_MAX - 1;
        memcpy(dir, pattern, dir_len);
        dir[dir_len] = '\0';
    } else {
        dir[0] = '.';
        dir[1] = '\0';
    }
    
    do {
        if (strcmp(find_data.cFileName, ".") == 0 || strcmp(find_data.cFileName, "..") == 0) {
            continue;
        }
        
        char full_path[PATH_MAX];
        if (path_join2(full_path, sizeof(full_path), dir, find_data.cFileName) == 0) {
            win_glob_push(result, full_path);
        }
    } while (FindNextFileA(h_find, &find_data));
    
    FindClose(h_find);
    return result->count > 0 ? 0 : -1;
}
#endif

static void collect_md_files(const char *dir, const char *base, PDFTask **tasks, int *count, int *capacity) {
    DIR *d = opendir(dir);
    if (!d) return;
    
    struct dirent *ent;
    while ((ent = readdir(d))) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        
        char full_path[PATH_MAX];
        if (path_join2(full_path, sizeof(full_path), dir, ent->d_name) != 0) continue;
        
        struct stat st;
        if (stat(full_path, &st) != 0) continue;
        
        if (S_ISDIR(st.st_mode)) {
            collect_md_files(full_path, base, tasks, count, capacity);
        } else if (S_ISREG(st.st_mode)) {
            size_t len = strlen(ent->d_name);
            if (len > 3 && strcmp(ent->d_name + len - 3, ".md") == 0) {
                if (*count >= *capacity) {
                    *capacity = (*capacity == 0) ? 8 : (*capacity * 2);
                    *tasks = realloc(*tasks, *capacity * sizeof(PDFTask));
                    if (!*tasks) die("realloc");
                }
                
                PDFTask *task = &(*tasks)[*count];
                if (safe_strcpy(task->md_path, PATH_MAX, full_path) != 0) { continue; }
                if (replace_ext(full_path, ".pdf", task->pdf_path, PATH_MAX) != 0) { continue; }
                snprintf(task->status, sizeof(task->status), "[ ] %s", ent->d_name);
                task->done = false;
                task->success = false;
                (*count)++;
            }
        }
    }
    closedir(d);
}

int process_patterns(const Config *cfg, const char *temp_dir) {
    int copied = 0;
    for (size_t i = 0; i < cfg->patterns.count; ++i) {
        const char *pattern = cfg->patterns.items[i];
#ifdef _WIN32
        WinGlob g;
        int ret = win_glob(pattern, &g);
        
        if (ret != 0 || g.count == 0) {
            fprintf(stderr, "  FAIL %s (no match)\n", pattern);
            win_glob_free(&g);
            continue;
        }

        for (size_t j = 0; j < g.count; ++j) {
            const char *src = g.paths[j];
            struct stat st;
            if (stat(src, &st) != 0) {
                fprintf(stderr, "    FAIL %s (stat failed)\n", src);
                continue;
            }
            if (!S_ISREG(st.st_mode)) {
                continue;
            }

            char dst[PATH_MAX];
            if (path_join2(dst, sizeof(dst), temp_dir, src) != 0) {
                fprintf(stderr, "    FAIL %s (destination path too long)\n", src);
                continue;
            }
            if (copy_file(src, dst) == 0) {
                printf("    OK %s\n", src);
                copied++;
            } else {
                fprintf(stderr, "    FAIL %s (copy failed)\n", src);
            }
        }
        win_glob_free(&g);
#else
        glob_t g = {0};
        int ret = glob(pattern, 0, NULL, &g);
        if (ret == GLOB_NOMATCH) {
            fprintf(stderr, "  FAIL %s (no match)\n", pattern);
            globfree(&g);
            continue;
        } else if (ret != 0) {
            fprintf(stderr, "  FAIL %s (glob error)\n", pattern);
            globfree(&g);
            continue;
        }

        for (size_t j = 0; j < g.gl_pathc; ++j) {
            const char *src = g.gl_pathv[j];
            struct stat st;
            if (stat(src, &st) != 0) {
                fprintf(stderr, "    FAIL %s (stat failed)\n", src);
                continue;
            }
            if (!S_ISREG(st.st_mode)) {
                continue;
            }

            char dst[PATH_MAX];
            if (path_join2(dst, sizeof(dst), temp_dir, src) != 0) {
                fprintf(stderr, "    FAIL %s (destination path too long)\n", src);
                continue;
            }
            if (copy_file(src, dst) == 0) {
                printf("    OK %s\n", src);
                copied++;
            } else {
                fprintf(stderr, "    FAIL %s (copy failed)\n", src);
            }
        }
        globfree(&g);
#endif
    }
    return copied;
}

#ifndef _WIN32

static void *pdf_worker(void *arg) {
    PDFQueue *queue = (PDFQueue *)arg;
    
    while (1) {
        pthread_mutex_lock(&queue->mutex);
        if (queue->current >= queue->count) {
            pthread_mutex_unlock(&queue->mutex);
            break;
        }
        int idx = queue->current++;
        pthread_mutex_unlock(&queue->mutex);
        
        PDFTask *task = &queue->tasks[idx];
        const char *bn = strrchr(task->md_path, '/') ? strrchr(task->md_path, '/') + 1 : task->md_path;
        snprintf(task->status, sizeof(task->status), "[~] %.50s", bn);
        
        pid_t pid = fork();
        if (pid == 0) {
            int fd = open("/dev/null", O_WRONLY);
            if (fd >= 0) {
                dup2(fd, STDOUT_FILENO);
                dup2(fd, STDERR_FILENO);
                close(fd);
            }
            execlp("pandoc", "pandoc", task->md_path, "-o", task->pdf_path,
                   "--pdf-engine=xelatex",
                   "-V", "mainfont=LXGW WenKai Mono",
                   "-V", "monofont=LXGW WenKai Mono",
                   "-V", "CJKmainfont=LXGW WenKai Mono",
                   (char *)NULL);
            _exit(1);
        } else if (pid > 0) {
            int status;
            waitpid(pid, &status, 0);
            task->success = (WIFEXITED(status) && WEXITSTATUS(status) == 0);
            
            if (task->success) {
                const char *pdf_name = strrchr(task->pdf_path, '/') ? strrchr(task->pdf_path, '/') + 1 : task->pdf_path;
                const char *md_bn = strrchr(task->md_path, '/') ? strrchr(task->md_path, '/') + 1 : task->md_path;
                snprintf(task->status, sizeof(task->status), "[OK] %.30s -> %.20s", md_bn, pdf_name);
            } else {
                const char *md_bn = strrchr(task->md_path, '/') ? strrchr(task->md_path, '/') + 1 : task->md_path;
                snprintf(task->status, sizeof(task->status), "[FAIL] %.40s (failed)", md_bn);
            }
        } else {
                const char *md_bn = strrchr(task->md_path, '/') ? strrchr(task->md_path, '/') + 1 : task->md_path;
                snprintf(task->status, sizeof(task->status), "[FAIL] %.40s (fork failed)", md_bn);
            task->success = false;
        }
        task->done = true;
    }
    return NULL;
}

int convert_md_to_pdf(const char *temp_dir, int workers) {
    PDFTask *tasks = NULL;
    int count = 0;
    int capacity = 0;
    
    collect_md_files(temp_dir, temp_dir, &tasks, &count, &capacity);
    
    if (count == 0) {
        return 0;
    }
    
    if (access("pandoc", X_OK) != 0 && system("which pandoc > /dev/null 2>&1") != 0) {
        fprintf(stderr, "Pandoc not found; skipping PDF generation\n");
        free(tasks);
        return -1;
    }
    
    printf("Generating PDFs in parallel (workers=%d)...\n", workers);
    
    for (int i = 0; i < count; i++) {
        printf("%s\n", tasks[i].status);
    }
    
    PDFQueue queue = {
        .tasks = tasks,
        .count = count,
        .current = 0
    };
    pthread_mutex_init(&queue.mutex, NULL);
    
    pthread_t *threads = malloc(workers * sizeof(pthread_t));
    for (int i = 0; i < workers; i++) {
        pthread_create(&threads[i], NULL, pdf_worker, &queue);
    }
    
    bool all_done = false;
    struct timespec ts = {0, 100000000};
    while (!all_done) {
        nanosleep(&ts, NULL);
        
        for (int i = 0; i < count; i++) {
            printf("\033[A");
        }
        
        all_done = true;
        for (int i = 0; i < count; i++) {
            printf("\033[K%s\n", tasks[i].status);
            if (!tasks[i].done) all_done = false;
        }
    }
    
    for (int i = 0; i < workers; i++) {
        pthread_join(threads[i], NULL);
    }
    
    pthread_mutex_destroy(&queue.mutex);
    free(threads);
    
    int success_count = 0;
    for (int i = 0; i < count; i++) {
        if (tasks[i].success) success_count++;
    }
    
    free(tasks);
    printf("\n");
    return success_count;
}

int run_zip(const char *temp_dir, const char *output_path, int level) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (chdir(temp_dir) != 0) _exit(1);
        char level_opt[16];
        snprintf(level_opt, sizeof(level_opt), "-%d", level);
        execlp("zip", "zip", "-r", level_opt, "-q", output_path, ".", (char *)NULL);
        _exit(1);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

#else

static int windows_has_pandoc(void) {
    int rc = system("where pandoc >nul 2>&1");
    return rc == 0;
}

static int windows_has_zip(void) {
    int rc = system("where zip >nul 2>&1");
    return rc == 0;
}

static int windows_has_tar(void) {
    int rc = system("where tar >nul 2>&1");
    return rc == 0;
}

static int windows_has_python(void) {
    int rc = system("where python >nul 2>&1");
    if (rc == 0) return 1;
    rc = system("where py >nul 2>&1");
    return rc == 0;
}

static int windows_pandoc_convert(const char *md, const char *pdf) {
    char cmd[PATH_MAX * 2];
    int n = snprintf(cmd, sizeof(cmd),
        "pandoc \"%s\" -o \"%s\" --pdf-engine=xelatex -V mainfont=\"LXGW WenKai Mono\" -V monofont=\"LXGW WenKai Mono\" -V CJKmainfont=\"LXGW WenKai Mono\"",
        md, pdf);
    if (n < 0 || (size_t)n >= sizeof(cmd)) return -1;
    return system(cmd);
}

static int windows_has_powershell(void) {
    int rc = system("powershell -NoProfile -Command \"$PSVersionTable.PSVersion\" >nul 2>&1");
    return rc == 0;
}

int convert_md_to_pdf(const char *temp_dir, int workers) {
    (void)workers;
    PDFTask *tasks = NULL;
    int count = 0, capacity = 0;
    collect_md_files(temp_dir, temp_dir, &tasks, &count, &capacity);

    if (count == 0) return 0;

    if (!windows_has_pandoc()) {
        fprintf(stderr, "Pandoc not found; packaging raw Markdown\n");
        free(tasks);
        return 0;
    }

    printf("Generating PDFs sequentially (Windows)...\n");
    int success = 0;
    for (int i = 0; i < count; ++i) {
        if (windows_pandoc_convert(tasks[i].md_path, tasks[i].pdf_path) == 0) {
            success++;
        }
    }
    free(tasks);
    return success;
}

int run_zip(const char *temp_dir, const char *output_path, int level) {
    char level_opt[16];
    snprintf(level_opt, sizeof(level_opt), "-%d", level);
    
    // Save current directory
    char old_dir[PATH_MAX];
    if (_getcwd(old_dir, sizeof(old_dir)) == NULL) return -1;
    
    // Change to temp directory
    if (_chdir(temp_dir) != 0) return -1;
    
    // Try zip command (works on Windows when zip.exe is installed)
    char cmd[PATH_MAX * 4];
    int result = -1;

    if (windows_has_zip()) {
        int nz = snprintf(cmd, sizeof(cmd), "zip -r %s -q \"%s\" .", level_opt, output_path);
        if (nz >= 0 && (size_t)nz < sizeof(cmd)) {
            if (system(cmd) == 0) {
                result = 0;
                goto done;
            }
        }
    }

    if (windows_has_powershell()) {
        int n = snprintf(cmd, sizeof(cmd),
            "powershell -NoProfile -Command \"Compress-Archive -Path * -DestinationPath '%s' -Force\"",
            output_path);
        if (n >= 0 && (size_t)n < sizeof(cmd)) {
            if (system(cmd) == 0) {
                result = 0;
                goto done;
            }
        }
    }

    if (windows_has_tar()) {
        int nt = snprintf(cmd, sizeof(cmd), "tar -a -c -f \"%s\" *", output_path);
        if (nt >= 0 && (size_t)nt < sizeof(cmd)) {
            if (system(cmd) == 0) {
                result = 0;
                goto done;
            }
        }
    }

    if (windows_has_python()) {
        int np = snprintf(cmd, sizeof(cmd),
            "python -c \"import pathlib,zipfile,sys;out=r'%s';root=pathlib.Path('.'); z=zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED);\n"
            "[z.write(str(p), str(p)) for p in root.rglob('*') if p.is_file()]; z.close()\"",
            output_path);
        if (np >= 0 && (size_t)np < sizeof(cmd)) {
            if (system(cmd) == 0) {
                result = 0;
                goto done;
            }
        }
    }

done:
    _chdir(old_dir);
    return result;
}

#endif
