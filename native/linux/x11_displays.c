// The displays on X11: which one a window is on, where it has room, and what a see-through window is made of.
#include "desktop.h"
#include "x11.h"
#include <poll.h>
#include <xcb/randr.h>

static xcb_connection_t *x;
static xcb_screen_t *screen;
static bool has_monitors;

void bloodcast_x_open_displays(xcb_connection_t *to, xcb_screen_t *on) {
    x = to;
    screen = on;
    const xcb_query_extension_reply_t *there = xcb_get_extension_data(x, &xcb_randr_id);
    if (there && there->present) {
        xcb_randr_query_version_reply_t *got = xcb_randr_query_version_reply(x, xcb_randr_query_version(x, 1, 5), NULL);
        has_monitors = got && (got->major_version > 1 || got->minor_version >= 5);
        free(got);
    }
}

// What a see-through window is made of, or 0.
xcb_visualid_t bloodcast_x_see_through(void) {
    for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(screen); d.rem; xcb_depth_next(&d)) {
        for (xcb_visualtype_iterator_t v = xcb_depth_visuals_iterator(d.data); d.data->depth == 32 && v.rem; xcb_visualtype_next(&v)) if (v.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR && v.data->red_mask == 0xFF0000) return v.data->visual_id;
    }
    return 0;
}

// GNOME tells X11 where the pointer is only while that is over one of X11's own windows. But it puts a window that asks
// for no place on the display with the pointer. So we show it one that nobody sees, on a line of its own.
static void ask_gnome(int32_t *px, int32_t *py) {
    static uint64_t asked_at;
    static int32_t at_x, at_y;
    static bool told;
    uint64_t start = bloodcast_now_ns();
    // The palette asks more than once while it opens.
    if (!asked_at || start - asked_at > 300000000u) {
        xcb_visualid_t clear = bloodcast_x_see_through();
        xcb_connection_t *line = clear ? xcb_connect(NULL, NULL) : NULL;
        if (!line || xcb_connection_has_error(line)) {
            if (line) xcb_disconnect(line);
            return;
        }
        uint32_t probe = xcb_generate_id(line), colors = xcb_generate_id(line), type = bloodcast_x_atom("_NET_WM_WINDOW_TYPE_SPLASH"), never = 0;
        xcb_create_colormap(line, XCB_COLORMAP_ALLOC_NONE, colors, screen->root, clear);
        xcb_create_window(line, 32, probe, screen->root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, clear,
            XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, (uint32_t[]){ 0, 0, XCB_EVENT_MASK_STRUCTURE_NOTIFY, colors });
        xcb_change_property(line, XCB_PROP_MODE_REPLACE, probe, bloodcast_x_atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM, 32, 1, &type);
        // It never wants the keyboard.
        xcb_change_property(line, XCB_PROP_MODE_REPLACE, probe, bloodcast_x_atom("_NET_WM_USER_TIME"), XCB_ATOM_CARDINAL, 32, 1, &never);
        xcb_change_property(line, XCB_PROP_MODE_REPLACE, probe, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9, (uint32_t[9]){ 1, 0, 1 });
        xcb_map_window(line, probe);
        xcb_flush(line);
        bool mapped = false;
        told = false;
        // A busy GNOME takes most of a second. Without its answer the search opens on the display where it was last.
        for (uint64_t now = start; !told && now - start < 1000000000u && !xcb_connection_has_error(line); now = bloodcast_now_ns()) {
            xcb_generic_event_t *ev = xcb_poll_for_event(line);
            if (!ev) {
                poll(&(struct pollfd){ .fd = xcb_get_file_descriptor(line), .events = POLLIN }, 1, 20);
                continue;
            }
            uint8_t is = ev->response_type & 0x7F;
            mapped |= is == XCB_MAP_NOTIFY;
            // Where it was before it is shown says nothing.
            if (is == XCB_CONFIGURE_NOTIFY && mapped) {
                at_x = ((xcb_configure_notify_event_t *)ev)->x;
                at_y = ((xcb_configure_notify_event_t *)ev)->y;
                told = true;
            }
            free(ev);
        }
        xcb_disconnect(line);
        asked_at = bloodcast_now_ns();
    }
    if (told) *px = at_x, *py = at_y;
}

