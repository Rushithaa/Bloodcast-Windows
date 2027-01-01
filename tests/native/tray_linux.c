// Reads the key names in the shortcut of a tray menu row.
#include "../../native/linux/tray.c"
#include <assert.h>

static bool chord_name(uint32_t key, const char *wanted) {
    DBusMessage *message = dbus_message_new(DBUS_MESSAGE_TYPE_SIGNAL);
    assert(message);
    DBusMessageIter root, variant, chords, chord, words;
    dbus_message_iter_init_append(message, &root);
    Row row = { .id = 1, .key = key, .mods = 0 };
    add_chord(&root, &row);
    bool good = false;
    if (dbus_message_iter_init(message, &variant) && dbus_message_iter_get_arg_type(&variant) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&variant, &chords);
        if (dbus_message_iter_get_arg_type(&chords) == DBUS_TYPE_ARRAY) {
            dbus_message_iter_recurse(&chords, &chord);
            if (dbus_message_iter_get_arg_type(&chord) == DBUS_TYPE_ARRAY) {
                dbus_message_iter_recurse(&chord, &words);
                const char *name = NULL;
                while (dbus_message_iter_get_arg_type(&words) == DBUS_TYPE_STRING) {
                    dbus_message_iter_get_basic(&words, &name);
                    dbus_message_iter_next(&words);
                }
                good = name && !strcmp(name, wanted);
                if (!good && name) printf("     key 0x%X read as <%s>, wanted <%s>\n", key, name, wanted);
            }
        }
    }
    dbus_message_unref(message);
    return good;
}

static Desktop desktop;
Desktop bloodcast_desktop(void) { return desktop; }
uint64_t bloodcast_desktop_colors(void) { return 1ull << 24; }    // light
const char *bloodcast_icon_theme(void) { return "a theme"; }
char *bloodcast_theme_icon(const char *theme, const char *name, int px) { return (void)theme, (void)name, (void)px, strdup("a file"); }

// Linked, and not called: no bar is there, and no picture is asked for.
DBusConnection *bloodcast_bus(void) { return NULL; }
const char *bloodcast_translated(const char *english, size_t *len) { return *len = strlen(english), english; }
bool bloodcast_glyph(const char *, float, float, uint32_t, size_t, bool, uint8_t *) { return false; }

static bool has_name(void) {
    DBusMessage *message = dbus_message_new(DBUS_MESSAGE_TYPE_SIGNAL);
    DBusMessageIter root, variant;
    dbus_message_iter_init_append(message, &root);
    add_item_value(&root, "IconName");
    dbus_message_iter_init(message, &root);
    dbus_message_iter_recurse(&root, &variant);
    const char *name = "";
    dbus_message_iter_get_basic(&variant, &name);
    bool has = *name;
    dbus_message_unref(message);
    return has;
}

static void tell_panel(bool dark) {
    DBusMessage *message = dbus_message_new(DBUS_MESSAGE_TYPE_SIGNAL);
    dbus_message_append_args(message, DBUS_TYPE_STRING, &(const char *){ XFCE_PANEL }, DBUS_TYPE_STRING, &(const char *){ XFCE_PANEL_DARK }, DBUS_TYPE_INVALID);
    DBusMessageIter root;
    dbus_message_iter_init_append(message, &root);
    value(&root, "b", &(dbus_bool_t){ dark });
    panel_told(message, NULL);
    dbus_message_unref(message);
}

static bool follows_panel(void) {
    shown = 1;
    desktop = DESKTOP_KDE;
    bool kde = has_name() && ink() != 0xFFFFFF;
    desktop = DESKTOP_XFCE;
    tell_panel(true);
    bool dark = !has_name() && ink() == 0xFFFFFF;
    tell_panel(false);
    bool light = ink() != 0xFFFFFF;
    desktop = DESKTOP_GNOME;
    bool gnome = !has_name() && ink() == 0xFFFFFF;
    bool good = kde && dark && light && gnome;
    printf("%s tray: the icon is light on the dark panel of XFCE and GNOME, also when the apps are light\n", good ? "ok  " : "FAIL");
    return good;
}

int main(void) {
    bool key_insert = chord_name(0xF727, "Insert"), key_delete = chord_name(0xF728, "Delete");
    bool key_home = chord_name(0xF729, "Home"), key_end = chord_name(0xF72B, "End");
    bool key_prior = chord_name(0xF72C, "Prior"), key_next = chord_name(0xF72D, "Next");
    bool key_f1 = chord_name(0xF704, "F1"), key_f12 = chord_name(0xF70F, "F12"), key_up = chord_name(0xF700, "Up");
    bool good = key_insert && key_delete && key_home && key_end && key_prior && key_next && key_f1 && key_f12 && key_up;
    printf("%s tray: the shortcut names the key that was chosen, not a number for it\n", good ? "ok  " : "FAIL");
    return !(follows_panel() && good);
}
