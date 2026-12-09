#define _POSIX_C_SOURCE 200809L

#include "../config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,    \
                    #condition);                                               \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

/* Write `text` to a fresh temporary file and return its path in `path`. */
static void write_temp(char* path, size_t capacity, const char* text) {
    snprintf(path, capacity, "/tmp/mountd-config-XXXXXX");

    const int fd = mkstemp(path);

    if (fd < 0) {
        perror("mkstemp");
        exit(2);
    }

    FILE* file = fdopen(fd, "w");

    if (file == NULL) {
        perror("fdopen");
        exit(2);
    }

    fputs(text, file);
    fclose(file);
}

static void test_defaults(void) {
    struct mount_entry entry;

    mountd_entry_defaults(&entry);
    CHECK(entry.mode == 0755);
    CHECK(entry.uid == 0 && entry.gid == 0);
    CHECK(entry.create == 1);
    CHECK(entry.required == 1);
    CHECK(entry.type[0] == '\0');
    CHECK(entry.target[0] == '\0');
}

static void test_full_entry(void) {
    char path[64];
    write_temp(path, sizeof path,
               "# data disk\n"
               "description: user data disk\n"
               "type: ext4\n"
               "source: /dev/nvme0n1p2\n"
               "target: /data\n"
               "create: no\n"
               "mode: 0700\n"
               "uid: 1000\n"
               "gid: 1000\n"
               "required: no\n");

    struct mount_entry entry;
    char               error[256] = {0};

    CHECK(mountd_parse_file(path, &entry, error, sizeof error) == 0);
    CHECK(strcmp(entry.description, "user data disk") == 0);
    CHECK(strcmp(entry.type, "ext4") == 0);
    CHECK(strcmp(entry.source, "/dev/nvme0n1p2") == 0);
    CHECK(strcmp(entry.target, "/data") == 0);
    CHECK(entry.create == 0);
    CHECK(entry.required == 0);
    CHECK(entry.mode == 0700);
    CHECK(entry.uid == 1000 && entry.gid == 1000);

    unlink(path);
}

static void test_quotes_and_comments(void) {
    char path[64];
    write_temp(path, sizeof path,
               "type: \"tmpfs\"   # trailing comment\n"
               "target: '/run # not a comment'\n"
               "source: nodes=256\n");

    struct mount_entry entry;
    char               error[256] = {0};

    CHECK(mountd_parse_file(path, &entry, error, sizeof error) == 0);
    CHECK(strcmp(entry.type, "tmpfs") == 0);
    CHECK(strcmp(entry.target, "/run # not a comment") == 0);
    CHECK(strcmp(entry.source, "nodes=256") == 0);

    unlink(path);
}

static void expect_error(const char* text, const char* needle) {
    char path[64];
    write_temp(path, sizeof path, text);

    struct mount_entry entry;
    char               error[256] = {0};

    CHECK(mountd_parse_file(path, &entry, error, sizeof error) == -1);
    CHECK(strstr(error, needle) != NULL);

    unlink(path);
}

static void test_rejections(void) {
    expect_error("target: /x\n", "missing 'type'");
    expect_error("type: tmpfs\n", "missing 'target'");
    expect_error("type: tmpfs\ntarget: /x\nbogus: 1\n", "unknown key");
    expect_error("type: tmpfs\ntarget: /x\nmode: 9\n", "octal");
    expect_error("type: tmpfs\ntarget: /x\nrequired: maybe\n", "yes or no");
    expect_error("no colon here\n", "expected 'key: value'");
}

static void test_collect_sorted_yaml_only(void) {
    char directory[] = "/tmp/mountd-collect-XXXXXX";

    if (mkdtemp(directory) == NULL) {
        perror("mkdtemp");
        exit(2);
    }

    const char* files[] = {"b.yaml", "a.yaml", "notes.txt", "c.yml"};

    for (size_t index = 0; index < sizeof files / sizeof files[0]; ++index) {
        char path[128];

        snprintf(path, sizeof path, "%s/%s", directory, files[index]);

        FILE* file = fopen(path, "w");

        if (file == NULL) {
            perror("fopen");
            exit(2);
        }

        fputs("type: tmpfs\ntarget: /x\n", file);
        fclose(file);
    }

    char names[8][MOUNTD_NAME_MAX];
    int  count   = 0;
    int  missing = 0;
    char error[256] = {0};

    CHECK(mountd_collect(directory, names, 8, &count, &missing, error, sizeof error) ==
          0);
    CHECK(missing == 0);
    CHECK(count == 2);
    CHECK(strcmp(names[0], "a.yaml") == 0);
    CHECK(strcmp(names[1], "b.yaml") == 0);

    CHECK(mountd_collect("/tmp/mountd-does-not-exist", names, 8, &count, &missing, error,
                         sizeof error) == 0);
    CHECK(missing == 1 && count == 0);

    char command[160];
    snprintf(command, sizeof command, "rm -rf %s", directory);
    (void) system(command);
}

int main(void) {
    test_defaults();
    test_full_entry();
    test_quotes_and_comments();
    test_rejections();
    test_collect_sorted_yaml_only();

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);

        return 1;
    }

    printf("mountd config tests ok\n");

    return 0;
}
