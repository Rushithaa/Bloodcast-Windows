#!/bin/sh
# Builds and runs files_windows.c, in Git Bash. It opens windows, moves the pointer and puts files of its own in the Recycle Bin.
set -e
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
libs=$(sed -n '/windows: Link/,/^        }/s/.*libs: \[\(.*\)\].*/\1/p' package.blood | tr -d '",')
clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -g -o "$out/files.exe" \
    tests/native/files_windows.c native/windows/host.c $(for l in $libs; do printf -- '-l%s ' "$l"; done)
"$out/files.exe"
