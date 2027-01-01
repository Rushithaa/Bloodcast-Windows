// Checks what listens while somebody signs in: only the browser that brings the right `state` gets a word, and whoever else
// knocks, first, often or slowly, neither learns something nor keeps it away.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../../native/signin.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>

static _Atomic int g_woken;
static void signin_wake(void) { g_woken++; }

static int g_bad;
static void check(const char *what, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_bad++;
}

static const char STATE[] = "Zk3vX0pQeR7tYu1iOaSdFgHjKlMnBvCx012345-_abc";
static const char PAGE[] = "<!doctype html><p>You can close this page.";
static unsigned listen_for(unsigned port, unsigned seconds) {
    return (unsigned)bloodcast_signin_listen(port, seconds, (const uint8_t *)STATE, strlen(STATE), (const uint8_t *)PAGE, strlen(PAGE));
}
static int knock(struct in_addr where, unsigned port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr = where };
    struct timeval wait = { .tv_sec = 5 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    if (connect(fd, (struct sockaddr *)&to, sizeof to)) { close(fd); return -1; }
    return fd;
}
static const struct in_addr *here(void) {
    static struct in_addr a;
    a.s_addr = htonl(INADDR_LOOPBACK);
    return &a;
}
// What comes back for `asked`, sent as it is.
static const char *said_to(unsigned port, const char *asked) {
    static char all[4096];
    int fd = knock(*here(), port);
    if (fd < 0) return "no connection";
    for (size_t at = 0, len = strlen(asked); at < len;) {
        ssize_t n = send(fd, asked + at, len - at, 0);
        if (n <= 0) break;
        at += (size_t)n;
    }
    size_t got = 0;
    for (ssize_t n; got < sizeof all - 1 && (n = recv(fd, all + got, sizeof all - 1 - got, 0)) > 0;) got += (size_t)n;
    all[got] = 0;
    close(fd);
    return all;
}
static const char *asks(unsigned port, const char *line, const char *host) {
    char asked[1024];
    if (host) snprintf(asked, sizeof asked, "%s\r\nHost: %s\r\nAccept: */*\r\n\r\n", line, host);
    else snprintf(asked, sizeof asked, "%s\r\nHost: 127.0.0.1:%u\r\nAccept: */*\r\n\r\n", line, port);
    return said_to(port, asked);
}
static const char *answer(void) {
    static char words[MOST_ASKED];
    for (int i = 0; i < 300; i++) {
        int64_t n = bloodcast_signin_answer((uint8_t *)words, sizeof words - 1);
        if (n == -2) return "over";
        if (n >= 0) { words[n] = 0; return words; }
        usleep(10000);
    }
    return "nothing";
}
static bool nothing_yet(void) {
    uint8_t out[64];
    return bloodcast_signin_answer(out, sizeof out) == -1;
}
// The time a socket needs until it is closed on the other side. A reset ends it as well.
static bool closes(int fd) {
    char c;
    return recv(fd, &c, 1, 0) == 0 || errno == ECONNRESET;
}

static void right_one(void) {
    unsigned port = listen_for(0, 60);
    check("it listens on a free port", port >= 1024);
    char line[256];
    snprintf(line, sizeof line, "GET /signin?code=4%%2F0Ab_c&state=%s&scope=a%%20b HTTP/1.1", STATE);
    const char *said = asks(port, line, NULL);
    check("the browser gets one small page", !strncmp(said, "HTTP/1.1 200 OK\r\n", 17) && strstr(said, PAGE));
    check("and it is told to keep and load nothing", strstr(said, "no-store") && strstr(said, "default-src 'none'"));
    char wanted[256];
    snprintf(wanted, sizeof wanted, "code=4%%2F0Ab_c&state=%s&scope=a%%20b", STATE);
    check("Bloodcast gets the words of the address", !strcmp(answer(), wanted));
    check("nobody listens any more", knock(*here(), port) < 0);
    check("Bloodcast was woken", g_woken == 1);
    bloodcast_signin_stop();
    check("afterwards there is no answer", !strcmp(answer(), "over"));

    port = listen_for(0, 60);
    snprintf(line, sizeof line, "GET /signin?error=access_denied&state=%s HTTP/1.1", STATE);
    said = asks(port, line, NULL);
    check("a refusal is an answer too", strstr(said, PAGE) && strstr(answer(), "error=access_denied"));
}

