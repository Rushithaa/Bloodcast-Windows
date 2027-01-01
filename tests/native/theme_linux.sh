#!/bin/sh
# Checks which icons Bloodcast takes when the desktop does not say, in a home folder of its own. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
mkdir -p "$tmp/icons/Adwaita" "$tmp/icons/breeze"
touch "$tmp/icons/Adwaita/index.theme" "$tmp/icons/breeze/index.theme"
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
    tests/native/theme_linux.c native/linux/base.c native/linux/desktop.c -pthread -lm -o "$tmp/theme"
"$tmp/theme" "$tmp"
