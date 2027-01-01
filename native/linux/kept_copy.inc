// A picture of an extension on the clipboard. Part of clipboard.c.
// What a picture is, by how it begins.
static const char *picture_kind(const uint8_t *b, size_t len) {
    if (len < 33) return NULL;
    if (!memcmp(b, "\211PNG\r\n\032\n", 8)) return PNG;
    if (!memcmp(b, "\377\330\377", 3)) return "image/jpeg";
    if (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6)) return "image/gif";
    return !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4) ? "image/webp" : NULL;
}

typedef struct { int file; int64_t stamp; uint8_t *png; size_t len; } Late;

// Unless something else was copied in between, it is offered as a PNG from now on too. That is no new copy.
static void png_came(void *data) {
    Late *l = data;
    if (ours && changes == l->stamp && l->png) {
        add_part(PNG, l->png, l->len);
        if (own()) changes--;
    }
    close(l->file);
    free(l->png);
    free(l);
}

static void *make_png(void *data) {
    Late *l = data;
    l->png = bloodcast_as_png(l->file, &l->len);
    bloodcast_on_main(png_came, l);
    return NULL;
}

// Puts a picture that an extension keeps on it: the folder that is its own, a line feed and the name in it, as `kept_picture` takes them.
// It goes as what it is, so that what moves goes on moving, and soon as a PNG for all apps that know nothing else: a large one takes seconds. Returns 0, with nothing changed, when it is none.
uint64_t bloodcast_kept_copy(const uint8_t *name, size_t len) {
    char *path = bloodcast_text_of(name, len);
    size_t size = 0, at = 0;
    int fd = kept_picture(path, &size);
    free(path);
    uint8_t *all = fd >= 0 ? malloc(size) : NULL;
    while (all && at < size) {
        ssize_t n = read(fd, all + at, size - at);
        if (n > 0) at += (size_t)n;
        else if (n < 0 && errno == EINTR) continue;
        else break;
    }
    const char *kind = all && at == size ? picture_kind(all, size) : NULL;
    bool copied = false;
    if (kind) {
        drop_parts();
        add_part(kind, all, size);
        copied = own();
    }
    Late *late = copied && strcmp(kind, PNG) ? calloc(1, sizeof *late) : NULL;
    if (late) *late = (Late){ fd, changes, NULL, 0 };
    // A thread of its own: whoever pastes it meanwhile is served by the one for work beside the loop.
    pthread_t thread;
    if (late && !pthread_create(&thread, NULL, make_png, late)) pthread_detach(thread);
    else {
        free(late);
        if (fd >= 0) close(fd);
    }
    free(all);
    return copied;
}
