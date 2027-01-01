// What the files about Wayland share: the windows, the keys and the pointer (wayland.c), and the connection to the desktop.
#pragma once
#include "window.h"
#include "wayland-protocols.h"

typedef enum { AWAY, MEASURED, ASKED, READY } Stage;

typedef struct {
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
    struct xdg_surface *xdg;
    struct xdg_toplevel *top;
    struct zxdg_toplevel_decoration_v1 *frame_by;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fraction;
    struct org_kde_kwin_blur *kde_blur;
    struct ext_background_effect_surface_v1 *effect;
    struct wl_callback *frame;
    struct wl_callback *landing; // the compositor is about to move the palette from `was` to `at`
    float was_x, was_y, at_x, at_y;
    float held_x, held_y, from_x, from_y; // where on it the left button was pressed, and where it was then
    bool lands; // that is in what gets committed next
    struct wl_output *output; // the display it opened on, where that is known
    Stage stage;
    float room_w, room_h; // the size of the display
    float sharp;  // how many pixels the desktop has for one of its points
    float shrink; // how many of those points are one of ours, which is 1 where there is room
    int32_t told_w, told_h;
    bool panel;
    bool in_front; // the desktop counts it as the window in use, which only one that is no panel is told
} WlWindow;

typedef struct {
    uint32_t name;
    struct wl_output *output;
    struct zxdg_output_v1 *place; // tells the next four
    char *title;
    int32_t x, y, w, h; // where it is among the others, in points
    int32_t px_w, px_h; // its pixels, before it is turned
    int32_t scale;      // in whole numbers
} Output;

// --- The connection (wayland_server.c)

extern Output bloodcast_wl_outputs[16];
extern int bloodcast_wl_output_count;

Output *bloodcast_wl_output_of(const struct wl_output *o);
// Asks where the displays are among each other, which comes with one of the next answers.
void bloodcast_wl_ask_places(void);
// Has a surface show nothing, in the size that its viewport says, or a single point without one.
void bloodcast_wl_show_clear(struct wl_surface *surface);
// Waits until `at` has come to `stage`, for a compositor that answers in a moment or not at all.
bool bloodcast_wl_wait_for(const Stage *at, Stage stage, uint64_t ms);
