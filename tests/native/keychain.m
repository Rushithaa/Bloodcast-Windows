// The key of the kept copies on a Mac. The tool for the keychain is this program again, which notes what it is told: the real one is
// never started.
#import "../../native/mac/shared.h"
#include <crt_externs.h>
#include <spawn.h>
static int started(pid_t *pid, const char *path, const posix_spawn_file_actions_t *files, const posix_spawnattr_t *how, char *const argv[], char *const env[]);
#define posix_spawn started
#include "../../native/mac/kept_copies.m"
#undef posix_spawn

static int failed;
static void expect(const char *what, bool ok) { printf("%s keychain: %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
static int woken;
void bloodcast_wake_loop(void) { woken++; }
NSString *bloodcast_text_of(const uint8_t *bytes, size_t len) { return [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding] ?: @""; }
NSData *bloodcast_picture(uint64_t id) { return id == 7 ? [@"seven" dataUsingEncoding:NSUTF8StringEncoding] : nil; }
static NSData *g_pictures;
void bloodcast_pictures_unpack(const uint8_t *bytes, size_t len) { g_pictures = [NSData dataWithBytes:bytes length:len]; }

static const char *g_self, *g_how;
static char g_kept[1100];
static bool g_right = true;
static int started(pid_t *pid, const char *path, const posix_spawn_file_actions_t *files, const posix_spawnattr_t *how, char *const argv[], char *const env[]) {
    g_right &= !strcmp(path, "/usr/bin/security") && !strcmp(argv[1], "-i") && !argv[2];
    if (!strcmp(g_how, "gone")) return ENOENT;
    return posix_spawn(pid, g_self, files, how, (char *[]){ "security", "security", g_kept, (char *)g_how, NULL }, env);
}

// What `security` does with one line, as far as it is used.
static int tool(const char *kept, const char *how) {
    char line[500] = "", key[200] = "", *at;
    if (!fgets(line, sizeof line, stdin) || !strstr(line, " -s Bloodcast -a \"Kept copies\"")) return 2;
    FILE *f = fopen(kept, "r");
    bool has = f && fgets(key, sizeof key, f);
    if (f) fclose(f);
    if (!strcmp(how, "refuses")) return 128;
    if (!strncmp(line, "find-generic-password ", 22)) return has ? printf("%s\n", key), 0 : 44;
    if (!strncmp(line, "delete-generic-password ", 24)) return has ? unlink(kept) : 44;
    if (strncmp(line, "add-generic-password ", 21) || !(at = strstr(line, " -w "))) return 2;
    f = fopen(kept, "w");
    at[strcspn(at, "\n")] = 0;
    fputs(!strcmp(how, "other") ? "00" : at + 4, f), fclose(f);
    return 0;
}

static void put(const char *key) {
    FILE *f = fopen(g_kept, "w");
    fputs(key, f), fclose(f);
}

int main(int count, char **words) {
    if (count == 4 && !strcmp(words[1], "security")) return tool(words[2], words[3]);
    @autoreleasepool {
        if (count != 2) return 2;
        alarm(50);
        g_self = words[0], g_how = "works";
        snprintf(g_kept, sizeof g_kept, "%s/key", words[1]);
        uint8_t key[SEAL_KEY] = {}, again[SEAL_KEY] = {};
        expect("there is none at first, and none is made only to read", copies_key(key, false) == 0 && access(g_kept, F_OK));
        expect("one is made to write, and is the same the next time", copies_key(key, true) == 1 && copies_key(again, true) == 1 && !memcmp(key, again, sizeof key));
        g_how = "refuses";
        expect("one that is refused is not taken for none", copies_key(again, true) == -1 && copies_key(again, false) == -1);
        g_how = "gone";
        expect("nor is one without the tool", copies_key(again, true) == -1);
        g_how = "works";
        put("0123");
        expect("a part of a key is none", copies_key(again, true) == -1);
        char letters[65];
        memset(letters, 'x', 64), letters[64] = 0, put(letters);
        expect("nor are other letters", copies_key(again, true) == -1);
        unlink(g_kept), g_how = "other";
        expect("nothing is sealed with a key that was not kept", copies_key(again, true) == -1);
        g_how = "works", unlink(g_kept);

        NSString *file = [@(words[1]) stringByAppendingPathComponent:@"copies"];
        const uint8_t *path = (const uint8_t *)file.UTF8String;
        size_t len = strlen(file.UTF8String);
        uint8_t out[40];
        bloodcast_copies_keep(path, len, (const uint8_t *)"words", 5, (const uint8_t *)" 7 9 ", 5);
        bloodcast_copies_wait();
        expect("copies are kept with their pictures", bloodcast_copies_state() == COPIES_DONE);
        bloodcast_copies_open(path, len);
        bloodcast_copies_wait();
        expect("and come back, when there is room for them", bloodcast_copies_state() == COPIES_DONE && bloodcast_copies_opened(out, 2) == 5 && !g_pictures && bloodcast_copies_opened(out, sizeof out) == 5 && !memcmp(out, "words", 5));
        uint64_t size = 5;
        NSMutableData *seven = [NSMutableData dataWithBytes:&size length:sizeof size];
        [seven appendBytes:"seven" length:5];
        expect("the pictures too, and once", [g_pictures isEqualToData:seven] && !bloodcast_copies_opened(out, sizeof out));
        bloodcast_copies_drop(path, len);
        bloodcast_copies_wait();
        expect("the key goes with them", access(g_kept, F_OK) && copies_key(again, false) == 0);
        for (int i = 0; i < 100 && woken < 2; i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
        expect("Bloodcast hears of each end", woken == 2);
        expect("the tool was started as it should be, and got no key for an argument", g_right);
    }
    return failed != 0;
}
