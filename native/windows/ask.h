// One question of an extension to a site, by WinHTTP. Blood has looked at who may be asked. It waits, so it is called beside the loop.
// Only talk.c includes this.
#pragma once
#include "places.h"
#include "../charset.h"
#include "../same_site.h"
#include <shlwapi.h>
#include <wincrypt.h>
#include <winhttp.h>

// The answer is a certificate that nobody vouches for, and not the one that is known.
#define UNKNOWN_KEY 9495
enum { MOST_CAME = 4 << 20, MOST_HEAD = 65536, MOST_REFUSED = 65536, MOST_PIECES = 20 };

// The parts are the address, the method, the headers, the body, what else is wanted, and for files the folder of the extension and four for
// each piece: its name in the form, its text, the folder of a file and the way to it from there.
typedef struct {
    char **part;
    size_t count, most;
    // What comes is written there, when it is not NULL.
    HANDLE into;
    Text body, head;
    int code;
} Ask;

// The line behind `word` in what else is wanted, "" when only the word is there, or NULL.
static const char *behind(const char *names, const char *word) {
    size_t len = strlen(word);
    for (const char *line = names; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        if (strncmp(line, word, len) || (line[len] && line[len] != '\n' && line[len] != ' ')) continue;
        line += len;
        return line + strspn(line, " ");
    }
    return NULL;
}

// --- Files that are sent (RFC 7578)

typedef struct { Text bytes; HANDLE file; int64_t len; } Piece;
typedef struct { Piece piece[2 * MOST_PIECES + 1]; int count; int64_t len; char type[120]; } Sent;

static void sent_end(Sent *s) {
    for (int i = 0; s && i < s->count; i++) {
        text_end(&s->piece[i].bytes);
        if (s->piece[i].file) CloseHandle(s->piece[i].file);
    }
    free(s);
}

