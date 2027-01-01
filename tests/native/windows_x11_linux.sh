#!/bin/sh
# Checks what is known of other windows on X11, what the window manager is told, and the pointers, on a server of its own. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
for test in pointer windows_x11; do
    # shellcheck disable=SC2046
    "$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
        tests/native/${test}_linux.c native/linux/base.c -pthread -lm $(pkg-config --libs xcb xcb-randr xcb-render) -o "$tmp/$test"
done
mkdir "$tmp/home"
HOME=$tmp/home XDG_DATA_DIRS=$tmp/data xvfb-run -a -s "-screen 0 1000x800x24" sh -c '"$0/pointer" "$0/home" && "$0/windows_x11"' "$tmp"
