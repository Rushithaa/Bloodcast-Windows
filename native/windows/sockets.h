// What signin.h and converse.h use of POSIX, in the words of Winsock. Only they include it. A socket fits in an `int`: handles have no more
// than 32 bits that count.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Of mswsock.h.
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

typedef SSIZE_T ssize_t;
#define strncasecmp _strnicmp
#define strcasecmp _stricmp

static inline char *bc_strndup(const char *text, size_t most) {
    size_t n = strnlen(text, most);
    char *out = malloc(n + 1);
    if (out) memcpy(out, text, n), out[n] = 0;
    return out;
}
#define strndup bc_strndup

static inline void *bc_memmem(const void *in, size_t len, const void *what, size_t n) {
    for (const char *at = in; n <= len; at++, len--) if (!memcmp(at, what, n)) return (void *)at;
    return NULL;
}
#define memmem bc_memmem

static inline char *bc_strcasestr(const char *in, const char *what) {
    size_t n = strlen(what);
    for (; *in; in++) if (!_strnicmp(in, what, n)) return (char *)in;
    return NULL;
}
#define strcasestr bc_strcasestr

static inline int bc_entropy(void *out, size_t len) { return BCryptGenRandom(NULL, out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) ? -1 : 0; }
#define getentropy bc_entropy

// --- Time

#define CLOCK_MONOTONIC 1
static inline int bc_clock(int which, struct timespec *t) {
    (void)which;
    ULONGLONG ms = GetTickCount64();
    t->tv_sec = (time_t)(ms / 1000), t->tv_nsec = (long)(ms % 1000) * 1000000;
    return 0;
}
#define clock_gettime bc_clock

// --- Threads

typedef HANDLE pthread_t;
typedef struct { void *(*run)(void *); void *data; } BcThread;
static inline unsigned __stdcall bc_thread_runs(void *data) {
    BcThread t = *(BcThread *)data;
    free(data);
    t.run(t.data);
    return 0;
}
static inline int bc_thread(pthread_t *out, const void *how, void *(*run)(void *), void *data) {
    (void)how;
    BcThread *t = malloc(sizeof *t);
    if (!t) return ENOMEM;
    *t = (BcThread){ run, data };
    *out = (HANDLE)_beginthreadex(NULL, 0, bc_thread_runs, t, 0, NULL);
    if (*out) return 0;
    free(t);
    return EAGAIN;
}
static inline int bc_join(pthread_t t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); return 0; }
#define pthread_create bc_thread
#define pthread_join(t, out) bc_join(t)
#define pthread_detach CloseHandle

// --- Sockets

static inline int bc_wrong(void) {
    int e = WSAGetLastError();
    errno = e == WSAEWOULDBLOCK ? EAGAIN : e == WSAEINTR ? EINTR : e == WSAEINPROGRESS ? EINPROGRESS : EIO;
    return -1;
}
static inline bool bc_net(void) {
    static atomic_int ready;
    WSADATA about;
    if (!ready) ready = WSAStartup(MAKEWORD(2, 2), &about) ? -1 : 1;
    return ready > 0;
}
static inline int bc_socket(int family, int type, int protocol) {
    if (!bc_net()) return -1;
    SOCKET s = WSASocketW(family, type, protocol, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
    if (s == INVALID_SOCKET) return -1;
    // Else a device that is not there would end a question to all others.
    BOOL no = FALSE;
    DWORD some;
    if (type == SOCK_DGRAM) WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof no, NULL, 0, &some, NULL, NULL);
    return (int)s;
}
static inline int bc_connect(int fd, const struct sockaddr *to, int len) {
    if (!connect((SOCKET)fd, to, len)) return 0;
    bc_wrong();
    if (errno == EAGAIN) errno = EINPROGRESS;
    return -1;
}
static inline int bc_accept(int fd, struct sockaddr *who, int *len) {
    SOCKET s = accept((SOCKET)fd, who, len);
    if (s == INVALID_SOCKET) return bc_wrong();
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    return (int)s;
}
static inline ssize_t bc_recv(int fd, void *out, size_t cap, int how) {
    int n = recv((SOCKET)fd, out, cap > INT_MAX ? INT_MAX : (int)cap, how);
    return n < 0 ? bc_wrong() : n;
}
static inline ssize_t bc_send(int fd, const void *bytes, size_t len, int how) {
    int n = send((SOCKET)fd, bytes, len > INT_MAX ? INT_MAX : (int)len, how);
    return n < 0 ? bc_wrong() : n;
}
static inline int bc_poll(struct pollfd *all, unsigned long count, int ms) { int n = WSAPoll(all, count, ms); return n < 0 ? bc_wrong() : n; }
static inline int bc_open_flags(int fd, int what) {
    u_long on = 1;
    return what == 1 ? ioctlsocket((SOCKET)fd, FIONBIO, &on) : 0;
}
static inline int bc_lookup(const char *host, const char *port, const struct addrinfo *want, struct addrinfo **out) { return bc_net() ? getaddrinfo(host, port, want, out) : -1; }

// Two ends that only know each other, to wake who waits for sockets.
static inline int bc_pipe(int ends[2]) {
    struct sockaddr_in at[2] = {};
    bool ok = true;
    for (int i = 0; i < 2; i++) {
        int size = sizeof at[i];
        at[i] = (struct sockaddr_in){ .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        ends[i] = bc_socket(AF_INET, SOCK_DGRAM, 0);
        ok = ok && ends[i] >= 0 && !bind((SOCKET)ends[i], (struct sockaddr *)&at[i], size) && !getsockname((SOCKET)ends[i], (struct sockaddr *)&at[i], &size);
    }
    for (int i = 0; i < 2; i++) ok = ok && !connect((SOCKET)ends[i], (struct sockaddr *)&at[!i], sizeof *at);
    if (ok) return 0;
    for (int i = 0; i < 2; i++) if (ends[i] >= 0) closesocket((SOCKET)ends[i]);
    return -1;
}

// `bloodcast_signin_listen` wants a port that nobody shares. That is what this one does here, and SO_REUSEADDR is the opposite.
#undef SO_REUSEADDR
#define SO_REUSEADDR (~0x0004)
#define F_SETFD 0
#define F_SETFL 1
#define FD_CLOEXEC 0
#define O_NONBLOCK 0
#define SHUT_WR SD_SEND
#define fcntl(fd, what, how) bc_open_flags(fd, what)
#define socket bc_socket
#define accept bc_accept
#define connect bc_connect
#define recv bc_recv
#define send bc_send
#define poll bc_poll
#define pipe bc_pipe
#define getaddrinfo bc_lookup
#define close(fd) closesocket((SOCKET)(fd))
#define write(fd, bytes, len) bc_send(fd, bytes, len, 0)
#define setsockopt(fd, level, name, at, len) setsockopt((SOCKET)(fd), level, name, (const char *)(at), len)
#define getsockopt(fd, level, name, at, len) getsockopt((SOCKET)(fd), level, name, (char *)(at), len)
