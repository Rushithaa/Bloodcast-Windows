#!/bin/sh
# Small checks of the native code for a Mac that need no app: they open no window that can be seen and change nothing on this Mac.
# Only `files` makes a folder in the home folder, and deletes it.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# With names, as in `tests/native/run.sh films drag`, only those are built and run.
only=" $* "
wanted() { [ "$only" = "  " ] || case $only in *" $1 "*) ;; *) return 1 ;; esac; }
for one; do grep -Eq "^build (.*/)?$one |^for one in .*\b$one\b|^ *run $one " tests/native/run.sh || { echo "There is no check called $one." >&2; exit 2; }; done
# `talk` starts `naughty`.
case $only in *" talk "*) only="$only naughty " ;; esac
# Their code asks how new macOS is. They run a second time as on macOS 15, named `settings_15` and so on.
older=" settings allow liquid glass films app "
# build NAME WHAT...: notes what clang is to compile. NAME is the file it makes in $tmp.
build() {
    case $older in *" $1 "*) set -- "$@" -mmacosx-version-min=15.0 tests/native/as_macos15.m ;; esac
    wanted "$(basename "$1")" && echo "$@" >> "$tmp/builds" || true
}
# run NAME COMMAND...: begins a check beside the others. `told` waits for them.
run() {
    name=$1
    shift
    # Both halves of `talk` are one program.
    case $name in talk_lock|talk_talk) wanted talk || return 0 ;; *) wanted "$name" || return 0 ;; esac
    begin "$name" "$@"
    case $older in *" $name "*) begin "${name}_15" env BLOODCAST_MACOS_15=1 "$@" ;; esac
}
begin() {
    name=$1
    shift
    names="$names $name"
    printf '%s\n' "$@" > "$tmp/$name.args"
    { code=0; "$@" > "$tmp/$name.said" 2>&1 || code=$?; echo $code > "$tmp/$name.code"; } &
}
# Runs the check NAME again with nothing beside it.
alone() (
    name=$1 IFS='
'
    set -f
    set -- $(cat "$tmp/$name.args")
    code=0
    "$@" > "$tmp/$name.said" 2>&1 || code=$?
    echo $code > "$tmp/$name.code"
)
# Waits for all that run, and shows what each said, those that failed at the end.
told() {
    wait
    for name in $names; do
        # The Macs of GitHub are slow, and many checks look at how long something took. What is wrong fails alone as well.
        for _ in 1 2; do
            [ -n "${CI:-}" ] && [ "$(cat "$tmp/$name.code")" != 0 ] || break
            echo "once more, alone: $name, after: $(tail -n 1 "$tmp/$name.said")"
            alone "$name"
        done
        if [ "$(cat "$tmp/$name.code")" = 0 ]; then cat "$tmp/$name.said"; else failed="$failed $name"; fi
    done
    names=
}
names= failed=
: > "$tmp/builds"

