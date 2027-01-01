#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
case "${1:-}" in
    headless|native) mode=$1 ;;
    *) echo "Usage: $0 headless|native" >&2; exit 2 ;;
esac
mkdir -p dist
frames=$(mktemp -d "$PWD/dist/$mode.XXXXXX")
echo "UI output: $frames"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Build the working sources, including uncommitted changes, without replacing the running app.
# The folder stays, so that the next time only what changed is built: 8 seconds instead of 50.
build="$PWD/dist/.ui"
mkdir -p "$build"
rsync -a --delete --exclude /dist --exclude /bloodcast package.blood package.lock src extensions native scripts assets languages licenses LICENSE THIRD_PARTY.md CHANGELOG.md "$build/"
(cd "$build" && BLOODCAST_SIGN_ID=- scripts/make-app.sh)
# A copy, for the next build may begin while this one is still looked at.
cp -R "$build/dist/Bloodcast.app" "$tmp/"
app="$tmp/Bloodcast.app/Contents/MacOS/bloodcast"
mkdir "$tmp/home"
if [ "$mode" = native ]; then
    HOME="$tmp/home" CFFIXED_USER_HOME="$tmp/home" BLOODCAST_HEADLESS=0 BLOODCAST_VERIFY_DIR="$frames" "$app"
else
    clang -fobjc-arc -framework AppKit tests/ui/verify.m -o "$tmp/verify"
    # An extension that signs in to a service of our own and sends it a file, in earnest.
    clang -Wall -Wextra tests/ui/service.c -o "$tmp/service"
    "$tmp/service" "$tmp/port" &
    service=$!
    trap 'kill $service; wait $service 2>/dev/null || true; rm -rf "$tmp"' EXIT
    while [ ! -s "$tmp/port" ]; do kill -0 $service; sleep 0.05; done
    mkdir -p "$tmp/home/Documents"
    for one in days tester; do
        mkdir -p "$tmp/home/.bloodcast/extensions/$one"
        for file in about.txt recipe.txt; do sed "s/PORT/$(cat "$tmp/port")/" "tests/ui/$one/$file" > "$tmp/home/.bloodcast/extensions/$one/$file"; done
    done
    echo "a leaf" | tr -d '\n' > "$tmp/home/Documents/leaf.txt"
    HOME="$tmp/home" CFFIXED_USER_HOME="$tmp/home" BLOODCAST_SERVICE=$(cat "$tmp/port") BLOODCAST_HEADLESS=1 BLOODCAST_VERIFY_DIR="$frames" "$tmp/verify" "$app" "$frames"
fi
