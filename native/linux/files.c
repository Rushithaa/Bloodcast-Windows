// Looks for files. Linux has no Spotlight, so Bloodcast goes through the folders itself: the names of a hundred
// thousand files take a moment and a few megabytes, which it lets go of when it rests.
#include "files.h"
#include "desktop.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

// One more than are shown, which tells that there are more: `MOST_FILES` in `look.blood`.
#define LISTED 91
#define SHOTS 3000
// Names older than this are gone through again.
#define FRESH_NS 15000000000ull

// Whether it is text on one line, see folders.inc. One name that is not would spoil the whole answer.
static bool is_name(const char *name);

// --- Every name there is

typedef struct { uint32_t name, folder; int32_t changed; } Entry;
// `real` is where a link leads that is gone into, and 0 for a folder.
typedef struct { uint32_t name, parent, real; } Folder;
typedef struct {
    char scope[16];
    Text names;
    Entry *files;
    uint32_t file_count, file_cap;
    Folder *folders;
    uint32_t folder_count, folder_cap;
    uint64_t made_at;
    bool whole, dated;
} Index;

#define NOT_KNOWN INT32_MIN
#define IS_FOLDER 0x80000000u

static uint32_t add_name(Index *x, const char *name) {
    uint32_t at = (uint32_t)x->names.len;
    bloodcast_add_bytes(&x->names, name, strlen(name) + 1);
    return at;
}

static uint32_t add_folder(Index *x, const char *name, uint32_t parent) {
    if (x->folder_count == x->folder_cap) {
        x->folder_cap = x->folder_cap ? x->folder_cap * 2 : 1024;
        x->folders = realloc(x->folders, x->folder_cap * sizeof *x->folders);
        if (!x->folders) abort();
    }
    x->folders[x->folder_count] = (Folder){ add_name(x, name), parent, 0 };
    return x->folder_count++;
}

static void add_file(Index *x, uint32_t name, uint32_t folder) {
    if (x->file_count == x->file_cap) {
        x->file_cap = x->file_cap ? x->file_cap * 2 : 4096;
        x->files = realloc(x->files, x->file_cap * sizeof *x->files);
        if (!x->files) abort();
    }
    x->files[x->file_count++] = (Entry){ name, folder, NOT_KNOWN };
}

static void drop_index(Index *x) {
    free(x->names.data), free(x->files), free(x->folders);
    *x = (Index){};
}

// A folder's path, with a slash at the end, and with `real` the one without links. Returns its length, or 0 when it is too long.
static size_t path_in_index(const Index *x, uint32_t folder, bool real, char *out, size_t cap) {
    uint32_t way[256], from = 0;
    int depth = 0;
    for (uint32_t at = folder;; at = x->folders[at].parent) {
        if (depth == 256) return 0;
        way[depth++] = at;
        if (real) from = x->folders[at].real;
        if (from || x->folders[at].parent == at) break;
    }
    size_t n = 0;
    while (depth) {
        const char *name = x->names.data + (from ?: x->folders[way[--depth]].name);
        if (from) depth--, from = 0;
        size_t len = strlen(name);
        if (n + len + 2 > cap) return 0;
        memcpy(out + n, name, len);
        n += len;
        if (!n || out[n - 1] != '/') out[n++] = '/';
    }
    out[n] = 0;
    return n;
}

static size_t folder_path(const Index *x, uint32_t folder, char *out, size_t cap) { return path_in_index(x, folder, false, out, cap); }

static bool file_path(const Index *x, const Entry *e, char *out, size_t cap) {
    size_t n = folder_path(x, e->folder, out, cap);
    const char *name = x->names.data + (e->name & ~IS_FOLDER);
    return n && snprintf(out + n, cap - n, "%s", name) < (int)(cap - n);
}

// What programs keep for themselves is nobody's file.
static bool is_clutter(const char *name) {
    static const char *const names[] = { "node_modules", "__pycache__", "site-packages", "lost+found" };
    if (name[0] == '.') return true;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (!strcmp(name, names[i])) return true;
    return false;
}

