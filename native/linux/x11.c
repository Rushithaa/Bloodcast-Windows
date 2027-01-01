// Windows, keys and the pointer on X11. GNOME's Wayland gives an app no say in where its window goes, so there the
// palette comes through Xwayland and this file too.
#include "desktop.h"
#include "hotkeys.h"
#include "icons.h"
#include "x11.h"
#include <math.h>
#include <unistd.h>
#include <xcb/randr.h>
#include <xcb/xcb_icccm.h>
#include <xcb/xfixes.h>
#include <xcb/xinput.h>

static xcb_connection_t *x;
static xcb_screen_t *screen;
static xcb_window_t helper;
static xcb_window_t under; // see `watch_clicks`
static bool dismissed;
static uint8_t fixes_event, input_opcode;
static uint16_t master_pointer; // the one that pressed last
static double pressed_x, pressed_y; // where on the screen
static uint32_t held; // the key that is down, to tell a repeat from a press
static bool (*listeners[8])(xcb_generic_event_t *);
static int listener_count;

// --- The server

xcb_window_t bloodcast_x_root(void) { return screen ? screen->root : 0; }
xcb_window_t bloodcast_x_helper(void) { return helper; }

xcb_atom_t bloodcast_x_atom(const char *name) {
    static struct { char *name; xcb_atom_t atom; } known[96];
    int i = 0;
    for (; i < 96 && known[i].name; i++) if (!strcmp(known[i].name, name)) return known[i].atom;
    xcb_intern_atom_reply_t *got = xcb_intern_atom_reply(x, xcb_intern_atom(x, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t atom = got ? got->atom : XCB_ATOM_NONE;
    free(got);
    if (i < 96) {
        known[i].name = strdup(name);
        known[i].atom = atom;
    }
    return atom;
}

void *bloodcast_x_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, size_t *len) {
    if (len) *len = 0;
    if (!x || !window) return NULL;
    Text t = {};
    for (uint32_t at = 0;;) {
        xcb_get_property_reply_t *got = xcb_get_property_reply(x, xcb_get_property(x, 0, window, property, type, at, 65536), NULL);
        if (!got || got->type == XCB_ATOM_NONE) {
            free(got);
            break;
        }
        int n = xcb_get_property_value_length(got);
        bloodcast_add_bytes(&t, xcb_get_property_value(got), (size_t)n);
        uint32_t left = got->bytes_after;
        free(got);
        if (!left || !n) break;
        at += (uint32_t)n / 4;
    }
    if (len) *len = t.len;
    return t.data;
}

uint32_t bloodcast_x_number(xcb_window_t window, const char *name, xcb_atom_t type) {
    size_t len;
    uint32_t *got = bloodcast_x_property(window, bloodcast_x_atom(name), type, &len);
    uint32_t v = got && len >= 4 ? got[0] : 0;
    free(got);
    return v;
}

bool bloodcast_x_supports(const char *name) {
    size_t len;
    xcb_atom_t *all = bloodcast_x_property(bloodcast_x_root(), bloodcast_x_atom("_NET_SUPPORTED"), XCB_ATOM_ATOM, &len), want = bloodcast_x_atom(name);
    bool found = false;
    for (size_t i = 0; all && i < len / 4; i++) found |= all[i] == want;
    free(all);
    return found;
}

static bool managed(void) { return bloodcast_x_number(screen->root, "_NET_SUPPORTING_WM_CHECK", XCB_ATOM_WINDOW) != 0; }

// Whether windows can be see-through: somebody owns the selection that says so.
static bool composited(void) {
    char name[24];
    snprintf(name, sizeof name, "_NET_WM_CM_S%d", 0);
    xcb_get_selection_owner_reply_t *got = xcb_get_selection_owner_reply(x, xcb_get_selection_owner(x, bloodcast_x_atom(name)), NULL);
    bool there = got && got->owner;
    free(got);
    return there;
}

void bloodcast_x_tell(xcb_window_t window, const char *type, uint32_t a, uint32_t b, uint32_t c) {
    xcb_client_message_event_t ev = { .response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = window, .type = bloodcast_x_atom(type), .data.data32 = { a, b, c, 1 } };
    xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, (const char *)&ev);
    xcb_flush(x);
}

// One message about the start of an app, as the desktops expect it: cut into pieces, with a zero after the last.
static void tell_of_start(const char *message) {
    size_t len = strlen(message) + 1;
    for (size_t at = 0; at < len; at += 20) {
        xcb_client_message_event_t ev = { .response_type = XCB_CLIENT_MESSAGE, .format = 8, .window = helper, .type = bloodcast_x_atom(at ? "_NET_STARTUP_INFO" : "_NET_STARTUP_INFO_BEGIN") };
        memcpy(ev.data.data8, message + at, len - at < 20 ? len - at : 20);
        xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_PROPERTY_CHANGE, (const char *)&ev);
    }
    xcb_flush(x);
}

static void start_over(void *id) {
    char *message = bloodcast_format("remove: ID=%s", (char *)id);
    tell_of_start(message);
    free(message);
    free(id);
}

// Tells the desktop that an app gets the word `id`. GNOME lets a running one come to the front only with one it knows,
// and the pointer waits until the app has used it, or for `ms`.
void bloodcast_x_announce(const char *id, uint32_t ms) {
    char *message = bloodcast_format("new: ID=%s NAME=Bloodcast SCREEN=0", id);
    tell_of_start(message);
    free(message);
    bloodcast_after(ms, start_over, strdup(id));
}

static bool process(void);

xcb_timestamp_t bloodcast_x_time(void) {
    // Appending nothing to a property brings an event with the time.
    xcb_change_property(x, XCB_PROP_MODE_APPEND, helper, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, 0, NULL);
    xcb_flush(x);
    static xcb_generic_event_t *kept[64];
    int count = 0;
    xcb_timestamp_t time = XCB_CURRENT_TIME;
    for (xcb_generic_event_t *ev; !time && count < 64 && (ev = xcb_wait_for_event(x));) {
        xcb_property_notify_event_t *got = (void *)ev;
        if ((ev->response_type & 0x7F) == XCB_PROPERTY_NOTIFY && got->window == helper && got->atom == XCB_ATOM_WM_NAME) {
            time = got->time;
            free(ev);
        } else kept[count++] = ev;
    }
    for (int i = 0; i < count; i++) {
        bloodcast_x_event(kept[i]);
        free(kept[i]);
    }
    return time;
}

