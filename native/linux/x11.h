// What the files about X11 share: the windows (x11.c), the displays and the keyboard.
#pragma once
#include "window.h"

typedef struct {
    xcb_window_t id;
    xcb_colormap_t colors;
    uint32_t depth;
    bool mapped, rounded;
    float shrink; // see `bloodcast_x_shrink`
    bool shifts; // we move it, and hear of each step later
    unsigned insist; // the timer that takes the keyboard when the window manager does not give it
    int asked; // how often it has asked GNOME for it since it was shown
    float from_x, from_y; // where it was when the pointer took it along
    unsigned landed; // the timer that looks where it really is after that
} XWindow;

typedef struct { int32_t x, y, w, h; } XBox;

// The first number of a property, or 0.
uint32_t bloodcast_x_number(xcb_window_t window, const char *name, xcb_atom_t type);

// --- Displays (x11_displays.c)

void bloodcast_x_open_displays(xcb_connection_t *to, xcb_screen_t *on);
xcb_visualid_t bloodcast_x_see_through(void);
bool bloodcast_x_display_of(Window *w, bool at_pointer, XBox *out, bool *primary);
void bloodcast_x_make_room(Window *w, XBox display, XBox on);
// What `display` of a `Backend` answers.
bool bloodcast_x_tell_display(Window *w, bool at_pointer, DisplayMetrics *out);

// --- The keyboard (x11_keyboard.c)

void bloodcast_x_open_keyboard(xcb_connection_t *to, xcb_screen_t *on);
// Whether the event was about the keyboard itself.
bool bloodcast_x_keyboard_event(xcb_generic_event_t *ev);
// Reads the layout again if it changed.
void bloodcast_x_renew_keys(void);
// Looks from now on at what is put on spare keys.
void bloodcast_x_watch_lent(void);
xcb_keysym_t bloodcast_x_lent(const xcb_key_press_event_t *k);
