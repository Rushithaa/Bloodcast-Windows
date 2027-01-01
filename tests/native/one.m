// Which Bloodcast stays when a second one is opened. The ones that run are this program in made-up apps without a window.
#include "../../native/mac/one.m"

static NSFileManager *files;
static int failed;

static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failed |= !ok;
}

static NSURL *app_at(NSString *place, NSString *version) {
    NSString *app = [place stringByAppendingPathComponent:@"One.app"], *inside = [app stringByAppendingPathComponent:@"Contents/MacOS"];
    [files createDirectoryAtPath:inside withIntermediateDirectories:YES attributes:nil error:nil];
    [files copyItemAtPath:NSBundle.mainBundle.executablePath toPath:[inside stringByAppendingPathComponent:@"one"] error:nil];
    NSString *identifier = [NSString stringWithFormat:@"io.github.chloevpin.bloodcast.one.%d", getpid()];
    [@{@"CFBundleExecutable": @"one", @"CFBundleIdentifier": identifier, @"CFBundlePackageType": @"APPL", @"CFBundleShortVersionString": version, @"LSUIElement": @YES}
        writeToURL:[NSURL fileURLWithPath:[app stringByAppendingPathComponent:@"Contents/Info.plist"]] error:nil];
    return [NSURL fileURLWithPath:app];
}

static NSRunningApplication *started(NSURL *app) {
    NSTask *task = [NSTask new];
    task.executableURL = [app URLByAppendingPathComponent:@"Contents/MacOS/one"];
    task.arguments = @[@"stay"];
    if (![task launchAndReturnError:nil]) return nil;
    for (int i = 0; i < 500; i++) {
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        NSRunningApplication *it = [NSRunningApplication runningApplicationWithProcessIdentifier:task.processIdentifier];
        if (it.finishedLaunching && it.bundleURL) return it;
    }
    return nil;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc > 1 && !strcmp(argv[1], "stay")) {
            [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
            alarm(60);
            [NSApp run];
            return 0;
        }
        files = NSFileManager.defaultManager;
        NSString *home = @(argv[1]);
        NSString *(^in)(NSString *) = ^(NSString *name) { return [home stringByAppendingPathComponent:name]; };
        NSURL *mine = app_at(in(@"Applications"), @"0.1.9"), *older = app_at(in(@"Older"), @"0.1.8"), *newer = app_at(in(@"Newer"), @"0.1.10");

        NSRunningApplication *runs = started(mine);
        if (!runs) return check(false, "a made-up app starts"), 1;
        check(!takes_over(runs, mine), "the same one again only shows the one that runs");
        check(!takes_over(runs, older), "an older one in another place does too");
        check(takes_over(runs, newer), "a newer one in another place takes over");
        check(has_quit(runs), "the one that ran is asked to quit, and is gone");

        runs = started(mine);
        [files moveItemAtURL:mine toURL:[NSURL fileURLWithPath:in(@"Trash.app")] error:nil];
        check(takes_over(runs, older), "one whose file is gone makes room");
        [files moveItemAtURL:older toURL:mine error:nil];
        check(takes_over(runs, mine), "what was put in its place takes over, also when it is older");
        has_quit(runs);

        runs = started(mine);
        check(!takes_over(runs, mine), "once that one runs, it stays");
        NSString *program = [mine.path stringByAppendingPathComponent:@"Contents/MacOS/one"];
        [files setAttributes:@{NSFileModificationDate: [NSDate dateWithTimeIntervalSinceNow:5]} ofItemAtPath:program error:nil];
        check(takes_over(runs, mine), "until something is written over it");
        has_quit(runs);

        NSURL *loose = app_at(in(@"AppTranslocation/1/d"), @"0.1.8");
        runs = started(loose);
        check(!takes_over(runs, loose) && takes_over(runs, mine), "one that macOS runs from a made-up place makes room for the same in Applications");
        has_quit(runs);
    }
    return failed;
}