// Folders of the system that hold no files of anyone, and disks that are elsewhere, where every look takes long.
static bool is_apart(const char *path) {
    static const char *const paths[] = { "/proc/", "/sys/", "/dev/", "/run/", "/tmp/", "/var/lib/", "/var/cache/", "/var/tmp/", "/var/log/", "/snap/", "/boot/" };
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) if (!strcmp(path, paths[i])) return true;
    return false;
}

static bool is_far(int fd) {
    struct statfs is;
    if (fstatfs(fd, &is)) return false;
    switch ((uint32_t)is.f_type) {
        case 0x6969: case 0xFF534D42: case 0xFE534D42: case 0x517B: case 0x01021997: case 0x00C36400: case 0x5346414F: return true; // nfs, cifs, smb2, smb, 9p, ceph, afs
        default: return false;
    }
}

// Only where a search on the whole computer goes too.
static bool may_go_to(const char *real) {
    char path[4096];
    for (const char *at = real; (at = strchr(at, '/')); at++) {
        size_t n = strcspn(at + 1, "/");
        snprintf(path, sizeof path, "%.*s", (int)n, at + 1);
        if (!n || is_clutter(path)) return false;
        snprintf(path, sizeof path, "%.*s/", (int)(at + 1 + n - real), real);
        if (is_apart(path)) return false;
    }
    int fd = open(real, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    bool may = fd >= 0 && !is_far(fd);
    if (fd >= 0) close(fd);
    return may;
}
#include "../links.inc"

// --- What was asked for

typedef struct {
    char what[16], place[16];
    char kind;
    bool read;
    char *all, *query;
    const char *left_out; // folders, with 0x1F before each
} Ask;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t came = PTHREAD_COND_INITIALIZER;
static char *wanted; // the newest request, until the thread takes it
static bool searching;
static atomic_uint asked;
static char *found;

static bool is_newer(unsigned mine) { return atomic_load(&asked) != mine; }

static void tell(unsigned mine, char *lines) {
    pthread_mutex_lock(&lock);
    if (is_newer(mine)) free(lines);
    else {
        free(found);
        found = lines;
        bloodcast_wake_loop();
    }
    pthread_mutex_unlock(&lock);
}

#include "../names.inc"

// --- Answers

typedef struct { uint32_t file; double rank; time_t when; char *path; } Hit;
typedef struct { Hit *all; size_t count, cap; } Hits;

static void add_hit(Hits *h, Hit hit) {
    if (h->count == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 512;
        h->all = realloc(h->all, h->cap * sizeof *h->all);
        if (!h->all) abort();
    }
    h->all[h->count++] = hit;
}

static int best_first(const void *a, const void *b) {
    const Hit *x = a, *y = b;
    if (x->rank != y->rank) return x->rank < y->rank ? 1 : -1;
    return x->file < y->file ? -1 : x->file > y->file;
}

static void add_line(Text *out, const char *path, char kind, time_t when, int64_t size) {
    char *time, *day;
    bloodcast_time_words(when, &time, &day);
    char *line = bloodcast_format("\n%s\t%c\t%lld\t%lld\t%s\t%s", path, kind, (long long)when, (long long)size, time, day);
    bloodcast_add(out, line);
    free(line), free(time), free(day);
}

// TypeScript has the endings of films, which are far larger.
static char letter_of_name(const char *name, int64_t size) {
    const char *dot = strrchr(name, '.');
    if (dot && size < 2000000 && (!strcasecmp(dot, ".ts") || !strcasecmp(dot, ".mts"))) return 't';
    const char *kind = bloodcast_kind_by_name(name);
    return kind ? bloodcast_letter_of(kind) : 'o';
}

static char letter_by_name(const Index *x, const Entry *e) { return e->name & IS_FOLDER ? 'd' : letter_of_name(x->names.data + e->name, 0); }

static bool in_place(const char *path, const char *place) {
    if (strcmp(place, "documents")) return true;
    const char *home = bloodcast_home();
    size_t len = strlen(home);
    if (strncmp(path, home, len) || path[len] != '/') return false;
    static const char *const names[] = { "/Desktop/", "/Documents/", "/Downloads/" };
    for (int i = 0; i < 3; i++) if (!strncmp(path + len, names[i], strlen(names[i]))) return true;
    static const char *const keys[] = { "XDG_DESKTOP_DIR", "XDG_DOCUMENTS_DIR", "XDG_DOWNLOAD_DIR" };
    for (int i = 0; i < 3; i++) {
        const char *folder = bloodcast_user_folder(keys[i]);
        size_t n = folder ? strlen(folder) : 0;
        if (n && !strncmp(path, folder, n) && path[n] == '/') return true;
    }
    return false;
}

static bool is_left_out(const char *path, const char *folders) {
    for (const char *at = folders; at && *at == '\x1F';) {
        size_t n = strcspn(++at, "\x1F");
        if (n && !strncmp(path, at, n) && (!path[n] || path[n] == '/')) return true;
        at += n;
    }
    return false;
}

static bool is_wanted(const char *path, const Ask *ask) { return in_place(path, ask->place) && !is_left_out(path, ask->left_out); }

// Whether `path`, which is in `folder`, is wanted. A folder can be left out by the path it has without links, too.
static bool is_wanted_in(const Index *x, uint32_t folder, const char *path, const Ask *ask) {
    char real[4096];
    return is_wanted(path, ask) && !(*ask->left_out && path_in_index(x, folder, true, real, sizeof real) && is_left_out(real, ask->left_out));
}

typedef struct { Hits *hits; const Ask *ask; } Recent;

static void take_recent(void *data, const char *path, time_t when) {
    Recent *r = data;
    // The folders that are gone through say the same, but later.
    if (strstr(path, "/.") || !is_name(path) || !is_wanted(path, r->ask)) return;
    add_hit(r->hits, (Hit){ UINT32_MAX, (double)when, when, strdup(path) });
}

// --- Inside files

#include "../inside.inc"

// What the document at `path` says, folded, or NULL when that is still not known. One that is broken or locked says nothing.
static char *document_text(const char *path, const DocumentKind *kind) {
    char *archive = path_for_unzip(path);
    int ended;
    char *said = kind->how == 'P' ? bloodcast_said_by((char *[]){ "timeout", "10", "pdftotext", "-q", "-enc", "UTF-8", (char *)path, "-", NULL }, 16 * INSIDE_MOST, &ended)
        : bloodcast_said_by((char *[]){ "timeout", "10", "unzip", "-p", archive, (char *)kind->parts[0], (char *)kind->parts[1], (char *)kind->parts[2], NULL }, 16 * INSIDE_MOST, &ended);
    free(archive);
    // `timeout` ends with 124 and more when it stopped it or it is not there, and unzip with 4 to 8 when there is no memory.
    if (!said || ended >= 100 || (kind->how == 'Z' && ended >= 4 && ended <= 8)) return free(said), NULL;
    if (kind->how == 'Z') drop_tags(said);
    mend_text(said);
    size_t room = strlen(said) + 8;
    char *folded = malloc(room < INSIDE_MOST ? room : INSIDE_MOST);
    if (!folded) abort();
    fold(said, folded, room < INSIDE_MOST ? room : INSIDE_MOST);
    free(said);
    return folded;
}

// Reads the texts themselves, those that were changed last first. What documents say is kept, since they take longer. It
// answers with what there is so far now and then, and ends once there is enough or something else is asked for.
static void look_inside(const Index *x, const Ask *ask, unsigned mine) {
    Hits hits = {};
    Words words;
    split_words(&words, ask->query);
    for (uint32_t i = 0; i < x->file_count; i++) {
        char letter = letter_by_name(x, &x->files[i]);
        if (letter == 't' || letter == 'o') add_hit(&hits, (Hit){ i, x->files[i].changed, x->files[i].changed, NULL });
    }
    if (hits.count) qsort(hits.all, hits.count, sizeof *hits.all, best_first);
    char path[4096], *raw = malloc(INSIDE_MOST + 1), *folded = malloc(INSIDE_MOST + 8), *folder = bloodcast_format("%s/bloodcast", bloodcast_cache_home()), *file = bloodcast_format("%s/documents.texts", folder);
    mkdir(bloodcast_cache_home(), 0700), mkdir(folder, 0700);
    KeptTexts kept = current_texts(file);
    // Poppler and unzip may be installed any time.
    bool reads_pdfs = bloodcast_in_path("pdftotext"), unzips = bloodcast_in_path("unzip");
    Text out = {};
    bloodcast_add(&out, ask->all);
    size_t listed = 0, told = 0;
    g_cut_short = false;
    uint64_t next = bloodcast_now_ns() + 100000000ull, step = 200000000ull;
    for (size_t i = 0; raw && folded && words.count && i < hits.count && listed < LISTED && !is_newer(mine); i++) {
        struct stat st;
        const Entry *e = &x->files[hits.all[i].file];
        if (!file_path(x, e, path, sizeof path) || !is_wanted_in(x, e->folder, path, ask) || strpbrk(path, "\t\n")) continue;
        const DocumentKind *kind = document_kind(path);
        bool fits;
        if (kind && kind->how != 'R') {
            if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size > DOCUMENT_MOST || access(path, R_OK)) continue;
            const char *text = kept_text(&kept, path, st.st_mtime);
            if (!text && (!(kind->how == 'P' ? reads_pdfs : unzips) || is_given_up(path, st.st_mtime))) continue;
            char *read = text ? NULL : document_text(path, kind);
            if (read) keep_text(file, st.st_mtime, path, read);
            else if (!text) give_up(path, st.st_mtime);
            fits = (text || read) && document_says(text ?: read, &words);
            free(read);
        } else fits = file_says(path, &words, raw, folded, &st);
        if (fits) add_line(&out, path, letter_by_name(x, e), st.st_mtime, st.st_size), listed++;
        if (listed > told && bloodcast_now_ns() > next) {
            tell(mine, strdup(out.data));
            told = listed;
            next = bloodcast_now_ns() + step;
            step *= 2;
        }
    }
    if (!listed && g_cut_short) bloodcast_add(&out, "\n?\tlong");
    close_texts(&kept);
    free(raw), free(folded), free(folder), free(file), free(hits.all);
    tell(mine, out.data);
}

