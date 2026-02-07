// main orchestrates the pack flow using modular components.
// High-level entrypoint orchestrating manifest parse -> collect -> manifest -> zip -> summary.
#include <cc/neolux/pseudomano/packer/config.h>
#include <cc/neolux/pseudomano/packer/manifest.h>
#include <cc/neolux/pseudomano/packer/pack.h>
#include <cc/neolux/pseudomano/packer/summary.h>
#include <cc/neolux/pseudomano/packer/util.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

// Find manifest file and chdir to its directory.
// manifest_arg: user-provided manifest path (optional)
// base_dir: output buffer for absolute dir
// manifest_filename: output buffer for filename
// return 0 on success, -1 on failure
static int find_and_chdir_manifest(const char *manifest_arg, char *base_dir, char *manifest_filename) {
    struct stat st;
    
    if (manifest_arg) {
        const char *last_slash = strrchr(manifest_arg, '/');
        if (last_slash) {
            if (safe_strcpy(manifest_filename, PATH_MAX, last_slash + 1) != 0) die("manifest filename too long");
        } else {
            if (safe_strcpy(manifest_filename, PATH_MAX, manifest_arg) != 0) die("manifest filename too long");
        }
        
        char manifest_dir[PATH_MAX];
        if (safe_strcpy(manifest_dir, PATH_MAX, manifest_arg) != 0) die("manifest_dir too long");
        
        char *dir_last_slash = strrchr(manifest_dir, '/');
        if (dir_last_slash) {
            *dir_last_slash = '\0';
            if (!portable_realpath(manifest_dir, base_dir)) {
                die("realpath base_dir");
            }
        } else {
            if (!portable_realpath(".", base_dir)) {
                die("realpath base_dir");
            }
        }
        if (chdir(base_dir) != 0) {
            die("chdir base_dir");
        }
    } else {
        if (safe_strcpy(manifest_filename, PATH_MAX, "manifest.txt") != 0) die("manifest filename too long");
        
        if (stat("manifest.txt", &st) == 0) {
            if (!portable_realpath(".", base_dir)) {
                die("realpath base_dir");
            }
        } else if (stat("../manifest.txt", &st) == 0) {
            if (!portable_realpath("..", base_dir)) {
                die("realpath base_dir");
            }
        } else {
            fprintf(stderr, "Error: manifest.txt not found (current or parent directory)\n");
            return -1;
        }
        
        if (chdir(base_dir) != 0) {
            die("chdir base_dir");
        }
    }
    
    return 0;
}

static void clean_packages(const char *base_dir) {
    char packages_dir[PATH_MAX];
    if (path_join2(packages_dir, sizeof(packages_dir), base_dir, "packages") != 0) {
        die("packages_dir too long");
    }
    
    struct stat st;
    if (stat(packages_dir, &st) == 0 && S_ISDIR(st.st_mode)) {
        printf("Removing %s...\n", packages_dir);
        remove_dir_recursive(packages_dir);
        printf("Cleanup done\n");
    } else {
        printf("packages directory not found or not a directory\n");
    }
}

int main(int argc, char **argv) {
    // Check clean command
    const char *cmd = NULL;
    const char *manifest_arg = NULL;
    
    if (argc >= 2) {
        if (strcmp(argv[1], "clean") == 0) {
            cmd = "clean";
            if (argc >= 3) {
                manifest_arg = argv[2];
            }
        } else if (argv[1][0] != '-') {
            manifest_arg = argv[1];
        }
    }
    
    char base_dir[PATH_MAX];
    char manifest_filename[PATH_MAX];
    
    // Find manifest and switch working directory
    if (find_and_chdir_manifest(manifest_arg, base_dir, manifest_filename) != 0) {
        return EXIT_FAILURE;
    }
    
    printf("Working directory: %s\n", base_dir);
    
    // 处理 clean 命令
    if (cmd && strcmp(cmd, "clean") == 0) {
        clean_packages(base_dir);
        return EXIT_SUCCESS;
    }

    Config cfg;
    config_init(&cfg);
    parse_manifest(manifest_filename, &cfg);

    if (strcmp(cfg.comp_format, "zip") != 0) {
        fprintf(stderr, "Warning: only zip supported, ignoring format=%s\n", cfg.comp_format);
        strncpy(cfg.comp_format, "zip", sizeof(cfg.comp_format) - 1);
    }

    char output_dir[PATH_MAX];
    if (path_join2(output_dir, sizeof(output_dir), base_dir, "packages") != 0) die("output_dir too long");
    if (portable_mkdir(output_dir) != 0 && errno != EEXIST) die("mkdir packages");

    // Create .gitignore in packages folder to exclude packaged files
    char gitignore_path[PATH_MAX];
    if (path_join2(gitignore_path, sizeof(gitignore_path), output_dir, ".gitignore") != 0) die("gitignore_path too long");
    FILE *f = fopen(gitignore_path, "w");
    if (f) {
        fprintf(f, "# Ignore all package files\n*\n");
        fclose(f);
    } else {
        fprintf(stderr, "Warning: failed to create .gitignore\n");
    }

    char temp_template[PATH_MAX];
    if (path_join2(temp_template, sizeof(temp_template), output_dir, "tempXXXXXX") != 0) die("temp_template too long");
    char *temp_dir = portable_mkdtemp(temp_template);
    if (!temp_dir) die("mkdtemp");

    printf("Collecting files...\n");
    process_patterns(&cfg, temp_dir);

    // Convert Markdown to PDF
    int workers = get_nprocs_count();
    convert_md_to_pdf(temp_dir, workers);

    printf("Generating MANIFEST...\n");
    write_manifest(temp_dir, &cfg);

    char output_path[PATH_MAX];
    if (path_join2(output_path, sizeof(output_path), output_dir, cfg.output_name) != 0) die("output_path too long");

    char manifest_out[PATH_MAX];
    if (path_join2(manifest_out, sizeof(manifest_out), output_dir, MANIFEST_BASENAME) != 0) die("manifest_out too long");

    printf("Creating archive...\n");
    if (run_zip(temp_dir, output_path, cfg.comp_level) != 0) {
        fprintf(stderr, "Zip failed; ensure 'zip' or PowerShell is available\n");
        remove_dir_recursive(temp_dir);
        config_free(&cfg);
        return EXIT_FAILURE;
    }

    char manifest_src[PATH_MAX];
    if (path_join2(manifest_src, sizeof(manifest_src), temp_dir, MANIFEST_BASENAME) != 0) die("manifest_src too long");
    if (copy_file(manifest_src, manifest_out) != 0) {
        fprintf(stderr, "Warning: failed to copy MANIFEST\n");
    }

    remove_dir_recursive(temp_dir);

    print_summary(output_path, manifest_out);

    config_free(&cfg);
    return EXIT_SUCCESS;
}
