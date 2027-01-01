// GNOME's own window says that it is active at all times, and here it says so first.
#include "../../native/linux/front.c"
#include <signal.h>
#include <sys/wait.h>

static DBusConnection *own;
DBusConnection *bloodcast_bus(void) { return own; }
const char *bloodcast_app_of(const char *name) { return name; }
const char *bloodcast_reader_name(void) { return NULL; }

static void add_child(DBusMessageIter *list, const char *who, const char *path) {
    DBusMessageIter one;
    dbus_message_iter_open_container(list, DBUS_TYPE_STRUCT, NULL, &one);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &who);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_OBJECT_PATH, &path);
    dbus_message_iter_close_container(list, &one);
}

// An app with one window. The one that is GNOME also knows which apps there are.
static void serve(const char *name, const char *const *names, useconds_t wait) {
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    for (; *names; names++) dbus_bus_request_name(bus, *names, 0, NULL);
    const char *us = dbus_bus_get_unique_name(bus), *address = getenv("DBUS_SESSION_BUS_ADDRESS");
    while (dbus_connection_read_write(bus, -1)) for (DBusMessage *m; (m = dbus_connection_pop_message(bus)); dbus_message_unref(m)) {
        if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL) continue;
        DBusMessage *answer = dbus_message_new_method_return(m);
        DBusMessageIter all, inside;
        dbus_message_iter_init_append(answer, &all);
        if (dbus_message_has_member(m, "GetAddress")) dbus_message_iter_append_basic(&all, DBUS_TYPE_STRING, &address);
        else if (dbus_message_has_member(m, "GetChildren")) {
            dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "(so)", &inside);
            if (dbus_message_has_destination(m, "org.a11y.atspi.Registry")) add_child(&inside, us, "/apps/gnome"), add_child(&inside, "org.example.Editor", "/apps/editor");
            else add_child(&inside, us, "/window");
            dbus_message_iter_close_container(&all, &inside);
        } else if (dbus_message_has_member(m, "GetState")) {
            usleep(wait);
            const dbus_uint32_t bits[2] = { 1u << ACTIVE, 0 }, *at = bits;
            dbus_message_append_args(answer, DBUS_TYPE_ARRAY, DBUS_TYPE_UINT32, &at, 2, DBUS_TYPE_INVALID);
        } else {
            dbus_message_iter_open_container(&all, DBUS_TYPE_VARIANT, "s", &inside);
            dbus_message_iter_append_basic(&inside, DBUS_TYPE_STRING, &name);
            dbus_message_iter_close_container(&all, &inside);
        }
        dbus_connection_send(bus, answer, NULL);
        dbus_message_unref(answer);
    }
    _exit(0);
}

int main(void) {
    static const char *const shells[] = { "org.a11y.Bus", "org.a11y.atspi.Registry", "org.gnome.Shell", NULL }, *const editors[] = { "org.example.Editor", NULL };
    pid_t gnome = fork();
    if (!gnome) serve("gnome-shell", shells, 0);
    pid_t editor = fork();
    if (!editor) serve("editor", editors, 20000);
    own = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    for (int i = 0; i < 200 && !(dbus_bus_name_has_owner(own, shells[2], NULL) && dbus_bus_name_has_owner(own, editors[0], NULL)); i++) usleep(10000);
    char *name = ask();
    bool ok = name && !strcmp(name, "editor");
    printf("%s front: GNOME itself is not the app in front\n", ok ? "ok  " : "FAIL");
    if (!ok) printf("     got <%s>\n", name ?: "nothing");
    free(name);
    kill(gnome, SIGKILL), kill(editor, SIGKILL);
    while (wait(NULL) > 0) {}
    return !ok;
}
