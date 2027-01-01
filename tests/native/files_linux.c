// Looks for files on Linux with the names, documents and folders that go wrong easily, in a home folder that is given.
#include "../../native/linux/files.c"
#include <assert.h>
#include "folded.inc"

static char home[1024];
const char *bloodcast_home(void) { return home; }
void bloodcast_wake_loop(void) {}
time_t bloodcast_last_opened(const char *path) { (void)path; return 0; }
bool bloodcast_in_path(const char *name) {
    char path[2048];
    bool is = false;
    for (const char *dir = getenv("PATH"); dir && !is; dir = strchr(dir, ':') ? strchr(dir, ':') + 1 : NULL) snprintf(path, sizeof path, "%.*s/%s", (int)strcspn(dir, ":"), dir, name), is = !access(path, X_OK);
    return is;
}
// Another app may have opened one of them.
void bloodcast_each_recent(void (*each)(void *, const char *path, time_t when), void *data) {
    char path[2048];
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s/%s", home, i ? "budget caf\xE9.txt" : "budget.txt");
        each(data, path, time(NULL));
    }
}

static void make(const char *name, const char *text) {
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", home, name);
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

// The last answer to a request, with `query` as its last line. `place` is where to look, with what is left out.
static const char *answer_in(const char *place, const char *kind, const char *query) {
    static char out[65536];
    char what[4096];
    snprintf(what, sizeof what, "files\n%s\n%s\n0\n%s", kind, place, query);
    bloodcast_look_for((const uint8_t *)what, strlen(what));
    *out = 0;
    // More than one may come while the folders are gone through.
    for (int quiet = 0; quiet < (*out ? 50 : 1000); quiet++, usleep(10000)) {
        size_t n = bloodcast_found((uint8_t *)out, sizeof out - 1);
        if (n) assert(n < sizeof out), out[n] = 0, quiet = 0;
    }
    return out;
}
static const char *answer_to(const char *kind, const char *query) { return answer_in("home", kind, query); }

static int bad;
static void tell_if(const char *what, bool ok) { printf("%s files: %s\n", ok ? "ok  " : "FAIL", what), bad |= !ok; }

static void check(const char *what, const char *answer) {
    // Bloodcast takes an answer as text, or not at all.
    char *lines = strdup(answer);
    bool text = true;
    for (char *rest = lines, *line; (line = strsep(&rest, "\t\n"));) text &= is_name(line);
    tell_if(what, text && strstr(answer, "/budget.txt\t") && strstr(answer, "/budget caf\xC3\xA9.txt\t"));
    free(lines);
}

static bool finds(const char *query, const char *name) { return strstr(answer_to("w", query), name); }
static bool finds_only(const char *query, const char *name) {
    const char *answer = answer_to("w", query), *line = strchr(answer, '\n');
    return line && strstr(line, name) && !strchr(line + 1, '\n');
}

// How often the stand-in for unzip ran.
static int runs_of(const char *log) {
    FILE *f = fopen(log, "r");
    int n = 0;
    for (int c; f && (c = fgetc(f)) != EOF;) n += c == '\n';
    if (f) fclose(f);
    return n;
}

// `tools` has the folders `none`, without unzip, `pdf`, with a stand-in for Poppler, and `stuck`, `slow` and `counted`, with one that goes wrong, is stopped, or notes each run.
static void check_documents(const char *tools) {
    char *real = strdup(getenv("PATH")), path[8192], *kept = bloodcast_format("%s/bloodcast/documents.texts", bloodcast_cache_home());
    unlink(kept);
    snprintf(path, sizeof path, "%s/none", tools), setenv("PATH", path, 1);
    tell_if("no words of documents without unzip", !finds("mango", ".docx"));
    tell_if("nor of a PDF without Poppler", !finds("pomelo", ".pdf"));
    snprintf(path, sizeof path, "%s/pdf:%s", tools, real), setenv("PATH", path, 1);
    tell_if("their words once unzip is there", finds("mango", "/plan [1].docx"));
    tell_if("and those of a PDF with Poppler", finds("pomelo", "/-paper [1].pdf"));
    setenv("PATH", real, 1);
    static const struct { const char *word, *name; } signs[] = { { "papaya", "/plan 1.docx" }, { "mango", "/plan [1].docx" }, { "cherry", "/plan *.docx" }, { "quince", "/-plan.docx" }, { "lychee", "/plan \\[x.docx" } };
    for (size_t i = 0; i < sizeof signs / sizeof *signs; i++) tell_if(signs[i].name, finds_only(signs[i].word, signs[i].name));
    static const char *const ends[] = { "stuck", "slow" };
    for (int i = 0; i < 2; i++) {
        unlink(kept);
        snprintf(path, sizeof path, "%s/%s:%s", tools, ends[i], real), setenv("PATH", path, 1);
        finds("mango", "");
        setenv("PATH", real, 1);
        tell_if("a document that was stopped is left alone at first", !finds("mango", ".docx"));
        for (size_t k = 0; k < sizeof given_up / sizeof *given_up; k++) given_up[k].since -= GIVEN_UP_SECONDS;
        tell_if("and read again later", finds("mango", "/plan [1].docx"));
    }
    make("plan 1.docx", "no archive any more");
    char log[2048];
    snprintf(log, sizeof log, "%s/log", tools), setenv("RUNS", log, 1);
    snprintf(path, sizeof path, "%s/counted:%s", tools, real), setenv("PATH", path, 1);
    finds("papaya", ""), finds("papaya", "");
    tell_if("a broken document is read once", runs_of(log) == 1);
    setenv("PATH", real, 1), free(real), free(kept);
}

// More files than are looked at closely, in a folder that is not wanted.
static void make_places(void) {
    char path[2048], name[64];
    const char *const folders[] = { "Documents", "code" };
    for (int i = 0; i < 2; i++) snprintf(path, sizeof path, "%s/%s", home, folders[i]), mkdir(path, 0700);
    make("Documents/summary of the year.txt", "");
    for (int i = 0; i < 4100; i++) snprintf(name, sizeof name, "code/summary%d", i), make(name, "");
}

static void check_places(void) {
    char left_out[2048];
    snprintf(left_out, sizeof left_out, "home\x1F%s/code", home);
    tell_if("a folder that is left out takes no place", strstr(answer_in(left_out, "-", "summary"), "/summary of the year.txt\t"));
    tell_if("nor one that is not looked in", strstr(answer_in("documents", "-", "summary"), "/summary of the year.txt\t"));
    snprintf(left_out, sizeof left_out, "home\x1F%s/Documents", home);
    tell_if("and the folder itself is left out too", !strstr(answer_in(left_out, "d", "documents"), "/Documents\td\t"));
}

static int files_in(const char *answer) {
    int n = 0;
    while ((answer = strchr(answer, '\n'))) n += *++answer == '/';
    return n;
}

// One more than the 90 that are shown, and a word about texts that were not read to their end.
static void make_many(void) {
    char name[64], path[2048], *novel = malloc(INSIDE_MOST + 9);
    // Old ones, which are not among the latest.
    const struct timespec old[2] = { { .tv_sec = 1000000000 }, { .tv_sec = 1000000000 } };
    for (int i = 0; i < 120; i++) {
        snprintf(name, sizeof name, "many%d.txt", i), make(name, "tamarind");
        snprintf(path, sizeof path, "%s/%s", home, name), utimensat(AT_FDCWD, path, old, 0);
    }
    assert(novel);
    memset(novel, 'a', INSIDE_MOST + 8), novel[INSIDE_MOST + 8] = 0;
    make("novel.txt", novel);
    free(novel);
}

static void check_many(void) {
    char novel[2048];
    tell_if("more names than are shown", files_in(answer_to("-", "many")) == 91);
    tell_if("more texts than are shown", files_in(answer_to("w", "tamarind")) == 91 && !strstr(answer_to("w", "tamarind"), "?\tlong"));
    tell_if("nothing found, and a text that is too long", strstr(answer_to("w", "nowhere"), "\n?\tlong"));
    snprintf(novel, sizeof novel, "%s/novel.txt", home), unlink(novel);
    tell_if("nothing found, and no long text there", !strstr(answer_to("w", "nowhere"), "?\tlong"));
}

int main(int count, char **args) {
    assert(count == 3 && snprintf(home, sizeof home, "%s", args[1]) < (int)sizeof home);
    bad = wrongly_folded();
    size_t len = 5;
    char *title = bloodcast_as_utf8(strdup("caf\xE9"), &len);
    tell_if("a title in Latin-1", len == 5 && !strcmp(title, "caf\xC3\xA9"));
    free(title);
    make_places();
    make_many();
    make("budget.txt", "kiwi"), make("budget caf\xC3\xA9.txt", "kiwi"), make("budget caf\xE9.txt", "kiwi");
    make("-paper [1].pdf", "");
    check("a name that is no text, beside one that is looked for", answer_to("-", "budget"));
    check("the same among the latest", answer_to("-", ""));
    check("the same inside files", answer_to("w", "kiwi"));
    check_documents(args[2]);
    check_places();
    check_many();
    return bad;
}