static const char *type_of(const char *name) {
    static const char *const types[][2] = {
        { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" }, { "webp", "image/webp" }, { "heic", "image/heic" },
        { "avif", "image/avif" }, { "tiff", "image/tiff" }, { "svg", "image/svg+xml" }, { "pdf", "application/pdf" }, { "txt", "text/plain" }, { "md", "text/markdown" },
        { "csv", "text/csv" }, { "html", "text/html" }, { "json", "application/json" }, { "zip", "application/zip" }, { "mp3", "audio/mpeg" }, { "m4a", "audio/mp4" },
        { "wav", "audio/wav" }, { "ogg", "audio/ogg" }, { "mp4", "video/mp4" }, { "mov", "video/quicktime" }, { "webm", "video/webm" },
    };
    const char *dot = strrchr(name, '.');
    for (size_t i = 0; dot && i < sizeof types / sizeof *types; i++) if (!_stricmp(dot + 1, types[i][0])) return types[i][1];
    return "application/octet-stream";
}

static void say(Text *t, const char *text) { text_add(t, text, strlen(text)); }

// Text between quotes in the head of a part, as browsers write it.
static void say_quoted(Text *t, const char *text) {
    for (; *text; text++) {
        if (*text == '"') say(t, "%22");
        else if (*text == '\r') say(t, "%0D");
        else if (*text == '\n') say(t, "%0A");
        else text_add(t, text, 1);
    }
}

// Returns NULL when one of the files can't be sent or all of it is too much.
static Sent *sent_begin(char **p, size_t count, const char *own) {
    if (!count || count % 4 || count / 4 > MOST_PIECES) return NULL;
    uint8_t some[16];
    char edge[33] = "";
    if (BCryptGenRandom(NULL, some, sizeof some, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return NULL;
    for (size_t i = 0; i < sizeof some; i++) snprintf(edge + 2 * i, 3, "%02x", some[i]);
    Sent *s = calloc(1, sizeof *s);
    if (!s) abort();
    bool form = **p, ok = true;
    for (size_t i = 0; ok && i < count; i += 4) {
        const char *name = p[i], *root = p[i + 2], *way = p[i + 3], *slash = strrchr(way, '/');
        ok = form ? *name != 0 : count == 4 && *root;
        if (!ok) break;
        if (form) {
            Text *t = &s->piece[s->count++].bytes;
            if (i) say(t, "\r\n");
            say(t, "--"), say(t, edge), say(t, "\r\nContent-Disposition: form-data; name=\"");
            say_quoted(t, name);
            if (*root) say(t, "\"; filename=\""), say_quoted(t, slash ? slash + 1 : way), say(t, "\"\r\nContent-Type: "), say(t, type_of(way)), say(t, "\r\n\r\n");
            else say(t, "\"\r\n\r\n"), say(t, p[i + 1]);
        } else snprintf(s->type, sizeof s->type, "%s", type_of(way));
        if (!*root) continue;
        Piece *f = &s->piece[s->count];
        f->file = file_to_send(root, way, own, &f->len);
        ok = f->file != NULL;
        s->count += ok;
    }
    if (ok && form) {
        Text *t = &s->piece[s->count++].bytes;
        say(t, "\r\n--"), say(t, edge), say(t, "--\r\n");
        snprintf(s->type, sizeof s->type, "multipart/form-data; boundary=%s", edge);
    }
    for (int i = 0; i < s->count; i++) s->len += s->piece[i].file ? s->piece[i].len : (s->piece[i].len = (int64_t)s->piece[i].bytes.len);
    if (ok && s->len <= MOST_SENT) return s;
    sent_end(s);
    return NULL;
}

static bool tell_all(HINTERNET to, const void *bytes, size_t len) {
    for (size_t at = 0; at < len;) {
        DWORD n = 0;
        if (!WinHttpWriteData(to, (const char *)bytes + at, len - at > 65536 ? 65536 : (DWORD)(len - at), &n) || !n) return false;
        at += n;
    }
    return true;
}

static bool sent_goes(HINTERNET to, Sent *s, ULONGLONG until) {
    char *some = malloc(65536);
    if (!some) abort();
    bool ok = true;
    for (int i = 0; ok && i < s->count; i++) {
        Piece *p = s->piece + i;
        if (!p->file) { ok = tell_all(to, p->bytes.data, p->bytes.len); continue; }
        for (int64_t left = p->len; ok && left > 0;) {
            DWORD n = 0;
            // One that got shorter meanwhile ends the whole of it.
            ok = GetTickCount64() < until && ReadFile(p->file, some, left < 65536 ? (DWORD)left : 65536, &n, NULL) && n && tell_all(to, some, n);
            left -= n;
        }
    }
    free(some);
    return ok;
}

// --- What a text is written in

static UINT page_named(const char *name) {
    static const struct { const char *name; UINT page; } known[] = {
        { "shift_jis", 932 }, { "shift-jis", 932 }, { "sjis", 932 }, { "windows-31j", 932 }, { "euc-jp", 20932 }, { "gb2312", 936 }, { "gbk", 936 }, { "gb18030", 54936 }, { "big5", 950 },
        { "euc-kr", 949 }, { "ks_c_5601-1987", 949 }, { "koi8-r", 20866 }, { "koi8-u", 21866 }, { "macintosh", 10000 }, { "tis-620", 874 }, { "iso-2022-jp", 50220 },
    };
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) if (!_stricmp(name, known[i].name)) return known[i].page;
    int n = 0;
    if (sscanf(name, "windows-%d", &n) == 1 || sscanf(name, "Windows-%d", &n) == 1 || sscanf(name, "WINDOWS-%d", &n) == 1 || sscanf(name, "cp%d", &n) == 1) return n > 0 ? (UINT)n : 0;
    if (!_strnicmp(name, "iso-8859-", 9) && (n = atoi(name + 9)) > 1 && n < 16) return 28590u + (UINT)n;
    return 0;
}

static void into_utf8(Text *t, UINT page) {
    int n = page && t->len < INT_MAX / 4 ? MultiByteToWideChar(page, 0, t->data, (int)t->len, NULL, 0) : 0;
    wchar_t *wide = n ? calloc((size_t)n + 1, sizeof *wide) : NULL;
    if (!wide) return;
    MultiByteToWideChar(page, 0, t->data, (int)t->len, wide, n);
    size_t len;
    char *text = bc_utf8(wide, &len);
    free(wide);
    if (text && len) free(t->data), *t = (Text){ text, len };
    else free(text);
}

static void as_text(Text *t, const char *type) {
    char name[40];
    if (t->len && !is_utf8((unsigned char *)t->data, t->len) && (charset_in(type, strlen(type), name) || charset_in(t->data, t->len, name))) into_utf8(t, page_named(name));
}

// --- Devices that vouch for themselves

typedef struct { char key[80]; bool known; Text stranger; } Pin;

static void pin_look(Pin *p, const CERT_CONTEXT *c) {
    BYTE hash[32];
    DWORD size = sizeof hash;
    char said[64] = "";
    DWORD room = sizeof said;
    CERT_PUBLIC_KEY_INFO *key = &c->pCertInfo->SubjectPublicKeyInfo;
    BYTE *der = NULL;
    DWORD len = 0;
    size = sizeof hash;
    if (CryptEncodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, key, CRYPT_ENCODE_ALLOC_FLAG, NULL, &der, &len)) {
        if (CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, NULL, der, len, hash, &size)) CryptBinaryToStringA(hash, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, said, &room);
        LocalFree(der);
    }
    p->known = *p->key && !strcmp(said, p->key);
    if (p->known) return;
    DWORD all = 0;
    CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER, NULL, &all);
    char *text = malloc(all + 1);
    if (text && CryptBinaryToStringA(c->pbCertEncoded, c->cbCertEncoded, CRYPT_STRING_BASE64HEADER, text, &all)) text_end(&p->stranger), text_add(&p->stranger, text, all);
    free(text);
}

