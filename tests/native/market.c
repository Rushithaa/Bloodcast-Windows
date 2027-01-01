// Runs in a throwaway folder. The network and the user's files are never used.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "../../native/market.h"

uint64_t bloodcast_market_index(const uint8_t *bytes, size_t size, uint64_t arm) {
    (void)arm;
    return size == 6 && !memcmp(bytes, "sample", 6) ? 42 : 0;
}

uint64_t bloodcast_market_names(const uint8_t *bytes, size_t size, uint64_t arm) { return bloodcast_market_index(bytes, size, arm) ? 43 : 0; }

static bool allow_trash;
uint64_t bloodcast_trash(const uint8_t *path, size_t length) {
    assert(strlen((const char *)path) == length);
    return allow_trash && !rename((const char *)path, "Trash/pens");
}

static bool trash_pens(void) {
    return bloodcast_market_trash((const uint8_t *)"home", 4, (const uint8_t *)"pens", 4);
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static bool done;

static void market_wake(void) {
    pthread_mutex_lock(&lock);
    done = true;
    pthread_cond_signal(&ready);
    pthread_mutex_unlock(&lock);
}

static char *market_cache_dir(void) { return strdup("cache"); }

static MarketJob *held;

static size_t arrived;
static size_t market_came(void) { return arrived; }

static void market_download(const char *url, size_t limit, MarketJob *job) {
    if (!strncmp(url, "https://slow.example.org/", 25)) { held = job; return; }
    assert(!strcmp(url, "https://example.org/items/signed.txt") && limit == MARKET_LIST);
    market_received(job, "sample", 6);
}

static bool request(const char *place, const char *recipe, size_t n, size_t size, unsigned change) {
    if (!bloodcast_market_begin((const uint8_t *)place, strlen(place), (const uint8_t *)"home", 4,
                                (const uint8_t *)recipe, n, size, change)) return false;
    pthread_mutex_lock(&lock);
    while (!done) pthread_cond_wait(&ready, &lock);
    done = false;
    pthread_mutex_unlock(&lock);
    bool ok = bloodcast_market_size() > 0;
    if (ok && !n) assert(bloodcast_market_catalog() == (change == 2 ? 43 : 42));
    bloodcast_market_finish(0);
    return ok;
}

#define HASH "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
#define RECIPE "pens\0bin/run\0" HASH "\0name Pens\0terms"
#define PUT(recipe, size, update) request("store", recipe, sizeof(recipe)-1, size, update)

static void check(const char *path, const char *expected) {
    size_t n = 0;
    void *bytes = market_file("home/extensions/pens", path, 65536, &n, NULL);
    assert(bytes && n == strlen(expected) && !memcmp(bytes, expected, n));
    free(bytes);
}

int main(int argc, char **argv) {
    assert(argc == 2 && !chdir(argv[1]));
    assert(!mkdir("home", 0700) && !mkdir("store", 0700) && !mkdir("store/bin", 0700));
    assert(market_write(AT_FDCWD, "store/bin/run", "abc", 3, 0600));
    assert(market_write(AT_FDCWD, "store/signed.txt", "sample", 6, 0600));
    assert(request("store", "", 0, 0, false));
    assert(request("https://example.org/items", "", 0, 0, true));
    const uint8_t slow[] = "https://slow.example.org";
    // What has come of a program is told in thousandths, and nothing of a list.
    assert(!bloodcast_market_share());
    assert(bloodcast_market_begin(slow, sizeof slow - 1, (const uint8_t *)"home", 4, (const uint8_t *)RECIPE, sizeof RECIPE - 1, 3, 0));
    assert(!bloodcast_market_share());
    arrived = 1;
    assert(bloodcast_market_share() == 333);
    arrived = 9;
    assert(bloodcast_market_share() == 1000);
    market_received(held, "bad", 3);
    while (!done) usleep(1000);
    done = false;
    assert(bloodcast_market_size() == MARKET_DAMAGED && !bloodcast_market_finish(0) && !bloodcast_market_share());
    assert(bloodcast_market_begin(slow, sizeof slow - 1, NULL, 0, NULL, 0, 0, 1));
    assert(held && bloodcast_market_defer() && !bloodcast_market_defer());
    assert(request("store", "", 0, 0, false));
    market_received(held, "late", 4);
    assert(!market_job);
    MarketJob list = { .place = "https://example.org/items", .data = "sample", .size = 6 };
    market_cache(&list, true);
    assert(request(list.place, "", 0, 0, false));
    assert(!request("https://example.org/else", "", 0, 0, false));
    // What the search needs comes from the list that is here. Without one nobody is asked, or `market_download` would stop this.
    assert(request(list.place, "", 0, 0, 2) && request("store", "", 0, 0, 2) && !request("https://example.org/else", "", 0, 0, 2));
    assert(!symlink("bin", "store/link") && !symlink("bin/run", "store/go"));
    const char *bad[] = {"", "/", "../x", "bin/../run", "bin//run", "bin/", "%2e%2e", "https://else", "run?x", "bin\\run", ".file"};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) assert(!market_path(bad[i]));
    assert(!PUT("pens\0go\0" HASH "\0a\0b", 3, false));
    assert(!PUT("pens\0link/run\0" HASH "\0a\0b", 3, false));
    assert(!PUT("../pens\0bin/run\0" HASH "\0a\0b", 3, false));
    assert(!PUT("pens\0bin/run", 3, false));
    assert(!PUT(RECIPE, 2, false) && !PUT(RECIPE, 4, false));
    assert(!PUT(RECIPE, 3, true));
    assert(PUT(RECIPE, 3, false));
    assert(!PUT(RECIPE, 3, false));
    struct stat st;
    assert(!stat("home/extensions/pens/run", &st) && (st.st_mode & 0777) == 0755);
    check("run", "abc");
    check("about.txt", "name Pens");
    check("license.txt", "terms");
    assert(!stat("home/extensions/pens/kept", &st) && S_ISDIR(st.st_mode));
    assert(market_write(AT_FDCWD, "home/extensions/pens/kept/drawing", "mine", 4, 0600));
    // Fail the final directory swap after kept has been handed over.
    int parent = open("home/extensions", O_DIRECTORY | O_RDONLY);
    assert(parent >= 0 && !mkdirat(parent, ".stage", 0700));
    int staging = openat(parent, ".stage", O_DIRECTORY | O_RDONLY);
    assert(staging >= 0 && !market_publish(parent, ".missing", staging, "pens", true));
    close(staging);
    close(parent);
    check("kept/drawing", "mine");
    assert(!mkdir("home/secrets", 0700));
    assert(market_write(AT_FDCWD, "home/secrets/pens.txt", "private", 7, 0600));
    assert(market_write(AT_FDCWD, "home/secrets/other.txt", "other", 5, 0600));
    assert(market_write(AT_FDCWD, "home/extensions/pens/settings.txt", "large", 5, 0600));
    struct stat settings, secret;
    assert(!stat("home/extensions/pens/settings.txt", &settings));
    // What was counted goes along, and does not keep the new one out.
    assert(market_write(AT_FDCWD, "home/extensions/pens/used.txt", "5 1 used clipboard", 18, 0600));
    assert(!stat("home/secrets/pens.txt", &secret));
    assert(!PUT("pens\0bin/run\0bad\0wrong\0b", 3, true));
    check("about.txt", "name Pens");
    check("kept/drawing", "mine");
    assert(PUT("pens\0bin/run\0" HASH "\0name New Pens\0new terms", 3, true));
    check("about.txt", "name New Pens");
    check("license.txt", "new terms");
    check("settings.txt", "large");
    assert(!stat("home/extensions/pens/settings.txt", &st) && st.st_ino == settings.st_ino);
    assert(!stat("home/secrets/pens.txt", &st) && st.st_ino == secret.st_ino);
    check("kept/drawing", "mine");
    // What a power cut leaves: the saved files of pens on their way, a half-written new one, and files whose program is gone.
    #define CUT "-01234567-89abcdef"
    const struct timeval old[2] = { { .tv_sec = 1000 }, { .tv_sec = 1000 } };
    assert(!mkdir("home/extensions/.install-pens" CUT, 0700) && !rename("home/extensions/pens/kept", "home/extensions/.install-pens" CUT "/kept"));
    assert(market_write(AT_FDCWD, "home/extensions/.install-pens" CUT "/run", "ab", 2, 0755));
    assert(!mkdir("home/extensions/.install-new" CUT, 0700) && !mkdir("home/extensions/.install-new" CUT "/kept", 0700));
    assert(!mkdir("home/extensions/.install-gone" CUT, 0700) && !mkdir("home/extensions/.install-gone" CUT "/kept", 0700));
    assert(market_write(AT_FDCWD, "home/extensions/.install-gone" CUT "/kept/drawing", "mine", 4, 0600));
    assert(!mkdir("home/extensions/pens/kept", 0700));
    assert(!utimes("home/extensions/.install-new" CUT, old) && !utimes("home/extensions/.install-gone" CUT, old));
    // A staging folder whose name is no id can't move its files out of the extension folder.
    assert(!mkdir("home/extensions/.install-..-01234567-89abcdef", 0700));
    assert(!mkdir("home/extensions/.install-..-01234567-89abcdef/kept", 0700));
    assert(market_write(AT_FDCWD, "home/extensions/.install-..-01234567-89abcdef/kept/out", "mine", 4, 0600));
    assert(!utimes("home/extensions/.install-..-01234567-89abcdef", old));
    // One that was begun just now may still be at work.
    assert(request("store", "", 0, 0, false));
    assert(access("home/extensions/pens/kept/drawing", F_OK) && !access("home/extensions/.install-pens" CUT "/run", F_OK));
    assert(!utimes("home/extensions/.install-pens" CUT, old));
    assert(request("store", "", 0, 0, false));
    assert(access("home/kept", F_OK) != 0 && access("home/extensions/kept", F_OK) != 0);
    assert(access("home/extensions/.install-..-01234567-89abcdef/kept/out", F_OK) == 0);
    check("kept/drawing", "mine");
    check("run", "abc");
    assert(access("home/extensions/.install-pens" CUT, F_OK) && access("home/extensions/.install-new" CUT, F_OK));
    assert(!access("home/extensions/.install-gone" CUT "/kept/drawing", F_OK));
    assert(market_write(AT_FDCWD, "home/extensions/pens/my-file", "mine", 4, 0600));
    assert(!PUT(RECIPE, 3, true));
    check("about.txt", "name New Pens");
    check("my-file", "mine");
    check("kept/drawing", "mine");
    assert(!mkdir("Trash", 0700));
    assert(!trash_pens());
    check("settings.txt", "large");
    check("kept/drawing", "mine");
    assert(!stat("home/secrets/pens.txt", &st) && st.st_ino == secret.st_ino);
    allow_trash = true;
    assert(trash_pens());
    assert(access("home/extensions/pens", F_OK) && access("home/secrets/pens.txt", F_OK));
    assert(!stat("Trash/pens/secrets/pens.txt", &st) && st.st_ino == secret.st_ino);
    assert(!stat("Trash/pens/extensions/pens/settings.txt", &st) && st.st_ino == settings.st_ino);
    assert(!access("Trash/pens/extensions/pens/kept/drawing", F_OK));
    assert(!access("home/secrets/other.txt", F_OK));
    // Without its own secret the extension itself goes into the Trash, exactly like other folders.
    assert(!rename("Trash/pens", "Trash/with-secrets"));
    assert(PUT(RECIPE, 3, false));
    assert(!bloodcast_market_trash((const uint8_t *)"home", 4, (const uint8_t *)"../pens", 7));
    assert(trash_pens());
    assert(!access("Trash/pens/run", F_OK) && !access("Trash/pens/kept", F_OK));
    // One that is only a recipe has no program, and can become one with a program and back.
    #define TEXT "pens\0bin/recipe.txt\0" HASH "\0name Pens\0terms"
    assert(!rename("Trash/pens", "Trash/program"));
    assert(market_write(AT_FDCWD, "store/bin/recipe.txt", "abc", 3, 0600));
    assert(PUT(TEXT, 3, false));
    assert(!stat("home/extensions/pens/recipe.txt", &st) && (st.st_mode & 0777) == 0644 && access("home/extensions/pens/run", F_OK));
    assert(PUT(RECIPE, 3, true));
    assert(!access("home/extensions/pens/run", F_OK) && access("home/extensions/pens/recipe.txt", F_OK));
    assert(PUT(TEXT, 3, true));
    assert(access("home/extensions/pens/run", F_OK));
    check("recipe.txt", "abc");
    assert(trash_pens());
    assert(!access("home/secrets/other.txt", F_OK));
    // What an earlier one of that name was told in secret is not for the next, and is not lost either.
    assert(!rename("Trash/pens", "Trash/recipe"));
    assert(market_write(AT_FDCWD, "home/secrets/pens.txt", "private", 7, 0600));
    assert(PUT(RECIPE, 3, false));
    assert(access("home/secrets/pens.txt", F_OK) && !access("home/secrets/pens.before.txt", F_OK));
    // One that is there keeps its own when it can't be put there again.
    assert(market_write(AT_FDCWD, "home/secrets/pens.txt", "private", 7, 0600) && !PUT(RECIPE, 3, false));
    assert(!access("home/secrets/pens.txt", F_OK));
    // One that somebody changed by hand, or made, is theirs, also when it has the same name.
    assert(PUT(RECIPE, 3, true) && !unlink("home/extensions/pens/run"));
    assert(market_write(AT_FDCWD, "home/extensions/pens/run", "abd", 3, 0755) && !PUT(RECIPE, 3, true));
    assert(!unlink("home/extensions/pens/run") && market_write(AT_FDCWD, "home/extensions/pens/run", "abc", 3, 0755) && PUT(RECIPE, 3, true));
    assert(!unlink("home/extensions/pens/.market") && !PUT(RECIPE, 3, true));
    check("run", "abc");
    check("about.txt", "name Pens");
    puts("ok: catalog, HTTPS handoff, cache, install, update, settings, secrets, power cut, Trash and rollback");
}
