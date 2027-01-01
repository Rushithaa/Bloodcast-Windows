// Checks that a file on a disk that does not answer never holds up Bloodcast, that its late answer goes nowhere, and that files which are
// there are known at once. The disk is made up: whatever is below /made-up hangs.
#import "../../native/mac/shared.h"
#include <objc/runtime.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include "stand_ins.inc"

#define CHECK(ok, what) do { if (!(ok)) { printf("facts: %s (line %d)\n", what, __LINE__); exit(1); } } while (0)

void bloodcast_facts_soon(void);
uint64_t bloodcast_file_facts(const uint8_t *path, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_openers(const uint8_t *path, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_file_ready(uint64_t why, const uint8_t *path, size_t len);
uint64_t bloodcast_real_paths(const uint8_t *paths, size_t len, uint8_t *out, size_t cap);
uint64_t bloodcast_file_copy(const uint8_t *path, size_t len);
enum { TYPED, CHOSEN, COPIED };

static _Atomic bool g_dead = true;
static _Atomic int g_hanging;
static NSPasteboard *g_board;
static NSPasteboard *made_up(id self, SEL name) { (void)self, (void)name; return g_board; }

const char *bloodcast_language(uint32_t *turn) { *turn = 1; return "en"; }

static void answer(NSString *path) {
    if (![path hasPrefix:@"/made-up"] && ![path hasPrefix:@"/other-made-up"]) return;
    g_hanging++;
    while (g_dead) [NSThread sleepForTimeInterval:0.01];
    g_hanging--;
}
int stat(const char *path, struct stat *st) {
    answer(@(path));
    return fstatat(AT_FDCWD, path, st, 0);
}
char *realpath(const char *path, char *to) {
    (void)to;
    answer(@(path));
    int file = open(path, O_RDONLY);
    char *real = file < 0 ? NULL : calloc(1, MAXPATHLEN);
    if (real) fcntl(file, F_GETPATH, real), close(file);
    return real;
}
// Two disks more than there are.
int getmntinfo_r_np(struct statfs **all, int flags) {
    int n = getfsstat(NULL, 0, flags);
    *all = calloc((size_t)n + 2, sizeof **all);
    n = getfsstat(*all, n * (int)sizeof **all, flags);
    strcpy((*all)[n].f_mntonname, "/made-up");
    strcpy((*all)[n + 1].f_mntonname, "/other-made-up");
    return n + 2;
}
static NSDictionary *(*g_values)(id, SEL, NSArray *, NSError **);
static NSDictionary *values(id self, SEL name, NSArray *keys, NSError **e) { answer([self path]); return g_values(self, name, keys, e); }
static BOOL (*g_reachable)(id, SEL, NSError **);
static BOOL reachable(id self, SEL name, NSError **e) { answer([self path]); return g_reachable(self, name, e); }
static NSURL *(*g_usual)(id, SEL, NSURL *);
static NSURL *usual(id self, SEL name, NSURL *url) { answer(url.path); return g_usual(self, name, url); }

// How long the main thread stood still, in milliseconds.
static double g_worst;
static uint64_t timed(uint64_t (^call)(void)) {
    CFAbsoluteTime t = CFAbsoluteTimeGetCurrent();
    uint64_t n = call();
    g_worst = MAX(g_worst, (CFAbsoluteTimeGetCurrent() - t) * 1000);
    return n;
}
static uint8_t g_out[16384];
static uint64_t ready(uint64_t why, NSString *p) { NSData *d = [p dataUsingEncoding:NSUTF8StringEncoding]; return timed(^{ return bloodcast_file_ready(why, d.bytes, d.length); }); }
static NSString *facts(NSString *p) {
    NSData *d = [p dataUsingEncoding:NSUTF8StringEncoding];
    uint64_t n = timed(^{ return bloodcast_file_facts(d.bytes, d.length, g_out, sizeof g_out); });
    return [[NSString alloc] initWithBytes:g_out length:n encoding:NSUTF8StringEncoding];
}
static NSString *openers(NSString *p) {
    NSData *d = [p dataUsingEncoding:NSUTF8StringEncoding];
    uint64_t n = timed(^{ return bloodcast_openers(d.bytes, d.length, g_out, sizeof g_out); });
    return [[NSString alloc] initWithBytes:g_out length:n encoding:NSUTF8StringEncoding];
}
static NSString *real(NSString *paths) {
    NSData *d = [paths dataUsingEncoding:NSUTF8StringEncoding];
    uint64_t n = timed(^{ return bloodcast_real_paths(d.bytes, d.length, g_out, sizeof g_out); });
    return [[NSString alloc] initWithBytes:g_out length:n encoding:NSUTF8StringEncoding];
}
static uint64_t until(double most, uint64_t (^call)(void)) {
    CFAbsoluteTime end = CFAbsoluteTimeGetCurrent() + most;
    uint64_t n;
    while (!(n = call()) && CFAbsoluteTimeGetCurrent() < end) [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    return n;
}

// Whether the first answer to a question is `want`. A busy computer may be late with one of them, but not with all.
static bool at_once(uint64_t why, NSString *path, uint64_t want) {
    for (int i = 0; i < 5; i++) {
        if (ready(why, path) == want) return true;
        until(5, ^uint64_t { return ready(why, path); });
    }
    return false;
}

int main(void) {
    @autoreleasepool {
        // Somebody in the United States who has the 24-hour clock on.
        [NSUserDefaults.standardUserDefaults setVolatileDomain:@{ @"AppleLocale": @"en_US", @"AppleICUForce24HourTime": @YES } forName:NSArgumentDomain];
        g_board = [NSPasteboard pasteboardWithUniqueName];
        method_setImplementation(class_getClassMethod(NSPasteboard.class, @selector(generalPasteboard)), (IMP)made_up);
        g_values = (void *)method_setImplementation(class_getInstanceMethod(NSURL.class, @selector(resourceValuesForKeys:error:)), (IMP)values);
        g_reachable = (void *)method_setImplementation(class_getInstanceMethod(NSURL.class, @selector(checkResourceIsReachableAndReturnError:)), (IMP)reachable);
        g_usual = (void *)method_setImplementation(class_getInstanceMethod(NSWorkspace.class, @selector(URLForApplicationToOpenURL:)), (IMP)usual);
        NSString *here = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"facts-%d.txt", getpid()]];
        [@"words" writeToFile:here atomically:YES encoding:NSUTF8StringEncoding error:nil];

        // The first ones take macOS a moment.
        until(5, ^uint64_t { return facts(here).length; });
        until(5, ^uint64_t { return openers(here).length; });
        g_worst = 0;

        // A file that is there is known in the same call, and so is one that is gone.
        for (uint64_t why = TYPED; why <= COPIED; why++) {
            CHECK(at_once(why, here, 1), "a file that is there was not known at once");
            CHECK(at_once(why, @"/no/such/file", 2), "a file that is gone was not known at once");
        }
        CHECK([facts(here) containsString:@"Size\t5 bytes"], "facts of a file that is there");
        CHECK([facts(here) rangeOfString:@"Changed\t.*\\d:\\d\\d(\n|$)" options:NSRegularExpressionSearch].length, "the time is not as the clock of macOS has it");
        CHECK([facts(@"/no/such/file") isEqualToString:@"gone\t1"], "facts of a file that is gone");
        CHECK(openers(here).length > 0, "the apps for a file");
        until(5, ^uint64_t { return openers(@"https:").length; });
        CHECK([openers(@"https:") containsString:@".app\t"], "the apps for a web page");

        // Where links lead, one that leads to nothing and one that is no link.
        NSString *link = [here stringByAppendingString:@".link"], *lost = [here stringByAppendingString:@".lost"], *truth = [real([here stringByAppendingString:@"\n"]) componentsSeparatedByString:@"\n"][0];
        [NSFileManager.defaultManager createSymbolicLinkAtPath:link withDestinationPath:here error:nil];
        [NSFileManager.defaultManager createSymbolicLinkAtPath:lost withDestinationPath:@"/no/such/file" error:nil];
        NSString *three = [NSString stringWithFormat:@"%@\n%@\n%@\n", link, lost, here];
        CHECK([truth hasSuffix:here.lastPathComponent] && [real(three) isEqualToString:([NSString stringWithFormat:@"%@\n\n%@\n", truth, truth])], "where links lead");
        CHECK([real(@"/no/such/file\n") isEqualToString:@"\n"], "one that leads to nothing looks like no answer");

        // The answers of a dead disk do not come, and nobody waits for them.
        g_worst = 0;
        NSString *away = @"/made-up/away.txt";
        for (uint64_t why = TYPED; why <= COPIED; why++) CHECK(ready(why, away) == 0, "a dead disk answered");
        CHECK(!facts(away).length && !openers(away).length, "a dead disk told something");
        CHECK(!facts(away).length && g_hanging == 5, "the same was asked twice");
        CHECK([facts(here) containsString:@"Size\t5 bytes"], "a dead disk is in the way of another file");
        CHECK(at_once(CHOSEN, here, 1), "a dead disk is in the way of opening another file");
        CHECK(ready(CHOSEN, away) == 0, "asked again");
        uint64_t end = until(5, ^{ return ready(CHOSEN, away); });
        CHECK(end == 3, "nobody was told that a disk does not answer");

        CHECK([openers(away) isEqualToString:@"silent"], "nobody was told that the apps for a file are not known");

        // However often it is tried, only so many hang, and everything else goes on: with files on this Mac, and on another disk.
        for (int i = 0; i < 12; i++) {
            NSString *one = [NSString stringWithFormat:@"/made-up/%d", i];
            for (uint64_t why = TYPED; why <= COPIED; why++) CHECK(ready(why, one) == 0, "a file on a dead disk was taken for one that is there");
            facts(one), openers(one);
        }
        CHECK(g_hanging == 6, "too many hang");
        for (uint64_t why = TYPED; why <= COPIED; why++) CHECK(at_once(why, here, 1), "a dead disk is in the way of every other file");
        CHECK([facts(here) containsString:@"Size\t5 bytes"] && openers(here).length > 0, "nothing is known any more");
        CHECK(ready(CHOSEN, @"/other-made-up/a") == 0 && g_hanging == 7, "a dead disk is in the way of another one");
        // Of several paths on it nothing is known at first, and then they stay as they are.
        NSString *some = [lost stringByAppendingString:@"\n/made-up/project\n"];
        CHECK(!real(some).length && !real(some).length && g_hanging == 8, "a dead disk told where paths lead");
        // One that had to wait for the others is told of in the same way, and asked once they are done.
        CHECK(until(5, ^{ return ready(TYPED, @"/made-up/last"); }) == 3, "nobody was told of one that had to wait");
        CHECK([real(some) isEqualToString:some], "paths are not kept when a disk does not answer");
        CHECK([real(three) hasPrefix:truth], "a dead disk is in the way of other paths");
        // Who waits for that disk waits for as long as it is dead. The Macs of GitHub stand still by themselves now and then.
        CHECK(g_worst < (getenv("CI") ? 1000 : 150), "the main thread waited for a dead disk");

        // It wakes up. The late answers are for nobody.
        NSData *d = [here dataUsingEncoding:NSUTF8StringEncoding];
        CHECK(at_once(COPIED, here, 1) && bloodcast_file_copy(d.bytes, d.length), "a file was not copied");
        NSInteger count = g_board.changeCount;
        g_dead = false;
        CHECK(until(1, ^{ uint64_t n = ready(TYPED, @"/made-up/last"); return n == 3 ? 0 : n; }) == 2, "one that had to wait was never asked");
        until(1, ^uint64_t { return g_hanging == 0; });
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
        CHECK(g_board.changeCount == count, "a late answer was copied");
        CHECK([[NSURL URLFromPasteboard:g_board].path.lastPathComponent isEqualToString:here.lastPathComponent], "another file was copied");
        CHECK(at_once(CHOSEN, here, 1) && [facts(here) containsString:@"Size\t5 bytes"], "after a dead disk nothing is known");
        for (NSString *one in @[here, link, lost]) [NSFileManager.defaultManager removeItemAtPath:one error:nil];
        [g_board releaseGlobally];
    }
    printf("facts ok\n");
    return 0;
}
