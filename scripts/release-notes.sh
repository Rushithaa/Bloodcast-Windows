#!/bin/sh
# Print the changelog section of version $1. Fails when there is none.
set -eu
cd "$(dirname "$0")/.."
NOTES=$(awk -v want="## ${1:?usage: release-notes.sh VERSION}" '/^## /{on = $0 == want; next} on' CHANGELOG.md | sed '/./,$!d')
[ -n "$NOTES" ] || { echo "release-notes.sh: CHANGELOG.md has no section $1" >&2; exit 1; }
echo "$NOTES"
