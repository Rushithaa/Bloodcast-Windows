// Reads a large clipboard offered in pieces on X11, and refuses one that is longer than allowed.
#include "../../native/linux/clipboard.c"
#include <wayland-protocols.inc>
#include <assert.h>

static xcb_connection_t *conn;
static xcb_window_t helper, owner_window;
static xcb_atom_t clipboard_atom, prop_atom, text_atom, incr_atom;
static uint8_t *long_text;
static size_t long_len, sent;
static bool sending;

xcb_connection_t *bloodcast_x(void) { return conn; }
xcb_window_t bloodcast_x_helper(void) { return helper; }
void bloodcast_x_event(xcb_generic_event_t *ev) {
    uint8_t type = ev->response_type & 0x7F;
    if (type == XCB_SELECTION_REQUEST) {
        xcb_selection_request_event_t *r = (void *)ev;
        xcb_atom_t prop = r->property == XCB_ATOM_NONE ? r->target : r->property;
        uint32_t size = (uint32_t)long_len;
        xcb_change_property(conn, XCB_PROP_MODE_REPLACE, r->requestor, prop, incr_atom, 32, 1, &size);
        sending = true, sent = 0;
        xcb_selection_notify_event_t done = { .response_type = XCB_SELECTION_NOTIFY, .time = r->time, .requestor = r->requestor,
            .selection = r->selection, .target = r->target, .property = prop };
        xcb_send_event(conn, 0, r->requestor, 0, (const char *)&done);
        xcb_flush(conn);
    } else if (type == XCB_PROPERTY_NOTIFY) {
        xcb_property_notify_event_t *p = (void *)ev;
        if (!sending || p->state != XCB_PROPERTY_DELETE || p->window != helper) return;
        size_t n = long_len - sent < 600 ? long_len - sent : 600;
        xcb_change_property(conn, XCB_PROP_MODE_REPLACE, helper, prop_atom, text_atom, 8, (uint32_t)n, long_text + sent);
        sent += n;
        if (!n) sending = false;
        xcb_flush(conn);
    }
}
xcb_atom_t bloodcast_x_atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, (uint16_t)strlen(name), name), NULL);
    assert(r);
    xcb_atom_t atom = r->atom;
    free(r);
    return atom;
}
void *bloodcast_x_property(xcb_window_t w, xcb_atom_t prop, xcb_atom_t type, size_t *len) {
    if (len) *len = 0;
    xcb_get_property_reply_t *r = xcb_get_property_reply(conn, xcb_get_property(conn, 0, w, prop, type, 0, 0x10000), NULL);
    if (!r) return NULL;
    int n = xcb_get_property_value_length(r);
    uint8_t *out = malloc((size_t)n + 1);
    assert(out);
    if (n) memcpy(out, xcb_get_property_value(r), (size_t)n);
    out[n] = 0;
    if (len) *len = (size_t)n;
    free(r);
    return out;
}

static void intern_all(void) {
    clipboard_atom = bloodcast_x_atom("CLIPBOARD");
    prop_atom = bloodcast_x_atom("BLOODCAST_CLIP");
    text_atom = bloodcast_x_atom("UTF8_STRING");
    incr_atom = bloodcast_x_atom("INCR");
}

struct wl_display *bloodcast_wl(void) { return NULL; }
void *bloodcast_wl_bind_as(const char *name, const struct wl_interface *interface, uint32_t version) { return (void)name, (void)interface, (void)version, NULL; }
void *bloodcast_wl_bind(const struct wl_interface *interface, uint32_t version) { return (void)interface, (void)version, NULL; }
struct wl_seat *bloodcast_wl_seat(void) { return NULL; }
void bloodcast_x_listen(bool (*heard)(xcb_generic_event_t *)) { (void)heard; }
xcb_timestamp_t bloodcast_x_time(void) { return XCB_CURRENT_TIME; }
char *bloodcast_transfer(const char *paths) { return (void)paths, NULL; }
uint8_t *bloodcast_as_png(int file, size_t *len) {
    (void)file;
    nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
    return *len = 3, (uint8_t *)strdup("png");
}