void bloodcast_x_listen(bool (*heard)(xcb_generic_event_t *)) {
    if (listener_count == 8) abort();
    listeners[listener_count++] = heard;
}

// --- The pointer. XInput tells how far a touchpad scrolled; the old way only knows whole notches.

typedef struct { uint16_t device, axis; bool across; double step, last; bool known; } Wheel;
static Wheel wheels[16];
static int wheel_count;

static double real(xcb_input_fp3232_t v) { return v.integral + v.frac / 4294967296.0; }

static void read_wheels(void) {
    wheel_count = 0;
    xcb_input_xi_query_device_reply_t *all = xcb_input_xi_query_device_reply(x, xcb_input_xi_query_device(x, XCB_INPUT_DEVICE_ALL), NULL);
    if (!all) return;
    for (xcb_input_xi_device_info_iterator_t d = xcb_input_xi_query_device_infos_iterator(all); d.rem; xcb_input_xi_device_info_next(&d)) {
        for (xcb_input_device_class_iterator_t c = xcb_input_xi_device_info_classes_iterator(d.data); c.rem; xcb_input_device_class_next(&c)) {
            if (c.data->type != XCB_INPUT_DEVICE_CLASS_TYPE_SCROLL || wheel_count == 16) continue;
            xcb_input_scroll_class_t *s = (void *)c.data;
            wheels[wheel_count++] = (Wheel){ d.data->deviceid, s->number, s->scroll_type == XCB_INPUT_SCROLL_TYPE_HORIZONTAL, real(s->increment), 0, false };
        }
    }
    free(all);
}

static void open_pointer(void) {
    const xcb_query_extension_reply_t *there = xcb_get_extension_data(x, &xcb_input_id);
    if (!there || !there->present) return;
    xcb_input_xi_query_version_reply_t *got = xcb_input_xi_query_version_reply(x, xcb_input_xi_query_version(x, 2, 2), NULL);
    if (got && got->major_version >= 2) input_opcode = there->major_opcode;
    free(got);
    if (input_opcode) read_wheels();
}

static Window *window_with(xcb_window_t id) {
    for (Window **w = bloodcast_windows(); *w; w++) if ((*w)->with == &bloodcast_x11 && ((XWindow *)(*w)->own)->id == id) return *w;
    return NULL;
}

static float inside(const Window *w, double px) { return (float)(px / w->scale) - w->margin_pt; }

static void moved(Window *w);
static void landed(void *window) {
    Window *w = window;
    ((XWindow *)w->own)->landed = 0;
    moved(w);
}

static void button(Window *w, bool down, uint32_t which, double px, double py) {
    XWindow *own = w->own;
    if (which == 1 && !down && bloodcast_carries(w)) {
        // The window manager has the last word on where it is let go, but takes a moment.
        bloodcast_cancel(own->landed);
        own->landed = bloodcast_after(200, landed, w);
    }
    uint32_t mods = bloodcast_keyboard_mods(bloodcast_x_keyboard());
    float px_pt = inside(w, px), py_pt = inside(w, py);
    if (which >= 1 && which <= 3) bloodcast_push_point(w, down ? EV_DOWN : EV_UP, mods | (which == 3 ? BUTTON_RIGHT : which == 2 ? BUTTON_MIDDLE : 0), px_pt, py_pt);
    else if (which >= 4 && which <= 7 && down) {
        bloodcast_push_point(w, EV_MOVE, mods, px_pt, py_pt);
        float by = which == 4 || which == 6 ? 48.0f : -48.0f;
        bloodcast_push_wheel(w, mods, which > 5 ? by : 0, which > 5 ? 0 : by);
    }
}

// Whether the palette lost the keyboard to a click elsewhere, though X11 may still give it the keys.
bool bloodcast_x_dismissed(void) { return dismissed; }
void bloodcast_dismiss(Window *w) {
    dismissed = true;
    bloodcast_set_focus(w, false);
}

// A click that is not on the palette closes it.
static void clicked_somewhere(void) {
    for (Window **w = bloodcast_windows(); *w; w++) {
        XWindow *own = (*w)->own;
        if ((*w)->with != &bloodcast_x11 || ((*w)->kind & WINDOW_KIND_MASK) != WINDOW_PANEL || !own->mapped) continue;
        xcb_query_pointer_reply_t *at = xcb_query_pointer_reply(x, xcb_query_pointer(x, own->id), NULL);
        float left = at ? inside(*w, at->win_x) : 0, top = at ? inside(*w, at->win_y) : 0;
        if (at && (left < 0 || top < 0 || left >= (*w)->w_pt || top >= (*w)->h_pt)) bloodcast_dismiss(*w);
        free(at);
    }
}

// Moves the palette along, if that is what the pointer does. Both are points of the whole screen, so it doesn't matter
// how far the palette has got already.
static bool carried(Window *w, double root_x, double root_y) {
    if (!bloodcast_carries(w)) return false;
    XWindow *own = w->own;
    // Only to whole pixels, which is all that X11 knows.
    bloodcast_carry_to(w, own->from_x + (float)round(root_x - pressed_x) / w->scale, own->from_y + (float)round(root_y - pressed_y) / w->scale);
    return true;
}

