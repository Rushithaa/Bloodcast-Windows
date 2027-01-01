#!/bin/sh
# Checks how recently used files are read on Linux. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the parts that read the recent list.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1) \
    tests/native/facts_linux.c native/linux/base.c native/linux/desktop.c -pthread -lm -o "$tmp/facts"
"$tmp/facts" "$tmp"
