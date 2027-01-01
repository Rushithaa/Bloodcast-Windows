// What the settings window needs besides drawing, which `settings_view.blood` does: moving it, shortcuts typed into it,
// and choosing a file. What the user did there comes to Blood the way it does on a Mac.
#include "desktop.h"
#include "settings.h"
#include "window.h"
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

// --- What the user did, one line for each: a key and a tab before what belongs to it

static Text told;

static void tell(const char *key, const char *value) {
    bloodcast_add(&told, key);
    bloodcast_add(&told, "\t");
    bloodcast_add(&told, value);
    bloodcast_add(&told, "\n");
    bloodcast_wake_loop();
}

// The next thing, or 0 when there is none.
uint64_t bloodcast_form_event(uint8_t *out, size_t cap) {
    char *end = told.len ? memchr(told.data, '\n', told.len) : NULL;
    if (!end) return 0;
    size_t n = (size_t)(end - told.data);
    if (n > cap) return n;
    memcpy(out, told.data, n);
    memmove(told.data, end + 1, told.len -= n + 1);
    return n;
}

// --- Recording a shortcut

static bool recording;

// While a shortcut is recorded, keys are for that alone.
void bloodcast_form_record(uint64_t on) { recording = on; }

bool bloodcast_recorded(uint32_t mods, int32_t key) {
    if (!recording) return false;
    if (key == KEY_ESCAPE && !mods) tell("stop", "");
    // Tab goes on to the alias.
    else if (key == KEY_TAB && !(mods & ~(uint32_t)MOD_SHIFT)) tell("to_alias", "");
    else if ((key == KEY_BACKSPACE || key == KEY_DELETE) && !mods) tell("clear_keys", "");
    else if (key) {
        // Super stands where the Mac has Cmd, and Ctrl is Ctrl.
        uint32_t as = (mods & MOD_SUPER ? 1 : 0) | (mods & MOD_SHIFT ? 2 : 0) | (mods & MOD_ALT ? 4 : 0) | (mods & MOD_CTRL ? 8 : 0);
        char *text = bloodcast_format("%u %d", as, key);
        tell("chord", text);
        free(text);
    }
    return true;
}

void bloodcast_record_ends(void) { if (recording) tell("lost", ""); }

// --- Moving the window

static uint64_t pressed;
void bloodcast_pressed_in(Window *w) { pressed = w->handle; }

// Moves the window that was just pressed along with the pointer, until it is let go.
void bloodcast_drag_window(void) {
    for (Window **w = bloodcast_windows(); *w; w++) if ((*w)->handle == pressed && (*w)->with) (*w)->with->drag(*w);
}

// Where the middle of the settings window is, and its top, counted from the bottom as Blood does. Wayland tells nobody.
static const Window *form_window(void) {
    for (Window **w = bloodcast_windows(); *w; w++) if (((*w)->kind & WINDOW_KIND_MASK) != WINDOW_PANEL && (*w)->with && (*w)->with != &bloodcast_wayland) return *w;
    return NULL;
}
uint64_t bloodcast_form_busy(void) { return 0; }
float bloodcast_form_middle(void) { const Window *w = form_window(); return w ? w->x + w->w_pt / 2 : -1e6f; }
float bloodcast_form_top(void) { const Window *w = form_window(); return w ? -w->y : -1e6f; }

// Whether the desktop can put the settings window away among the others. It does so `now`.
uint64_t bloodcast_fold_window(uint64_t now) {
    for (Window **w = bloodcast_windows(); *w; w++) if (((*w)->kind & WINDOW_KIND_MASK) != WINDOW_PANEL && (*w)->with) return (*w)->with->fold(*w, now);
    return 0;
}

// --- Choosing a file. The desktop's own window for it comes from the portal, or else from a small program.

// The address that the portal answers from.
static char *awaited;
static pid_t chooser;
static int from_chooser = -1;
static Text chosen;
// Whether a folder is asked for, and not a file to import.
static bool for_folder;

static void take_file(const char *uri_or_path) {
    char *path = bloodcast_path_of(uri_or_path, strlen(uri_or_path));
    if (path || *uri_or_path == '/') tell(for_folder ? "leave_out" : "import_file", path ? path : uri_or_path);
    free(path);
}

