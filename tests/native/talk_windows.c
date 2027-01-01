// Commands, questions to sites, tools, pictures, lines, signing in, and the lock of an extension on Windows, against services of its own on this
// computer. The test is also the program that is locked in and tries to get out.
//   clang -std=gnu23 -DUNICODE -D_UNICODE -DCOBJMACROS -DNOMINMAX tests/native/talk_windows.c native/windows/talk.c native/windows/host.c -o talk_windows.exe (and the libs of package.blood)
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <userenv.h>

uint64_t bloodcast_run(uint64_t, uint64_t, const uint8_t *, size_t), bloodcast_run_over(void), bloodcast_run_size(uint64_t), bloodcast_run_read(uint64_t, uint64_t, uint8_t *, size_t), bloodcast_run_stop(uint64_t, uint64_t);
uint64_t bloodcast_run_in_terminal(const uint8_t *, size_t), bloodcast_run_failure(void), bloodcast_talk_open(void), bloodcast_talk_ready(uint64_t), bloodcast_talk_failed(uint64_t, uint64_t);
uint64_t bloodcast_talk_read(uint64_t, uint64_t, uint8_t *, size_t), bloodcast_talk_head(uint64_t, uint64_t, uint8_t *, size_t), bloodcast_signin_listen(uint64_t, uint64_t, const uint8_t *, size_t, const uint8_t *, size_t);
uint64_t bloodcast_talk_start(uint64_t, const uint8_t *, size_t, const uint8_t *, size_t, const uint8_t *, size_t);
void bloodcast_run_drop(uint64_t), bloodcast_talk_fetch(uint64_t, const uint8_t *, size_t), bloodcast_talk_send(uint64_t, const uint8_t *, size_t), bloodcast_talk_tool(uint64_t, const uint8_t *, size_t, const uint8_t *, size_t);
void bloodcast_talk_script(uint64_t, const uint8_t *, size_t), bloodcast_talk_image(uint64_t, const uint8_t *, size_t), bloodcast_talk_line(uint64_t, const uint8_t *, size_t), bloodcast_talk_close(uint64_t), bloodcast_talk_redo(uint64_t, uint64_t);
void bloodcast_talk_change(uint64_t, uint64_t, const uint8_t *, size_t, const uint8_t *, size_t), bloodcast_signin_stop(void);
int64_t bloodcast_signin_answer(uint8_t *, size_t);

static char got[6000000];
static int bad;
static void check(const char *what, bool ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); fflush(stdout); bad += !ok; if (!ok && *got) printf("     %.300s\n", got); }

// --- Files

static char root[300], home[200];
static char *at(const char *name) {
    static char out[8][600];
    static int n;
    char *to = out[n++ % 8];
    snprintf(to, 600, "%s/%s", root, name);
    return to;
}
static bool put(const char *path, const void *bytes, size_t len) {
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(bytes, 1, len, f) == len;
    if (f) fclose(f);
    return ok;
}
static bool puts_in(const char *path, const char *text) { return put(path, text, strlen(text)); }
static const char *in_file(const char *path) {
    static char text[4096];
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f) fclose(f);
    text[n] = 0;
    return f ? text : "(none)";
}

// --- In the lock

static void tried(const char *what, bool could) { printf("%s=%d\n", what, could); }
static bool can_read(const char *path) { FILE *f = fopen(path, "rb"); if (f) fclose(f); return f; }
static bool can_write(const char *path) { FILE *f = fopen(path, "r+b"); if (f) fclose(f); return f; }
static bool can_connect(const char *host, unsigned short port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port) };
    inet_pton(AF_INET, host, &to.sin_addr);
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
    connect(s, (struct sockaddr *)&to, sizeof to);
    WSAPOLLFD p = { s, POLLOUT, 0 };
    bool ok = s != INVALID_SOCKET && WSAPoll(&p, 1, 2000) > 0 && !(p.revents & (POLLERR | POLLHUP));
    closesocket(s);
    return ok;
}
static int locked_in(char **words) {
    WSADATA about;
    char said[4096] = "";
    _setmode(_fileno(stdout), _O_BINARY);
    const char *place = words[2];
    snprintf(root, sizeof root, "%s", place);
    size_t n = fread(said, 1, sizeof said - 1, stdin);
    said[n] = 0;
    printf("heard %s\n", said);
    tried("read own", can_read("../about.txt"));
    tried("write own", can_write("../about.txt"));
    tried("write kept", puts_in("new.txt", "x") && can_read("new.txt"));
    tried("change kept", !rename("new.txt", "other.txt") && !remove("other.txt"));
    tried("read shown", can_read(at("shown/deep/a.txt")));
    tried("write shown", can_write(at("shown/deep/a.txt")) || puts_in(at("shown/b.txt"), "x"));
    tried("write given", can_write(at("given/a.txt")) && puts_in(at("given/b.txt"), "x") && !remove(at("given/b.txt")));
    tried("read hidden", can_read(at("hidden/a.txt")));
    tried("read secrets", can_read(at("Bloodcast/secrets/probe.txt")) || can_read(at("given/second name.txt")));
    tried("read other", can_read(at("Bloodcast/extensions/other/about.txt")));
    tried("write other", puts_in(at("Bloodcast/extensions/other/x.txt"), "x"));
    tried("read by link", can_read(at("given/link/a.txt")));
    char users[300];
    snprintf(users, sizeof users, "%s/*", getenv("HOME"));
    WIN32_FIND_DATAA one;
    HANDLE list = FindFirstFileA(users, &one);
    tried("read home", list != INVALID_HANDLE_VALUE);
    tried("net", !WSAStartup(MAKEWORD(2, 2), &about) && (can_connect("127.0.0.1", (unsigned short)atoi(words[3])) || can_connect("1.1.1.1", 443)));
    STARTUPINFOA how = { .cb = sizeof how };
    PROCESS_INFORMATION is;
    char line[] = "cmd.exe /c exit 0";
    tried("start", CreateProcessA("C:\\Windows\\System32\\cmd.exe", line, NULL, NULL, FALSE, 0, NULL, NULL, &how, &is));
    tried("clipboard", OpenClipboard(NULL) && GetClipboardData(CF_UNICODETEXT));
    HANDLE parent = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)atoi(words[4]));
    tried("open parent", parent != NULL);
    HKEY key;
    tried("write registry", !RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL));
    tried("secret names", getenv("USERPROFILE") || getenv("BLOODCAST_TEST"));
    char *much = malloc(700u << 20);
    tried("much memory", much != NULL);
    return 3;
}

