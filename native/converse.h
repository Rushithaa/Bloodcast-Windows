// A conversation with a device or a service that is no website: what is told and heard on one line that stays open while an extension
// thinks between two sentences. Blood decides who may be spoken to (lines.blood). The systems include this, and call `line_talk` beside
// the search. Encryption and its certificates are left to the system's libcurl, which is only loaded for that, or to
// Schannel on Windows (windows/tls.h).
#pragma once
#include "charset.h"
#ifdef _WIN32
#include "windows/sockets.h"
#include "windows/tls.h"
#else
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

#define LINE_MOST (4u << 20)
enum { LINE_OPENS_MS = 5000, LINE_HEARS_MS = 10000, LINE_FINDS_MS = 1000, LINE_ALL_MS = 40000 };

typedef struct Line {
    struct Line *next;
    char *address;
    atomic_int holders;
    // Nobody waits for it any more.
    atomic_bool ended;
    // It is closed, or never opened, and is not opened again.
    bool begun, over, udp, ws;
    int fd;
    void *curl;
    // When it stops to wait: for this step, and for all of them.
    int64_t until, end;
    // What came and was not taken yet.
    uint8_t *rest;
    size_t have, room;
} Line;

// What grows: the answer.
typedef struct { char *data; size_t len, room; } Said;

static void said_add(Said *s, const void *bytes, size_t len) {
    if (s->len + len + 1 > s->room) {
        s->room = (s->len + len + 1) * 2;
        s->data = realloc(s->data, s->room);
        if (!s->data) abort();
    }
    memcpy(s->data + s->len, bytes, len);
    s->data[s->len += len] = 0;
}

// --- The system's libcurl

static struct {
    void *(*begin)(void);
    int (*set)(void *, int, ...), (*run)(void *), (*tell)(void *, int, ...);
    int (*send)(void *, const void *, size_t, size_t *), (*recv)(void *, void *, size_t, size_t *);
    void (*end)(void *);
} line_curl;

static bool line_has_curl(void) {
    static atomic_int known;
    if (known) return known > 0;
#ifdef _WIN32
    line_curl.begin = tls_begin, line_curl.set = tls_set, line_curl.run = tls_run, line_curl.tell = tls_tell;
    line_curl.send = tls_send, line_curl.recv = tls_recv, line_curl.end = tls_end;
    known = 1;
    return true;
#else
#ifdef __APPLE__
    void *lib = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    void *lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libcurl-gnutls.so.4", RTLD_NOW | RTLD_LOCAL);
#endif
    if (lib) {
        *(void **)&line_curl.begin = dlsym(lib, "curl_easy_init"), *(void **)&line_curl.set = dlsym(lib, "curl_easy_setopt");
        *(void **)&line_curl.run = dlsym(lib, "curl_easy_perform"), *(void **)&line_curl.tell = dlsym(lib, "curl_easy_getinfo");
        *(void **)&line_curl.send = dlsym(lib, "curl_easy_send"), *(void **)&line_curl.recv = dlsym(lib, "curl_easy_recv");
        *(void **)&line_curl.end = dlsym(lib, "curl_easy_cleanup");
    }
    bool all = lib && line_curl.begin && line_curl.set && line_curl.run && line_curl.tell && line_curl.send && line_curl.recv && line_curl.end;
    known = all ? 1 : -1;
    return all;
#endif
}

// --- Opening

static int64_t line_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Waits until the line can be read or written. Returns false when it takes too long, or nobody waits any more.
static bool line_waits(Line *l, short what) {
    while (!l->ended) {
        int64_t left = l->until - line_now();
        if (left <= 0) return false;
        struct pollfd p = { .fd = l->fd, .events = what };
        // A look now and then at whether it is still wanted.
        int n = poll(&p, 1, left < 200 ? (int)left : 200);
        if (n > 0) return true;
        if (n < 0 && errno != EINTR) return false;
    }
    return false;
}