// Whether files in `folder` are wanted. `known` has 1 for a folder that is, 2 for one that is not and 0 for the others.
static bool is_folder_wanted(const Index *x, const Ask *ask, uint8_t *known, uint32_t folder) {
    char path[4096];
    if (!known[folder]) known[folder] = folder_path(x, folder, path, sizeof path) && is_wanted_in(x, folder, path, ask) ? 1 : 2;
    return known[folder] == 1;
}

static char *find_files(const Index *x, const Ask *ask, unsigned mine) {
    Hits hits = {};
    Words words;
    split_words(&words, ask->query);
    Words rest;
    bool folder = asks_folder(&rest, ask->query);
    size_t most = !strcmp(ask->what, "few") ? 5 : LISTED;
    time_t now = time(NULL);
    char name[600], path[4096];
    if (words.count) {
        uint8_t *known = *ask->left_out || !strcmp(ask->place, "documents") ? calloc(x->folder_count, 1) : NULL;
        for (uint32_t i = 0; i < x->file_count; i++) {
            const Entry *e = &x->files[i];
            if ((i & 4095) == 0 && is_newer(mine)) break;
            fold(x->names.data + (e->name & ~IS_FOLDER), name, sizeof name);
            double fit = fit_name(name, &words);
            if (fit < 0 && folder && e->name & IS_FOLDER) fit = fit_name(name, &rest);
            if (fit < 0 || (ask->kind && letter_by_name(x, e) != ask->kind) || (known && !is_folder_wanted(x, ask, known, e->folder))) continue;
            add_hit(&hits, (Hit){ i, fit, 0, NULL });
        }
        free(known);
        // What was used lately is worth about as much as a better place in the name. To ask for the time of every file
        // would take too long when thousands fit.
        if (hits.count) qsort(hits.all, hits.count, sizeof *hits.all, best_first);
        if (hits.count > 4000) hits.count = 4000;
        for (size_t i = 0; i < hits.count && !is_newer(mine); i++) {
            Hit *h = &hits.all[i];
            struct stat st;
            if (!file_path(x, &x->files[h->file], path, sizeof path) || !is_wanted_in(x, x->files[h->file].folder, path, ask) || lstat(path, &st)) {
                h->rank = -1;
                continue;
            }
            time_t opened = bloodcast_last_opened(path);
            h->when = opened > st.st_mtime ? opened : st.st_mtime;
            double days = fmax(0, (double)(now - h->when) / 86400);
            h->rank += 1.2 / (1 + days / 14);
            h->path = strdup(path);
        }
    } else {
        if (!ask->kind) bloodcast_each_recent(take_recent, &(Recent){ &hits, ask });
        for (uint32_t i = 0; i < x->file_count; i++) {
            const Entry *e = &x->files[i];
            if ((i & 4095) == 0 && is_newer(mine)) break;
            if (e->changed == NOT_KNOWN || now - e->changed > 60 * 86400 || (!ask->kind && e->name & IS_FOLDER)) continue;
            if (ask->kind && letter_by_name(x, e) != ask->kind) continue;
            add_hit(&hits, (Hit){ i, e->changed, e->changed, NULL });
        }
    }
    if (hits.count) qsort(hits.all, hits.count, sizeof *hits.all, best_first);
    Text out = {};
    bloodcast_add(&out, ask->all);
    size_t listed = 0;
    const char *shown[LISTED];
    for (size_t i = 0; i < hits.count && listed < most && !is_newer(mine); i++) {
        Hit *h = &hits.all[i];
        if (h->rank < 0) break;
        if (!h->path) {
            if (!file_path(x, &x->files[h->file], path, sizeof path) || !is_wanted_in(x, x->files[h->file].folder, path, ask)) continue;
            h->path = strdup(path);
        }
        struct stat st;
        bool again = strpbrk(h->path, "\t\n") || stat(h->path, &st);
        for (size_t k = 0; k < listed && !again; k++) again = !strcmp(shown[k], h->path);
        if (again) continue;
        add_line(&out, h->path, S_ISDIR(st.st_mode) ? 'd' : letter_of_name(strrchr(h->path, '/') + 1, st.st_size), h->when, st.st_size);
        shown[listed++] = h->path;
    }
    for (size_t i = 0; i < hits.count; i++) free(hits.all[i].path);
    free(hits.all);
    return out.data;
}

