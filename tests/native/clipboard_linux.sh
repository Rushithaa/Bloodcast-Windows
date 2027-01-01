#!/bin/sh
# Checks how a large clipboard is read on X11, on a display of its own. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the parts that reading X11 text uses.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags xcb xcb-xfixes dbus-1) \
    tests/native/clipboard_linux.c native/linux/base.c $(pkg-config --libs xcb xcb-xfixes wayland-client) -pthread -lm -o "$tmp/clipboard"
xvfb-run -a "$tmp/clipboard"
