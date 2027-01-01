// A picture that an extension keeps, on the way to be the background of the desktop. It gets a copy in a folder of Bloodcast: the system reads
// it again after each start, when the extension may be gone. Both systems include this.
#pragma once
#define PICTURE_LIMIT (64 << 20)
#include "kept_picture.inc"
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>

// Another space or display can still show one of these.
enum { WALLPAPERS_KEPT = 8 };
// What became of a picture on its way to the desktop, as `bloodcast_wallpaper` returns it.
enum { WALLPAPER_MISSING = 0, WALLPAPER_SET = 1, WALLPAPER_TOO_LARGE = 2, WALLPAPER_UNWRITTEN = 3, WALLPAPER_REFUSED = 4 };

// Copies the picture `name`, a folder, a line feed and what is in it, into `folder`, which it makes. `path` is where the copy lies.
static int wallpaper_copy(const char *name, const char *folder, char *path, size_t cap) {
    static const char *const ends[] = { "jpg", "jpeg", "png", "heic", "tiff", "gif", "webp" };
    const char *dot = strrchr(name, '.'), *end = NULL;
    for (size_t i = 0; dot && i < sizeof ends / sizeof *ends; i++) if (!strcasecmp(dot + 1, ends[i])) end = ends[i];
    size_t size = 0;
    int from = end ? kept_picture(name, &size) : -1;
    if (from < 0) return WALLPAPER_MISSING;
    mkdir(folder, 0700);
    int at = open(folder, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW), to = -1;
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    char file[80];
    // Its time comes first, so that the oldest is the first by its name.
    snprintf(file, sizeof file, "wallpaper-%012lld-%09ld.%s", (long long)now.tv_sec, now.tv_nsec, end);
    if (at >= 0) to = openat(at, file, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    char some[65536];
    size_t done = 0;
    bool ok = to >= 0;
    for (ssize_t n; ok && done < size && (n = read(from, some, sizeof some)) != 0;) {
        if (n < 0 && errno == EINTR) continue;
        ok = n > 0 && write(to, some, (size_t)n) == n;
        if (ok) done += (size_t)n;
    }
    ok = ok && done == size && (size_t)snprintf(path, cap, "%s/%s", folder, file) < cap;
    if (to >= 0) ok = !close(to) && ok;
    if (to >= 0 && !ok) unlinkat(at, file, 0);
    if (at >= 0) close(at);
    close(from);
    return ok ? WALLPAPER_SET : WALLPAPER_UNWRITTEN;
}

static int wallpaper_is(const struct dirent *one) { return !strncmp(one->d_name, "wallpaper-", 10); }

// Only the last ones stay.
static void wallpaper_tidy(const char *folder) {
    struct dirent **all = NULL;
    int count = scandir(folder, &all, wallpaper_is, alphasort), at = open(folder, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    for (int i = 0; i < count; i++) {
        if (at >= 0 && i < count - WALLPAPERS_KEPT) unlinkat(at, all[i]->d_name, 0);
        free(all[i]);
    }
    free(all);
    if (at >= 0) close(at);
}
