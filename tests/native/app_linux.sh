#!/bin/sh
# Checks the file that opens Bloodcast at login, from a folder whose path has signs. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
home="$tmp/a&b %\"q\\z dir"
mkdir -p "$home/bin dir"
# Only link the parts that write the login file.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb) \
    tests/native/app_linux.c native/linux/base.c native/linux/desktop.c -pthread -lm -o "$home/bin dir/app test"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; HOME="$home" "$home/bin dir/app test")
