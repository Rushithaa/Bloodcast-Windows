// What the user has set in their desktop: less motion, more contrast, the icon theme.
#include "settings.h"
#include "behind.h"
#include "desktop.h"
#include "icons.h"
#include "window.h"
#include <math.h>
#include <strings.h>

#define PORTAL "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings"

static struct { const char *group, *key; char *value; } settings[] = {
    { "org.freedesktop.appearance", "contrast", NULL }, { "org.freedesktop.appearance", "reduced-motion", NULL }, { "org.gnome.desktop.interface", "enable-animations", NULL },
    { "org.gnome.desktop.interface", "icon-theme", NULL }, { "org.gnome.desktop.a11y.interface", "high-contrast", NULL }, { "org.kde.kdeglobals.KDE", "AnimationDurationFactor", NULL },
    { "org.kde.kdeglobals.Icons", "Theme", NULL }, { "org.freedesktop.appearance", "color-scheme", NULL }, { "org.freedesktop.appearance", "accent-color", NULL }, { "org.gnome.desktop.interface", "gtk-theme", NULL },
    { "org.gnome.desktop.interface", "cursor-theme", NULL }, { "org.gnome.desktop.interface", "cursor-size", NULL },
    { "org.gnome.desktop.input-sources", "sources", NULL },
};
#define COUNT (sizeof settings / sizeof *settings)

static bool known;
bool bloodcast_settings_known(void) { return known; }

const char *bloodcast_setting(const char *key) {
    for (size_t i = 0; i < COUNT; i++) if (!strcmp(settings[i].key, key)) return settings[i].value;
    return NULL;
}

static void take_value(const char *group, const char *key, DBusMessageIter *value) {
    while (dbus_message_iter_get_arg_type(value) == DBUS_TYPE_VARIANT) {
        DBusMessageIter inside;
        dbus_message_iter_recurse(value, &inside);
        *value = inside;
    }
    char *text = NULL;
    DBusBasicValue v;
    switch (dbus_message_iter_get_arg_type(value)) {
        case DBUS_TYPE_STRING: dbus_message_iter_get_basic(value, &v), text = strdup(v.str); break;
        case DBUS_TYPE_UINT32: dbus_message_iter_get_basic(value, &v), text = bloodcast_format("%u", v.u32); break;
        case DBUS_TYPE_INT32: dbus_message_iter_get_basic(value, &v), text = bloodcast_format("%d", v.i32); break;
        case DBUS_TYPE_BOOLEAN: dbus_message_iter_get_basic(value, &v), text = strdup(v.bool_val ? "true" : "false"); break;
        case DBUS_TYPE_DOUBLE: dbus_message_iter_get_basic(value, &v), text = bloodcast_format("%g", v.dbl); break;
        case DBUS_TYPE_STRUCT: {
            // A color: three parts, or numbers out of range for none.
            DBusMessageIter part;
            uint32_t rgb = 0;
            bool ok = true;
            dbus_message_iter_recurse(value, &part);
            for (int i = 0; i < 3 && ok; i++, dbus_message_iter_next(&part)) {
                ok = dbus_message_iter_get_arg_type(&part) == DBUS_TYPE_DOUBLE;
                if (ok) dbus_message_iter_get_basic(&part, &v);
                ok = ok && v.dbl >= 0 && v.dbl <= 1;
                if (ok) rgb = rgb << 8 | (uint32_t)(v.dbl * 255 + 0.5);
            }
            if (ok) text = bloodcast_format("%06x", rgb);
            break;
        }
        case DBUS_TYPE_ARRAY: {
            // What the user writes with, each a kind and a name. "ibus" when an input method is among them.
            DBusMessageIter each, part;
            for (dbus_message_iter_recurse(value, &each); dbus_message_iter_get_arg_type(&each) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&each)) {
                dbus_message_iter_recurse(&each, &part);
                if (dbus_message_iter_get_arg_type(&part) != DBUS_TYPE_STRING) break;
                dbus_message_iter_get_basic(&part, &v);
                if (!text || !strcmp(v.str, "ibus")) free(text), text = strdup(v.str);
            }
            break;
        }
        default: return;
    }
    for (size_t i = 0; i < COUNT; i++) {
        if (strcmp(settings[i].group, group) || strcmp(settings[i].key, key)) continue;
        free(settings[i].value);
        settings[i].value = text;
        return;
    }
    free(text);
}

