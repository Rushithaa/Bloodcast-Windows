#!/bin/sh
# Checks how keep-awake lets go of the desktop's inhibitor. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the parts that keep awake.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags --libs dbus-1) \
    tests/native/awake_linux.c native/linux/base.c -pthread -lm -o "$tmp/awake"
DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent dbus-run-session -- "$tmp/awake"