static void pointer_event(xcb_generic_event_t *ev) {
    xcb_ge_generic_event_t *ge = (void *)ev;
    if (ge->event_type == XCB_INPUT_DEVICE_CHANGED || ge->event_type == XCB_INPUT_HIERARCHY) {
        read_wheels();
        return;
    }
    if (ge->event_type == XCB_INPUT_ENTER || ge->event_type == XCB_INPUT_LEAVE) {
        xcb_input_enter_event_t *e = (void *)ev;
        Window *w = window_with(e->event);
        // What was scrolled elsewhere is not for us.
        for (int i = 0; i < wheel_count; i++) wheels[i].known = false;
        if (w) bloodcast_over(w, ge->event_type == XCB_INPUT_ENTER, inside(w, e->event_x / 65536.0), inside(w, e->event_y / 65536.0));
        return;
    }
    if (ge->event_type == XCB_INPUT_RAW_BUTTON_PRESS) {
        // The wheel is four of the buttons.
        if (((xcb_input_raw_button_press_event_t *)ev)->detail <= 3) clicked_somewhere();
        return;
    }
    if (ge->event_type != XCB_INPUT_MOTION && ge->event_type != XCB_INPUT_BUTTON_PRESS && ge->event_type != XCB_INPUT_BUTTON_RELEASE) return;
    xcb_input_button_press_event_t *b = (void *)ev; // a motion looks the same
    Window *w = window_with(b->event);
    if (!w) return;
    double px = b->event_x / 65536.0, py = b->event_y / 65536.0;
    if (ge->event_type != XCB_INPUT_MOTION) {
        master_pointer = b->deviceid;
        if (ge->event_type == XCB_INPUT_BUTTON_PRESS && b->detail == 1) pressed_x = b->root_x / 65536.0, pressed_y = b->root_y / 65536.0;
        // The wheel comes as a button too, for those who don't know better.
        if (!(b->flags & XCB_INPUT_POINTER_EVENT_FLAGS_POINTER_EMULATED)) button(w, ge->event_type == XCB_INPUT_BUTTON_PRESS, b->detail, px, py);
        return;
    }
    if (carried(w, b->root_x / 65536.0, b->root_y / 65536.0)) return;
    uint32_t mods = bloodcast_keyboard_mods(bloodcast_x_keyboard());
    bloodcast_push_point(w, EV_MOVE, mods, inside(w, px), inside(w, py));
    bloodcast_over(w, true, inside(w, px), inside(w, py));
    const uint32_t *mask = xcb_input_button_press_valuator_mask(b);
    const xcb_input_fp3232_t *value = xcb_input_button_press_axisvalues(b);
    float dx = 0, dy = 0;
    bool whole = true;
    for (uint32_t axis = 0; axis < b->valuators_len * 32u; axis++) {
        if (!(mask[axis / 32] & 1u << axis % 32)) continue;
        double at = real(*value++);
        for (int i = 0; i < wheel_count; i++) {
            Wheel *s = &wheels[i];
            if (s->device != b->sourceid || s->axis != axis || s->step == 0) continue;
            double notches = s->known ? (at - s->last) / s->step : 0;
            s->last = at;
            s->known = true;
            if (fabs(notches) > 20) continue; // It was set to something else, not scrolled.
            whole &= notches == round(notches);
            if (s->across) dx -= (float)notches * 48.0f;
            else dy -= (float)notches * 48.0f;
        }
    }
    if (dx != 0 || dy != 0) bloodcast_push_wheel(w, mods | (whole ? 0 : WHEEL_PRECISE), dx, dy);
}

// --- Windows

static uint32_t px(const Window *w, float pt) { return (uint32_t)lroundf(pt * w->scale); }

static void set_atoms(xcb_window_t id, const char *name, const char *const *values, uint32_t count) {
    xcb_atom_t all[8];
    for (uint32_t i = 0; i < count; i++) all[i] = bloodcast_x_atom(values[i]);
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, id, bloodcast_x_atom(name), XCB_ATOM_ATOM, 32, count, all);
}

static void set_numbers(xcb_window_t id, const char *name, xcb_atom_t type, const uint32_t *values, uint32_t count) {
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, id, bloodcast_x_atom(name), type, 32, count, values);
}

// The rectangles that make up one with round corners, in pixels from the window's corner.
static uint32_t round_box(const Window *w, xcb_rectangle_t *out, uint32_t cap) {
    int32_t m = (int32_t)px(w, w->margin_pt), full_w = (int32_t)px(w, w->w_pt), full_h = (int32_t)px(w, w->h_pt);
    int32_t r = w->look.panel_radius > 0 ? (int32_t)px(w, w->look.panel_radius) : 0;
    if ((uint32_t)(2 * r + 1) > cap) r = (int32_t)(cap - 1) / 2;
    uint32_t n = 0;
    out[n++] = (xcb_rectangle_t){ (int16_t)m, (int16_t)(m + r), (uint16_t)full_w, (uint16_t)(full_h - 2 * r) };
    for (int32_t i = 0; i < r; i++) {
        double up = r - i - 0.5;
        int32_t in = (int32_t)lround(r - sqrt(r * (double)r - up * up));
        out[n++] = (xcb_rectangle_t){ (int16_t)(m + in), (int16_t)(m + i), (uint16_t)(full_w - 2 * in), 1 };
        out[n++] = (xcb_rectangle_t){ (int16_t)(m + in), (int16_t)(m + full_h - 1 - i), (uint16_t)(full_w - 2 * in), 1 };
    }
    return n;
}

// Clicks beside the palette, on its shadow, go to what is below. Without see-through windows the corners are cut.
static void shape(Window *w) {
    XWindow *own = w->own;
    xcb_rectangle_t all[513];
    uint32_t n = round_box(w, all, 513);
    xcb_xfixes_region_t region = xcb_generate_id(x);
    xcb_xfixes_create_region(x, region, n, all);
    xcb_xfixes_set_window_shape_region(x, own->id, XCB_SHAPE_SK_INPUT, 0, 0, region);
    if (!w->on.alpha) xcb_xfixes_set_window_shape_region(x, own->id, XCB_SHAPE_SK_BOUNDING, 0, 0, region);
    xcb_xfixes_destroy_region(x, region);
    uint32_t m = px(w, w->margin_pt), edges[4] = { m, m, m, m };
    set_numbers(own->id, "_GTK_FRAME_EXTENTS", XCB_ATOM_CARDINAL, edges, 4);
}

