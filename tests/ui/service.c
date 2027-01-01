// A small service on 127.0.0.1 for the self-check: a page to sign in on, tokens that run out and are taken back, and a place to
// send a file to. Its page does what a browser and its user would do, and first what another program or page would try. Writes its
// port to the file that it is given, and ends with the program that started it.
#include <CommonCrypto/CommonDigest.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static char challenge[200], back[200];
static int renewed, refused, tokens;

static void unescape(char *text) {
    char *to = text;
    for (char *c = text; *c; c++) {
        unsigned b;
        if (*c == '%' && sscanf(c + 1, "%2x", &b) == 1) *to++ = (char)b, c += 2;
        else *to++ = *c == '+' ? ' ' : *c;
    }
    *to = 0;
}
// The text behind `name` in `words`, or "".
static char *part(const char *words, const char *name) {
    static char out[8][2000];
    static int turn;
    char *said = out[turn = (turn + 1) % 8];
    *said = 0;
    size_t n = strlen(name);
    for (const char *at = words; at; at = strchr(at, '&') ? strchr(at, '&') + 1 : NULL)
        if (!strncmp(at, name, n) && at[n] == '=') snprintf(said, sizeof out[0], "%.*s", (int)strcspn(at + n + 1, "& "), at + n + 1);
    unescape(said);
    return said;
}

// Knocks at `port` and returns what came back.
static const char *knock(int port, const char *way) {
    static char all[4000];
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    size_t got = 0;
    if (!connect(fd, (struct sockaddr *)&to, sizeof to)) {
        char asked[1500];
        int n = snprintf(asked, sizeof asked, "GET %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n\r\n", way, port);
        send(fd, asked, (size_t)n, 0);
        for (ssize_t r; got < sizeof all - 1 && (r = recv(fd, all + got, sizeof all - 1 - got, 0)) > 0;) got += (size_t)r;
    }
    close(fd);
    all[got] = 0;
    return all;
}

static const char *sign_in(const char *words) {
    snprintf(challenge, sizeof challenge, "%s", part(words, "code_challenge"));
    snprintf(back, sizeof back, "%s", part(words, "redirect_uri"));
    char *state = part(words, "state"), way[600];
    int port = 0;
    if (strcmp(part(words, "code_challenge_method"), "S256") || strcmp(part(words, "response_type"), "code") || strcmp(part(words, "scope"), "days") || strlen(challenge) != 43 || strlen(state) < 43) return "bad ask";
    if (sscanf(back, "http://127.0.0.1:%d/signin", &port) != 1) return "bad address";
    if (*knock(port, "/signin?code=stolen") || *knock(port, "/signin?code=stolen&state=guessed") || *knock(port, "/favicon.ico")) return "it spoke with others";
    snprintf(way, sizeof way, strcmp(part(words, "client_id"), "refused") ? "/signin?code=C1&state=%s" : "/signin?error=access_denied&state=%s", state);
    return strstr(knock(port, way), "<title>Bloodcast</title>") ? "welcome" : "no page";
}

static const char *hand_out(const char *body, char *out, size_t cap, int *code) {
    const char *how = part(body, "grant_type");
    bool good = false;
    if (!strcmp(how, "authorization_code")) {
        const char *verifier = part(body, "code_verifier");
        uint8_t hash[32];
        CC_SHA256(verifier, (CC_LONG)strlen(verifier), hash);
        static const char signs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        char said[44];
        for (int i = 0; i < 43; i++) {
            int bit = i * 6, at = bit / 8;
            unsigned two = (unsigned)hash[at] << 8 | (at < 31 ? hash[at + 1] : 0);
            said[i] = signs[two >> (10 - bit % 8) & 63];
        }
        said[43] = 0;
        good = !strcmp(part(body, "code"), "C1") && !strcmp(said, challenge) && !strcmp(part(body, "redirect_uri"), back) && !strcmp(part(body, "client_id"), "abc");
    } else if (!strcmp(how, "refresh_token")) {
        // Each is good for once.
        char old[20];
        snprintf(old, sizeof old, "R%d", tokens);
        good = !strcmp(part(body, "refresh_token"), old);
        if (good) renewed++;
    }
    if (!good) { *code = 400; return "{\"error\":\"invalid_grant\"}"; }
    tokens++;
    // The second is about to run out.
    snprintf(out, cap, "{\"access_token\":\"A%d\",\"refresh_token\":\"R%d\",\"expires_in\":%d}", tokens, tokens, tokens == 2 ? 30 : 3600);
    return out;
}