// Whether an address can only be this computer or one in the same network. A name that says so could lead elsewhere.
static bool line_is_near(const struct sockaddr *a, bool udp) {
    if (a->sa_family == AF_INET) {
        uint32_t n = ntohl(((const struct sockaddr_in *)(const void *)a)->sin_addr.s_addr);
        return n >> 24 == 127 || n >> 24 == 10 || n >> 20 == 0xAC1 || n >> 16 == 0xC0A8 || n >> 16 == 0xA9FE || (udp && n == 0xFFFFFFFF);
    }
    if (a->sa_family != AF_INET6) return false;
    const uint8_t *b = ((const struct sockaddr_in6 *)(const void *)a)->sin6_addr.s6_addr;
    static const uint8_t own[16] = { [15] = 1 };
    return !memcmp(b, own, 16) || (b[0] == 0xFE && (b[1] & 0xC0) == 0x80) || (b[0] & 0xFE) == 0xFC;
}

// How long the next step may take, which is never longer than what is left for all of them.
static void line_gives(Line *l, int64_t ms) {
    l->until = line_now() + ms;
    if (l->end && l->end < l->until) l->until = l->end;
}

static bool line_open_plain(Line *l, const char *host, const char *port) {
    struct addrinfo want = { .ai_socktype = l->udp ? SOCK_DGRAM : SOCK_STREAM }, *all = NULL;
    if (getaddrinfo(host, port, &want, &all)) return false;
    for (struct addrinfo *a = all; a && l->fd < 0 && !l->ended; a = a->ai_next) {
        if (!line_is_near(a->ai_addr, l->udp)) continue;
        int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol), yes = 1;
        if (fd < 0) continue;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETFL, O_NONBLOCK);
#ifdef SO_NOSIGPIPE
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#endif
        l->fd = fd;
        if (l->udp) {
            // It is not connected: every device that is asked answers by itself.
            setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
            memcpy(l->rest = calloc(1, sizeof(struct sockaddr_storage)), a->ai_addr, a->ai_addrlen);
            l->have = a->ai_addrlen;
            break;
        }
        int bad = 0;
        socklen_t size = sizeof bad;
        line_gives(l, LINE_OPENS_MS);
        if (!connect(fd, a->ai_addr, a->ai_addrlen) || (errno == EINPROGRESS && line_waits(l, POLLOUT) && !getsockopt(fd, SOL_SOCKET, SO_ERROR, &bad, &size) && !bad)) break;
        close(fd);
        l->fd = -1;
    }
    freeaddrinfo(all);
    return l->fd >= 0;
}

static bool line_open_curl(Line *l, const char *place) {
    char url[400];
    // One that was cut off would lead elsewhere.
    if ((size_t)snprintf(url, sizeof url, "https://%s", place) >= sizeof url) return false;
    if (!line_has_curl() || !(l->curl = line_curl.begin())) return false;
    // The address, only connect, no signals, the time, and no other protocol than the one that is spoken.
    line_curl.set(l->curl, 10002, url), line_curl.set(l->curl, 141, 1L), line_curl.set(l->curl, 99, 1L), line_curl.set(l->curl, 78, (long)LINE_OPENS_MS / 1000), line_curl.set(l->curl, 226, 0L);
    int fd = -1;
    if (line_curl.run(l->curl) || line_curl.tell(l->curl, 0x50002C, &fd) || fd < 0) return false;
    l->fd = fd;
    return true;
}

// --- Bytes

static bool line_write(Line *l, const void *bytes, size_t len) {
    for (size_t at = 0; at < len;) {
        size_t n = 0;
        if (l->curl) {
            int code = line_curl.send(l->curl, (const char *)bytes + at, len - at, &n);
            if (code && code != 81) return false;
        } else {
#ifdef MSG_NOSIGNAL
            ssize_t sent = send(l->fd, (const char *)bytes + at, len - at, MSG_NOSIGNAL);
#else
            ssize_t sent = send(l->fd, (const char *)bytes + at, len - at, 0);
#endif
            if (sent < 0 && errno != EAGAIN && errno != EINTR) return false;
            n = sent > 0 ? (size_t)sent : 0;
        }
        at += n;
        if (!n && !line_waits(l, POLLOUT)) return false;
    }
    return true;
}

