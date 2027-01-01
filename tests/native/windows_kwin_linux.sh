#!/bin/sh
# Checks the windows of KDE, on a bus of its own with a stand-in for its window manager. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1 xcb) \
    tests/native/windows_kwin_linux.c native/linux/base.c -pthread -lm $(pkg-config --libs dbus-1) -o "$tmp/windows"
WAYLAND_DISPLAY=none XDG_RUNTIME_DIR=$tmp dbus-run-session -- "$tmp/windows"
