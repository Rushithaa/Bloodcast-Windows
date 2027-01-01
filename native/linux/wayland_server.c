// The connection to a Wayland desktop: what it offers, which displays it has, and waiting for its answers.
#include "wayland.h"
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { uint32_t name, version; char *interface; } Global;

static struct wl_display *display;
static struct wl_registry *registry;
static Global globals[128];
static int global_count;
Output bloodcast_wl_outputs[16];
int bloodcast_wl_output_count;

// --- Displays

static void on_geometry(void *data, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h, int32_t sub, const char *make, const char *model, int32_t turn) {
    (void)data, (void)o, (void)x, (void)y, (void)w, (void)h, (void)sub, (void)make, (void)model, (void)turn;
}
static void on_mode(void *data, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t rate) {
    (void)data, (void)rate;
    for (int i = 0; i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].output == o && flags & WL_OUTPUT_MODE_CURRENT) bloodcast_wl_outputs[i].px_w = w, bloodcast_wl_outputs[i].px_h = h;
}
static void on_done(void *data, struct wl_output *o) { (void)data, (void)o; }
static void on_scale(void *data, struct wl_output *o, int32_t scale) {
    (void)data;
    for (int i = 0; i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].output == o) bloodcast_wl_outputs[i].scale = scale;
}
static void on_name(void *data, struct wl_output *o, const char *name) {
    (void)data;
    for (int i = 0; i < bloodcast_wl_output_count; i++) {
        if (bloodcast_wl_outputs[i].output != o) continue;
        free(bloodcast_wl_outputs[i].title);
        bloodcast_wl_outputs[i].title = strdup(name);
    }
}
static void on_words(void *data, struct wl_output *o, const char *words) { (void)data, (void)o, (void)words; }
static const struct wl_output_listener output_events = { on_geometry, on_mode, on_done, on_scale, on_name, on_words };

static void on_place(void *data, struct zxdg_output_v1 *place, int32_t x, int32_t y) {
    (void)data;
    for (int i = 0; i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].place == place) bloodcast_wl_outputs[i].x = x, bloodcast_wl_outputs[i].y = y;
}
static void on_logical_size(void *data, struct zxdg_output_v1 *place, int32_t w, int32_t h) {
    (void)data;
    for (int i = 0; i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].place == place) bloodcast_wl_outputs[i].w = w, bloodcast_wl_outputs[i].h = h;
}
static void on_place_done(void *data, struct zxdg_output_v1 *place) { (void)data, (void)place; }
static void on_place_words(void *data, struct zxdg_output_v1 *place, const char *words) { (void)data, (void)place, (void)words; }
static const struct zxdg_output_v1_listener place_events = { on_place, on_logical_size, on_place_done, on_place_words, on_place_words };

void bloodcast_wl_ask_places(void) {
    static struct zxdg_output_manager_v1 *places;
    if (!places) places = bloodcast_wl_bind(&zxdg_output_manager_v1_interface, 2);
    for (int i = 0; places && i < bloodcast_wl_output_count; i++) {
        if (!bloodcast_wl_outputs[i].place) zxdg_output_v1_add_listener(bloodcast_wl_outputs[i].place = zxdg_output_manager_v1_get_xdg_output(places, bloodcast_wl_outputs[i].output), &place_events, NULL);
    }
}

void bloodcast_wl_origin(const Window *w, float *x, float *y) {
    for (int i = 0; i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].output == ((WlWindow *)w->own)->output) *x += (float)bloodcast_wl_outputs[i].x, *y += (float)bloodcast_wl_outputs[i].y;
}

// --- The server

static void on_global(void *data, struct wl_registry *r, uint32_t name, const char *interface, uint32_t version) {
    (void)data;
    if (global_count < 128) globals[global_count++] = (Global){ name, version, strdup(interface) };
    if (strcmp(interface, wl_output_interface.name) || bloodcast_wl_output_count == 16) return;
    struct wl_output *o = wl_registry_bind(r, name, &wl_output_interface, version < 4 ? version : 4);
    bloodcast_wl_outputs[bloodcast_wl_output_count++] = (Output){ .name = name, .output = o, .scale = 1 };
    wl_output_add_listener(o, &output_events, NULL);
}

