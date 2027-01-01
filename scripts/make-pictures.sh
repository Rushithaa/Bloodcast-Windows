#!/bin/sh
# make-pictures.sh FRAMES [OUT]: make the pictures in docs/ from those that the self-check took of its windows. With OUT they
# go there, and it fails when one in docs/ shows an older look. A release does that, so none goes out with old pictures.
set -eu
FROM=$(cd "$1" && pwd)
cd "$(dirname "$0")/.."
OUT=${2:-docs}
mkdir -p "$OUT"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
clang -fobjc-arc -framework AppKit scripts/make-pictures.m -o "$TMP/make-pictures"
OLD=0
while read -r NAME FRAME; do
    CODE=0
    if [ "$OUT" = docs ]; then "$TMP/make-pictures" "$FROM/$FRAME-window.png" "docs/$NAME.png"
    else "$TMP/make-pictures" "$FROM/$FRAME-window.png" "$OUT/$NAME.png" "docs/$NAME.png" || CODE=$?; fi
    case $CODE in
        0) ;;
        3) OLD=1; echo "docs/$NAME.png shows an older look" ;;
        *) echo "make-pictures.sh: no picture of $FRAME" >&2; exit 1 ;;
    esac
done <<'PICTURES'
screenshot 01-pointed
clipboard 05-clipboard
settings 12-clipboard
PICTURES
exit $OLD
