// The keyboard on X11: its layout, what is held, and letters that a program put on a spare key for a moment.
#include "desktop.h"
#include "hotkeys.h"
#include "x11.h"
#include <dlfcn.h>
#include <pthread.h>
#include <xcb/xkb.h>
#include <xkbcommon/xkbcommon-x11.h>

static xcb_connection_t *x;
static xcb_screen_t *screen;
static Keyboard keyboard;
static uint8_t xkb_event;
static int32_t keyboard_id;

Keyboard *bloodcast_x_keyboard(void) { return &keyboard; }

// GNOME, KDE and all that uses Qt come with this half of xkbcommon, and other desktops may not have it.
static struct {
    typeof(&xkb_x11_get_core_keyboard_device_id) keyboard;
    typeof(&xkb_x11_keymap_new_from_device) map;
    typeof(&xkb_x11_state_new_from_device) state;
} asks;

// Without it: the keymap that the server's settings name, and which part of that is in use.
static struct xkb_state *named_keymap(struct xkb_keymap **map) {
    size_t len = 0, n = 0;
    char *all = bloodcast_x_property(screen->root, bloodcast_x_atom("_XKB_RULES_NAMES"), XCB_ATOM_STRING, &len);
    const char *names[5] = {}; // rules, model, layouts, variants, options
    for (const char *at = all; at && at < all + len && n < 5; at += strlen(at) + 1) names[n++] = at;
    *map = xkb_keymap_new_from_names(keyboard.context, &(struct xkb_rule_names){ names[0], names[1], names[2], names[3], names[4] }, XKB_KEYMAP_COMPILE_NO_FLAGS);
    free(all);
    struct xkb_state *state = *map ? xkb_state_new(*map) : NULL;
    xcb_xkb_get_state_reply_t *now = xcb_xkb_get_state_reply(x, xcb_xkb_get_state(x, (xcb_xkb_device_spec_t)keyboard_id), NULL);
    if (state && now) xkb_state_update_mask(state, now->baseMods, now->latchedMods, now->lockedMods, (xkb_layout_index_t)now->baseGroup, (xkb_layout_index_t)now->latchedGroup, now->lockedGroup);
    free(now);
    return state;
}