// The line is open and nothing was said on it yet. A device with another key never hears what it is to be asked: the question ends here.
static void CALLBACK before_asking(HINTERNET request, DWORD_PTR data, DWORD what, void *info, DWORD len) {
    (void)info, (void)len;
    Pin *p = (Pin *)data;
    if (!p || what != WINHTTP_CALLBACK_STATUS_SENDING_REQUEST) return;
    const CERT_CONTEXT *c = NULL;
    DWORD size = sizeof c;
    p->known = false;
    if (WinHttpQueryOption(request, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &c, &size) && c) pin_look(p, c), CertFreeCertificateContext(c);
    if (!p->known) WinHttpCloseHandle(request);
}

// --- Asking

static void set_number(HINTERNET h, DWORD what, DWORD value) { WinHttpSetOption(h, what, &value, sizeof value); }

static HINTERNET open_net(void) {
    HINTERNET net = WinHttpOpen(L"Bloodcast", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!net) return NULL;
    DWORD newest = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(net, WINHTTP_OPTION_SECURE_PROTOCOLS, &newest, sizeof newest)) set_number(net, WINHTTP_OPTION_SECURE_PROTOCOLS, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2);
    set_number(net, WINHTTP_OPTION_DECOMPRESSION, WINHTTP_DECOMPRESSION_FLAG_ALL);
    return net;
}

static HINTERNET usual_net(void) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static HINTERNET net;
    BOOL begins;
    if (InitOnceBeginInitialize(&once, 0, &begins, NULL) && begins) net = open_net(), InitOnceComplete(&once, 0, NULL);
    return net;
}

// The headers of the extension, one to a line, without what belongs to the way it is sent. Returns false for what is none.
static bool put_headers(HINTERNET r, const char *lines, const Sent *sent, bool has_body) {
    bool accept = false, kind = false, form = sent && !strncmp(sent->type, "multipart/", 10);
    char add[200];
    for (const char *line = lines, *next; line; line = next) {
        size_t len = strcspn(line, "\n");
        next = line[len] ? line + len + 1 : NULL;
        const char *colon = memchr(line, ':', len);
        if (!colon || colon == line) continue;
        if (memchr(line, '\r', len) || strcspn(line, " \t") < (size_t)(colon - line)) return false;
        static const char *const ours[] = { "Host:", "Content-Length:", "Transfer-Encoding:", "Accept-Encoding:" };
        bool skips = colon + 1 == line + len;
        for (int i = 0; i < 4; i++) skips = skips || !_strnicmp(line, ours[i], strlen(ours[i]));
        if (!_strnicmp(line, "Accept:", 7)) accept = true;
        if (!_strnicmp(line, "Content-Type:", 13)) skips = skips || form, kind = true;
        if (skips) continue;
        wchar_t *wide = bc_wide(line, len);
        bool ok = wide && WinHttpAddRequestHeaders(r, wide, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | (_strnicmp(line, "User-Agent:", 11) ? 0 : WINHTTP_ADDREQ_FLAG_REPLACE));
        free(wide);
        if (!ok) return false;
    }
    if (!accept && !WinHttpAddRequestHeaders(r, L"Accept: application/json, */*", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD)) return false;
    if (kind && !form) return true;
    if (!sent && !has_body) return true;
    snprintf(add, sizeof add, "Content-Type: %s", sent ? sent->type : "application/x-www-form-urlencoded");
    wchar_t *wide = wide_of(add);
    bool ok = wide && WinHttpAddRequestHeaders(r, wide, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    free(wide);
    return ok;
}

// The header `name` of an answer, the one at `*at` when there are several, to be freed, or NULL.
static char *header_of(HINTERNET r, const char *name, DWORD *at) {
    wchar_t *wide = wide_of(name), *value = NULL;
    DWORD size = 0;
    char *out = NULL;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_CUSTOM, wide, NULL, &size, at);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && size && (value = calloc(1, size + 2)) && WinHttpQueryHeaders(r, WINHTTP_QUERY_CUSTOM, wide, value, &size, at)) out = bc_utf8(value, NULL);
    free(value), free(wide);
    return out;
}

