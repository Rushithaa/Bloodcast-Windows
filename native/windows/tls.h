// Encrypted lines by Schannel, with the calls that converse.h knows from libcurl.
#pragma once
#include "sockets.h"
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <wincrypt.h>

enum { TLS_OPENS_MS = 5000, TLS_SENDS_MS = 10000, TLS_ROOM = 64 << 10, TLS_LATER = 81 };

typedef struct {
    char host[300], port[8];
    int fd;
    bool has_way, has_context, ended;
    CredHandle way;
    CtxtHandle context;
    SecPkgContext_StreamSizes sizes;
    uint8_t in[TLS_ROOM], out[TLS_ROOM];
    size_t have;
    uint8_t *plain;
    size_t left;
} Tls;

static void *tls_begin(void) {
    Tls *t = calloc(1, sizeof *t);
    if (t) t->fd = -1;
    return t;
}

// Only the address is taken. All else is as libcurl is told there.
static int tls_set(void *data, int what, ...) {
    Tls *t = data;
    if (what != 10002) return 0;
    va_list more;
    va_start(more, what);
    const char *url = va_arg(more, const char *);
    va_end(more);
    const char *at = strstr(url, "://");
    if (!at) return 1;
    at += 3;
    size_t n = strcspn(at, "/?#");
    const char *colon = at + n;
    while (colon > at && *colon != ':' && *colon != ']') colon--;
    bool has_port = colon > at && *colon == ':';
    size_t host = has_port ? (size_t)(colon - at) : n;
    bool six = host > 2 && *at == '[';
    if (!host || host >= sizeof t->host) return 1;
    snprintf(t->host, sizeof t->host, "%.*s", (int)(six ? host - 2 : host), at + six);
    snprintf(t->port, sizeof t->port, "%.*s", has_port ? (int)(n - host - 1) : 3, has_port ? colon + 1 : "443");
    return 0;
}

static bool tls_waits(Tls *t, short what, ULONGLONG until) {
    struct pollfd p = { .fd = (SOCKET)t->fd, .events = what };
    ULONGLONG now = GetTickCount64();
    return now < until && poll(&p, 1, (int)(until - now)) > 0;
}

static bool tls_flush(Tls *t, const void *bytes, size_t len, ULONGLONG until) {
    for (size_t at = 0; at < len;) {
        ssize_t n = send(t->fd, (const char *)bytes + at, len - at, 0);
        if (n > 0) at += (size_t)n;
        else if (errno != EAGAIN || !tls_waits(t, POLLOUT, until)) return false;
    }
    return true;
}

