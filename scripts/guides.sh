#!/bin/sh
# Show how what Bloodcast draws is lined up: quiet lines join what stands at one place, loud ones show what only nearly does.
#
#   scripts/guides.sh                pictures of every state of the self-check, without a window, and a list of near misses
#   scripts/guides.sh de ar light    the same in these languages, or in the light look, side by side
#   scripts/guides.sh app            build an app that has them, dist/guides/Bloodcast.app. See docs/architecture.md
#
# It works in a copy, dist/guides/copy, and keeps it, so that only what changed is built anew.
set -eu
cd "$(dirname "$0")/.."
for how in "$@"; do
    # Each becomes a folder that is made anew.
    [ "$how" = app ] || [ "$how" = light ] || [ -f "languages/$how.po" ] || [ "$how" = en ] || { echo "guides.sh: no language $how" >&2; exit 2; }
done
root=$PWD
out=$root/dist/guides
copy=$out/copy
mkdir -p "$copy"
for part in package.blood package.lock src extensions native scripts assets languages licenses LICENSE THIRD_PARTY.md CHANGELOG.md tests/native; do
    mkdir -p "$copy/$(dirname "$part")"
    if [ -d "$part" ]; then rsync -a --delete "$part/" "$copy/$part/"; else cp "$part" "$copy/$part"; fi
done
cd "$copy"
python3 -B - <<'PY'
import pathlib, re
names = set()
for path in pathlib.Path("src").rglob("*.blood"):
    text = path.read_text(encoding="utf-8")
    # Whatever is short and could be a name: too many cost nothing here.
    names |= set(re.findall(r'"([a-z][a-z_0-9:]{1,24})"', text))
    for start in re.findall(r'"([a-z_]+_)\$', text):
        names |= {f"{start}{i}" for i in range(24)}
def put(path, old, new):
    path = pathlib.Path(path)
    text = path.read_text(encoding="utf-8")
    assert text.count(old) == 1, (path, old)
    path.write_text(text.replace(old, new), encoding="utf-8")
put("src/app/guides.blood", "const GUIDES: bool = false", "const GUIDES: bool = true")
put("src/app/guides.blood", 'const GUIDE_NAMES: str = ""', 'const GUIDE_NAMES: str = "' + ",".join(sorted(names)) + '"')
put("package.blood", '"native/mac/mark.m"', '"native/mac/mark.m", "native/mac/guides.m"')
PY
BLOODCAST_SIGN_ID=${BLOODCAST_SIGN_ID:--} scripts/make-app.sh
if [ "${1:-}" = app ]; then
    rm -rf "$out/Bloodcast.app"
    cp -R dist/Bloodcast.app "$out/Bloodcast.app"
    echo "built $out/Bloodcast.app"
    exit 0
fi
app=$copy/dist/Bloodcast.app/Contents/MacOS/bloodcast
clang -fobjc-arc -framework AppKit "$root/tests/ui/verify.m" -o "$out/verify"
# The windows of AppKit are drawn on their own: the self-check has no window.
python3 -B scripts/texts.py pack "$out/languages"
clang -fobjc-arc -framework AppKit -framework CoreText -framework CoreImage -framework QuartzCore -framework ImageIO -framework UniformTypeIdentifiers \
    tests/native/settings_guides.m native/mac/settings_page.m native/mac/settings_flow.m native/mac/settings_parts.m native/mac/settings_editor.m native/mac/guides.m native/mac/stage.m native/mac/mark.m native/mac/type.m native/mac/liquid.m native/mac/look.m -o "$out/settings"
[ $# -gt 0 ] || set -- en
for how in "$@"; do
    (
        # Two pictures may be the same here: from the right, the field finishes no names.
        rm -rf "$out/$how"
        mkdir -p "$out/$how/plain" "$out/$how/home"
        case $how in
            light) export BLOODCAST_LIGHT=1 ;;
            *) export BLOODCAST_LANGUAGE="$how" ;;
        esac
        HOME="$out/$how/home" CFFIXED_USER_HOME="$out/$how/home" BLOODCAST_HEADLESS=1 BLOODCAST_GUIDES="$out/$how" BLOODCAST_VERIFY_DIR="$out/$how/plain" \
            "$out/verify" "$app" "$out/$how/plain" >"$out/$how/log" 2>&1 || grep -q "^Unchanged frame" "$out/$how/log" || echo "$how: the self-check failed, see $out/$how/log" >&2
        rm -rf "$out/$how/home"
        mkdir -p "$out/$how/settings/plain"
        BLOODCAST_GUIDES="$out/$how/settings" "$out/settings" "$out/languages" "$how" "$out/$how/forms" "$out/$how/settings/plain" >>"$out/$how/log" 2>&1 || echo "$how: Settings failed, see $out/$how/log" >&2
        echo "$how: $(head -1 "$out/$how/list.txt"). Settings: $(head -1 "$out/$how/settings/list.txt"). Pictures and list.txt are in $out/$how"
    ) &
done
wait
# A tool that reads nothing finds nothing.
for part in header/search_row menu/#/label facts/#/value hints/#/words; do
    grep -q "words .*$part" "$out/$1/list.txt" || { echo "guides.sh: the words of $part were not read" >&2; exit 1; }
done
for how in "$@"; do
    for list in "$out/$how/list.txt" "$out/$how/settings/list.txt"; do
        head -1 "$list" | grep -q "among [1-9][0-9]* words, [1-9][0-9]* pictures and [1-9]" || { echo "guides.sh: something was not read, see $list" >&2; exit 1; }
    done
done
