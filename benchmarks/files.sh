#!/bin/sh
# Measures the own list of files against Spotlight, with the code of the app.
#   benchmarks/files.sh FOLDER WORD...   in a folder of the home folder
#   benchmarks/files.sh --made-up COUNT  in a new folder with so many files, without Spotlight, which looks at none of them
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
clang -O2 -fobjc-arc -framework AppKit -framework QuickLookThumbnailing -framework QuickLookUI -framework UniformTypeIdentifiers -framework Vision -framework CoreServices -Wl,-undefined,dynamic_lookup benchmarks/files.m -o "$tmp/files"
if [ "${1:-}" = --made-up ]; then
    mkdir "$tmp/home"
    "$tmp/files" "$tmp/home" make "${2:?how many}"
    "$tmp/files" "$tmp/home" alone report "summer garden" 4711 invo "budget pdf" xqzt
else
    folder=${1:?a folder, or --made-up and how many}
    shift
    "$tmp/files" "$folder" both "$@"
fi