python3 scripts/texts.py pack "$tmp/languages"
python3 scripts/texts.py permissions "$tmp/said"
find "$tmp/said" -name InfoPlist.strings -exec plutil -lint -s {} +
mac="-fobjc-arc -framework AppKit"
build layouts $mac -framework Carbon tests/native/layouts.m
build date_words -fobjc-arc -framework Foundation tests/native/date_words.m
build menu_bar $mac -framework CoreText tests/native/menu_bar.m native/mac/type.m
build settings $mac -framework CoreText -framework CoreImage -framework QuartzCore -framework UniformTypeIdentifiers tests/native/settings.m native/mac/settings_page.m native/mac/settings_flow.m native/mac/settings_parts.m native/mac/settings_editor.m native/mac/type.m native/mac/liquid.m native/mac/look.m native/mac/stage.m native/mac/mark.m
build films $mac -framework QuartzCore -framework AVFoundation tests/native/films.m native/mac/films.m
build liquid $mac -framework QuartzCore tests/native/liquid.m native/mac/liquid.m
build glass $mac -framework QuartzCore tests/native/glass.m native/mac/glass.m native/mac/liquid.m
build Look.app/Contents/MacOS/look $mac -framework QuartzCore tests/native/look.m native/mac/look.m
build drag $mac -framework CoreText -framework ImageIO -framework UniformTypeIdentifiers tests/native/drag.m native/mac/drag.m native/mac/type.m
build guides $mac -framework CoreText -framework ImageIO -framework QuartzCore tests/native/guides.m native/mac/type.m
build sharp $mac tests/native/sharp.m native/mac/sharp.m
build icons $mac -framework UniformTypeIdentifiers tests/native/icons.m
build kept $mac -framework Metal tests/native/kept.m
build swing -Wall -Wextra -Werror tests/native/swing.c native/linux/liquid.c
build optics -std=gnu2x -Wall -Wextra -Werror tests/native/optics.c native/linux/glass.c
# What waits for another app, a disk or a server that does not answer. All of these are made up.
hangs="$mac -Wno-deprecated-declarations -framework ApplicationServices"
build windows $hangs tests/native/windows.m native/mac/windows.m
build front $hangs tests/native/front.m native/mac/front.m
build selected $hangs -framework Carbon tests/native/selected.m native/mac/selected.m
build clipboard $hangs -framework ImageIO tests/native/clipboard.m native/mac/clipboard.m native/mac/kept_copy.m
build events $mac -framework EventKit tests/native/events.m native/mac/events.m
build facts $hangs -framework UniformTypeIdentifiers tests/native/facts.m native/mac/facts.m
build menusearch $hangs tests/native/menusearch.m
build fetch $hangs -framework Security tests/native/fetch.m native/mac/fetch.m native/mac/upload.m
build upload $hangs -framework Security -framework ImageIO -framework UniformTypeIdentifiers tests/native/upload.m native/mac/upload.m native/mac/fetch.m native/mac/talk.m native/mac/altered.m
build signin -std=gnu2x -Wall -Wextra -Werror tests/native/signin.c
build market -Wall -Wextra -Werror tests/native/market.c
build runs $mac tests/native/runs.m
build talk_linux -std=gnu23 -Wall -Wextra -Werror tests/native/talk_linux.c native/linux/talk.c
build files $mac -framework QuickLookThumbnailing -framework QuickLookUI -framework UniformTypeIdentifiers -framework Vision -framework CoreServices -Wl,-undefined,dynamic_lookup tests/native/files.m
build texts $mac -framework QuickLookThumbnailing -framework QuickLookUI -framework UniformTypeIdentifiers -framework Vision -framework CoreServices -Wl,-undefined,dynamic_lookup tests/native/files.m
build wallpaper $mac -framework ImageIO tests/native/wallpaper.m native/mac/wallpaper.m
build allow_place -Wall -Wextra -Werror tests/native/allow_place.c
build allow $mac -framework QuartzCore -framework CoreText tests/native/allow.m native/mac/allow.m native/mac/allow_scene.m native/mac/type.m
build app $hangs -framework Carbon -framework Metal -framework QuartzCore -framework ServiceManagement -framework UniformTypeIdentifiers tests/native/app.m native/mac/type.m
build parts $mac -framework QuartzCore -framework CoreServices -framework IOKit -framework SystemConfiguration tests/native/parts.m native/mac/places.m native/mac/meaning.m native/mac/machine.m native/mac/switches.m native/mac/held.m native/mac/photograph.m
build opening $mac -framework Metal -framework QuartzCore -framework CoreText tests/native/opening.m native/mac/type.m
build One.app/Contents/MacOS/one $mac tests/native/one.m
build converse -Wall -Wextra -Werror tests/native/converse.c
build heard -std=gnu2x -Wall -Wextra -Werror -fsanitize=address,undefined tests/native/heard.c
build told -Wall -Wextra -Werror tests/native/told.c
build digest -std=gnu2x -Wall -Wextra -Werror tests/native/digest.c
build sealed -std=gnu2x -Wall -Wextra -Werror tests/native/sealed.c
build kept_copies -std=gnu2x -Wall -Wextra -Werror -fsanitize=address,undefined tests/native/kept_copies.c
build keychain $mac -framework Security tests/native/keychain.m
build backup -fobjc-arc -framework AppKit -lAppleArchive tests/native/backup.m native/mac/backup.m
build emoji $mac -framework CoreText tests/native/emoji.m native/mac/emoji.m
build intel_mac $mac -Wno-deprecated-declarations -framework Metal tests/native/intel_mac.m
build naughty -Wall -Wextra tests/native/naughty.c
build altered $mac -framework ImageIO -framework UniformTypeIdentifiers tests/native/altered.m native/mac/altered.m
build talk $mac -framework ImageIO -framework UniformTypeIdentifiers tests/native/talk.m native/mac/talk.m native/mac/upload.m
build system $hangs -framework AudioToolbox -framework CoreAudio tests/native/system.m native/mac/system.m
build sounds $hangs -framework AudioToolbox -framework CoreAudio tests/native/sounds.m native/mac/system.m
mkdir -p "$tmp/One.app/Contents/MacOS" "$tmp/Look.app/Contents/MacOS" "$tmp/Look.app/Contents/Resources"
cp assets/Assets.car "$tmp/Look.app/Contents/Resources/"
plutil -create xml1 "$tmp/Look.app/Contents/Info.plist"
for pair in CFBundleExecutable=look CFBundleIdentifier=io.github.chloevpin.bloodcast.look.$$ CFBundlePackageType=APPL "$(sed -n 's/.*<key>\(NSAccentColorName\)<.key><string>\(.*\)<.string>/\1=\2/p' scripts/make-app.sh)"; do
    plutil -insert "${pair%%=*}" -string "${pair#*=}" "$tmp/Look.app/Contents/Info.plist"