// More of what comes, behind what is there. Returns false at the end, also of the time: there can always be a little more.
static bool line_more(Line *l) {
    if (l->have >= LINE_MOST + 64 || line_now() >= l->until) return false;
    if (l->room - l->have < 16384) {
        l->room = l->room * 2 + 32768;
        l->rest = realloc(l->rest, l->room);
        if (!l->rest) abort();
    }
    while (!l->ended) {
        ssize_t n = 0;
        bool later = false;
        if (l->curl) {
            size_t got = 0;
            int code = line_curl.recv(l->curl, l->rest + l->have, l->room - l->have, &got);
            later = code == 81;
            n = code ? -1 : (ssize_t)got;
        } else {
            n = recv(l->fd, l->rest + l->have, l->room - l->have, 0);
            later = n < 0 && (errno == EAGAIN || errno == EINTR);
        }
        if (n > 0) { l->have += (size_t)n; return true; }
        if (!later) return false;
        if (!line_waits(l, POLLIN)) return false;
    }
    return false;
}

static void line_took(Line *l, size_t n) { memmove(l->rest, l->rest + n, l->have -= n); }

// --- WebSocket

static bool line_frame(Line *l, int kind, const void *bytes, size_t len) {
    uint8_t head[14] = { (uint8_t)(0x80 | kind) }, *key;
    size_t n = 2;
    if (len < 126) head[1] = (uint8_t)len;
    else if (len < 65536) head[1] = 126, head[2] = (uint8_t)(len >> 8), head[3] = (uint8_t)len, n = 4;
    else { head[1] = 127; for (int i = 0; i < 8; i++) head[2 + i] = (uint8_t)((uint64_t)len >> (56 - 8 * i)); n = 10; }
    head[1] |= 0x80, key = head + n;
    if (getentropy(key, 4)) return false;
    uint8_t *all = malloc(n + 4 + len);
    if (!all) abort();
    memcpy(all, head, n + 4);
    for (size_t i = 0; i < len; i++) all[n + 4 + i] = ((const uint8_t *)bytes)[i] ^ key[i & 3];
    bool ok = line_write(l, all, n + 4 + len);
    free(all);
    return ok;
}

// The next message, whole. The other side can ask in between whether anyone is there, and that is answered.
static bool line_message(Line *l, Said *out) {
    while (line_now() < l->until) {
        while (l->have < 2) if (!line_more(l)) return false;
        size_t n = 2, len = l->rest[1] & 127, more = len == 126 ? 2 : len == 127 ? 8 : 0;
        // What comes from there is never masked.
        if (l->rest[1] & 128 || l->rest[0] & 0x70) return false;
        while (l->have < n + more) if (!line_more(l)) return false;
        if (more) for (len = 0; more; more--) len = len << 8 | l->rest[n++];
        if (len > LINE_MOST || out->len + len > LINE_MOST) return false;
        while (l->have < n + len) if (!line_more(l)) return false;
        int kind = l->rest[0] & 15;
        bool last = l->rest[0] & 128;
        if (kind == 8 || (kind == 9 && !line_frame(l, 10, l->rest + n, len))) return false;
        if (kind < 3) said_add(out, l->rest + n, len);
        line_took(l, n + len);
        if (kind < 3 && last) return true;
    }
    return false;
}

