#!/bin/sh
# Build mountd against the Astia sysroot provided by the libc package.
#
# ASTIA_ARCH selects the target (x86_64 default, aarch64).
set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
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
sysroot=${ASTIA_SYSROOT:-/tmp/astia-zsh-build/sysroot}
crt0=${ASTIA_CRT0:-$sysroot/lib/crt0.o}
clang=${CLANG:-clang}
arch=${ASTIA_ARCH:-x86_64}
out=${MOUNTD_BUILD:-$root/build}

case "$arch" in
    x86_64)
        target=${ASTIA_TARGET:-x86_64-unknown-elf}
        arch_flags=${ASTIA_ARCH_CFLAGS:--mno-red-zone}
        base_flag="-Wl,--image-base=${ASTIA_IMAGE_BASE:-0x40000000}"
        builtins_name=libclang_rt.builtins-x86_64.a
        ;;
    aarch64)
        target=${ASTIA_TARGET:-aarch64-unknown-elf}
        arch_flags=${ASTIA_ARCH_CFLAGS:--mno-outline-atomics}
        base_flag="-Wl,--image-base=${ASTIA_IMAGE_BASE:-0x50000000}"
        builtins_name=libclang_rt.builtins-aarch64.a
        ;;
    i686)
        target=${ASTIA_TARGET:-i686-linux-gnu}
        arch_flags=${ASTIA_ARCH_CFLAGS:--mstackrealign}
        base_flag="-Wl,--image-base=${ASTIA_IMAGE_BASE:-0x08048000}"
        builtins_name=libclang_rt.builtins-i386.a
        ;;
    ppc64)
        target=${ASTIA_TARGET:-powerpc64-unknown-linux-gnu}
        arch_flags=${ASTIA_ARCH_CFLAGS:--mcpu=power8 -mabi=elfv2 -mbig-endian -ftls-model=local-exec}
        base_flag="-Wl,--image-base=${ASTIA_IMAGE_BASE:-0x100000000}"
        builtins_name=libclang_rt.builtins-powerpc64.a
        ;;
    *)
        echo "mountd: unknown ASTIA_ARCH '$arch'" >&2
        exit 1
        ;;
esac

resource_dir=$($clang --target="$target" -print-resource-dir)
builtins=${ASTIA_BUILTINS:-}
if [ -z "$builtins" ]; then
    builtins=$(find "$resource_dir" -name "$builtins_name" -print -quit 2>/dev/null || true)
fi
if [ -z "$builtins" ] && [ "$arch" = aarch64 ]; then
    builtins=$(aarch64-linux-gnu-gcc -print-libgcc-file-name)
fi

includes="-isystem $resource_dir/include -isystem $sysroot/lib/include -isystem $sysroot/include -I$astiautils/include"

mkdir -p "$out/obj" "$out/bin"

for source in config.c mountd.c provider.c; do
    $clang --target="$target" -ffreestanding -fno-builtin -fno-pic -fno-pie \
        -fno-stack-protector -fno-asynchronous-unwind-tables $arch_flags \
        -nostdinc $includes -I"$root" \
        -c "$root/$source" -o "$out/obj/${source%.c}.o"
done

$clang --target="$target" -ffreestanding -fno-builtin -fno-pic -fno-pie \
    -fno-stack-protector -fno-asynchronous-unwind-tables $arch_flags \
    -nostdinc $includes \
    -c "$astiautils/src/yaml.c" -o "$out/obj/yaml.o"

$clang --target="$target" -ffreestanding -fno-builtin -fno-pic -fno-pie \
    -fno-stack-protector -fno-asynchronous-unwind-tables $arch_flags \
    -nostdinc $includes -fuse-ld=lld \
    -nostdlib -nostartfiles -nodefaultlibs -static -Wl,-no-pie -Wl,-e,_start \
    $base_flag -o "$out/bin/mountd" \
    "$crt0" "$out"/obj/*.o "$sysroot/lib/libastia_libc.a" "$builtins"

echo "built mountd: $out/bin/mountd"
