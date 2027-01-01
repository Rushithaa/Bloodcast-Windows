// The search turns into Settings, and Settings into the search again. No desktop here lets two windows be one, so it is
// Settings that draws it, all inside of its own window: glass that begins where the search is, with its size and its shade.
// The words of the search fade once it is made. What is left of that looks like the first picture of Settings, which takes over.
//
// That takes a desktop that says where a window is. Elsewhere, and where the window was taken far away from the search, one
// goes and the other comes.
#include "desktop.h"
#include "settings.h"
#include "window.h"
#include "windows.h"
#include <math.h>

#define SPLIT 212.0f    // `SIDE_W` in settings_view.blood
#define OPEN_MS 200.0f  // how long a desktop takes for a window that opens
#define FADE_MS 160.0f

typedef enum {
    NONE,
    EMPTIES, // Settings is made, and then the words of the search fade
    COVERS,  // Settings shows the glass of the search, which is still over it
    MOVES,   // the spring is on its way to `goal`
    FADES,   // to `goal`, without going anywhere
} Stage;

static struct {
    Stage stage;
    Window *search, *settings;
    uint64_t began, last, mapped; // when it was asked for, when the last step was, and when Settings was there
    float leaves;                 // how long the words take to go then
    float grown, speed, goal;     // 0 is the search and 1 is Settings
    float x, y, w, h;             // the search, in points of the frame of Settings
    float off_x, off_y;           // how far Settings itself goes, where the user has moved it, and from where
    float at_x, at_y;
    bool came;                    // its glass was that of the search
    bool lies;                    // the desktop has put it where it stays
    uint64_t told;                // see `bloodcast_flow_state`
} flow;

static float ramp(float at, float from, float to) {
    float t = fmaxf(0, fminf(1, (at - from) / (to - from)));
    return t * t * (3 - 2 * t);
}

static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float since_ms(uint64_t then) { return (float)(bloodcast_now_ns() - then) / 1e6f; }
static bool is_search(const Window *w) { return (w->kind & WINDOW_KIND_MASK) == WINDOW_PANEL && !(w->kind & WINDOW_STAGE); }

static Window *search(void) {
    for (Window **w = bloodcast_windows(); *w; w++) if ((*w)->with && is_search(*w)) return *w;
    return NULL;
}

// Whether the desktop has a way of its own to show a window that opens. That has to be over before ours begins, and is
// enough where a window just opens.
static bool desktop_animates(void) {
    Desktop d = bloodcast_desktop();
    static const char *const others[] = { "X-Cinnamon", "Budgie", "Pantheon" };
    for (int i = 0; i < 3; i++) if (bloodcast_desktop_is(others[i])) return true;
    return d == DESKTOP_GNOME || d == DESKTOP_KDE || d == DESKTOP_HYPRLAND || d == DESKTOP_NIRI || d == DESKTOP_COSMIC;
}

// How much of the words of the search shows. They stay until Settings is made, or the glass would be empty meanwhile.
static float words(void) {
    const float left = flow.mapped ? 1 - fminf(since_ms(flow.mapped) / flow.leaves, 1) : 1;
    return left * left;
}

// Whether we can say where a window goes, or at least learn it.
static bool desktop_tells(const Window *w) {
    return w->on.alpha && !bloodcast_less_motion() && (w->with == &bloodcast_x11 || bloodcast_can_place_own());
}

// Has the next picture of `w` be asked for even where nothing of it can be seen, since then the desktop may not ask.
static void go_on(Window *w) { bloodcast_tick_in(w, w->with == &bloodcast_x11 ? 16 : 40); }

void bloodcast_show_again(Window *w) {
    if (w->with->ready(w)) {
        w->with->before_frame(w);
        bloodcast_gpu_again(w->gpu);
        w->with->after_frame(w);
    }
    go_on(w);
}

