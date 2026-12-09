#pragma once

#include <stddef.h>

#define MOUNTD_PATH_MAX 4096
#define MOUNTD_NAME_MAX 128
#define MOUNTD_TYPE_MAX 64
#define MOUNTD_SOURCE_MAX 512
#define MOUNTD_MAX_MOUNTS 64

/* One entry from a YAML file under /etc/mountd.  `name` is the file name
 * without its ".yaml" suffix. */
struct mount_entry {
    char name[MOUNTD_NAME_MAX];
    char description[MOUNTD_NAME_MAX];
    char type[MOUNTD_TYPE_MAX];
    char source[MOUNTD_SOURCE_MAX];
    char target[MOUNTD_PATH_MAX];
    unsigned mode;
    unsigned uid;
    unsigned gid;
    int create;
    int required;
};

/* Set every field to its default: empty strings, mode 0755, root owner,
 * create and required enabled. */
void mountd_entry_defaults(struct mount_entry* entry);

/* Parse one configuration file.  Returns 0 on success.  On failure returns -1
 * and writes a human-readable reason into `error`. */
int mountd_parse_file(const char* path, struct mount_entry* entry, char* error,
                      size_t error_size);

/* Collect the ".yaml" file names in `directory`, sorted bytewise so the mount
 * order is deterministic.  Returns 0 on success, including an empty directory.
 * A missing directory is reported as an empty list with `missing` set to 1. */
int mountd_collect(const char* directory, char names[][MOUNTD_NAME_MAX], int capacity,
                   int* count, int* missing, char* error, size_t error_size);
