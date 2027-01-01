// Asks the internet for one small file: the version that is out, its notes, one of their films, or the exchange rates. A process beside Bloodcast
// does it with the system's libcurl and ends, so that nothing of it stays in memory.
#include "host.h"
#include <dlfcn.h>
#include <errno.h>
#include "talk.h"
#include "../charset.h"
#include "../same_site.h"
#include "../sent.h"
#include <fcntl.h>
#include <iconv.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>

extern char **environ;

// --- In Bloodcast

typedef struct {
    int fd;
    pid_t pid;
    size_t most;
    Text got;
    void (*done)(Text *, void *);
    Fetched reply;
    Answered answer;
    void *data;
    // Where it is counted what came, or NULL.
    size_t *came;
} Fetch;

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

// What the child writes last, behind the body and the headers.
typedef struct { int code; unsigned head, whole; } Ending;
#define MOST_HEAD 65536u

static void heard(void *data) {
    Fetch *f = data;
    char some[16384];
    ssize_t n = read(f->fd, some, sizeof some);
    if (n < 0 && errno == EINTR) return;
    if (n > 0) {
        if (f->got.len <= f->most + MOST_HEAD + sizeof(Ending)) bloodcast_add_bytes(&f->got, some, (size_t)n);
        if (f->came) *f->came = f->got.len;
        return;
    }
    bloodcast_unwatch(f->fd);
    close(f->fd);
    int how = 1;
    Ending end = {};
    while (waitpid(f->pid, &how, 0) < 0 && errno == EINTR) {}
    // Only a clean exit has the status after the last byte. The body itself can be empty, or binary.
    if (!how && !n && f->got.len >= sizeof end && f->got.len <= f->most + MOST_HEAD + sizeof end) {
        f->got.len -= sizeof end;
        memcpy(&end, f->got.data + f->got.len, sizeof end);
        f->got.data[f->got.len] = 0;
        if (end.head > f->got.len) end = (Ending){};
    }
    int code = end.code;
    if (!code || !end.whole || (!f->answer && (code < 200 || code >= 300))) {
        // Of what a site refused with too many words the headers still count.
        if (!code || !f->answer) end.head = 0;
        if (end.head) memmove(f->got.data, f->got.data + f->got.len - end.head, end.head);
        f->got.len = end.head;
    }
    if (f->answer) f->answer(&f->got, end.head, code, f->data);
    else if (f->reply) f->reply(&f->got, code, f->data);
    else f->done(&f->got, f->data);
    free(f->got.data);
    free(f);
    bloodcast_wake_loop();
}

// With `into` from 0 on the child writes what comes to that open file, as its number 3.
static void begin(char *const parts[], size_t count, size_t most, int into, void (*done)(Text *, void *), Fetched reply, Answered answer, void *data, size_t *came) {
    Fetch *f = calloc(1, sizeof *f);
    if (!f) abort();
    Text request = {};
    bloodcast_add_bytes(&request, &most, sizeof most);
    for (size_t i = 0; i < count; i++) bloodcast_add_bytes(&request, parts[i], strlen(parts[i]) + 1);
    int in = bloodcast_input(request.data, request.len), ends[2];
    free(request.data);
    bool ok = in >= 0 && !pipe2(ends, O_CLOEXEC);
    if (ok) {
        posix_spawn_file_actions_t files;
        char *argv[] = { "bloodcast", "--fetch", answer ? count > 5 ? "sends" : "asks" : reply ? "stays" : NULL, NULL };
        ok = !posix_spawn_file_actions_init(&files);
        if (ok) {
            ok = !posix_spawn_file_actions_adddup2(&files, in, 0) &&
                 !posix_spawn_file_actions_adddup2(&files, ends[1], 1) &&
                 (into < 0 || !posix_spawn_file_actions_adddup2(&files, into, 3)) &&
                 !posix_spawn(&f->pid, "/proc/self/exe", &files, NULL, argv, environ);
            posix_spawn_file_actions_destroy(&files);
        }
        close(ends[1]);
        if (!ok) close(ends[0]);
    }
    if (in >= 0) close(in);
    if (!ok) {
        if (answer) answer(&f->got, 0, 0, data);
        else if (reply) reply(&f->got, 0, data);
        else done(&f->got, data);
        free(f);
        return;
    }
    f->fd = ends[0], f->most = most, f->done = done, f->reply = reply, f->answer = answer, f->data = data, f->came = came;
    bloodcast_watch(f->fd, heard, f);
}