// Settings as it is with `grown`.
static void lay_out_with(float seen, float shade) {
    Window *w = flow.settings;
    const float g = flow.grown, x = mix(flow.x, 0, g), y = mix(flow.y, 0, g), wide = mix(flow.w, w->w_pt, g);
    const BloodcastLook *of = flow.came && flow.search ? &flow.search->look : &w->look;
    BloodcastFlow f = {
        .x = x, .y = y, .w = wide, .h = mix(flow.h, w->h_pt, g), .radius = mix(of->panel_radius, w->look.panel_radius, fminf(g, 1)),
        .other = flow.came ? 1 - ramp(g, 0, 0.9f) : 0, .split = SPLIT, .seen = seen, .shade = shade,
        .side = ramp(g, 0.1f, 0.7f), .side_x = x - 36 * (1 - g), .side_y = y,
        // What stands at its right side goes along with that, and its words with the left one.
        .page = ramp(g, 0.3f, 0.95f), .page_x = x + (wide - w->w_pt) / 2, .page_y = y + 18 * (1 - g),
    };
    if (bloodcast_turned(w)) {
        // The sidebar stands on the right, and comes in from there.
        const BloodcastFlow was = f;
        f.split = w->w_pt - SPLIT;
        f.side = was.page, f.side_x = was.page_x, f.side_y = was.page_y;
        f.page = was.side, f.page_x = x + wide - w->w_pt + 36 * (1 - g), f.page_y = was.side_y;
    }
    bloodcast_gpu_flow(w->gpu, &f, of);
    if (w->with->reshape) w->with->reshape(w, &f);
}

static void lay_out(float seen) { lay_out_with(seen, 1); }

// The search, with its words faded this far.
static void lay_out_search(float words, float seen) {
    Window *w = flow.search;
    const BloodcastFlow f = { .w = w->w_pt, .h = w->h_pt, .radius = w->look.panel_radius, .side = words, .page = words, .seen = seen, .shade = 1 };
    bloodcast_gpu_flow(w->gpu, &f, NULL);
}

static void arrived(void) {
    Window *w = flow.settings;
    flow.stage = NONE;
    flow.speed = 0;
    bloodcast_gpu_flow(w->gpu, NULL, NULL);
    if (w->with->reshape) w->with->reshape(w, NULL);
    bloodcast_draw_again(w);
}

static void drop_search(void) {
    Window *w = flow.search;
    if (!w) return;
    if (w->gpu) bloodcast_gpu_flow(w->gpu, NULL, NULL);
    if (w->visible) bloodcast_put_away(w);
}

static void tell(uint64_t what) {
    flow.told = what;
    bloodcast_wake_loop();
}

// Finds out where Settings lies, and where the search is then, once the desktop has shown it.
static bool find_places(bool put) {
    Window *w = flow.settings, *s = flow.search;
    float x = w->x, y = w->y;
    if (w->with != &bloodcast_x11) {
        float from_x = 0, from_y = 0, by = bloodcast_wl_shrink(w);
        bloodcast_wl_origin(s, &from_x, &from_y);
        struct box at = { (int64_t)lroundf(x * by + from_x), (int64_t)lroundf(y * by + from_y), 0, 0 };
        if (!bloodcast_place_own(&at, put)) return false;
        w->x = x = ((float)at.x - from_x) / by;
        w->y = y = ((float)at.y - from_y) / by;
    }
    const float by = s->with == &bloodcast_x11 ? s->scale / w->scale : bloodcast_wl_shrink(s) / bloodcast_wl_shrink(w);
    flow.x = s->x * by - x;
    flow.y = s->y * by - y;
    flow.w = s->w_pt * by;
    flow.h = s->h_pt * by;
    return true;
}

// Whether the search lies in the window, whose shadow has room for a little more.
static bool within(void) {
    const Window *w = flow.settings;
    const float room = w->margin_pt / 2;
    return flow.x >= -room && flow.y >= -room && flow.x + flow.w <= w->w_pt + room && flow.y + flow.h <= w->h_pt + room;
}

static void opens_by_itself(void) {
    Window *w = flow.settings;
    flow.came = false;
    flow.x = 18;
    flow.y = 14;
    flow.w = w->w_pt - 36;
    flow.h = w->h_pt - 28;
    flow.grown = flow.speed = 0;
    flow.goal = 1;
    flow.last = 0;
    flow.stage = MOVES;
}

// How much of all of Settings shows. Out of the search it is all there at once.
static float seen(void) { return flow.came ? 1 : ramp(flow.grown, 0, 0.45f); }

static void step_spring(void) {
    const uint64_t now = bloodcast_now_ns();
    const float dt = flow.last ? fminf(0.05f, (float)(now - flow.last) / 1e9f) : 1 / 60.0f, stiff = flow.goal > 0 ? 420 : 620, damp = flow.goal > 0 ? 32 : 46;
    flow.last = now;
    for (int i = 0; i < 8; i++) {
        flow.speed += (stiff * (flow.goal - flow.grown) - damp * flow.speed) * dt / 8;
        flow.grown += flow.speed * dt / 8;
    }
}

