// How large everything is, from made-up lists of settings as the desktops write them.
#include "../../native/linux/settings.c"

enum { OWNER = 7, LIST = 400 };
static const char *resources;
static uint8_t list[256];
static size_t list_len;
xcb_connection_t *bloodcast_x(void) { return (xcb_connection_t *)list; }
xcb_window_t bloodcast_x_root(void) { return 1; }
xcb_atom_t bloodcast_x_atom(const char *name) { (void)name; return LIST; }
xcb_get_selection_owner_cookie_t xcb_get_selection_owner(xcb_connection_t *c, xcb_atom_t which) { (void)c, (void)which; return (xcb_get_selection_owner_cookie_t){ 0 }; }
xcb_get_selection_owner_reply_t *xcb_get_selection_owner_reply(xcb_connection_t *c, xcb_get_selection_owner_cookie_t asked, xcb_generic_error_t **bad) {
    (void)c, (void)asked, (void)bad;
    xcb_get_selection_owner_reply_t *r = calloc(1, sizeof *r);
    r->owner = list_len ? OWNER : 0;
    return r;
}
void *bloodcast_x_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, size_t *len) {
    (void)property, (void)type;
    if (window != OWNER) return resources ? strdup(resources) : NULL;
    *len = list_len;
    return memcpy(malloc(list_len), list, list_len);
}

static void add(const void *bytes, size_t n) { memcpy(list + list_len, bytes, n), list_len += n; }

// A list with a theme, and how many times larger everything is, when that is told.
static void lay(const char *dpi, uint32_t times) {
    static const char theme[] = "Net/ThemeName", factor[] = "Gdk/WindowScalingFactor";
    const uint32_t none = 0, count = times ? 2 : 1, seven = 7;
    resources = dpi;
    list_len = 0;
    add(&none, 4), add(&none, 4), add(&count, 4);
    add((uint8_t[]){ 1, 0, sizeof theme - 1, 0 }, 4), add(theme, 13), add(&none, 3), add(&none, 4), add(&seven, 4), add("Adwaita", 8);
    if (times) add((uint8_t[]){ 0, 0, sizeof factor - 1, 0 }, 4), add(factor, 23), add(&none, 1), add(&none, 4), add(&times, 4);
}

static int scaled(const char *what, float wanted) {
    float got = bloodcast_x_scale();
    char *theme = bloodcast_x_setting("Net/ThemeName");
    bool ok = got == wanted && theme && !strcmp(theme, "Adwaita");
    printf("%s scale: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) printf("     got %g with the theme <%s>, wanted %g\n", (double)got, theme ?: "nothing", (double)wanted);
    free(theme);
    return !ok;
}

// What GNOME says of two displays beside each other, as `GetCurrentState` answers.
static DBusMessage *two_displays(uint32_t layout, int32_t first) {
    DBusMessage *m = dbus_message_new(DBUS_MESSAGE_TYPE_METHOD_RETURN);
    DBusMessageIter all, list, one, in, pair, value;
    const uint32_t serial = 1, turned = 0;
    const int32_t top = 0;
    dbus_message_iter_init_append(m, &all);
    dbus_message_iter_append_basic(&all, DBUS_TYPE_UINT32, &serial);
    dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "((ssss)a(siiddada{sv})a{sv})", &list);
    dbus_message_iter_close_container(&all, &list);
    dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "(iiduba(ssss)a{sv})", &list);
    for (int32_t i = 0; i < 2; i++) {
        const int32_t left = i * 1600;
        const double by = i ? 2 : 1;
        const dbus_bool_t primary = !i;
        dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, NULL, &one);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_INT32, &left);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_INT32, &top);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_DOUBLE, &by);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_UINT32, &turned);
        dbus_message_iter_append_basic(&one, DBUS_TYPE_BOOLEAN, &primary);
        dbus_message_iter_open_container(&one, DBUS_TYPE_ARRAY, "(ssss)", &in);
        dbus_message_iter_close_container(&one, &in);
        dbus_message_iter_open_container(&one, DBUS_TYPE_ARRAY, "{sv}", &in);
        dbus_message_iter_close_container(&one, &in);
        dbus_message_iter_close_container(&list, &one);
    }
    dbus_message_iter_close_container(&all, &list);
    dbus_message_iter_open_container(&all, DBUS_TYPE_ARRAY, "{sv}", &list);
    for (int i = 0; i < 2; i++) {
        const char *key = i ? "legacy-ui-scaling-factor" : "layout-mode";
        dbus_message_iter_open_container(&list, DBUS_TYPE_DICT_ENTRY, NULL, &pair);
        dbus_message_iter_append_basic(&pair, DBUS_TYPE_STRING, &key);
        dbus_message_iter_open_container(&pair, DBUS_TYPE_VARIANT, i ? "i" : "u", &value);
        if (i) dbus_message_iter_append_basic(&value, DBUS_TYPE_INT32, &first);
        else dbus_message_iter_append_basic(&value, DBUS_TYPE_UINT32, &layout);
        dbus_message_iter_close_container(&pair, &value);
        dbus_message_iter_close_container(&list, &pair);
    }
    dbus_message_iter_close_container(&all, &list);
    return m;
}

void bloodcast_x_rescale(void) {}

static int beside(const char *what, DBusMessage *said, float left, float right) {
    displays_told(said, NULL);
    float a = bloodcast_x_scale_at(0, 0), b = bloodcast_x_scale_at(1600, 0);
    bool ok = a == left && b == right;
    printf("%s scale: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) printf("     got %g and %g, wanted %g and %g\n", (double)a, (double)b, (double)left, (double)right);
    return !ok;
}

int main(void) {
    lay(NULL, 0);
    int bad = scaled("nothing is said", 1);
    lay("Xft.dpi:\t144\n", 0);
    bad |= scaled("letters half as large again", 1.5f);
    lay("Xft.hintstyle:\thintnone\n", 2);
    bad |= scaled("XFCE doubles everything", 2);
    lay("Xft.dpi:\t192\n", 2);
    bad |= scaled("GNOME and Cinnamon say it twice", 2);
    lay("Xft.dpi:\t96\n", 1);
    bad |= beside("GNOME has the second display at double scale", two_displays(2, 1), 1, 2);
    bad |= beside("GNOME enlarges programs of X11 itself", two_displays(1, 1), 1, 1);
    bad |= beside("GNOME does not answer", NULL, 1, 1);
    lay("Xft.dpi:\t192\n", 2);
    return bad | beside("the second display counts for programs of X11", two_displays(2, 2), 1, 2);
}