static void all_came(DBusMessage *answer, void *unused) {
    (void)unused;
    DBusMessageIter all, groups;
    known = true;
    bloodcast_check_icons();
    if (!answer || !dbus_message_iter_init(answer, &all) || dbus_message_iter_get_arg_type(&all) != DBUS_TYPE_ARRAY) return bloodcast_tray_colors();
    for (dbus_message_iter_recurse(&all, &groups); dbus_message_iter_get_arg_type(&groups) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&groups)) {
        DBusMessageIter group, pairs;
        const char *name;
        dbus_message_iter_recurse(&groups, &group);
        dbus_message_iter_get_basic(&group, &name);
        dbus_message_iter_next(&group);
        for (dbus_message_iter_recurse(&group, &pairs); dbus_message_iter_get_arg_type(&pairs) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&pairs)) {
            DBusMessageIter pair;
            const char *key;
            dbus_message_iter_recurse(&pairs, &pair);
            dbus_message_iter_get_basic(&pair, &key);
            dbus_message_iter_next(&pair);
            take_value(name, key, &pair);
        }
    }
    bloodcast_tray_colors();
}

static DBusHandlerResult heard(DBusConnection *bus, DBusMessage *m, void *unused) {
    (void)bus, (void)unused;
    DBusMessageIter all;
    if (!dbus_message_is_signal(m, "org.freedesktop.portal.Settings", "SettingChanged") || !dbus_message_has_signature(m, "ssv") || !dbus_message_iter_init(m, &all)) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    const char *group, *key;
    dbus_message_iter_get_basic(&all, &group);
    dbus_message_iter_next(&all);
    dbus_message_iter_get_basic(&all, &key);
    dbus_message_iter_next(&all);
    take_value(group, key, &all);
    bloodcast_tray_colors();
    bloodcast_check_icons();
    bloodcast_behind_ask();
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

void bloodcast_settings_read(void) {
    DBusConnection *bus = bloodcast_bus();
    if (!bus) return;
    dbus_bus_add_match(bus, "type='signal',interface='org.freedesktop.portal.Settings',member='SettingChanged'", NULL);
    dbus_connection_add_filter(bus, heard, NULL, NULL);
    DBusMessage *call = dbus_message_new_method_call(PORTAL, "ReadAll");
    static const char *const groups[] = { "org.freedesktop.appearance", "org.gnome.desktop.interface", "org.gnome.desktop.a11y.interface", "org.kde.kdeglobals.KDE", "org.kde.kdeglobals.Icons", "org.gnome.desktop.input-sources" };
    const char *const *list = groups;
    dbus_message_append_args(call, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING, &list, (int)(sizeof groups / sizeof *groups), DBUS_TYPE_INVALID);
    bloodcast_ask(bus, call, 10000, all_came, NULL);
}

static bool is(const char *key, const char *value) {
    const char *now = bloodcast_setting(key);
    return now && !strcasecmp(now, value);
}

uint64_t bloodcast_less_motion(void) { return is("enable-animations", "false") || is("reduced-motion", "1") || is("AnimationDurationFactor", "0"); }
uint64_t bloodcast_more_contrast(void) { return is("contrast", "1") || is("high-contrast", "true"); }

// --- X11

char *bloodcast_x_setting(const char *key) {
    if (!bloodcast_x()) return NULL;
    size_t n = strlen(key);
    char *name = NULL;
    xcb_get_selection_owner_reply_t *who = xcb_get_selection_owner_reply(bloodcast_x(), xcb_get_selection_owner(bloodcast_x(), bloodcast_x_atom("_XSETTINGS_S0")), NULL);
    size_t len = 0;
    xcb_atom_t all = bloodcast_x_atom("_XSETTINGS_SETTINGS");
    uint8_t *list = who && who->owner ? bloodcast_x_property(who->owner, all, all, &len) : NULL;
    // The type, a gap, the name's length, the name, a serial of four bytes, then the value's length and the value.
    uint8_t *at = list ? memmem(list, len, key, n) : NULL;
    if (at) {
        uint8_t *value = at + (n + 3) / 4 * 4 + 4;
        uint32_t size = 0;
        if (value + 4 <= list + len) memcpy(&size, value, 4);
        if (list[0] != 0) size = __builtin_bswap32(size);
        // A number stands where a text has its length.
        if (at - list >= 4 && at[-4] == 0) name = bloodcast_format("%u", size);
        else if (size && size < 128 && value + 4 + size <= list + len) name = strndup((char *)value + 4, size);
    }
    free(list);
    free(who);
    return name;
}

char *bloodcast_x_resource(const char *key) {
    char *all = bloodcast_x_property(bloodcast_x_root(), XCB_ATOM_RESOURCE_MANAGER, XCB_ATOM_STRING, NULL), *found = NULL;
    size_t n = strlen(key);
    for (char *line = all; line && !found; line = strchr(line, '\n'), line += line != NULL) {
        if (strncmp(line, key, n) || line[n] != ':') continue;
        char *value = line + n + 1;
        value += strspn(value, " \t");
        found = strndup(value, strcspn(value, "\n"));
    }
    free(all);
    return found;
}

float bloodcast_x_scale(void) {
    char *told = bloodcast_x_resource("Xft.dpi"), *times = bloodcast_x_setting("Gdk/WindowScalingFactor");
    float dpi = told ? strtof(told, NULL) : 96.0f;
    // In eighths, so that whole points stay near whole pixels. XFCE doubles everything without a word about it in the first.
    float scale = fmaxf(roundf(dpi / 96.0f * 8.0f) / 8.0f, times ? strtof(times, NULL) : 1.0f);
    free(told), free(times);
    return scale < 1.0f ? 1.0f : scale > 4.0f ? 4.0f : scale;
}

// GNOME has one scale for all programs of X11, that of the first display, and each display may have another.
static struct { int32_t x, y; float by; } displays[16];
static int display_count;

static void take_displays(DBusMessage *answer) {
    DBusMessageIter all, each, part;
    double first = 1;
    uint32_t layout = 0;
    display_count = 0;
    if (!answer || !dbus_message_has_signature(answer, "ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv}") || !dbus_message_iter_init(answer, &all)) return;
    dbus_message_iter_next(&all);
    dbus_message_iter_next(&all);
    dbus_message_iter_recurse(&all, &each);
    for (; display_count < 16 && dbus_message_iter_get_arg_type(&each) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&each)) {
        double by;
        dbus_message_iter_recurse(&each, &part);
        dbus_message_iter_get_basic(&part, &displays[display_count].x), dbus_message_iter_next(&part);
        dbus_message_iter_get_basic(&part, &displays[display_count].y), dbus_message_iter_next(&part);
        dbus_message_iter_get_basic(&part, &by);
        displays[display_count++].by = (float)by;
    }
    dbus_message_iter_next(&all);
    for (dbus_message_iter_recurse(&all, &each); dbus_message_iter_get_arg_type(&each) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&each)) {
        const char *key;
        DBusMessageIter value;
        dbus_message_iter_recurse(&each, &part);
        dbus_message_iter_get_basic(&part, &key), dbus_message_iter_next(&part);
        dbus_message_iter_recurse(&part, &value);
        int type = dbus_message_iter_get_arg_type(&value);
        if (!strcmp(key, "layout-mode") && type == DBUS_TYPE_UINT32) dbus_message_iter_get_basic(&value, &layout);
        int32_t whole = 1;
        if (!strcmp(key, "legacy-ui-scaling-factor") && type == DBUS_TYPE_INT32) dbus_message_iter_get_basic(&value, &whole), first = whole;
    }
    // Only where it counts in pixels. Otherwise it enlarges these programs itself.
    if (layout != 2) display_count = 0;
    for (int i = 0; i < display_count; i++) displays[i].by /= first > 0 ? (float)first : 1;
}

