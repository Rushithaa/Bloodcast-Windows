// What the tools of PipeWire and PulseAudio print about sound devices. All of it is made up.
#include "../../native/linux/heard.h"

static int failed;

static void expect(const char *what, Sounds *s, const char *lines) {
    mark_used(s);
    char *got = heard_lines(s);
    bool ok = got && !strcmp(got, lines);
    printf("%s heard: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) printf("%s", got);
    failed |= !ok;
    free(got);
    free(s->all);
    *s = (Sounds){};
}

#define NODE(id, class, name, rest) "{\"id\": " id ", \"type\": \"PipeWire:Interface:Node\", \"info\": {\"state\": \"idle\", \"props\": {\"media.class\": \"" class "\", \"node.name\": \"" name "\"" rest "}}}"
#define DEFAULT(sink, source) "{\"id\": 30, \"type\": \"PipeWire:Interface:Metadata\", \"props\": {\"metadata.name\": \"default\"}, \"metadata\": [" \
    "{\"subject\": 0, \"key\": \"default.configured.audio.sink\", \"type\": \"Spa:String:JSON\", \"value\": {\"name\": \"other\"}}," \
    "{\"subject\": 0, \"key\": \"default.audio.sink\", \"type\": \"Spa:String:JSON\", \"value\": " sink "}," \
    "{\"subject\": 0, \"key\": \"default.audio.source\", \"type\": \"Spa:String:JSON\", \"value\": " source "}]}"

int main(void) {
    Sounds s = {};
    heard_pipewire(&s, "[{\"id\": 0, \"type\": \"PipeWire:Interface:Core\", \"info\": null}," DEFAULT("{\"name\": \"alsa.pci\"}", "{\"name\": \"bluez.1\"}") ",\n"
        NODE("46", "Audio/Sink", "alsa.pci", ", \"node.description\": \"Built-in Audio\"") "," NODE("47", "Audio/Sink", "usb", ", \"node.nick\": \"DAC \\\"2\\\"\"") "," NODE("48", "Audio/Sink", "bare", "") ","
        NODE("49", "Audio/Source", "bluez.1", ", \"node.description\": \"Ada\\u2019s\\nmic\\t\\ud83c\\udfa4\"") "," NODE("50", "Audio/Source/Virtual", "echo", ", \"node.description\": \"消音\"") ","
        NODE("51", "Stream/Output/Audio", "player", "") "," NODE("52", "Video/Source", "cam", "") "," NODE("53", "Audio/Sink", "auto_null", ", \"node.description\": \"Dummy Output\"") "," NODE("54", "Audio/Sink", "", "") "]");
    if (s.count != 5 || s.all[1].number != 47 || !heard_called(&s, "usb", false) || heard_called(&s, "usb", true)) failed = 1, puts("FAIL heard: the numbers");
    expect("PipeWire with odd names", &s, "here\nout\t1\talsa.pci\tBuilt-in Audio\nout\t0\tusb\tDAC \"2\"\nout\t0\tbare\tbare\nin\t1\tbluez.1\tAda\xE2\x80\x99s mic \xF0\x9F\x8E\xA4\nin\t0\techo\t消音\n");
    heard_pipewire(&s, "[" DEFAULT("\"{ \\\"name\\\": \\\"a\\\" }\"", "null") "," NODE("1", "Audio/Sink", "a", "") "]");
    expect("an older one, with the default as a text", &s, "here\nout\t1\ta\ta\n");
    for (const char **told = (const char *[]){"", "[]", "[{}]", "{", "[{\"id\": 1, \"type\": \"PipeWire:Interface:Node\"", "no such file", NULL}; *told; told++) heard_pipewire(&s, *told);
    expect("PipeWire with nothing, or cut off", &s, "here\n");

    heard_info(&s, "Server Name: pulseaudio\nDefault Sink: alsa.pci\nDefault Source: usb.mic\nCookie: 1\n");
    heard_pulse(&s, "Sink #0\n\tState: RUNNING\n\tName: alsa.pci\n\tDescription: Built-in \"Audio\" $(x)\n\tProperties:\n\t\tdevice.description = \"Built-in\"\n\nSink #12\n\tName: hdmi\n\tDescription: 外部\nName: a second line\n\tDescription: not this\n\nSink #13\n\tName: auto_null\n\tDescription: Dummy Output\n", false);
    heard_pulse(&s, "Source #1\n\tName: alsa.pci.monitor\n\tDescription: Monitor of Built-in\n\tMonitor of Sink: alsa.pci\n\nSource #2\n\tName: usb.mic\n\tDescription: \n\tMonitor of Sink: n/a\n", true);
    if (s.count != 3 || s.all[1].number != 12) failed = 1, puts("FAIL heard: the numbers of PulseAudio");
    expect("PulseAudio, without what only repeats a sink", &s, "here\nout\t1\talsa.pci\tBuilt-in \"Audio\" $(x)\nout\t0\thdmi\t外部\nin\t1\tusb.mic\tusb.mic\n");
    heard_info(&s, "");
    heard_pulse(&s, "", false);
    heard_pulse(&s, "Source #", true);
    expect("PulseAudio with nothing", &s, "here\n");
    return failed;
}
