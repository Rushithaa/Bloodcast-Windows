// Speaks with small services on this computer that answer well, badly or not at all, and checks what is heard (native/converse.h).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../../native/converse.h"
#include <pthread.h>
#include <signal.h>

static int g_failed;
static void check(const char *what, bool ok) { if (!ok) { printf("FAIL  %s\n", what); g_failed = 1; } }

// A service on a free port that does `serve` with who comes first.
typedef struct { int fd, port; void (*serve)(int); pthread_t thread; } Service;
static void *serving(void *data) {
    Service *s = data;
    int fd = accept(s->fd, NULL, NULL);
    if (fd >= 0) s->serve(fd), close(fd);
    return NULL;
}
static Service service(void (*serve)(int), int type) {
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t len = sizeof a;
    Service s = { .fd = socket(AF_INET, type, 0), .serve = serve };
    if (bind(s.fd, (struct sockaddr *)&a, sizeof a) || getsockname(s.fd, (struct sockaddr *)&a, &len)) abort();
    s.port = ntohs(a.sin_port);
    if (type == SOCK_STREAM) listen(s.fd, 4);
    return s;
}

static char *say(Line *l, const char *steps, size_t len, bool bytes) { return line_talk(l, steps, len, bytes); }
#define SAY(l, steps, bytes) say(l, steps, sizeof steps, bytes)
static bool is(char *got, const char *want) {
    bool same = got && want ? !strcmp(got, want) : !got && !want;
    if (!same) printf("      got %.200s\n", got ? got : "nothing");
    free(got);
    return same;
}

// The next line that comes, without its end.
static bool next_line(int fd, char *out, size_t cap) {
    size_t n = 0;
    for (char c; n + 1 < cap && read(fd, &c, 1) == 1 && c != '\n';) out[n++] = c;
    out[n] = 0;
    return n;
}
static void put(int fd, const char *text) { if (write(fd, text, strlen(text)) < 0) return; }

static void mail(int fd) {
    char got[200];
    put(fd, "220 here\r\n");
    next_line(fd, got, sizeof got);
    // In pieces, and with a line that only looks like the last.
    put(fd, "250-one\r\n250-t"), usleep(30000), put(fd, "wo \"q\"\r\n250 done\r\n250 too early\r\n");
    next_line(fd, got, sizeof got);
    put(fd, !strcmp(got, "RAW\r") ? "\x01\xff\r\nrest" : "?\r\n");
}

static void silent(int fd) { char c; while (read(fd, &c, 1) == 1) {} }
static void gone(int fd) { put(fd, "half a line"); }
static void endless(int fd) { char some[4096]; memset(some, 'x', sizeof some); while (write(fd, some, sizeof some) > 0) {} }

static void deaf(int fd) { (void)fd; usleep(1500000); }

