#!/bin/sh
# Checks how the sound devices of Linux are listed and chosen, with made-up tools in place of those of PipeWire and PulseAudio. The sound of
# this computer stays as it is, and it needs no desktop.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc=${CC:-$(command -v clang-21 || command -v clang-20 || command -v clang-19 || echo clang)}
# shellcheck disable=SC2046
"$cc" -std=gnu23 -Wall -Wextra -fsanitize=address -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,muldefs $(pkg-config --cflags dbus-1 xcb) \
    tests/native/sounds_linux.c native/linux/sounds.c native/linux/system.c native/linux/base.c native/linux/bus.c -pthread -lm $(pkg-config --libs dbus-1) -o "$tmp/sounds"
failed=0
# made FOLDER TOOL: a tool that prints what comes in here. Each notes how it was called.
made() {
    mkdir -p "$tmp/$1"
    { printf '#!/bin/sh\necho "%s $*" >> "%s/calls"\n' "$2" "$tmp"; cat; } > "$tmp/$1/$2"
    chmod +x "$tmp/$1/$2"
}
# expect WHAT FOLDER ARGUMENTS... -- ANSWER CALLS
expect() {
    what=$1 folder=$2
    shift 2
    : > "$tmp/calls"
    got=$(PATH="$tmp/$folder:/usr/bin:/bin" "$tmp/sounds" "$1" "$2")
    calls=$(grep -v "list\|info\|pw-dump" "$tmp/calls" | tr '\n' ';')
    if [ "$got" = "$(printf "$3")" ] && [ "$calls" = "$4" ]; then echo "ok   sounds: $what"; else echo "FAIL sounds: $what"; echo "$got"; echo "$calls"; failed=1; fi
}
made wire pw-dump <<'EOF'
cat <<'END'
[{"id": 30, "type": "PipeWire:Interface:Metadata", "props": {"metadata.name": "default"}, "metadata": [{"subject": 0, "key": "default.audio.sink", "value": {"name": "one"}}]},
 {"id": 46, "type": "PipeWire:Interface:Node", "info": {"props": {"media.class": "Audio/Sink", "node.name": "one", "node.description": "One"}}},
 {"id": 47, "type": "PipeWire:Interface:Node", "info": {"props": {"media.class": "Audio/Sink", "node.name": "a '; touch x", "node.description": "Two"}}}]
END
EOF
made wire wpctl < /dev/null
cp -R "$tmp/wire" "$tmp/refuses"
made refuses wpctl <<'EOF'
exit 1
EOF
made refuses pw-metadata < /dev/null
made pulse pactl <<'EOF'
case "$*" in
    info) printf 'Default Sink: one\nDefault Source: mic\n' ;;
    "list sinks") printf 'Sink #3\n\tName: one\n\tDescription: One\n\nSink #4\n\tName: two\n\tDescription: Two\n' ;;
    "list sources") printf 'Source #3\n\tName: one.monitor\n\tMonitor of Sink: one\n\nSource #5\n\tName: mic\n\tDescription: Mic\n\tMonitor of Sink: n/a\n' ;;
    "list short sink-inputs") printf '8\t3\t1\tx\n9\t4\t1\tx\n10\t3\t-\tx\n' ;;
esac
EOF
made hangs pw-dump <<'EOF'
sleep 9
EOF
made hangs wpctl < /dev/null
made hangs pactl <<'EOF'
sleep 9
EOF
for tool in wpctl pw-dump pactl; do made none $tool <<'EOF'
exit 1
EOF
done
expect "PipeWire lists its own" wire 0 "" 'here\nout\t1\tone\tOne\nout\t0\ta '"'"'; touch x\tTwo\n' ""
expect "one is chosen by its number, whatever it is called" wire 1 "a '; touch x" done "wpctl set-default 47;"
expect "what is no hardware is chosen by its name" refuses 1 one done 'wpctl set-default 46;pw-metadata 0 default.configured.audio.sink {"name":"one"} Spa:String:JSON;'
expect "but no name that the shell could read" refuses 1 "a '; touch x" late "wpctl set-default 47;"
expect "one that is gone changes nothing" wire 1 three gone ""
expect "PulseAudio lists its own" pulse 0 "" 'here\nout\t1\tone\tOne\nout\t0\ttwo\tTwo\nin\t1\tmic\tMic\n' ""
expect "what plays there already moves along" pulse 1 two done "pactl set-default-sink 4;pactl move-sink-input 8 4;pactl move-sink-input 10 4;"
expect "a microphone is none to play through" pulse 1 mic gone ""
expect "a sound server that hangs is not waited for" hangs 1 two late ""
expect "nor one that is not running" none 0 "" late ""
exit $failed
