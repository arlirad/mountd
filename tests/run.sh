#!/bin/sh
# Host-side tests for the configuration parser.
set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
out=${MOUNTD_TEST_BUILD:-${TMPDIR:-/tmp}/mountd-toggle-test}

mkdir -p "$out"

${CC:-cc} -std=c11 -Wall -Wextra -Werror -pedantic \
    -I"$root" "$root/tests/config_test.c" "$root/config.c" -o "$out/config_test"

"$out/config_test"
