// One list of answers for the whole question. Blood decides what an extension may ask for, and when to ask it again.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "talk.h"
#include "../converse.h"
#include "../new_file.h"
#include <pthread.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// From host.h, which needs more of Linux than this.
void bloodcast_on_main(void (*run)(void *), void *data);
void bloodcast_wake_loop(void);

typedef struct Answer {
    struct Answer *next;
    struct Talk *talk;
    bool pending, discarded;
    Tool *tool;
    int folder, error;
    size_t most;
    char *save;
    // What is on its way into a folder that the user chose, and the path of that.
    NewFile *file;
    char *into;
    // What came, or what was said when it was refused, and the headers that were asked for, a line each.
    Text body, head;
} Answer;

typedef struct Talk {
    struct Talk *next;
    uint64_t number;
    Answer *first, **end;
    // The place that the next answer goes to, or NULL for a new one.
    Answer *redo;
    Line *lines;
} Talk;
static Talk *talks;

static Talk *find(uint64_t number) {
    for (Talk *t = talks; t; t = t->next) if (t->number == number) return t;
    return NULL;
}

uint64_t bloodcast_talk_open(void) {
    static uint64_t last;
    Talk *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->number = ++last;
    t->end = &t->first;
    t->next = talks;
    talks = t;
    return t->number;
}

uint64_t bloodcast_talk_ready(uint64_t talk) {
    Talk *t = find(talk);
    if (!t) return 0;
    for (Answer *a = t->first; a; a = a->next) if (a->pending) return 0;
    return 1;
}

static Answer *answer_at(uint64_t talk, uint64_t at) {
    Talk *t = find(talk);
    Answer *a = t ? t->first : NULL;
    while (a && at--) a = a->next;
    return a;
}

// 0 when what came at the place `at` can be read, the status that a site refused it with, or 1.
uint64_t bloodcast_talk_failed(uint64_t talk, uint64_t at) {
    Answer *a = answer_at(talk, at);
    return !a || a->pending ? 1 : (uint64_t)-a->error;
}

static uint64_t copied(const Text *t, uint8_t *out, size_t cap) {
    if (t->len > cap) return 0;
    if (t->len) memcpy(out, t->data, t->len);
    return t->len;
}

// What came there, or what was said when it was refused.
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    Answer *a = answer_at(talk, at);
    return !a || a->pending ? 0 : copied(&a->body, out, cap);
}

uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap) {
    Answer *a = answer_at(talk, at);
    return !a || a->pending ? 0 : copied(&a->head, out, cap);
}

static void replace(Text *t, const uint8_t *bytes, size_t len) {
    free(t->data);
    *t = (Text){};
    if (len) bloodcast_add_bytes(t, bytes, len);
}

// The program is told these in place of what was said with a refusal.
void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t len) {
    Answer *a = answer_at(talk, at);
    if (!a || a->pending) return;
    replace(&a->head, head, head_len);
    if (a->error) replace(&a->body, body, len);
}

// What is wanted next answers at the place `at`, in place of what came there.
void bloodcast_talk_redo(uint64_t talk, uint64_t at) {
    Answer *a = answer_at(talk, at);
    if (a && !a->pending) find(talk)->redo = a;
}

static void drop(Answer *a) {
    if (a->folder >= 0) close(a->folder);
    if (a->file) new_end(a->file, NULL, (char[NEW_NAME]){});
    free(a->into);
    free(a->save);
    free(a->body.data);
    free(a->head.data);
    free(a);
}

void bloodcast_talk_close(uint64_t talk) {
    Talk **at = &talks;
    while (*at && (*at)->number != talk) at = &(*at)->next;
    Talk *t = *at;
    if (!t) return;
    *at = t->next;
    lines_end(&t->lines);
    for (Answer *a = t->first, *next; a; a = next) {
        next = a->next;
        if (!a->pending) drop(a);
        else {
            a->discarded = true;
            if (a->tool) bloodcast_cancel_tool(a->tool);
        }
    }
    free(t);
}

void bloodcast_talk_end_all(void) {
    while (talks) bloodcast_talk_close(talks->number);
}