// --- Screenshots. Nothing marks them on Linux but their names and where they are.

static bool is_shot(const char *folder, const char *name) {
    // As GNOME, KDE and others call them in the languages most people use them in.
    static const char *const names[] = {
        "screenshot", "screen shot", "screencast", "screen recording", "bildschirmfoto", "bildschirmaufnahme", "bildschirmaufzeichnung", "capture d'ecran", "capture du", "captura de", "captura desde", "schermata", "schermafdruk", "schermafbeelding",
        "skarmbild", "skarmbillede", "skjermbilde", "naytokuva", "kuvakaappaus", "zrzut ekranu", "zrzut z ekranu", "snimek obrazovky", "snimok obrazovky", "ekran goruntusu", "снимок экрана", "знімок екрана", "スクリーンショット", "截图", "屏幕截图", "截圖", "스크린샷",
        "flameshot", "grim", "swappy", "scrot", "satty",
    };
    char plain[600];
    fold(name, plain, sizeof plain);
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (!strncmp(plain, names[i], strlen(names[i]))) return true;
    static const char *const folders[] = { "screenshots", "screencasts", "bildschirmfotos", "captures d'ecran", "capturas de pantalla", "schermate", "schermafbeeldingen", "снимки экрана", "スクリーンショット", "截图", "屏幕截图" };
    fold(folder, plain, sizeof plain);
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (!strcmp(plain, folders[i])) return true;
    return false;
}

