#!/bin/sh
# Checks how running programs are told apart on Linux. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the parts that look at processes.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1 xcb) \
    tests/native/processes_linux.c native/linux/processes.c native/linux/base.c $(pkg-config --libs dbus-1) -pthread -lm -o "$tmp/processes"
cp "$(command -v sleep)" "$tmp/an app"
"$tmp/processes" "$tmp/an app"
