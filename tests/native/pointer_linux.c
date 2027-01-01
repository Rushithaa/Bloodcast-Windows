// The pictures of the pointers: from a theme, from one that it builds on, and from a file that is damaged.
#include "../../native/linux/pointer.c"
#include <sys/stat.h>
#include "x_server.inc"

static const char *theme = "fine";
char *bloodcast_x_resource(const char *key) { return !strcmp(key, "Xcursor.theme") ? strdup(theme) : !strcmp(key, "Xcursor.size") ? strdup("24") : NULL; }
char *bloodcast_x_setting(const char *key) { (void)key; return NULL; }
const char *const *bloodcast_data_dirs(void) { static const char *const none[] = { NULL }; return none; }
char *bloodcast_entry(const char *text, const char *group, const char *key, bool translated) {
    (void)group, (void)translated;
    const char *at = strstr(text, key);
    return at ? strndup(at + strlen(key) + 1, strcspn(at + strlen(key) + 1, "\n")) : NULL;
}

static void put(const char *name, const char *file, const void *bytes, size_t len) {
    char *in = bloodcast_format("%s/.icons", bloodcast_home()), *dir = bloodcast_format("%s/%s", in, name), *cursors = bloodcast_format("%s/cursors", dir), *path = bloodcast_format("%s/%s", dir, file);
    mkdir(in, 0700), mkdir(dir, 0700), mkdir(cursors, 0700);
    FILE *f = fopen(path, "w");
    fwrite(bytes, 1, len, f), fclose(f);
    free(in), free(dir), free(cursors), free(path);
}

// A file with a picture of 24 and one of 48 dots.
static size_t cursor_file(uint32_t *out) {
    uint32_t at = 0, sizes[] = { 48, 24 };
    memcpy(out, "Xcur", 4), out[1] = 16, out[2] = 0x10000, out[3] = 2, at = 10;
    for (int i = 0; i < 2; i++) {
        uint32_t s = sizes[i], *list = out + 4 + i * 3;
        list[0] = 0xFFFD0002, list[1] = s, list[2] = at * 4;
        uint32_t head[9] = { 36, 0xFFFD0002, s, 1, s, s, 3, 4, 50 };
        memcpy(out + at, head, sizeof head), at += 9;
        for (uint32_t k = 0; k < s * s; k++) out[at++] = 0xFFFF0000;
    }
    return at * 4;
}

int main(void) {
    alarm(50);
    unsetenv("XCURSOR_THEME"), unsetenv("XCURSOR_SIZE");
    open_server();
    static uint32_t file[4000];
    size_t len = cursor_file(file), n = 0;
    put("fine", "cursors/xterm", file, len);
    put("built", "index.theme", "Inherits=built,fine\n", 20);
    char *found = in_theme("built", POINTER_TEXT, &n, 0);
    expect("pointer: what a theme lacks comes from the one it builds on", found && n == len);
    free(found);
    put("round", "index.theme", "Inherits=about\n", 15), put("about", "index.theme", "Inherits=round\n", 15);
    expect("pointer: two that build on each other come to an end", !in_theme("round", POINTER_TEXT, &n, 0));
    xcb_cursor_t made_of = from_file((char *)file, len, 24);
    expect("pointer: the server takes the picture", made_of && !faults());
    // Each a copy of its own size, so that a step too far is noticed.
    for (size_t part = 0; part < len; part += part < 200 ? 1 : 97) {
        char *some = malloc(part + 1);
        memcpy(some, file, part);
        some = realloc(some, part ? part : 1);
        from_file(some, part, part % 2 ? 24 : 48);
        free(some);
    }
    uint32_t bad[] = { 0xFFFFFFFF, 0x7FFFFFFF, 0, 513 };
    for (size_t i = 1; i < 20; i++) for (size_t k = 0; k < 4; k++) {
        uint32_t *other = malloc(len);
        memcpy(other, file, len), other[i] = bad[k];
        from_file((char *)other, len, 24);
        free(other);
    }
    expect("pointer: a file that is cut off or damaged does no harm", !faults());
    xcb_cursor_t text = bloodcast_x_pointer(POINTER_TEXT);
    expect("pointer: it is made once", text && bloodcast_x_pointer(POINTER_TEXT) == text && !faults());
    theme = "nothing";
    bloodcast_x_pointers_changed();
    text = bloodcast_x_pointer(POINTER_TEXT);
    expect("pointer: without a theme the server's own is taken", text && bloodcast_x_pointer(POINTER_CROSS) && bloodcast_x_no_pointer() && !faults());
    xcb_disconnect(server);
    return failed != 0;
}
