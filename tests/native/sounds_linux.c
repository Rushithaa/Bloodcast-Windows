// Asks for the sound devices as the search does, and prints the answer: `sounds 0`, or with 1 or 2 and a name to choose one.
#include "../../native/linux/desktop.h"
#include "../../native/linux/host.h"
#include <unistd.h>

void bloodcast_sounds_ask(uint64_t what, const uint8_t *id, size_t len);
uint64_t bloodcast_sounds_told(uint8_t *out, size_t cap);

// From launch.c, which needs more of a desktop than this.
bool bloodcast_in_path(const char *name) {
    char *all = strdup(getenv("PATH")), *rest = all, full[1000];
    bool found = false;
    for (char *dir; !found && (dir = strsep(&rest, ":"));) snprintf(full, sizeof full, "%s/%s", dir, name), found = !access(full, X_OK);
    free(all);
    return found;
}

int main(int argc, char **argv) {
    static uint8_t out[65536];
    const char *id = argc > 2 ? argv[2] : "";
    uint64_t began = bloodcast_now_ns(), n = 0;
    bloodcast_sounds_ask(argc > 1 ? strtoul(argv[1], NULL, 10) : 0, (const uint8_t *)id, strlen(id));
    if (bloodcast_now_ns() - began > 50000000) puts("it was waited for");
    while (!(n = bloodcast_sounds_told(out, sizeof out)) && bloodcast_now_ns() - began < 5000000000u) bloodcast_pump(50);
    fwrite(out, 1, n, stdout);
    return 0;
}