void bloodcast_fetch_for(char *const parts[], size_t most, Fetched done, void *data) {
    begin(parts, 4, most, -1, NULL, done, NULL, data, NULL);
}

void bloodcast_ask_for(char *const parts[], size_t count, size_t most, Answered done, void *data) {
    const char *into = behind(parts[4], "into");
    begin(parts, count, most, into ? atoi(into) : -1, NULL, NULL, done, data, NULL);
}

void bloodcast_fetch(const char *url, const char *accept, size_t most, void (*done)(Text *, void *), void *data) {
    char *header = bloodcast_format("Accept: %s", accept);
    begin((char *[]){ (char *)url, "GET", header, "" }, 4, most, -1, done, NULL, NULL, data, NULL);
    free(header);
}

static void fetch(const uint8_t *url, size_t len, const char *accept, size_t most, void (*done)(Text *, void *)) {
    char *from = bloodcast_text_of(url, len);
    bloodcast_fetch(from, accept, most, done, NULL);
    free(from);
}

// --- What Blood asks for

static char *latest;

static void got_latest(Text *said, void *data) {
    (void)data;
    // In a text of GitHub's JSON the quotes have a backslash before them, so this is only ever the key.
    static const char key[] = "\"tag_name\":";
    const char *at = said->data ? strstr(said->data, key) : NULL;
    if (at) at += sizeof key - 1;
    while (at && *at == ' ') at++;
    const char *end = at && *at == '"' ? strchr(++at, '"') : NULL;
    free(latest);
    latest = end && end - at <= 24 ? strndup(at, (size_t)(end - at)) : strdup("");
}

// Asks `url`, GitHub's record of the latest release, for its version number. The answer comes through
// `bloodcast_latest`.
void bloodcast_ask_latest(const uint8_t *url, size_t len) {
    free(latest);
    latest = NULL;
    fetch(url, len, "application/vnd.github+json", 4 << 20, got_latest);
}

// Writes the version GitHub told, once. Returns its length, 0 when there was no usable answer, or -1 while
// there is none yet.
int64_t bloodcast_latest(uint8_t *out, size_t cap) {
    if (!latest) return -1;
    int64_t n = (int64_t)bloodcast_put_text(latest, out, cap);
    free(latest);
    latest = NULL;
    return n;
}

static Text rates;
static bool have_rates;

static void got_rates(Text *said, void *data) {
    (void)data;
    free(rates.data);
    rates = *said;
    *said = (Text){};
    have_rates = true;
}

// Asks `url` for the exchange rates. The answer comes through `bloodcast_rates`.
void bloodcast_ask_rates(const uint8_t *url, size_t len) {
    have_rates = false;
    fetch(url, len, "application/json", 65536, got_rates);
}

// Writes the file with the rates, once. Returns its length, 0 when none came, or -1 while there is none yet.
int64_t bloodcast_rates(uint8_t *out, size_t cap) {
    if (!have_rates) return -1;
    size_t n = rates.len <= cap ? rates.len : 0;
    if (n) memcpy(out, rates.data, n);
    free(rates.data);
    rates = (Text){};
    have_rates = false;
    return (int64_t)n;
}

static Text notes;
static bool have_notes;

static void got_notes(Text *said, void *data) {
    (void)data;
    free(notes.data);
    notes = *said;
    *said = (Text){};
    have_notes = true;
}

// Asks `url` for the list of releases. The answer comes through `bloodcast_log`.
void bloodcast_ask_log(const uint8_t *url, size_t len) {
    have_notes = false;
    fetch(url, len, "application/vnd.github+json", 2 << 20, got_notes);
}

// How long the answer is, 0 when none came, or -1 while there is none yet.
int64_t bloodcast_log_size(void) { return have_notes ? (int64_t)notes.len : -1; }

