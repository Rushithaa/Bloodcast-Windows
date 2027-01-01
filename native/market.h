// A single install or catalog read at a time. Included by each system's fetcher so that HTTPS always
// uses its bounded, cookie-free, no-redirect path. Only the worker opens the catalog or changes a program.
#include <limits.h>
#include <stdatomic.h>
#include <time.h>
#ifdef _WIN32
#include "windows/posix.h"
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include "linux/digest.h"
#endif

enum { MARKET_LIST = 16 << 20, MARKET_RUN = 4 << 20 };
// How a job ended, besides its size in bytes.
enum { MARKET_RUNNING = -1, MARKET_NETWORK = -2, MARKET_DAMAGED = -3, MARKET_WRITE = -4 };

// getentropy also works with glibc before 2.36. Creation of every temporary name is exclusive.
enum { MARKET_NAME = 128, MARKET_SALT = 18 };

static bool market_temp(char name[MARKET_NAME], const char *task) {
    unsigned salt[2];
    if (getentropy(salt, sizeof salt)) return false;
    snprintf(name, MARKET_NAME, ".%s-%08x-%08x", task, salt[0], salt[1]);
    return true;
}

static bool market_digest(const void *data, size_t size, char hex[65]) {
    unsigned char hash[32];
#ifdef __APPLE__
    if (!CC_SHA256(data, (CC_LONG)size, hash)) return false;
#else
    digest_of(data, size, hash);
#endif
    for (int i = 0; i < 32; ++i) snprintf(hex + 2*i, 3, "%02x", hash[i]);
    return true;
}

// The same alphabet for local files and URL components. No escapes, query, fragment or hidden names.
static bool market_path(const char *path) {
    if (!*path || strlen(path) > 512) return false;
    for (const char *p = path; ; ) {
        size_t n = strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.");
        if (!n || n > 255 || *p == '.') return false;
        p += n;
        if (!*p) return true;
        if (*p++ != '/') return false;
    }
}

#ifndef _WIN32
// All of the plain file `fd`, which is closed, or NULL when it is none or longer than `limit`.
static void *market_read(int fd, size_t limit, size_t *size, time_t *when) {
    if (fd < 0) return NULL;
    struct stat st;
    void *data = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (uint64_t)st.st_size <= limit) {
        size_t n = (size_t)st.st_size;
        data = malloc(n);
        char extra;
        if (!data || read(fd, data, n) != (ssize_t)n || read(fd, &extra, 1) != 0) {
            free(data);
            data = NULL;
        } else {
            *size = n;
            if (when) *when = st.st_mtime;
        }
    }
    close(fd);
    return data;
}

// Walk below the chosen folder one component at a time. Even a link to another file of the same size is refused.
static void *market_file(const char *root, const char *path, size_t limit, size_t *size, time_t *when) {
    if (!market_path(path)) return NULL;
    int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) return NULL;
    char name[513];
    strcpy(name, path);
    char *next = name, *part;
    while ((part = strsep(&next, "/"))) {
        int fd = openat(dir, part, O_NOFOLLOW | O_CLOEXEC | O_RDONLY | (next ? O_DIRECTORY : O_NONBLOCK));
        close(dir);
        if (fd < 0) return NULL;
        dir = fd;
    }
    return market_read(dir, limit, size, when);
}

static bool market_write(int dir, const char *name, const void *bytes, size_t size, mode_t mode) {
    int fd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, bytes, size) == (ssize_t)size && !fchmod(fd, mode) && !fsync(fd);
    if (close(fd) || !ok) { unlinkat(dir, name, 0); return false; }
    return true;
}
#endif

typedef struct {
    char *place, *home, *recipe;
    char *id, *path, *sha, *about, *license;
    void *data;
    size_t size, expected;
    uint64_t catalog;
    bool update, online, cache, downloading, names;
    int failed;
    time_t when;
} MarketJob;

#ifdef _WIN32
#include "windows/market_files.inc"
#else
// Whether the program in `old` is the one that came from the marketplace, by the digest that was noted then. One that somebody made
// or changed by hand is theirs: it is not replaced by another of the same name, which would get its settings and secrets.
static bool market_unchanged(int old) {
    enum { HOW = O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC };
    size_t size = 0, n = 0;
    char hex[65];
    int fd = openat(old, "run", HOW);
    void *program = market_read(fd < 0 ? openat(old, "recipe.txt", HOW) : fd, MARKET_RUN, &size, NULL);
    void *noted = market_read(openat(old, ".market", HOW), 64, &n, NULL);
    bool same = program && noted && n == 64 && market_digest(program, size, hex) && !memcmp(noted, hex, 64);
    free(program);
    free(noted);
    return same;
}

