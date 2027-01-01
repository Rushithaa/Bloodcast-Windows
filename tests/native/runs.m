// Checks that a program is started as it is told, without a shell, and that it can be stopped.
#import "../../native/mac/shared.h"
#include <crt_externs.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <objc/runtime.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "stand_ins.inc"

static uint64_t g_runs;
static int g_under_way, g_noted;
static void note_failure(uint64_t run, int code) { (void)run, (void)code; g_noted++; }
uint64_t bloodcast_open(uint64_t as_text, const uint8_t *what, size_t len) { (void)as_text, (void)what, (void)len; return 0; }
#include "../../native/mac/runs.inc"

static int g_bad;
static void check(const char *what, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_bad++;
}

// Waits for the next run to end, at most five seconds.
static uint64_t over(void) {
    NSDate *late = [NSDate dateWithTimeIntervalSinceNow:5];
    uint64_t r = 0;
    while (!(r = bloodcast_run_over()) && late.timeIntervalSinceNow > 0) [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
    return r;
}

static NSString *printed(uint64_t run) {
    uint8_t bytes[4096];
    uint64_t n = bloodcast_run_read(run, 0, bytes, sizeof bytes);
    return [[NSString alloc] initWithBytes:bytes length:n encoding:NSUTF8StringEncoding];
}

static uint64_t start(NSString *input, const char *program, ...) {
    const char *argv[8] = { program };
    va_list more;
    va_start(more, program);
    for (int i = 1; i < 7 && argv[i - 1]; i++) argv[i] = va_arg(more, const char *);
    va_end(more);
    return bloodcast_spawn_told(program, (char *const *)argv, [input dataUsingEncoding:NSUTF8StringEncoding], "/usr");
}

// A command file for a terminal that does not open must not stay in the temporary folder.
static void check_terminal_file(void) {
    NSString *dir = NSTemporaryDirectory();
    NSSet *before = [NSSet setWithArray:[NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil]];
    const char *command = "true";
    uint64_t run = bloodcast_run_in_terminal((const uint8_t *)command, strlen(command));
    NSMutableArray *left = [NSMutableArray array];
    for (NSString *name in [NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil]) {
        if ([before containsObject:name] || ![name hasPrefix:@"Bloodcast "] || ![name hasSuffix:@".command"]) continue;
        [left addObject:name];
        [NSFileManager.defaultManager removeItemAtPath:[dir stringByAppendingPathComponent:name] error:nil];
    }
    check("a command for a terminal that does not open leaves no file behind", run == 0 && !left.count);
}

// A `.zprofile` that goes on in another shell ends what zsh was started for, and says that all went well.
static void check_own_commands(void) {
    NSString *home = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    [NSFileManager.defaultManager createDirectoryAtPath:home withIntermediateDirectories:YES attributes:nil error:nil];
    [@"exec /usr/bin/true\n" writeToFile:[home stringByAppendingPathComponent:@".zprofile"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    setenv("ZDOTDIR", home.fileSystemRepresentation, 1);
    const char *command = "echo done";
    uint64_t run = bloodcast_run(0, 1, (const uint8_t *)command, strlen(command));
    check("a system action works whatever the user's shell does when it starts", run && over() == run * 256 && [printed(run) isEqual:@"done\n"]);
    unsetenv("ZDOTDIR");
    [NSFileManager.defaultManager removeItemAtPath:home error:nil];
}

int main(void) {
    @autoreleasepool {
        // Nothing of this means anything to it, as it would to a shell.
        uint64_t run = start(@"", "/usr/bin/printf", "[%s]", "a b", "$HOME `id` ; 'x'", "", "two\nlines", NULL);
        check("a program gets every part as it is, an empty one too", run && over() == run * 256 && [printed(run) isEqual:@"[a b][$HOME `id` ; 'x'][][two\nlines]"]);
        bloodcast_run_drop(run);
        check("and what it printed is forgotten when it is dropped", bloodcast_run_size(run) == 0);
        run = start(@"3 and 2", "/bin/cat", NULL);
        check("it can read what it is told", run && over() == run * 256 && [printed(run) isEqual:@"3 and 2"]);
        run = start(@"", "/bin/pwd", NULL);
        check("and starts in the folder that it is given", run && over() == run * 256 && [printed(run) isEqual:@"/usr\n"]);
        run = start(@"", "/usr/bin/false", NULL);
        check("its exit code is told, and only once", over() == run * 256 + 1 && !bloodcast_run_over() && !g_noted);
        run = start(@"", "/bin/sleep", "60", NULL);
        check("one that nobody waits for any more is stopped", run && bloodcast_run_stop(run, 1) == 1 && over() == run * 256 + 128 + SIGKILL && g_under_way == 0);
        check("what is not there does not start", !start(@"", "/no/such/program", NULL));
        check_terminal_file();
        check_own_commands();
    }
    return g_bad != 0;
}
