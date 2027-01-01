#!/usr/bin/env bash
# Builds and runs tests/native/palette_windows.c, in Git's bash on Windows. It opens windows, and moves the pointer for a moment.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
n=native/windows
clang -std=gnu23 -O1 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_WARNINGS -Wall \
    tests/native/palette_windows.c $n/palette.c $n/opening.c $n/films.c $n/guides.c $n/host.c $n/placeholders.c -o "$out/palette.exe" \
    -luser32 -lgdi32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -ldwmapi -lcomctl32 -lwinhttp -lwindowscodecs -ldxguid -lmfuuid
"$out/palette.exe" "$@"
