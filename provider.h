#pragma once

#include <stddef.h>

/* Find the module that declares the capability "fs:<type>" in its manifest
 * under `directory` and write its full path into `path`.
 *
 * Returns 0 when found, -ENOENT when no manifest provides the type, or
 * another negative errno for a path that does not fit. */
int provider_path(const char* directory, const char* type, char* path, size_t path_size);
