// Hears the one answer that a browser brings back when somebody signs in, on 127.0.0.1 and nowhere else (RFC 8252). Whoever knocks
// without the `state` of this sign-in gets nothing, not even a word. Each system includes it and says how to wake Bloodcast.
#ifdef _WIN32
#include "windows/sockets.h"
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

// A browser opens connections that it may never use, so several can be there at once. None may stay for long.
enum { KNOCKS = 16, KNOCK_SECONDS = 10, MOST_ASKED = 16384 };

typedef struct {
    int fd;
    size_t len;
    time_t until;
    char asked[MOST_ASKED + 1];
} Knock;

typedef struct {
    int door, stop[2];
    unsigned port;
    time_t until;
    char *state, *page;
    // What was heard, once `over` is 1. With -1 it ended without that.
    char *heard;
    _Atomic int over;
    pthread_t thread;
    Knock knocks[KNOCKS];
} SignIn;
static SignIn *signing;

static void signin_wake(void);

static time_t signin_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}

// The text behind `name` in the words of an address, once. `len` is 0 when it is not there, or there twice.
static const char *signin_part(const char *words, size_t all, const char *name, size_t *len) {
    const char *found = NULL;
    size_t n = strlen(name);
    *len = 0;
    for (const char *at = words, *end = words + all; at < end;) {
        const char *stop = memchr(at, '&', (size_t)(end - at)) ?: end;
        if ((size_t)(stop - at) > n && !memcmp(at, name, n)) {
            if (found) { *len = 0; return NULL; }
            found = at + n, *len = (size_t)(stop - found);
        }
        at = stop + 1;
    }
    return found;
}

// Takes as long for a wrong state as for the right one.
static bool signin_same(const char *a, size_t len, const char *b) {
    if (len != strlen(b)) return false;
    unsigned char other = 0;
    for (size_t i = 0; i < len; i++) other |= (unsigned char)(a[i] ^ b[i]);
    return !other;
}

// The words behind the question mark when `asked`, a whole request, is the answer that is waited for, or NULL.
static char *signin_heard(const SignIn *s, char *asked) {
    static const char begin[] = "GET /signin?";
    if (strncmp(asked, begin, sizeof begin - 1)) return NULL;
    char *words = asked + sizeof begin - 1, *line = strstr(words, "\r\n");
    size_t n = strcspn(words, " \r\n#");
    if (!line || (strncmp(words + n, " HTTP/1.1\r\n", 11) && strncmp(words + n, " HTTP/1.0\r\n", 11))) return NULL;
    // A page elsewhere can have a name of its own lead here.
    char host[64];
    snprintf(host, sizeof host, "127.0.0.1:%u", s->port);
    unsigned hosts = 0;
    for (char *h = line + 2; *h && strncmp(h, "\r\n", 2);) {
        char *end = strstr(h, "\r\n");
        if (!end) return NULL;
        if (!strncasecmp(h, "host:", 5)) {
            char *v = h + 5;
            while (*v == ' ') v++;
            if ((size_t)(end - v) != strlen(host) || strncmp(v, host, strlen(host))) return NULL;
            hosts++;
        }
        h = end + 2;
    }
    size_t state, code, error;
    const char *said = signin_part(words, n, "state=", &state);
    if (hosts != 1 || !said || !signin_same(said, state, s->state)) return NULL;
    signin_part(words, n, "code=", &code);
    signin_part(words, n, "error=", &error);
    return !code == !error ? NULL : strndup(words, n);
}

static void signin_say(int fd, const char *page) {
    char head[400];
    int n = snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: no-store\r\n"
        "Referrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n\r\n", strlen(page));
    const char *parts[] = { head, page };
    size_t sizes[] = { (size_t)n, strlen(page) };
    // It is short enough to go at once. A browser that takes nothing is not waited for.
    for (int i = 0; i < 2; i++) for (size_t at = 0; at < sizes[i];) {
#ifdef MSG_NOSIGNAL
        ssize_t sent = send(fd, parts[i] + at, sizes[i] - at, MSG_NOSIGNAL);
#else
        ssize_t sent = send(fd, parts[i] + at, sizes[i] - at, 0);
#endif
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) return;
        at += (size_t)sent;
    }
    shutdown(fd, SHUT_WR);
}

static void signin_drop(Knock *k) {
    if (k->fd >= 0) close(k->fd);
    k->fd = -1;
}

static void signin_let_in(SignIn *s) {
    int fd = accept(s->door, NULL, NULL);
    if (fd < 0) return;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    // With all places taken, the one that is here longest goes. So nobody can keep the browser out.
    Knock *k = s->knocks;
    for (int i = 0; i < KNOCKS && k->fd >= 0; i++) if (s->knocks[i].fd < 0 || s->knocks[i].until < k->until) k = s->knocks + i;
    signin_drop(k);
    k->fd = fd, k->len = 0, k->until = signin_now() + KNOCK_SECONDS;
}