static bool line_upgrade(Line *l, const char *place, const char *way) {
    uint8_t raw[16];
    char key[25], ask[1200];
    static const char signs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (getentropy(raw, sizeof raw)) return false;
    // Only that it is another one each time matters, so the last sign can be any that is allowed.
    for (int i = 0; i < 21; i++) key[i] = signs[raw[i % 16] >> (i > 15 ? 2 : 0) & 63];
    memcpy(key + 21, "A==", 4);
    int n = snprintf(ask, sizeof ask, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n\r\n", *way ? way : "/", place, key);
    if (n < 0 || (size_t)n >= sizeof ask || !line_write(l, ask, (size_t)n)) return false;
    for (uint8_t *end = NULL; !end;) {
        if (l->have > 16384 || !line_more(l)) return false;
        end = memmem(l->rest, l->have, "\r\n\r\n", 4);
        if (end && (l->have < 12 || memcmp(l->rest, "HTTP/1.1 101", 12))) return false;
        if (end) line_took(l, (size_t)(end - l->rest) + 4);
    }
    return true;
}

// `KIND://HOST:PORT/WAY`, which Blood has looked at.
static bool line_open(Line *l) {
    l->begun = true;
    char all[600], *place = strstr(l->address, "://");
    if (!place || strlen(l->address) >= sizeof all) return false;
    size_t kind = (size_t)(place - l->address);
    bool hidden = (kind == 3 && (!memcmp(l->address, "wss", 3) || !memcmp(l->address, "tls", 3)));
    l->ws = !memcmp(l->address, "ws", 2), l->udp = kind == 3 && !memcmp(l->address, "udp", 3);
    strcpy(all, place + 3);
    char *way = strchr(all, '/'), empty[1] = "";
    char rest[600];
    strcpy(rest, way ? way : empty);
    if (way) *way = 0;
    for (char *c = rest; *c; c++) if (*c <= ' ' || *c == 127) return false;
    if (hidden) { if (!line_open_curl(l, all)) return false; } else {
        char host[600], *colon = strrchr(strcpy(host, all), ':');
        if (colon) *colon++ = 0;
        if (!line_open_plain(l, host, colon ? colon : "80")) return false;
    }
    line_gives(l, LINE_HEARS_MS);
    return !l->ws || line_upgrade(l, all, rest);
}

// --- Telling and hearing

// Whether the line of text that begins at `at` begins with `start`, where `?` is any sign.
static bool line_begins(const uint8_t *at, size_t len, const char *start) {
    size_t n = strlen(start);
    if (len < n) return false;
    for (size_t i = 0; i < n; i++) if (start[i] != '?' && start[i] != (char)at[i]) return false;
    return true;
}

// How much of what is there is what is waited for, or 0 while it is not all there. The lines before `from` were looked at already.
static size_t line_heard(Line *l, const char *what, bool bytes, size_t *from) {
    if (!strcmp(what, "*")) return 0;
    if (bytes) {
        size_t n = strtoul(what, NULL, 10);
        return n ? (l->have >= n ? n : 0) : l->have;
    }
    for (size_t at = *from; at < l->have; *from = at) {
        uint8_t *end = memchr(l->rest + at, '\n', l->have - at);
        if (!end) return 0;
        size_t next = (size_t)(end - l->rest) + 1;
        if (line_begins(l->rest + at, next - at, what)) return next;
        at = next;
    }
    return 0;
}

static bool line_hear(Line *l, const char *what, bool bytes, Said *out) {
    line_gives(l, l->udp ? LINE_FINDS_MS : LINE_HEARS_MS);
    if (l->udp) {
        char some[2048];
        ssize_t n = -1;
        while (line_waits(l, POLLIN)) if ((n = recv(l->fd, some, sizeof some, 0)) >= 0 || (errno != EAGAIN && errno != EINTR)) break;
        if (n >= 0) said_add(out, some, (size_t)n);
        return n >= 0;
    }
    if (l->ws) {
        // What it did not ask about can come in between.
        do {
            out->len = 0;
            if (!line_message(l, out)) return false;
        } while (*what && (!out->len || !memmem(out->data, out->len, what, strlen(what))));
        return true;
    }
    size_t n, from = 0;
    while (!(n = line_heard(l, what, bytes, &from))) if (!line_more(l)) break;
    if (!n && !strcmp(what, "*")) n = l->have;
    if (!n) return false;
    said_add(out, l->rest, n);
    line_took(l, n);
    return true;
}

static bool line_tell(Line *l, const char *text, bool bytes) {
    size_t len = strlen(text);
    char *raw = NULL;
    if (bytes) {
        raw = malloc(len / 2 + 1);
        if (!raw) abort();
        for (size_t i = 0; i + 1 < len; i += 2) raw[i / 2] = (char)strtol((char[]){ text[i], text[i + 1], 0 }, NULL, 16);
        text = raw, len /= 2;
    } else if (!l->ws && !l->udp) {
        // Whole lines, with the end that all of these services want.
        size_t n = 0;
        raw = malloc(len * 2 + 2);
        if (!raw) abort();
        for (size_t i = 0; i <= len; i++) {
            char c = i < len ? text[i] : '\n';
            if (i == len && len && text[len - 1] == '\n') break;
            if (c == '\n') raw[n++] = '\r';
            raw[n++] = c;
        }
        text = raw, len = n;
    }
    line_gives(l, LINE_HEARS_MS);
    bool ok = l->ws ? line_frame(l, bytes ? 2 : 1, text, len) : l->udp ? sendto(l->fd, text, len, 0, (struct sockaddr *)(void *)l->rest, (socklen_t)l->have) == (ssize_t)len : line_write(l, text, len);
    free(raw);
    return ok;
}

// One text of a JSON list. What is no UTF-8 is read as Latin letters, one for each byte.
static void said_text(Said *out, const Said *one, bool bytes) {
    if (out->len > 1) said_add(out, ",", 1);
    said_add(out, "\"", 1);
    bool plain = !one->len || is_utf8((const unsigned char *)one->data, one->len);
    for (size_t i = 0; i < one->len; i++) {
        unsigned char c = (unsigned char)one->data[i];
        char some[8];
        if (!bytes && c == '\r' && i + 1 < one->len && one->data[i + 1] == '\n') continue;
        if (bytes) said_add(out, some, (size_t)snprintf(some, sizeof some, "%02x", c));
        else if (c < 32 || c == '"' || c == '\\' || (c > 126 && !plain)) said_add(out, some, (size_t)snprintf(some, sizeof some, "\\u%04x", c));
        else said_add(out, &c, 1);
    }
    said_add(out, "\"", 1);
}

// Says and hears in turn. `steps` has a zero byte after each: `t` and what is told, or `h` and what is waited for. Over a WebSocket that is
// a message with this in it. Else it is the first line that begins so, with those before it, or `*` for all until the end. Of bytes it
// is how many. Returns what was heard
// as a JSON list of texts, or of hexadecimal bytes, to be freed. When it ends too early the list is shorter, and NULL without anything.
static char *line_talk(Line *l, const char *steps, size_t len, bool bytes) {
    Said out = {}, one = {};
    l->end = line_now() + LINE_ALL_MS;
    size_t heard = 0;
    said_add(&out, "[", 1);
    if (!l->begun && !line_open(l)) l->over = true;
    for (size_t at = 0; at < len && !l->over; at += strlen(steps + at) + 1) {
        const char *step = steps + at;
        if (*step == 't') { if (!line_tell(l, step + 1, bytes)) l->over = true; continue; }
        one.len = 0;
        if (line_now() < l->end && line_hear(l, step + 1, bytes, &one) && out.len < LINE_MOST) said_text(&out, &one, bytes), heard++;
        // Nobody else in the network answers.
        else if (l->udp) break;
        else l->over = true;
    }
    said_add(&out, "]", 1);
    free(one.data);
    if (l->over && !heard) { free(out.data); return NULL; }
    return out.data;
}

// --- Whose they are

static void line_drop(Line *l) {
    if (atomic_fetch_sub(&l->holders, 1) > 1) return;
    if (l->curl) line_curl.end(l->curl); else if (l->fd >= 0) close(l->fd);
    free(l->rest);
    free(l->address);
    free(l);
}

// The line to `address` in `all`, a new one when there is none yet, held for who asks.
static Line *line_for(Line **all, const char *address) {
    Line *l = *all;
    while (l && strcmp(l->address, address)) l = l->next;
    if (!l) {
        l = calloc(1, sizeof *l);
        if (!l || !(l->address = strdup(address))) abort();
        l->fd = -1, l->holders = 1, l->next = *all, *all = l;
    }
    atomic_fetch_add(&l->holders, 1);
    return l;
}

static void lines_end(Line **all) {
    for (Line *l = *all, *next; l; l = next) next = l->next, l->ended = true, line_drop(l);
    *all = NULL;
}