// Windows looks at who vouches for the other side, and for the name that was asked for.
static bool tls_shakes(Tls *t, ULONGLONG until) {
    wchar_t name[300];
    if (!MultiByteToWideChar(CP_UTF8, 0, t->host, -1, name, 300)) return false;
    SCHANNEL_CRED how = { .dwVersion = SCHANNEL_CRED_VERSION, .dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO | SCH_CRED_AUTO_CRED_VALIDATION };
    if (AcquireCredentialsHandleW(NULL, (wchar_t *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &how, NULL, NULL, &t->way, NULL)) return false;
    t->has_way = true;
    const DWORD asks = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_USE_SUPPLIED_CREDS;
    for (bool reads = false;;) {
        if (reads) {
            if (t->have == sizeof t->in) return false;
            ssize_t n = recv(t->fd, t->in + t->have, sizeof t->in - t->have, 0);
            if (!n || (n < 0 && (errno != EAGAIN || !tls_waits(t, POLLIN, until)))) return false;
            if (n < 0) continue;
            t->have += (size_t)n;
        }
        SecBuffer in[2] = { { (ULONG)t->have, SECBUFFER_TOKEN, t->in }, { 0, SECBUFFER_EMPTY, NULL } }, out = { 0, SECBUFFER_TOKEN, NULL };
        SecBufferDesc gets = { SECBUFFER_VERSION, 2, in }, gives = { SECBUFFER_VERSION, 1, &out };
        DWORD got = 0;
        SECURITY_STATUS s = InitializeSecurityContextW(&t->way, t->has_context ? &t->context : NULL, name, asks, 0, 0, t->has_context ? &gets : NULL, 0, t->has_context ? NULL : &t->context, &gives, &got, NULL);
        if (s == SEC_E_INCOMPLETE_MESSAGE) { reads = true; continue; }
        if (s == SEC_E_OK || s == SEC_I_CONTINUE_NEEDED) t->has_context = true;
        bool sent = true;
        if (out.pvBuffer) sent = tls_flush(t, out.pvBuffer, out.cbBuffer, until), FreeContextBuffer(out.pvBuffer);
        if (!sent || (s != SEC_E_OK && s != SEC_I_CONTINUE_NEEDED)) return false;
        size_t extra = in[1].BufferType == SECBUFFER_EXTRA ? in[1].cbBuffer : 0;
        memmove(t->in, t->in + t->have - extra, extra);
        t->have = extra;
        if (s == SEC_E_OK) return !QueryContextAttributesW(&t->context, SECPKG_ATTR_STREAM_SIZES, &t->sizes);
        reads = !extra;
    }
}

static int tls_run(void *data) {
    Tls *t = data;
    ULONGLONG until = GetTickCount64() + TLS_OPENS_MS;
    struct addrinfo want = { .ai_socktype = SOCK_STREAM }, *all = NULL;
    if (getaddrinfo(t->host, t->port, &want, &all)) return 6;
    for (struct addrinfo *a = all; a && t->fd < 0; a = a->ai_next) {
        t->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (t->fd < 0) continue;
        fcntl(t->fd, F_SETFL, O_NONBLOCK);
        int bad = 0, size = sizeof bad;
        if (!connect(t->fd, a->ai_addr, (int)a->ai_addrlen) || (errno == EINPROGRESS && tls_waits(t, POLLOUT, until) && !getsockopt(t->fd, SOL_SOCKET, SO_ERROR, &bad, &size) && !bad)) break;
        close(t->fd);
        t->fd = -1;
    }
    freeaddrinfo(all);
    return t->fd < 0 ? 7 : tls_shakes(t, until) ? 0 : 35;
}

static int tls_tell(void *data, int what, ...) {
    va_list more;
    va_start(more, what);
    *va_arg(more, int *) = ((Tls *)data)->fd;
    va_end(more);
    return 0;
}

static int tls_send(void *data, const void *bytes, size_t len, size_t *sent) {
    Tls *t = data;
    size_t n = len, most = sizeof t->out - t->sizes.cbHeader - t->sizes.cbTrailer;
    if (most > t->sizes.cbMaximumMessage) most = t->sizes.cbMaximumMessage;
    if (n > most) n = most;
    memcpy(t->out + t->sizes.cbHeader, bytes, n);
    SecBuffer part[4] = {
        { t->sizes.cbHeader, SECBUFFER_STREAM_HEADER, t->out }, { (ULONG)n, SECBUFFER_DATA, t->out + t->sizes.cbHeader },
        { t->sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, t->out + t->sizes.cbHeader + n }, { 0, SECBUFFER_EMPTY, NULL } };
    SecBufferDesc all = { SECBUFFER_VERSION, 4, part };
    if (EncryptMessage(&t->context, 0, &all, 0) || !tls_flush(t, t->out, part[0].cbBuffer + part[1].cbBuffer + part[2].cbBuffer, GetTickCount64() + TLS_SENDS_MS)) return 55;
    *sent = n;
    return 0;
}

static int tls_recv(void *data, void *out, size_t cap, size_t *got) {
    Tls *t = data;
    while (!t->left && !t->ended) {
        // What came behind the last that was told waits at the end.
        if (t->plain) memmove(t->in, t->in + sizeof t->in - t->have, t->have), t->plain = NULL;
        if (t->have) {
            SecBuffer part[4] = { { (ULONG)t->have, SECBUFFER_DATA, t->in } };
            SecBufferDesc all = { SECBUFFER_VERSION, 4, part };
            SECURITY_STATUS s = DecryptMessage(&t->context, &all, 0, NULL);
            if (s == SEC_E_OK || s == SEC_I_CONTEXT_EXPIRED) {
                size_t extra = 0;
                uint8_t *from = NULL;
                for (int i = 0; i < 4; i++) {
                    if (part[i].BufferType == SECBUFFER_DATA && part[i].cbBuffer) t->plain = part[i].pvBuffer, t->left = part[i].cbBuffer;
                    if (part[i].BufferType == SECBUFFER_EXTRA) from = part[i].pvBuffer, extra = part[i].cbBuffer;
                }
                if (extra) memmove(t->left ? t->in + sizeof t->in - extra : t->in, from, extra);
                t->have = extra;
                t->ended = s == SEC_I_CONTEXT_EXPIRED;
                continue;
            }
            if (s != SEC_E_INCOMPLETE_MESSAGE || t->have == sizeof t->in) return 56;
        }
        ssize_t n = recv(t->fd, t->in + t->have, sizeof t->in - t->have, 0);
        if (n < 0) return errno == EAGAIN || errno == EINTR ? TLS_LATER : 56;
        if (!n) t->ended = true;
        t->have += (size_t)n;
    }
    size_t n = t->left < cap ? t->left : cap;
    if (n) memcpy(out, t->plain, n), t->plain += n, t->left -= n;
    *got = n;
    return 0;
}

static void tls_end(void *data) {
    Tls *t = data;
    if (t->has_context) DeleteSecurityContext(&t->context);
    if (t->has_way) FreeCredentialsHandle(&t->way);
    if (t->fd >= 0) close(t->fd);
    SecureZeroMemory(t, sizeof *t);
    free(t);
}
