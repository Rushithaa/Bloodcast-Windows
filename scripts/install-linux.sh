#!/bin/sh
# Install Bloodcast on Linux, or bring it up to date:
#
#     curl -fsSL https://raw.githubusercontent.com/ChloeVPin/Bloodcast/main/scripts/install-linux.sh | sh
#
# It takes the package for this system from the latest release, or puts Bloodcast into ~/.local where there is none or
# you may not install any. With BLOODCAST_FILES=FOLDER it takes the files from there.
set -eu
REPO=https://github.com/ChloeVPin/Bloodcast

stop() { echo "$*" >&2; exit 1; }
has() { command -v "$1" > /dev/null 2>&1; }
as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }

get() { # URL FILE
    if has curl; then curl -fsSL --retry 2 -o "$2" "$1"
    elif has wget; then wget -qO "$2" "$1"
    else stop "This needs curl or wget."; fi
}

latest() { # The version that $REPO/releases/latest leads to.
    if has curl; then curl -fsSLI -o /dev/null -w '%{url_effective}' "$REPO/releases/latest"
    else wget -S --spider "$REPO/releases/latest" 2>&1 | sed -n 's/^ *[Ll]ocation: *\([^ ]*\).*/\1/p' | tail -n 1; fi | tr -d '\r' | sed -n 's|.*/v\([0-9][0-9.]*\)$|\1|p'
}

into_home() {
    fetch tar.gz
    tar -xzf "$TMP/bloodcast.tar.gz" -C "$TMP"
    "$TMP"/bloodcast-*-linux-*/install.sh
}

fetch() { # KIND
    if [ -n "${BLOODCAST_FILES:-}" ]; then cp "$BLOODCAST_FILES"/bloodcast-*-linux-"$MACHINE.$1" "$TMP/bloodcast.$1"; return; fi
    VERSION=$(latest)
    [ -n "$VERSION" ] || stop "GitHub does not say which version is the latest. Try again in a moment, or see $REPO/releases"
    echo "Getting Bloodcast $VERSION"
    get "$REPO/releases/download/v$VERSION/bloodcast-$VERSION-linux-$MACHINE.$1" "$TMP/bloodcast.$1" || stop "The download failed. Try again, or see $REPO/releases"
}

# Everything is in here, so that half a download runs nothing.
main() {
    [ "$(uname -s)" = Linux ] || stop "This is for Linux. For a Mac, see $REPO#install"
    case $(uname -m) in
        x86_64|amd64) MACHINE=x86_64 ;;
        aarch64|arm64) MACHINE=aarch64 ;;
        *) stop "There is no Bloodcast for $(uname -m) yet, only for x86_64 and aarch64." ;;
    esac
    TMP=$(mktemp -d)
    trap 'rm -rf "$TMP"' EXIT
    # apt reads the package as a user of its own.
    chmod 755 "$TMP"
    # Whoever has it in ~/.local keeps it there, or there would be two.
    if [ -x "$HOME/.local/bin/bloodcast" ]; then into_home; return; fi
    if [ "$(id -u)" != 0 ] && ! has sudo; then into_home; return; fi
    if has rpm-ostree; then into_home; return; fi
    if has apt-get; then KIND=deb
    elif has dnf || has zypper; then KIND=rpm
    else into_home; return; fi
    if [ "$(id -u)" != 0 ] && ! sudo -n true 2> /dev/null && echo "Your password is needed to install it." && ! sudo true; then
        echo "Without it, Bloodcast goes into your home folder."
        into_home
        return
    fi
    fetch "$KIND"
    ! has bloodcast || bloodcast quit > /dev/null 2>&1 || true
    if [ "$KIND" = deb ]; then as_root apt-get install -y "$TMP/bloodcast.deb" || { as_root apt-get update || true; as_root apt-get install -y "$TMP/bloodcast.deb"; }
    elif has dnf; then as_root dnf install -y "$TMP/bloodcast.rpm"
    else as_root zypper --non-interactive install --allow-unsigned-rpm "$TMP/bloodcast.rpm"; fi
    echo "Bloodcast is installed. Open it from your apps, or run bloodcast"
}

main "$@"