static void wrong_ones(void) {
    unsigned port = listen_for(0, 60);
    char right[300], line[600], other[64];
    snprintf(right, sizeof right, "code=stolen&state=%s", STATE);
    struct { const char *what, *begin, *words, *end; } all[] = {
        { "no state", "GET /signin?", "code=stolen", " HTTP/1.1" },
        { "a wrong state", "GET /signin?", "code=stolen&state=Zk3vX0pQeR7tYu1iOaSdFgHjKlMnBvCx012345-_abd", " HTTP/1.1" },
        { "the beginning of the state", "GET /signin?", "code=stolen&state=Zk3vX0pQeR7tYu1i", " HTTP/1.1" },
        { "an empty state", "GET /signin?", "code=stolen&state=", " HTTP/1.1" },
        { "neither a code nor an error", "GET /signin?", right + 12, " HTTP/1.1" },
        { "another path", "GET /?", right, " HTTP/1.1" },
        { "a longer path", "GET /signin/x?", right, " HTTP/1.1" },
        { "a whole address", "GET http://127.0.0.1/signin?", right, " HTTP/1.1" },
        { "a form", "POST /signin?", right, " HTTP/1.1" },
        { "no page", "HEAD /signin?", right, " HTTP/1.1" },
        { "another language", "GET /signin?", right, " HTTP/2.0" },
        { "nothing else", "hello", "", "" },
    };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
        snprintf(line, sizeof line, "%s%s%s", all[i].begin, all[i].words, all[i].end);
        char what[120];
        snprintf(what, sizeof what, "%s gets not a word", all[i].what);
        check(what, !*asks(port, line, NULL) && nothing_yet());
    }
    snprintf(line, sizeof line, "GET /signin?state=x&%s HTTP/1.1", right);
    check("two states get not a word", !*asks(port, line, NULL) && nothing_yet());
    snprintf(line, sizeof line, "GET /signin?code=a&%s HTTP/1.1", right);
    check("two codes get not a word", !*asks(port, line, NULL) && nothing_yet());
    snprintf(line, sizeof line, "GET /signin?%s HTTP/1.1", right);
    snprintf(other, sizeof other, "evil.example:%u", port);
    check("a page of another name that leads here gets not a word", !*asks(port, line, other) && nothing_yet());
    snprintf(other, sizeof other, "localhost:%u", port);
    check("nor does localhost, which can be another program", !*asks(port, line, other) && nothing_yet());
    snprintf(other, sizeof other, "127.0.0.1:%u\r\nHost: x", port);
    check("nor do two names", !*asks(port, line, other) && nothing_yet());
    snprintf(other, sizeof other, "127.0.0.1:%u\r\nHost: 127.0.0.1:%u", port, port);
    check("not even the same one twice", !*asks(port, line, other) && nothing_yet());
    char bare[1024];
    snprintf(bare, sizeof bare, "%s\r\nAccept: */*\r\n\r\n", line);
    check("nor does none", !*said_to(port, bare) && nothing_yet());

    static char much[MOST_ASKED + 4096];
    memset(much, 'a', sizeof much - 1);
    memcpy(much, "GET /signin?", 12);
    check("a request without an end is cut off", !*said_to(port, much) && nothing_yet());
    check("after all of them the right one is still heard", strstr(asks(port, line, NULL), PAGE) && !strcmp(answer(), right));
}

// Others are there before the browser, take every place and say nothing, or say it slowly.
static void crowd(void) {
    unsigned port = listen_for(0, 60);
    int fds[KNOCKS * 3];
    for (int i = 0; i < KNOCKS * 3; i++) {
        fds[i] = knock(*here(), port);
        if (fds[i] >= 0 && i % 2) send(fds[i], "GET /signin?", 12, 0);
        usleep(1000);
    }
    char line[256];
    snprintf(line, sizeof line, "GET /signin?code=c&state=%s HTTP/1.1", STATE);
    check("a crowd that says nothing can't keep the browser out", strstr(asks(port, line, NULL), PAGE) && !strncmp(answer(), "code=c&", 7));
    for (int i = 0; i < KNOCKS * 3; i++) if (fds[i] >= 0) close(fds[i]);

    port = listen_for(0, 60);
    int fd = knock(*here(), port);
    char asked[400];
    snprintf(asked, sizeof asked, "%s\r\nHost: 127.0.0.1:%u\r\n\r\n", line, port);
    for (char *c = asked; *c; c++) { send(fd, c, 1, 0); if (c - asked < 30) usleep(1000); }
    check("a request in small pieces is heard", !strncmp(answer(), "code=c&", 7));
    close(fd);

    port = listen_for(0, 60);
    fd = knock(*here(), port);
    snprintf(asked, sizeof asked, "%s\r\nHost: 127.0.0.1:%u\r\n\r\n", line, port);
    send(fd, asked, strlen(asked), 0);
    close(fd);
    check("a browser that is gone at once ends nothing", !strncmp(answer(), "code=c&", 7));
}

static void where_and_how_long(void) {
    unsigned port = listen_for(0, 60);
    struct ifaddrs *all = NULL;
    getifaddrs(&all);
    bool open = false;
    for (struct ifaddrs *one = all; one; one = one->ifa_next) {
        if (!one->ifa_addr || one->ifa_addr->sa_family != AF_INET || (one->ifa_flags & IFF_LOOPBACK)) continue;
        int fd = knock(((struct sockaddr_in *)one->ifa_addr)->sin_addr, port);
        if (fd >= 0) { open = true; close(fd); }
    }
    freeifaddrs(all);
    check("nobody else in the network can knock", !open);

    int fd = knock(*here(), port);
    usleep(20000);
    bloodcast_signin_stop();
    check("stopping sends everybody away", closes(fd) && knock(*here(), port) < 0);
    close(fd);

    int taken = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr = *here() };
    socklen_t size = sizeof at;
    bind(taken, (struct sockaddr *)&at, size), listen(taken, 1), getsockname(taken, (struct sockaddr *)&at, &size);
    check("a port that another program has is not shared", !listen_for(ntohs(at.sin_port), 60) && !strcmp(answer(), "over"));
    close(taken);

    port = listen_for(0, 60);
    int second = socket(AF_INET, SOCK_STREAM, 0), on = 1;
    setsockopt(second, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    setsockopt(second, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on);
    at.sin_port = htons((uint16_t)port);
    check("and no other program can take ours", bind(second, (struct sockaddr *)&at, sizeof at) != 0);
    close(second);
    check("a state that could be guessed is not taken", !bloodcast_signin_listen(0, 60, (const uint8_t *)"abc", 3, (const uint8_t *)PAGE, strlen(PAGE)));

    int before = g_woken;
    port = listen_for(0, 1);
    check("when the time is up it says so", !strcmp(answer(), "over") && g_woken == before + 1);
    check("and nobody listens any more", knock(*here(), port) < 0);
    bloodcast_signin_stop();
    bloodcast_signin_stop();
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    right_one();
    wrong_ones();
    crowd();
    where_and_how_long();
    return g_bad != 0;
}
