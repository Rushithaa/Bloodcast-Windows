// Drawing on Linux: Blood's frames, with Liquid Glass between their layers, through OpenGL ES 3.0.
//
// Layers, bottom to top: what lies behind the window as far as Linux lets an app see it, the panel's glass,
// Blood's base layer (search field and rows), the glass of the controls, then Blood's overlay layer (their
// labels). Glass is an ordinary quad of Blood's with `Style.glass`, so it needs no list of its own.
//
// Nothing here links against a graphics or font library: they are opened by the first window or the first text.
// All of it belongs to the thread that made it.
#pragma once
#include "frame.h"

typedef struct BloodcastGpu BloodcastGpu;

typedef enum {
    BLOODCAST_GPU_OFFSCREEN, // no display at all: pictures and the self-check
    BLOODCAST_GPU_X11,
    BLOODCAST_GPU_WAYLAND,
} BloodcastGpuKind;

typedef struct {
    BloodcastGpuKind kind;
    void    *display;   // Wayland: struct wl_display *. X11: NULL.
    void    *surface;   // Wayland: struct wl_surface *.
    uint32_t window;    // X11: the window, and the visual it was made with.
    uint32_t visual;
    float    w_pt, h_pt, scale; // of Blood's frame, without the margin
    float    margin_pt; // The surface is this much larger on every side, for the shadow. 0 without alpha.
    bool     alpha;     // whether the desktop shows through where nothing is drawn
    bool     roams;     // whether it is a window as others are, which the user moves about
} BloodcastSurface;

// NULL without a usable graphics driver. `*why` then says so in a few words, for the log.
BloodcastGpu *bloodcast_gpu_create(const BloodcastSurface *on, const char **why);
void bloodcast_gpu_destroy(BloodcastGpu *g);
// Draws one of everything where nobody sees it, so that the driver has made its own programs of ours by the time a window
// of that kind opens.
void bloodcast_gpu_prepare(BloodcastGpuKind kind, void *display);
void bloodcast_gpu_resize(BloodcastGpu *g, float w_pt, float h_pt, float scale, float margin_pt);

// A visual with alpha that every driver can draw to, or 0. Asked before the window is made.
uint32_t bloodcast_gpu_x11_visual(void);

typedef struct {
    bool  light;         // light mode
    bool  more_contrast;
    bool  settings;      // colours mix as they are stored and not in linear light
    bool  fades;         // and what scrolls there fades out at the top and the bottom
    bool  rests;         // another window has the keyboard: what stands on the settings goes dull, and their shadow small
    float panel_radius;  // The whole window is one panel of glass with these corners. Below 0 it is opaque and square.
    bool  clear;         // its glass shows what is behind it nearly as it is
    float scrim[4];      // straight sRGB, laid over the panel's glass
    float clear_pt;      // over how much of the bottom the scrim thins out, and how solid it still is at the edge
    float scrim_low;
    bool  backdrop;      // whether to look at what lies behind the window
    bool  blurs;         // whether the compositor does what `bloodcast_gpu_wants_blur` asked for
    // Where the rows on the base layer fade, along one rounded edge that follows the panel's own: how far down they start,
    // how far below that they are whole, how far from the bottom they are gone and whole, how wide the list is, and the
    // margin. Above the list and beside it everything is whole. All of it is when `whole` is 0.
    struct { float head, top, gone, whole, wide, margin; } fade;
    float swing;         // how much of the window's bend is missing now (liquid.h)
} BloodcastLook;

void bloodcast_gpu_look(BloodcastGpu *g, const BloodcastLook *look);
// What the window shows now fades into its next look, over the next frames, or while `bloodcast_gpu_again` shows the last one.
void bloodcast_gpu_turn(BloodcastGpu *g);
bool bloodcast_gpu_turns(const BloodcastGpu *g);

// A window on its way from the place, the size and the shade of another one to its own, or back. Its last frame stays, and
// what is on its glass lies on a pane of another size, the sidebar and the page each by itself.
typedef struct {
    float x, y, w, h;       // the pane, in points of the frame
    float radius;
    float other;            // how much it still has the shade of the other window
    float split;            // where the page begins
    float side, side_x, side_y, page, page_x, page_y; // how much of them shows, and how far they are from their places
    float seen, shade;      // how much of the whole window shows, and of its shadow
} BloodcastFlow;

// `of` is how the other window looks. NULL for `at` ends it.
void bloodcast_gpu_flow(BloodcastGpu *g, const BloodcastFlow *at, const BloodcastLook *of);
// Shows the last frame again, as the flow has it now. False when there is none.
bool bloodcast_gpu_again(BloodcastGpu *g);
// The screen shows this window for a moment longer, and another one of ours is about to look at what is behind it.
void bloodcast_gpu_step_aside(BloodcastGpu *g);