static void read_keymap(void) {
    if (!keyboard.context) keyboard.context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *map = asks.state ? asks.map(keyboard.context, x, keyboard_id, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    struct xkb_state *state = map ? asks.state(map, x, keyboard_id) : asks.state ? NULL : named_keymap(&map);
    if (state) bloodcast_keyboard_set(&keyboard, map, state);
    else xkb_keymap_unref(map);
}

// Programs that type for the user, such as xdotool and what puts in emoji with it, have a letter that is on no key on a
// spare one for a moment. Once a frame is drawn that is over, so a connection of its own looks at once.
typedef struct { xcb_timestamp_t at; xcb_keycode_t key; xcb_keysym_t plain, shifted; } Lent;
static Lent lent[64];
static uint32_t lent_count;
static pthread_mutex_t lent_lock = PTHREAD_MUTEX_INITIALIZER;

static void *watch_spare_keys(void *unused) {
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    const xcb_query_extension_reply_t *there = xcb_connection_has_error(c) ? NULL : xcb_get_extension_data(c, &xcb_xkb_id);
    if (there && there->present) {
        free(xcb_xkb_use_extension_reply(c, xcb_xkb_use_extension(c, 1, 0), NULL));
        xcb_xkb_select_events_details_t none = {};
        xcb_xkb_select_events_aux(c, XCB_XKB_ID_USE_CORE_KBD, XCB_XKB_EVENT_TYPE_MAP_NOTIFY, 0, 0, XCB_XKB_MAP_PART_KEY_SYMS, XCB_XKB_MAP_PART_KEY_SYMS, &none);
        xcb_flush(c);
        for (xcb_generic_event_t *ev; (ev = xcb_wait_for_event(c)); free(ev)) {
            xcb_xkb_map_notify_event_t *m = (void *)ev;
            if ((ev->response_type & 0x7F) != there->first_event || ev->pad0 != XCB_XKB_MAP_NOTIFY || !(m->changed & XCB_XKB_MAP_PART_KEY_SYMS) || m->nKeySyms != 1) continue;
            xcb_get_keyboard_mapping_reply_t *map = xcb_get_keyboard_mapping_reply(c, xcb_get_keyboard_mapping(c, m->firstKeySym, 1), NULL);
            if (!map) continue;
            const xcb_keysym_t *syms = xcb_get_keyboard_mapping_keysyms(map);
            Lent now = { m->time, m->firstKeySym, map->keysyms_per_keycode > 0 ? syms[0] : 0, map->keysyms_per_keycode > 1 ? syms[1] : 0 };
            pthread_mutex_lock(&lent_lock);
            lent[lent_count++ % 64] = now;
            pthread_mutex_unlock(&lent_lock);
            free(map);
        }
    }
    xcb_disconnect(c);
    return unused;
}

void bloodcast_x_watch_lent(void) {
    static bool looks;
    if (looks || !xkb_event) return;
    looks = true;
    pthread_t thread;
    pthread_attr_t little;
    pthread_attr_init(&little);
    pthread_attr_setstacksize(&little, 65536);
    if (!pthread_create(&thread, &little, watch_spare_keys, NULL)) pthread_detach(thread);
    pthread_attr_destroy(&little);
}

// What was on the key when it was pressed, if it was put there just before, or 0.
xcb_keysym_t bloodcast_x_lent(const xcb_key_press_event_t *k) {
    xcb_keysym_t is = 0;
    pthread_mutex_lock(&lent_lock);
    for (uint32_t back = 1; back <= 64 && back <= lent_count; back++) {
        const Lent *l = &lent[(lent_count - back) % 64];
        int32_t since = (int32_t)(k->time - l->at);
        // In the same moment it was the letter that came first.
        if (l->key != k->detail || since < 0 || (!since && !l->plain)) continue;
        if (since < 1000) is = k->state & XCB_MOD_MASK_SHIFT && l->shifted ? l->shifted : l->plain;
        break;
    }
    pthread_mutex_unlock(&lent_lock);
    return is;
}

void bloodcast_x_open_keyboard(xcb_connection_t *to, xcb_screen_t *on) {
    x = to;
    screen = on;
    const xcb_query_extension_reply_t *there = xcb_get_extension_data(x, &xcb_xkb_id);
    xcb_xkb_use_extension_reply_t *use = there && there->present ? xcb_xkb_use_extension_reply(x, xcb_xkb_use_extension(x, 1, 0), NULL) : NULL;
    bool may = use && use->supported;
    free(use);
    if (!may) return;
    xkb_event = there->first_event;
    void *lib = dlopen("libxkbcommon-x11.so.0", RTLD_NOW | RTLD_LOCAL);
    if (lib) {
        asks.keyboard = (typeof(asks.keyboard))dlsym(lib, "xkb_x11_get_core_keyboard_device_id");
        asks.map = (typeof(asks.map))dlsym(lib, "xkb_x11_keymap_new_from_device");
        if (asks.keyboard && asks.map) asks.state = (typeof(asks.state))dlsym(lib, "xkb_x11_state_new_from_device");
    }
    keyboard_id = asks.state ? asks.keyboard(x) : XCB_XKB_ID_USE_CORE_KBD;
    uint16_t events = XCB_XKB_EVENT_TYPE_NEW_KEYBOARD_NOTIFY | XCB_XKB_EVENT_TYPE_MAP_NOTIFY | XCB_XKB_EVENT_TYPE_STATE_NOTIFY;
    uint16_t parts = XCB_XKB_MAP_PART_KEY_TYPES | XCB_XKB_MAP_PART_KEY_SYMS | XCB_XKB_MAP_PART_MODIFIER_MAP | XCB_XKB_MAP_PART_EXPLICIT_COMPONENTS
        | XCB_XKB_MAP_PART_KEY_ACTIONS | XCB_XKB_MAP_PART_VIRTUAL_MODS | XCB_XKB_MAP_PART_VIRTUAL_MOD_MAP;
    uint16_t states = XCB_XKB_STATE_PART_MODIFIER_BASE | XCB_XKB_STATE_PART_MODIFIER_LATCH | XCB_XKB_STATE_PART_MODIFIER_LOCK
        | XCB_XKB_STATE_PART_GROUP_BASE | XCB_XKB_STATE_PART_GROUP_LATCH | XCB_XKB_STATE_PART_GROUP_LOCK;
    xcb_xkb_select_events_details_t details = {
        .affectNewKeyboard = XCB_XKB_NKN_DETAIL_KEYCODES, .newKeyboardDetails = XCB_XKB_NKN_DETAIL_KEYCODES, .affectState = states, .stateDetails = states,
    };
    xcb_xkb_select_events_aux(x, (xcb_xkb_device_spec_t)keyboard_id, events, 0, 0, parts, parts, &details);
    // A key that is held says so by presses alone.
    uint32_t flag = XCB_XKB_PER_CLIENT_FLAG_DETECTABLE_AUTO_REPEAT;
    xcb_xkb_per_client_flags_unchecked(x, (xcb_xkb_device_spec_t)keyboard_id, flag, flag, 0, 0, 0);
    read_keymap();
}

static bool keys_are_old; // what we know of them
static unsigned keys_timer;

void bloodcast_x_renew_keys(void) {
    if (keys_are_old) read_keymap();
    keys_are_old = false;
}

static void keys_moved(void *unused) {
    (void)unused;
    keys_timer = 0;
    bloodcast_x_renew_keys();
    bloodcast_x_keys_moved();
}

bool bloodcast_x_keyboard_event(xcb_generic_event_t *ev) {
    if (!xkb_event || (ev->response_type & 0x7F) != xkb_event) return false;
    xcb_xkb_state_notify_event_t *s = (void *)ev;
    if (ev->pad0 == XCB_XKB_STATE_NOTIFY) {
        if (keyboard.state) xkb_state_update_mask(keyboard.state, s->baseMods, s->latchedMods, s->lockedMods, (xkb_layout_index_t)s->baseGroup, (xkb_layout_index_t)s->latchedGroup, s->lockedGroup);
    } else if (ev->pad0 == XCB_XKB_NEW_KEYBOARD_NOTIFY || ev->pad0 == XCB_XKB_MAP_NOTIFY) {
        // Many of these come at once, and reading them all takes a while.
        keys_are_old = true;
        if (!keys_timer) keys_timer = bloodcast_after(100, keys_moved, NULL);
    }
    return true;
}
