#!/bin/sh
# Checks which tool each desktop gets a picture from, with stand-ins for the tools that only note what they are told. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1 xcb) \
    tests/native/wallpaper_linux.c native/linux/base.c -pthread -lm -o "$tmp/wallpaper"
mkdir "$tmp/tools" "$tmp/a folder"
for tool in gsettings plasma-apply-wallpaperimage swaymsg feh; do
    cat > "$tmp/tools/$tool" <<END
#!/bin/sh
[ ! -e "$tmp/hangs" ] || exec sleep 20
echo "$tool \$*" >> "$tmp/told"
[ ! -e "$tmp/fails" ]
END
    chmod +x "$tmp/tools/$tool"
done
PATH=$tmp/tools:/usr/bin:/bin "$tmp/wallpaper" "$tmp"
