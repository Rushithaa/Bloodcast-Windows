// A part of the desktop that is made up, on the session's bus and in a process of its own. What both sides know is in memory that they
// share. For the tests of native/linux, each of which starts on a bus of its own.
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

__attribute__((unused)) static void *shared(size_t size) { return mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0); }

__attribute__((unused)) static DBusMessage *answer_of(DBusMessage *call, int type, ...) {
    DBusMessage *answer = dbus_message_new_method_return(call);
    va_list all;
    va_start(all, type);
    dbus_message_append_args_valist(answer, type, all);
    va_end(all);
    return answer;
}

// Starts who is called `name`. `say` gives the answer to a call, or NULL for none, and may send what it likes before.
static pid_t stand_in(const char *name, DBusMessage *(*say)(DBusConnection *, DBusMessage *)) {
    pid_t child = fork();
    if (child) {
        DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
        for (int i = 0; bus && i < 500 && !dbus_bus_name_has_owner(bus, name, NULL); i++) usleep(10000);
        if (bus) dbus_connection_close(bus), dbus_connection_unref(bus);
        return child;
    }
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    dbus_bus_request_name(bus, name, 0, NULL);
    while (dbus_connection_read_write(bus, -1)) for (DBusMessage *m; (m = dbus_connection_pop_message(bus)); dbus_message_unref(m)) {
        if (dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL) continue;
        DBusMessage *answer = say(bus, m);
        if (answer) dbus_connection_send(bus, answer, NULL), dbus_message_unref(answer);
        dbus_connection_flush(bus);
    }
    _exit(0);
}

static void gone(pid_t child) { kill(child, SIGKILL), waitpid(child, NULL, 0); }
