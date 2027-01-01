#!/bin/sh
# Checks how a file is chosen, through the portal and without one, on a bus of its own with stand-ins for both. It needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs -Ibuild/protocols $(pkg-config --cflags dbus-1 xcb xkbcommon) \
    tests/native/forms_linux.c native/linux/base.c native/linux/bus.c native/linux/launch.c -pthread -lm $(pkg-config --libs dbus-1) -o "$tmp/forms"
mkdir "$tmp/tools"
cat > "$tmp/tools/zenity" <<END
#!/bin/sh
echo "\$@" > "$tmp/asked"
echo /tmp/from-a-program.json
END
chmod +x "$tmp/tools/zenity"
PATH=$tmp/tools:$PATH WAYLAND_DISPLAY=none XDG_RUNTIME_DIR=$tmp dbus-run-session -- "$tmp/forms" "$tmp/asked"
