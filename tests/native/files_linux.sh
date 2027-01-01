#!/bin/sh
# Checks how files are found on Linux, in a home folder of its own. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
mkdir "$tmp/home" "$tmp/none" "$tmp/stuck" "$tmp/slow" "$tmp/counted" "$tmp/pdf"
for tool in sh timeout head; do ln -s "$(command -v "$tool")" "$tmp/none/"; done
printf '#!/bin/sh\necho half\nkill -9 $$\n' > "$tmp/stuck/unzip"
printf '#!/bin/sh\necho half\nexit 124\n' > "$tmp/slow/unzip"
printf '#!/bin/sh\necho >> "$RUNS"\nexec %s "$@"\n' "$(command -v unzip)" > "$tmp/counted/unzip"
printf '#!/bin/sh\n[ -f "$4" ] && echo pomelo\n' > "$tmp/pdf/pdftotext"
chmod +x "$tmp"/*/unzip "$tmp/pdf/pdftotext"
python3 - "$tmp/home" <<'ZIPS'
import sys, zipfile
for name, word in ("plan 1", "papaya"), ("plan [1]", "mango"), ("plan *", "cherry"), ("-plan", "quince"), ("plan \\[x", "lychee"):
    with zipfile.ZipFile(f"{sys.argv[1]}/{name}.docx", "w") as z: z.writestr("word/document.xml", f"<w:p><w:t>{word}</w:t></w:p>")
ZIPS
# Only link the parts that finding files uses.
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1) \
    tests/native/files_linux.c native/linux/base.c native/linux/desktop.c native/linux/dates.c native/linux/facts.c native/linux/texts.c -pthread -lm -o "$tmp/files"
XDG_CACHE_HOME="$tmp/cache" "$tmp/files" "$tmp/home" "$tmp"