// Never discard an unexpected file in a hand-made extension. An update can replace only what we ship.
static bool market_managed(int old, int stage, bool *kept) {
    int copy = dup(old);
    if (copy < 0) return false;
    DIR *dir = fdopendir(copy);
    if (!dir) { close(copy); return false; }
    int files = 0;
    bool ok = true;
    struct dirent *e;
    while ((errno = 0, e = readdir(dir))) {
        const char *name = e->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        struct stat st;
        if (fstatat(old, name, &st, AT_SYMLINK_NOFOLLOW)) { ok = false; break; }
        if (!strcmp(name, "kept") && S_ISDIR(st.st_mode)) { *kept = true; continue; }
        if (!S_ISREG(st.st_mode)) { ok = false; break; }
        if (!strcmp(name, "run") || !strcmp(name, "recipe.txt") || !strcmp(name, "about.txt")) files++;
        else if (!strcmp(name, "settings.txt") || !strcmp(name, "used.txt") || !strcmp(name, ".DS_Store")) {
            // The same file, with the original name intact until the swap succeeds.
            if (linkat(old, name, stage, name, 0)) { ok = false; break; }
        } else if (strcmp(name, "license.txt") && strcmp(name, ".market")) { ok = false; break; }
    }
    if (errno) ok = false;
    closedir(dir);
    return ok && files == 2 && market_unchanged(old);
}

