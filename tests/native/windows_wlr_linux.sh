#!/bin/sh
# Checks which orders a window of another app gets on labwc, Wayfire and the like, without any of them. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon wayland-client) \
    tests/native/windows_wlr_linux.c native/linux/base.c -pthread -lm -o "$tmp/windows"
"$tmp/windows"
