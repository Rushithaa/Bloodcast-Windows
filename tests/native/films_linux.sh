#!/bin/sh
# Checks how film pictures are laid into one frame. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# Only link the parts that place the pictures.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -fsanitize=address,undefined \
    $(pkg-config --cflags dbus-1 xcb) tests/native/films_linux.c -pthread -lm -o "$tmp/films"
"$tmp/films"