static void place(Window *w) {
    XWindow *own = w->own;
    uint32_t full_w = px(w, w->w_pt + 2 * w->margin_pt), full_h = px(w, w->h_pt + 2 * w->margin_pt);
    int32_t at_x = (int32_t)lroundf((w->x - w->margin_pt) * w->scale), at_y = (int32_t)lroundf((w->y - w->margin_pt) * w->scale);
    xcb_size_hints_t hints = {};
    if (w->placed) {
        xcb_icccm_size_hints_set_position(&hints, 1, at_x, at_y);
        // The window manager is to put it there and not where it thinks best.
        xcb_icccm_size_hints_set_win_gravity(&hints, XCB_GRAVITY_STATIC);
    }
    xcb_icccm_size_hints_set_size(&hints, 1, (int32_t)full_w, (int32_t)full_h);
    // So is one that may not get any smaller than it is.
    bool fixed = (w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL || (w->min_w >= w->w_pt && w->min_h >= w->h_pt);
    uint32_t min_w = fixed ? full_w : px(w, w->min_w + 2 * w->margin_pt), min_h = fixed ? full_h : px(w, w->min_h + 2 * w->margin_pt);
    xcb_icccm_size_hints_set_min_size(&hints, (int32_t)min_w, (int32_t)min_h);
    if (fixed) xcb_icccm_size_hints_set_max_size(&hints, (int32_t)full_w, (int32_t)full_h);
    xcb_icccm_set_wm_normal_hints(x, own->id, &hints);
    uint32_t values[4] = { (uint32_t)at_x, (uint32_t)at_y, full_w, full_h };
    if (w->placed) xcb_configure_window(x, own->id, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values);
    else xcb_configure_window(x, own->id, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, values + 2);
    if (w->gpu) bloodcast_gpu_place(w->gpu, NULL, w->x * w->scale, w->y * w->scale, 1);
}

static void set_panel_states(const Window *w) {
    static const char *const states[] = { "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", "_NET_WM_STATE_STICKY", "_NET_WM_STATE_FULLSCREEN" };
    // The opening covers the desktop's bars too. Otherwise some window managers move it out of their way.
    bool stage = w->kind & WINDOW_STAGE;
    xcb_window_t id = ((XWindow *)w->own)->id;
    set_atoms(id, "_NET_WM_STATE", states, stage ? 5 : 4);
    // The desktop shows through it, so the compositor has to go on.
    if (stage) set_numbers(id, "_NET_WM_BYPASS_COMPOSITOR", XCB_ATOM_CARDINAL, (uint32_t[]){ 2 }, 1);
}

static uint32_t depth_of(xcb_visualid_t visual) {
    for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(screen); d.rem; xcb_depth_next(&d)) {
        for (xcb_visualtype_iterator_t v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v)) if (v.data->visual_id == visual) return d.data->depth;
    }
    return 0;
}

bool bloodcast_x_place(float *scale, xcb_rectangle_t *on, xcb_visualid_t *visual, uint8_t *depth) {
    XBox all;
    bool primary;
    bloodcast_x_display_of(NULL, true, &all, &primary);
    *scale = bloodcast_x_scale_at(all.x, all.y);
    *on = (xcb_rectangle_t){ (int16_t)all.x, (int16_t)all.y, (uint16_t)all.w, (uint16_t)all.h };
    *visual = screen->root_visual;
    *depth = screen->root_depth;
    xcb_visualid_t clear = composited() ? bloodcast_x_see_through() : 0;
    if (!clear) return false;
    *visual = clear;
    *depth = 32;
    return true;
}

static void x_rename(Window *w) {
    XWindow *own = w->own;
    uint32_t len = (uint32_t)strlen(w->title);
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, own->id, bloodcast_x_atom("_NET_WM_NAME"), bloodcast_x_atom("UTF8_STRING"), 8, len, w->title);
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, own->id, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, len, w->title);
}

// The icon of a window, for the bars that do not look for the one of its app. All sizes go up at once and take the place of what is
// there: a window manager may have put an icon of its own on a window that came without one.
static const uint32_t icon_sides[] = { 32, 48, 128 };
enum { ICON_SIDES = sizeof icon_sides / sizeof *icon_sides };
typedef struct { xcb_window_t id; uint32_t left, count, all[]; } Icons;
typedef struct { Icons *of; uint32_t side; } IconSize;

static void icon_came(void *data, const uint8_t *rgba) {
    IconSize *size = data;
    Icons *of = size->of;
    if (rgba) {
        uint32_t *to = of->all + of->count, pixels = size->side * size->side;
        *to++ = size->side, *to++ = size->side;
        for (uint32_t i = 0; i < pixels; i++, rgba += 4) *to++ = (uint32_t)rgba[3] << 24 | (uint32_t)rgba[0] << 16 | (uint32_t)rgba[1] << 8 | rgba[2];
        of->count += pixels + 2;
    }
    free(size);
    if (--of->left) return;
    bool open = false;
    for (Window **w = bloodcast_windows(); *w; w++) open |= (*w)->on.kind == BLOODCAST_GPU_X11 && (*w)->on.window == of->id;
    if (open && of->count) set_numbers(of->id, "_NET_WM_ICON", XCB_ATOM_CARDINAL, of->all, of->count), xcb_flush(x);
    free(of);
}

static void ask_icon(xcb_window_t id) {
    size_t room = 0;
    for (int i = 0; i < ICON_SIDES; i++) room += icon_sides[i] * icon_sides[i] + 2;
    Icons *of = malloc(sizeof *of + room * sizeof *of->all);
    if (!of) abort();
    of->id = id, of->left = ICON_SIDES, of->count = 0;
    for (int i = 0; i < ICON_SIDES; i++) {
        IconSize *size = malloc(sizeof *size);
        if (!size) abort();
        *size = (IconSize){ of, icon_sides[i] };
        bloodcast_own_icon_ask(size->side, icon_came, size);
    }
}