done
# Four at once, for a Mac with 8 GB that runs the unit tests beside this. Each is compiled, also after one that fails, and what
# clang says about one stays together.
TMP=$tmp xargs -L 1 -P 4 sh -c 'name=$1; shift
    code=0; said=$(clang "$@" -o "$TMP/$name" 2>&1) || code=1
    [ -z "$said" ] || printf "%s\n" "$said"
    [ $code = 0 ] || echo "FAIL  $name does not compile"
    exit $code' build < "$tmp/builds"

look() {
    look="$tmp/Look.app/Contents/MacOS/look" code=0
    "$look" -AppleAccentColor 3 62BA46 0 || code=1
    "$look" -AppleAccentColor 2 FFC600 0 || code=1
    # What this Mac is set to is no matter here, so the color of Bloodcast is only looked at where none was chosen.
    defaults read -g AppleAccentColor >/dev/null 2>&1 || "$look" C8152F 1 || code=1
    # Where the check kept how clear glass is.
    defaults delete "io.github.chloevpin.bloodcast.look.$$" >/dev/null 2>&1 || true
    rm -f "$HOME/Library/Preferences/io.github.chloevpin.bloodcast.look.$$.plist"
    return $code
}
# These mostly wait, and look at how long something took. So nothing that works hard runs beside them.
run install tests/native/install.sh
mkdir "$tmp/market-test" "$tmp/one-test"
run one "$tmp/One.app/Contents/MacOS/one" "$tmp/one-test"
run market "$tmp/market" "$tmp/market-test"
mkdir "$tmp/texts-home"
run texts env CFFIXED_USER_HOME="$tmp/texts-home" "$tmp/texts" texts
for one in altered files converse wallpaper windows front selected clipboard events facts menusearch fetch upload signin runs system sounds allow app parts; do run $one "$tmp/$one"; done
told
mkdir "$tmp/copies-test"
run kept_copies "$tmp/kept_copies" "$tmp/copies-test"
mkdir "$tmp/keychain-test" "$tmp/backup-test"
run keychain "$tmp/keychain" "$tmp/keychain-test"
run backup "$tmp/backup" "$tmp/backup-test"
for one in emoji intel_mac layouts date_words liquid glass drag sharp guides icons kept swing optics told heard digest sealed allow_place opening; do run $one "$tmp/$one"; done
# The largest picture of the icon was in there twice, nearly a megabyte that everyone downloads. See scripts/add-color.m.
run catalog sh -c '[ "$(wc -c < assets/Assets.car)" -lt 100000 ] && echo "ok   the icon is in the app once" || { echo "FAIL assets/Assets.car has finished pictures again, see scripts/add-color.m"; exit 1; }'
run look look
run menu_bar "$tmp/menu_bar" "$tmp/languages"
run settings "$tmp/settings" "$tmp/languages"
mkdir "$tmp/talk-home"
run talk_linux "$tmp/talk_linux" "$tmp/talk-home"
for half in lock talk; do run "talk_$half" "$tmp/talk" "$tmp/naughty" $half; done
run films sh -c 'CFFIXED_USER_HOME=$(mktemp -d "$1/home.XXXXXX") exec "$1/films"' films "$tmp"
told
[ -n "$failed" ] || exit 0
for name in $failed; do
    cat "$tmp/$name.said"
    echo "FAIL  $name ended with code $(cat "$tmp/$name.code")"
done
exit 1
