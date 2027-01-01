#!/bin/sh
# Checks that a copied picture is written as a PNG too. It needs gdk-pixbuf, and no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
    tests/native/as_png_linux.c native/linux/base.c -pthread -lm -ldl -o "$tmp/as_png"
# Two dots wide and one high.
printf 'GIF89a\002\000\001\000\200\000\000\377\000\000\000\000\377,\000\000\000\000\002\000\001\000\000\002\002D\n\000;' > "$tmp/good"
echo "no picture at all" > "$tmp/broken"
"$tmp/as_png" "$tmp/good" "$tmp/broken"
