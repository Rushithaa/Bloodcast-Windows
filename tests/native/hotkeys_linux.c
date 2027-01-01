// Runs desktop tools for shortcuts while one of them hangs and one prints too much.
#include "../../native/linux/hotkeys.c"
#include <assert.h>
#ifdef HAVE_GLIB
#include <glib.h>
#endif

// The search, for the shortcut that opens and closes it.
static Window search = { .kind = WINDOW_PANEL };
static Window *windows[] = { &search, NULL };
static bool up;
static bool placed(Window *w) { (void)w; return up; }
static const Backend made_up = { .ready = placed };
static int heard;
Window **bloodcast_windows(void) { return windows; }
Window *bloodcast_palette_window(void) { return &search; }
void bloodcast_push(Window *w, HostEvent ev) { (void)w; heard += ev.kind == EV_HOTKEY; }

static bool hears(const char *what, bool visible, uint64_t asked_at, uint64_t seen_at, bool wanted) {
    search = (Window){ .kind = WINDOW_PANEL, .with = &made_up, .visible = visible, .asked_at = asked_at, .seen_at = seen_at };
    heard = 0;
    bloodcast_hotkey_pressed(1);
    bool ok = heard == wanted;
    printf("%s hotkeys: %s\n", ok ? "ok  " : "FAIL", what);
    return ok;
}

int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) return 0;
    uint64_t now = bloodcast_now_ns();
    bool pressed = hears("a press opens the search", false, 0, 0, true);
    pressed &= hears("another one before the desktop has put it up leaves it open", true, now, 0, false);
    pressed &= hears("one that the desktop never puts up can be closed", true, now - 6000000000u, 0, true);
    up = true;
    pressed &= hears("another one before its first picture leaves it open", true, now - 6000000000u, 0, false);
    pressed &= hears("so does one that waited for that picture", true, now, bloodcast_now_ns(), false);
    pressed &= hears("one after that closes it", true, now, bloodcast_now_ns() - 200000000u, true);
    search = (Window){ .kind = WINDOW_PANEL, .events = { { .kind = EV_HOTKEY, .a = 1 } }, .tail = 1 };
    heard = 0;
    bloodcast_hotkey_pressed(1);
    pressed &= !heard;
    printf("%s hotkeys: two presses while the program was busy count as one\n", heard ? "FAIL" : "ok  ");
    uint64_t started = bloodcast_now_ns();
    char *out = bloodcast_output_of((char *[]){ "sh", "-c", "sleep 20", NULL });
    uint64_t took = (bloodcast_now_ns() - started) / 1000000ull;
    bool hung = !out && took >= 9000 && took < 14000;
    printf("%s hotkeys: a program that hangs is given up after ten seconds\n", hung ? "ok  " : "FAIL");
    free(out);
    char *said = bloodcast_output_of((char *[]){ "sh", "-c", "printf hello", NULL });
    bool good = said && !strcmp(said, "hello");
    printf("%s hotkeys: a program that answers is heard\n", good ? "ok  " : "FAIL");
    free(said);
    char *much = bloodcast_output_of((char *[]){ "sh", "-c", "head -c 2000000 /dev/zero | tr '\\0' x", NULL });
    bool capped = !much;
    printf("%s hotkeys: a program that prints too much is given up\n", capped ? "ok  " : "FAIL");
    free(much);
    char *command = press_command(1);
    bool ran = command && system(command) == 0;
    printf("%s hotkeys: a program path with signs is quoted in the command of a shortcut\n", ran ? "ok  " : "FAIL");
    if (!ran) printf("     command <%s>\n", command ?: "nothing");
#ifdef HAVE_GLIB
    char *text = command ? variant_text(command) : NULL;
    GError *why = NULL;
    GVariant *value = text ? g_variant_parse(G_VARIANT_TYPE_STRING, text, NULL, NULL, &why) : NULL;
    const char *inside = value ? g_variant_get_string(value, NULL) : NULL;
    char **words = NULL;
    int count = 0;
    bool parsed = value && !why && inside && g_shell_parse_argv(inside, &count, &words, NULL);
    bool gnome = parsed && count == 2 && !strcmp(words[0], bloodcast_self_path()) && !strcmp(words[1], "toggle");
    if (!gnome) printf("     GVariant <%s> became <%s>\n", text ?: "nothing", inside ?: "nothing");
    if (words) g_strfreev(words);
    if (value) g_variant_unref(value);
    if (why) g_error_free(why);
    printf("%s hotkeys: GNOME reads the path with signs through GVariant text\n", gnome ? "ok  " : "FAIL");
    free(text);
#endif
    free(command);
#ifdef HAVE_GLIB
    return !(pressed && hung && good && capped && ran && gnome);
#else
    return !(pressed && hung && good && capped && ran);
#endif
}
