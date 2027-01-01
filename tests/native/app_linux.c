// Writes the file that opens Bloodcast at login while its own path has signs that the desktop file has to escape.
#include "../../native/linux/app.c"
#include <assert.h>

static char home[1024];
const char *bloodcast_home(void) { return home; }

static char *expected_path(const char *path) {
    Text t = {};
    bloodcast_add(&t, "");
    for (const char *c = path; *c; c++) {
        if (*c == '"' || *c == '\\') bloodcast_add(&t, "\\");
        if (*c == '%') bloodcast_add(&t, "%");
        bloodcast_add_bytes(&t, c, 1);
    }
    return t.data;
}

int main(void) {
    const char *self = bloodcast_self_path();
    assert(*self && snprintf(home, sizeof home, "%s", getenv("HOME")) < (int)sizeof home);
    uint64_t on = bloodcast_set_login_item(1);
    char path[2048];
    snprintf(path, sizeof path, "%s/.config/autostart/bloodcast.desktop", home);
    size_t len = 0;
    char *text = bloodcast_read_file(path, &len);
    char *escaped = expected_path(self), *wanted = bloodcast_format("Exec=\"%s\" --autostart\n", escaped);
    bool ok = on == 1 && text && strstr(text, wanted);
    printf("%s app: a program path with signs is written escaped into the login file\n", ok ? "ok  " : "FAIL");
    if (!ok) printf("     wanted <%s>, got <%s>\n", wanted, text ?: "nothing");
    free(text), free(escaped), free(wanted);
    return !ok;
}
