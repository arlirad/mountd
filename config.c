#include "config.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOUNTD_LINE_MAX = 512 };

static void set_error(char* error, size_t error_size, const char* message) {
    if (error != NULL && error_size != 0)
        snprintf(error, error_size, "%s", message);
}

static void set_error_errno(char* error, size_t error_size, const char* message,
                            int code) {
    if (error != NULL && error_size != 0)
        snprintf(error, error_size, "%s: %s", message, strerror(code));
}

static char* trim(char* text) {
    while (*text == ' ' || *text == '\t')
        ++text;

    char* end = text + strlen(text);

    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\n' ||
                          end[-1] == '\r'))
        --end;

    *end = '\0';

    return text;
}

/* Strip a '#' comment that starts the line or follows a blank, outside of a
 * quoted scalar. */
static void strip_comment(char* line) {
    int quote = 0;

    for (char* cursor = line; *cursor != '\0'; ++cursor) {
        if (quote != 0) {
            if (*cursor == quote)
                quote = 0;

            continue;
        }

        if (*cursor == '\'' || *cursor == '"') {
            quote = *cursor;

            continue;
        }

        if (*cursor == '#' && (cursor == line || cursor[-1] == ' ' ||
                               cursor[-1] == '\t')) {
            *cursor = '\0';

            return;
        }
    }
}

/* Drop one layer of matching quotes and resolve the escapes the subset
 * supports. */
static void unquote(char* value) {
    const size_t length = strlen(value);

    if (length < 2)
        return;

    const char quote = value[0];

    if ((quote != '\'' && quote != '"') || value[length - 1] != quote)
        return;

    char* write = value;

    for (size_t read = 1; read + 1 < length; ++read) {
        if (quote == '"' && value[read] == '\\' && read + 2 < length)
            ++read;

        *write++ = value[read];
    }

    *write = '\0';
}

static int parse_boolean(const char* value, int* out) {
    if (strcmp(value, "yes") == 0 || strcmp(value, "true") == 0 ||
        strcmp(value, "1") == 0) {
        *out = 1;

        return 0;
    }

    if (strcmp(value, "no") == 0 || strcmp(value, "false") == 0 ||
        strcmp(value, "0") == 0) {
        *out = 0;

        return 0;
    }

    return -1;
}

static int parse_unsigned(const char* value, unsigned base, unsigned* out) {
    if (*value == '\0')
        return -1;

    char* end = NULL;

    errno = 0;
    unsigned long parsed = strtoul(value, &end, (int) base);

    if (errno != 0 || end == value || *end != '\0')
        return -1;

    *out = (unsigned) parsed;

    return 0;
}

static int copy_string(char* destination, size_t capacity, const char* value,
                       const char* key, char* error, size_t error_size) {
    const size_t length = strlen(value);

    if (length + 1 > capacity) {
        char message[128];

        snprintf(message, sizeof message, "value of '%s' is too long", key);
        set_error(error, error_size, message);

        return -1;
    }

    memcpy(destination, value, length + 1);

    return 0;
}

static int apply_key(struct mount_entry* entry, const char* key, const char* value,
                     char* error, size_t error_size) {
    if (strcmp(key, "description") == 0)
        return copy_string(entry->description, sizeof entry->description, value, key,
                           error, error_size);

    if (strcmp(key, "type") == 0)
        return copy_string(entry->type, sizeof entry->type, value, key, error,
                           error_size);

    if (strcmp(key, "source") == 0)
        return copy_string(entry->source, sizeof entry->source, value, key, error,
                           error_size);

    if (strcmp(key, "target") == 0)
        return copy_string(entry->target, sizeof entry->target, value, key, error,
                           error_size);

    if (strcmp(key, "mode") == 0) {
        if (parse_unsigned(value, 8, &entry->mode) != 0) {
            set_error(error, error_size, "mode must be an octal number");

            return -1;
        }

        return 0;
    }

    if (strcmp(key, "uid") == 0 || strcmp(key, "gid") == 0) {
        unsigned* field = key[0] == 'u' ? &entry->uid : &entry->gid;

        if (parse_unsigned(value, 10, field) != 0) {
            set_error(error, error_size, "uid and gid must be decimal numbers");

            return -1;
        }

        return 0;
    }

    if (strcmp(key, "create") == 0) {
        if (parse_boolean(value, &entry->create) != 0) {
            set_error(error, error_size, "create must be yes or no");

            return -1;
        }

        return 0;
    }

    if (strcmp(key, "required") == 0) {
        if (parse_boolean(value, &entry->required) != 0) {
            set_error(error, error_size, "required must be yes or no");

            return -1;
        }

        return 0;
    }

    set_error(error, error_size, "unknown key");

    return -1;
}