// The next picture of `w` is due.
void bloodcast_flow_step(Window *w) {
    if (flow.stage == NONE || (w != flow.search && w != flow.settings) || !w->gpu) return;
    if (w == flow.search) {
        if (flow.stage != EMPTIES) return;
        if (since_ms(flow.began) > 2000) {
            // Settings didn't come.
            drop_search();
            if (flow.settings) return arrived();
            flow.stage = NONE;
            return;
        }
        lay_out_search(words(), 1);
        bloodcast_show_again(w);
        return;
    }
    switch (flow.stage) {
        case EMPTIES:
            // It is on the screen now, though nobody sees it.
            if (!flow.mapped) {
                flow.leaves = desktop_animates() ? OPEN_MS : 80;
                flow.mapped = bloodcast_now_ns();
            }
            if (!flow.lies && !find_places(true)) flow.x = -1e6f;
            flow.lies = true;
            if (!within()) {
                drop_search();
                opens_by_itself();
                go_on(w);
                return;
            }
            if (since_ms(flow.mapped) < flow.leaves) return go_on(w);
            flow.stage = COVERS;
            lay_out_with(1, 0); // the search still has one
            bloodcast_show_again(w);
            return;
        case COVERS:
            // The screen has that picture. Without a last empty one, some desktops would have the search fade over it.
            lay_out_search(0, 0);
            bloodcast_show_again(flow.search);
            drop_search();
            flow.stage = MOVES;
            flow.last = 0;
            flow.goal = 1;
            lay_out(1);
            bloodcast_show_again(w);
            return;
        case MOVES:
            step_spring();
            if (flow.goal > 0 && fabsf(1 - flow.grown) < 0.001f && fabsf(flow.speed) < 0.02f) return arrived();
            if (flow.goal == 0 && flow.grown < 0.015f) {
                // Less than a point is left, so the search can come.
                flow.grown = 0;
                flow.stage = NONE;
                if (flow.off_x != 0 || flow.off_y != 0) w->with->shift(w, flow.at_x + flow.off_x, flow.at_y + flow.off_y);
                lay_out(1);
                bloodcast_show_again(w);
                return tell(1);
            }
            if (flow.off_x != 0 || flow.off_y != 0) w->with->shift(w, flow.at_x + flow.off_x * (1 - flow.grown), flow.at_y + flow.off_y * (1 - flow.grown));
            lay_out(seen());
            bloodcast_show_again(w);
            return;
        case FADES: {
            const float t = fminf(since_ms(flow.began) / FADE_MS, 1);
            flow.grown = 1;
            if (t >= 1 && flow.goal > 0) return arrived();
            lay_out(flow.goal > 0 ? t : 1 - t);
            bloodcast_show_again(w);
            if (t >= 1) {
                flow.stage = NONE;
                tell(1);
            }
            return;
        }
        default: return;
    }
}

// --- What window.c tells

// Settings is about to come on the screen for the first time.
void bloodcast_flow_opens(Window *w) {
    if (is_search(w) || !w->with) return;
    const bool out = flow.stage == EMPTIES && flow.search;
    Window *s = flow.search;
    if (!w->on.alpha) return;
    flow.settings = w;
    flow.came = out;
    flow.lies = false;
    flow.mapped = 0;
    flow.off_x = flow.off_y = 0;
    flow.grown = flow.speed = 0;
    flow.goal = 1;
    if (!s) s = search();
    // It takes the place of the search, also when that was only going to open there: with its top edge, and in the middle.
    if (s && s->placed) {
        DisplayMetrics on;
        const float by = w->with == &bloodcast_x11 ? s->scale / w->scale : bloodcast_wl_shrink(s) / bloodcast_wl_shrink(w);
        w->x = roundf((s->x + s->w_pt / 2) * by - w->w_pt / 2);
        w->y = roundf(s->y * by);
        if (s->with->display(s, false, &on)) {
            const typeof(on.visible) r = on.visible;
            w->x = fmaxf(r.x * by, fminf(w->x, (r.x + r.z) * by - w->w_pt));
            w->y = fmaxf(r.y * by, fminf(w->y, (r.y + r.w) * by - w->h_pt));
        }
        w->placed = true;
    }
    w->told = out;
    if (out) {
        flow.w = s->w_pt;
        flow.h = s->h_pt;
        bloodcast_gpu_step_aside(s->gpu);
        // Nobody sees this one, but it has all that comes later, which the driver may still have to get ready.
        flow.grown = 0.5f;
        lay_out(0.001f);
        flow.grown = 0;
        return;
    }
    if (desktop_animates()) return;
    if (bloodcast_less_motion()) {
        flow.stage = FADES;
        flow.began = 0;
        flow.grown = 1;
        lay_out(0);
        return;
    }
    opens_by_itself();
    lay_out(0);
}

