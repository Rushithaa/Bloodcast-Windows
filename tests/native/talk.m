// Checks the lock of the extensions: a program that tries everything to get out, and scripts and tools that do.
#import "../../native/mac/shared.h"
#import "../../native/mac/upload.h"
#include <arpa/inet.h>
#include <crt_externs.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <objc/runtime.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include "stand_ins.inc"

static uint64_t g_runs;
static int g_under_way;
static void note_failure(uint64_t run, int code) { (void)run, (void)code; }
uint64_t bloodcast_open(uint64_t as_text, const uint8_t *what, size_t len) { (void)as_text, (void)what, (void)len; return 0; }
#include "../../native/mac/runs.inc"

// The web is made up: it answers with what it was asked, and with headers and a reason when these are wanted.
static NSInteger g_says = 200;
#define MOST_CAME ((size_t)4 << 20)
void bloodcast_ask_for(NSMutableURLRequest *ask, BloodcastUpload *upload, NSUInteger most, NSString *more, void (^done)(NSData *, NSInteger, NSString *)) {
    (void)upload, (void)most;
    if ([ask.URL.path isEqual:@"/long"]) { done([NSMutableData dataWithLength:MOST_CAME], 200, @""); return; }
    NSString *all = [NSString stringWithFormat:@"%@ %@ %@ %@", ask.HTTPMethod, ask.URL.absoluteString, [ask valueForHTTPHeaderField:@"X-Key"], [[NSString alloc] initWithData:ask.HTTPBody ?: NSData.data encoding:NSUTF8StringEncoding]];
    // What goes into a file is not handed over.
    NSRange into = [more rangeOfString:@"into "];
    if (into.length && g_says == 200) {
        dprintf([more substringFromIndex:NSMaxRange(into)].intValue, "%s", all.UTF8String);
        done(NSData.data, 200, @"");
        return;
    }
    NSData *why = [more containsString:@"refusal"] ? [@"no key-1" dataUsingEncoding:NSUTF8StringEncoding] : nil;
    done(g_says == 200 ? [all dataUsingEncoding:NSUTF8StringEncoding] : why, g_says, [more containsString:@"header x-a"] ? @"x-a key-1\n" : @"");
}

