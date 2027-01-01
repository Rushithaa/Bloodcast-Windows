// A picture that an extension has made smaller or written in another way: always a new file, never in the place of another one. Both
// systems include this.
#pragma once
#include "new_file.h"
#include "sent.h"

typedef struct {
    int fd;
    int64_t len;
    int w, h, quality;
    // The kind to write, such as `jpeg`, or "" for the one that it has. Where the copy goes, or "" to only look at it, and its name.
    const char *kind, *folder, *name;
    // The name is without its end, and is counted on until it is a new one.
    bool beside;
} Altered;

enum { ALTERED_PARTS = 10 };

// Takes the ten parts: where the picture is and the way to it, the folder of the extension, how wide and high it may be, the kind, how
// good, where the copy goes, its name, and `new` for one that goes next to it. Returns whether there is a file.
static bool altered_open(Altered *a, const char *const part[ALTERED_PARTS]) {
    *a = (Altered){ .w = atoi(part[3]), .h = atoi(part[4]), .kind = part[5], .quality = atoi(part[6]), .folder = part[7], .name = part[8], .beside = !strcmp(part[9], "new") };
    if (a->w < 0 || a->h < 0 || strchr(a->name, '/') || a->name[0] == '.' || (*a->folder && !*a->name)) return false;
    a->fd = sent_file(part[0], part[1], part[2], &a->len);
    return a->fd >= 0;
}

static const char *altered_end(const char *kind) { return !strcmp(kind, "jpeg") ? "jpg" : kind; }

// Writes the copy whole or not at all. `name` becomes what it is called. Next to the original no file is ever replaced, and in the
// folder of the extension only one of its own.
static bool altered_keep(const Altered *a, const char *kind, const void *bytes, size_t len, char name[NEW_NAME]) {
    int folder = open(a->folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (folder < 0) return false;
    char temp[48];
    new_temp(temp);
    int fd = openat(folder, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, a->beside ? 0644 : 0600);
    bool ok = fd >= 0 && new_write(fd, bytes, len);
    if (fd >= 0 && close(fd)) ok = false;
    if (ok && a->beside) ok = new_named(folder, temp, a->name, altered_end(kind), name);
    else if (ok) {
        struct stat st;
        utf8_copy(name, NEW_NAME, a->name);
        ok = (fstatat(folder, name, &st, AT_SYMLINK_NOFOLLOW) || (S_ISREG(st.st_mode) && st.st_nlink == 1)) && !renameat(folder, temp, folder, name);
    }
    unlinkat(folder, temp, 0);
    close(folder);
    return ok;
}
