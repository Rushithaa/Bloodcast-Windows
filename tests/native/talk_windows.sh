#!/bin/sh
# Builds and runs the check of native/windows/talk.c, with LLVM of scripts/setup-windows.ps1 in PATH. `talk_windows.sh lock` runs one part of it.
set -eu
cd "$(dirname "$0")/../.."
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX -Wall -Wextra -Wno-unused-parameter tests/native/talk_windows.c native/windows/talk.c native/windows/host.c -o "$OUT/talk_windows.exe" \
    -luser32 -lshell32 -lole32 -loleaut32 -luuid -ladvapi32 -lshlwapi -lbcrypt -lcrypt32 -lwinhttp -lws2_32 -lwindowscodecs -lpropsys -lsecur32 -luserenv -lntdll
"$OUT/talk_windows.exe" "$@"