// The callback owns a place until it answers, even if the talk ends first.
static Answer *place(uint64_t talk) {
    Talk *t = find(talk);
    if (!t) return NULL;
    if (t->redo) {
        Answer *old = t->redo;
        t->redo = NULL;
        replace(&old->body, NULL, 0);
        replace(&old->head, NULL, 0);
        old->error = -1;
        return old;
    }
    Answer *a = calloc(1, sizeof *a);
    if (!a) abort();
    a->folder = -1;
    a->error = -1;
    a->talk = t;
    *t->end = a;
    t->end = &a->next;
    return a;
}

// The parts borrow the input. A final empty part still has its own zero byte.
static size_t parts_of(const uint8_t *bytes, size_t len, char **out, size_t most) {
    size_t n = 0;
    if (len && bytes[len - 1]) return 0;
    for (size_t at = 0; at < len; at += strlen((char *)bytes + at) + 1) {
        if (n == most) return 0;
        out[n++] = (char *)bytes + at;
    }
    out[n] = NULL;
    return n;
}

// Pin each directory in turn. O_NOFOLLOW on just the last name would let a link higher up choose where we write.
#define DIRECTORY (O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC)
static int directory(const char *path) {
    if (*path != '/') return -1;
    char *copy = strdup(path + 1), *rest = copy;
    if (!copy) abort();
    int fd = open("/", DIRECTORY);
    for (char *name; fd >= 0 && (name = strsep(&rest, "/"));) {
        if (!*name) continue;
        int next = !strcmp(name, ".") || !strcmp(name, "..") ? -1 : openat(fd, name, DIRECTORY);
        close(fd);
        fd = next;
    }
    free(copy);
    return fd;
}