typedef struct {
    const QuadInst   *quads;   uint64_t quad_count;
    const TriInst    *tris;    uint64_t tri_count;
    const TextRun    *runs;    uint64_t run_count;
    const uint8_t    *text;    uint64_t text_len;
    const StrokeInst *strokes; uint64_t stroke_count;
    const ImageInst  *images;  uint64_t image_count;
    const ClipRect   *clips;   uint64_t clip_count;
} BloodcastFrame;

// Draws and shows one frame. Never waits for the screen: on Wayland the window waits for its frame callback,
// and on X11 the call returns once the frame is handed over. Returns microseconds, or 0 when nothing was drawn.
uint64_t bloodcast_gpu_present(BloodcastGpu *g, const BloodcastFrame *f);

// Has `paint` draw the whole window, which is that many pixels wide and high, and shows it (opening.c).
bool bloodcast_gpu_by_hand(BloodcastGpu *g, void (*paint)(void *, int, int), void *data);
// The textures of what lay behind the window before that came, as it was and blurred by `soft` points, or 0 when nobody
// could see it. In each, a point of the window is at `at[0] + x * at[2]`, `at[1] + y * at[3]`.
typedef struct { uint32_t sharp, blurred; float sharp_at[4], blurred_at[4]; } BloodcastHaze;
BloodcastHaze bloodcast_gpu_haze(BloodcastGpu *g, float soft);

// Returns the number of the picture, a new one for 0, or 0 when it failed. One with IMAGE_EXTERNAL is ours and not Blood's.
uint64_t bloodcast_gpu_image(BloodcastGpu *g, uint32_t id, const uint8_t *rgba, uint64_t len, uint32_t w, uint32_t h);
void     bloodcast_gpu_image_release(BloodcastGpu *g, uint32_t id);

// The last frame, as straight 8-bit sRGB, with the margin. Returns the byte count, or 0 when it does not fit.
uint64_t bloodcast_gpu_read(BloodcastGpu *g, uint8_t *out, uint64_t cap, uint32_t *w, uint32_t *h);

// --- What lies behind the window

// Where the window will be: its frame's top left in pixels of the whole X screen, or on Wayland in points of
// `output` (the wl_output's name). UNTOLD where the compositor chooses: the middle is assumed. `shrink` is how many of the
// desktop's points one of ours takes on Wayland.
#define UNTOLD (-1e6f)
void bloodcast_gpu_place(BloodcastGpu *g, const char *output, float x, float y, float shrink);
// Call just before the window is mapped: looks at the screen while the window is not on it yet. Takes a few
// milliseconds at most; what is not there by then comes in with a later frame.
void bloodcast_gpu_before_show(BloodcastGpu *g);
// The user moves the palette now, which so far knows only what lies right behind it.
void bloodcast_gpu_carry(BloodcastGpu *g);
// Lets go of the picture of the screen, and of the largest buffers.
void bloodcast_gpu_after_hide(BloodcastGpu *g);
// Whether the picture behind the window changed and the last frame should be shown again. `fd` is for poll,
// or -1.
bool bloodcast_gpu_backdrop_changed(BloodcastGpu *g);
int  bloodcast_gpu_backdrop_fd(BloodcastGpu *g);
// Whether the compositor should blur behind the window (ext-background-effect-v1 or KDE's blur), because the
// window can't see through itself there. The region is the panel, cut to its corners.
bool bloodcast_gpu_wants_blur(BloodcastGpu *g);
// Whether anybody would see the glass of the window swing, and the computer can draw that many frames.
bool bloodcast_gpu_swings(BloodcastGpu *g);

// --- Text. Works before there is any window; `scale` is that of the window it is for.

float    bloodcast_text_measure(float scale, const uint8_t *text, uint64_t len, float size_pt, uint32_t face, const uint8_t *family, uint64_t family_len);
// out[0..4] = ascent, descent, leading, cap height in points.
bool     bloodcast_text_metrics(float scale, float size_pt, uint32_t face, float out[4]);
// How far each byte offset in `at` lies from the start of the line, in points.
uint64_t bloodcast_text_offsets(float scale, const uint8_t *text, uint64_t len, float size_pt, uint32_t face, const uint64_t *at, uint64_t count, float *out);
bool     bloodcast_text_face(uint32_t face, const uint8_t *spec, uint64_t len, uint32_t weight);

// Draws one emoji, its joined parts and skin tone included, into a square of `px` pixels of straight sRGB. False when
// the colour font lacks it or has it only in pieces. Without `out` it only answers that.
bool     bloodcast_text_emoji(const uint8_t *text, uint32_t len, uint32_t px, uint8_t *out);
// Whether some font has every letter of it.
bool     bloodcast_text_has(const uint8_t *text, uint32_t len);
