#!/bin/sh
# Checks how shortcuts ask the programs of the desktop for their answers. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
dir="$tmp/a b'c\"d\\e%f é"
mkdir -p "$dir"
glibcflags=""
gliblibs=""
if pkg-config --exists glib-2.0; then
    glibcflags="-DHAVE_GLIB $(pkg-config --cflags glib-2.0)"
    gliblibs=$(pkg-config --libs glib-2.0)
fi
# Only link the parts that run them.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $glibcflags $(pkg-config --cflags dbus-1 xcb) \
    tests/native/hotkeys_linux.c native/linux/base.c $gliblibs -pthread -lm -o "$dir/hotkeys"
"$dir/hotkeys"