int main(int n, char **with) {
    if (n != 2) return 2;
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IOLBF, 0);
    pid_t parent = getppid();
    int door = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in here = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t size = sizeof here;
    struct timeval wait = { .tv_sec = 1 };
    setsockopt(door, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    if (bind(door, (struct sockaddr *)&here, size) || listen(door, 16) || getsockname(door, (struct sockaddr *)&here, &size)) return 1;
    FILE *f = fopen(with[1], "w");
    if (!f) return 1;
    fprintf(f, "%d", ntohs(here.sin_port)), fclose(f);
    while (getppid() == parent) {
        int fd = accept(door, NULL, NULL);
        if (fd < 0) continue;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        static char all[100000], out[2000];
        size_t got = 0;
        char *body = NULL;
        for (ssize_t r; got < sizeof all - 1 && (r = recv(fd, all + got, sizeof all - 1 - got, 0)) > 0;) {
            got += (size_t)r, all[got] = 0;
            if (!body && (body = strstr(all, "\r\n\r\n"))) body += 4;
            const char *len = body ? strcasestr(all, "\r\nContent-Length:") : NULL;
            if (body && (!len || all + got >= body + atol(len + 17))) break;
        }
        const char *said = "{}";
        int code = 200;
        char now[40], more[200] = "";
        snprintf(now, sizeof now, "\r\nAuthorization: Bearer A%d\r\n", tokens);
        // The first token is taken back before its time.
        bool in = body && tokens > 1 && strcasestr(all, now);
        if (!body) said = "";
        else if (!strncmp(all, "GET /auth?", 10)) said = sign_in(all + 10);
        else if (!strncmp(all, "POST /token ", 12)) said = hand_out(body, out, sizeof out, &code);
        else if (!strncmp(all, "GET /me ", 8)) said = strcasestr(all, "\r\nAuthorization: Bearer A1\r\n") ? "{\"user\":{\"email\":\"jo@example.org\"}}" : "{}";
        else if (!strncmp(all, "GET /log ", 9)) snprintf(out, sizeof out, "tokens %d, renewed %d, refused %d", tokens, renewed, refused), said = out;
        else if (!strncmp(all, "GET /pages", 10)) {
            // Twenty at a time, and where the next ones are stands in a header.
            int page = all[10] == '?' ? atoi(all + 16) : 1, at = snprintf(out, sizeof out, "{\"items\":[");
            for (int i = 0; i < 20; i++) at += snprintf(out + at, sizeof out - (size_t)at, "%s{\"name\":\"Page %d, %d\"}", i ? "," : "", page, i + 1);
            snprintf(out + at, sizeof out - (size_t)at, "]}"), said = out;
            if (page < 3) snprintf(more, sizeof more, "Link: <http://127.0.0.1:%d/pages?page=%d>; rel=\"next\"\r\n", ntohs(here.sin_port), page + 1);
        }
        else if (!strncmp(all, "GET /over ", 10)) code = 422, said = "{\"message\":\"The day is over\"}";
        else if (!in) code = 401, refused++, said = "no";
        else if (!strncmp(all, "GET /days ", 10)) said = "[{\"name\":\"Monday\",\"what\":\"Dentist\"},{\"name\":\"Tuesday\",\"what\":\"Nothing yet\"}]";
        else if (!strncmp(all, "POST /up ", 9)) said = strstr(body, "filename=\"leaf.txt\"\r\nContent-Type: text/plain\r\n\r\na leaf\r\n") && strstr(body, "name=\"day\"\r\n\r\nMonday\r\n") ? "{\"said\":\"The leaf is there\"}" : "{\"said\":\"Something else came\"}";
        else code = 404;
        char head[500];
        int h = snprintf(head, sizeof head, "HTTP/1.1 %d So\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n%s\r\n", code, strlen(said), more);
        send(fd, head, (size_t)h, 0), send(fd, said, strlen(said), 0);
        close(fd);
    }
    return 0;
}