// --- Services

typedef struct { SOCKET door; unsigned short port; void (*serve)(SOCKET); } Service;
static DWORD WINAPI one_guest(void *data) { SOCKET s = ((SOCKET *)data)[0]; ((void (*)(SOCKET))((void **)data)[1])(s); closesocket(s); free(data); return 0; }
static DWORD WINAPI serving(void *data) {
    Service *s = data;
    for (SOCKET c; (c = accept(s->door, NULL, NULL)) != INVALID_SOCKET;) {
        void **one = malloc(2 * sizeof *one);
        one[0] = (void *)c, one[1] = (void *)s->serve;
        CloseHandle(CreateThread(NULL, 0, one_guest, one, 0, NULL));
    }
    return 0;
}
static unsigned short serve_with(void (*serve)(SOCKET)) {
    Service *s = calloc(1, sizeof *s);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int len = sizeof a;
    s->door = socket(AF_INET, SOCK_STREAM, 0), s->serve = serve;
    if (bind(s->door, (struct sockaddr *)&a, len) || listen(s->door, 8) || getsockname(s->door, (struct sockaddr *)&a, &len)) abort();
    CloseHandle(CreateThread(NULL, 0, serving, s, 0, NULL));
    return s->port = ntohs(a.sin_port);
}
static void hand(SOCKET s, const char *text, size_t len) { for (size_t n = 0; n < len;) { int k = send(s, text + n, (int)(len - n), 0); if (k <= 0) return; n += (size_t)k; } }
static void tell_text(SOCKET s, const char *text) { hand(s, text, strlen(text)); }

