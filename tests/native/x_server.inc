// The X server of a test, as the files of native/linux know it.
#include <unistd.h>

static int failed;
static void expect(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

static xcb_connection_t *server;
static xcb_window_t top;
static void open_server(void) {
    server = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(server)) puts("FAIL no X server"), exit(1);
    top = xcb_setup_roots_iterator(xcb_get_setup(server)).data->root;
}
xcb_connection_t *bloodcast_x(void) { return server; }
xcb_window_t bloodcast_x_root(void) { return top; }
// What the server finds fault with comes as an event without a type.
__attribute__((unused)) static bool faults(void) {
    bool any = false;
    free(xcb_get_input_focus_reply(server, xcb_get_input_focus(server), NULL));
    for (xcb_generic_event_t *ev; (ev = xcb_poll_for_event(server)); free(ev)) any |= !ev->response_type;
    return any;
}
