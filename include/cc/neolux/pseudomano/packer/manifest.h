#pragma once

#include <cc/neolux/pseudomano/packer/config.h>

#ifndef MANIFEST_BASENAME
#define MANIFEST_BASENAME "MANIFEST"
#endif

void write_manifest(const char *temp_dir, const Config *cfg);
