// A file that is always a new one, never in the place of another: a copy next to a picture, or what an extension puts into a folder that
// the user chose. It is written under a hidden name and is there whole or not at all. Both systems include this.
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "utf8.h"

// The longest name that disks take, with its zero.
enum { NEW_NAME = 256 };

static inline void new_temp(char temp[48]) {
    static _Atomic unsigned number;
    snprintf(temp, 48, ".bloodcast-%d-%u", (int)getpid(), ++number);
}

static inline bool new_write(int fd, const void *bytes, size_t len) {
    for (size_t at = 0; at < len;) {
        ssize_t n = write(fd, (const char *)bytes + at, len - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        at += (size_t)n;
    }
    return true;
}

static inline void new_nth(char name[NEW_NAME], const char *stem, const char *end, int nth) {
    char last[NEW_NAME] = "";
    if (nth > 1) snprintf(last, sizeof last, " %d", nth);
    if (*end) snprintf(last + strlen(last), sizeof last - strlen(last), ".%s", end);
    utf8_end(last, strlen(last));
    // A name that is too long loses what stands before its ending.
    utf8_copy(name, NEW_NAME - strlen(last), stem);
    snprintf(name + strlen(name), NEW_NAME - strlen(name), "%s", last);
}

// Gives the finished file `temp` in `folder` the first name that is free: `stem.end`, `stem 2.end` and so on. `name` becomes that.
static inline bool new_named(int folder, const char *temp, const char *stem, const char *end, char name[NEW_NAME]) {
    // A link to it fails where there is a file already, which a change of its name does not.
    bool ok = false;
    for (int i = 1; !ok && i < 1000; i++) {
        new_nth(name, stem, end, i);
        ok = !linkat(folder, temp, folder, name, 0);
        if (!ok && errno != EEXIST) break;
    }
    // Some disks know no links. There the name is taken first.
    if (!ok && errno != EEXIST) for (int i = 1; !ok && i < 1000; i++) {
        new_nth(name, stem, end, i);
        int empty = openat(folder, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (empty < 0) { if (errno == EEXIST) continue; break; }
        close(empty);
        ok = !renameat(folder, temp, folder, name);
        if (!ok) unlinkat(folder, name, 0);
    }
    return ok;
}

// One that is on its way: its folder, itself, and what it is called until it is whole.
typedef struct { int folder, fd; char temp[48]; } NewFile;

// Begins one in `folder`, which it owns from now on. Returns NULL when nothing can be written there.
static inline NewFile *new_begin(int folder) {
    if (folder < 0) return NULL;
    NewFile *f = calloc(1, sizeof *f);
    if (!f) abort();
    f->folder = folder;
    new_temp(f->temp);
    f->fd = openat(folder, f->temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (f->fd >= 0) return f;
    close(folder);
    free(f);
    return NULL;
}

// Ends it. With `wanted` it gets that name or the next one that is free, which `name` becomes. With NULL nothing is left of it.
static inline bool new_end(NewFile *f, const char *wanted, char name[NEW_NAME]) {
    bool ok = !close(f->fd) && wanted;
    if (ok) {
        const char *dot = strrchr(wanted, '.');
        bool ends = dot && dot != wanted;
        char *stem = strndup(wanted, ends ? (size_t)(dot - wanted) : strlen(wanted));
        ok = stem && new_named(f->folder, f->temp, stem, ends ? dot + 1 : "", name);
        free(stem);
    }
    unlinkat(f->folder, f->temp, 0);
    close(f->folder);
    free(f);
    return ok;
}