// Writes the answer, once.
uint64_t bloodcast_log(uint8_t *out, size_t cap) {
    size_t n = have_notes && notes.len <= cap ? notes.len : 0;
    if (n) memcpy(out, notes.data, n);
    free(notes.data);
    notes = (Text){};
    have_notes = false;
    return n;
}

// Writes the changelog that is inside the app, and returns its length.
uint64_t bloodcast_shipped_log(uint8_t *out, size_t cap) {
    static const uint8_t shipped[] = {
#embed "../../CHANGELOG.md"
    };
    if (sizeof shipped > cap) return 0;
    memcpy(out, shipped, sizeof shipped);
    return sizeof shipped;
}

// --- In the process beside it

// What of libcurl is used, under the numbers that curl.h has for it and never changes.
enum {
    WRITE_TO = 10001, URL = 10002, USER_AGENT = 10018, HEADERS = 10023, WRITE_WITH = 20011, SLOWEST = 19, SLOW_FOR = 20,
    METHOD = 10036, BODY = 10015, FOLLOW = 52, MOST_HOPS = 68, TIMEOUT = 13, CONNECT_TIMEOUT = 78, NO_SIGNAL = 99,
    PROTOCOLS = 181, HOP_PROTOCOLS = 182, HTTPS_ONLY = 2, HTTP_ONLY = 1, RESPONSE_CODE = 0x200002, MOVED_TO = 0x10001F,
    POST = 47, READ_FROM = 10009, READ_WITH = 20012, REWIND_FOR = 10168, REWIND_WITH = 20167, SENT_SIZE = 30120, HEAD_WITH = 20079, HEAD_TO = 10029,
    CHECK_WHO = 64, CHECK_NAME = 81, CONNECT_ONLY = 141, NOTE_CERTIFICATES = 172, PINNED = 10230, PACKED = 10102, CERTIFICATES = 0x400022,
    NOBODY_VOUCHES = 60, NOBODY_VOUCHED = 51, NOT_THE_KEY = 90,
};
typedef int (*Set)(void *, int, ...);
typedef struct Line { char *text; struct Line *next; } Line;

