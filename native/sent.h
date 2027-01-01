// Files that an extension sends: one as the whole body, or some in a form (RFC 7578). Blood says in which folder each may be, and
// here it is opened, one folder after another and never through a link, and read bit by bit while it is on its way. Both systems
// include it.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MOST_PIECES = 41, MOST_SENT = 100 << 20 };

// Some bytes, or a file.
typedef struct {
    char *bytes;
    int fd;
    int64_t len;
} Piece;

typedef struct {
    Piece piece[MOST_PIECES];
    int count, at;
    int64_t len, done;
    char type[100];
} Sent;

static void sent_close(Sent *s) {
    if (!s) return;
    for (int i = 0; i < s->count; i++) {
        free(s->piece[i].bytes);
        if (s->piece[i].fd >= 0) close(s->piece[i].fd);
    }
    free(s);
}

static void sent_rewind(Sent *s) { s->at = 0, s->done = 0; }

// Whether the open file `st` is one of those in `secrets`, by whatever name it was found.
static bool sent_secret(const struct stat *st, const char *secrets) {
    DIR *all = opendir(secrets);
    if (!all) return errno != ENOENT;
    bool is = false;
    struct stat other;
    for (struct dirent *one; !is && (one = readdir(all));)
        is = !fstatat(dirfd(all), one->d_name, &other, AT_SYMLINK_NOFOLLOW) && other.st_dev == st->st_dev && other.st_ino == st->st_ino;
    closedir(all);
    return is;
}

// Whether the folder open as `fd` is `st` or lies below it. When nobody can tell, it does.
static bool sent_below(int fd, const struct stat *st) {
    char up[600] = ".";
    struct stat now, last;
    for (size_t n = 1; n < sizeof up - 3; n += 3) {
        if (fstatat(fd, up, &now, 0) || (now.st_dev == st->st_dev && now.st_ino == st->st_ino)) return true;
        // Above the top is the top.
        if (n > 1 && now.st_dev == last.st_dev && now.st_ino == last.st_ino) return false;
        last = now;
        strcpy(up + n, "/..");
    }
    return true;
}

// Opens the file `path` below `root`, or returns -1. Only the user chose where `root` leads. What is below it can be made by the
// extension, or by another program that wants one of our files sent. `own` is the folder of the extension, in `extensions` of
// Bloodcast's: of all that is in there only its own `kept` is sent. Nor is the whole home folder one that can be needed.
static int sent_file(const char *root, const char *path, const char *own, int64_t *len) {
    if (*root != '/' || !*path || *path == '/' || *own != '/') return -1;
    char ours[4096], secrets[4096];
    // The name of its folder may be a link, so ".." behind it could lead elsewhere.
    int n = snprintf(ours, sizeof ours, "%s", own);
    for (int up = 0; up < 2; up++) { char *cut = n < (int)sizeof ours ? strrchr(ours, '/') : NULL; if (!cut || cut == ours) return -1; *cut = 0; }
    struct stat all, st, top;
    if (snprintf(secrets, sizeof secrets, "%s/secrets", ours) >= (int)sizeof secrets || stat(ours, &all)) return -1;
    bool kept = !strcmp(root, own) && !strncmp(path, "kept/", 5);
    const char *home = getenv("HOME");
    int fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC), at = strchr(path, '/') && home ? open(home, O_RDONLY | O_DIRECTORY | O_CLOEXEC) : -1;
    if (fd >= 0 && ((!kept && sent_below(fd, &all)) || fstat(fd, &top) || (at >= 0 && sent_below(at, &top)))) close(fd), fd = -1;
    if (at >= 0) close(at);
    char *copy = strdup(path), *rest = copy;
    if (!copy) abort();
    for (char *name; fd >= 0 && (name = strsep(&rest, "/"));) {
        // Without O_NONBLOCK it would wait for whoever writes to a pipe.
        int next = !*name || !strcmp(name, ".") || !strcmp(name, "..") ? -1 : openat(fd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | (rest ? O_DIRECTORY : 0));
        close(fd);
        fd = next;
        if (fd >= 0 && (fstat(fd, &st) || (st.st_dev == all.st_dev && st.st_ino == all.st_ino))) close(fd), fd = -1;
    }
    free(copy);
    if (fd >= 0 && (!S_ISREG(st.st_mode) || st.st_size > MOST_SENT || sent_secret(&st, secrets))) close(fd), fd = -1;
    if (fd >= 0) *len = st.st_size;
    return fd;
}

