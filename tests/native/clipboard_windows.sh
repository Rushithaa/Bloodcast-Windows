#!/bin/sh
# Builds and runs clipboard_windows.c, in Git Bash. It uses the clipboard and the keyboard.
set -e
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
libs=$(sed -n '/windows: Link/,/^        }/s/.*libs: \[\(.*\)\].*/\1/p' package.blood | tr -d '",')
clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX -Wall -Wextra -Wno-unused-parameter -g -D_CRT_SECURE_NO_WARNINGS -o "$out/clipboard.exe" \
    tests/native/clipboard_windows.c native/windows/host.c $(for l in $libs; do printf -- '-l%s ' "$l"; done) 
"$out/clipboard.exe"
