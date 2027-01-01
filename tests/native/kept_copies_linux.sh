#!/bin/sh
# Checks how the key of the kept copies is made, found and forgotten, on a bus of its own with a stand-in for the keyring. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
    tests/native/kept_copies_linux.c native/linux/base.c -pthread -lm $(pkg-config --libs dbus-1) -o "$tmp/kept_copies"
WAYLAND_DISPLAY=none XDG_RUNTIME_DIR=$tmp dbus-run-session -- "$tmp/kept_copies"
