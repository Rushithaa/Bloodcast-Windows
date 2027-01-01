#!/bin/sh
# Build Bloodcast and wrap it in dist/Bloodcast.app.
#
#   scripts/make-app.sh           for this Mac
#   scripts/make-app.sh x86_64    for a Mac with Intel, or arm64 for one with Apple silicon
#
# It is signed ad hoc unless BLOODCAST_SIGN_ID names a signing identity. macOS ties the permission
# to paste to the signature, so an ad hoc build has to be allowed again after every rebuild.
# BLOODCAST_SIGN_KEYCHAIN is the keychain file with that identity, when it is in none that macOS searches.
#
# The hardened runtime keeps other programs from loading code into Bloodcast and borrowing its
# permissions. The entitlements let the system actions talk to Finder and System Events,
# and the view of upcoming events ask for the calendar.
set -eu
cd "$(dirname "$0")/.."
ARCH=${1:-$(uname -m)}
VERSION=$(sed -n 's/^ *version: "\(.*\)"$/\1/p' package.blood)
[ -n "$VERSION" ] || { echo "make-app.sh: package.blood has no version" >&2; exit 1; }
# The packages named in package.lock, checked against its hashes. Quick when they are there already.
blood pkg fetch
# The oldest macOS that Bloodcast runs on, for the executable and for Info.plist below.
export MACOSX_DEPLOYMENT_TARGET=15.0
case $ARCH in
    arm64) BUILT=bloodcast; blood build --release --opt s ;;
    # Blood 0.0.23 can only link this as one piece.
    x86_64) BUILT=bloodcast-intel; blood build --release --opt s --target x86_64-apple-macosx15.0 --lto=full -o $BUILT ;;
    *) echo "usage: make-app.sh [arm64|x86_64]" >&2; exit 2 ;;
esac
APP=dist/Bloodcast.app
sign() {
    codesign --force --options runtime ${BLOODCAST_SIGN_KEYCHAIN:+--keychain "$BLOODCAST_SIGN_KEYCHAIN"} --sign "${BLOODCAST_SIGN_ID:--}" "$@"
}
# Start from nothing: a file left from an older build would be signed and shipped too.
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BUILT" "$APP/Contents/MacOS/bloodcast"
# The small program that follows the recipes of extensions.
scripts/make-recipe.sh "$APP/Contents/MacOS/recipe" "$ARCH"
sign "$APP/Contents/MacOS/recipe"
cp assets/Bloodcast.icns "$APP/Contents/Resources/Bloodcast.icns"
cp LICENSE THIRD_PARTY.md "$APP/Contents/Resources/"
# What’s New shows it when GitHub can’t be reached.
cp CHANGELOG.md "$APP/Contents/Resources/"
cp -R licenses "$APP/Contents/Resources/"
python3 scripts/texts.py pack "$APP/Contents/Resources/languages"
python3 scripts/texts.py permissions "$APP/Contents/Resources"
# What a click on the icon in Settings, About goes through.
cp -R assets/icons "$APP/Contents/Resources/"
# The layered icon that macOS shows since 26. The .icns is for macOS 15 and for tools that only read that.
cp assets/Assets.car "$APP/Contents/Resources/Assets.car"
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>bloodcast</string>
    <key>CFBundleIconFile</key><string>Bloodcast</string>
    <key>CFBundleIconName</key><string>AppIcon</string>
    <key>CFBundleIdentifier</key><string>io.github.chloevpin.bloodcast</string>
    <key>CFBundleDevelopmentRegion</key><string>en</string>
    <key>CFBundleLocalizations</key><array><string>en</string>$(for PO in languages/*.po; do [ ! -e "$PO" ] || printf '<string>%s</string>' "$(basename "$PO" .po)"; done)</array>
    <key>CFBundleName</key><string>Bloodcast</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$VERSION</string>
    <key>CFBundleURLTypes</key><array><dict><key>CFBundleURLName</key><string>io.github.chloevpin.bloodcast</string><key>CFBundleURLSchemes</key><array><string>bloodcast</string></array></dict></array>
    <key>CFBundleVersion</key><string>$VERSION</string>
    <key>LSMinimumSystemVersion</key><string>$MACOSX_DEPLOYMENT_TARGET</string>
    <key>LSUIElement</key><true/>
    <key>NSAccentColorName</key><string>AccentColor</string>
    <key>NSAppleEventsUsageDescription</key><string>Bloodcast uses this for the system actions you choose, such as Empty Trash, Dark Mode and Restart.</string>
    <key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
    <key>NSCalendarsFullAccessUsageDescription</key><string>Bloodcast shows your upcoming events. It only reads them, and keeps nothing.</string>
    <key>NSDesktopFolderUsageDescription</key><string>Bloodcast shows your files and screenshots, and reads the text in screenshots on this Mac.</string>
    <key>NSDocumentsFolderUsageDescription</key><string>Bloodcast shows your files and screenshots, and reads the text in screenshots on this Mac.</string>
    <key>NSDownloadsFolderUsageDescription</key><string>Bloodcast shows your files and screenshots, and reads the text in screenshots on this Mac.</string>
    <key>NSLocalNetworkUsageDescription</key><string>Your extensions can talk to devices in your network, such as lamps.</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSSupportsAutomaticGraphicsSwitching</key><true/>
</dict>
</plist>
PLIST
sign --entitlements scripts/bloodcast.entitlements "$APP"
codesign --verify --strict "$APP"
echo "built $APP $VERSION for $ARCH"
