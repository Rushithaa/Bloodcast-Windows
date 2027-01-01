// What each desktop is told about a picture, and what stays of it when that did not work.
#include "../../native/linux/wallpaper.c"

static int failed;
static void expect(const char *what, bool ok) { printf("%s wallpaper: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

static uint32_t wide;
bool bloodcast_picture_size(const char *path, uint32_t *w, uint32_t *h) { (void)path; *w = *h = wide; return wide; }

static char top[500], folder[600];
static char *in(const char *name) { return bloodcast_format("%s/%s", top, name); }
static void mark(const char *name, bool there) {
    char *path = in(name);
    if (there) fclose(fopen(path, "w"));
    else unlink(path);
    free(path);
}

// Sets it on `desktop`. What the tools were told is in `told` then.
static char *told;
static bool sets(const char *desktop, const char *to) {
    setenv("XDG_CURRENT_DESKTOP", desktop, 1);
    mark("told", false);
    char *name = in("\npicture.png"), *log = in("told");
    // The line feed stands between the folder and what is in it.
    memmove(strchr(name, '\n') - 1, strchr(name, '\n'), strlen(strchr(name, '\n')) + 1);
    int set = bloodcast_wallpaper((const uint8_t *)name, strlen(name), (const uint8_t *)to, strlen(to));
    free(told);
    told = bloodcast_read_file(log, NULL) ?: strdup("");
    free(name), free(log);
    return set == WALLPAPER_SET;
}

static int kept(const char *where) {
    struct dirent **all = NULL;
    int n = scandir(where, &all, wallpaper_is, alphasort);
    for (int i = 0; i < n; i++) free(all[i]);
    free(all);
    return n;
}
static bool says(const char *start, const char *path, const char *end) {
    char *whole = bloodcast_format("%s%s/wallpaper-", start, path);
    bool ok = strstr(told, whole) && strstr(told, end);
    free(whole);
    return ok;
}

int main(int count, char **words) {
    alarm(50);
    if (count != 2) return 2;
    snprintf(top, sizeof top, "%s", words[1]), snprintf(folder, sizeof folder, "%s/a folder/kept", top);
    char *dir = in("a folder"), *picture = in("picture.png"), quoted[600], uri[600];
    snprintf(quoted, sizeof quoted, "%s/a \"folder", top), snprintf(uri, sizeof uri, "%s/a%%20folder/kept", top);
    FILE *f = fopen(picture, "w");
    fputs("a picture", f), fclose(f);
    expect("GNOME gets it for light and dark, as a link", sets("ubuntu:GNOME", folder) && says("gsettings set org.gnome.desktop.background picture-uri file://", uri, ".png\n") && says("gsettings set org.gnome.desktop.background picture-uri-dark file://", uri, ".png\n"));
    expect("KDE gets its path", sets("KDE", folder) && says("plasma-apply-wallpaperimage ", folder, ".png\n"));
    expect("MATE gets its path, and Cinnamon a link", sets("MATE", folder) && says("gsettings set org.mate.background picture-filename ", folder, ".png\n") && sets("X-Cinnamon", folder) && says("gsettings set org.cinnamon.desktop.background picture-uri file://", uri, ".png\n"));
    expect("Sway gets an order with its path in quotation marks", sets("sway", folder) && says("swaymsg output * bg \"", folder, ".png\" fill\n"));
    expect("but none with a path that has one in it", !sets("sway", quoted) && !*told && !kept(quoted));
    expect("any other takes the next tool when one is not there", sets("river", folder) && says("feh --bg-fill ", folder, ".png\n"));
    for (int i = 0; i < 6; i++) sets("KDE", folder);
    expect("only the last ones stay", kept(folder) == WALLPAPERS_KEPT);
    mark("fails", true);
    expect("what the desktop does not take is not kept", !sets("KDE", folder) && *told && kept(folder) == WALLPAPERS_KEPT);
    mark("fails", false);
    wide = 200000;
    expect("nor is one too large for the memory, which the desktop never hears of", !sets("KDE", folder) && !*told && kept(folder) == WALLPAPERS_KEPT);
    wide = 0;
    mark("hangs", true);
    uint64_t from = bloodcast_now_ns();
    bool set = sets("KDE", folder);
    uint64_t took = bloodcast_now_ns() - from;
    expect("a tool that hangs is ended", !set && took > 1500000000u && took < 6000000000u);
    free(dir), free(picture), free(told);
    return failed != 0;
}
