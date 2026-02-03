#pragma once

#include <cc/neolux/pseudomano/packer/config.h>

int process_patterns(const Config *cfg, const char *temp_dir);
int convert_md_to_pdf(const char *temp_dir, int workers);
int run_zip(const char *temp_dir, const char *output_path, int level);