static void chooser_said(void *unused) {
    (void)unused;
    char some[4096];
    ssize_t n;
    do n = read(from_chooser, some, sizeof some); while (n < 0 && errno == EINTR);
    if (n > 0) {
        bloodcast_add_bytes(&chosen, some, (size_t)n);
        return;
    }
    bloodcast_unwatch(from_chooser);
    close(from_chooser);
    from_chooser = -1;
    while (waitpid(chooser, NULL, 0) < 0 && errno == EINTR) {}
    if (chosen.data) {
        chosen.data[strcspn(chosen.data, "\n")] = 0;
        take_file(chosen.data);
    }
    free(chosen.data);
    chosen = (Text){};
}

static bool ask_program(char *const *argv) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC)) return false;
    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, ends[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    bool ok = posix_spawnp(&chooser, argv[0], &files, NULL, argv, environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    close(ends[1]);
    if (!ok) return close(ends[0]), false;
    from_chooser = ends[0];
    bloodcast_watch(from_chooser, chooser_said, NULL);
    return true;
}

// What an export can be called.
#define EXPORTS "*.json *.rayconfig *.tinycast"

static void without_portal(void) {
    char *title = for_folder ? W("Add Folder") : W("Import from a File"), *over = bloodcast_format("--title=%s", title);
    char *const zenity[] = { "zenity", "--file-selection", over, for_folder ? "--directory" : "--file-filter=" EXPORTS, NULL };
    char *const kdialog[] = { "kdialog", "--title", title, for_folder ? "--getexistingdirectory" : "--getopenfilename", (char *)bloodcast_home(), for_folder ? NULL : EXPORTS, NULL };
    bool kde = bloodcast_desktop() == DESKTOP_KDE;
    if (from_chooser < 0 && !ask_program(kde ? kdialog : zenity) && !ask_program(kde ? zenity : kdialog)) tell("no_chooser", "");
    free(title), free(over);
}

static DBusHandlerResult portal_said(DBusConnection *bus, DBusMessage *m, void *unused) {
    (void)bus, (void)unused;
    const char *path = dbus_message_get_path(m), *uri = NULL;
    if (!awaited || !path || !dbus_message_is_signal(m, "org.freedesktop.portal.Request", "Response") || strcmp(path, awaited)) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    free(awaited);
    awaited = NULL;
    DBusMessageIter all, results;
    uint32_t said = 2;
    dbus_message_iter_init(m, &all);
    dbus_message_iter_get_basic(&all, &said);
    dbus_message_iter_next(&all);
    if (said == 0) for (dbus_message_iter_recurse(&all, &results); dbus_message_iter_get_arg_type(&results) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&results)) {
        DBusMessageIter pair, value, list;
        const char *key;
        dbus_message_iter_recurse(&results, &pair);
        dbus_message_iter_get_basic(&pair, &key);
        dbus_message_iter_next(&pair);
        dbus_message_iter_recurse(&pair, &value);
        if (strcmp(key, "uris") || dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_ARRAY) continue;
        dbus_message_iter_recurse(&value, &list);
        if (dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING) dbus_message_iter_get_basic(&list, &uri);
    }
    if (uri) take_file(uri);
    return DBUS_HANDLER_RESULT_HANDLED;
}

static void portal_answered(DBusMessage *answer, void *unused) {
    (void)unused;
    if (answer || !awaited) return;
    free(awaited);
    awaited = NULL;
    without_portal();
}

static void add_option(DBusMessageIter *list, const char *key, const char *signature, void (*fill)(DBusMessageIter *, const char *), const char *text) {
    DBusMessageIter pair, value;
    dbus_message_iter_open_container(list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
    dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&pair, DBUS_TYPE_VARIANT, signature, &value);
    fill(&value, text);
    dbus_message_iter_close_container(&pair, &value);
    dbus_message_iter_close_container(list, &pair);
}

static void fill_text(DBusMessageIter *value, const char *text) { dbus_message_iter_append_basic(value, DBUS_TYPE_STRING, &text); }