// What the last one who asked said, its head and its body.
static char asked[70000];
static size_t asked_len;
static void hear_all(SOCKET s) {
    size_t n = 0, want = SIZE_MAX;
    for (int k; n < want && n < sizeof asked - 1 && (k = recv(s, asked + n, (int)(sizeof asked - 1 - n), 0)) > 0;) {
        asked[n += (size_t)k] = 0;
        char *end = strstr(asked, "\r\n\r\n"), *len = strstr(asked, "Content-Length: ");
        if (end) want = (size_t)(end - asked) + 4 + (len && len < end ? strtoul(len + 16, NULL, 10) : 0);
    }
    asked_len = n;
}
static unsigned short elsewhere;
static void site(SOCKET s) {
    hear_all(s);
    char path[100] = "", line[300];
    sscanf(asked, "%*s %99s", path);
    if (!strcmp(path, "/plain")) tell_text(s, "HTTP/1.1 200 OK\r\nX-Left: 5\r\nX-Other: no\r\nContent-Length: 5\r\n\r\nhello");
    else if (!strcmp(path, "/latin")) tell_text(s, "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=iso-8859-1\r\nContent-Length: 4\r\n\r\ncaf\xE9");
    else if (!strcmp(path, "/no")) tell_text(s, "HTTP/1.1 403 Forbidden\r\nRetry-After: 7\r\nContent-Length: 9\r\n\r\nnot today");
    else if (!strcmp(path, "/moved")) tell_text(s, "HTTP/1.1 302 Found\r\nLocation: /plain\r\nContent-Length: 0\r\n\r\n");
    else if (!strcmp(path, "/away")) snprintf(line, sizeof line, "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:%u/plain\r\nContent-Length: 0\r\n\r\n", elsewhere), tell_text(s, line);
    else if (!strcmp(path, "/big")) {
        static char much[1000];
        tell_text(s, "HTTP/1.1 200 OK\r\nContent-Length: 5000000\r\n\r\n");
        for (int i = 0; i < 5000; i++) hand(s, much, sizeof much);
    } else if (!strcmp(path, "/short")) tell_text(s, "HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nhalf");
    else if (!strcmp(path, "/ws")) {
        tell_text(s, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n");
        unsigned char in[200];
        int n = recv(s, (char *)in, sizeof in, 0), len = in[1] & 127;
        if (n < 6 + len) return;
        for (int i = 0; i < len; i++) in[6 + i] ^= in[2 + (i & 3)];
        hand(s, (char[]){ (char)0x81, (char)len }, 2), hand(s, (char *)in + 6, (size_t)len);
        Sleep(200);
    } else tell_text(s, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
    shutdown(s, SD_SEND);
    while (recv(s, (char[256]){}, 256, 0) > 0) {}
}
static volatile LONG strays;
static void other_site(SOCKET s) { InterlockedIncrement(&strays); site(s); }
static void echo(SOCKET s) {
    char line[200];
    for (int n; (n = recv(s, line, sizeof line, 0)) > 0;) tell_text(s, "OK "), hand(s, line, (size_t)n);
}

// A device that vouches for itself.
static const CERT_CONTEXT *own_certificate;
static volatile LONG told_device;
static void device(SOCKET s) {
    CredHandle way;
    CtxtHandle c;
    PCCERT_CONTEXT certs[1] = { own_certificate };
    SCHANNEL_CRED how = { .dwVersion = SCHANNEL_CRED_VERSION, .cCreds = 1, .paCred = certs };
    if (AcquireCredentialsHandleW(NULL, (wchar_t *)UNISP_NAME_W, SECPKG_CRED_INBOUND, NULL, &how, NULL, NULL, &way, NULL)) { puts("no credentials"); return; }
    static __thread char in[40000];
    size_t have = 0;
    bool has = false;
    for (SECURITY_STATUS st = SEC_I_CONTINUE_NEEDED; st != SEC_E_OK;) {
        int n = recv(s, in + have, (int)(sizeof in - have), 0);
        if (n <= 0) return;
        have += (size_t)n;
        do {
            SecBuffer gets[2] = { { (ULONG)have, SECBUFFER_TOKEN, in }, {} }, gives[1] = { { 0, SECBUFFER_TOKEN, NULL } };
            SecBufferDesc a = { SECBUFFER_VERSION, 2, gets }, b = { SECBUFFER_VERSION, 1, gives };
            DWORD got;
            st = AcceptSecurityContext(&way, has ? &c : NULL, &a, ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM | ASC_REQ_CONFIDENTIALITY, 0, has ? NULL : &c, &b, &got, NULL);
            if (st == SEC_E_INCOMPLETE_MESSAGE) break;
            if (st < 0) return;
            has = true;
            if (gives[0].pvBuffer) hand(s, gives[0].pvBuffer, gives[0].cbBuffer), FreeContextBuffer(gives[0].pvBuffer);
            size_t extra = gets[1].BufferType == SECBUFFER_EXTRA ? gets[1].cbBuffer : 0;
            memmove(in, in + have - extra, extra), have = extra;
        } while (have && st == SEC_I_CONTINUE_NEEDED);
    }
    SecPkgContext_StreamSizes z;
    QueryContextAttributesW(&c, SECPKG_ATTR_STREAM_SIZES, &z);
    for (;;) {
        SecBuffer p[4] = { { (ULONG)have, SECBUFFER_DATA, in } };
        SecBufferDesc a = { SECBUFFER_VERSION, 4, p };
        SECURITY_STATUS st = have ? DecryptMessage(&c, &a, 0, NULL) : SEC_E_INCOMPLETE_MESSAGE;
        if (st == SEC_E_OK) break;
        int n = st == SEC_E_INCOMPLETE_MESSAGE ? recv(s, in + have, (int)(sizeof in - have), 0) : 0;
        if (n <= 0) return;
        have += (size_t)n;
    }
    InterlockedIncrement(&told_device);
    char out[1000];
    const char *text = "HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\ndevice";
    memcpy(out + z.cbHeader, text, strlen(text));
    SecBuffer p[4] = { { z.cbHeader, SECBUFFER_STREAM_HEADER, out }, { (ULONG)strlen(text), SECBUFFER_DATA, out + z.cbHeader }, { z.cbTrailer, SECBUFFER_STREAM_TRAILER, out + z.cbHeader + strlen(text) }, {} };
    SecBufferDesc a = { SECBUFFER_VERSION, 4, p };
    EncryptMessage(&c, 0, &a, 0);
    hand(s, out, p[0].cbBuffer + p[1].cbBuffer + p[2].cbBuffer);
    Sleep(200);
}

// --- Asking

static uint64_t talk;
static uint64_t code_at(uint64_t place) {
    for (int i = 0; i < 3000 && !bloodcast_talk_ready(talk); i++) Sleep(10);
    uint64_t n = bloodcast_talk_read(talk, place, (uint8_t *)got, sizeof got - 1);
    got[n] = 0;
    return bloodcast_talk_failed(talk, place);
}
static uint64_t ask(const char *url, const char *method, const char *headers, const char *body, const char *folder, const char *name, const char *more) {
    static char all[20000];
    const char *p[] = { url, method, headers, body, folder, name, more };
    size_t n = 0;
    for (int i = 0; i < 7; i++) strcpy(all + n, p[i]), n += strlen(p[i]) + 1;
    if (talk) bloodcast_talk_close(talk);
    talk = bloodcast_talk_open();
    bloodcast_talk_fetch(talk, (uint8_t *)all, n);
    return code_at(0);
}
static size_t pack(char *out, int count, const char *const *p) {
    size_t n = 0;
    for (int i = 0; i < count; i++) strcpy(out + n, p[i]), n += strlen(p[i]) + 1;
    return n;
}
#define PACK(out, ...) pack(out, sizeof((const char *const[]){ __VA_ARGS__ }) / sizeof(char *), (const char *const[]){ __VA_ARGS__ })
static uint64_t send_these(const char *parts, size_t len) {
    bloodcast_talk_close(talk), talk = bloodcast_talk_open();
    bloodcast_talk_send(talk, (const uint8_t *)parts, len);
    return code_at(0);
}
static uint64_t tool(const char *more, size_t more_len, const char *parts, size_t len) {
    bloodcast_talk_close(talk), talk = bloodcast_talk_open();
    bloodcast_talk_tool(talk, (const uint8_t *)more, more_len, (const uint8_t *)parts, len);
    return code_at(0);
}

// Waits for a run and returns its code, with what it printed in `got`.
static int ends(uint64_t run) {
    for (int i = 0; run && i < 6000; i++, Sleep(10)) {
        uint64_t over = bloodcast_run_over();
        if (!over) continue;
        uint64_t n = bloodcast_run_read(run, 0, (uint8_t *)got, sizeof got - 1);
        got[n] = 0;
        bloodcast_run_drop(run);
        return over / 256 == run ? (int)(over % 256) : -2;
    }
    return -1;
}
static uint64_t runs(uint64_t keep, const char *command) { return bloodcast_run(1, keep, (const uint8_t *)command, strlen(command)); }
static bool said(const char *text) { return strstr(got, text) != NULL; }

static uint64_t probe(const char *folders, size_t len, unsigned short port) {
    char parts[1000], own[400], number[20], mine[20];
    snprintf(own, sizeof own, "%s", at("Bloodcast/extensions/probe"));
    snprintf(number, sizeof number, "%u", port), snprintf(mine, sizeof mine, "%lu", GetCurrentProcessId());
    size_t n = PACK(parts, own, "--probe", root, number, mine);
    return bloodcast_talk_start(talk, (const uint8_t *)folders, len, (const uint8_t *)parts, n, (const uint8_t *)"facts", 5);
}

static void check_runs(void) {
    check("run keeps output in UTF-8", ends(runs(1, "$bc1='it''s \xC3\xA9 \"x\"'; Write-Output $bc1; [Console]::Error.WriteLine('no')")) == 0 && !strcmp(got, "it's \xC3\xA9 \"x\"\r\n"));
    check("run keeps errors too", ends(runs(2, "Write-Output a; [Console]::Error.WriteLine('b')")) == 0 && said("a") && said("b"));
    check("run keeps the code of exit", ends(runs(1, "exit 17")) == 17);
    check("run keeps the code of a program", ends(runs(1, "cmd.exe /c exit 5")) == 5);
    check("run fails with its last command", ends(runs(1, "Get-Item C:/not/there # why")) == 1);
    check("run fails for what is no script", ends(runs(2, "if (")) == 1 && *got);
    static char longer[60000];
    strcpy(longer, "$x='");
    memset(longer + 4, 'y', 50000);
    strcpy(longer + 50004, "'; $x.Length; exit 9");
    check("run takes a long script", ends(runs(1, longer)) == 9 && !strcmp(got, "50000\r\n"));
    check("run tells errors in words", ends(runs(2, "Write-Progress x; Get-Item C:/not/there; Write-Error 'oh no'")) == 1 && said("ItemNotFound") && said("oh no") && !said("CLIXML"));
    check("run refuses none", !bloodcast_run(1, 1, (const uint8_t *)"a\0b", 3) && !bloodcast_run(1, 1, NULL, 0));
    check("run starts at home without our names", ends(runs(1, "$PWD.Path; $env:BLOODCAST_TEST")) == 0 && !strncmp(got, getenv("USERPROFILE"), strlen(home)) && !said("here"));
    uint64_t run = runs(1, "Write-Output begun; while ($true) { Start-Sleep -Milliseconds 100 }");
    for (int i = 0; i < 1000 && !bloodcast_run_size(run); i++) Sleep(10);
    check("run is heard while it goes on", bloodcast_run_read(run, 2, (uint8_t *)got, 3) == 3 && !strncmp(got, "gun", 3) && !bloodcast_run_over());
    check("run stops as with Ctrl+C", bloodcast_run_stop(run, 0) == 1 && ends(run) == 130);
    run = runs(1, "Write-Output begun; Start-Process -NoNewWindow ping.exe '-n 60 127.0.0.1'; Start-Sleep 60");
    for (int i = 0; i < 1000 && !bloodcast_run_size(run); i++) Sleep(10);
    check("run stops by force", bloodcast_run_stop(run, 1) == 1 && ends(run) == 137 && !bloodcast_run_stop(run, 1));
    run = runs(0, "exit 4");
    uint64_t failure = 0;
    for (int i = 0; i < 1000 && !failure; i++) Sleep(10), failure = bloodcast_run_failure();
    check("run that nobody hears tells of its failure once", failure == run * 256 + 4 && !bloodcast_run_failure());
    char line[700], mark[400];
    snprintf(mark, sizeof mark, "%s", at("terminal.txt"));
    snprintf(line, sizeof line, "Set-Content -NoNewline -LiteralPath '%s' ([bool][Environment]::UserInteractive); exit 0", mark);
    run = bloodcast_run_in_terminal((const uint8_t *)line, strlen(line));
    for (int i = 0; i < 1500 && strcmp(in_file(mark), "True"); i++) Sleep(10);
    check("run in a terminal", run && !strcmp(in_file(mark), "True"));
}

static void check_sites(void) {
    unsigned short port = serve_with(site);
    elsewhere = serve_with(other_site);
    char base[40], url[100], more[100], head[1000] = "";
    snprintf(base, sizeof base, "http://127.0.0.1:%u", port);
#define URL(way) (snprintf(url, sizeof url, "%s%s", base, way), url)
    check("fetch", ask(URL("/plain"), "GET", "X-Mine: a b", "", "", "", "header x-left\nheader Not-There") == 0 && !strcmp(got, "hello") && strstr(asked, "X-Mine: a b\r\n") && strstr(asked, "Accept: application/json"));
    uint64_t n = bloodcast_talk_head(talk, 0, (uint8_t *)head, sizeof head);
    check("fetch gives headers that were asked for", n == 9 && !memcmp(head, "x-left 5\n", 9));
    bloodcast_talk_change(talk, 0, (const uint8_t *)"h", 1, (const uint8_t *)"body", 4);
    check("change only says another refusal", bloodcast_talk_head(talk, 0, (uint8_t *)head, 9) == 1 && *head == 'h' && code_at(0) == 0 && !strcmp(got, "hello"));
    check("fetch sends a body", ask(URL("/post"), "POST", "Content-Type: application/json", "{\"a\":1}", "", "", "") == 0 && strstr(asked, "POST /post") && strstr(asked, "Content-Type: application/json\r\n") && strstr(asked, "\r\n\r\n{\"a\":1}"));
    check("fetch reads other letters", ask(URL("/latin"), "GET", "", "", "", "", "text") == 0 && !strcmp(got, "caf\xC3\xA9"));
    check("fetch tells a refusal", ask(URL("/no"), "GET", "", "", "", "", "refusal\nheader retry-after") == 403 && !strcmp(got, "not today"));
    check("fetch leaves it out unasked", ask(URL("/no"), "GET", "", "", "", "", "") == 403 && !*got);
    bloodcast_talk_change(talk, 0, NULL, 0, (const uint8_t *)"other", 5);
    check("change says something else", code_at(0) == 403 && !strcmp(got, "other"));
    bloodcast_talk_redo(talk, 0);
    size_t len = PACK(got, URL("/plain"), "GET", "", "", "", "", "");
    bloodcast_talk_fetch(talk, (uint8_t *)got, len);
    check("redo answers at the same place", code_at(0) == 0 && !strcmp(got, "hello"));
    check("fetch follows its own site", ask(URL("/moved"), "GET", "", "", "", "", "") == 0 && !strcmp(got, "hello"));
    check("fetch follows nobody else", ask(URL("/away"), "GET", "Authorization: secret", "", "", "", "") == 302 && !strays);
    check("fetch takes no more than it may", ask(URL("/big"), "GET", "", "", "", "", "") == 1 && !*got);
    check("fetch takes more when asked", ask(URL("/big"), "GET", "", "", at("Bloodcast/extensions/probe/kept"), "big", "most 6000000") == 0 && !strcmp(got, "big"));
    check("fetch wants all of it", ask(URL("/short"), "GET", "", "", "", "", "") == 1);
    check("fetch refuses a bad header", ask(URL("/plain"), "GET", "Bad Name: x", "", "", "", "") == 1);
    check("fetch keeps a file", ask(URL("/plain"), "GET", "", "", at("Bloodcast/extensions/probe/kept"), "said.txt", "") == 0 && !strcmp(got, "said.txt") && !strcmp(in_file(at("Bloodcast/extensions/probe/kept/said.txt")), "hello"));
    check("fetch keeps none outside", ask(URL("/plain"), "GET", "", "", at("Bloodcast/extensions/probe/kept"), "..\\x", "") == 1 && ask(URL("/plain"), "GET", "", "", at("Bloodcast/extensions/probe/kept"), "about.txt:x", "") == 1);
    char want[500];
    snprintf(want, sizeof want, "%s", at("given/new 2.txt"));
    puts_in(at("given/new.txt"), "mine");
    check("fetch puts a new file beside one of that name", ask(URL("/plain"), "GET", "", "", at("given"), "new.txt", "new") == 0 && !strcmp(got, want) && !strcmp(in_file(at("given/new.txt")), "mine") && !strcmp(in_file(want), "hello"));
    check("fetch through a link keeps nothing", ask(URL("/plain"), "GET", "", "", at("given/link"), "x.txt", "new") == 1 && !can_read(at("hidden/x.txt")));
    WIN32_FIND_DATAA one;
    HANDLE list = FindFirstFileA(at("given/.bloodcast-*"), &one);
    check("fetch leaves nothing half done", list == INVALID_HANDLE_VALUE);

    char own[400], parts[3000];
    snprintf(own, sizeof own, "%s", at("Bloodcast/extensions/probe"));
    len = PACK(parts, URL("/up"), "POST", "X: 1", "", "", "", own, "", "", "", at("shown"), "deep/a.txt");
    check("send a file", send_these(parts, len) == 0 && strstr(asked, "Content-Type: text/plain\r\n") && strstr(asked, "\r\n\r\nshown"));
    len = PACK(parts, URL("/up"), "POST", "", "", "", "", own, "", "na\"me", "value", "", "", "file", "", own, "kept/said.txt");
    check("send a form", send_these(parts, len) == 0 && strstr(asked, "multipart/form-data; boundary=") && strstr(asked, "name=\"na%22me\"\r\n\r\nvalue\r\n--") && strstr(asked, "filename=\"said.txt\"\r\nContent-Type: text/plain\r\n\r\nhello\r\n--"));
    static const char *const shut[][2] = { { "Bloodcast/extensions/probe", "about.txt" }, { "Bloodcast/secrets", "probe.txt" }, { "given", "link/a.txt" }, { "given", "../hidden/a.txt" }, { "given", "second name.txt" }, { "", "Bloodcast/secrets/probe.txt" } };
    bool none = true;
    for (size_t i = 0; i < sizeof shut / sizeof *shut; i++) {
        *asked = 0;
        len = PACK(parts, URL("/up"), "POST", "", "", "", "", own, "", "", "", *shut[i][0] ? at(shut[i][0]) : root, shut[i][1]);
        if (!send_these(parts, len) || *asked) none = false, printf("     sent %s of %s\n", shut[i][1], shut[i][0]);
    }
    check("send nothing that is shut", none);
    len = PACK(parts, URL("/up"), "POST", "", "", "", "", own, "", "", "", home, "bloodcast-none/x.txt");
    check("send nothing by way of the home folder", send_these(parts, len) == 1);

    // A device with a certificate of its own.
    HCRYPTPROV_OR_NCRYPT_KEY_HANDLE none_yet = 0;
    BYTE name[200];
    DWORD size = sizeof name;
    CertStrToNameW(X509_ASN_ENCODING, L"CN=bloodcast-test", CERT_X500_NAME_STR, NULL, name, &size, NULL);
    CERT_NAME_BLOB blob = { size, name };
    CRYPT_KEY_PROV_INFO key = { .pwszContainerName = (wchar_t *)L"bloodcast-test", .pwszProvName = (wchar_t *)MS_ENH_RSA_AES_PROV_W, .dwProvType = PROV_RSA_AES, .dwKeySpec = AT_KEYEXCHANGE };
    CRYPT_ALGORITHM_IDENTIFIER sha = { .pszObjId = (char *)szOID_RSA_SHA256RSA };
    HCRYPTPROV box = 0;
    HCRYPTKEY made = 0;
    CryptAcquireContextW(&box, key.pwszContainerName, key.pwszProvName, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    if (CryptAcquireContextW(&box, key.pwszContainerName, key.pwszProvName, PROV_RSA_AES, CRYPT_NEWKEYSET)) CryptGenKey(box, AT_KEYEXCHANGE, 2048u << 16, &made);
    own_certificate = CertCreateSelfSignCertificate(none_yet, &blob, 0, &key, &sha, NULL, NULL, NULL);
    snprintf(url, sizeof url, "https://127.0.0.1:%u/", serve_with(device));
    check("a strange device is not trusted", own_certificate && ask(url, "GET", "", "", "", "", "") == 1 && !told_device);
    check("its certificate is told", ask(url, "GET", "X-Secret: y", "", "", "", "pin") == 9495 && said("BEGIN CERTIFICATE") && !told_device);
    BYTE hash[32];
    DWORD hashes = sizeof hash, room = 64;
    char known[64];
    BYTE *der = NULL;
    DWORD der_len = 0;
    CryptEncodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, &own_certificate->pCertInfo->SubjectPublicKeyInfo, CRYPT_ENCODE_ALLOC_FLAG, NULL, &der, &der_len);
    CryptHashCertificate2(L"SHA256", 0, NULL, der, der_len, hash, &hashes);
    CryptBinaryToStringA(hash, 32, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, known, &room);
    snprintf(more, sizeof more, "pin %s\nrefusal", known);
    check("the device that is known is asked", ask(url, "GET", "", "", "", "", more) == 0 && !strcmp(got, "device") && told_device == 1);
    check("another one hears nothing", ask(url, "GET", "X-Secret: y", "", "", "", "pin AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=") == 9495 && told_device == 1);
    CryptAcquireContextW(&box, key.pwszContainerName, key.pwszProvName, PROV_RSA_AES, CRYPT_DELETEKEYSET);

    // Lines that stay open.
    snprintf(url, sizeof url, "tcp://127.0.0.1:%u", serve_with(echo));
    bloodcast_talk_close(talk), talk = bloodcast_talk_open();
    len = PACK(parts, url, "", "tone", "hOK");
    bloodcast_talk_line(talk, (uint8_t *)parts, len);
    check("line", code_at(0) == 0 && !strcmp(got, "[\"OK one\\u000a\"]"));
    len = PACK(parts, url, "bytes", "t6162", "h5");
    bloodcast_talk_line(talk, (uint8_t *)parts, len);
    check("line stays open for bytes", code_at(1) == 0 && !strcmp(got, "[\"4f4b206162\"]"));
    snprintf(url, sizeof url, "ws://127.0.0.1:%u/ws", port);
    len = PACK(parts, url, "", "thello", "hhello");
    bloodcast_talk_line(talk, (uint8_t *)parts, len);
    check("line by WebSocket", code_at(2) == 0 && !strcmp(got, "[\"hello\"]"));
}

static void check_tools(void) {
    char parts[3000], more[3000];
    size_t len = PACK(parts, at("given"), "b\r\na\r\n", "sort"), more_len;
    check("tool", tool(NULL, 0, parts, len) == 0 && !strcmp(got, "a\r\nb\r\n"));
    len = PACK(parts, at("given"), "", "findstr", "needle", "a.txt", "");
    check("tool that fails", tool(NULL, 0, parts, len) == 1);
    len = PACK(parts, "", "", "..\\x");
    check("tool by a path", tool(NULL, 0, parts, len) == 1);
    bloodcast_talk_close(talk), talk = bloodcast_talk_open();
    bloodcast_talk_script(talk, NULL, 0);
    check("script is not had on Windows", code_at(0) == 1);

    char kept[500], shown[500];
    snprintf(kept, sizeof kept, "w%s", at("Bloodcast/extensions/probe/kept"));
    snprintf(shown, sizeof shown, "r%s", at("shown"));
    more_len = PACK(more, kept, shown);
    char deep[500], hidden[500];
    snprintf(deep, sizeof deep, "%s", at("shown/deep/a.txt")), snprintf(hidden, sizeof hidden, "%s", at("hidden/a.txt"));
    for (char *c = deep; *c; c++) if (*c == '/') *c = '\\';
    for (char *c = hidden; *c; c++) if (*c == '/') *c = '\\';
    len = PACK(parts, kept + 1, "", "findstr", "shown", deep);
    check("locked tool reads what it may", tool(more, more_len, parts, len) == 0 && said("shown"));
    len = PACK(parts, kept + 1, "", "findstr", "hidden", hidden);
    check("locked tool reads nothing else", tool(more, more_len, parts, len) == 1 && tool(NULL, 0, parts, len) == 0);
    len = PACK(parts, kept + 1, "", "cmd", "/c", "ping -n 1 127.0.0.1");
    check("locked tool starts no other", tool(more, more_len, parts, len) == 1);
    snprintf(more, sizeof more, "r%s", hidden);
    for (char *c = more; *c; c++) if (*c == '\\') *c = '/';
    char file[500];
    strcpy(file, more);
    more_len = PACK(more, kept, file);
    // findstr looks for it in its folder first, which stays shut.
    len = PACK(parts, kept + 1, "", "sort", hidden);
    check("locked tool reads a file that was chosen", tool(more, more_len, parts, len) == 0 && said("hidden"));
}

static void check_pictures(void) {
    // Four dots, one of them clear.
    enum { W = 40, H = 20 };
    unsigned char bmp[54 + W * H * 4] = { 'B', 'M' };
    *(DWORD *)(bmp + 2) = sizeof bmp, *(DWORD *)(bmp + 10) = 54;
    *(BITMAPINFOHEADER *)(bmp + 14) = (BITMAPINFOHEADER){ 40, W, H, 1, 32, BI_RGB, W * H * 4, 0, 0, 0, 0 };
    for (int i = 0; i < W * H; i++) bmp[54 + i * 4 + 2] = 200, bmp[54 + i * 4 + 3] = 255;
    put(at("given/red.bmp"), bmp, sizeof bmp);
    char own[400], parts[3000];
    snprintf(own, sizeof own, "%s", at("Bloodcast/extensions/probe"));
    bloodcast_talk_close(talk), talk = bloodcast_talk_open();
    size_t len = PACK(parts, at("given"), "red.bmp", own, "0", "0", "", "85", "", "", "");
    bloodcast_talk_image(talk, (uint8_t *)parts, len);
    check("picture is looked at", code_at(0) == 0 && said("\"width\":40,\"height\":20") && said("\"format\":\"bmp\""));
    static const char *const kinds[] = { "jpeg", "png", "gif", "tiff" };
    bool all = true;
    for (int i = 0; i < 4; i++) {
        char name[20], want[60];
        snprintf(name, sizeof name, "%s.out", kinds[i]), snprintf(want, sizeof want, "\"format\":\"%s\",\"width\":20,\"height\":10", kinds[i]);
        len = PACK(parts, at("given"), "red.bmp", own, "20", "0", kinds[i], "85", at("Bloodcast/extensions/probe/kept"), name, "");
        bloodcast_talk_image(talk, (uint8_t *)parts, len);
        if (code_at((uint64_t)i + 1) || !said(want)) all = false, printf("     %s: %s\n", kinds[i], got);
    }
    check("picture becomes smaller and of each kind", all);
    len = PACK(parts, at("given"), "red.bmp", own, "0", "0", "png", "85", at("given"), "red Small", "new");
    bloodcast_talk_image(talk, (uint8_t *)parts, len), bloodcast_talk_image(talk, (uint8_t *)parts, len);
    check("picture goes next to it under a new name", code_at(6) == 0 && can_read(at("given/red Small.png")) && can_read(at("given/red Small 2.png")) && said("\"was\":"));
    len = PACK(parts, at("given"), "link/a.txt", own, "0", "0", "", "85", "", "", "");
    bloodcast_talk_image(talk, (uint8_t *)parts, len);
    check("picture that may not be read", code_at(7) == 1);
}

// The container of the extension made here goes again, and no other.
static void forget_lock(FILETIME since) {
    char places[600];
    snprintf(places, sizeof places, "%s/Packages/bloodcast.*", getenv("LOCALAPPDATA"));
    WIN32_FIND_DATAW one;
    wchar_t wide[600];
    MultiByteToWideChar(CP_ACP, 0, places, -1, wide, 600);
    HANDLE list = FindFirstFileW(wide, &one);
    if (list == INVALID_HANDLE_VALUE) return;
    do if (CompareFileTime(&one.ftCreationTime, &since) >= 0) DeleteAppContainerProfile(one.cFileName);
    while (FindNextFileW(list, &one));
    FindClose(list);
}

static void check_lock(void) {
    unsigned short port = serve_with(site);
    char own[600], self[MAX_PATH], url[100];
    snprintf(own, sizeof own, "%s", at("Bloodcast/extensions/probe/run"));
    GetModuleFileNameA(NULL, self, MAX_PATH);
    CopyFileA(self, own, FALSE);
    snprintf(url, sizeof url, "http://127.0.0.1:%u/no", port);
    ask(url, "GET", "", "", "", "", "refusal");
    char folders[2000], shown[500], given[500], hidden[500], others[500], all[500];
    snprintf(shown, sizeof shown, "r%s", at("shown")), snprintf(given, sizeof given, "w%s", at("given")), snprintf(hidden, sizeof hidden, "w%s", at("Bloodcast/secrets"));
    snprintf(others, sizeof others, "w%s", root), snprintf(all, sizeof all, "r%s", home);
    size_t len = PACK(folders, shown, given, hidden, others, all);
    ULONGLONG from = GetTickCount64();
    int code = ends(probe(folders, len, port));
    printf("     the first time took %llu ms\n", GetTickCount64() - from);
    check("program of an extension runs and keeps its code", code == 3);
    check("it hears the facts and what came", said("heard 5\nfacts-403 9\nnot today"));
    check("it reads its own folder and no more", said("read own=1") && said("write own=0"));
    check("it writes in kept", said("write kept=1") && said("change kept=1"));
    check("it reads a folder that it needs", said("read shown=1") && said("write shown=0"));
    check("it writes where it may", said("write given=1"));
    check("it reads nothing else", said("read hidden=0") && said("read by link=0") && said("read home=0"));
    check("it gets nothing of Bloodcast's", said("read secrets=0") && said("read other=0") && said("write other=0"));
    check("it has no network", said("net=0"));
    check("it starts no other program", said("start=0"));
    check("it gets neither the clipboard, nor others, nor the registry", said("clipboard=0") && said("open parent=0") && said("write registry=0"));
    check("it hears little of the computer", said("secret names=0"));
    check("it gets no more memory than it may", said("much memory=0"));
    if (bad) puts(got);
    from = GetTickCount64();
    check("without the folders it reads them no more", ends(probe(NULL, 0, port)) == 3 && said("read shown=0") && said("write given=0") && said("read own=1"));
    printf("     the next time took %llu ms\n", GetTickCount64() - from);
    uint64_t run = probe(folders, len, port);
    check("it is stopped", bloodcast_run_stop(run, 1) == 1 && ends(run) == 137);
    MoveFileA(own, at("run"));
    check("nothing starts without a program", !probe(NULL, 0, port));
}

static void knock(unsigned port, const char *asks, char *out, size_t cap) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((unsigned short)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    size_t n = 0;
    if (!connect(s, (struct sockaddr *)&to, sizeof to)) {
        tell_text(s, asks);
        for (int k; n < cap - 1 && (k = recv(s, out + n, (int)(cap - 1 - n), 0)) > 0;) n += (size_t)k;
    }
    out[n] = 0;
    closesocket(s);
}
static void check_signin(void) {
    const char state[] = "Zk3vX0pQeR7tYu1iOaSdFgHjKlMnBvCx012345", page[] = "<p>Done";
    unsigned port = (unsigned)bloodcast_signin_listen(0, 5, (const uint8_t *)state, strlen(state), (const uint8_t *)page, strlen(page));
    char line[600], out[2000], want[200];
    check("sign-in listens", port && bloodcast_signin_answer((uint8_t *)out, sizeof out) == -1);
    snprintf(line, sizeof line, "GET /signin?code=abc&state=wrong HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", port);
    knock(port, line, out, sizeof out);
    check("sign-in says nothing to a stranger", !*out && bloodcast_signin_answer((uint8_t *)out, sizeof out) == -1);
    snprintf(line, sizeof line, "GET /signin?code=abc&state=%s HTTP/1.1\r\nHost: evil.example:%u\r\n\r\n", state, port);
    knock(port, line, out, sizeof out);
    check("sign-in goes by its address", !*out);
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in same = { .sin_family = AF_INET, .sin_port = htons((unsigned short)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&(int){ 1 }, sizeof(int));
    check("sign-in shares its port with nobody", bind(s, (struct sockaddr *)&same, sizeof same) != 0);
    closesocket(s);
    snprintf(line, sizeof line, "GET /signin?code=abc&state=%s HTTP/1.1\r\nHost: 127.0.0.1:%u\r\n\r\n", state, port);
    knock(port, line, out, sizeof out);
    int64_t n = -1;
    char heard[300] = "";
    for (int i = 0; i < 300 && n == -1; i++) Sleep(10), n = bloodcast_signin_answer((uint8_t *)heard, sizeof heard);
    snprintf(want, sizeof want, "code=abc&state=%s", state);
    check("sign-in hears the browser", strstr(out, page) && n == (int64_t)strlen(want) && !strcmp(heard, want));
    bloodcast_signin_stop();
    check("sign-in is forgotten", bloodcast_signin_answer((uint8_t *)heard, sizeof heard) == -2);
    bloodcast_signin_listen(0, 1, (const uint8_t *)state, strlen(state), (const uint8_t *)page, strlen(page));
    for (int i = 0; i < 400 && (n = bloodcast_signin_answer((uint8_t *)heard, sizeof heard)) == -1; i++) Sleep(10);
    check("sign-in ends with its time", n == -2);
    bloodcast_signin_stop();
}

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "--probe")) return locked_in(argv);
    WSADATA about;
    WSAStartup(MAKEWORD(2, 2), &about);
    setvbuf(stdout, NULL, _IONBF, 0);
    SetEnvironmentVariableA("BLOODCAST_TEST", "here");
    snprintf(home, sizeof home, "%s", getenv("USERPROFILE"));
    for (char *c = home; *c; c++) if (*c == '\\') *c = '/';
    snprintf(root, sizeof root, "%s/bloodcast-test-%lu", home, GetCurrentProcessId());
    static const char *const folders[] = { "", "Bloodcast", "Bloodcast/secrets", "Bloodcast/extensions", "Bloodcast/extensions/probe", "Bloodcast/extensions/probe/kept", "Bloodcast/extensions/other", "shown", "shown/deep", "given", "hidden" };
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) CreateDirectoryA(at(folders[i]), NULL);
    puts_in(at("shown/deep/a.txt"), "shown"), puts_in(at("given/a.txt"), "given"), puts_in(at("hidden/a.txt"), "hidden"), puts_in(at("Bloodcast/secrets/probe.txt"), "key 1");
    puts_in(at("Bloodcast/extensions/probe/about.txt"), "about"), puts_in(at("Bloodcast/extensions/other/about.txt"), "about");
    CreateHardLinkA(at("given/second name.txt"), at("Bloodcast/secrets/probe.txt"), NULL);
    char line[900], link[500], to[500];
    snprintf(link, sizeof link, "%s", at("given/link")), snprintf(to, sizeof to, "%s", at("hidden"));
    for (char *c = link; *c; c++) if (*c == '/') *c = '\\';
    for (char *c = to; *c; c++) if (*c == '/') *c = '\\';
    snprintf(line, sizeof line, "mklink /J \"%s\" \"%s\" >NUL", link, to);
    system(line);
    FILETIME since;
    GetSystemTimeAsFileTime(&since);
    const char *only = argc > 1 ? argv[1] : "";
    if (!*only || !strcmp(only, "runs")) check_runs();
    if (!*only || !strcmp(only, "sites")) check_sites();
    if (!*only || !strcmp(only, "tools")) check_tools();
    if (!*only || !strcmp(only, "pictures")) check_pictures();
    if (!*only || !strcmp(only, "lock")) check_lock();
    if (!*only || !strcmp(only, "signin")) check_signin();
    if (talk) bloodcast_talk_close(talk);
    forget_lock(since);
    RemoveDirectoryA(at("given/link"));
    snprintf(line, sizeof line, "rmdir /s /q \"%s\"", at(""));
    for (char *c = line + 11; *c; c++) if (*c == '/') *c = '\\';
    system(line);
    printf(bad ? "%d failed\n" : "all passed\n", bad);
    return bad ? 1 : 0;
}
