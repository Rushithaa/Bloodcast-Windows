#!/bin/sh
# Build every form of the app icon from assets/Bloodcast.icon. Only needed after changing it.
#
# Needs Macbuild (https://github.com/ChloeVPin/Macbuild). ICTOOL can name Icon Composer's ictool.
set -eu
cd "$(dirname "$0")/.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
SET="$TMP/Bloodcast.iconset"
mkdir "$SET"
clang -fobjc-arc -framework AppKit scripts/make-icon.m -o "$TMP/make-icon"

# draw RENDITION BODY SIZE OUT: BODY pixels of icon on a SIZE pixel canvas.
draw() {
    set -- "$@" "$TMP/body.png"
    if [ -n "${ICTOOL:-}" ]; then run() { "$ICTOOL" "$@"; }; else run() { macbuild ictool "$@"; }; fi
    run assets/Bloodcast.icon --export-image --output-file "$5" --platform macOS --rendition "$1" \
        --width "$2" --height "$2" --scale 1 >/dev/null
    "$TMP/make-icon" "$5" "$3" "$4"
}
draw Default 14 16 "$SET/icon_16x16.png"
draw Default 26 32 "$SET/icon_32x32.png"
draw Default 52 64 "$SET/icon_32x32@2x.png"
draw Default 104 128 "$SET/icon_128x128.png"
draw Default 206 256 "$SET/icon_256x256.png"
draw Default 412 512 "$SET/icon_512x512.png"
draw Default 824 1024 "$SET/icon_512x512@2x.png"
cp "$SET/icon_32x32.png" "$SET/icon_16x16@2x.png"
cp "$SET/icon_256x256.png" "$SET/icon_128x128@2x.png"
cp "$SET/icon_512x512.png" "$SET/icon_256x256@2x.png"
iconutil -c icns "$SET" -o assets/Bloodcast.icns
cp "$SET/icon_512x512.png" assets/icon.png
python3 -B scripts/pack-pictures.py assets/Bloodcast.icns
echo "wrote assets/Bloodcast.icns and icon.png"

# The icon in each style of macOS, for the About page.
mkdir -p assets/icons
style() {
    out=$1 look=$2
    shift 2
    if [ -n "${ICTOOL:-}" ]; then run() { "$ICTOOL" "$@"; }; else run() { macbuild ictool "$@"; }; fi
    run assets/Bloodcast.icon --export-image --output-file "assets/icons/$out.png" --platform macOS --rendition "$look" \
        --width 80 --height 80 --scale 2 "$@" >/dev/null
}
style Light Default
style Dark Dark
style ClearLight ClearLight
style ClearDark ClearDark
style Tinted TintedLight --tint-color 0.97 --tint-strength 0.8
python3 -B scripts/pack-pictures.py assets/icons/*.png
echo "wrote assets/icons"

# The layered Liquid Glass icon. It is kept in the project, so building the app needs no Xcode.
macbuild icon assets/Bloodcast.icon "$TMP/layered"
# With Bloodcast's red, which macOS gives the controls of those who chose no color. It is INK_BRAND in src/drawing/art.blood.
clang -framework Foundation -framework CoreGraphics scripts/add-color.m -o "$TMP/add-color"
"$TMP/add-color" "$TMP/layered/Assets.car" "$PWD/assets/Assets.car" AccentColor C8152F
echo "wrote assets/Assets.car"
