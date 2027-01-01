// Checks what is told of a process that an update has replaced, on Linux. It starts one of its own, and ends no other.
#include "../../native/linux/front.c"
#include <arpa/inet.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>

uint64_t bloodcast_processes(uint8_t *out, size_t cap);
uint64_t bloodcast_stop_process(int64_t pid, uint64_t force, const uint8_t *path, size_t len);
bool bloodcast_close_windows_of(int64_t pid) { (void)pid; return false; }

// The bus says that it is this one.
static pid_t started;
DBusMessage *dbus_connection_send_with_reply_and_block(DBusConnection *bus, DBusMessage *call, int ms, DBusError *error) {
    (void)bus, (void)ms, (void)error;
    dbus_message_set_serial(call, 1);
    DBusMessage *answer = dbus_message_new_method_return(call);
    dbus_uint32_t pid = (dbus_uint32_t)started;
    dbus_message_append_args(answer, DBUS_TYPE_UINT32, &pid, DBUS_TYPE_INVALID);
    return answer;
}

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    // A program that waits at a port, and is replaced while it runs.
    struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t size = sizeof at;
    const int door = socket(AF_INET, SOCK_STREAM, 0);
    if (bind(door, (struct sockaddr *)&at, size) || listen(door, 1) || getsockname(door, (struct sockaddr *)&at, &size)) return 2;
    if (posix_spawn(&started, argv[1], NULL, NULL, (char *[]){ argv[1], "60", NULL }, environ)) return 2;
    close(door);
    unlink(argv[1]);

    static uint8_t out[1 << 20];
    const uint64_t n = bloodcast_processes(out, sizeof out - 1);
    out[n] = 0;
    char *row = bloodcast_format("\t%s\t%d\n", argv[1], ntohs(at.sin_port)), *number = bloodcast_format("%d\t%d\t", started, getpid());
    const char *line = strstr((char *)out, number);
    expect("it is listed with its file and its port", line && strstr(line, row) && strstr(line, row) < strchr(line, '\n'));
    char *name = program_of(NULL, ":1.1");
    expect("the app in front is known by the name of its program", name && !strcmp(name, strrchr(argv[1], '/') + 1));
    expect("it is not ended for another file", bloodcast_stop_process(started, 0, (const uint8_t *)"/bin/other", 10) == 0);
    expect("but for its own", bloodcast_stop_process(started, 0, (const uint8_t *)argv[1], strlen(argv[1])) == 1);
    int how = 0;
    expect("and is gone", waitpid(started, &how, 0) == started && WIFSIGNALED(how) && bloodcast_stop_process(started, 0, (const uint8_t *)argv[1], strlen(argv[1])) == 0);
    free(row), free(number), free(name);
    return failed != 0;
}