// Those that are wanted, a line each, under the names that they were asked for by.
static void take_headers(Ask *a, HINTERNET r, const char *more) {
    for (const char *line = more; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        char name[200];
        size_t n = strcspn(line, "\n");
        if (strncmp(line, "header ", 7) || n < 8 || n - 7 >= sizeof name) continue;
        snprintf(name, sizeof name, "%.*s", (int)(n - 7), line + 7);
        DWORD at = 0;
        for (char *value; (value = header_of(r, name, &at)); free(value)) {
            size_t len = strlen(value), all = a->head.len + strlen(name) + len + 2;
            for (char *c = value; *c; c++) if ((unsigned char)*c < 32) *c = ' ';
            if (len && len <= 8192 && all <= MOST_HEAD) say(&a->head, name), say(&a->head, " "), say(&a->head, value), say(&a->head, "\n");
        }
    }
}

typedef struct { bool secure; INTERNET_PORT port; wchar_t host[300]; wchar_t *way; } Address;

static bool address_of(const char *url, Address *out) {
    // Only signs that an address can have go to the other side, whatever was written.
    Text plain = {};
    for (const unsigned char *c = (const unsigned char *)url; *c && *c != '#'; c++) {
        char hex[4];
        if (*c > 32 && *c < 127) { text_add(&plain, c, 1); continue; }
        snprintf(hex, sizeof hex, "%%%02X", *c);
        say(&plain, hex);
    }
    wchar_t *wide = plain.data ? wide_of(plain.data) : NULL;
    text_end(&plain);
    URL_COMPONENTS u = { .dwStructSize = sizeof u, .dwSchemeLength = (DWORD)-1, .dwHostNameLength = (DWORD)-1, .dwUrlPathLength = (DWORD)-1, .dwExtraInfoLength = (DWORD)-1, .dwUserNameLength = (DWORD)-1, .dwPasswordLength = (DWORD)-1 };
    bool ok = wide && WinHttpCrackUrl(wide, 0, 0, &u) && u.dwHostNameLength && u.dwHostNameLength < 300 && !u.dwUserNameLength && !u.dwPasswordLength;
    if (ok) {
        out->secure = u.nScheme == INTERNET_SCHEME_HTTPS, out->port = u.nPort;
        swprintf(out->host, 300, L"%.*ls", (int)u.dwHostNameLength, u.lpszHostName);
        const wchar_t *way = u.lpszUrlPath && *u.lpszUrlPath ? u.lpszUrlPath : u.lpszExtraInfo ? u.lpszExtraInfo : L"";
        size_t room = wcslen(way) + 2;
        out->way = calloc(room, sizeof *out->way);
        if (!out->way) abort();
        swprintf(out->way, room, L"%ls%ls", *way == L'/' ? L"" : L"/", way);
    }
    free(wide);
    return ok;
}

// Reads what comes. Returns whether that was all of it.
static bool take_body(Ask *a, HINTERNET r, size_t most, ULONGLONG until) {
    char *some = malloc(65536);
    if (!some) abort();
    bool ok = false;
    // WinHTTP takes a line that breaks off for the end. What it unpacks itself has another length than it was sent with.
    char *packed = header_of(r, "Content-Encoding", &(DWORD){ 0 }), *length = header_of(r, "Content-Length", &(DWORD){ 0 });
    const bool bare = !strcmp(a->part[1], "HEAD") || a->code == 204 || a->code == 304;
    const uint64_t due = length && !packed && !bare ? strtoull(length, NULL, 10) : 0;
    free(packed), free(length);
    for (size_t came = 0;;) {
        DWORD n = 0;
        if (GetTickCount64() >= until || !WinHttpReadData(r, some, 65536, &n)) break;
        if (!n) { ok = came >= due; break; }
        if ((came += n) > most) break;
        if (a->into && a->code < 300) { if (!write_all(a->into, some, n)) break; }
        else text_add(&a->body, some, n);
    }
    free(some);
    return ok;
}