static bool x_open(Window *w) {
    if (!bloodcast_x()) return false;
    XWindow *own = calloc(1, sizeof *own);
    if (!own) return false;
    bool panel = (w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL;
    xcb_visualid_t visual = composited() ? bloodcast_gpu_x11_visual() : 0;
    w->on.alpha = visual && (own->depth = depth_of(visual)) == 32;
    if (!w->on.alpha) {
        visual = screen->root_visual;
        own->depth = screen->root_depth;
    }
    bloodcast_x_learn_scales();
    w->scale = bloodcast_x_scale();
    own->shrink = 1;
    w->margin_pt = !w->on.alpha || w->kind & WINDOW_STAGE ? 0 : panel ? PANEL_SHADOW_PT : SHADOW_PT;
    own->id = xcb_generate_id(x);
    own->colors = xcb_generate_id(x);
    xcb_create_colormap(x, XCB_COLORMAP_ALLOC_NONE, own->colors, screen->root, visual);
    uint32_t events = XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE | XCB_EVENT_MASK_FOCUS_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_EXPOSURE;
    if (!input_opcode) events |= XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION;
    uint32_t values[] = { 0, 0, events, own->colors };
    xcb_create_window(x, (uint8_t)own->depth, own->id, screen->root, 0, 0, (uint16_t)px(w, w->w_pt + 2 * w->margin_pt), (uint16_t)px(w, w->h_pt + 2 * w->margin_pt), 0,
        XCB_WINDOW_CLASS_INPUT_OUTPUT, visual, XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values);
    if (input_opcode) {
        struct { xcb_input_event_mask_t head; uint32_t mask; } want = { { XCB_INPUT_DEVICE_ALL_MASTER, 1 },
            XCB_INPUT_XI_EVENT_MASK_BUTTON_PRESS | XCB_INPUT_XI_EVENT_MASK_BUTTON_RELEASE | XCB_INPUT_XI_EVENT_MASK_MOTION | XCB_INPUT_XI_EVENT_MASK_ENTER | XCB_INPUT_XI_EVENT_MASK_LEAVE | XCB_INPUT_XI_EVENT_MASK_DEVICE_CHANGED };
        xcb_input_xi_select_events(x, own->id, 1, &want.head);
    }
    w->own = own;
    w->on.kind = BLOODCAST_GPU_X11;
    w->on.window = own->id;
    w->on.visual = visual;

    static const char *const protocols[] = { "WM_DELETE_WINDOW", "_NET_WM_PING" };
    // GNOME offers to end what does not answer for five seconds, and then the Return that is meant for the search does so.
    set_atoms(own->id, "WM_PROTOCOLS", protocols, panel ? 1 : 2);
    // A dialog floats where other windows are tiled, and gets the keyboard, which a utility window may not.
    // Cinnamon and MATE put every dialog that belongs to no window into the list of windows, whatever its states say.
    bool plain = panel && (bloodcast_desktop_is("X-Cinnamon") || bloodcast_desktop_is("MATE"));
    // GNOME does too, but leaves out utility windows, which it also shows at once, and gives them the keyboard when asked.
    bool utility = panel && bloodcast_desktop() == DESKTOP_GNOME;
    const char *const types[] = { plain ? "_NET_WM_WINDOW_TYPE_NORMAL" : utility ? "_NET_WM_WINDOW_TYPE_UTILITY" : "_NET_WM_WINDOW_TYPE_DIALOG" };
    set_atoms(own->id, "_NET_WM_WINDOW_TYPE", types, 1);
    if (panel) {
        set_numbers(own->id, "_NET_WM_DESKTOP", XCB_ATOM_CARDINAL, (uint32_t[]){ 0xFFFFFFFFu }, 1);
    } else ask_icon(own->id);
    // No frame and no title bar.
    set_numbers(own->id, "_MOTIF_WM_HINTS", bloodcast_x_atom("_MOTIF_WM_HINTS"), (uint32_t[]){ 2, 0, 0, 0, 0 }, 5);
    set_numbers(own->id, "_NET_WM_PID", XCB_ATOM_CARDINAL, (uint32_t[]){ (uint32_t)getpid() }, 1);
    static const char class[] = "bloodcast\0Bloodcast";
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, own->id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 8, sizeof class, class);
    xcb_icccm_wm_hints_t hints = {};
    xcb_icccm_wm_hints_set_input(&hints, 1);
    xcb_icccm_wm_hints_set_normal(&hints);
    xcb_icccm_set_wm_hints(x, own->id, &hints);
    char host[256];
    if (gethostname(host, sizeof host) == 0) xcb_change_property(x, XCB_PROP_MODE_REPLACE, own->id, XCB_ATOM_WM_CLIENT_MACHINE, XCB_ATOM_STRING, 8, (uint32_t)strnlen(host, sizeof host), host);
    x_rename(w);
    place(w);
    shape(w);
    xcb_flush(x);
    return true;
}

// Other windows take the keyboard when they are clicked, but the bare desktop may not. X11 tells of every click. On
// Wayland it only tells of those on windows of X11, so there a clear one lies on the desktop while the palette is open.
static void watch_clicks(Window *w, bool on) {
    if (!bloodcast_wl()) {
        if (!input_opcode) return;
        struct { xcb_input_event_mask_t head; uint32_t mask; } want = { { XCB_INPUT_DEVICE_ALL_MASTER, 1 }, on ? XCB_INPUT_XI_EVENT_MASK_RAW_BUTTON_PRESS : 0 };
        xcb_input_xi_select_events(x, screen->root, 1, &want.head);
        return;
    }
    if (under) xcb_destroy_window(x, under);
    under = 0;
    xcb_get_geometry_reply_t *all = on && w->on.alpha ? xcb_get_geometry_reply(x, xcb_get_geometry(x, screen->root), NULL) : NULL;
    if (!all) return;
    under = xcb_generate_id(x);
    xcb_create_window(x, 32, under, screen->root, 0, 0, all->width, all->height, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, w->on.visual,
        XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, (uint32_t[]){ 0, 0, XCB_EVENT_MASK_BUTTON_PRESS, ((XWindow *)w->own)->colors });
    static const char *const types[] = { "_NET_WM_WINDOW_TYPE_DESKTOP" };
    set_atoms(under, "_NET_WM_WINDOW_TYPE", types, 1);
    // It never wants the keyboard.
    set_numbers(under, "WM_HINTS", XCB_ATOM_WM_HINTS, (uint32_t[]){ 1, 0, 1, 0, 0, 0, 0, 0, 0 }, 9);
    xcb_map_window(x, under);
    free(all);
}