static char *find_shots(Index *x, const Ask *ask, unsigned mine) {
    Hits hits = {};
    Words words;
    split_words(&words, ask->query);
    char path[4096];
    for (uint32_t i = 0; i < x->file_count; i++) {
        const Entry *e = &x->files[i];
        if ((i & 4095) == 0 && is_newer(mine)) break;
        if (e->name & IS_FOLDER || !is_shot(x->names.data + x->folders[e->folder].name, x->names.data + e->name)) continue;
        char kind = letter_by_name(x, e);
        struct stat st;
        if ((kind != 'i' && kind != 'v') || !file_path(x, e, path, sizeof path) || strpbrk(path, "\t\n") || stat(path, &st)) continue;
        add_hit(&hits, (Hit){ i, (double)st.st_mtime, st.st_mtime, strdup(path) });
    }
    if (hits.count) qsort(hits.all, hits.count, sizeof *hits.all, best_first);
    Text out = {};
    bloodcast_add(&out, ask->all);
    char **unread = calloc(401, sizeof *unread);
    size_t to_read = 0, listed = 0;
    for (size_t i = 0; i < hits.count && !is_newer(mine); i++) {
        Hit *h = &hits.all[i];
        char kind = letter_by_name(x, &x->files[h->file]), *text = kind == 'i' ? bloodcast_text_in(h->path, h->when) : NULL;
        if (!text && kind == 'i' && unread && to_read < 400) unread[to_read++] = strdup(h->path);
        bool fits = true;
        if (words.count) {
            // A word fits its name, the text in it, or the day it was taken, as "friday", "yesterday" or "december".
            char *time, *day, *all, spelled[80];
            struct tm then;
            localtime_r(&h->when, &then);
            strftime(spelled, sizeof spelled, "%A %e %B %Y", &then);
            bloodcast_time_words(h->when, &time, &day);
            all = bloodcast_format("%s %s %s %s", strrchr(h->path, '/') + 1, text ?: "", spelled, day);
            char *plain = malloc(strlen(all) + 8);
            if (!plain) abort();
            fold(all, plain, strlen(all) + 8);
            for (int k = 0; k < words.count; k++) fits &= strstr(plain, words.words[k]) != NULL;
            free(time), free(day), free(all), free(plain);
        }
        free(text);
        struct stat st;
        if (fits && listed < SHOTS && stat(h->path, &st) == 0) add_line(&out, h->path, kind, h->when, st.st_size), listed++;
    }
    for (size_t i = 0; i < hits.count; i++) free(hits.all[i].path);
    free(hits.all);
    if (ask->read && to_read && unread && !is_newer(mine)) bloodcast_read_texts(unread);
    else {
        for (size_t i = 0; i < to_read; i++) free(unread[i]);
        free(unread);
    }
    return out.data;
}