// Asks once. `moved` becomes the address that the same site moved it to, to be freed.
static bool ask_once(Ask *a, HINTERNET net, const char *url, Sent *sent, Pin *pin, ULONGLONG until, bool moves, char **moved) {
    Address to = {};
    if (!address_of(url, &to)) return false;
    const char *body = a->part[3], *more = a->part[4];
    size_t len = sent ? (size_t)sent->len : strlen(body);
    wchar_t *method = wide_of(a->part[1]);
    HINTERNET line = WinHttpConnect(net, to.host, to.port, 0);
    HINTERNET r = line && method ? WinHttpOpenRequest(line, method, to.way, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY | (to.secure ? WINHTTP_FLAG_SECURE : 0)) : NULL;
    bool ok = false, closed = false;
    if (r) {
        // Neither a password of the user nor a cookie goes along.
        set_number(r, WINHTTP_OPTION_DISABLE_FEATURE, WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION);
        set_number(r, WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH);
        if (to.secure) WinHttpSetOption(r, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0);
        bool slow = sent || a->most > MOST_CAME;
        WinHttpSetTimeouts(r, 15000, 15000, slow ? 60000 : 15000, slow ? 60000 : 15000);
        set_number(r, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, slow ? 600000 : 30000);
        if (pin) {
            set_number(r, WINHTTP_OPTION_SECURITY_FLAGS, SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE);
            ok = WinHttpSetStatusCallback(r, before_asking, WINHTTP_CALLBACK_FLAG_SEND_REQUEST, 0) != WINHTTP_INVALID_STATUS_CALLBACK;
        } else ok = true;
        ok = ok && put_headers(r, a->part[2], sent, len > 0) && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, sent || !len ? WINHTTP_NO_REQUEST_DATA : (void *)body, sent ? 0 : (DWORD)len, (DWORD)len, (DWORD_PTR)pin);
        closed = pin && pin->stranger.len;
        ok = ok && !closed && (!sent || sent_goes(r, sent, until)) && WinHttpReceiveResponse(r, NULL);
    }
    DWORD failed = GetLastError();
    DWORD code = 0, size = sizeof code;
    if (ok && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &size, NULL)) {
        a->code = (int)code;
        DWORD first = 0;
        char *where = moves && code >= 300 && code < 400 ? header_of(r, "Location", &first) : NULL;
        wchar_t *from = where ? wide_of(url) : NULL, *way = where ? wide_of(where) : NULL, full[2084];
        DWORD room = 2084;
        if (from && way && SUCCEEDED(UrlCombineW(from, way, full, &room, 0))) {
            char *next = bc_utf8(full, NULL);
            if (next && same_site(url, next)) *moved = next;
            else free(next);
        }
        free(where), free(from), free(way);
        if (!*moved) {
            take_headers(a, r, more);
            bool refused = code >= 300, says = behind(more, "refusal") != NULL;
            bool whole = (refused && !says) || take_body(a, r, refused ? MOST_REFUSED : a->most, until);
            char *type = behind(more, "text") ? header_of(r, "Content-Type", &(DWORD){ 0 }) : NULL;
            if (!whole) text_end(&a->body);
            if (!whole && !refused) a->code = 0, text_end(&a->head);
            if (type && is_textual(type)) as_text(&a->body, type);
            free(type);
        }
    }
    if (r && !closed) WinHttpCloseHandle(r);
    if (line) WinHttpCloseHandle(line);
    free(to.way), free(method);
    SetLastError(failed);
    return ok;
}

static void ask_site(Ask *a) {
    bool sends = a->count > 5;
    const char *more = a->part[4], *key = behind(more, "pin");
    Sent *sent = sends ? sent_begin(a->part + 6, a->count - 6, a->part[5]) : NULL;
    if (sends && !sent) return;
    ULONGLONG until = GetTickCount64() + (sends || a->most > MOST_CAME ? 600000 : 30000);
    // Nothing is sent twice, and who asks for the new address hears it.
    int moves = !sends && (!strcmp(a->part[1], "GET") || !strcmp(a->part[1], "HEAD")) && !behind(more, "header location") ? MOST_MOVES : 0;
    char *url = _strdup(a->part[0]);
    HINTERNET net = usual_net(), own = NULL;
    Pin pin = {};
    for (bool again = true; net && url && again;) {
        char *moved = NULL;
        bool ok = ask_once(a, own ? own : net, url, sent, own ? &pin : NULL, until, moves > 0, &moved);
        DWORD failed = GetLastError();
        again = false;
        if (moved) moves--, free(url), url = moved, a->code = 0, again = true;
        else if (!ok && !own && key && !_strnicmp(url, "https://", 8) && failed == ERROR_WINHTTP_SECURE_FAILURE) {
            // Lines to such a device are never shared with other questions.
            snprintf(pin.key, sizeof pin.key, "%.*s", (int)strcspn(key, "\n"), key);
            own = open_net();
            again = own != NULL;
        }
    }
    if (pin.stranger.len) a->code = UNKNOWN_KEY, text_end(&a->body), text_end(&a->head), a->body = pin.stranger, pin.stranger = (Text){};
    if (own) WinHttpCloseHandle(own);
    free(url);
    sent_end(sent);
}