static const char *sent_type(const char *name) {
    static const char *const types[][2] = {
        { "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" }, { "webp", "image/webp" }, { "heic", "image/heic" },
        { "avif", "image/avif" }, { "tiff", "image/tiff" }, { "svg", "image/svg+xml" }, { "pdf", "application/pdf" }, { "txt", "text/plain" }, { "md", "text/markdown" },
        { "csv", "text/csv" }, { "html", "text/html" }, { "json", "application/json" }, { "zip", "application/zip" }, { "mp3", "audio/mpeg" }, { "m4a", "audio/mp4" },
        { "wav", "audio/wav" }, { "ogg", "audio/ogg" }, { "mp4", "video/mp4" }, { "mov", "video/quicktime" }, { "webm", "video/webm" },
    };
    const char *dot = strrchr(name, '.');
    for (size_t i = 0; dot && i < sizeof types / sizeof *types; i++) if (!strcasecmp(dot + 1, types[i][0])) return types[i][1];
    return "application/octet-stream";
}

static void sent_add(Sent *s, char *bytes, int fd, int64_t len) {
    s->piece[s->count++] = (Piece){ bytes, fd, len };
    s->len += len;
}

// Text that ends up between quotes in the head of a part, as browsers write it.
static void sent_quoted(FILE *out, const char *text) {
    for (; *text; text++) {
        if (*text == '"') fputs("%22", out);
        else if (*text == '\r') fputs("%0D", out);
        else if (*text == '\n') fputs("%0A", out);
        else fputc(*text, out);
    }
}

// What stands before a part of a form, or after the last one.
static void sent_head(Sent *s, const char *edge, bool first, const char *name, const char *text, const char *file) {
    char *bytes = NULL;
    size_t len = 0;
    FILE *out = open_memstream(&bytes, &len);
    if (!out) abort();
    if (!first) fputs("\r\n", out);
    fprintf(out, "--%s%s\r\n", edge, name ? "" : "--");
    if (name) {
        fputs("Content-Disposition: form-data; name=\"", out);
        sent_quoted(out, name);
        if (file) {
            fputs("\"; filename=\"", out);
            sent_quoted(out, file);
            fprintf(out, "\"\r\nContent-Type: %s\r\n\r\n", sent_type(file));
        } else fprintf(out, "\"\r\n\r\n%s", text);
    }
    if (fclose(out)) abort();
    sent_add(s, bytes, -1, (int64_t)len);
}

// Gets ready what `parts` say, `count` of them, four for each piece: its name in the form, its text, and for a file the folder that
// it is in and its path from there. One without a name is the whole body. `own` is the folder of the extension.
// Returns NULL when one of the files can't be sent or all of it is too much.
static Sent *sent_open(char *const *parts, size_t count, const char *own) {
    if (!count || count % 4 || count / 4 > (MOST_PIECES - 1) / 2) return NULL;
    Sent *s = calloc(1, sizeof *s);
    if (!s) abort();
    uint8_t some[16];
    char edge[sizeof some * 2 + 1] = "";
    int from = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    bool ok = from >= 0 && read(from, some, sizeof some) == sizeof some, form = *parts[0];
    if (from >= 0) close(from);
    for (size_t i = 0; i < sizeof some; i++) snprintf(edge + 2 * i, 3, "%02x", some[i]);
    for (size_t i = 0; ok && i < count; i += 4) {
        const char *name = parts[i], *root = parts[i + 2], *path = parts[i + 3], *slash = strrchr(path, '/');
        // Only a form has more than one part.
        ok = form ? *name != 0 : count == 4 && *root;
        if (!ok) break;
        if (form) sent_head(s, edge, !i, name, parts[i + 1], *root ? slash ? slash + 1 : path : NULL);
        else snprintf(s->type, sizeof s->type, "%s", sent_type(path));
        if (!*root) continue;
        int64_t len = 0;
        int fd = sent_file(root, path, own, &len);
        ok = fd >= 0;
        if (ok) sent_add(s, NULL, fd, len);
    }
    if (ok && form) {
        sent_head(s, edge, false, NULL, NULL, NULL);
        snprintf(s->type, sizeof s->type, "multipart/form-data; boundary=%s", edge);
    }
    if (ok && s->len <= MOST_SENT) return s;
    sent_close(s);
    return NULL;
}

// Reads on: how many bytes there were, 0 at the end, or -1 when a file is shorter by now than it was.
static ssize_t sent_read(Sent *s, void *out, size_t cap) {
    while (s->at < s->count && s->done == s->piece[s->at].len) s->at++, s->done = 0;
    if (s->at == s->count) return 0;
    Piece *p = s->piece + s->at;
    int64_t left = p->len - s->done;
    size_t want = left < (int64_t)cap ? (size_t)left : cap;
    ssize_t n = (ssize_t)want;
    if (p->fd < 0) memcpy(out, p->bytes + s->done, want);
    else while ((n = pread(p->fd, out, want, s->done)) < 0 && errno == EINTR) {}
    if (n <= 0) return -1;
    s->done += n;
    return n;
}
