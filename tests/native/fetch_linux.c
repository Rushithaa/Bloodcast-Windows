// What is made of a site's answer, and the way it takes back from the process that asks. That process is this one again, and makes up
// what came.
#include "../../native/linux/fetch.c"
#include <stdarg.h>

static int failed;
static void expect(const char *what, bool ok) { printf("%s fetch: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

char *bloodcast_word(size_t n) { (void)n; return NULL; }
bool bloodcast_started_as(const char *word) { (void)word; return false; }
int bloodcast_input(const void *bytes, size_t len) {
    FILE *f = tmpfile();
    fwrite(bytes, 1, len, f), fflush(f);
    int fd = dup(fileno(f));
    fclose(f);
    lseek(fd, 0, SEEK_SET);
    return fd;
}

// A line of the head as libcurl gives it: with nothing behind it.
static void head(const char *line) {
    size_t len = strlen(line);
    char *exact = malloc(len);
    memcpy(exact, line, len);
    if (head_on(exact, 1, len, NULL) != len) expect("a line of the head is taken whole", false);
    free(exact);
}

static char said[300000];
static size_t said_len;
// What `say` writes to the output.
static bool caught(bool (*say)(void)) {
    FILE *f = tmpfile();
    fflush(stdout);
    int was = dup(1);
    dup2(fileno(f), 1);
    bool ok = say();
    dup2(was, 1), close(was);
    rewind(f);
    said_len = fread(said, 1, sizeof said - 1, f);
    said[said_len] = 0;
    fclose(f);
    return ok;
}

static char *moved_to;
static int tells(void *curl, int what, ...) {
    (void)curl;
    va_list all;
    va_start(all, what);
    if (what == MOVED_TO) *va_arg(all, char **) = moved_to;
    va_end(all);
    return 0;
}
static int sets(void *curl, int what, ...) { (void)curl, (void)what; return 0; }

static bool leads(const char *from, const char *to) {
    char *at = (char *)from;
    moved_to = (char *)to;
    passing.moves = 1, passing.code = 302;
    bool goes = moved_on(NULL, sets, tells, &at);
    if (goes) goes = !strcmp(at, to) && !passing.moves, free(at);
    return goes;
}

static bool page(void) { return pass_on((char *)"caf\xE9", 1, 4, NULL) == 4 && out_as_text(); }

// The process beside it. The address says what it does.
static int site(void) {
    size_t most;
    char request[4096] = "";
    if (read(0, &most, sizeof most) != sizeof most || read(0, request, sizeof request - 1) < 4) return 1;
    static char body[100000];
    memset(body, 'b', sizeof body);
    size_t len = strstr(request, "large") ? sizeof body : strstr(request, "empty") ? 0 : 5;
    const char *line = strstr(request, "head") ? "etag 7\n" : "";
    Ending end = { strstr(request, "refused") ? 404 : 200, (unsigned)strlen(line), !strstr(request, "broken") };
    if (strstr(request, "lies")) end.head = 5000;
    out(body, len), out(line, strlen(line));
    if (!strstr(request, "killed")) out((char *)&end, sizeof end);
    return strstr(request, "killed") != NULL;
}

static struct { bool came; char text[40]; size_t len, head; int code; } got;
static void take(Text *body, size_t head_len, int code, void *data) {
    (void)data;
    got = (typeof(got)){ .came = true, .len = body->len, .head = head_len, .code = code };
    snprintf(got.text, sizeof got.text, "%.*s", (int)body->len, body->data ?: "");
}
static void take_reply(Text *body, int code, void *data) { take(body, 0, code, data); }
static void take_plain(Text *body, void *data) { take(body, 0, -1, data); }
static void wait_for_it(void) { for (uint64_t until = bloodcast_now_ns() + 9000000000ull; !got.came && bloodcast_now_ns() < until; bloodcast_take_wake()) bloodcast_pump(50); }
static bool asks(const char *url, size_t most, size_t len, size_t head_len, int code) {
    got.came = false;
    bloodcast_ask_for((char *[]){ (char *)url, "GET", "", "", "" }, 5, most, take, NULL);
    wait_for_it();
    return got.came && got.len == len && got.head == head_len && got.code == code;
}

int main(int count, char **words) {
    if (count > 1 && !strcmp(words[1], "--fetch")) return site();
    alarm(50);
    passing.names = "refusal\nheader etag\nheader x-long", passing.most = 1000;
    head("HTTP/1.1 200 OK\r\n");
    head("Content-Type: text/html; charset=latin1 \r\n");
    head("ETag:  a\tb \r\n");
    head("X-Other: no\r\n");
    head("no colon\r\n");
    head("\r\n");
    expect("the kind and the headers that were asked for are kept, under the names that they were asked for by", passing.code == 200 && passing.left == 1000 && !strcmp(passing.type, "text/html; charset=latin1") && !strcmp(passing.head.data, "etag a b\n"));
    head("Content-Type:   \r\n");
    head("ETag:\r\n");
    expect("a header with nothing in it is none", !*passing.type && !strcmp(passing.head.data, "etag a b\n"));
    head("HTTP/2 404 \r\n");
    expect("the head of the next answer begins anew", passing.code == 404 && !passing.head.len);
    passing.refusals = true;
    head("HTTP/2 404 \r\n");
    expect("what is said with a refusal has less room", passing.left == 65536);

    head("HTTP/1.1 200 OK\r\n");
    head("Content-Type: text/plain; charset=latin1\r\n");
    passing.text = true;
    expect("old letters become UTF-8", caught(page) && !strcmp(said, "caf\xC3\xA9"));
    passing.body.len = 0, *passing.type = 0, strcpy(passing.type, "image/png");
    expect("and what is no text stays", caught(page) && !strcmp(said, "caf\xE9"));
    passing.left = 3;
    expect("too much ends it", pass_on((char *)"1234", 1, 4, NULL) == 0);

    expect("it follows only to the same site", leads("https://a.example/1", "https://a.example/2") && !leads("https://a.example/1", "https://b.example/2") && !leads("https://a.example/1", "http://a.example/2"));

    expect("a picture too, and nothing that was sent or wants to hear of it", moves_for("GET", false, "") && !moves_for("POST", false, "") && !moves_for("GET", true, "") && !moves_for("GET", false, "header location"));

    expect("an answer comes whole", asks("https://plain", 1000, 5, 0, 200) && !strcmp(got.text, "bbbbb"));
    expect("so does a large one, and none at all", asks("https://large", 200000, 100000, 0, 200) && asks("https://empty", 1000, 0, 0, 200));
    expect("the headers come behind it", asks("https://head", 1000, 12, 7, 200) && !strcmp(got.text, "bbbbbetag 7\n"));
    expect("what was refused is told with its number", asks("https://refused-head", 1000, 12, 7, 404));
    expect("of what broke off only the headers count", asks("https://broken-head", 1000, 7, 7, 200) && !strcmp(got.text, "etag 7\n"));
    expect("who ends badly has said nothing", asks("https://killed", 1000, 0, 0, 0) && asks("https://lies", 1000, 0, 0, 0));
    expect("more than was allowed is nothing", asks("https://large", 1000, 0, 0, 0));
    got.came = false;
    bloodcast_fetch_for((char *[]){ "https://refused", "GET", "", "" }, 1000, take_reply, NULL);
    wait_for_it();
    expect("a refusal that nobody asked for has only its number", got.came && !got.len && got.code == 404);
    got.came = false;
    bloodcast_fetch("https://plain", "text/plain", 1000, take_plain, NULL);
    wait_for_it();
    expect("and one file is just that", got.came && got.len == 5);

    Text json = {};
    bloodcast_add(&json, "{\"body\":\"\\\"tag_name\\\": \\\"v9\\\"\", \"tag_name\": \"v0.1.5\"}");
    got_latest(&json, NULL);
    uint8_t version[40] = "";
    expect("the version is read from the key, and once", bloodcast_latest(version, sizeof version) == 6 && !memcmp(version, "v0.1.5", 6) && bloodcast_latest(version, sizeof version) == -1);
    free(json.data);
    free(passing.head.data), free(passing.body.data);
    return failed != 0;
}