// Reads on. Returns whether this was the answer.
static bool signin_read(SignIn *s, Knock *k) {
    ssize_t n = recv(k->fd, k->asked + k->len, MOST_ASKED - k->len, 0);
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return false;
    if (n <= 0) { signin_drop(k); return false; }
    k->len += (size_t)n;
    k->asked[k->len] = 0;
    if (memchr(k->asked, 0, k->len) || (k->len == MOST_ASKED && !strstr(k->asked, "\r\n\r\n"))) { signin_drop(k); return false; }
    if (!strstr(k->asked, "\r\n\r\n")) return false;
    s->heard = signin_heard(s, k->asked);
    if (s->heard) signin_say(k->fd, s->page);
    signin_drop(k);
    return s->heard != NULL;
}

static void *signin_wait(void *arg) {
    SignIn *s = arg;
    bool stopped = false;
    while (!s->heard && !stopped && signin_now() < s->until) {
        struct pollfd on[KNOCKS + 2] = { { .fd = s->stop[0], .events = POLLIN }, { .fd = s->door, .events = POLLIN } };
        for (int i = 0; i < KNOCKS; i++) on[i + 2] = (struct pollfd){ .fd = s->knocks[i].fd, .events = POLLIN };
        if (poll(on, KNOCKS + 2, 1000) < 0 && errno != EINTR) break;
        stopped = on[0].revents != 0;
        for (int i = 0; i < KNOCKS && !s->heard && !stopped; i++) {
            Knock *k = s->knocks + i;
            if (k->fd < 0 || k->fd != on[i + 2].fd) continue;
            if (on[i + 2].revents) signin_read(s, k);
            else if (signin_now() >= k->until) signin_drop(k);
        }
        if (!s->heard && !stopped && on[1].revents) signin_let_in(s);
    }
    for (int i = 0; i < KNOCKS; i++) signin_drop(s->knocks + i);
    close(s->door);
    s->over = s->heard ? 1 : -1;
    if (!stopped) signin_wake();
    return NULL;
}

// Stops listening, and forgets what was heard.
void bloodcast_signin_stop(void) {
    SignIn *s = signing;
    if (!s) return;
    signing = NULL;
    while (write(s->stop[1], "x", 1) < 0 && errno == EINTR) {}
    pthread_join(s->thread, NULL);
    close(s->stop[0]), close(s->stop[1]);
    free(s->heard), free(s->state), free(s->page), free(s);
}

// Listens for `seconds` for the answer with this `state`, which gets `page` for a reply. With 0 for `port` on any that is free.
// Returns the port, or 0 when another program has it.
uint64_t bloodcast_signin_listen(uint64_t port, uint64_t seconds, const uint8_t *state, size_t state_len, const uint8_t *page, size_t page_len) {
    bloodcast_signin_stop();
    if (port > 65535 || state_len < 20 || state_len > 200) return 0;
    int door = socket(AF_INET, SOCK_STREAM, 0), on = 1;
    if (door < 0) return 0;
    fcntl(door, F_SETFD, FD_CLOEXEC);
    fcntl(door, F_SETFL, O_NONBLOCK);
    // For a second try right after the first. It lets nobody share the port.
    setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in here = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t size = sizeof here;
    SignIn *s = calloc(1, sizeof *s);
    if (!s) abort();
    if (bind(door, (struct sockaddr *)&here, size) || listen(door, KNOCKS) || getsockname(door, (struct sockaddr *)&here, &size) || pipe(s->stop)) {
        close(door), free(s);
        return 0;
    }
    for (int i = 0; i < 2; i++) fcntl(s->stop[i], F_SETFD, FD_CLOEXEC);
    for (int i = 0; i < KNOCKS; i++) s->knocks[i].fd = -1;
    s->door = door, s->port = ntohs(here.sin_port), s->until = signin_now() + (time_t)seconds;
    s->state = strndup((const char *)state, state_len);
    s->page = strndup((const char *)page, page_len);
    if (!s->state || !s->page) abort();
    if (pthread_create(&s->thread, NULL, signin_wait, s)) {
        close(door), close(s->stop[0]), close(s->stop[1]);
        free(s->state), free(s->page), free(s);
        return 0;
    }
    signing = s;
    return s->port;
}

// Writes what was heard and returns its length, -1 while there is nothing yet, or -2 when the time was up.
int64_t bloodcast_signin_answer(uint8_t *out, size_t cap) {
    if (!signing || signing->over < 0) return -2;
    if (!signing->over) return -1;
    size_t n = strlen(signing->heard);
    if (n > cap) return -2;
    memcpy(out, signing->heard, n);
    return (int64_t)n;
}
