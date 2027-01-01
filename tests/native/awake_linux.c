// Keeps awake through the older /ScreenSaver object and lets go of the same one.
#include "../../native/linux/awake.c"
#include <assert.h>
#include <sys/wait.h>

static DBusConnection *client;
DBusConnection *bloodcast_bus(void) { return client; }
void bloodcast_ask(DBusConnection *on, DBusMessage *call, int timeout_ms, void (*done)(DBusMessage *, void *), void *data) {
    DBusMessage *answer = on && call ? dbus_connection_send_with_reply_and_block(on, call, timeout_ms, NULL) : NULL;
    if (call) dbus_message_unref(call);
    if (done) done(answer && dbus_message_get_type(answer) == DBUS_MESSAGE_TYPE_METHOD_RETURN ? answer : NULL, data);
    if (answer) dbus_message_unref(answer);
}

static bool heard_uninhibit, right_path;

static DBusHandlerResult asked(DBusConnection *bus, DBusMessage *m, void *data) {
    (void)data;
    const char *path = dbus_message_get_path(m);
    DBusMessage *reply = NULL;
    if (dbus_message_is_method_call(m, "org.freedesktop.ScreenSaver", "Inhibit")) {
        if (path && !strcmp(path, "/ScreenSaver")) {
            dbus_uint32_t cookie = 42;
            reply = dbus_message_new_method_return(m);
            dbus_message_append_args(reply, DBUS_TYPE_UINT32, &cookie, DBUS_TYPE_INVALID);
        } else reply = dbus_message_new_error(m, DBUS_ERROR_UNKNOWN_OBJECT, "not here");
    } else {
        if (dbus_message_is_method_call(m, "org.freedesktop.ScreenSaver", "UnInhibit") && path) {
            heard_uninhibit = true;
            right_path = !strcmp(path, "/ScreenSaver");
        }
        reply = dbus_message_new_method_return(m);
    }
    if (reply) {
        dbus_connection_send(bus, reply, NULL);
        dbus_connection_flush(bus);
        dbus_message_unref(reply);
    }
    return DBUS_HANDLER_RESULT_HANDLED;
}

static int serve(int ready_fd) {
    DBusError why = DBUS_ERROR_INIT;
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, &why);
    if (!bus) _exit(3);
    dbus_connection_set_exit_on_disconnect(bus, FALSE);
    int got = dbus_bus_request_name(bus, "org.freedesktop.ScreenSaver", DBUS_NAME_FLAG_REPLACE_EXISTING, &why);
    if (got != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER && got != DBUS_REQUEST_NAME_REPLY_ALREADY_OWNER) _exit(4);
    static const DBusObjectPathVTable both[] = {
        [0] = { .message_function = asked },
        [1] = { .message_function = asked },
    };
    if (!dbus_connection_register_object_path(bus, "/org/freedesktop/ScreenSaver", &both[0], NULL)) _exit(5);
    if (!dbus_connection_register_object_path(bus, "/ScreenSaver", &both[1], NULL)) _exit(5);
    char ok = 1;
    if (write(ready_fd, &ok, 1) != 1) _exit(6);
    close(ready_fd);
    uint64_t until = bloodcast_now_ns() + 5000000000ull;
    while (!heard_uninhibit && bloodcast_now_ns() < until) dbus_connection_read_write_dispatch(bus, 100);
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
    return heard_uninhibit && right_path ? 0 : 1;
}

int main(void) {
    int ready[2];
    assert(!pipe(ready));
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        close(ready[0]);
        _exit(serve(ready[1]));
    }
    close(ready[1]);
    char ok = 0;
    assert(read(ready[0], &ok, 1) == 1 && ok == 1);
    close(ready[0]);
    DBusError why = DBUS_ERROR_INIT;
    client = dbus_bus_get_private(DBUS_BUS_SESSION, &why);
    assert(client);
    dbus_connection_set_exit_on_disconnect(client, FALSE);
    bool kept = bloodcast_stay_awake(1);
    uint64_t let = bloodcast_stay_awake(0);
    dbus_connection_close(client);
    dbus_connection_unref(client);
    int status = 1;
    assert(waitpid(child, &status, 0) == child);
    bool good = kept && let == 1 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("%s awake: the older ScreenSaver path is released too\n", good ? "ok  " : "FAIL");
    return !good;
}
