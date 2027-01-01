// What KDE's window manager is told and what it answers, also when that comes too late. It is made up, and runs no scripts: it knows
// them by what stands in them.
#include "../../native/linux/windows_kwin.c"
#include <signal.h>
#include <sys/wait.h>
#include "../../native/charset.h"

static char listed[4096];

// Answers what a script says. Of the one called `slow` it does so after the other side gave up.
static void serve(void) {
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, NULL);
    dbus_bus_request_name(bus, KWIN, 0, NULL);
    char script[8192] = "", box[100] = "10\t20\t800\t600";
    dbus_int32_t id = 0;
    while (dbus_connection_read_write(bus, -1)) for (DBusMessage *m; (m = dbus_connection_pop_message(bus)); dbus_message_unref(m)) {
        const char *path, *at;
        if (dbus_message_is_method_call(m, "org.kde.kwin.Scripting", "loadScript") && dbus_message_get_args(m, NULL, DBUS_TYPE_STRING, &path, DBUS_TYPE_INVALID)) {
            size_t n = 0;
            char *text = bloodcast_read_file(path, &n);
            snprintf(script, sizeof script, "%s", text ?: "");
            free(text);
            id++;
        } else if (dbus_message_is_method_call(m, "org.kde.kwin.Script", "run")) {
            char here[40], me[80], name[80];
            snprintf(here, sizeof here, "/Scripting/Script%d", id);
            if (!dbus_message_has_path(m, here)) continue;
            long long x, y, w, h;
            sscanf(script, "const ME = '%79[^']", me);
            sscanf(strstr(script, "ANSWER = '"), "ANSWER = '%79[^']", name);
            const char *says = strstr(script, "const PID") ? listed : strstr(script, "const others") ? "org.example.Editor\tNotes\norg.example.Editor\norg.example.Player" : box;
            if ((at = strstr(script, "w.frameGeometry = {")) && sscanf(at, "w.frameGeometry = {x: %lld, y: %lld, width: size ? %lld : g.width, height: size ? %lld", &x, &y, &w, &h) == 4) snprintf(box, sizeof box, "%lld\t%lld\t%lld\t%lld", x, y, w, h);
            if (strstr(script, "w.minimized = ")) says = "1";
            if (strstr(script, "find(99)")) usleep((WAIT_MS + 300) * 1000);
            DBusMessage *say = dbus_message_new_method_call(me, "/bloodcast", "bloodcast.Answer", name);
            dbus_message_append_args(say, DBUS_TYPE_STRING, &says, DBUS_TYPE_INVALID);
            dbus_connection_send(bus, say, NULL);
            dbus_message_unref(say);
            continue;
        }
        if (dbus_message_get_no_reply(m) || dbus_message_get_type(m) != DBUS_MESSAGE_TYPE_METHOD_CALL) continue;
        DBusMessage *answer = dbus_message_new_method_return(m);
        dbus_message_append_args(answer, DBUS_TYPE_INT32, &id, DBUS_TYPE_INVALID);
        dbus_connection_send(bus, answer, NULL);
        dbus_message_unref(answer);
    }
    _exit(0);
}

static int failed;
static void expect(const char *what, bool ok) { printf("%s kwin: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }

static bool whole(void) {
    static struct window all[4];
    struct box rooms[2];
    size_t n = 2;
    if (look(all, 4, rooms, &n) != 3 || n != 1 || rooms[0].w != 1920 || rooms[0].h != 1040) return false;
    return all[0].id == 11 && same(all[0].at, (struct box){ 10, 20, 800, 600 }) && all[0].pid == 4711 && !strcmp(all[0].app, "org.example.Editor") && !strcmp(all[0].title, "Notes \xE2\x80\x94 all")
        && !all[0].small && !all[0].fixed && all[1].fixed && all[1].full && all[1].small && all[1].away && !*all[1].app && !*all[1].title
        && strlen(all[2].title) == 398 && is_utf8((unsigned char *)all[2].title, 398);
}

int main(void) {
    alarm(50);
    int at = snprintf(listed, sizeof listed, "r\t0\t0\t1920\t1040.5\nw\t11\t10\t20\t800\t600\t0\t0\t0\t0\t4711\torg.example.Editor\tNotes \xE2\x80\x94 all\nw\t12\t0\t0\t1920\t1080\t1\t1\t1\t1\t0\t\t\nw\t13\t0\t0\t100\t100\t0\t0\t0\t0\t0\t\t");
    for (int i = 0; i < 200; i++) at += snprintf(listed + at, sizeof listed - (size_t)at, "\xC3\xA9");
    snprintf(listed + at, sizeof listed - (size_t)at, "\nw\tbroken\n");
    pid_t kwin = fork();
    if (!kwin) serve();
    for (int i = 0; i < 300 && !bloodcast_is_kwin(); i++) usleep(10000);
    expect("the windows and displays are read", whole());
    char *app = NULL, *title = NULL;
    expect("so is the one in front, and which apps there are", bloodcast_kwin_front(&app, &title) && !strcmp(app, "org.example.Editor") && !strcmp(title, "Notes") && !strcmp(bloodcast_kwin_apps(), "org.example.Editor\norg.example.Player"));
    free(app), free(title);
    struct box to = { 5, 6, 700, 500 };
    expect("one is moved, and its frame is told", move(11, &to) && same(to, (struct box){ 5, 6, 700, 500 }));
    to = (struct box){ 10, 20, 800, 600 };
    expect("and back", move(11, &to));
    expect("one is minimized", act(11, ACT_MINIMIZE));
    expect("one that gets no answer in time is given up", !act(99, ACT_MINIMIZE));
    usleep(500000);
    expect("its late answer is not taken for the next", whole());
    expect("nor for the one after", act(11, ACT_MINIMIZE));
    kill(kwin, SIGKILL);
    waitpid(kwin, NULL, 0);
    expect("without it nothing waits long", !whole());
    return failed != 0;
}
