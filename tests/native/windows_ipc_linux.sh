#!/bin/sh
# Checks how Sway, i3 and Hyprland window names are cut into the buffers of the list. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the text reader.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1 xcb) \
    tests/native/windows_ipc_linux.c -pthread -lm -o "$tmp/ipc"
"$tmp/ipc"