static void x_close(Window *w) {
    XWindow *own = w->own;
    bloodcast_cancel(own->insist);
    bloodcast_cancel(own->landed);
    if (own->mapped && (w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL) watch_clicks(w, false);
    xcb_destroy_window(x, own->id);
    xcb_free_colormap(x, own->colors);
    xcb_flush(x);
    free(own);
}

// The user moved it, and its glass shows something else now.
static void moved(Window *w) {
    XWindow *own = w->own;
    if (own->shifts && bloodcast_flows(w)) return;
    own->shifts = false;
    xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(x, xcb_translate_coordinates(x, own->id, screen->root, 0, 0), NULL);
    float left = at ? at->dst_x / w->scale + w->margin_pt : w->x, top = at ? at->dst_y / w->scale + w->margin_pt : w->y;
    free(at);
    if (left == w->x && top == w->y) return;
    if (own->mapped && bloodcast_x_pressed()) bloodcast_drag_glass(w, left, top);
    w->x = left, w->y = top;
    if (w->gpu) bloodcast_gpu_place(w->gpu, NULL, w->x * w->scale, w->y * w->scale, 1);
    if (own->mapped) bloodcast_draw_again(w);
}

// The user let go of it, maybe on a display with another scale.
static void settled(void *window) {
    Window *w = window;
    ((XWindow *)w->own)->landed = bloodcast_x_pressed() ? bloodcast_after(200, settled, w) : 0;
    if (!((XWindow *)w->own)->landed) bloodcast_x_rescale();
}

static void insist(void *window) {
    Window *w = window;
    XWindow *own = w->own;
    own->insist = 0;
    // While it puts its frame around a window, the window manager may have it in a corner for a moment, and not say
    // when that is over.
    if ((w->kind & WINDOW_KIND_MASK) != WINDOW_PANEL) moved(w);
    if (!w->visible || w->focused) return;
    // Some window managers leave a window that asks without the keyboard. The palette is nothing without it.
    if (bloodcast_wl()) {
        // GNOME gives it to nobody while it closes its overview, and doesn't hear of it when X11 does.
        bloodcast_x_tell(own->id, "_NET_ACTIVE_WINDOW", 2, bloodcast_x_time(), 0);
        if (++own->asked < 8) own->insist = bloodcast_after(120, insist, w);
        return;
    }
    xcb_set_input_focus(x, XCB_INPUT_FOCUS_PARENT, own->id, XCB_CURRENT_TIME);
    xcb_flush(x);
}

static void center(Window *w) {
    XBox on;
    bool primary;
    if (!bloodcast_x_display_of(w, true, &on, &primary)) return;
    bloodcast_x_make_room(w, on, on);
    w->x = floorf((on.x + (on.w - w->w_pt * w->scale) / 2) / w->scale);
    w->y = floorf((on.y + (on.h - w->h_pt * w->scale) / 2) / w->scale);
    w->placed = true;
}

static void x_point(Window *w, bool text) {
    // GNOME's own arrow for X11 keeps the size it had before the display's scale was changed.
    xcb_cursor_t arrow = bloodcast_wl() ? bloodcast_x_pointer(POINTER_ARROW) : XCB_NONE;
    xcb_change_window_attributes(x, ((XWindow *)w->own)->id, XCB_CW_CURSOR, (uint32_t[]){ w->over_film ? bloodcast_x_no_pointer() : text ? bloodcast_x_pointer(POINTER_TEXT) : arrow });
    xcb_flush(x);
}

static void x_show(Window *w) {
    XWindow *own = w->own;
    dismissed = false;
    bloodcast_x_watch_lent();
    xcb_timestamp_t now = bloodcast_x_time();
    set_numbers(own->id, "_NET_WM_USER_TIME", XCB_ATOM_CARDINAL, &now, 1);
    if (!own->mapped) {
        // Its glass needs to know where it will be, so that is not left to the window manager.
        if (!w->placed) center(w);
        place(w);
        shape(w);
        x_point(w, w->over_text);
        if (w->gpu) bloodcast_gpu_before_show(w->gpu);
        if ((w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL) {
            // The window manager took the states away when it was closed.
            set_panel_states(w);
            watch_clicks(w, true);
        }
        // Without a compositor, what is behind stays until the first picture is there, and nothing black comes before it.
        if (!composited()) xcb_change_window_attributes(x, own->id, XCB_CW_BACK_PIXMAP, (uint32_t[]){ XCB_BACK_PIXMAP_NONE });
        xcb_map_window(x, own->id);
        own->mapped = true;
    }
    if (managed()) bloodcast_x_tell(own->id, "_NET_ACTIVE_WINDOW", 2, now, 0);
    else {
        uint32_t above = XCB_STACK_MODE_ABOVE;
        xcb_configure_window(x, own->id, XCB_CONFIG_WINDOW_STACK_MODE, &above);
    }
    bloodcast_cancel(own->insist);
    own->asked = 0;
    own->insist = bloodcast_after(managed() ? 120 : 1, insist, w);
    xcb_flush(x);
}

static void x_hide(Window *w) {
    XWindow *own = w->own;
    bloodcast_cancel(own->insist);
    bloodcast_cancel(own->landed);
    own->insist = own->landed = 0;
    own->mapped = false;
    xcb_unmap_window(x, own->id);
    // The window manager is told as well, in case it had it out of sight already.
    xcb_unmap_notify_event_t ev = { .response_type = XCB_UNMAP_NOTIFY, .event = screen->root, .window = own->id };
    xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, (const char *)&ev);
    if ((w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL) watch_clicks(w, false);
    xcb_flush(x);
}

static void x_resize(Window *w) {
    // First how wide the shadow is: GNOME counts where it is to go from that.
    shape(w);
    place(w);
    xcb_flush(x);
}

static void x_move(Window *w) {
    place(w);
    xcb_flush(x);
}

static bool x_ready_for(Window *w) { return ((XWindow *)w->own)->mapped; }

static void x_before(Window *w) {
    if (!w->shifted) return;
    w->shifted = false;
    x_move(w);
}

static void x_after(Window *w) {
    if (w->active) bloodcast_tick_in(w, 1000 / 60);
}

static void x_drag(Window *w) {
    xcb_query_pointer_reply_t *at = xcb_query_pointer_reply(x, xcb_query_pointer(x, screen->root), NULL);
    if (!at) return;
    // The window manager takes over the pointer, which a press has given to us.
    if (input_opcode) xcb_input_xi_ungrab_device(x, XCB_CURRENT_TIME, master_pointer);
    xcb_ungrab_pointer(x, XCB_CURRENT_TIME);
    xcb_client_message_event_t ev = { .response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = ((XWindow *)w->own)->id, .type = bloodcast_x_atom("_NET_WM_MOVERESIZE"),
        .data.data32 = { (uint32_t)at->root_x, (uint32_t)at->root_y, 8, 1, 1 } };
    xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, (const char *)&ev);
    xcb_flush(x);
    // Nobody tells us any more when it is let go.
    bloodcast_push_point(w, EV_UP, 0, -1, -1);
    free(at);
}

static bool x_fold(Window *w, bool now) {
    static int can = -1;
    if (can < 0) can = bloodcast_x_supports("_NET_WM_STATE_HIDDEN");
    if (!can) return false;
    if (now) {
        // 3 is the state of an icon, which is what it was called once.
        xcb_client_message_event_t ev = { .response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = ((XWindow *)w->own)->id, .type = bloodcast_x_atom("WM_CHANGE_STATE"), .data.data32 = { 3 } };
        xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, (const char *)&ev);
        xcb_flush(x);
    }
    return true;
}

