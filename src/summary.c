#include <cc/neolux/pseudomano/packer/summary.h>
#include <cc/neolux/pseudomano/packer/util.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

void print_summary(const char *output_path, const char *manifest_path) {
    struct stat st_out = {0};
    off_t compressed = 0;
    if (stat(output_path, &st_out) == 0) compressed = st_out.st_size;

    FILE *mf = fopen(manifest_path, "r");
    off_t uncompressed = 0;
    if (mf) {
        char line[256];
        while (fgets(line, sizeof(line), mf)) {
            if (strstr(line, "Total size (uncompressed):")) {
                char *p = strrchr(line, '(');
                if (p) {
                    long long val = 0;
                    if (sscanf(p, "(%lld bytes)", &val) == 1) uncompressed = (off_t)val;
                }
                break;
            }
        }
        fclose(mf);
    }

    char hr_comp[32];
    char hr_uncomp[32];
    human_readable(compressed, hr_comp, sizeof(hr_comp));
    human_readable(uncompressed, hr_uncomp, sizeof(hr_uncomp));

    double ratio = 0.0;
    if (uncompressed > 0 && compressed > 0) {
        ratio = (1.0 - (double)compressed / (double)uncompressed) * 100.0;
    }

    printf("\n========================================\n");
    printf("Packaging complete\n");
    printf("  Output: %s\n", output_path);
    printf("  Manifest: %s\n", manifest_path);
    printf("  Uncompressed size: %s (%lld bytes)\n", hr_uncomp, (long long)uncompressed);
    printf("  Compressed size: %s (%lld bytes)\n", hr_comp, (long long)compressed);
    printf("  Compression ratio: %.1f%%\n", ratio);
    printf("========================================\n");
}