// Settings has a new picture. The first one brings the window onto the screen.
void bloodcast_flow_drawn(Window *w) {
    if (w != flow.settings || flow.stage == NONE) return;
    if (flow.stage == FADES && !flow.began) flow.began = bloodcast_now_ns();
    go_on(w);
}

void bloodcast_flow_closes(Window *w) {
    if (w == flow.settings) {
        // The search is there now. Some desktops let a window fade that goes, and this one is still under it.
        if (flow.came && flow.stage == NONE && flow.grown == 0 && w->visible) {
            lay_out(0);
            bloodcast_show_again(w);
        }
        flow.settings = NULL;
        flow.stage = NONE;
        flow.came = false;
    }
    if (w == flow.search) {
        if (flow.stage == EMPTIES || flow.stage == COVERS) flow.stage = NONE;
        flow.search = NULL;
    }
}

bool bloodcast_flows(const Window *w) { return flow.stage != NONE && (w == flow.settings || (w == flow.search && flow.stage == EMPTIES)); }

// --- What main.blood asks

// The search is about to turn into Settings. Returns 0 when it can't, and has to be hidden in the usual way.
uint64_t bloodcast_flow_start(void) {
    Window *s = search(), *open = flow.settings;
    if (!s || !s->visible) return 0;
    if (!s->gpu || flow.stage != NONE || !desktop_tells(s)) return 0;
    if (open) {
        // It is there already, so it goes and comes again.
        flow.search = s;
        if (!open->gpu || !find_places(false) || !within()) return 0;
        flow.came = flow.lies = true;
        flow.leaves = 80;
        flow.mapped = bloodcast_now_ns();
        flow.off_x = flow.off_y = 0;
        flow.grown = flow.speed = 0;
        lay_out(0);
        bloodcast_show_again(open);
    } else for (Window **w = bloodcast_windows(); *w; w++) if (*w != s && (*w)->with) return 0;
    flow.search = s;
    flow.stage = EMPTIES;
    if (!open) flow.mapped = 0;
    flow.began = bloodcast_now_ns();
    bloodcast_flow_step(s);
    return 1;
}

// The search is about to show, so everything about it is as it was.
void bloodcast_flow_reset(void) {
    Window *s = search();
    if (s && s->gpu) bloodcast_gpu_flow(s->gpu, NULL, NULL);
    if (flow.stage != EMPTIES && flow.stage != COVERS) return;
    // It was called while it turned into Settings, which goes on alone.
    flow.stage = flow.settings ? MOVES : NONE;
    flow.last = 0;
    flow.goal = 1;
}

// Settings goes to where the search is going to be.
void bloodcast_flow_back(void) {
    Window *w = flow.settings, *s = search();
    if (!w || !w->gpu || !s) return tell(1);
    flow.search = s;
    if (flow.stage == NONE) flow.grown = 1, flow.speed = 0;
    flow.goal = 0;
    flow.last = 0;
    flow.off_x = flow.off_y = 0;
    // What the search shows behind itself is not this window, though the screen still has it.
    bool known = desktop_tells(w) && find_places(false);
    if (known && !within() && w->with->shift) {
        // It was moved. So it goes along to where it would open.
        flow.off_x = flow.x + (flow.w - w->w_pt) / 2;
        flow.off_y = flow.y;
        flow.x -= flow.off_x;
        flow.y = 0;
        flow.at_x = w->x;
        flow.at_y = w->y;
    }
    flow.stage = MOVES;
    if (!known || !within()) {
        if (bloodcast_less_motion()) {
            flow.stage = NONE;
            return tell(1);
        }
        flow.stage = FADES;
        flow.began = bloodcast_now_ns();
    }
    lay_out(1);
    bloodcast_flow_step(w);
}

// 1 once, when Settings has its place and can go. Whoever shows the search looks behind it first.
uint64_t bloodcast_flow_state(void) {
    uint64_t was = flow.told;
    flow.told = 0;
    if (was && flow.settings) bloodcast_gpu_step_aside(flow.settings->gpu);
    return was;
}
