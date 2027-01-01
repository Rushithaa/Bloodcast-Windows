// The files that the portal is handed for another app.
#include "../../native/linux/transfer.c"
#include <sys/stat.h>
#include "bus.inc"

static struct { int calls, files, most, sizes, refuse_from; } *there;

static DBusMessage *portal(DBusConnection *bus, DBusMessage *call) {
    (void)bus;
    const char *key = "the key";
    if (dbus_message_is_method_call(call, "org.freedesktop.portal.FileTransfer", "StartTransfer")) return answer_of(call, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID);
    if (++there->calls == there->refuse_from) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
    DBusMessageIter all, files;
    dbus_message_iter_init(call, &all);
    dbus_message_iter_get_basic(&all, &key), dbus_message_iter_next(&all);
    if (strcmp(key, "the key")) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "another key");
    int n = 0;
    for (dbus_message_iter_recurse(&all, &files); dbus_message_iter_get_arg_type(&files) == DBUS_TYPE_UNIX_FD; dbus_message_iter_next(&files), n++) {
        int fd;
        struct stat about;
        dbus_message_iter_get_basic(&files, &fd);
        if (!fstat(fd, &about)) there->sizes += (int)about.st_size;
        close(fd);
    }
    there->files += n;
    if (n > there->most) there->most = n;
    return dbus_message_new_method_return(call);
}

static int open_files(void) {
    int n = 0;
    for (int fd = 0; fd < 256; fd++) n += fcntl(fd, F_GETFD) >= 0;
    return n;
}

int main(void) {
    alarm(50);
    there = shared(sizeof *there);
    expect("transfer: without the portal nothing is handed over", !bloodcast_can_transfer() && !bloodcast_transfer("/etc/passwd"));
    pid_t child = stand_in(PORTAL, portal);
    char folder[] = "/tmp/bloodcast-transfer-XXXXXX", paths[4096] = "", one[100];
    if (!mkdtemp(folder)) return 1;
    for (int i = 0; i < 37; i++) {
        snprintf(one, sizeof one, "%s/file %d", folder, i);
        FILE *f = fopen(one, "w");
        fputs("abc", f), fclose(f);
        if (i) strcat(paths, "\n");
        strcat(paths, one);
    }
    int before = open_files();
    char *key = bloodcast_transfer(paths);
    expect("transfer: all files arrive, in parts that the bus takes", key && !strcmp(key, "the key") && there->files == 37 && there->sizes == 37 * 3 && there->most == MOST && there->calls == 3);
    free(key);
    snprintf(one, sizeof one, "%s/file 0\n%s/gone", folder, folder);
    there->calls = 0;
    expect("transfer: one that is gone ends it", !bloodcast_transfer(one) && !there->calls);
    there->refuse_from = 2;
    expect("transfer: and so does a part that is refused", !bloodcast_transfer(paths) && there->calls == 2);
    expect("transfer: nothing stays open", open_files() == before);
    for (int i = 0; i < 37; i++) snprintf(one, sizeof one, "%s/file %d", folder, i), unlink(one);
    rmdir(folder);
    gone(child);
    return failed != 0;
}
