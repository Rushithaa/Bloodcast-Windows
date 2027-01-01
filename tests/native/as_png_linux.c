// A picture written as a PNG by a process of its own, which is this program again.
#include "../../native/linux/altered.c"
#include <assert.h>

Tool *bloodcast_tool(int folder, const char *input, char **argv, Fetched done, void *data) { return (void)folder, (void)input, (void)argv, (void)done, (void)data, NULL; }

static char **words;
bool bloodcast_started_as(const char *word) { return words[1] && !strcmp(words[1], word); }

int main(int count, char **names) {
    words = names;
    if (bloodcast_png_written()) return 0;
    assert(count == 3);
    int good = open(names[1], O_RDONLY | O_CLOEXEC), broken = open(names[2], O_RDONLY | O_CLOEXEC);
    assert(good >= 0 && broken >= 0);
    size_t len = 0;
    uint8_t *png = bloodcast_as_png(good, &len);
    bool written = png && len > 33 && !memcmp(png, "\211PNG\r\n\032\n", 8) && png[19] == 2 && png[23] == 1;
    printf("%s as png: a picture of another kind, with its size\n", written ? "ok  " : "FAIL");
    bool none = !bloodcast_as_png(broken, &len);
    printf("%s as png: what is no picture gives none\n", none ? "ok  " : "FAIL");
    free(png);
    return !(written && none);
}