void mountd_entry_defaults(struct mount_entry* entry) {
    if (entry == NULL)
        return;

    memset(entry, 0, sizeof *entry);

    entry->mode     = 0755;
    entry->uid      = 0;
    entry->gid      = 0;
    entry->create   = 1;
    entry->required = 1;
}

int mountd_parse_file(const char* path, struct mount_entry* entry, char* error,
                      size_t error_size) {
    if (path == NULL || entry == NULL) {
        set_error(error, error_size, "missing path");

        return -1;
    }

    mountd_entry_defaults(entry);

    FILE* file = fopen(path, "r");
    if (file == NULL) {
        set_error_errno(error, error_size, "cannot open", errno);

        return -1;
    }

    char   line[MOUNTD_LINE_MAX];
    int    line_number = 0;
    int    status      = 0;

    while (fgets(line, sizeof line, file) != NULL) {
        ++line_number;

        strip_comment(line);

        char* text = trim(line);
        if (*text == '\0')
            continue;

        char* colon = strchr(text, ':');
        if (colon == NULL) {
            char message[96];

            snprintf(message, sizeof message, "line %d: expected 'key: value'",
                     line_number);
            set_error(error, error_size, message);
            status = -1;

            break;
        }

        *colon = '\0';

        char* key   = trim(text);
        char* value = trim(colon + 1);

        unquote(value);

        if (*key == '\0') {
            char message[96];

            snprintf(message, sizeof message, "line %d: empty key", line_number);
            set_error(error, error_size, message);
            status = -1;

            break;
        }

        char reason[128] = {0};

        if (apply_key(entry, key, value, reason, sizeof reason) != 0) {
            char message[192];

            snprintf(message, sizeof message, "line %d: %s '%s'", line_number, reason,
                     key);
            set_error(error, error_size, message);
            status = -1;

            break;
        }
    }

    if (status == 0 && ferror(file) != 0) {
        set_error_errno(error, error_size, "read failed", errno);
        status = -1;
    }

    (void) fclose(file);

    if (status == 0 && entry->type[0] == '\0') {
        set_error(error, error_size, "missing 'type'");
        status = -1;
    }

    if (status == 0 && entry->target[0] == '\0') {
        set_error(error, error_size, "missing 'target'");
        status = -1;
    }

    return status;
}

static int has_yaml_suffix(const char* name) {
    const size_t length = strlen(name);

    return length > 5 && strcmp(name + length - 5, ".yaml") == 0;
}

static int compare_names(const void* left, const void* right) {
    return strcmp((const char*) left, (const char*) right);
}

int mountd_collect(const char* directory, char names[][MOUNTD_NAME_MAX], int capacity,
                   int* count, int* missing, char* error, size_t error_size) {
    if (directory == NULL || names == NULL || capacity <= 0 || count == NULL) {
        set_error(error, error_size, "invalid collect arguments");

        return -1;
    }

    *count = 0;

    if (missing != NULL)
        *missing = 0;

    DIR* dir = opendir(directory);
    if (dir == NULL) {
        if (errno == ENOENT) {
            if (missing != NULL)
                *missing = 1;

            return 0;
        }

        set_error_errno(error, error_size, "cannot open the configuration directory",
                        errno);

        return -1;
    }

    struct dirent* item = NULL;

    while ((item = readdir(dir)) != NULL) {
        if (!has_yaml_suffix(item->d_name))
            continue;

        if (*count == capacity) {
            closedir(dir);
            set_error(error, error_size, "too many mount entries");

            return -1;
        }

        const size_t length = strlen(item->d_name);

        if (length + 1 > MOUNTD_NAME_MAX) {
            closedir(dir);
            set_error(error, error_size, "configuration file name is too long");

            return -1;
        }

        memcpy(names[*count], item->d_name, length + 1);
        ++*count;
    }

    (void) closedir(dir);

    qsort(names, (size_t) *count, MOUNTD_NAME_MAX, compare_names);

    return 0;
}