static bool market_publish(int dir, const char *temp, int stage, const char *id, bool update) {
    int old = -1;
    bool kept = false;
    if (update) {
        old = openat(dir, id, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
        if (old < 0) return false;
        if (!market_managed(old, stage, &kept) || (kept && renameat(old, "kept", stage, "kept"))) {
            close(old);
            return false;
        }
    }
    if (!kept && mkdirat(stage, "kept", 0700)) {
        if (old >= 0) close(old);
        return false;
    }
#ifdef __APPLE__
    bool ok = !renameatx_np(dir, temp, dir, id, update ? RENAME_SWAP : RENAME_EXCL);
#else
    bool ok = !renameat2(dir, temp, dir, id, update ? RENAME_EXCHANGE : RENAME_NOREPLACE);
#endif
    if (!ok) {
        if (kept) renameat(stage, "kept", old, "kept");
        else unlinkat(stage, "kept", AT_REMOVEDIR);
    }
    if (old >= 0) close(old);
    return ok;
}

// Take away what we put into a staging folder, and the folder once it is empty. Never recurse into kept.
static void market_clear(int dir, const char *temp) {
    int left = openat(dir, temp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (left < 0) return;
    static const char *const ours[] = { "run", "recipe.txt", "about.txt", "license.txt", "settings.txt", "used.txt", ".market", ".DS_Store" };
    for (unsigned i = 0; i < sizeof ours / sizeof *ours; i++) unlinkat(left, ours[i], 0);
    unlinkat(left, "kept", AT_REMOVEDIR);
    close(left);
    unlinkat(dir, temp, AT_REMOVEDIR);
}

// The Mac may have lost power in the middle of an install. Its folder is named after the extension, so that saved
// files which were on their way into an update find back. What another Bloodcast just began is left alone.
static void market_sweep(const char *base) {
    int home = open(base, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (home < 0) return;
    int dir = openat(home, "extensions", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(home);
    DIR *all = dir >= 0 ? fdopendir(dir) : NULL;
    if (!all) { if (dir >= 0) close(dir); return; }
    struct dirent *e;
    while ((e = readdir(all))) {
        static const char begin[] = ".install-";
        size_t n = strlen(e->d_name), skip = sizeof begin - 1;
        struct stat st;
        if (n <= skip + MARKET_SALT || n >= MARKET_NAME || strncmp(e->d_name, begin, skip) ||
            fstatat(dir, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISDIR(st.st_mode) || time(NULL) - st.st_mtime < 60) continue;
        char temp[MARKET_NAME], id[MARKET_NAME];
        strcpy(temp, e->d_name);
        snprintf(id, sizeof id, "%.*s", (int)(n - skip - MARKET_SALT), temp + skip);
        if (id[0] == '-' || id[strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-")]) continue;
        int stage = openat(dir, temp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int now = openat(dir, id, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        // Only takes the place of a missing or an empty one.
        if (stage >= 0 && now >= 0) renameat(stage, "kept", now, "kept");
        if (now >= 0) close(now);
        // Without the extension, or beside newer files, the saved ones stay where they are.
        bool saved = stage >= 0 && unlinkat(stage, "kept", AT_REMOVEDIR) && errno != ENOENT;
        if (stage >= 0) close(stage);
        if (!saved) market_clear(dir, temp);
    }
    closedir(all);
}

static bool market_put(MarketJob *j) {
    char hex[65];
    if (!j->data || j->size != j->expected || !market_digest(j->data, j->size, hex) || strcmp(hex, j->sha)) { j->failed = MARKET_DAMAGED; return false; }
    int home = open(j->home, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (home < 0) return false;
    mkdirat(home, "extensions", 0700);
    int dir = openat(home, "extensions", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat there;
    if (dir >= 0 && !j->update && fstatat(dir, j->id, &there, AT_SYMLINK_NOFOLLOW)) {
        // What an earlier one of this name was told in secret is not for this one. It stays, under a name that none can have.
        char told[80], before[80];
        snprintf(told, sizeof told, "secrets/%s.txt", j->id);
        snprintf(before, sizeof before, "secrets/%s.before.txt", j->id);
        renameat(home, told, home, before);
    }
    close(home);
    if (dir < 0) return false;
    char temp[MARKET_NAME], task[80];
    snprintf(task, sizeof task, "install-%s", j->id);
    if (!market_temp(temp, task) || mkdirat(dir, temp, 0700)) { close(dir); return false; }
    int stage = openat(dir, temp, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    // One that is only a recipe is run by Bloodcast's own program, on every system.
    const char *file = strrchr(j->path, '/');
    bool recipe = file && !strcmp(file, "/recipe.txt");
    bool ok = stage >= 0 &&
        market_write(stage, recipe ? "recipe.txt" : "run", j->data, j->size, recipe ? 0644 : 0755) &&
        market_write(stage, "about.txt", j->about, strlen(j->about), 0644) &&
        market_write(stage, "license.txt", j->license, strlen(j->license), 0644) &&
        market_write(stage, ".market", hex, 64, 0644) &&
        market_publish(dir, temp, stage, j->id, j->update);
    if (stage >= 0) close(stage);
    // On success the old program is here. On failure only the staging files are.
    if (!ok || j->update) market_clear(dir, temp);
    close(dir);
    return ok;
}
#endif

static void market_wake(void);
static char *market_cache_dir(void);
static void market_download(const char *url, size_t limit, MarketJob *job);
// How much of it came so far.
static size_t market_came(void);

static void market_free(MarketJob *j) {
    free(j->recipe);
    free(j->place);
    free(j->home);
    free(j->data);
    free(j);
}

// Only a list Blood has accepted is cached. Each source has its own name.
static void market_cache(MarketJob *j, bool write_it) {
    char *folder = market_cache_dir(), name[65];
    if (folder && market_digest(j->place, strlen(j->place), name)) {
        if (!write_it) j->data = market_file(folder, name, MARKET_LIST, &j->size, &j->when);
#ifdef _WIN32
        else market_cache_write(folder, name, j);
#else
        else {
            mkdir(folder, 0700);
            int dir = open(folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            if (dir >= 0) {
                char temp[MARKET_NAME];
                if (market_temp(temp, "list") && market_write(dir, temp, j->data, j->size, 0600))
                    if (renameat(dir, temp, dir, name)) unlinkat(dir, temp, 0);
                close(dir);
            }
        }
#endif
    }
    free(folder);
}

// The main thread owns this job except between start and the worker's last store.
static MarketJob *market_job;
static _Atomic int64_t market_result;

// Runs the same pure reader the tests use. Only a handle crosses threads.
extern uint64_t bloodcast_market_index(const uint8_t *bytes, size_t size, uint64_t arm);
extern uint64_t bloodcast_market_names(const uint8_t *bytes, size_t size, uint64_t arm);
static uint64_t market_arm(void);

static void *market_work(void *arg) {
    MarketJob *j = arg;
    if (j->cache && j->data) {
        market_cache(j, true);
        market_free(j);
        return NULL;
    }
    if (j->home) market_sweep(j->home);
    if (j->cache) market_cache(j, false);
    else if (!j->online) j->data = market_file(j->place, j->path, j->expected, &j->size, NULL);
    if (!j->data && !j->failed) j->failed = j->online ? MARKET_NETWORK : MARKET_DAMAGED;
    if (!j->id && j->data && !memchr(j->data, 0, j->size))
        j->catalog = (j->names ? bloodcast_market_names : bloodcast_market_index)(j->data, j->size, market_arm());
    bool ok = false;
    if (!j->failed) {
        if (j->id) {
            j->failed = MARKET_WRITE;
            ok = market_put(j);
            if (ok) j->failed = 0;
        } else {
            ok = j->catalog != 0;
            if (!ok) j->failed = MARKET_DAMAGED;
        }
    }
    market_result = ok ? (int64_t)j->size : j->failed;
    market_wake();
    return NULL;
}

static void market_start(MarketJob *j) {
    pthread_t thread;
    if (!pthread_create(&thread, NULL, market_work, j)) pthread_detach(thread);
    else if (j->cache && j->data) market_free(j);
    else market_result = MARKET_WRITE;
}

// The main thread can give a chosen install priority over an outstanding list refresh.
// Its callback still owns the abandoned job until the request ends.
uint64_t bloodcast_market_defer(void) {
    if (!market_job || market_job->id || !market_job->downloading) return 0;
    market_job = NULL;
    return 1;
}

static void market_received(MarketJob *j, const void *bytes, size_t n) {
    if (j != market_job) { market_free(j); return; }
    j->downloading = false;
    if (n && n <= j->expected && (j->data = malloc(n))) {
        memcpy(j->data, bytes, n);
        j->size = n;
    } else j->failed = n ? MARKET_DAMAGED : MARKET_NETWORK;
    market_start(j);
}

static uint64_t market_arm(void) {
#if defined(__aarch64__) || defined(__arm64__)
    return 1;
#else
    return 0;
#endif
}

// Without a recipe, read signed.txt from the folder or cache, or fetch a fresh one.
// With change 2 it only makes what the search needs, and never of a fresh one. Otherwise the fields are ID, relative file, digest, manifest and license, separated by NUL.
uint64_t bloodcast_market_begin(const uint8_t *place, size_t plen, const uint8_t *home, size_t hlen,
                                const uint8_t *recipe, size_t len, uint64_t expected, uint64_t change) {
    if (market_job || !plen || plen > 4096 || len > 140000 || expected > MARKET_RUN) return 0;
    MarketJob *j = calloc(1, sizeof *j);
    if (!j) return 0;
    j->place = strndup((const char *)place, plen);
    if (!j->place) goto fail;
    j->online = !strncmp(j->place, "https://", 8);
    j->expected = MARKET_LIST;
    j->path = "signed.txt";
    if (hlen && !(j->home = strndup((const char *)home, hlen))) goto fail;
    j->names = !len && change == 2;
    if (!len) j->cache = j->online && change != 1;
    else {
        if (!hlen || !expected || !(j->recipe = malloc(len + 1))) goto fail;
        memcpy(j->recipe, recipe, len);
        j->recipe[len] = 0;
        char *p = j->recipe;
        char **fields[] = { &j->id, &j->path, &j->sha, &j->about, &j->license };
        for (unsigned i = 0; i < 5; i++) {
            if (p > j->recipe + len) goto fail;
            *fields[i] = p;
            p += strlen(p) + 1;
        }
        if (p != j->recipe + len + 1 || !*j->id || strlen(j->id) > 60 || *j->id == '-' ||
            j->id[strspn(j->id, "abcdefghijklmnopqrstuvwxyz0123456789-")] || !market_path(j->path)) goto fail;
        j->update = change != 0;
        j->expected = expected;
    }
    market_job = j;
    market_result = MARKET_RUNNING;
    if (j->online && !j->cache) {
        char url[4620];
        snprintf(url, sizeof url, "%s/%s", j->place, j->path);
        j->downloading = true;
        market_download(url, j->expected, j);
    } else market_start(j);
    return 1;
fail:
    market_free(j);
    return 0;
}

int64_t bloodcast_market_size(void) { return market_result; }

// How much of a program that is being installed is here, in thousandths.
uint64_t bloodcast_market_share(void) {
    if (!market_job || !market_job->id) return 0;
    size_t came = market_job->downloading ? market_came() : market_job->expected;
    return came < market_job->expected ? came * 1000 / market_job->expected : 1000;
}

uint64_t bloodcast_market_catalog(void) {
    return market_job && market_result > 0 ? market_job->catalog : 0;
}

int64_t bloodcast_market_finish(uint64_t keep) {
    MarketJob *j = market_job;
    if (!j || market_result == MARKET_RUNNING) return 0;
    market_job = NULL;
    time_t when = j->when;
    if (keep && market_result > 0 && j->online && !j->cache && !j->id) {
        j->cache = true;
        market_start(j);
    } else market_free(j);
    return when;
}

#ifndef _WIN32
// The same Trash used by the rest of the launcher. If an extension also has a private file, move both
// in one trip. Keep that file OUTSIDE the extension's readable folder at all times, even during rollback.
extern uint64_t bloodcast_trash(const uint8_t *path, size_t length);

static bool market_bundle(int home, int extensions, int secrets, const char *base, const char *id, const char *file) {
    char temp[MARKET_NAME], path[PATH_MAX];
    if (!market_temp(temp, "remove")) return false;
    if (snprintf(path, sizeof path, "%s/%s/%s", base, temp, id) >= (int)sizeof path) return false;
    if (mkdirat(home, temp, 0700)) return false;
    int parent = openat(home, temp, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    int dir = parent >= 0 && !mkdirat(parent, id, 0700) ? openat(parent, id, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW) : -1;
    bool moved = false;
    if (dir >= 0) {
        // Restore the bundle by putting its two subfolders back into the configuration folder.
        char program[96], private_file[96];
        snprintf(program, sizeof program, "extensions/%s", id);
        snprintf(private_file, sizeof private_file, "secrets/%s", file);
        if (!mkdirat(dir, "extensions", 0700) && !mkdirat(dir, "secrets", 0700) &&
            !renameat(extensions, id, dir, program)) {
            if (!renameat(secrets, file, dir, private_file)) {
                moved = bloodcast_trash((const uint8_t *)path, strlen(path)) == 1;
                if (!moved) renameat(dir, private_file, secrets, file);
            }
            if (!moved) renameat(dir, program, extensions, id);
        }
        if (!moved) {
            unlinkat(dir, "secrets", AT_REMOVEDIR);
            unlinkat(dir, "extensions", AT_REMOVEDIR);
            unlinkat(parent, id, AT_REMOVEDIR);
        }
        close(dir);
    }
    if (parent >= 0) close(parent);
    unlinkat(home, temp, AT_REMOVEDIR);
    return moved;
}

uint64_t bloodcast_market_trash(const uint8_t *folder, size_t length, const uint8_t *name, size_t n) {
    if (!length || length >= PATH_MAX || !n || n > 60) return 0;
    char base[PATH_MAX], id[61], file[65], path[PATH_MAX];
    memcpy(base, folder, length);
    base[length] = 0;
    memcpy(id, name, n);
    id[n] = 0;
    if (id[0] == '-' || strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") != n) return 0;
    snprintf(file, sizeof file, "%s.txt", id);
    if (snprintf(path, sizeof path, "%s/extensions/%s", base, id) >= (int)sizeof path) return 0;
    int home = open(base, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (home < 0) return 0;
    int extensions = openat(home, "extensions", O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    int secrets = openat(home, "secrets", O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    bool none = secrets < 0 && errno == ENOENT;
    struct stat st;
    bool present = secrets >= 0 && !fstatat(secrets, file, &st, AT_SYMLINK_NOFOLLOW);
    if (secrets >= 0 && !present && errno == ENOENT) none = true;
    bool ok = false;
    if (extensions >= 0 && none) ok = bloodcast_trash((const uint8_t *)path, strlen(path)) == 1;
    else if (extensions >= 0 && present && S_ISREG(st.st_mode))
        ok = market_bundle(home, extensions, secrets, base, id, file);
    if (secrets >= 0) close(secrets);
    if (extensions >= 0) close(extensions);
    close(home);
    return ok;
}
#endif
