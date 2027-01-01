// The background of the desktop. Each desktop has a tool of its own for it.
#include "host.h"
#include "../wallpaper.h"
#include "../dots.h"
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

// Runs a tool without a shell, as the path of a picture is in it. One that hangs is ended.
static bool ran(char *const argv[]) {
    pid_t child;
    int ends[2], status = -1;
    if (pipe2(ends, O_CLOEXEC)) return false;
    posix_spawn_file_actions_t does;
    posix_spawn_file_actions_init(&does);
    posix_spawn_file_actions_addopen(&does, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&does, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    // It holds this one until it ends.
    posix_spawn_file_actions_adddup2(&does, ends[1], 9);
    bool began = !posix_spawnp(&child, argv[0], &does, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&does);
    close(ends[1]);
    if (began && poll(&(struct pollfd){ ends[0], POLLIN, 0 }, 1, 2000) <= 0) kill(child, SIGKILL);
    close(ends[0]);
    return began && waitpid(child, &status, 0) == child && status == 0;
}

static bool set_by(const char *schema, const char *key, const char *value) { return ran((char *[]){ "gsettings", "set", (char *)schema, (char *)key, (char *)value, NULL }); }

static bool show(const char *path) {
    const char *desktop = getenv("XDG_CURRENT_DESKTOP") ?: "";
    char uri[PATH_MAX * 3 + 8] = "file://", *to = uri + 7;
    for (const unsigned char *c = (const unsigned char *)path; *c && to < uri + sizeof uri - 4; c++) {
        if (strchr("/-._~", *c) || (*c >= '0' && *c <= '9') || ((*c | 32) >= 'a' && (*c | 32) <= 'z')) *to++ = (char)*c; else to += sprintf(to, "%%%02X", *c);
    }
    *to = 0;
    if (strcasestr(desktop, "kde")) return ran((char *[]){ "plasma-apply-wallpaperimage", (char *)path, NULL });
    if (strcasestr(desktop, "cinnamon")) return set_by("org.cinnamon.desktop.background", "picture-uri", uri);
    if (strcasestr(desktop, "mate")) return set_by("org.mate.background", "picture-filename", path);
    if (strcasestr(desktop, "sway")) {
        // Sway reads quotation marks, and the path is one of ours: a home with one in it is left alone.
        char how[PATH_MAX + 40];
        if (strpbrk(path, "\"\\\n")) return false;
        snprintf(how, sizeof how, "output * bg \"%s\" fill", path);
        return ran((char *[]){ "swaymsg", how, NULL });
    }
    if (strcasestr(desktop, "gnome") || strcasestr(desktop, "unity") || strcasestr(desktop, "budgie") || strcasestr(desktop, "pantheon")) {
        // It has one for each light.
        bool light = set_by("org.gnome.desktop.background", "picture-uri", uri);
        set_by("org.gnome.desktop.background", "picture-uri-dark", uri);
        return light;
    }
    // The others are set by what draws the background there.
    return ran((char *[]){ "swww", "img", (char *)path, NULL }) || ran((char *[]){ "feh", "--bg-fill", (char *)path, NULL });
}

uint64_t bloodcast_wallpaper(const uint8_t *name, size_t len, const uint8_t *folder, size_t folder_len) {
    char path[PATH_MAX], *from = bloodcast_text_of(name, len), *to = bloodcast_text_of(folder, folder_len);
    int copied = from && to ? wallpaper_copy(from, to, path, sizeof path) : WALLPAPER_MISSING;
    if (copied != WALLPAPER_SET) { free(from), free(to); return copied; }
    // The desktop unpacks it after each start. Of some kinds nothing here knows the size.
    uint32_t wide = 0, high = 0;
    if (bloodcast_picture_size(path, &wide, &high) && !dots_fit(wide, high, 8)) {
        unlink(path), free(from), free(to);
        return WALLPAPER_TOO_LARGE;
    }
    bool set = show(path);
    if (set) wallpaper_tidy(to); else unlink(path);
    free(from), free(to);
    return set ? WALLPAPER_SET : WALLPAPER_REFUSED;
}
