#!/bin/sh
# Checks scripts/install-linux.sh with made-up commands in place of the system's. Nothing is downloaded or installed.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/bin" "$tmp/home"
export LOG="$tmp/log"
made_up() { { echo '#!/bin/sh'; cat; } > "$tmp/bin/$1"; chmod +x "$tmp/bin/$1"; }
made_up uname <<'END'
case ${1:-} in -m) echo x86_64 ;; *) echo Linux ;; esac
END
made_up curl <<'END'
case "$*" in
    *url_effective*) echo "https://github.com/x/releases/tag/v9.8.7"; exit ;;
    *) [ "$FAILS" != download ] || exit 22 ;;
esac
while [ $# -gt 1 ]; do [ "$1" != -o ] || echo package > "$2"; shift; done
END
made_up sudo <<'END'
[ "$1" != -n ] || shift
exec "$@"
END
made_up apt-get <<'END'
echo "$1" >> "$LOG"
case " $FAILS " in *" $1 "*) exit 100 ;; esac
END

# What fails, whether it ends well, and what apt was asked for.
try() {
    : > "$LOG"
    ended=well
    FAILS="$1" HOME="$tmp/home" PATH="$tmp/bin:/usr/bin:/bin" sh scripts/install-linux.sh > "$tmp/said" 2>&1 || ended=badly
    asked=$(tr '\n' ' ' < "$LOG")
    said=no
    ! grep -q "Bloodcast is installed" "$tmp/said" || said=yes
    [ "$ended $said $asked" = "$2" ] || { echo "FAIL install: with \"$1\" failing it ended $ended, said $said, asked apt for $asked"; exit 1; }
}
try "" "well yes install "
try "download" "badly no "
try "install" "badly no install update install "
# A source of packages that is broken must not stand in the way, nor pass for an installed Bloodcast.
try "install update" "badly no install update install "
echo "ok   install: it says that Bloodcast is installed only when it is"
