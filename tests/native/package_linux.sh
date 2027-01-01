#!/bin/sh
# Checks the Linux package files after scripts/make-linux.sh: the home install with a path that has signs, and what the packages recommend for reading documents.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tarfile=$(ls dist/bloodcast-*-linux-*.tar.gz | head -n 1)
tar -xzf "$tarfile" -C "$tmp"
home="$tmp/home&odd %x"
mkdir -p "$home"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; HOME="$home" "$tmp"/bloodcast-*-linux-*/install.sh > /dev/null)
desktop="$home/.local/share/applications/bloodcast.desktop"
bin="$home/.local/bin/bloodcast"
escaped=$(printf '%s' "$bin" | sed 's/%/%%/g')
grep -Fxq "Exec=\"$escaped\" %u" "$desktop"
echo "ok   package: a home folder with signs is written into the desktop file"
# What an older version left must not stay beside the new one.
mkdir -p "$home/.local/share/bloodcast/languages" "$home/.local/share/doc/bloodcast" "$home/.config/autostart"
printf 'old\n' > "$home/.local/share/bloodcast/languages/old-version"
printf 'old\n' > "$home/.local/share/doc/bloodcast/old-version"
printf 'old\n' > "$home/.config/autostart/bloodcast.desktop"
printf '#!/bin/sh\nexit 0\n' > "$bin"
chmod +x "$bin"
printf 'Exec=/usr/bin/old\n' > "$desktop"
mkdir -p "$home/.config/bloodcast"
printf 'keep\n' > "$home/.config/bloodcast/settings"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; HOME="$home" "$tmp"/bloodcast-*-linux-*/install.sh > /dev/null)
[ ! -e "$home/.local/share/bloodcast/languages/old-version" ]
[ ! -e "$home/.local/share/doc/bloodcast/old-version" ]
[ "$(wc -c < "$bin")" -gt 100000 ]
[ "$(grep -c '^Exec=' "$desktop")" = 3 ]
grep -Fxq "Exec=\"$escaped\" %u" "$desktop"
grep -Fxq "Exec=\"$escaped\" settings" "$desktop"
grep -Fxq "Exec=\"$escaped\" quit" "$desktop"
echo "ok   package: installing over an older version removes what it no longer ships"
# And once more, as an install run twice.
printf '#!/bin/sh\nexit 0\n' > "$bin"
chmod +x "$bin"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; HOME="$home" "$tmp"/bloodcast-*-linux-*/install.sh > /dev/null)
[ "$(grep -c '^Exec=' "$desktop")" = 3 ]
[ "$(wc -c < "$bin")" -gt 100000 ]
echo "ok   package: installing twice leaves one copy and one desktop entry"
mkdir "$tmp/few"
printf '#!/bin/sh\necho "libcurl-gnutls.so.4 (libc6) => /lib/x"; echo "libgdk_pixbuf-2.0.so.0 (libc6) => /lib/x"\n' > "$tmp/few/ldconfig"
chmod +x "$tmp/few/ldconfig"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; PATH="$tmp/few:$PATH" HOME="$home" "$tmp"/bloodcast-*-linux-*/install.sh > "$tmp/said")
[ "$(grep -c '^Without' "$tmp/said")" = 1 ] && grep -q '^Without librsvg' "$tmp/said"
echo "ok   package: the home install says what it does without"
# Taking it away says goodbye to the desktop and leaves the settings.
printf '#!/bin/sh\nprintf "%%s\\n" "$1" >> "$LOG"\nexit 0\n' > "$bin"
chmod +x "$bin"
(unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; HOME="$home" LOG="$tmp/remove.log" "$tmp"/bloodcast-*-linux-*/install.sh --remove > /dev/null)
[ ! -e "$bin" ] && [ ! -e "$desktop" ]
[ ! -e "$home/.local/share/icons/hicolor/512x512/apps/bloodcast.png" ]
[ ! -e "$home/.local/share/icons/hicolor/symbolic/apps/bloodcast-symbolic.svg" ]
[ ! -e "$home/.local/share/doc/bloodcast" ] && [ ! -e "$home/.local/share/bloodcast" ]
[ ! -e "$home/.config/autostart/bloodcast.desktop" ]
[ -f "$home/.config/bloodcast/settings" ]
grep -Fxq -- --give-back "$tmp/remove.log"
echo "ok   package: removal takes the program, icons, documents and desktop files, and keeps settings"
deb=$(ls dist/bloodcast-*-linux-*.deb | head -n 1)
dpkg-deb -f "$deb" Recommends | tr ',' '\n' | grep -qw unzip
dpkg-deb -f "$deb" Recommends | tr ',' '\n' | grep -qw poppler-utils
dpkg-deb -f "$deb" Recommends | tr ',' '\n' | grep -qw webp-pixbuf-loader
echo "ok   package: the deb recommends unzip, poppler-utils and what reads WebP"
rpmfile=$(ls dist/bloodcast-*-linux-*.rpm | head -n 1)
rpm -qp --recommends "$rpmfile" > "$tmp/rpm-recommends"
grep -qw unzip "$tmp/rpm-recommends"
grep -qw poppler-utils "$tmp/rpm-recommends"
for one in gdk-pixbuf2 librsvg2 webp-pixbuf-loader; do grep -qw "$one" "$tmp/rpm-recommends"; done
echo "ok   package: the rpm recommends unzip, poppler-utils and what reads pictures"
