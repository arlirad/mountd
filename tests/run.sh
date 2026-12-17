#!/bin/sh
# Host-side tests for the configuration parser and the module provider lookup.
set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
astiautils=${ASTIAUTILS_DIR:-}
if [ -z "$astiautils" ]; then
    for candidate in "$root/../utils/astiautils" "$root/../astia/utils/astiautils"; do
        if [ -f "$candidate/src/yaml.c" ]; then
            astiautils=$candidate

            break
        fi
    done
fi
if [ -z "$astiautils" ] || [ ! -f "$astiautils/src/yaml.c" ]; then
    echo "ASTIAUTILS_DIR must name an astiautils checkout with the YAML parser" >&2
    exit 2
fi
out=${MOUNTD_TEST_BUILD:-${TMPDIR:-/tmp}/mountd-toggle-test}

mkdir -p "$out"

${CC:-cc} -std=c11 -Wall -Wextra -Werror -pedantic \
    -I"$root" "$root/tests/config_test.c" "$root/config.c" -o "$out/config_test"

${CC:-cc} -std=c11 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
    -Wall -Wextra -Werror -pedantic \
    -I"$root" -I"$astiautils/include" \
    "$root/tests/provider_test.c" "$root/provider.c" "$astiautils/src/yaml.c" \
    -o "$out/provider_test"

"$out/config_test"
"$out/provider_test"
