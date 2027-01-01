// What Sway, i3 and Hyprland say about windows, cut into the buffers of the window list.
#include "../../native/linux/windows_ipc.c"
#include "../../native/charset.h"
#include <stdio.h>

static int failed;
static void expect(const char *what, bool ok) { printf("%s ipc: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok, fflush(stdout); }

int main(void) {
    char out[40], raw[256] = "\"";
    size_t at = 1;
    for (int i = 0; i < 40; i++) raw[at++] = (char)0xC3, raw[at++] = (char)0xA9;
    raw[at++] = '"', raw[at] = 0;
    text(raw, out, sizeof out);
    expect("a title of two-byte letters is cut before a whole one", strlen(out) == 38 && is_utf8((unsigned char *)out, strlen(out)));
    strcpy(raw, "\"");
    at = 1;
    for (int i = 0; i < 40; i++) memcpy(raw + at, "\xE6\x97\xA5", 3), at += 3;
    raw[at++] = '"', raw[at] = 0;
    text(raw, out, sizeof out);
    expect("a title of three-byte letters is cut before a whole one", strlen(out) == 39 && is_utf8((unsigned char *)out, strlen(out)));
    strcpy(raw, "\"\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\\u00e9\"");
    text(raw, out, sizeof out);
    expect("escaped letters are written whole", strlen(out) == 38 && is_utf8((unsigned char *)out, strlen(out)));
    strcpy(raw, "\"a\\tb\\u00e9\"");
    text(raw, out, sizeof out);
    expect("escapes still read as before", !strcmp(out, "a b\xC3\xA9"));
    return failed != 0;
}