// Something else that is copied while the PNG is made stays as it is.
static bool stays(const char *bytes, size_t len) {
    char dir[] = "/tmp/bloodcast-kept-XXXXXX";
    assert(mkdtemp(dir));
    char *path = bloodcast_format("%s/a", dir), *name = bloodcast_format("%s\na", dir);
    FILE *f = fopen(path, "w");
    assert(f);
    fwrite(bytes, 1, len, f), fclose(f);
    bloodcast_kept_copy((const uint8_t *)name, strlen(name));
    HOST(clipboard_write)(0, (const uint8_t *)"text", 4);
    for (int i = 0; i < 15; i++) bloodcast_pump(20);
    remove(path), rmdir(dir);
    free(path), free(name);
    return part_count == 1 && !strcmp(parts[0].kind, TEXT);
}

// What a picture of an extension is offered as. Nobody asks for it here.
static bool offers(const char *bytes, size_t len, const char *first, int count) {
    char dir[] = "/tmp/bloodcast-kept-XXXXXX";
    assert(mkdtemp(dir));
    char *path = bloodcast_format("%s/a", dir), *name = bloodcast_format("%s\na", dir);
    FILE *f = fopen(path, "w");
    assert(f);
    fwrite(bytes, 1, len, f), fclose(f);
    bloodcast_kept_copy((const uint8_t *)name, strlen(name));
    // The window goes on meanwhile.
    bool waited = part_count != 1;
    int64_t stamp = bloodcast_clipboard_stamp();
    for (int i = 0; i < 100 && part_count < (size_t)count; i++) bloodcast_pump(20);
    bool good = !waited && bloodcast_clipboard_stamp() == stamp && part_count == (size_t)count && !strcmp(parts[0].kind, first) && (count == 1 || !strcmp(parts[1].kind, PNG));
    remove(path), rmdir(dir);
    free(path), free(name);
    return good;
}

int main(void) {
    int screen_number = 0;
    conn = xcb_connect(NULL, &screen_number);
    assert(conn && !xcb_connection_has_error(conn));
    intern_all();
    xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(conn)).data;
    helper = xcb_generate_id(conn);
    owner_window = xcb_generate_id(conn);
    uint32_t mask = XCB_CW_EVENT_MASK, events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, helper, screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, mask, &events);
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, owner_window, screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, 0, NULL);
    xcb_set_selection_owner(conn, owner_window, clipboard_atom, XCB_CURRENT_TIME);
    xcb_flush(conn);

    long_len = 1500;
    long_text = malloc(long_len);
    assert(long_text);
    for (size_t i = 0; i < long_len; i++) long_text[i] = (uint8_t)('a' + i % 26);
    size_t len = 0;
    bool too_much = false;
    uint8_t *out = x_read(clipboard_atom, text_atom, 1000, &len, &too_much);
    bool refused_flag = out == NULL && too_much;
    printf("%s clipboard: a long text in pieces that does not fit is refused with its mark\n", refused_flag ? "ok  " : "FAIL");
    free(out);

    out = x_read(clipboard_atom, text_atom, 1000, &len, NULL);
    bool refused = out == NULL && len == 0;
    printf("%s clipboard: the same without a mark is refused too\n", refused ? "ok  " : "FAIL");
    free(out);

    out = x_read(clipboard_atom, text_atom, 2000, &len, NULL);
    bool whole = out && len == long_len && !memcmp(out, long_text, long_len);
    printf("%s clipboard: one that fits in pieces is whole\n", whole ? "ok  " : "FAIL");
    free(out);

    static const char jpeg[40] = "\377\330\377", png[40] = "\211PNG\r\n\032\n";
    bool both = offers(jpeg, sizeof jpeg, "image/jpeg", 2) && offers(png, sizeof png, PNG, 1);
    bool kept = stays(jpeg, sizeof jpeg);
    printf("%s clipboard: what is copied next stays as it is\n", kept ? "ok  " : "FAIL");
    printf("%s clipboard: a picture of an extension is offered as a PNG too\n", both ? "ok  " : "FAIL");

    xcb_disconnect(conn);
    free(long_text);
    return !(refused_flag && refused && whole && both && kept);
}
