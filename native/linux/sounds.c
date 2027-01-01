// The speakers and microphones of this computer, and choosing among them. PipeWire's own tools come first, then the one of PulseAudio,
// which PipeWire understands too. They are asked beside the main thread: a sound server can hang.
#include "desktop.h"
#include "heard.h"
#include "host.h"

// So long after it was asked for, nobody waits for it any more.
#define STALE_NS 2000000000u
#define MOST_TOLD (8u << 20)

typedef struct {
    uint64_t what, asked;
    char *node, *said;
} Question;
// The last one, and its answer once it is there.
static uint64_t asked;
static char *answer;

static bool is_late(const Question *q) { return bloodcast_now_ns() - q->asked > STALE_NS; }

// Returns whether it was PipeWire that knew them. `reached` tells whether any sound server answered.
static bool look(Sounds *s, char *told, bool *reached) {
    if (bloodcast_in_path("wpctl") && bloodcast_hear_tool(told, MOST_TOLD, "pw-dump")) {
        *reached = true;
        heard_pipewire(s, told);
        mark_used(s);
        // PipeWire can be there for the screen alone, beside PulseAudio.
        if (s->count) return true;
    }
    if (!bloodcast_hear_tool(told, MOST_TOLD, "pactl info")) return false;
    heard_info(s, told);
    for (int in = 0; in < 2; in++) if (bloodcast_hear_tool(told, MOST_TOLD, in ? "pactl list sources" : "pactl list sinks")) { *reached = true; heard_pulse(s, told, in); }
    mark_used(s);
    return false;
}

// An older PulseAudio leaves what plays already where it was.
static void move_streams(char *told, unsigned from, unsigned to, bool in) {
    const char *kind = in ? "source-output" : "sink-input";
    char line[100], none[100];
    snprintf(line, sizeof line, "pactl list short %ss", kind);
    if (!bloodcast_hear_tool(told, MOST_TOLD, line)) return;
    for (const char *p = told; p; p = next_line(p)) {
        unsigned stream, at;
        if (sscanf(p, "%u\t%u\t", &stream, &at) != 2 || at != from) continue;
        snprintf(line, sizeof line, "pactl move-%s %u %u", kind, stream, to);
        bloodcast_hear_tool(none, sizeof none, line);
    }
}

// wpctl refuses what is no piece of hardware, such as a microphone without its noise. Its name goes into a line of the shell.
static bool choose_by_name(const char *node, bool in) {
    char line[700], told[1000];
    if (node[strspn(node, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:-")]) return false;
    snprintf(line, sizeof line, "pw-metadata 0 default.configured.audio.%s '{\"name\":\"%s\"}' Spa:String:JSON", in ? "source" : "sink", node);
    return bloodcast_hear_tool(told, sizeof told, line);
}

static const char *choose(const Question *q, const Sounds *s, char *told, bool wire) {
    bool in = q->what == 2;
    const Heard *to = heard_called(s, q->node, in), *from = heard_called(s, s->used[in], in);
    char line[100];
    if (!to) return "gone";
    if (is_late(q)) return "late";
    if (wire) snprintf(line, sizeof line, "wpctl set-default %u", to->number);
    else snprintf(line, sizeof line, "pactl set-default-%s %u", in ? "source" : "sink", to->number);
    if (!bloodcast_hear_tool(told, MOST_TOLD, line) && !(wire && choose_by_name(q->node, in))) return "late";
    if (!wire && from && from != to) move_streams(told, from->number, to->number, in);
    return "done";
}

static void tell(void *data) {
    Question *q = data;
    if (q->asked == asked) {
        free(answer);
        answer = q->said ? q->said : strdup("late");
        bloodcast_wake_loop();
    } else free(q->said);
    free(q->node);
    free(q);
}

static void work(void *data) {
    Question *q = data;
    Sounds s = {};
    char *told = is_late(q) ? NULL : malloc(MOST_TOLD);
    bool reached = false;
    if (told) {
        bool wire = look(&s, told, &reached);
        if (reached) q->said = q->what ? strdup(choose(q, &s, told, wire)) : heard_lines(&s);
        else if (!bloodcast_in_path("pactl") && !(bloodcast_in_path("wpctl") && bloodcast_in_path("pw-dump"))) q->said = strdup("none");
    }
    free(told);
    free(s.all);
    bloodcast_on_main(tell, q);
}

// Looks for the sound devices, or with 1 plays through the one that is known by `id`, and with 2 listens with it.
void bloodcast_sounds_ask(uint64_t what, const uint8_t *id, size_t len) {
    Question *q = calloc(1, sizeof *q);
    if (!q) return;
    q->what = what;
    q->node = bloodcast_text_of(id, len);
    asked = q->asked = bloodcast_now_ns();
    free(answer);
    answer = NULL;
    bloodcast_in_background(work, q);
}

// How that ended, once, or nothing while the sound server has not answered: `here` and a line for each, or `done`, `gone`, `late` or `none`.
uint64_t bloodcast_sounds_told(uint8_t *out, size_t cap) {
    if (!answer && (!asked || bloodcast_now_ns() - asked < STALE_NS)) return 0;
    uint64_t n = bloodcast_put_text(answer ? answer : "late", out, cap);
    free(answer);
    answer = NULL;
    asked = 0;
    return n;
}
