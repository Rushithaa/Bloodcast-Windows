// The sound devices, out of what the tools of PipeWire and PulseAudio print.
#pragma once
#include "json.h"

typedef struct {
    bool in, used;
    // What the sound server calls it now, and always.
    unsigned number;
    char node[512], name[512];
} Heard;

typedef struct {
    Heard *all;
    size_t count;
    // What is in use, by its `node`: to play through, and to listen with.
    char used[2][512];
} Sounds;

// What stands in for a device where there is none.
#define NO_DEVICE "auto_null"

static inline void heard_add(Sounds *s, const Heard *h) {
    if (!*h->node || !strncmp(h->node, NO_DEVICE, sizeof NO_DEVICE - 1)) return;
    Heard *all = realloc(s->all, (s->count + 1) * sizeof *all);
    if (!all) return;
    s->all = all;
    all[s->count] = *h;
    if (!*h->name) memcpy(all[s->count].name, h->node, sizeof h->node);
    s->count++;
}

static inline bool json_is(const char *p, const char *what) {
    char is[64];
    text(p, is, sizeof is);
    return !strcmp(is, what);
}

// `{ "name": "…" }`, which an older pw-dump prints as a text.
static inline void name_in(const char *value, char *out, size_t cap) {
    char inside[1200];
    if (value && *value == '"') { text(value, inside, sizeof inside); value = inside; }
    text(get(value, "name"), out, cap);
}

// What `pw-dump` prints.
static inline void heard_pipewire(Sounds *s, const char *told) {
    for (const char *o = first(space(told)); o; o = after(o)) {
        const char *type = get(o, "type");
        if (json_is(type, "PipeWire:Interface:Metadata") && json_is(get(get(o, "props"), "metadata.name"), "default")) {
            for (const char *m = first(get(o, "metadata")); m; m = after(m))
                for (int in = 0; in < 2; in++)
                    if (json_is(get(m, "key"), in ? "default.audio.source" : "default.audio.sink")) name_in(get(m, "value"), s->used[in], sizeof s->used[in]);
        }
        if (!json_is(type, "PipeWire:Interface:Node")) continue;
        const char *props = get(get(o, "info"), "props"), *class = get(props, "media.class");
        Heard h = {.in = !json_is(class, "Audio/Sink"), .number = (unsigned)number(get(o, "id"))};
        if (h.in && !json_is(class, "Audio/Source") && !json_is(class, "Audio/Source/Virtual")) continue;
        text(get(props, "node.name"), h.node, sizeof h.node);
        text(get(props, "node.description"), h.name, sizeof h.name);
        if (!*h.name) text(get(props, "node.nick"), h.name, sizeof h.name);
        heard_add(s, &h);
    }
}

// The rest of the line at `p` when it begins with `lead`.
static inline bool line_has(const char *p, const char *lead, char *out, size_t cap) {
    size_t n = strlen(lead), len = strcspn(p, "\n");
    if (len < n || strncmp(p, lead, n)) return false;
    len -= n;
    if (len >= cap) len = cap - 1;
    memcpy(out, p + n, len);
    utf8_end(out, len);
    return true;
}
static inline const char *next_line(const char *p) { return (p = strchr(p, '\n')) ? p + 1 : NULL; }

// What `pactl info` prints.
static inline void heard_info(Sounds *s, const char *told) {
    for (const char *p = told; p; p = next_line(p))
        if (!line_has(p, "Default Sink: ", s->used[0], sizeof s->used[0])) line_has(p, "Default Source: ", s->used[1], sizeof s->used[1]);
}

// What `pactl list sinks` prints, or `pactl list sources`. Each sink can be listened to as well, which is no microphone.
static inline void heard_pulse(Sounds *s, const char *told, bool in) {
    Heard h = {};
    bool monitor = false, named = false, described = false;
    for (const char *p = told; p; p = next_line(p)) {
        char rest[512];
        if (line_has(p, in ? "Source #" : "Sink #", rest, sizeof rest)) {
            if (!monitor) heard_add(s, &h);
            h = (Heard){.in = in, .number = (unsigned)strtoul(rest, NULL, 10)};
            monitor = named = described = false;
        } else if (!named && line_has(p, "\tName: ", h.node, sizeof h.node)) named = true;
        else if (!described && line_has(p, "\tDescription: ", h.name, sizeof h.name)) described = true;
        else if (in && line_has(p, "\tMonitor of Sink: ", rest, sizeof rest)) monitor = strcmp(rest, "n/a") != 0;
    }
    if (!monitor) heard_add(s, &h);
}

static inline void mark_used(Sounds *s) { for (size_t i = 0; i < s->count; i++) s->all[i].used = !strcmp(s->all[i].node, s->used[s->all[i].in]); }

static inline const Heard *heard_called(const Sounds *s, const char *node, bool in) {
    for (size_t i = 0; i < s->count; i++) if (s->all[i].in == in && !strcmp(s->all[i].node, node)) return s->all + i;
    return NULL;
}

static inline void add_part(char **to, const char *end, const char *part) { while (*part && *to < end) *(*to)++ = (unsigned char)*part < ' ' ? ' ' : *part, part++; }

// A line for each, see `read_sounds` in sounds.blood. To be freed.
static inline char *heard_lines(const Sounds *s) {
    size_t cap = 6 + s->count * (sizeof s->all->node + sizeof s->all->name + 8);
    char *out = malloc(cap), *at = out;
    if (!out) return NULL;
    add_part(&at, out + cap, "here");
    *at++ = '\n';
    for (size_t i = 0; i < s->count; i++) {
        const Heard *h = s->all + i;
        add_part(&at, out + cap, h->in ? "in" : "out");
        *at++ = '\t', *at++ = h->used ? '1' : '0', *at++ = '\t';
        add_part(&at, out + cap, h->node);
        *at++ = '\t';
        add_part(&at, out + cap, h->name);
        *at++ = '\n';
    }
    *at = 0;
    return out;
}