// --- One folder

// Only macOS has folders that pass for files.
static bool folder_is_file(const char *folder, const char *name) { (void)folder, (void)name; return false; }
#include "../folders.inc"

// --- The thread that does it

typedef struct { Ask ask; char *text; unsigned mine; } Job;

static void take(Job *j, char *text, unsigned mine) {
    free(j->text), free(j->ask.all);
    *j = (Job){ { .all = strdup(text) }, text, mine };
    char *rest = text, *part[5] = {};
    for (int i = 0; i < 5; i++) part[i] = i < 4 ? strsep(&rest, "\n") : rest;
    for (char *c = j->ask.all; *c; c++) if (*c == '\n') *c = '\t';
    snprintf(j->ask.what, sizeof j->ask.what, "%s", part[0] ?: "");
    j->ask.kind = part[1] && *part[1] != '-' ? *part[1] : 0;
    char *folders = part[2] ? strchr(part[2], '\x1F') : NULL;
    snprintf(j->ask.place, sizeof j->ask.place, "%.*s", (int)(folders ? folders - part[2] : 15), part[2] ?: "");
    j->ask.left_out = folders ?: "";
    j->ask.read = part[3] && *part[3] == '1';
    j->ask.query = part[4] ?: "";
}

// The user's documents are in the home folder too.
static const char *scope_of(const Ask *ask) { return !strcmp(ask->place, "mac") ? "mac" : "home"; }

// Goes on with what the user has typed since. Returns whether it did.
static bool catch_up(Job *j) {
    if (!is_newer(j->mine)) return false;
    pthread_mutex_lock(&lock);
    char *text = wanted;
    unsigned mine = atomic_load(&asked);
    wanted = NULL;
    pthread_mutex_unlock(&lock);
    if (!text) return false;
    take(j, text, mine);
    return true;
}

static bool wants_dates(const Ask *ask) { return !strcmp(ask->what, "files") && (!*ask->query || ask->kind == 'w'); }

static void answer(Index *x, const Job *j) {
    if (is_newer(j->mine)) return;
    // The newest come first, so it waits until all dates are known.
    if (j->ask.kind == 'w') {
        if (x->dated) look_inside(x, &j->ask, j->mine);
        return;
    }
    tell(j->mine, !strcmp(j->ask.what, "screenshots") ? find_shots(x, &j->ask, j->mine) : find_files(x, &j->ask, j->mine));
}

