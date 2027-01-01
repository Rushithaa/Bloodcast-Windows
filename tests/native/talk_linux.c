// The real Linux conversation with stand-ins only for downloads, tools and starting the locked program.
#include "../../native/linux/talk.h"
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static struct { Fetched done; Answered told; void *data; } waiting[24];
static unsigned count, stopped;
static char path[PATH_MAX], got[1024];
static ssize_t size;
static off_t told;

void bloodcast_add_bytes(Text *t, const void *more, size_t len) {
    t->data = realloc(t->data, t->len + len + 1);
    assert(t->data);
    memcpy(t->data + t->len, more, len);
    t->len += len, t->data[t->len] = 0;
}

int bloodcast_input(const void *bytes, size_t len) {
    assert(!bytes && !len);
    FILE *file = tmpfile();
    assert(file);
    int fd = dup(fileno(file));
    fclose(file);
    return fd;
}

uint64_t bloodcast_locked(int folder, int kept, int in, char **argv, char **more) {
    assert(folder >= 0 && kept >= 0 && !strcmp(argv[0], "../run"));
    assert(!strcmp(argv[1], "rows") && !*argv[2] && !argv[3]);
    assert(!strcmp(more[0], "r/a") && !strcmp(more[1], "w/b") && !more[2]);
    size = read(in, got, sizeof got);
    told = lseek(in, 0, SEEK_END);
    return 17;
}

static const char *beside = "";
void bloodcast_ask_for(char *const parts[], size_t n, size_t most, Answered done, void *data) {
    assert(!strcmp(parts[0], "https://example.org") && !strcmp(parts[2], "X-Key: yes") && !strcmp(parts[4], beside) && most == 4u << 20);
    if (n == 5) assert(!strcmp(parts[1], "POST") && !strcmp(parts[3], "{}"));
    else {
        assert(n == 10 && !strcmp(parts[1], "PUT") && !*parts[3] && !strcmp(parts[5], "/own/secrets"));
        assert(!*parts[6] && !*parts[7] && !strcmp(parts[8], "/a") && !strcmp(parts[9], "b.png"));
    }
    waiting[count++] = (typeof(*waiting)){ .told = done, .data = data };
}

// Nothing speaks on a line of its own here, that is checked in converse.c.
void bloodcast_on_main(void (*run)(void *), void *data) { (void)run, (void)data, abort(); }
void bloodcast_wake_loop(void) {}
char bloodcast_itself[] = "bloodcast";
Tool *bloodcast_tool(int folder, const char *input, char **argv, Fetched done, void *data) {
    assert(folder >= 0 && !strcmp(input, "one") && !strcmp(argv[0], "cat") && !strcmp(argv[1], "-") && !argv[2]);
    waiting[count++] = (typeof(*waiting)){ .done = done, .data = data };
    return (Tool *)data;
}

void bloodcast_cancel_tool(Tool *tool) { assert(tool); stopped++; }

static void reply_with(unsigned n, int code, const char *body, size_t len, size_t head) {
    Text answer = { .data = malloc(len + 1), .len = len };
    if (body) memcpy(answer.data, body, len);
    if (waiting[n].told) waiting[n].told(&answer, head, code, waiting[n].data);
    else waiting[n].done(&answer, code, waiting[n].data);
    free(answer.data);
}
static void reply(unsigned n, int code, const char *body, size_t len) { reply_with(n, code, body, len, 0); }

static uint64_t start(uint64_t talk) {
    char parts[PATH_MAX + 20];
    int n = snprintf(parts, sizeof parts, "%s%crows%c%c", path, 0, 0, 0);
    const uint8_t more[] = "r/a\0w/b";
    return bloodcast_talk_start(talk, more, sizeof more, (uint8_t *)parts, n, (const uint8_t *)"é", 2);
}

static void fetch(uint64_t talk, const char *name) {
    char parts[PATH_MAX + 128];
    int n = snprintf(parts, sizeof parts, "https://example.org%cPOST%cX-Key: yes%c{}%c%s/kept%c%s%c", 0, 0, 0, 0, path, 0, name, 0);
    bloodcast_talk_fetch(talk, (uint8_t *)parts, n);
}

static void tool(uint64_t talk) {
    char parts[PATH_MAX + 32];
    int n = snprintf(parts, sizeof parts, "%s/kept%cone%ccat%c-%c", path, 0, 0, 0, 0);
    bloodcast_talk_tool(talk, NULL, 0, (uint8_t *)parts, n);
}

#define EXPECT(text) assert(start(talk) == 17 && size == sizeof(text)-1 && !memcmp(got, text, sizeof(text)-1))

