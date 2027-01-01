// The windows that a compositor tells of, and the orders it gets for them. What would go to the compositor is noted here.
#include "../../native/linux/windows_wlr.c"
#include <stdarg.h>
#include "../../native/charset.h"

static int failed;
static void expect(const char *what, bool ok) { printf("%s wlr: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

static struct toplevel there[3];
static size_t count;
size_t bloodcast_toplevels(struct toplevel *out, size_t most) {
    size_t n = count < most ? count : most;
    memcpy(out, there, n * sizeof *out);
    return n;
}
struct wl_seat *bloodcast_wl_seat(void) { return NULL; }
struct wl_display *bloodcast_wl(void) { return NULL; }
int wl_display_flush(struct wl_display *d) { (void)d; return 0; }
uint32_t wl_proxy_get_version(struct wl_proxy *p) { (void)p; return 3; }

static uint32_t orders[8];
static struct wl_proxy *to;
static size_t given;
struct wl_proxy *wl_proxy_marshal_flags(struct wl_proxy *p, uint32_t what, const struct wl_interface *i, uint32_t version, uint32_t flags, ...) {
    (void)i, (void)version, (void)flags;
    orders[given++] = what, to = p;
    return NULL;
}

// Whether `what` for the window `id` gives these orders, to that window.
static bool gives(uint64_t id, enum act what, size_t n, uint32_t first, uint32_t second) {
    given = 0, to = NULL;
    bool done = act(id, what);
    return done == (n > 0) && given == n && (!n || (orders[0] == first && to == (struct wl_proxy *)there[id - 1].handle)) && (n < 2 || orders[1] == second);
}

int main(void) {
    char long_title[1000];
    for (int i = 0; i < 499; i++) memcpy(long_title + 2 * i, "\xC3\xA9", 2);
    long_title[998] = 0;
    there[0] = (struct toplevel){ (void *)0x10, 1, "Notes", "org.example.Notes", false, true, false };
    there[1] = (struct toplevel){ (void *)0x20, 2, long_title, NULL, true, false, true };
    there[2] = (struct toplevel){ (void *)0x30, 3, NULL, "gone", false, false, false };
    count = 2;
    static struct window all[4];
    struct box rooms[2];
    size_t room_count = 2;
    expect("each window is there with what is known of it", look(all, 4, rooms, &room_count) == 2 && !room_count && all[0].id == 1 && !strcmp(all[0].title, "Notes") && !strcmp(all[0].app, "org.example.Notes") && all[0].full && !all[0].small && !all[0].child);
    expect("also one without a name and with too long a title", all[1].small && all[1].child && !*all[1].app && strlen(all[1].title) == 398 && is_utf8((unsigned char *)all[1].title, 398));
    expect("no more than there is room for", look(all, 1, rooms, &room_count) == 1);
    expect("one comes to the front, and one that is minimized comes back first", gives(1, ACT_RAISE, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_ACTIVATE, 0) && gives(2, ACT_RAISE, 2, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_UNSET_MINIMIZED, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_ACTIVATE));
    expect("full screen goes on and off", gives(1, ACT_FULL, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_UNSET_FULLSCREEN, 0) && gives(2, ACT_FULL, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_SET_FULLSCREEN, 0));
    expect("the others are what they say", gives(1, ACT_CLOSE, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_CLOSE, 0) && gives(1, ACT_MINIMIZE, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_SET_MINIMIZED, 0) && gives(1, ACT_SHOW, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_UNSET_MINIMIZED, 0) && gives(1, ACT_MAXIMIZE, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_SET_MAXIMIZED, 0) && gives(1, ACT_BACK, 1, ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_UNSET_MAXIMIZED, 0));
    expect("a window that is gone gets none", gives(3, ACT_CLOSE, 0, 0, 0));
    return failed != 0;
}
