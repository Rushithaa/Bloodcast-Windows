#!/bin/sh
# Starts the Bloodcast that was built, for the first time in a home of its own, on a screen without a graphics card. It does so
# through a link, as Bloodcast starts itself anew through /proc/self/exe.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra tests/native/opening_linux.c $(pkg-config --cflags --libs xcb) -o "$tmp/look"
mkdir -m700 "$tmp/home" "$tmp/run"
ln -s "$PWD/bloodcast" "$tmp/exe"
# shellcheck disable=SC2016
env -u WAYLAND_DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u XDG_CONFIG_HOME -u XDG_DATA_HOME -u XDG_CACHE_HOME -u XDG_STATE_HOME HOME="$tmp/home" XDG_RUNTIME_DIR="$tmp/run" LIBGL_ALWAYS_SOFTWARE=1 \
    xvfb-run -a -s "-screen 0 1600x1000x24" sh -c '"$2" > /dev/null 2>&1 & "$1" || is=1; name=$(cat /proc/$!/comm); kill $!; wait
        [ "$name" = bloodcast ] && echo "ok   opening: it has its name in the list of processes" || { echo "FAIL opening: the list of processes calls it $name"; is=1; }
        exit ${is:-0}' sh "$tmp/look" "$tmp/exe"
