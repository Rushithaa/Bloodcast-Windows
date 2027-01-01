#!/bin/sh
# Checks how large a picture is asked for before it is made smaller. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# A GdkPixbuf that records what it is asked for.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -shared -fPIC tests/native/mock_pixbuf.c -o "$tmp/libgdk_pixbuf-2.0.so.0"
# Only link the parts that ask for a picture.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb) \
    tests/native/pictures_linux.c -L"$tmp" -l:libgdk_pixbuf-2.0.so.0 -pthread -lm -ldl -o "$tmp/pictures"
LD_LIBRARY_PATH="$tmp${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$tmp/pictures"
