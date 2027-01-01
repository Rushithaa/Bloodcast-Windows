// Other windows on X11. This one is their app and their window manager too, each on a connection of its own.
#include "../../native/linux/windows_x11.c"
#include <pthread.h>
#include "x_server.inc"
#include "../../native/charset.h"

xcb_atom_t bloodcast_x_atom(const char *name) {
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(server, xcb_intern_atom(server, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t atom = r->atom;
    free(r);
    return atom;
}
void *bloodcast_x_property(xcb_window_t w, xcb_atom_t name, xcb_atom_t type, size_t *len) {
    xcb_get_property_reply_t *r = xcb_get_property_reply(server, xcb_get_property(server, 0, w, name, type, 0, 65536), NULL);
    size_t n = r && r->type ? (size_t)xcb_get_property_value_length(r) : 0;
    char *out = r && r->type ? calloc(1, n + 1) : NULL;
    if (out) memcpy(out, xcb_get_property_value(r), n);
    if (len) *len = n;
    free(r);
    return out;
}
static xcb_window_t lead;
xcb_window_t bloodcast_target_window(void) { return lead; }

// --- The window manager: does what it is told, and puts `off` between where it is asked to put one and where it goes

static xcb_atom_t moves, states, closes, tall, wide, full;
static _Atomic int off, closed, filled;
static void *manage(void *ready) {
    xcb_connection_t *x = xcb_connect(NULL, NULL);
    xcb_change_window_attributes(x, top, XCB_CW_EVENT_MASK, (uint32_t[]){ XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT });
    free(xcb_get_input_focus_reply(x, xcb_get_input_focus(x), NULL));
    *(_Atomic bool *)ready = true;
    for (xcb_generic_event_t *ev; (ev = xcb_wait_for_event(x)); free(ev), xcb_flush(x)) {
        xcb_client_message_event_t *m = (void *)ev;
        if ((ev->response_type & 127) != XCB_CLIENT_MESSAGE) continue;
        uint32_t *d = m->data.data32;
        if (m->type == moves) xcb_configure_window(x, m->window, 15, (uint32_t[]){ d[1] + (uint32_t)off, d[2] + (uint32_t)off, d[3], d[4] });
        else if (m->type == closes) closed++;
        else if (m->type == states && d[1] == full) filled++;
        else if (m->type == states) xcb_change_property(x, XCB_PROP_MODE_REPLACE, m->window, states, XCB_ATOM_ATOM, 32, d[0] ? 2 : 0, (uint32_t[]){ wide, tall });
    }
    return NULL;
}

static xcb_window_t made(int16_t x, int16_t y, uint16_t w, uint16_t h) {
    xcb_window_t id = xcb_generate_id(server);
    xcb_create_window(server, 0, id, top, x, y, w, h, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, 0, XCB_CW_OVERRIDE_REDIRECT, (uint32_t[]){ 1 });
    return id;
}
static void set(xcb_window_t w, const char *name, xcb_atom_t type, const uint32_t *v, uint32_t n) { xcb_change_property(server, XCB_PROP_MODE_REPLACE, w, ATOM(name), type, 32, n, v); }
static void name(xcb_window_t w, const char *property, const char *text, uint32_t n) { xcb_change_property(server, XCB_PROP_MODE_REPLACE, w, ATOM(property), XCB_ATOM_STRING, 8, n, text); }
static bool box_is(struct box b, int64_t x, int64_t y, int64_t w, int64_t h) { return same(b, (struct box){ x, y, w, h }); }

int main(void) {
    alarm(50);
    open_server();
    moves = ATOM("_NET_MOVERESIZE_WINDOW"), states = ATOM("_NET_WM_STATE"), closes = ATOM("_NET_CLOSE_WINDOW");
    tall = ATOM("_NET_WM_STATE_MAXIMIZED_VERT"), wide = ATOM("_NET_WM_STATE_MAXIMIZED_HORZ"), full = ATOM("_NET_WM_STATE_FULLSCREEN");
    xcb_window_t a = made(100, 110, 300, 200), b = made(0, 0, 400, 300), bar = made(0, 0, 1000, 30), own = made(0, 0, 50, 50), dead = made(0, 0, 50, 50);
    xcb_destroy_window(server, dead);
    set(a, "_NET_FRAME_EXTENTS", XCB_ATOM_CARDINAL, (uint32_t[]){ 2, 3, 20, 4 }, 4);
    name(a, "WM_NAME", "caf\xE9", 4), name(a, "WM_CLASS", "editor\0Editor", 14);
    set(a, "_NET_WM_PID", XCB_ATOM_CARDINAL, (uint32_t[]){ 4711 }, 1);
    set(a, "WM_NORMAL_HINTS", XCB_ATOM_WM_SIZE_HINTS, (uint32_t[18]){ 48, 0, 0, 0, 0, 300, 200, 300, 200 }, 18);
    // Its own shadow is no part of it.
    set(b, "_GTK_FRAME_EXTENTS", XCB_ATOM_CARDINAL, (uint32_t[]){ 10, 10, 8, 12 }, 4);
    name(b, "WM_CLASS", "alone", 5);
    char long_title[402];
    for (int i = 0; i < 200; i++) memcpy(long_title + 2 * i, "\xC3\xA9", 2);
    long_title[400] = 0;
    name(b, "_NET_WM_NAME", long_title, 400);
    set(b, "_NET_WM_DESKTOP", XCB_ATOM_CARDINAL, (uint32_t[]){ 1 }, 1);
    set(b, "_NET_WM_STATE", XCB_ATOM_ATOM, (uint32_t[]){ ATOM("_NET_WM_STATE_HIDDEN"), full }, 2);
    set(bar, "_NET_WM_WINDOW_TYPE", XCB_ATOM_ATOM, (uint32_t[]){ ATOM("_NET_WM_WINDOW_TYPE_DOCK") }, 1);
    set(bar, "_NET_WM_STRUT_PARTIAL", XCB_ATOM_CARDINAL, (uint32_t[12]){ 0, 0, 30, 0, 0, 0, 0, 0, 0, 999, 0, 0 }, 12);
    set(own, "_NET_WM_PID", XCB_ATOM_CARDINAL, (uint32_t[]){ (uint32_t)getpid() }, 1);
    uint32_t list[] = { bar, b, own, dead, a };
    set(top, "_NET_CLIENT_LIST_STACKING", XCB_ATOM_WINDOW, list, 5), set(top, "_NET_CLIENT_LIST", XCB_ATOM_WINDOW, list, 5);

    static struct window all[5];
    struct box rooms[4];
    size_t room_count = 4, n = look(all, 5, rooms, &room_count);
    expect("x11: the windows come from the top down, without bars, our own and those that are gone", n == 2 && all[0].id == a && all[1].id == b);
    expect("x11: each with its frame and without its shadow", box_is(all[0].at, 98, 90, 305, 224) && box_is(all[1].at, 10, 8, 380, 280));
    expect("x11: its name, its app and its process", !strcmp(all[0].title, "caf\xC3\xA9") && !strcmp(all[0].app, "Editor") && all[0].pid == 4711 && !strcmp(all[1].app, "alone") && !all[1].pid && strlen(all[1].title) == 398 && is_utf8((unsigned char *)all[1].title, 398));
    expect("x11: and how it is", all[0].fixed && !all[0].full && !all[0].small && !all[0].away && !all[1].fixed && all[1].full && all[1].small && all[1].away);
    expect("x11: a bar keeps its place for itself", room_count == 1 && box_is(rooms[0], 0, 30, 1000, 770));
    lead = b;
    expect("x11: the one the palette was opened over leads", look(all, 5, rooms, &(size_t){ 4 }) == 2 && all[0].id == b && look(all, 1, rooms, &(size_t){ 4 }) == 1);

    _Atomic bool ready = false;
    pthread_t manager;
    pthread_create(&manager, NULL, manage, &ready);
    while (!ready) nap(5);
    struct box to = { 200, 200, 405, 324 };
    expect("x11: one is moved with its frame", move(a, &to) && box_is(to, 200, 200, 405, 324));
    off = 7;
    to = (struct box){ 300, 100, 305, 224 };
    expect("x11: also by a window manager that counts from elsewhere", move(a, &to) && box_is(to, 300, 100, 305, 224));
    off = 0;
    expect("x11: one is maximized", act(a, ACT_MAXIMIZE) && is_maximized(a));
    to = (struct box){ 50, 60, 305, 224 };
    expect("x11: and is no longer when it is moved", move(a, &to) && !is_maximized(a) && box_is(to, 50, 60, 305, 224));
    expect("x11: one is asked to close, and to fill the screen", act(a, ACT_CLOSE) && act(a, ACT_FULL));
    for (int i = 0; i < 200 && !(closed && filled); i++) nap(5);
    expect("x11: and hears it once", closed == 1 && filled == 1);
    to = (struct box){ 0, 0, 4, 4 };
    expect("x11: nothing is made smaller than its frame", !move(a, &to));
    expect("x11: one that is gone is left alone", !act(dead, ACT_CLOSE) && !move(dead, &(struct box){ 0, 0, 300, 300 }));
    return failed != 0;
}