static bool write_all(int fd, const void *bytes, size_t len) {
    for (size_t at = 0; at < len;) {
        ssize_t n = write(fd, (const char *)bytes + at, len - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        at += (size_t)n;
    }
    return true;
}

// Never open an existing file for writing, even a regular file could be a hard link.
static bool keep(int folder, const char *name, Text *body) {
    struct stat st;
    if (fstatat(folder, name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(st.st_mode) || st.st_nlink != 1) return false;
    } else if (errno != ENOENT) return false;
    static unsigned number;
    char temp[64];
    snprintf(temp, sizeof temp, ".save-%d-%u", (int)getpid(), ++number);
    int fd = openat(folder, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write_all(fd, body->data, body->len);
    if (!close(fd) && ok && !renameat(folder, temp, folder, name)) return true;
    unlinkat(folder, temp, 0);
    return false;
}

static void fill(Text *body, int code, void *data) {
    Answer *a = data;
    if (a->discarded) { drop(a); return; }
    a->pending = false;
    a->tool = NULL;
    size_t all = a->save ? 0 : body->len;
    for (Answer *one = a->talk->first; one; one = one->next) all += one->body.len;
    if (code >= 300) a->error = -code;
    else if (code >= 200 && body->len <= (a->most ?: MOST_CAME) && all <= MOST_IN_ALL) {
        if (!a->save) {
            a->body = *body;
            *body = (Text){};
            a->error = 0;
        } else if (keep(a->folder, a->save, body)) {
            a->body.data = a->save;
            a->body.len = strlen(a->save);
            a->save = NULL;
            a->error = 0;
        }
    }
    if (a->folder >= 0) close(a->folder), a->folder = -1;
}

static char *path_of(const char *folder, const char *name) {
    size_t len = strlen(folder) + strlen(name) + 2;
    char *path = malloc(len);
    if (!path) abort();
    snprintf(path, len, "%s/%s", folder, name);
    return path;
}

// The same for what a site said, with `head` bytes of headers behind it.
static void answered(Text *body, size_t head, int code, void *data) {
    Answer *a = data;
    if (a->discarded) { drop(a); return; }
    body->len -= head;
    if (head) replace(&a->head, (uint8_t *)body->data + body->len, head);
    if (a->file) {
        // It is there already, and only gets its name.
        char name[NEW_NAME], *path = NULL;
        bool well = code >= 200 && code < 300, there = new_end(a->file, well ? a->save : NULL, name);
        a->file = NULL;
        free(a->save), a->save = NULL;
        if (there) path = path_of(a->into, name);
        free(a->into), a->into = NULL;
        if (well) {
            body->len = 0;
            if (path) bloodcast_add_bytes(body, path, strlen(path));
            else code = 0;
        }
        free(path);
    }
    bool refused = code >= 300 && body->len;
    fill(body, code, a);
    if (refused) replace(&a->body, (uint8_t *)body->data, body->len);
}

// Whether what else is wanted has this line.
static bool wants(const char *more, const char *word) {
    size_t len = strlen(word);
    for (const char *line = more; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) if (!strncmp(line, word, len) && (!line[len] || line[len] == '\n')) return true;
    return false;
}

// Where the answer is kept, when it is to be a file. Returns false when it can't be one. With `new` that is a new file in a folder which
// the user chose. It is written while it comes.
static bool to_file(Answer *a, char *const *p, const char *more) {
    if (!*p[5]) return true;
    if (wants(more, "new")) {
        if (*p[5] == '.' || strchr(p[5], '/') || strlen(p[5]) > 250) return false;
        a->file = new_begin(directory(p[4]));
        if (!a->file) return false;
        a->save = strdup(p[5]);
        a->into = strdup(p[4]);
        if (!a->save || !a->into) abort();
        return true;
    }
    if (*p[5] == '.' || strchr(p[5], '/') || strlen(p[5]) > 100) return false;
    a->folder = directory(p[4]);
    if (a->folder < 0) return false;
    a->save = strdup(p[5]);
    if (!a->save) abort();
    return true;
}

// How much may come for what else is wanted.
static size_t most_for(const char *more) {
    for (const char *line = more; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) if (!strncmp(line, "most ", 5)) return (size_t)strtoull(line + 5, NULL, 10);
    return MOST_CAME;
}

// A seventh part says what else is wanted (talk.h).
void bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    char *p[8];
    size_t count = a ? parts_of(bytes, len, p, 7) : 0;
    char *more = count > 6 ? p[6] : "", *all = NULL;
    if (count < 6 || !to_file(a, p, more)) return;
    a->pending = true;
    a->most = most_for(more);
    if (a->file) {
        size_t room = strlen(more) + 32;
        all = malloc(room);
        if (!all) abort();
        snprintf(all, room, "%s\ninto %d", more, a->file->fd);
    }
    p[4] = all ?: more;
    bloodcast_ask_for(p, 5, a->most, answered, a);
    free(all);
}

// After the six parts come the folder of the extension, what else is wanted, and four for each piece (sent.h).
void bloodcast_talk_send(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    char *p[105], *own;
    size_t count = a ? parts_of(bytes, len, p, 104) : 0;
    if (count < 12 || !to_file(a, p, "")) return;
    a->pending = true;
    // What is left out is the folder and the name.
    own = p[6], p[6] = p[7], p[7] = own;
    p[5] = p[3], p[4] = p[2], p[3] = p[1], p[2] = p[0];
    a->most = most_for(p[6]);
    bloodcast_ask_for(p + 2, count - 2, a->most, answered, a);
}

// With `more` the tool runs in the lock of the extension: these are its folders and the files that the user chose, each with `r` or `w`
// in front. Bloodcast itself is started then, and becomes the tool once it is locked in (locked.c).
void bloodcast_talk_tool(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *bytes, size_t len) {
    enum { MOST_FOLDERS = 100, MOST_WORDS = 103 };
    Answer *a = place(talk);
    char *p[MOST_WORDS + 1]; // folder, input, tool, up to 100 arguments, NULL
    char *all[MOST_WORDS + MOST_FOLDERS + 4] = { bloodcast_itself, "--tool" };
    if (!a || parts_of(bytes, len, p, MOST_WORDS) < 3 || !*p[2] || strchr(p[2], '/')) return;
    size_t folders = more_len ? parts_of(more, more_len, all + 2, MOST_FOLDERS) : 0;
    if (more_len && !folders) return;
    int fd = *p[0] ? directory(p[0]) : AT_FDCWD;
    if (*p[0] && fd < 0) return;
    if (folders) {
        all[2 + folders] = "--";
        for (size_t i = 0; p[2 + i]; i++) all[3 + folders + i] = p[2 + i];
    }
    a->tool = bloodcast_tool(fd, p[1], folders ? all : p + 2, fill, a);
    a->pending = a->tool != NULL;
    if (fd >= 0) close(fd);
}

void bloodcast_talk_script(uint64_t talk, const uint8_t *bytes, size_t len) {
    (void)bytes, (void)len;
    place(talk); // There is no AppleScript on Linux.
}

typedef struct { Answer *to; Line *line; size_t len; bool raw; char *said, steps[]; } Speech;

static void spoken(void *data) {
    Speech *s = data;
    Text body = {};
    if (s->said) bloodcast_add_bytes(&body, s->said, strlen(s->said));
    fill(&body, s->said ? 200 : 0, s->to);
    free(body.data);
    free(s->said);
    free(s);
    bloodcast_wake_loop();
}

// It has a thread of its own: a device that says nothing must not keep other work waiting.
static void *speak(void *data) {
    Speech *s = data;
    s->said = line_talk(s->line, s->steps, s->len, s->raw);
    line_drop(s->line);
    bloodcast_on_main(spoken, s);
    return NULL;
}

// The parts are the address, `bytes` when they are written in hexadecimal, and the steps (converse.h).
void bloodcast_talk_line(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    const char *to = (const char *)bytes, *end = to + len, *how = a && len && !bytes[len - 1] ? to + strlen(to) + 1 : end;
    if (how >= end) return;
    const char *steps = how + strlen(how) + 1;
    Speech *s = calloc(1, sizeof *s + (size_t)(end - steps));
    if (!s) abort();
    *s = (Speech){ .to = a, .line = line_for(&find(talk)->lines, to), .len = (size_t)(end - steps), .raw = *how };
    memcpy(s->steps, steps, s->len);
    a->pending = true;
    pthread_t thread;
    if (pthread_create(&thread, NULL, speak, s)) {
        line_drop(s->line);
        spoken(s);
    } else pthread_detach(thread);
}

// The parts for native/altered.h go to a process of its own, a line each.
void bloodcast_talk_image(uint64_t talk, const uint8_t *bytes, size_t len) {
    Answer *a = place(talk);
    char *said = a && len && !bytes[len - 1] && !memchr(bytes, '\n', len) ? malloc(len) : NULL;
    if (!said) return;
    memcpy(said, bytes, len);
    for (size_t i = 0; i + 1 < len; i++) if (!said[i]) said[i] = '\n';
    a->tool = bloodcast_tool(AT_FDCWD, said, (char *[]){ bloodcast_itself, "--altered", NULL }, fill, a);
    a->pending = a->tool != NULL;
    free(said);
}

// Before each part a line with its length. For one that failed its number comes first, and the length only when something was said. The
// headers that were asked for stand before it, with their length behind the word.
// Write directly to the input file. Six answers in each of eight rounds can be a lot to copy again.
static bool part(int fd, const void *bytes, size_t len, int error, Text head) {
    char line[100];
    int n = 0;
    if (error) n = snprintf(line, sizeof line, "%d", error);
    if (!error || len) n += snprintf(line + n, sizeof line - (size_t)n, error ? " %zu" : "%zu", len);
    if (head.len) n += snprintf(line + n, sizeof line - (size_t)n, " headers %zu", head.len);
    line[n++] = '\n';
    return write_all(fd, line, (size_t)n) && write_all(fd, head.data, head.len) && write_all(fd, bytes, len);
}

static bool told(int in, Talk *t, const uint8_t *facts, size_t len) {
    if (!part(in, facts, len, 0, (Text){})) return false;
    for (Answer *a = t ? t->first : NULL; a; a = a->next) {
        if (!part(in, a->body.data, a->body.len, a->error, a->head)) return false;
    }
    return lseek(in, 0, SEEK_SET) == 0;
}

uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *parts, size_t len, const uint8_t *facts, size_t facts_len) {
    char *p[13];
    if (parts_of(parts, len, p, 12) < 2 || *p[0] != '/') return 0;
    size_t count = 0;
    for (size_t i = 0; i < more_len; i++) count += !more[i];
    char **folders = calloc(count + 1, sizeof *folders);
    if (!folders) abort();
    if (more_len && !parts_of(more, more_len, folders, count)) { free(folders); return 0; }
    int folder = directory(p[0]), kept = -1, in = -1;
    uint64_t run = 0;
    if (folder >= 0 && (!mkdirat(folder, "kept", 0700) || errno == EEXIST)) kept = openat(folder, "kept", DIRECTORY);
    if (kept >= 0) in = bloodcast_input(NULL, 0);
    if (in >= 0 && told(in, find(talk), facts, facts_len)) {
        p[0] = "../run";
        run = bloodcast_locked(folder, kept, in, p, folders);
    }
    if (in >= 0) close(in);
    if (kept >= 0) close(kept);
    if (folder >= 0) close(folder);
    free(folders);
    return run;
}