static void greet(int fd) {
    char got[300], key[100] = "";
    while (next_line(fd, got, sizeof got) && *got != '\r') if (!strncmp(got, "Sec-WebSocket-Key: ", 19)) snprintf(key, sizeof key, "%s", got + 19);
    put(fd, strlen(key) == 25 && !strcmp(key + 22, "==\r") ? "HTTP/1.1 101 Fine\r\nUpgrade: websocket\r\n\r\n" : "HTTP/1.1 400 No\r\n\r\n");
}
static void frame(int fd, uint8_t head, const char *text, size_t len) {
    uint8_t all[80000] = { head, len < 126 ? (uint8_t)len : 126, (uint8_t)(len >> 8), (uint8_t)len };
    size_t at = len < 126 ? 2 : 4;
    memcpy(all + at, text, len);
    if (write(fd, all, at + len) < 0) return;
}
// What was told in one short frame.
static size_t told(int fd, char *out, int *kind) {
    uint8_t head[6];
    if (recv(fd, head, 6, MSG_WAITALL) != 6 || !(head[1] & 128)) return 0;
    size_t n = head[1] & 127;
    // On Linux, asking for nothing waits until there is something.
    if (n && recv(fd, out, n, MSG_WAITALL) != (ssize_t)n) return 0;
    for (size_t i = 0; i < n; i++) out[i] ^= (char)head[2 + (i & 3)];
    out[n] = 0;
    *kind = head[0];
    return n;
}
static void socket_service(int fd) {
    greet(fd);
    frame(fd, 0x81, "{\"hello\":1}", 11);
    char got[200];
    int kind = 0;
    told(fd, got, &kind);
    bool right = kind == 0x81 && !strcmp(got, "{\"id\":1}");
    // Something else, a question whether anyone is there, and an answer in two parts with another question between them.
    frame(fd, 0x81, "{\"event\":1}", 11), frame(fd, 0x89, "you", 3), frame(fd, 0x01, "{\"id\":1,", 8), frame(fd, 0x89, "", 0);
    frame(fd, 0x80, right ? "\"ok\":\"ü\"}" : "\"no\":1}", right ? 10 : 7);
    right = told(fd, got, &kind) == 3 && kind == 0x8A && !strcmp(got, "you") && !told(fd, got, &kind) && kind == 0x8A;
    static char large[70000];
    memset(large, 'a', sizeof large);
    frame(fd, 0x81, right ? large : "no pong", right ? 65000 : 7);
    frame(fd, 0x82, "\0\x7f\xff", 3);
    frame(fd, 0x88, "", 0);
}
static void masked(int fd) { greet(fd); put(fd, "\x81\x84" "1234abcd"); silent(fd); }
static void huge(int fd) { greet(fd); if (write(fd, "\x81\x7f\xff\xff\xff\xff\xff\xff\xff\xff", 10) < 0) return; silent(fd); }
static void refusing(int fd) { char got[300]; while (next_line(fd, got, sizeof got) && *got != '\r') {} put(fd, "HTTP/1.1 403 No\r\n\r\n"); }

static void *answering(void *data) {
    char got[100];
    struct sockaddr_in from;
    socklen_t len = sizeof from;
    int fd = ((Service *)data)->fd;
    ssize_t n = recvfrom(fd, got, sizeof got, 0, (struct sockaddr *)&from, &len);
    if (n == 3 && !memcmp(got, "\x81\x8a\x0b", 3)) for (int i = 0; i < 2; i++) sendto(fd, i ? "two" : "one", 3, 0, (struct sockaddr *)&from, len);
    return NULL;
}

static Line *g_all;
static Line *to(const char *kind, Service *s, void (*serve)(int)) {
    *s = service(serve, SOCK_STREAM);
    pthread_create(&s->thread, NULL, serving, s);
    char address[100];
    snprintf(address, sizeof address, "%s://127.0.0.1:%d", kind, s->port);
    return line_for(&g_all, address);
}
static void done(Line *l, Service *s) {
    line_drop(l), lines_end(&g_all);
    pthread_join(s->thread, NULL);
    close(s->fd);
}

