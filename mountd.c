#include <astia/api/syscalls.h>

#include "config.h"
#include "provider.h"
#include <sys/stat.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MOUNTD_CONFIG_DIR "/etc/mountd"
#define MOUNTD_STAGING "/tmp/mountd/root"
#define MOUNTD_MODULE_DIR "/mod"

static void log_message(const char* format, ...) {
    va_list arguments;

    fputs("mountd: ", stderr);

    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);

    fputc('\n', stderr);
}

static void log_errno(const char* what, const char* path) {
    log_message("%s %s: %s", what, path, strerror(errno));
}

/* Create `path` and every missing parent.  Only the leaf gets the requested
 * mode and owner; an existing leaf is left untouched. */
static int make_directory(const char* path, unsigned mode, unsigned uid, unsigned gid) {
    struct stat info;

    if (stat(path, &info) == 0) {
        if (!S_ISDIR(info.st_mode)) {
            log_message("%s exists and is not a directory", path);

            return -1;
        }

        return 0;
    }

    if (errno != ENOENT) {
        log_errno("cannot stat", path);

        return -1;
    }

    char prefix[MOUNTD_PATH_MAX];

    if (strlen(path) + 1 > sizeof prefix) {
        log_message("path is too long: %s", path);

        return -1;
    }

    strcpy(prefix, path);

    for (char* cursor = prefix + 1; *cursor != '\0'; ++cursor) {
        if (*cursor != '/')
            continue;

        *cursor = '\0';

        if (mkdir(prefix, 0755) != 0 && errno != EEXIST) {
            log_errno("cannot create", prefix);

            *cursor = '/';

            return -1;
        }

        *cursor = '/';
    }

    if (mkdir(path, (mode_t) mode) != 0) {
        if (errno != EEXIST) {
            log_errno("cannot create", path);

            return -1;
        }

        return 0;
    }

    (void) chmod(path, (mode_t) mode);

    if ((uid != 0 || gid != 0) && chown(path, (uid_t) uid, (gid_t) gid) != 0)
        log_errno("cannot change the owner of", path);

    return 0;
}

/* The module that registers a filesystem type is named after it: ext4.km
 * registers "ext4".  Ask the published modules first, so a repeated mount
 * failure cannot run an entrypoint twice. */
static int filesystem_loaded(const char* type) {
    char name[ASTIA_MODULE_NAME_MAX];

    if (snprintf(name, sizeof name, "%s.km", type) >= (int) sizeof name)
        return 0;

    astia_module_record    records[ASTIA_MODULE_LIST_MAX];
    astia_module_list_info info;

    memset(&info, 0, sizeof info);

    if (astia_modls(records, ASTIA_MODULE_LIST_MAX, &info) < 0)
        return 0;

    for (uint32_t index = 0; index < info.count && index < ASTIA_MODULE_LIST_MAX;
         ++index) {
        if (strcmp(records[index].name, name) == 0)
            return 1;
    }

    return 0;
}

static int load_filesystem(const char* type) {
    if (filesystem_loaded(type))
        return -EEXIST;

    char path[MOUNTD_PATH_MAX];

    /* A manifest can map a type to a file that is not named after it; fall
     * back to the convention when no manifest provides the capability. */
    if (provider_path(MOUNTD_MODULE_DIR, type, path, sizeof path) != 0) {
        if (snprintf(path, sizeof path, "%s/%s.km", MOUNTD_MODULE_DIR, type) >=
            (int) sizeof path)
            return -ENAMETOOLONG;
    }

    astia_module_id id;

    memset(&id, 0, sizeof id);

    const long rc = astia_modopen(path, 0, &id);
    if (rc < 0) {
        log_message("cannot load %s: %s", path, strerror((int) -rc));

        return (int) rc;
    }

    log_message("loaded %s for type %s", path, type);

    return 0;
}

static int do_mount(const char* type, const char* target, const char* source) {
    long rc = astia_mount(type, target, *source != '\0' ? source : NULL);

    /* An unknown filesystem type is the one failure the mount path can fix
     * itself: the module that registers the type is named after it. */
    if (rc == -ENODEV && load_filesystem(type) == 0)
        rc = astia_mount(type, target, *source != '\0' ? source : NULL);

    if (rc < 0) {
        log_message("cannot mount %s on %s: %s", type, target, strerror((int) -rc));

        return -1;
    }

    return 0;
}