// One filter: its name, and the patterns that belong to it, which are the same.
static void fill_filters(DBusMessageIter *value, const char *all) {
    DBusMessageIter filters, filter, patterns, one;
    uint32_t glob = 0;
    dbus_message_iter_open_container(value, DBUS_TYPE_ARRAY, "(sa(us))", &filters);
    dbus_message_iter_open_container(&filters, DBUS_TYPE_STRUCT, NULL, &filter);
    dbus_message_iter_append_basic(&filter, DBUS_TYPE_STRING, &all);
    dbus_message_iter_open_container(&filter, DBUS_TYPE_ARRAY, "(us)", &patterns);
    char *some = strdup(all), *rest = some;
    for (const char *pattern; (pattern = strsep(&rest, " "));) {
        dbus_message_iter_open_container(&patterns, DBUS_TYPE_STRUCT, NULL, &one);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_UINT32, &glob);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &pattern);
        dbus_message_iter_close_container(&patterns, &one);
    }
    free(some);
    dbus_message_iter_close_container(&filter, &patterns);
    dbus_message_iter_close_container(&filters, &filter);
    dbus_message_iter_close_container(value, &filters);
}

static void fill_yes(DBusMessageIter *value, const char *unused) {
    (void)unused;
    dbus_bool_t yes = TRUE;
    dbus_message_iter_append_basic(value, DBUS_TYPE_BOOLEAN, &yes);
}

static void choose(bool folder) {
    DBusConnection *bus = bloodcast_bus();
    if (awaited || from_chooser >= 0) return;
    for_folder = folder;
    if (!bus) return without_portal();
    static bool listens;
    if (!listens) {
        listens = true;
        dbus_bus_add_match(bus, "type='signal',interface='org.freedesktop.portal.Request',member='Response'", NULL);
        dbus_connection_add_filter(bus, portal_said, NULL, NULL);
    }
    static unsigned last;
    char *name = bloodcast_format("bloodcast_file%u", ++last), *us = strdup(dbus_bus_get_unique_name(bus) + 1);
    for (char *c = us; *c; c++) if (*c == '.') *c = '_';
    awaited = bloodcast_format("/org/freedesktop/portal/desktop/request/%s/%s", us, name);
    // On X11 the portal puts its window over ours.
    char *parent = NULL;
    for (Window **w = bloodcast_windows(); *w; w++) if ((*w)->focused && (*w)->on.window) parent = bloodcast_format("x11:%x", (unsigned)(*w)->on.window);
    char *title = folder ? W("Add Folder") : W("Import from a File");
    const char *over = parent ?: "";
    DBusMessage *call = dbus_message_new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.FileChooser", "OpenFile");
    DBusMessageIter all, list;
    dbus_message_iter_init_append(call, &all);
    dbus_message_iter_append_basic(&all, DBUS_TYPE_STRING, &over);
    dbus_message_iter_append_basic(&all, DBUS_TYPE_STRING, &title);
    dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "{sv}", &list);
    add_option(&list, "handle_token", "s", fill_text, name);
    if (folder) add_option(&list, "directory", "b", fill_yes, NULL);
    else add_option(&list, "filters", "a(sa(us))", fill_filters, EXPORTS);
    dbus_message_iter_close_container(&all, &list);
    bloodcast_ask(bus, call, 10000, portal_answered, NULL);
    free(name), free(us), free(parent), free(title);
}

// Has the user choose the file to import. It comes as "import_file".
void bloodcast_form_choose_export(void) { choose(false); }
// The window that Bloodcast draws asks for the passphrase of one itself.
void bloodcast_form_ask_words(const uint8_t *name, size_t len, uint64_t wrong) { (void)name, (void)len, (void)wrong; }
// Only macOS can unpack a backup made of files. This tells `read_backup` so.
uint64_t bloodcast_backup_files(const uint8_t *file, size_t len, uint8_t *out, size_t cap) {
    (void)file, (void)len;
    const char told[] = "elsewhere";
    if (cap < sizeof told) return 0;
    memcpy(out, told, sizeof told - 1);
    return sizeof told - 1;
}
// The same for a folder whose files are never shown, as "leave_out".
void bloodcast_form_choose_folder(void) { choose(true); }
