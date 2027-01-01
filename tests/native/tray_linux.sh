#!/bin/sh
# Checks the shortcut names in the tray menu and the color of the icon. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link what the checks use.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1) \
    tests/native/tray_linux.c $(pkg-config --libs dbus-1) -pthread -lm -o "$tmp/tray"
"$tmp/tray"
