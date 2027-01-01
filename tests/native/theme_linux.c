// Which icons are taken on a desktop that names none.
#include "../../native/linux/theme.c"

static const char *dirs[2];
static Desktop on;
const char *const *bloodcast_data_dirs(void) { return dirs; }
Desktop bloodcast_desktop(void) { return on; }
char *bloodcast_x_setting(const char *key) { (void)key; return NULL; }
const char *bloodcast_setting(const char *key) { (void)key; return NULL; }
bool bloodcast_settings_known(void) { return true; }
DBusConnection *bloodcast_bus(void) { return NULL; }
const char *bloodcast_config_home(void) { return dirs[0]; }

static int is(const char *what, const char *wanted) {
    char *got = find();
    bool same = got && !strcmp(got, wanted);
    printf("%s theme: %s\n", same ? "ok  " : "FAIL", what);
    if (!same) printf("     got <%s>, wanted <%s>\n", got ?: "nothing", wanted);
    free(got);
    return !same;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    dirs[0] = argv[1];
    on = DESKTOP_KDE;
    int bad = is("KDE has Breeze before others", "breeze");
    on = DESKTOP_GNOME;
    return bad | is("GNOME has Adwaita before others", "Adwaita");
}