// The display that `w` is on. With none, or `at_pointer`, it is the one with the pointer.
bool bloodcast_x_display_of(Window *w, bool at_pointer, XBox *out, bool *primary) {
    int32_t px = 0, py = 0;
    xcb_randr_get_monitors_reply_t *all = has_monitors ? xcb_randr_get_monitors_reply(x, xcb_randr_get_monitors(x, screen->root, 1), NULL) : NULL;
    if (at_pointer || !((XWindow *)w->own)->mapped) {
        xcb_query_pointer_reply_t *p = xcb_query_pointer_reply(x, xcb_query_pointer(x, screen->root), NULL);
        if (p) px = p->root_x, py = p->root_y;
        free(p);
        if (bloodcast_wl() && all && all->nMonitors > 1) ask_gnome(&px, &py);
    } else {
        px = (int32_t)((w->x + w->w_pt / 2) * w->scale);
        py = (int32_t)((w->y + w->h_pt / 2) * w->scale);
    }
    *out = (XBox){ 0, 0, screen->width_in_pixels, screen->height_in_pixels };
    *primary = true;
    bool found = false;
    if (all) for (xcb_randr_monitor_info_iterator_t m = xcb_randr_get_monitors_monitors_iterator(all); m.rem; xcb_randr_monitor_info_next(&m)) {
        XBox b = { m.data->x, m.data->y, m.data->width, m.data->height };
        bool holds = px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h;
        if (!holds && (found || !m.data->primary)) continue;
        *out = b;
        *primary = m.data->primary;
        found = holds;
        if (holds) break;
    }
    free(all);
    return true;
}

// Draws it smaller for a display that it is too large for. Some window managers push a window aside until all of its
// shadow is on the display too.
void bloodcast_x_make_room(Window *w, XBox display, XBox on) {
    float scale = bloodcast_x_scale_at(display.x, display.y), by = bloodcast_shrink(w, (float)on.w / scale, (float)on.h / scale, true);
    if (by < 1 && bloodcast_x_supports("_GTK_FRAME_EXTENTS")) by = bloodcast_shrink(w, (float)on.w / scale, (float)on.h / scale, false);
    ((XWindow *)w->own)->shrink = by;
    bloodcast_window_sized(w, w->w_pt, w->h_pt, scale * by);
}

float bloodcast_x_shrink(const Window *w) { return ((XWindow *)w->own)->shrink; }

bool bloodcast_x_tell_display(Window *w, bool at_pointer, DisplayMetrics *out) {
    XBox all, room;
    bool primary;
    bloodcast_x_display_of(w, at_pointer, &all, &primary);
    room = all;
    size_t len;
    uint32_t desk = bloodcast_x_number(screen->root, "_NET_CURRENT_DESKTOP", XCB_ATOM_CARDINAL);
    uint32_t *work = bloodcast_x_property(screen->root, bloodcast_x_atom("_NET_WORKAREA"), XCB_ATOM_CARDINAL, &len);
    if (work && desk < len / 16u && len >= (desk + 1) * 16u) {
        int32_t *a = (int32_t *)work + desk * 4, right = a[0] + a[2], bottom = a[1] + a[3];
        XBox r = { a[0] > all.x ? a[0] : all.x, a[1] > all.y ? a[1] : all.y, 0, 0 };
        r.w = (right < all.x + all.w ? right : all.x + all.w) - r.x;
        r.h = (bottom < all.y + all.h ? bottom : all.y + all.h) - r.y;
        if (r.w > all.w / 2 && r.h > all.h / 2) room = r;
    }
    free(work);
    if (!((XWindow *)w->own)->mapped) bloodcast_x_make_room(w, all, room);
    float s = w->scale;
    *out = (DisplayMetrics){
        .frame = { all.x / s, all.y / s, all.w / s, all.h / s }, .visible = { room.x / s, room.y / s, room.w / s, room.h / s },
        .scale = s, .flags = primary ? DISPLAY_IS_PRIMARY : 0,
    };
    return true;
}
