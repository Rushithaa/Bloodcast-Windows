// The icons and names of apps from before, in a file. macOS takes 30 ms until it has the first icon for a new process and up to
// 2 ms for each, and reading one here takes 0.01. Only the user can read it, and it is begun anew with
// every other version of Bloodcast or macOS, when it is full, and after a week.
#import "shared.h"
#import <Metal/Metal.h>
#include <fcntl.h>
#include <pthread/spawn.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>

enum { SLOTS = 2048, WEEK = 7 * 24 * 3600 };
typedef struct { uint64_t of; int64_t since; uint32_t used, slots; uint64_t none[5]; } Head;
// Two sums of what it is of, one of what is in it, and where that is.
typedef struct { uint64_t a, b, sum; uint32_t at, len; } Slot;

static uint64_t sum_of(uint64_t h, const void *bytes, size_t len) {
    const uint8_t *p = bytes;
    for (uint64_t w; len >= sizeof w; p += sizeof w, len -= sizeof w) {
        memcpy(&w, p, sizeof w);
        h = (h ^ w) * 0x9E3779B97F4A7C15u;
        h ^= h >> 32;
    }
    while (len--) h = (h ^ *p++) * 0x100000001B3u;
    return h ^ h >> 29;
}

static uint64_t sum_of_file(uint64_t h, const char *path) {
    struct stat f;
    if (stat(path, &f) != 0) return sum_of(h, "", 1);
    const int64_t is[] = {f.st_mtimespec.tv_sec, f.st_mtimespec.tv_nsec, (int64_t)f.st_ino, f.st_size};
    return sum_of(h, is, sizeof is);
}

// This Bloodcast on this macOS.
static uint64_t made_by(void) {
    static uint64_t h;
    if (h) return h;
    char build[64] = {0};
    size_t len = sizeof build - 1;
    sysctlbyname("kern.osversion", build, &len, NULL, 0);
    h = sum_of_file(sum_of(2, build, sizeof build), bloodcast_self_path() ?: "");
    return h;
}

static NSString *file_path(void) {
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/io.github.chloevpin.bloodcast/icons.kept"];
}

static int g_file = -1;
// Nothing was kept yet.
static bool g_new;

static bool begin_file(const char *path) {
    if (g_file >= 0) close(g_file);
    unlink(path);
    g_file = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    Head head = {.of = made_by(), .since = time(NULL), .slots = SLOTS};
    g_new = true;
    if (g_file >= 0 && ftruncate(g_file, sizeof(Head) + SLOTS * sizeof(Slot)) == 0 && pwrite(g_file, &head, sizeof head, 0) == sizeof head) return true;
    if (g_file >= 0) close(g_file);
    g_file = -1;
    return false;
}

