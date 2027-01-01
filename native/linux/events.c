// The calendar, which Bloodcast only ever reads: what is in it for the next days, when somebody looks. Nothing of it is
// kept. The part of GNOME that shows events beside its clock tells them to whoever asks on the bus, and there is no
// other place that all calendars of a desktop have in common.
#include "desktop.h"
#include "host.h"
#include <time.h>

#define SERVER "org.gnome.Shell.CalendarServer"
#define SERVER_PATH "/org/gnome/Shell/CalendarServer"
// See events.blood.
#define STILL_READING UINT64_MAX
#define NO_CALENDAR (UINT64_MAX - 1)
#define WAIT_MS 5000
// It never says that it is done. So long after the last of them, or without any, that was all.
#define QUIET_MS 250
#define NOTHING_MS 1500
#define MOST_BYTES (1u << 20)

static struct { char *all; size_t len, cap; } told;
static enum { IDLE, READING, READY, MISSING } state;
static int64_t from, until;
static unsigned timer;

static void add_text(const char *text) {
    size_t n = strlen(text);
    if (told.len + n > MOST_BYTES) return;
    if (told.len + n + 1 > told.cap) {
        size_t cap = (told.len + n + 1) * 2;
        char *all = realloc(told.all, cap);
        if (!all) return;
        told.all = all, told.cap = cap;
    }
    memcpy(told.all + told.len, text, n + 1);
    told.len += n;
}

static void forget(void) {
    free(told.all);
    told = (typeof(told)){};
    bloodcast_cancel(timer);
    timer = 0;
}

static void done(void *unused) {
    (void)unused;
    timer = 0;
    state = READY;
    bloodcast_wake_loop();
}

static void wait_for(uint32_t ms) {
    bloodcast_cancel(timer);
    timer = bloodcast_after(ms, done, NULL);
}

static bool at_midnight(time_t when) {
    struct tm t;
    return localtime_r(&when, &t) && !t.tm_hour && !t.tm_min && !t.tm_sec;
}

// One event as a line, see `read_events`. It does not say which ones take all day: those go from midnight to midnight.
static void add_event(DBusMessageIter *event) {
    const char *id = "", *title = "";
    dbus_int64_t start = 0, end = 0;
    dbus_message_iter_get_basic(event, &id), dbus_message_iter_next(event);
    dbus_message_iter_get_basic(event, &title), dbus_message_iter_next(event);
    dbus_message_iter_get_basic(event, &start), dbus_message_iter_next(event);
    dbus_message_iter_get_basic(event, &end);
    // An event that takes no time ends with its start.
    if (start >= until || (end <= from && start < from)) return;
    char *line = bloodcast_format("%lld\t%lld\t%d\tevent:%s\t%s\t\t", (long long)start, (long long)end, end > start && at_midnight((time_t)start) && at_midnight((time_t)end), id, title);
    // Its name comes in lines, and the calendar app writes it with colons. A tab in the title would be a part too many.
    size_t tabs = 0;
    for (char *c = line; *c; c++) {
        if (*c == '\n') *c = tabs == 3 ? ':' : ' ';
        else if (*c == '\r') *c = ' ';
        else if (*c == '\t' && ++tabs > 4 && strcmp(c, "\t\t") && strcmp(c, "\t")) *c = ' ', tabs--;
    }
    add_text(line), add_text("\n");
    free(line);
}

static DBusHandlerResult heard(DBusConnection *bus, DBusMessage *message, void *unused) {
    (void)bus, (void)unused;
    if (state != READING || !dbus_message_is_signal(message, SERVER, "EventsAddedOrUpdated") || !dbus_message_has_signature(message, "a(ssxxa{sv})")) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    DBusMessageIter all, list, event;
    dbus_message_iter_init(message, &all);
    for (dbus_message_iter_recurse(&all, &list); dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&list)) {
        dbus_message_iter_recurse(&list, &event);
        add_event(&event);
    }
    wait_for(QUIET_MS);
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void began(DBusMessage *answer, void *mine) {
    (void)mine;
    if (state != READING || answer) return;
    forget();
    state = MISSING;
    bloodcast_wake_loop();
}

// The desktop looks at a month through the same server, and there is only one range for all: it may grow, never shrink.
static void ranged(DBusMessage *answer, void *unused) {
    (void)unused;
    if (state != READING) return;
    dbus_int64_t since = from, till = until;
    DBusMessageIter all, list, pair, value;
    if (answer && dbus_message_has_signature(answer, "a{sv}") && dbus_message_iter_init(answer, &all)) {
        for (dbus_message_iter_recurse(&all, &list); dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&list)) {
            const char *name = "";
            dbus_int64_t when = 0;
            dbus_message_iter_recurse(&list, &pair);
            dbus_message_iter_get_basic(&pair, &name), dbus_message_iter_next(&pair);
            dbus_message_iter_recurse(&pair, &value);
            if (dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_INT64) continue;
            dbus_message_iter_get_basic(&value, &when);
            if (!strcmp(name, "Since") && when > 0 && when < since) since = when;
            if (!strcmp(name, "Until") && when > till) till = when;
        }
    }
    // Without this it tells only what changed.
    dbus_bool_t anew = true;
    DBusMessage *call = dbus_message_new_method_call(SERVER, SERVER_PATH, SERVER, "SetTimeRange");
    if (call) dbus_message_append_args(call, DBUS_TYPE_INT64, &since, DBUS_TYPE_INT64, &till, DBUS_TYPE_BOOLEAN, &anew, DBUS_TYPE_INVALID);
    wait_for(NOTHING_MS);
    bloodcast_ask(bloodcast_bus(), call, WAIT_MS, began, NULL);
}

// Nobody has to be asked here.
uint64_t bloodcast_events_right(void) { return 1; }
void bloodcast_events_ask(void) {}

void bloodcast_events_read(uint64_t days) {
    static bool listens;
    DBusConnection *bus = bloodcast_bus();
    forget();
    state = bus ? READING : MISSING;
    if (!bus) return;
    if (!listens) {
        listens = dbus_connection_add_filter(bus, heard, NULL, NULL);
        dbus_bus_add_match(bus, "type='signal',path='" SERVER_PATH "',interface='" SERVER "',member='EventsAddedOrUpdated'", NULL);
    }
    time_t now = time(NULL);
    struct tm day;
    localtime_r(&now, &day);
    day.tm_mday += (int)days, day.tm_hour = day.tm_min = day.tm_sec = 0, day.tm_isdst = -1;
    from = now, until = mktime(&day);
    const char *interface = SERVER;
    DBusMessage *call = dbus_message_new_method_call(SERVER, SERVER_PATH, "org.freedesktop.DBus.Properties", "GetAll");
    if (call) dbus_message_append_args(call, DBUS_TYPE_STRING, &interface, DBUS_TYPE_INVALID);
    bloodcast_ask(bus, call, WAIT_MS, ranged, NULL);
}

// The lines, or their length when they do not fit, or one of the numbers above.
uint64_t bloodcast_events(uint8_t *out, size_t cap) {
    if (state == MISSING) return NO_CALENDAR;
    if (state != READY) return STILL_READING;
    if (told.len <= cap && told.len) memcpy(out, told.all, told.len);
    return told.len;
}

void bloodcast_events_drop(void) {
    forget();
    state = IDLE;
}

// Shows the event `id` in GNOME's calendar.
uint64_t bloodcast_show_event(const char *id) {
    if (!bloodcast_in_path("gnome-calendar")) return 0;
    return bloodcast_spawn((char *[]){ "gnome-calendar", "--uuid", (char *)id, NULL }, NULL, "gnome-calendar", true);
}