static void displays_told(DBusMessage *answer, void *unused) {
    (void)unused;
    take_displays(answer);
    bloodcast_x_rescale();
}

static void ask_displays(DBusConnection *bus) {
    bloodcast_ask(bus, dbus_message_new_method_call("org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig", "org.gnome.Mutter.DisplayConfig", "GetCurrentState"), 10000, displays_told, NULL);
}

static DBusHandlerResult displays_moved(DBusConnection *bus, DBusMessage *m, void *unused) {
    (void)unused;
    if (dbus_message_is_signal(m, "org.gnome.Mutter.DisplayConfig", "MonitorsChanged")) ask_displays(bus);
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

void bloodcast_x_learn_scales(void) {
    static bool listens;
    DBusConnection *bus = !listens && bloodcast_desktop() == DESKTOP_GNOME ? bloodcast_bus() : NULL;
    if (!bus) return;
    listens = true;
    dbus_bus_add_match(bus, "type='signal',interface='org.gnome.Mutter.DisplayConfig',member='MonitorsChanged'", NULL);
    dbus_connection_add_filter(bus, displays_moved, NULL, NULL);
    ask_displays(bus);
}

float bloodcast_x_scale_at(int32_t x, int32_t y) {
    float scale = bloodcast_x_scale();
    for (int i = 0; i < display_count; i++) if (displays[i].x == x && displays[i].y == y) return fminf(fmaxf(scale * displays[i].by, 1), 4);
    return scale;
}
