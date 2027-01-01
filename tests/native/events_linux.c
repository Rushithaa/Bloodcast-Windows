// The events of GNOME's calendar as the lines that Blood reads.
#include "../../native/linux/events.c"
#include <unistd.h>
#include "bus.inc"

static struct { bool refuses; int64_t since, until; } *there;
#define DAY 86400

static void add(DBusMessageIter *list, const char *id, const char *title, dbus_int64_t start, dbus_int64_t end) {
    DBusMessageIter one, more;
    dbus_message_iter_open_container(list, DBUS_TYPE_STRUCT, NULL, &one);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &id), dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &title);
    dbus_message_iter_append_basic(&one, DBUS_TYPE_INT64, &start), dbus_message_iter_append_basic(&one, DBUS_TYPE_INT64, &end);
    dbus_message_iter_open_container(&one, DBUS_TYPE_ARRAY, "{sv}", &more);
    dbus_message_iter_close_container(&one, &more);
    dbus_message_iter_close_container(list, &one);
}

static DBusMessage *calendar(DBusConnection *bus, DBusMessage *call) {
    dbus_int64_t now = time(NULL), midnight = (now / DAY + 1) * DAY, month = now - 20 * DAY, soon = now + DAY;
    DBusMessageIter all, list, pair, value;
    if (there->refuses) return dbus_message_new_error(call, DBUS_ERROR_FAILED, "no");
    if (dbus_message_is_method_call(call, "org.freedesktop.DBus.Properties", "GetAll")) {
        DBusMessage *answer = dbus_message_new_method_return(call);
        dbus_message_iter_init_append(answer, &all);
        dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "{sv}", &list);
        for (int i = 0; i < 2; i++) {
            dbus_message_iter_open_container(&list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
            dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &(const char *){ i ? "Until" : "Since" });
            dbus_message_iter_open_container(&pair, DBUS_TYPE_VARIANT, "x", &value);
            dbus_message_iter_append_basic(&value, DBUS_TYPE_INT64, i ? &soon : &month);
            dbus_message_iter_close_container(&pair, &value);
            dbus_message_iter_close_container(&list, &pair);
        }
        dbus_message_iter_close_container(&all, &list);
        return answer;
    }
    dbus_bool_t anew = false;
    if (!dbus_message_get_args(call, NULL, DBUS_TYPE_INT64, &there->since, DBUS_TYPE_INT64, &there->until, DBUS_TYPE_BOOLEAN, &anew, DBUS_TYPE_INVALID) || !anew) return NULL;
    dbus_connection_send(bus, dbus_message_new_method_return(call), NULL);
    for (int i = 0; i < 2; i++) {
        DBusMessage *say = dbus_message_new_signal(SERVER_PATH, SERVER, "EventsAddedOrUpdated");
        dbus_message_iter_init_append(say, &all);
        dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "(ssxxa{sv})", &list);
        if (i) add(&list, "later", "A\ttab and\na line", now + 7200, now + 9000);
        else {
            add(&list, "over", "Over", now - 7200, now - 3600);
            add(&list, "calendar\nevent\n", "All day", midnight, midnight + DAY);
            add(&list, "far", "Far", now + 30 * DAY, now + 31 * DAY);
            add(&list, "goes", "Goes on", now - 60, now + 60);
        }
        dbus_message_iter_close_container(&all, &list);
        dbus_connection_send(bus, say, NULL);
        dbus_message_unref(say);
    }
    return NULL;
}

static uint64_t read_now(uint8_t *out, size_t cap) {
    bloodcast_events_read(7);
    uint64_t n, until = bloodcast_now_ns() + 8000000000ull;
    while ((n = bloodcast_events(out, cap)) == STILL_READING && bloodcast_now_ns() < until) bloodcast_pump(50);
    return n;
}

int main(void) {
    alarm(50);
    setenv("TZ", "UTC", 1);
    there = shared(sizeof *there);
    pid_t child = stand_in(SERVER, calendar);
    static uint8_t told_us[4096];
    int64_t now = time(NULL), midnight = (now / DAY + 1) * DAY;
    uint64_t n = read_now(told_us, sizeof told_us - 1);
    const char *said = (const char *)told_us;
    char whole[200];
    snprintf(whole, sizeof whole, "%lld\t%lld\t1\tevent:calendar:event:\tAll day\t\t\n", (long long)midnight, (long long)midnight + DAY);
    expect("events: all day is told as such, and the name of one is in one line", n < sizeof told_us && strstr(said, whole));
    expect("events: what goes on is there, what is over or far away is not", strstr(said, "event:goes\tGoes on\t\t\n") && !strstr(said, "event:over") && !strstr(said, "event:far"));
    expect("events: what comes in a second part is there too, its title in one piece", strstr(said, "\t0\tevent:later\tA tab and a line\t\t\n"));
    expect("events: the desktop's own month stays, and grows", there->since <= now - 20 * DAY + 5 && there->until >= now + 6 * DAY);
    expect("events: without room only the length is told", bloodcast_events(told_us, 3) == n);
    bloodcast_events_drop();
    expect("events: nothing is kept", !told.all && !timer);
    there->refuses = true;
    expect("events: a calendar that refuses is none", read_now(told_us, sizeof told_us) == NO_CALENDAR);
    gone(child);
    expect("events: nor is one that is gone", read_now(told_us, sizeof told_us) == NO_CALENDAR);
    return failed != 0;
}
