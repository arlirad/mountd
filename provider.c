#include "provider.h"

#include <astia/utils/yaml.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define PROVIDER_MANIFEST_MAX (64 * 1024)
#define PROVIDER_LOAD_MAX 96
#define PROVIDER_PATH_MAX 512

static int has_yaml_suffix(const char* name) {
    const size_t length = strlen(name);

    return length > 5 && strcmp(name + length - 5, ".yaml") == 0;
}

static int read_manifest(const char* path, char* text, size_t size, size_t* length) {
    FILE* stream = fopen(path, "rb");
    if (stream == NULL)
        return -1;

    const size_t read   = fread(text, 1, size - 1, stream);
    const int    failed = ferror(stream);

    (void) fclose(stream);

    if (failed)
        return -1;

    text[read] = '\0';
    *length    = read;

    return 0;
}

static const char* scalar(const struct yaml_value* value) {
    if (value == NULL || yaml_type_of(value) != YAML_SCALAR)
        return NULL;

    return yaml_scalar(value);
}

/* Write the load file of `path` when it provides `capability`.  Returns 0
 * when the manifest is a provider, -1 otherwise (including a parse error:
 * one broken manifest must not hide the others). */
static int manifest_provider(const char* path, const char* capability, char* load,
                             size_t size) {
    static char text[PROVIDER_MANIFEST_MAX];

    size_t length = 0;

    if (read_manifest(path, text, sizeof text, &length) != 0)
        return -1;

    struct yaml_document document;

    char error[128];

    if (yaml_parse(text, length, &document, error, sizeof error) != 0)
        return -1;

    int found = 0;

    const struct yaml_value* root     = yaml_root(&document);
    const struct yaml_value* provides = root != NULL && yaml_type_of(root) == YAML_MAPPING
                                            ? yaml_mapping_get(root, "provides")
                                            : NULL;

    if (provides != NULL && yaml_type_of(provides) == YAML_SEQUENCE) {
        for (size_t index = 0; index < yaml_sequence_count(provides); ++index) {
            const char* value = scalar(yaml_sequence_at(provides, index));

            if (value != NULL && strcmp(value, capability) == 0) {
                found = 1;

                break;
            }
        }
    }

    if (found) {
        const char* value = scalar(yaml_mapping_get(root, "load"));
        if (value != NULL) {
            (void) snprintf(load, size, "%s", value);
        }
        else {
            /* The manifest name is the file stem; its module is <stem>.km. */
            const char* slash = strrchr(path, '/');
            const char* name  = slash != NULL ? slash + 1 : path;

            char stem[PROVIDER_LOAD_MAX];

            (void) snprintf(stem, sizeof stem, "%s", name);

            char* dot = strrchr(stem, '.');
            if (dot != NULL)
                *dot = '\0';

            (void) snprintf(load, size, "%s.km", stem);
        }
    }

    yaml_document_free(&document);

    return found ? 0 : -1;
}

int provider_path(const char* directory, const char* type, char* path, size_t path_size) {
    char capability[48];

    if (directory == NULL || type == NULL || path == NULL)
        return -EINVAL;

    if (snprintf(capability, sizeof capability, "fs:%s", type) >= (int) sizeof capability)
        return -ENAMETOOLONG;

    DIR* handle = opendir(directory);
    if (handle == NULL)
        return -ENOENT;

    int result = -ENOENT;

    struct dirent* entry = NULL;

    while ((entry = readdir(handle)) != NULL) {
        if (!has_yaml_suffix(entry->d_name))
            continue;

        char manifest[PROVIDER_PATH_MAX];

        if (snprintf(manifest, sizeof manifest, "%s/%s", directory, entry->d_name) >=
            (int) sizeof manifest)
            continue;

        char load[PROVIDER_LOAD_MAX];

        if (manifest_provider(manifest, capability, load, sizeof load) != 0)
            continue;

        if (snprintf(path, path_size, "%s/%s", directory, load) >= (int) path_size) {
            result = -ENAMETOOLONG;

            break;
        }

        result = 0;

        break;
    }

    (void) closedir(handle);

    return result;
}