static bool out_to(int to, const char *bytes, size_t len) {
    for (size_t done = 0; done < len;) {
        ssize_t n = write(to, bytes + done, len - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += (size_t)n;
    }
    return true;
}

static bool out(const char *bytes, size_t len) { return out_to(1, bytes, len); }

// What an answer goes through: how many bytes may still come, which headers are wanted, and those that came.
static struct {
    size_t left, most;
    bool refusals, stays;
    // It is written to a file that is open as number 3, and not told.
    bool into;
    // How often its site may still say that something was moved.
    int moves;
    int code;
    char *names;
    Text head;
    // What is a text waits until all of it is there, when it may have to be turned into UTF-8.
    bool text;
    char type[200];
    Text body;
} passing;

// What a site says in other letters than UTF-8, in UTF-8. What names none, or is no text, stays as it is.
static bool out_as_text(void) {
    Text *b = &passing.body;
    char name[40];
    if (!b->len) return true;
    if (is_utf8((unsigned char *)b->data, b->len) || (!charset_in(passing.type, strlen(passing.type), name) && !charset_in(b->data, b->len, name))) return out(b->data, b->len);
    iconv_t way = iconv_open("UTF-8", name);
    if (way == (iconv_t)-1) return out(b->data, b->len);
    // No letter of these takes more than four bytes.
    size_t left = b->len, room = b->len * 4;
    char *from = b->data, *all = room / 4 == b->len ? malloc(room) : NULL, *to = all;
    bool well = all && iconv(way, &from, &left, &to, &room) != (size_t)-1 && (size_t)(to - all) <= b->len + passing.left;
    iconv_close(way);
    bool ok = well ? out(all, (size_t)(to - all)) : out(b->data, b->len);
    free(all);
    return ok;
}

static size_t pass_on(char *bytes, size_t one, size_t count, void *to) {
    (void)to;
    size_t len = one * count;
    // What is said with a refusal that nobody asked for is passed over, its number is enough.
    if (passing.stays && passing.code >= 300 && !passing.refusals) return len;
    if (len > passing.left) return 0;
    passing.left -= len;
    // What stands on a page that only leads on is not the answer.
    if ((passing.moves && passing.code >= 300 && passing.code < 400) || (passing.text && is_textual(passing.type))) { bloodcast_add_bytes(&passing.body, bytes, len); return len; }
    return out_to(passing.into && passing.code < 300 ? 3 : 1, bytes, len) ? len : 0;
}

// Each line of the head of an answer, the first with its number.
static size_t head_on(char *bytes, size_t one, size_t count, void *to) {
    (void)to;
    size_t len = one * count, end = len;
    if (len > 9 && !strncmp(bytes, "HTTP/", 5)) {
        const char *space = memchr(bytes, ' ', len);
        passing.code = space && bytes + len - space > 3 ? atoi(space + 1) : 0;
        passing.left = passing.code >= 300 && passing.refusals ? 65536 : passing.most;
        passing.head.len = 0;
        *passing.type = 0;
        return len;
    }
    while (end && (bytes[end - 1] == '\r' || bytes[end - 1] == '\n' || bytes[end - 1] == ' ')) end--;
    const char *colon = memchr(bytes, ':', end);
    if (!colon || end - (size_t)(colon - bytes) > 8192) return len;
    size_t name = (size_t)(colon - bytes), from = name + 1;
    while (from < end && bytes[from] == ' ') from++;
    if (name == 12 && !strncasecmp(bytes, "Content-Type", 12)) snprintf(passing.type, sizeof passing.type, "%.*s", (int)(end - from), bytes + from);
    for (const char *line = passing.names; line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        if (strncmp(line, "header ", 7) || strcspn(line + 7, "\n") != name || strncasecmp(line + 7, bytes, name)) continue;
        if (from == end || passing.head.len + end + 2 > MOST_HEAD) continue;
        // Under the name that it was asked for by.
        bloodcast_add_bytes(&passing.head, line + 7, name);
        bloodcast_add_bytes(&passing.head, " ", 1);
        for (size_t i = from; i < end; i++) if ((unsigned char)bytes[i] < 32) bytes[i] = ' ';
        bloodcast_add_bytes(&passing.head, bytes + from, end - from);
        bloodcast_add_bytes(&passing.head, "\n", 1);
    }
    return len;
}

// Greets the device once more, only to see its certificate, and tells it. It hears nothing of what it is to be asked.
static void tell_stranger(void *curl, Set set, int (*run)(void *), Set tell) {
    struct { int count; Line **each; } *all = NULL;
    if (set(curl, PINNED, NULL) || set(curl, CONNECT_ONLY, 1L) || set(curl, NOTE_CERTIFICATES, 1L) || run(curl) || tell(curl, CERTIFICATES, &all) || !all || all->count < 1) _exit(1);
    for (Line *l = all->each[0]; l; l = l->next) {
        if (strncmp(l->text, "Cert:", 5)) continue;
        Ending end = { UNKNOWN_KEY, 0, 1 };
        _exit(out(l->text + 5, strlen(l->text + 5)) && out((char *)&end, sizeof end) ? 0 : 1);
    }
    _exit(1);
}

// Asks a device that vouches for itself: only the one with the key that is known. Returns what libcurl does.
static int ask_device(void *curl, Set set, int (*run)(void *), Set tell, const char *key) {
    char pin[80];
    int len = (int)strcspn(key, "\n");
    if (set(curl, CHECK_WHO, 0L) || set(curl, CHECK_NAME, 0L)) return 1;
    if (!len) tell_stranger(curl, set, run, tell);
    snprintf(pin, sizeof pin, "sha256//%.*s", len, key);
    if (set(curl, PINNED, pin)) return 1;
    int how = run(curl);
    if (how == NOT_THE_KEY) tell_stranger(curl, set, run, tell);
    return how;
}

// What libcurl calls for the next bytes to send, and to begin with them again.
static size_t send_on(char *out, size_t one, size_t count, void *sent) {
    ssize_t n = sent_read(sent, out, one * count);
    return n < 0 ? 0x10000000 : (size_t)n; // It ends the whole transfer.
}
static int send_again(void *sent, long long at, int from) {
    if (at || from != SEEK_SET) return 1;
    sent_rewind(sent);
    return 0;
}

// Whether to ask again, where the same site moved it to. `from` becomes that address. libcurl would also go elsewhere by itself.
static bool moved_on(void *curl, Set set, Set tell, char **from) {
    char *to = NULL;
    if (!passing.moves || passing.code < 300 || passing.code >= 400 || tell(curl, MOVED_TO, &to) || !to || !same_site(*from, to)) return false;
    to = strdup(to);
    if (!to || set(curl, URL, to)) _exit(1);
    passing.moves--;
    passing.body.len = 0;
    *from = to;
    return true;
}

// Nothing is sent twice, and who asks for the new address hears it.
static int moves_for(const char *method, bool sends, const char *more) {
    return !sends && (!strcmp(method, "GET") || !strcmp(method, "HEAD")) && !behind(more, "header location") ? MOST_MOVES : 0;
}

bool bloodcast_fetched(void) {
    if (!bloodcast_started_as("--fetch")) return false;
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    const char *how = bloodcast_word(2);
    bool stays = how != NULL, sends = how && !strcmp(how, "sends"), asks = sends || (how && !strcmp(how, "asks"));
    alarm(sends ? 605 : 35);
    // Debian's has a name of its own.
    void *lib = dlopen("libcurl.so.4", RTLD_NOW) ?: dlopen("libcurl-gnutls.so.4", RTLD_NOW);
    void *(*begin)(void) = lib ? dlsym(lib, "curl_easy_init") : NULL;
    int (*set)(void *, int, ...) = lib ? dlsym(lib, "curl_easy_setopt") : NULL, (*run)(void *) = lib ? dlsym(lib, "curl_easy_perform") : NULL;
    int (*tell)(void *, int, ...) = lib ? dlsym(lib, "curl_easy_getinfo") : NULL;
    void *(*add)(void *, const char *) = lib ? dlsym(lib, "curl_slist_append") : NULL;
    void *curl = begin && set && run && add && tell ? begin() : NULL;
    if (!curl) _exit(1);
    struct stat st;
    if (fstat(0, &st) || st.st_size < (off_t)sizeof passing.left + 4 || read(0, &passing.left, sizeof passing.left) != sizeof passing.left) _exit(1);
    size_t len = (size_t)st.st_size - sizeof passing.left;
    char *request = malloc(len), *part[6 + 4 * MOST_PIECES];
    if (!request || read(0, request, len) != (ssize_t)len || request[len - 1]) _exit(1);
    char *rest = request;
    size_t count = 0;
    for (; rest < request + len && count < sizeof part / sizeof *part; rest += strlen(rest) + 1) part[count++] = rest;
    if (count < (sends ? 6 : asks ? 5 : 4) || (!sends && count > (asks ? 5 : 4))) _exit(1);
    passing.stays = stays, passing.most = passing.left;
    if (asks) {
        passing.names = part[4];
        passing.refusals = behind(part[4], "refusal") != NULL;
        passing.text = behind(part[4], "text") != NULL;
        passing.into = behind(part[4], "into") != NULL;
    }
    if (stays) passing.moves = moves_for(part[1], sends, asks ? part[4] : "");
    bool slow = sends || passing.left > MOST_CAME;
    if (slow) alarm(605);
    Sent *sent = sends ? sent_open(part + 6, count - 6, part[5]) : NULL;
    if (sends && !sent) _exit(1);
    bool accept = false, kind = false, form = sends && *part[6];
    void *headers = NULL;
    char *lines = part[2];
    for (char *line; (line = strsep(&lines, "\n"));) {
        char *colon = strchr(line, ':');
        if (!colon || colon == line) continue;
        if (strchr(line, '\r') || strcspn(line, " \t") < (size_t)(colon - line)) _exit(1);
        // Leave routing and framing to curl.
        if (!strncasecmp(line, "Host:", 5) || !strncasecmp(line, "Content-Length:", 15) || !strncasecmp(line, "Transfer-Encoding:", 18)) continue;
        if (!strncasecmp(line, "Accept:", 7)) accept = true;
        if (sends && !strncasecmp(line, "Content-Type:", 13)) {
            // Only we know what stands between the parts of a form.
            if (form) continue;
            kind = true;
        }
        if (!(headers = add(headers, line))) _exit(1);
    }
    if (!accept && !(headers = add(headers, "Accept: application/json, */*"))) _exit(1);
    if (sends && !kind) {
        char line[140];
        snprintf(line, sizeof line, "Content-Type: %s", sent->type);
        if (!(headers = add(headers, line))) _exit(1);
    }
    // Else it waits for a word of the server before it sends.
    if (sends && !(headers = add(headers, "Expect:"))) _exit(1);
    // Blood lets an extension ask without encryption only on this computer and in the same network.
    bool open = stays && !strncmp(part[0], "http://", 7);
    int bad = set(curl, URL, part[0]) || set(curl, PROTOCOLS, (long)(open ? HTTP_ONLY : HTTPS_ONLY)) || set(curl, HOP_PROTOCOLS, (long)HTTPS_ONLY)
        || set(curl, HEADERS, headers) || set(curl, WRITE_WITH, pass_on) || set(curl, WRITE_TO, NULL)
        || set(curl, HEAD_WITH, head_on) || set(curl, HEAD_TO, NULL)
        || set(curl, FOLLOW, stays ? 0L : 1L);
    if (stays) bad = bad || set(curl, METHOD, part[1]) || (!sends && *part[3] && set(curl, BODY, part[3]));
    if (sends) bad = bad || set(curl, POST, 1L) || set(curl, METHOD, part[1]) || set(curl, SENT_SIZE, (long long)sent->len) || set(curl, READ_WITH, send_on)
        || set(curl, READ_FROM, sent) || set(curl, REWIND_WITH, send_again) || set(curl, REWIND_FOR, sent);
    set(curl, USER_AGENT, "Bloodcast");
    set(curl, MOST_HOPS, 5L);
    set(curl, NO_SIGNAL, 1L);
    // In whatever way this libcurl can unpack, as macOS asks. What is counted is what came out.
    set(curl, PACKED, "");
    set(curl, CONNECT_TIMEOUT, 15L);
    set(curl, SLOWEST, 1L);
    set(curl, SLOW_FOR, slow ? 60L : 15L);
    set(curl, TIMEOUT, slow ? 600L : 30L);
    if (!bad) do {
        bad = run(curl);
        const char *key = asks && (bad == NOBODY_VOUCHES || bad == NOBODY_VOUCHED) ? behind(part[4], "pin") : NULL;
        if (key) bad = ask_device(curl, set, run, tell, key);
    } while (!bad && moved_on(curl, set, tell, &part[0]));
    long code = 0;
    if (tell(curl, RESPONSE_CODE, &code)) _exit(1);
    // Of a page that was too long only the number counts.
    Ending end = { bad && code < 300 ? 0 : (int)code, (unsigned)passing.head.len, !bad };
    bool well = out_as_text() && out(passing.head.data ?: "", passing.head.len) && out((char *)&end, sizeof end);
    _exit(well ? 0 : 1);
}

#include "../market.h"

static void market_wake(void) { bloodcast_wake_loop(); }
static char *market_cache_dir(void) { return bloodcast_format("%s/bloodcast", bloodcast_cache_home()); }

static void market_got(Text *data, int status, void *job) { market_received(job, data->data, status == 200 ? data->len : 0); }

static size_t market_counted[2], *market_counts = market_counted;
static size_t market_came(void) { return *market_counts; }

static void market_download(const char *url, size_t limit, MarketJob *job) {
    // The one before may still be on its way, and counts for nobody any more.
    market_counts = &market_counted[market_counts == market_counted];
    *market_counts = 0;
    begin((char *[]){ (char *)url, "GET", "Accept: application/octet-stream", "" }, 4, limit, -1, NULL, market_got, NULL, job, market_counts);
}