// Lists the folders that `files` lead to, which are links, and puts where they lead in `led`.
static Targets list_links(Index *x, const uint32_t *files, size_t count, Links *links) {
    char path[4096];
    uint32_t *asked = malloc((count + 1) * sizeof *asked);
    if (!asked) abort();
    for (size_t i = 0; i < count; i++) if (file_path(x, &x->files[files[i]], path, sizeof path)) asked[links->count] = files[i], add_link(links, path);
    follow_links(links, x->names.data + x->folders[0].name);
    Targets led = targets_of(links);
    for (size_t i = 0; i < links->count; i++) {
        if (!links->real[i]) continue;
        Entry *e = &x->files[asked[i]];
        char *name = strdup(x->names.data + e->name);
        if (!name) abort();
        uint32_t folder = add_folder(x, name, e->folder);
        x->folders[folder].real = add_name(x, links->real[i]);
        e->name = x->folders[folder].name | IS_FOLDER;
        free(name);
    }
    free(asked);
    return led;
}

static bool is_led_to(const Index *x, uint32_t folder, const Targets *led) {
    char path[4096];
    size_t n = led->count ? path_in_index(x, folder, true, path, sizeof path) : 0;
    if (n) path[n - 1] = 0;
    return n && is_target(led, path);
}

// Goes through the folders. Answers with what there is so far after a moment, and then less and less often.
static void go_through(Index *x, Job *j, bool quiet) {
    char path[4096], scope[16];
    snprintf(scope, sizeof scope, "%s", scope_of(&j->ask));
    drop_index(x);
    memcpy(x->scope, scope, sizeof scope);
    bool all = !strcmp(scope, "mac");
    add_folder(x, all ? "/" : bloodcast_home(), 0);
    uint64_t next = bloodcast_now_ns() + 120000000ull, step = 250000000ull;
    uint32_t *led_by = NULL;
    size_t leading = 0;
    Links links = {};
    Targets led = {};
    // Where the links lead is asked once everything else is listed, and never on the whole computer, which has it anyway.
    for (uint32_t at = 0; at < x->folder_count || (!all && !led.all && (led = list_links(x, led_by, leading, &links), at < x->folder_count)); at++) {
        if (catch_up(j)) {
            if (strcmp(scope_of(&j->ask), scope)) goto end;
            next = 0;
            quiet = false;
        }
        size_t len = folder_path(x, at, path, sizeof path);
        if (!len || (all && is_apart(path)) || (!x->folders[at].real && is_led_to(x, at, &led))) continue;
        int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOATIME);
        if (fd < 0) fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *dir = fd >= 0 && !(at && is_far(fd)) ? fdopendir(fd) : NULL;
        if (!dir) {
            if (fd >= 0) close(fd);
            continue;
        }
        for (struct dirent *e; (e = readdir(dir));) {
            if (is_clutter(e->d_name) || !is_name(e->d_name) || x->names.len > 1u << 30) continue;
            uint8_t type = e->d_type;
            struct stat st;
            if (type == DT_UNKNOWN && fstatat(fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0) type = S_ISDIR(st.st_mode) ? DT_DIR : S_ISREG(st.st_mode) ? DT_REG : S_ISLNK(st.st_mode) ? DT_LNK : DT_UNKNOWN;
            if (type == DT_DIR) {
                uint32_t folder = add_folder(x, e->d_name, at);
                add_file(x, x->folders[folder].name | IS_FOLDER, at);
            } else if (type == DT_REG || type == DT_LNK) {
                if (type == DT_LNK && !all && !led.all) {
                    if (!(leading & (leading + 1)) && !(led_by = realloc(led_by, 2 * (leading + 1) * sizeof *led_by))) abort();
                    led_by[leading++] = x->file_count;
                }
                add_file(x, add_name(x, e->d_name), at);
            }
        }
        closedir(dir);
        if (!quiet && bloodcast_now_ns() > next) {
            answer(x, j);
            next = bloodcast_now_ns() + step;
            step *= 2;
        }
    }
    x->whole = true;
    x->made_at = bloodcast_now_ns();
end:
    drop_links(&links);
    free(led.all), free(led_by);
}