static bool open_file(void) {
    static bool tried;
    if (tried) return g_file >= 0;
    tried = true;
    // A check has a home of its own, or keeps nothing.
    if (getenv("BLOODCAST_VERIFY_DIR") && !getenv("CFFIXED_USER_HOME")) return false;
    @autoreleasepool {
        NSString *path = file_path();
        g_file = open(path.fileSystemRepresentation, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
        Head head;
        if (g_file >= 0 && pread(g_file, &head, sizeof head, 0) == sizeof head && head.of == made_by() && head.slots == SLOTS && head.used < SLOTS / 4 * 3
            && head.since <= time(NULL) && time(NULL) - head.since < WEEK) return true;
        [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
        return begin_file(path.fileSystemRepresentation);
    }
}

// The slot of `a` and `b`, or the empty one where it belongs. Returns its number, or SLOTS when there is none.
static uint32_t find_slot(uint64_t a, uint64_t b, Slot *out) {
    for (uint32_t i = 0; i < SLOTS; i++) {
        const uint32_t at = (uint32_t)((a + i) % SLOTS);
        if (pread(g_file, out, sizeof *out, (off_t)(sizeof(Head) + at * sizeof(Slot))) != sizeof *out) return SLOTS;
        if (!out->len || (out->a == a && out->b == b)) return at;
    }
    return SLOTS;
}

static void sums(uint64_t s[2], NSString *key, const void *name, size_t len, uint64_t with) {
    const char *k = key.UTF8String;
    for (int i = 0; i < 2; i++) s[i] = sum_of(sum_of(sum_of((uint64_t)i + 7, k, strlen(k) + 1), name, len), &with, sizeof with);
}

// Writes what is kept of `key` and `name` into `out` and returns its length, or 0. Without room it only says the length.
static size_t kept(NSString *key, const void *name, size_t name_len, uint64_t with, void *out, size_t cap) {
    uint64_t s[2];
    Slot slot;
    if (!open_file()) return 0;
    sums(s, key, name, name_len, with);
    if (find_slot(s[0], s[1], &slot) == SLOTS || !slot.len) return 0;
    if (!cap) return slot.len;
    if (slot.len > cap || pread(g_file, out, slot.len, slot.at) != (ssize_t)slot.len || sum_of(3, out, slot.len) != slot.sum) return 0;
    return slot.len;
}

static void keep(NSString *key, const void *name, size_t name_len, uint64_t with, const void *bytes, size_t len) {
    // Another Bloodcast may be writing. What it leaves out now is made once more.
    if (!len || !open_file() || flock(g_file, LOCK_EX | LOCK_NB) != 0) return;
    uint64_t s[2];
    Slot slot;
    Head head;
    struct stat now;
    sums(s, key, name, name_len, with);
    const uint32_t at = find_slot(s[0], s[1], &slot);
    if (at < SLOTS && pread(g_file, &head, sizeof head, 0) == sizeof head && head.used < SLOTS / 4 * 3 && fstat(g_file, &now) == 0 && now.st_size < 1 << 25) {
        const bool anew = !slot.len;
        slot = (Slot){s[0], s[1], sum_of(3, bytes, len), (uint32_t)now.st_size, (uint32_t)len};
        head.used += anew;
        // What it is comes first, so that nobody finds a slot that leads to nothing.
        if (pwrite(g_file, bytes, len, now.st_size) == (ssize_t)len && pwrite(g_file, &head, sizeof head, 0) == sizeof head)
            (void)pwrite(g_file, &slot, sizeof slot, (off_t)(sizeof(Head) + at * sizeof(Slot)));
    }
    flock(g_file, LOCK_UN);
}

// How the user wants icons: light, dark, clear or tinted, and in which color.
static uint64_t look(void) {
    static uint64_t h;
    static unsigned in;
    if (h && in == bloodcast_icon_turn()) return h;
    in = bloodcast_icon_turn();
    h = 5;
    NSDictionary *all = [NSUserDefaults.standardUserDefaults persistentDomainForName:NSGlobalDomain];
    for (NSString *k in [all.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        if (![k hasPrefix:@"AppleIcon"] && ![k isEqualToString:@"AppleInterfaceStyle"]) continue;
        const char *is = [NSString stringWithFormat:@"%@=%@", k, all[k]].UTF8String;
        h = sum_of(h, is, strlen(is));
    }
    return h;
}

// What the app at `path` was last changed by. An update puts another folder in its place.
static uint64_t state_of(NSString *path) {
    uint64_t h = 11;
    for (NSString *in in @[@"", @"Contents", @"Contents/Info.plist"]) h = sum_of_file(h, [path stringByAppendingPathComponent:in].fileSystemRepresentation);
    // This one may show the day.
    if ([path hasSuffix:@"/Calendar.app"]) {
        time_t now = time(NULL);
        struct tm day;
        localtime_r(&now, &day);
        h = sum_of(h, &day.tm_yday, sizeof day.tm_yday);
    }
    return h;
}

// Whether an icon is there is asked for all of them right before each is read, see `Shelf.prepare`. So what was found out for the
// question holds for one reading, and no longer than a second.
static struct { NSString *path; uint64_t is; time_t at; } g_asked[16];

static uint64_t about(NSString *name) { return [name hasPrefix:@"/"] ? sum_of(state_of(name), (uint64_t[]){look()}, 8) : 0; }

static uint64_t about_again(NSString *name, bool reads) {
    static unsigned next;
    const time_t now = (time_t)(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / NSEC_PER_SEC);
    for (size_t i = 0; reads && i < sizeof g_asked / sizeof *g_asked; i++) {
        if (![g_asked[i].path isEqualToString:name]) continue;
        g_asked[i].path = nil;
        if (now - g_asked[i].at <= 1) return g_asked[i].is;
    }
    const uint64_t is = about(name);
    if (is && !reads) {
        const size_t i = next++ % (sizeof g_asked / sizeof *g_asked);
        g_asked[i].path = name;
        g_asked[i].is = is;
        g_asked[i].at = now;
    }
    return is;
}

// Writes the icon that `how` and `name` stand for, as `bloodcast_draw_icon` and art.blood made it, and returns its side in pixels,
// or 0 when there is none. Without room in `out` it only says whether there is one.
uint64_t bloodcast_icon_kept(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, uint8_t *out, size_t cap) {
    @autoreleasepool {
        size_t len = kept(bloodcast_text_of(how, how_len), name, name_len, about_again(bloodcast_text_of(name, name_len), cap > 0), out, cap);
        size_t side = (size_t)lround(sqrt(len / 4.0));
        return side * side * 4 == len ? side : 0;
    }
}

void bloodcast_icon_keep(const uint8_t *how, size_t how_len, const uint8_t *name, size_t name_len, const uint8_t *px, size_t len) {
    @autoreleasepool { keep(bloodcast_text_of(how, how_len), name, name_len, about(bloodcast_text_of(name, name_len)), px, len); }
}

// The name that macOS shows for the app at `path`, in the user's language.
NSString *bloodcast_shown_name(NSString *path) {
    static NSString *key;
    if (!key) key = [@"name " stringByAppendingString:[NSLocale.preferredLanguages componentsJoinedByString:@" "]];
    char was[512];
    const char *p = path.UTF8String;
    const uint64_t with = state_of(path);
    size_t len = kept(key, p, strlen(p), with, was, sizeof was);
    if (len) return [[NSString alloc] initWithBytes:was length:len encoding:NSUTF8StringEncoding];
    NSString *name = [NSFileManager.defaultManager displayNameAtPath:path];
    NSData *d = [name dataUsingEncoding:NSUTF8StringEncoding];
    if (d.length < sizeof was) keep(key, p, strlen(p), with, d.bytes, d.length);
    return name;
}

#define MAKER "--icons"

// Has another Bloodcast make the icons that `lines` ask for, see make_icons in art.blood. What macOS needs for that, some
// megabytes, goes with it.
void bloodcast_icons_made(const uint8_t *lines, size_t len) {
    static bool g_making_them;
    const char *self = bloodcast_self_path();
    if (g_making_them || !self || !len) return;
    g_making_them = true;
    NSData *all = [NSData dataWithBytes:lines length:len];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        // Not with NSTask, which keeps a quarter of a megabyte.
        extern char **environ;
        int in[2];
        pid_t pid = 0;
        posix_spawn_file_actions_t files;
        posix_spawnattr_t how;
        if (pipe(in) == 0) {
            fcntl(in[1], F_SETNOSIGPIPE, 1);
            posix_spawn_file_actions_init(&files);
            posix_spawnattr_init(&how);
            posix_spawnattr_setflags(&how, POSIX_SPAWN_CLOEXEC_DEFAULT);
            posix_spawnattr_set_qos_class_np(&how, QOS_CLASS_UTILITY);
            posix_spawn_file_actions_adddup2(&files, in[0], STDIN_FILENO);
            for (int out = STDOUT_FILENO; out <= STDERR_FILENO; out++) posix_spawn_file_actions_addopen(&files, out, "/dev/null", O_WRONLY, 0);
            if (posix_spawn(&pid, self, &files, &how, (char *[]){(char *)self, MAKER, NULL}, environ) != 0) pid = 0;
            posix_spawn_file_actions_destroy(&files);
            posix_spawnattr_destroy(&how);
            close(in[0]);
            const uint8_t *at = all.bytes;
            for (size_t left = pid ? all.length : 0; left;) {
                const ssize_t n = write(in[1], at, left);
                if (n <= 0) break;
                at += n;
                left -= (size_t)n;
            }
            close(in[1]);
            while (pid && waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
        }
        dispatch_async(dispatch_get_main_queue(), ^{ g_making_them = false; });
    });
}

// Whether this process is that other one. Then it writes what it was asked for into `out`, as far as there is room.
uint64_t bloodcast_icons_asked(uint8_t *out, size_t cap) {
    NSArray<NSString *> *arguments = NSProcessInfo.processInfo.arguments;
    if (arguments.count != 2 || ![arguments[1] isEqualToString:@MAKER]) return 0;
    size_t len = 0;
    for (ssize_t n; len < cap && (n = read(STDIN_FILENO, out + len, cap - len)) > 0;) len += (size_t)n;
    return len;
}

// The first thing at a start. Finding the graphics takes macOS 5 ms, its font as long, and the first icon 30 when none is kept, so all
// of them begin beside the names of the apps, which need none of it. A Bloodcast that will rest does so as well: it takes 2 MB for as
// long as it rests, and the opening that ends it is 4 to 9 ms shorter.
void bloodcast_begin(void) {
    dispatch_queue_t beside = dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0);
    dispatch_async(beside, ^{ @autoreleasepool { (void)MTLCopyAllDevices(); } });
    dispatch_async(beside, ^{ @autoreleasepool { (void)bloodcast_font(13, 0); } });
    if (open_file() && !g_new) return;
    dispatch_async(beside, ^{ @autoreleasepool { (void)bloodcast_sharp_icon([NSWorkspace.sharedWorkspace iconForFile:@"/System/Library/CoreServices/Finder.app"], 32); } });
}
