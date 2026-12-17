#include "provider.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void write_file(const char* directory, const char* name, const char* text) {
    char path[512];

    (void) snprintf(path, sizeof path, "%s/%s", directory, name);

    FILE* stream = fopen(path, "w");

    assert(stream != NULL);
    fputs(text, stream);
    fclose(stream);
}

static void finds_the_module_by_capability(void) {
    char directory[] = "/tmp/astia-provider-XXXXXX";

    assert(mkdtemp(directory) != NULL);

    write_file(directory, "nvme.yaml",
               "name: nvme\n"
               "autoload: false\n"
               "provides:\n"
               "  - fs:nvme\n");
    write_file(directory, "ext4.yaml",
               "name: ext4\n"
               "load: ext4-alt.km\n"
               "autoload: false\n"
               "provides:\n"
               "  - fs:ext4\n");

    char path[512];

    assert(provider_path(directory, "ext4", path, sizeof path) == 0);
    assert(strstr(path, "ext4-alt.km") != NULL);

    /* no load key: the file stem names the module */
    assert(provider_path(directory, "nvme", path, sizeof path) == 0);
    assert(strstr(path, "nvme.km") != NULL);

    assert(provider_path(directory, "fat", path, sizeof path) == -ENOENT);

    char file[512];

    (void) snprintf(file, sizeof file, "%s/nvme.yaml", directory);
    remove(file);
    (void) snprintf(file, sizeof file, "%s/ext4.yaml", directory);
    remove(file);
    rmdir(directory);
}

static void rejects_a_short_path_buffer(void) {
    char directory[] = "/tmp/astia-provider-XXXXXX";

    assert(mkdtemp(directory) != NULL);
    write_file(directory, "ext4.yaml",
               "name: ext4\nautoload: false\nprovides:\n  - fs:ext4\n");

    char path[4];

    assert(provider_path(directory, "ext4", path, sizeof path) == -ENAMETOOLONG);

    char file[512];

    (void) snprintf(file, sizeof file, "%s/ext4.yaml", directory);
    remove(file);
    rmdir(directory);
}

int main(void) {
    finds_the_module_by_capability();
    rejects_a_short_path_buffer();

    printf("provider tests passed\n");

    return 0;
}