static void on_global_gone(void *data, struct wl_registry *r, uint32_t name) {
    (void)data, (void)r;
    for (int i = 0; i < global_count; i++) {
        if (globals[i].name != name) continue;
        free(globals[i].interface);
        globals[i] = globals[--global_count];
        break;
    }
    for (int i = 0; i < bloodcast_wl_output_count; i++) {
        if (bloodcast_wl_outputs[i].name != name) continue;
        for (Window **w = bloodcast_windows(); *w; w++) if ((*w)->with == &bloodcast_wayland && ((WlWindow *)(*w)->own)->output == bloodcast_wl_outputs[i].output) ((WlWindow *)(*w)->own)->output = NULL;
        if (bloodcast_wl_outputs[i].place) zxdg_output_v1_destroy(bloodcast_wl_outputs[i].place);
        if (wl_output_get_version(bloodcast_wl_outputs[i].output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) wl_output_release(bloodcast_wl_outputs[i].output);
        else wl_output_destroy(bloodcast_wl_outputs[i].output);
        free(bloodcast_wl_outputs[i].title);
        bloodcast_wl_outputs[i] = bloodcast_wl_outputs[--bloodcast_wl_output_count];
        break;
    }
}
static const struct wl_registry_listener registry_events = { on_global, on_global_gone };

void *bloodcast_wl_bind_as(const char *name, const struct wl_interface *interface, uint32_t version) {
    if (!bloodcast_wl()) return NULL;
    for (int i = 0; i < global_count; i++) {
        if (strcmp(globals[i].interface, name)) continue;
        if (globals[i].version < version) version = globals[i].version;
        return wl_proxy_marshal_flags((struct wl_proxy *)registry, WL_REGISTRY_BIND, interface, version, 0, globals[i].name, name, version, NULL);
    }
    return NULL;
}

void *bloodcast_wl_bind(const struct wl_interface *interface, uint32_t version) { return bloodcast_wl_bind_as(interface->name, interface, version); }

static void over(void) {
    // The session has ended, or the compositor found fault with us.
    const struct wl_interface *in = NULL;
    uint32_t id, code = wl_display_get_protocol_error(display, &in, &id);
    if (in) fprintf(stderr, "bloodcast: Wayland says no: %s, error %u\n", in->name, code);
    exit(in ? 1 : 0);
}

static bool turn(void) {
    int n = wl_display_dispatch_pending(display);
    if (n < 0 || (wl_display_flush(display) < 0 && wl_display_get_error(display))) over();
    return n > 0;
}

static void readable(void *unused) {
    (void)unused;
    while (wl_display_prepare_read(display)) if (wl_display_dispatch_pending(display) < 0) over();
    if (wl_display_read_events(display) < 0) over();
    turn();
}

bool bloodcast_wl_wait_for(const Stage *at, Stage stage, uint64_t ms) {
    uint64_t until = bloodcast_now_ns() + ms * 1000000;
    while (*at < stage) {
        while (wl_display_prepare_read(display)) if (wl_display_dispatch_pending(display) < 0) over();
        if (*at >= stage) {
            wl_display_cancel_read(display);
            break;
        }
        wl_display_flush(display);
        uint64_t now = bloodcast_now_ns();
        struct pollfd on = { wl_display_get_fd(display), POLLIN, 0 };
        if (now >= until || poll(&on, 1, (int)((until - now) / 1000000) + 1) <= 0) {
            wl_display_cancel_read(display);
            return false;
        }
        if (wl_display_read_events(display) < 0) over();
        turn();
    }
    return true;
}

struct wl_display *bloodcast_wl(void) {
    static bool tried;
    if (tried) return display;
    tried = true;
    const char *name = getenv("WAYLAND_DISPLAY");
    if ((!name || !*name) && !getenv("WAYLAND_SOCKET")) return NULL;
    struct wl_display *made = wl_display_connect(NULL);
    if (!made) return NULL;
    display = made;
    registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_events, NULL);
    wl_display_roundtrip(display);
    bloodcast_watch(wl_display_get_fd(display), readable, NULL);
    bloodcast_each_turn(turn);
    return display;
}

Output *bloodcast_wl_output_of(const struct wl_output *o) {
    for (int i = 0; o && i < bloodcast_wl_output_count; i++) if (bloodcast_wl_outputs[i].output == o) return &bloodcast_wl_outputs[i];
    return NULL;
}

void bloodcast_wl_show_clear(struct wl_surface *surface) {
    static struct wl_buffer *clear;
    if (!clear) {
        struct wl_shm *shm = bloodcast_wl_bind(&wl_shm_interface, 1);
        int fd = memfd_create("bloodcast-clear", MFD_CLOEXEC);
        if (!shm || fd < 0 || ftruncate(fd, 4)) { if (fd >= 0) close(fd); return; }
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4);
        clear = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
    }
    wl_surface_attach(surface, clear, 0, 0);
    wl_surface_damage(surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(surface);
}
