#!/bin/sh
# After the Linux build, which makes the Wayland header used by launch.c. Nothing reaches the desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
own=$tmp/own
ext=$own/extensions/naughty
mkdir -p "$ext/kept" "$own/secrets" "$own/extensions/other" "$tmp/allowed"
printf mine > "$own/private.txt"
printf mine > "$own/secrets/other.txt"
printf mine > "$tmp/allowed/file"
printf mine > "$tmp/letter.txt"
printf test > "$ext/about.txt"
ln -s secrets "$own/alias"
ln -s "$own/secrets/other.txt" "$ext/kept/trap"
"$cc" -std=gnu23 -Wall -Wextra tests/native/naughty.c -o "$ext/run"
# Only link the parts of launch.c that an extension uses.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Ibuild/protocols $(pkg-config --cflags dbus-1) \
    tests/native/locked.c native/linux/base.c native/linux/launch.c native/linux/locked.c native/linux/talk.c -pthread -o "$tmp/locked"
(cd "$own" && HOME="$own" BLOODCAST_TEST_SECRET=mine "$tmp/locked")
# The same for one that is only a recipe: the program that follows it is let in as its own would be.
mkdir -p "$own/.local/share/bloodcast"
mv "$ext/run" "$own/.local/share/bloodcast/recipe"
echo '[a]' > "$ext/recipe.txt"
(unset XDG_DATA_HOME; cd "$own" && HOME="$own" BLOODCAST_TEST_SECRET=mine "$tmp/locked")
