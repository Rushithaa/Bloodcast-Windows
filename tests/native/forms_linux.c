// The file that the user chooses, as Blood hears of it.
#include "../../native/linux/forms.c"
#include "bus.inc"

static Window *none[1];
Window **bloodcast_windows(void) { return none; }
Desktop bloodcast_desktop(void) { return DESKTOP_OTHER; }
const char *bloodcast_translated(const char *english, size_t *len) { *len = strlen(english); return english; }

static struct { enum { PICKS, CANCELS, REFUSES, KEEPS_QUIET } does; int asked; bool folder, filters; char uri[200]; } *there;

static DBusMessage *portal(DBusConnection *bus, DBusMessage *call) {
    DBusMessageIter all, list, pair, value, uris;
    const char *token = "";
    there->asked++;
    there->folder = there->filters = false;
    if (there->does == REFUSES) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
    dbus_message_iter_init(call, &all), dbus_message_iter_next(&all), dbus_message_iter_next(&all);
    for (dbus_message_iter_recurse(&all, &list); dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&list)) {
        const char *key;
        dbus_message_iter_recurse(&list, &pair);
        dbus_message_iter_get_basic(&pair, &key), dbus_message_iter_next(&pair);
        dbus_message_iter_recurse(&pair, &value);
        if (!strcmp(key, "handle_token")) dbus_message_iter_get_basic(&value, &token);
        there->folder |= !strcmp(key, "directory"), there->filters |= !strcmp(key, "filters");
    }
    char who[80], *at;
    snprintf(who, sizeof who, "%s", dbus_message_get_sender(call) + 1);
    while ((at = strchr(who, '.'))) *at = '_';
    char *path = bloodcast_format("/org/freedesktop/portal/desktop/request/%s/%s", who, token);
    dbus_connection_send(bus, answer_of(call, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID), NULL);
    if (there->does == KEEPS_QUIET) return NULL;
    // One for somebody else is told first.
    for (int i = 0; i < 2; i++) {
        DBusMessage *say = dbus_message_new_signal(i ? path : "/org/freedesktop/portal/desktop/request/1_1/other", "org.freedesktop.portal.Request", "Response");
        uint32_t how = there->does == CANCELS;
        const char *key = "uris", *uri = i ? there->uri : "file:///not/ours";
        dbus_message_iter_init_append(say, &all);
        dbus_message_iter_append_basic(&all, DBUS_TYPE_UINT32, &how);
        dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "{sv}", &list);
        dbus_message_iter_open_container(&list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
        dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&pair, DBUS_TYPE_VARIANT, "as", &value);
        dbus_message_iter_open_container(&value, DBUS_TYPE_ARRAY, "s", &uris);
        dbus_message_iter_append_basic(&uris, DBUS_TYPE_STRING, &uri);
        dbus_message_iter_close_container(&value, &uris);
        dbus_message_iter_close_container(&pair, &value);
        dbus_message_iter_close_container(&list, &pair);
        dbus_message_iter_close_container(&all, &list);
        dbus_connection_send(bus, say, NULL);
        dbus_message_unref(say);
    }
    return NULL;
}

// What Blood hears next, or "" after a while.
static const char *next(int ms) {
    static char said[500];
    uint64_t n = 0, until = bloodcast_now_ns() + (uint64_t)ms * 1000000;
    while (!(n = bloodcast_form_event((uint8_t *)said, sizeof said - 1)) && bloodcast_now_ns() < until) bloodcast_pump(20);
    said[n] = 0;
    return said;
}

int main(int count, char **words) {
    alarm(50);
    if (count != 2) return 2;
    there = shared(sizeof *there);
    pid_t child = stand_in("org.freedesktop.portal.Desktop", portal);
    strcpy(there->uri, "file:///home/me/my%20export.json");
    bloodcast_form_choose_export();
    expect("forms: a file is chosen, and its name is read", !strcmp(next(3000), "import_file\t/home/me/my export.json") && there->filters && !there->folder);
    strcpy(there->uri, "file:///home/me/secret");
    bloodcast_form_choose_folder();
    expect("forms: a folder is asked for as one", !strcmp(next(3000), "leave_out\t/home/me/secret") && there->folder && !there->filters);
    there->does = CANCELS;
    bloodcast_form_choose_folder();
    expect("forms: who changes their mind hears nothing", !*next(400) && !awaited);
    there->does = KEEPS_QUIET, there->asked = 0;
    bloodcast_form_choose_folder();
    bloodcast_pump(200);
    bloodcast_form_choose_export();
    expect("forms: while one window is open there is no second", !*next(300) && there->asked == 1);
    free(awaited), awaited = NULL;
    there->does = REFUSES;
    bloodcast_form_choose_export();
    expect("forms: without the portal a small program does it", !strcmp(next(3000), "import_file\t/tmp/from-a-program.json") && from_chooser < 0);
    char *asked = bloodcast_read_file(words[1], NULL);
    expect("forms: and is told what an export is called", asked && strstr(asked, "--file-filter=*.json"));
    free(asked);
    setenv("PATH", "/nowhere", 1);
    bloodcast_form_choose_folder();
    expect("forms: without any the user is told", !strcmp(next(3000), "no_chooser\t"));
    tell("long", "0123456789"), tell("next", "");
    uint8_t few[4];
    expect("forms: what has no room stays", bloodcast_form_event(few, sizeof few) == 15 && !strcmp(next(0), "long\t0123456789") && !strcmp(next(0), "next\t") && !*next(0));
    gone(child);
    free(told.data);
    return failed != 0;
}
