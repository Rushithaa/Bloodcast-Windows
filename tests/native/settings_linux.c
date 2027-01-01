// What the desktop's settings are taken for, when they are read and when one changes.
#include "../../native/linux/settings.c"
#include <unistd.h>
#include "bus.inc"

static int colored;
void bloodcast_tray_colors(void) { colored++; }
void bloodcast_check_icons(void) {}
void bloodcast_behind_ask(void) {}

static void put(DBusMessageIter *to, const char *type, const void *value) {
    DBusMessageIter in;
    dbus_message_iter_open_container(to, DBUS_TYPE_VARIANT, type, &in);
    if (*type == '(') {
        DBusMessageIter parts;
        dbus_message_iter_open_container(&in, DBUS_TYPE_STRUCT, NULL, &parts);
        for (int i = 0; i < 3; i++) dbus_message_iter_append_basic(&parts, DBUS_TYPE_DOUBLE, (const double *)value + i);
        dbus_message_iter_close_container(&in, &parts);
    } else if (*type == 'a') {
        DBusMessageIter list, one;
        dbus_message_iter_open_container(&in, DBUS_TYPE_ARRAY, "(ss)", &list);
        for (const char *const *pair = value; *pair; pair += 2) {
            dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, NULL, &one);
            dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &pair[0]), dbus_message_iter_append_basic(&one, DBUS_TYPE_STRING, &pair[1]);
            dbus_message_iter_close_container(&list, &one);
        }
        dbus_message_iter_close_container(&in, &list);
    } else dbus_message_iter_append_basic(&in, *type, value);
    dbus_message_iter_close_container(to, &in);
}

static const struct { const char *group, *key, *type; const void *value; } first[] = {
    { "org.freedesktop.appearance", "contrast", "u", &(uint32_t){ 1 } },
    { "org.freedesktop.appearance", "accent-color", "(ddd)", (double[]){ 1, 0.5, 0 } },
    { "org.gnome.desktop.interface", "enable-animations", "b", &(dbus_bool_t){ 1 } },
    { "org.gnome.desktop.interface", "icon-theme", "s", &(const char *){ "Papirus" } },
    { "org.gnome.desktop.interface", "cursor-size", "i", &(int32_t){ 32 } },
    { "org.gnome.desktop.input-sources", "sources", "a(ss)", (const char *[]){ "xkb", "us", "ibus", "pinyin", "xkb", "de", NULL } },
    { "org.kde.kdeglobals.KDE", "AnimationDurationFactor", "d", &(double){ 0.5 } },
    { "somebody.else", "contrast", "s", &(const char *){ "7" } },
    { "org.freedesktop.appearance", "unknown", "s", &(const char *){ "what" } },
};
#define FIRST (sizeof first / sizeof *first)

// Each group has one setting here, and some come twice.
static DBusMessage *portal(DBusConnection *bus, DBusMessage *call) {
    (void)bus;
    DBusMessage *answer = dbus_message_new_method_return(call);
    DBusMessageIter all, groups, group, pairs, pair;
    dbus_message_iter_init_append(answer, &all);
    dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "{sa{sv}}", &groups);
    for (size_t i = 0; i < FIRST; i++) {
        dbus_message_iter_open_container(&groups, DBUS_TYPE_DICT_ENTRY, NULL, &group);
        dbus_message_iter_append_basic(&group, DBUS_TYPE_STRING, &first[i].group);
        dbus_message_iter_open_container(&group, DBUS_TYPE_ARRAY, "{sv}", &pairs);
        dbus_message_iter_open_container(&pairs, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
        dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &first[i].key);
        put(&pair, first[i].type, first[i].value);
        dbus_message_iter_close_container(&pairs, &pair);
        dbus_message_iter_close_container(&group, &pairs);
        dbus_message_iter_close_container(&groups, &group);
    }
    dbus_message_iter_close_container(&all, &groups);
    return answer;
}

// As if the portal told of it.
static void changed(const char *group, const char *key, const char *type, const void *value) {
    DBusMessage *say = dbus_message_new_signal("/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "SettingChanged");
    DBusMessageIter all;
    dbus_message_iter_init_append(say, &all);
    dbus_message_iter_append_basic(&all, DBUS_TYPE_STRING, &group), dbus_message_iter_append_basic(&all, DBUS_TYPE_STRING, &key);
    put(&all, type, value);
    dbus_connection_send(bloodcast_bus(), say, NULL);
    dbus_message_unref(say);
    int was = colored;
    for (int i = 0; i < 100 && colored == was; i++) bloodcast_pump(20);
}

static bool now(const char *key, const char *value) {
    const char *there = bloodcast_setting(key);
    return value ? there && !strcmp(there, value) : !there;
}

int main(void) {
    alarm(50);
    pid_t child = stand_in("org.freedesktop.portal.Desktop", portal);
    bloodcast_settings_read();
    expect("settings: nothing is known before the answer", !bloodcast_settings_known() && !bloodcast_more_contrast() && !bloodcast_less_motion());
    for (int i = 0; i < 200 && !bloodcast_settings_known(); i++) bloodcast_pump(20);
    expect("settings: each kind is read", now("contrast", "1") && now("enable-animations", "true") && now("icon-theme", "Papirus") && now("cursor-size", "32") && now("AnimationDurationFactor", "0.5"));
    expect("settings: a color is six digits, and one input method is enough", now("accent-color", "ff8000") && now("sources", "ibus"));
    expect("settings: the same word in another group is not ours", bloodcast_more_contrast() && !bloodcast_setting("unknown"));
    changed("org.gnome.desktop.interface", "enable-animations", "b", &(dbus_bool_t){ 0 });
    expect("settings: a change counts at once", bloodcast_less_motion());
    changed("org.gnome.desktop.interface", "enable-animations", "b", &(dbus_bool_t){ 1 });
    changed("org.kde.kdeglobals.KDE", "AnimationDurationFactor", "d", &(double){ 0 });
    expect("settings: KDE has no motion with the factor 0", bloodcast_less_motion());
    changed("org.freedesktop.appearance", "accent-color", "(ddd)", (double[]){ -1, -1, -1 });
    expect("settings: a color out of range is none", now("accent-color", NULL));
    changed("org.gnome.desktop.input-sources", "sources", "a(ss)", (const char *[]){ "xkb", "us", NULL });
    expect("settings: nor is a layout an input method", now("sources", "xkb"));
    gone(child);
    return failed != 0;
}
