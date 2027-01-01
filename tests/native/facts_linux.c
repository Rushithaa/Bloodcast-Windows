// Reads recently used files again when the folder changed within the same second.
#include "../../native/linux/facts.c"
#include <assert.h>
#include <fcntl.h>

static void count_it(void *data, const char *path, time_t when) {
    (void)path, (void)when;
    (*(int *)data)++;
}

static void lay(const char *folder, const char *name, const char *url) {
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "w");
    assert(f);
    fprintf(f, "[Desktop Entry]\nURL[$e]=%s\n", url);
    assert(fclose(f) == 0);
}

int main(int count, char **args) {
    assert(count == 2);
    char data[1024], home[1024], folder[1200], recent[1400];
    snprintf(home, sizeof home, "%s/home", args[1]);
    snprintf(data, sizeof data, "%s/data", args[1]);
    snprintf(folder, sizeof folder, "%s/RecentDocuments", data);
    snprintf(recent, sizeof recent, "%s/recently-used.xbel", data);
    assert(!mkdir(home, 0700) || errno == EEXIST);
    assert(!mkdir(data, 0700) || errno == EEXIST);
    assert(!mkdir(folder, 0700) || errno == EEXIST);
    setenv("HOME", home, 1);
    setenv("XDG_DATA_HOME", data, 1);
    (void)recent;
    lay(folder, "one.desktop", "file:///home/one.txt");
    struct timespec first = { .tv_sec = 1000000, .tv_nsec = 100 };
    assert(!utimensat(AT_FDCWD, folder, (struct timespec[]){ first, first }, 0));
    int before = 0;
    bloodcast_each_recent(count_it, &before);
    lay(folder, "two.desktop", "file:///home/two.txt");
    struct timespec second = { .tv_sec = 1000000, .tv_nsec = 200 };
    assert(!utimensat(AT_FDCWD, folder, (struct timespec[]){ second, second }, 0));
    int after = 0;
    bloodcast_each_recent(count_it, &after);
    bool ok = before == 1 && after == 2;
    printf("%s facts: a recent folder that changed in the same second is read again\n", ok ? "ok  " : "FAIL");
    if (!ok) printf("     before %d after %d\n", before, after);
    return !ok;
}