static int pivot_to(const struct mount_entry* entry) {
    if (make_directory("/tmp/mountd", 0755, 0, 0) != 0 ||
        make_directory(MOUNTD_STAGING, 0755, 0, 0) != 0)
        return -1;

    if (do_mount(entry->type, MOUNTD_STAGING, entry->source) != 0)
        return -1;

    char put_old[MOUNTD_PATH_MAX];

    if (snprintf(put_old, sizeof put_old, "%s/old-root", MOUNTD_STAGING) >=
        (int) sizeof put_old) {
        log_message("path is too long");

        return -1;
    }

    if (mkdir(put_old, 0755) != 0 && errno != EEXIST) {
        log_errno("cannot create", put_old);

        return -1;
    }

    if (pivot_root(MOUNTD_STAGING, put_old) != 0) {
        log_errno("cannot pivot to", MOUNTD_STAGING);

        return -1;
    }

    if (chdir("/") != 0) {
        log_errno("cannot change directory to", "/");

        return -1;
    }

    if (umount("/old-root") != 0)
        log_message("old root left mounted at /old-root: %s", strerror(errno));

    log_message("pivoted to %s", entry->source);

    return 0;
}

static int apply_entry(const struct mount_entry* entry) {
    if (strcmp(entry->target, "/") == 0)
        return pivot_to(entry);

    if (entry->create &&
        make_directory(entry->target, entry->mode, entry->uid, entry->gid) != 0)
        return -1;

    if (do_mount(entry->type, entry->target, entry->source) != 0)
        return -1;

    log_message("mounted %s on %s", entry->type, entry->target);

    return 0;
}

static int usage(const char* program) {
    fprintf(stderr, "usage: %s [--config DIR]\n", program);

    return 2;
}

int main(int argc, char** argv) {
    const char* directory = MOUNTD_CONFIG_DIR;

    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        printf("usage: %s [--config DIR]\n\n"
               "Mount every entry in DIR (default %s), in file-name order.\n"
               "An entry with target / pivots the root instead of mounting\n"
               "over it.\n",
               argv[0], MOUNTD_CONFIG_DIR);

        return 0;
    }

    if (argc == 3 && strcmp(argv[1], "--config") == 0)
        directory = argv[2];
    else if (argc != 1)
        return usage(argv[0]);

    if (geteuid() != 0) {
        log_message("must run as root");

        return 1;
    }

    static char names[MOUNTD_MAX_MOUNTS][MOUNTD_NAME_MAX];

    static struct mount_entry entries[MOUNTD_MAX_MOUNTS];

    int  count      = 0;
    int  missing    = 0;
    char error[256] = {0};

    if (mountd_collect(directory, names, MOUNTD_MAX_MOUNTS, &count, &missing, error,
                       sizeof error) != 0) {
        log_message("%s", error);

        return 1;
    }

    if (missing != 0) {
        log_message("no configuration in %s", directory);

        return 0;
    }

    int parsed   = 0;
    int failures = 0;

    for (int index = 0; index < count; ++index) {
        char path[MOUNTD_PATH_MAX];

        if (snprintf(path, sizeof path, "%s/%s", directory, names[index]) >=
            (int) sizeof path) {
            log_message("path is too long: %s", names[index]);
            ++failures;

            continue;
        }

        struct mount_entry entry;

        if (mountd_parse_file(path, &entry, error, sizeof error) != 0) {
            log_message("%s: %s", names[index], error);
            ++failures;

            continue;
        }

        strcpy(entry.name, names[index]);

        entries[parsed++] = entry;
    }

    /* A root pivot renames everything else, so it must run first no matter
     * what the file is called. */
    for (int index = 0; index < parsed; ++index) {
        if (strcmp(entries[index].target, "/") != 0)
            continue;

        const struct mount_entry root = entries[index];

        for (int move = index; move > 0; --move) {
            entries[move] = entries[move - 1];
        }

        entries[0] = root;

        break;
    }

    for (int index = 0; index < parsed; ++index) {
        if (apply_entry(&entries[index]) == 0)
            continue;

        if (entries[index].required != 0) {
            log_message("%s: required mount failed", entries[index].name);
            ++failures;
        }
        else {
            log_message("%s: skipped", entries[index].name);
        }
    }

    return failures != 0 ? 1 : 0;
}
