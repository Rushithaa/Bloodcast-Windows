#!/bin/sh
# Build the program that follows the recipes of extensions: make-recipe.sh FILE [x86_64]
set -eu
TO=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
cd "$(dirname "$0")/../extensions"
if [ "${2:-}" = x86_64 ] && [ "$(uname)" = Darwin ]; then
    blood build recipe.main -o "$TO" --opt z --target x86_64-apple-macosx15.0 --lto=full
else
    blood build recipe.main -o "$TO" --opt z
fi
case "$(uname)" in
    Darwin) strip -x "$TO" 2>/dev/null ;;
    Linux) strip "$TO" ;;
esac
