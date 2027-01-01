#!/bin/sh
# Checks which app is in front on GNOME, on a bus of its own with a stand-in for GNOME and one for an app. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
    tests/native/front_linux.c native/linux/base.c native/linux/processes.c -pthread -lm $(pkg-config --libs dbus-1) -o "$tmp/front"
dbus-run-session -- "$tmp/front"