// Asks every file when it was changed, which takes a few times as long as the names did.
static void date_files(Index *x, Job *j) {
    char path[4096];
    uint32_t folder = UINT32_MAX;
    int dir = -1;
    uint64_t next = bloodcast_now_ns() + 200000000ull, step = 400000000ull;
    // It goes on from here when the user types something meanwhile.
    for (uint32_t i = 0; i < x->file_count && !is_newer(j->mine); i++) {
        Entry *e = &x->files[i];
        if (e->changed != NOT_KNOWN) continue;
        if (e->folder != folder) {
            folder = e->folder;
            if (dir >= 0) close(dir);
            dir = folder_path(x, folder, path, sizeof path) ? open(path, O_PATH | O_DIRECTORY | O_CLOEXEC) : -1;
        }
        struct stat st;
        bool there = dir >= 0 && fstatat(dir, x->names.data + (e->name & ~IS_FOLDER), &st, AT_SYMLINK_NOFOLLOW) == 0;
        e->changed = !there || st.st_mtime <= NOT_KNOWN ? NOT_KNOWN + 1 : (int32_t)(st.st_mtime > INT32_MAX ? INT32_MAX : st.st_mtime);
        if ((i & 1023) == 0 && bloodcast_now_ns() > next) {
            answer(x, j);
            next = bloodcast_now_ns() + step;
            step *= 2;
        }
    }
    if (dir >= 0) close(dir);
    if (!is_newer(j->mine)) x->dated = true;
}

static void *search(void *unused) {
    (void)unused;
    Index x = {};
    Job j = {};
    pthread_mutex_lock(&lock);
    for (;;) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 40;
        while (!wanted) if (pthread_cond_timedwait(&came, &lock, &until) == ETIMEDOUT) break;
        if (!wanted) break;
        char *text = wanted;
        unsigned mine = atomic_load(&asked);
        wanted = NULL;
        pthread_mutex_unlock(&lock);
        take(&j, text, mine);
        bool known = x.whole && !strcmp(x.scope, scope_of(&j.ask));
        bool fresh = known && bloodcast_now_ns() - x.made_at <= FRESH_NS;
        // To read everything twice would take long.
        if (known && (fresh || j.ask.kind != 'w')) answer(&x, &j);
        if (!fresh) {
            do go_through(&x, &j, known || wants_dates(&j.ask));
            while (!x.whole);
            answer(&x, &j);
        }
        if (wants_dates(&j.ask) && !x.dated) {
            date_files(&x, &j);
            answer(&x, &j);
        }
        pthread_mutex_lock(&lock);
    }
    searching = false;
    pthread_mutex_unlock(&lock);
    drop_index(&x);
    free(j.text), free(j.ask.all);
    return NULL;
}

// Looks for files, in the background. `what` is, line by line: "files", "few" or "screenshots", what kind of file as a
// letter or "-", the place, whether to read the text in screenshots, and the query. A newer request takes the place of
// an older one, and an empty one only ends that. The outcome comes through `bloodcast_found`, more than once while the folders are gone through.
void bloodcast_look_for(const uint8_t *what, size_t len) {
    pthread_mutex_lock(&lock);
    atomic_fetch_add(&asked, 1);
    free(wanted), free(found);
    found = NULL;
    wanted = len ? bloodcast_text_of(what, len) : NULL;
    if (!len) {
        pthread_mutex_unlock(&lock);
        return;
    }
    pthread_t thread;
    if (!searching && pthread_create(&thread, NULL, search, NULL) == 0) {
        pthread_detach(thread);
        searching = true;
    }
    pthread_cond_signal(&came);
    pthread_mutex_unlock(&lock);
}

// Writes what was found, once: a line with the request, its parts separated by tabs, then for each file its path, kind,
// time and size. Returns the length, or 0 while there is nothing new. When `out` is too small it only returns the length.
uint64_t bloodcast_found(uint8_t *out, size_t cap) {
    pthread_mutex_lock(&lock);
    size_t need = found ? strlen(found) : 0;
    if (need && need <= cap) {
        memcpy(out, found, need);
        free(found);
        found = NULL;
    }
    pthread_mutex_unlock(&lock);
    return need;
}