static void x_carry(Window *w) {
    XWindow *own = w->own;
    bloodcast_cancel(own->landed);
    own->landed = 0;
    // The window manager may have put it elsewhere.
    moved(w);
    own->from_x = w->x;
    own->from_y = w->y;
}

static void x_shift(Window *w, float to_x, float to_y) {
    ((XWindow *)w->own)->shifts = true;
    w->x = roundf(to_x * w->scale) / w->scale;
    w->y = roundf(to_y * w->scale) / w->scale;
    w->shifted = true;
}

const Backend bloodcast_x11 = {
    .open = x_open, .close = x_close, .show = x_show, .hide = x_hide, .resize = x_resize, .rename = x_rename, .move = x_move,
    .ready = x_ready_for, .before_frame = x_before, .after_frame = x_after, .display = bloodcast_x_tell_display, .drag = x_drag, .carry = x_carry, .point = x_point, .fold = x_fold, .shift = x_shift,
};

// --- Events

static void window_event(Window *w, xcb_generic_event_t *ev) {
    XWindow *own = w->own;
    switch (ev->response_type & 0x7F) {
        case XCB_KEY_PRESS: {
            xcb_key_press_event_t *k = (void *)ev;
            xcb_keysym_t sym = bloodcast_x_lent(k);
            if (sym) {
                Press p = bloodcast_press_for(k->detail, sym, k->state & 0xFF);
                bloodcast_press(w, bloodcast_x_keyboard(), &p);
            } else {
                bloodcast_x_renew_keys();
                bloodcast_key_down(w, bloodcast_x_keyboard(), k->detail, held == k->detail);
            }
            held = k->detail;
            break;
        }
        case XCB_KEY_RELEASE:
            if (held == ((xcb_key_release_event_t *)ev)->detail) held = 0;
            bloodcast_key_up(w, bloodcast_x_keyboard(), ((xcb_key_release_event_t *)ev)->detail);
            break;
        case XCB_FOCUS_IN: case XCB_FOCUS_OUT: {
            xcb_focus_in_event_t *f = (void *)ev;
            // While somebody's shortcut is pressed the keyboard is only borrowed.
            if (f->mode == XCB_NOTIFY_MODE_GRAB || f->mode == XCB_NOTIFY_MODE_UNGRAB || f->detail >= XCB_NOTIFY_DETAIL_POINTER) break;
            held = 0;
            if ((w->kind & WINDOW_KIND_MASK) != WINDOW_PANEL) moved(w);
            bloodcast_set_focus(w, (ev->response_type & 0x7F) == XCB_FOCUS_IN);
            break;
        }
        case XCB_BUTTON_PRESS: case XCB_BUTTON_RELEASE: {
            xcb_button_press_event_t *b = (void *)ev;
            if ((ev->response_type & 0x7F) == XCB_BUTTON_PRESS && b->detail == 1) pressed_x = b->root_x, pressed_y = b->root_y;
            button(w, (ev->response_type & 0x7F) == XCB_BUTTON_PRESS, b->detail, b->event_x, b->event_y);
            break;
        }
        case XCB_MOTION_NOTIFY: {
            xcb_motion_notify_event_t *m = (void *)ev;
            if (carried(w, m->root_x, m->root_y)) break;
            bloodcast_push_point(w, EV_MOVE, bloodcast_keyboard_mods(bloodcast_x_keyboard()), inside(w, m->event_x), inside(w, m->event_y));
            bloodcast_over(w, true, inside(w, m->event_x), inside(w, m->event_y));
            break;
        }
        case XCB_CONFIGURE_NOTIFY: {
            xcb_configure_notify_event_t *c = (void *)ev;
            if ((w->kind & WINDOW_KIND_MASK) != WINDOW_PANEL) {
                moved(w);
                if (bloodcast_wl() && own->mapped && !own->landed) own->landed = bloodcast_after(200, settled, w);
            }
            float w_pt = c->width / w->scale - 2 * w->margin_pt, h_pt = c->height / w->scale - 2 * w->margin_pt;
            // Sizes that came from us come back rounded to pixels.
            if (fabsf(w_pt - w->w_pt) < 1.0f && fabsf(h_pt - w->h_pt) < 1.0f) break;
            if ((w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL) break; // A tiling window manager has its own idea of it.
            bloodcast_window_sized(w, w_pt, h_pt, w->scale);
            shape(w);
            break;
        }
        case XCB_EXPOSE:
            if (((xcb_expose_event_t *)ev)->count == 0 && own->mapped) bloodcast_draw_again(w);
            break;
        case XCB_CLIENT_MESSAGE: {
            xcb_client_message_event_t *m = (void *)ev;
            if (m->type != bloodcast_x_atom("WM_PROTOCOLS")) break;
            if (m->data.data32[0] == bloodcast_x_atom("WM_DELETE_WINDOW")) bloodcast_push(w, (HostEvent){ .kind = EV_QUIT });
            else if (m->data.data32[0] == bloodcast_x_atom("_NET_WM_PING")) {
                m->window = screen->root;
                xcb_send_event(x, 0, screen->root, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, (const char *)m);
            }
            break;
        }
    }
}

static xcb_window_t about(const xcb_generic_event_t *ev) {
    switch (ev->response_type & 0x7F) {
        case XCB_KEY_PRESS: case XCB_KEY_RELEASE: case XCB_BUTTON_PRESS: case XCB_BUTTON_RELEASE: case XCB_MOTION_NOTIFY: return ((const xcb_key_press_event_t *)ev)->event;
        case XCB_FOCUS_IN: case XCB_FOCUS_OUT: return ((const xcb_focus_in_event_t *)ev)->event;
        case XCB_CONFIGURE_NOTIFY: return ((const xcb_configure_notify_event_t *)ev)->window;
        case XCB_EXPOSE: return ((const xcb_expose_event_t *)ev)->window;
        case XCB_CLIENT_MESSAGE: return ((const xcb_client_message_event_t *)ev)->window;
        default: return 0;
    }
}

void bloodcast_x_rescale(void) {
    for (Window **w = bloodcast_windows(); *w; w++) {
        if ((*w)->with != &bloodcast_x11) continue;
        XBox on = {};
        bool primary, there = ((XWindow *)(*w)->own)->mapped && bloodcast_x_display_of(*w, false, &on, &primary);
        // One that is not shown gets that of its display when it is.
        float was = (*w)->scale, scale = (there ? bloodcast_x_scale_at(on.x, on.y) : bloodcast_x_scale()) * bloodcast_x_shrink(*w);
        if (scale == was) continue;
        if (there) bloodcast_x_make_room(*w, on, on);
        else bloodcast_window_sized(*w, (*w)->w_pt, (*w)->h_pt, scale);
        // Its corner stays where it is.
        (*w)->x *= was / (*w)->scale, (*w)->y *= was / (*w)->scale;
        x_resize(*w);
    }
}

void bloodcast_x_event(xcb_generic_event_t *ev) {
    uint8_t type = ev->response_type & 0x7F;
    if (type == 0) return; // An error. Windows of others come and go while we look at them.
    if (bloodcast_x_keyboard_event(ev)) return;
    if (type == XCB_BUTTON_PRESS && under && ((xcb_button_press_event_t *)ev)->event == under) return clicked_somewhere();
    if (type == XCB_GE_GENERIC && input_opcode && ((xcb_ge_generic_event_t *)ev)->extension == input_opcode) return pointer_event(ev);
    if (type == XCB_PROPERTY_NOTIFY && ((xcb_property_notify_event_t *)ev)->window == screen->root && ((xcb_property_notify_event_t *)ev)->atom == XCB_ATOM_RESOURCE_MANAGER) {
        bloodcast_x_rescale();
        bloodcast_x_pointers_changed();
    }
    xcb_window_t id = about(ev);
    Window *w = id ? window_with(id) : NULL;
    if (w) return window_event(w, ev);
    for (int i = 0; i < listener_count; i++) if (listeners[i](ev)) return;
}

static bool process(void) {
    bool any = false;
    for (xcb_generic_event_t *ev; (ev = xcb_poll_for_event(x)); free(ev)) {
        bloodcast_x_event(ev);
        any = true;
    }
    if (xcb_connection_has_error(x)) {
        // The session is over.
        bloodcast_unwatch(xcb_get_file_descriptor(x));
        for (Window **w = bloodcast_windows(); *w; w++) bloodcast_push(*w, (HostEvent){ .kind = EV_QUIT, .mods = 1 });
        bloodcast_wake_loop();
        if (!bloodcast_windows()[0]) exit(0);
        return false;
    }
    xcb_flush(x);
    return any;
}

static void x_ready(void *unused) {
    (void)unused;
    process();
}

xcb_connection_t *bloodcast_x(void) {
    static bool tried;
    if (tried) return x;
    tried = true;
    int number;
    xcb_connection_t *made = xcb_connect(NULL, &number);
    if (xcb_connection_has_error(made)) {
        xcb_disconnect(made);
        return NULL;
    }
    x = made;
    xcb_screen_iterator_t s = xcb_setup_roots_iterator(xcb_get_setup(x));
    while (number-- > 0 && s.rem > 1) xcb_screen_next(&s);
    screen = s.data;
    xcb_prefetch_extension_data(x, &xcb_xfixes_id);
    xcb_prefetch_extension_data(x, &xcb_randr_id);
    xcb_prefetch_extension_data(x, &xcb_input_id);
    helper = xcb_generate_id(x);
    uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(x, 0, helper, screen->root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
    xcb_change_window_attributes(x, screen->root, XCB_CW_EVENT_MASK, &events);
    const xcb_query_extension_reply_t *there = xcb_get_extension_data(x, &xcb_xfixes_id);
    if (there && there->present) {
        fixes_event = there->first_event;
        free(xcb_xfixes_query_version_reply(x, xcb_xfixes_query_version(x, 5, 0), NULL));
    }
    bloodcast_x_open_displays(x, screen);
    bloodcast_x_open_keyboard(x, screen);
    open_pointer();
    bloodcast_watch(xcb_get_file_descriptor(x), x_ready, NULL);
    bloodcast_each_turn(process);
    return x;
}