int main(int argc, char **argv) {
    assert(argc == 2 && realpath(argv[1], path) && !chdir(path));
    uint64_t talk = bloodcast_talk_open();
    assert(bloodcast_talk_ready(talk));
    EXPECT("2\né");
    fetch(talk, "");
    tool(talk);
    fetch(talk, "");
    fetch(talk, "");
    bloodcast_talk_script(talk, NULL, 0);
    bloodcast_talk_fetch(talk, (const uint8_t *)"broken", 6);
    reply(3, 204, "", 0);
    reply(2, 404, "", 0);
    reply(1, 200, "one", 3);
    assert(!bloodcast_talk_ready(talk));
    reply(0, 201, "a\0b", 3);
    assert(bloodcast_talk_ready(talk));
    EXPECT("2\né3\na\0b3\none-404\n0\n-1\n-1\n");
    fetch(talk, "");
    reply(4, 200, NULL, MOST_CAME + 1);
    EXPECT("2\né3\na\0b3\none-404\n0\n-1\n-1\n-1\n");
    bloodcast_talk_close(talk);
    assert(!bloodcast_talk_ready(talk));
    puts("PASS Linux parts, bytes, errors and answers in order across rounds");

    talk = bloodcast_talk_open();
    int fd = open("private", O_CREAT | O_EXCL | O_RDWR, 0600);
    assert(fd >= 0 && write(fd, "mine", 4) == 4);
    assert(!symlink("../private", "kept/link") && !link("private", "kept/hard"));
    fetch(talk, "ok");
    fetch(talk, "link");
    fetch(talk, "hard");
    fetch(talk, "../private");
    for (unsigned i = 5; i < 8; i++) reply(i, 200, "abc", 3);
    EXPECT("2\né2\nok-1\n-1\n-1\n");
    assert(pread(fd, got, 4, 0) == 4 && !memcmp(got, "mine", 4));
    close(fd);
    fd = open("kept/ok", O_RDONLY);
    assert(fd >= 0 && read(fd, got, 4) == 3 && !memcmp(got, "abc", 3));
    close(fd);
    tool(talk);
    fetch(talk, "late");
    bloodcast_talk_close(talk);
    reply(8, 200, "", 0);
    reply(9, 200, "abc", 3);
    assert(stopped == 1 && access("kept/late", F_OK));
    assert(!rename("kept", "real") && !symlink(".", "kept"));
    talk = bloodcast_talk_open();
    assert(!start(talk));
    fetch(talk, "bad");
    assert(count == 10 && bloodcast_talk_ready(talk));
    bloodcast_talk_close(talk);

    talk = bloodcast_talk_open();
    static const char sends[] = "https://example.org\0PUT\0X-Key: yes\0\0\0\0/own/secrets\0refusal\0\0\0/a\0b.png";
    beside = "refusal";
    bloodcast_talk_send(talk, (const uint8_t *)sends, sizeof sends);
    beside = "";
    bloodcast_talk_send(talk, (const uint8_t *)sends, 40);
    assert(bloodcast_talk_failed(talk, 0) == 1);
    reply(10, 401, "", 0);
    assert(bloodcast_talk_ready(talk) && bloodcast_talk_failed(talk, 0) == 401 && bloodcast_talk_failed(talk, 1) == 1 && bloodcast_talk_failed(talk, 2) == 1);
    bloodcast_talk_redo(talk, 0);
    fetch(talk, "");
    assert(!bloodcast_talk_ready(talk));
    reply(11, 200, "new", 3);
    assert(bloodcast_talk_ready(talk) && !bloodcast_talk_failed(talk, 0) && bloodcast_talk_failed(talk, 2) == 1);
    uint8_t text[8];
    assert(bloodcast_talk_read(talk, 0, text, sizeof text) == 3 && !memcmp(text, "new", 3) && !bloodcast_talk_read(talk, 0, text, 2) && !bloodcast_talk_read(talk, 1, text, 8));
    bloodcast_talk_close(talk);
    talk = bloodcast_talk_open();
    static const char asks[] = "https://example.org\0POST\0X-Key: yes\0{}\0\0\0refusal\nheader x-a";
    beside = "refusal\nheader x-a";
    for (int i = 0; i < 4; i++) bloodcast_talk_fetch(talk, (const uint8_t *)asks, sizeof asks);
    reply_with(12, 422, "no key-1x-a key-1\n", 18, 10);
    reply_with(13, 200, "x-a key-1\n", 10, 10);
    reply_with(14, 409, "x-a key-1\n", 10, 10);
    reply_with(15, 0, "", 0, 0);
    assert(!rename("kept", "loop") && !mkdir("kept", 0700));
    EXPECT("2\né-422 8 headers 10\nx-a key-1\nno key-10 headers 10\nx-a key-1\n-409 headers 10\nx-a key-1\n-1\n");
    assert(bloodcast_talk_read(talk, 0, text, 8) == 8 && !memcmp(text, "no key-1", 8) && !bloodcast_talk_head(talk, 0, text, 8) && !bloodcast_talk_head(talk, 3, text, 8));
    for (int i = 0; i < 9; i++) bloodcast_talk_change(talk, i, (const uint8_t *)"x-a -\n", i ? 0 : 6, (const uint8_t *)"no", i ? 0 : 2);
    EXPECT("2\né-422 2 headers 6\nx-a -\nno0\n-409\n-1\n");
    bloodcast_talk_close(talk);
    puts("PASS Linux headers of an answer, and why it was refused");
    puts("PASS Linux files that are sent, and what is asked again in its old place");
    puts("PASS Linux file saves, links and late answers after cancellation");
    beside = "";
    talk = bloodcast_talk_open();
    for (unsigned i = 0; i < 5; i++) fetch(talk, "");
    for (unsigned i = 16; i < 21; i++) reply(i, 200, NULL, MOST_CAME);
    assert(bloodcast_talk_ready(talk) && start(talk) == 17 && told > 16 << 20 && told < 17 << 20);
    bloodcast_talk_close(talk);
    puts("PASS Linux all that came for one question has an end");

    talk = bloodcast_talk_open();
    tool(talk);
    assert(!bloodcast_talk_ready(talk));
    unsigned before = stopped;
    bloodcast_talk_end_all();
    assert(stopped == before + 1 && !bloodcast_talk_ready(talk));
    puts("PASS Linux tools are ended when Bloodcast quits");
}