static void *ending(void *data) { usleep(300000); ((Line *)data)->ended = true; return NULL; }

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    Service s;
    Line *l = to("tcp", &s, mail);
    check("a greeting and an answer of several lines are heard", is(SAY(l, "h\0tHI\0h??? ", false), "[\"220 here\\u000a\",\"250-one\\u000a250-two \\u0022q\\u0022\\u000a250 done\\u000a\"]"));
    check("the line stays open, and what came before is still there", line_for(&g_all, l->address) == l && is(SAY(l, "h\0tRAW\n\0h", false), "[\"250 too early\\u000a\",\"\\u0001\\u00ff\\u000a\"]"));
    line_drop(l);
    check("the rest is heard until it is closed, as bytes", is(SAY(l, "h2\0h*", true), "[\"7265\",\"7374\"]"));
    check("and then nothing more", is(SAY(l, "tRAW\0h", false), NULL));
    done(l, &s);

    l = to("tcp", &s, gone);
    check("half a line is none", is(SAY(l, "h", false), NULL));
    done(l, &s);

    l = to("ws", &s, socket_service);
    check("what was asked for is heard, whatever else comes", is(SAY(l, "h\0t{\"id\":1}\0h\"id\":1", false), "[\"{\\u0022hello\\u0022:1}\",\"{\\u0022id\\u0022:1,\\u0022ok\\u0022:\\u0022ü\\u0022}\"]"));
    char *large = SAY(l, "h", false);
    check("a long message comes whole", large && strlen(large) == 65004 && large[2] == 'a' && large[65001] == 'a');
    free(large);
    check("bytes are bytes, and a line that is closed ends", is(SAY(l, "h\0h", true), "[\"007fff\"]"));
    done(l, &s);

    void (*bad[])(int) = { masked, huge, refusing, gone };
    for (int i = 0; i < 4; i++) {
        l = to("ws", &s, bad[i]);
        check("what is no message, or no welcome, ends it", is(SAY(l, "h", false), NULL));
        done(l, &s);
    }

    l = to("tcp", &s, endless);
    free(SAY(l, "h*", false));
    check("of what never ends no more than a few MB are kept", l->room < 20u << 20);
    done(l, &s);

    // Who always says a little more keeps nobody longer than who says nothing.
    l = to("tcp", &s, endless);
    free(say(l, "", 0, false));
    usleep(50000);
    l->until = line_now() - 1;
    check("the time is up, though there is always more", !line_more(l));
    done(l, &s);
    l = to("tcp", &s, deaf);
    free(say(l, "", 0, false));
    l->end = line_now() + 300;
    static char much[8 << 20];
    memset(much, 'x', sizeof much - 1);
    int64_t told_at = line_now();
    check("who takes nothing holds up no more than what is left of the time for all", !line_tell(l, much, false) && line_now() - told_at < 1200);
    done(l, &s);
    char far[480];
    snprintf(far, sizeof far, "tls://127.0.0.1:%0*d", 440, 1);
    l = line_for(&g_all, far);
    check("an address that is too long is not cut off", is(SAY(l, "h", false), NULL) && !l->curl);
    line_drop(l), lines_end(&g_all);

    l = to("tcp", &s, silent);
    pthread_t thread;
    pthread_create(&thread, NULL, ending, l);
    int64_t from = line_now();
    check("nobody waits for silence when the search is closed", is(SAY(l, "h", false), NULL) && line_now() - from < 2000);
    pthread_join(thread, NULL);
    done(l, &s);

    l = to("tls", &s, gone);
    check("without encryption nothing is told where it is wanted", is(SAY(l, "tsecret\0h", false), NULL));
    done(l, &s);

    s = service(NULL, SOCK_DGRAM);
    pthread_create(&s.thread, NULL, answering, &s);
    char address[100];
    snprintf(address, sizeof address, "udp://127.0.0.1:%d", s.port);
    l = line_for(&g_all, address);
    check("all devices that answer are heard, and silence is no failure", is(SAY(l, "t818a0b\0h\0h\0h\0h", true), "[\"6f6e65\",\"74776f\"]"));
    check("and it can be asked again", is(SAY(l, "h", true), "[]"));
    done(l, &s);

    static const struct { const char *host; bool near; } hosts[] = { { "127.0.0.1", true }, { "10.1.2.3", true }, { "172.16.0.1", true }, { "172.32.0.1", false }, { "192.168.7.7", true }, { "192.169.0.1", false }, { "8.8.8.8", false }, { "169.254.1.1", true }, { "0.0.0.0", false }, { "::1", true }, { "fe80::1", true }, { "fd00::1", true }, { "2001:db8::1", false }, { "::ffff:8.8.8.8", false } };
    for (size_t i = 0; i < sizeof hosts / sizeof *hosts; i++) {
        struct addrinfo want = { .ai_flags = AI_NUMERICHOST, .ai_socktype = SOCK_STREAM }, *a = NULL;
        if (getaddrinfo(hosts[i].host, "80", &want, &a)) continue;
        if (line_is_near(a->ai_addr, false) != hosts[i].near) printf("FAIL  %s is taken for %s\n", hosts[i].host, hosts[i].near ? "far" : "near"), g_failed = 1;
        freeaddrinfo(a);
    }
    if (!g_failed) puts("converse ok");
    return g_failed;
}
