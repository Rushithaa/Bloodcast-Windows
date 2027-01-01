// Holds Control in a window that then loses the keyboard, or closes: nobody tells that it was let go.
#include "../../native/linux/window.c"
#include "../../native/linux/keys.c"

static int failed;
static void expect(const char *what, bool ok) { printf("%s keys: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }

bool bloodcast_recorded(uint32_t mods, int32_t key) { (void)mods, (void)key; return false; }
void bloodcast_record_ends(void) {}
bool bloodcast_method_takes(Window *w, Keyboard *k, const Press *p) { (void)w, (void)k, (void)p; return false; }
void bloodcast_method_moved(void) {}
void bloodcast_method_gone(Window *w) { (void)w; }
void bloodcast_reader_windows(void) {}
void bloodcast_access_free(Window *w) { (void)w; }
void bloodcast_flow_closes(Window *w) { (void)w; }
void bloodcast_liquid_end(void) {}
// No window here has a display or a graphics card.
const Backend bloodcast_x11, bloodcast_wayland;
bool bloodcast_wl_places(void) { return false; }
void bloodcast_method_find(void) {}
void bloodcast_gpu_look(BloodcastGpu *g, const BloodcastLook *look) { (void)g, (void)look; }
int bloodcast_gpu_backdrop_fd(BloodcastGpu *g) { (void)g; return -1; }
void bloodcast_gpu_after_hide(BloodcastGpu *g) { (void)g; }
void bloodcast_gpu_destroy(BloodcastGpu *g) { (void)g; }

int main(void) {
    Keyboard k = {};
    const Press control = { .sym = XKB_KEY_Control_L }, letter = { .sym = XKB_KEY_a, .letter = 'a', .mods = MOD_CTRL };
    const uint64_t search = HOST(open)(560, 56, (const uint8_t *)"", 0, WINDOW_PANEL | WINDOW_HEADLESS), settings = HOST(open)(760, 500, (const uint8_t *)"", 0, WINDOW_HEADLESS);
    bloodcast_set_focus(window_of(search), true);
    bloodcast_press(window_of(search), &k, &control);
    expect("Control is held", bloodcast_holds_command());
    bloodcast_press(window_of(search), &k, &letter);
    expect("with a letter it is a shortcut", !bloodcast_holds_command());
    bloodcast_press(window_of(search), &k, &control);
    bloodcast_set_focus(window_of(search), false);
    bloodcast_set_focus(window_of(search), true);
    expect("what was held before the keyboard went elsewhere is not held when it is back", !bloodcast_holds_command());
    bloodcast_press(window_of(settings), &k, &control);
    HOST(close)(settings);
    expect("nor is anything in a window that closed", !bloodcast_holds_command());
    HOST(close)(search);
    return failed != 0;
}