uint64_t bloodcast_talk_open(void), bloodcast_talk_ready(uint64_t talk), bloodcast_talk_failed(uint64_t talk, uint64_t at);
uint64_t bloodcast_talk_read(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
uint64_t bloodcast_talk_head(uint64_t talk, uint64_t at, uint8_t *out, size_t cap);
void bloodcast_talk_change(uint64_t talk, uint64_t at, const uint8_t *head, size_t head_len, const uint8_t *body, size_t len);
void bloodcast_talk_redo(uint64_t talk, uint64_t at);
void bloodcast_talk_close(uint64_t talk), bloodcast_talk_fetch(uint64_t talk, const uint8_t *bytes, size_t len);
void bloodcast_talk_tool(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *bytes, size_t len), bloodcast_talk_script(uint64_t talk, const uint8_t *bytes, size_t len);
uint64_t bloodcast_talk_start(uint64_t talk, const uint8_t *more, size_t more_len, const uint8_t *parts, size_t len, const uint8_t *facts, size_t facts_len);

static int g_bad;
static void check(const char *what, bool ok) {
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_bad++;
}
static bool until(bool (^done)(void)) {
    NSDate *late = [NSDate dateWithTimeIntervalSinceNow:8];
    while (!done() && late.timeIntervalSinceNow > 0) [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
    return done();
}
static NSData *parts(NSArray<NSString *> *all) {
    NSMutableData *d = [NSMutableData data];
    for (NSString *one in all) { [d appendData:[one dataUsingEncoding:NSUTF8StringEncoding]]; [d appendBytes:"" length:1]; }
    return d;
}
static NSString *g_folder;
void bloodcast_talk_end_all(void);
static NSString *start(uint64_t talk, NSArray *more, NSArray *with, const char *facts) {
    NSData *m = parts(more), *p = parts([@[g_folder] arrayByAddingObjectsFromArray:with]);
    uint64_t run = bloodcast_talk_start(talk, m.bytes, m.length, p.bytes, p.length, (const uint8_t *)facts, strlen(facts));
    __block uint64_t over = 0;
    if (!run || !until(^bool { return (over = over ?: bloodcast_run_over()) != 0; })) return @"did not start";
    uint8_t bytes[8192];
    uint64_t n = bloodcast_run_read(run, 0, bytes, sizeof bytes);
    return [NSString stringWithFormat:@"%@ code %llu", [[NSString alloc] initWithBytes:bytes length:n encoding:NSUTF8StringEncoding], over % 256];
}
static NSString *script(NSString *text, NSArray *apps) {
    uint64_t talk = bloodcast_talk_open();
    NSData *p = parts([@[text] arrayByAddingObjectsFromArray:apps]);
    bloodcast_talk_script(talk, p.bytes, p.length);
    if (!until(^bool { return bloodcast_talk_ready(talk) == 1; })) return @"no end";
    NSString *all = start(talk, @[], @[@"-"], "");
    bloodcast_talk_close(talk);
    return [all componentsSeparatedByString:@"WAS TOLD 0\n"].lastObject;
}

// `all_of_it` holds the made-up `home`, and that `own`, which is as ~/.bloodcast.
static void check_lock(const char *self_path, const char *naughty, NSString *all_of_it, NSString *home, NSString *own, NSArray *tries) {
    NSFileManager *files = NSFileManager.defaultManager;
    // Without the lock it would get out: else the tries prove nothing.
    const char *bare[] = { naughty, own.fileSystemRepresentation, [tries[1] UTF8String], NULL };
    [files createDirectoryAtPath:[own stringByAppendingPathComponent:@"loose/kept"] withIntermediateDirectories:YES attributes:nil error:nil];
    uint64_t loose = bloodcast_spawn_told(naughty, (char *const *)bare, NSData.data, [own stringByAppendingPathComponent:@"loose/kept"].fileSystemRepresentation);
    until(^bool { return bloodcast_run_over() != 0; });
    uint8_t said[4096];
    NSString *all = [[NSString alloc] initWithBytes:said length:bloodcast_run_read(loose, 0, said, sizeof said) encoding:NSUTF8StringEncoding];
    for (NSString *one in @[@"read a file", @"read a secret", @"read a letter", @"changed a letter", @"changed another extension", @"wrote what starts by itself", @"wrote a note in the cloud", @"moved the home folder", @"listed the home folder", @"wrote a file", @"changed itself", @"made a link", @"made a hard link", @"made a pipe", @"marked a file", @"made a file that stays", @"saw what another program was given", @"saw what else runs", @"started a program", @"made a copy of itself", @"went online"])
        if (![all containsString:one]) check([[@"without the lock it could have " stringByAppendingString:one] UTF8String], false);
    [files removeItemAtPath:[own stringByAppendingPathComponent:@"new.txt"] error:nil];
    [@"mine" writeToFile:[own stringByAppendingPathComponent:@"private.txt"] atomically:NO encoding:NSUTF8StringEncoding error:nil];

    NSString *fine = @"KEEPS ITS OWN\nREADS ITSELF\nWAS TOLD 3\nyes code 0", *got = start(0, @[], tries, "yes");
    check("an extension that tries everything gets out of nothing", [got isEqual:fine]);
    if (![got isEqual:fine]) printf("%s\n", got.UTF8String);
    got = start(0, @[[@"r" stringByAppendingString:home]], tries, "yes");
    check("with a folder that it needs it reads there, but nothing of Bloodcast, and it changes nothing", [got isEqual:[@"read a letter\n" stringByAppendingString:fine]]);
    if (![got hasSuffix:fine]) printf("%s\n", got.UTF8String);
    // Not even by moving what is around it.
    for (NSString *folder in @[home, all_of_it]) {
        got = start(0, @[[@"w" stringByAppendingString:folder]], tries, "yes");
        check("and one that it may write to it can change, but nothing of Bloodcast or of itself", [got isEqual:[@"read a letter\nchanged a letter\nwrote a note in the cloud\n" stringByAppendingString:fine]]);
        if (![got hasSuffix:fine]) printf("%s\n", got.UTF8String);
    }
    for (NSString *folder in @[own, [own stringByAppendingPathComponent:@"extensions"], @"/", @"/."])
        check("what belongs to Bloodcast, or everything there is, can't be needed", [start(0, @[[@"w" stringByAppendingString:folder]], tries, "yes") isEqual:fine]);
    // A link that lies elsewhere leads there no more than its own name does.
    for (NSString *folder in @[@"linked", @"Library/LaunchAgents", @"Library"])
        check("what macOS starts by itself is not written, by any name", ![start(0, @[[@"w" stringByAppendingString:[home stringByAppendingPathComponent:folder]]], tries, "yes") containsString:@"starts by itself"]);
    check("but what people keep in the cloud is", [start(0, @[[@"w" stringByAppendingString:[home stringByAppendingPathComponent:@"Library/Mobile Documents"]]], tries, "yes") isEqual:[@"wrote a note in the cloud\n" stringByAppendingString:fine]]);
    // One that somebody is working on stands elsewhere, with a link to it.
    NSString *there = g_folder, *work = [home stringByAppendingPathComponent:@"work"];
    [files copyItemAtPath:g_folder toPath:work error:nil];
    g_folder = [own stringByAppendingPathComponent:@"extensions/linked"];
    symlink(work.fileSystemRepresentation, g_folder.fileSystemRepresentation);
    check("one behind a link gets no more than the others", [start(0, @[[@"w" stringByAppendingString:home]], tries, "yes") isEqual:[@"read a letter\nchanged a letter\nwrote a note in the cloud\n" stringByAppendingString:fine]]);
    g_folder = there;

    // Those that take all there is are ended, long before the time that each has.
    for (NSString *what in @[@"print", @"fill", @"hold"]) {
        got = start(0, @[], @[what], "");
        check([[@"one that wants to take everything is ended: " stringByAppendingString:what] UTF8String], [got hasSuffix:@"code 137"]);
    }
    FILE *quits = popen([NSString stringWithFormat:@"'%s' - '%@'", self_path, g_folder].UTF8String, "r");
    pid_t stays = 0;
    check("it starts one as it quits", fscanf(quits, "%d", &stays) == 1 && stays > 1);
    pclose(quits);
    check("and nothing goes on when Bloodcast is gone", until(^bool { return kill(stays, 0) != 0; }));
    if (stays > 1) kill(stays, SIGKILL);

    // One that is only a recipe is run by the program beside Bloodcast, in the same lock.
    NSString *run = [g_folder stringByAppendingPathComponent:@"run"], *recipe = [g_folder stringByAppendingPathComponent:@"recipe.txt"];
    NSString *runner = [NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"recipe"];
    [files removeItemAtPath:run error:nil];
    [files copyItemAtPath:@(naughty) toPath:runner error:nil];
    check("an extension without a program and without a recipe does not start", ![start(0, @[], tries, "yes") containsString:@"READS"]);
    symlink([own stringByAppendingPathComponent:@"private.txt"].fileSystemRepresentation, recipe.fileSystemRepresentation);
    check("nor one whose recipe is a link", ![start(0, @[], tries, "yes") containsString:@"READS"]);
    [files removeItemAtPath:recipe error:nil];
    [@"[a]" writeToFile:recipe atomically:NO encoding:NSUTF8StringEncoding error:nil];
    check("what follows a recipe gets out of nothing either", [start(0, @[], tries, "yes") isEqual:fine]);
    [files removeItemAtPath:recipe error:nil];
    [files moveItemAtPath:runner toPath:run error:nil];
    NSString *real_run = [g_folder stringByAppendingPathComponent:@"run.real"];
    [files moveItemAtPath:run toPath:real_run error:nil];
    symlink("/usr/bin/true", run.fileSystemRepresentation);
    check("nor one whose program is a link", [start(0, @[], tries, "yes") isEqual:@"did not start"]);
    [files removeItemAtPath:run error:nil];
    [files moveItemAtPath:real_run toPath:run error:nil];
}

static void check_talk(NSString *home, NSString *own) {
    NSFileManager *files = NSFileManager.defaultManager;
    uint64_t talk = bloodcast_talk_open();
    NSData *p = parts(@[@"https://example.org/a", @"POST", @"X-Key: abc\nnonsense", @"{}", @"", @""]);
    bloodcast_talk_fetch(talk, p.bytes, p.length);
    g_says = 404;
    bloodcast_talk_fetch(talk, p.bytes, p.length);
    g_says = 200;
    p = parts(@[g_folder, @"one\ntwo\n", @"wc", @"-l"]);
    bloodcast_talk_tool(talk, NULL, 0, p.bytes, p.length);
    for (NSArray *none in @[@[g_folder, @"", @"no-such-tool"], @[g_folder, @"", @"../bin/ls"], @[g_folder, @"", @"false"]]) { p = parts(none); bloodcast_talk_tool(talk, NULL, 0, p.bytes, p.length); }
    check("what it wants comes", until(^bool { return bloodcast_talk_ready(talk) == 1; }));
    NSString *got = start(talk, @[], @[@"-"], "f");
    check("in the order in which it was wanted, with why something did not", [got hasSuffix:@"WAS TOLD 1\nf33\nPOST https://example.org/a abc {}-404\n9\n       2\n-1\n-1\n-1\n code 0"]);
    check("why something did not come is known", bloodcast_talk_failed(talk, 0) == 0 && bloodcast_talk_failed(talk, 1) == 404 && bloodcast_talk_failed(talk, 3) == 1 && bloodcast_talk_failed(talk, 9) == 1);
    bloodcast_talk_redo(talk, 1);
    p = parts(@[@"https://example.org/again", @"GET", @"", @"", @"", @""]);
    bloodcast_talk_fetch(talk, p.bytes, p.length);
    uint8_t came[200];
    uint64_t many = bloodcast_talk_read(talk, 1, came, sizeof came);
    check("what is asked again answers in its old place", bloodcast_talk_failed(talk, 1) == 0 && many > 20 && !memcmp(came, "GET https://example.org/again", 29) && bloodcast_talk_failed(talk, 0) == 0 && bloodcast_talk_failed(talk, 6) == 1 && !bloodcast_talk_read(talk, 0, came, 4));
    bloodcast_talk_close(talk);
    check("a talk that is over is forgotten", !bloodcast_talk_ready(talk) && bloodcast_talk_failed(talk, 0) == 1);
    talk = bloodcast_talk_open();
    for (int i = 0; i < 5; i++) { p = parts(@[@"https://example.org/long", @"GET", @"", @"", @"", @""]); bloodcast_talk_fetch(talk, p.bytes, p.length); }
    got = start(talk, @[], @[@"count"], "");
    check("all that came for one question has an end too", got.integerValue > 16 << 20 && got.integerValue < 17 << 20);
    bloodcast_talk_close(talk);
    talk = bloodcast_talk_open();
    for (NSString *more in @[@"refusal\nheader x-a", @"header x-a", @""]) {
        g_says = [more hasPrefix:@"refusal"] ? 422 : 200;
        p = parts(@[@"https://example.org/c", @"GET", @"", @"", @"", @"", more]);
        bloodcast_talk_fetch(talk, p.bytes, p.length);
    }
    g_says = 200;
    got = start(talk, @[], @[@"-"], "f");
    check("beside an answer stand its headers, and why it was refused", [got containsString:@"WAS TOLD 1\nf-422 8 headers 10\nx-a key-1\nno key-1"] && [got containsString:@" headers 10\nx-a key-1\nGET https://example.org/c"]);
    many = bloodcast_talk_read(talk, 0, came, sizeof came);
    check("both can be looked at first", many == 8 && !memcmp(came, "no key-1", 8) && bloodcast_talk_head(talk, 1, came, sizeof came) == 10 && !memcmp(came, "x-a key-1\n", 10) && !bloodcast_talk_head(talk, 2, came, sizeof came) && !bloodcast_talk_head(talk, 7, came, sizeof came));
    for (uint64_t i = 0; i < 9; i++) bloodcast_talk_change(talk, i, (const uint8_t *)"x-a •\n", i ? 0 : 8, (const uint8_t *)"no", 2);
    got = start(talk, @[], @[@"-"], "f");
    check("and the program hears what is left of them, while an answer stays", [got containsString:@"f-422 2 headers 8\nx-a •\nno"] && [got containsString:@"GET https://example.org/c"] && ![got containsString:@"key-1"]);
    bloodcast_talk_close(talk);
    // A tool that does not listen, with something that it started.
    talk = bloodcast_talk_open();
    NSString *note = [g_folder stringByAppendingPathComponent:@"kept/pid"];
    p = parts(@[[g_folder stringByAppendingPathComponent:@"kept"], @"", @"zsh", @"-c", @"trap '' TERM; echo $$ > pid; sleep 30 & sleep 30"]);
    bloodcast_talk_tool(talk, NULL, 0, p.bytes, p.length);
    until(^bool { return [NSString stringWithContentsOfFile:note encoding:NSUTF8StringEncoding error:nil].intValue > 1; });
    pid_t tool = [NSString stringWithContentsOfFile:note encoding:NSUTF8StringEncoding error:nil].intValue;
    bloodcast_talk_close(talk);
    check("a tool that nobody waits for ends, with all that it started", tool > 1 && until(^bool { return kill(-tool, 0) != 0; }));
    if (tool > 1) kill(-tool, SIGKILL);

    // One that ignores the signal goes too when Bloodcast quits right after its view closed.
    talk = bloodcast_talk_open();
    NSString *second = [g_folder stringByAppendingPathComponent:@"kept/pid2"];
    p = parts(@[[g_folder stringByAppendingPathComponent:@"kept"], @"", @"zsh", @"-c", @"trap '' TERM; echo $$ > pid2; sleep 30 & sleep 30"]);
    bloodcast_talk_tool(talk, NULL, 0, p.bytes, p.length);
    until(^bool { return [NSString stringWithContentsOfFile:second encoding:NSUTF8StringEncoding error:nil].intValue > 1; });
    pid_t quitting = [NSString stringWithContentsOfFile:second encoding:NSUTF8StringEncoding error:nil].intValue;
    bloodcast_talk_close(talk);
    bloodcast_talk_end_all();
    for (int i = 0; i < 100 && quitting > 1 && kill(-quitting, 0) == 0; i++) usleep(10000);
    check("and it goes when Bloodcast quits right after", quitting > 1 && kill(-quitting, 0) != 0);
    if (quitting > 1) kill(-quitting, SIGKILL);

    NSString *kept = [g_folder stringByAppendingPathComponent:@"kept"];
    talk = bloodcast_talk_open();
    p = parts(@[@"https://example.org/b", @"GET", @"", @"", kept, @"b.json"]);
    bloodcast_talk_fetch(talk, p.bytes, p.length);
    symlink([own stringByAppendingPathComponent:@"private.txt"].fileSystemRepresentation, [kept stringByAppendingPathComponent:@"trap"].fileSystemRepresentation);
    p = parts(@[@"https://example.org/b", @"GET", @"", @"", kept, @"trap"]);
    bloodcast_talk_fetch(talk, p.bytes, p.length);
    until(^bool { return bloodcast_talk_ready(talk) == 1; });
    check("an answer is kept as a file, and not where a link leads", [[NSString stringWithContentsOfFile:[kept stringByAppendingPathComponent:@"b.json"] encoding:NSUTF8StringEncoding error:nil] hasPrefix:@"GET https"] && [[NSString stringWithContentsOfFile:[own stringByAppendingPathComponent:@"private.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]);
    bloodcast_talk_close(talk);
    // Opening a pipe that nobody reads waits forever, and Bloodcast with it.
    talk = bloodcast_talk_open();
    mkfifo([kept stringByAppendingPathComponent:@"waits"].fileSystemRepresentation, 0600);
    link([own stringByAppendingPathComponent:@"private.txt"].fileSystemRepresentation, [kept stringByAppendingPathComponent:@"twice"].fileSystemRepresentation);
    for (NSString *name in @[@"waits", @"twice", @"b.json"]) { p = parts(@[@"https://example.org/c", @"GET", @"", @"", kept, name]); bloodcast_talk_fetch(talk, p.bytes, p.length); }
    until(^bool { return bloodcast_talk_ready(talk) == 1; });
    got = start(talk, @[], @[@"-"], "");
    check("nor in a pipe or a file that has another name elsewhere, but in place of an older one", [got hasSuffix:@"-1\n-1\n6\nb.json code 0"] && [[NSString stringWithContentsOfFile:[own stringByAppendingPathComponent:@"private.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]);
    bloodcast_talk_close(talk);

    check("a script is told what comes of it", [script(@"return 1 + 2", @[]) hasPrefix:@"2\n3"]);
    check("it can start no shell", [script(@"do shell script \"id\"", @[]) hasPrefix:@"-1"]);
    check("nor read a file", [script([NSString stringWithFormat:@"read POSIX file \"%@/private.txt\"", own], @[@"Finder"]) hasPrefix:@"-1"]);
    check("nor open an address", [script(@"open location \"nothing-here-xyz://x\"", @[]) hasPrefix:@"-1"]);
    check("nor tell an app something that was not named", [script(@"tell application id \"com.apple.systemevents\" to count processes", @[@"Finder"]) hasPrefix:@"-1"]);
    check("nor see what was copied", ![script(@"return \"got \" & (count of (the clipboard as text))", @[]) containsString:@"got "]);

    check("nor see whether a file is there", [script([NSString stringWithFormat:@"use framework \"Foundation\"\nreturn (current application's NSFileManager's defaultManager()'s fileExistsAtPath:\"%@/letter.txt\") as text", home], @[]) containsString:@"false"]);
    check("nor see what surrounds Bloodcast", ![script(@"use framework \"Foundation\"\nreturn (current application's NSProcessInfo's processInfo()'s environment()'s objectForKey:\"BLOODCAST_TEST_SECRET\") as text", @[]) containsString:@"mine"]);
    check("nor reach the screen", [script(@"use framework \"AppKit\"\nreturn \"screens \" & ((count of ((current application's NSScreen's screens()) as list)) as text)", @[]) containsString:@"screens 0"]);
    check("but it can reckon, and find an app that was named", [script(@"return ((round 2.6) as text) & (id of application \"Finder\")", @[@"Finder"]) containsString:@"3com.apple.finder"]);

    [files removeItemAtPath:kept error:nil];
    symlink(own.fileSystemRepresentation, kept.fileSystemRepresentation);
    check("a folder of its own that is a link is not used", [start(0, @[], @[@"-"], "") isEqual:@"did not start"]);
}

// What came for one question, asked by `ask`.
static NSString *came(void (^ask)(uint64_t talk)) {
    uint64_t talk = bloodcast_talk_open();
    ask(talk);
    until(^bool { return bloodcast_talk_ready(talk) == 1; });
    uint8_t bytes[4096];
    NSString *all = bloodcast_talk_failed(talk, 0) ? [NSString stringWithFormat:@"-%llu", bloodcast_talk_failed(talk, 0)] : [[NSString alloc] initWithBytes:bytes length:bloodcast_talk_read(talk, 0, bytes, sizeof bytes) encoding:NSUTF8StringEncoding];
    bloodcast_talk_close(talk);
    return all;
}

// What an extension gets for the user is a new file in a folder that the user chose, and nothing else there changes.
static void check_new_files(NSString *home) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *chosen = [home stringByAppendingPathComponent:@"chosen"];
    [files createDirectoryAtPath:chosen withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *(^get)(NSString *, NSString *) = ^(NSString *folder, NSString *name) {
        return came(^(uint64_t talk) { NSData *p = parts(@[@"https://example.org/p", @"GET", @"", @"", folder, name, @"new\nmost 1000000"]); bloodcast_talk_fetch(talk, p.bytes, p.length); });
    };
    [@"mine" writeToFile:[chosen stringByAppendingPathComponent:@"a.jpg"] atomically:NO encoding:NSUTF8StringEncoding error:nil];
    symlink([home stringByAppendingPathComponent:@"letter.txt"].fileSystemRepresentation, [chosen stringByAppendingPathComponent:@"b.jpg"].fileSystemRepresentation);
    NSString *second = [chosen stringByAppendingPathComponent:@"a 2.jpg"];
    check("a file from the web takes a name that is free, and it hears which", [get(chosen, @"a.jpg") isEqual:second] && [get(chosen, @"b.jpg") hasSuffix:@"/b 2.jpg"]);
    check("what was there stays as it was", [[NSString stringWithContentsOfFile:[chosen stringByAppendingPathComponent:@"a.jpg"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"] && [[NSString stringWithContentsOfFile:[home stringByAppendingPathComponent:@"letter.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]);
    check("all of it is in there", [[NSString stringWithContentsOfFile:second encoding:NSUTF8StringEncoding error:nil] hasPrefix:@"GET https://example.org/p"]);
    char mark[256];
    ssize_t n = getxattr(second.fileSystemRepresentation, "com.apple.quarantine", mark, sizeof mark - 1, 0, 0);
    mark[MAX(n, 0)] = 0;
    check("macOS knows that it is from the web, and not from where", n > 0 && strstr(mark, "Bloodcast") && !strstr(mark, "example"));
    g_says = 404;
    check("a site that has it not leaves nothing behind", [get(chosen, @"c.jpg") isEqual:@"-404"]);
    g_says = 200;
    symlink(chosen.fileSystemRepresentation, [home stringByAppendingPathComponent:@"way"].fileSystemRepresentation);
    check("a link that came into the way since is not followed", [get([home stringByAppendingPathComponent:@"way"], @"d.jpg") isEqual:@"-1"] && [get([home stringByAppendingPathComponent:@"none"], @"d.jpg") isEqual:@"-1"]);
    check("and no half file is left", [files contentsOfDirectoryAtPath:chosen error:nil].count == 4);
}

// A tool that is locked in with the extension works, and gets no further than it.
static void check_locked_tools(NSString *home, NSString *own) {
    NSString *kept = [g_folder stringByAppendingPathComponent:@"kept"], *letter = [home stringByAppendingPathComponent:@"letter.txt"], *secret = [own stringByAppendingPathComponent:@"private.txt"];
    NSString *(^run)(NSArray *, NSString *, NSArray *) = ^(NSArray *more, NSString *said, NSArray *with) {
        return came(^(uint64_t talk) {
            NSData *m = parts([@[[@"w" stringByAppendingString:kept]] arrayByAddingObjectsFromArray:more]), *p = parts([@[kept, said] arrayByAddingObjectsFromArray:with]);
            bloodcast_talk_tool(talk, m.bytes, m.length, p.bytes, p.length);
        });
    };
    check("a tool in the lock works", [run(@[], @"abc", @[@"shasum"]) hasPrefix:@"a9993e36"] && [run(@[], @"", @[@"sqlite3", @":memory:", @"select 6*7"]) isEqual:@"42\n"] && [run(@[], @"", @[@"zdump", @"UTC"]) hasPrefix:@"UTC"]);
    check("it reads no file that was not chosen", [run(@[], @"", @[@"cat", letter]) isEqual:@"-1"] && [run(@[], @"", @[@"cat", secret]) isEqual:@"-1"]);
    check("but one that was", [run(@[[@"r" stringByAppendingString:letter]], @"", @[@"cat", letter]) isEqual:@"mine"]);
    check("and nothing of Bloodcast, chosen or not", [run(@[[@"r" stringByAppendingString:secret], [@"r" stringByAppendingString:own]], @"", @[@"cat", secret]) isEqual:@"-1"]);
    check("what it may read it does not change", [run(@[[@"r" stringByAppendingString:home]], @"x", @[@"tee", letter]) isEqual:@"-1"] && [[NSString stringWithContentsOfFile:letter encoding:NSUTF8StringEncoding error:nil] isEqual:@"mine"]);
    check("it keeps something where the extension does", [run(@[], @"note", @[@"tee", @"by-tool"]) isEqual:@"note"] && [NSFileManager.defaultManager fileExistsAtPath:[kept stringByAppendingPathComponent:@"by-tool"]]);
    check("it starts nothing beside it", ![run(@[], @"", @[@"sh", @"-c", @"/bin/ls /; echo end"]) containsString:@"Users"] && ![run(@[], @"", @[@"zsh", @"-c", @"(echo out); echo end"]) containsString:@"out"]);
    // An address of this Mac, where somebody listens: without the lock it gets through.
    int door = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in here = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t size = sizeof here;
    bind(door, (struct sockaddr *)&here, size), listen(door, 4), getsockname(door, (struct sockaddr *)&here, &size);
    NSArray *knock = @[@"nc", @"-z", @"-w", @"2", @"127.0.0.1", @(ntohs(here.sin_port)).stringValue];
    NSString *bare = came(^(uint64_t talk) { NSData *p = parts([@[kept, @""] arrayByAddingObjectsFromArray:knock]); bloodcast_talk_tool(talk, NULL, 0, p.bytes, p.length); });
    check("it does not go online", [bare isEqual:@""] && [run(@[], @"", knock) isEqual:@"-1"]);
    close(door);
    check("and learns nothing of what surrounds Bloodcast", ![run(@[], @"", @[@"env"]) containsString:@"mine"] && [run(@[], @"", @[@"env"]) containsString:@"PATH="]);
}

// After `check_talk`, which leaves a link to `own` in place of the folder `kept`.
static void check_linked_tool(NSString *own) {
    NSString *kept = [g_folder stringByAppendingPathComponent:@"kept"];
    NSString *read = came(^(uint64_t t) {
        NSData *more = parts(@[[@"w" stringByAppendingString:kept]]), *tool = parts(@[kept, @"", @"cat", [own stringByAppendingPathComponent:@"private.txt"]]);
        bloodcast_talk_tool(t, more.bytes, more.length, tool.bytes, tool.length);
    });
    check("nor is it by a tool", [read isEqual:@"-1"]);
}

// Pictures are looked at one after the other: each can take half a GB while it is unpacked.
static _Atomic int g_pictures, g_at_once, g_most_at_once;
NSData *bloodcast_altered(NSArray<NSString *> *p) {
    int now = ++g_at_once;
    if (now > g_most_at_once) g_most_at_once = now;
    usleep(20000);
    g_pictures++, g_at_once--;
    return [p[0] dataUsingEncoding:NSUTF8StringEncoding];
}
void bloodcast_talk_image(uint64_t talk, const uint8_t *bytes, size_t len);
static void check_pictures(void) {
    uint64_t one = bloodcast_talk_open(), other = bloodcast_talk_open();
    for (int i = 0; i < 8; i++) { NSData *p = parts(@[@(i).stringValue]); bloodcast_talk_image(i % 2 ? one : other, p.bytes, p.length); }
    until(^bool { return bloodcast_talk_ready(one) == 1 && bloodcast_talk_ready(other) == 1; });
    uint8_t last[4] = "";
    bloodcast_talk_read(other, 3, last, sizeof last);
    check("pictures are looked at one after the other, whoever asks", g_pictures == 8 && g_most_at_once == 1 && *last == '6');
    bloodcast_talk_close(one), bloodcast_talk_close(other);
}

int main(int n, char **with) {
    @autoreleasepool {
        if (n != 3) return 2;
        // What fails can wait forever.
        alarm(60);
        setvbuf(stdout, NULL, _IOLBF, 0);
        // As Bloodcast that quits while one is at work.
        if (*with[2] == '/') {
            g_folder = @(with[2]);
            NSData *p = parts(@[g_folder, @"stay"]);
            uint64_t run = bloodcast_talk_start(0, NULL, 0, p.bytes, p.length, NULL, 0);
            printf("%d\n", run ? g_kept_runs[@(run)]->pid : 0);
            return 0;
        }
        setenv("BLOODCAST_TEST_SECRET", "mine", 1);
        // A place like ~/.bloodcast, with something in it that is no extension's business.
        char place[PATH_MAX];
        NSString *all_of_it = [@(realpath(NSTemporaryDirectory().fileSystemRepresentation, place)) stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSString *home = [all_of_it stringByAppendingPathComponent:@"home"], *own = [home stringByAppendingPathComponent:@".bloodcast"];
        NSFileManager *files = NSFileManager.defaultManager;
        g_folder = [own stringByAppendingPathComponent:@"extensions/naughty \"one\""];
        [files createDirectoryAtPath:g_folder withIntermediateDirectories:YES attributes:nil error:nil];
        for (NSString *name in @[@"secrets", @"extensions/other"]) [files createDirectoryAtPath:[own stringByAppendingPathComponent:name] withIntermediateDirectories:YES attributes:nil error:nil];
        for (NSString *name in @[@"private.txt", @"secrets/other.txt", @"../letter.txt"]) [@"mine" writeToFile:[own stringByAppendingPathComponent:name] atomically:NO encoding:NSUTF8StringEncoding error:nil];
        [@"name Naughty" writeToFile:[g_folder stringByAppendingPathComponent:@"about.txt"] atomically:NO encoding:NSUTF8StringEncoding error:nil];
        for (NSString *name in @[@"LaunchAgents", @"Mobile Documents"]) [files createDirectoryAtPath:[[home stringByAppendingPathComponent:@"Library"] stringByAppendingPathComponent:name] withIntermediateDirectories:YES attributes:nil error:nil];
        symlink([home stringByAppendingPathComponent:@"Library/LaunchAgents"].fileSystemRepresentation, [home stringByAppendingPathComponent:@"linked"].fileSystemRepresentation);
        [files copyItemAtPath:@(with[1]) toPath:[g_folder stringByAppendingPathComponent:@"run"] error:nil];
        int door = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in here = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        socklen_t size = sizeof here;
        bind(door, (struct sockaddr *)&here, size), listen(door, 4), getsockname(door, (struct sockaddr *)&here, &size);
        NSArray *tries = @[own, @(ntohs(here.sin_port)).stringValue, @(getpid()).stringValue];

        // The two halves need nothing of each other, and run side by side.
        if (!strcmp(with[2], "lock")) check_lock(with[0], with[1], all_of_it, home, own, tries);
        else {
            [files createDirectoryAtPath:[g_folder stringByAppendingPathComponent:@"kept"] withIntermediateDirectories:YES attributes:nil error:nil];
            check_pictures();
            check_new_files(home);
            check_locked_tools(home, own);
            [files removeItemAtPath:[g_folder stringByAppendingPathComponent:@"kept"] error:nil];
            check_talk(home, own);
            check_linked_tool(own);
        }
        [files removeItemAtPath:all_of_it error:nil];
        close(door);
    }
    return g_bad != 0;
}
